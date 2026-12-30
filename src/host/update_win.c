/* The update on Windows (update.h's last part). Test: tools/win/updwin-test.py, which stops the program after every single step.
 *
 * The program's folder:  ffd.exe  ffd-<version>\ (everything it needs: tools/win/ffd.exe.manifest)  and a few texts.
 *   update-new\          the new version, unpacked and checked, with list.txt = every name we put there; after the swap the few texts, until the new version lives
 *   ffd-<old>\ffd.exe    the old program, whole, for the way back: a second name (hard link) for the file ffd.exe was
 *   ffd-update.txt       the note: from, to, step, how often the new one was started without a sign of life
 *   ffd-update.lock      held by the process that is at it; gone with it
 *
 * ONE step changes what a player starts: the new ffd.exe is renamed over the old one. Before it nothing the old version needs has been touched, after it
 * nothing the new one needs is missing. A running program's file can't be replaced, unless it has a second name; that is why the old one gets one first.
 * On a drive without second names there is no update (UPDATE_DRIVE).
 *
 * The guard is the process that swapped: it has nothing else to do any more, starts the new version and waits. Two words come through memory they share:
 * "it lives", "closing". Gone without a word = back at once. When the guard went, too, the note decides at the next start: once allowed, twice in a row = back.
 *
 * Nothing is taken away but names on our own lists (files.txt, list.txt). What a player laid into our folders stays. */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "update.h"
#include "update_ver.h"
#include "update_zip.h"
#include "datadir.h"
#include "engine113.h"
#include "hidewin.h"
#include "winlog.h"
#include "../runtime/testhooks.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

const char k_update_package[] = "FFDimensions-windows-x64-v%s.zip";
enum { P = 1400, MAGIC = 0x55464646 };
enum { UNPACK, SWAP, LIVES, BACK, UNDO, STEPS };  /* the note's step. SWAP: also "swapped, not proven yet": whose program runs tells which */
static const char *const k_step[STEPS] = {"unpack", "swap", "lives", "back", "undo"};
typedef struct { char from[UPDATE_VER], to[UPDATE_VER]; int step, starts, backs; } note_t;
typedef struct { uint32_t magic; volatile LONG word; } words_t;  /* the guard's and the new version's */
enum { NOTHING, RUNS, ALIVE, CLOSING };

static wchar_t g_dir[1100], g_exe[1200], *g_env;  /* the folder with a \ at the end, the program in it, the environment as it came */
static HANDLE g_lock, g_err;

static void say(const char *f, ...) {
    char t[700];
    va_list a;
    va_start(a, f);
    int n = snprintf(t, sizeof t, "update: ");
    n += vsnprintf(t + n, sizeof t - (size_t)n - 3, f, a);
    va_end(a);
    if (n > (int)sizeof t - 3) n = (int)sizeof t - 3;
    strcpy(t + n, "\r\n");
    DWORD w;
    if (g_err && g_err != INVALID_HANDLE_VALUE) WriteFile(g_err, t, (DWORD)n + 2, &w, NULL); else { fputs(t, stderr); fflush(stderr); }
}
static void step(int n) {  /* TEST: the program is gone right after step n, as with a power cut */
    const char *e = test_getenv("FFD_TEST_UPDATE_STOP");
    if (e && atoi(e) == n) { say("TEST: stopped after step %d", n); TerminateProcess(GetCurrentProcess(), 99); }
}
static const wchar_t *at(wchar_t *o, const wchar_t *f, ...) {  /* a path in the program's folder */
    va_list a;
    va_start(a, f);
    wcscpy(o, g_dir);
    if (vswprintf(o + wcslen(o), P - wcslen(g_dir), f, a) < 0) o[0] = 0;  /* (too long: no file has that name) */
    va_end(a);
    return o;
}
static DWORD attr(const wchar_t *p) { return GetFileAttributesW(p); }
static int there(const wchar_t *p) { return attr(p) != INVALID_FILE_ATTRIBUTES; }
static int plain_dir(const wchar_t *p) { const DWORD a = attr(p); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) && !(a & FILE_ATTRIBUTE_REPARSE_POINT); }
static int gone(const wchar_t *p) {
    const DWORD a = attr(p);
    if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_READONLY) && !(a & FILE_ATTRIBUTE_DIRECTORY)) SetFileAttributesW(p, a & ~(DWORD)FILE_ATTRIBUTE_READONLY);  /* (a copy tool's or the player's mark: Windows would refuse) */
    return DeleteFileW(p) || GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND;
}
/* a rename that is on the disk when it returns. Somebody may look at a new file for a moment (a virus scanner): up to 3 seconds of patience */
static int move(const wchar_t *a, const wchar_t *b, int over) {
    const DWORD m = over ? attr(b) : INVALID_FILE_ATTRIBUTES;
    if (m != INVALID_FILE_ATTRIBUTES && (m & FILE_ATTRIBUTE_READONLY)) SetFileAttributesW(b, m & ~(DWORD)FILE_ATTRIBUTE_READONLY);
    for (int i = 0;; i++) {
        if (MoveFileExW(a, b, MOVEFILE_WRITE_THROUGH | (over ? MOVEFILE_REPLACE_EXISTING : 0))) return 1;
        const DWORD e = GetLastError();
        if ((e != ERROR_SHARING_VIOLATION && e != ERROR_ACCESS_DENIED && e != ERROR_LOCK_VIOLATION) || i == 15) { say("%ls -> %ls: error %lu", a, b, e); SetLastError(e); return 0; }
        Sleep(200);
    }
}
static char *slurp(const wchar_t *p) {  /* a small text file; NULL = none */
    HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return NULL;
    DWORD n = GetFileSize(f, NULL), r = 0;
    char *t = n < 200000 ? malloc((size_t)n + 1) : NULL;
    if (t && (!ReadFile(f, t, n, &r, NULL) || r != n)) { free(t); t = NULL; }
    if (t) t[n] = 0;
    CloseHandle(f);
    return t;
}
static int store(const wchar_t *p, const char *t) {
    HANDLE f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    DWORD w = 0;
    const DWORD n = (DWORD)strlen(t);
    const int ok = WriteFile(f, t, n, &w, NULL) && w == n && FlushFileBuffers(f);
    return CloseHandle(f) && ok;
}

