/* the download with this system's real network part against dl-server.py: dl-real SHA256 SIZE URL [cancel after ms]. Prints the result's number,
 * the seconds and the bytes. Needs a build with test hooks (127.0.0.1); net_fetch.c and the system's part (net_curl.c ..) go with it */
#include "../../src/host/packdl.h"
#include "../../src/runtime/win32.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#include <process.h>
static double now(void) { return (double)GetTickCount64() / 1000; }
static void nap(int ms) { Sleep((DWORD)ms); }
#else
#include <pthread.h>
#include <time.h>
#include <unistd.h>
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static void nap(int ms) { usleep((useconds_t)ms * 1000); }
#endif
void rt_log(const char *f, ...) { va_list a; va_start(a, f); vfprintf(stderr, f, a); va_end(a); }
static volatile int g_stop;
static int g_ms;
#ifdef _WIN32
static unsigned __stdcall canceller(void *u) { (void)u; nap(g_ms); g_stop = 1; net_cancel(); return 0; }
#else
static void *canceller(void *u) { (void)u; nap(g_ms); g_stop = 1; net_cancel(); return NULL; }
#endif
int main(int c, char **v) {
    if (c < 4) return 2;
    pack_source_t s = {.drive = v[3], .page = "", .sha256 = v[1], .size = atoll(v[2])};
    volatile int64_t got = 0; uint8_t *out = NULL;
    if (c > 4) {
        g_ms = atoi(v[4]);
#ifdef _WIN32
        _beginthreadex(NULL, 0, canceller, NULL, 0, NULL);
#else
        pthread_t t; pthread_create(&t, NULL, canceller, NULL);
#endif
    }
    double t0 = now();
    int r = dl_get(&s, net_fetch, &g_stop, &got, &out);
    printf("%d %.1f s %lld bytes%s\n", r, now() - t0, (long long)got, out ? " whole" : "");
    free(out);
    return 0;
}
