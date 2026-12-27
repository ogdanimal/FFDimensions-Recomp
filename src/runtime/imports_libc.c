/* Bionic libc / libm / pthread shims for the guest. Arguments arrive in the guest context (AAPCS64). */
#define _GNU_SOURCE
#include "win32.h"
#include "ff.h"
#include "imports.h"
#include "saves.h"  /* saves_idle */
#include "../host/anycore.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#ifdef _WIN32
#define fseek _fseeki64  /* LLP64: long is 32 bits; guest offsets are 64-bit */
#define ftell _ftelli64
#include <windows.h>
#include <malloc.h>   /* _msize */
#else
#include <pthread.h>
#include <unistd.h>
#ifdef __APPLE__
#include <malloc/malloc.h>  /* malloc_size */
#else
#include <malloc.h>   /* malloc_usable_size (glibc, bionic) */
#endif
#endif

/* ------------------------------------------------------------------ variadic arguments */

void gargs_regs(gargs_t *g, ctx_t *c, int first_gr, int first_vr) {
    memset(g, 0, sizeof *g);
    g->c = c;
    g->gr = first_gr;
    g->vr = first_vr;
    g->stack = c->sp;
}

void gargs_va(gargs_t *g, ctx_t *c, uint64_t p) {
    memset(g, 0, sizeof *g);
    g->c = c;
    g->va = 1;
    g->stack = LD64(p);
    g->gr_top = LD64(p + 8);
    g->vr_top = LD64(p + 16);
    g->gr_offs = (int32_t)LD32(p + 24);
    g->vr_offs = (int32_t)LD32(p + 28);
}

uint64_t gargs_int(gargs_t *g) {
    uint64_t v;
    if (!g->va) {
        if (g->gr < 8) return g->c->x[g->gr++];
    } else if (g->gr_offs < 0) {
        v = LD64(g->gr_top + g->gr_offs);
        g->gr_offs += 8;
        return v;
    }
    v = LD64(g->stack);
    g->stack += 8;
    return v;
}

double gargs_double(gargs_t *g) {
    double d;
    if (!g->va) {
        if (g->vr < 8) return g->c->v[g->vr++].df[0];
    } else if (g->vr_offs < 0) {
        uint64_t bits = LD64(g->vr_top + g->vr_offs);
        g->vr_offs += 16;
        memcpy(&d, &bits, 8);
        return d;
    }
    uint64_t bits = LD64(g->stack);
    g->stack += 8;
    memcpy(&d, &bits, 8);
    return d;
}

/* Is the first byte at p readable by this process? Used for %s arguments (see gformat). */
static int host_readable(const void *p) {
#ifdef _WIN32
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT) return 0;
    return !(mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) && (mi.Protect & 0xff) != 0;
#else
    /* write() one byte from p into a pipe: EFAULT, not a signal, when p is unmapped */
    static int fds[2] = {-1, -1};
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    char b;
    int ok = 0;
    pthread_mutex_lock(&mu);
    if (fds[0] < 0 && pipe(fds) != 0) fds[0] = fds[1] = -1;
    if (fds[0] >= 0 && write(fds[1], p, 1) == 1) { ok = 1; if (read(fds[0], &b, 1) != 1) ok = 0; }
    pthread_mutex_unlock(&mu);
    return ok;
#endif
}

/* printf with arguments pulled from the guest.
 * A %s argument that is NULL prints "(null)" like bionic. An argument that is not even readable memory would crash bionic's
 * vfprintf as well, so the desktop builds print "(null)" for it too: the game has an out-of-bounds read there whose value is
 * the allocator's business (docs/COVERAGE.md round 5, GameClass::Log "Continuing on to %s": bionic's heap happens to hold 0,
 * the host heap holds ASCII text from the neighbouring allocation). */
