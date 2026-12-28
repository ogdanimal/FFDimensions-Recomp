/* mapseen.h. The file belongs to no slot number: an entry is found by a sum over the save's own bytes, so it still fits after slots change places, after a backup is
 * put back, or in the other version of the game. A save without an entry (an old one, one from another device) is no error: the page then goes by opened chests.
 *
 * mapseen.bin, numbers low byte first:
 *   "FFDM", version (2 bytes), number of entries (2)
 *   an entry: the save's sum (8), its age as a running number (4), number of words (2), 0 (2), then the words (4 each), rising:
 *             chapter << 24 | map / 8 << 8 | one bit for each of the 8 maps
 *   a sum over everything before it (8)
 * It may be cut off, damaged or from anywhere: read_file checks every number before using it. A file of a later version is neither used nor written over.
 *
 * It is written after the game's own save, on a thread of its own (saves.c saves_after), beside the old file and then swapped. Whatever goes
 * wrong here costs only this list: one line in the log, and the game's saves go on as ever */
#define _GNU_SOURCE
#include "win32.h"
#include "mapseen.h"
#include "mapnow.h"
#include "saves.h"
#include <errno.h>
#include <stdatomic.h>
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

enum { VERSION = 1, CHAPTERS = 20, MAPS = 10000, WORDS = 1024,  /* (the whole game has 514) */
       ENTRIES = 64, KEEP = 32,  /* at most, and after clearing out: more than the saves there can be (15 slots, two "where you were") */
       HEAD = 8, EHEAD = 16, SUM = 8, FILE_MAX = HEAD + ENTRIES * (EHEAD + 4 * WORDS) + SUM,
       SLOTS = 16, SLOT_AT = 0x80, STAND = 15 };  /* STAND: so many frames under the player's control in a row are "has been there" */
typedef struct { uint64_t key; uint32_t age; int n; uint32_t *w; int own; } entry;  /* own: the map's own save, made since the start */

static uint8_t g_now[CHAPTERS][MAPS / 8];  /* the party's own list */
static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;  /* for what follows: the thread that writes looks at it too */
static entry g_e[ENTRIES];
static int g_n, g_bad;                     /* g_bad: writes that failed in a row */
static uint32_t g_age;
static enum { UNREAD, READY, HANDS_OFF } g_file;  /* HANDS_OFF: a later version's, or it cannot be written: not in this session */
static atomic_int g_dirty;                 /* something to write */
static int g_stood;

static uint64_t sum(const uint8_t *b, size_t n) {
    uint64_t h = 14695981039346656037u;
    for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 1099511628211u;
    return h;
}
static uint32_t rd(const uint8_t *p, int n) { uint32_t v = 0; for (int i = n; i--;) v = v << 8 | p[i]; return v; }
static uint64_t rd8(const uint8_t *p) { return (uint64_t)rd(p + 4, 4) << 32 | rd(p, 4); }
static uint8_t *wr(uint8_t *p, uint64_t v, int n) { for (int i = 0; i < n; i++, v >>= 8) *p++ = (uint8_t)v; return p; }

