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
 * Ticks only run while the game runs (not paused, not in the F1 menu); fast-forward runs more ticks, so the buffer keeps up.
 * FFD_NO_OGG_AHEAD=1 turns it off (the game's own path). */
#include "win32.h"  /* Windows: clock_gettime / CLOCK_MONOTONIC; before runtime.h */
#include "runtime.h"
#include "bgmresume.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>
static uint64_t rt_now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec; }

#define OV_PCM_SEEK 0x35f878
#define OV_READ 0x361938
#define SLICES 20 /* a chunk is decoded over 20 logic ticks (2/3 s at 30 Hz; the game asks every ~1 s) */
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
} ahead_t;

static ahead_t g_r[NREADERS];
static int g_off = -1;
static int g_inside_read;
static int g_log;  /* FFD_AUDIO_LOG: every Read (hit / game) and seek */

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
    if (a->p[0].n < frames && pos + a->p[0].n >= rd32(r + 0x8) && a->wrap_to >= 0) plan_part(r, &a->p[1], a->wrap_to, frames - a->p[0].n);
}

/* one logic tick: one slice of the first unfinished part of every reader */
static void tick(ctx_t *c) {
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
            continue;  /* the seek (~1 ms on the M4: page search + pre-roll) has the tick to itself; slices from the next one */
        }
        a->dec = k;
        size_t slice = (q->want / SLICES + (size_t)fb - 1) / (size_t)fb * (size_t)fb;
        size_t stop = q->have + slice < q->want ? q->have + slice : q->want;
        while (q->have < stop) {
            int64_t got = g_ov_read(c, r, q->buf + q->have, (int32_t)(stop - q->have));
            if (got < 1) { q->done = 1; break; }
            q->have += (size_t)got < stop - q->have ? (size_t)got : stop - q->have;
        }
    }
}

static int on_read(ctx_t *c) {
    uint64_t r = c->x[0];
    uint8_t *buf = (uint8_t *)(uintptr_t)c->x[1];
    int32_t off = (int32_t)c->x[2], frames = (int32_t)c->x[3];
    ahead_t *a = find(r);
    int32_t n, fb = rd32(r + 0x1c), pos0 = rd32(r + 0x20);
    part_t *q = a && a->next < 2 ? &a->p[a->next] : NULL;
    /* served only from a started part at this position and size whose rest, if any, the decoder can still go on with */
    int hit = q && q->started && buf && fb > 0 && read_clamp(r, pos0, frames, &n) && n == q->n && pos0 == q->start &&
              (q->have >= q->want || q->done || a->dec == a->next);
    if (g_log) rt_log("oggahead: Read %p pos %d frames %d: %s (part %d, ahead %zu of %zu bytes)\n", (void *)(uintptr_t)r, pos0, frames,
                    hit ? "hit" : "game", a ? a->next : -1, q ? q->have : 0, q ? q->want : 0);
    if (!hit) {  /* the game's own Read */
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
    if (!a) {
        for (int i = 0; i < NREADERS && !a; i++) if (!g_r[i].reader) a = &g_r[i];
        if (!a) return 1;  /* table full: the Read itself is done either way */
        take(a, r);
    }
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
    if (g_off < 0) { const char *e = getenv("FFD_NO_OGG_AHEAD"); g_off = e && *e && *e != '0'; if (g_off) rt_log("oggahead: off\n"); g_log = getenv("FFD_AUDIO_LOG") != NULL; }
    if (bgm_hook(c, off)) return 1;
    if (g_off) return 0;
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