int gformat(char *out, size_t n, const char *fmt, gargs_t *g) {
    size_t o = 0;
    char spec[32], tmp[512], *big = NULL;
#define PUT(s, len)                                                                \
    do {                                                                           \
        size_t l_ = (size_t)(len);                                                 \
        if (o < n) memcpy(out + o, s, (o + l_ < n) ? l_ : n - o);                   \
        o += l_;                                                                   \
    } while (0)
    for (const char *p = fmt; *p;) {
        if (*p != '%') { PUT(p, 1); p++; continue; }
        if (p[1] == '%') { PUT("%", 1); p += 2; continue; }
        const char *s = p++;
        size_t k = 0;
        spec[k++] = '%';
        while (*p && strchr("-+ #0", *p)) spec[k++] = *p++;
        if (*p == '*') { k += snprintf(spec + k, sizeof spec - k, "%d", (int)gargs_int(g)); p++; }
        while (*p >= '0' && *p <= '9') spec[k++] = *p++;
        if (*p == '.') {
            spec[k++] = *p++;
            if (*p == '*') { k += snprintf(spec + k, sizeof spec - k, "%d", (int)gargs_int(g)); p++; }
            while (*p >= '0' && *p <= '9') spec[k++] = *p++;
        }
        int lng = 0, hh = 0;
        while (*p && strchr("hlLqjzt", *p)) {
            if (*p == 'h') hh++;
            if (*p == 'l' || *p == 'q' || *p == 'j' || *p == 'z' || *p == 't' || *p == 'L') lng = 1;
            p++;
        }
        char conv = *p ? *p++ : 0;
        int len;
        switch (conv) {
        case 'd': case 'i':
            spec[k++] = 'l'; spec[k++] = 'l'; spec[k++] = conv; spec[k] = 0;
            len = snprintf(tmp, sizeof tmp, spec, lng ? (long long)gargs_int(g) : hh == 1 ? (long long)(int16_t)gargs_int(g) :
                           hh > 1 ? (long long)(int8_t)gargs_int(g) : (long long)(int32_t)gargs_int(g));
            break;
        case 'u': case 'x': case 'X': case 'o':
            spec[k++] = 'l'; spec[k++] = 'l'; spec[k++] = conv; spec[k] = 0;
            len = snprintf(tmp, sizeof tmp, spec, lng ? (unsigned long long)gargs_int(g) : hh == 1 ? (unsigned long long)(uint16_t)gargs_int(g) :
                           hh > 1 ? (unsigned long long)(uint8_t)gargs_int(g) : (unsigned long long)(uint32_t)gargs_int(g));
            break;
        case 'c':
            spec[k++] = 'c'; spec[k] = 0;
            len = snprintf(tmp, sizeof tmp, spec, (int)gargs_int(g));
            break;
        case 's': {
            spec[k++] = 's'; spec[k] = 0;
            const char *str = (const char *)(uintptr_t)gargs_int(g);
            if (!(str && host_readable(str))) str = "(null)";
            len = snprintf(tmp, sizeof tmp, spec, str);
            if (len >= (int)sizeof tmp) {  /* bionic does not truncate long strings */
                big = malloc((size_t)len + 1);
                if (big) { snprintf(big, (size_t)len + 1, spec, str); PUT(big, len); free(big); big = NULL; continue; }
            }
            break;
        }
        case 'p':
            {   /* bionic: "0x" + lower-case hex, also for NULL (the host's %p differs: "(nil)", no prefix on Windows) */
                char pv[24];
                snprintf(pv, sizeof pv, "0x%llx", (unsigned long long)gargs_int(g));
                spec[k++] = 's'; spec[k] = 0;
                len = snprintf(tmp, sizeof tmp, spec, pv);
            }
            break;
        case 'f': case 'F': case 'e': case 'E': case 'g': case 'G': case 'a': case 'A':
            spec[k++] = conv; spec[k] = 0;
            len = snprintf(tmp, sizeof tmp, spec, gargs_double(g));
            break;
        default:
            len = (int)(p - s);
            memcpy(tmp, s, (size_t)len);
        }
        if (len > (int)sizeof tmp - 1) len = (int)sizeof tmp - 1;
        PUT(tmp, len);
    }
    if (n) out[o < n ? o : n - 1] = 0;
#undef PUT
    return (int)o;
}

/* ------------------------------------------------------------------ stdio */

/* bionic's __sF: stdin, stdout, stderr, each a 152-byte FILE */
static uint8_t g_fake_sF[3 * 152];

