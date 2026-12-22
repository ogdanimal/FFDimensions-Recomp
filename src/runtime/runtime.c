/* Loader, relocation, indirect calls, host thunks and guest threads. */
#define _GNU_SOURCE
#include "win32.h"
#include "runtime.h"
#include "saves.h"  /* rt_fatal_end */

#include "elf_compat.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#ifndef _WIN32
#include <sys/mman.h>
#endif
#ifdef __ANDROID__
#include <android/log.h>  /* rt_log / rt_fatal also go to logcat (tag "ffd") */
#endif

uint64_t g_img;
static uint64_t g_img_size;
#ifdef FFD_REF
/* "ref" build (docs/REFERENCE.md): the original libjniproxy.so runs natively; the thunk region holds real stubs. */
void ffd_ref_entry(void);                                 /* ref_native.S: x16 = thunk index */
void ffd_ref_call(void *frame, uint64_t fn);              /* ref_native.S: native call from a frame */
typedef struct { uint64_t x[8], x8, sp, lr, pad; uint8_t q[8][16]; } ref_frame_t;  /* layout shared with ref_native.S */
#endif
static __thread ctx_t *t_ctx;

/* ------------------------------------------------------------------ logging */

static FILE *g_log;
int g_trace_imports;

void rt_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
#ifdef __ANDROID__
    va_list ap2;
    va_copy(ap2, ap);
    __android_log_vprint(ANDROID_LOG_INFO, "ffd", fmt, ap2);
    va_end(ap2);
#endif
    vfprintf(g_log ? g_log : stderr, fmt, ap);
    va_end(ap);
    fflush(g_log ? g_log : stderr);
}

