/* edgeload: builds the edgefill tables (edgefill.c) from the user's main.obb on a background thread and answers per outside cell
 * (edgeload.h). Both engines' obbs are FFDL one-pack archives (tools: obb-extract.py; MtxFileManager::CreateFileTable_ModeOnePack):
 * every byte but the magic XORed with 0x14, a pack offset table, pack 0 = the file table (24-byte entries, names in a string block). */
#include "win32.h"
#ifndef _WIN32
#include <pthread.h>
#endif
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "edgefill.h"
#include "edgeload.h"
#include "testhooks.h"
#include "../host/anycore.h"

void rt_log(const char *fmt, ...);  /* each engine defines it */

#define OBB_KEY 0x14

typedef struct {
    FILE *f;
    uint32_t *packs;
    uint32_t npacks;
    uint8_t *table;
    uint32_t tlen, entries, names, count;
} obb_t;

static int obb_get(obb_t *o, uint32_t off, void *dst, uint32_t n) {
    if (fseek(o->f, (long)off, SEEK_SET) != 0 || fread(dst, 1, n, o->f) != n) return -1;
    for (uint32_t i = 0; i < n; i++) ((uint8_t *)dst)[i] ^= OBB_KEY;
    return 0;
}
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static void obb_close(obb_t *o) {
    if (o->f) fclose(o->f);
    free(o->packs); free(o->table);
    memset(o, 0, sizeof *o);
}
static int obb_open(obb_t *o, const char *path) {
    memset(o, 0, sizeof *o);
    uint8_t h[12];
    if (!(o->f = fopen(path, "rb")) || fread(h, 1, 4, o->f) != 4 || memcmp(h, "FFDL", 4) || obb_get(o, 4, h, 8)) goto fail;
    o->npacks = le32(h + 4);
    if (o->npacks == 0 || o->npacks > 4096 || !(o->packs = malloc((o->npacks + 1) * 4u))) goto fail;
    uint8_t *pk = malloc((o->npacks + 1) * 4u);
    if (!pk || obb_get(o, 12, pk, (o->npacks + 1) * 4u)) { free(pk); goto fail; }
    for (uint32_t i = 0; i <= o->npacks; i++) o->packs[i] = le32(pk + 4 * i);
    free(pk);
    if (o->packs[1] <= o->packs[0]) goto fail;
    o->tlen = o->packs[1] - o->packs[0];
    if (o->tlen < 16 || o->tlen > (64u << 20) || !(o->table = malloc(o->tlen)) || obb_get(o, o->packs[0], o->table, o->tlen)) goto fail;
    if (memcmp(o->table, "FFDL", 4)) goto fail;
    o->entries = le32(o->table + 4); o->names = le32(o->table + 8);
    if ((uint64_t)o->entries + 4 > o->tlen || o->names >= o->tlen) goto fail;
    o->count = le32(o->table + o->entries);
    if ((uint64_t)o->entries + 4 + (uint64_t)o->count * 24 > o->tlen) goto fail;
    return 0;
fail:
    obb_close(o);
    return -1;
}
static int obb_find(obb_t *o, const char *name, uint32_t *at, uint32_t *len) {  /* 0 = found */
    size_t nl = strlen(name);
    for (uint32_t i = 0; i < o->count; i++) {
        const uint8_t *e = o->table + o->entries + 4 + (size_t)i * 24;
        uint32_t no = o->names + le32(e);
        if (no >= o->tlen || o->table[no] != nl || no + 1 + nl > o->tlen || memcmp(o->table + no + 1, name, nl)) continue;
        uint32_t size = le32(e + 4), pack = le32(e + 12), off = le32(e + 16);
        if (pack >= o->npacks || size > (256u << 20)) return -1;
        *at = o->packs[pack] + off;
        *len = size;
        return 0;
    }
    return -1;
}
/* ef_files.read: a whole file by name, malloc'd */
static uint8_t *obb_read(void *u, const char *name, size_t *len) {
    obb_t *o = u;
    uint32_t at, size;
    if (obb_find(o, name, &at, &size)) return NULL;
    uint8_t *d = malloc(size ? size : 1);
    if (!d || obb_get(o, at, d, size)) { free(d); return NULL; }
    *len = size;
    return d;
}

