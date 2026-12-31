/* Save files (docs/NOTES.md "Saves"): crash-safe writes, the save folder check, and loadSaveFile's error path. Shared, plain C: both engines
 * link this file (1.2.0 runtime, 1.1.3 v113core); the engine entry points are thin glue: 1.2.0 `rt_host_replace` (saves_rt.c, the
 * generator's HOST_REPLACE of 0x38123c), 1.1.3 the loadSaveFile call hook (hooks113.c, 0x7cf4c). saves113.c was folded in here (12-10).
 *
 * The game writes save.bin / ffl.bin with plain stdio (docs/decomp/SAVES.md): fopen "wb" rewrites a whole file,
 * fopen "rb+" + fseek + fwrite patches a slot in place. A kill or a full disk in the middle of either leaves a
 * damaged file. Here every guest write open of an existing regular file goes to <name>.tmp instead (a copy of the
 * file for "r+"); fclose flushes, syncs and renames it over the file, so the file is either the old one or the new
 * one. If anything fails, the temporary file is removed and the old file stays. A "w" rewrite of a non-empty file
 * (the game wipes a save.bin of the wrong size at boot) first keeps the old file as <name>.bak. The open-file table is
 * locked: 1.1.3's guest threads open files concurrently.
 *
 * loadSaveFile throws a C++ int when a file can't be opened (1) or read whole (0x65). The game's only catch (the render
 * JNI function) turns it into a Java exception, and MainActivity shows an "Error" dialog with "Error Code N" whose OK
 * ends the app. Neither engine can unwind guest frames, so the host checks the read first (saves_load_check) and shows
 * that dialog itself. After a good read of save.bin (saves_after_load), slots whose checksum fails are marked as not
 * valid in the copy the game gets (never on disk), and so are slots the game cannot play (savecheck.h): it lists a slot without looking.
 * save.bin is copied to save.bin.damaged first, and the player is told (saves_notice_hook);
 * and a save.bin the title is about to wipe (system byte 5 != 3 with used slots) is first copied to save.bin.bak.
 *
 * The save the game makes by itself on every map is written on a thread of its own (saves_map_save): copying the file and waiting for the
 * drive stopped the picture for 30 ms and more. Whatever else touches the save folder waits first until that write is over (saves_idle). */
#define _GNU_SOURCE
#include "win32.h"
#include "saves.h"
#include "savecheck.h"
#include "savelimit.h"

#include <stdatomic.h>

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#define fseek _fseeki64
#define ftell _ftelli64
#else
#include <fcntl.h>
#include <pthread.h>
#include <unistd.h>
#endif
#include "testhooks.h"  /* test_getenv: compiled out of release builds (Fable 6.3) */

void (*rt_error_hook)(const char *title, const char *msg);
void (*rt_fatal_hook)(const char *detail);
void (*saves_notice_hook)(const char *title, const char *msg);

static int env_on(const char *name) { const char *v = getenv(name); return v && *v && strcmp(v, "0"); }
static int test_env_on(const char *name) { const char *v = test_getenv(name); return v && *v && strcmp(v, "0"); }  /* testhooks.h */

int rt_no_dialogs(void) { return env_on("FFD_NO_DIALOGS") || env_on("FFD_NO_ERROR_BOX"); }
int rt_no_boxes(void) { return rt_no_dialogs() || env_on("FFD_HIDDEN_WINDOW"); }

