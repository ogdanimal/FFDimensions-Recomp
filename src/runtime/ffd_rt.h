/* FFDimensions-Recomp runtime header: everything the generated C (build/gen) needs.
 * Guest = AArch64 Android (libjniproxy.so 1.2.0). Host = any 64-bit little-endian target.
 * Guest pointers are host pointers; the image is mapped at g_img. */
#pragma once
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef union {
    uint8_t b[16];  int8_t sb[16];
    uint16_t h[8];  int16_t sh[8];
    uint32_t s[4];  int32_t ss[4];
    uint64_t d[2];  int64_t sd[2];
    float f[4];     double df[2];
} vreg_t;

typedef struct ctx {
    uint64_t x[32];     /* x0..x30 (x[31] unused) */
    uint64_t sp;
    vreg_t v[32];
    uint64_t tpidr;     /* fake TLS block: Android's stack guard is read from tpidr + 0x28 */
    uint64_t stack_lo, stack_hi;
    int thread_index;
} ctx_t;

typedef struct { uint8_t n, z, c, v; } fl_t;

typedef void (*guest_fn)(ctx_t *);
typedef struct { uint64_t off; guest_fn fn; } func_entry_t;
typedef struct { uint64_t off; guest_fn fn; const char *name; } plt_entry_t;

extern uint64_t g_img;
extern const func_entry_t g_functable[];
extern const size_t g_functable_len;
extern const plt_entry_t g_plttable[];
extern const size_t g_plttable_len;

#define IMG(off) (g_img + (uint64_t)(off))

void call_indirect(ctx_t *c, uint64_t target);
extern int g_hook_on;  /* FFD_HOOKS: debug hooks at the entry of the generator's DEBUG_HOOKS functions */
void rt_hook(ctx_t *c, uint64_t off);
extern int g_pad_keys;  /* keys/gamepad give a walking direction (src/runtime/keys.c) */
int rt_pad_override(ctx_t *c, uint64_t off);  /* generator's HOST_OVERRIDES; 1 = answered (x0 set) */
int rt_host_replace(ctx_t *c, uint64_t off); /* generator's HOST_REPLACE (saves.c); 1 = answered (x0/x1 set) */
#ifndef FFD_V113  /* 1.1.3: cui_hook_t = g32 * (cui_eng.h) */
void rt_observe(ctx_t *c, uint64_t off);     /* generator's HOST_OBSERVE: entry of MenuWidget::Update (padui.c) */
#endif
void rt_enhance_pre(ctx_t *c, uint64_t addr);  /* generator's ENHANCE_PRE: just before the instruction at addr */
extern int g_enh_on;                          /* an enhancement needs the hooks below (enhance.c); 0 = original */
int rt_enhance(ctx_t *c, uint64_t off);       /* generator's ENHANCE_HOOKS; 1 = the host ran the call itself */
extern int g_fj_on;                           /* a Dimensional Job Fiesta run is played (fourjob_hook.c) */
void rt_jobart(ctx_t *c, uint64_t off);       /* generator's JOBART_HOOKS */
int rt_fourjob(ctx_t *c, uint64_t off);       /* generator's FOURJOB_HOOKS; 1 = the host ran the call itself */
extern int g_cui_on;                          /* controller_ui != off (ctrlui.c); 0 = the controller-UI hooks never run */
int rt_ctrlui(ctx_t *c, uint64_t off);        /* generator's CTRLUI_HOOKS; 1 = skip the function (ctrlui_hooks.c) */
void rt_ctrlui_pre(ctx_t *c, uint64_t addr);  /* generator's CTRLUI_PRE */
extern int g_hp_ceiling, g_mp_ceiling;           /* party max HP / MP (rewards.h): 9999 / 999 = the original; generator LEVEL_PATCH */
extern int g_lv_bound;                        /* level cap (rewards.h): the last level index, 0x62 = LV99 (the original); generator LEVEL_PATCH */
void rt_level_pre(ctx_t *c, uint64_t addr);   /* generator LEVEL_PRE (rewards.c): always, just before the instruction */
void rt_title_pre(ctx_t *c, uint64_t addr);   /* generator TITLE_PRE (enhance.c, owner 12-14): always, just before the instruction: the cloud icon gone */
void rt_saveui_pre(ctx_t *c, uint64_t addr);  /* generator SAVEUI_PRE (cmdlay.c, backlog #2): always, just before the instruction */
void rt_interp_pre(ctx_t *c, uint64_t addr);  /* generator's INTERP_PRE (interp.c): just before the instruction at addr */
extern int g_interp_on;                       /* motion smoothing needs the hooks below (interp.c); 0 = they never run */
void rt_interp(ctx_t *c, uint64_t off);       /* generator's INTERP_HOOKS: observe only (entry) */
void rt_interp_init(void);
void rt_interp_render_end(void);              /* after the guest render(): the real values back (interp.c) */
void unresolved_br(ctx_t *c, uint64_t at, uint64_t target);
void guest_trap(ctx_t *c, uint64_t at);
void guest_unimpl(ctx_t *c, uint64_t at);
#define UNIMPL(at) guest_unimpl(c, (at))

