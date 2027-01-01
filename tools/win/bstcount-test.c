/* Test of the counts of beaten monsters (src/runtime/bstcount.c), no game data: the file, reset and undo, and which monsters count at the end of a battle. As bstseen-test.c.
 * tools/ci/host-checks.sh runs it.
 *   cc -O1 -Wall -Werror -o bstcount-test tools/win/bstcount-test.c && ./bstcount-test [NEW FOLDER]        (with -fsanitize=address,undefined: no report) */
#define _GNU_SOURCE
#include "../../src/runtime/win32.h"
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#endif
#include "../../src/runtime/bstcount.c"

static char g_dir[900], g_log[4000];
static int g_folder = 1, g_fail, g_puts, g_fails;
void rt_log(const char *fmt, ...) { va_list ap; va_start(ap, fmt); const size_t n = strlen(g_log); vsnprintf(g_log + n, sizeof g_log - n, fmt, ap); va_end(ap); }
int saves_path(char *out, size_t n, const char *name) { snprintf(out, n, "%s/%s", g_dir, name); return g_folder; }
int saves_put(const char *name, const void *b, size_t n) {
    char p[1100];
    g_puts++;
    if (g_fail && !--g_fail) return ENOSPC;
    saves_path(p, sizeof p, name);
    FILE *f = fopen(p, "wb");
    if (!f) return errno;
    const int ok = fwrite(b, 1, n, f) == n;
    return fclose(f) || !ok ? EIO : 0;
}
void saves_after(void (*job)(void)) { job(); }
void saves_idle(int ms) { (void)ms; }

static void check(int ok, const char *what) { printf("%s %s\n", ok ? "PASS" : "FAIL", what); if (!ok) g_fails++; }
static uint8_t t_b[1 << 16];
static long get(const char *name) { char p[1100]; saves_path(p, sizeof p, name); FILE *f = fopen(p, "rb"); if (!f) return -1; const long n = (long)fread(t_b, 1, sizeof t_b, f); fclose(f); return n; }
static void gone(const char *name) { char p[1100]; saves_path(p, sizeof p, name); remove(p); }
static void again(void) { memset(&g, 0, sizeof g); g_file = UNREAD; g_dirty = g_bad = g_stop = g_fail = g_puts = 0; g_folder = 1; g_log[0] = 0; }
static void fresh(void) { again(); gone(FILE_NAME); gone(FILE_DAMAGED); }
static void sealed(long n) { const uint64_t s = sum(t_b, (size_t)n - 8); for (int i = 0; i < 8; i++) t_b[n - 8 + i] = (uint8_t)(s >> 8 * i); }

/* a made-up battle */
static bc_row R[8];
static int NR;
static void row(int rec, int fell, int entry, int boss, int hp, int full) { R[NR++] = (bc_row){.rec = rec, .fell = fell, .entry = entry, .boss = boss, .hp = hp, .full = full, .add = 77}; }
static int how(unsigned result, int formation) { return bc_battle(R, NR, result, formation); }