static int store_new(const wchar_t *p, const char *t, DWORD *e) {  /* only where nothing is; what could not be written whole goes again */
    HANDLE f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    *e = GetLastError();
    if (f == INVALID_HANDLE_VALUE) return 0;
    DWORD w = 0;
    const DWORD n = (DWORD)strlen(t);
    int ok = WriteFile(f, t, n, &w, NULL) && w == n && FlushFileBuffers(f);
    if (!ok) *e = GetLastError();
    if (!CloseHandle(f) && ok) { ok = 0; *e = GetLastError(); }
    if (!ok) gone(p);
    return ok;
}

/* ---- the note ---- */
static const char k_head[] = "FFDimensions update\n";
static int note_read(note_t *n) {
    wchar_t p[P];
    char st[16];
    memset(n, 0, sizeof *n);
    char *t = slurp(at(p, L"ffd-update.txt"));
    int ok = t && !strncmp(t, k_head, sizeof k_head - 1) && sscanf(t + sizeof k_head - 1, "from=%23[0-9.]\nto=%23[0-9.]\nstep=%15[a-z]\nstarts=%d\nbacks=%d", n->from, n->to, st, &n->starts, &n->backs) == 5 &&
             update_ver_ok(n->from) && update_ver_ok(n->to);
    free(t);
    if (!ok) return 0;
    for (n->step = 0; n->step < STEPS && strcmp(st, k_step[n->step]); n->step++) {}
    return n->step < STEPS;
}
static int note_write(const note_t *n) {
    wchar_t p[P], q[P];
    char t[200];
    snprintf(t, sizeof t, "%sfrom=%s\nto=%s\nstep=%s\nstarts=%d\nbacks=%d\n", k_head, n->from, n->to, k_step[n->step], n->starts, n->backs);
    return store(at(q, L"ffd-update.tmp"), t) && move(q, at(p, L"ffd-update.txt"), 1);
}
static void note_away(void) { wchar_t p[P]; gone(at(p, L"ffd-update.txt")); gone(at(p, L"ffd-update.tmp")); }