void rt_error_exit(const char *title, const char *fmt, ...) {
    char msg[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    fprintf(stderr, "ERROR: %s: %s\n", title, msg);
    fflush(stderr);
#ifdef _WIN32
    win32_log_drain(1000);  /* the log file gets this line before the process ends (Fable A4) */
#endif
    if (rt_error_hook && !rt_no_dialogs()) rt_error_hook(title, msg);
    saves_idle(5000);
    _exit(1);  /* not exit(): this can run inside a guest call, and static destructors (GPU, audio) would crash */
}

static void wait_forever(void) {
    for (;;) {
#ifdef _WIN32
        Sleep(1000);
#else
        sleep(1);
#endif
    }
}
static atomic_int g_fatal;        /* a FATAL ended the game: its message may stay on screen for minutes, so ... */
static __thread int g_fatal_here;
static _Thread_local int g_map_here;  /* this is the thread of saves_map_save */
/* ... no other thread writes a save from the broken state. (The map's save was handed over before the fault: its thread finishes it) */
static void no_save_after_fatal(void) { if (atomic_load(&g_fatal) && !g_fatal_here && !g_map_here) wait_forever(); }
void rt_fatal_end(const char *detail) {
    fflush(stderr);
#ifdef _WIN32
    win32_log_drain(1000);  /* the log file gets the FATAL line before the process ends (Fable A4) */
#endif
    if (g_fatal_here) abort();
    if (atomic_exchange(&g_fatal, 1)) wait_forever();  /* the first one is shown */
    g_fatal_here = 1;
    saves_idle(2000);
    if (!rt_fatal_hook) abort();
    rt_fatal_hook(detail);  /* (FFD_NO_DIALOGS: only a line on stderr) */
#ifdef _WIN32
    win32_log_drain(1000);
#endif
    if (rt_no_boxes()) abort();
    _exit(1);
}

/* ------------------------------------------------------------------ crash-safe writes */

typedef struct { FILE *f; char path[1024], tmp[1040]; int backup, whole; } tracked_t;
static tracked_t g_open[8];  /* a slot is taken while path[0] != 0 */
static atomic_flag g_open_lock = ATOMIC_FLAG_INIT;
static void lock(void) { while (atomic_flag_test_and_set_explicit(&g_open_lock, memory_order_acquire)) {} }
static void unlock(void) { atomic_flag_clear_explicit(&g_open_lock, memory_order_release); }

static int copy_file(const char *from, const char *to) {
    FILE *in = fopen(from, "rb");
    if (!in) return -1;
    FILE *out = fopen(to, "wb");
    if (!out) { fclose(in); return -1; }
    char buf[65536];
    size_t n;
    int bad = 0;
    while ((n = fread(buf, 1, sizeof buf, in)) > 0)
        if (fwrite(buf, 1, n, out) != n) { bad = 1; break; }
    bad |= ferror(in) != 0;
    fclose(in);
    bad |= fclose(out) != 0;
    if (bad) remove(to);
    return bad ? -1 : 0;
}

static struct { int direct, kill, slow, log; } g_test;  /* the test knobs, read once on the game's thread (the map's thread asks for no environment) */
static void test_knobs(void) {
    static int done;
    if (done || g_map_here) return;
    done = 1;
    g_test.direct = test_env_on("FFD_DIRECT_SAVES");           /* the game's own in-place writes */
    g_test.kill = test_env_on("FFD_SAVE_KILL_BEFORE_RENAME");  /* die with the new data only in .tmp */
    const char *v = test_getenv("FFD_TEST_SAVE_SLOW_MS");      /* the map's own save takes N ms longer, on its thread */
    g_test.slow = v ? atoi(v) : 0;
    g_test.log = test_env_on("FFD_LOG_MAP_SAVES");             /* a line for every one of them */
}
static int sync_file(FILE *f) {
    if (g_map_here && g_test.slow > 0) usleep((unsigned)g_test.slow * 1000u);
#ifdef _WIN32
    return _commit(_fileno(f));
#else
    return fsync(fileno(f));
#endif
}

#ifdef _WIN32
static DWORD WINAPI test_unlock(void *held) { Sleep((DWORD)atoi(test_getenv("FFD_TEST_SAVE_LOCK_MS"))); CloseHandle((HANDLE)held); return 0; }  /* TEST (below); two threads swap files */
#endif
static int replace(const char *tmp, const char *path) {
#ifdef _WIN32
    {   /* TEST (test builds): FFD_TEST_SAVE_LOCK_MS=N holds the target open as antivirus would (no FILE_SHARE_DELETE) for N ms */
        const char *tl = test_getenv("FFD_TEST_SAVE_LOCK_MS");
        HANDLE held = tl && *tl ? CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL) : INVALID_HANDLE_VALUE;
        if (held != INVALID_HANDLE_VALUE) {
            HANDLE th = CreateThread(NULL, 0, test_unlock, held, 0, NULL);
            if (th) CloseHandle(th); else CloseHandle(held);
            rt_log("[save] test: %s held open for %s ms\n", path, tl);
        }
    }
    /* Fable D1 (owner 12-21, v0.7.6): another program (antivirus, a sync client, a save editor) may hold save.bin for a moment without
     * FILE_SHARE_DELETE; one failed rename used to drop the save silently. Retry about 500 ms on sharing / access errors; log why */
    for (int i = 0; i < 10; i++) {
        if (MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            if (i) rt_log("[save] %s replaced after %d retries (the file was in use)\n", path, i);
            return 0;
        }
        DWORD e = GetLastError();
        if (e != ERROR_SHARING_VIOLATION && e != ERROR_ACCESS_DENIED && e != ERROR_LOCK_VIOLATION) {
            rt_log("[save] replacing %s failed: Windows error %lu\n", path, (unsigned long)e);
            errno = e == ERROR_DISK_FULL || e == ERROR_HANDLE_DISK_FULL ? ENOSPC : EIO;
            return -1;
        }
        Sleep(50);
    }
    rt_log("[save] replacing %s failed: the file stayed in use for 500 ms (Windows error %lu)\n", path, (unsigned long)GetLastError());
    errno = EACCES;
    return -1;
#else
    if (rename(tmp, path) != 0) return -1;
    char dir[1024];  /* make the rename itself durable */
    snprintf(dir, sizeof dir, "%s", path);
    char *s = strrchr(dir, '/');
    if (s) *s = 0; else snprintf(dir, sizeof dir, ".");
    int fd = open(dir, O_RDONLY);
    if (fd >= 0) { fsync(fd); close(fd); }
    return 0;
#endif
}

/* The game retries a failed boot write (makeSaveFile, CreateUUIDFile) every frame for ever: a white screen. Many
 * failures of one file within a few seconds are that loop (a full disk, a folder gone read-only): say so and stop. */
static atomic_int g_map_bad, g_map_err;  /* map saves that failed on their thread and their errno, for the game's thread */
static int g_write_bad;  /* a save file could not be opened for writing or not written, since saves_suspend */
static void write_failed(const char *path, int err, int now_fatal) {
    static char last[1024];
    if (g_map_here) { atomic_store(&g_map_err, err); atomic_fetch_add(&g_map_bad, 1); return; }  /* saves_map_save reports it next time */
    g_write_bad = 1;
    static int count;
    static time_t first;
    time_t now = time(NULL);
    if (strcmp(last, path) || now - first > 10) { snprintf(last, sizeof last, "%s", path); count = 0; first = now; }
    if (++count < 30 && !now_fatal) return;
    rt_error_exit("Final Fantasy Dimensions", "The game can't write its save file:\n%s\n(%s)\n\nThe disk may be full, or the folder "
                  "can't be written. Free some space or fix the folder, then start the game again.", path, strerror(err));
}