/* ---- flags */
#define COND_EQ(F) ((F).z)
#define COND_NE(F) (!(F).z)
#define COND_HS(F) ((F).c)
#define COND_LO(F) (!(F).c)
#define COND_MI(F) ((F).n)
#define COND_PL(F) (!(F).n)
#define COND_VS(F) ((F).v)
#define COND_VC(F) (!(F).v)
#define COND_HI(F) ((F).c && !(F).z)
#define COND_LS(F) (!(F).c || (F).z)
#define COND_GE(F) ((F).n == (F).v)
#define COND_LT(F) ((F).n != (F).v)
#define COND_GT(F) (!(F).z && (F).n == (F).v)
#define COND_LE(F) ((F).z || (F).n != (F).v)
#define COND_AL(F) 1
#define COND_NV(F) 1

static inline uint32_t ADDS32(fl_t *F, uint32_t a, uint32_t b) {
    uint32_t r = a + b;
    F->n = r >> 31; F->z = r == 0; F->c = r < a; F->v = ((~(a ^ b)) & (a ^ r)) >> 31;
    return r;
}
static inline uint64_t ADDS64(fl_t *F, uint64_t a, uint64_t b) {
    uint64_t r = a + b;
    F->n = r >> 63; F->z = r == 0; F->c = r < a; F->v = ((~(a ^ b)) & (a ^ r)) >> 63;
    return r;
}
static inline uint32_t SUBS32(fl_t *F, uint32_t a, uint32_t b) {
    uint32_t r = a - b;
    F->n = r >> 31; F->z = r == 0; F->c = a >= b; F->v = ((a ^ b) & (a ^ r)) >> 31;
    return r;
}
static inline uint64_t SUBS64(fl_t *F, uint64_t a, uint64_t b) {
    uint64_t r = a - b;
    F->n = r >> 63; F->z = r == 0; F->c = a >= b; F->v = ((a ^ b) & (a ^ r)) >> 63;
    return r;
}
static inline void LOGICFLAGS32(fl_t *F, uint32_t r) { F->n = r >> 31; F->z = r == 0; F->c = 0; F->v = 0; }
static inline void LOGICFLAGS64(fl_t *F, uint64_t r) { F->n = r >> 63; F->z = r == 0; F->c = 0; F->v = 0; }
static inline void SETNZCV(fl_t *F, unsigned v) { F->n = (v >> 3) & 1; F->z = (v >> 2) & 1; F->c = (v >> 1) & 1; F->v = v & 1; }
static inline void fcmp_d(fl_t *F, double a, double b) {
    if (a != a || b != b) { F->n = 0; F->z = 0; F->c = 1; F->v = 1; }
    else if (a == b)      { F->n = 0; F->z = 1; F->c = 1; F->v = 0; }
    else if (a < b)       { F->n = 1; F->z = 0; F->c = 0; F->v = 0; }
    else                  { F->n = 0; F->z = 0; F->c = 1; F->v = 0; }
}
#define FCMP(F, a, b) fcmp_d((F), (double)(a), (double)(b))

/* ---- memory (unaligned-safe; compiles to plain loads on every target) */
#define P_(a) ((void *)(uintptr_t)(a))
static inline uint64_t LD8(uint64_t a)  { uint8_t v;  memcpy(&v, P_(a), 1); return v; }
static inline uint64_t LD16(uint64_t a) { uint16_t v; memcpy(&v, P_(a), 2); return v; }
static inline uint64_t LD32(uint64_t a) { uint32_t v; memcpy(&v, P_(a), 4); return v; }
static inline uint64_t LD64(uint64_t a) { uint64_t v; memcpy(&v, P_(a), 8); return v; }
static inline void ST8(uint64_t a, uint64_t v)  { uint8_t t = (uint8_t)v;   memcpy(P_(a), &t, 1); }
static inline void ST16(uint64_t a, uint64_t v) { uint16_t t = (uint16_t)v; memcpy(P_(a), &t, 2); }
static inline void ST32(uint64_t a, uint64_t v) { uint32_t t = (uint32_t)v; memcpy(P_(a), &t, 4); }
static inline void ST64(uint64_t a, uint64_t v) { memcpy(P_(a), &v, 8); }
static inline void LDQ(vreg_t *r, uint64_t a) { memcpy(r, P_(a), 16); }
static inline void STQ(uint64_t a, const vreg_t *r) { memcpy(P_(a), r, 16); }

static inline uint64_t ATOMIC_ADD32(uint64_t a, uint32_t v) { return __atomic_fetch_add((uint32_t *)P_(a), v, __ATOMIC_SEQ_CST); }
static inline uint64_t ATOMIC_ADD64(uint64_t a, uint64_t v) { return __atomic_fetch_add((uint64_t *)P_(a), v, __ATOMIC_SEQ_CST); }
static inline uint64_t ATOMIC_SWP32(uint64_t a, uint32_t v) { return __atomic_exchange_n((uint32_t *)P_(a), v, __ATOMIC_SEQ_CST); }
static inline uint64_t ATOMIC_SWP64(uint64_t a, uint64_t v) { return __atomic_exchange_n((uint64_t *)P_(a), v, __ATOMIC_SEQ_CST); }

