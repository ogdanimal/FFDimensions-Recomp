/* Guard malloc for Linux (docs/MEMORY-CHECKS.md, mode "guard"): LD_PRELOAD for a plain (not ASan) build. ASan sees only code compiled with it,
 * so a use-after-free inside the prebuilt Dawn or SDL (an object of ours freed while they still hold it) passes unnoticed. Here every
 * allocation has its own pages and ends right before an inaccessible guard page (an overrun faults at once); a freed block becomes
 * PROT_NONE and its addresses are never used again (any access, from any library, faults). Like macOS's Guard Malloc. A fault prints the
 * stack (addresses relative to the module: addr2line -e ffd -f -C) and exits with 139.
 * The guest's own blocks (imports_libc.c) use gm_real_malloc & co.: the C library's, not guarded, so the game's own over-reads do not
 * stop the run. free() gives such a pointer back to the C library (it is outside our address range).
 *   cc -O1 -g -shared -fPIC -o guardmalloc.so guardmalloc.c -ldl
 * Slow and big in address space (1 TiB reserved, nothing committed): routes of a few thousand frames. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <execinfo.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define PG 4096u
#define RANGE (1ull << 40)
typedef struct { size_t size, total; } hdr_t;  /* 16 bytes right before the user pointer */
extern void *__libc_malloc(size_t), *__libc_calloc(size_t, size_t), *__libc_realloc(void *, size_t), *__libc_memalign(size_t, size_t);
extern void __libc_free(void *);
static atomic_uintptr_t g_base;   /* start of the reserved range (0 = not yet) */
static atomic_size_t g_next;      /* bump offset */
static atomic_flag g_lk = ATOMIC_FLAG_INIT;

static uint8_t *range(void) {
    uintptr_t b = atomic_load(&g_base);
    if (b) return (uint8_t *)b;
    while (atomic_flag_test_and_set_explicit(&g_lk, memory_order_acquire)) {}
    b = atomic_load(&g_base);
    if (!b) {
        void *p = mmap(NULL, RANGE, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (p == MAP_FAILED) { (void)!write(2, "guardmalloc: cannot reserve the range\n", 38); _exit(3); }
        b = (uintptr_t)p;
        atomic_store(&g_base, b);
    }
    atomic_flag_clear_explicit(&g_lk, memory_order_release);
    return (uint8_t *)b;
}
static int ours(const void *p) { uintptr_t b = atomic_load(&g_base); return b && (uintptr_t)p >= b && (uintptr_t)p < b + RANGE; }

static void segv(int sig, siginfo_t *si, void *ctx) {
    (void)ctx;
    static char msg[160];
    int n = snprintf(msg, sizeof msg, "\nguardmalloc: signal %d at address %p (a freed block, a guard page or a bad pointer)\n", sig, si->si_addr);
    (void)!write(2, msg, (size_t)n);
    void *bt[64];
    int k = backtrace(bt, 64);
    backtrace_symbols_fd(bt, k, 2);
    _exit(139);
}
__attribute__((constructor)) static void gm_init(void) {
    static char stk[65536];
    stack_t ss = {.ss_sp = stk, .ss_size = sizeof stk};
    sigaltstack(&ss, NULL);
    struct sigaction sa = {.sa_sigaction = segv, .sa_flags = SA_SIGINFO | SA_ONSTACK};
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
}
static void *gm_alloc(size_t n, size_t align) {
    if (align < 16) align = 16;
    uint8_t *base = range();
    size_t total = ((n + align + sizeof(hdr_t) + PG - 1) & ~(size_t)(PG - 1));
    size_t off = atomic_fetch_add(&g_next, total + PG);  /* + the guard page, left PROT_NONE */
    if (off + total + PG > RANGE) { errno = ENOMEM; return NULL; }
    uint8_t *at = base + off;
    if (mprotect(at, total, PROT_READ | PROT_WRITE)) { errno = ENOMEM; return NULL; }
    uintptr_t p = ((uintptr_t)(at + total) - n) & ~(uintptr_t)(align - 1);
    ((hdr_t *)p)[-1] = (hdr_t){n, total};
    return (void *)p;
}
void *malloc(size_t n) { return gm_alloc(n, 16); }
void *calloc(size_t a, size_t b) { size_t n; if (__builtin_mul_overflow(a, b, &n)) { errno = ENOMEM; return NULL; } return gm_alloc(n, 16); }  /* fresh pages are zero */
void free(void *p) {
    if (!p) return;
    if (!ours(p)) { __libc_free(p); return; }
    hdr_t *h = (hdr_t *)p - 1;  /* a second free reads the (inaccessible) header: it faults here */
    size_t total = h->total;
    uint8_t *end = (uint8_t *)(((uintptr_t)p + h->size + PG - 1) & ~(uintptr_t)(PG - 1));  /* the data pages end here, the guard page follows */
    mprotect(end - total, total, PROT_NONE);
    madvise(end - total, total, MADV_DONTNEED);  /* the addresses stay unusable; the memory goes back */
}
void *realloc(void *p, size_t n) {
    if (!p) return malloc(n);
    if (!ours(p)) return __libc_realloc(p, n);
    size_t old = ((hdr_t *)p)[-1].size;
    void *q = malloc(n);
    if (!q) return NULL;
    memcpy(q, p, old < n ? old : n);
    free(p);
    return q;
}
void *memalign(size_t al, size_t n) { return gm_alloc(n, al); }
void *aligned_alloc(size_t al, size_t n) { return gm_alloc(n, al); }
int posix_memalign(void **out, size_t al, size_t n) { void *p = gm_alloc(n, al); if (!p) return ENOMEM; *out = p; return 0; }
void *valloc(size_t n) { return gm_alloc(n, PG); }
void *pvalloc(size_t n) { return gm_alloc((n + PG - 1) & ~(size_t)(PG - 1), PG); }
size_t malloc_usable_size(void *p) {
    if (!p) return 0;
    if (ours(p)) return ((hdr_t *)p)[-1].size;
    static size_t (*real)(void *);
    if (!real) real = (size_t (*)(void *))dlsym(RTLD_NEXT, "malloc_usable_size");
    return real(p);
}
/* the guest's blocks (see imports_libc.c) */
void *gm_real_malloc(size_t n) { return __libc_malloc(n); }
void *gm_real_calloc(size_t a, size_t b) { return __libc_calloc(a, b); }
void *gm_real_realloc(void *p, size_t n) { return ours(p) ? realloc(p, n) : __libc_realloc(p, n); }
