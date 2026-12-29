/* Test of the list of visited maps beside the saves (src/runtime/mapseen.c, and saves_after / saves_put of saves.c) on made-up saves, no game data.
 * tools/ci/host-checks.sh runs it.
 *   cc -O1 -Wall -Werror -o mapseen-test tools/win/mapseen-test.c && ./mapseen-test [NEW FOLDER]        (default: <program>.d, beside the program)
 *   the same with -g -fsanitize=address,undefined (or thread): no report. Windows: with src/runtime/win32.c
 * Both files are included, with the system's fwrite, fsync and rename behind names of ours: a step can fail or end the program there */
#define _GNU_SOURCE
#include "../../src/runtime/win32.h"
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#include <io.h>
#undef near
#else
#include <fcntl.h>
#include <pthread.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
#define FFD_TESTHOOKS_H  /* (the build's ffd_testhooks.h is not here) */
static const char *test_getenv(const char *name) { return getenv(name); }

enum { OK, T_WRITE, T_COMMIT, T_SWAP };
static int t_fail, t_die;                 /* the step of OUR file that fails, or that the program ends in */
static _Thread_local int t_ours;          /* the write under way is of mapseen.bin */
static char t_order[64];                  /* s = the game's save is swapped in, m = our file */
static int t_slow;                        /* ms: our file's commit takes so long */
static int t_at(int step) { if (t_ours && step == T_COMMIT && t_slow) usleep((unsigned)t_slow * 1000u); if (t_ours && t_die == step) _exit(9); if (t_ours && t_fail == step) { errno = ENOSPC; return 1; } return 0; }
static int t_is_ours(const char *p) { const size_t n = strlen(p); return n > 11 && !strcmp(p + n - 11, "mapseen.bin"); }  /* (the folder may be named after this program) */
static void t_swapped(const char *to) { const size_t n = strlen(t_order); if (n < sizeof t_order - 1) t_order[n] = t_is_ours(to) ? 'm' : 's'; }
static size_t t_fwrite(const void *b, size_t s, size_t n, FILE *f) {
    t_ours = n > 4 && !memcmp(b, "FFDM", 4);
    if (t_ours && t_die == T_WRITE) { fwrite(b, s, n / 2, f); fflush(f); }
    return t_at(T_WRITE) ? fwrite(b, s, n / 2, f) : fwrite(b, s, n, f);
}
#ifdef _WIN32
static int t_commit(int fd) { return t_at(T_COMMIT) ? -1 : _commit(fd); }
static BOOL t_move(const char *from, const char *to, DWORD how) {
    if (t_is_ours(to) && t_at(T_SWAP)) { SetLastError(ERROR_DISK_FULL); return 0; }
    const BOOL ok = MoveFileExA(from, to, how);
    if (ok) t_swapped(to);
    return ok;
}
#define _commit(fd) t_commit(fd)
#define MoveFileExA(a, b, c) t_move(a, b, c)
#else
static int t_fsync(int fd) { (void)fd; return t_at(T_COMMIT) ? -1 : 0; }  /* (no real one: 2,000 saves here) */
static int t_rename(const char *from, const char *to) {
    if (t_is_ours(to) && t_at(T_SWAP)) return -1;
    const int bad = rename(from, to);
    if (!bad) t_swapped(to);
    return bad;
}
#define fsync(fd) t_fsync(fd)
#define rename(a, b) t_rename(a, b)
#endif
#define fwrite(b, s, n, f) t_fwrite(b, s, n, f)
#include "../../src/runtime/fourjob.c"
#include "../../src/runtime/savelimit.c"
#include "../../src/runtime/savecheck.c"
#undef SLOT0
#undef SLOT_SIZE
#include "../../src/runtime/saves.c"
static _Thread_local int t_main;
static int t_strange;  /* mapseen.c opened one of the game's saves on a thread */
static FILE *t_fopen(const char *p, const char *how) { if (!t_main && (strstr(p, "save.bin") || strstr(p, "place.bin"))) t_strange++; return fopen(p, how); }
#define fopen(p, how) t_fopen(p, how)
#include "../../src/runtime/mapseen.c"
#undef fopen
#undef fwrite

