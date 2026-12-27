/* 32-bit bionic libc / libm / pthread / C++ runtime shims for the 1.1.3 library (127 function imports, B44 3.5).
 * AAPCS32 soft-float: doubles in r0:r1 (and r2:r3), floats in core registers, results in r0 (r0:r1). */
#include "g32.h"
#include "../runtime/ff.h"
#include "../runtime/testhooks.h"
#include "../runtime/edgeload.h"  /* edge_obb */
#include "../runtime/obbfile.h"
#include "../runtime/overlay.h"
#include "../host/anycore.h"
void rt_guest_freed(uint64_t p, size_t n, const void *host);  /* src/runtime/freed.c */
void rt_freed_alloc(void);
static gaddr guest_alloc(gaddr p) { rt_freed_alloc(); return p; }  /* (before the guest gets the address) */

#include <ctype.h>
#include <errno.h>
#include <math.h>
#ifndef _WIN32
#include <pthread.h>
#include <unistd.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#ifdef _WIN32
void win32_log_drain(int ms);  /* src/runtime/win32.c: the log file's drain */
#endif

#define FN(n) static void s_##n(g32 *c)
#define A0 R(0)
#define A1 R(1)
#define A2 R(2)
#define A3 R(3)

/* ------------------------------------------------------------------ data objects */
#define BIONIC_FILE_SIZE 84u
static gaddr g_sF, g_stack_guard, g_toupper_ptr;

gaddr g32_import_data(const char *name) {
    if (!strcmp(name, "__sF")) {
        if (!g_sF) g_sF = g_data_alloc(3 * BIONIC_FILE_SIZE, 8);
        return g_sF;
    }
    if (!strcmp(name, "__stack_chk_guard")) {
        if (!g_stack_guard) { g_stack_guard = g_data_alloc(4, 4); gst32(g_stack_guard, 0x5a17c0deu); }
        return g_stack_guard;
    }
    if (!strcmp(name, "_toupper_tab_")) {  /* const short *_toupper_tab_: 1 + 256 entries, [0] = EOF */
        if (!g_toupper_ptr) {
            gaddr tab = g_data_alloc(257 * 2, 4);
            gst16(tab, 0xffff);
            for (int i = 0; i < 256; i++) gst16(tab + 2 + 2 * i, (uint32_t)(i >= 'a' && i <= 'z' ? i - 32 : i));
            g_toupper_ptr = g_data_alloc(4, 4);
            gst32(g_toupper_ptr, tab);
        }
        return g_toupper_ptr;
    }
    return g32_sl_data(name);
}

/* ------------------------------------------------------------------ memory */
FN(malloc) { __atomic_fetch_add(&g32_alloc_bytes, A0, __ATOMIC_RELAXED); g32_ret(c, guest_alloc(g_malloc(A0))); }
FN(calloc) { __atomic_fetch_add(&g32_alloc_bytes, (uint64_t)A0 * A1, __ATOMIC_RELAXED); g32_ret(c, guest_alloc(g_calloc(A0, A1))); }
/* freed.c: no host table keeps an address inside a freed (or moved) block; as 1.2.0 (imports_libc.c) */
static void guest_free(gaddr p) { if (p) rt_guest_freed(p, g_block_size(p), G2H(p)); g_free(p); }
FN(realloc) {
    gaddr old = A0, q;
    uint32_t n = old ? g_block_size(old) : 0;
    if (old && (A1 > n || !A1)) rt_guest_freed(old, n, G2H(old));  /* g_realloc moves (or frees) exactly then; told before it is freed */
    q = g_realloc(old, A1);
    g32_ret(c, guest_alloc(q));
}
FN(free) { guest_free(A0); }
FN(_Znwj) { __atomic_fetch_add(&g32_alloc_bytes, A0, __ATOMIC_RELAXED); g32_ret(c, guest_alloc(g_malloc(A0))); }
FN(_ZdlPv) { guest_free(A0); }
FN(memcpy) { memcpy(G2H(A0), G2H(A1), A2); g32_ret(c, A0); }
FN(memmove_) { memmove(G2H(A0), G2H(A1), A2); g32_ret(c, A0); }
FN(memset) { memset(G2H(A0), (int)A1, A2); g32_ret(c, A0); }
FN(memcmp) { g32_ret(c, (uint32_t)memcmp(G2H(A0), G2H(A1), A2)); }
FN(memchr) { void *p = memchr(G2H(A0), (int)A1, A2); g32_ret(c, p ? H2G(p) : 0); }
FN(aeabi_memcpy) { memcpy(G2H(A0), G2H(A1), A2); }
FN(aeabi_memmove) { memmove(G2H(A0), G2H(A1), A2); }
FN(aeabi_memset) { memset(G2H(A0), (int)A2, A1); }  /* (dest, n, c) */
uint64_t g32_clr_bytes, g32_alloc_bytes, g32_read_bytes;  /* FFD113_SLOW hitch log: bytes cleared / allocated (relaxed adds) */
FN(aeabi_memclr) { __atomic_fetch_add(&g32_clr_bytes, A1, __ATOMIC_RELAXED); memset(G2H(A0), 0, A1); }

