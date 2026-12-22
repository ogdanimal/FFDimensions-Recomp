/* Guest memory: one 4 GiB reservation (macOS/Linux reserve lazily, so untouched pages cost nothing), a null guard, and
 * the guest heap. Heap: 16-byte aligned blocks with a 16-byte header (size | used | free-list link | spare); small sizes
 * (<= 64 KiB) are power-of-two classes with free lists, larger ones are 4 KiB-rounded with a best-fit free list (no split, no
 * coalescing). Freed pages are never handed back to the OS (see g_free: 16 KiB pages). One lock. */
#include "g32.h"

#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <pthread.h>
#include <sys/mman.h>
#endif

uint8_t *g_base;
static pthread_mutex_t g_heap_lock = PTHREAD_MUTEX_INITIALIZER;
static gaddr g_heap_top = G_HEAP_BASE, g_data_top = G_DATA_BASE, g_stack_next = G_STACK_TOP;

#define HEAP_END 0xf0000000u
#define NCLASS 13           /* 16 .. 64 KiB */
#define HDR 16u              /* header kept 16 bytes so payloads stay 16-aligned */
static gaddr g_free_small[NCLASS];
#ifdef FFD_GUEST_ASAN
/* Memory checks only (docs/MEMORY-CHECKS.md; CMake FFD_SANITIZE=address): a freed block's payload is poisoned for ASan, so the host code
 * (our shims, hooks and tables, not the JIT-ed guest, which ASan cannot see) that reads or writes it is reported, and the block waits in a
 * quarantine before the allocator may hand it out again. This file itself is built without ASan: it keeps its own headers in the block. */
/* (this file is built without -fsanitize=address, so the header's macros would be empty: call the runtime directly) */
void __asan_poison_memory_region(void const volatile *addr, size_t size);
void __asan_unpoison_memory_region(void const volatile *addr, size_t size);
#define ASAN_POISON_MEMORY_REGION(a, n) __asan_poison_memory_region((a), (n))
#define ASAN_UNPOISON_MEMORY_REGION(a, n) __asan_unpoison_memory_region((a), (n))
#define QCAP 16384u
#define QBYTES (192u << 20)
static struct { gaddr blk; uint32_t size; } g_q[QCAP];
static unsigned g_qhead, g_qn;
static uint64_t g_qbytes;
#endif
typedef struct { gaddr at; uint32_t size; } big_t;
static big_t *g_free_big;
static int g_nbig, g_capbig;

#ifdef _WIN32
/* Windows has no lazy MAP_NORESERVE: committing all 4 GiB would charge it against the commit limit (RAM + page file) up front.
 * So the arena is reserved only and committed as it is handed out: the heap top, the host data area and thread stacks are
 * committed by the allocators below (mem_commit), because the kernel never faults on a buffer it writes: fread into a reserved
 * page fails with ERROR_NOACCESS instead (12-10: the obb reads of the game's loader thread came back short, forever). Everything
 * else (the loader's image copy, stray guest accesses) is committed in 64 KiB chunks on its first touch by a vectored handler. The null guard stays
 * reserved-only: those faults go on to dynarmic's own handler (fastmem failure -> recompile -> the callbacks, cpu.cpp), as
 * PROT_NONE does on POSIX. A vectored handler sees each exception before the SEH tables, so dynarmic only sees real guard faults. */