static FILE *open_direct(const char *path, const char *mode) {
    FILE *f = fopen(path, mode);
    if (!f && (mode[0] == 'w' || strchr(mode, '+'))) write_failed(path, errno, 0);
    return f;
}

/* The longest name the games add is 1.1.3's pack (53 letters), so a folder up to 120 always fits and is given as it is: 1.1.3 broke above 182
 * letters of data folder (the pack's path), 1.2.0 above 206 in a run (saves/storage/fldchr*.dat). The games only ever fopen what they build. */
enum { DIR_AS_IT_IS = 120 };
static char g_long_dir[2][1100];
const char *saves_dir_for_game(int slot, const char *dir) {
    static const char *const alias[2] = {"/ffd-dir-0", "/ffd-dir-1"};
    size_t n = strlen(dir);
    if (n <= DIR_AS_IT_IS || n >= sizeof g_long_dir[0]) return dir;
    /* The folder is kept without the slashes at its end: the games put their own slash between it and a file's name, and 1.1.3's pack
     * folder comes as ".../assets/". The doubled slash made the pack's path one letter longer than the import had checked: with a data
     * folder of exactly 187 letters it was 260, one more than Windows opens, and 1.1.3 stopped at its start (12-25) */
    while (n > 1 && (dir[n - 1] == '/'
#ifdef _WIN32
                     || dir[n - 1] == '\\'
#endif
                     )) n--;
    if (strlen(g_long_dir[slot]) != n || strncmp(g_long_dir[slot], dir, n)) {
        snprintf(g_long_dir[slot], sizeof g_long_dir[slot], "%.*s", (int)n, dir);
        rt_log("[save] %s is long: the game knows it as %s\n", g_long_dir[slot], alias[slot]);
    }
    return alias[slot];
}
const char *saves_real_path(const char *path, char *buf, size_t n) {
    if (strncmp(path, "/ffd-dir-", 9) || (path[9] != '0' && path[9] != '1') || !g_long_dir[path[9] - '0'][0]) return path;
    if (path[10] && path[10] != '/') return path;
    snprintf(buf, n, "%s%s", g_long_dir[path[9] - '0'], path + 10);
    return buf;
}

#define SAVE_SIZE 260000
#define SLOT0 0x80
#define SLOT_SIZE 0x3b5c
/* ---- limited saving (saves.h): place.bin */
enum { PLACE_AT = SLOT0 + 15 * SLOT_SIZE, PLACE_SIZE = 0x5a9d };
static char g_dir[1000];  /* the save folder (saves_check_dir) */
static int g_place, g_pick, g_go, g_quick;
/* All of this belongs on the game's thread. 1.1.3 runs the sound's Update on a thread of its own, and a save loaded there was freed twice (12-24). No test with the
 * fixed clock can show such a mistake (the sound then runs in step with the frames), so the program says it itself: tools/smoke/save-limit.sh looks for FAULT */
static void one_thread(const char *what) {
    static _Thread_local char me;
    static char *home;
    if (!home) home = &me;
    else if (home != &me) rt_log("[save] limited: FAULT: %s runs on another thread\n", what);
}
int (*saves_resume_hook)(int have, int quick_left);
static void place_name(char *out, size_t n, const char *name) { snprintf(out, n, "%s/%s", g_dir, name); }
int saves_path(char *out, size_t n, const char *name) { place_name(out, n, name); return g_dir[0] != 0; }
static int slot16(const char *name, uint8_t *slot) {  /* 1 = there and whole */
    char p[1200];
    saves_idle_game();
    place_name(p, sizeof p, name);
    FILE *f = fopen(p, "rb");
    if (!f) return 0;
    const int ok = fseek(f, PLACE_AT, SEEK_SET) == 0 && fread(slot, 1, PLACE_SIZE, f) == PLACE_SIZE;
    fclose(f);
    return ok && slot[0] == 3 && save_slot_whole(slot);
}
int saves_put(const char *name, const void *bytes, size_t n) {
    char p[1024], tmp[1034];
    if (!g_dir[0]) return ENOENT;
    place_name(p, sizeof p, name);
    snprintf(tmp, sizeof tmp, "%s.tmp", p);
    no_save_after_fatal();
    errno = 0;
    FILE *f = fopen(tmp, "wb");
    int bad = !f || fwrite(bytes, 1, n, f) != n || fflush(f) != 0 || sync_file(f) != 0;
    int err = errno;
    if (f && fclose(f) != 0 && !bad) { bad = 1; err = errno; }
    if (!bad && replace(tmp, p) != 0) { bad = 1; err = errno; }
    if (bad && f) remove(tmp);
    return !bad ? 0 : err ? err : EIO;
}
static int place_write(const uint8_t *slot) {  /* a new place.bin with this slot (NULL = none yet): written beside it, then swapped. 0 ok */
    char from[1024];
    uint8_t *b = calloc(1, SAVE_SIZE);
    if (!b) return -1;
    place_name(from, sizeof from, "save.bin");
    FILE *f = fopen(from, "rb");
    if (f) { if (fread(b, 1, SLOT0, f) != SLOT0) memset(b, 0, SLOT0); fclose(f); }
    if (slot) memcpy(b + PLACE_AT, slot, PLACE_SIZE);
    const int err = saves_put("place.bin", b, SAVE_SIZE);
    if (err) rt_log("[save] place.bin could not be written (%s)\n", strerror(err));
    free(b);
    return err ? -1 : 0;
}
/* TEST FFD_TEST_KILL_AT=<n>: the program ends at the n-th of these points: 1 a new Quick Save's count is reset, 2 the Quick Save is written, 3 it is place.bin
 * too, 4 a loaded Quick Save is place.bin, 5 its load is counted, 6 a slot is written, 7 it is counted, 8 the party has fallen, 9 the Game Over is known, 10 the party has
 * fallen in a battle that the story goes on from */
