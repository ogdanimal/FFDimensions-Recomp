/* Opt-in coverage dump (docs/COVERAGE.md). Only built into a -DFFD_COVERAGE=ON build, whose generated C (generator run
 * with FFD_COVERAGE=1, build/gen-cov) counts every function entry (g_cov_fn) and every branch-target label (g_cov_bb).
 * rt_cov_dump() writes a text file, FFD_COV_OUT (default ffd-cov.txt): lines "f <offset> <size> <count>" and
 * "b <offset> <count>" (every function and block, zero counts included). Called by the hosts at the end of a run and
 * from atexit (a guest exit() or a crash handler path). */
#include "ffd_rt.h"
#ifdef FFD_COVERAGE
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <unistd.h>
#if defined(__APPLE__) || defined(__GLIBC__)
#include <execinfo.h>
#define COV_BACKTRACE 1
#endif

extern uint64_t g_cov_fn[], g_cov_bb[];
extern const size_t g_cov_nfn, g_cov_nbb;
extern const uint32_t g_cov_fn_tab[][4];
extern const uint32_t g_cov_bb_tab[];

void rt_cov_dump(void) {
    const char *path = getenv("FFD_COV_OUT");
    FILE *f = fopen(path && *path ? path : "ffd-cov.txt", "w");
    if (!f) return;
    for (size_t i = 0; i < g_cov_nfn; i++)
        fprintf(f, "f %#x %u %llu\n", g_cov_fn_tab[i][0], g_cov_fn_tab[i][1], (unsigned long long)g_cov_fn[i]);
    for (size_t i = 0; i < g_cov_nbb; i++)
        fprintf(f, "b %#x %llu\n", g_cov_bb_tab[i], (unsigned long long)g_cov_bb[i]);
    fclose(f);
}

/* A host crash (a segfault in a recompiled function) still leaves the counts of everything that ran before it, plus a short host
 * backtrace on stderr (the generated C function names show where a test shortcut or a map went wrong). Coverage builds only. */
static void cov_crash(int sig, siginfo_t *si, void *uc) {
    (void)uc;
    char msg[96];
    int n = snprintf(msg, sizeof msg, "ffd-cov: signal %d at address %p, dumping counts\n", sig, si ? si->si_addr : NULL);
    if (n > 0) (void)!write(2, msg, (size_t)n);
#ifdef COV_BACKTRACE
    void *bt[24];
    backtrace_symbols_fd(bt, backtrace(bt, 24), 2);
#endif
    rt_cov_dump();
    signal(sig, SIG_DFL);
    raise(sig);
}

void rt_cov_init(void) {
    atexit(rt_cov_dump);
    static const int sigs[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT};
    for (size_t i = 0; i < sizeof sigs / sizeof sigs[0]; i++) {
        struct sigaction sa;
        sa.sa_sigaction = cov_crash;
        sigemptyset(&sa.sa_mask);
        sa.sa_flags = SA_SIGINFO;
        sigaction(sigs[i], &sa, NULL);
    }
}
#else
void rt_cov_dump(void) {}
void rt_cov_init(void) {}
#endif
