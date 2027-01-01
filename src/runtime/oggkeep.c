/* oggkeep.h. A song's room is taken when it starts from 0 and filled by the game's own Reads. Of four the one that was of no use yet, or the least, makes room; the longest unused first. */
#include "oggkeep.h"

#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

typedef struct { oggkeep_song s; uint8_t *pcm; int32_t frames; uint32_t again, last; } kept_t;  /* again: how often it began from here; last: g_clock then */
static kept_t g_kept[OGGKEEP_SONGS];
static uint32_t g_clock;
static struct { oggkeep_song s; uint8_t *pcm; int next; struct { int32_t pos, n; } r[OGGKEEP_LAST]; } g_area;  /* pcm: OGGKEEP_LAST rooms of a second; r: what lies in each */
#define AREA_ROOM 44100
static atomic_flag g_lock = ATOMIC_FLAG_INIT;  /* held for a copy of a chunk at most */
static void lock(void) { while (atomic_flag_test_and_set_explicit(&g_lock, memory_order_acquire)) {} }
static void unlock(void) { atomic_flag_clear_explicit(&g_lock, memory_order_release); }

static int same(const oggkeep_song *a, const oggkeep_song *b) {
    return a->at == b->at && a->size == b->size && a->end == b->end && a->frame_bytes == b->frame_bytes;
}
static kept_t *find(const oggkeep_song *s) {
    for (int i = 0; i < OGGKEEP_SONGS; i++) if (g_kept[i].pcm && same(&g_kept[i].s, s)) return &g_kept[i];
    return NULL;
}
static int covers(const kept_t *k, int32_t pos, int32_t frames) { return k && pos >= 0 && frames > 0 && pos <= k->frames && frames <= k->frames - pos; }

/* the area's song from pos on, piece by piece; out NULL = only look. 1 = all of it is there */
static int area(const oggkeep_song *s, int32_t pos, int32_t frames, uint8_t *out) {
    if (!g_area.pcm || pos < 0 || frames < 1 || !same(&g_area.s, s)) return 0;
    while (frames > 0) {
        int i = 0;
        while (i < OGGKEEP_LAST && !(pos >= g_area.r[i].pos && pos - g_area.r[i].pos < g_area.r[i].n)) i++;
        if (i == OGGKEEP_LAST) return 0;
        const int32_t in = pos - g_area.r[i].pos, left = g_area.r[i].n - in, n = frames < left ? frames : left;
        if (out) { memcpy(out, g_area.pcm + ((size_t)i * AREA_ROOM + (size_t)in) * 4, (size_t)n * 4); out += (size_t)n * 4; }
        pos += n;
        frames -= n;
    }
    return 1;
}

int oggkeep_has(const oggkeep_song *s, int32_t pos, int32_t frames) {
    lock();
    const int r = covers(find(s), pos, frames) || area(s, pos, frames, NULL);
    unlock();
    return r;
}
int oggkeep_get(const oggkeep_song *s, int32_t pos, int32_t frames, uint8_t *out) {
    lock();
    kept_t *k = find(s);
    int r = covers(k, pos, frames);
    if (!r) r = area(s, pos, frames, NULL) && area(s, pos, frames, out);  /* (nothing written unless all of it is there) */
    else {
        memcpy(out, k->pcm + (size_t)pos * (size_t)s->frame_bytes, (size_t)frames * (size_t)s->frame_bytes);
        if (!pos) k->again++;
        k->last = ++g_clock;
    }
    unlock();
    return r;
}
void oggkeep_put(const oggkeep_song *s, int32_t pos, int32_t frames, const uint8_t *pcm) {
    if (pos < 0 || frames < 1 || pos >= OGGKEEP_FRAMES || s->frame_bytes != 4) return;
    lock();
    kept_t *k = find(s);
    if (!k && !pos) {
        k = &g_kept[0];
        for (int i = 1; i < OGGKEEP_SONGS && k->pcm; i++) {
            kept_t *o = &g_kept[i];
            if (!o->pcm || o->again < k->again || (o->again == k->again && o->last < k->last)) k = o;
        }
        uint8_t *room = k->pcm ? k->pcm : malloc((size_t)OGGKEEP_FRAMES * 4);
        *k = (kept_t){*s, room, 0, 0, ++g_clock};
    }
    if (k && k->pcm && pos == k->frames) {
        const int32_t n = frames < OGGKEEP_FRAMES - pos ? frames : OGGKEEP_FRAMES - pos;
        memcpy(k->pcm + (size_t)pos * 4, pcm, (size_t)n * 4);
        k->frames += n;
    }
    unlock();
}
void oggkeep_area(const oggkeep_song *s, int32_t pos, int32_t frames, const uint8_t *pcm) {
    if (pos < 0 || frames < 1 || frames > AREA_ROOM || s->frame_bytes != 4) return;
    lock();
    if (!same(&g_area.s, s)) { memset(g_area.r, 0, sizeof g_area.r); g_area.s = *s; g_area.next = 0; }
    if (!g_area.pcm) g_area.pcm = malloc((size_t)OGGKEEP_LAST * AREA_ROOM * 4);
    if (g_area.pcm && !area(s, pos, frames, NULL)) {
        const int i = g_area.next;
        g_area.next = (i + 1) % OGGKEEP_LAST;
        memcpy(g_area.pcm + (size_t)i * AREA_ROOM * 4, pcm, (size_t)frames * 4);
        g_area.r[i].pos = pos;
        g_area.r[i].n = frames;
    }
    unlock();
}
void oggkeep_forget(void) {
    uint8_t *old[OGGKEEP_SONGS], *last;
    lock();
    last = g_area.pcm;
    memset(&g_area, 0, sizeof g_area);
    for (int i = 0; i < OGGKEEP_SONGS; i++) { old[i] = g_kept[i].pcm; g_kept[i] = (kept_t){0}; }
    unlock();
    for (int i = 0; i < OGGKEEP_SONGS; i++) free(old[i]);
    free(last);
}
