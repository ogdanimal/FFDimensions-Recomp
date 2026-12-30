/* quiet-run.exe [-same] [-limit SECONDS] PROGRAM [arguments]: runs a Windows test so that nobody at the PC notices it (12-26: a test window came to the
 * front and what was typed on the PC went into the game). From WSL or a script; a window program, so it has no console itself.
 *   - the program gets no console window (CREATE_NO_WINDOW) and stands on a desktop of its own that is never shown: a window there is not on the screen,
 *     not in the taskbar, and gets no key. -same: on the player's desktop (for a test that needs the real screen's clock), watched the same way
 *   - every 50 ms: is a window of the program, or of one it started, visible or in front? Then everything is ended at once, exit code 97
 *   - it all ends with this program, and after the limit (exit code 98; default 600 s)
 * Copied as NAME.exe beside NAME-real.exe it starts that one with all its arguments: so every test script is watched without a change (EXE=.../ffd.exe).
 * stdin, stdout and stderr go through. The environment too (from WSL: WSLENV). Its own lines go to stderr: "quiet-run: ..."
 * Build: tools/win/quiet-run.sh. Not part of any release. */
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <stdio.h>
#include <wchar.h>

static HANDLE g_job;
static wchar_t g_what[256];
static const wchar_t *g_where;
static void say(const wchar_t *fmt, ...) {
    wchar_t w[1200];
    char u[3600];
    DWORD n;
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf(w, 1199, fmt, ap);
    w[1199] = 0;
    va_end(ap);
    const int k = WideCharToMultiByte(CP_UTF8, 0, w, -1, u, sizeof u, NULL, NULL);
    if (k > 1) WriteFile(GetStdHandle(STD_ERROR_HANDLE), u, (DWORD)k - 1, &n, NULL);
}
static int ours(DWORD pid) {
    BYTE b[sizeof(JOBOBJECT_BASIC_PROCESS_ID_LIST) + 256 * sizeof(ULONG_PTR)];
    JOBOBJECT_BASIC_PROCESS_ID_LIST *l = (void *)b;
    if (!pid || !QueryInformationJobObject(g_job, JobObjectBasicProcessIdList, b, sizeof b, NULL)) return 0;
    for (DWORD i = 0; i < l->NumberOfProcessIdsInList; i++) if (l->ProcessIdList[i] == pid) return 1;
    return 0;
}
static void note(HWND h, const wchar_t *how) {
    wchar_t c[80] = L"", t[80] = L"";
    GetClassNameW(h, c, 80);
    InternalGetWindowText(h, t, 80);  /* (no message is sent to the window) */
    _snwprintf(g_what, 255, L"%ls, %ls: class %ls, title \"%ls\"", how, g_where, c, t);
}
static int g_sys;  /* Windows' own language indicator, which it makes in a program on any other desktop than the player's */
static BOOL CALLBACK each(HWND h, LPARAM hidden) {
    DWORD pid = 0;
    wchar_t c[80] = L"";
    if (!IsWindowVisible(h)) return TRUE;
    GetWindowThreadProcessId(h, &pid);
    if (!ours(pid)) return TRUE;
    if (hidden && GetClassNameW(h, c, 80) && (!wcscmp(c, L"UAC_InputIndicatorOverlayWnd") || !wcscmp(c, L"UAC Input Indicator"))) { g_sys = 1; return TRUE; }
    note(h, L"visible");
    return FALSE;
}
static int seen(HDESK own) {
    DWORD pid = 0;
    HWND f = GetForegroundWindow();
    g_where = L"on the player's screen";
    if (f) GetWindowThreadProcessId(f, &pid);
    if (f && ours(pid)) { note(f, L"in front"); return 1; }
    EnumWindows(each, 0);
    if (g_what[0]) return 1;
    g_where = L"on the hidden desktop";
    if (own) EnumDesktopWindows(own, each, 1);
    return g_what[0] != 0;
}
int wmain(int argc, wchar_t **argv) {
    static wchar_t cmd[32768], dn[64];
    static wchar_t me[MAX_PATH], real[MAX_PATH + 16];
    int i = 1, same = 0;
    double limit = 600;
    GetModuleFileNameW(NULL, me, MAX_PATH);
    wchar_t *base = wcsrchr(me, L'\\'), *dot = wcsrchr(me, L'.');
    if (base && dot > base && _wcsnicmp(base + 1, L"quiet-run", 9)) {  /* NAME.exe: NAME-real.exe, no options of ours */
        _snwprintf(real, MAX_PATH + 15, L"%.*ls-real.exe", (int)(dot - me), me);
        i = 0;
        argv[0] = real;
        limit = 1800;
    } else for (; i < argc && argv[i][0] == L'-'; i++) {
        if (!wcscmp(argv[i], L"-same")) same = 1;
        else if (!wcscmp(argv[i], L"-limit") && i + 1 < argc) limit = _wtof(argv[++i]);
        else { say(L"quiet-run: unknown option %ls\n", argv[i]); return 96; }
    }
    if (i >= argc) { say(L"quiet-run: no program\n"); return 96; }
    for (size_t n = 0; i < argc; i++) {  /* the arguments again, quoted as CommandLineToArgvW reads them */
        const wchar_t *a = argv[i];
        size_t sl = 0;
        if (n + 2 * wcslen(a) + 4 > 32767) { say(L"quiet-run: the command is too long\n"); return 96; }
        if (n) cmd[n++] = L' ';
        if (*a && !wcspbrk(a, L" \t\"")) { while (*a) cmd[n++] = *a++; cmd[n] = 0; continue; }  /* (cmd.exe wants its options bare) */
        cmd[n++] = L'"';
        for (; *a; a++) {
            if (*a == L'\\') sl++;
            else { if (*a == L'"') for (sl++; sl; sl--) cmd[n++] = L'\\'; sl = 0; }
            cmd[n++] = *a;
        }
        for (; sl; sl--) cmd[n++] = L'\\';
        cmd[n++] = L'"';
        cmd[n] = 0;
    }
    HDESK d = NULL;
    if (!same) {
        _snwprintf(dn, 63, L"ffdtest-%lu", GetCurrentProcessId());
        d = CreateDesktopW(dn, NULL, NULL, 0, GENERIC_ALL, NULL);
        if (!d) { say(L"quiet-run: no desktop of its own (error %lu): not started\n", GetLastError()); return 96; }
    }
    g_job = CreateJobObjectW(NULL, NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION li = {0};
    li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!g_job || !SetInformationJobObject(g_job, JobObjectExtendedLimitInformation, &li, sizeof li)) { say(L"quiet-run: no job (error %lu): not started\n", GetLastError()); return 96; }
    STARTUPINFOW si = {0};
    PROCESS_INFORMATION pi;
    si.cb = sizeof si;
    si.lpDesktop = d ? dn : NULL;
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW | STARTF_FORCEOFFFEEDBACK;
    si.wShowWindow = SW_HIDE;
    HANDLE *std[3] = {&si.hStdInput, &si.hStdOutput, &si.hStdError};
    const DWORD id[3] = {STD_INPUT_HANDLE, STD_OUTPUT_HANDLE, STD_ERROR_HANDLE};
    for (int k = 0; k < 3; k++) { *std[k] = GetStdHandle(id[k]); if (*std[k] && *std[k] != INVALID_HANDLE_VALUE) SetHandleInformation(*std[k], HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT); }
    if (!CreateProcessW(NULL, cmd, NULL, NULL, TRUE, CREATE_SUSPENDED | CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, NULL, NULL, &si, &pi)) { say(L"quiet-run: cannot start (error %lu): %ls\n", GetLastError(), cmd); return 96; }
    if (!AssignProcessToJobObject(g_job, pi.hProcess)) { say(L"quiet-run: not in the job (error %lu): not started\n", GetLastError()); TerminateProcess(pi.hProcess, 96); return 96; }
    ResumeThread(pi.hThread);
    const ULONGLONG t0 = GetTickCount64();
    unsigned checks = 0;
    DWORD rc = 0;
    for (;;) {
        const int done = WaitForSingleObject(pi.hProcess, 50) == WAIT_OBJECT_0;
        const double t = (double)(GetTickCount64() - t0) / 1000;
        checks++;
        if (!done && seen(d)) {
            TerminateJobObject(g_job, 97);
            say(L"quiet-run: ENDED after %.2f s, a window was %ls\n", t, g_what);
            return 97;
        }
        if (done) break;
        if (t > limit) { TerminateJobObject(g_job, 98); say(L"quiet-run: ended at its limit of %.0f s (%u checks, no window seen)\n", limit, checks); return 98; }
    }
    GetExitCodeProcess(pi.hProcess, &rc);
    say(L"quiet-run: no window seen, %u checks in %.1f s%ls, exit code %lu\n", checks, (double)(GetTickCount64() - t0) / 1000, d ? g_sys ? L", desktop of its own (Windows' language indicator there)" : L", desktop of its own" : L", the player's desktop", rc);
    return (int)rc;
}
