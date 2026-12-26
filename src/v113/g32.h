/* FFD 1.1.3 prototype (owner decision 12-09, docs/handoffs M-HANDOFF-1209): the 32-bit ARMv5TE/Thumb game library run under
 * dynarmic (A32 JIT). Guest addresses are 32-bit offsets into one 4 GiB host reservation (g_base): macOS arm64 kills any
 * binary with a small __PAGEZERO, so the guest cannot sit in the low 4 GB; dynarmic's fastmem uses base + address instead.
 * Host shims read their arguments from the AAPCS32 soft-float registers (r0..r3, then the stack; 64-bit values in an
 * even/odd register pair or an 8-byte aligned stack slot; float/double in core registers). */
#pragma once
#if defined(_WIN32) && !defined(__cplusplus)
#include "../runtime/win32.h"  /* Windows: the pthread / clock / usleep / mkdir subset (src/runtime/win32.c) */
#endif
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint32_t gaddr;
extern uint8_t *g_base;               /* guest address 0 */
#define G2H(a) ((void *)(g_base + (uint32_t)(a)))
#define H2G(p) ((gaddr)((uint8_t *)(p) - g_base))

static inline uint32_t gld8(gaddr a) { return *(uint8_t *)G2H(a); }
static inline uint32_t gld16(gaddr a) { uint16_t v; memcpy(&v, G2H(a), 2); return v; }
static inline uint32_t gld32(gaddr a) { uint32_t v; memcpy(&v, G2H(a), 4); return v; }
static inline void gst8(gaddr a, uint32_t v) { *(uint8_t *)G2H(a) = (uint8_t)v; }
static inline void gst16(gaddr a, uint32_t v) { uint16_t t = (uint16_t)v; memcpy(G2H(a), &t, 2); }
static inline void gst32(gaddr a, uint32_t v) { memcpy(G2H(a), &v, 4); }
static inline const char *gstr(gaddr a) { return a ? (const char *)G2H(a) : NULL; }

/* ---- memory (mem.c) */
#define G_NULL_GUARD 0x00010000u      /* [0, 64 KiB) stays inaccessible */
#define G_IMAGE_BASE 0x10000000u      /* the library's vaddr 0 */
#define G_STUB_BASE  0x0f000000u      /* import stubs, the return stub (ARM code) */
#define G_DATA_BASE  0x0f100000u      /* host-owned guest data: JNI table, SL vtables, __sF, errno... (bump, never freed) */
#define G_STACK_TOP  0x0f000000u      /* thread stacks grow down below the stubs */
#define G_HEAP_BASE  0x20000000u      /* guest malloc heap up to 0xf0000000 */
int g_mem_init(void);
gaddr g_malloc(uint32_t n);
gaddr g_calloc(uint32_t n, uint32_t sz);
gaddr g_realloc(gaddr p, uint32_t n);
uint32_t g_block_size(gaddr p);  /* the usable size of a live block */
void g_free(gaddr p);
gaddr g_data_alloc(uint32_t n, uint32_t align);  /* permanent host-owned guest data */
gaddr g_strdup(const char *s);
gaddr g_stack_alloc(uint32_t size);  /* a thread stack; returns its top */

/* ---- CPU (cpu.cpp) */
typedef struct g32 {
    uint32_t r[16];   /* r[13] sp, r[14] lr, r[15] pc */
    void *jit;
    int depth;
} g32;
typedef void (*g32_fn)(g32 *c);
g32 *g32_thread_new(uint32_t stack_size);   /* a CPU for the calling host thread */
void g32_thread_adopt(g32 *c);              /* a CPU of an ended (joined) thread, for the calling host thread (shims_libc.c reuses it) */
g32 *g32_current(void);
/* Call a guest function (bit 0 = Thumb) with up to n args (r0..r3, then the stack); returns r0 (r1 in hi). Reentrant:
 * shims may call back into the guest (qsort comparators, pthread start routines run on their own thread's CPU). */