void saves_test_kill(int at) {
    const char *v = test_getenv("FFD_TEST_KILL_AT");
    if (!v || atoi(v) != at) return;
    rt_log("[save] FFD_TEST_KILL_AT %d\n", at);
    fflush(stderr);
    _exit(9);
}
static int g_quick_had;  /* the loads used of the Quick Save that a new one is about to replace */
void saves_suspend(int quick) {
    if (!sl_on()) return;
    one_thread("SaveSuspendData");
    g_place = !quick;
    g_write_bad = 0;
    if (quick && test_getenv("FFD_TEST_QUICK_READONLY")) {  /* TEST: save.bin became read-only while the game runs (at a start it would be refused): the real open then fails */
        char p[1024];
        place_name(p, sizeof p, "save.bin");
        rt_log("[save] FFD_TEST_QUICK_READONLY: %d\n", chmod(p, 0444));
    }
    g_quick_had = quick ? sl_quick_new() : 0;
    if (quick) saves_test_kill(1);
}
void saves_suspended(int quick, int ok) {
    static uint8_t s[PLACE_SIZE];
    if (!sl_on()) return;
    g_place = 0;
    /* the game's own answer does not tell every failure (it does not look at what closing the file says): ours does (write_failed) */
    ok = ok && !g_write_bad;
    if (quick) saves_test_kill(2);
    if (quick && ok && slot16("save.bin", s)) place_write(s);  /* the player is there now: going on from here costs no load */
    if (quick && !ok) sl_quick_back(g_quick_had);  /* the Quick Save from before is still the one in save.bin: it does not get its loads back */
    g_quick_had = 0;
    if (quick) saves_test_kill(3);
    rt_log("[save] limited: %s%s\n", quick ? "a Quick Save" : "where you are, in place.bin", ok ? "" : ": NOT WRITTEN");
}
int saves_resume_have(void) {
    static uint8_t s[PLACE_SIZE];
    return (slot16("place.bin", s) ? SAVES_PLACE : 0) | (sl_quick_left() && slot16("save.bin", s) ? SAVES_QUICK : 0);
}
static int resume_source(void) {
    const int have = saves_resume_have();
    return have & g_pick ? g_pick : have & SAVES_PLACE ? SAVES_PLACE : have;
}
int saves_resume_quick(void) { static uint8_t s[PLACE_SIZE]; return slot16("save.bin", s); }
int saves_resume_chapter(void) {
    static uint8_t s[PLACE_SIZE];
    const int from = resume_source();
    if (from && slot16(from == SAVES_PLACE ? "place.bin" : "save.bin", s)) return s[0x13];
    char p[1024];
    uint8_t last, h[0x14];
    saves_idle_game();
    place_name(p, sizeof p, "save.bin");
    FILE *f = fopen(p, "rb");
    if (!f) return -1;
    const int ok = fseek(f, 0x0d, SEEK_SET) == 0 && fread(&last, 1, 1, f) == 1 && last < 15 && fseek(f, SLOT0 + (long)last * SLOT_SIZE, SEEK_SET) == 0 && fread(h, 1, sizeof h, f) == sizeof h && h[0] == 3;
    fclose(f);
    return ok ? h[0x13] : -1;
}
int saves_resume_ask(void) {
    if (!sl_on()) return 0;
    one_thread("the title's Resume");
    if (g_go) { g_go = 0; return 0; }  /* the player has just chosen */
    g_pick = 0;
    const int have = saves_resume_have();
    const char *v = test_getenv("FFD_TEST_RESUME");  /* TEST place / quick: chosen without the window */
    if (v && *v) { g_pick = strcmp(v, "quick") ? SAVES_PLACE : SAVES_QUICK; return 0; }
    if (!(have & SAVES_QUICK) || (have == SAVES_QUICK && sl_quick_left() < 0)) return 0;  /* one thing, and it costs nothing */
    return saves_resume_hook && saves_resume_hook(have, sl_quick_left());
}
void saves_resume_pick(int which) { g_pick = which; g_go = which != 0; }
int saves_resume_go(void) {
    if (g_go) one_thread("the window's answer");
    return g_go;
}
void saves_resume_load(void) {
    static uint8_t s[PLACE_SIZE];
    if (!sl_on()) return;
    one_thread("LoadSuspendData");
    if (resume_source() == SAVES_QUICK && slot16("save.bin", s)) {
        place_write(s);
        g_quick = 1;
        saves_test_kill(4);
    }
}
void saves_resume_loaded(int ok) {
    if (!sl_on()) return;
    if (ok && g_quick) { sl_quick_load(); saves_test_kill(5); }
    rt_log("[save] limited: %s %s, loads left: %d\n", g_quick ? "the Quick Save" : "where you were", ok ? "is loaded" : "could NOT be loaded", sl_quick_left());
    if (ok) g_pick = 0;  /* both are the same spot now */
    g_quick = 0;
}
void saves_over(int what) {
    char p[1200], lost[1200];
    if (sl_on()) one_thread("a lost battle");
    if (!sl_over_ends()) return;
    place_name(p, sizeof p, "place.bin");
    place_name(lost, sizeof lost, "place.lost");
    struct stat st;
    if (what == SAVES_FALLEN) { if (stat(p, &st) == 0) { remove(lost); if (rename(p, lost) == 0) rt_log("[save] limited: the party has fallen\n"); } saves_test_kill(8); }
    else if (what == SAVES_ON) { if (stat(lost, &st) == 0 && stat(p, &st) != 0 && rename(lost, p) == 0) rt_log("[save] limited: the story goes on\n"); }
    else { remove(p); remove(lost); rt_log("[save] limited: Game Over\n"); saves_test_kill(9); }
}
static int is_save_file(const char *path) {  /* .../save.bin, .../place.bin: what the map's save writes or stands in for */
    const size_t n = strlen(path);
    return (n > 8 && !strcmp(path + n - 9, "/save.bin")) || (n > 9 && !strcmp(path + n - 10, "/place.bin"));
}
FILE *saves_fopen(const char *path, const char *mode) {
    char real[1400];
    path = saves_real_path(path, real, sizeof real);
    if (is_save_file(path)) saves_idle_game();
    char place[1024];
    const size_t pl = strlen(path);
    if (g_place && mode[0] == 'r' && strchr(mode, '+') && pl > 8 && !strcmp(path + pl - 9, "/save.bin")) {
        struct stat ps;
        place_name(place, sizeof place, "place.bin");
        if (stat(place, &ps) != 0) place_write(NULL);
        path = place;  /* (it cannot be made: the game's own open fails, as with a save.bin that is gone; the Quick Save is never written over) */
    }
    int w = mode[0] == 'w', rp = mode[0] == 'r' && strchr(mode, '+');
    test_knobs();
    if (w || rp) no_save_after_fatal();
    if (!(w || rp) || g_test.direct) return fopen(path, mode);
    struct stat st;
    int exists = stat(path, &st) == 0;
    /* Whatever the game's own open would refuse (missing for r+, not a file, read-only), it still refuses. */
    if (exists && !S_ISREG(st.st_mode)) return open_direct(path, mode);
    if (rp && (!exists || access(path, 6 /* R_OK | W_OK */) != 0)) return open_direct(path, mode);
    if (w && exists && access(path, 2 /* W_OK */) != 0) return open_direct(path, mode);
    lock();
    int slot = -1;
    for (int i = 0; i < 8; i++) if (!g_open[i].f && !g_open[i].path[0]) { slot = i; break; }
    if (slot < 0) { unlock(); return open_direct(path, mode); }
    tracked_t *t = &g_open[slot];
    snprintf(t->path, sizeof t->path, "%s", path);  /* reserves the slot */
    unlock();
    snprintf(t->tmp, sizeof t->tmp, "%s.tmp", path);
    t->backup = w && exists && st.st_size > 0;
    t->whole = w;
    FILE *f = NULL;
    if (rp && copy_file(path, t->tmp) != 0) {  /* no room for the copy: patch in place as the game does */
        rt_log("[save] %s: no temporary copy (%s); writing in place\n", path, strerror(errno));
        remove(t->tmp);
    } else if (!(f = fopen(t->tmp, mode)))  /* folder not writable: as the game's own open */
        remove(t->tmp);
    lock();
    if (f) t->f = f; else t->path[0] = 0;
    unlock();
    return f ? f : open_direct(path, mode);
}

