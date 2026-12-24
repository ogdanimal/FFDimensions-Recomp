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
 * and a save.bin the title is about to wipe (system byte 5 != 3 with used slots) is first copied to save.bin.bak. */
#define _GNU_SOURCE
#include "win32.h"
#include "saves.h"
#include "savecheck.h"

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
static void no_save_after_fatal(void) { if (atomic_load(&g_fatal) && !g_fatal_here) wait_forever(); }  /* ... no other thread writes a save from the broken state */
void rt_fatal_end(const char *detail) {
    fflush(stderr);
#ifdef _WIN32
    win32_log_drain(1000);  /* the log file gets the FATAL line before the process ends (Fable A4) */
#endif
    if (g_fatal_here) abort();
    if (atomic_exchange(&g_fatal, 1)) wait_forever();  /* the first one is shown */
    g_fatal_here = 1;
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

static int sync_file(FILE *f) {
#ifdef _WIN32
    return _commit(_fileno(f));
#else
    return fsync(fileno(f));
#endif
}

#ifdef _WIN32
static HANDLE g_tlock;  /* TEST FFD_TEST_SAVE_LOCK_MS (below) */
static DWORD WINAPI test_unlock(void *ms) { Sleep((DWORD)(uintptr_t)ms); CloseHandle(g_tlock); return 0; }
#endif
static int replace(const char *tmp, const char *path) {
#ifdef _WIN32
    {   /* TEST (test builds): FFD_TEST_SAVE_LOCK_MS=N holds the target open as antivirus would (no FILE_SHARE_DELETE) for N ms */
        const char *tl = test_getenv("FFD_TEST_SAVE_LOCK_MS");
        if (tl && *tl && (g_tlock = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL)) != INVALID_HANDLE_VALUE) {
            HANDLE th = CreateThread(NULL, 0, test_unlock, (void *)(uintptr_t)atoi(tl), 0, NULL);
            if (th) CloseHandle(th);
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
static void write_failed(const char *path, int err, int now_fatal) {
    static char last[1024];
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

FILE *saves_fopen(const char *path, const char *mode) {
    int w = mode[0] == 'w', rp = mode[0] == 'r' && strchr(mode, '+');
    static int direct = -1;
    if (direct < 0) direct = test_env_on("FFD_DIRECT_SAVES");  /* test knob: the game's own in-place writes */
    if (w || rp) no_save_after_fatal();
    if (!(w || rp) || direct) return fopen(path, mode);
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
    if (!f) { t->path[0] = 0; return open_direct(path, mode); }
    t->f = f;
    return f;
}

/* -> 1 when `f` was a tracked save file (closed here, *rc = fclose's result), else 0. */
int saves_fclose(FILE *f, int *rc) {
    tracked_t *t = NULL;
    lock();
    for (int i = 0; i < 8; i++) if (g_open[i].f == f) { t = &g_open[i]; break; }
    unlock();
    if (!t) return 0;
    no_save_after_fatal();
    int bad = fflush(f) != 0 || ferror(f);
    if (!bad && sync_file(f) != 0) bad = 1;
    int err = errno;
    if (fclose(f) != 0 && !bad) { bad = 1; err = errno; }
    if (!bad && t->backup) {
        char bak[1040];
        snprintf(bak, sizeof bak, "%s.bak", t->path);
        if (copy_file(t->path, bak) == 0) rt_log("[save] %s is rewritten; the old file is kept as %s\n", t->path, bak);
    }
    if (!bad && test_env_on("FFD_SAVE_KILL_BEFORE_RENAME")) {  /* test knob: die with the new data only in .tmp */
        rt_log("[save] FFD_SAVE_KILL_BEFORE_RENAME: exit before replacing %s\n", t->path);
        fflush(stderr);
        _exit(9);
    }
    no_save_after_fatal();
    if (!bad && replace(t->tmp, t->path) != 0) { bad = 1; err = errno; }
    if (bad) {
        remove(t->tmp);
        fprintf(stderr, "[save] writing %s failed (%s); the previous file is unchanged\n", t->path, strerror(err));
        /* A whole-file rewrite is the boot's makeSaveFile / CreateUUIDFile: the game goes on as if it worked and then
         * reads past the end of a short save.bin. Stop with the reason instead (the old file is still there). */
        write_failed(t->path, err, t->whole);
    }
    *rc = bad ? EOF : 0;
    lock();
    t->f = NULL;
    t->path[0] = 0;
    unlock();
    return 1;
}

/* ------------------------------------------------------------------ save folder check (before the game starts) */

/* The game's boot loops for ever when it can't create save.bin / ffl.bin (a white screen): say why instead. */
int saves_check_dir(const char *dir, char *err, size_t en) {
    struct stat st;
    if (test_env_on("FFD_SKIP_SAVE_CHECK")) return 0;  /* test knob: let the game meet the problem itself */
    if (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode)) {
        snprintf(err, en, "The save folder is missing or can't be opened:\n%s\n(%s)", dir, strerror(errno ? errno : ENOTDIR));
        return -1;
    }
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
    static const char *names[] = {"save.bin", "ffl.bin"};
    for (int i = 0; i < 2; i++) {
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
    return 0;
}

/* ------------------------------------------------------------------ loadSaveFile */

#define SAVE_SIZE 260000
#define SLOT0 0x80
#define SLOT_SIZE 0x3b5c

static int same_file(const char *path, const uint8_t *b) {
    static uint8_t t[SAVE_SIZE + 1];
    FILE *f = fopen(path, "rb");
    const size_t n = f ? fread(t, 1, sizeof t, f) : 0;
    if (f) fclose(f);
    return n == SAVE_SIZE && !memcmp(t, b, SAVE_SIZE);
}
/* a slot that would end the game is hidden from it: a wrong checksum, or contents it cannot play (savecheck.h, SAVE_LENIENT). The file is kept beside save.bin
 * first, because the game takes the slot for a free one; the backup of this start has it too */
static void hide_damaged_slots(const char *path, uint8_t *b) {
    static unsigned reported;
    static int kept;
    char names[120] = "";
    int files = 0;
    for (int pass = 0; pass < 2; pass++)
        for (int n = 0; n < SAVE_SLOTS; n++) {
            uint8_t *s = b + SLOT0 + n * SLOT_SIZE;
            if (s[0] != 3) continue;
            const char *why = !save_slot_whole(s) ? "checksum" : save_slot_wrong(s, SAVE_LENIENT);
            if (!why) continue;
            if (!pass) {
                if (kept) break;
                kept = 1;
                char to[1330];
                for (int k = 1; k < 10; k++) {
                    if (k == 1) snprintf(to, sizeof to, "%s.damaged", path); else snprintf(to, sizeof to, "%s.damaged.%d", path, k);
                    struct stat st;
                    if (stat(to, &st) == 0) { if (same_file(to, b)) break; continue; }
                    if (copy_file(path, to) == 0) rt_log("[save] save.bin has a damaged slot: the file is kept as %s\n", to);
                    break;
                }
                break;
            }
            s[0] = 0xfe;  /* neither empty (0) nor valid (3): the slot list skips it, as for any other status */
            if (reported & (1u << n)) continue;
            reported |= 1u << n;
            rt_log("[save] save.bin %s %d is damaged (%s): hidden from the game\n", n == 15 ? "suspend slot" : "slot", n, why);
            if (n == 15) snprintf(names + strlen(names), sizeof names - strlen(names), "%sThe Quick Save", names[0] ? ", " : "");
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
    hide_damaged_slots(path, b);
}
