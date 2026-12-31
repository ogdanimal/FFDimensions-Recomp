/* bstseen.h. bestiary.bin, numbers low byte first:
 *   "FFDB", version (2 bytes), number of monsters (2), number of words with maps (2), 0 (2)
 *   a monster: its number (2), bits BS_* (1), 0 (1), when it was met last (4), rising by number
 *   a word: chapter << 24 | map / 8 << 8 | one bit for each of the 8 maps, rising (as in mapseen.c)
 *   a sum over everything before it (8)
 * It may be cut off, damaged or from anywhere: every number is checked before it is used. A file of a later version is neither used nor written over. As with
 * mapseen.bin, whatever goes wrong here costs only this list */
#define _GNU_SOURCE
#include "win32.h"
#include "bstseen.h"
#include "saves.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <io.h>
#else
#include <pthread.h>
#include <unistd.h>
#endif

enum { VERSION = 1, CHAPTERS = 20, MAPS = 10000, WORDS = 1024, HEAD = 12, SUM = 8, FILE_MAX = HEAD + 8 * BS_RECS + 4 * WORDS + SUM };
#define FILE_NAME "bestiary.bin"
#define FILE_OLD "bestiary-old.bin"
#define FILE_OLD_DAMAGED "bestiary-old-damaged.bin"

typedef struct { uint8_t bits[BS_RECS], maps[CHAPTERS][MAPS / 8]; uint32_t when[BS_RECS], last; } list;
static list g;
static unsigned g_change = 1;
static int g_dirty;
static enum { UNREAD, READY, HANDS_OFF } g_file;  /* HANDS_OFF: it is a later version's, or it cannot be read or written: the list lives until the program ends */
static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;  /* for what follows: the thread that writes */
static uint8_t *g_out;
static size_t g_nout;
static int g_bad, g_stop;  /* g_bad: writes that failed in a row */

static uint64_t sum(const uint8_t *b, size_t n) { uint64_t h = 14695981039346656037u; for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 1099511628211u; return h; }
static uint32_t rd(const uint8_t *p, int n) { uint32_t v = 0; for (int i = n; i--;) v = v << 8 | p[i]; return v; }
static uint8_t *wr(uint8_t *p, uint64_t v, int n) { for (int i = 0; i < n; i++, v >>= 8) *p++ = (uint8_t)v; return p; }