static _Thread_local struct { const char *step; int err; } g_close;  /* what failed in the last saves_fclose of this thread, for the line in the log */
/* -> 1 when `f` was a tracked save file (closed here, *rc = fclose's result), else 0. */
int saves_fclose(FILE *f, int *rc) {
    tracked_t *t = NULL;
    lock();
    for (int i = 0; i < 8; i++) if (g_open[i].f == f) { t = &g_open[i]; break; }
    unlock();
    if (!t) return 0;
    no_save_after_fatal();
    int bad = fflush(f) != 0 || ferror(f);
    const char *step = "writing";
    if (!bad && sync_file(f) != 0) { bad = 1; step = "the commit"; }
    int err = errno;
    /* From fclose on another thread can get this same FILE for a file of its own, and its close must not find it here: it would swap this file in, half way
     * (the slot stays taken by its path) */
    lock();
    t->f = NULL;
    unlock();
    if (fclose(f) != 0 && !bad) { bad = 1; err = errno; step = "closing"; }
    if (!bad && t->backup) {
        char bak[1040];
        snprintf(bak, sizeof bak, "%s.bak", t->path);
        if (copy_file(t->path, bak) == 0) rt_log("[save] %s is rewritten; the old file is kept as %s\n", t->path, bak);
    }
    if (!bad && g_test.kill) {
        rt_log("[save] FFD_SAVE_KILL_BEFORE_RENAME: exit before replacing %s\n", t->path);
        fflush(stderr);
        _exit(9);
    }
    no_save_after_fatal();
    if (!bad && replace(t->tmp, t->path) != 0) { bad = 1; err = errno; step = "the swap"; }
    if (bad) {
        g_close.step = step; g_close.err = err;
        remove(t->tmp);
        fprintf(stderr, "[save] writing %s failed (%s); the previous file is unchanged\n", t->path, strerror(err));
        /* A whole-file rewrite is the boot's makeSaveFile / CreateUUIDFile: the game goes on as if it worked and then
         * reads past the end of a short save.bin. Stop with the reason instead (the old file is still there). */
        write_failed(t->path, err, t->whole);
    }
    *rc = bad ? EOF : 0;
    lock();
    t->path[0] = 0;
    unlock();
    return 1;
}

