/* The run's log in the data folder, Windows (owner 12-21, issue #21: players had no way to send a log; the GUI exe's stderr went nowhere).
 * <data folder>\logs\last-run.txt = this run's stdout + stderr (every rt_log and SDL_Log line, both engines: ffd113.dll's CRT writes to the
 * same handles), previous-run.txt = the run before, last-crash.txt = the latest run with a crash report or a FATAL line. The game thread
 * only writes into a pipe (a memory copy; a write to a redirected FILE blocks ~15 ms on Windows, winopts.c); a reader thread per stream
 * writes the file. Until the data folder is known the lines wait in memory. The user's home folder is written as %USERPROFILE%; 5 MB per
 * run (crash and FATAL lines still pass), then a note. A redirect of stdout or stderr (RecompLauncher reads --rl-import's answer on stdout)
 * still gets every byte of its own stream, as printed. Fatal paths and the crash handler (win32.c) drain through win32_log_drain: the
 * address of winlog_drain is published in FFD_LOG_DRAIN for ffd113.dll's copies. Fable review 12-21 section A. Other platforms: nothing. */
#include "winlog.h"
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include <fcntl.h>
#include <io.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <SDL3/SDL.h>
#include "hidewin.h"

#ifndef FFD_LOG_RELEASE
#define FFD_LOG_RELEASE "dev"
#endif
#ifndef FFD_LOG_BUILD
#define FFD_LOG_BUILD "dev"
#endif
#define LOG_CAP (5u << 20)    /* bytes per run in last-run.txt */
#define LOG_EXTRA (1u << 20)  /* past the cap: crash and FATAL lines only, up to this much more */
#define MEM_CAP (1u << 20)    /* lines kept until the data folder is known */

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
/* the home folder's forms the scrub replaces: as is, with /, the 8.3 short form and its / form (Fable A9) */
static char g_home[4][MAX_PATH + 1];
static size_t g_homel[4];