#define COMMIT_CHUNK 0x10000u
static LONG CALLBACK arena_commit(PEXCEPTION_POINTERS ep) {
    EXCEPTION_RECORD *r = ep->ExceptionRecord;
    if (r->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || r->NumberParameters < 2) return EXCEPTION_CONTINUE_SEARCH;
    uintptr_t a = (uintptr_t)r->ExceptionInformation[1], b = (uintptr_t)g_base;
    if (!b || a < b + G_NULL_GUARD || a - b >= (1ull << 32)) return EXCEPTION_CONTINUE_SEARCH;
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery((void *)a, &mi, sizeof mi) || mi.State != MEM_RESERVE) return EXCEPTION_CONTINUE_SEARCH;  /* committed: a real fault */
    uintptr_t at = a & ~(uintptr_t)(COMMIT_CHUNK - 1);
    if (!VirtualAlloc((void *)at, COMMIT_CHUNK, MEM_COMMIT, PAGE_READWRITE)) return EXCEPTION_CONTINUE_SEARCH;
    return EXCEPTION_CONTINUE_EXECUTION;
}
int g_mem_init(void) {
    void *p = VirtualAlloc(NULL, 1ull << 32, MEM_RESERVE, PAGE_NOACCESS);
    if (!p) { fprintf(stderr, "VirtualAlloc: cannot reserve the 4 GiB guest space (error %lu)\n", (unsigned long)GetLastError()); return -1; }
    g_base = p;
    if (!AddVectoredExceptionHandler(1, arena_commit)) { fprintf(stderr, "AddVectoredExceptionHandler failed\n"); return -1; }
    return 0;
}
static void mem_commit(gaddr a, uint32_t n) {
    if (!n) return;
    uintptr_t lo = (uintptr_t)a & ~(uintptr_t)(COMMIT_CHUNK - 1), hi = ((uintptr_t)a + n + COMMIT_CHUNK - 1) & ~(uintptr_t)(COMMIT_CHUNK - 1);
    if (!VirtualAlloc(g_base + lo, hi - lo, MEM_COMMIT, PAGE_READWRITE))
        g32_fatal("cannot commit guest memory %#x..%#x (error %lu)", (unsigned)lo, (unsigned)(hi - 1), (unsigned long)GetLastError());
}
#else
int g_mem_init(void) {
    void *p = mmap(NULL, 1ull << 32, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
    if (p == MAP_FAILED) { perror("mmap 4 GiB guest space"); return -1; }
    g_base = p;
    mprotect(g_base, G_NULL_GUARD, PROT_NONE);
    return 0;
}
static void mem_commit(gaddr a, uint32_t n) { (void)a; (void)n; }  /* MAP_NORESERVE: pages appear on first use, also for the kernel */
#endif

static int class_of(uint32_t n) {
    int k = 0;
    uint32_t s = 16;
    while (s < n) { s <<= 1; k++; }
    return k;
}

static gaddr top_alloc(uint32_t total) {
    gaddr a = g_heap_top;
    if ((uint64_t)a + total > HEAP_END) g32_fatal("guest heap exhausted (%u bytes asked)", total);
    g_heap_top += total;
    mem_commit(a, total);
    return a;
}

uint32_t g32_heap_top_used(void) { return (uint32_t)(g_heap_top - G_HEAP_BASE); }  /* FFD_JNI_STATS */
gaddr g_malloc(uint32_t n) {
    if (n == 0) n = 1;
    pthread_mutex_lock(&g_heap_lock);
    gaddr blk;
    uint32_t size;
    if (n <= (16u << (NCLASS - 1))) {
        int k = class_of(n);
        size = 16u << k;
        if (g_free_small[k]) { blk = g_free_small[k]; g_free_small[k] = gld32(blk + 8); }  /* the link lives in the header (Fable 3.3) */
        else blk = top_alloc(size + HDR);
    } else {
        size = (n + 4095u) & ~4095u;
        int best = -1;
        for (int i = 0; i < g_nbig; i++)  /* best fit, at most 2x the size (no splitting) */
            if (g_free_big[i].size >= size && g_free_big[i].size / 2 <= size &&
                (best < 0 || g_free_big[i].size < g_free_big[best].size)) best = i;
        if (best >= 0) {
            blk = g_free_big[best].at;
            size = g_free_big[best].size;
            g_free_big[best] = g_free_big[--g_nbig];
        } else {
            g_heap_top = (g_heap_top + 4095u) & ~4095u;  /* payload page-aligned after a page header */
            blk = top_alloc(size + 4096u) + 4096u - HDR;
        }
    }
    gst32(blk, size);
    gst32(blk + 4, 1);
#ifdef FFD_GUEST_ASAN
    ASAN_UNPOISON_MEMORY_REGION(G2H(blk + HDR), size);
#endif
    pthread_mutex_unlock(&g_heap_lock);
    return blk + HDR;
}

gaddr g_calloc(uint32_t n, uint32_t sz) {
    uint64_t t = (uint64_t)n * sz;
    if (t > 0xffffffffu) return 0;
    gaddr p = g_malloc((uint32_t)t);
    memset(G2H(p), 0, (size_t)t);
    return p;
}

static void release_blk(gaddr blk, uint32_t size) {
    if (size <= (16u << (NCLASS - 1))) {
        int k = class_of(size);
        gst32(blk + 8, g_free_small[k]);  /* Fable 3.3: in the header's spare word, not the payload's first word (a vtable the game may still read) */
        g_free_small[k] = blk;
    } else {
        /* M 12-11 (RC3 crash, cause per Fable 3.3): the pages are NOT given back (was madvise MADV_FREE / Windows MEM_RESET on the block's
         * payload). Blocks are 4 KiB-aligned, but Apple Silicon pages are 16 KiB: the release covered whole 16 KiB pages and so LIVE
         * neighbours too, incl. the next block's header (the bad free of 0x20ce6010: header 0x20ce6000, 8 KiB into its 16 KiB page). Those
         * pages read as zeros once the OS reclaimed them under memory pressure: a live table zeroed (the sysanm.dat UV table, null at
         * boot) and "not an allocated block". A freed block now keeps its bytes until this allocator hands it out again (free list). */
        if (g_nbig == g_capbig) { g_capbig = g_capbig ? 2 * g_capbig : 64; g_free_big = realloc(g_free_big, (size_t)g_capbig * sizeof *g_free_big); }
        g_free_big[g_nbig++] = (big_t){blk, size};
    }
}

uint32_t g_block_size(gaddr p) { return gld32(p - HDR); }
void g_free(gaddr p) {
    if (!p) return;
    gaddr blk = p - HDR;
    pthread_mutex_lock(&g_heap_lock);
    uint32_t size = gld32(blk);
    if (gld32(blk + 4) != 1) g32_fatal("guest free(%#x): not an allocated block", p);
    gst32(blk + 4, 0);
#ifdef FFD_GUEST_ASAN
    ASAN_POISON_MEMORY_REGION(G2H(p), size);
    g_q[(g_qhead + g_qn++) % QCAP] = (typeof(g_q[0])){blk, size};
    g_qbytes += size;
    while (g_qn > QCAP - 1 || g_qbytes > QBYTES) {
        blk = g_q[g_qhead].blk; size = g_q[g_qhead].size;
        g_qhead = (g_qhead + 1) % QCAP; g_qn--; g_qbytes -= size;
        release_blk(blk, size);
    }
#else
    release_blk(blk, size);
#endif
    pthread_mutex_unlock(&g_heap_lock);
}

gaddr g_realloc(gaddr p, uint32_t n) {
    if (!p) return g_malloc(n);
    if (!n) { g_free(p); return 0; }
    uint32_t old = gld32(p - HDR);
    if (n <= old) return p;
    gaddr q = g_malloc(n);
    memcpy(G2H(q), G2H(p), old);
    g_free(p);
    return q;
}

gaddr g_data_alloc(uint32_t n, uint32_t align) {
    pthread_mutex_lock(&g_heap_lock);
    if (align < 4) align = 4;
    g_data_top = (g_data_top + align - 1) & ~(align - 1);
    gaddr a = g_data_top;
    g_data_top += n;
    if (g_data_top > G_DATA_BASE + 0x00f00000u) g32_fatal("host data area full");
    mem_commit(a, n);
    pthread_mutex_unlock(&g_heap_lock);
    memset(G2H(a), 0, n);
    return a;
}

gaddr g_strdup(const char *s) {
    size_t n = strlen(s) + 1;
    gaddr a = g_malloc((uint32_t)n);
    memcpy(G2H(a), s, n);
    return a;
}

gaddr g_stack_alloc(uint32_t size) {
    pthread_mutex_lock(&g_heap_lock);
    gaddr top = g_stack_next;
    g_stack_next -= size + 0x10000u;  /* 64 KiB unmapped-in-spirit gap between stacks */
    if (g_stack_next < 0x08000000u) g32_fatal("out of guest stack space");
    mem_commit(top - size, size);
    pthread_mutex_unlock(&g_heap_lock);
    return top;
}