int main(int argc, char **argv) {
    snprintf(g_dir, sizeof g_dir, "%s%s", argc > 1 ? argv[1] : argv[0], argc > 1 ? "" : ".d");
#ifdef _WIN32
    _mkdir(g_dir);
#else
    mkdir(g_dir, 0755);
#endif
    fresh();
    check(!bc_count(5) && !bc_marked(5) && !bc_any() && !bc_aside(), "nothing at the start");
    bc_add(5, 3); bc_add(5, 1); bc_add(1023, 9998); bc_mark(6, 1); bc_add(0, 1); bc_add(1024, 1); bc_add(-1, 1); bc_add(7, 0); bc_add(7, -4);
    check(bc_count(5) == 4 && bc_marked(6) && !bc_count(6) && !bc_count(7) && !bc_count(0) && !bc_count(4000), "counts, a mark, and numbers that are none");
    bc_add(1023, 1); check(bc_count(1023) == 9999, "9999"); const unsigned c = bc_change(); bc_add(1023, 5); bc_mark(6, 1); bc_mark(9, 0); check(bc_count(1023) == 9999 && bc_change() == c, "it stops there; no change: the same number");
    check(get(FILE_NAME) < 0, "nothing is written by itself");
    bc_commit(); bc_commit(); check(g_puts == 1 && get(FILE_NAME) == HEAD + 3 * REC + SUM, "written once, as long as it must be");
    again(); check(bc_count(5) == 4 && bc_count(1023) == 9999 && bc_marked(6) && !bc_marked(5), "after a new start: the same");
    bc_mark(6, 0); bc_commit(); again(); check(!bc_marked(6) && bc_count(5) == 4 && get(FILE_NAME) == HEAD + 2 * REC + SUM, "the mark taken off: gone from the file, too");
    fresh(); g_folder = 0; bc_add(9, 2); bc_commit(); check(!g_puts && bc_count(9) == 2, "no save folder yet: counted, not written");
    g_folder = 1; bc_commit(); again(); g_folder = 0; bc_add(9, 5); g_folder = 1; check(bc_count(9) == 7, "what came before the folder is added to the file's");

    /* reset and undo */
    fresh(); bc_add(3, 10); bc_mark(4, 1); bc_commit();
    check(bc_any() && !bc_aside() && bc_reset() && !bc_count(3) && !bc_marked(4) && !bc_any() && bc_aside(), "reset: empty, put aside");
    again(); check(!bc_count(3) && bc_aside(), "after a new start, too");
    bc_add(3, 2); bc_add(8, 1); check(bc_reset() && !bc_count(3), "reset again"); g_puts = 0; check(bc_reset() && !g_puts && bc_aside(), "and with nothing there: nothing is written, nothing lost");
    bc_add(3, 5); check(bc_undo() && bc_count(3) == 17 && bc_count(8) == 1 && bc_marked(4) && !bc_aside(), "undo: all of it is back, added to the new ones");
    g_puts = 0; check(bc_undo() && !g_puts && bc_count(3) == 17, "undo twice adds nothing"); again(); check(bc_count(3) == 17 && bc_marked(4) && !bc_aside(), "after a new start, too");
    fresh(); bc_mark(4, 1); bc_mark(5, 1); bc_mark(5, 0); bc_commit(); bc_reset(); bc_mark(6, 1); bc_mark(7, 1); bc_mark(7, 0); bc_commit(); again();
    check(bc_undo() && bc_marked(4) && !bc_marked(5) && bc_marked(6) && !bc_marked(7), "marks: those taken back stay gone, before and after a reset");
    fresh(); bc_add(3, 17); bc_commit();
    bc_add(3, 9990); bc_reset(); bc_add(3, 9990); check(bc_undo() && bc_count(3) == 9999, "a sum stops at 9999");
    fresh(); bc_add(3, 1); bc_commit(); g_fail = 1; check(!bc_reset() && bc_count(3) == 1 && !bc_aside(), "no room: nothing is reset"); again(); check(bc_count(3) == 1, "in the file neither");
    bc_reset(); g_fail = 1; check(!bc_undo() && !bc_count(3) && bc_aside(), "no room: nothing comes back, nothing is lost"); check(bc_undo() && bc_count(3) == 1, "the next try does");
    fresh(); for (int k = 0; k < 5; k++) { g_fail = 1; bc_add(20 + k, 1); bc_commit(); }
    check(g_puts == 3 && strstr(g_log, "no more tries") && bc_count(24) == 1, "three failed writes: no more tries, the list itself goes on");

    /* files from elsewhere */
    fresh(); bc_add(5, 300); bc_add(9, 1); bc_mark(9, 1); bc_commit(); bc_reset(); bc_add(5, 2); bc_commit();
    const long size = get(FILE_NAME);
    static uint8_t old[1 << 16];
    memcpy(old, t_b, sizeof old);
    int bad = 0;
    for (long k = 0; k < size; k++) { memcpy(t_b, old, (size_t)size); saves_put(FILE_NAME, t_b, (size_t)k); again(); bad += bc_count(5) || bc_aside(); }
    check(!bad, "cut off at every place: not used");
    for (long k = 0; k < size; k++) { memcpy(t_b, old, (size_t)size); t_b[k] ^= 0x41; saves_put(FILE_NAME, t_b, (size_t)size); again(); bad += bc_count(5) || bc_aside(); }
    check(!bad, "one byte wrong, at every place: not used"); check(get(FILE_DAMAGED) == size, "and the damaged one is kept");
    static const struct { int at; uint8_t v; const char *what; } wrong[] = {
        {HEAD + 1, 4, "a number past the end"}, {HEAD, 0, "monster 0"}, {HEAD + REC, 5, "the same monster twice"}, {HEAD + 3, 40, "more than 9999"}, {HEAD + 5, 40, "more than 9999 put aside"},
        {HEAD + 6, 4, "a bit nobody knows"}, {HEAD + 7, 1, "a byte that must be 0"}, {6, 3, "more monsters than there are"}};
    for (size_t i = 0; i < sizeof wrong / sizeof *wrong; i++) {
        memcpy(t_b, old, (size_t)size); t_b[wrong[i].at] = wrong[i].v; sealed(size); saves_put(FILE_NAME, t_b, (size_t)size); again();
        char t[120]; snprintf(t, sizeof t, "right sum, but %s: not used", wrong[i].what); check(!bc_count(5) && !bc_aside(), t);
    }
    memcpy(t_b, old, (size_t)size); t_b[4] = 2; sealed(size); saves_put(FILE_NAME, t_b, (size_t)size); again();
    bc_add(30, 1); bc_commit(); check(bc_count(30) == 1 && !bc_count(5) && !g_puts && !bc_reset() && get(FILE_NAME) == size && t_b[4] == 2, "a later version's file: left alone, no reset either");
    fresh(); for (int i = 1; i < BS_RECS; i++) { bc_add(i, 9999); bc_mark(i, 1); } bc_reset(); for (int i = 1; i < BS_RECS; i++) bc_add(i, 9999);
    bc_commit(); check(get(FILE_NAME) == FILE_MAX - REC, "as full as it can be"); again(); check(bc_count(1) == 9999 && bc_count(1023) == 9999 && bc_aside(), "written and read");

    /* the end of a battle */
#define NEW NR = 0
    NEW; row(1, 3, 0, 0, 0, 30); row(2, 1, 1, 0, 0, 30); check(how(BC_WON, 7) == 4 && R[0].add == 3 && R[1].add == 1, "three of a kind and another one: 3 and 1");
    check(how(BC_FLED, 7) == 4, "fled: what fell before counts"); check(how(0, 7) == 4, "ended by its script: the same"); check(!how(BC_LOST, 7) && !R[0].add, "lost: nothing"); check(!how(BC_LOST | BC_WON, 7), "lost, whatever else it says");
    check(how(BC_WON | 0x4000 | 3, 7) == 4, "other bits of the word don't matter");
    NEW; row(1, 0, 0, 0, 5, 30); check(!how(BC_WON, 7), "one that ran off: nothing");
    NEW; row(40, 1, 9, 1, 0, 30); row(41, 1, 9, 1, 0, 30); row(42, 1, 10, 1, 0, 30); check(how(BC_WON, 7) == 2 && R[0].add == 1 && !R[1].add && R[2].add == 1, "a boss with two forms: once; a part with an entry of its own: once more");
    NEW; row(40, 2, 9, 1, 0, 30); check(how(BC_WON, 7) == 1, "a boss that was brought back and beaten again: once");
    static const struct { int rec, formation, elsewhere, won; } u[] = {{576, 1, 0, 0}, {641, 1, 0, 0}, {578, 1, 0, 0}, {238, 1, 0, 0}, {132, 115, 113, 0}, {293, 1, 0, 1}, {298, 1, 0, 1}, {447, 1, 0, 1}, {58, 159, 158, 1}};
    for (size_t i = 0; i < sizeof u / sizeof *u; i++) {
        char t[120];
        NEW; row(u[i].rec, 0, 3, 1, 1, 100);
        const int won = how(BC_WON, u[i].formation), lost = how(BC_LOST, u[i].formation), fled = how(BC_FLED, u[i].formation), script = how(0, u[i].formation), other = u[i].elsewhere ? how(u[i].won ? BC_WON : 0, u[i].elsewhere) : 0;
        snprintf(t, sizeof t, "%d, never paid for: counts only when the battle is %s%s", u[i].rec, u[i].won ? "won" : "ended by its script", u[i].elsewhere ? ", in that fight alone" : "");
        check(won == u[i].won && !lost && !fled && script == !u[i].won && !other, t);
        NEW; row(u[i].rec, 1, 3, 0, 0, 100); check(how(u[i].won ? BC_WON : 0, u[i].formation) == 1, "  and paid for, too: still once");
    }
    NEW; row(576, 0, 3, 1, 0, 100); row(641, 0, 3, 1, 0, 100); check(how(0, 1) == 1, "576 and 641, one entry: once");
    NEW; row(48, 0, 3, 0, 29, 100); check(how(0, 150) == 1, "48 with 29 % of its HP"); NEW; row(48, 0, 3, 0, 30, 100); check(!how(0, 150), "with 30 %: not beaten"); NEW; row(48, 0, 3, 0, 0, 0); check(!how(0, 150), "HP not known: not beaten"); NEW; row(48, 0, 3, 0, 0, 43); check(how(BC_WON, 150) == 1 && how(0, 150) == 1 && !how(BC_LOST, 150) && !how(BC_FLED, 150), "48 beaten: the battle ends as won (seen in the game)");
    NEW; row(57, 1, 4, 0, 0, 30); row(58, 0, 5, 0, 30, 30); check(how(BC_WON, 159) == 2, "57 falls, 58 leaves: 1 each");
    fresh();
#ifndef _WIN32
    rmdir(g_dir);
#endif
    printf("%s\n", g_fails ? "FAILED" : "all passed");
    return g_fails != 0;
}