/* ---- where we are, and the lock ---- */
/* which file the program is: "drive:number". A game that still runs when another one has updated finds another file under its name */
static int exe_id(char o[60]) {
    BY_HANDLE_FILE_INFORMATION i;
    HANDLE f = CreateFileW(g_exe, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    const int ok = f != INVALID_HANDLE_VALUE && GetFileInformationByHandle(f, &i);
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    snprintf(o, 60, "%lx:%lx:%lx", ok ? i.dwVolumeSerialNumber : 0, ok ? i.nFileIndexHigh : 0, ok ? i.nFileIndexLow : 0);
    return ok;
}
static int still_ours(void) {  /* update_sys_boot has noted it, for both copies of this file */
    char was[60], now[60];
    const DWORD n = GetEnvironmentVariableA("FFD_UPDATE_EXE", was, sizeof was);
    if (n && n < sizeof was && exe_id(now) && !strcmp(was, now)) return 1;
    say("another version has come in since this one was started");
    return 0;
}
static int init(void) {
    if (g_exe[0]) return 1;
    const DWORD n = GetModuleFileNameW(NULL, g_exe, 1100);
    wchar_t *s = n && n < 1100 ? wcsrchr(g_exe, L'\\') : NULL;
    if (!s) { g_exe[0] = 0; return 0; }
    wcsncpy(g_dir, g_exe, (size_t)(s + 1 - g_exe));
    return 1;
}
/* the pages of 1.1.3 come from ffd113.dll, which has its own copy of this file: one process, one lock */
static int lock(void) {
    char t[60];
    unsigned long pid = 0;
    unsigned long long h = 0;
    wchar_t p[P];
    if (g_lock) return 1;
    const DWORD n = GetEnvironmentVariableA("FFD_UPDATE_LOCK", t, sizeof t);
    if (n && n < sizeof t && sscanf(t, "%lu:%llx", &pid, &h) == 2 && pid == GetCurrentProcessId()) { g_lock = (HANDLE)(uintptr_t)h; return 1; }
    HANDLE f = CreateFileW(at(p, L"ffd-update.lock"), GENERIC_WRITE | DELETE, 0, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    g_lock = f;
    snprintf(t, sizeof t, "%lu:%llx", GetCurrentProcessId(), (unsigned long long)(uintptr_t)f);
    SetEnvironmentVariableA("FFD_UPDATE_LOCK", t);
    return 1;
}
static void unlock(void) { if (g_lock) CloseHandle(g_lock); g_lock = NULL; SetEnvironmentVariableA("FFD_UPDATE_LOCK", NULL); }

/* ---- taking away what is ours, and only that ---- */
/* the names in `list` (first line `head`) below `dir`; its folders when they are empty then; the list and `dir` itself last. 1 = nothing of ours is left in it (0: in use) */
static int clear(const wchar_t *dir, const wchar_t *list, const char *head) {
    wchar_t lp[P], p[P];
    const size_t nh = strlen(head), root = wcslen(dir) + 1;
    int left = 0;
    if (!plain_dir(dir) || swprintf(lp, P, L"%ls\\%ls", dir, list) < 0) return 1;
    char *t = slurp(lp);
    if (!t) { RemoveDirectoryW(dir); return 1; }  /* (stopped between the two; or not ours, then it isn't empty and stays) */
    if (strncmp(t, head, nh) || (t[nh] != '\n' && t[nh] != '\r')) { free(t); return 1; }
    for (int folders = 0; folders < 2; folders++) for (char *s = t + nh; *s;) {
        s += strspn(s, "\r\n");
        const size_t n = strcspn(s, "\r\n");
        char name[208];
        if (n && n < sizeof name) {
            memcpy(name, s, n); name[n] = 0;
            if (update_name_ok(name) && swprintf(p, P, L"%ls\\%hs", dir, name) > 0) {
                int own = 1;
                for (wchar_t *q = p + root; *q; q++) if (*q == '/') { *q = 0; own &= !there(p) || plain_dir(p); *q = '\\'; }  /* (a link to elsewhere: not our folder) */
                if (own && !folders) left += !gone(p);
                else if (own) for (wchar_t *q; (q = wcsrchr(p, L'\\')) && q > p + root;) { *q = 0; RemoveDirectoryW(p); }
            }
        }
        s += n;
    }
    free(t);
    if (left) { say("%ls: %d file(s) in use, later", dir, left); return 0; }  /* the list stays until then */
    if (!gone(lp)) return 0;
    if (!RemoveDirectoryW(dir)) say("%ls: what is left in it isn't ours, it stays", dir);
    return 1;
}
/* what lies beside the program and tells the player, or a launcher, which version this is. It waits in update-new until the new version lives: whoever goes back has the old
 * one's still. `patient`: at a start. Else it is a frame of the game, where a file somebody holds waits for the next start. 1 = all are in */
static int texts(int patient) {
    static const wchar_t *const t[] = {L"README.txt", L"THIRD-PARTY.txt", L"recomplauncher.json"};
    wchar_t a[P], b[P];
    int all = 1;
    for (int i = 0; i < 3; i++) if (there(at(a, L"update-new\\%ls", t[i])))
        all &= patient ? move(a, at(b, L"%ls", t[i]), 1) : MoveFileExW(a, at(b, L"%ls", t[i]), MOVEFILE_WRITE_THROUGH | MOVEFILE_REPLACE_EXISTING) != 0;
    return all;
}
static int drop_new(void) { wchar_t p[P]; return clear(at(p, L"update-new"), L"list.txt", "update-new"); }
static int only_program(const wchar_t *dir) {  /* nothing in it but an ffd.exe, or nothing at all */
    wchar_t p[P];
    WIN32_FIND_DATAW f;
    int only = 1;
    if (swprintf(p, P, L"%ls\\*", dir) < 0) return 0;
    HANDLE h = FindFirstFileW(p, &f);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do only &= !wcscmp(f.cFileName, L".") || !wcscmp(f.cFileName, L"..") || (!_wcsicmp(f.cFileName, L"ffd.exe") && !(f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY));
    while (FindNextFileW(h, &f));
    FindClose(h);
    return only;
}
/* another version's folder. Ours by its name, its manifest and its list; never the running one's */
static int clear_version(const char *v) {
    wchar_t p[P], q[P];
    char want[60], head[40];
    if (!strcmp(v, update_ver_own())) return 0;
    if (!plain_dir(at(p, L"ffd-%hs", v))) return 1;
    /* is it ours at all? Its manifest says so; without one (stopped while clearing) its list; without both only when our second name for the program is all there is */
    snprintf(want, sizeof want, "name=\"ffd-%s\"", v);
    const int k = snprintf(head, sizeof head, "ffd-%s", v);
    char *m = slurp(at(q, L"ffd-%hs\\ffd-%hs.manifest", v, v)), *l = m ? NULL : slurp(at(q, L"ffd-%hs\\files.txt", v));
    const int ours = m ? strstr(m, want) != NULL : l ? !strncmp(l, head, (size_t)k) && (l[k] == '\n' || l[k] == '\r') : only_program(p);
    free(m); free(l);
    if (!ours) return 1;
    /* its program first: when that one still runs (a guard, a second game), everything it may need stays */
    if (!gone(at(q, L"ffd-%hs\\ffd.exe", v))) return 0;
    return clear(p, L"files.txt", head);
}
static void aside(const char *v) {  /* a folder of that name is still there: something in it isn't ours. It keeps all it has, under another name */
    wchar_t p[P], q[P];
    if (!there(at(p, L"ffd-%hs", v))) return;
    for (int i = 1; i < 100; i++) if (!there(at(q, L"ffd-%hs.kept%d", v, i))) { if (move(p, q, 0)) say("%ls holds something that isn't ours: now %ls", p, q); return; }
}

/* ---- can it be done here? ---- */
update_why_t update_sys_can(int64_t package_size) {
    wchar_t a[P], b[P];
    ULARGE_INTEGER room;
    if (!init() || !plain_dir(at(a, L"ffd-%hs", update_ver_own()))) return UPDATE_NO_RIGHTS;
    if (!still_ours()) return UPDATE_SECOND_GAME;
    /* a version that is still watched (update_sys_boot) finds the lock with its guard, which only waits: no second game */
    const int mine = g_lock != NULL, watched = GetEnvironmentVariableA("FFD_UPDATE_WORDS", NULL, 0) != 0;
    if (!lock() && !watched) {
        const DWORD e = GetLastError();
        return e == ERROR_SHARING_VIOLATION || e == ERROR_DELETE_PENDING ? UPDATE_SECOND_GAME : UPDATE_NO_RIGHTS;
    }
    update_why_t r = UPDATE_FINE;
    int made = 0, linked = 0;  /* two files of this try alone, made only where nothing is: whatever else lies here stays, whoever made it */
    DWORD e = 0;
    for (int i = 1; i < 100 && !linked && (!made || e == ERROR_ALREADY_EXISTS); i++) {
        if (made) made = !gone(a);
        if (made) break;
        at(a, L"ffd-update.try%lu-%da", GetCurrentProcessId(), i); at(b, L"ffd-update.try%lu-%db", GetCurrentProcessId(), i);
        if (!(made = store_new(a, "x", &e))) { if (e == ERROR_FILE_EXISTS || e == ERROR_ALREADY_EXISTS) continue; break; }
        linked = CreateHardLinkW(b, a, NULL);
        e = linked ? 0 : GetLastError();
    }
    if (!made) r = e == ERROR_DISK_FULL ? UPDATE_NO_ROOM : UPDATE_NO_RIGHTS;
    else if (!linked || test_getenv("FFD_TEST_UPDATE_NOLINK")) r = UPDATE_DRIVE;
    if (linked && !gone(b)) r = UPDATE_NO_RIGHTS;  /* (writing allowed, taking away not) */
    if (made && !gone(a)) r = UPDATE_NO_RIGHTS;
    const ULONGLONG want = (ULONGLONG)package_size * 3 + 50000000;
    if (r == UPDATE_FINE && GetDiskFreeSpaceExW(g_dir, &room, NULL, NULL) && room.QuadPart < want) { update_need((int64_t)(want - room.QuadPart)); r = UPDATE_NO_ROOM; }
    note_t n;
    if (r == UPDATE_FINE && g_lock && !note_read(&n)) { drop_new(); if (there(at(a, L"update-new"))) { update_left("update-new"); r = UPDATE_LEFTOVERS; } }  /* (update-new without a note: what is ours in it goes, anything else stays and is in the way) */
    if (!mine) unlock();
    return r;
}

/* ---- unpack, try, drop ---- */
void update_sys_drop(void) {
    note_t n;
    if (!init() || !lock()) return;
    if ((!note_read(&n) || n.step == UNPACK) && drop_new()) note_away();  /* past unpacking: the swap's own business */
    unlock();
}
update_why_t update_sys_unpack(const uint8_t *file, size_t len, const char *version, const atom_int *stop, atom_i64 *done) {
    wchar_t p[P];
    note_t n;
    if (!init() || !update_ver_newer(version, update_ver_own())) return UPDATE_WRONG_FILE;
    if (!lock()) return UPDATE_SECOND_GAME;
    if (!still_ours()) { unlock(); return UPDATE_SECOND_GAME; }
    if (note_read(&n) && (n.step == SWAP || n.step == BACK)) { unlock(); return UPDATE_SECOND_GAME; }  /* an earlier one isn't decided yet */
    if (!drop_new()) { say("update-new is there and not (only) ours"); unlock(); return UPDATE_DISK; }
    snprintf(n.from, sizeof n.from, "%s", update_ver_own());
    snprintf(n.to, sizeof n.to, "%s", version);
    n.step = UNPACK; n.starts = n.backs = 0;
    update_why_t r = note_write(&n) ? UPDATE_FINE : UPDATE_NO_RIGHTS;
    step(1);
    if (r == UPDATE_FINE) r = update_zip_unpack(file, len, version, at(p, L"update-new"), stop, done);
    step(2);
    if (r != UPDATE_FINE) update_sys_drop();
    return r;
}

/* the environment as this process got it, without our own names and reopen's (the tests' stay); `words`: what the new version talks through. The window comes up
 * where it was (reopen.h) */
static wchar_t *env_for(HANDLE words) {
    size_t n = 0;
    const wchar_t *p;
    for (p = g_env; p && *p; p += wcslen(p) + 1) n += wcslen(p) + 1;
    char win[96];
    const DWORD nw = GetEnvironmentVariableA("FFD_REOPEN_WIN", win, sizeof win);
    wchar_t *o = calloc(n + 260, sizeof *o), *q = o;
    if (!o) return NULL;
    for (p = g_env; p && *p; p += wcslen(p) + 1) if ((_wcsnicmp(p, L"FFD_UPDATE", 10) || !_wcsnicmp(p, L"FFD_UPDATE_TEST", 15)) && _wcsnicmp(p, L"FFD_REOPEN", 10)) { wcscpy(q, p); q += wcslen(q) + 1; }
    if (nw && nw < sizeof win) q += swprintf(q, 160, L"FFD_REOPEN_WIN=%hs", win) + 1, q += swprintf(q, 30, L"FFD_REOPENED=1") + 1;
    if (words) swprintf(q, 70, L"FFD_UPDATE_WORDS=%llx", (unsigned long long)(uintptr_t)words);
    return o;
}
static HANDLE start(const wchar_t *exe, wchar_t *cmd, const wchar_t *cwd, HANDLE words, HANDLE out, DWORD *why) {
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    if (out || g_err) { si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = out; si.hStdError = g_err; }
    wchar_t *env = env_for(words);
    const UINT mode = SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);  /* a broken one: no box of Windows' own */
    const int ok = env && CreateProcessW(exe, cmd, NULL, NULL, TRUE, CREATE_UNICODE_ENVIRONMENT | (hidewin_on() ? CREATE_NO_WINDOW : 0), env, cwd, &si, &pi);
    *why = ok ? 0 : GetLastError();
    SetErrorMode(mode);
    free(env);
    if (!ok) return NULL;
    AllowSetForegroundWindow(pi.dwProcessId);
    CloseHandle(pi.hThread);
    return pi.hProcess;
}
update_why_t update_sys_try(const atom_int *stop) {
    wchar_t exe[P], dir[P], cmd[P + 60];
    note_t n;
    DWORD why, code = 0;
    if (!init() || !note_read(&n) || n.step != UNPACK) return UPDATE_REFUSED;
    at(dir, L"update-new"); at(exe, L"update-new\\ffd.exe");
    swprintf(cmd, P + 60, L"\"%ls\" --update-check %hs", exe, n.to);
    HANDLE h = start(exe, cmd, dir, NULL, NULL, &why);
    if (!h) { say("the new version can't be started: error %lu", why); return UPDATE_REFUSED; }
    update_why_t r = UPDATE_FINE;
    for (int i = 0; WaitForSingleObject(h, 100) == WAIT_TIMEOUT; i++) if (*stop || i > 1200) {  /* two minutes; it is our own check and nothing has changed yet */
        r = *stop ? UPDATE_BROKEN_OFF : UPDATE_NOT_PASSED;
        TerminateProcess(h, 1);
        WaitForSingleObject(h, 5000);
        break;
    }
    GetExitCodeProcess(h, &code);
    CloseHandle(h);
    if (r == UPDATE_FINE && code != UPDATE_CHECK_GOOD) { say("the new version's own check: code 0x%lx", code); r = UPDATE_NOT_PASSED; }
    step(3);
    return r;
}
int update_sys_check(void) {  /* --update-check, in the new version: SDL and Dawn are loaded when we get here; now what is loaded later */
    wchar_t p[P];
    if (!init()) return 0;
    if (!there(at(p, L"ffd-%hs\\deps\\fonts\\NotoSans-Regular.ttf", update_ver_own()))) return 0;
    HMODULE m = LoadLibraryExW(at(p, L"ffd-%hs\\ffd113.dll", update_ver_own()), NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    return m && GetProcAddress(m, ENGINE113_MAIN) && GetProcAddress(m, ENGINE113_SET_IMPORT);  /* (without the second one the launcher would not take it) */
}

/* ---- the swap, the guard, the way back ---- */
/* THE step: `from` becomes the program. The present one keeps a second name, `keep`, or nothing is changed */
static int set_exe(const wchar_t *from, const wchar_t *keep) {
    if (!gone(keep)) { say("%ls is in use", keep); return 0; }
    if (!CreateHardLinkW(keep, g_exe, NULL)) { say("no second name for the program: error %lu", GetLastError()); return 0; }
    step(6);
    return !test_getenv("FFD_TEST_UPDATE_REFUSE") && move(from, g_exe, 1);
}
static int ended(DWORD code) { return code > 0x7fffffff ? 1 : (int)code; }  /* a crash's code (0xC0000005) is below 0 as an int, and below 0 means "go on" to our caller */
static int guard(note_t *n, HANDLE out, const wchar_t *cwd);
/* a version can be gone back to only when its folder still has every file on its list: a launcher that updates games by itself may have taken them (RecompLauncher clears away
 * what its last release brought; it knows nothing of the note) */
static int whole_version(const char *v) {
    wchar_t p[P];
    char head[40];
    int all = there(at(p, L"ffd-%hs\\ffd.exe", v)) && plain_dir(at(p, L"ffd-%hs", v));
    char *t = all ? slurp(at(p, L"ffd-%hs\\files.txt", v)) : NULL;
    const int k = snprintf(head, sizeof head, "ffd-%s", v);
    all = t && !strncmp(t, head, (size_t)k) && (t[k] == '\n' || t[k] == '\r');
    for (char *s = t ? t + k : NULL; all && *s;) {
        s += strspn(s, "\r\n");
        const size_t n = strcspn(s, "\r\n");
        const char end = s[n];
        s[n] = 0;
        if (n && !(update_name_ok(s) && there(at(p, L"ffd-%hs\\%hs", v, s)))) all = 0;
        s[n] = end;
        s += n;
    }
    free(t);
    if (!all) say("%s isn't whole any more: no way back", v);
    return all;
}
/* one note: one way forward and one way back, and each is counted in the note BEFORE anything is changed. A way back that was cut off may be tried once more (the first
 * one that comes through takes the second name away, so there is never a second change). After that, or without a note that can be written, nothing is changed any more */
enum { BACKS = 2 };
static int back(note_t *n, HANDLE out, const wchar_t *cwd) {  /* the old program again, then start it */
    wchar_t from[P], keep[P];
    DWORD why, code = 1;
    const int may = n->backs < BACKS && whole_version(n->from);
    int ok = may;
    if (ok) {
        say("back to %s", n->from);
        n->step = BACK;
        n->backs++;
        if (!(ok = note_write(n))) say("the note can't be written: nothing is changed");
    }
    if (ok) {
        step(10);
        ok = set_exe(at(from, L"ffd-%hs\\ffd.exe", n->from), at(keep, L"ffd-%hs\\ffd.exe", n->to));
    }
    if (!ok) {
        say("the old version can't be put back");
        if (!may || n->backs >= BACKS) { n->step = LIVES; note_write(n); }  /* what stands there now is all there is: it starts from now on, and this is said once */
        unlock();
        if (!getenv("FFD_NO_DIALOGS") && !hidewin_kept("a message box"))
            MessageBoxW(NULL, L"The update didn't work, and the old version couldn't be put back.\n\nPlease get the game again from its GitHub page:\ngithub.com/ogdanimal/FFDimensions-Recomp\n\nYour saves are not affected.", L"Final Fantasy Dimensions", MB_OK | MB_ICONWARNING);
        return 1;
    }
    step(11);
    unlock();  /* the old version clears up and says what happened */
    HANDLE h = start(g_exe, _wcsdup(GetCommandLineW()), cwd, NULL, out, &why);
    if (!h) { say("the old version doesn't start: error %lu", why); return 1; }
    WaitForSingleObject(h, INFINITE);
    GetExitCodeProcess(h, &code);
    CloseHandle(h);
    return ended(code);
}
static int guard(note_t *n, HANDLE out, const wchar_t *cwd) {  /* starts the new version and waits: until it lives, or is gone */
    SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
    HANDLE map = CreateFileMappingW(INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE, 0, sizeof(words_t), NULL);
    words_t *w = map ? MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(words_t)) : NULL;
    DWORD why = 0, code = 1;
    if (!w) return back(n, out, cwd);
    w->magic = MAGIC;
    HANDLE h = start(g_exe, _wcsdup(GetCommandLineW()), cwd, map, out, &why);
    if (!h) { say("%s can't be started: error %lu", n->to, why); return back(n, out, cwd); }
    step(9);
    SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
    while (WaitForSingleObject(h, 250) == WAIT_TIMEOUT) if (w->word == ALIVE) { unlock(); WaitForSingleObject(h, INFINITE); break; }
    GetExitCodeProcess(h, &code);
    CloseHandle(h);
    const LONG word = w->word;
    if (word == ALIVE || word == CLOSING) { unlock(); return ended(code); }
    say("%s ended without a sign of life, code 0x%lx%s", n->to, code, word == RUNS ? "" : " (it never got to run)");
    if (word == RUNS) for (int i = 0; i < 20; i++) {  /* Windows shutting down ends everything: that is nobody's fault, the next start counts it */
        if (GetSystemMetrics(SM_SHUTTINGDOWN)) return ended(code);
        Sleep(100);
    }
    if (!note_read(n) || n->step != SWAP) { unlock(); return ended(code); }  /* the player started it twice, and the other one lives */
    return back(n, out, cwd);
}
int update_sys_swap(void) {
    wchar_t a[P], b[P], cwd[1024];
    note_t n;
    void *std[2] = {NULL, NULL};
    if (!init()) return -1;
    if (!lock() || !still_ours()) { say("another game is open"); unlock(); return UPDATE_STAYS(UPDATE_SECOND_GAME); }
    if (!note_read(&n) || n.step != UNPACK || strcmp(n.from, update_ver_own())) { say("nothing to swap"); unlock(); return -1; }  /* (nothing touched yet: this version opens again) */
    GetCurrentDirectoryW(1024, cwd);
    winlog_end(std);
    g_err = std[1];
    datadir_unlock();  /* the new version takes the data folder's lock */
    n.step = SWAP; n.starts = 1;
    int ok = note_write(&n);
    step(4);
    if (ok) {
        clear_version(n.to);  /* a folder left from a broken-off try is never trusted and never filled up */
        aside(n.to);
        ok = move(at(a, L"update-new\\ffd-%hs", n.to), at(b, L"ffd-%hs", n.to), 0);
        step(5);
    }
    ok = ok && set_exe(at(a, L"update-new\\ffd.exe"), at(b, L"ffd-%hs\\ffd.exe", n.from));
    if (!ok) {  /* the player's program is the old one still: it goes on, clears up and says so */
        say("nothing has been changed");
        unlock();
        return UPDATE_STAYS(UPDATE_NOT_SWAPPED);  /* (the core opens it again) */
    }
    step(7);
    step(8);  /* (update-new still holds the three texts: they come in when the new version lives) */
    say("%s -> %s", n.from, n.to);
    return guard(&n, std[0], cwd);
}

/* ---- the new version's words ---- */
static void word(int k) {
    char t[40];
    const DWORD n = GetEnvironmentVariableA("FFD_UPDATE_WORDS", t, sizeof t);
    HANDLE map = n && n < sizeof t ? (HANDLE)(uintptr_t)strtoull(t, NULL, 16) : NULL;
    words_t *w = map ? MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof *w) : NULL;
    if (!w) return;
    if (w->magic == MAGIC && w->word != ALIVE) w->word = k;
    UnmapViewOfFile(w);
}
void update_sys_lives(void) {
    static int done;
    note_t n;
    if (done || !init()) return;
    const int wait = note_read(&n) && n.step == SWAP && !strcmp(n.to, update_ver_own());
    if (wait) n.step = LIVES;
    done = !wait || note_write(&n);  /* (not written: update_alive asks again a few times, then the next start) */
    word(ALIVE);
    if (!wait || !done) return;
    say("%s lives", n.to);
    step(14);
    const int in = texts(0);
    step(15);
    if (in) drop_new();  /* the old version's folder goes with the next start: its program is the guard and still runs */
}
void update_sys_closing(void) {
    note_t n;
    if (!init() || !GetEnvironmentVariableA("FFD_UPDATE_WORDS", NULL, 0)) return;  /* only the start that is watched was counted: a second one that finds the game open must not touch its count */
    if (note_read(&n) && n.step == SWAP && n.starts && !strcmp(n.to, update_ver_own())) { n.starts = 0; note_write(&n); }
    word(CLOSING);
}