/* ------------------------------------------------------------------ the game's own save on every map, on a thread of its own
 *
 * One save can wait, a newer one takes its place; one is written at a time, with the same steps as every other save (copy, commit, rename). The game's thread
 * copies 23 KB and goes on. It does not look at the answer of this save, so nothing is lost by not having one yet. A kill before the write is over costs
 * this one save, the one from the map before is still there whole. */
static struct {
    pthread_mutex_t m;
    pthread_cond_t cv;
    uint8_t b[PLACE_SIZE];
    long at;
    size_t n;
    int waiting;
} g_map = {.m = PTHREAD_MUTEX_INITIALIZER, .cv = PTHREAD_COND_INITIALIZER};
static atomic_int g_map_busy;  /* one waits or is being written */

static void *map_thread(void *u) {
    static uint8_t b[PLACE_SIZE];
    char p[1024];
    (void)u;
    g_map_here = 1;
    place_name(p, sizeof p, "save.bin");
    pthread_mutex_lock(&g_map.m);
    for (;;) {
        while (!g_map.waiting) {
            atomic_store(&g_map_busy, 0);
            pthread_cond_wait(&g_map.cv, &g_map.m);
        }
        const long at = g_map.at;
        const size_t n = g_map.n;
        memcpy(b, g_map.b, n);
        g_map.waiting = 0;
        pthread_mutex_unlock(&g_map.m);
        const int before = atomic_load(&g_map_bad);
        FILE *f = saves_fopen(p, "rb+");  /* as the game does it */
        if (f) {
            int rc = 0, bad = fseek(f, at, SEEK_SET) != 0 || fwrite(b, 1, n, f) != n;
            if (!saves_fclose(f, &rc)) rc = fclose(f);
            if ((bad || rc) && atomic_load(&g_map_bad) == before) write_failed(p, errno, 0);  /* (written in place) */
        }
        const int ok = atomic_load(&g_map_bad) == before;
        if (!ok || g_test.log) rt_log("[save] the map's own save: %s\n", ok ? "written" : "NOT WRITTEN");
        pthread_mutex_lock(&g_map.m);
    }
    return NULL;
}
int saves_map_save(long at, const void *bytes, size_t n) {
    static int way = -1;  /* 1 = the thread is there */
    if (sl_on() || n > sizeof g_map.b) return 0;
    if (way < 0) {
        pthread_t t;
        test_knobs();
        way = !test_env_on("FFD_SAVE_ON_MAIN") && !g_test.direct && g_dir[0] && pthread_create(&t, NULL, map_thread, NULL) == 0;
        rt_log("[save] the map's own save is written %s\n", way ? "on a thread of its own" : "while the game waits");
    }
    if (!way) return 0;
    no_save_after_fatal();
    for (int k = atomic_exchange(&g_map_bad, 0); k > 0; k--) {  /* here, not on the thread: it may end the game with a message */
        char p[1024];
        place_name(p, sizeof p, "save.bin");
        write_failed(p, atomic_load(&g_map_err), 0);
    }
    pthread_mutex_lock(&g_map.m);
    memcpy(g_map.b, bytes, n);
    g_map.at = at;
    g_map.n = n;
    g_map.waiting = 1;
    atomic_store(&g_map_busy, 1);
    pthread_cond_broadcast(&g_map.cv);
    pthread_mutex_unlock(&g_map.m);
    if (g_test.log) rt_log("[save] the map's own save: handed over\n");
    return 1;
}
int saves_hand_save(int quick, long at, const void *bytes, size_t n) {  /* the game's own steps (saveFile), but what writing and closing answer counts too */
    char p[1024];
    test_knobs();
    place_name(p, sizeof p, "save.bin");
    const char *step = NULL;  /* what failed */
    int err = 0, rc = 0;
    FILE *f = saves_fopen(p, "rb+");  /* (waits for a map's save that is under way) */
    if (!f) { err = errno; step = "opening"; }
    else {
        if (fseek(f, at, SEEK_SET) != 0 || fwrite(bytes, 1, n, f) != n) { err = errno; step = "writing"; }
        if (saves_fclose(f, &rc)) { if (rc && !step) { err = g_close.err; step = g_close.step; } }  /* (it reports its own failures) */
        else if (fclose(f) != 0) {  /* written in place */
            if (!step) { err = errno; step = "closing"; }
            write_failed(p, err, 0);
        }
    }
    if (step) rt_log("[save] a save by hand: NOT WRITTEN (%s, %s failed, error %d: %s)\n", quick ? "Quick Save" : "slot", step, err, strerror(err));
    return !step;
}
/* A file of our own beside the saves: on another thread, so that no save of the game ever waits behind it */
enum { AFTERS = 4 };  /* (three files: mapseen.c, bstseen.c, bstcount.c) */
static struct { pthread_mutex_t m; pthread_cond_t cv; void (*job[AFTERS])(void); } g_job = {PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER, {NULL}};  /* those that wait, in order, each once */
static atomic_int g_job_busy;
void (*saves_last_hook)(void);
static void *job_thread(void *u) {
    (void)u;
    pthread_mutex_lock(&g_job.m);
    for (;;) {
        while (!g_job.job[0]) {
            atomic_store(&g_job_busy, 0);
            pthread_cond_wait(&g_job.cv, &g_job.m);
        }
        void (*job)(void) = g_job.job[0];
        for (int i = 0; i < AFTERS; i++) g_job.job[i] = i + 1 < AFTERS ? g_job.job[i + 1] : NULL;
        pthread_mutex_unlock(&g_job.m);
        g_map_here = 0;
        saves_idle_game();  /* the save it belongs to is on the drive first */
        g_map_here = 1;
        job();
        pthread_mutex_lock(&g_job.m);
    }
    return NULL;
}
void saves_after(void (*job)(void)) {
    static int way = -1;  /* 1 = the thread is there */
    test_knobs();
    pthread_mutex_lock(&g_job.m);
    if (way < 0) {  /* (once, whoever comes first) */
        pthread_t t;
        way = !test_env_on("FFD_SAVE_ON_MAIN") && !g_test.direct && pthread_create(&t, NULL, job_thread, NULL) == 0;
    }
    if (!way) { pthread_mutex_unlock(&g_job.m); job(); return; }
    int i = 0;
    while (i < AFTERS - 1 && g_job.job[i] && g_job.job[i] != job) i++;
    g_job.job[i] = job;
    atomic_store(&g_job_busy, 1);
    pthread_cond_broadcast(&g_job.cv);
    pthread_mutex_unlock(&g_job.m);
}
void saves_idle(int max_ms) {
    if (g_map_here) return;
    for (int ms = 0; (atomic_load(&g_map_busy) || atomic_load(&g_job_busy)) && (!max_ms || ms < max_ms); ms++) usleep(1000);
}
void saves_last(int max_ms) { if (saves_last_hook) saves_last_hook(); saves_idle(max_ms); }
void saves_idle_game(void) { while (!g_map_here && atomic_load(&g_map_busy)) usleep(1000); }

