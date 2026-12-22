/* The run's log in the data folder, Windows (owner 12-21, issue #21: players had no way to send a log; the GUI exe's stderr went nowhere).
 * <data folder>\logs\last-run.txt = this run's stdout + stderr (every rt_log line, both engines: ffd113.dll's CRT writes to the same
 * handles), previous-run.txt = the run before. The game thread only writes into a pipe (a memory copy; a write to a redirected FILE blocks
 * ~15 ms on Windows, winopts.c); a reader thread per stream writes the file. Until the data folder is known the lines wait in memory.
 * The user's home folder is written as %USERPROFILE%; 5 MB per run, then a note. A redirect of stdout or stderr (RecompLauncher reads
 * --rl-import's answer on stdout) still gets every byte of its own stream, as printed.
 * Crashes: win32.c's handler prints "[crash] ..." with the stack and waits for this thread (winlog_drain). Other platforms: nothing. */
#include "winlog.h"
#ifdef _WIN32
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifndef FFD_LOG_RELEASE
#define FFD_LOG_RELEASE "dev"
#endif
#ifndef FFD_LOG_BUILD
#define FFD_LOG_BUILD "dev"
#endif
#define LOG_CAP (5u << 20)   /* bytes per run in last-run.txt */
#define MEM_CAP (1u << 20)   /* lines kept until the data folder is known */

void win32_crash_install(void);  /* win32.c */

/* one per stream (stdout, stderr): its own pipe and reader, its original handle (a redirect: RecompLauncher reads --rl-import's answer on
 * stdout, CI checks both, W 12-21 after CI's host checks failed with one shared pipe), both into the one file */
typedef struct {
    HANDLE rd, wr, tee, drained;
    char buf[65536], line[8192], batch[131072];
    size_t ln, batchn;
} stream_t;
static stream_t g_st[2];  /* 0 stdout, 1 stderr */
static HANDLE g_file = INVALID_HANDLE_VALUE;
static CRITICAL_SECTION g_cs;
static char *g_mem;
static size_t g_memn, g_written;
static int g_capped, g_on;
static const char k_mark[] = "\x01winlog-drain\x02\n";  /* (never printed by anything else) */
static char g_home[2][MAX_PATH + 1];  /* the user's home folder with \ and with / */