/* ------------------------------------------------------------------ strings */
FN(strlen) { g32_ret(c, (uint32_t)strlen(gstr(A0))); }
FN(strcmp) { g32_ret(c, (uint32_t)strcmp(gstr(A0), gstr(A1))); }
FN(strncmp) { g32_ret(c, (uint32_t)strncmp(gstr(A0), gstr(A1), A2)); }
FN(strcpy) { strcpy(G2H(A0), gstr(A1)); g32_ret(c, A0); }
FN(strcat) { strcat(G2H(A0), gstr(A1)); g32_ret(c, A0); }
FN(strchr) { const char *p = strchr(gstr(A0), (int)A1); g32_ret(c, p ? H2G(p) : 0); }
FN(strstr) { const char *p = strstr(gstr(A0), gstr(A1)); g32_ret(c, p ? H2G(p) : 0); }

/* printf-style formatting with 32-bit guest arguments */
int g32_format(char *out, size_t n, const char *fmt, g32va *v) {
    size_t o = 0;
    char spec[64], tmp[512];
    for (const char *p = fmt; *p;) {
        if (*p != '%') { if (o + 1 < n) out[o++] = *p; p++; continue; }
        const char *s = p++;
        if (*p == '%') { if (o + 1 < n) out[o++] = '%'; p++; continue; }
        int k = 0;
        spec[k++] = '%';
        while (*p && k < 24 && strchr("-+ #0", *p)) spec[k++] = *p++;  /* (strchr finds the end of the string too: a format ending in % ran on; Fable F2) */
        if (*p == '*') { k += snprintf(spec + k, sizeof spec - k, "%d", (int)g32va_u32(v)); p++; }
        else while (*p >= '0' && *p <= '9') { if (k < 34) spec[k++] = *p; p++; }
        if (*p == '.') {
            spec[k++] = *p++;
            if (*p == '*') { k += snprintf(spec + k, sizeof spec - k, "%d", (int)g32va_u32(v)); p++; }
            else while (*p >= '0' && *p <= '9') { if (k < 46) spec[k++] = *p; p++; }
        }
        int ll = 0;
        while (*p && strchr("hlLqjzt", *p)) { if (*p == 'l' && p[1] == 'l') { ll = 1; p++; } else if (*p == 'L' || *p == 'q' || *p == 'j') ll = 1; p++; }
        char conv = *p ? *p++ : 0;
        int w = 0;
        switch (conv) {
        case 'd': case 'i':
            if (ll) { spec[k++] = 'l'; spec[k++] = 'l'; spec[k++] = 'd'; spec[k] = 0; w = snprintf(tmp, sizeof tmp, spec, (long long)g32va_u64(v)); }
            else { spec[k++] = 'd'; spec[k] = 0; w = snprintf(tmp, sizeof tmp, spec, (int)g32va_u32(v)); }
            break;
        case 'u': case 'x': case 'X': case 'o':
            if (ll) { spec[k++] = 'l'; spec[k++] = 'l'; spec[k++] = conv; spec[k] = 0; w = snprintf(tmp, sizeof tmp, spec, (unsigned long long)g32va_u64(v)); }
            else { spec[k++] = conv; spec[k] = 0; w = snprintf(tmp, sizeof tmp, spec, (unsigned)g32va_u32(v)); }
            break;
        case 'c': spec[k++] = 'c'; spec[k] = 0; w = snprintf(tmp, sizeof tmp, spec, (int)g32va_u32(v)); break;
        case 'p': w = snprintf(tmp, sizeof tmp, "0x%x", g32va_u32(v)); break;
        case 's': {
            gaddr a = g32va_u32(v);
            spec[k++] = 's'; spec[k] = 0;
            w = snprintf(tmp, sizeof tmp, spec, a ? gstr(a) : "(null)");
            break;
        }
        case 'f': case 'F': case 'e': case 'E': case 'g': case 'G': case 'a': case 'A':
            spec[k++] = conv; spec[k] = 0; w = snprintf(tmp, sizeof tmp, spec, g32va_double(v)); break;
        case 'n': g32va_u32(v); break;
        default: w = snprintf(tmp, sizeof tmp, "%.*s", (int)(p - s), s); break;
        }
        if (w > (int)sizeof tmp - 1) w = (int)sizeof tmp - 1;
        for (int i = 0; i < w; i++) if (o + 1 < n) out[o++] = tmp[i];
    }
    if (n) out[o < n ? o : n - 1] = 0;
    return (int)o;
}
static char *fmt_buf(void) { static __thread char b[65536]; return b; }
FN(sprintf) {
    g32va v; g32va_regs(&v, c, 2);
    char *b = fmt_buf();
    int n = g32_format(b, 65536, gstr(A1), &v);
    memcpy(G2H(A0), b, (size_t)n + 1);
    g32_ret(c, (uint32_t)n);
}
FN(vsprintf) {
    g32va v; g32va_list(&v, A2);
    char *b = fmt_buf();
    int n = g32_format(b, 65536, gstr(A1), &v);
    memcpy(G2H(A0), b, (size_t)n + 1);
    g32_ret(c, (uint32_t)n);
}