/* the same reader for other host users (pix2010.c, the Pixel mode import): open / read a file by name / close */
void *ffobb_open(const char *path) {
    obb_t *o = malloc(sizeof *o);
    if (o && obb_open(o, path) == 0) return o;
    free(o);
    return NULL;
}
void *ffobb_list(const char *path) {
    obb_t *o = ffobb_open(path);
    if (o) { fclose(o->f); o->f = NULL; }
    return o;
}
/* the archive opens and is not cut off: its last pack ends inside the file (a changed archive that is whole passes) */
int ffobb_whole(const char *path) {
    obb_t o;
    if (obb_open(&o, path) != 0) return 0;
    int ok = fseek(o.f, 0, SEEK_END) == 0 && ftell(o.f) >= (long)o.packs[o.npacks];
    obb_close(&o);
    return ok;
}
uint8_t *ffobb_read(void *h, const char *name, size_t *len) { return h ? obb_read(h, name, len) : NULL; }
int ffobb_find(void *h, const char *name, int64_t *at, size_t *len) {
    uint32_t a, n;
    if (!h || obb_find(h, name, &a, &n)) return -1;
    *at = a; *len = n;
    return 0;
}
void ffobb_close(void *h) { if (h) { obb_close(h); free(h); } }

static _Atomic(ef_tables *) g_ef;
static double rt_now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6; }
static char g_obb[1024];

void (*edge_first)(const char *obb);
static void *build_main(void *arg) {
    (void)arg;
    anycore();
    /* the outdoor sets as B80 judged them (docs/decomp/B80-EDGE-FILL.md, by eye): fill lines and wall completion (B83) */
    static const uint8_t outdoor[] = {0, 2, 5, 9, 10, 12, 13, 15, 24, 26, 27, 28, 35, 39, 40, 46, 47, 48, 50, 51, 54, 58, 59, 63, 64, 65,
                                      67, 70, 72, 74, 75, 76, 77, 78, 79};
    obb_t o;
    double t0 = rt_now_ms();
    if (edge_first) edge_first(g_obb);
    if (obb_open(&o, g_obb) != 0) { rt_log("edgefill: cannot read %s, map edges as before\n", g_obb); return NULL; }
    ef_files fs = {obb_read, &o};
    ef_config cfg = {outdoor, (int)sizeof outdoor, 1};
    ef_tables *t = ef_build(&fs, &cfg);
    obb_close(&o);
    if (!t) { rt_log("edgefill: build failed, map edges as before\n"); return NULL; }
    rt_log("edgefill: tables ready in %.0f ms\n", rt_now_ms() - t0);
    const char *dump = test_getenv("FFD_EDGEFILL_DUMP");  /* TEST: edgefill.py's three tsvs into that folder (outside git) */
    if (dump && *dump) rt_log("edgefill: dump to %s: %s\n", dump, ef_dump_tsv(t, dump) == 0 ? "ok" : "failed");
    atomic_store(&g_ef, t);
    return NULL;
}

const char *edge_obb(void) { return g_obb; }
static int started;
void edge_obb_hint(const char *obb_path) { if (!started && obb_path) snprintf(g_obb, sizeof g_obb, "%s", obb_path); }
void edge_start(const char *obb_path) {
    if (started || !obb_path || !*obb_path) return;
    started = 1;
    snprintf(g_obb, sizeof g_obb, "%s", obb_path);
    if (test_getenv("FFD_NO_EDGEFILL")) return;
    pthread_t th;
    if (pthread_create(&th, NULL, build_main, NULL) != 0) rt_log("edgefill: no thread, map edges as before\n");
}

int edge_kept(int scen, int map, int side) { const ef_tables *t = atomic_load(&g_ef); return t && ef_kept(t, scen, map) >> side & 1; }
int edge_cell(int scen, int map, int layer, int w, int h, int col, int row, int set0, int set1, uint32_t *cell) {
    const ef_tables *t = atomic_load(&g_ef);
    if (!t || w <= 0 || h <= 0) return 0;
    int outx = col < 0 || col >= w, outy = row < 0 || row >= h;
    if (!outx && !outy) return 0;
    uint16_t key = ef_outside(t, scen, map, layer, w, h, col, row);  /* every outside cell, corners and see-through roof corners included (edgefill.h) */
    if (key == EF_GAME) return 3;
    if (key == EF_EMPTY) { *cell = 0; return 1; }
    int set = key >> 8, slot = set0 >= 0 && (set0 & 255) == set ? 0 : set1 >= 0 && (set1 & 255) == set ? 1 : -1;
    if (slot < 0) return 3;
    *cell = (uint32_t)slot << 8 | (key & 255u);
    return 1;
}
