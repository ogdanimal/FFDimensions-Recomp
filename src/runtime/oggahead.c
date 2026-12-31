/* 1.2.0 BGM decode-ahead (docs/V113-PROTO.md "1.2.0 parity bar"; ORCH 12-10). The game streams music in 1-second chunks:
 * MtxSoundManager::UpdateSource asks MtxOggFileReader::Read (0x375e6c) for a whole chunk in one logic tick, and the recompiled
 * libvorbis needs ~40 ms for it on the RP5 (the original: 18 ms), a hitch once a second. Here the chunk is decoded before it is asked for,
 * a fixed slice per logic tick (SoundCtrlClass::Update, 0x41a190), with the same calls the game makes, so the PCM is byte-identical:
 *
 *   Read(buf, offset, frames), this = reader: (+0x30 data, byte +0x410 open, +0x8 end frame, +0x20 position, +0x24 adjust count, +0x1c
 *   frame bytes, +0x38 OggVorbis_File). n = min(frames, end - pos + adjust); ov_pcm_seek(vf, pos); ov_read(vf, dst, left, 0, 2, 1, NULL)
 *   until n frames or ov_read < 1; pos += bytes read / frame bytes; returns n.
 *
 * Ahead: after a Read, the reader's next chunk (same request size) is decoded from its position: one ov_pcm_seek at the start, then
 * ov_read slices, exactly as the game's Read would do in one go (ov_read's output does not depend on how the reads are sliced). A chunk
 * that reaches the loop end comes as two Reads in one tick (up to the loop end, then the game seeks to the loop start and asks the rest), so
 * it is decoded as two parts, the second from the loop start seen at the last wrap. A Read is served from a part when it starts at the
 * part's position with the same size clamp; anything else (a Seek, a new file, a first wrap) runs the game's own Read. The game observes no vorbis state between Reads: its only users of the OggVorbis_File are Open
 * (ov_open_callbacks, ov_info, ov_pcm_total), Read (seeks first) and Close / the destructor (ov_clear).
 * A new song: the game fills its queue with five to seven chunks, one every 3 ticks. 20 slices would leave nearly the whole chunk to the Read itself (Retroid Pocket
 * Nova: 14-21 ms in one frame, each time): while the Reads come that fast, a chunk is cut in 3 slices and the seek takes no tick of its own.
 * The first Read of a song comes in the frame that starts it, nothing can be ready then: the first six seconds of the last four songs are kept (oggkeep.h), and a song that
 * begins again gets them from there. The area's song goes on after a battle where it was heard last, and the seconds after that place were read before the battle: kept as well.
 * A battle's song is known more than a second before it starts (mapnow_battle): when its beginning is not kept, a reader of the game's own class opens the same file
 * meanwhile, decodes the first two seconds in slices, hands them to oggkeep and is closed again. The song's own first Reads find them there: the second one comes two ticks
 * after the first since loading a battle takes one short frame (Nova: 5-7 ms were left to decode in it).
 * Every Read that decodes seeks first, so the game's decoder may stay behind.
 * Ticks only run while the game runs (not paused, not in the F1 menu); fast-forward runs more ticks, so the buffer keeps up.
 * FFD_NO_OGG_AHEAD=1 turns it off (the game's own path). */
#include "win32.h"  /* Windows: clock_gettime / CLOCK_MONOTONIC; before runtime.h */
#include "runtime.h"
#include "bgmresume.h"
#include "mapnow.h"
#include "oggkeep.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static uint64_t rt_now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec; }

#define OV_PCM_SEEK 0x35f878
#define OV_READ 0x361938
#define SLICES 20 /* a chunk is decoded over 20 logic ticks (2/3 s at 30 Hz; the game asks every ~1 s) */
#define QUICK 4   /* Reads at most this many ticks apart: the queue of a new song is being filled */
#define SLICES_QUICK 3
#define NREADERS 8

typedef struct {
    int planned, started, done;  /* done: ov_read returned < 1, where the game's Read would stop as well */
    int32_t start, n;            /* position (frames) and frame count of the Read this part answers */
    uint8_t *buf;
    size_t cap, have, want;
} part_t;

