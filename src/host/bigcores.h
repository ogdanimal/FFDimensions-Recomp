/* Android: the game's main thread stays off the processor's small cores (0.9.2.2, both versions).
 * A phone's processor has small and big cores and the system moves a thread by its load. The game's main thread works a few milliseconds and then waits
 * for the screen, so it looks light enough for a small core, where the same frame takes two to six times as long. Retroid Pocket Nova, 12-26:
 * 1.2.0 was there nearly all the time (11 ms a frame instead of 5), 1.1.3 since its floats got faster (longest frame 19 ms instead of 3.6).
 * So the thread may only run on the cores whose highest clock is above the lowest one's. The system still picks among them, sets their clocks and
 * leaves out what the app may not use. In the background the rule is dropped; looked at once a second, since the system changes a thread's cores when an
 * app comes and goes. One kind of core, or no answer: nothing is done. bigcores_tick(): once a frame, on the main thread. TEST FFD_NO_BIGCORES=1: off. */
#pragma once
#ifdef __ANDROID__
#include <stdio.h>
#include <sys/syscall.h>
#include <unistd.h>
static long bigcores_max_khz(int cpu) {
    char p[96];
    long v = 0;
    snprintf(p, sizeof p, "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", cpu);
    FILE *f = fopen(p, "r");
    if (!f) return 0;
    if (fscanf(f, "%ld", &v) != 1) v = 0;
    fclose(f);
    return v;
}
/* the thread's cores as bits (the plain system calls: cpu_set_t wants _GNU_SOURCE before the first header) */
static unsigned long bigcores_get(void) { unsigned long m = 0; return syscall(__NR_sched_getaffinity, 0, sizeof m, &m) > 0 ? m : 0; }
static int bigcores_set(pid_t tid, unsigned long m) { return (int)syscall(__NR_sched_setaffinity, tid, sizeof m, &m); }
static unsigned long bigcores_all;   /* every core: the system still leaves out what the app may not use */
static pid_t bigcores_tid;
static SDL_AtomicInt bigcores_back;  /* 1 = the app is in the background */
static SDL_AtomicInt bigcores_now;   /* 1 = look at the next frame, not only after a second */
static bool SDLCALL bigcores_life(void *u, SDL_Event *e) {  /* an event watch: these come while the app still runs */
    (void)u;
    if (e->type == SDL_EVENT_WILL_ENTER_BACKGROUND) { SDL_SetAtomicInt(&bigcores_back, 1); bigcores_set(bigcores_tid, bigcores_all); }
    else if (e->type == SDL_EVENT_DID_ENTER_FOREGROUND) { SDL_SetAtomicInt(&bigcores_now, 1); SDL_SetAtomicInt(&bigcores_back, 0); }
    return true;
}
static void bigcores_tick(void) {
    static int state;  /* 0 not looked yet, 1 = there are big ones, -1 = leave it */
    static unsigned long big;
    static Uint64 at;
    const Uint64 now = SDL_GetTicks();
    if (state < 0 || SDL_GetAtomicInt(&bigcores_back) || (state && now - at < 1000 && !SDL_GetAtomicInt(&bigcores_now))) return;
    at = now;
    SDL_SetAtomicInt(&bigcores_now, 0);
    if (!state) {
        long khz[32], lo = 0, hi = 0;
        for (int i = 0; i < 32; i++) {
            khz[i] = bigcores_max_khz(i);
            if (khz[i]) bigcores_all |= 1ul << i;
            if (khz[i] && (!lo || khz[i] < lo)) lo = khz[i];
            if (khz[i] > hi) hi = khz[i];
        }
        for (int i = 0; i < 32; i++) if (khz[i] > lo) big |= 1ul << i;
        bigcores_tid = gettid();
        state = big && !test_getenv("FFD_NO_BIGCORES") ? 1 : -1;
        if (state > 0) SDL_AddEventWatch(bigcores_life, NULL);
        rt_log("cores: %s (big ones %#lx of %#lx, %ld to %ld MHz)\n", state > 0 ? "the main thread stays on the big ones" : "left to the system", big, bigcores_all, lo / 1000, hi / 1000);
        if (state < 0) return;
    }
    const unsigned long cur = bigcores_get(), want = cur & big ? cur & big : big;
    if (!cur || cur == want) return;  /* only big ones: as wanted */
    static int logged;
    if (bigcores_set(0, want) && !logged++) rt_log("cores: the system does not allow it\n");
}
#endif
