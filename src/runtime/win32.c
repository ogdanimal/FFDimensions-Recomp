/* Windows portability layer (see win32.h). Compiles to nothing on other hosts. */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <process.h>

#include "win32.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ mutexes, condition variables, rwlocks */

int pthread_mutexattr_init(pthread_mutexattr_t *a) { a->type = 0; return 0; }
int pthread_mutexattr_settype(pthread_mutexattr_t *a, int type) { a->type = type; return 0; }
int pthread_mutex_init(pthread_mutex_t *m, const pthread_mutexattr_t *a) {
    (void)a;
    m->srw = NULL;  /* SRWLOCK_INIT */
    m->owner = 0;
    m->count = 0;
    return 0;
}
int pthread_mutex_lock(pthread_mutex_t *m) {
    DWORD me = GetCurrentThreadId();
    if (*(volatile unsigned long *)&m->owner == me) { m->count++; return 0; }  /* only this thread can store `me` */
    AcquireSRWLockExclusive((PSRWLOCK)&m->srw);
    m->owner = me;
    m->count = 1;
    return 0;
}
int pthread_mutex_unlock(pthread_mutex_t *m) {
    if (m->owner != GetCurrentThreadId()) return EPERM;
    if (--m->count == 0) {
        m->owner = 0;
        ReleaseSRWLockExclusive((PSRWLOCK)&m->srw);
    }
    return 0;
}
int pthread_cond_init(pthread_cond_t *cv, const void *attr) { (void)attr; cv->cv = NULL; return 0; }
int pthread_cond_wait(pthread_cond_t *cv, pthread_mutex_t *m) {
    DWORD me = GetCurrentThreadId();
    if (m->owner != me) return EPERM;
    int levels = m->count;  /* a recursive mutex is released completely while waiting */
    m->owner = 0;
    m->count = 0;
    BOOL ok = SleepConditionVariableSRW((PCONDITION_VARIABLE)&cv->cv, (PSRWLOCK)&m->srw, INFINITE, 0);
    m->owner = me;
    m->count = levels;
    return ok ? 0 : EINVAL;
}
int pthread_cond_broadcast(pthread_cond_t *cv) { WakeAllConditionVariable((PCONDITION_VARIABLE)&cv->cv); return 0; }

int pthread_rwlock_init(pthread_rwlock_t *l, const void *attr) { (void)attr; l->srw = NULL; l->writer = 0; return 0; }
int pthread_rwlock_rdlock(pthread_rwlock_t *l) { AcquireSRWLockShared((PSRWLOCK)&l->srw); return 0; }
int pthread_rwlock_wrlock(pthread_rwlock_t *l) {
    AcquireSRWLockExclusive((PSRWLOCK)&l->srw);
    l->writer = GetCurrentThreadId();
    return 0;
}
int pthread_rwlock_unlock(pthread_rwlock_t *l) {  /* SRW locks need to know which kind is released */
    if (l->writer == GetCurrentThreadId()) {
        l->writer = 0;
        ReleaseSRWLockExclusive((PSRWLOCK)&l->srw);
    } else ReleaseSRWLockShared((PSRWLOCK)&l->srw);
    return 0;
}

/* ------------------------------------------------------------------ thread-specific data, threads */

int pthread_key_create(pthread_key_t *k, void (*destructor)(void *)) {
    (void)destructor;  /* the runtime never passes one (guest destructors are not run on any host) */
    DWORD i = TlsAlloc();
    if (i == TLS_OUT_OF_INDEXES) return EAGAIN;
    *k = i;
    return 0;
}
int pthread_key_delete(pthread_key_t k) { return TlsFree(k) ? 0 : EINVAL; }
void *pthread_getspecific(pthread_key_t k) { return TlsGetValue(k); }
int pthread_setspecific(pthread_key_t k, const void *v) { return TlsSetValue(k, (void *)v) ? 0 : EINVAL; }

struct win_thread { HANDLE h; void *(*fn)(void *); void *arg; void *ret; volatile LONG users; };  /* users: the thread itself and whoever started it; the last one frees this */

static unsigned __stdcall thread_tramp(void *p) {
    struct win_thread *t = p;
    t->ret = t->fn(t->arg);
    if (!InterlockedDecrement(&t->users)) free(t);
    return 0;
}
/* Generated code nests a host C call per guest call, so threads get the same 16 MB stack as the main thread
 * (linker /STACK) instead of Windows' 1 MB default. */