/* ------------------------------------------------------------------ stdio: guest FILE* = a guest block; table to host FILE* */
#define NFILES 64
static FILE *g_files[NFILES];
static gaddr g_file_g[NFILES];
static uint8_t g_file_obb[NFILES];  /* 1 = the game's main.obb: Dimensional Shuffle (runtime/overlay.h) */
static pthread_mutex_t g_file_lock = PTHREAD_MUTEX_INITIALIZER;
static FILE *host_file(gaddr f) {
    if (g_sF && f >= g_sF && f < g_sF + 3 * BIONIC_FILE_SIZE) {
        uint32_t i = (f - g_sF) / BIONIC_FILE_SIZE;
        return i == 0 ? stdin : i == 1 ? stdout : stderr;
    }
    for (int i = 0; i < NFILES; i++) if (g_file_g[i] == f && g_files[i]) return g_files[i];
    g32_fatal("unknown guest FILE* %#x", f);
}
static int is_obb(const char *path) {  /* by name: the engine puts folder and name together itself */
    const char *a = path, *b = edge_obb();
    for (const char *p = path; *p; p++) if (*p == '/' || *p == '\\') a = p + 1;
    for (const char *p = b; *p; p++) if (*p == '/' || *p == '\\') b = p + 1;
    return *b && !strcmp(a, b);
}
FN(fopen) {
    const char *path = gstr(A0), *mode = gstr(A1);
    const int obb = is_obb(path) && mode[0] == 'r' && !strchr(mode, '+');
    char real[1400];
    FILE *f = obb ? obbfile_open(saves_real_path(path, real, sizeof real)) : saves_fopen(path, mode);  /* writes go through a temporary file (src/runtime/saves.c) */
    g32_log("[io] fopen(\"%s\", \"%s\") -> %s\n", path, mode, f ? "ok" : "fail");
    if (!f) { g32_ret(c, 0); return; }
    pthread_mutex_lock(&g_file_lock);
    int i = 0;
    while (i < NFILES && g_files[i]) i++;
    if (i == NFILES) g32_fatal("too many open files");
    if (!g_file_g[i]) g_file_g[i] = g_data_alloc(BIONIC_FILE_SIZE, 8);
    g_files[i] = f;
    g_file_obb[i] = (uint8_t)obb;
    pthread_mutex_unlock(&g_file_lock);
    g32_ret(c, g_file_g[i]);
}
FN(fclose) {
    FILE *f = host_file(A0);
    pthread_mutex_lock(&g_file_lock);
    int obb = 0;
    for (int i = 0; i < NFILES; i++) if (g_files[i] == f) { obb = g_file_obb[i]; g_files[i] = NULL; }
    pthread_mutex_unlock(&g_file_lock);
    int rc;
    if (obb) rc = obbfile_close(f);
    else if (!saves_fclose(f, &rc)) rc = fclose(f);
    g32_ret(c, (uint32_t)rc);
}
FN(fread) {
    FILE *f = host_file(A3);
    int64_t at = -1;
    if (ov_digest()) for (int i = 0; i < NFILES; i++) if (g_files[i] == f && g_file_obb[i]) at = ftell(f);
    size_t n = fread(G2H(A0), A1, A2, f);
    if (at >= 0) ov_apply(at, G2H(A0), n * A1);  /* (whole items only: the game reads single bytes or whole blocks) */
    __atomic_fetch_add(&g32_read_bytes, (uint64_t)n * A1, __ATOMIC_RELAXED);
    g32_ret(c, (uint32_t)n);
}
FN(fwrite) { g32_ret(c, (uint32_t)fwrite(G2H(A0), A1, A2, host_file(A3))); }
FN(fseek) { g32_ret(c, (uint32_t)fseek(host_file(A0), (long)(int32_t)A1, (int)A2)); }
FN(ftell) { g32_ret(c, (uint32_t)ftell(host_file(A0))); }
FN(fgetpos) { long p = ftell(host_file(A0)); gst32(A1, (uint32_t)p); g32_ret(c, p < 0 ? 0xffffffffu : 0); }
FN(fputs) { g32_ret(c, (uint32_t)fputs(gstr(A0), host_file(A1))); }
FN(fputc) { g32_ret(c, (uint32_t)fputc((int)A0, host_file(A1))); }

/* ------------------------------------------------------------------ math (soft-float) */
#define D(i) g32_argd(c, i)
#define F(i) g32_argf(c, i)
/* TEST FFD_LIBM_LOG=first:last (fixed-clock frames): every guest call into the host's libm, exact (hex) argument and result, to diff
 * the hosts' libms (Apple's, glibc, the Windows CRT) against each other */
