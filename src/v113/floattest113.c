/* TEST FFD113_FLOAT_TEST=N: the game's own software float routines (libgcc's, inside the 1.1.3 library) against their translation into real
 * float instructions (cpu.cpp), N million random pairs a routine (default 4), then the program ends: exit code 0 = nothing unexpected.
 * One command on every platform: start the game as usual with this variable set; it runs before the game starts.
 *
 * Every case runs through the original routine (translation off) and through the translated one, and also through this machine's own float
 * arithmetic, which is correctly rounded. The differences are counted in three sorts:
 *   NaN      both results are a NaN with different unused bits. No code can tell them apart by comparing.
 *   tiny     an operand or a result lies below 2^-126 and is not zero. The original rounds loosely there (found 12-26 with the matrix functions).
 *   OTHER    anything else: this must be 0.
 * How a routine is reached makes no difference for the result and must not: directly, through its PLT entry, through a linker's bridge. */
#include "floattest113.h"
#include "proto_game.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "testhooks.h"

#if FFD_TEST_HOOKS
int g32_float_native(int on);  /* cpu.cpp: the translation for new blocks on / off, this thread's blocks thrown away; returns the old mode */

typedef enum { T_ADD, T_SUB, T_RSUB, T_MUL, T_DIV, T_EQ, T_LT, T_LE, T_GE, T_GT, T_I2F, T_UI2F, T_F2IZ, T_F2UIZ } op_t;
static const struct { const char *sym; op_t op; int args; } k_fn[] = {
    {"__aeabi_fadd", T_ADD, 2}, {"__aeabi_fsub", T_SUB, 2}, {"__aeabi_frsub", T_RSUB, 2}, {"__aeabi_fmul", T_MUL, 2}, {"__aeabi_fdiv", T_DIV, 2},
    {"__aeabi_fcmpeq", T_EQ, 2}, {"__aeabi_fcmplt", T_LT, 2}, {"__aeabi_fcmple", T_LE, 2}, {"__aeabi_fcmpge", T_GE, 2}, {"__aeabi_fcmpgt", T_GT, 2},
    {"__aeabi_i2f", T_I2F, 1}, {"__aeabi_ui2f", T_UI2F, 1}, {"__aeabi_f2iz", T_F2IZ, 1}, {"__aeabi_f2uiz", T_F2UIZ, 1},
};
enum { NFN = sizeof k_fn / sizeof k_fn[0], N = 65536 };