typedef struct {
    uint64_t reader;  /* guest MtxOggFileReader *, 0 = free */
    int32_t chunk;    /* the largest request seen (the stream's chunk size) */
    int32_t wrap_to;  /* the position of the Read after a Read that stopped at the loop end (-1 = not seen yet) */
    int at_end;       /* the last Read stopped at the loop end */
    int32_t rest;     /* then: the frames of the chunk still to come */
    part_t p[2];
    int next;         /* the part the next Read takes */
    int dec;          /* the part the vorbis decoder last decoded (-1: none since the last Read) */
    uint32_t last;    /* the tick of the last Read */
    int quick;        /* the Reads come fast (a new song): few slices */
} ahead_t;

static ahead_t g_r[NREADERS];
static uint32_t g_tick;
static uint64_t g_opened;  /* FFD_AUDIO_LOG: when the last song was opened */
static int g_off = -1;
static int g_inside_read;
static int g_no_keep;  /* TEST, FFD_NO_OGG_KEEP=1 */
static int g_log;  /* FFD_AUDIO_LOG: every Read (hit / game, with a sum of its sound) and seek; 2: every hit also read again the game's own way and compared */

static int32_t rd32(uint64_t p) { int32_t v; memcpy(&v, (void *)(uintptr_t)p, 4); return v; }
static uint64_t rd64(uint64_t p) { uint64_t v; memcpy(&v, (void *)(uintptr_t)p, 8); return v; }

static ahead_t *find(uint64_t reader) {
    for (int i = 0; i < NREADERS; i++) if (g_r[i].reader == reader) return &g_r[i];
    return NULL;
}
static void reset(ahead_t *a) {
    for (int k = 0; k < 2; k++) { part_t *q = &a->p[k]; q->planned = q->started = q->done = 0; q->have = q->want = 0; }
    a->next = 0;
    a->dec = -1;
}
/* the slot for a new reader (0 = free). Its two buffers stay and serve the next song: clearing the whole slot lost them, about 180 KB for each song started (12-27) */
static void take(ahead_t *a, uint64_t reader) {
    reset(a);
    a->reader = reader;
    a->chunk = a->rest = 0;
    a->at_end = 0;
    a->wrap_to = -1;
    a->last = 0;
    a->quick = 0;
}
static void drop(uint64_t reader) {
    ahead_t *a = find(reader);
    if (a) take(a, 0);
}

/* the Read preconditions at position pos; *n = the frames it would read (0 = it reads nothing) */
static int read_clamp(uint64_t r, int32_t pos, int32_t frames, int32_t *n) {
    *n = 0;
    if (!rd64(r + 0x30) || !*(uint8_t *)(uintptr_t)(r + 0x410) || frames < 1) return 0;
    int32_t left = rd32(r + 0x8) - pos;
    if (left <= 0) return 0;
    int32_t m = left + rd32(r + 0x24);
    *n = frames < m ? frames : m;
    return *n >= 1;
}

/* which song this reader plays; 0 = none to keep: a sound in memory, or one shorter than two chunks. +0x30 of the Ogg reader is the game's file reader (its class: 0x45c970):
 * +0x8 where the file begins in the archive, +0x14 and +0x18 what is left out at its start and end, +0x10 its size, +0x28 the archive, opened anew for every song, +0x20 its bytes when it is in memory */
static int song_of(uint64_t r, oggkeep_song *s) {
    const uint64_t f = rd64(r + 0x30);
    if (g_no_keep || g_off || !f || rd64(f) != rd64(IMG(0x45c970)) + 0x10 || rd64(f + 0x20) || !rd64(f + 0x28) || rd32(r + 0x8) < 2 * 44100 || rd32(r + 0x24)) return 0;
    *s = (oggkeep_song){rd32(f + 0x8) + rd32(f + 0x14), rd32(f + 0x10), rd32(r + 0x8), rd32(r + 0x1c)};
    return 1;
}

