/* A helper thread may run on every core again: a thread starts with the cores of the one that made it, and Android's main thread keeps off the
 * small ones (bigcores.h). anycore(): the thread's first line. Elsewhere nothing. */
#pragma once
#ifdef __ANDROID__
#include <sys/syscall.h>
#include <unistd.h>
static inline void anycore(void) { unsigned long all = ~0ul; syscall(__NR_sched_setaffinity, 0, sizeof all, &all); }  /* (the system leaves out what the app may not use) */
#else
static inline void anycore(void) {}
#endif