static void put_file(const char *s, size_t n) {  /* (g_cs held) the file, or memory until there is one */
    if (g_file == INVALID_HANDLE_VALUE) {
        if (g_memn + n <= MEM_CAP && (g_mem || (g_mem = malloc(MEM_CAP)))) { memcpy(g_mem + g_memn, s, n); g_memn += n; }
        return;
    }
    if (g_capped) return;
    if (g_written + n > LOG_CAP) {
        static const char note[] = "[log] 5 MB reached: the rest of this run is not written to this file\r\n";
        DWORD w; WriteFile(g_file, note, sizeof note - 1, &w, NULL);
        g_capped = 1;
        return;
    }
    DWORD w;
    WriteFile(g_file, s, (DWORD)n, &w, NULL);
    g_written += n;
}
static void batch_flush(stream_t *st) {  /* the reader's lines since its last read, written in one call */
    if (!st->batchn) return;
    EnterCriticalSection(&g_cs);
    put_file(st->batch, st->batchn);
    LeaveCriticalSection(&g_cs);
    st->batchn = 0;
}
/* one complete line (or the rest at a pause): the home folder replaced, \n -> \r\n for Notepad */
static void put_line(stream_t *st, const char *s, size_t n) {
    char out[8400];
    size_t o = 0;
    for (size_t i = 0; i < n && o + 32 < sizeof out; ) {
        int hit = 0;
        for (int k = 0; k < 2 && !hit; k++) {
            size_t L = strlen(g_home[k]);
            if (L > 3 && i + L <= n && !_strnicmp(s + i, g_home[k], L)) {
                const char *rep = "%USERPROFILE%";
                size_t rl = strlen(rep);
                if (o + rl + 32 >= sizeof out) break;
                memcpy(out + o, rep, rl); o += rl; i += L; hit = 1;
            }
        }
        if (hit) continue;
        if (s[i] == '\n' && (i == 0 || s[i - 1] != '\r')) out[o++] = '\r';
        out[o++] = s[i++];
    }
    if (st->batchn + o > sizeof st->batch) batch_flush(st);
    memcpy(st->batch + st->batchn, out, o); st->batchn += o;
}
static void tee(stream_t *st, const char *s, size_t n) {  /* the original handle gets the bytes as printed (paths unchanged) */
    if (st->tee != INVALID_HANDLE_VALUE) { DWORD w; WriteFile(st->tee, s, (DWORD)n, &w, NULL); }
}
static DWORD WINAPI reader(void *u) {
    stream_t *st = u;
    for (;;) {
        DWORD got = 0, avail = 0;
        if (!ReadFile(st->rd, st->buf, sizeof st->buf, &got, NULL) || !got) break;
        for (DWORD i = 0; i < got; i++) {
            st->line[st->ln++] = st->buf[i];
            if (st->buf[i] == '\n' || st->ln == sizeof st->line) {
                if (st->ln == sizeof k_mark - 1 && !memcmp(st->line, k_mark, st->ln)) {  /* everything before it is written: winlog_drain goes on */
                    batch_flush(st);
                    EnterCriticalSection(&g_cs);
                    if (g_file != INVALID_HANDLE_VALUE) FlushFileBuffers(g_file);
                    LeaveCriticalSection(&g_cs);
                    SetEvent(st->drained);
                } else {
                    tee(st, st->line, st->ln);
                    put_line(st, st->line, st->ln);
                }
                st->ln = 0;
            }
        }
        /* a pause (only this thread reads its pipe, so the peek never waits on a pending read): the partial line too */
        if (st->ln && PeekNamedPipe(st->rd, NULL, 0, NULL, &avail, NULL) && !avail) { tee(st, st->line, st->ln); put_line(st, st->line, st->ln); st->ln = 0; }
        batch_flush(st);
        Sleep(25);  /* wake at most ~40 times a second: the game thread's frame wake-ups stay undisturbed (the pipe holds 1 MB meanwhile) */
    }
    if (st->ln) { tee(st, st->line, st->ln); put_line(st, st->line, st->ln); }
    batch_flush(st);
    return 0;
}
/* waits until every byte written so far is in the file and the original handles (exit); 1 = drained. A marker line through each pipe,
 * not a peek at it: a peek from another thread waits for the reader's pending ReadFile (synchronous handles), which at exit never returns */
int winlog_drain(int ms) {
    if (!g_on) return 1;
    fflush(stdout); fflush(stderr);
    int ok = 1;
    for (int k = 0; k < 2; k++) {
        stream_t *st = &g_st[k];
        ResetEvent(st->drained);
        DWORD w;
        if (!WriteFile(st->wr, k_mark, sizeof k_mark - 1, &w, NULL)) { ok = 0; continue; }
        ok &= WaitForSingleObject(st->drained, (DWORD)ms) == WAIT_OBJECT_0;
    }
    return ok;
}
static void at_exit(void) { winlog_drain(1000); }

