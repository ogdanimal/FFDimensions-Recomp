/* ELF32 (ARM, REL) loader for libjniproxy.so 1.1.3: segments at G_IMAGE_BASE + vaddr, relocations (RELATIVE, ABS32,
 * GLOB_DAT, JUMP_SLOT), imports bound to host shim stubs or host-owned guest data, then init_array. */
#include "g32.h"
#include "../runtime/sha256.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint32_t name, value, size; uint8_t info, other; uint16_t shndx; } sym32;

static uint8_t *g_file;
static size_t g_file_n;
static uint32_t g_exec_lo[4], g_exec_hi[4];  /* executable PT_LOAD segments, guest addresses [lo, hi) */
static int g_nexec;
static const sym32 *g_syms;
static uint32_t g_nsyms;
static const char *g_strs;
static uint32_t g_init_array, g_init_array_sz;

static void missing_import(g32 *c) {
    const char *n = g32_stub_name(c->r[15] - 4);
    g32_fatal("call to import %s: no shim", n ? n : "?");
}

static gaddr find_import(const char *name, int is_func) {
    if (!is_func) {
        gaddr d = g32_import_data(name);
        if (!d) g32_log("no host data for %s\n", name);
        return d;
    }
    const g32_import *tabs[] = {g32_imports_libc, g32_imports_gl, g32_imports_sl};
    for (int t = 0; t < 3; t++)
        for (const g32_import *d = tabs[t]; d->name; d++)
            if (!strcmp(d->name, name)) return g32_stub(d->fn, d->name);
    g32_log("no shim for import %s\n", name);
    return g32_stub(missing_import, strdup(name));
}

static gaddr g_symval_cache_n;
static gaddr *g_symval;  /* resolved value per dynsym index (0 = not yet) */

static gaddr sym_value(uint32_t i) {
    if (i == 0) return 0;
    if (g_symval[i]) return g_symval[i];
    const sym32 *s = &g_syms[i];
    const char *name = g_strs + s->name;
    gaddr v;
    if (s->shndx != 0) v = IMG32(s->value);
    else v = find_import(name, (s->info & 15) == 2 /* STT_FUNC */ || (s->info & 15) == 0);
    g_symval[i] = v;
    return v;
}

static void apply_rel(uint32_t off, uint32_t sz) {
    for (uint32_t p = 0; p + 8 <= sz; p += 8) {
        uint32_t r_off, r_info;
        memcpy(&r_off, g_file + off + p, 4);  /* REL tables sit in the first LOAD segment: file offset = vaddr */
        memcpy(&r_info, g_file + off + p + 4, 4);
        gaddr at = IMG32(r_off);
        uint32_t type = r_info & 0xff, si = r_info >> 8;
        switch (type) {
        case 23: gst32(at, gld32(at) + G_IMAGE_BASE); break;      /* R_ARM_RELATIVE */
        case 2: gst32(at, gld32(at) + sym_value(si)); break;      /* R_ARM_ABS32 */
        case 21: case 22: gst32(at, sym_value(si)); break;        /* GLOB_DAT, JUMP_SLOT */
        default: g32_fatal("relocation type %u at %#x", type, r_off);
        }
    }
}

