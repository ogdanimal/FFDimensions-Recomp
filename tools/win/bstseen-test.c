/* Test of the list of met monsters (src/runtime/bstseen.c), no game data. The writing itself (saves_put, saves_after) is tested by mapseen-test.c: here it is a
 * file in memory. tools/ci/host-checks.sh runs it.
 *   cc -O1 -Wall -Werror -o bstseen-test tools/win/bstseen-test.c && ./bstseen-test [NEW FOLDER]        (with -fsanitize=address,undefined: no report) */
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
#include "../../src/runtime/bstseen.c"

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
static void fresh(void) { again(); gone(FILE_NAME); gone(FILE_OLD); gone("bestiary-damaged.bin"); }
static void sealed(long n) { const uint64_t s = sum(t_b, (size_t)n - 8); for (int i = 0; i < 8; i++) t_b[n - 8 + i] = (uint8_t)(s >> 8 * i); }

int main(int argc, char **argv) {
    snprintf(g_dir, sizeof g_dir, "%s%s", argc > 1 ? argv[1] : argv[0], argc > 1 ? "" : ".d");
#ifdef _WIN32
    _mkdir(g_dir);
#else
    mkdir(g_dir, 0755);
#endif
    fresh();
    check(!bs_bits(5) && !bs_when(5) && !bs_visited(3, 100), "nothing at the start");
    check(bs_note(5, BS_MET) && !bs_note(5, BS_MET) && bs_bits(5) == BS_MET, "met: news only once");
    check(!bs_note(6, BS_BEATEN) && !bs_bits(6) && !bs_note(6, BS_LOOKED), "beaten or looked at without having been met: not possible");
    bs_note(5, BS_BEATEN); bs_note(644, BS_MET); bs_note(1023, BS_MET); bs_note(5, BS_MET);
    check(bs_when(5) > bs_when(1023) && bs_when(1023) > bs_when(644), "the one met last has the highest number");
    check(!bs_note(0, BS_MET) && !bs_note(1024, BS_MET) && !bs_note(-1, BS_MET) && !bs_bits(4000), "numbers that are none");
    bs_visit(3, 100); bs_visit(15, 9999); bs_visit(20, 1); bs_visit(1, 10000); bs_visit(-1, 5);
    unsigned c = bs_change();
    bs_visit(3, 100); bs_note(644, BS_MET);
    check(bs_change() == c, "no change: the same number");
    check(get(FILE_NAME) < 0, "nothing is written by itself");
    bs_commit(); bs_commit();
    check(g_puts == 1 && get(FILE_NAME) == HEAD + 3 * 8 + 2 * 4 + SUM, "written once, as long as it must be");
    again();
    check(bs_bits(5) == (BS_MET | BS_BEATEN) && bs_bits(644) == BS_MET && bs_bits(1023) == BS_MET && bs_visited(3, 100) && bs_visited(15, 9999) && !bs_visited(3, 101) && bs_when(644) > bs_when(5), "after a new start all is there");
    check(bs_note(7, BS_MET) && bs_when(7) > bs_when(644), "and it goes on from there");

    fresh(); g_folder = 0;
    bs_note(9, BS_MET); bs_commit();
    check(!g_puts && bs_bits(9), "no save folder yet: noted, not written");
    g_folder = 1; bs_commit();
    check(g_puts == 1 && get(FILE_NAME) > 0, "written as soon as there is one");
    again(); g_folder = 0; bs_note(10, BS_MET); g_folder = 1;
    check(bs_bits(9) && bs_bits(10) && bs_when(10) > bs_when(9), "what came before the folder joins the file's list");

    /* reset */
    bs_commit();
    const long n = get(FILE_NAME);
    static uint8_t old[1 << 16];
    memcpy(old, t_b, sizeof old);
    check(bs_reset() && !bs_bits(9) && !bs_bits(10) && get(FILE_NAME) == HEAD + SUM, "reset: empty, in the file too");
    check(get(FILE_OLD) == n && !memcmp(t_b, old, (size_t)n), "the old list stays beside it");
    check(bs_reset() && get(FILE_OLD) == n, "reset twice: the old list is not lost");
    again();
    check(!bs_bits(9), "still empty after a new start");
    bs_note(11, BS_MET); bs_commit();
    for (int k = 1; k <= 2; k++) { g_fail = k; check(!bs_reset() && bs_bits(11) && get(FILE_NAME) == HEAD + 8 + SUM, k == 1 ? "no room for the old list: nothing is emptied" : "no room for the new one: nothing is emptied"); }

    /* what a reset puts aside, and undo */
    fresh(); bs_note(5, BS_MET | BS_BEATEN); bs_note(6, BS_MET); bs_visit(3, 100); bs_commit();
    check(!bs_aside() && bs_reset() && bs_aside(), "reset: there is something to bring back");
    bs_note(7, BS_MET); bs_note(6, BS_MET); bs_note(6, BS_LOOKED); bs_visit(4, 7); check(bs_reset() && !bs_bits(7), "met one more, reset again");
    bs_note(8, BS_MET); check(bs_undo() && bs_bits(5) == (BS_MET | BS_BEATEN) && bs_bits(6) == (BS_MET | BS_LOOKED) && bs_bits(7) && bs_bits(8) && bs_visited(3, 100) && bs_visited(4, 7), "undo: the first list is there, too");
    check(bs_when(5) < bs_when(7) && bs_when(7) < bs_when(6) && bs_when(6) < bs_when(8), "in the order they were met");
    const unsigned c3 = bs_change(); g_puts = 0; check(!bs_aside() && bs_undo() && bs_change() == c3 && !g_puts, "undo twice changes nothing"); again(); check(bs_bits(5) && bs_bits(8) && !bs_aside(), "after a new start, too");
    bs_reset(); g_fail = 1; check(!bs_undo() && !bs_bits(5) && bs_aside(), "no room: nothing comes back, nothing is lost"); check(bs_undo() && bs_bits(5), "the next try does");
    bs_reset(); saves_put(FILE_OLD, "junk", 4); again(); check(!bs_aside() && bs_undo() && !bs_bits(5), "damaged: nothing to bring back"); bs_note(9, BS_MET); check(bs_reset() && bs_aside() && get(FILE_OLD_DAMAGED) == 4, "a reset begins a new one, the damaged one stays");
    get(FILE_OLD); t_b[4] = 2; sealed(HEAD + 8 + SUM); saves_put(FILE_OLD, t_b, HEAD + 8 + SUM); again(); bs_note(12, BS_MET); check(!bs_aside() && !bs_undo() && !bs_reset() && bs_bits(12) && get(FILE_OLD) == HEAD + 8 + SUM && t_b[4] == 2, "of a later version: no reset, no undo, left alone");
    gone(FILE_OLD_DAMAGED);

    /* a drive that fails */
    fresh();
    for (int k = 0; k < 5; k++) { g_fail = 1; bs_note(20 + k, BS_MET); bs_commit(); }
    check(g_puts == 3 && strstr(g_log, "no more tries"), "three failed writes: no more tries");
    check(bs_bits(24), "the list itself goes on");

    /* files from elsewhere */
    fresh(); bs_note(5, BS_MET); bs_note(9, BS_MET); bs_note(9, BS_LOOKED); bs_visit(2, 8); bs_visit(2, 17); bs_commit();
    const long size = get(FILE_NAME);
    memcpy(old, t_b, sizeof old);
    int bad = 0;
    for (long k = 0; k < size; k++) { memcpy(t_b, old, (size_t)size); saves_put(FILE_NAME, t_b, (size_t)k); again(); bad += bs_bits(5) || bs_visited(2, 8); }
    check(!bad, "cut off at every place: not used");
    for (long k = 0; k < size; k++) { memcpy(t_b, old, (size_t)size); t_b[k] ^= 0x41; saves_put(FILE_NAME, t_b, (size_t)size); again(); bad += bs_bits(5) || bs_visited(2, 8); }
    check(!bad, "one byte wrong, at every place: not used");
    check(get("bestiary-damaged.bin") == size, "and the damaged one is kept");
    static const struct { int at; uint8_t v; const char *what; } wrong[] = {
        {HEAD + 1, 4, "a number past the end"}, {HEAD + 8, 5, "the same monster twice"}, {HEAD + 2, 0, "a monster that was not met"}, {HEAD + 2, 9, "a bit nobody knows"},
        {HEAD + 4, 0, "met at no time"}, {HEAD + 16 + 3, 20, "a chapter there is not"}, {HEAD + 16, 0, "a word without a map"}, {6, 3, "more monsters than there are"}};
    for (size_t i = 0; i < sizeof wrong / sizeof *wrong; i++) {
        memcpy(t_b, old, (size_t)size); t_b[wrong[i].at] = wrong[i].v; sealed(size); saves_put(FILE_NAME, t_b, (size_t)size); again();
        char t[120]; snprintf(t, sizeof t, "right sum, but %s: not used", wrong[i].what);
        check(!bs_bits(5) && !bs_bits(9) && !bs_visited(2, 17), t);
    }
    memcpy(t_b, old, (size_t)size); t_b[4] = 2; sealed(size); saves_put(FILE_NAME, t_b, (size_t)size); again();
    bs_note(30, BS_MET); bs_commit();
    check(bs_bits(30) && !bs_bits(5) && !g_puts && get(FILE_NAME) == size && t_b[4] == 2 && !bs_reset(), "a later version's file: left alone, no reset either");
    fresh();
    for (int i = 1; i < BS_RECS; i++) bs_note(i, BS_MET);
    for (int c2 = 0; c2 < 20; c2++) for (int m = 0; m < 10000; m += 8) bs_visit(c2, m);
    bs_commit(); again();
    check(bs_bits(1) && bs_bits(1023), "as full as it can be: written and read");
    fresh();
#ifndef _WIN32
    rmdir(g_dir);
#endif
    printf("%s\n", g_fails ? "FAILED" : "all passed");
    return g_fails != 0;
}