static void libm_log(const char *fn, double a, double b, double r) {
    static int lo = -1, hi = -1;
    if (lo == -1) { const char *e = test_getenv("FFD_LIBM_LOG"); lo = -2; if (e && sscanf(e, "%d:%d", &lo, &hi) != 2) lo = -2; }
    if (lo >= 0 && (int)g32_clock_frame >= lo && (int)g32_clock_frame <= hi) g32_log("libm: %d %s(%a, %a) = %a\n", (int)g32_clock_frame, fn, a, b, r);
}
/* TEST FFD_LIBM_REPLAY=<file> (B100 T0, LIBM-PLAN.md section 4): answer each guest libm call whose (name, arguments) the file lists with
 * the file's result, bit for bit, and fall back to the host libm for anything else. The file is FFD_LIBM_LOG output from another host
 * ("name(a, b) = r" in hex, an optional leading frame number), so a Mac run can take the Windows CRT's answers: if a host difference goes
 * away with it, libm is its cause. Hits and misses go to the log (every miss up to 40, a count every 600 frames). */
static const char *const k_libm_names[] = {"sin", "cos", "tan", "acos", "atan", "atan2", "exp", "log", "pow"};
#define LIBM_RP_N 16384  /* open addressing, power of two; the 0-1700 route has ~2600 distinct calls */
static struct { uint64_t a, b, r; int fn; } *g_rp;
static int g_rp_on = -1;
static uint64_t g_rp_hit, g_rp_miss;
static uint64_t d_bits(double d) { uint64_t u; memcpy(&u, &d, 8); return u; }
static int libm_fn_id(const char *n, size_t len) {
    for (int i = 0; i < (int)(sizeof k_libm_names / sizeof k_libm_names[0]); i++) if (strlen(k_libm_names[i]) == len && !memcmp(k_libm_names[i], n, len)) return i;
    return -1;
}
static uint32_t rp_slot(int fn, uint64_t a, uint64_t b) {
    uint64_t h = 1469598103934665603ull ^ (uint64_t)fn;
    h = (h ^ a) * 1099511628211ull; h = (h ^ (h >> 29)) * 0xbf58476d1ce4e5b9ull; h = (h ^ b) * 1099511628211ull; h ^= h >> 31;
    return (uint32_t)h & (LIBM_RP_N - 1);
}
static void libm_replay_load(void) {
    g_rp_on = 0;
    const char *path = test_getenv("FFD_LIBM_REPLAY");
    if (!path || !*path) return;
    FILE *f = fopen(path, "r");
    if (!f) { g32_log("libm replay: cannot open %s\n", path); return; }
    g_rp = calloc(LIBM_RP_N, sizeof *g_rp);
    if (!g_rp) { fclose(f); return; }
    for (int i = 0; i < LIBM_RP_N; i++) g_rp[i].fn = -1;
    char line[512]; int n = 0, bad = 0, dup = 0;
    while (fgets(line, sizeof line, f)) {
        char *p = line;
        if (!strncmp(p, "libm: ", 6)) p += 6;
        while (isdigit((unsigned char)*p) || *p == ' ') p++;  /* the frame number of an FFD_LIBM_LOG line */
        char *q = strchr(p, '(');
        int fn = q ? libm_fn_id(p, (size_t)(q - p)) : -1;
        if (fn < 0) { if (*p && *p != '\n') bad++; continue; }
        char *e; double a = strtod(q + 1, &e);
        if (*e != ',') { bad++; continue; }
        double b = strtod(e + 1, &e);
        char *eq = strstr(e, "= ");
        if (!eq) { bad++; continue; }
        double r = strtod(eq + 2, &e);
        uint64_t ab = d_bits(a), bb = d_bits(b), rb = d_bits(r);
        uint32_t k = rp_slot(fn, ab, bb);
        while (g_rp[k].fn >= 0 && !(g_rp[k].fn == fn && g_rp[k].a == ab && g_rp[k].b == bb)) k = (k + 1) & (LIBM_RP_N - 1);
        if (g_rp[k].fn >= 0) { dup++; continue; }
        if (n >= LIBM_RP_N * 3 / 4) { bad++; continue; }  /* full enough: the rest is not loaded (counted as bad) */
        g_rp[k].fn = fn; g_rp[k].a = ab; g_rp[k].b = bb; g_rp[k].r = rb; n++;
    }
    fclose(f);
    g_rp_on = 1;
    g32_log("libm replay: %d calls from %s (%d duplicate, %d unreadable lines)\n", n, path, dup, bad);
}
static int libm_replay(const char *name, double a, double b, double *r) {
    if (g_rp_on < 0) libm_replay_load();
    if (!g_rp_on) return 0;
    int fn = libm_fn_id(name, strlen(name));
    uint64_t ab = d_bits(a), bb = d_bits(b);
    uint32_t k = rp_slot(fn, ab, bb);
    while (g_rp[k].fn >= 0 && !(g_rp[k].fn == fn && g_rp[k].a == ab && g_rp[k].b == bb)) k = (k + 1) & (LIBM_RP_N - 1);
    int hit = g_rp[k].fn >= 0;
    static int last = -1;
    if (hit) { g_rp_hit++; memcpy(r, &g_rp[k].r, 8); }
    else if (++g_rp_miss <= 40) g32_log("libm replay: miss %d %s(%a, %a)\n", (int)g32_clock_frame, name, a, b);
    if ((int)g32_clock_frame / 600 != last) {
        last = (int)g32_clock_frame / 600;
        g32_log("libm replay: frame %d, hits %llu, misses %llu\n", (int)g32_clock_frame, (unsigned long long)g_rp_hit, (unsigned long long)g_rp_miss);
    }
    return hit;
}
#define LIBM1(n) FN(n) { double a = D(0), r; if (!libm_replay(#n, a, 0, &r)) r = n(a); libm_log(#n, a, 0, r); g32_retd(c, r); }
#define LIBM2(n) FN(n) { double a = D(0), b = D(2), r; if (!libm_replay(#n, a, b, &r)) r = n(a, b); libm_log(#n, a, b, r); g32_retd(c, r); }
LIBM1(sin) LIBM1(cos) LIBM1(tan) LIBM1(acos) LIBM1(atan) LIBM2(atan2) LIBM1(exp) LIBM1(log) LIBM2(pow)
FN(floor) { g32_retd(c, floor(D(0))); }
FN(ceil) { g32_retd(c, ceil(D(0))); }
FN(sqrt) { g32_retd(c, sqrt(D(0))); }
FN(rint) { g32_retd(c, rint(D(0))); }
FN(ldexp) { g32_retd(c, ldexp(D(0), (int)A2)); }
FN(ceilf) { g32_retf(c, ceilf(F(0))); }
FN(rintf) { g32_retf(c, rintf(F(0))); }
FN(sqrtf) { g32_retf(c, sqrtf(F(0))); }
uint64_t g32_rand_calls;  /* lrand48 calls so far (FFD113_HOOKS=probe log lines) */
uint64_t rt_rand_calls(void) { return g32_rand_calls; }  /* savedpics.c (as imports_libc.c) */
#ifdef _WIN32
/* The CRT has no drand48 family: the POSIX 48-bit LCG (a = 0x5DEECE66D, c = 0xB) with glibc/bionic/macOS's state rules, so the
 * game's random numbers are the same sequence on every host (the route hashes depend on them). */
