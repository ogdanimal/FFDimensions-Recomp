/* bstcount.h. bestiary-count.bin, numbers low byte first:
 *   "FFDC", version (2 bytes), number of monsters (2)
 *   a monster: its number (2), how often beaten (2), the same for what a reset put aside (2), bits (1): 1 marked by hand, 2 marked and put aside; 0 (1); rising by number
 *   a sum over everything before it (8)
 * As with bestiary.bin every number is checked before it is used, a file of a later version is neither used nor written over, and whatever goes wrong here costs
 * only this list */
#define _GNU_SOURCE
#include "win32.h"
#include "bstcount.h"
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

enum { VERSION = 1, HEAD = 8, REC = 8, SUM = 8, FILE_MAX = HEAD + REC * BS_RECS + SUM, MARK = 1, MARK_ASIDE = 2 };
#define FILE_NAME "bestiary-count.bin"
#define FILE_DAMAGED "bestiary-count-damaged.bin"

typedef struct { uint16_t n, aside; uint8_t bits; } one;
typedef struct { one of[BS_RECS]; } list;
static list g;
static unsigned g_change = 1;
static int g_dirty;
static enum { UNREAD, READY, HANDS_OFF } g_file;  /* as in bstseen.c */
static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;  /* for what follows: the thread that writes */
static uint8_t *g_out;
static size_t g_nout;
static int g_bad, g_stop;  /* g_bad: writes that failed in a row */

static uint64_t sum(const uint8_t *b, size_t n) { uint64_t h = 14695981039346656037u; for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 1099511628211u; return h; }
static uint32_t rd(const uint8_t *p, int n) { uint32_t v = 0; for (int i = n; i--;) v = v << 8 | p[i]; return v; }
static uint8_t *wr(uint8_t *p, uint64_t v, int n) { for (int i = 0; i < n; i++, v >>= 8) *p++ = (uint8_t)v; return p; }
static uint16_t both(int a, int b) { return (uint16_t)(a + b > BC_MOST ? BC_MOST : a + b); }

static int read_bytes(list *o, const uint8_t *b, size_t n) {  /* 1 = taken, 0 = damaged, -1 = of a later version */
    if (n < HEAD + SUM || memcmp(b, "FFDC", 4)) return 0;
    if (rd(b + 4, 2) > VERSION) return -1;
    const uint32_t recs = rd(b + 6, 2);
    if (rd(b + 4, 2) != VERSION || recs > BS_RECS || n != HEAD + REC * (size_t)recs + SUM) return 0;
    if (((uint64_t)rd(b + n - 4, 4) << 32 | rd(b + n - 8, 4)) != sum(b, n - SUM)) return 0;
    const uint8_t *p = b + HEAD;
    for (uint32_t i = 0; i < recs; i++, p += REC) {
        const uint32_t rec = rd(p, 2), k = rd(p + 2, 2), aside = rd(p + 4, 2);
        if (!rec || rec >= BS_RECS || (i && rec <= rd(p - REC, 2)) || k > BC_MOST || aside > BC_MOST || p[6] > 3 || p[7] || !(k | aside | p[6])) return 0;
        o->of[rec] = (one){(uint16_t)k, (uint16_t)aside, p[6]};
    }
    return 1;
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
        rt_log("bestiary: %s cannot be opened (%s): it is left alone, no count is kept\n", FILE_NAME, strerror(errno));
        return;
    }
    uint8_t *b = malloc(FILE_MAX + 1);
    const size_t n = b ? fread(b, 1, FILE_MAX + 1, f) : 0;
    const int broken = !b || ferror(f), ok = broken ? 0 : read_bytes(&in, b, n);
    fclose(f);
    if (ok == 1) {  /* (what was counted before there was a folder is added) */
        for (int i = 0; i < BS_RECS; i++) { in.of[i].n = both(in.of[i].n, g.of[i].n); in.of[i].bits |= g.of[i].bits; }
        g = in;
    } else if (broken || ok < 0) {
        g_file = HANDS_OFF;
        rt_log("bestiary: %s %s: it is left alone, no count is kept\n", FILE_NAME, broken ? "cannot be read" : "is of a later version of the program");
    } else {
        rt_log("bestiary: %s is damaged: a new one is begun, the damaged one stays as %s\n", FILE_NAME, FILE_DAMAGED);
        if (n <= FILE_MAX) saves_put(FILE_DAMAGED, b, n);
    }
    free(b);
}
static uint8_t *bytes_of(const list *o, size_t *n) {
    uint8_t *b = malloc(FILE_MAX), *p = b;
    uint32_t recs = 0;
    if (!b) return NULL;
    p += HEAD;
    for (uint32_t i = 1; i < BS_RECS; i++) {
        const one *x = &o->of[i];
        if (x->n | x->aside | x->bits) { p = wr(wr(wr(wr(wr(p, i, 2), x->n, 2), x->aside, 2), x->bits, 1), 0, 1); recs++; }
    }
    memcpy(b, "FFDC", 4);
    wr(wr(b + 4, VERSION, 2), recs, 2);
    p = wr(p, sum(b, (size_t)(p - b)), 8);
    *n = (size_t)(p - b);
    return b;
}
static int put(const uint8_t *b, size_t n) {
    char path[1100];
    struct stat st;
    return saves_path(path, sizeof path, FILE_NAME) && stat(path, &st) == 0 && access(path, 2 /* W_OK */) != 0 ? EACCES : saves_put(FILE_NAME, b, n);  /* (as in bstseen.c) */
}
static void write_file(void) {  /* on a thread of saves.c, or on the game's where there is none */
    pthread_mutex_lock(&g_m);
    uint8_t *b = g_out;
    const size_t n = g_nout;
    g_out = NULL;
    pthread_mutex_unlock(&g_m);
    if (!b) return;
    const int err = put(b, n);
    free(b);
    pthread_mutex_lock(&g_m);
    if (!err) g_bad = 0;
    else {
        if (++g_bad == 1) rt_log("bestiary: %s could not be written (%s); the game's save is not touched by this\n", FILE_NAME, strerror(err));
        if (g_bad == 3) { g_stop = 1; rt_log("bestiary: %s: no more tries until the next start\n", FILE_NAME); }
    }
    pthread_mutex_unlock(&g_m);
}

