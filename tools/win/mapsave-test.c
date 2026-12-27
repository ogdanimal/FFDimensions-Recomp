/* Test of the save the game makes by itself on every map (src/runtime/saves.c saves_map_save, saves_idle) on made-up files, no game data. tools/ci/host-checks.sh runs it.
 *   cc -O1 -Wall -Werror -o mapsave-test tools/win/mapsave-test.c && ./mapsave-test [NEW FOLDER]        (default: <program>.d, beside the program)
 *   the same with -g -fsanitize=thread (or address,undefined): no report. Windows: with src/runtime/win32.c
 * Every case is a start of its own in a folder of its own, and the parent looks at what it left behind, as the next start of the game would.
 * saves.c is included here with the system's fflush, fsync, rename, fwrite and pthread_create behind names of ours: a case can slow a step of the map's save,
 * make it fail or end the program right there, and "is there a commit, and is it before the rename?" is a look at a list.
 * With a saves.c from before the thread (no SAVES_MAP_THREAD) the same cases take the game's own steps; those about the thread are left out.
 * At the end the counter-tests: the waits, the commit or the copy beside the file are taken away on purpose. Those cases must FAIL, else they prove nothing */
#define _GNU_SOURCE
#include "../../src/runtime/win32.h"
#include <errno.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <process.h>
#undef near  /* windows.h takes the word; fourjob.c below has a variable of that name */
#else
#include <fcntl.h>
#include <pthread.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
#define FFD_TESTHOOKS_H  /* (the build's ffd_testhooks.h is not here) */
static const char *test_getenv(const char *name) { return getenv(name); }

