/* See par.h. */
#include "par.h"
#include <SDL3/SDL.h>
#include <stdlib.h>

enum { MOST = 4 };  /* helpers, besides the caller */
static struct {
    int n, run, helpers;  /* helpers: -1 = none can be had */
    void (*fn)(void *, int, int);
    void *user;
    SDL_AtomicInt next;
    SDL_Semaphore *go, *done;
} P;

static void work(void) {
    for (int at; (at = SDL_AddAtomicInt(&P.next, P.run)) < P.n;) P.fn(P.user, at, at + P.run < P.n ? at + P.run : P.n);
}
static int SDLCALL helper(void *u) {
    (void)u;
    for (;;) {
        SDL_WaitSemaphore(P.go);
        work();
        SDL_SignalSemaphore(P.done);
    }
    return 0;
}
static void begin(void) {
    const char *e = getenv("FFD_THREADS");
    int want = SDL_GetNumLogicalCPUCores() - 1, set = e ? atoi(e) - 1 : MOST;
    want = want > set ? set : want;
    want = want > MOST ? MOST : want;
    P.helpers = -1;
    if (want < 1 || !(P.go = SDL_CreateSemaphore(0)) || !(P.done = SDL_CreateSemaphore(0))) return;
    int n = 0;
    for (; n < want; n++) {
        SDL_Thread *t = SDL_CreateThread(helper, "ffd-rows", NULL);
        if (!t) break;
        SDL_DetachThread(t);  /* (they sleep until the program ends) */
    }
    if (n) P.helpers = n;
}
void par_rows(int n, int run, void (*fn)(void *, int, int), void *user) {
    if (n < 1) return;
    if (run < 1) run = 1;
    if (!P.helpers) begin();
    int more = (n + run - 1) / run - 1;  /* no more helpers than runs besides the caller's own */
    if (more > P.helpers) more = P.helpers;
    if (more < 1) { fn(user, 0, n); return; }
    P.n = n; P.run = run; P.fn = fn; P.user = user;
    SDL_SetAtomicInt(&P.next, 0);
    for (int i = 0; i < more; i++) SDL_SignalSemaphore(P.go);
    work();
    for (int i = 0; i < more; i++) SDL_WaitSemaphore(P.done);
}