/* ---- scalar FP register writes (zero the rest of the vector register) */
static inline void WF32(ctx_t *c, int n, float f) { vreg_t r = {0}; r.f[0] = f; c->v[n] = r; }
static inline void WF64(ctx_t *c, int n, double f) { vreg_t r = {0}; r.df[0] = f; c->v[n] = r; }
static inline void WH16(ctx_t *c, int n, uint16_t h) { vreg_t r = {0}; r.h[0] = h; c->v[n] = r; }
static inline uint16_t F32TOF16(float f) { _Float16 h = (_Float16)f; uint16_t u; memcpy(&u, &h, 2); return u; }
static inline float F16TOF32(uint16_t u) { _Float16 h; memcpy(&h, &u, 2); return (float)h; }

/* ---- integer helpers */
static inline uint32_t ROR32(uint32_t x, unsigned n) { n &= 31; return n ? (x >> n) | (x << (32 - n)) : x; }
static inline uint64_t ROR64(uint64_t x, unsigned n) { n &= 63; return n ? (x >> n) | (x << (64 - n)) : x; }
static inline int32_t SDIV32(int32_t a, int32_t b) { return b == 0 ? 0 : (a == INT32_MIN && b == -1) ? a : a / b; }
static inline int64_t SDIV64(int64_t a, int64_t b) { return b == 0 ? 0 : (a == INT64_MIN && b == -1) ? a : a / b; }
static inline uint32_t UDIV32(uint32_t a, uint32_t b) { return b ? a / b : 0; }
static inline uint64_t UDIV64(uint64_t a, uint64_t b) { return b ? a / b : 0; }
static inline uint32_t REV16_32(uint32_t x) { return ((x & 0x00ff00ffu) << 8) | ((x >> 8) & 0x00ff00ffu); }
static inline uint64_t REV16_64(uint64_t x) { return ((x & 0x00ff00ff00ff00ffull) << 8) | ((x >> 8) & 0x00ff00ff00ff00ffull); }
static inline uint8_t RBIT8(uint8_t b) { b = (b & 0xF0) >> 4 | (b & 0x0F) << 4; b = (b & 0xCC) >> 2 | (b & 0x33) << 2; return (b & 0xAA) >> 1 | (b & 0x55) << 1; }
static inline uint32_t RBIT32(uint32_t x) { uint32_t r = 0; for (int i = 0; i < 32; i++) r |= ((x >> i) & 1u) << (31 - i); return r; }
static inline uint64_t RBIT64(uint64_t x) { uint64_t r = 0; for (int i = 0; i < 64; i++) r |= ((x >> i) & 1ull) << (63 - i); return r; }
static inline uint32_t CLZ32(uint32_t x) { return x ? (uint32_t)__builtin_clz(x) : 32; }
static inline uint64_t CLZ64(uint64_t x) { return x ? (uint64_t)__builtin_clzll(x) : 64; }

/* ---- FP helpers with AArch64 semantics */
static inline float FMAX32(float a, float b) { if (a != a || b != b) return a + b; if (a == 0 && b == 0) return signbit(a) ? b : a; return a > b ? a : b; }
static inline float FMIN32(float a, float b) { if (a != a || b != b) return a + b; if (a == 0 && b == 0) return signbit(a) ? a : b; return a < b ? a : b; }
static inline double FMAX64(double a, double b) { if (a != a || b != b) return a + b; if (a == 0 && b == 0) return signbit(a) ? b : a; return a > b ? a : b; }
static inline double FMIN64(double a, double b) { if (a != a || b != b) return a + b; if (a == 0 && b == 0) return signbit(a) ? a : b; return a < b ? a : b; }
/* float -> int: truncate toward zero, saturate, NaN -> 0 */
#define FCVT_SAT(name, FT, IT, LO, HI) \
    static inline IT name(FT f) { if (f != f) return 0; if (f <= (FT)(LO)) return (IT)(LO); if (f >= (FT)(HI)) return (IT)(HI); return (IT)f; }
FCVT_SAT(FCVTS32_32, float, int32_t, INT32_MIN, INT32_MAX)
FCVT_SAT(FCVTS32_64, double, int32_t, INT32_MIN, INT32_MAX)
FCVT_SAT(FCVTS64_32, float, int64_t, INT64_MIN, INT64_MAX)
FCVT_SAT(FCVTS64_64, double, int64_t, INT64_MIN, INT64_MAX)
FCVT_SAT(FCVTU32_32, float, uint32_t, 0, UINT32_MAX)
FCVT_SAT(FCVTU32_64, double, uint32_t, 0, UINT32_MAX)
FCVT_SAT(FCVTU64_32, float, uint64_t, 0, UINT64_MAX)
FCVT_SAT(FCVTU64_64, double, uint64_t, 0, UINT64_MAX)