static int64_t g_ov_read(ctx_t *c, uint64_t r, uint8_t *dst, int32_t len) {
    uint64_t a[7] = {r + 0x38, (uint64_t)(uintptr_t)dst, (uint64_t)(uint32_t)len, 0, 2, 1, 0};
    return (int64_t)guest_call(c, IMG(OV_READ), 7, a);
}

static int plan_part(uint64_t r, part_t *q, int32_t pos, int32_t frames) {
    int32_t n;
    if (!read_clamp(r, pos, frames, &n)) return 0;
    q->planned = 1;
    q->start = pos;
    q->n = n;
    return 1;
}

/* the next chunk's Reads: from the wrap target with the rest after a stop at the loop end, else a chunk from the reader's position;
 * a chunk that will stop at the loop end gets a second part from the wrap target */
static void plan(ahead_t *a) {
    uint64_t r = a->reader;
    if (!a->chunk) return;
    int32_t pos = a->at_end ? a->wrap_to : rd32(r + 0x20), frames = a->at_end ? a->rest : a->chunk;
    if (pos < 0 || !plan_part(r, &a->p[0], pos, frames)) return;  /* at the end with no known wrap target: tried again next tick */
    oggkeep_song song;
    if (song_of(r, &song) && oggkeep_has(&song, pos, a->p[0].n)) {  /* nothing to decode for that Read; while a new song's queue is filled the one after it is next */
        a->p[0].planned = 0;
        pos += a->p[0].n;
        if (!a->quick || a->at_end || !plan_part(r, &a->p[0], pos, frames)) return;
        if (oggkeep_has(&song, pos, a->p[0].n)) { a->p[0].planned = 0; return; }
    }
    if (a->p[0].n < frames && pos + a->p[0].n >= rd32(r + 0x8) && a->wrap_to >= 0) plan_part(r, &a->p[1], a->wrap_to, frames - a->p[0].n);
}