static FILE *hostfile(uint64_t p) {
    if (p >= (uint64_t)g_fake_sF && p < (uint64_t)g_fake_sF + sizeof g_fake_sF) {
        int i = (int)((p - (uint64_t)g_fake_sF) / 152);
        return i == 0 ? stdin : i == 1 ? stdout : stderr;
    }
    return (FILE *)(uintptr_t)p;
}

static const char *g_data_root = ".";
void set_data_root(const char *p) { g_data_root = p; }

void imp_fopen(ctx_t *c) {
#ifdef _WIN32
    char mode[16];  /* bionic has no text mode: never translate CR LF */
    snprintf(mode, sizeof mode - 1, "%s", S(1));
    if (!strchr(mode, 'b')) strcat(mode, "b");
    FILE *f = saves_fopen(S(0), mode);
#else
    FILE *f = saves_fopen(S(0), S(1));  /* writes go through a temporary file (saves.c) */
#endif
    rt_log("[fopen] %s %s -> %s\n", S(0), S(1), f ? "ok" : "FAIL");
    RET(f);
}
void imp_fclose(ctx_t *c) {
    FILE *f = hostfile(A(0));
    int rc;
    if (!saves_fclose(f, &rc)) rc = fclose(f);
    RET((int64_t)rc);
}
void imp_fread(ctx_t *c) { RET(fread(P(0), A(1), A(2), hostfile(A(3)))); }
void imp_fwrite(ctx_t *c) { RET(fwrite(P(0), A(1), A(2), hostfile(A(3)))); }
void imp_fseek(ctx_t *c) { RET((int64_t)fseek(hostfile(A(0)), (int64_t)A(1), (int)A(2))); }
void imp_ftell(ctx_t *c) { RET((int64_t)ftell(hostfile(A(0)))); }
void imp_fflush(ctx_t *c) { RET(fflush(A(0) ? hostfile(A(0)) : NULL)); }
void imp_fputc(ctx_t *c) { RET(fputc((int)A(0), hostfile(A(1)))); }
void imp_fgetpos(ctx_t *c) {   /* bionic fpos_t is a 64-bit offset */
    int64_t pos = ftell(hostfile(A(0)));
    ST64(A(1), (uint64_t)pos);
    RET(pos < 0 ? -1 : 0);
}
void imp_fprintf(ctx_t *c) {
    char buf[4096];
    gargs_t g;
    gargs_regs(&g, c, 2, 0);
    int n = gformat(buf, sizeof buf, S(1), &g);
    fputs(buf, hostfile(A(0)));
    RET(n);
}
void imp_vfprintf(ctx_t *c) {
    char buf[4096];
    gargs_t g;
    gargs_va(&g, c, A(2));
    int n = gformat(buf, sizeof buf, S(1), &g);
    fputs(buf, hostfile(A(0)));
    RET(n);
}
void imp___vsnprintf_chk(ctx_t *c) {  /* (buf, maxlen, flags, slen, fmt, va) */
    gargs_t g;
    gargs_va(&g, c, A(5));
    RET(gformat(P(0), A(1), S(4), &g));
}
void imp___vsprintf_chk(ctx_t *c) {   /* (buf, flags, slen, fmt, va) */
    gargs_t g;
    gargs_va(&g, c, A(4));
    RET(gformat(P(0), A(2), S(3), &g));
}
void imp_vasprintf(ctx_t *c) {        /* (char **out, fmt, va) */
    gargs_t g, g2;
    gargs_va(&g, c, A(2));
    g2 = g;
    int n = gformat(NULL, 0, S(1), &g);
    char *b = malloc((size_t)n + 1);
    gformat(b, (size_t)n + 1, S(1), &g2);
    ST64(A(0), (uint64_t)(uintptr_t)b);
    RET(n);
}
void imp_syslog(ctx_t *c) {
    char buf[1024];
    gargs_t g;
    gargs_regs(&g, c, 2, 0);
    gformat(buf, sizeof buf, S(1), &g);
    rt_log("[syslog] %s\n", buf);
}
void imp_openlog(ctx_t *c) { (void)c; }
void imp_closelog(ctx_t *c) { (void)c; }
void imp_android_set_abort_message(ctx_t *c) { rt_log("[abort message] %s\n", S(0)); }