/* ---- the system's calls as saves.c gets them. Only the map's save is slowed, fails or dies: on its thread, or in map_save below without one */
enum { T_NONE, T_COPY, T_WRITE, T_COMMIT, T_RENAME };
enum { T_SIZE = 260000, T_AT = 0x37ae4, T_LEN = 0x5a9d, T_SLOT = 0x3b5c };
enum { F_NO_COMMIT = 1, F_NO_THREAD = 2, F_QUICK = 4, F_NO_IDLE = 8 };  /* F_QUICK: no real commit, for the long case; F_NO_IDLE: nobody waits */
static int t_slow_at, t_slow_ms, t_fail_at, t_flags;
static int t_kill;                    /* 1 in the middle of the bytes, 2 before the commit, 3 before the rename, 4 after it */
static _Thread_local int t_here;      /* this is the map's save */
static char t_steps[4096];            /* w bytes, c commit, r rename, in their order */
static atomic_int t_nsteps;
static void t_sleep(int ms) { if (ms > 0) usleep((unsigned)ms * 1000u); }
static int64_t t_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000; }
static void t_step(char c) {
    const int i = atomic_load(&t_nsteps);
    if (!t_here || i >= (int)sizeof t_steps - 1) return;
    t_steps[i] = c;
    atomic_store(&t_nsteps, i + 1);
}
static int t_fail_hand;               /* the same for a save by hand, on the game's thread */
static int t_at(int where) {  /* -1 = it fails */
    if (!t_here && t_fail_hand == where && where) { errno = ENOSPC; return -1; }
    if (!t_here) return 0;
    if (t_slow_at == where) t_sleep(t_slow_ms);
    if (t_fail_at == where) { errno = ENOSPC; return -1; }
    return 0;
}
static void t_die(int at) { if (t_here && t_kill == at) _exit(9); }
static size_t t_fwrite(const void *b, size_t s, size_t n, FILE *f, const char *who) {
    if (t_here && !strcmp(who, "copy_file")) { if (t_at(T_COPY)) return 0; }
    else if (t_here && n == T_LEN) {
        t_step('w');
        if (t_kill == 1) { fwrite(b, 1, T_LEN / 2, f); fflush(f); }
        t_die(1);
    }
    return fwrite(b, s, n, f);
}
static int t_fflush(FILE *f) { return f && f != stderr && f != stdout && t_at(T_WRITE) ? EOF : fflush(f); }
static int t_commit(int fd) {
    t_die(2);
    if (t_at(T_COMMIT)) return -1;
    if (t_flags & F_NO_COMMIT) return 0;
    t_step('c');
    if (t_flags & F_QUICK) return 0;
#ifdef _WIN32
    return _commit(fd);
#else
    return fsync(fd);
#endif
}
#ifdef _WIN32
static BOOL t_move(const char *from, const char *to, DWORD how) {
    t_die(3);
    if (t_at(T_RENAME)) { SetLastError(ERROR_DISK_FULL); return 0; }
    const BOOL ok = MoveFileExA(from, to, how);
    const DWORD e = GetLastError();
    if (ok) { t_step('r'); t_die(4); }
    SetLastError(e);
    return ok;
}
#define MoveFileExA(a, b, c) t_move(a, b, c)
#define _commit(fd) t_commit(fd)
#else
static int t_rename(const char *from, const char *to) {
    t_die(3);
    if (t_at(T_RENAME) || rename(from, to) != 0) return -1;
    t_step('r');
    t_die(4);
    return 0;
}
static int t_fsync(int fd) {  /* (the folder's own one, after the rename, is not the commit this test asks about) */
    struct stat st;
    return fstat(fd, &st) == 0 && S_ISDIR(st.st_mode) ? (t_flags & F_QUICK ? 0 : fsync(fd)) : t_commit(fd);
}
#define rename(a, b) t_rename(a, b)
#define fsync(fd) t_fsync(fd)
#endif
static void *(*t_fn)(void *);
static void *t_run(void *u) { t_here = 1; return t_fn(u); }
static inline int t_thread(pthread_t *t, void *(*fn)(void *), void *u) { t_fn = fn; return t_flags & F_NO_THREAD ? EAGAIN : pthread_create(t, NULL, t_run, u); }
#define pthread_create(t, a, f, u) t_thread(t, f, u)
#define fwrite(b, s, n, f) t_fwrite(b, s, n, f, __func__)
#define fflush(f) t_fflush(f)
#include "../../src/runtime/fourjob.c"
#include "../../src/runtime/savelimit.c"
#include "../../src/runtime/savecheck.c"
#undef SLOT0
#undef SLOT_SIZE
#include "../../src/runtime/saves.c"
#undef pthread_create
#undef fwrite
#undef fflush
#ifdef SAVES_MAP_THREAD
enum { THREAD = 1 };
#else
enum { THREAD = 0 };
static int saves_map_save(long at, const void *b, size_t n) { (void)at; (void)b; (void)n; return 0; }
static void saves_idle(int max_ms) { (void)max_ms; }
static int saves_hand_save(int q, long at, const void *b, size_t n) { (void)q; (void)at; (void)b; (void)n; return 1; }
static atomic_int g_map_busy;
#endif