/* ---- the very first thing in each start ---- */
int update_sys_start(int argc, char **argv) { (void)argc; (void)argv; return -1; }  /* the guard is the process that swapped, or update_sys_boot: no start of its own */
int update_sys_boot(char went_back[24]) {
    char t[40], id[60];
    wchar_t cwd[1024];
    note_t n;
    went_back[0] = 0;
    if (!init()) return -1;
    if (!g_env) {
        wchar_t *e = GetEnvironmentStringsW(), *p = e;
        while (p && *p) p += wcslen(p) + 1;
        if (e && (g_env = calloc((size_t)(p - e) + 2, sizeof *g_env))) memcpy(g_env, e, (size_t)(p - e) * sizeof *e);
        if (e) FreeEnvironmentStringsW(e);
    }
    SetEnvironmentVariableA("FFD_UPDATE_LOCK", NULL);  /* (another process's) */
    SetEnvironmentVariableA("FFD_UPDATE_EXE", exe_id(id) ? id : NULL);
    if (GetEnvironmentVariableA("FFD_UPDATE_WORDS", t, sizeof t)) {  /* somebody watches this start */
        SetHandleInformation((HANDLE)(uintptr_t)strtoull(t, NULL, 16), HANDLE_FLAG_INHERIT, 0);
        word(RUNS);
        return -1;
    }
    if (!note_read(&n) || !lock()) return -1;  /* nothing to do; or somebody is at it */
    const char *own = update_ver_own();
    const int is_new = !strcmp(own, n.to), is_old = !strcmp(own, n.from);
    if (!is_new && !is_old) {  /* the player put another version here by hand */
        if (drop_new() & clear_version(n.from) & clear_version(n.to)) note_away();
    } else if (is_old) {
        if (n.step == BACK) { snprintf(went_back, 24, "%s", n.to); n.step = UNDO; note_write(&n); }
        step(12);
        /* stopped before the one step, or gone back: the new one's things go */
        wchar_t p[P];
        const int a = drop_new(), b = n.step == UNPACK || clear_version(n.to), c = gone(at(p, L"ffd-%hs\\ffd.exe", n.from));
        if (a && b && c) note_away();
    } else if (n.step == LIVES || n.step == UNPACK) {
        if (n.step == LIVES) texts(1);
        const int a = drop_new(), b = clear_version(n.from);
        step(13);
        if (a && b) note_away();
    } else {  /* the new one, not proven */
        g_err = GetStdHandle(STD_ERROR_HANDLE);
        HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
        GetCurrentDirectoryW(1024, cwd);
        if (n.step != SWAP || n.starts >= 2) {
            if (n.backs < BACKS && whole_version(n.from)) return back(&n, out, cwd);
            if (n.backs < BACKS) {  /* no way back: this one is all there is. It is watched one last time: when it dies, the player is told */
                n.step = SWAP; n.backs = BACKS;
                if (note_write(&n)) return guard(&n, out, cwd);
            }
            n.step = LIVES;
            note_write(&n);
            unlock();
            return -1;
        }
        n.starts++;
        note_write(&n);
        return guard(&n, out, cwd);
    }
    unlock();
    return -1;
}
#endif
