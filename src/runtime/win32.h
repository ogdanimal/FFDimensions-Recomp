/* Windows (x64, MSVC ABI) portability layer: the few POSIX pieces the runtime and hosts use, on Win32
 * (win32.c). Include it before runtime.h so the runtime's short argument macros (A, P, S, ...) are not
 * defined while system headers are parsed. Nothing here is visible to the generated C.
 *
 * Windows is LLP64: `long` is 32 bits. Guest values are always uint64_t/int64_t in the runtime; the only
 * host `long`s left are stdio offsets of files well under 2 GB (main.obb is 209 MB). */
#pragma once
#ifdef _WIN32

#include <direct.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>

/* ---- pthread subset over SRW locks and condition variables. Mutexes are always recursive (the guest's
 * pthread mutexes are created recursive here anyway); cond_wait releases every level and takes them back. */
typedef struct { void *srw; unsigned long owner; int count; } pthread_mutex_t;
#define PTHREAD_MUTEX_INITIALIZER {0, 0, 0}
typedef struct { int type; } pthread_mutexattr_t;
#define PTHREAD_MUTEX_RECURSIVE 1
typedef struct { void *cv; } pthread_cond_t;
#define PTHREAD_COND_INITIALIZER {0}  /* CONDITION_VARIABLE_INIT */
typedef struct { void *srw; unsigned long writer; } pthread_rwlock_t;
typedef unsigned long pthread_key_t;
typedef struct win_thread *pthread_t;

int pthread_mutexattr_init(pthread_mutexattr_t *a);
int pthread_mutexattr_settype(pthread_mutexattr_t *a, int type);
int pthread_mutex_init(pthread_mutex_t *m, const pthread_mutexattr_t *a);
int pthread_mutex_lock(pthread_mutex_t *m);
int pthread_mutex_unlock(pthread_mutex_t *m);
int pthread_cond_init(pthread_cond_t *cv, const void *attr);
int pthread_cond_wait(pthread_cond_t *cv, pthread_mutex_t *m);
int pthread_cond_broadcast(pthread_cond_t *cv);
int pthread_rwlock_init(pthread_rwlock_t *l, const void *attr);
int pthread_rwlock_rdlock(pthread_rwlock_t *l);
int pthread_rwlock_wrlock(pthread_rwlock_t *l);
int pthread_rwlock_unlock(pthread_rwlock_t *l);
int pthread_key_create(pthread_key_t *k, void (*destructor)(void *));
int pthread_key_delete(pthread_key_t k);
void *pthread_getspecific(pthread_key_t k);
int pthread_setspecific(pthread_key_t k, const void *v);
int pthread_create(pthread_t *t, const void *attr, void *(*fn)(void *), void *arg);  /* 16 MB stack */
int pthread_join(pthread_t t, void **ret);
int pthread_detach(pthread_t t);

/* ---- clocks: Linux clock ids (the guest's), QueryPerformanceCounter for the monotonic ones */
typedef int clockid_t;
#define CLOCK_REALTIME 0
#define CLOCK_MONOTONIC 1
int clock_gettime(clockid_t id, struct timespec *ts);

/* ---- misc */
typedef unsigned int useconds_t;
int usleep(useconds_t us);  /* high-resolution waitable timer: Sleep() would round 16.7 ms up to ~31 ms */
#define mkdir(path, mode) _mkdir(path)
/* POSIX setenv/unsetenv (win32.c): this module's CRT copy (_putenv_s; getenv sees it) AND the process environment
 * (SetEnvironmentVariableA). ffd113.dll has its own static CRT, which copies the process environment when it loads: launcher.c sets
 * everything the engine reads before LoadLibrary (docs/LAUNCHER.md section 6, "CRT boundary"). overwrite 0 keeps a set value. */
int setenv(const char *name, const char *value, int overwrite);
int unsetenv(const char *name);
#ifndef S_ISREG
#define S_ISREG(m) (((m) & _S_IFMT) == _S_IFREG)
#define S_ISDIR(m) (((m) & _S_IFMT) == _S_IFDIR)
#endif
#define fseeko _fseeki64
#define ftello _ftelli64
#define realpath(path, resolved) _fullpath((resolved), (path), 0)  /* NULL resolved: malloc'd, as POSIX */
int win32_exe_path(char *out, size_t n);  /* this executable's full path, '/' separators */
int win32_parts_path(char *out, size_t n);  /* the same of a file in this version's folder (the SDL3.dll we run with); without SDL: the executable's */
void *win32_reserve(size_t n, int writable);  /* VirtualAlloc; NULL on failure */
/* rename(from, to) that replaces an existing `to` in one step (MoveFileExA REPLACE_EXISTING | WRITE_THROUGH): Windows' rename()
 * refuses an existing target. Narrow (ANSI) paths, the same as the fopen() that wrote `from`. 0 or -1. */
int win32_replace(const char *from, const char *to);
/* Delete the folder `dir` and everything under it. Links and junctions inside are removed as links (their targets are never
 * entered, as nftw FTW_PHYS); read-only files are deleted too. 0, or -1 if anything is left. */
int win32_rmtree(const char *dir);
/* ---- <dirent.h> subset over FindFirstFileA / FindNextFileA: names only (no d_type; stat() the path). "." and ".." are listed, as POSIX. */
struct dirent { char d_name[260]; };
typedef struct win_dir DIR;
DIR *opendir(const char *path);
struct dirent *readdir(DIR *d);
int closedir(DIR *d);

/* the log file (src/host/winlog.c): wait until everything printed is in logs\last-run.txt; call before abort() / _exit() (Fable A4) */
void win32_log_drain(int ms);
#endif