static int read_bytes(list *o, const uint8_t *b, size_t n) {  /* 1 = taken, 0 = damaged, -1 = of a later version */
    if (n < HEAD + SUM || memcmp(b, "FFDB", 4)) return 0;
    if (rd(b + 4, 2) > VERSION) return -1;
    const uint32_t recs = rd(b + 6, 2), words = rd(b + 8, 2);
    if (rd(b + 4, 2) != VERSION || recs > BS_RECS || words > WORDS || n != HEAD + 8 * (size_t)recs + 4 * (size_t)words + SUM) return 0;
    if (((uint64_t)rd(b + n - 4, 4) << 32 | rd(b + n - 8, 4)) != sum(b, n - SUM)) return 0;
    const uint8_t *p = b + HEAD;
    for (uint32_t i = 0; i < recs; i++, p += 8) {
        const uint32_t rec = rd(p, 2), when = rd(p + 4, 4);
        if (rec >= BS_RECS || (i && rec <= rd(p - 8, 2)) || !(p[2] & BS_MET) || p[2] > 7 || !when || when == ~0u) return 0;
        o->bits[rec] = p[2]; o->when[rec] = when;
        if (when > o->last) o->last = when;
    }
    for (uint32_t i = 0; i < words; i++, p += 4) {
        const uint32_t w = rd(p, 4);
        if (w >> 24 >= CHAPTERS || (w >> 8 & 0xffff) >= MAPS / 8 || !(w & 0xff) || (i && w >> 8 <= rd(p - 4, 4) >> 8)) return 0;
        o->maps[w >> 24][w >> 8 & 0xffff] = (uint8_t)w;
    }
    return 1;
}
static void join(list *older, const list *l) {  /* what l has met comes after all that the older one has */
    older->last += l->last;
    for (int i = 0; i < BS_RECS; i++) { older->bits[i] |= l->bits[i]; if (l->when[i]) older->when[i] = older->last - l->last + l->when[i]; }
    for (int c = 0; c < CHAPTERS; c++) for (int i = 0; i < MAPS / 8; i++) older->maps[c][i] |= l->maps[c][i];
}
static void ready(void) {  /* reads the file, once there is a save folder */
    static list in;
    char p[1100];
    if (g_file != UNREAD || !saves_path(p, sizeof p, FILE_NAME)) return;
    g_file = READY;
    g_change++;
    memset(&in, 0, sizeof in);
    FILE *f = fopen(p, "rb");
    if (!f) {
        if (errno == ENOENT) return;
        g_file = HANDS_OFF;  /* it is there: an empty list must not take its place */
        rt_log("bestiary: %s cannot be opened (%s): it is left alone, nothing is kept\n", FILE_NAME, strerror(errno));
        return;
    }
    uint8_t *b = malloc(FILE_MAX + 1);
    const size_t n = b ? fread(b, 1, FILE_MAX + 1, f) : 0;
    const int broken = !b || ferror(f), ok = broken ? 0 : read_bytes(&in, b, n);
    fclose(f);
    if (ok == 1) {  /* (what was noted before there was a folder stays) */
        join(&in, &g);
        g = in;
        int met = 0;
        for (int i = 0; i < BS_RECS; i++) met += g.bits[i] & BS_MET;
        rt_log("bestiary: %d monsters met so far\n", met);
    } else if (broken || ok < 0) {
        g_file = HANDS_OFF;
        rt_log("bestiary: %s %s: it is left alone, nothing is kept\n", FILE_NAME, broken ? "cannot be read" : "is of a later version of the program");
    } else {  /* one more chance for somebody who can repair it */
        rt_log("bestiary: %s is damaged: a new one is begun, the damaged one stays as bestiary-damaged.bin\n", FILE_NAME);
        if (n <= FILE_MAX) saves_put("bestiary-damaged.bin", b, n);
    }
    free(b);
}
static uint8_t *bytes_of(const list *o, size_t *n) {
    uint8_t *b = malloc(FILE_MAX), *p = b;
    uint32_t recs = 0, words = 0;
    if (!b) return NULL;
    p += HEAD;
    for (uint32_t i = 0; i < BS_RECS; i++) if (o->bits[i] & BS_MET) { p = wr(wr(wr(wr(p, i, 2), o->bits[i], 1), 0, 1), o->when[i], 4); recs++; }
    for (uint32_t c = 0; c < CHAPTERS; c++) for (uint32_t i = 0; i < MAPS / 8; i++) if (o->maps[c][i] && words < WORDS) { p = wr(p, c << 24 | i << 8 | o->maps[c][i], 4); words++; }
    memcpy(b, "FFDB", 4);
    wr(wr(wr(wr(b + 4, VERSION, 2), recs, 2), words, 2), 0, 2);
    p = wr(p, sum(b, (size_t)(p - b)), 8);
    *n = (size_t)(p - b);
    return b;
}
static int put(const char *name, const uint8_t *b, size_t n) {
    char path[1100];
    struct stat st;
    /* (Windows tries for half a second to swap a file it may not touch) */
    return saves_path(path, sizeof path, name) && stat(path, &st) == 0 && access(path, 2 /* W_OK */) != 0 ? EACCES : saves_put(name, b, n);
}
static void write_file(void) {  /* on a thread of saves.c, or on the game's where there is none */
    pthread_mutex_lock(&g_m);
    uint8_t *b = g_out;
    const size_t n = g_nout;
    g_out = NULL;
    pthread_mutex_unlock(&g_m);
    if (!b) return;
    const int err = put(FILE_NAME, b, n);
    free(b);
    pthread_mutex_lock(&g_m);
    if (!err) g_bad = 0;
    else {
        if (++g_bad == 1) rt_log("bestiary: %s could not be written (%s); the game's save is not touched by this\n", FILE_NAME, strerror(err));
        if (g_bad == 3) { g_stop = 1; rt_log("bestiary: %s: no more tries until the next start\n", FILE_NAME); }
    }
    pthread_mutex_unlock(&g_m);
}