static int t_again;  /* a swap that needed a second try: somebody had the file open */
static char g_log[4096];  /* what the program said since the last reset */
void rt_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    const size_t n = strlen(g_log);
    vsnprintf(g_log + n, sizeof g_log - n, fmt, ap);
    if (strstr(fmt, "retries") || strstr(fmt, "stayed in use")) t_again++;
    va_end(ap);
}
static int said(const char *s) { int n = 0; for (const char *p = g_log; (p = strstr(p, s)); p++) n++; return n; }
static mapnow_t t_now; static int t_free;  /* the game: where the party is, and whether the player has it */
int mapnow_get(mapnow_t *o) { *o = t_now; return t_free; }

static int g_fails;
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "PASS" : "FAIL", what); if (!ok) g_fails++; }

/* ---- the made-up saves */
enum { FILE_SIZE = 260000, SUSPEND = 0x5a9d };
static uint8_t t_save[SUSPEND], t_file[1 << 21];
static uint32_t t_x = 1;
static uint32_t rnd(void) { t_x ^= t_x << 13; t_x ^= t_x >> 17; t_x ^= t_x << 5; return t_x; }
static const uint8_t *save(uint32_t k) {  /* the k-th one */
    uint32_t x = k * 2654435761u + 1;
    for (int i = 0; i < SUSPEND; i++) { x = x * 1103515245u + 12345u; t_save[i] = (uint8_t)(x >> 16); }
    t_save[0] = 3;
    return t_save;
}
static void path(char *p, const char *name) { saves_path(p, 1100, name); }
static long whole(const char *name) { char p[1100]; path(p, name); FILE *f = fopen(p, "rb"); if (!f) return -1; const long n = (long)fread(t_file, 1, sizeof t_file, f); fclose(f); return n; }
static void put(const char *name, const void *b, size_t n) { char p[1100]; path(p, name); chmod(p, 0644); FILE *f = fopen(p, "wb"); if (!f || fwrite(b, 1, n, f) != n || fclose(f)) { puts("FAIL the test's own file"); exit(2); } }
static void gone(const char *name) { char p[1100]; path(p, name); chmod(p, 0644); remove(p); }
static void again(void) {  /* the program is started anew */
    saves_idle(0);
    pthread_mutex_lock(&g_m); drop_all(); g_file = UNREAD; g_bad = g_dirty = 0; g_age = 0; pthread_mutex_unlock(&g_m);
    mapseen_new(); t_free = 0; t_fail = t_die = 0; t_order[0] = g_log[0] = 0;
}
static void fresh(void) {
    again();
    gone("mapseen.bin"); gone("mapseen.bin.tmp"); gone("place.bin");
    memset(t_file, 0, FILE_SIZE); t_file[5] = 3; put("save.bin", t_file, FILE_SIZE);
}
static void stand(int c, int m) { t_now.scen = c; t_now.map = m; t_free = 1; for (int i = 0; i < STAND; i++) mapseen_tick(); t_free = 0; mapseen_tick(); }
static long slot_at(int s) { return SLOT_AT + (long)s * MAPSEEN_SAVE; }
static int hand(int s, uint32_t k) {  /* a slot (15 = the Quick Save) */
    const size_t n = s == 15 ? SUSPEND : MAPSEEN_SAVE;
    mapseen_saved(save(k), n, 0);
    const int ok = saves_hand_save(s == 15, slot_at(s), t_save, n);
    mapseen_tick(); saves_idle(0);
    return ok;
}
static int own(uint32_t k) { mapseen_saved(save(k), SUSPEND, 1); const int ok = saves_map_save(slot_at(15), t_save, SUSPEND); mapseen_tick(); saves_idle(0); return ok; }
static void load(int s) { whole("save.bin"); mapseen_loaded(t_file + slot_at(s)); }  /* what the game gets to read */
static int same(const char *name, const uint8_t *b, long n) { return whole(name) == n && !memcmp(t_file, b, (size_t)n); }
static int entries(void) { return whole("mapseen.bin") < HEAD ? -1 : t_file[6] | t_file[7] << 8; }