static uint64_t g_rand48 = 0x1234ABCD330Eull;
static long lrand48(void) { g_rand48 = (g_rand48 * 0x5DEECE66Dull + 0xB) & 0xFFFFFFFFFFFFull; return (long)(g_rand48 >> 17); }
static void srand48(long seed) { g_rand48 = ((uint64_t)(uint32_t)seed << 16) | 0x330E; }
#endif
FN(lrand48) { g32_rand_calls++; g32_ret(c, (uint32_t)lrand48()); }
FN(srand48) { srand48((long)(int32_t)A0); }

/* ------------------------------------------------------------------ time */
/* fixed clock (FFD113_FIXED_CLOCK=1, proto hosts): every clock the game reads = 1000 s + frames * 1/60 s, so routes repeat
 * and can run unpaced; the host advances g32_clock_frame once per render() */
int g32_fixed;
volatile uint64_t g32_clock_frame;
FN(clock_gettime) {
    struct timespec ts;
    int r = 0;
    if (g32_fixed) {
        uint64_t ns = 1000000000000ull + rt_test_fixed_game_ns(g32_clock_frame);  /* TEST FFD_TEST_FIXED_HZ (ff.c); / 60 as before without it */
        ts.tv_sec = (time_t)(ns / 1000000000ull);
        ts.tv_nsec = (long)(ns % 1000000000ull);
    } else r = clock_gettime(A0 == 0 ? CLOCK_REALTIME : CLOCK_MONOTONIC, &ts);
    int64_t ff = rt_ff_offset_ns();  /* fast-forward (src/runtime/ff.c); 0 unless it was ever used */
    int quant = !g32_fixed && A0 == 0;  /* v0.5.0 even pacing: the step gate's clock in 33.333 ms cells (ff.c) */
    if (ff || quant) {
        int64_t ns = (int64_t)ts.tv_sec * 1000000000ll + ts.tv_nsec + ff;
        if (quant) ns = rt_clock_quantise(ns);
        ts.tv_sec = (time_t)(ns / 1000000000ll);
        ts.tv_nsec = (long)(ns % 1000000000ll);
    }
    gst32(A1, (uint32_t)ts.tv_sec);
    gst32(A1 + 4, (uint32_t)ts.tv_nsec);
    g32_ret(c, (uint32_t)r);
}
/* Lockstep guest threads under the fixed clock: a guest thread runs only between render() calls. Its usleep(us) sleeps
 * until frame + max(1, us / 16667) (rounded up); the host's g32_frame_sync() advances the frame, wakes the threads that are
 * due and waits until each has gone back to sleep (or ended) before render() runs. A new thread first waits for the next
 * frame. So the game thread and its helper (the vorbis decoder RunThread) interleave the same way on every run. */