uint64_t g32_call(g32 *c, gaddr fn, int n, const uint32_t *args);
gaddr g32_stub(g32_fn fn, const char *name);       /* an ARM `svc #i; bx lr` stub that runs fn */
const char *g32_stub_name(gaddr a);
void g32_invalidate(gaddr a, uint32_t n);
int g32_float_native(int on);                    /* TEST: software floats translated as float instructions (1, the default) or not; returns the mode before. Outside Jit::Run only */
long g32_float_made(const char *name);          /* TEST: how often the routine (__aeabi_fadd ..) was translated as an instruction so far; -1 = unknown or a build without test hooks */
/* Guest code hooks (docs/V113-PROTO.md "Plan: hook port"). An observe hook runs before the guest instruction at `addr`
 * (bit 0 ignored) with c->r[0..14] = the guest registers there; it must not change registers or call into the guest.
 * Hooks may be added while the guest runs (between calls on this thread, with g32_invalidate; other threads keep blocks translated before). FFD113_NO_HOOKS=1 ignores the table. */
typedef void (*g32_hook_fn)(g32 *c, gaddr pc, void *user);
void g32_hook_observe(gaddr addr, g32_hook_fn fn, void *user, const char *name);
/* A call hook halts the JIT at `addr` and runs fn outside Jit::Run, so fn may change c->r and call into the guest (g32_call; calling
 * `addr` itself again reaches fn again: guard with a flag and return G32_HOOK_CONTINUE there). Return G32_HOOK_CONTINUE to run the
 * original function (its first instruction is single-stepped, then the JIT goes on), or G32_HOOK_RETURN to return to LR with
 * c->r[0..1] as the result (replace). Costs a halt (+ a step) per call: for per-frame functions, not per-draw ones. */
/* G32_HOOK_JUMP: skip the hooked instruction(s): execution goes on at c->r[15] (the hook sets it; the Thumb state is kept) */
enum { G32_HOOK_CONTINUE = 0, G32_HOOK_RETURN = 1, G32_HOOK_JUMP = 2 };
typedef int (*g32_hook_call_fn)(g32 *c, gaddr pc, void *user);
void g32_hook_call(gaddr addr, g32_hook_call_fn fn, void *user, const char *name);
void g32_hook_report(void);                  /* log the hit count of every hook */
const char *g32_hook_name(gaddr pc);
extern int g_in_chip;                        /* hooks113.c: inside FieldClass::LoadChipImage (map sheet upload) */
void chip113_install(void);
void hooks113_install(void);                 /* hooks113.c: the FFD113_HOOKS probes */
extern int g32_fixed;                 /* fixed clock (shims_libc.c) */
extern volatile uint64_t g32_clock_frame;
int64_t rt_ff_offset_ns(void);          /* src/runtime/ff.c: fast-forward clock offset, added in clock_gettime */
void g32_frame_sync(void);              /* fixed clock: next frame; lockstep guest threads run until they sleep again */
extern int g32_trace;
void g32_stub_report(const char *tag, int reset);  /* log the most-called stubs since the last reset */   /* FFD113_TRACE: log every stub call */
extern uint64_t g32_svc_count;
extern uint64_t g32_xlat_insns;
extern uint64_t g32_clr_bytes, g32_alloc_bytes;  /* shims_libc.c: guest memclr / allocation bytes so far (hitch log) */
extern uint64_t g32_slowmem;                      /* cpu.cpp: guest memory accesses that took the callback path (fastmem missed) */
extern uint64_t g32_read_bytes;                   /* shims_libc.c: guest fread bytes so far (hitch log) */
extern uint32_t g32_tex_n;                        /* shims_gl.c: texture uploads (glTexImage2D / glCompressedTexImage2D) so far, */
extern double g32_tex_ms;                         /* and the time spent in them (hitch log; game thread only) */
void g32_jit_rec_open(const char *path);      /* FFD113_JITREC: log each translated block's location (first-translation order) */
int g32_jit_warm_load(const char *path);      /* a recorded list: the blocks g32_jit_warm translates ahead */
int g32_jit_user_open(const char *path, size_t cap);  /* D5b: per-user list (load + warm + record new blocks); see cpu.cpp */
int g32_jit_user_save(void);                          /* write it if it grew (.tmp + fsync + rename); 0 = nothing new, -1 = error */
int g32_jit_warm(double budget_ms);           /* translate listed blocks on this thread's JIT for about budget_ms; returns how many */  /* guest instructions translated by the JIT so far (all threads; PreCodeReadHook): compile work, for the hitch log */

