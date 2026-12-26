/* ONE GAME PER DATA FOLDER (0.9.2, owner 12-25). Two windows on one data folder wrote the same saves, settings and run files.
 *
 * While a game has a data folder open it holds an operating-system lock on a small file in it (Windows: LockFileEx; Linux and macOS: flock).
 * The system drops such a lock when the process ends, however it ends (a crash, a kill, a power cut): nothing can be left stuck, and the
 * file itself means nothing (it stays in the folder, empty). A second start finds the lock taken, says so in a short box and ends
 * before it has read or written anything in the folder.
 *
 *   <root>/in-use.lock            the folder that is played from
 *   <default>/in-use-start.lock   only when the folder is found through the default place (no FFD_DATA_DIR): the pointer file and an
 *                                 interrupted move live there, and a second start must not "finish" a move the first one is making
 *
 * Two windows with DIFFERENT data folders stay allowed (FFD_DATA_DIR each). Where no lock can be made (a read-only place, a network
 * drive without locks) the game starts as before and the log says so. Our own new start ("Open the rift", a moved data folder): Linux
 * and macOS replace the process, which closes the file (O_CLOEXEC); Windows' first process lets go before the next game starts
 * (datadir_unlock, reopen_win.c); and a start waits a moment for the lock before it gives up, longer when it is such a reopening.
 * Android: none (the system runs one).
 * THE LOCKS BELONG TO THE PROCESS, NOT TO A MODULE. The 1.1.3 engine is a library with its own copy of this file (Windows ffd113.dll, Linux
 * libffd113.so). Its datadir_open takes no lock (the first module holds them), and what it does later, a data folder move from its settings
 * page, must change the SAME locks: the first module gives the addresses of its lock functions in FFD_DATADIR_LOCKS (datadir_open), and a
 * second module calls those (ORCH 12-25: else the old folder's lock file stayed held and the folder with it, and a new folder's lock would
 * have sat in a module that datadir_unlock of the first does not know). datadir_env_clean drops the name at every start of the program.
 * FFD_NO_DATA_LOCK=1: no lock at all, for test programs that share a folder on purpose. */
#define LOCK_ROOT "in-use.lock"
#define LOCK_DEFAULT "in-use-start.lock"
enum { LK_DEFAULT, LK_ROOT, LK_NEW, LK_N };  /* LK_NEW: the folder a move goes to, until the move is done (then it is LK_ROOT) */
#if !defined(_WIN32) && !defined(__ANDROID__)
#include <fcntl.h>
#include <sys/file.h>
#endif
#ifdef _WIN32
static HANDLE g_lock[LK_N];
#define LOCK_NONE NULL
#else
static int g_lock[LK_N] = {-1, -1, -1};
#define LOCK_NONE (-1)
#endif
static char g_lock_path[LK_N][1300];
static int g_in_use;  /* this start ended because another window has the folder */
#ifndef __ANDROID__
static int lock_off(void) { const char *e = getenv("FFD_NO_DATA_LOCK"); return e && *e && strcmp(e, "0") != 0; }
#endif

typedef struct { int (*take)(int, const char *, const char *, char *, size_t); void (*drop)(int, int); void (*moved)(void); void (*unlock)(void); } lock_far_t;
static const lock_far_t *g_lock_far;  /* in a second module: the first module's functions */