static void put_file(const char *s, size_t n, int keep) {  /* (g_cs held) the file, or memory until there is one; keep: a crash line */
    if (g_file == INVALID_HANDLE_VALUE) {
        if (g_memn + n <= MEM_CAP && (g_mem || (g_mem = malloc(MEM_CAP)))) { memcpy(g_mem + g_memn, s, n); g_memn += n; }
        return;
    }
    DWORD w;
    if (g_written + n > LOG_CAP && !g_capped) {
        static const char note[] = "[log] 5 MB reached: from here on only crash and FATAL lines are written to this file\r\n";
        WriteFile(g_file, note, sizeof note - 1, &w, NULL);
        g_capped = 1;
    }
    if (g_capped && (!keep || g_written + n > LOG_CAP + LOG_EXTRA)) return;
    WriteFile(g_file, s, (DWORD)n, &w, NULL);
    g_written += n;
}
static void batch_flush(stream_t *st) {  /* the reader's lines since its last read, written in one call */
    if (!st->batchn) return;
    EnterCriticalSection(&g_cs);
    put_file(st->batch, st->batchn, 0);
    LeaveCriticalSection(&g_cs);
    st->batchn = 0;
}
static int is_sep(char c) { return c == '\\' || c == '/' || c == 0 || c == '"' || c == '\'' || c == ' ' || c == ';' || c == '\r' || c == '\n'; }
/* one complete line (or the rest at a pause): the home folder replaced (at a folder boundary), \n -> \r\n for Notepad */
static void put_line(stream_t *st, const char *s, size_t n) {
    char out[8400];
    size_t o = 0;
    for (size_t i = 0; i < n && o + 32 < sizeof out; ) {
        int hit = 0;
        for (int k = 0; k < 4 && !hit; k++) {
            size_t L = g_homel[k];
            if (L > 3 && i + L <= n && !_strnicmp(s + i, g_home[k], L) && is_sep(i + L < n ? s[i + L] : 0)) {
                static const char rep[] = "%USERPROFILE%";
                if (o + sizeof rep + 32 >= sizeof out) break;
                memcpy(out + o, rep, sizeof rep - 1); o += sizeof rep - 1; i += L; hit = 1;
            }
        }
        if (hit) continue;
        if (s[i] == '\n' && (i == 0 || s[i - 1] != '\r')) out[o++] = '\r';
        out[o++] = s[i++];
    }
    if ((n >= 7 && !memcmp(s, "[crash]", 7)) || (n >= 6 && !memcmp(s, "FATAL", 5))) {  /* past the cap too (Fable A6) */
        batch_flush(st);
        EnterCriticalSection(&g_cs);
        put_file(out, o, 1);
        LeaveCriticalSection(&g_cs);
        return;
    }
    if (st->batchn + o > sizeof st->batch) batch_flush(st);
    memcpy(st->batch + st->batchn, out, o); st->batchn += o;
}
static void tee(stream_t *st, const char *s, size_t n) {  /* the original handle gets the bytes as printed (paths unchanged) */
    if (n && st->tee != INVALID_HANDLE_VALUE) { DWORD w; WriteFile(st->tee, s, (DWORD)n, &w, NULL); }
}
static void drained(stream_t *st) {  /* everything before the marker is written: winlog_drain goes on */
    batch_flush(st);
    EnterCriticalSection(&g_cs);
    if (g_file != INVALID_HANDLE_VALUE) FlushFileBuffers(g_file);
    LeaveCriticalSection(&g_cs);
    SetEvent(st->drained);
}
static DWORD WINAPI reader(void *u) {
    stream_t *st = u;
    const size_t ml = sizeof k_mark - 1;
    for (;;) {
        DWORD got = 0, avail = 0;
        if (!ReadFile(st->rd, st->buf, sizeof st->buf, &got, NULL) || !got) break;
        for (DWORD i = 0; i < got; i++) {
            st->line[st->ln++] = st->buf[i];
            if (st->buf[i] == '\n' || st->ln == sizeof st->line) {
                if (st->ln >= ml && !memcmp(st->line + st->ln - ml, k_mark, ml)) {  /* the marker, also after a partial line (Fable A8) */
                    size_t pre = st->ln - ml;
                    if (pre) { tee(st, st->line, pre); put_line(st, st->line, pre); }
                    drained(st);
                } else {
                    tee(st, st->line, st->ln);
                    put_line(st, st->line, st->ln);
                }
                st->ln = 0;
            }
        }
        /* only this thread reads its pipe, so its peeks never wait on a pending read */
        if (PeekNamedPipe(st->rd, NULL, 0, NULL, &avail, NULL) && avail) continue;  /* more waiting: read on before sleeping (Fable A14) */
        if (st->ln) { tee(st, st->line, st->ln); put_line(st, st->line, st->ln); st->ln = 0; }  /* a pause: the partial line too */
        batch_flush(st);
        Sleep(25);  /* wake at most ~40 times a second: the game thread's frame wake-ups stay undisturbed (the pipe holds 1 MB meanwhile) */
    }
    if (st->ln) { tee(st, st->line, st->ln); put_line(st, st->line, st->ln); }
    batch_flush(st);
    return 0;
}
/* waits until every byte written so far is in the file and the original handles (exit, fatal paths, crashes); 1 = drained. A marker line
 * through each pipe, not a peek at it: a peek from another thread waits for the reader's pending ReadFile (synchronous handles) */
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
void winlog_end(void **out) {
    static const DWORD which[2] = {STD_OUTPUT_HANDLE, STD_ERROR_HANDLE};
    out[0] = out[1] = NULL;
    if (g_on) {
        winlog_drain(1000);
        EnterCriticalSection(&g_cs);
        if (g_file != INVALID_HANDLE_VALUE) { CloseHandle(g_file); g_file = INVALID_HANDLE_VALUE; }
        LeaveCriticalSection(&g_cs);
    }
    for (int k = 0; k < 2; k++) {
        HANDLE h = g_on ? g_st[k].tee : GetStdHandle(which[k]), d = NULL;
        if (h && h != INVALID_HANDLE_VALUE && DuplicateHandle(GetCurrentProcess(), h, GetCurrentProcess(), &d, 0, TRUE, DUPLICATE_SAME_ACCESS)) out[k] = d;
        SetStdHandle(which[k], d);
    }
}
static void SDLCALL sdl_log_out(void *u, int cat, SDL_LogPriority pri, const char *msg) {  /* Fable A2: SDL writes to stderr only with a console */
    (void)u; (void)cat;
    if (pri >= SDL_LOG_PRIORITY_WARN) fprintf(stderr, "%s: %s\n", pri >= SDL_LOG_PRIORITY_ERROR ? "ERROR" : "WARN", msg);
    else fprintf(stderr, "%s\n", msg);
}
static void home_forms(void) {
    DWORD hl = GetEnvironmentVariableA("USERPROFILE", g_home[0], MAX_PATH);
    if (hl == 0 || hl >= MAX_PATH) g_home[0][0] = 0;
    DWORD sl = g_home[0][0] ? GetShortPathNameA(g_home[0], g_home[2], MAX_PATH) : 0;
    if (sl == 0 || sl >= MAX_PATH || !_stricmp(g_home[2], g_home[0])) g_home[2][0] = 0;
    for (int f = 0; f < 4; f += 2)
        for (size_t i = 0; i <= strlen(g_home[f]); i++) g_home[f + 1][i] = g_home[f][i] == '\\' ? '/' : g_home[f][i];
    for (int f = 0; f < 4; f++) g_homel[f] = strlen(g_home[f]);
}