int g32_image_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) { g32_log("cannot open %s\n", path); return -1; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    g_file = malloc((size_t)n);
    if (fread(g_file, 1, (size_t)n, f) != (size_t)n) { fclose(f); return -1; }
    fclose(f);
    g_file_n = (size_t)n;
    if (memcmp(g_file, "\x7f" "ELF\x01\x01", 6) || *(uint16_t *)(g_file + 18) != 40) { g32_log("%s: not an ELF32 ARM file\n", path); return -1; }
    uint32_t phoff = *(uint32_t *)(g_file + 28), shoff = *(uint32_t *)(g_file + 32);
    uint16_t phnum = *(uint16_t *)(g_file + 44), shnum = *(uint16_t *)(g_file + 48);
    uint32_t dyn_off = 0, dyn_sz = 0;
    for (int i = 0; i < phnum; i++) {
        const uint32_t *ph = (const uint32_t *)(g_file + phoff + 32 * i);
        uint32_t type = ph[0], off = ph[1], vaddr = ph[2], filesz = ph[4], memsz = ph[5];
        if (type == 1) {  /* PT_LOAD */
            memcpy(G2H(IMG32(vaddr)), g_file + off, filesz);
            memset((uint8_t *)G2H(IMG32(vaddr)) + filesz, 0, memsz - filesz);
            if ((ph[6] & 1) && g_nexec < 4) { g_exec_lo[g_nexec] = IMG32(vaddr); g_exec_hi[g_nexec++] = IMG32(vaddr) + memsz; }  /* PF_X */
            g32_log("LOAD %#x..%#x (file %#x bytes)\n", vaddr, vaddr + memsz, filesz);
        } else if (type == 2) { dyn_off = off; dyn_sz = ph[4]; }
    }
    /* dynsym via the section headers (present in the file; DT_HASH would give the same count) */
    for (int i = 0; i < shnum; i++) {
        const uint32_t *sh = (const uint32_t *)(g_file + shoff + 40 * i);
        if (sh[1] == 11) {  /* SHT_DYNSYM */
            g_syms = (const sym32 *)(g_file + sh[4]);
            g_nsyms = sh[5] / 16;
            const uint32_t *str = (const uint32_t *)(g_file + shoff + 40 * sh[6]);
            g_strs = (const char *)(g_file + str[4]);
        }
    }
    if (!g_syms || !dyn_off) { g32_log("%s: no dynsym/dynamic\n", path); return -1; }
    g_symval = calloc(g_nsyms, sizeof *g_symval);
    uint32_t rel = 0, relsz = 0, jmprel = 0, pltsz = 0;
    for (uint32_t p = 0; p + 8 <= dyn_sz; p += 8) {
        int32_t tag;
        uint32_t v;
        memcpy(&tag, g_file + dyn_off + p, 4);
        memcpy(&v, g_file + dyn_off + p + 4, 4);
        switch (tag) {
        case 17: rel = v; break;
        case 18: relsz = v; break;
        case 23: jmprel = v; break;
        case 2: pltsz = v; break;
        case 25: g_init_array = v; break;
        case 27: g_init_array_sz = v; break;
        case 12: case 13: g32_log("DT_INIT/FINI present (ignored)\n"); break;
        }
    }
    apply_rel(rel, relsz);
    apply_rel(jmprel, pltsz);
    g32_log("relocated: REL %u, PLT %u entries; %u symbols\n", relsz / 8, pltsz / 8, g_nsyms);
    (void)g_symval_cache_n;
    return 0;
}

/* SHA-256 of the loaded library file (lowercase hex), computed once on first use: the JIT warm list's header (cpu.cpp) */
const char *g32_image_sha256(void) {
    static char hex[65];
    if (!hex[0] && g_file) {
        sha256_t s;
        sha256_init(&s);
        sha256_update(&s, g_file, g_file_n);
        sha256_hex(&s, hex);
    }
    return hex;
}

int g32_image_exec(uint32_t pc) {
    for (int i = 0; i < g_nexec; i++)
        if (pc >= g_exec_lo[i] && pc < g_exec_hi[i]) return 1;
    return 0;
}

gaddr g32_image_symbol(const char *name) {
    for (uint32_t i = 1; i < g_nsyms; i++)
        if (g_syms[i].shndx && !strcmp(g_strs + g_syms[i].name, name)) return IMG32(g_syms[i].value);
    return 0;
}

void g32_image_run_init(g32 *c) {
    for (uint32_t i = 0; i < g_init_array_sz / 4; i++) {
        gaddr fn = gld32(IMG32(g_init_array) + 4 * i);
        if (fn && fn != 0xffffffffu) {
            g32_log("init_array[%u] = %#x\n", i, fn - G_IMAGE_BASE);
            g32_call(c, fn, 0, NULL);
        }
    }
}