typedef struct { int used, running; uint64_t wake; } tsched;
#define NSCHED 32
static tsched g_sched[NSCHED];
static pthread_mutex_t g_sched_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_sched_wake = PTHREAD_COND_INITIALIZER, g_sched_idle = PTHREAD_COND_INITIALIZER;
static __thread int t_sched = -1;
static void sched_sleep_until(uint64_t wake) {  /* g_sched_lock held */
    tsched *t = &g_sched[t_sched];
    t->wake = wake;
    t->running = 0;
    pthread_cond_broadcast(&g_sched_idle);
    while (!t->running) pthread_cond_wait(&g_sched_wake, &g_sched_lock);
}
void g32_frame_sync(void) {
    pthread_mutex_lock(&g_sched_lock);
    g32_clock_frame++;
    for (int i = 0; i < NSCHED; i++)
        if (g_sched[i].used && !g_sched[i].running && g_sched[i].wake <= g32_clock_frame) g_sched[i].running = 1;
    pthread_cond_broadcast(&g_sched_wake);
    for (;;) {
        int busy = 0;
        for (int i = 0; i < NSCHED; i++) busy |= g_sched[i].used && g_sched[i].running;
        if (!busy) break;
        pthread_cond_wait(&g_sched_idle, &g_sched_lock);
    }
    pthread_mutex_unlock(&g_sched_lock);
}
FN(usleep) {
    if (g32_fixed && t_sched >= 0) {
        uint64_t frames = ((uint64_t)A0 + 16666) / 16667;
        pthread_mutex_lock(&g_sched_lock);
        sched_sleep_until(g32_clock_frame + (frames ? frames : 1));
        pthread_mutex_unlock(&g_sched_lock);
    } else usleep(A0);
    g32_ret(c, 0);
}

/* ------------------------------------------------------------------ process, C++ runtime */
FN(abort) { (void)c; g32_fatal("guest abort()"); }
/* guest exit(): flush and _exit, as rt_error_exit; exit() would run the host's static destructors under the running game (the upscaler's
 * std::thread among them) (Fable review 3.8) */
FN(exit) {
    saves_idle(5000);
    g32_log("guest exit(%d)\n", (int)A0); fflush(NULL);
#ifdef _WIN32
    win32_log_drain(1000);  /* the log file gets this line before the process ends (Fable A4) */
#endif
    _exit((int)A0);
}
FN(raise) { g32_fatal("guest raise(%d)", (int)A0); }
FN(__stack_chk_fail) { g32_fatal("guest stack protector failure (lr %#x)", R(14)); }
FN(__cxa_pure_virtual) { g32_fatal("pure virtual call (lr %#x)", R(14)); }
FN(__cxa_atexit) { g32_ret(c, 0); }
FN(__cxa_finalize) { (void)c; }
/* ARM EABI static-init guard: bit 0 of the first word = done; byte 1 = an initialisation is running (as libstdc++). A second thread that
 * finds one running waits for it, instead of also being told to construct the object (Fable review 3.7) */
static pthread_mutex_t g_guard_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_guard_cv = PTHREAD_COND_INITIALIZER;
FN(__cxa_guard_acquire) {
    pthread_mutex_lock(&g_guard_lock);
    while (!(gld32(A0) & 1) && gld8(A0 + 1)) pthread_cond_wait(&g_guard_cv, &g_guard_lock);
    int need = !(gld32(A0) & 1);
    if (need) gst8(A0 + 1, 1);
    pthread_mutex_unlock(&g_guard_lock);
    g32_ret(c, (uint32_t)need);
}
FN(__cxa_guard_release) {
    pthread_mutex_lock(&g_guard_lock);
    gst32(A0, 1);  /* done; byte 1 cleared with it */
    pthread_cond_broadcast(&g_guard_cv);
    pthread_mutex_unlock(&g_guard_lock);
}
FN(__gnu_Unwind_Find_exidx) { g32_ret(c, 0); }
static __thread gaddr t_errno;
FN(__errno) { if (!t_errno) t_errno = g_data_alloc(4, 4); g32_ret(c, t_errno); }

/* qsort with a guest comparator, in place in guest memory (the comparator only ever sees addresses inside the array:
 * macOS qsort compares against copies in host buffers). Median-of-three quicksort, insertion sort below 8 elements;
 * the order of equal elements may differ from bionic's BSD qsort. */
