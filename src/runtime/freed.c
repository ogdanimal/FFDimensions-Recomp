/* The guest freed a block: every host table that keeps a guest address as a key drops what is inside it (Fable E4 / E3; issue #21 was the
 * first of these). The heap hands the same address out again: a kept entry would apply the old object's state to a new one, or a late write
 * would land in memory that is somebody else's (1.2.0: the host's own heap).
 * p = the pointer the guest frees, n = the block's usable size: a widget, a row or an effect can be a member of a larger object, and with the
 * game's memory control on the pointer is 0x28 before the object, so the tables compare by range. A realloc that moves is a free too.
 * Not seen here: pools the game reuses without a free (battle effects, particles; B153). */
#include "win32.h"  /* Windows: the pthread subset */
#include "runtime.h"
#include "interp_core.h"
#include "testhooks.h"
#ifndef _WIN32
#include <pthread.h>
#endif
#include <stdatomic.h>
#include <stdlib.h>


/* Which thread frees (measured 12-22): the game thread nearly always, the sound thread a little (1.1.3: ~1,300 blocks at the start). The
 * tables belong to the game thread, so another thread's block waits in a ring: no table changes under a loop. The game thread empties the
 * ring at each frame AND in its own next allocation, before the guest sees the new address (rt_freed_alloc): a block is queued before it is
 * freed, so a new object at the same address never has an entry the late drop could take. (An object the game thread still draws while
 * another thread frees it would be the game's own race; a 1.2.0 realloc that moves on another thread is queued just after the move.) */
#define RING 4096
static struct { uint64_t p; size_t n; const void *host; } g_ring[RING];
static unsigned g_ring_n;       /* waiting; more than RING: the oldest are overwritten */
static atomic_int g_ring_any;   /* (checked without the lock once a frame) */
static pthread_mutex_t g_ring_lock = PTHREAD_MUTEX_INITIALIZER;
static __thread int g_game_thread;

static void drop(uint64_t p, size_t n, const void *host) {
    static int lg = -1, off = -1;
    if (off < 0) off = test_getenv("FFD_TEST_NO_FREED") != NULL;  /* tests: 0.7.6's state, only the anchored items and the tick's widgets */
    int k = padui_freed(p, n) + rt_enhance_freed(p, n);
    if (off) return;
    k += ctrlui_freed(p, n) + cmdlay_freed(p, n) + interp_core_freed(p, host, n);
    if (lg < 0) lg = getenv("FFD_FREED_LOG") != NULL;
    if (lg && k) rt_log("freed: %#llx + %zu: %d kept entries dropped, frame %d\n", (unsigned long long)p, n, k, g_hook_frame);
}
void rt_guest_freed(uint64_t p, size_t n, const void *host) {
    if (!p) return;
    if (!n) n = 1;
    if (g_game_thread) { drop(p, n, host); return; }
    pthread_mutex_lock(&g_ring_lock);
    unsigned i = g_ring_n++ % RING;
    g_ring[i].p = p; g_ring[i].n = n; g_ring[i].host = host;
    atomic_store(&g_ring_any, 1);
    pthread_mutex_unlock(&g_ring_lock);
}
static void drain(void) {
    pthread_mutex_lock(&g_ring_lock);
    unsigned n = g_ring_n < RING ? g_ring_n : RING;
    for (unsigned i = 0; i < n; i++) drop(g_ring[i].p, g_ring[i].n, g_ring[i].host);
    g_ring_n = 0;
    atomic_store(&g_ring_any, 0);
    pthread_mutex_unlock(&g_ring_lock);
}
void rt_freed_alloc(void) { if (g_game_thread && atomic_load_explicit(&g_ring_any, memory_order_acquire)) drain(); }
void rt_freed_frame(void) {  /* padui_frame: on the game thread, before each render() */
    g_game_thread = 1;
    rt_freed_alloc();
}