/* ------------------------------------------------------------------ save folder check (before the game starts) */

/* The game's boot loops for ever when it can't create save.bin / ffl.bin (a white screen): say why instead. */
int saves_check_dir(const char *dir, char *err, size_t en) {
    struct stat st;
    if (test_env_on("FFD_SKIP_SAVE_CHECK")) return 0;  /* test knob: let the game meet the problem itself */
    if (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode)) {
        snprintf(err, en, "The save folder is missing or can't be opened:\n%s\n(%s)", dir, strerror(errno ? errno : ENOTDIR));
        return -1;
    }
    snprintf(g_dir, sizeof g_dir, "%s", dir);
    char p[1100];
    snprintf(p, sizeof p, "%s/.ffd-write-test", dir);
    FILE *f = fopen(p, "wb");
    int ok = f && fputc(0, f) != EOF;
    int e = errno;
    if (f && fclose(f) != 0) { ok = 0; e = errno; }
    remove(p);
    if (!ok) {
        snprintf(err, en, "The save folder can't be written:\n%s\n(%s)", dir, strerror(e));
        return -1;
    }
    static const char *names[] = {"save.bin", "ffl.bin", "place.bin"};
    for (int i = 0; i < 3; i++) {
        snprintf(p, sizeof p, "%s/%s", dir, names[i]);
        if (stat(p, &st) != 0) continue;  /* the game creates it */
        if (!S_ISREG(st.st_mode)) {
            snprintf(err, en, "%s is not a file:\n%s", names[i], p);
            return -1;
        }
        f = fopen(p, "rb+");
        if (!f) {
            snprintf(err, en, "%s can't be read and written:\n%s\n(%s)", names[i], p, strerror(errno));
            return -1;
        }
        fclose(f);
        char tmp[1110];  /* left by a run that ended in the middle of a save: the real file is the good one */
        snprintf(tmp, sizeof tmp, "%s.tmp", p);
        if (remove(tmp) == 0) rt_log("[save] removed %s (an unfinished save from an earlier run)\n", tmp);
    }
    place_name(p, sizeof p, "place.lost");  /* closed while "Party vanquished." was up: that is a Game Over too */
    if (remove(p) == 0) rt_log("[save] limited: the last battle was lost\n");
    return 0;
}

/* ------------------------------------------------------------------ loadSaveFile */


static int same_file(const char *path, const uint8_t *b) {
    static uint8_t t[SAVE_SIZE + 1];
    FILE *f = fopen(path, "rb");
    const size_t n = f ? fread(t, 1, sizeof t, f) : 0;
    if (f) fclose(f);
    return n == SAVE_SIZE && !memcmp(t, b, SAVE_SIZE);
}
/* a slot that would end the game is hidden from it: a wrong checksum, or contents it cannot play (savecheck.h, SAVE_LENIENT). The file is kept beside save.bin
 * first, because the game takes the slot for a free one; the backup of this start has it too. placed: limited saving has put "where you were" from place.bin
 * into slot 16 (saves_after_load): then that file is the one to keep, and the player is told what it is */