/* ------------------------------------------------------------------ memory and strings */

#if defined(__linux__) && defined(__GNUC__)
/* memory checks (tools/memcheck/guardmalloc.c, LD_PRELOAD): the preload guards our own and Dawn's / SDL's blocks, but the guest's blocks come from the
 * C library's own malloc: the game's own over-reads (docs/MEMORY-CHECKS.md) would stop every run. Without the preload these are weak null. */
extern void *gm_real_malloc(size_t) __attribute__((weak));
extern void *gm_real_calloc(size_t, size_t) __attribute__((weak));
extern void *gm_real_realloc(void *, size_t) __attribute__((weak));
#define GUEST_MALLOC(n) (gm_real_malloc ? gm_real_malloc(n) : malloc(n))
#define GUEST_CALLOC(a, b) (gm_real_calloc ? gm_real_calloc(a, b) : calloc(a, b))
#define GUEST_REALLOC(p, n) (gm_real_realloc ? gm_real_realloc(p, n) : realloc(p, n))
#else
#define GUEST_MALLOC malloc
#define GUEST_CALLOC calloc
#define GUEST_REALLOC realloc
#endif
void imp_malloc(ctx_t *c) { void *p = GUEST_MALLOC(A(0)); rt_freed_alloc(); RET(p); }
void imp_calloc(ctx_t *c) { void *p = GUEST_CALLOC(A(0), A(1)); rt_freed_alloc(); RET(p); }
static size_t block_size(void *p) {  /* the usable size of a live heap block (asked just before it is freed) */
#if defined(_WIN32)
    return _msize(p);
#elif defined(__APPLE__)
    return malloc_size(p);
#else
    return malloc_usable_size(p);
#endif
}
void imp_free(ctx_t *c) {
    if (A(0)) rt_guest_freed(A(0), block_size(P(0)), P(0));  /* freed.c: nothing of ours keeps an address inside it */
    free(P(0));
}
void imp_realloc(ctx_t *c) {
    uint64_t old = A(0);
    size_t n = old ? block_size(P(0)) : 0;
    void *q = GUEST_REALLOC(P(0), A(1));
    if (old && (uint64_t)(uintptr_t)q != old && (q || !A(1))) rt_guest_freed(old, n, (void *)(uintptr_t)old);  /* moved (or size 0): the old block is gone */
    rt_freed_alloc();
    RET(q);
}
void imp_posix_memalign(ctx_t *c) {
    void *p = NULL;
#ifdef _WIN32
    /* the guest frees with free(): _aligned_malloc would need _aligned_free. UCRT malloc is 16-byte aligned. */
    if (A(1) > 16) rt_fatal("posix_memalign alignment %llu: not supported on Windows", (unsigned long long)A(1));
    p = malloc(A(2));
    int r = p ? 0 : ENOMEM;
#else
    int r = posix_memalign(&p, A(1), A(2));
#endif
    rt_freed_alloc();
    ST64(A(0), (uint64_t)(uintptr_t)p);
    RET(r);
}
void imp_memcpy(ctx_t *c) { RET(memcpy(P(0), P(1), A(2))); }
void imp_memmove(ctx_t *c) { RET(memmove(P(0), P(1), A(2))); }
void imp_memset(ctx_t *c) { RET(memset(P(0), (int)A(1), A(2))); }
void imp_memchr(ctx_t *c) { RET(memchr(P(0), (int)A(1), A(2))); }
void imp___memcpy_chk(ctx_t *c) { RET(memcpy(P(0), P(1), A(2))); }
void imp___memmove_chk(ctx_t *c) { RET(memmove(P(0), P(1), A(2))); }
void imp_strlen(ctx_t *c) { RET(strlen(S(0))); }
void imp___strlen_chk(ctx_t *c) { RET(strlen(S(0))); }
void imp_strcmp(ctx_t *c) { RET((int64_t)strcmp(S(0), S(1))); }
void imp_strncmp(ctx_t *c) { RET((int64_t)strncmp(S(0), S(1), A(2))); }
void imp_strcpy(ctx_t *c) { RET(strcpy(P(0), S(1))); }
void imp___strcpy_chk(ctx_t *c) { RET(strcpy(P(0), S(1))); }
void imp_strcat(ctx_t *c) { RET(strcat(P(0), S(1))); }
void imp___strcat_chk(ctx_t *c) { RET(strcat(P(0), S(1))); }
void imp_strchr(ctx_t *c) { RET(strchr(S(0), (int)A(1))); }
void imp_strstr(ctx_t *c) { RET(strstr(S(0), S(1))); }