void rt_fatal(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
#ifdef __ANDROID__
    va_list ap2;
    va_copy(ap2, ap);
    __android_log_vprint(ANDROID_LOG_FATAL, "ffd", fmt, ap2);
    va_end(ap2);
#endif
    fprintf(stderr, "FATAL: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
    ctx_t *c = t_ctx;
    if (c) {
        fprintf(stderr, "  x0=%llx x1=%llx x2=%llx x3=%llx lr=%llx sp=%llx (img %llx)\n",
                (unsigned long long)c->x[0], (unsigned long long)c->x[1], (unsigned long long)c->x[2],
                (unsigned long long)c->x[3], (unsigned long long)(c->x[30] - g_img),
                (unsigned long long)c->sp, (unsigned long long)g_img);
    }
    va_start(ap, fmt);
    char detail[700];
    vsnprintf(detail, sizeof detail, fmt, ap);
    va_end(ap);
    rt_fatal_end(detail);  /* saves.c: the log drained, the player told */
}

/* ------------------------------------------------------------------ host thunks */

#define MAX_THUNKS 8192
#ifdef FFD_REF
#define THUNK_STRIDE 32  /* ref build: each slot is a real arm64 stub (see ref_native.S) */
#else
#define THUNK_STRIDE 16
#endif
static guest_fn g_thunks[MAX_THUNKS];
static const char *g_thunk_names[MAX_THUNKS];
static int g_nthunks;
static uint8_t *g_thunk_region;

uint64_t host_thunk(guest_fn fn, const char *name) {
    if (!g_thunk_region) {
#ifdef _WIN32
        g_thunk_region = win32_reserve(MAX_THUNKS * THUNK_STRIDE, 0);
        if (!g_thunk_region) rt_fatal("thunk region");
#elif defined(FFD_REF)
        g_thunk_region = mmap(NULL, MAX_THUNKS * THUNK_STRIDE, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (g_thunk_region == MAP_FAILED) rt_fatal("thunk region (RWX): %m");
#else
        g_thunk_region = mmap(NULL, MAX_THUNKS * THUNK_STRIDE, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (g_thunk_region == MAP_FAILED) rt_fatal("thunk region");
#endif
    }
    for (int i = 0; i < g_nthunks; i++)
        if (g_thunks[i] == fn) return (uint64_t)(g_thunk_region + i * THUNK_STRIDE);
    if (g_nthunks == MAX_THUNKS) rt_fatal("out of thunks");
    g_thunks[g_nthunks] = fn;
    g_thunk_names[g_nthunks] = name;
#ifdef FFD_REF
    {   /* mov w16, #idx; ldr x17, <literal at +16>; br x17; nop; .quad ffd_ref_entry */
        uint32_t *w = (uint32_t *)(g_thunk_region + g_nthunks * THUNK_STRIDE);
        w[0] = 0x52800010u | ((uint32_t)g_nthunks << 5);
        w[1] = 0x58000000u | (3u << 5) | 17u;
        w[2] = 0xd61f0220u;
        w[3] = 0xd503201fu;
        *(uint64_t *)(w + 4) = (uint64_t)(uintptr_t)ffd_ref_entry;
        __builtin___clear_cache((char *)w, (char *)w + THUNK_STRIDE);
    }
#endif
    return (uint64_t)(g_thunk_region + (g_nthunks++) * THUNK_STRIDE);
}

const char *thunk_name(uint64_t addr) {
    if (!g_thunk_region || addr < (uint64_t)g_thunk_region ||
        addr >= (uint64_t)g_thunk_region + MAX_THUNKS * THUNK_STRIDE)
        return NULL;
    return g_thunk_names[(addr - (uint64_t)g_thunk_region) / THUNK_STRIDE];
}

/* ------------------------------------------------------------------ indirect calls */

#ifdef FFD_REF
/* Native call into the original code (an address in the image, or a thunk stub): arguments from the ctx's
 * x0-x7, x8 and q0-q7, result x0, x1, q0-q3 back into the ctx. No stack arguments (no caller needs them). */
static void ref_native_call(ctx_t *c, uint64_t t) {
    ref_frame_t f;
    memset(&f, 0, sizeof f);
    for (int i = 0; i < 8; i++) { f.x[i] = c->x[i]; memcpy(f.q[i], &c->v[i], 16); }
    f.x8 = c->x[8];
    ffd_ref_call(&f, t);
    c->x[0] = f.x[0];
    c->x[1] = f.x[1];
    for (int i = 0; i < 4; i++) memcpy(&c->v[i], f.q[i], 16);
}

/* Entered from ffd_ref_entry (a native call to an import stub): rebuild a ctx for the shim, run it, hand x0, x1,
 * q0-q3 back. t_ctx is the thread's current ctx for shims that call back into the guest (qsort comparators). */
void ffd_ref_dispatch(ref_frame_t *f, unsigned idx) {
    ctx_t c;
    memset(&c, 0, sizeof c);
    for (int i = 0; i < 8; i++) { c.x[i] = f->x[i]; memcpy(&c.v[i], f->q[i], 16); }
    c.x[8] = f->x8;
    c.sp = f->sp;
    c.x[30] = f->lr;
    c.x[29] = *(const uint64_t *)((const uint8_t *)f + 224);  /* the native caller's fp (ffd_ref_entry saved it above the frame), so
                                                                 shims can walk the guest call stack (imports_gl.c in_load_chip_image) */
    ctx_t *prev = t_ctx;
    ctx_set_current(&c);
    if (g_trace_imports) rt_log("[call] %s\n", g_thunk_names[idx]);
    g_thunks[idx](&c);
    t_ctx = prev;
    f->x[0] = c.x[0];
    f->x[1] = c.x[1];
    for (int i = 0; i < 4; i++) memcpy(f->q[i], &c.v[i], 16);
}

void call_indirect(ctx_t *c, uint64_t t) { ref_native_call(c, t); }
#else
static guest_fn find_func(uint64_t off) {
    size_t lo = 0, hi = g_functable_len;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (g_functable[mid].off < off) lo = mid + 1;
        else hi = mid;
    }
    if (lo < g_functable_len && g_functable[lo].off == off) return g_functable[lo].fn;
    for (size_t i = 0; i < g_plttable_len; i++)
        if (g_plttable[i].off == off) return g_plttable[i].fn;
    return NULL;
}

void call_indirect(ctx_t *c, uint64_t t) {
    if (t >= g_img && t < g_img + g_img_size) {
        guest_fn f = find_func(t - g_img);
        if (!f) rt_fatal("indirect call to %#llx (image +%#llx): not a function start",
                         (unsigned long long)t, (unsigned long long)(t - g_img));
        f(c);
        return;
    }
    if (g_thunk_region && t >= (uint64_t)g_thunk_region &&
        t < (uint64_t)g_thunk_region + MAX_THUNKS * THUNK_STRIDE) {
        int i = (int)((t - (uint64_t)g_thunk_region) / THUNK_STRIDE);
        if (g_trace_imports) rt_log("[call] %s\n", g_thunk_names[i]);
        g_thunks[i](c);
        return;
    }
    rt_fatal("indirect call to %#llx: outside the image and the thunks", (unsigned long long)t);
}
#endif

void unresolved_br(ctx_t *c, uint64_t at, uint64_t target) {
    (void)c;
    rt_fatal("jump table at +%#llx went to %#llx (not in the table)", (unsigned long long)at,
             (unsigned long long)target);
}

void guest_trap(ctx_t *c, uint64_t at) {
    (void)c;
    rt_fatal("guest trap (udf/brk) at +%#llx", (unsigned long long)at);
}

void guest_unimpl(ctx_t *c, uint64_t at) {
    (void)c;
    rt_fatal("unimplemented instruction at +%#llx", (unsigned long long)at);
}

/* ------------------------------------------------------------------ contexts */

#define GUEST_STACK (8u << 20)

ctx_t *ctx_new(void) {
    ctx_t *c = calloc(1, sizeof *c);
#ifdef FFD_REF
    uint8_t *stk = malloc(16);  /* native code runs on the real thread stack */
#else
    uint8_t *stk = malloc(GUEST_STACK);
#endif
    uint8_t *tls = calloc(1, 256);
    if (!c || !stk || !tls) rt_fatal("ctx alloc");
    c->stack_lo = (uint64_t)stk;
    c->stack_hi = (uint64_t)stk + GUEST_STACK;
    c->sp = c->stack_hi & ~15ull;
    uint64_t guard = 0x5f1e1dcafe0d0d1eull ^ (uint64_t)(uintptr_t)c;
    memcpy(tls + 0x28, &guard, 8);    /* Android stack-protector canary slot */
    c->tpidr = (uint64_t)tls;
    return c;
}

/* Guest FP environment. Android starts every thread with FPCR = 0 (round to nearest, no flush-to-zero, no default
 * NaN, AH = 0). On an arm64 host the generated C runs on the real FPU, so make sure the host thread has the same:
 * Apple Silicon has FEAT_AFP, and AH = 1 would change NaN signs and min/max NaN priority. Checked at thread start
 * and on every host -> guest entry, in case host code (driver, audio, SDL) changed it in between. x86-64 hosts
 * keep their default MXCSR (round to nearest, no FTZ/DAZ), which matches. */
static inline void fp_env_guest(void) {
#if defined(__aarch64__)
    uint64_t fpcr;
    __asm__ volatile("mrs %0, fpcr" : "=r"(fpcr));
    if (fpcr) __asm__ volatile("msr fpcr, %0" : : "r"((uint64_t)0));
#endif
}

ctx_t *ctx_current(void) { return t_ctx; }
void ctx_set_current(ctx_t *c) { t_ctx = c; fp_env_guest(); }

uint64_t guest_call(ctx_t *c, uint64_t addr, int n, const uint64_t *args) {
    fp_env_guest();
    for (int i = 0; i < n && i < 8; i++) c->x[i] = args[i];
    uint64_t saved_lr = c->x[30];
    call_indirect(c, addr);
    c->x[30] = saved_lr;
    return c->x[0];
}

/* ------------------------------------------------------------------ loader */

static uint8_t *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)n);
    if (fread(b, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(b); return NULL; }
    fclose(f);
    *len = (size_t)n;
    return b;
}