/* ---- the file */
static void drop_all(void) { while (g_n) free(g_e[--g_n].w); }
static int read_bytes(const uint8_t *b, size_t n) {  /* 1 = taken, 0 = damaged, -1 = of a later version */
    if (n < HEAD + SUM || memcmp(b, "FFDM", 4)) return 0;
    if (rd(b + 4, 2) > VERSION) return -1;
    const int count = (int)rd(b + 6, 2);
    if (rd(b + 4, 2) != VERSION || count > ENTRIES || n > FILE_MAX || rd8(b + n - SUM) != sum(b, n - SUM)) return 0;
    size_t at = HEAD;
    const size_t end = n - SUM;
    for (int i = 0; i < count; i++) {
        if (end - at < EHEAD) return 0;
        const int words = (int)rd(b + at + 12, 2);
        if (words > WORDS || end - at - EHEAD < 4u * (size_t)words) return 0;
        uint32_t *w = malloc(4u * (size_t)words + 1);
        if (!w) return 0;
        g_e[g_n++] = (entry){rd8(b + at), rd(b + at + 8, 4), words, w, 0};  /* (drop_all frees it, also after an error below) */
        at += EHEAD;
        for (int k = 0; k < words; k++, at += 4) {
            w[k] = rd(b + at, 4);
            if (w[k] >> 24 >= CHAPTERS || (w[k] >> 8 & 0xffff) >= MAPS / 8 || !(w[k] & 0xff) || (k && w[k] >> 8 <= w[k - 1] >> 8)) return 0;
        }
        if (g_e[i].age > g_age) g_age = g_e[i].age;
    }
    return at == end;
}
static void read_file(void) {  /* once; g_m is held */
    if (g_file != UNREAD) return;
    char p[1100];
    g_file = HANDS_OFF;
    if (!saves_path(p, sizeof p, "mapseen.bin")) { rt_log("map page: no save folder: visited maps are not kept\n"); return; }
    g_file = READY;
    FILE *f = fopen(p, "rb");
    if (!f) {
        if (errno == ENOENT) return;
        g_file = HANDS_OFF;  /* it is there: an empty list must not take its place */
        rt_log("map page: mapseen.bin cannot be opened (%s): it is left alone, visited maps are not kept\n", strerror(errno));
        return;
    }
    uint8_t *b = malloc(FILE_MAX + 1);
    const size_t n = b ? fread(b, 1, FILE_MAX + 1, f) : 0;
    const int broken = !b || ferror(f), ok = broken ? 0 : read_bytes(b, n);
    fclose(f);
    free(b);
    if (ok == 1) return;
    drop_all();
    g_age = 0;
    if (broken || ok < 0) g_file = HANDS_OFF;
    rt_log("map page: mapseen.bin %s\n", broken ? "cannot be read: it is left alone, visited maps are not kept" : ok < 0 ?
           "is of a later version of the program: it is left alone, visited maps are not kept" : "is damaged: ignored, a new one is begun");
}

/* ---- which go when there are too many. On the game's thread: no save of the game is being written then */
static int in_use(uint64_t *key) {  /* the sums of the saves that are there; -1 = nobody can say */
    static const char *const name[2] = {"save.bin", "place.bin"};
    static uint8_t b[MAPSEEN_SAVE];
    int n = 0;
    saves_idle_game();
    for (int i = 0; i < 2; i++) {
        char p[1100];
        saves_path(p, sizeof p, name[i]);
        FILE *f = fopen(p, "rb");
        if (!f) { if (i && errno == ENOENT) continue; return -1; }
        int bad = fseek(f, SLOT_AT, SEEK_SET) != 0;
        for (int s = 0; s < SLOTS && !bad; s++) {
            if (fread(b, 1, sizeof b, f) != sizeof b) bad = 1;
            else if (b[0]) key[n++] = sum(b, sizeof b);
        }
        fclose(f);
        if (bad) return -1;
    }
    return n;
}
static int older(const void *a, const void *b) { const uint32_t x = ((const entry *)a)->age, y = ((const entry *)b)->age; return (x > y) - (x < y); }
static void clear_out(void) {  /* the oldest go, but none whose save is still there. g_m is held */
    static uint64_t key[2 * SLOTS];
    int keep = 0, gone = g_n - KEEP, used = 0, owns = 0;
    for (int i = 0; i < g_n; i++) owns += g_e[i].own;
    /* the map's own save takes one place in the file: of those made since the start only the last can be there (one more, should that one not be written).
     * So nothing is read, as long as there are such: once after a start with a file that is nearly full, then not again */
    const int own = owns > 2;
    if (!own && (used = in_use(key)) < 0) return;
    qsort(g_e, (size_t)g_n, sizeof g_e[0], older);
    for (int i = 0; i < g_n; i++) {
        int stays = own && (!g_e[i].own || owns <= 2);
        for (int k = 0; k < used; k++) stays |= key[k] == g_e[i].key;
        owns -= g_e[i].own;
        if (!stays && gone > 0) { gone--; free(g_e[i].w); }
        else g_e[keep++] = g_e[i];
    }
    g_n = keep;
}