/* qsort with a guest comparator */
static __thread uint64_t t_qsort_cmp;
static int qsort_tramp(const void *a, const void *b) {
    uint64_t args[2] = {(uint64_t)(uintptr_t)a, (uint64_t)(uintptr_t)b};
    return (int)(int32_t)guest_call(ctx_current(), t_qsort_cmp, 2, args);
}
void imp_qsort(ctx_t *c) {
    uint64_t saved = t_qsort_cmp;
    t_qsort_cmp = A(3);
    qsort(P(0), A(1), A(2), qsort_tramp);
    t_qsort_cmp = saved;
}

/* ------------------------------------------------------------------ misc libc */

void imp___errno(ctx_t *c) { RET(&errno); }
void imp___stack_chk_fail(ctx_t *c) { (void)c; rt_fatal("guest stack protector tripped"); }
void imp_abort(ctx_t *c) { (void)c; rt_fatal("guest abort()"); }
void imp_exit(ctx_t *c) {
    saves_idle(5000);
    rt_log("guest exit(%d)\n", (int)A(0)); fflush(NULL);
#ifdef _WIN32
    win32_log_drain(1000);  /* the log file gets this line before the process ends (Fable A4) */
#endif
    _exit((int)A(0));
}  /* as rt_error_exit: no host static destructors under the game (review 3.8) */
void imp___cxa_atexit(ctx_t *c) { RET(0); }
void imp___cxa_finalize(ctx_t *c) { (void)c; }
void imp___system_property_get(ctx_t *c) { ST8(A(1), 0); RET(0); }
void imp_getauxval(ctx_t *c) { RET(0); }
void imp_dl_iterate_phdr(ctx_t *c) { RET(0); }
void imp_syscall(ctx_t *c) { RET(0); }   /* futex from __cxa_guard_*: contention never waits */
/* bionic's rand() is BSD random(): TYPE_3 additive feedback (x^31 + x^3 + 1), 31-bit results. glibc's rand() is
 * the same generator; macOS's and MSVCRT's are not (MSVCRT's gives 15 bits, docs/decomp/RNG.md). So the runtime
 * has its own copy, giving the same sequence for a seed on every host. Seeded lazily with 1, as libc is. */
static uint32_t g_rs[31];
static int g_rf, g_rr, g_rand_seeded;
static int32_t bsd_random(void) {
    uint32_t val = g_rs[g_rf] += g_rs[g_rr];
    if (++g_rf >= 31) { g_rf = 0; ++g_rr; }
    else if (++g_rr >= 31) g_rr = 0;
    return (int32_t)(val >> 1);
}
static void bsd_srandom(uint32_t seed) {
    if (seed == 0) seed = 1;
    g_rs[0] = seed;
    int32_t word = (int32_t)seed;
    for (int i = 1; i < 31; i++) {  /* 16807 * word mod (2^31 - 1), Schrage's method */
        int32_t hi = word / 127773, lo = word % 127773;
        word = 16807 * lo - 2836 * hi;
        if (word < 0) word += 2147483647;
        g_rs[i] = (uint32_t)word;
    }
    g_rf = 3;
    g_rr = 0;
    for (int i = 0; i < 310; i++) bsd_random();
    g_rand_seeded = 1;
}
int (*g_rand_force)(ctx_t *c, uint32_t *out);  /* test hook (game.c --force-rand); NULL = the normal generator */
uint64_t g_rand_calls;  /* libc rand() calls so far (FFD_HOOKS LoadMap log, the 1.1.3 RNG comparison) */
uint64_t rt_rand_calls(void) { return g_rand_calls; }  /* savedpics.c: a hidden frame must not roll the game's dice */
void imp_rand(ctx_t *c) {
    g_rand_calls++;
    if (!g_rand_seeded) bsd_srandom(1);
    uint32_t v = (uint32_t)bsd_random(), o;  /* the generator always advances */
    if (g_rand_force && g_rand_force(c, &o)) v = o;
    RET((int64_t)(int32_t)v);
}
void imp_srand(ctx_t *c) { bsd_srandom((uint32_t)A(0)); }
/* --fixed-clock (opt-in, for the reference diff runs, docs/REFERENCE.md): every time the game reads advances
 * 1/60 s per render() call, whatever the wall clock does. g_fixed_clock = 0 is the normal wall-clock behaviour. */