/* argument access in shims */
#define R(i) (c->r[i])
static inline uint32_t g32_arg(g32 *c, int i) { return i < 4 ? c->r[i] : gld32(c->r[13] + 4u * (uint32_t)(i - 4)); }
static inline uint64_t g32_arg64(g32 *c, int i) {  /* i = the first 32-bit slot, must be even */
    return (uint64_t)g32_arg(c, i) | (uint64_t)g32_arg(c, i + 1) << 32;
}
static inline float g32_argf(g32 *c, int i) { uint32_t u = g32_arg(c, i); float f; memcpy(&f, &u, 4); return f; }
static inline double g32_argd(g32 *c, int i) { uint64_t u = g32_arg64(c, i); double d; memcpy(&d, &u, 8); return d; }
static inline void g32_ret(g32 *c, uint32_t v) { c->r[0] = v; }
static inline void g32_ret64(g32 *c, uint64_t v) { c->r[0] = (uint32_t)v; c->r[1] = (uint32_t)(v >> 32); }
static inline void g32_retf(g32 *c, float f) { uint32_t u; memcpy(&u, &f, 4); c->r[0] = u; }
static inline void g32_retd(g32 *c, double d) { uint64_t u; memcpy(&u, &d, 8); g32_ret64(c, u); }

/* guest varargs (AAPCS32): a cursor over 32-bit slots, either starting in registers (variadic call) or a va_list
 * (a plain pointer into the caller's stack area) */
typedef struct { g32 *c; int slot; gaddr va; } g32va;
static inline void g32va_regs(g32va *v, g32 *c, int first) { v->c = c; v->slot = first; v->va = 0; }
static inline void g32va_list(g32va *v, gaddr ap) { v->c = NULL; v->slot = 0; v->va = ap; }
static inline uint32_t g32va_u32(g32va *v) {
    if (v->c) return g32_arg(v->c, v->slot++);
    uint32_t x = gld32(v->va); v->va += 4; return x;
}
static inline uint64_t g32va_u64(g32va *v) {
    if (v->c) { if (v->slot & 1) v->slot++; uint64_t x = g32_arg64(v->c, v->slot); v->slot += 2; return x; }
    v->va = (v->va + 7) & ~7u;
    uint64_t x = (uint64_t)gld32(v->va) | (uint64_t)gld32(v->va + 4) << 32; v->va += 8; return x;
}
static inline double g32va_double(g32va *v) { uint64_t u = g32va_u64(v); double d; memcpy(&d, &u, 8); return d; }
int g32_format(char *out, size_t n, const char *fmt, g32va *v);

/* ---- image (loader.c) */
int g32_image_load(const char *path);
const char *g32_image_sha256(void);            /* SHA-256 (hex) of the loaded library file; "" before g32_image_load */
int g32_image_exec(uint32_t pc);                /* 1 = pc lies in one of the library's executable segments */
gaddr g32_image_symbol(const char *name);       /* guest address (Thumb bit kept) or 0 */
void g32_image_run_init(g32 *c);
#define IMG32(vaddr) (G_IMAGE_BASE + (uint32_t)(vaddr))

/* ---- imports (shims_*.c) */
typedef struct { const char *name; g32_fn fn; } g32_import;
extern const g32_import g32_imports_libc[], g32_imports_gl[], g32_imports_sl[];
gaddr g32_import_data(const char *name);   /* data objects: __sF, __stack_chk_guard, _toupper_tab_, SL_IID_* */
gaddr g32_sl_data(const char *name);

/* ---- JNI (jni32.c) */
void jni32_init(const char *files_dir, const char *obb_dir, const char *obb_name, const char *raw_dir);
const char *jni32_files_dir(void);           /* the game's data dir (getDataPathBytes) */
uint32_t limit113_grey(gaddr menu);          /* hooks113.c, limited saving: around the main menu; limit113_tick once per tick */
void limit113_ungrey(gaddr menu, uint32_t had);
void limit113_tick(g32 *c);
void saves113_install(void);                 /* hooks113.c: loadSaveFile replace hook (always on; rules in src/runtime/saves.c) */
#include <stdio.h>
#include "../runtime/saves.h"  /* saves_fopen / saves_fclose / saves_check_dir / rt_error_hook (shared with 1.2.0) */
gaddr jni32_env(void);
gaddr jni32_activity(void);

void g32_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void g32_hangdog_start(void);    /* FFD_HANGDOG: stall dumps (cpu.cpp) */
void g32_hangdog_frame(int n);   /* each finished frame */
void g32_fatal(const char *fmt, ...) __attribute__((noreturn, format(printf, 1, 2)));

#ifdef __cplusplus
}
#endif
