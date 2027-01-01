/* Large pictures of our pages drawn by several threads at once: the rows (or pieces) 0 .. n - 1 are shared out in runs of `run`, fn is called for each run from .. to - 1.
 * It comes back when all are done, so for the caller it is an ordinary loop. fn may only write what belongs to its own rows and read what nobody changes meanwhile.
 * Main thread only. The threads are
 * started once and sleep in between. FFD_THREADS=N: so many at once, the caller counted; 1 = all in the caller, as on a machine with one core (to compare) */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
void par_rows(int n, int run, void (*fn)(void *user, int from, int to), void *user);
#ifdef __cplusplus
}
#endif