int g_fixed_clock;
static uint64_t g_fixed_ns, g_fixed_game_ns;  /* TEST FFD_TEST_FIXED_HZ (ff.c): the reference clock; the one the game reads (the same at 60) */
void rt_fixed_clock_set_frame(uint64_t frame) { g_fixed_ns = rt_test_fixed_ref_ns(frame); g_fixed_game_ns = rt_test_fixed_game_ns(frame); }
uint64_t rt_fixed_clock_ns(void) { return g_fixed_ns; }
void imp_time(ctx_t *c) {
    time_t t = g_fixed_clock ? (time_t)(1700000000ull + g_fixed_ns / 1000000000ull) : time(NULL);
    if (A(0)) ST64(A(0), (uint64_t)t);
    RET(t);
}
void imp_gmtime(ctx_t *c) {
    time_t t = (time_t)LD64(A(0));
#ifdef _WIN32
    /* bionic's struct tm: nine ints, then long tm_gmtoff and const char *tm_zone (56 bytes); MSVC's has the ints only */
    static _Thread_local uint64_t tm_guest[7];
    struct tm *h = gmtime(&t);
    if (!h) { RET(0); return; }
    memset(tm_guest, 0, sizeof tm_guest);
    memcpy(tm_guest, h, 9 * sizeof(int));
    ((const char **)tm_guest)[6] = "GMT";
    RET(tm_guest);
#else
    RET(gmtime(&t));  /* struct tm has the same LP64 layout in bionic and glibc */
#endif
}
/* bionic clock ids are Linux's; other hosts number their clocks differently */
static clockid_t host_clock(uint64_t id) {
#if defined(__linux__) || defined(_WIN32)  /* win32.c takes Linux ids */
    return (clockid_t)id;
#else
    switch (id) {
    case 0: case 5: return CLOCK_REALTIME;        /* 5 = REALTIME_COARSE */
    case 2: return CLOCK_PROCESS_CPUTIME_ID;
    case 3: return CLOCK_THREAD_CPUTIME_ID;
    case 4: return CLOCK_MONOTONIC_RAW;
    default: return CLOCK_MONOTONIC;   /* 1 MONOTONIC, 6 MONOTONIC_COARSE, 7 BOOTTIME */
    }
#endif
}
void imp_clock_gettime(ctx_t *c) {
    struct timespec ts;
    int r;
    if (g_fixed_clock) {
        uint64_t base = (A(0) == 0 || A(0) == 5) ? 1700000000ull : 1000ull;  /* realtime : the other clocks */
        ts.tv_sec = (time_t)(base + g_fixed_game_ns / 1000000000ull);
        ts.tv_nsec = (long)(g_fixed_game_ns % 1000000000ull);
        r = 0;
    } else r = clock_gettime(host_clock(A(0)), &ts);
    int64_t ff = rt_ff_offset_ns();  /* fast-forward (enhance.c); 0 unless it was ever used */
    int quant = !g_fixed_clock && (A(0) == 0 || A(0) == 5);  /* v0.5.0 even pacing: the step gate's clock in 33.333 ms cells (ff.c) */
    if (ff || quant) {
        int64_t ns = (int64_t)ts.tv_sec * 1000000000ll + ts.tv_nsec + ff;
        if (quant) ns = rt_clock_quantise(ns);
        ts.tv_sec = (time_t)(ns / 1000000000ll);
        ts.tv_nsec = (long)(ns % 1000000000ll);
    }
    ST64(A(1), (uint64_t)ts.tv_sec);
    ST64(A(1) + 8, (uint64_t)ts.tv_nsec);
    RET(r);
}
void imp_usleep(ctx_t *c) { RET(usleep((useconds_t)A(0))); }