/* ---- writing (on a thread of saves.c, or on the game's where there is none) */
static void write_file(void) {
    uint8_t *b, *p = NULL;
    size_t n = HEAD + SUM;
    pthread_mutex_lock(&g_m);
    for (int i = 0; i < g_n; i++) n += EHEAD + 4u * (size_t)g_e[i].n;
    if ((p = b = malloc(n))) {
        memcpy(p, "FFDM", 4);
        p = wr(wr(p + 4, VERSION, 2), (uint64_t)g_n, 2);
        for (int i = 0; i < g_n; i++) {
            p = wr(wr(wr(wr(p, g_e[i].key, 8), g_e[i].age, 4), (uint64_t)g_e[i].n, 2), 0, 2);
            for (int k = 0; k < g_e[i].n; k++) p = wr(p, g_e[i].w[k], 4);
        }
        p = wr(p, sum(b, (size_t)(p - b)), 8);
    }
    pthread_mutex_unlock(&g_m);
    int err = ENOMEM;
    if (b) {
        char path[1100];
        struct stat st;
        /* (Windows tries for half a second to swap a file it may not touch) */
        err = saves_path(path, sizeof path, "mapseen.bin") && stat(path, &st) == 0 && access(path, 2 /* W_OK */) != 0 ? EACCES : saves_put("mapseen.bin", b, n);
        free(b);
    }
    pthread_mutex_lock(&g_m);
    if (!err) g_bad = 0;
    else {
        if (++g_bad == 1) rt_log("map page: mapseen.bin could not be written (%s); the game's save is not touched by this\n", strerror(err));
        if (g_bad == 3) { g_file = HANDS_OFF; rt_log("map page: mapseen.bin: no more tries until the next start\n"); }
    }
    pthread_mutex_unlock(&g_m);
}

/* ---- the game's side */
void mapseen_new(void) { memset(g_now, 0, sizeof g_now); g_stood = 0; }
static unsigned g_loads;
unsigned mapseen_loads(void) { return g_loads; }
void mapseen_loaded(const uint8_t *save) {
    g_loads++;
    const uint64_t key = sum(save, MAPSEEN_SAVE);
    int maps = -1;
    mapseen_new();
    pthread_mutex_lock(&g_m);
    read_file();
    for (int i = 0; i < g_n; i++) if (g_e[i].key == key) {
        maps = 0;
        for (int k = 0; k < g_e[i].n; k++) {
            const uint32_t w = g_e[i].w[k];
            g_now[w >> 24][w >> 8 & 0xffff] |= (uint8_t)w;
            for (int j = 0; j < 8; j++) maps += w >> j & 1;
        }
    }
    pthread_mutex_unlock(&g_m);
    if (maps < 0) rt_log("map page: this save has no list of visited maps: opened chests tell\n");
    else rt_log("map page: %d visited maps come with this save\n", maps);
}
static void hand_over(void) { if (atomic_exchange(&g_dirty, 0)) saves_after(write_file); }
void mapseen_saved(const void *save, size_t n, int by_map) {
    static uint32_t w[WORDS];
    if (n < MAPSEEN_SAVE) return;
    const uint64_t key = sum(save, MAPSEEN_SAVE);
    int words = 0;
    for (uint32_t c = 0; c < CHAPTERS; c++) for (uint32_t i = 0; i < MAPS / 8; i++) if (g_now[c][i] && words < WORDS) w[words++] = c << 24 | i << 8 | g_now[c][i];
    uint32_t *own = malloc(4u * (size_t)words + 1);
    if (!own) return;
    memcpy(own, w, 4u * (size_t)words);
    pthread_mutex_lock(&g_m);
    read_file();
    int i = 0;
    while (i < g_n && g_e[i].key != key) i++;
    if (g_file == READY && i == ENTRIES) { clear_out(); i = g_n; }
    if (g_file != READY || i == ENTRIES) free(own);  /* (full, and nobody can say which can go) */
    else {
        if (i == g_n) g_n++;
        else { free(g_e[i].w); by_map &= g_e[i].own; }  /* (the same bytes are in a slot too) */
        g_e[i] = (entry){key, ++g_age, words, own, by_map};
        atomic_store(&g_dirty, 1);
        saves_last_hook = hand_over;  /* the program ends or pauses before the next frame */
    }
    pthread_mutex_unlock(&g_m);
}
int mapseen_was(int c, int m) { return c >= 0 && c < CHAPTERS && m >= 0 && m < MAPS && (g_now[c][m / 8] >> (m % 8) & 1); }
void mapseen_tick(void) {
    mapnow_t o;
    hand_over();  /* (the frame after the game's save) */
    if (!mapnow_get(&o) || o.scen < 0 || o.scen >= CHAPTERS || o.map < 0 || o.map >= MAPS || mapseen_was(o.scen, o.map)) { g_stood = 0; return; }
    if (++g_stood < STAND) return;
    g_stood = 0;
    g_now[o.scen][o.map / 8] |= (uint8_t)(1 << o.map % 8);
}