static void keep_aside(const char *file, const uint8_t *content, const char *what) {  /* content: the file's bytes (NULL = unknown), so the same one is not kept twice */
    char to[1330];
    for (int k = 1; k < 10; k++) {
        if (k == 1) snprintf(to, sizeof to, "%s.damaged", file); else snprintf(to, sizeof to, "%s.damaged.%d", file, k);
        struct stat st;
        if (stat(to, &st) == 0) { if (content && same_file(to, content)) break; continue; }
        if (copy_file(file, to) == 0) rt_log("[save] %s: the file is kept as %s\n", what, to);
        break;
    }
}
static void hide_damaged_slots(const char *path, uint8_t *b, int placed) {
    static unsigned reported;
    static int kept;  /* bit 0: save.bin, bit 1: place.bin */
    char names[120] = "";
    int files = 0;
    for (int n = 0; n < SAVE_SLOTS; n++) {
        uint8_t *s = b + SLOT0 + n * SLOT_SIZE;
        if (s[0] != 3) continue;
        const char *why = !save_slot_whole(s) ? "checksum" : save_slot_wrong(s, SAVE_LENIENT);
        if (!why) continue;
        const int place = n == 15 && placed;
        if (!(kept & (1 << place))) {  /* before the slot is changed below */
            kept |= 1 << place;
            if (!place) keep_aside(path, b, "save.bin has a damaged slot");
            else {
                char pl[1024];
                place_name(pl, sizeof pl, "place.bin");
                uint8_t *whole = malloc(SAVE_SIZE + 1);
                FILE *f = whole ? fopen(pl, "rb") : NULL;
                const size_t got = f ? fread(whole, 1, SAVE_SIZE + 1, f) : 0;
                if (f) fclose(f);
                keep_aside(pl, got == SAVE_SIZE ? whole : NULL, "place.bin (where you were) is damaged");
                free(whole);
            }
        }
    }
    for (int n = 0; n < SAVE_SLOTS; n++) {
        uint8_t *s = b + SLOT0 + n * SLOT_SIZE;
        if (s[0] != 3) continue;
        const char *why = !save_slot_whole(s) ? "checksum" : save_slot_wrong(s, SAVE_LENIENT);
        if (!why) continue;
        const int place = n == 15 && placed;
        s[0] = 0xfe;  /* neither empty (0) nor valid (3): the slot list skips it, as for any other status */
        if (reported & (1u << (n + place))) continue;
        reported |= 1u << (n + place);
        if (place) rt_log("[save] place.bin (where you were) is damaged (%s): hidden from the game\n", why);
        else rt_log("[save] save.bin %s %d is damaged (%s): hidden from the game\n", n == 15 ? "suspend slot" : "slot", n, why);
        if (n == 15) snprintf(names + strlen(names), sizeof names - strlen(names), "%s%s", names[0] ? ", " : "", place ? "Where you were" : "The Quick Save");
        else snprintf(names + strlen(names), sizeof names - strlen(names), "%sFile %d", names[0] ? ", " : "", n + 1);
        files++;
    }
    if (files && saves_notice_hook) {
        char msg[300];
        snprintf(msg, sizeof msg, "%s %s damaged.\n\nYour backups are in Settings > Saves & Data.", names, files > 1 ? "are" : "is");
        saves_notice_hook("Damaged save", msg);
    }
}

void saves_load_check(const char *path) {
    int code = 0;
    saves_idle_game();
    FILE *f = fopen(path, "rb");
    if (!f) code = 1;
    else {
        fseek(f, 0, SEEK_END);
        long long n = ftell(f);
        fseek(f, 0, SEEK_SET);
        char buf[65536];
        long long got = 0;
        size_t k;
        while ((k = fread(buf, 1, sizeof buf, f)) > 0) got += (long long)k;
        if (n < 0 || got != n) code = 0x65;
        fclose(f);
    }
    if (code)  /* what the game's catch + Java's ErrorDialog show; its OK ends the app */
        rt_error_exit("Error", "Error Code %d\n\n%s could not be %s.", code, path, code == 1 ? "opened" : "read");
}

void saves_after_load(const char *name, const char *path, uint8_t *b, uint32_t size) {
    if (strcmp(name, "save.bin") || !b || size != SAVE_SIZE) return;
    static int backed_up;
    int used = 0;
    for (int n = 0; n < 16; n++) used |= b[SLOT0 + n * SLOT_SIZE] != 0;
    if (b[5] != 3 && used && !backed_up) {  /* the title is about to clear every slot (LoadSaveInfo, SAVES.md 1.2) */
        char bak[1310];
        snprintf(bak, sizeof bak, "%s.bak", path);
        backed_up = copy_file(path, bak) == 0;
        if (backed_up) rt_log("[save] save.bin is not marked initialised: the game clears its slots; the old file is kept as %s\n", bak);
    }
    int placed = 0;  /* slot 16 below is place.bin's */
    if (sl_on()) {  /* the title's Resume has slot 16: the one it is to load, or nothing */
        static uint8_t one[PLACE_SIZE];
        const int from = resume_source();
        if (from && slot16(from == SAVES_PLACE ? "place.bin" : "save.bin", one)) { memcpy(b + PLACE_AT, one, PLACE_SIZE); placed = from == SAVES_PLACE; }
        else b[PLACE_AT] = 0;
    }
    hide_damaged_slots(path, b, placed);
}