/* ------------------------------------------------------------------ libm */

void imp_sinf(ctx_t *c) { RETF(sinf(FA(0))); }
void imp_cosf(ctx_t *c) { RETF(cosf(FA(0))); }
void imp_tanf(ctx_t *c) { RETF(tanf(FA(0))); }
void imp_atanf(ctx_t *c) { RETF(atanf(FA(0))); }
void imp_acosf(ctx_t *c) { RETF(acosf(FA(0))); }
void imp_atan2f(ctx_t *c) { RETF(atan2f(FA(0), FA(1))); }
void imp_powf(ctx_t *c) { RETF(powf(FA(0), FA(1))); }
void imp_expf(ctx_t *c) { RETF(expf(FA(0))); }
void imp_logf(ctx_t *c) { RETF(logf(FA(0))); }
void imp_ldexpf(ctx_t *c) { RETF(ldexpf(FA(0), (int)A(0))); }
void imp_sin(ctx_t *c) { RETD(sin(DA(0))); }
void imp_exp(ctx_t *c) { RETD(exp(DA(0))); }
void imp_log(ctx_t *c) { RETD(log(DA(0))); }
void imp_ldexp(ctx_t *c) { RETD(ldexp(DA(0), (int)A(0))); }
void imp_sincosf(ctx_t *c) {
    float s = sinf(FA(0)), co = cosf(FA(0));
    memcpy(P(0), &s, 4);
    memcpy(P(1), &co, 4);
}
void imp_sincos(ctx_t *c) {
    double s = sin(DA(0)), co = cos(DA(0));
    memcpy(P(0), &s, 8);
    memcpy(P(1), &co, 8);
}

/* ------------------------------------------------------------------ pthread
 * Guest pthread objects (bionic layout, zero-initialised statics) are mapped to host objects
 * through a side table keyed by their guest address. */

typedef struct { uint64_t key; void *obj; } pmap_ent;
static pmap_ent g_pmap[16384];
static pthread_mutex_t g_pmap_lock = PTHREAD_MUTEX_INITIALIZER;

static void *pobj(uint64_t key, int kind) {
    pthread_mutex_lock(&g_pmap_lock);
    size_t h = (key * 0x9E3779B97F4A7C15ull) >> 50;
    for (size_t i = 0; i < 16384; i++) {
        pmap_ent *e = &g_pmap[(h + i) & 16383];
        if (e->key == key) { pthread_mutex_unlock(&g_pmap_lock); return e->obj; }
        if (!e->key) {
            void *o;
            if (kind == 0) {
                pthread_mutexattr_t at;
                pthread_mutexattr_init(&at);
                pthread_mutexattr_settype(&at, PTHREAD_MUTEX_RECURSIVE);
                o = malloc(sizeof(pthread_mutex_t));
                pthread_mutex_init(o, &at);
            } else if (kind == 1) {
                o = malloc(sizeof(pthread_cond_t));
                pthread_cond_init(o, NULL);
            } else {
                o = malloc(sizeof(pthread_rwlock_t));
                pthread_rwlock_init(o, NULL);
            }
            e->key = key;
            e->obj = o;
            pthread_mutex_unlock(&g_pmap_lock);
            return o;
        }
    }
    rt_fatal("pthread object table full");
}

void imp_pthread_mutex_lock(ctx_t *c) { RET(pthread_mutex_lock(pobj(A(0), 0))); }
void imp_pthread_mutex_unlock(ctx_t *c) { RET(pthread_mutex_unlock(pobj(A(0), 0))); }
void imp_pthread_cond_wait(ctx_t *c) { RET(pthread_cond_wait(pobj(A(0), 1), pobj(A(1), 0))); }
void imp_pthread_cond_broadcast(ctx_t *c) { RET(pthread_cond_broadcast(pobj(A(0), 1))); }
void imp_pthread_rwlock_rdlock(ctx_t *c) { RET(pthread_rwlock_rdlock(pobj(A(0), 2))); }
void imp_pthread_rwlock_wrlock(ctx_t *c) { RET(pthread_rwlock_wrlock(pobj(A(0), 2))); }
void imp_pthread_rwlock_unlock(ctx_t *c) { RET(pthread_rwlock_unlock(pobj(A(0), 2))); }