/* ---- the coming battle's song */
#define NEXT_FRAMES 44100
#define NEXT_SECONDS 2
#define NEXT_SLICES 11  /* a second; the shortest transition has 15 ticks (FieldClass::ModeBattlePause 0x3b34cc), nearly all 32 */
#define NEXT_WAIT 2     /* ticks: the map's own work for the transition comes first, opening the file takes 3-5 ms on the Nova */
static uint64_t g_next[9];  /* a MtxSoundDataReader: +0x38 its Ogg reader, +0x40 its file (Initialize 0x37abb4, Open 0x37ace4, Close 0x37ac58) */
static uint8_t *g_next_pcm;
static size_t g_next_have;
static int32_t g_next_pos;  /* the second that is being decoded begins here */
static int g_next_on;
static struct { int song, old; oggkeep_song s; } g_next_last;  /* which one that was: is it still kept, its file is not opened again */
static uint64_t call(ctx_t *c, uint64_t fn, int n, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4) {
    const uint64_t a[5] = {a0, a1, a2, a3, a4};
    return guest_call(c, IMG(fn), n, a);
}
static void next_end(ctx_t *c) {
    if (!g_next_on) return;
    call(c, 0x37ac58, 1, (uint64_t)(uintptr_t)g_next, 0, 0, 0, 0);
    free(g_next_pcm);
    g_next_pcm = NULL;
    g_next_on = 0;
}
static void next_begin(ctx_t *c, int song) {  /* the file as SoundCtrlClass::Play 0x41a45c finds it: the i-mode tune when that is chosen and there */
    const uint64_t gc = rd64(rd64(IMG(0x465268))), files = call(c, 0x3d663c, 0, 0, 0, 0, 0, 0), me = (uint64_t)(uintptr_t)g_next;
    char name[32];
    int old = rd32(gc + 0x1a144) == 1 && ((call(c, 0x3eaebc, 2, gc, 5, 0, 0, 0) & 1) || (call(c, 0x3eaec4, 2, gc, (uint64_t)song, 0, 0, 0) & 1));
    snprintf(name, sizeof name, "sndc0_%d.dat", song);
    if (old) old = call(c, 0x36e290, 2, files, (uint64_t)(uintptr_t)name, 0, 0, 0) & 1;
    if (!old) snprintf(name, sizeof name, "snd0_%d.dat", song);
    if (g_next_last.song == song && g_next_last.old == old && oggkeep_has(&g_next_last.s, 0, NEXT_SECONDS * NEXT_FRAMES)) { if (g_log) rt_log("oggahead: the battle's song %s: kept\n", name); return; }
    const uint64_t t0 = rt_now_ns();
    call(c, 0x37abb4, 1, me, 0, 0, 0, 0);
    const int open = call(c, 0x37ace4, 5, me, (uint64_t)(uintptr_t)name, (uint64_t)(uint32_t)rd32(rd64(IMG(0x45cc08))), files, 1) & 1;
    const uint64_t r = open ? g_next[7] : 0;
    oggkeep_song s;
    g_opened = 0;
    g_next_on = 1;
    g_next_have = 0;
    g_next_pos = 0;
    const char *how = !r || rd64(r) != rd64(IMG(0x45c998)) + 0x10 || !song_of(r, &s) || s.frame_bytes != 4 ? "not for keeping" : oggkeep_has(&s, 0, NEXT_SECONDS * NEXT_FRAMES) ? "kept" : "decoded now";
    if (*how != 'n') { g_next_last.song = song; g_next_last.old = old; g_next_last.s = s; }
    if (*how != 'd' || !(g_next_pcm = malloc((size_t)NEXT_FRAMES * 4))) next_end(c);
    else call(c, OV_PCM_SEEK, 2, r + 0x38, 0, 0, 0, 0);  /* as the game's Read */
    if (g_log) rt_log("oggahead: the battle's song %s: %s, %.2f ms\n", name, how, (rt_now_ns() - t0) / 1e6);
}
static void next_tick(ctx_t *c) {
    static int ticks;  /* since the coming battle is known */
    const int now = g_no_keep ? 0 : mapnow_battle(NULL), begins = now == 1 && ticks == NEXT_WAIT;
    ticks = now == 1 ? ticks + 1 : 0;
    mapnow_battle_t b;
    if (begins && mapnow_battle(&b) == 1 && b.song > 0) { next_end(c); next_begin(c, b.song); return; }
    if (!g_next_on) return;
    if (now != 1) { next_end(c); return; }  /* it has begun, or it does not come: the game decodes, as ever */
    const size_t all = (size_t)NEXT_FRAMES * 4, slice = (all / NEXT_SLICES + 3) / 4 * 4, stop = g_next_have + slice < all ? g_next_have + slice : all;
    const uint64_t r = g_next[7];
    while (g_next_have < stop) {
        const int64_t got = g_ov_read(c, r, g_next_pcm + g_next_have, (int32_t)(stop - g_next_have));
        if (got < 1) { next_end(c); return; }
        g_next_have += (size_t)got;
    }
    oggkeep_song s;
    if (g_next_have < all) return;
    if (song_of(r, &s)) oggkeep_put(&s, g_next_pos, NEXT_FRAMES, g_next_pcm);
    g_next_pos += NEXT_FRAMES;
    g_next_have = 0;
    if (g_log) rt_log("oggahead: the battle's song: %d s are there\n", g_next_pos / NEXT_FRAMES);
    if (g_next_pos >= NEXT_SECONDS * NEXT_FRAMES) next_end(c);
}