static float fl(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static uint32_t bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static int is_nan(uint32_t u) { return (u & 0x7fffffffu) > 0x7f800000u; }
static int is_tiny(uint32_t u) { u &= 0x7fffffffu; return u && u < 0x00800000u; }
static int gives_float(op_t o) { return o <= T_DIV || o == T_I2F || o == T_UI2F; }
static int takes_float(op_t o) { return o != T_I2F && o != T_UI2F; }

static uint32_t correct(op_t o, uint32_t ua, uint32_t ub) {
    volatile float a = fl(ua), b = fl(ub), r;  /* (volatile: one rounding a step, whatever the compiler) */
    switch (o) {
    case T_ADD: r = a + b; return bits(r);
    case T_SUB: r = a - b; return bits(r);
    case T_RSUB: r = b - a; return bits(r);
    case T_MUL: r = a * b; return bits(r);
    case T_DIV: r = a / b; return bits(r);
    case T_EQ: return a == b;
    case T_LT: return a < b;
    case T_LE: return a <= b;
    case T_GE: return a >= b;
    case T_GT: return a > b;
    case T_I2F: r = (float)(int32_t)ua; return bits(r);
    case T_UI2F: r = (float)ua; return bits(r);
    case T_F2IZ: return a != a ? 0 : a >= 2147483648.0f ? 0x7fffffffu : a <= -2147483648.0f ? 0x80000000u : (uint32_t)(int32_t)a;
    case T_F2UIZ: return a != a ? 0 : a >= 4294967296.0f ? 0xffffffffu : a <= 0 ? 0 : (uint32_t)a;
    }
    return 0;
}

static uint64_t g_rnd = 0x9e3779b97f4a7c15ull;  /* a fixed start: the same numbers on every machine */
static uint32_t rnd(void) { g_rnd ^= g_rnd << 13; g_rnd ^= g_rnd >> 7; g_rnd ^= g_rnd << 17; return (uint32_t)(g_rnd >> 16); }
static const uint32_t k_edge[] = {
    0x00000000, 0x80000000,                                                                                      /* the zeros */
    0x00000001, 0x80000001, 0x00000002, 0x00000003, 0x003fffff, 0x00400000, 0x00400001, 0x007ffffe, 0x007fffff, 0x807fffff,  /* below 2^-126 */
    0x00800000, 0x80800000, 0x00800001, 0x00ffffff, 0x01000000, 0x01000001, 0x0c000000, 0x0c800000,             /* just above */
    0x33000000, 0x337fffff, 0x33800000, 0x33800001, 0x34000000, 0x34000001, 0xb3800000, 0xb4000000,             /* 2^-25, 2^-24, 2^-23: halves of 1's last place */
    0x3effffff, 0x3f000000, 0x3f000001, 0xbf000000, 0x3f7ffffe, 0x3f7fffff, 0x3f800000, 0x3f800001, 0x3f800002, 0x3f800003, 0xbf800000, 0xbf7fffff,
    0x3fbfffff, 0x3fc00000, 0x3fffffff, 0x40000000, 0xc0000000, 0x40400000, 0x40490fdb, 0x40a00000, 0x40e00000, 0x41200000, 0x3eaaaaab, 0x3dcccccd,
    0x42000000, 0xc2000000, 0x42c00000, 0x3d000000, 0x43a00000, 0x44480000,                                      /* the map code's own constants */
    0x4a800000, 0x4b000000, 0x4b000001, 0x4b7fffff, 0x4b800000, 0x4b800001, 0xcb800000, 0x4c000000,             /* 2^22 .. 2^25 */
    0x4effffff, 0x4f000000, 0xcf000000, 0xcf000001, 0x4f7fffff, 0x4f800000, 0xcf800000, 0x5f000000, 0x5f800000, 0x1f800000, 0x20000000,  /* 2^31, 2^32, and squares at the ends */
    0x7effffff, 0x7f000000, 0x7f7ffffe, 0x7f7fffff, 0xff7fffff, 0x7f800000, 0xff800000,                          /* the largest, infinity */
    0x7f800001, 0x7fa00000, 0x7fbfffff, 0xffa00000, 0x7fc00000, 0x7fc12345, 0xffc00000, 0x7fffffff, 0xffffffff,   /* NaNs with something in them */
};
static const uint32_t k_int[] = {0, 1, 2, 3, 0xffffffff, 0xfffffffe, 0x00ffffff, 0x01000000, 0x01000001, 0x01000002, 0x01000003, 0x01000005, 0x01000006, 0x01000007, 0x02000001, 0x02000002,
    0x02000003, 0x02000006, 0xfeffffff, 0xff000000, 0xff000001, 0x7fffffff, 0x7fffffbf, 0x7fffffc0, 0x7fffffc1, 0x7fffff80, 0x7fffff40, 0x80000000, 0x80000001, 0x80000040, 0x80000041,
    0x80000080, 0x800000c0, 0xffffff7f, 0xffffff80, 0xffffff81, 0x55555555, 0xaaaaaaaa, 0x00800000, 0x00800001, 0x12345678};
enum { NE = sizeof k_edge / sizeof k_edge[0], NI = sizeof k_int / sizeof k_int[0] };

/* the next N operand pairs: first every edge case with every other, then random ones of five kinds */
static int fill(op_t o, long batch, uint32_t *a, uint32_t *b) {
    int n = 0;
    if (batch == 0) {
        if (takes_float(o)) for (int i = 0; i < NE; i++) for (int k = 0; k < NE && n < N; k++) a[n] = k_edge[i], b[n++] = k_edge[k];
        else for (int i = 0; i < NI; i++) a[n] = k_int[i], b[n++] = 0;
        return n;
    }
    for (; n < N; n++) {
        const uint32_t r = rnd(), q = rnd();
        a[n] = r; b[n] = q;                                                                             /* 0: any bits */
        if (!takes_float(o)) { if (n % 3) a[n] = (uint32_t)((int32_t)r >> (q & 31)); continue; }          /* whole numbers of every size */
        switch (n % 5) {
        case 1: { const uint32_t e = (r >> 23 & 255) + q % 55 - 27; b[n] = (rnd() & 0x807fffffu) | (e & 255) << 23; break; }  /* sizes within 27 places: every kind of rounding of a sum */
        case 2: a[n] = bits((float)(int32_t)(r % 4000001 - 2000000) / (float)(1 << q % 13)); b[n] = bits((float)(int32_t)(rnd() % 200001 - 100000) / (float)(1 << rnd() % 13)); break;  /* as the game has them */
        case 3: a[n] = (r & 0xff800000u) | (r & 7) << (q % 21); b[n] = (q & 0xff800000u) | (rnd() & 0xfff) << 11; break;  /* few bits set: exact halves */
        case 4: b[n] = a[n] ^ (q & 0x80000003u); break;                                                    /* neighbours: cancelling and close compares */
        }
        if (o == T_F2IZ || o == T_F2UIZ) if (n & 1) a[n] = (r & 0x807fffffu) | (120 + q % 42) << 23;      /* 2^-7 to 2^34 */
    }
    return n;
}

typedef struct { long cases, nan, tiny, other; int shown; } tally_t;
static void judge(tally_t *t, const char *what, const char *left, const char *right, op_t o, uint32_t a, uint32_t b, uint32_t x, uint32_t y) {
    t->cases++;
    if (x == y) return;
    const int fr = gives_float(o), fa = takes_float(o);
    const int nan = fr && is_nan(x) && is_nan(y), small = (fa && (is_tiny(a) || is_tiny(b))) || (fr && (is_tiny(x) || is_tiny(y)));
    if (nan) t->nan++; else if (small) t->tiny++; else t->other++;
    const int kind = nan ? 1 : small ? 2 : 4;
    if (!(t->shown & kind) || (kind == 4 && t->other <= 8)) {
        t->shown |= kind;
        g32_log("float test:   %s %s: %08x, %08x -> %s %08x, %s %08x\n", what, nan ? "NaN" : small ? "tiny" : "OTHER", a, b, left, x, right, y);
    }
}

/* The loop that calls the routine, in ARM code in guest memory: r0 end, r1 in a, r2 in b, r3 out, [sp] the routine. It also notices a routine
 * that spoils a register it must keep: the pointers live in r4 to r8, and r9 to r11 hold marks that are summed up at the end */
static const uint32_t k_loop[] = {
    0xe92d4ff0,  /* push {r4-r11, lr}           */
    0xe24dd004,  /* sub sp, sp, #4              (8-byte aligned at the call) */
    0xe1a04001,  /* mov r4, r1                  */
    0xe1a05002,  /* mov r5, r2                  */
    0xe1a06003,  /* mov r6, r3                  */
    0xe1a07000,  /* mov r7, r0                  */
    0xe59d8028,  /* ldr r8, [sp, #40]           the routine */
    0xe3a09011,  /* mov r9, #0x11               */
    0xe3a0a022,  /* mov r10, #0x22              */
    0xe3a0b044,  /* mov r11, #0x44              */
    0xe4940004,  /* loop: ldr r0, [r4], #4      */
    0xe4951004,  /* ldr r1, [r5], #4            */
    0xe12fff38,  /* blx r8                      */
    0xe4860004,  /* str r0, [r6], #4            */
    0xe1540007,  /* cmp r4, r7                  */
    0x1afffff9,  /* bne loop                    */
    0xe089000a,  /* add r0, r9, r10             */
    0xe080000b,  /* add r0, r0, r11             = 0x77 */
    0xe28dd004,  /* add sp, sp, #4              */
    0xe8bd8ff0,  /* pop {r4-r11, pc}            */
};

/* the ways to a routine: itself, its PLT entry (the GOT slot holds its address) and a bridge to that entry (bx pc; nop; ldr ip, [pc]; add pc, ip, pc; .word) */
static gaddr find_plt(gaddr fn) {
    for (gaddr p = IMG32(0x460c0); p < IMG32(0x4b000); p += 4) {
        const uint32_t w0 = gld32(p), w1 = gld32(p + 4), w2 = gld32(p + 8);
        if ((w0 & 0xfffff000u) != 0xe28fc000u || (w1 & 0xfffff000u) != 0xe28cc000u || (w2 & 0xfffff000u) != 0xe5bcf000u) continue;
        const uint32_t i0 = w0 & 255, r0 = (w0 >> 8 & 15) * 2, i1 = w1 & 255, r1 = (w1 >> 8 & 15) * 2;
        const gaddr got = p + 8 + (r0 ? i0 >> r0 | i0 << (32 - r0) : i0) + (r1 ? i1 >> r1 | i1 << (32 - r1) : i1) + (w2 & 0xfff);
        if (got > IMG32(0x280000) && got < IMG32(0x290000) && gld32(got) == fn) return p;
    }
    return 0;
}
static gaddr find_bridge(gaddr plt) {
    for (gaddr v = IMG32(0xfee00); plt && v < IMG32(0x107000); v += 4)
        if (gld32(v) == 0x46c04778u && gld32(v + 4) == 0xe59fc000u && gld32(v + 8) == 0xe08cf00fu && v + 16 + gld32(v + 12) == plt) return v | 1;
    return 0;
}

int floattest113_run(g32 *c) {
    const char *e = test_getenv("FFD113_FLOAT_TEST");
    if (!e) return 0;
    const long millions = atol(e) > 0 ? atol(e) : 4, batches = 1 + millions * 1000000 / N;
    const gaddr code = g_malloc(sizeof k_loop + 16), a = g_malloc(4 * N), b = g_malloc(4 * N), out = g_malloc(4 * N);
    uint32_t *orig = malloc(4 * N), *way = malloc(4 * N);
    long unexpected = 0, all = 0, spoiled = 0;
    if (!code || !a || !b || !out || !orig || !way) { g32_log("float test: FAIL: no memory\n"); return 2; }
    const gaddr loop = (code + 15) & ~15u;
    memcpy(G2H(loop), k_loop, sizeof k_loop);
    g32_invalidate(loop, sizeof k_loop);
    const double t0 = proto_now_ms();
    #define RUN(FN, CNT) do { const uint32_t v_[5] = {a + 4 * (uint32_t)(CNT), a, b, out, (FN)}; if ((uint32_t)g32_call(c, loop, 5, v_) != 0x77) spoiled++; } while (0)
    #define WAY(FN, CNT, ON) do { const long m_ = g32_float_made(k_fn[f].sym); RUN(FN, CNT); if ((g32_float_made(k_fn[f].sym) > m_) != (ON)) ways_made++; } while (0)
    for (int f = 0; f < NFN; f++) {
        const gaddr fn = g32_image_symbol(k_fn[f].sym), plt = fn ? find_plt(fn) : 0, bridge = find_bridge(plt);
        const op_t o = k_fn[f].op;
        tally_t tr = {0}, host = {0}, ways = {0};
        int ways_made = 0;  /* ways that were translated with the floats off, or not with them on */
        if (!fn) { g32_log("float test: %-15s is not in this library\n", k_fn[f].sym); unexpected++; continue; }
        for (long k = 0; k < batches; k++) {
            uint32_t *ga = G2H(a), *gb = G2H(b), *go = G2H(out);
            const int n = fill(o, k, ga, gb);
            if (k == 0 || k == batches / 2) {  /* every way to the original gives the original's result */
                g32_float_native(0);
                WAY(fn, n, 0); memcpy(orig, go, 4 * (size_t)n);
                if (plt) { WAY(plt, n, 0); for (int i = 0; i < n; i++) judge(&ways, k_fn[f].sym, "original", "through the PLT", o, ga[i], gb[i], orig[i], go[i]); }
                if (bridge) { WAY(bridge, n, 0); for (int i = 0; i < n; i++) judge(&ways, k_fn[f].sym, "original", "over the bridge", o, ga[i], gb[i], orig[i], go[i]); }
                g32_float_native(1);  /* and every way to the translated one the same as well */
                WAY(fn, n, 1); memcpy(way, go, 4 * (size_t)n);
                if (plt) { WAY(plt, n, 1); for (int i = 0; i < n; i++) judge(&ways, k_fn[f].sym, "translated", "through the PLT", o, ga[i], gb[i], way[i], go[i]); }
                if (bridge) { WAY(bridge, n, 1); for (int i = 0; i < n; i++) judge(&ways, k_fn[f].sym, "translated", "over the bridge", o, ga[i], gb[i], way[i], go[i]); }
            }
            (void)way;
        }
        /* the mass of cases: a mode switch throws every block away, so all batches of one mode run in a row over the same numbers */
        const uint64_t seed = g_rnd;
        uint32_t *keep = malloc((size_t)batches * N * 4);
        if (!keep) { g32_log("float test: FAIL: no memory\n"); return 2; }
        double ns[2] = {0, 0};  /* a call, loop included: only information (on Apple's chip the translated ones are no quicker, 12-26) */
        long made[2];           /* how often the routine was translated as an instruction: never with the floats off, at least once with them on */
        for (int mode = 0; mode < 2; mode++) {
            g_rnd = seed;
            g32_float_native(mode);
            made[mode] = g32_float_made(k_fn[f].sym);
            for (long k = 0; k < batches; k++) {
                uint32_t *ga = G2H(a), *gb = G2H(b), *go = G2H(out), *kp = keep + (size_t)k * N;
                const int n = fill(o, k, ga, gb);
                const double t1 = proto_now_ms();
                RUN(fn, n);
                ns[mode] += (proto_now_ms() - t1) * 1e6;
                if (!mode) { memcpy(kp, go, 4 * (size_t)n); continue; }
                for (int i = 0; i < n; i++) {
                    judge(&tr, k_fn[f].sym, "original", "translated", o, ga[i], gb[i], kp[i], go[i]);
                    judge(&host, k_fn[f].sym, "original", "correct", o, ga[i], gb[i], kp[i], correct(o, ga[i], gb[i]));
                }
            }
            made[mode] = g32_float_made(k_fn[f].sym) - made[mode];
        }
        free(keep);
        for (int m = 0; m < 2; m++) ns[m] /= (double)(tr.cases ? tr.cases : 1);
        const int wrong = (made[0] != 0) + (made[1] < 1) + ways_made;
        unexpected += wrong;
        all += tr.cases; unexpected += tr.other + host.other + ways.nan + ways.tiny + ways.other;
        g32_log("float test: %-15s %9ld cases; original / translated differ: OTHER %ld, tiny %ld, NaN %ld; original / correct: OTHER %ld, tiny %ld, NaN %ld; PLT %s, bridge %s: %ld differ; translated %ld times with the floats off, %ld on%s; %.1f -> %.1f ns a call\n",
                k_fn[f].sym, tr.cases, tr.other, tr.tiny, tr.nan, host.other, host.tiny, host.nan, plt ? "yes" : "none", bridge ? "yes" : "none", ways.nan + ways.tiny + ways.other, made[0], made[1], wrong ? " (WRONG: never when off, at least once when on, by every way)" : "", ns[0], ns[1]);
    }
    #undef WAY
    #undef RUN
    if (spoiled) g32_log("float test: a routine spoiled a register it must keep (%ld batches)\n", spoiled);
    g32_log("float test: %s: %ld cases, %ld unexpected, %.0f s\n", unexpected || spoiled ? "FAIL" : "PASS", all, unexpected, (proto_now_ms() - t0) / 1000);
    free(orig); free(way);
    return unexpected || spoiled ? 1 : 0;
}

/* TEST FFD113_FLOAT_COUNT=1 (with FFD113_FAST=0): does the game ever meet a number below 2^-126? In this run add (and through it subtract), multiply
 * and divide are our own counting versions; the first time a place in the game meets such a number it is logged with its operands */
static long g_ops, g_small, g_nan_in, g_nan_out;
static struct { uint32_t lr; long n; } g_at[256];
static void count(g32 *c, const char *name, float r) {
    const uint32_t a = c->r[0], b = c->r[1], x = bits(r);
    g_ops++;
    if (is_nan(a) || is_nan(b) || is_nan(x)) {  /* a NaN: how many, and the first places it comes from */
        static uint32_t at[64];
        static int n;
        const uint32_t lr = c->r[14] - IMG32(0);
        int i = 0;
        if (is_nan(a) || is_nan(b)) g_nan_in++; else g_nan_out++;
        while (i < n && at[i] != lr) i++;
        if (i == n && n < 64) at[n++] = lr, g32_log("float count: a NaN in %s from %#x: %08x, %08x -> %08x\n", name, lr, a, b, x);
    }
    if (is_tiny(a) || is_tiny(b) || is_tiny(x)) {
        const uint32_t lr = c->r[14] - IMG32(0);
        g_small++;
        for (int i = 0; i < 256; i++) {
            if (g_at[i].n && g_at[i].lr != lr) continue;
            if (!g_at[i].n++) g32_log("float count: a number below 2^-126 in %s from %#x: %08x, %08x -> %08x\n", name, lr, a, b, x);
            g_at[i].lr = lr;
            break;
        }
    }
    c->r[0] = x;
}
static void c_fadd(g32 *c) { count(c, "fadd", fl(correct(T_ADD, c->r[0], c->r[1]))); }
static void c_fmul(g32 *c) { count(c, "fmul", fl(correct(T_MUL, c->r[0], c->r[1]))); }
static void c_fdiv(g32 *c) { count(c, "fdiv", fl(correct(T_DIV, c->r[0], c->r[1]))); }
void floatcount113_install(void) {
    static const struct { const char *sym; g32_fn fn; } k[] = {{"__aeabi_fadd", c_fadd}, {"__aeabi_fmul", c_fmul}, {"__aeabi_fdiv", c_fdiv}};
    if (!test_getenv("FFD113_FLOAT_COUNT")) return;
    for (int i = 0; i < 3; i++) {
        const gaddr a = g32_image_symbol(k[i].sym);  /* (ARM code. fsub and frsub flip a sign and run into fadd's first instruction) */
        if (!a || (a & 3)) { g32_log("float count: %s not found\n", k[i].sym); continue; }
        gst32(a, 0xe51ff004u); gst32(a + 4, g32_stub(k[i].fn, k[i].sym));  /* ldr pc, [pc, #-4]; .word the stub */
        g32_invalidate(a, 8);
    }
}
void floatcount113_report(void) {
    if (!g_ops) return;
    int places = 0;
    for (int i = 0; i < 256; i++) places += g_at[i].n > 0;
    g32_log("float count: %ld adds, multiplications and divisions, %ld with a number below 2^-126, from %d places; %ld gave a NaN from numbers, %ld had one as an operand\n", g_ops, g_small, places, g_nan_out, g_nan_in);
}
#else
int floattest113_run(g32 *c) { (void)c; return 0; }
void floatcount113_install(void) { }
void floatcount113_report(void) { }
#endif