void imp_pthread_once(ctx_t *c) {
    static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&m);
    if (LD32(A(0)) == 0) {
        ST32(A(0), 1);
        guest_call(c, A(1), 0, NULL);
    }
    pthread_mutex_unlock(&m);
    RET(0);
}

/* thread-specific data: guest destructors are not run */
void imp_pthread_key_create(ctx_t *c) {
    pthread_key_t k;
    int r = pthread_key_create(&k, NULL);
    ST32(A(0), (uint32_t)k);
    RET(r);
}
void imp_pthread_key_delete(ctx_t *c) { RET(pthread_key_delete((pthread_key_t)(uint32_t)A(0))); }
void imp_pthread_getspecific(ctx_t *c) { RET(pthread_getspecific((pthread_key_t)(uint32_t)A(0))); }
void imp_pthread_setspecific(ctx_t *c) { RET(pthread_setspecific((pthread_key_t)(uint32_t)A(0), P(1))); }

typedef struct { uint64_t fn, arg; } tstart;
static void *thread_main(void *p) {
    anycore();
    tstart s = *(tstart *)p;
    free(p);
    ctx_t *c = ctx_new();
    ctx_set_current(c);
    uint64_t args[1] = {s.arg};
    return (void *)(uintptr_t)guest_call(c, s.fn, 1, args);
}
void imp_pthread_create(ctx_t *c) {
    tstart *s = malloc(sizeof *s);
    s->fn = A(2);
    s->arg = A(3);
    pthread_t t;
    int r = pthread_create(&t, NULL, thread_main, s);
    ST64(A(0), (uint64_t)(uintptr_t)t);
    rt_log("[thread] created for guest fn +%#llx\n", (unsigned long long)(s->fn - g_img));
    RET(r);
}
void imp_pthread_join(ctx_t *c) {
    void *ret = NULL;
    int r = pthread_join((pthread_t)(uintptr_t)A(0), &ret);
    if (A(1)) ST64(A(1), (uint64_t)(uintptr_t)ret);
    RET(r);
}

/* ------------------------------------------------------------------ registry */

uint64_t fake_sF(void) { return (uint64_t)g_fake_sF; }

#define I(n) {#n, imp_##n}
const import_def_t imports_libc[] = {
    I(fopen), I(fclose), I(fread), I(fwrite), I(fseek), I(ftell), I(fflush), I(fputc), I(fgetpos),
    I(fprintf), I(vfprintf), I(__vsnprintf_chk), I(__vsprintf_chk), I(vasprintf), I(syslog),
    I(openlog), I(closelog), I(android_set_abort_message), I(malloc), I(calloc), I(realloc), I(free),
    I(posix_memalign), I(memcpy), I(memmove), I(memset), I(memchr), I(__memcpy_chk), I(__memmove_chk),
    I(strlen), I(__strlen_chk), I(strcmp), I(strncmp), I(strcpy), I(__strcpy_chk), I(strcat),
    I(__strcat_chk), I(strchr), I(strstr), I(qsort), I(__errno), I(__stack_chk_fail), I(abort), I(exit),
    I(__cxa_atexit), I(__cxa_finalize), I(__system_property_get), I(getauxval), I(dl_iterate_phdr),
    I(syscall), I(rand), I(srand), I(time), I(gmtime), I(clock_gettime), I(usleep), I(sinf), I(cosf),
    I(tanf), I(atanf), I(acosf), I(atan2f), I(powf), I(expf), I(logf), I(ldexpf), I(sin), I(exp), I(log),
    I(ldexp), I(sincosf), I(sincos), I(pthread_mutex_lock), I(pthread_mutex_unlock), I(pthread_cond_wait),
    I(pthread_cond_broadcast), I(pthread_rwlock_rdlock), I(pthread_rwlock_wrlock), I(pthread_rwlock_unlock),
    I(pthread_once), I(pthread_key_create), I(pthread_key_delete), I(pthread_getspecific),
    I(pthread_setspecific), I(pthread_create), I(pthread_join),
    {NULL, NULL}};