void winlog_start(void) {
    if (g_on) return;
    const char *off = getenv("FFD_NO_LOGFILE");
    if (off && *off && *off != '0') return;
    InitializeCriticalSection(&g_cs);
    const DWORD which[2] = {STD_OUTPUT_HANDLE, STD_ERROR_HANDLE};
    for (int k = 0; k < 2; k++) {
        stream_t *st = &g_st[k];
        st->tee = INVALID_HANDLE_VALUE;
        if (!(st->drained = CreateEventA(NULL, TRUE, FALSE, NULL)) || !CreatePipe(&st->rd, &st->wr, NULL, 1 << 20)) return;
        HANDLE old = GetStdHandle(which[k]);  /* a redirect the player, a launcher or a test set up keeps every byte of its stream */
        if (old && old != INVALID_HANDLE_VALUE) DuplicateHandle(GetCurrentProcess(), old, GetCurrentProcess(), &st->tee, 0, FALSE, DUPLICATE_SAME_ACCESS);
    }
    DWORD hl = GetEnvironmentVariableA("USERPROFILE", g_home[0], MAX_PATH);
    if (hl == 0 || hl >= MAX_PATH) g_home[0][0] = 0;
    for (size_t i = 0; i <= strlen(g_home[0]); i++) g_home[1][i] = g_home[0][i] == '\\' ? '/' : g_home[0][i];
    for (int k = 0; k < 2; k++) {
        stream_t *st = &g_st[k];
        SetStdHandle(which[k], st->wr);
        int fd = _open_osfhandle((intptr_t)st->wr, _O_WRONLY | _O_BINARY);
        if (fd >= 0) _dup2(fd, k + 1);  /* fd 1 stdout, fd 2 stderr */
    }
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    for (int k = 0; k < 2; k++) {
        HANDLE th = CreateThread(NULL, 0, reader, &g_st[k], 0, NULL);
        if (!th) return;
        SetThreadPriority(th, THREAD_PRIORITY_LOWEST);  /* never ahead of the game or audio threads */
        CloseHandle(th);
    }
    g_on = 1;
    SetEnvironmentVariableA("FFD_LOG_ACTIVE", "1");          /* win32.c: the crash handler waits for the readers (both modules) */
    SetEnvironmentVariableA("FFD_LOG_BUILD", FFD_LOG_RELEASE " (" FFD_LOG_BUILD ")");
    atexit(at_exit);
    win32_crash_install();
    time_t t = time(NULL);
    char when[64] = "";
    struct tm tmv;
    if (localtime_s(&tmv, &t) == 0) strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", &tmv);
    OSVERSIONINFOW vi = {sizeof vi};
    typedef LONG (WINAPI *rgv_t)(OSVERSIONINFOW *);
    rgv_t rgv = (rgv_t)(void *)GetProcAddress(GetModuleHandleA("ntdll.dll"), "RtlGetVersion");
    if (rgv) rgv(&vi);
    fprintf(stderr, "FFDimensions %s (build %s), Windows %lu.%lu.%lu, started %s\n", FFD_LOG_RELEASE, FFD_LOG_BUILD,
            (unsigned long)vi.dwMajorVersion, (unsigned long)vi.dwMinorVersion, (unsigned long)vi.dwBuildNumber, when);
}

void winlog_dir(const char *root) {  /* the data folder is known: rotate, open last-run.txt, write what waited in memory */
    if (!g_on || !root || !*root) return;
    EnterCriticalSection(&g_cs);
    if (g_file != INVALID_HANDLE_VALUE) { LeaveCriticalSection(&g_cs); return; }
    char dir[MAX_PATH * 3], last[MAX_PATH * 3 + 32], prev[MAX_PATH * 3 + 32];
    snprintf(dir, sizeof dir, "%s/logs", root);
    snprintf(last, sizeof last, "%s/last-run.txt", dir);
    snprintf(prev, sizeof prev, "%s/previous-run.txt", dir);
    CreateDirectoryA(dir, NULL);
    MoveFileExA(last, prev, MOVEFILE_REPLACE_EXISTING);
    g_file = CreateFileA(last, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (g_file != INVALID_HANDLE_VALUE && g_memn) put_file(g_mem, g_memn);
    free(g_mem); g_mem = NULL; g_memn = 0;
    LeaveCriticalSection(&g_cs);
}
int winlog_folder(char *out, size_t n, const char *root) {  /* the folder Settings > Show log folder opens */
    if (!g_on || !root || !*root) return 0;
    snprintf(out, n, "%s\\logs", root);
    for (char *p = out; *p; p++) if (*p == '/') *p = '\\';
    return 1;
}
#else
void winlog_start(void) {}
void winlog_dir(const char *root) { (void)root; }
int winlog_drain(int ms) { (void)ms; return 1; }
int winlog_folder(char *out, size_t n, const char *root) { (void)out; (void)n; (void)root; return 0; }
#endif