/* one logic tick: one slice of the first unfinished part of every reader */
static void tick(ctx_t *c) {
    g_tick++;
    next_tick(c);
    for (int i = 0; i < NREADERS; i++) {
        ahead_t *a = &g_r[i];
        if (!a->reader) continue;
        uint64_t r = a->reader;
        int32_t fb = rd32(r + 0x1c);
        if (fb <= 0) continue;
        if (!a->p[0].planned) plan(a);
        part_t *q = NULL;
        int k;
        for (k = a->next; k < 2; k++) if (a->p[k].planned && !a->p[k].done && !(a->p[k].started && a->p[k].have >= a->p[k].want)) { q = &a->p[k]; break; }
        if (!q) continue;
        if (!q->started) {
            q->want = (size_t)fb * (size_t)q->n;
            if (q->cap < q->want) { free(q->buf); q->cap = q->want; q->buf = malloc(q->cap); if (!q->buf) { q->cap = 0; continue; } }
            q->have = 0;
            uint64_t s[2] = {r + 0x38, (uint64_t)(int64_t)q->start};
            uint64_t t0 = rt_now_ns();
            guest_call(c, IMG(OV_PCM_SEEK), 2, s);  /* as the game's Read: its result is not checked */
            if (g_log) rt_log("oggahead: seek %d took %.2f ms\n", q->start, (rt_now_ns() - t0) / 1e6);
            q->started = 1;
            a->dec = k;
            if (!a->quick || q->start != rd32(r + 0x20)) continue;  /* the seek (~1 ms on the M4: page search + pre-roll, 4 on the Nova in a song just opened) has the tick to itself; slices from the next one */
        }
        a->dec = k;
        size_t slice = (q->want / (a->quick ? SLICES_QUICK : SLICES) + (size_t)fb - 1) / (size_t)fb * (size_t)fb;
        size_t stop = q->have + slice < q->want ? q->have + slice : q->want;
        while (q->have < stop) {
            int64_t got = g_ov_read(c, r, q->buf + q->have, (int32_t)(stop - q->have));
            if (got < 1) { q->done = 1; break; }
            q->have += (size_t)got < stop - q->have ? (size_t)got : stop - q->have;
        }
    }
}

static uint32_t sum(const uint8_t *p, size_t n) { uint32_t h = 2166136261u; while (n--) h = (h ^ *p++) * 16777619u; return h; }
/* TEST, FFD_AUDIO_LOG=2: the Read at pos0 once more by the game alone, into a buffer of our own; the reader and the registers are left as they were */
static void check(ctx_t *c, uint64_t r, int32_t pos0, int32_t frames, const uint8_t *dst, int32_t bytes) {
    static uint8_t *own;
    static size_t cap;
    const size_t need = (size_t)rd32(r + 0x1c) * (size_t)frames;
    if (cap < need) { free(own); own = malloc(need); cap = own ? need : 0; }
    if (!own) return;
    const ctx_t saved = *c;
    const int32_t pos = rd32(r + 0x20);
    memcpy((void *)(uintptr_t)(r + 0x20), &pos0, 4);
    c->x[0] = r; c->x[1] = (uint64_t)(uintptr_t)own; c->x[2] = 0; c->x[3] = (uint64_t)(uint32_t)frames;
    g_inside_read = 1;
    call_indirect(c, IMG(0x375e6c));
    g_inside_read = 0;
    const int same = rd32(r + 0x20) == pos && (uint32_t)c->x[0] == (uint32_t)saved.x[0] && !memcmp(own, dst, (size_t)bytes);
    memcpy((void *)(uintptr_t)(r + 0x20), &pos, 4);
    *c = saved;
    rt_log("oggahead: check at %d: %s\n", pos0, same ? "same" : "DIFFERENT");
}

/* the reader plays channel 0's song and no battle is up (the places: bgm_hook, below) */
static int area_song(uint64_t r) {
    const uint64_t app = rd64(IMG(0x465268)), gc = app ? rd64(app) : 0, bufs = gc ? rd64(gc + 0x174d8 + 0x18) : 0;
    return bufs && r == rd64(bufs + 0x90 + 0x70) && rd32(gc + 0x175f8) != 4;
}