static void t_plain(void) {
    fresh();
    stand(5, 904);
    check(mapseen_was(5, 904) && !mapseen_was(5, 905) && !mapseen_was(4, 904) && whole("mapseen.bin") < 0, "standing on a map marks it, nothing is written before a save");
    int ok = hand(3, 1);
    stand(5, 905); stand(12, 9999); stand(0, 0);
    ok &= hand(15, 2);
    stand(7, 100);
    ok &= own(3) && !strncmp(t_order, "smsmsm", 6);
    check(ok, "slot, Quick Save, the map's own: our file comes after each of them");
    stand(7, 101);  /* (not saved) */
    again(); load(3);
    check(mapseen_was(5, 904) && !mapseen_was(5, 905) && said("1 visited"), "a slot brings its own list");
    load(15);
    check(mapseen_was(5, 904) && mapseen_was(5, 905) && mapseen_was(12, 9999) && mapseen_was(0, 0) && mapseen_was(7, 100) && !mapseen_was(7, 101) && said("5 visited"), "the map's own save brings its own");
    mapseen_loaded(save(2));
    check(!mapseen_was(7, 100) && mapseen_was(0, 0) && said("4 visited"), "the Quick Save from before it is still known (a backup put back)");
    mapseen_new();
    check(!mapseen_was(5, 904) && !mapseen_was(0, 0), "New Game begins with nothing");
    whole("save.bin"); memcpy(t_file + slot_at(9), t_file + slot_at(3), MAPSEEN_SAVE); mapseen_loaded(t_file + slot_at(9));
    check(mapseen_was(5, 904), "a save in another slot is the same save");
    load(1);
    check(!mapseen_was(5, 904) && said("no list"), "a save without a list: nothing, one line in the log");
}
static void t_stand(void) {
    fresh();
    t_now.scen = 1; t_now.map = 8; t_free = 1;
    for (int i = 0; i < STAND - 1; i++) mapseen_tick();
    t_free = 0; mapseen_tick(); t_free = 1; mapseen_tick();
    check(!mapseen_was(1, 8), "a scene in between: the frames under the player's control are counted anew");
    for (int i = 0; i < STAND; i++) mapseen_tick();
    check(mapseen_was(1, 8), "then it is marked");
    static const int bad[6][2] = {{-1, 5}, {20, 5}, {3, -1}, {3, 10000}, {0x7fffffff, 1}, {2, 0x7fffffff}};
    int any = 0;
    for (int i = 0; i < 6; i++) { stand(bad[i][0], bad[i][1]); any |= mapseen_was(bad[i][0], bad[i][1]); }
    check(!any, "numbers no map has are left out");
    for (int c = 0; c < CHAPTERS; c++) memset(g_now[c], 0xff, sizeof g_now[c]);
    const int ok = hand(0, 1);
    again(); load(0);
    check(ok && mapseen_was(0, 0) && mapseen_was(0, WORDS * 8 - 1) && !mapseen_was(0, WORDS * 8), "more maps than the file takes: it is cut, not broken");
}
/* a file from outside */
static uint8_t g_good[1 << 16]; static long g_ngood;
static void good_file(void) { fresh(); stand(5, 904); stand(5, 1200); hand(0, 1); stand(6, 7); hand(1, 2); g_ngood = whole("mapseen.bin"); memcpy(g_good, t_file, (size_t)g_ngood); }
static int taken(void) { again(); load(0); return mapseen_was(5, 904); }
static void sum_up(uint8_t *b, long n) { wr(b + n - SUM, sum(b, (size_t)n - SUM), 8); }
static void t_foreign(void) {
    static uint8_t b[1 << 21];
    good_file();
    check(taken() && g_ngood == HEAD + 2 * EHEAD + 4 * 2 + 4 * 3 + SUM, "the good file is taken");
    int bad = 0, quiet = 0;
    for (long n = 0; n < g_ngood; n++) { put("mapseen.bin", g_good, (size_t)n); bad += taken(); quiet += said("is damaged") != 1; }
    check(!bad && !quiet, "cut off at every length, and empty: ignored, one line in the log");
    for (long i = 0; i < g_ngood; i++) for (int k = 0; k < 8; k++) {
        memcpy(b, g_good, (size_t)g_ngood); b[i] ^= (uint8_t)(1 << k);
        put("mapseen.bin", b, (size_t)g_ngood); bad += taken();
    }
    check(!bad, "every single bit turned: ignored");
    const int ok = hand(2, 5);
    again(); load(2);
    check(ok && entries() == 1 && said("visited maps come"), "the next save begins a new file after a damaged one");
    for (size_t i = 0; i < sizeof b; i++) b[i] = (uint8_t)rnd();
    put("mapseen.bin", b, sizeof b); bad += taken();
    memcpy(b, "FFDM\1\0\100\0", 8); put("mapseen.bin", b, sizeof b); bad += taken();
    check(!bad, "2 MB of anything: ignored");
    /* right sums, wrong contents: every field that is checked */
    static const struct { int at, n; uint32_t v; const char *what; } f[] = {
        {6, 2, 65, "more entries than there can be"}, {6, 2, 64, "more entries than there are"}, {6, 2, 1, "fewer entries than there are"}, {4, 2, 0, "version 0"},
        {HEAD + 12, 2, 0xffff, "too many words"}, {HEAD + 12, 2, 1024, "more words than there are"}, {HEAD + EHEAD, 4, 20u << 24 | 1, "chapter 20"},
        {HEAD + EHEAD, 4, 1250u << 8 | 1, "map 10000"}, {HEAD + EHEAD, 4, 0xffffff01u, "all ones"}, {HEAD + EHEAD, 4, 5u << 24 | 113u << 8, "a word without a map"},
        {HEAD + EHEAD + 4, 4, 5u << 24 | 113u << 8 | 1, "words not rising"}};
    for (unsigned i = 0; i < sizeof f / sizeof f[0]; i++) {
        memcpy(b, g_good, (size_t)g_ngood); wr(b + f[i].at, f[i].v, f[i].n); sum_up(b, g_ngood);
        put("mapseen.bin", b, (size_t)g_ngood);
        char t[80]; snprintf(t, sizeof t, "right sum, %s: ignored", f[i].what);
        check(!taken() && said("is damaged") == 1, t);
    }
    int runs = 0;
    for (int i = 0; i < 20000; i++) {  /* any contents with a right sum: nothing outside its bounds (the sanitizers look) */
        long n = HEAD + SUM + rnd() % 300;
        for (long k = 0; k < n; k++) b[k] = rnd() & 3 ? 0 : (uint8_t)rnd();
        if (i & 1) { memcpy(b, g_good, (size_t)g_ngood); n = g_ngood; for (int k = 0; k < 3; k++) b[8 + rnd() % (uint32_t)(n - 16)] = (uint8_t)rnd(); }
        memcpy(b, "FFDM\1\0", 6); if (!(i & 1)) wr(b + 6, rnd() % 5, 2);
        sum_up(b, n);
        again();
        uint8_t *own = malloc((size_t)n); memcpy(own, b, (size_t)n);  /* (its real size, so that a step past the end is seen) */
        pthread_mutex_lock(&g_m); const int r = read_bytes(own, (size_t)n); drop_all(); pthread_mutex_unlock(&g_m);
        free(own);
        runs += r == 0 || r == 1;
    }
    check(runs == 20000, "20,000 made-up files with a right sum: no crash");
}
static void t_later(void) {
    static uint8_t b[1 << 16];
    good_file();
    memcpy(b, g_good, (size_t)g_ngood); b[4] = 2; sum_up(b, g_ngood); put("mapseen.bin", b, (size_t)g_ngood);
    const int no = !taken() && said("later version") == 1;
    stand(3, 3); const int ok = hand(4, 9) && own(10);
    check(no && ok && same("mapseen.bin", b, g_ngood) && mapseen_was(3, 3), "a later version's file: not used, not written over; saving goes on");
}
static int game_ok(int s, uint32_t k) { const size_t n = s == 15 ? SUSPEND : MAPSEEN_SAVE; whole("save.bin"); return !memcmp(t_file + slot_at(s), save(k), n); }
static void t_fails(void) {
    char p[1100];
    good_file(); again();
    path(p, "mapseen.bin"); chmod(p, 0444);
    load(0); stand(8, 8);
    int ok = hand(4, 20) && own(21) && hand(5, 22) && own(23) && own(24);
    ok &= game_ok(4, 20) && game_ok(5, 22) && game_ok(15, 24);
    check(ok && same("mapseen.bin", g_good, g_ngood) && said("could not be written") == 1 && said("no more tries") == 1, "read-only: read, not written; every save of the game is on the drive");
    chmod(p, 0644);
    static const struct { int step; const char *what; } f[] = {{T_WRITE, "the drive is full while writing"}, {T_COMMIT, "the commit fails"}, {T_SWAP, "the swap fails"}};
    for (int i = 0; i < 3; i++) {
        good_file(); again(); load(0); stand(8, 8);
        t_fail = f[i].step;
        ok = hand(4, 30) && own(31) && game_ok(4, 30) && game_ok(15, 31) && same("mapseen.bin", g_good, g_ngood) && whole("mapseen.bin.tmp") < 0 && said("could not be written") == 1;
        t_fail = 0;
        ok &= hand(6, 32);
        again(); load(4); ok &= mapseen_was(8, 8); load(6); ok &= mapseen_was(8, 8);
        char t[120]; snprintf(t, sizeof t, "%s: the old file stays whole, the saves too, the next try has everything", f[i].what);
        check(ok, t);
    }
    good_file(); again();
    gone("mapseen.bin"); path(p, "mapseen.bin");
#ifdef _WIN32
    CreateDirectoryA(p, NULL);
#else
    mkdir(p, 0755);
#endif
    load(0); stand(8, 8);
    ok = hand(4, 40) && own(41) && game_ok(4, 40) && game_ok(15, 41);
    rmdir(p); gone("mapseen.bin.tmp");
    check(ok && mapseen_was(8, 8) && said("map page: mapseen.bin c") >= 1, "a folder of that name: saving goes on");
}
#ifndef _WIN32
static void t_killed(void) {
    static const char *what[] = {"", "in the middle of the bytes", "before the commit", "before the swap"};
    for (int i = T_WRITE; i <= T_SWAP; i++) {
        good_file(); again();
        const pid_t c = fork();
        if (!c) { g_file = UNREAD; t_die = i; mapseen_loaded(save(1)); stand(8, 8); mapseen_saved(save(50), MAPSEEN_SAVE, 0); write_file(); _exit(0); }
        int st = 0; waitpid(c, &st, 0);
        const int ok = WIFEXITED(st) && WEXITSTATUS(st) == 9 && same("mapseen.bin", g_good, g_ngood);
        again(); load(0);
        const int back = mapseen_was(5, 904) && hand(7, 51) && whole("mapseen.bin.tmp") < 0;
        char t[120]; snprintf(t, sizeof t, "killed %s: the old file is whole, the next start goes on", what[i]);
        check(ok && back, t);
    }
}
#endif
static void t_limit(void) {
    fresh();
    int ok = 1, most = 0;
    for (int s = 0; s < 15; s++) { stand(1, 100 + s * 8); ok &= hand(s, 100u + (uint32_t)s); }
    for (int i = 0; i < 1500; i++) { stand(2, i % 9000); ok &= own(1000u + (uint32_t)i); const int n = entries(); if (n > most) most = n; }
    check(ok && most == ENTRIES && !t_strange, "1,500 maps later: never more than 64 entries, and no save is opened on a thread");
    again();
    int have = 0;
    for (int s = 0; s < 15; s++) { load(s); have += mapseen_was(1, 100 + s * 8) && !mapseen_was(1, 108 + s * 8); }
    load(15); have += mapseen_was(2, 1499);
    check(have == 16, "all 15 slots and the map's own save still have theirs");
    /* limited saving: "where you were" is in place.bin */
    fresh();
    stand(3, 30); mapseen_saved(save(7), SUSPEND, 1); mapseen_tick(); saves_idle(0);
    memset(t_file, 0, FILE_SIZE); memcpy(t_file + slot_at(15), save(7), SUSPEND); put("place.bin", t_file, FILE_SIZE);
    for (int i = 0; i < 200; i++) { if (i % 20 == 0) { again(); mapseen_loaded(save(7)); } hand(i % 15, 2000u + (uint32_t)i); }
    again(); mapseen_loaded(save(7));
    check(mapseen_was(3, 30), "the save in place.bin counts as one that is there");
    /* no telling which saves are there: nothing is thrown away */
    fresh();
    for (int i = 0; i < ENTRIES; i++) hand(i % 15, 3000u + (uint32_t)i);
    const long n = whole("mapseen.bin"); memcpy(g_good, t_file, (size_t)n);
    gone("save.bin");
    for (int i = 0; i < 50; i++) { mapseen_saved(save(4000u + (uint32_t)i), SUSPEND, 0); mapseen_tick(); saves_idle(0); }
    check(n > 0 && same("mapseen.bin", g_good, n) && g_n == ENTRIES, "save.bin cannot be read at the limit: nothing is dropped, nothing grows without end");
}
static void t_mixed(void) {  /* 3,000 saves of every kind, starts in between: whatever is on the drive has its list */
    static uint32_t at[16], maps[16];
    int bad = 0, none = 0;
    fresh();
    for (int s = 0; s < 16; s++) at[s] = 0;
    for (uint32_t i = 1; i <= 3000; i++) {
        const uint32_t r = rnd() % 100;
        const int s = r < 80 ? 15 : (int)(r % 16);
        if (r == 50) again();
        mapseen_new(); stand(4, (int)(i % 9999) + 1);
        if (r < 80) own(i + 10000); else hand(s, i + 10000);
        at[s] = i + 10000; maps[s] = i % 9999 + 1;
        if (i % 10) continue;
        for (int k = 0; k < 16; k++) if (at[k]) { mapseen_loaded(save(at[k])); bad += !mapseen_was(4, (int)maps[k]); none++; }
    }
    again();
    for (int k = 0; k < 16; k++) if (at[k]) { load(k); bad += !mapseen_was(4, (int)maps[k]); }
    check(!bad && none > 4000 && !t_strange, "3,000 saves of every kind with new starts in between: each save on the drive has its list");
    fresh();
    stand(1, 1); mapseen_saved(save(5), MAPSEEN_SAVE, 0); saves_hand_save(0, slot_at(2), t_save, MAPSEEN_SAVE);
    mapseen_saved(save(5), SUSPEND, 1);
    for (uint32_t i = 0; i < 100; i++) own(20000 + i);
    load(2);
    check(mapseen_was(1, 1), "the map's own save has the bytes of a slot: the slot keeps its list");
}
static void t_waits(void) {
    fresh();
    stand(1, 1); mapseen_saved(save(5), MAPSEEN_SAVE, 0); saves_hand_save(0, slot_at(2), t_save, MAPSEEN_SAVE);
    saves_idle(0);
    const int before = whole("mapseen.bin") < 0;  /* (an error ends the program: nothing new is begun) */
    saves_last(0);
    check(before && entries() == 1, "the program ends or pauses before the next frame: the list is written first");
    t_slow = 700;
    mapseen_saved(save(6), SUSPEND, 1); saves_map_save(slot_at(15), t_save, SUSPEND); mapseen_tick();
    usleep(100000);  /* our file is under way now */
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    int ok = saves_map_save(slot_at(15), save(7), SUSPEND);
    ok &= saves_hand_save(0, slot_at(3), save(8), MAPSEEN_SAVE) && game_ok(3, 8) && game_ok(15, 7);
    saves_idle_game();
    clock_gettime(CLOCK_MONOTONIC, &b);
    const long ms = (long)(b.tv_sec - a.tv_sec) * 1000 + (b.tv_nsec - a.tv_nsec) / 1000000;
    ok &= atomic_load(&g_job_busy) != 0;
    saves_idle(0); t_slow = 0;
    char t[140]; snprintf(t, sizeof t, "our file takes 700 ms: the map's save and a slot meanwhile do not wait for it");
    check(ok && ms < 300 && entries() == 2, t);
    if (ms >= 300) printf("(%ld ms)\n", ms);
    again();
    char d[1000]; snprintf(d, sizeof d, "%s", g_dir); g_dir[0] = 0;
    stand(1, 1); mapseen_loaded(save(5)); stand(1, 2); mapseen_saved(save(5), MAPSEEN_SAVE, 0); mapseen_tick(); saves_idle(0);
    ok = g_n == 0 && saves_put("mapseen.bin", "x", 1) == ENOENT && said("no save folder") == 1;
    snprintf(g_dir, sizeof g_dir, "%s", d);
    check(ok && entries() == 2, "no save folder: nothing is read, nothing is written");
}
static int g_ran[3], g_turn;
static void job_a(void) { g_ran[0] = ++g_turn; }
static void job_b(void) { g_ran[1] = ++g_turn; }
static void t_two(void) {  /* two files of ours wait at once (mapseen.bin, bestiary.bin) */
    fresh();
    hand(1, 77);
    atomic_store(&g_map_busy, 1);
    saves_after(job_a); saves_after(job_b); saves_after(job_a);
    usleep(20000);
    const int early = g_turn;
    atomic_store(&g_map_busy, 0);
    saves_idle(0);
    check(!early && g_ran[0] && g_ran[1] && g_ran[0] != g_ran[1] && g_turn <= 3, "two files of ours at once: both are written, after the game's save");
}
int main(int argc, char **argv) {
    t_main = 1;
    char d[900], c[950];
    if (argc > 1) snprintf(d, sizeof d, "%s", argv[1]); else snprintf(d, sizeof d, "%s.d", argv[0]);
#ifdef _WIN32
    CreateDirectoryA(d, NULL);
#else
    mkdir(d, 0755);
#endif
    (void)c;
    snprintf(g_dir, sizeof g_dir, "%s", d);
    t_plain(); t_stand(); t_foreign(); t_later(); t_fails();
#ifndef _WIN32
    t_killed();
#endif
    t_limit(); t_mixed(); t_waits(); t_two();
    check(!t_again, "no file had to be swapped twice, in all of this (Windows: a save that is open cannot be swapped)");
    fresh(); gone("save.bin"); rmdir(d);
    printf("%s\n", g_fails ? "FAILED" : "all passed");
    return g_fails != 0;
}