int pthread_create(pthread_t *out, const void *attr, void *(*fn)(void *), void *arg) {
    (void)attr;
    struct win_thread *t = calloc(1, sizeof *t);
    if (!t) return EAGAIN;
    t->fn = fn;
    t->arg = arg;
    t->users = 2;
    t->h = (HANDLE)_beginthreadex(NULL, 16u << 20, thread_tramp, t, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (!t->h) { free(t); return EAGAIN; }
    *out = t;
    return 0;
}
int pthread_join(pthread_t t, void **ret) {
    if (!t) return EINVAL;
    WaitForSingleObject(t->h, INFINITE);
    CloseHandle(t->h);
    if (ret) *ret = t->ret;
    free(t);
    return 0;
}

int pthread_detach(pthread_t t) {
    if (!t) return EINVAL;
    CloseHandle(t->h);
    if (!InterlockedDecrement(&t->users)) free(t);
    return 0;
}

/* ------------------------------------------------------------------ clocks and sleeping */

int clock_gettime(clockid_t id, struct timespec *ts) {
    if (id == 0 || id == 5) {  /* REALTIME, REALTIME_COARSE: 100 ns ticks since 1601 -> Unix epoch */
        FILETIME ft;
        GetSystemTimePreciseAsFileTime(&ft);
        uint64_t t = ((uint64_t)ft.dwHighDateTime << 32 | ft.dwLowDateTime) - 116444736000000000ull;
        ts->tv_sec = (time_t)(t / 10000000ull);
        ts->tv_nsec = (long)(t % 10000000ull * 100);
        return 0;
    }
    static LARGE_INTEGER freq;  /* MONOTONIC, BOOTTIME, CPU-time ids: the performance counter */
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    uint64_t f = (uint64_t)freq.QuadPart, n = (uint64_t)c.QuadPart;
    ts->tv_sec = (time_t)(n / f);
    ts->tv_nsec = (long)((n % f) * 1000000000ull / f);
    return 0;
}

int usleep(useconds_t us) {
    static __declspec(thread) HANDLE timer;
    if (!timer) {
        timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        if (!timer) timer = CreateWaitableTimerExW(NULL, NULL, 0, TIMER_ALL_ACCESS);  /* before Windows 10 1803 */
    }
    LARGE_INTEGER due;
    due.QuadPart = -(LONGLONG)us * 10;  /* relative, 100 ns units */
    if (!timer || !SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE)) { Sleep(us / 1000); return 0; }
    WaitForSingleObject(timer, INFINITE);
    return 0;
}

/* ------------------------------------------------------------------ files and memory */

static int module_path(HMODULE m, char *out, size_t n) {
    DWORD len = GetModuleFileNameA(m, out, (DWORD)n);
    if (len == 0 || len >= n) { if (n) out[0] = 0; return -1; }
    for (char *p = out; *p; p++) if (*p == '\\') *p = '/';
    return 0;
}
int win32_exe_path(char *out, size_t n) { return module_path(NULL, out, n); }
int win32_parts_path(char *out, size_t n) { return module_path(GetModuleHandleA("SDL3.dll"), out, n); }

void *win32_reserve(size_t n, int writable) {
    return VirtualAlloc(NULL, n, writable ? MEM_RESERVE | MEM_COMMIT : MEM_RESERVE, writable ? PAGE_READWRITE : PAGE_NOACCESS);
}


int win32_replace(const char *from, const char *to) {
    return MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) ? 0 : -1;
}

/* recursive delete, long-path safe (Fable review 1.8): wide APIs on a "\\?\" path (no MAX_PATH limit, whatever the system's
 * LongPathsEnabled says), heap buffers. A junction / directory symlink or a file symlink is removed as a link, never what it points at;
 * read-only files are made writable first. UTF-8 in (ffd.exe runs with the UTF-8 code page; SDL paths are UTF-8). -1 if anything stays. */