static int known(int rec) { ready(); return rec > 0 && rec < BS_RECS; }
int bc_count(int rec) { return known(rec) ? g.of[rec].n : 0; }
int bc_marked(int rec) { return known(rec) && g.of[rec].bits & MARK; }
void bc_add(int rec, int n) {
    if (!known(rec) || n <= 0 || g.of[rec].n == BC_MOST) return;
    g.of[rec].n = both(g.of[rec].n, n < BC_MOST ? n : BC_MOST);
    g_dirty = 1; g_change++;
}
void bc_mark(int rec, int on) {
    if (!known(rec) || bc_marked(rec) == !!on) return;
    g.of[rec].bits ^= MARK;
    g_dirty = 1; g_change++;
}
unsigned bc_change(void) { ready(); return g_change; }
void bc_commit(void) {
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
static int is_there(int now) {
    ready();
    for (int i = 0; i < BS_RECS; i++) if (now ? g.of[i].n || g.of[i].bits & MARK : g.of[i].aside || g.of[i].bits & MARK_ASIDE) return 1;
    return 0;
}
int bc_any(void) { return is_there(1); }
int bc_aside(void) { return is_there(0); }
static int change_all(const list *to, const char *what) {  /* the file first, then the list in use */
    size_t n;
    saves_idle(0);
    uint8_t *b = bytes_of(to, &n);
    const int err = b ? put(b, n) : ENOMEM;
    free(b);
    if (err) { rt_log("bestiary: the counts: %s did not work (%s)\n", what, strerror(err)); return 0; }
    g = *to;
    g_dirty = 0; g_change++;
    return 1;
}
int bc_reset(void) {
    static list to;
    if (!bc_any()) return 1;
    if (g_file != READY) return 0;
    for (int i = 0; i < BS_RECS; i++) {
        const one *x = &g.of[i];
        to.of[i] = (one){0, both(x->n, x->aside), x->bits ? MARK_ASIDE : 0};
    }
    return change_all(&to, "reset");
}
int bc_undo(void) {
    static list to;
    if (!bc_aside()) return 1;
    if (g_file != READY) return 0;
    for (int i = 0; i < BS_RECS; i++) {
        const one *x = &g.of[i];
        to.of[i] = (one){both(x->n, x->aside), 0, x->bits ? MARK : 0};
    }
    return change_all(&to, "undo");
}

/* ---- the end of a battle. What falls and is paid for counts (the game asks for the reward once for each: BattleClass::DeadBtlCharacter), unless the battle is lost.
 * The ones below are never paid for although the party has won: the battle's script takes them away or ends the fight itself. Found by reading all scripts of the
 * game's battles (the same in both versions) */
enum { SCRIPT = 1, WON = 2 };
static const struct { uint16_t rec, formation; uint8_t below, ends; } k_unpaid[] = {  /* formation 0 = any; below: only with less than so many % of its HP; ends: how the battle must end */
    {576, 0, 0, SCRIPT}, {641, 0, 0, SCRIPT}, {578, 0, 0, SCRIPT}, {238, 0, 0, SCRIPT}, {132, 115, 0, SCRIPT}, {48, 0, 30, SCRIPT | WON}, {293, 0, 0, WON}, {298, 0, 0, WON}, {447, 0, 0, WON}, {58, 159, 0, WON},
};
static int counted(const bc_row *r, int n, int i) {  /* the entry of row i has something already */
    for (int k = 0; k < n; k++) if (r[k].add && (r[k].rec == r[i].rec || (r[i].entry >= 0 && r[k].entry == r[i].entry))) return 1;
    return 0;
}
int bc_battle(bc_row *r, int n, unsigned result, int formation) {
    int all = 0;
    for (int i = 0; i < n; i++) r[i].add = 0;
    if (result & BC_LOST) return 0;
    for (int i = 0; i < n; i++) if (r[i].fell > 0 && !(r[i].boss && counted(r, n, i))) r[i].add = r[i].boss ? 1 : r[i].fell;  /* a boss: once a battle for its entry, however many forms it has */
    const int end = result & BC_WON ? WON : result & BC_FLED ? 0 : SCRIPT;
    for (int i = 0; i < n; i++) for (size_t k = 0; k < sizeof k_unpaid / sizeof *k_unpaid; k++) {
        if (k_unpaid[k].rec != r[i].rec || !(k_unpaid[k].ends & end) || (k_unpaid[k].formation && k_unpaid[k].formation != formation)) continue;
        if (k_unpaid[k].below && (r[i].full <= 0 || (int64_t)r[i].hp * 100 >= (int64_t)r[i].full * k_unpaid[k].below)) continue;
        if (!counted(r, n, i)) r[i].add = 1;
    }
    for (int i = 0; i < n; i++) all += r[i].add;
    return all;
}