static uint64_t g_init_array, g_init_array_sz;
static Elf64_Sym *g_dynsym;
static size_t g_ndynsym;
static const char *g_dynstr;

uint64_t image_symbol(const char *name) {
    for (size_t i = 0; i < g_ndynsym; i++)
        if (g_dynsym[i].st_shndx != SHN_UNDEF && !strcmp(g_dynstr + g_dynsym[i].st_name, name))
            return g_img + g_dynsym[i].st_value;
    return 0;
}

int image_load(const char *path) {
    size_t len;
    uint8_t *file = read_file(path, &len);
    if (!file) { rt_log("cannot read %s\n", path); return -1; }
    Elf64_Ehdr *eh = (Elf64_Ehdr *)file;
    if (memcmp(eh->e_ident, ELFMAG, SELFMAG) || eh->e_machine != EM_AARCH64) {
        rt_log("%s: not an AArch64 ELF\n", path);
        return -1;
    }
    Elf64_Phdr *ph = (Elf64_Phdr *)(file + eh->e_phoff);
    uint64_t hi = 0;
    for (int i = 0; i < eh->e_phnum; i++)
        if (ph[i].p_type == PT_LOAD && ph[i].p_vaddr + ph[i].p_memsz > hi) hi = ph[i].p_vaddr + ph[i].p_memsz;
    g_img_size = (hi + 0xffff) & ~0xffffull;
#ifdef _WIN32
    void *base = win32_reserve(g_img_size, 1);
    if (!base) rt_fatal("VirtualAlloc image");
#else
    void *base = mmap(NULL, g_img_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (base == MAP_FAILED) rt_fatal("mmap image");
#endif
    g_img = (uint64_t)base;
    Elf64_Dyn *dyn = NULL;
    for (int i = 0; i < eh->e_phnum; i++) {
        if (ph[i].p_type == PT_LOAD) memcpy((uint8_t *)base + ph[i].p_vaddr, file + ph[i].p_offset, ph[i].p_filesz);
        if (ph[i].p_type == PT_DYNAMIC) dyn = (Elf64_Dyn *)(file + ph[i].p_offset);
    }
    uint64_t rela = 0, relasz = 0, jmprel = 0, pltrelsz = 0, symtab = 0, strtab = 0;
    for (Elf64_Dyn *d = dyn; d && d->d_tag != DT_NULL; d++) {
        switch (d->d_tag) {
        case DT_RELA: rela = d->d_un.d_ptr; break;
        case DT_RELASZ: relasz = d->d_un.d_val; break;
        case DT_JMPREL: jmprel = d->d_un.d_ptr; break;
        case DT_PLTRELSZ: pltrelsz = d->d_un.d_val; break;
        case DT_SYMTAB: symtab = d->d_un.d_ptr; break;
        case DT_STRTAB: strtab = d->d_un.d_ptr; break;
        case DT_INIT_ARRAY: g_init_array = d->d_un.d_ptr; break;
        case DT_INIT_ARRAYSZ: g_init_array_sz = d->d_un.d_val; break;
        }
    }
    Elf64_Sym *syms = (Elf64_Sym *)((uint8_t *)base + symtab);
    const char *strs = (const char *)base + strtab;
    int missing = 0;
    for (int pass = 0; pass < 2; pass++) {
        Elf64_Rela *r = (Elf64_Rela *)((uint8_t *)base + (pass ? jmprel : rela));
        size_t n = (pass ? pltrelsz : relasz) / sizeof(Elf64_Rela);
        for (size_t k = 0; k < n; k++) {
            uint32_t type = ELF64_R_TYPE(r[k].r_info), si = ELF64_R_SYM(r[k].r_info);
            uint64_t *where = (uint64_t *)((uint8_t *)base + r[k].r_offset);
            if (type == R_AARCH64_RELATIVE) { *where = g_img + r[k].r_addend; continue; }
            if (type != R_AARCH64_ABS64 && type != R_AARCH64_GLOB_DAT && type != R_AARCH64_JUMP_SLOT) {
                rt_log("unhandled relocation type %u\n", type);
                missing++;
                continue;
            }
            Elf64_Sym *s = &syms[si];
            if (s->st_shndx != SHN_UNDEF) { *where = g_img + s->st_value + r[k].r_addend; continue; }
            const char *name = strs + s->st_name;
            uint64_t v = import_resolve(name, ELF64_ST_TYPE(s->st_info) == STT_OBJECT);
            if (!v) {
                if (ELF64_ST_BIND(s->st_info) != STB_WEAK) { rt_log("unresolved import %s\n", name); missing++; }
                continue;
            }
            *where = v + r[k].r_addend;
        }
    }
    Elf64_Shdr *sh = (Elf64_Shdr *)(file + eh->e_shoff);
    for (int i = 0; i < eh->e_shnum; i++)
        if (sh[i].sh_type == SHT_DYNSYM) {
            g_dynsym = (Elf64_Sym *)((uint8_t *)base + sh[i].sh_addr);
            g_ndynsym = sh[i].sh_size / sizeof(Elf64_Sym);
            g_dynstr = strs;
        }
    free(file);
#ifdef FFD_REF
    /* the original code runs from this mapping: executable (and writable, the data segments share pages with it) */
    if (mprotect(base, g_img_size, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) rt_fatal("mprotect image RWX: %m");
    __builtin___clear_cache((char *)base, (char *)base + g_img_size);
#endif
    rt_log("image %s at %#llx, %#llx bytes, %d unresolved\n", path, (unsigned long long)g_img,
           (unsigned long long)g_img_size, missing);
    return missing ? -1 : 0;
}

void image_run_init_array(ctx_t *c) {
    uint64_t *arr = (uint64_t *)(g_img + g_init_array);
    for (uint64_t i = 0; i < g_init_array_sz / 8; i++) {
        if (arr[i] && arr[i] != ~0ull) guest_call(c, arr[i], 0, NULL);
    }
}