static int rmtree_w(const wchar_t *dir) {
    size_t n = wcslen(dir);
    wchar_t *pat = malloc((n + 3) * sizeof *pat);
    if (!pat) return -1;
    memcpy(pat, dir, n * sizeof *pat);
    pat[n] = L'\\'; pat[n + 1] = L'*'; pat[n + 2] = 0;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileExW(pat, FindExInfoBasic, &fd, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
    free(pat);
    int bad = 0;
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            size_t m = wcslen(fd.cFileName);
            wchar_t *p = malloc((n + m + 2) * sizeof *p);
            if (!p) { bad = 1; continue; }
            memcpy(p, dir, n * sizeof *p);
            p[n] = L'\\';
            memcpy(p + n + 1, fd.cFileName, (m + 1) * sizeof *p);
            DWORD a = fd.dwFileAttributes;
            if (a & FILE_ATTRIBUTE_READONLY) SetFileAttributesW(p, a & ~FILE_ATTRIBUTE_READONLY);
            if (a & FILE_ATTRIBUTE_DIRECTORY) {
                if (a & FILE_ATTRIBUTE_REPARSE_POINT) { if (!RemoveDirectoryW(p)) bad = 1; }  /* the link itself */
                else if (rmtree_w(p) != 0) bad = 1;
            } else if (!DeleteFileW(p)) bad = 1;
            free(p);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    } else if (GetLastError() != ERROR_FILE_NOT_FOUND) return -1;
    if (!RemoveDirectoryW(dir)) bad = 1;
    return bad ? -1 : 0;
}
int win32_rmtree(const char *dir) {
    int wn = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, dir, -1, NULL, 0);
    if (wn <= 0) return -1;
    wchar_t *w = malloc((size_t)wn * sizeof *w);
    if (!w) return -1;
    MultiByteToWideChar(CP_UTF8, 0, dir, -1, w, wn);
    DWORD fn = GetFullPathNameW(w, 0, NULL, NULL);  /* absolute, backslashes, no "." / ".." (needed under \\?\) */
    wchar_t *full = fn ? malloc(((size_t)fn + 8) * sizeof *full) : NULL;
    int r = -1;
    if (full) {
        const wchar_t *pre = L"\\\\?\\";
        wchar_t *at = full + 4;
        DWORD got = GetFullPathNameW(w, fn, at, NULL);
        if (got && got < fn) {
            if (at[0] == L'\\' && at[1] == L'\\' && at[2] != L'?' && at[2] != L'.') {  /* \\server\share\x -> \\?\UNC\server\share\x */
                memmove(full + 8, at + 2, ((size_t)got - 1) * sizeof *full);
                memcpy(full, L"\\\\?\\UNC\\", 8 * sizeof *full);
            } else if (at[0] == L'\\' && at[1] == L'\\') memmove(full, at, ((size_t)got + 1) * sizeof *full);  /* already \\?\ or \\.\ */
            else memcpy(full, pre, 4 * sizeof *full);
            size_t L = wcslen(full);
            while (L > 7 && full[L - 1] == L'\\') full[--L] = 0;
            r = rmtree_w(full);
        }
        free(full);
    }
    free(w);
    return r;
}

int setenv(const char *name, const char *value, int overwrite) {
    if (!overwrite && getenv(name)) return 0;
    if (_putenv_s(name, value) != 0) return -1;
    return SetEnvironmentVariableA(name, value) ? 0 : -1;
}
int unsetenv(const char *name) {
    if (_putenv_s(name, "") != 0) return -1;  /* "" removes it from the CRT copy */
    SetEnvironmentVariableA(name, NULL);
    return 0;
}

struct win_dir { HANDLE h; WIN32_FIND_DATAA fd; int first; struct dirent e; };
DIR *opendir(const char *path) {
    char pat[MAX_PATH + 8];
    if (snprintf(pat, sizeof pat, "%s/*", path) >= (int)sizeof pat) { errno = ENAMETOOLONG; return NULL; }
    DIR *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    d->h = FindFirstFileA(pat, &d->fd);
    if (d->h == INVALID_HANDLE_VALUE) { free(d); errno = ENOENT; return NULL; }
    d->first = 1;
    return d;
}
struct dirent *readdir(DIR *d) {
    if (!d->first && !FindNextFileA(d->h, &d->fd)) return NULL;
    d->first = 0;
    snprintf(d->e.d_name, sizeof d->e.d_name, "%s", d->fd.cFileName);
    return &d->e;
}
int closedir(DIR *d) {
    FindClose(d->h);
    free(d);
    return 0;
}

/* ---- FFD_WIN_CRASHLOG=1: an unhandled-exception filter that logs a fatal exception (code, address as module+offset, the
 * unwound frames) to stderr, then lets the process die as before. A filter, not a vectored handler: it runs only when no
 * handler took the exception, so faults that are handled on purpose (dynarmic's fastmem on Windows catches access
 * violations in JIT code through the SEH tables of its code region) never reach it. FFD_WIN_CRASHLOG=selftest writes to
 * address 8 right after installing it (checks the log path). Offsets symbolize with
 * llvm-symbolizer --obj=<exe> against a build with debug info (tools/win/build.bat FFD_DEBUGINFO=1). Debug only. */