/* 1 = this process holds it now, 0 = another program holds it, -1 = no lock can be made here (why: for the log) */
static int lock_take(int slot, const char *dir, const char *name, char *why, size_t wn) {
    if (g_lock_far) return g_lock_far->take(slot, dir, name, why, wn);
    if (why && wn) why[0] = 0;
#ifdef __ANDROID__
    (void)slot; (void)dir; (void)name;
    return -1;
#else
    if (lock_off()) { if (why) snprintf(why, wn, "FFD_NO_DATA_LOCK is set"); return -1; }
    if (g_lock[slot] != LOCK_NONE) return 1;
    char p[1300];
    snprintf(p, sizeof p, "%s/%s", dir, name);
#ifdef _WIN32
    wchar_t w[1400];
    if (!MultiByteToWideChar(CP_UTF8, 0, p, -1, w, 1400)) { if (why) snprintf(why, wn, "the path cannot be read"); return -1; }
    HANDLE h = CreateFileW(w, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) { if (why) snprintf(why, wn, "the file cannot be made, error %lu", (unsigned long)GetLastError()); return -1; }
    OVERLAPPED ov;
    memset(&ov, 0, sizeof ov);
    if (!LockFileEx(h, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &ov)) {
        const DWORD e = GetLastError();
        CloseHandle(h);
        if (e == ERROR_LOCK_VIOLATION || e == ERROR_IO_PENDING) return 0;
        if (why) snprintf(why, wn, "the drive gives no lock, error %lu", (unsigned long)e);
        return -1;
    }
#else
    const int h = open(p, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (h < 0) { if (why) snprintf(why, wn, "the file cannot be made: %s", strerror(errno)); return -1; }
    if (flock(h, LOCK_EX | LOCK_NB)) {
        const int e = errno;
        close(h);
        if (e == EWOULDBLOCK || e == EAGAIN) return 0;
        if (why) snprintf(why, wn, "the drive gives no lock: %s", strerror(e));
        return -1;
    }
#endif
    g_lock[slot] = h;
    snprintf(g_lock_path[slot], sizeof g_lock_path[slot], "%s", p);
    return 1;
#endif
}
static void lock_drop(int slot, int del) {  /* del: the file goes too (a folder that is left: a move's old or failed new one) */
    if (g_lock_far) { g_lock_far->drop(slot, del); return; }
    if (g_lock[slot] == LOCK_NONE) return;
#ifdef _WIN32
    CloseHandle(g_lock[slot]);
#elif !defined(__ANDROID__)
    close(g_lock[slot]);
#endif
    g_lock[slot] = LOCK_NONE;
    if (del) remove(g_lock_path[slot]);
    g_lock_path[slot][0] = 0;
}
static void lock_moved(void) {  /* a move is done: the old folder is left (its lock file goes, so an empty folder can go); the new one, held since the move began, is the folder now */
    if (g_lock_far) { g_lock_far->moved(); return; }
    lock_drop(LK_ROOT, 1);
    g_lock[LK_ROOT] = g_lock[LK_NEW]; g_lock[LK_NEW] = LOCK_NONE;
    snprintf(g_lock_path[LK_ROOT], sizeof g_lock_path[LK_ROOT], "%s", g_lock_path[LK_NEW]); g_lock_path[LK_NEW][0] = 0;
}
void datadir_unlock(void) { if (g_lock_far) { g_lock_far->unlock(); return; } for (int i = 0; i < LK_N; i++) lock_drop(i, 0); }
static void lock_publish(void) {  /* the first module, once its folder is open */
    static const lock_far_t mine = {lock_take, lock_drop, lock_moved, datadir_unlock};
    char t[40];
    snprintf(t, sizeof t, "%llx", (unsigned long long)(uintptr_t)&mine);
    setenv("FFD_DATADIR_LOCKS", t, 1);
}
static void lock_adopt(void) {  /* a second module */
    if (test_getenv("FFD_TEST_OWN_LOCKS")) return;  /* TEST: as before 12-25, each module its own locks (one-window.sh's move check must fail then) */
    const char *a = getenv("FFD_DATADIR_LOCKS");
    if (a && *a) g_lock_far = (const lock_far_t *)(uintptr_t)strtoull(a, NULL, 16);
}
int datadir_in_use(void) { return g_in_use; }

/* at a start: 0 = go on (held, or no lock possible here), 1 = another window has it: said, this start ends */
static int lock_gate(int slot, const char *dir, const char *name) {
    char why[200];
    const char *again = getenv("FFD_REOPENED");
    const Uint64 t0 = SDL_GetTicks(), wait = again && *again ? 5000 : 1000;  /* (the one before this start may still be closing) */
    int r;
    while ((r = lock_take(slot, dir, name, why, sizeof why)) == 0 && SDL_GetTicks() - t0 < wait) SDL_Delay(50);
    if (r > 0) return 0;
    if (r < 0) {
#ifndef __ANDROID__
        SDL_Log("datadir: no lock on %s (%s): a second window on this folder would not be noticed", dir, why);
#endif
        return 0;
    }
    g_in_use = 1;
    fprintf(stderr, "datadir: %s is open in another window of the game (%s is held): this start ends and touches nothing\n", dir, name);
    if (!rt_no_boxes()) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "Final Fantasy Dimensions", "Final Fantasy Dimensions is already open. Close the other window first.", NULL);
    return 1;
}