void winlog_start(void) {
    if (getenv("FFD_NO_DIALOGS")) SetErrorMode(SetErrorMode(0) | SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);  /* test runs: no box of Windows' own either */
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
    home_forms();
    for (int k = 0; k < 2; k++) {  /* the readers first: no redirect without them (Fable A11: the game would block after 1 MB) */
        HANDLE th = CreateThread(NULL, 0, reader, &g_st[k], 0, NULL);
        if (!th) return;
        SetThreadPriority(th, THREAD_PRIORITY_LOWEST);  /* never ahead of the game or audio threads */
        CloseHandle(th);
    }
    for (int k = 0; k < 2; k++) {
        stream_t *st = &g_st[k];
        FILE *fs = k ? stderr : stdout;
        SetStdHandle(which[k], st->wr);
        /* Fable 12-21 (HIGH, confirmed: an Explorer start gave an empty file): with no std handles (the normal double-click) the CRT's
         * stdout / stderr have no fd (_fileno -2) and a _dup2 onto 1 / 2 does not give them one: a file first (NUL), then the pipe */
        if (_fileno(fs) < 0 && !freopen("NUL", "w", fs)) continue;
        int fd = _open_osfhandle((intptr_t)st->wr, _O_WRONLY | _O_BINARY);
        if (fd >= 0 && _fileno(fs) >= 0) { _dup2(fd, _fileno(fs)); _setmode(_fileno(fs), _O_BINARY); }
    }
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    g_on = 1;
    char drain[40];
    snprintf(drain, sizeof drain, "%llx", (unsigned long long)(uintptr_t)&winlog_drain);
    SetEnvironmentVariableA("FFD_LOG_ACTIVE", "1");          /* win32.c: the crash handler (both modules) */
    SetEnvironmentVariableA("FFD_LOG_DRAIN", drain);         /* win32_log_drain: this process's drain, for ffd113.dll's copies too */
    SetEnvironmentVariableA("FFD_LOG_BUILD", FFD_LOG_RELEASE " (" FFD_LOG_BUILD ")");
    SDL_SetLogOutputFunction(sdl_log_out, NULL);             /* one SDL3.dll for ffd.exe and ffd113.dll */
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

static int has_crash(const char *path) {  /* the file holds a crash report or a FATAL line */
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    static char b[65536 + 16];
    size_t keep = 0;
    int hit = 0;
    DWORD got;
    while (!hit && ReadFile(h, b + keep, 65536, &got, NULL) && got) {
        size_t n = keep + got;
        b[n] = 0;
        for (size_t i = 0; i + 7 <= n && !hit; i++) hit = !memcmp(b + i, "[crash]", 7) || ((i == 0 || b[i - 1] == '\n') && !memcmp(b + i, "FATAL", 5));
        keep = n < 8 ? n : 8;
        memmove(b, b + n - keep, keep);
    }
    CloseHandle(h);
    return hit;
}
void winlog_dir(const char *root) {  /* the data folder is known: rotate, open last-run.txt, write what waited in memory */
    if (!g_on || !root || !*root) return;
    EnterCriticalSection(&g_cs);
    if (g_file != INVALID_HANDLE_VALUE) { LeaveCriticalSection(&g_cs); return; }
    char dir[MAX_PATH * 3], last[MAX_PATH * 3 + 32], prev[MAX_PATH * 3 + 32], crash[MAX_PATH * 3 + 32];
    snprintf(dir, sizeof dir, "%s/logs", root);
    snprintf(last, sizeof last, "%s/last-run.txt", dir);
    snprintf(prev, sizeof prev, "%s/previous-run.txt", dir);
    snprintf(crash, sizeof crash, "%s/last-crash.txt", dir);
    CreateDirectoryA(dir, NULL);
    if (has_crash(last)) CopyFileA(last, crash, FALSE);  /* Fable A5: a crashed run survives the restarts that reach the folder */
    DWORD disp = CREATE_ALWAYS;
    if (GetFileAttributesA(last) != INVALID_FILE_ATTRIBUTES && !MoveFileExA(last, prev, MOVEFILE_REPLACE_EXISTING))
        disp = OPEN_ALWAYS;  /* previous-run.txt locked (open in an editor): append to last-run.txt instead of emptying it */
    g_file = CreateFileA(last, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, disp, FILE_ATTRIBUTE_NORMAL, NULL);
    if (g_file != INVALID_HANDLE_VALUE && disp == OPEN_ALWAYS) {
        static const char sep[] = "\r\n[log] (the run before could not be moved to previous-run.txt; this run follows)\r\n";
        DWORD w; SetFilePointer(g_file, 0, NULL, FILE_END); WriteFile(g_file, sep, sizeof sep - 1, &w, NULL);
    }
    if (g_file != INVALID_HANDLE_VALUE && g_memn) put_file(g_mem, g_memn, 0);
    free(g_mem); g_mem = NULL; g_memn = 0;
    LeaveCriticalSection(&g_cs);
}
/* the logs folder for "Show log folder": also from ffd113.dll's copy, whose own state is off (Fable A3): the env flag says it is on */
int winlog_folder(char *out, size_t n, const char *root) {
    char on[4] = "";
    if (!root || !*root || !(g_on || (GetEnvironmentVariableA("FFD_LOG_ACTIVE", on, sizeof on) && on[0] == '1'))) return 0;
    snprintf(out, n, "%s\\logs", root);
    for (char *p = out; *p; p++) if (*p == '/') *p = '\\';
    return 1;
}
int winlog_open_folder(const char *root) {  /* Explorer on the plain path (Fable A12: no URL, so # % ? in folder names work) */
    char p[MAX_PATH * 3];
    if (!winlog_folder(p, sizeof p, root)) return 0;
    CreateDirectoryA(p, NULL);
    if (hidewin_kept("opening a browser or a folder")) return 0;
    return (INT_PTR)ShellExecuteA(NULL, "open", p, NULL, NULL, SW_SHOWNORMAL) > 32;
}
#elif !defined(__APPLE__) && !defined(__ANDROID__)  /* macOS and Android: poslog.c */
void winlog_start(void) {}
void winlog_dir(const char *root) { (void)root; }
void winlog_end(void **out) { out[0] = out[1] = NULL; }
int winlog_drain(int ms) { (void)ms; return 1; }
int winlog_folder(char *out, size_t n, const char *root) { (void)out; (void)n; (void)root; return 0; }
int winlog_open_folder(const char *root) { (void)root; return 0; }
#endif