static int g_parent;  /* (what the parent's own look at a folder says is not printed) */
void rt_log(const char *fmt, ...) {
    va_list ap;
    if (g_parent) return;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

/* ---- the made-up save: 260000 bytes, every slot other bytes and right sums */
static uint32_t t_x;
static uint32_t rnd(void) { t_x = t_x * 1103515245u + 12345u; return t_x >> 16; }
static void make(uint8_t *s, uint32_t seed, int len) {  /* a slot (T_SLOT) or the suspend save (T_LEN) */
    t_x = seed * 7919u + 1;
    for (int i = 0; i < len; i++) s[i] = (uint8_t)rnd();
    s[0] = 3; s[CHAPTER] = 2; s[PARTY_NOW] = 0;
    memset(s + PARTY, 0xff, 24);
    s[PARTY] = 0;
    unsigned z = 0;
    for (int i = 0; i < T_SLOT - 1; i++) z += s[i];
    s[T_SLOT - 1] = (uint8_t)z;
    if (len != T_LEN) return;
    z = 0;
    for (int i = 1; i < T_LEN - 1; i++) z += s[i];
    s[T_LEN - 1] = (uint8_t)z;
}
static uint8_t *slot_at(uint8_t *file, int n) { return file + 0x80 + n * T_SLOT; }
static void old_file(uint8_t *f) {
    t_x = 99;
    for (int i = 0; i < T_SIZE; i++) f[i] = (uint8_t)rnd();
    f[5] = 3;
    for (int n = 0; n < 15; n++) make(slot_at(f, n), 1000u + (uint32_t)n, T_SLOT);
    make(f + T_AT, 500, T_LEN);
}
static char g_d[900], g_save[1000];  /* the case's folder, its save.bin */
static int read_file(const char *p, uint8_t *b) {  /* its size */
    FILE *f = fopen(p, "rb");
    const int n = f ? (int)fread(b, 1, T_SIZE + 1, f) : -1;
    if (f) fclose(f);
    return n;
}
static int is(const uint8_t *b, int k, int slot3) {  /* the old file with the k-th suspend save (0 = its own) and, if slot3, another slot 3 */
    static uint8_t m[T_SIZE];
    old_file(m);
    if (k) make(m + T_AT, (uint32_t)k, T_LEN);
    if (slot3) make(slot_at(m, 3), (uint32_t)slot3, T_SLOT);
    return !memcmp(b, m, T_SIZE);
}
static int file_is(int k, int slot3) {
    static uint8_t b[T_SIZE + 1];
    return read_file(g_save, b) == T_SIZE && is(b, k, slot3);
}
static int is_there(const char *name) { char p[1100]; struct stat st; snprintf(p, sizeof p, "%s/%s", g_d, name); return stat(p, &st) == 0; }

/* ---- in the child */
static int put(long at, const uint8_t *b, size_t n) {  /* the game's own steps: saveFile */
    int rc = 0;
    FILE *f = saves_fopen(g_save, "rb+");
    if (!f) return 0;
    const int ok = fseek(f, at, SEEK_SET) == 0 && t_fwrite(b, 1, n, f, "put") == n;
    if (!saves_fclose(f, &rc)) rc = fclose(f);
    return ok && !rc;
}
static int map_save(int k) {  /* as the engines' hooks: 1 = the thread has it */
    uint8_t *b = malloc(T_LEN);
    make(b, (uint32_t)k, T_LEN);
    const int taken = saves_map_save(T_AT, b, T_LEN);
    if (!taken) { t_here = 1; put(T_AT, b, T_LEN); t_here = 0; }
    memset(b, 0xee, T_LEN);  /* the game's buffer is gone right after */
    free(b);
    if (t_flags & F_NO_IDLE) { t_sleep(40); atomic_store(&g_map_busy, 0); }  /* (it is in the middle of its work by then) */
    return taken;
}
static void slot3(int seed) { static uint8_t s[T_SLOT]; make(s, (uint32_t)seed, T_SLOT); put(0x80 + 3 * T_SLOT, s, T_SLOT); }
static void finish(void) { if (t_flags & F_NO_IDLE) t_sleep(t_slow_ms * 10 + 500); else saves_idle(0); }
static int through_game(uint8_t *b) {  /* the game's own read */
    int rc, n = -1;
    FILE *f = saves_fopen(g_save, "rb");
    if (f) { n = (int)fread(b, 1, T_SIZE + 1, f); if (!saves_fclose(f, &rc)) fclose(f); }
    return n == T_SIZE;
}
static int no(const char *what) { rt_log("NO: %s\n", what); return 3; }
#define MUST(c) do { if (!(c)) return no(#c); } while (0)
static _Thread_local int t_main;
static void on_error(const char *t, const char *m) { (void)t; rt_log("message on the %s thread: %.40s\n", t_main ? "game's" : "WRONG", m); }
static void on_fatal(const char *m) { rt_log("fatal message: %s, the file is %s\n", m, file_is(1, 0) ? "NEW" : file_is(0, 0) ? "OLD" : "BROKEN"); }
static int limited_run(void) {
    fj_settings_t s;
    sl_state_t z = {{0}, 0};
    fj_defaults(&s);
    s.saves = 4;
    sl_start(&s, &z, NULL);
    return sl_on();
}
static int step(const char *name) {
    static uint8_t b[T_SIZE + 1], m[T_SIZE];
#define IS(n) (!strcmp(name, n))
#ifndef _WIN32
    if (IS("readonly")) { MUST(chmod(g_d, 0555) == 0); map_save(1); finish(); MUST(!strcmp(t_steps, "w")); return 0; }
#endif
    if (IS("one") || IS("locked")) { map_save(1); finish(); MUST(!strcmp(t_steps, "wcr")); return 0; }
    if (IS("back")) {
        const int64_t t0 = t_now();
        MUST(map_save(1));
        const int64_t t1 = t_now();
        rt_log("%d ms\n", (int)(t1 - t0));
        MUST(t1 - t0 < t_slow_ms / 2 && file_is(0, 0));
        finish();
        MUST(t_now() - t0 >= t_slow_ms);
        return 0;
    }
    if (IS("three")) {
        map_save(1);
        while (THREAD && !atomic_load(&t_nsteps)) t_sleep(1);
        map_save(2); map_save(3); finish();
        MUST(!strcmp(t_steps, THREAD ? "wcrwcr" : "wcrwcrwcr"));
        return 0;
    }
    if (IS("read")) { map_save(1); MUST(through_game(b) && is(b, 1, 0)); finish(); return 0; }
    if (IS("slot")) { map_save(1); slot3(77); finish(); return 0; }
    if (IS("slot-map")) { map_save(1); slot3(77); map_save(2); finish(); return 0; }
    if (IS("load")) {
        map_save(1);
        saves_load_check(g_save);
        MUST(read_file(g_save, b) == T_SIZE);  /* (without saves_fopen: the check itself has waited) */
        saves_after_load("save.bin", g_save, b, T_SIZE);
        MUST(is(b, 1, 0));
        finish();
        return 0;
    }
    if (IS("chapter")) {  /* what the title's page asks for reads the file by itself, too */
        FILE *f = fopen(g_save, "rb+");
        MUST(f && fseek(f, T_AT, SEEK_SET) == 0 && fputc(0, f) == 0 && fclose(f) == 0);  /* no suspend save yet */
        map_save(1);
        MUST(saves_resume_quick() == 1);
        finish();
        return 0;
    }
    if (IS("fail")) {  /* and the next one works again */
        map_save(1); finish();
        MUST(file_is(t_fail_at == T_COPY ? 1 : 0, 0) && !is_there("save.bin.tmp"));
        t_fail_at = 0;
        map_save(2); finish();
        return 0;
    }
    if (IS("hand") || IS("hand-fail")) {  /* a slot or a Quick Save: the answer is what the player is told */
        make(m, 1, T_LEN);
        t_here = 1;
        const int ok = saves_hand_save(1, T_AT, m, T_LEN);
        MUST(ok == IS("hand") && file_is(ok, 0) && !is_there("save.bin.tmp"));
        t_fail_at = 0;
        make(m, 2, T_LEN);
        MUST(saves_hand_save(1, T_AT, m, T_LEN) == 1 && file_is(2, 0));
        MUST(remove(g_save) == 0 && saves_hand_save(1, T_AT, m, T_LEN) == 0 && !is_there("save.bin"));
        return 0;
    }
    if (IS("hand-map")) {  /* a map's save is under way, the save by hand after it fails, then the next map */
        MUST(map_save(1) == THREAD);
        saves_idle(0);
        map_save(2);
        while (atomic_load(&t_nsteps) < (THREAD ? 5 : 6)) t_sleep(1);  /* its bytes and its commit are done, its rename is not */
        make(m, 77, T_SLOT);
        t_fail_hand = t_flags >> 8;  /* (the map's own save works) */
        MUST(saves_hand_save(0, 0x80 + 3 * T_SLOT, m, T_SLOT) == 0);
        MUST(file_is(2, 0) && !is_there("save.bin.tmp"));  /* the map's save is in, the slot is as it was */
        t_fail_hand = 0;
        MUST(saves_hand_save(0, 0x80 + 3 * T_SLOT, m, T_SLOT) == 1 && file_is(2, 77));
        map_save(3); finish();
        return 0;
    }
    if (IS("fail-30")) { for (int i = 1; i < 40; i++) { map_save(i); finish(); rt_log("save %d\n", i); } return 0; }
    if (IS("no-thread")) { MUST(!map_save(1) && file_is(1, 0)); MUST(!map_save(2) && file_is(2, 0)); map_save(1); return 0; }
    if (IS("fatal")) { rt_fatal_hook = on_fatal; map_save(1); rt_fatal_end("test"); }
    if (IS("error")) { map_save(1); rt_error_exit("test", "test"); }
    if (IS("limited")) {
        MUST(limited_run());
        saves_suspend(0);
        const int taken = map_save(1);
        saves_suspended(0, 1);
        MUST(!taken && file_is(0, 0));
        char p[1100];
        snprintf(p, sizeof p, "%s/place.bin", g_d);
        MUST(read_file(p, b) == T_SIZE);
        old_file(m);
        memset(m + 0x80, 0, T_SIZE - 0x80);
        make(m + T_AT, 1, T_LEN);
        MUST(!memcmp(b, m, T_SIZE));
        return 0;
    }
    if (IS("mixed")) {  /* the model beside it is the old way: every step at once */
        uint32_t x = 5;
        old_file(m);
        for (int i = 1; i <= 500; i++) {
            map_save(i);
            make(m + T_AT, (uint32_t)i, T_LEN);
            x = x * 1103515245u + 12345u;
            const unsigned r = x >> 16;
            if (r % 4 == 0) usleep(r % 3000);
            if (r % 5 == 1) { MUST(through_game(b)); if (memcmp(b, m, T_SIZE)) { rt_log("NO: read %d\n", i); return 3; } }
            if (r % 7 == 2) { slot3(i); make(slot_at(m, 3), (uint32_t)i, T_SLOT); }
        }
        finish();
        MUST(read_file(g_save, b) == T_SIZE && !memcmp(b, m, T_SIZE));
        return 0;
    }
    if (IS("other-files")) {  /* the game opens and closes files of its own while the save is under way: none of them is the save */
        char p[1100];
        snprintf(p, sizeof p, "%s/other", g_d);
        FILE *f = fopen(p, "wb");
        MUST(f && fputs("x", f) >= 0 && fclose(f) == 0);
        map_save(1);
        const int64_t t0 = t_now();
        int n = 0, rc;
        for (; t_now() - t0 < t_slow_ms - 100; n++) {
            if (t_now() - t0 > 100) for (int i = 0; i < 8; i++) MUST(!g_open[i].f);  /* (its FILE is closed by now, and Windows and macOS give the same one to the next fopen) */
            FILE *o[4];
            for (int i = 0; i < 4; i++) MUST(o[i] = saves_fopen(p, "rb"));
            for (int i = 0; i < 4; i++) { MUST(!saves_fclose(o[i], &rc)); fclose(o[i]); }
        }
        rt_log("%d times\n", n);
        MUST(n > 10);
        finish();
        MUST(!strcmp(t_steps, "wcr"));
        return 0;
    }
    if (IS("gone")) { MUST(remove(g_save) == 0); map_save(1); finish(); MUST(!is_there("save.bin") && !is_there("save.bin.tmp")); return 0; }
    return no("no such case");
}
static int child(char **a) {
    static char err[1200];
    snprintf(g_d, sizeof g_d, "%s", a[1]);
    snprintf(g_save, sizeof g_save, "%s/save.bin", g_d);
    char p[1000];
    snprintf(p, sizeof p, "%s.log", g_d);
    if (!freopen(p, "wb", stderr)) return 4;  /* (b: Windows would end the lines with \r\n, and says() looks for \n) */
    setvbuf(stderr, NULL, _IONBF, 0);
    t_slow_at = atoi(a[2]); t_slow_ms = atoi(a[3]); t_fail_at = atoi(a[4]); t_kill = atoi(a[5]); t_flags = atoi(a[6]);
    t_main = 1;
    rt_error_hook = on_error;
    if (saves_check_dir(g_d, err, sizeof err)) return no(err);
    const int r = step(a[0]);
    fflush(NULL);
    return r;
}

/* ---- the parent */
static char g_exe[4200], g_root[600];  /* (realpath wants 4096) */
static int g_fail, g_n, g_ms;
static char g_log[20000];
static int start(const char *name, int slow_at, int slow_ms, int fail, int kill, int flags) {  /* a new folder with the old file, the child; its exit code */
    static uint8_t b[T_SIZE];
    char n[5][16];
    snprintf(g_d, sizeof g_d, "%s/%02d-%s", g_root, ++g_n, name);
    snprintf(g_save, sizeof g_save, "%s/save.bin", g_d);
    mkdir(g_d, 0755);
    old_file(b);
    FILE *f = fopen(g_save, "wb");
    if (!f || fwrite(b, 1, T_SIZE, f) != T_SIZE || fclose(f) != 0) { printf("FAIL cannot write %s\n", g_save); exit(1); }
    const int v[5] = {slow_at, slow_ms, fail, kill, flags};
    for (int i = 0; i < 5; i++) snprintf(n[i], sizeof n[i], "%d", v[i]);
    char *av[] = {g_exe, "--step", (char *)name, g_d, n[0], n[1], n[2], n[3], n[4], NULL};
    const int64_t t0 = t_now();
    int rc = -1;
    fflush(stdout);
#ifdef _WIN32
    rc = (int)_spawnv(_P_WAIT, g_exe, (const char *const *)av);
#else
    const pid_t p = fork();
    if (p == 0) { execv(g_exe, av); _exit(127); }
    int st = 0;
    if (p > 0 && waitpid(p, &st, 0) == p) rc = WIFEXITED(st) ? WEXITSTATUS(st) : 1000 + WTERMSIG(st);
    if (!strcmp(name, "readonly")) chmod(g_d, 0755);
#endif
    g_ms = (int)(t_now() - t0);
    char l[1000];
    snprintf(l, sizeof l, "%s.log", g_d);
    f = fopen(l, "rb");
    const size_t k = f ? fread(g_log, 1, sizeof g_log - 1, f) : 0;
    if (f) fclose(f);
    g_log[k] = 0;
    return rc;
}
static int says(const char *t) { return strstr(g_log, t) != NULL; }
static void result(int ok, const char *what) {
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (ok) return;
    g_fail = 1;
    printf("     %s: %.600s\n", g_d, g_log);
}
/* (what a case says about the saves is looked at by the next start: the leftovers go, and nothing else changes) */
static int next_start(void) { char e[1200]; return saves_check_dir(g_d, e, sizeof e) == 0 && !is_there("save.bin.tmp"); }
static void counter(int failed, const char *what) { char t[300]; snprintf(t, sizeof t, "counter-test, must go wrong: %s", what); result(failed, t); }

int main(int argc, char **argv) {
#ifdef _WIN32
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
#endif
    if (argc == 9 && !strcmp(argv[1], "--step")) return child(argv + 2);
    g_parent = 1;
    static const char *const knobs[] = {"FFD_DIRECT_SAVES", "FFD_SAVE_KILL_BEFORE_RENAME", "FFD_TEST_SAVE_SLOW_MS", "FFD_SAVE_ON_MAIN", "FFD_LOG_MAP_SAVES", "FFD_NO_DIALOGS", "FFD_NO_ERROR_BOX",
                                        "FFD_HIDDEN_WINDOW", "FFD_TEST_SAVE_LOCK_MS", "FFD_SKIP_SAVE_CHECK"};
    for (size_t i = 0; i < sizeof knobs / sizeof *knobs; i++) unsetenv(knobs[i]);
#ifdef _WIN32
    win32_exe_path(g_exe, sizeof g_exe);
#else
    if (!realpath(argv[0], g_exe)) { printf("FAIL start it by its path\n"); return 1; }
#endif
    if (argc > 1) snprintf(g_root, sizeof g_root, "%s", argv[1]); else snprintf(g_root, sizeof g_root, "%.590s.d", g_exe);
    if (mkdir(g_root, 0755) != 0) { printf("FAIL %s: %s (a new folder is needed)\n", g_root, strerror(errno)); return 1; }
    enum { S = 300 };
    int rc = start("one", 0, 0, 0, 0, 0);
    result(rc == 0 && file_is(1, 0) && !is_there("save.bin.tmp"), "one save: its bytes are in the file, nothing else is changed; copy, commit, rename in this order");
    if (THREAD) {
        rc = start("back", T_COMMIT, S, 0, 0, 0);
        result(rc == 0 && file_is(1, 0) && says("on a thread of its own"), "the game goes on at once, the drive may take its time");
    }
    rc = start("three", T_COMMIT, S, 0, 0, 0);
    result(rc == 0 && file_is(3, 0), "three at once: the newest is in the file, a waiting one is replaced");
    static const char *const waits[][2] = {{"read", "a read right after it gets the new bytes"}, {"slot", "a slot saved right after it: both are in the file"},
        {"slot-map", "... and the next map after that: all three"}, {"load", "the title's load right after it: the new bytes, no slot is hidden"}, {"chapter", "what Resume can load, asked right after it"}};
    static const int after[][2] = {{1, 0}, {1, 77}, {2, 77}, {1, 0}, {1, 0}};
    int ok = 1;
    for (int i = 0; i < 5; i++) {  /* met in the middle of the copy, and at the drive */
        ok = 1;
        for (int k = 0; k < 2 && ok; k++) {
            rc = start(waits[i][0], k ? T_COMMIT : T_COPY, k ? S : 100, 0, 0, 0);
            ok = rc == 0 && file_is(after[i][0], after[i][1]) && !is_there("save.bin.tmp") && !says("damaged");
        }
        result(ok, waits[i][1]);
    }
    ok = 1;
    for (int k = 1; k <= 4 && ok; k++) { rc = start("one", 0, 0, 0, k, 0); ok = rc == 9 && file_is(k == 4, 0) && next_start() && file_is(k == 4, 0); }
    result(ok, "killed in the middle of the bytes, before the commit, before and after the rename: the old file or the new one, whole");
    static const char *const fails[] = {"", "no room for the copy: written in place, as ever", "the bytes cannot be written: the old file stays, a line in the log, the next one works", "the commit fails: the same",
                                        "the rename fails: the same"};
    for (int k = T_COPY; k <= T_RENAME; k++) {
        rc = start("fail", 0, 0, k, 0, 0);
        result(rc == 0 && file_is(2, 0) && says(k == T_COPY ? "writing in place" : "the previous file is unchanged") && (k == T_COPY || !THREAD || says("NOT WRITTEN")), fails[k]);
    }
    ok = 1;
    for (int k = 0; k <= T_COPY && ok; k++) { rc = start("hand", 0, 0, k, 0, 0); ok = rc == 0; }
    result(ok, "a save by hand: the answer is yes, also without room for the copy; with save.bin gone it is no");
    static const char *const named[] = {"", "", "(Quick Save, writing failed, error ", "(Quick Save, the commit failed, error ", "(Quick Save, the swap failed, error "};
    ok = 1;
    for (int k = T_WRITE; k <= T_RENAME && ok; k++) { rc = start("hand-fail", 0, 0, k, 0, 0); ok = rc == 0 && says(named[k]) && says("(Quick Save, opening failed"); }
    result(ok, "a save by hand whose bytes, commit or rename fail: the answer is no, a line in the log names the step, the old file stays, the next one works");
    ok = 1;
    for (int k = T_WRITE; k <= T_RENAME && ok; k++) { rc = start("hand-map", T_RENAME, S, 0, 0, k << 8); ok = rc == 0 && file_is(3, 77) && says("NOT WRITTEN (slot, "); }
    result(ok, "a save by hand that fails while a map's save is under way: that one is in the file, a second try and the next map come on top");
    rc = start("fail-30", 0, 0, T_WRITE, 0, 0);
    result(rc == 1 && file_is(0, 0) && says("message on the game's thread") && !says("WRONG") && says("save 29\n") && !says("save 31\n"), "30 in a row cannot be written: the message, from the game's thread");
    rc = start("no-thread", 0, 0, 0, 0, F_NO_THREAD);
    result(rc == 0 && file_is(1, 0) && !says("own thread"), "the system gives no thread: the old way, at once");
    if (THREAD) {
        setenv("FFD_SAVE_ON_MAIN", "1", 1);
        rc = start("no-thread", 0, 0, 0, 0, 0);
        unsetenv("FFD_SAVE_ON_MAIN");
        result(rc == 0 && file_is(1, 0) && says("while the game waits"), "FFD_SAVE_ON_MAIN=1: the old way");
    }
    rc = start("fatal", T_COMMIT, S, 0, 0, 0);
    result(rc == 1 && file_is(1, 0) && says("the file is NEW"), "a FATAL right after it: the save is written before the message");
    if (THREAD) {
        rc = start("fatal", T_COMMIT, 8000, 0, 0, 0);
        result(rc == 1 && file_is(0, 0) && g_ms >= 1900 && g_ms < 6000 && next_start() && file_is(0, 0), "... and a drive that does not answer: two seconds, then the message; the old file is whole");
    }
    rc = start("error", T_COMMIT, S, 0, 0, 0);
    result(rc == 1 && file_is(1, 0), "an error that ends the game right after it: the save is written");
    rc = start("limited", 0, 0, 0, 0, 0);
    result(rc == 0 && file_is(0, 0) && !says("on a thread"), "limited saving: place.bin at once, save.bin is not touched, no thread");
    rc = start("mixed", T_COMMIT, 1, 0, 0, F_QUICK);
    result(rc == 0, "500 saves with reads and slots in between: every read and the end as with the old way");
    if (THREAD) {
        rc = start("other-files", T_RENAME, S, 0, 0, 0);
        result(rc == 0 && file_is(1, 0), "other files opened and closed meanwhile: none is taken for the save");
    }
    rc = start("gone", 0, 0, 0, 0, 0);
    result(rc == 0, "save.bin is gone: nothing is made, the game goes on");
#ifdef _WIN32
    setenv("FFD_TEST_SAVE_LOCK_MS", "200", 1);
    rc = start("locked", 0, 0, 0, 0, 0);
    unsetenv("FFD_TEST_SAVE_LOCK_MS");
    result(rc == 0 && file_is(1, 0) && says("held open") && says("replaced after"), "another program holds the file for a moment: written after it");
#else
    if (geteuid() != 0) {
        rc = start("readonly", 0, 0, 0, 0, 0);
        result(rc == 0 && file_is(1, 0) && says("writing in place"), "a folder that takes no new file: written in place, as ever");
    }
#endif
    if (THREAD) {
        for (int i = 0; i < 5; i++) {
            rc = start(waits[i][0], T_COPY, 100, 0, 0, F_NO_IDLE);
            char t[200];
            snprintf(t, sizeof t, "nobody waits: %s", waits[i][1]);
            counter(!(rc == 0 && file_is(after[i][0], after[i][1])), t);
        }
        rc = start("error", T_COMMIT, S, 0, 0, F_NO_IDLE);
        counter(rc == 1 && file_is(0, 0), "nobody waits: an error that ends the game");
        rc = start("fatal", T_COMMIT, S, 0, 0, F_NO_IDLE);
        counter(rc == 1 && !says("the file is NEW"), "nobody waits: a FATAL");
    }
    rc = start("one", 0, 0, 0, 0, F_NO_COMMIT);
    counter(rc == 3 && says("NO: "), "no commit before the rename");
    setenv("FFD_DIRECT_SAVES", "1", 1);
    rc = start("one", 0, 0, 0, 1, 0);
    unsetenv("FFD_DIRECT_SAVES");
    counter(rc == 9 && !file_is(0, 0) && !file_is(1, 0), "without the copy beside the file, killed in the middle: a broken file");
    return g_fail;
}
