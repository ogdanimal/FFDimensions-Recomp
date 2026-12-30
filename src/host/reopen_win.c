/* reopen.h on Windows, which has no exec. The first process ends its game and closes its files and then only waits; the keeper (this program with
 * --reopen-keeper: no window, no log, no game) starts the game, waits for it, and starts it again as often as it asks. The first process returns the last
 * exit code. All of them end when the first one is ended. Never more than three processes. */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "hidewin.h"
#include "reopen.h"
#include "winlog.h"
#include "datadir.h"  /* datadir_unlock */
#include "../runtime/testhooks.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define MAGIC 0x52464646u
typedef struct {            /* shared by the first process, the keeper and the game it started */
    uint32_t magic, ask;    /* ask: the game that just ended wants to open again */
    char win[96];
    wchar_t cmd[32768], cwd[1024];
} shared_t;
static wchar_t *g_env, g_exe[2048];
static shared_t *g_sh;  /* a game the keeper started */

static wchar_t *env_block(const wchar_t *src, const char *win, HANDLE map, int k) {  /* a copy without our own names, then ours; sorted order is not needed */
    size_t n = 0;
    for (const wchar_t *p = src; *p; p += wcslen(p) + 1) n += wcslen(p) + 1;
    wchar_t *o = calloc(n + 400, sizeof *o), *q = o;
    if (!o) return NULL;
    for (const wchar_t *p = src; *p; p += wcslen(p) + 1) if (_wcsnicmp(p, L"FFD_REOPEN", 10) && (_wcsnicmp(p, L"FFD_UPDATE", 10) || !_wcsnicmp(p, L"FFD_UPDATE_TEST", 15))) { wcscpy(q, p); q += wcslen(q) + 1; }
    if (map) q += swprintf(q, 60, L"FFD_REOPENED=%d", k) + 1, q += swprintf(q, 60, L"FFD_REOPEN_MAP=%llx", (unsigned long long)(uintptr_t)map) + 1;
    if (win && *win) q += swprintf(q, 160, L"FFD_REOPEN_WIN=%hs", win) + 1;
    *q = 0;
    return o;
}
static HANDLE job_make(void) {  /* what is started in it ends with this process; what the game itself starts (a browser) stays out of it */
    HANDLE j = CreateJobObjectW(NULL, NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION li;
    memset(&li, 0, sizeof li);
    li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_SILENT_BREAKAWAY_OK;
    if (j) SetInformationJobObject(j, JobObjectExtendedLimitInformation, &li, sizeof li);
    return j;
}
static int start(wchar_t *cmd, wchar_t *env, const wchar_t *cwd, HANDLE out, HANDLE err, HANDLE job, PROCESS_INFORMATION *pi) {  /* suspended */
    STARTUPINFOW si;
    if (test_getenv("FFD_TEST_REOPEN_FAIL")) return 0;  /* TEST: as if it could not be started */
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    if (out || err) { si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = out; si.hStdError = err; }
    if (!CreateProcessW(g_exe, cmd, NULL, NULL, TRUE, CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT | (hidewin_on() ? CREATE_NO_WINDOW : 0), env, cwd && *cwd ? cwd : NULL, &si, pi)) return 0;
    if (job && !AssignProcessToJobObject(job, pi->hProcess)) {  /* the game plays all the same; only "one ends, all end" is lost */
        char t[80];
        DWORD n;
        const int len = snprintf(t, sizeof t, "reopen: not in one job (error %lu)\r\n", GetLastError());
        if (err && err != INVALID_HANDLE_VALUE) WriteFile(err, t, (DWORD)len, &n, NULL);
    }
    return 1;
}
static void failed(int ask, HANDLE err) {  /* err: where the log goes (stderr is closed by then) */
    char t[160];
    DWORD n;
    const int len = snprintf(t, sizeof t, "reopen: %s\r\n", reopen_failed(ask));
    if (err && err != INVALID_HANDLE_VALUE) WriteFile(err, t, (DWORD)len, &n, NULL);
    if (!reopen_env("FFD_NO_DIALOGS", t, sizeof t) && !hidewin_kept("a message box")) MessageBoxA(NULL, reopen_failed(ask), "Final Fantasy Dimensions", MB_OK | MB_ICONWARNING);
}
static int keeper(shared_t *s, HANDLE map) {  /* no window, no log, no game: starts it, waits, starts it again when it asked for that */
    HANDLE job = job_make();
    DWORD code = 1;
    wchar_t *own = GetEnvironmentStringsW();
    if (!own) return 1;
    int k = 0;
    do {
        char *a = reopen_test_args(++k);
        char win[96];
        memcpy(win, s->win, sizeof win);
        win[sizeof win - 1] = 0;
        const int ask = s->ask;
        s->ask = 0;
        s->win[0] = 0;
        wchar_t *env = env_block(own, win, map, k), *cmd = calloc(32768, sizeof *cmd);
        PROCESS_INFORMATION pi;
        if (cmd) { if (a) swprintf(cmd, 32768, L"\"%ls\" %hs", g_exe, a); else wcscpy(cmd, s->cmd); }
        if (!env || !cmd || !start(cmd, env, s->cwd, GetStdHandle(STD_OUTPUT_HANDLE), GetStdHandle(STD_ERROR_HANDLE), job, &pi)) {
            failed(ask, GetStdHandle(STD_ERROR_HANDLE));
            return 1;
        }
        free(env); free(cmd);
        AllowSetForegroundWindow(pi.dwProcessId);
        ResumeThread(pi.hThread);
        CloseHandle(pi.hThread);
        WaitForSingleObject(pi.hProcess, INFINITE);
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hProcess);
    } while (s->ask);
    return (int)code;
}
int reopen_begin(int argc, char **argv) {
    char t[40];
    GetModuleFileNameW(NULL, g_exe, sizeof g_exe / sizeof *g_exe);
    HANDLE map = NULL;
    if (reopen_env("FFD_REOPEN_MAP", t, sizeof t)) map = (HANDLE)(uintptr_t)strtoull(t, NULL, 16);
    shared_t *s = map ? MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(shared_t)) : NULL;
    if (s && s->magic != MAGIC) { UnmapViewOfFile(s); s = NULL; }
    if (s && argc == 2 && !strcmp(argv[1], "--reopen-keeper")) return keeper(s, map);
    if (s) { g_sh = s; SetHandleInformation(map, HANDLE_FLAG_INHERIT, 0); return -1; }  /* it only has to say so when it wants to open again */
    wchar_t *e = GetEnvironmentStringsW();
    if (e) { g_env = env_block(e, NULL, NULL, 0); FreeEnvironmentStringsW(e); }
    return -1;
}
int reopen_possible(void) { return GetModuleFileNameW(NULL, g_exe, sizeof g_exe / sizeof *g_exe) > 0; }
int reopen_now(int rc) {
    char t[96];
    if (!reopen_env("FFD_REOPEN_ASK", t, sizeof t)) return rc;
    const int ask = atoi(t);
    void *std[2] = {NULL, NULL};
    if (g_sh) {  /* the keeper opens it */
        if (reopen_env("FFD_REOPEN_WIN", t, sizeof t)) memcpy(g_sh->win, t, sizeof t);
        g_sh->ask = ask;
        return rc;
    }
    SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
    HANDLE map = CreateFileMappingW(INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE, 0, sizeof(shared_t), NULL);
    shared_t *s = map ? MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(shared_t)) : NULL;
    wchar_t *env = s && g_env ? env_block(g_env, NULL, map, 0) : NULL;
    if (env) {
        s->magic = MAGIC;
        s->ask = ask;
        if (reopen_env("FFD_REOPEN_WIN", t, sizeof t)) memcpy(s->win, t, sizeof t);
        wcsncpy(s->cmd, GetCommandLineW(), 32767);
        GetCurrentDirectoryW(1024, s->cwd);
        static wchar_t k[2200];
        swprintf(k, 2200, L"\"%ls\" --reopen-keeper", g_exe);
        winlog_end(std);
        datadir_unlock();  /* the next game takes the data folder's lock (datadir_lock.inc); this process only waits from here */
        HANDLE job = job_make();
        PROCESS_INFORMATION pi;
        if (start(k, env, s->cwd, std[0], std[1], job, &pi)) {
            AllowSetForegroundWindow(ASFW_ANY);
            ResumeThread(pi.hThread);
            /* it only waits: its game, window, sound and graphics memory are gone. What the system's and the driver's own threads still hold is left alone
             * (measured 12-23: 10 sleeping threads, about 400 handles, none of our files, no graphics memory); its memory may be paged out */
            SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
            WaitForSingleObject(pi.hProcess, INFINITE);
            DWORD code = 1;
            GetExitCodeProcess(pi.hProcess, &code);
            TerminateProcess(GetCurrentProcess(), code);
        }
    }
    failed(ask, std[1]);
    return rc ? rc : 1;
}
#endif