static void crash_where(const char *tag, DWORD64 pc) {
    HMODULE mod = NULL;
    char name[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)pc, &mod))
        GetModuleFileNameA(mod, name, sizeof name);
    const char *base = strrchr(name, '\\') ? strrchr(name, '\\') + 1 : name;
    fprintf(stderr, "[crash] %s %s+0x%llx (pc 0x%llx)\n", tag, base, (unsigned long long)(pc - (DWORD64)mod), (unsigned long long)pc);
}
static LONG WINAPI crash_handler(PEXCEPTION_POINTERS ep) {
    DWORD code = ep->ExceptionRecord->ExceptionCode;
    {   /* with the log file every unhandled exception is reported (Fable A7: C++ exceptions from Dawn / dynarmic, heap corruption, ...);
         * without it the seven crash codes as before (FFD_WIN_CRASHLOG) */
        char on[4] = "";
        int logf = GetEnvironmentVariableA("FFD_LOG_ACTIVE", on, sizeof on) && on[0] == '1';
        if (!logf && code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_ILLEGAL_INSTRUCTION && code != EXCEPTION_STACK_OVERFLOW &&
            code != EXCEPTION_INT_DIVIDE_BY_ZERO && code != EXCEPTION_PRIV_INSTRUCTION && code != EXCEPTION_DATATYPE_MISALIGNMENT &&
            code != 0xC0000409 /* STATUS_STACK_BUFFER_OVERRUN (fail-fast) */)
            return EXCEPTION_CONTINUE_SEARCH;
    }
    static volatile LONG once;
    if (InterlockedExchange(&once, 1)) return EXCEPTION_CONTINUE_SEARCH;
    {   /* owner 12-21 (#21): which build and which game crashed, at the top of the report (winlog.c / launcher.c set them) */
        char b[160] = "", g[32] = "";
        GetEnvironmentVariableA("FFD_LOG_BUILD", b, sizeof b);
        GetEnvironmentVariableA("FFD_LOG_GAME", g, sizeof g);
        fprintf(stderr, "[crash] FFDimensions %s, game %s\n", b[0] ? b : "?", g[0] ? g : "1.2.0");
    }
    fprintf(stderr, "[crash] exception 0x%08lx thread %lu", (unsigned long)code, (unsigned long)GetCurrentThreadId());
    if (code == EXCEPTION_ACCESS_VIOLATION && ep->ExceptionRecord->NumberParameters >= 2)
        fprintf(stderr, " %s 0x%llx", ep->ExceptionRecord->ExceptionInformation[0] == 8 ? "exec" : ep->ExceptionRecord->ExceptionInformation[0] ? "write" : "read",
                (unsigned long long)ep->ExceptionRecord->ExceptionInformation[1]);
    fprintf(stderr, "\n");
    static CONTEXT c;  /* (static: a stack overflow leaves little room) */
    c = *ep->ContextRecord;
    crash_where("at", c.Rip);
    __try {  /* a broken stack must not end the report before it is in the file (Fable A7) */
    for (int i = 0; i < 24; i++) {
        DWORD64 img = 0;
        PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(c.Rip, &img, NULL);
        if (!f) {  /* leaf: return address on top of the stack */
            c.Rip = *(DWORD64 *)c.Rsp;
            c.Rsp += 8;
        } else {
            void *hd = NULL;
            DWORD64 est = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, img, c.Rip, f, &c, &hd, &est, NULL);
        }
        if (!c.Rip) break;
        crash_where("  from", c.Rip);
    }
    } __except (EXCEPTION_EXECUTE_HANDLER) { fprintf(stderr, "[crash]   (the stack cannot be read further)\n"); }
    fflush(stderr);
    win32_log_drain(2000);  /* the log file (winlog.c): the report is in the file before the process ends */
    return EXCEPTION_CONTINUE_SEARCH;
}
/* the log file's drain (winlog.c winlog_drain in ffd.exe, its address in FFD_LOG_DRAIN): from either module, before a fatal exit */
void win32_log_drain(int ms) {
    char a[40] = "";
    if (!GetEnvironmentVariableA("FFD_LOG_DRAIN", a, sizeof a) || !a[0]) return;
    int (*drain)(int) = (int (*)(int))(uintptr_t)strtoull(a, NULL, 16);
    if (drain) drain(ms);
}
void win32_crash_install(void) {
    ULONG room = 64 << 10;  /* kept free for the handler after a stack overflow (this thread: the game's) */
    SetThreadStackGuarantee(&room);
    SetUnhandledExceptionFilter(crash_handler);
}  /* winlog.c: always with the log file */
__attribute__((constructor)) static void crash_install(void) {
    char on[4] = "";
    if (GetEnvironmentVariableA("FFD_LOG_ACTIVE", on, sizeof on) && on[0] == '1') { SetUnhandledExceptionFilter(crash_handler); return; }  /* ffd113.dll, loaded after winlog_start */
    const char *e = getenv("FFD_WIN_CRASHLOG");
    if (!e || !*e || *e == '0') return;
    SetUnhandledExceptionFilter(crash_handler);
    if (!strcmp(e, "selftest")) *(volatile int *)(uintptr_t)8 = 1;
}
#endif