int bs_note(int rec, int bits) {
    ready();
    if (rec < 1 || rec >= BS_RECS) return 0;
    const int was = g.bits[rec], now = was | (bits & (BS_MET | BS_BEATEN | BS_LOOKED));
    if (!(now & BS_MET)) return 0;
    if (bits & BS_MET) g.when[rec] = ++g.last;  /* (alone no reason to write: it goes along with the next news) */
    if (now == was) return 0;
    g.bits[rec] = (uint8_t)now;
    g_dirty = 1; g_change++;
    return !(was & BS_MET);
}
int bs_bits(int rec) { ready(); return rec >= 0 && rec < BS_RECS ? g.bits[rec] : 0; }
uint32_t bs_when(int rec) { ready(); return rec >= 0 && rec < BS_RECS ? g.when[rec] : 0; }
int bs_visited(int c, int m) { ready(); return c >= 0 && c < CHAPTERS && m >= 0 && m < MAPS && (g.maps[c][m / 8] >> m % 8 & 1); }
void bs_visit(int c, int m) {
    if (c < 0 || c >= CHAPTERS || m < 0 || m >= MAPS || bs_visited(c, m)) return;
    g.maps[c][m / 8] |= (uint8_t)(1 << m % 8);
    g_dirty = 1; g_change++;
}
unsigned bs_change(void) { ready(); return g_change; }
void bs_commit(void) {
    ready();
    if (!g_dirty || g_file != READY) return;
    size_t n;
    uint8_t *b = bytes_of(&g, &n);
    if (!b) return;
    pthread_mutex_lock(&g_m);
    const int stop = g_stop;
    free(g_out);
    g_out = stop ? NULL : b; g_nout = n;
    pthread_mutex_unlock(&g_m);
    g_dirty = 0;
    if (stop) free(b); else saves_after(write_file);
}
static int read_old(list *o, int keep) {  /* what a reset put aside: 1 = o is filled (empty when there is no file), 0 = it must not be touched. keep: a damaged one goes to a name of its own */
    char p[1100];
    memset(o, 0, sizeof *o);
    if (!saves_path(p, sizeof p, FILE_OLD)) return 0;
    FILE *f = fopen(p, "rb");
    if (!f) return errno == ENOENT;
    uint8_t *b = malloc(FILE_MAX + 1);
    const size_t n = b ? fread(b, 1, FILE_MAX + 1, f) : 0;
    const int broken = !b || ferror(f), ok = broken ? -1 : read_bytes(o, b, n);
    fclose(f);
    int fine = ok >= 0;
    if (ok < 0 && keep) rt_log("bestiary: %s %s: it is left alone\n", FILE_OLD, broken ? "cannot be read" : "is of a later version of the program");
    if (!ok) {
        memset(o, 0, sizeof *o);
        if (keep) {
            rt_log("bestiary: %s is damaged: it stays as %s\n", FILE_OLD, FILE_OLD_DAMAGED);
            if (n <= FILE_MAX) fine = !saves_put(FILE_OLD_DAMAGED, b, n);
        }
    }
    free(b);
    return fine;
}
int bs_reset(void) {
    static const list empty;
    static list old;
    int any = 0, err;
    size_t n;
    ready();
    if (g_file != READY) return 0;
    for (int i = 0; i < BS_RECS; i++) any |= g.bits[i];
    if (!any) return 1;  /* (a second press must not put an empty list over the old one) */
    saves_idle(0);
    if (!read_old(&old, 1)) return 0;
    join(&old, &g);
    uint8_t *b = bytes_of(&old, &n);
    if (!b) return 0;
    err = put(FILE_OLD, b, n);
    free(b);
    if (!err) {
        err = (b = bytes_of(&empty, &n)) ? put(FILE_NAME, b, n) : ENOMEM;
        free(b);
    }
    if (err) { rt_log("bestiary: not emptied (%s)\n", strerror(err)); return 0; }
    g = empty;
    g_dirty = 0; g_change++;
    rt_log("bestiary: emptied, the old list stays in %s\n", FILE_OLD);
    return 1;
}
static int more(const list *o) {  /* o has something that the list in use hasn't */
    for (int i = 0; i < BS_RECS; i++) if (o->bits[i] & ~g.bits[i]) return 1;
    for (int c = 0; c < CHAPTERS; c++) for (int i = 0; i < MAPS / 8; i++) if (o->maps[c][i] & ~g.maps[c][i]) return 1;
    return 0;
}
int bs_aside(void) {
    static list old;
    ready();
    if (g_file != READY) return 0;
    saves_idle(0);
    return read_old(&old, 0) && more(&old);
}
int bs_undo(void) {
    static list old;
    size_t n;
    ready();
    if (g_file != READY) return 0;
    saves_idle(0);
    if (!read_old(&old, 1)) return 0;
    if (!more(&old)) return 1;
    join(&old, &g);
    uint8_t *b = bytes_of(&old, &n);
    const int err = b ? put(FILE_NAME, b, n) : ENOMEM;
    free(b);
    if (err) { rt_log("bestiary: the old list did not come back (%s)\n", strerror(err)); return 0; }
    g = old;
    g_dirty = 0; g_change++;
    rt_log("bestiary: the old list is back\n");
    return 1;
}