static void gswap(uint8_t *a, uint8_t *b, uint32_t sz) {
    if (a == b) return;
    for (uint32_t i = 0; i < sz; i++) { uint8_t t = a[i]; a[i] = b[i]; b[i] = t; }
}
static int gcmp(g32 *c, gaddr cmp, uint8_t *a, uint8_t *b) {
    uint32_t args[2] = {H2G(a), H2G(b)};
    return (int)(uint32_t)g32_call(c, cmp, 2, args);
}
static void gqsort(g32 *c, gaddr cmp, uint8_t *base, uint32_t n, uint32_t sz) {
    while (n > 7) {
        uint8_t *lo = base, *mid = base + (size_t)(n / 2) * sz, *hi = base + (size_t)(n - 1) * sz;
        if (gcmp(c, cmp, mid, lo) < 0) gswap(mid, lo, sz);
        if (gcmp(c, cmp, hi, mid) < 0) { gswap(hi, mid, sz); if (gcmp(c, cmp, mid, lo) < 0) gswap(mid, lo, sz); }
        gswap(base, mid, sz);  /* pivot at base */
        uint8_t *i = base + sz, *j = hi;
        for (;;) {
            while (i <= j && gcmp(c, cmp, i, base) < 0) i += sz;
            while (i <= j && gcmp(c, cmp, j, base) > 0) j -= sz;
            if (i >= j) break;
            gswap(i, j, sz);
            i += sz;
            j -= sz;
        }
        gswap(base, j, sz);
        uint32_t left = (uint32_t)((j - base) / sz), right = n - left - 1;
        if (left < right) { gqsort(c, cmp, base, left, sz); base = j + sz; n = right; }  /* recurse on the smaller side */
        else { gqsort(c, cmp, j + sz, right, sz); n = left; }
    }
    for (uint32_t k = 1; k < n; k++)
        for (uint8_t *p = base + (size_t)k * sz; p > base && gcmp(c, cmp, p - sz, p) > 0; p -= sz) gswap(p - sz, p, sz);
}
FN(qsort) { gqsort(c, A3, G2H(A0), A1, A2); }

/* ------------------------------------------------------------------ pthread */
/* A slot is free again once its thread is joined; its CPU (the JIT and its code cache, the 1 MB guest stack) stays with the slot and the
 * next thread started in it reuses it (M + B 12-19: the game starts and joins its sound update thread, RunThread, at every resume; a new
 * CPU each time grew memory by a code cache per F1 close and ended in "too many guest threads" after ~30). Bionic reuses thread ids too. */
typedef struct { gaddr start, arg; uint64_t ret; pthread_t th; int sched, used; g32 *cpu; uint32_t sp0; } gthread;
#define NTHREADS 32
static gthread g_threads[NTHREADS];
static int g_nthreads;  /* slots ever used (high-water) */
static pthread_mutex_t g_thr_lock = PTHREAD_MUTEX_INITIALIZER;
static void *thread_main(void *p) {
    anycore();
    gthread *t = p;
    g32 *c = t->cpu;
    if (!c) { c = t->cpu = g32_thread_new(1u << 20); t->sp0 = c->r[13]; }
    else { g32_thread_adopt(c); c->r[13] = t->sp0; c->depth = 0; }
    uint32_t a[1] = {t->arg};
    if (g32_fixed) {  /* lockstep: start at the next frame boundary */
        t_sched = t->sched;
        pthread_mutex_lock(&g_sched_lock);
        while (!g_sched[t_sched].running) pthread_cond_wait(&g_sched_wake, &g_sched_lock);
        pthread_mutex_unlock(&g_sched_lock);
    }
    t->ret = g32_call(c, t->start, 1, a);
    if (g32_fixed) {
        pthread_mutex_lock(&g_sched_lock);
        g_sched[t_sched].used = g_sched[t_sched].running = 0;
        pthread_cond_broadcast(&g_sched_idle);
        pthread_mutex_unlock(&g_sched_lock);
    }
    return NULL;
}
FN(pthread_create) {
    pthread_mutex_lock(&g_thr_lock);
    int i = 0;
    while (i < NTHREADS && g_threads[i].used) i++;
    if (i == NTHREADS) g32_fatal("too many guest threads");
    gthread *t = &g_threads[i];
    t->used = 1;
    if (i + 1 > g_nthreads) g_nthreads = i + 1;
    pthread_mutex_unlock(&g_thr_lock);
    t->start = A2;
    t->arg = A3;
    g32_log("[thread] pthread_create start %#x arg %#x, slot %d%s\n", A2 - G_IMAGE_BASE, A3, i, t->cpu ? " (its CPU reused)" : "");
    if (g32_fixed) {
        pthread_mutex_lock(&g_sched_lock);
        int k = 0;
        while (k < NSCHED && g_sched[k].used) k++;
        if (k == NSCHED) g32_fatal("too many lockstep threads");
        g_sched[k] = (tsched){1, 0, g32_clock_frame + 1};
        t->sched = k;
        pthread_mutex_unlock(&g_sched_lock);
    }
    if (pthread_create(&t->th, NULL, thread_main, t)) { t->used = 0; g32_ret(c, EAGAIN); return; }
    gst32(A0, (uint32_t)(t - g_threads) + 1);
    g32_ret(c, 0);
}
FN(pthread_join) {
    uint32_t i = A0 - 1;
    if (i >= (uint32_t)g_nthreads || !g_threads[i].used) { g32_ret(c, ESRCH); return; }
    pthread_join(g_threads[i].th, NULL);
    if (A1) gst32(A1, (uint32_t)g_threads[i].ret);
    pthread_mutex_lock(&g_thr_lock);
    g_threads[i].used = 0;  /* the slot and its CPU are free for the next thread */
    pthread_mutex_unlock(&g_thr_lock);
    g32_ret(c, 0);
}
#define NKEYS 64
static int g_key_used[NKEYS];
static __thread uint32_t t_keyval[NKEYS];
FN(pthread_key_create) {
    for (int i = 1; i < NKEYS; i++)
        if (!g_key_used[i]) { g_key_used[i] = 1; gst32(A0, (uint32_t)i); g32_ret(c, 0); return; }
    g32_ret(c, EAGAIN);
}
FN(pthread_key_delete) { if (A0 < NKEYS) g_key_used[A0] = 0; g32_ret(c, 0); }
FN(pthread_getspecific) { g32_ret(c, A0 < NKEYS ? t_keyval[A0] : 0); }
FN(pthread_setspecific) { if (A0 < NKEYS) t_keyval[A0] = A1; g32_ret(c, 0); }
/* mutexes: one host mutex per guest mutex address (bionic32 pthread_mutex_t is one word; default type) */
#define NMUTEX 256
static gaddr g_mx_addr[NMUTEX];
static pthread_mutex_t g_mx[NMUTEX];
static pthread_mutex_t g_mx_lock = PTHREAD_MUTEX_INITIALIZER;
int g32_thread_count(void) { return g_nthreads; }  /* FFD_JNI_STATS (review 3.2 high-water) */
int g32_mutex_count(void) { int n = 0; for (int i = 0; i < NMUTEX && g_mx_addr[i]; i++) n++; return n; }
static pthread_mutex_t *mutex_of(gaddr a) {
    pthread_mutex_lock(&g_mx_lock);
    int i = 0;
    for (; i < NMUTEX && g_mx_addr[i]; i++) if (g_mx_addr[i] == a) break;
    if (i == NMUTEX) g32_fatal("too many guest mutexes");
    if (!g_mx_addr[i]) {
        pthread_mutexattr_t at;
        pthread_mutexattr_init(&at);
        pthread_mutexattr_settype(&at, PTHREAD_MUTEX_RECURSIVE);  /* bionic's default type just deadlocks on relock */
        pthread_mutex_init(&g_mx[i], &at);
        g_mx_addr[i] = a;
    }
    pthread_mutex_unlock(&g_mx_lock);
    return &g_mx[i];
}
FN(pthread_mutex_lock) { pthread_mutex_lock(mutex_of(A0)); g32_ret(c, 0); }
FN(pthread_mutex_unlock) { pthread_mutex_unlock(mutex_of(A0)); g32_ret(c, 0); }

