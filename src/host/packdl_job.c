/* the download on its own thread (packdl.h). A cancel never waits: the thread lets go of its result by itself */
#include "packdl.h"
#include "datadir.h"
#include "../runtime/runtime.h"
#include <SDL3/SDL.h>
#include <stdlib.h>
#include <string.h>

#if FFD_NET
typedef struct { volatile int stop; volatile int64_t got; uint8_t *zip; SDL_AtomicInt state, left; } job_t;  /* left: whoever comes second frees it */
static job_t *g_j;
static int g_last = DL_NONE;
static SDL_AtomicInt g_busy;  /* one request at a time: a cancelled download may still be ending (net_win.c and net_android.c keep "the request" in one place) */
static int g_scripted;
static void drop(job_t *j) { if (SDL_AddAtomicInt(&j->left, 1) == 1) { free(j->zip); free(j); } }
int dl_line_take(const volatile int *stop) { while (!SDL_CompareAndSwapAtomicInt(&g_busy, 0, 1)) { if (*stop) return 0; SDL_Delay(20); } return 1; }
void dl_line_free(void) { SDL_SetAtomicInt(&g_busy, 0); }
static int SDLCALL dl_main(void *u) {
    job_t *j = u;
    int st = DL_STOPPED;
    if (!dl_line_take(&j->stop)) goto end;
    st = dl_get(pack_source(), net_fetch, &j->stop, &j->got, &j->zip);
    dl_line_free();
end:
    rt_log("download: %s\n", st == DL_OK ? "whole and right" : st == DL_STOPPED ? "cancelled" : dl_text(st));
    SDL_SetAtomicInt(&j->state, st);
    drop(j);
    return 0;
}
void dl_args(int n, char **a) {
    static const char *const k[] = {"--key", "--tap", "--tapevery", "--hold", "--drag", "--autotap", "--swipe"};
    for (int i = 1; i < n; i++) for (unsigned q = 0; q < sizeof k / sizeof *k; q++) if (a[i] && !strcmp(a[i], k[q])) g_scripted = 1;
}
int dl_scripted(void) { return g_scripted || getenv("FFD_FR_SCRIPT") != NULL; }
int dl_start(void) {
    dl_cancel();
    g_last = DL_NONE;
    if (!pack_source()) return -1;
#if !FFD_TEST_HOOKS  /* a scripted run (firstrun.c, --key ...: they work in releases for their checks) never goes online: only a player's press does */
    if (dl_scripted()) { rt_log("download: not in a scripted run\n"); return -1; }
#endif
    if (datadir_free_bytes(datadir_root()) < 300ll << 20 && datadir_free_bytes(datadir_root()) >= 0) { g_last = DL_SPACE; return -1; }
    if (!(g_j = calloc(1, sizeof *g_j))) return -1;
    SDL_Thread *t = SDL_CreateThread(dl_main, "download", g_j);
    if (!t) { free(g_j); g_j = NULL; return -1; }
    SDL_DetachThread(t);
    return 0;
}
int dl_poll(int64_t *got) {
    if (!g_j) return g_last;
    *got = g_j->got;
    return SDL_GetAtomicInt(&g_j->state);
}
uint8_t *dl_take(size_t *len) {
    if (!g_j || SDL_GetAtomicInt(&g_j->state) != DL_OK) return NULL;
    uint8_t *z = g_j->zip;
    g_j->zip = NULL;
    *len = (size_t)pack_source()->size;
    dl_cancel();
    return z;
}
void dl_cancel(void) {
    job_t *j = g_j;
    g_j = NULL;
    if (!j) return;
    if (SDL_GetAtomicInt(&j->state) == DL_RUN) { j->stop = 1; net_cancel(); }
    drop(j);
}
#else
int dl_line_take(const volatile int *stop) { (void)stop; return 0; }
void dl_line_free(void) {}
void dl_args(int n, char **a) { (void)n; (void)a; }
int dl_scripted(void) { return 0; }
int dl_start(void) { return -1; }
int dl_poll(int64_t *got) { *got = 0; return DL_NONE; }
uint8_t *dl_take(size_t *len) { *len = 0; return NULL; }
void dl_cancel(void) {}
#endif