static int on_read(ctx_t *c) {
    uint64_t r = c->x[0];
    uint8_t *buf = (uint8_t *)(uintptr_t)c->x[1];
    int32_t off = (int32_t)c->x[2], frames = (int32_t)c->x[3];
    ahead_t *a = find(r);
    int32_t n, fb = rd32(r + 0x1c), pos0 = rd32(r + 0x20);
    part_t *q = a && a->next < 2 ? &a->p[a->next] : NULL;
    /* served only from a started part at this position and size whose rest, if any, the decoder can still go on with */
    int hit = !g_off && q && q->started && buf && fb > 0 && read_clamp(r, pos0, frames, &n) && n == q->n && pos0 == q->start &&
              (q->have >= q->want || q->done || a->dec == a->next);
    const int part = a ? a->next : -1;
    const size_t ready = q ? q->have : 0, want = q ? q->want : 0;
    const uint64_t t0 = g_log ? rt_now_ns() : 0;
    oggkeep_song song;
    const int is_song = buf && fb > 0 && song_of(r, &song);
    int from_kept = 0;
    if (!hit && is_song && read_clamp(r, pos0, frames, &n) && oggkeep_get(&song, pos0, n, buf + off)) {
        from_kept = 1;
        const int32_t pos = pos0 + n;
        memcpy((void *)(uintptr_t)(r + 0x20), &pos, 4);
        c->x[0] = (uint64_t)(uint32_t)n;
        if (a && !(q && q->planned && q->start > pos0)) reset(a);  /* (a part planned for a later Read goes on) */
    } else if (!hit) {  /* the game's own Read */
        if (a) reset(a);
        g_inside_read = 1;
        uint64_t lr = c->x[30];
        call_indirect(c, IMG(0x375e6c));
        c->x[30] = lr;
        g_inside_read = 0;
    } else {
        size_t bytes = (size_t)fb * (size_t)n, got = q->have < bytes ? q->have : bytes;
        uint8_t *dst = buf + off;
        memcpy(dst, q->buf, got);
        if (got < bytes && !q->done) {  /* not all decoded yet: the rest exactly as the game's loop goes on */
            while (got < bytes) {
                int64_t k = g_ov_read(c, r, dst + got, (int32_t)(bytes - got));
                if (k < 1) break;
                got += (size_t)k < bytes - got ? (size_t)k : bytes - got;
            }
        }
        int32_t pos = q->start + (int32_t)(got / (size_t)fb);
        memcpy((void *)(uintptr_t)(r + 0x20), &pos, 4);
        c->x[0] = (uint64_t)(uint32_t)n;
        if (a->next == 0 && a->p[1].planned) a->next = 1;  /* the chunk's second part (after the loop wrap) comes next */
        else reset(a);
    }
    if (is_song && !from_kept) oggkeep_put(&song, pos0, rd32(r + 0x20) - pos0, buf + off);
    if (is_song && area_song(r)) oggkeep_area(&song, pos0, rd32(r + 0x20) - pos0, buf + off);
    if (!a) {
        for (int i = 0; i < NREADERS && !a; i++) if (!g_r[i].reader) a = &g_r[i];
        if (!a) return 1;  /* table full: the Read itself is done either way */
        take(a, r);
    }
    if (g_log) {
        uint64_t t = rt_now_ns();
        rt_log("oggahead: Read %p pos %d frames %d: %s (part %d, ahead %zu of %zu bytes) tick %u, %.2f ms, song %d, sum %08x%s\n", (void *)(uintptr_t)r, pos0, frames, hit ? "hit" : from_kept ? "kept" : "game", part,
               ready, want, g_tick, (t - t0) / 1e6, rd32(r + 0x8), sum(buf + off, (size_t)fb * (size_t)(rd32(r + 0x20) - pos0)), a->last ? "" : ", a new song");
        if (g_opened) rt_log("oggahead: opened %.2f ms before that Read\n", (t0 - g_opened) / 1e6);
        g_opened = 0;
        if (g_log > 1 && (hit || from_kept) && !a->p[1].started) { check(c, r, pos0, frames, buf + off, fb * (rd32(r + 0x20) - pos0)); a->dec = -1; if (a->p[0].have < a->p[0].want) a->p[0].started = 0; }  /* (the check moved the decoder) */
    }
    if (g_tick != a->last) a->quick = !a->last || g_tick - a->last <= QUICK;  /* (two Reads in one tick = the loop end: as it was) */
    a->last = g_tick;
    /* what the next Read will be (plan() uses it at the next tick) */
    if (a->at_end && pos0 < rd32(r + 0x8)) a->wrap_to = pos0;
    int32_t got_frames = rd32(r + 0x20) - pos0;
    if (frames > a->chunk) a->chunk = frames;
    a->at_end = rd32(r + 0x20) >= rd32(r + 0x8) && got_frames < a->chunk;  /* the game asks up to the loop end, then the rest */
    a->rest = a->chunk - got_frames;
    return 1;
}