#define I(n) {#n, s_##n}
const g32_import g32_imports_libc[] = {
    I(malloc), I(calloc), I(realloc), I(free), I(_Znwj), {"_Znaj", s__Znwj}, I(_ZdlPv), {"_ZdaPv", s__ZdlPv},
    I(memcpy), {"memmove", s_memmove_}, I(memset), I(memcmp), I(memchr),
    {"__aeabi_memcpy", s_aeabi_memcpy}, {"__aeabi_memcpy4", s_aeabi_memcpy}, {"__aeabi_memcpy8", s_aeabi_memcpy},
    {"__aeabi_memmove", s_aeabi_memmove}, {"__aeabi_memmove4", s_aeabi_memmove}, {"__aeabi_memmove8", s_aeabi_memmove},
    {"__aeabi_memset", s_aeabi_memset}, {"__aeabi_memset4", s_aeabi_memset}, {"__aeabi_memset8", s_aeabi_memset},
    {"__aeabi_memclr", s_aeabi_memclr}, {"__aeabi_memclr4", s_aeabi_memclr}, {"__aeabi_memclr8", s_aeabi_memclr},
    I(strlen), I(strcmp), I(strncmp), I(strcpy), I(strcat), I(strchr), I(strstr), I(sprintf), I(vsprintf),
    I(fopen), I(fclose), I(fread), I(fwrite), I(fseek), I(ftell), I(fgetpos), I(fputs), I(fputc),
    I(sin), I(cos), I(tan), I(acos), I(atan), I(atan2), I(exp), I(log), I(pow), I(floor), I(ceil), I(sqrt), I(rint), I(ldexp),
    I(ceilf), I(rintf), I(sqrtf), I(lrand48), I(srand48), I(clock_gettime), I(usleep),
    I(abort), I(exit), I(raise), I(__stack_chk_fail), I(__cxa_pure_virtual), I(__cxa_atexit), I(__cxa_finalize),
    I(__cxa_guard_acquire), I(__cxa_guard_release), I(__gnu_Unwind_Find_exidx), I(__errno), I(qsort),
    I(pthread_create), I(pthread_join), I(pthread_key_create), I(pthread_key_delete), I(pthread_getspecific),
    I(pthread_setspecific), I(pthread_mutex_lock), I(pthread_mutex_unlock),
    {NULL, NULL}};