/* issue #15 (bgmresume.c): the same hooks feed the song-resume code; it runs also with FFD_NO_OGG_AHEAD */
static int bgm_hook(ctx_t *c, uint64_t off);
int oggahead_hook(ctx_t *c, uint64_t off) {
    if (g_off < 0) { const char *e = getenv("FFD_NO_OGG_AHEAD"); g_off = e && *e && *e != '0'; if (g_off) rt_log("oggahead: off\n"); e = getenv("FFD_AUDIO_LOG"); g_log = !e ? 0 : *e == '2' ? 2 : 1; g_no_keep = getenv("FFD_NO_OGG_KEEP") != NULL; }
    if (bgm_hook(c, off)) return 1;
    if (g_off && !(g_log && off == 0x375e6c)) return 0;  /* (with the log: the game's own Reads are written down too) */
    switch (off) {
    case 0x375e6c:
        if (g_inside_read) return 0;
        return on_read(c);
    case 0x41a190: {  /* SoundCtrlClass::Update: decode, then the game's body runs with its registers as they were */
        ctx_t saved = *c;
        tick(c);
        *c = saved;
        return 0;
    }
    case 0x375a98: case 0x375b38: case 0x375b98: case 0x375bcc: case 0x375dd0: case 0x375f88:
        if (!g_inside_read) drop(c->x[0]);
        if (g_log && (off == 0x375bcc || off == 0x375dd0)) g_opened = rt_now_ns();
        return 0;
    default:
        return 0;
    }
}

/* 1.2.0 glue (B's map): MtxSoundManager = GameClass + 0x174d8 (GetSoundManager 0x3d6720): +8 sources (0x60 each: +0x20 position in frames, +0x30
 * the player object), +0x18 buffers (0x90 each; channel c uses buffer 2c + 1: +0x30 loop start, +0x40 total frames, +0x70 a pointer to its Ogg reader, checked 12-17: all of the song's Reads).
 * SoundCtrlClass (x0 of Update): +0x1f channel 0 is played in this Update, +0x24 its category, +0x30 its id, +0x54 the BGM id playing. */
static int bgm_hook(ctx_t *c, uint64_t off) {
    if (off != 0x41a190 && off != 0x375e6c) return 0;
    uint64_t app = rd64(IMG(0x465268)), gc = app ? rd64(app) : 0, mgr = gc ? gc + 0x174d8 : 0;
    uint64_t src = mgr ? rd64(mgr + 8) : 0, bufs = mgr ? rd64(mgr + 0x18) : 0, b1 = bufs ? bufs + 0x90 : 0;
    if (!src || !b1) return 0;
    if (off == 0x41a190) {
        uint64_t s = c->x[0];
        bgmres_tick_t t = {rd32(gc + 0x175f8) == 4, *(uint8_t *)(uintptr_t)(s + 0x1f), rd32(s + 0x24), rd32(s + 0x30), rd32(s + 0x54),
                           rd32(src + 0x20), rd32(b1 + 0x30), rd32(b1 + 0x40), audio_player_backlog(rd64(src + 0x30))};
        if (s) bgmres_tick(&t);
        return 0;
    }
    /* Read(reader, buf, offset, frames): the song's first Read after Play (the source's position is 0, the reader was just seeked to it) */
    uint64_t r = c->x[0];
    if (g_inside_read || r != rd64(b1 + 0x70) || rd32(src + 0x20) != 0 || rd32(r + 0x20) != 0) return 0;
    int32_t at = bgmres_take(rd32(b1 + 0x40));
    if (at > 0) {
        memcpy((void *)(uintptr_t)(src + 0x20), &at, 4);
        memcpy((void *)(uintptr_t)(r + 0x20), &at, 4);
        audio_player_fade_in(rd64(src + 0x30));
    }
    return 0;  /* the Read itself takes the usual path */
}
