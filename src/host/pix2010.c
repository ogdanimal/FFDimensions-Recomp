/* Pixel mode import, see pix2010.h. The 2010 formats (B104 / B105, docs/decomp/B104-FFL2010.md, B105-PIXEL-COVERAGE.md):
 *   .sp  = 64-byte emulator header (or none) + the 800,000-byte DoJa scratchpad; at 16804: be32 n, 4 bytes, u8 flags, n bytes of
 *          directory (flags & 1: a zip with one entry "0"): be16 count, count x 13-byte records {be32 name off, be32 data off, 4, u8
 *          flags}; data base = 16804 + 9 + n; flags & 1 = the file is a zip with one entry.
 *   .dat = pack: be32 offset table (first offset = the table's size), entries back to back.
 *   ic   = "ic", be16 W, H, u8 colours, palette (B, G, R), tile map (1 byte / tile if W*H < 4096 else 2; 0x80 / 0x8000 h-flip, 0x40 /
 *          0x4000 v-flip; 0xFF = no map), 8x8 tiles at 4 bpp (<= 16 colours) or 8 bpp. Index 0 = clear.
 *   GIF  = Chapter 1 (1.0.0) monsters.  Palette swaps = 48-byte (R, G, B x 16) entries after a character / monster image; chipset
 *          palettes = raw R, G, B entries after the chipset image. Swap k (k 0 = the image's own) = 1.2.0 file _<k>.
 *   boot_data.dat: map index at be32 @36, chipset index at be32 @48 (the 1.2.0 mpkh layout: 4 bytes, widths, groups).
 *   Ids: chipset id = 1.2.0 mc<id>, chpk entry = fldchr<id>, ene entry = mon<id>.
 * Output (B105 5.1): for every 1.2.0 file the dumps cover, an image of the 1.2.0 TEXTURE size (what the game uploads) with the 2010
 * pixels at 2x nearest: map sheets as they are; character frames re-laid into 1.2.0's 50-unit cells (B105 frame map, B106 placement at
 * (9, 1) in the cell); monsters exactly 2x from the top-left, or bottom-centred when redrawn. The engine swaps the upload by file name (gl1).
 * Every read is bounds-checked: the files are the player's, untrusted. */
#include "pix2010.h"
#include "datadir.h"
#include "artstore.h"  /* checked writes, the swap */
#include "../runtime/edgeload.h"
#include "../runtime/sha256.h"
#include "../runtime/testhooks.h"
#include "../third_party/stb/stb_image.h"        /* declarations: the implementation is in jni.c */
#include "../third_party/stb/stb_image_write.h"  /* declarations: the implementation is in gl1.cpp */
#include "../runtime/pixpack.h"  /* pixpack_cat_of, PXC_* */

#include <SDL3/SDL.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "detmath.h"  /* owner 12-21: the same colour results on every platform: the C library's versions differ in the last bit */
#define cbrt det_cbrt
#define pow det_pow
#define exp det_exp
#define atan2 det_atan2
#define sin det_sin
#define cos det_cos

#define SP_SIZE 800000
#define SP_DIR 16804
#define MAX_CH 16
#define MAX_ID 1024

/* ---- small helpers ---- */
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
static uint32_t le16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t rd_be(const uint8_t *p, int w) { uint32_t v = 0; for (int i = 0; i < w; i++) v = v << 8 | p[i]; return v; }

typedef struct { uint8_t *d; size_t n; } buf_t;
static void buf_free(buf_t *b) { free(b->d); b->d = NULL; b->n = 0; }

/* player texts name no internal path (M's RP5 test, 12-17: a folder without downloads showed ".../files/pix-src"); the log does */
#define NO_FILES "No Final Fantasy Legends (i-mode) files found"
#define NO_WRITE AS_NO_WRITE
#define NO_SWAP AS_NO_SWAP
static char *g_msg; static size_t g_msgn, g_msgl;
static void say(const char *f, ...) {
    char line[512];
    va_list ap; va_start(ap, f); vsnprintf(line, sizeof line, f, ap); va_end(ap);
    SDL_Log("pix2010: %s", line);
    if (g_msg && g_msgl + 1 < g_msgn) { int k = snprintf(g_msg + g_msgl, g_msgn - g_msgl, "%s\n", line); if (k > 0) g_msgl += (size_t)k; if (g_msgl >= g_msgn) g_msgl = g_msgn - 1; }
}

/* a zip's entry (want NULL: the one named "0", else the first): stored or deflate (stb's raw inflate), via the central directory */
static int unzip_entry(const uint8_t *z, size_t n, const char *want, buf_t *out) {
    if (n < 22) return -1;
    size_t e = n - 22;
    for (;; e--) { if (le32(z + e) == 0x06054b50) break; if (e == 0 || n - e > 22 + 65535) return -1; }
    uint32_t cnt = le16(z + e + 10), cdo = le32(z + e + 16);
    size_t p = cdo, pick = (size_t)-1;
    for (uint32_t i = 0; i < cnt; i++) {
        if (p + 46 > n || le32(z + p) != 0x02014b50) return -1;
        uint32_t nl = le16(z + p + 28), el = le16(z + p + 30), cl = le16(z + p + 32);
        if (p + 46 + nl > n) return -1;
        if (want ? nl == strlen(want) && !memcmp(z + p + 46, want, nl) : pick == (size_t)-1 || (nl == 1 && z[p + 46] == '0')) pick = p;
        p += 46 + nl + el + cl;
    }
    if (pick == (size_t)-1) return -1;
    uint32_t meth = le16(z + pick + 10), cs = le32(z + pick + 20), us = le32(z + pick + 24), lo = le32(z + pick + 42);
    if ((size_t)lo + 30 > n || le32(z + lo) != 0x04034b50 || us > (16u << 20)) return -1;
    size_t data = (size_t)lo + 30 + le16(z + lo + 26) + le16(z + lo + 28);
    if (data > n || cs > n - data) return -1;
    out->d = malloc(us ? us : 1); out->n = us;
    if (!out->d) return -1;
    if (meth == 0 && cs == us) { memcpy(out->d, z + data, us); return 0; }
    if (meth == 8 && stbi_zlib_decode_noheader_buffer((char *)out->d, (int)us, (const char *)z + data, (int)cs) == (int)us) return 0;
    buf_free(out);
    return -1;
}
static int unzip0(const uint8_t *z, size_t n, buf_t *out) { return unzip_entry(z, n, NULL, out); }

/* pack entries: count and [start, end) of entry i */
static int pack_count(const uint8_t *b, size_t n) {
    if (n < 8) return 0;
    uint32_t t = be32(b);
    if (t < 8 || t % 4 || t > n) return 0;
    uint32_t prev = 0;
    for (uint32_t i = 0; i < t; i += 4) { uint32_t o = be32(b + i); if (o < prev || o > n) return 0; prev = o; }
    return (int)(t / 4) - 1;
}
static void pack_ent(const uint8_t *b, int i, uint32_t *s, uint32_t *e) { *s = be32(b + 4 * i); *e = be32(b + 4 * i + 4); }

/* ---- images (indexed) ---- */
typedef struct { int w, h, nc; uint8_t pal[256][3]; uint8_t *px; } img_t;
static void img_free(img_t *m) { free(m->px); m->px = NULL; }

static int ic_decode(const uint8_t *b, size_t n, img_t *m) {
    memset(m, 0, sizeof *m);
    if (n < 8 || b[0] != 'i' || b[1] != 'c') return -1;
    int w = (int)be16(b + 2), h = (int)be16(b + 4), nc = b[6];
    if (w <= 0 || h <= 0 || w > 1024 || h > 1024 || w % 8 || h % 8) return -1;
    int bpp = nc <= 16 ? 4 : 8, tb = bpp * 8, big = w * h >= 4096, tw = w / 8, th = h / 8;
    size_t p = 7;
    if (p + 3u * nc + 1 > n) return -1;
    for (int k = 0; k < nc; k++, p += 3) { m->pal[k][0] = b[p + 2]; m->pal[k][1] = b[p + 1]; m->pal[k][2] = b[p]; }
    m->nc = nc;
    int has_map = b[p] != 0xFF;
    size_t data = has_map ? p + (size_t)tw * th * (big ? 2 : 1) : p + 1;
    if (data > n) return -1;
    if (!(m->px = calloc((size_t)w * h, 1))) return -1;
    m->w = w; m->h = h;
    int seq = 0;
    for (int ty = 0; ty < th; ty++)
        for (int tx = 0; tx < tw; tx++) {
            int ti, hf = 0, vf = 0;
            if (!has_map) ti = seq++;
            else if (big) { uint32_t v = be16(b + p); p += 2; ti = (int)(v & 0x3fff); hf = (v & 0x8000) != 0; vf = (v & 0x4000) != 0; }
            else { uint32_t v = b[p++]; ti = (int)(v & 63); hf = (v & 128) != 0; vf = (v & 64) != 0; }
            size_t q = data + (size_t)tb * ti;
            if (q + (size_t)tb > n) { img_free(m); return -1; }
            for (int r = 0; r < 8; r++) {
                int y = ty * 8 + (vf ? 7 - r : r);
                uint8_t row[8];
                if (bpp == 4) for (int k = 0; k < 4; k++) { uint8_t c = b[q++]; row[2 * k] = c >> 4; row[2 * k + 1] = c & 15; }
                else { memcpy(row, b + q, 8); q += 8; }
                for (int x = 0; x < 8; x++) m->px[(size_t)y * w + tx * 8 + x] = row[hf ? 7 - x : x];
            }
        }
    return 0;
}

/* GIF (Chapter 1 monsters): the first image, its own LZW (indices kept for the palette swaps) */
static int gif_decode(const uint8_t *b, size_t n, img_t *m) {
    memset(m, 0, sizeof *m);
    if (n < 13 || memcmp(b, "GIF", 3)) return -1;
    int w = (int)le16(b + 6), h = (int)le16(b + 8), f = b[10];
    if (w <= 0 || h <= 0 || w > 1024 || h > 1024) return -1;
    size_t p = 13;
    if (f & 0x80) { int k = 1 << ((f & 7) + 1); if (p + 3u * k > n) return -1; for (int i = 0; i < k; i++) memcpy(m->pal[i], b + p + 3 * i, 3); m->nc = k; p += 3u * k; }
    for (;;) {
        if (p >= n) return -1;
        if (b[p] == 0x21) { p += 2; while (p < n && b[p]) p += b[p] + 1u; p++; continue; }
        if (b[p] != 0x2C || p + 10 > n) return -1;
        int x0 = (int)le16(b + p + 1), y0 = (int)le16(b + p + 3), iw = (int)le16(b + p + 5), ih = (int)le16(b + p + 7), fl = b[p + 9];
        p += 10;
        if (fl & 0x80) { int k = 1 << ((fl & 7) + 1); if (p + 3u * k > n) return -1; for (int i = 0; i < k; i++) memcpy(m->pal[i], b + p + 3 * i, 3); m->nc = k; p += 3u * k; }
        if (p >= n || x0 + iw > w || y0 + ih > h) return -1;
        int mcs = b[p++], inter = (fl & 0x40) != 0;
        if (mcs < 2 || mcs > 8) return -1;
        size_t dl = 0, q = p;
        while (q < n && b[q]) { dl += b[q]; q += b[q] + 1u; }
        uint8_t *data = malloc(dl + 4);
        if (!data) return -1;
        for (dl = 0, q = p; q < n && b[q]; q += b[q] + 1u) { size_t k = b[q]; if (q + 1 + k > n) { free(data); return -1; } memcpy(data + dl, b + q + 1, k); dl += k; }
        memset(data + dl, 0, 4);
        /* LZW: prefix / suffix tables, output by walking back */
        static uint16_t pre[4096]; static uint8_t suf[4096], stk[4097];
        size_t total = (size_t)iw * ih, o = 0;
        uint8_t *out = calloc(total ? total : 1, 1);
        int clear = 1 << mcs, eoi = clear + 1, size = mcs + 1, next = clear + 2, prev = -1;
        uint8_t first = 0;
        for (size_t bit = 0; out && bit + (size_t)size <= dl * 8 && o < total;) {
            uint32_t v = (uint32_t)(data[bit >> 3] | data[(bit >> 3) + 1] << 8 | data[(bit >> 3) + 2] << 16) >> (bit & 7);
            int c = (int)(v & ((1u << size) - 1)); bit += (size_t)size;
            if (c == clear) { size = mcs + 1; next = clear + 2; prev = -1; continue; }
            if (c == eoi) break;
            int cur = c, sp = 0;
            if (prev < 0) { if (c >= clear) break; out[o++] = (uint8_t)c; first = (uint8_t)c; prev = c; continue; }
            if (c > next || (c == next && next >= 4096)) break;
            if (c == next) { stk[sp++] = first; cur = prev; }
            while (cur >= clear && sp < 4096) { stk[sp++] = suf[cur]; cur = pre[cur]; }
            stk[sp++] = (uint8_t)cur; first = (uint8_t)cur;
            while (sp > 0 && o < total) out[o++] = stk[--sp];
            if (next < 4096) { pre[next] = (uint16_t)prev; suf[next] = first; next++; if (next == (1 << size) && size < 12) size++; }
            prev = c;
        }
        free(data);
        if (!out) return -1;
        if (!(m->px = calloc((size_t)w * h, 1))) { free(out); return -1; }
        m->w = w; m->h = h;
        static const int pass_start[4] = {0, 4, 2, 1}, pass_step[4] = {8, 8, 4, 2};
        int row = 0;
        for (int ps = 0; ps < (inter ? 4 : 1); ps++)
            for (int y = inter ? pass_start[ps] : 0; y < ih; y += inter ? pass_step[ps] : 1, row++)
                memcpy(m->px + (size_t)(y0 + y) * w + x0, out + (size_t)row * iw, (size_t)iw);
        free(out);
        return 0;
    }
}

static int img_decode_in(const uint8_t *b, size_t n, img_t *m, int depth) {
    if (n >= 2 && b[0] == 'P' && b[1] == 'K') {
        if (depth > 3) return -1;  /* zips in zips without end (a crafted file) would run off the stack (Fable G2); the downloads have one */
        buf_t u = {0};
        if (unzip0(b, n, &u)) return -1;
        int r = img_decode_in(u.d, u.n, m, depth + 1);
        buf_free(&u);
        return r;
    }
    if (n >= 2 && b[0] == 'i' && b[1] == 'c') return ic_decode(b, n, m);
    if (n >= 3 && !memcmp(b, "GIF", 3)) return gif_decode(b, n, m);
    return -1;
}
static int img_decode(const uint8_t *b, size_t n, img_t *m) { return img_decode_in(b, n, m, 0); }
static int is_image(const uint8_t *b, size_t n) {
    return n >= 3 && ((b[0] == 'i' && b[1] == 'c') || !memcmp(b, "GIF", 3) || (b[0] == 'P' && b[1] == 'K'));
}

/* ---- chapters (.sp) ---- */
typedef struct { char name[24]; uint32_t off, len; int zip; } dent_t;
typedef struct {
    char label[160], path[1200];
    int ver;            /* 100, 130, 170 */
    uint8_t *sp;        /* the scratchpad (header dropped) */
    dent_t *ent; int nent;
    buf_t boot, cpk[8], chpk, ene;
    int ncpk;
} chap_t;

static int chap_file(chap_t *c, const char *name, buf_t *out) {
    memset(out, 0, sizeof *out);
    for (int i = 0; i < c->nent; i++) {
        if (strcmp(c->ent[i].name, name)) continue;
        const uint8_t *d = c->sp + c->ent[i].off;
        if (c->ent[i].zip) return unzip0(d, c->ent[i].len, out);
        if (!(out->d = malloc(c->ent[i].len ? c->ent[i].len : 1))) return -1;
        memcpy(out->d, d, c->ent[i].len); out->n = c->ent[i].len;
        return 0;
    }
    return -1;
}

static int chap_open(chap_t *c, const uint8_t *file, size_t n) {
    if (n == SP_SIZE + 64) file += 64;
    else if (n != SP_SIZE) return -1;
    if (!(c->sp = malloc(SP_SIZE))) return -1;
    memcpy(c->sp, file, SP_SIZE);
    uint32_t dn = be32(c->sp + SP_DIR);
    if (dn == 0) return 1;  /* no chapter data (an empty scratchpad) */
    if (dn > SP_SIZE - SP_DIR - 9) return -1;
    buf_t dir = {0};
    const uint8_t *d = c->sp + SP_DIR + 9;
    size_t dl = dn;
    if (c->sp[SP_DIR + 8] & 1) { if (unzip0(d, dn, &dir)) return -1; d = dir.d; dl = dir.n; }
    uint32_t base = SP_DIR + 9 + dn, cnt = dl >= 2 ? be16(d) : 0;
    if (cnt == 0 || cnt > 4096 || 2 + (size_t)(cnt + 1) * 13 > dl + 13) { buf_free(&dir); return -1; }
    c->ent = calloc(cnt, sizeof *c->ent);
    for (uint32_t k = 0; c->ent && k < cnt; k++) {
        size_t e = 2 + (size_t)k * 13;
        if (e + 26 > dl && k + 1 < cnt) break;
        uint32_t no = be32(d + e), no2 = e + 17 <= dl ? be32(d + e + 13) : (uint32_t)dl, doff = be32(d + e + 4), do2 = e + 21 <= dl ? be32(d + e + 17) : doff;
        if (no >= dl || no2 > dl || no2 <= no || no2 - no >= sizeof c->ent[0].name || do2 < doff || (size_t)base + do2 > SP_SIZE) continue;
        dent_t *t = &c->ent[c->nent++];
        memcpy(t->name, d + no, no2 - no); t->name[no2 - no] = 0;
        t->off = base + doff; t->len = do2 - doff; t->zip = d[e + 12] & 1;
    }
    buf_free(&dir);
    if (!c->ent || c->nent == 0) return -1;
    if (chap_file(c, "boot_data.dat", &c->boot) || c->boot.n < 52 || chap_file(c, "chpk.dat", &c->chpk) || chap_file(c, "ene.dat", &c->ene)) return -1;
    for (int g = 0; g < 8; g++) {
        char nm[16]; snprintf(nm, sizeof nm, "cpk%d.dat", g);
        if (chap_file(c, nm, &c->cpk[g]) == 0) c->ncpk = g + 1;
    }
    return 0;
}
static void chap_close(chap_t *c) {
    free(c->sp); free(c->ent); buf_free(&c->boot); buf_free(&c->chpk); buf_free(&c->ene);
    for (int g = 0; g < 8; g++) buf_free(&c->cpk[g]);
    memset(c, 0, sizeof *c);
}

/* boot_data index (map index @36, chipset index @48): calls fn(id, group, offset, size) */
static int boot_index(chap_t *c, int at, void (*fn)(void *, int, int, uint32_t, uint32_t), void *u) {
    const uint8_t *b = c->boot.d;
    size_t n = c->boot.n, p = be32(b + at);
    if (p + 8 > n) return -1;
    int K0 = b[p + 4], K1 = b[p + 5], K2 = b[p + 6], G = b[p + 7];
    p += 8;
    if (K0 < 1 || K0 > 4 || K1 < 1 || K1 > 4 || K2 < 1 || K2 > 4) return -1;
    for (int g = 0; g < G; g++) {
        if (p + (size_t)K0 > n) return -1;
        uint32_t cnt = rd_be(b + p, K0), off = 0; p += (size_t)K0;
        for (uint32_t k = 0; k < cnt; k++) {
            if (p + (size_t)K1 + K2 > n) return -1;
            uint32_t id = rd_be(b + p, K1), sz = rd_be(b + p + K1, K2); p += (size_t)K1 + K2;
            fn(u, (int)id, g, off, sz); off += sz;
        }
    }
    return 0;
}

/* ---- assets of a chapter: an image + palettes ---- */
typedef struct { img_t im; int parts; uint8_t pals[64][256][3]; int palc[64]; int npal; } asset_t;

/* chipset: pack { image, raw palettes } */
typedef struct { int id, g; uint32_t off, sz; } chipref_t;
typedef struct { chipref_t r[MAX_ID]; int n; } chipidx_t;
static void chip_cb(void *u, int id, int g, uint32_t off, uint32_t sz) { chipidx_t *x = u; if (x->n < MAX_ID) x->r[x->n++] = (chipref_t){id, g, off, sz}; }

static int asset_chip(chap_t *c, const chipref_t *r, asset_t *a) {
    memset(a, 0, sizeof *a);
    if (r->g < 0 || r->g >= c->ncpk || !c->cpk[r->g].d || (size_t)r->off + r->sz > c->cpk[r->g].n) return -1;
    const uint8_t *b = c->cpk[r->g].d + r->off;
    int ne = pack_count(b, r->sz);
    if (ne < 1) return -1;
    uint32_t s, e; pack_ent(b, 0, &s, &e);
    if (e <= s || img_decode(b + s, e - s, &a->im)) return -1;
    a->parts = 1;
    for (int k = 1; k < ne && a->npal < 63; k++) {
        pack_ent(b, k, &s, &e);
        if (e - s < 3) { a->npal++; a->palc[a->npal] = 0; continue; }  /* keep k = index (an empty swap = none) */
        int nc = (int)((e - s) / 3 > 256 ? 256 : (e - s) / 3);
        a->npal++;
        for (int i = 0; i < nc; i++) memcpy(a->pals[a->npal][i], b + s + 3 * i, 3);
        a->palc[a->npal] = nc;
    }
    return 0;
}
/* chpk / ene entry i: an image, or a pack { image(s), swap palettes of 3 bytes per colour } */
static int asset_entry(const buf_t *f, int i, asset_t *a) {
    memset(a, 0, sizeof *a);
    int ne = pack_count(f->d, f->n);
    if (i >= ne) return -1;
    uint32_t s, e; pack_ent(f->d, i, &s, &e);
    if (e <= s) return -1;
    const uint8_t *b = f->d + s;
    size_t n = e - s;
    if (is_image(b, n)) { if (img_decode(b, n, &a->im)) return -1; a->parts = 1; return 0; }
    int ns = pack_count(b, n);
    for (int k = 0; k < ns; k++) {
        uint32_t s2, e2; pack_ent(b, k, &s2, &e2);
        if (e2 <= s2) {  /* an empty swap keeps its number (Chapters 1 and 3: the Monk's 3 and 5; Chapter 3: the women's Ninja's 4 and 7) */
            if (a->parts && a->npal < 63) a->npal++;
            continue;
        }
        if (is_image(b + s2, e2 - s2)) {
            if (a->parts++ == 0 && img_decode(b + s2, e2 - s2, &a->im)) return -1;
        } else if ((e2 - s2) % 3 == 0 && e2 - s2 <= 768 && a->npal < 63) {  /* a swap: 7 to 27 colours in the known downloads (16 the most common) */
            a->npal++;
            a->palc[a->npal] = (int)(e2 - s2) / 3;
            for (int c = 0; c < a->palc[a->npal]; c++) memcpy(a->pals[a->npal][c], b + s2 + 3 * c, 3);
        }
    }
    return a->parts ? 0 : -1;
}
static void asset_free(asset_t *a) { img_free(&a->im); }

/* ---- the user's 1.2.0 files (main.obb) ---- */
typedef struct { int tw, th, cw, ch; uint8_t *rgba; } icp_t;  /* texture size, content size, RGBA of the texture */
/* an INP file (34 character sheets: objects and large poses): "INP", a flag byte, a plain PNG; content size = the PNG, texture = padded to
 * powers of two (DATAFILES.md 3.a). ICP = the paletted form. The game loads both through LoadTextureFromICPFile */
static int inp_read(const uint8_t *d, size_t len, icp_t *t, int want_px) {
    int w, h, nn;
    if (len <= 4 || !stbi_info_from_memory(d + 4, (int)(len - 4), &w, &h, &nn) || w <= 0 || h <= 0 || w > 4096 || h > 4096) return -1;
    t->cw = w; t->ch = h;
    for (t->tw = 1; t->tw < w; ) t->tw *= 2;
    for (t->th = 1; t->th < h; ) t->th *= 2;
    if (!want_px) return 0;
    uint8_t *px = stbi_load_from_memory(d + 4, (int)(len - 4), &w, &h, &nn, 4);
    t->rgba = px ? calloc((size_t)t->tw * t->th, 4) : NULL;
    for (int y = 0; t->rgba && y < h; y++) memcpy(t->rgba + (size_t)y * t->tw * 4, px + (size_t)y * w * 4, (size_t)w * 4);
    if (px) stbi_image_free(px);
    return t->rgba ? 0 : -1;
}
static int icp_read(void *obb, const char *name, icp_t *t, int want_px) {
    memset(t, 0, sizeof *t);
    size_t len = 0;
    uint8_t *d = ffobb_read(obb, name, &len);
    if (!d) return -1;
    if (len > 4 && !memcmp(d, "INP", 3)) { int r = inp_read(d, len, t, want_px); free(d); return r; }
    int ok = len > 12 && !memcmp(d, "ICP", 3);
    if (ok) { t->cw = (int)le16(d + 4); t->ch = (int)le16(d + 6); t->tw = (int)le16(d + 8); t->th = (int)le16(d + 10); }
    ok = ok && t->tw > 0 && t->th > 0 && t->tw <= 4096 && t->th <= 4096 && t->cw <= t->tw && t->ch <= t->th;
    if (ok && want_px) {
        int w, h, nn;
        uint8_t *px = stbi_load_from_memory(d + 12, (int)(len - 12), &w, &h, &nn, 4);
        size_t pn = px ? (size_t)w * h * 3 : 0, total = (size_t)t->tw * t->th;
        t->rgba = px ? malloc(total * 4) : NULL;
        if (t->rgba) {
            uint8_t *pay = malloc(pn ? pn : 1);
            if (pay) {
                for (size_t i = 0; i < (size_t)w * h; i++) { pay[i * 3] = px[i * 4 + 2]; pay[i * 3 + 1] = px[i * 4 + 1]; pay[i * 3 + 2] = px[i * 4]; }
                for (size_t i = 0; i < total; i++) {
                    size_t v = 1028 + i < pn ? pay[1028 + i] : 0, at = 4 + v * 4;
                    for (int k = 0; k < 4; k++) t->rgba[i * 4 + k] = at + k < pn ? pay[at + k] : 0;
                }
                free(pay);
            } else { free(t->rgba); t->rgba = NULL; }
        }
        if (px) stbi_image_free(px);
        ok = t->rgba != NULL;
    }
    free(d);
    return ok ? 0 : -1;
}
static int obb_has(void *obb, const char *name) { icp_t t; int r = icp_read(obb, name, &t, 0); return r == 0; }

/* ---- the 1.2.0 sheet as an index plane + palette (the half-size fallback reduces indices, as B102's halfres.py) ---- */
typedef struct { int tw, th, cw, ch; uint8_t pal[256][4]; uint8_t *idx; } icpi_t;
static int icp_read_indexed(void *obb, const char *name, icpi_t *t) {
    memset(t, 0, sizeof *t);
    size_t len = 0;
    uint8_t *d = ffobb_read(obb, name, &len);
    if (!d) return -1;
    if (len > 4 && !memcmp(d, "INP", 3)) {  /* as an index plane: only a picture of at most 255 colours (the pixel-art ones) */
        icp_t p = {0};
        int r = inp_read(d, len, &p, 1), n = 1;
        free(d);
        if (r) return -1;
        t->tw = p.tw; t->th = p.th; t->cw = p.cw; t->ch = p.ch;
        size_t total = (size_t)p.tw * p.th;
        t->idx = calloc(total, 1);
        for (size_t i = 0; t->idx && i < total && n <= 256; i++) {
            const uint8_t *c = p.rgba + i * 4;
            if (!c[3]) continue;
            int v = 1;
            while (v < n && memcmp(t->pal[v], c, 4)) v++;
            if (v == n) { if (n == 256) { n = 257; break; } memcpy(t->pal[n++], c, 4); }
            t->idx[i] = (uint8_t)v;
        }
        free(p.rgba);
        if (!t->idx || n > 256) { free(t->idx); t->idx = NULL; return -1; }
        return 0;
    }
    int ok = len > 12 && !memcmp(d, "ICP", 3);
    if (ok) { t->cw = (int)le16(d + 4); t->ch = (int)le16(d + 6); t->tw = (int)le16(d + 8); t->th = (int)le16(d + 10); }
    ok = ok && t->tw > 0 && t->th > 0 && t->tw <= 4096 && t->th <= 4096 && t->cw <= t->tw && t->ch <= t->th;
    int w = 0, h = 0, nn;
    uint8_t *px = ok ? stbi_load_from_memory(d + 12, (int)(len - 12), &w, &h, &nn, 4) : NULL;
    free(d);
    if (!px) return -1;
    size_t pn = (size_t)w * h * 3, total = (size_t)t->tw * t->th;
    uint8_t *pay = malloc(pn ? pn : 1);
    t->idx = calloc(total, 1);
    if (pay && t->idx) {
        for (size_t i = 0; i < (size_t)w * h; i++) { pay[i * 3] = px[i * 4 + 2]; pay[i * 3 + 1] = px[i * 4 + 1]; pay[i * 3 + 2] = px[i * 4]; }
        for (int i = 0; i < 256; i++) for (int k = 0; k < 4; k++) t->pal[i][k] = 4 + (size_t)i * 4 + k < pn ? pay[4 + i * 4 + k] : 0;
        t->pal[0][3] = 0;
        for (size_t i = 0; i < total; i++) t->idx[i] = 1028 + i < pn ? pay[1028 + i] : 0;
    }
    free(pay); stbi_image_free(px);
    if (!t->idx || !pay) { free(t->idx); t->idx = NULL; return -1; }
    return 0;
}
static uint8_t *icpi_rgba(const icpi_t *t) {
    size_t n = (size_t)t->tw * t->th;
    uint8_t *o = malloc(n * 4);
    for (size_t i = 0; o && i < n; i++) { memcpy(o + i * 4, t->pal[t->idx[i]], 4); if (!t->idx[i]) o[i * 4 + 3] = 0; }
    return o;
}

/* B102 "edge" reduction (port of halfres.py): 2x2 blocks inside cells of `cell` units (0 = the whole content); a block is opaque when
 * at least 2 of its pixels are; its index = the most common (a tie: closest in CIELAB to the block's mean), unless a 1-pixel dark line
 * (a pixel 18 L darker than its 3x3 median, or near a clear pixel and L < 35, continued by another dark pixel outside the block) would
 * vanish: then that line's darkest index. Out: the half-size plane, (cw + 1) / 2 x (ch + 1) / 2 */
static void lab_of(const uint8_t *c, double *L) {
    double v[3];
    for (int k = 0; k < 3; k++) { double x = c[k] / 255.0; v[k] = x > 0.04045 ? pow((x + 0.055) / 1.055, 2.4) : x / 12.92; }
    double X = (0.4124 * v[0] + 0.3576 * v[1] + 0.1805 * v[2]) / 0.95047, Y = 0.2126 * v[0] + 0.7152 * v[1] + 0.0722 * v[2],
           Z = (0.0193 * v[0] + 0.1192 * v[1] + 0.9505 * v[2]) / 1.08883;
    double f[3] = {X, Y, Z};
    for (int k = 0; k < 3; k++) f[k] = f[k] > 0.008856 ? cbrt(f[k]) : 7.787 * f[k] + 16.0 / 116;
    L[0] = 116 * f[1] - 16; L[1] = 500 * (f[0] - f[1]); L[2] = 200 * (f[1] - f[2]);
}
static int cmp_d(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }
static uint8_t *halfres_edge(const icpi_t *t, int cell) {
    int cw = t->cw, ch = t->ch, W = (cw + 1) / 2, H = (ch + 1) / 2, c = cell ? cell : (cw > ch ? cw : ch);
    double lab[256][3];
    for (int i = 0; i < 256; i++) lab_of(t->pal[i], lab[i]);
    uint8_t *dark = calloc((size_t)cw * ch, 1), *out = calloc((size_t)W * H, 1);
    if (!dark || !out) { free(dark); free(out); return NULL; }
#define IX(x, y) t->idx[(size_t)(y) * t->tw + (x)]
    for (int y = 0; y < ch; y++)
        for (int x = 0; x < cw; x++) {
            int v = IX(x, y);
            if (!v) continue;
            int x0 = x / c * c, y0 = y / c * c, x1 = x0 + c < cw ? x0 + c : cw, y1 = y0 + c < ch ? y0 + c : ch, n = 0, clear = 0;
            double win[9];
            for (int j = y - 1; j <= y + 1; j++)
                for (int i = x - 1; i <= x + 1; i++) {
                    if (i < x0 || j < y0 || i >= x1 || j >= y1 || !IX(i, j)) { clear = 1; continue; }
                    win[n++] = lab[IX(i, j)][0];
                }
            qsort(win, (size_t)n, sizeof win[0], cmp_d);
            double med = n % 2 ? win[n / 2] : (win[n / 2 - 1] + win[n / 2]) / 2, L = lab[v][0];
            dark[(size_t)y * cw + x] = L < med - 18 || (clear && L < 35);
        }
    for (int by = 0; by < H; by++)
        for (int bx = 0; bx < W; bx++) {
            int x = 2 * bx, y = 2 * by, x0 = x / c * c, y0 = y / c * c, x1 = x0 + c < cw ? x0 + c : cw, y1 = y0 + c < ch ? y0 + c : ch;
            int nb = 0, op[4], no = 0;
            for (int j = y; j <= y + 1; j++) for (int i = x; i <= x + 1; i++) if (i < x1 && j < y1) { nb++; if (IX(i, j)) op[no++] = IX(i, j); }
            if (!no || no * 2 < nb) continue;
            double m[3] = {0, 0, 0};
            for (int k = 0; k < no; k++) for (int q = 0; q < 3; q++) m[q] += lab[op[k]][q] / no;
            int best = op[0], bestn = 0;
            double bestd = 1e30;
            for (int k = 0; k < no; k++) {
                int cnt = 0;
                for (int q = 0; q < no; q++) cnt += op[q] == op[k];
                double d = 0;
                for (int q = 0; q < 3; q++) d += (lab[op[k]][q] - m[q]) * (lab[op[k]][q] - m[q]);
                if (cnt > bestn || (cnt == bestn && (d < bestd || (d == bestd && op[k] < best)))) { best = op[k]; bestn = cnt; bestd = d; }
            }
            int line = -1;
            for (int j = y; j <= y + 1; j++)
                for (int i = x; i <= x + 1; i++) {
                    if (i >= x1 || j >= y1 || !dark[(size_t)j * cw + i]) continue;
                    int cont = 0;
                    for (int jj = j - 1; jj <= j + 1 && !cont; jj++)
                        for (int ii = i - 1; ii <= i + 1; ii++)
                            if (ii >= x0 && jj >= y0 && ii < x1 && jj < y1 && !(ii >= x && ii <= x + 1 && jj >= y && jj <= y + 1) && dark[(size_t)jj * cw + ii]) { cont = 1; break; }
                    if (cont && (line < 0 || lab[IX(i, j)][0] < lab[line][0])) line = IX(i, j);
                }
            out[(size_t)by * W + bx] = (uint8_t)(line >= 0 && lab[line][0] < lab[best][0] - 10 ? line : best);
        }
#undef IX
    free(dark);
    return out;
}

/* ---- output ---- */
static char g_out[1200];
static int g_nfiles, g_nbytes;
static int write_png(const char *name, int w, int h, const uint8_t *rgba) {
    char p[1400];
    snprintf(p, sizeof p, "%s/%s.png", g_out, name);
    long k = as_failed() ? -1 : as_png(p, w, h, rgba);  /* (after a failed write the import ends without a swap: nothing more is written) */
    if (k < 0) return -1;
    g_nbytes += (int)k;
    g_nfiles++;
    return 0;
}
/* what was written, for the Colours pass (colours_pass): the file's name and source, a map sheet's chips with i-mode art */
typedef struct { char name[40], src[24], chips[65]; } rec_t;
static rec_t *g_rec;
static int g_nrec, g_caprec;
static void rec_note(const char *line) {
    char a[40], b[24], hex[65];
    while (*line == '\n') line++;
    if (sscanf(line, "file %39s %23s", a, b) == 2) {
        if (g_nrec == g_caprec) { int c = g_caprec ? g_caprec * 2 : 1024; rec_t *r = realloc(g_rec, (size_t)c * sizeof *r); if (!r) return; g_rec = r; g_caprec = c; }
        rec_t *r = &g_rec[g_nrec++];
        snprintf(r->name, sizeof r->name, "%s", a); snprintf(r->src, sizeof r->src, "%s", b); r->chips[0] = 0;
    } else if (sscanf(line, "chips %39s %64s", a, hex) == 2)
        for (int i = g_nrec - 1; i >= 0; i--) if (!strcmp(g_rec[i].name, a)) { snprintf(g_rec[i].chips, sizeof g_rec[i].chips, "%s", hex); break; }
}
static void manifest(SDL_IOStream *mf, const char *f, ...) {
    char line[700];
    va_list ap; va_start(ap, f); int k = vsnprintf(line, sizeof line, f, ap); va_end(ap);
    if (k > 0) as_write(mf, line, (size_t)(k < (int)sizeof line ? k : (int)sizeof line - 1));
    if (k > 0) { rec_note(line); const char *c = strstr(line, "\nchips "); if (c) rec_note(c); }
}

/* the 2010 picture as an index plane in the 1.2.0 texture's coordinates (2x nearest), 0 = clear */
typedef struct { int tw, th, cw, ch; uint8_t *idx, *keep, *over; } plane_t;  /* keep: pixels that keep 1.2.0's art (one-off sheets); over: RGBA drawn on top, or NULL */
static void plane_put2x(plane_t *p, const img_t *im, int sx, int sy, int w, int h, int X, int Y) {
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint8_t v = im->px[(size_t)(sy + y) * im->w + sx + x];
            if (!v) continue;
            for (int k = 0; k < 4; k++) {
                int xx = X + 2 * x + (k & 1), yy = Y + 2 * y + (k >> 1);
                if (xx >= 0 && yy >= 0 && xx < p->cw && yy < p->ch) p->idx[(size_t)yy * p->tw + xx] = v;
            }
        }
}
/* the palette of swap k (B106 pick): the swap's entries over the base palette (a 16-colour swap keeps the base's higher entries); NULL = no swap k */
static int asset_pal(const asset_t *a, int k, uint8_t out[256][3]) {
    memset(out, 0, 256 * 3);
    for (int i = 0; i < a->im.nc && i < 256; i++) memcpy(out[i], a->im.pal[i], 3);
    if (k == 0) return 0;
    if (k > a->npal || !a->palc[k]) return -1;
    for (int i = 0; i < a->palc[k]; i++) memcpy(out[i], a->pals[k][i], 3);
    return 0;
}
/* rule (d), B106 "nn": colour pairs (1.2.0 _0 colour -> mean _k colour) over the pixels opaque in both; each 2010 colour takes its
 * nearest _0 colour's change. Monsters near-exact, chipsets and characters about half the error of doing nothing (B106 section 2) */
typedef struct { uint8_t pal[256][3]; double to[256][3]; long cnt[256]; } nn_t;  /* _0 colour -> mean _k colour */
static int derive_nn_files(void *obb, const char *d0, const char *dk, const asset_t *a, uint8_t out[256][3]);
static int derive_nn(void *obb, const char *base, int k, const asset_t *a, uint8_t out[256][3]) {
    char d0[56], dk[56];
    snprintf(d0, sizeof d0, "%s_0.dat", base); snprintf(dk, sizeof dk, "%s_%d.dat", base, k);
    return derive_nn_files(obb, d0, dk, a, out);
}
/* nn from the colour change between two 1.2.0 files of the same layout (a sheet's _0 -> _k, or B 12-16: fldchr138_0 -> fldchr211_0) */
static int nn_open(void *obb, const char *d0, const char *dk, nn_t *nn) {
    icpi_t t0, tk;
    if (icp_read_indexed(obb, d0, &t0)) return -1;
    if (icp_read_indexed(obb, dk, &tk) || tk.tw != t0.tw || tk.th != t0.th) { free(t0.idx); free(tk.idx); return -1; }
    memset(nn, 0, sizeof *nn);
    for (size_t i = 0; i < (size_t)t0.tw * t0.th; i++) {
        int v0 = t0.idx[i], vk = tk.idx[i];
        if (!v0 || !vk) continue;
        for (int c = 0; c < 3; c++) nn->to[v0][c] += tk.pal[vk][c];
        nn->cnt[v0]++;
    }
    for (int v = 0; v < 256; v++) for (int c = 0; c < 3; c++) { nn->pal[v][c] = t0.pal[v][c]; if (nn->cnt[v]) nn->to[v][c] /= nn->cnt[v]; }
    free(t0.idx); free(tk.idx);
    return 0;
}
static void nn_map(const nn_t *nn, const uint8_t *in, uint8_t *out) {
    long long best = -1, bd = 1LL << 40;
    for (int v = 1; v < 256; v++) {
        if (!nn->cnt[v]) continue;
        long long d = 0;
        for (int c = 0; c < 3; c++) { long long e = (long long)in[c] - nn->pal[v][c]; d += e * e; }
        if (d < bd) { bd = d; best = v; }
    }
    for (int c = 0; c < 3; c++) {
        double nv = best < 0 ? in[c] : in[c] + nn->to[best][c] - nn->pal[best][c];
        out[c] = (uint8_t)(nv < 0 ? 0 : nv > 255 ? 255 : nv + 0.5);
    }
}
static int derive_nn_files(void *obb, const char *d0, const char *dk, const asset_t *a, uint8_t out[256][3]) {
    nn_t *nn = malloc(sizeof *nn);
    if (!nn || nn_open(obb, d0, dk, nn)) { free(nn); return -1; }
    asset_pal(a, 0, out);
    for (int j = 1; j < a->im.nc && j < 256; j++) nn_map(nn, a->im.pal[j], out[j]);
    free(nn);
    return 0;
}
/* rule (d) for characters, B106 "hsv" (scratch tools/palderive.py derive_hsv): per 2010 index j, the (c0, ck) pairs of the 1.2.0 _0 / _k
 * pixels its 2x pixels cover (the placed plane; opaque in both): median hue shift, median saturation and value ratios (1 under 0.05);
 * a grey 2010 colour (s <= 0.05) takes the median saturation of ck; an index with no pairs keeps the nn colour. Characters: mean error
 * 28.8 vs nn 32.4 on the known cases (B) */
static void rgb_hsv(const uint8_t *c, double *h, double *s, double *v) {
    double r = c[0] / 255.0, g = c[1] / 255.0, b = c[2] / 255.0, mx = r > g ? (r > b ? r : b) : (g > b ? g : b), mn = r < g ? (r < b ? r : b) : (g < b ? g : b), d = mx - mn;
    *v = mx; *s = mx > 0 ? d / mx : 0;
    if (d <= 0) { *h = 0; return; }
    double hh = mx == r ? (g - b) / d : mx == g ? 2 + (b - r) / d : 4 + (r - g) / d;
    hh /= 6; if (hh < 0) hh += 1;
    *h = hh;
}
static void hsv_rgb(double h, double s, double v, uint8_t *c) {  /* Python colorsys.hsv_to_rgb */
    double r, g, b;
    if (s == 0) r = g = b = v;
    else {
        int i = (int)(h * 6.0); double f = h * 6.0 - i, p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
        switch (((i % 6) + 6) % 6) { case 0: r = v; g = t; b = p; break; case 1: r = q; g = v; b = p; break; case 2: r = p; g = v; b = t; break;
                                     case 3: r = p; g = q; b = v; break; case 4: r = t; g = p; b = v; break; default: r = v; g = p; b = q; }
    }
    double o[3] = {r, g, b};
    for (int k = 0; k < 3; k++) { double x = o[k] * 255 + 0.5; c[k] = (uint8_t)(x < 0 ? 0 : x > 255 ? 255 : x); }
}
static double median_d(double *x, int n) { qsort(x, (size_t)n, sizeof *x, cmp_d); return x[n / 2]; }
static int derive_hsv(void *obb, const char *base, int k, const asset_t *a, const uint8_t *plane, int tw, int th, uint8_t out[256][3]) {
    if (derive_nn(obb, base, k, a, out)) return -1;
    char d0[56], dk[56];
    snprintf(d0, sizeof d0, "%s_0.dat", base); snprintf(dk, sizeof dk, "%s_%d.dat", base, k);
    icp_t t0, tk;
    if (icp_read(obb, d0, &t0, 1)) return 0;
    if (icp_read(obb, dk, &tk, 1) || tk.tw != tw || t0.tw != tw || tk.th != th || t0.th != th) { free(t0.rgba); free(tk.rgba); return 0; }
    size_t np = (size_t)tw * th;
    double *dh = malloc(np * sizeof *dh), *rs = malloc(np * sizeof *rs), *rv = malloc(np * sizeof *rv), *sk = malloc(np * sizeof *sk);
    for (int j = 1; dh && rs && rv && sk && j < a->im.nc && j < 256; j++) {
        int n = 0;
        for (size_t i = 0; i < np; i++) {
            if (plane[i] != j || !t0.rgba[i * 4 + 3] || !tk.rgba[i * 4 + 3]) continue;
            double h0, s0, v0, h1, s1, v1;
            rgb_hsv(t0.rgba + i * 4, &h0, &s0, &v0); rgb_hsv(tk.rgba + i * 4, &h1, &s1, &v1);
            double d = fmod(h1 - h0 + 0.5, 1.0); if (d < 0) d += 1.0;
            dh[n] = d - 0.5; rs[n] = s0 <= 0.05 ? 1 : s1 / s0; rv[n] = v0 <= 0.05 ? 1 : v1 / v0; sk[n] = s1; n++;
        }
        if (!n) continue;  /* keeps nn */
        double h, sv, v, mdh = median_d(dh, n), mrs = median_d(rs, n), mrv = median_d(rv, n), msk = median_d(sk, n);
        rgb_hsv(a->im.pal[j], &h, &sv, &v);
        double ns = sv <= 0.05 ? msk : sv * mrs, nv = v * mrv, nh = fmod(h + mdh, 1.0);
        if (nh < 0) nh += 1;
        hsv_rgb(nh, ns < 0 ? 0 : ns > 1 ? 1 : ns, nv < 0 ? 0 : nv > 1 ? 1 : nv, out[j]);
    }
    free(dh); free(rs); free(rv); free(sk); free(t0.rgba); free(tk.rgba);
    return 0;
}
/* the palette for 1.2.0's <base>_k: the 2010 swap, else rule (d); src = "2010" / "derived"; -1 = neither */
static int pal_for(void *obb, const char *base, int k, const asset_t *a, uint8_t out[256][3], const char **src) {
    if (asset_pal(a, k, out) == 0) { *src = "2010"; return 0; }
    if (derive_nn(obb, base, k, a, out) == 0) { *src = "derived"; return 0; }
    return -1;
}

/* ---- merge order and the version rule (B106 5a) ---- */
static int g_order[MAX_CH];  /* chapters: the later chapter first (Chapter_5 .. Chapter_3, then other downloads, Chapter_1 last) */
static int chap_rank(const chap_t *c) {
    const char *p = strstr(c->label, "Chapter_");
    if (p) return atoi(p + 8) * 10;
    return 20;  /* Gladiators' Hall (postgame, no chapter number): after Ch. 3, before Ch. 1 (B106 PREF order) */
}
/* chpk / ene id: among the chapters that hold it, the version whose 2x is the 1.2.0 content size, then more pixels, then the order */
static int pick_entry(chap_t *ch, int nch, int isene, int id, void *obb, asset_t *a) {
    int best = -1; long bkey[3] = {0, 0, 0};
    char d0[40]; snprintf(d0, sizeof d0, "%s%d_0.dat", isene ? "mon" : "fldchr", id);
    icp_t t; int have = icp_read(obb, d0, &t, 0) == 0;
    for (int oi = 0; oi < nch; oi++) {
        int c = g_order[oi];
        if (asset_entry(isene ? &ch[c].ene : &ch[c].chpk, id, a)) continue;
        long key[3] = {have && 2 * a->im.w == t.cw && 2 * a->im.h == t.ch, (long)a->im.w * a->im.h, -oi};
        if (best < 0 || key[0] > bkey[0] || (key[0] == bkey[0] && (key[1] > bkey[1] || (key[1] == bkey[1] && key[2] > bkey[2])))) { best = c; memcpy(bkey, key, sizeof key); }
        asset_free(a);
    }
    if (best >= 0 && asset_entry(isene ? &ch[best].ene : &ch[best].chpk, id, a)) best = -1;
    /* 12-22: a swap this chapter lacks, from another download with the very same picture (the Gladiators' Hall alone has 24: townspeople, the
     * airship 77, the ship 139). They were derived from the 1.2.0 colours before */
    for (int oi = 0; best >= 0 && oi < nch; oi++) {
        asset_t *o = g_order[oi] == best ? NULL : malloc(sizeof *o);
        if (!o) continue;
        const chap_t *c = &ch[g_order[oi]];
        if (!asset_entry(isene ? &c->ene : &c->chpk, id, o)) {
            if (o->im.w == a->im.w && o->im.h == a->im.h && o->im.nc == a->im.nc && !memcmp(o->im.pal, a->im.pal, sizeof a->im.pal) &&
                !memcmp(o->im.px, a->im.px, (size_t)a->im.w * a->im.h))
                for (int k = 1; k <= o->npal; k++) {
                    if (!o->palc[k] || (k <= a->npal && a->palc[k])) continue;
                    memcpy(a->pals[k], o->pals[k], sizeof a->pals[k]);
                    a->palc[k] = o->palc[k];
                    if (k > a->npal) a->npal = k;  /* (the slots between are 0: asset_entry clears the whole record) */
                }
            asset_free(o);
        }
        free(o);
    }
    return best;
}

/* ---- map sheets ---- */
#include "pix2010_decide.h"
static asset_t *g_chip[MAX_ID][MAX_CH];   /* the 2010 chipsets by id, in merge order (a swap comes from the first download that has it) */
static int g_nchip[MAX_ID];
static const char *g_chiplab[MAX_ID];
static uint8_t g_chipmask[MAX_ID][16][32];  /* per 1.2.0 mc<id>_<k>: chips with pixel art, the fills not counted (bit i = chip i) */
static uint8_t g_chipdone[MAX_ID][16];      /* written to the pack */
static uint8_t g_chiphas[MAX_ID][16];       /* 1.2.0 has this sheet (else the game draws _0) */
typedef struct { uint8_t p[16 * 16 * 4]; } cell_t;       /* a 2010 chip, RGBA */
typedef struct { uint8_t p[32 * 32 * 4]; } cell32_t;     /* a 1.2.0 chip, RGBA */
static int any_alpha(const uint8_t *p, int n) { for (int i = 0; i < n; i++) if (p[4 * i + 3]) return 1; return 0; }

/* ---- a Jorsal1-format pack (credit: Reddit u/Jorsal1; owner 12-16: "we can use their art"), the player's own download, never ours:
 * <assets>/imode_chips[/redone]/mc<id>_<k>.png (16-px chips, 256x256) + .txt (one source digit per chip: 0 empty, 1-3 real 2010, 4-7
 * recoloured / composed, 8 a 1.2.0 downscale), imode_extract/sprites/characters/Postgame/<id>_<k>.png (2010-layout sheets, their
 * recreations and stand-ins included), imode_battle/mon<id>_<k>.png (about half the 1.2.0 canvas). Priority (ORCH 12-16): our dump,
 * then theirs, then our derived palettes, then the half-size fallback ---- */
static char g_jdir[1200];
static uint8_t *j_load(const char *rel, int *w, int *h) {
    if (!g_jdir[0]) return NULL;
    char p[1400]; snprintf(p, sizeof p, "%s/%s", g_jdir, rel);
    size_t n = 0;
    void *d = SDL_LoadFile(p, &n);
    if (!d) return NULL;
    int c;
    uint8_t *px = stbi_load_from_memory(d, (int)n, w, h, &c, 4);
    SDL_free(d);
    return px;
}
static int j_exists(const char *rel) {
    if (!g_jdir[0]) return 0;
    char p[1400]; snprintf(p, sizeof p, "%s/%s", g_jdir, rel);
    SDL_PathInfo pi;
    return SDL_GetPathInfo(p, &pi) && pi.type == SDL_PATHTYPE_FILE;
}
static int j_has(const char *base, int k) {  /* a Jorsal1 file for 1.2.0's <base>_k */
    char rel[200];
    if (!strncmp(base, "mon", 3)) snprintf(rel, sizeof rel, "imode_battle/%s_%d.png", base, k);
    else if (!strncmp(base, "fldchr", 6)) snprintf(rel, sizeof rel, "imode_extract/sprites/characters/Postgame/%03d_%02d.png", atoi(base + 6), k);
    else return 0;
    return j_exists(rel);
}
/* the kind of their character sheet, from their own lists (STAND-INS.txt: made from 1.2.0 art; RECREATIONS.txt: put together from real
 * 2010 parts or drawn in the 2010 style; B 12-16: 173, 185, 196 and their 48x72 119 are Jorsal1-made stand-ins too); else a copy of a real sheet */
static char *g_jlist[2]; static int g_jlisted;
static const char *j_kind(int id, int k) {
    char **lists = g_jlist;
    if (!g_jlisted) {
        g_jlisted = 1;
        static const char *f[2] = {"STAND-INS.txt", "RECREATIONS.txt"};
        for (int i = 0; i < 2; i++) { char p[1400]; snprintf(p, sizeof p, "%s/imode_extract/sprites/characters/%s", g_jdir, f[i]); lists[i] = SDL_LoadFile(p, NULL); }
    }
    char key[40]; snprintf(key, sizeof key, "Postgame/%03d_%02d.png", id, k);
    if (lists[0] && strstr(lists[0], key)) return "jorsal1-standin";
    if (lists[1] && strstr(lists[1], key)) return "jorsal1-recreation";
    if (id == 173 || id == 185 || id == 196 || id == 119) return "jorsal1-standin";
    return "jorsal1";
}
/* their chip sheet + digits for mc<id>_<k> (the hand-redone palettes first); px 256x256 RGBA */
static uint8_t *j_chips(int id, int k, char digits[257]) {
    static const char *dirs[2] = {"imode_chips/redone", "imode_chips"};
    for (int i = 0; i < 2; i++) {
        char rel[200]; int w, h;
        snprintf(rel, sizeof rel, "%s/mc%d_%d.png", dirs[i], id, k);
        uint8_t *px = j_load(rel, &w, &h);
        if (!px) continue;
        if (w != 256 || h != 256) { stbi_image_free(px); continue; }
        char p[1400]; snprintf(p, sizeof p, "%s/%s/mc%d_%d.txt", g_jdir, dirs[i], id, k);
        size_t n = 0; char *t = SDL_LoadFile(p, &n);
        memset(digits, '0', 256); digits[256] = 0;
        for (size_t q = 0, c = 0; t && q < n && c < 256; q++) if (t[q] >= '0' && t[q] <= '9') digits[c++] = t[q];
        SDL_free(t);
        return px;
    }
    return NULL;
}

/* ---- the fill step for a map sheet's 1.2.0-only chips (pluggable, ORCH 12-16: B's "smart fill" (look-alike swap, shrink + recolour into
 * the chipset's 2010 colours, ground continuation) replaces it per chip; the sheet records "filled N <method>") ----
 * begin: once per 1.2.0 mc<id>_<k> (t120 = its index plane + palette, r120 = its RGBA, mask = the chips with 2010 art, chip2010 = the 2010
 * chipset or NULL); chip: fill the 32x32 cell `chip` of the 512x512 RGBA `o`, 1 = filled; end: free what begin made */
typedef struct { const icpi_t *t120; const uint8_t *r120; uint8_t *half; int id, k; const uint8_t *mask; const asset_t *chip2010; } fill_ctx_t;
typedef struct { const char *name; int (*begin)(fill_ctx_t *); int (*chip)(fill_ctx_t *, int, uint8_t *); void (*end)(fill_ctx_t *); } fill_t;
static int half_begin(fill_ctx_t *f) { f->half = halfres_edge(f->t120, 32); return f->half ? 0 : -1; }
static int half_chip(fill_ctx_t *f, int chip, uint8_t *o) {  /* the 1.2.0 chip at half size (B102 edge), 2x nearest */
    int cx = (chip & 15) * 32, cy = (chip >> 4) * 32;
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 32; x++) {
            int v = f->half[(size_t)((cy + y) / 2) * 256 + (cx + x) / 2];
            uint8_t *d = o + ((size_t)(cy + y) * 512 + cx + x) * 4;
            if (v) { memcpy(d, f->t120->pal[v], 3); d[3] = 255; }
        }
    return 1;
}
static void half_end(fill_ctx_t *f) { free(f->half); f->half = NULL; }
static const fill_t k_fill_half = {"half", half_begin, half_chip, half_end};
static const fill_t *g_fill = &k_fill_half;

/* ---- which art a map-sheet cell draws (B109 / B111: scratch-b/b111/W/SPEC.md; reference apply.py + rc.py) ----
 * First that applies: real 2010 art (own chip or a borrowed one); a Jorsal1 chip (digits 1-7); our derived art (palette change nn / lch, or a
 * 1.2.0 look-alike's chip, recoloured by mm); else a gap for the fill step. B scored every cell offline against the 1.2.0 art it stands for
 * (the trust gate) and the result is k_decide. Colour work in CIE Lab. ---- */
static void chip_mask(cell_t *c, const cell32_t *t) {  /* B106 mask rule: clear where 2+ of the 1.2.0 2x2 block are clear */
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            int clear = 0;
            for (int k = 0; k < 4; k++) clear += !t->p[((2 * y + (k >> 1)) * 32 + 2 * x + (k & 1)) * 4 + 3];
            if (clear >= 2) memset(c->p + (y * 16 + x) * 4, 0, 4);
        }
}
/* 1.2.0 sheets as RGBA, the last SHEETS used (1 MB each) */
enum { SHEETS = 24 };
static struct { int id, k, ok; unsigned long used; uint8_t *px; } g_sheet[SHEETS];
static unsigned long g_sheet_clock;
static const uint8_t *sheet120(void *obb, int id, int k) {  /* NULL = 1.2.0 has no such sheet */
    int old = 0;
    for (int i = 0; i < SHEETS; i++) {
        if (g_sheet[i].used && g_sheet[i].id == id && g_sheet[i].k == k) { g_sheet[i].used = ++g_sheet_clock; return g_sheet[i].ok ? g_sheet[i].px : NULL; }
        if (g_sheet[i].used < g_sheet[old].used) old = i;
    }
    free(g_sheet[old].px);
    char dat[32]; snprintf(dat, sizeof dat, "mc%d_%d.dat", id, k);
    icp_t t;
    int ok = icp_read(obb, dat, &t, 1) == 0;
    if (ok && (t.tw != 512 || t.th != 512)) { free(t.rgba); ok = 0; }
    g_sheet[old].id = id; g_sheet[old].k = k; g_sheet[old].ok = ok; g_sheet[old].px = ok ? t.rgba : NULL; g_sheet[old].used = ++g_sheet_clock;
    return g_sheet[old].px;
}
static void sheets_free(void) { for (int i = 0; i < SHEETS; i++) free(g_sheet[i].px); memset(g_sheet, 0, sizeof g_sheet); g_sheet_clock = 0; }
static int cell120(void *obb, int id, int k, int cell, cell32_t *o) {  /* 0 = there (it may be empty) */
    const uint8_t *s = sheet120(obb, id, k);
    if (!s) { memset(o, 0, sizeof *o); return -1; }
    for (int y = 0; y < 32; y++) memcpy(o->p + y * 128, s + ((size_t)((cell >> 4) * 32 + y) * 512 + (cell & 15) * 32) * 4, 128);
    return 0;
}
static int swap2010(int mc, int k, uint8_t pal[256][3]) {  /* the download whose chipset mc has swap k, -1 = none */
    for (int i = 0; mc < MAX_ID && i < g_nchip[mc]; i++) if (asset_pal(g_chip[mc][i], k, pal) == 0) return i;
    return -1;
}
static int cell2010(int mc, int k, int cell, cell_t *o) {  /* 0 = a 2010 chip with pixels */
    uint8_t pal[256][3];
    int a = swap2010(mc, k, pal), any = 0;
    if (a < 0) return -1;
    const uint8_t *px = g_chip[mc][a]->im.px;
    for (int i = 0; i < 256; i++) {
        int v = px[((cell >> 4) * 16 + (i >> 4)) * 256 + (cell & 15) * 16 + (i & 15)];
        if (v) { memcpy(o->p + 4 * i, pal[v], 3); o->p[4 * i + 3] = 255; any = 1; } else memset(o->p + 4 * i, 0, 4);
    }
    return any ? 0 : -1;
}
static double g_lin[256];
static void to_lab(const uint8_t *c, double o[3]) {
    if (g_lin[255] == 0) for (int i = 0; i < 256; i++) { double x = i / 255.0; g_lin[i] = x > 0.04045 ? pow((x + 0.055) / 1.055, 2.4) : x / 12.92; }
    double r = g_lin[c[0]], g = g_lin[c[1]], b = g_lin[c[2]];
    double t[3] = {(0.4124 * r + 0.3576 * g + 0.1805 * b) / 0.95047, 0.2126 * r + 0.7152 * g + 0.0722 * b, (0.0193 * r + 0.1192 * g + 0.9505 * b) / 1.08883};
    for (int i = 0; i < 3; i++) t[i] = t[i] > 0.008856 ? cbrt(t[i]) : 7.787 * t[i] + 16.0 / 116;
    o[0] = 116 * t[1] - 16; o[1] = 500 * (t[0] - t[1]); o[2] = 200 * (t[1] - t[2]);
}
static void from_lab(double L, double a, double b, uint8_t *o) {
    double fy = (L + 16) / 116, t[3] = {fy + a / 500, fy, fy - b / 200};
    for (int i = 0; i < 3; i++) { double q = t[i] * t[i] * t[i]; t[i] = q > 0.008856 ? q : (t[i] - 16.0 / 116) / 7.787; }
    double X = t[0] * 0.95047, Y = t[1], Z = t[2] * 1.08883;
    double v[3] = {3.2406 * X - 1.5372 * Y - 0.4986 * Z, -0.9689 * X + 1.8758 * Y + 0.0415 * Z, 0.0557 * X - 0.2040 * Y + 1.0570 * Z};
    for (int i = 0; i < 3; i++) {
        double q = (v[i] <= 0.0031308 ? 12.92 * v[i] : 1.055 * pow(v[i], 1 / 2.4) - 0.055) * 255;
        o[i] = (uint8_t)(q < 0 ? 0 : q > 255 ? 255 : nearbyint(q));
    }
}
static double len2(double a, double b) { return sqrt(a * a + b * b); }  /* not the library's: glibc 2.35's new symbol, the Linux package needs 2.34 */
static double clampd(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
/* rc.py recolour(S, B, A): S = the 2010 chip of the 1.2.0 cell B; A = the 1.2.0 cell to match, the same picture in other colours. Per colour
 * class of S: the mean Lab of B and of A under its pixels. mm: A's tone, with S's differences between its classes. lch: A plus S's offset
 * from B in lightness, chroma and hue (the chip-wide lightness offset fades out as A moves away from B) */
static void recolour(cell_t *s, const cell32_t *B, const cell32_t *A, int mm) {
    struct { uint8_t c[3]; double b[3], a[3], lc[3]; int n; } cl[256];
    uint8_t of[256] = {0};
    int nc = 0, N = 0;
    for (int i = 0; i < 256; i++) {
        if (!s->p[4 * i + 3]) continue;
        int j = 0;
        while (j < nc && memcmp(cl[j].c, s->p + 4 * i, 3)) j++;
        if (j == nc) { memset(&cl[j], 0, sizeof cl[j]); memcpy(cl[j].c, s->p + 4 * i, 3); to_lab(cl[j].c, cl[j].lc); nc++; }
        of[i] = (uint8_t)j;
        double m[2][3] = {{0}};
        int n[2] = {0};
        for (int w = 0; w < 2; w++)
            for (int k = 0; k < 4; k++) {
                const uint8_t *q = (w ? A : B)->p + ((2 * (i >> 4) + (k >> 1)) * 32 + 2 * (i & 15) + (k & 1)) * 4;
                if (!q[3]) continue;
                double l[3]; to_lab(q, l);
                for (int t = 0; t < 3; t++) m[w][t] += l[t];
                n[w]++;
            }
        if (!n[0] || !n[1]) continue;
        for (int t = 0; t < 3; t++) { cl[j].b[t] += m[0][t] / n[0]; cl[j].a[t] += m[1][t] / n[1]; }
        cl[j].n++; N++;
    }
    if (!N) return;
    double Bc[3] = {0}, Ac[3] = {0}, Lc = 0, Cc = 0, Cb = 0;  /* chip-wide means */
    for (int j = 0; j < nc; j++) {
        if (!cl[j].n) continue;
        for (int t = 0; t < 3; t++) { cl[j].b[t] /= cl[j].n; cl[j].a[t] /= cl[j].n; Bc[t] += cl[j].b[t] * cl[j].n / N; Ac[t] += cl[j].a[t] * cl[j].n / N; }
        Lc += cl[j].lc[0] * cl[j].n / N; Cc += len2(cl[j].lc[1], cl[j].lc[2]) * cl[j].n / N; Cb += len2(cl[j].b[1], cl[j].b[2]) * cl[j].n / N;
    }
    const double rbar = Cb > 4 && Cc > 4 ? Cc / Cb : 1, pi = 3.14159265358979323846;
    const double shift = (Lc - Bc[0]) * fmin(1, sqrt((Ac[0] - Bc[0]) * (Ac[0] - Bc[0]) + (Ac[1] - Bc[1]) * (Ac[1] - Bc[1]) + (Ac[2] - Bc[2]) * (Ac[2] - Bc[2])) / 60);
    for (int j = 0; j < nc; j++) {
        if (!cl[j].n) continue;  /* nothing of 1.2.0 under this colour: it stays */
        const double *lc = cl[j].lc, *b = cl[j].b, *a = cl[j].a;
        double cc = len2(lc[1], lc[2]), cb = len2(b[1], b[2]), ca = len2(a[1], a[2]), h = atan2(a[2], a[1]), L, c;
        if (mm) { L = a[0] + (lc[0] - b[0]) - (Lc - Bc[0]); c = ca * (cb > 4 ? clampd(cc / cb / rbar, 0.7, 1.0) : 1); }
        else {
            L = a[0] - shift + (lc[0] - b[0]); c = ca * (cb > 4 ? clampd(cc / cb, 0.6, 1.3) : 1);
            if (cb > 8 && cc > 8 && ca > 8) {
                double dh = fmod(atan2(lc[2], lc[1]) - atan2(b[2], b[1]) + pi, 2 * pi);
                if (dh < 0) dh += 2 * pi;
                h += clampd(dh - pi, -0.25, 0.25);
            }
        }
        from_lab(clampd(L, 2, 99), c * cos(h), c * sin(h), cl[j].c);
    }
    for (int i = 0; i < 256; i++) if (s->p[4 * i + 3]) memcpy(s->p + 4 * i, cl[of[i]].c, 3);
}
static void recolour_nn(cell_t *s, const nn_t *nn) { for (int i = 0; i < 256; i++) if (s->p[4 * i + 3]) nn_map(nn, s->p + 4 * i, s->p + 4 * i); }

enum { CS_GAP, CS_2010, CS_BORROW, CS_JORSAL1, CS_DERIVED, CS_TWIN, CS_N };
static int decide_row(int mc, int k, int cell) {
    const int key = mc << 16 | k << 8 | cell;
    int lo = 0, hi = (int)(sizeof k_decide / sizeof k_decide[0]) - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2, v = k_decide[m].mc << 16 | k_decide[m].k << 8 | k_decide[m].cell;
        if (v == key) return m;
        if (v < key) lo = m + 1; else hi = m - 1;
    }
    return -1;
}
/* our art for 1.2.0's mc<mc>_<k> cell (A = its 1.2.0 pixels; nn = the sheet's _0 -> _k colour change or NULL); returns CS_*, CS_GAP = none */
static int chip_ours(void *obb, int mc, int k, int cell, const cell32_t *A, const nn_t *nn, cell_t *o) {
    int r = decide_row(mc, k, cell);
    if (r < 0) {
        uint8_t pal[256][3];
        if (cell2010(mc, k, cell, o) == 0) return CS_2010;
        if (k == 0 || swap2010(mc, k, pal) >= 0 || cell2010(mc, 0, cell, o)) return CS_GAP;
        if (nn) recolour_nn(o, nn);
        chip_mask(o, A);
        return CS_DERIVED;
    }
    const char op = k_decide[r].op;
    const int masked = k_decide[r].masked;
    if (op == 'G') return CS_GAP;
    if (op == 'F') {  /* our finished art of another cell (an animation's frame 0, or the same picture on any sheet; never an F row itself), worked
                        * out here again instead of in a second pass over the sheets; its kind goes with it (real art is above Jorsal1's) */
        const int m0 = k_decide[r].smc, k0 = k_decide[r].sk, c0 = k_decide[r].scell, r0 = decide_row(m0, k0, c0);
        cell32_t A0;
        if (r0 >= 0 && k_decide[r0].op == 'F') return CS_GAP;
        if ((cell120(obb, m0, k0, c0, &A0) && cell120(obb, m0, 0, c0, &A0)) || !any_alpha(A0.p, 1024)) return CS_GAP;
        if (m0 == mc && k0 == k) return chip_ours(obb, mc, k, c0, &A0, nn, o);
        nn_t *n0 = k0 ? malloc(sizeof *n0) : NULL;
        char d0[32], dk[32]; snprintf(d0, sizeof d0, "mc%d_0.dat", m0); snprintf(dk, sizeof dk, "mc%d_%d.dat", m0, k0);
        if (n0 && nn_open(obb, d0, dk, n0)) { free(n0); n0 = NULL; }
        const int kind = chip_ours(obb, m0, k0, c0, &A0, n0, o);
        free(n0);
        return kind;
    }
    if (cell2010(k_decide[r].smc, k_decide[r].sk, k_decide[r].scell, o)) return CS_GAP;  /* not in the player's download */
    if (op == 'O' || op == 'B') { if (masked) chip_mask(o, A); return op == 'O' ? CS_2010 : CS_BORROW; }
    cell32_t B;
    if (op == 'N' || op == 'L') {
        if (cell120(obb, mc, 0, cell, &B) == 0) { if (masked) chip_mask(o, &B); if (op == 'L') recolour(o, &B, A, 0); }
        if (op == 'N' && nn) recolour_nn(o, nn);
        chip_mask(o, A);
        return CS_DERIVED;
    }
    if (cell120(obb, k_decide[r].tmc, k_decide[r].tk, k_decide[r].tcell, &B)) return CS_GAP;
    if (masked) chip_mask(o, &B);
    if (op == 'T') { recolour(o, &B, A, 1); chip_mask(o, A); }
    return CS_TWIN;
}
/* Jorsal1's chips usable for this sheet: digits 1-7 (8 = a 1.2.0 downscale: ours is the fill's job), not refused, and for an animated tile every
 * frame that 1.2.0 draws, so that it never changes style while it runs */
static void jor_usable(int mc, int k, const uint8_t *jr, const char *jd, const uint8_t has120[256], uint8_t use[256]) {
    memset(use, 0, 256);
    for (int c = 0; jr && c < 256; c++) {
        if (jd[c] < '1' || jd[c] > '7') continue;
        for (int i = 0; i < 256 && !use[c]; i++) use[c] = jr[((size_t)((c >> 4) * 16 + (i >> 4)) * 256 + (c & 15) * 16 + (i & 15)) * 4 + 3] != 0;
    }
    for (size_t i = 0; i < sizeof k_jor_refused / sizeof k_jor_refused[0]; i++) if (k_jor_refused[i].mc == mc && k_jor_refused[i].k == k) use[k_jor_refused[i].cell] = 0;
    for (size_t i = 0; i < sizeof k_anim / sizeof k_anim[0]; i++) {
        if (k_anim[i].mc != mc) continue;
        int b = k_anim[i].cell, all = 1;
        for (int f = b; f < b + 3 && f < 256; f++) if (has120[f] && !use[f]) all = 0;
        for (int f = b; !all && f < b + 3 && f < 256; f++) use[f] = 0;
    }
}

/* ---- the desert sheets' fill "tone" (B117, scratch-b/b117/SPEC-FILL-A.md + routeA.py; owner 12-16: "method A"): `half`, then more contrast,
 * few tones per tile, lone pixels cleaned up, and the colours moved the way the sheet's finished tiles moved from 1.2.0 to 2010, so that the
 * sand shows no squares. Only these four sheets, where it also counts as covered (ORCH 12-16); `half` never does ---- */
static const struct { uint8_t mc, k; } k_tone[] = {{39, 0}, {50, 1}, {50, 2}, {72, 0}};
static uint32_t (*g_uses)[16][256];  /* [100]: how often the maps draw each chip (uses_map); NULL = not counted */
static int is_tone(int mc, int k) { for (size_t i = 0; i < sizeof k_tone / sizeof k_tone[0]; i++) if (k_tone[i].mc == mc && k_tone[i].k == k) return 1; return 0; }
static double dist2(const double *a, const double *b) { return (a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]); }
static int cmp_lab(const void *a, const void *b) { const double *x = a, *y = b; for (int i = 0; i < 3; i++) if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1; return 0; }
enum { TN_L = 20, TN_AB = 46, TN_CELLS = TN_L * TN_AB * TN_AB, TN_PAL = 160, TN_HASH = 1 << 16 };
typedef struct { double d[3], w; int n; } tone_bin_t;
typedef struct { double w; uint32_t rgb1; } tone_col_t;  /* rgb + 1, 0 = free */
typedef struct { tone_bin_t *bin; double lab[TN_PAL][3]; uint8_t rgb[TN_PAL][3]; int npal; } tone_t;
static int cmp_col(const void *a, const void *b) {
    const tone_col_t *x = a, *y = b;
    return x->w != y->w ? (x->w > y->w ? -1 : 1) : x->rgb1 < y->rgb1 ? -1 : x->rgb1 > y->rgb1;
}
static int tone_cell(const double *l, int *c) {  /* the Lab cell of 6 units; -1 = outside (no such sRGB colour) */
    c[0] = (int)nearbyint(l[0] / 6) + 1; c[1] = (int)nearbyint(l[1] / 6) + TN_AB / 2; c[2] = (int)nearbyint(l[2] / 6) + TN_AB / 2;
    return c[0] < 1 || c[0] >= TN_L - 1 || c[1] < 1 || c[1] >= TN_AB - 1 || c[2] < 1 || c[2] >= TN_AB - 1 ? -1 : (c[0] * TN_AB + c[1]) * TN_AB + c[2];
}
/* learn from the sheet's finished cells (mask) in `o` against 1.2.0's (A); 0 = fewer than 8 of them */
static int tone_open(tone_t *t, const uint8_t *o, const cell32_t *A, const uint8_t mask[32], int mc, int k) {
    memset(t, 0, sizeof *t);
    int n = 0;
    for (int c = 0; c < 256; c++) n += mask[c >> 3] >> (c & 7) & 1;
    if (n < 8) return 0;
    t->bin = calloc(TN_CELLS, sizeof *t->bin);
    tone_col_t *h = calloc(TN_HASH, sizeof *h);
    if (!t->bin || !h) { free(t->bin); free(h); t->bin = NULL; return 0; }
    for (int c = 0; c < 256; c++) {
        if (!(mask[c >> 3] >> (c & 7) & 1)) continue;
        const uint32_t uses = g_uses && mc < 100 ? g_uses[mc][k][c] : 1;
        const double w = sqrt(uses ? uses : 1);
        for (int i = 0; i < 256; i++) {
            const uint8_t *f = o + ((size_t)((c >> 4) * 32 + 2 * (i >> 4)) * 512 + (c & 15) * 32 + 2 * (i & 15)) * 4;
            int m[3] = {0}, no = 0, cc[3];
            for (int q = 0; q < 4; q++) {
                const uint8_t *p = A[c].p + ((2 * (i >> 4) + (q >> 1)) * 32 + 2 * (i & 15) + (q & 1)) * 4;
                if (p[3]) { for (int z = 0; z < 3; z++) m[z] += p[z]; no++; }
            }
            if (!f[3] || no < 2) continue;
            const uint8_t av[3] = {(uint8_t)(m[0] / no), (uint8_t)(m[1] / no), (uint8_t)(m[2] / no)};
            double a[3], b[3];
            to_lab(av, a); to_lab(f, b);
            const int at = tone_cell(a, cc);
            if (at >= 0) { for (int z = 0; z < 3; z++) t->bin[at].d[z] += w * (b[z] - a[z]); t->bin[at].w += w; t->bin[at].n++; }
            const uint32_t rgb1 = ((uint32_t)f[0] << 16 | (uint32_t)f[1] << 8 | f[2]) + 1;
            uint32_t at2 = rgb1 * 2654435761u >> 16;
            for (int tries = 0; tries < TN_HASH; tries++, at2 = (at2 + 1) & (TN_HASH - 1))
                if (!h[at2].rgb1 || h[at2].rgb1 == rgb1) { h[at2].rgb1 = rgb1; h[at2].w += w; break; }
        }
    }
    int nc = 0;
    for (int i = 0; i < TN_HASH; i++) if (h[i].rgb1) h[nc++] = h[i];
    qsort(h, (size_t)nc, sizeof *h, cmp_col);
    for (t->npal = 0; t->npal < nc && t->npal < TN_PAL; t->npal++) {
        const uint32_t v = h[t->npal].rgb1 - 1;
        t->rgb[t->npal][0] = (uint8_t)(v >> 16); t->rgb[t->npal][1] = (uint8_t)(v >> 8); t->rgb[t->npal][2] = (uint8_t)v;
        to_lab(t->rgb[t->npal], t->lab[t->npal]);
    }
    free(h);
    return 1;
}
static void tone_match(const tone_t *t, uint8_t *c) {  /* one tone: the mean shift of its Lab cell and the 26 around it, then the nearest finished colour within 4.5 */
    double p[3], sum[3] = {0}, w = 0;
    int cc[3], n = 0;
    to_lab(c, p);
    const int own = tone_cell(p, cc);
    if (own >= 0 && t->bin[own].n >= 8) {
        for (int i = 0; i < 27; i++) {
            const int d[3] = {i / 9 - 1, i / 3 % 3 - 1, i % 3 - 1};
            const tone_bin_t *e = &t->bin[((cc[0] + d[0]) * TN_AB + cc[1] + d[1]) * TN_AB + cc[2] + d[2]];
            if (!e->n) continue;
            const double at[3] = {(cc[0] - 1 + d[0]) * 6.0, (cc[1] - TN_AB / 2 + d[1]) * 6.0, (cc[2] - TN_AB / 2 + d[2]) * 6.0}, g = exp(-dist2(p, at) / 14);
            for (int z = 0; z < 3; z++) sum[z] += g * e->d[z];
            w += g * e->w; n += e->n;
        }
        if (n >= 40 && w > 0) {
            for (int z = 0; z < 3; z++) sum[z] /= w;
            if (sum[0] * sum[0] + sum[1] * sum[1] + sum[2] * sum[2] <= 100) for (int z = 0; z < 3; z++) p[z] += sum[z];
        }
    }
    int best = -1; double bd = 4.5 * 4.5;
    for (int i = 0; i < t->npal; i++) { double d = dist2(t->lab[i], p); if (d < bd || (best < 0 && d <= bd)) { bd = d; best = i; } }
    if (best >= 0) memcpy(c, t->rgb[best], 3);
    else from_lab(p[0] < 1 ? 1 : p[0] > 99 ? 99 : p[0], p[1], p[2], c);
}
static void tone_chip(const fill_ctx_t *f, const tone_t *t, int chip, uint8_t *o) {
    double l[256][3], v[256][3], pt[256][4], cs[11][3], near[256];
    int on[256], idx[256], out[256], n = 0, np = 0, nc = 0;
    for (int i = 0; i < 256; i++) {
        const int q = f->half[(size_t)((chip >> 4) * 16 + (i >> 4)) * 256 + (chip & 15) * 16 + (i & 15)];
        on[i] = q != 0;
        if (q) { to_lab(f->t120->pal[q], l[i]); n++; }
    }
    if (!n) return;
    double m[3] = {0}, sl = 0, sc = 0;
    for (int i = 0; i < 256; i++) {  /* contrast against the 3x3 mean inside the tile */
        if (!on[i]) continue;
        double sum = 0; int cnt = 0;
        for (int y = (i >> 4) - 1; y <= (i >> 4) + 1; y++) for (int x = (i & 15) - 1; x <= (i & 15) + 1; x++)
            if (x >= 0 && y >= 0 && x < 16 && y < 16 && on[y * 16 + x]) { sum += l[y * 16 + x][0]; cnt++; }
        sum /= cnt;
        v[i][0] = clampd(sum + 1.35 * (l[i][0] - sum), 1, 99); v[i][1] = l[i][1]; v[i][2] = l[i][2];
        for (int z = 0; z < 3; z++) m[z] += v[i][z] / n;
    }
    for (int i = 0; i < 256; i++) if (on[i]) {
        sl += (v[i][0] - m[0]) * (v[i][0] - m[0]) / n; sc += ((v[i][1] - m[1]) * (v[i][1] - m[1]) + (v[i][2] - m[2]) * (v[i][2] - m[2])) / n;
        for (int z = 0; z < 3; z++) pt[np][z] = nearbyint(v[i][z] * 10) / 10;
        pt[np++][3] = 1;
    }
    const double e = sqrt(sl) + sqrt(sc);
    const int want = e < 1.5 ? 2 : e < 3 ? 3 : e < 5 ? 4 : e < 8 ? 6 : e < 13 ? 8 : 11;
    qsort(pt, (size_t)np, sizeof pt[0], cmp_lab);
    int nu = 0;
    for (int i = 0; i < np; i++) { if (nu && !cmp_lab(pt[nu - 1], pt[i])) pt[nu - 1][3]++; else { if (nu != i) memcpy(pt[nu], pt[i], sizeof pt[0]); nu++; } }
    /* k-means: the darkest, the lightest, then always the farthest (weighted) colour; 12 rounds */
    memcpy(cs[nc++], pt[0], sizeof cs[0]);
    if (nu > 1) memcpy(cs[nc++], pt[nu - 1], sizeof cs[0]);
    for (int i = 0; i < nu; i++) { near[i] = dist2(pt[i], cs[0]); if (nc > 1) near[i] = fmin(near[i], dist2(pt[i], cs[1])); }
    while (nc < want) {
        int far = 0;
        for (int i = 1; i < nu; i++) if (near[i] * sqrt(pt[i][3]) > near[far] * sqrt(pt[far][3])) far = i;
        if (near[far] < 4) break;
        memcpy(cs[nc++], pt[far], sizeof cs[0]);
        for (int i = 0; i < nu; i++) near[i] = fmin(near[i], dist2(pt[i], cs[nc - 1]));
    }
#define NEAREST(p, j) do { j = 0; for (int q_ = 1; q_ < nc; q_++) if (dist2(p, cs[q_]) < dist2(p, cs[j])) j = q_; } while (0)
    for (int round = 0; round < 12; round++) {
        double s[11][4] = {{0}}; int same = 1;
        for (int i = 0; i < nu; i++) { int j; NEAREST(pt[i], j); for (int z = 0; z < 3; z++) s[j][z] += pt[i][z] * pt[i][3]; s[j][3] += pt[i][3]; }
        for (int j = 0; j < nc; j++) for (int z = 0; z < 3 && s[j][3] > 0; z++) { double c = s[j][z] / s[j][3]; same &= c == cs[j][z]; cs[j][z] = c; }
        if (same) break;
    }
    for (int i = 0; i < 256; i++) { idx[i] = -1; if (on[i]) NEAREST(v[i], idx[i]); }
#undef NEAREST
    for (int i = 0; i < 256; i++) {  /* a pixel unlike its 4 neighbours: their most common tone, if two share it and it is close */
        out[i] = idx[i];
        if (idx[i] < 0) continue;
        const int x = i & 15, y = i >> 4, nb[4] = {x ? idx[i - 1] : -1, x < 15 ? idx[i + 1] : -1, y ? idx[i - 16] : -1, y < 15 ? idx[i + 16] : -1};
        int best = -1, bn = 0, like = 0;
        for (int a = 0; a < 4; a++) {
            if (nb[a] < 0) continue;
            int c = 0;
            for (int b = 0; b < 4; b++) c += nb[b] == nb[a];
            like |= nb[a] == idx[i];
            if (c > bn) { bn = c; best = nb[a]; }
        }
        if (!like && bn >= 2 && dist2(cs[idx[i]], cs[best]) < 100) out[i] = best;
    }
    uint8_t rgb[11][3];
    for (int j = 0; j < nc; j++) { from_lab(cs[j][0], cs[j][1], cs[j][2], rgb[j]); if (t->bin) tone_match(t, rgb[j]); }
    for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {
        const int j = out[(y >> 1) * 16 + (x >> 1)];
        uint8_t *d = o + ((size_t)((chip >> 4) * 32 + y) * 512 + (chip & 15) * 32 + x) * 4;
        if (j >= 0) { memcpy(d, rgb[j], 3); d[3] = 255; } else memset(d, 0, 4);
    }
}

/* B119 - B122: mixed tiles (dirt, plants, stumps on grass; a tree tip) take their grass pixels from a finished tile, the lawn or the crown around
 * them, so that no brighter square is left. Grass = the player's own 1.2.0 tile, halved, is within `near` (Lab) of the mean colour of a 1.2.0 lawn
 * tile: computed here, no shape is stored. The last step of a sheet; pixels only, the coverage stays. A source is on the same sheet or on one the
 * loop did before (gendecide.py checks it) and never in the list itself; without it in the download the tile stays as it is */
static struct { int id, k, cell; uint8_t px[32 * 32 * 4]; } g_lawn[16];  /* gendecide.py stops when there are more sources */
static int g_nlawn;
static void half120(const cell32_t *c, cell_t *o) {  /* 2x2 mean of the opaque pixels; clear when fewer than two are */
    for (int i = 0; i < 256; i++) {
        int sum[3] = {0}, n = 0;
        for (int j = 0; j < 4; j++) {
            const uint8_t *q = c->p + (((i >> 4) * 2 + (j >> 1)) * 32 + (i & 15) * 2 + (j & 1)) * 4;
            if (q[3]) { for (int z = 0; z < 3; z++) sum[z] += q[z]; n++; }
        }
        for (int z = 0; z < 3; z++) o->p[4 * i + z] = (uint8_t)(n >= 2 ? sum[z] / n : 0);
        o->p[4 * i + 3] = n >= 2 ? 255 : 0;
    }
}
static int lawn_mask(void *obb, int i, uint8_t on[256]) {  /* k_lawn[i]: the pixels to take; 0 = known */
    memset(on, 1, 256);
    if (!k_lawn[i].near) return 0;
    cell32_t big; cell_t c;
    double mean[3] = {0}, l[3];
    if (cell120(obb, k_lawn[i].rmc, k_lawn[i].rk, k_lawn[i].rcell, &big)) return -1;
    half120(&big, &c);
    for (int q = 0; q < 256; q++) { to_lab(c.p + 4 * q, l); for (int z = 0; z < 3; z++) mean[z] += l[z] / 256; }
    if (cell120(obb, k_lawn[i].mc, k_lawn[i].k, k_lawn[i].cell - k_lawn[i].frame, &big)) return -1;
    half120(&big, &c);
    for (int q = 0; q < 256; q++) { to_lab(c.p + 4 * q, l); on[q] = c.p[4 * q + 3] && dist2(l, mean) <= k_lawn[i].near * k_lawn[i].near; }
    return 0;
}
static void lawn_step(void *obb, int id, int k, uint8_t *o) {
    const int rows = (int)(sizeof k_lawn / sizeof k_lawn[0]);
#define LAWN_AT(c, y) (o + ((size_t)(((c) >> 4) * 32 + (y)) * 512 + ((c) & 15) * 32) * 4)
    for (int i = 0; i < rows; i++) {  /* this sheet's own source tiles */
        int have = k_lawn[i].smc != id || k_lawn[i].sk != k;
        for (int j = 0; j < g_nlawn; j++) have |= g_lawn[j].id == id && g_lawn[j].k == k && g_lawn[j].cell == k_lawn[i].scell;
        if (have || g_nlawn >= (int)(sizeof g_lawn / sizeof g_lawn[0])) continue;
        g_lawn[g_nlawn].id = id; g_lawn[g_nlawn].k = k; g_lawn[g_nlawn].cell = k_lawn[i].scell;
        for (int y = 0; y < 32; y++) memcpy(g_lawn[g_nlawn].px + y * 128, LAWN_AT(k_lawn[i].scell, y), 128);
        g_nlawn++;
    }
    for (int i = 0; i < rows; i++) {
        if (k_lawn[i].mc != id || k_lawn[i].k != k) continue;
        const uint8_t *s = NULL;
        for (int j = 0; j < g_nlawn; j++) if (g_lawn[j].id == k_lawn[i].smc && g_lawn[j].k == k_lawn[i].sk && g_lawn[j].cell == k_lawn[i].scell) s = g_lawn[j].px;
        uint8_t on[256];
        if (!s || lawn_mask(obb, i, on)) continue;
        for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {
            uint8_t *d = LAWN_AT(k_lawn[i].cell, y) + x * 4;
            if (on[(y >> 1) * 16 + (x >> 1)] && d[3] && s[(y * 32 + x) * 4 + 3]) memcpy(d, s + (y * 32 + x) * 4, 4);
        }
    }
#undef LAWN_AT
}
static void pct_to(int p);
enum { PCT_CHIPS = 5, PCT_CHARA = 45, PCT_MON = 70, PCT_AUTO = 85, PCT_MAPS = 95 };  /* where the steps of an import start on the progress bar */
static void convert_chips(chap_t *ch, int nch, void *obb, SDL_IOStream *mf, int *nout, int *nfillsheets) {
    for (int oi = 0; oi < nch; oi++) {
        int c = g_order[oi];
        chipidx_t *x = calloc(1, sizeof *x);
        if (!x) continue;
        boot_index(&ch[c], 48, chip_cb, x);
        uint8_t seen[MAX_ID] = {0};
        for (int i = 0; i < x->n; i++) {
            int id = x->r[i].id;
            if (id < 0 || id >= MAX_ID || seen[id] || g_nchip[id] >= MAX_CH) continue;
            asset_t *a = malloc(sizeof *a);
            if (a && asset_chip(&ch[c], &x->r[i], a) == 0 && a->im.w == 256 && a->im.h == 256) {
                if (!g_nchip[id]) g_chiplab[id] = ch[c].label;
                g_chip[id][g_nchip[id]++] = a; seen[id] = 1;
            } else { if (a) asset_free(a); free(a); }
        }
        free(x);
    }
    for (int id = 0; id < 100; id++)
        for (int k = 0; k < 16; k++) {
            if (!k) pct_to(PCT_CHIPS + (PCT_CHARA - PCT_CHIPS) * id / 100);
            char base[16], name[24], dat[32];
            snprintf(base, sizeof base, "mc%d", id); snprintf(name, sizeof name, "%s_%d", base, k); snprintf(dat, sizeof dat, "%s.dat", name);
            if (!sheet120(obb, id, k)) continue;
            g_chiphas[id][k] = 1;
            char jd[257]; uint8_t *jr = j_chips(id, k, jd);
            uint8_t *o = calloc(512 * 512 * 4, 1), *mask = g_chipmask[id][k], has[256], use[256];
            cell32_t *A = malloc(256 * sizeof *A);
            nn_t *nn = k ? malloc(sizeof *nn) : NULL;
            if (nn) { char d0[32]; snprintf(d0, sizeof d0, "%s_0.dat", base); if (nn_open(obb, d0, dat, nn)) { free(nn); nn = NULL; } }
            int n[CS_N] = {0}, covered = 0;
            if (o && A) {
                for (int c = 0; c < 256; c++) { cell120(obb, id, k, c, &A[c]); has[c] = (uint8_t)any_alpha(A[c].p, 1024); }
                jor_usable(id, k, jr, jd, has, use);
                for (int c = 0; c < 256; c++) {
                    if (!has[c]) continue;  /* nothing drawn there */
                    cell_t art;
                    int s = chip_ours(obb, id, k, c, &A[c], nn, &art);
                    if (s != CS_2010 && s != CS_BORROW && use[c]) {
                        for (int i = 0; i < 256; i++) {
                            const uint8_t *q = jr + ((size_t)((c >> 4) * 16 + (i >> 4)) * 256 + (c & 15) * 16 + (i & 15)) * 4;
                            if (q[3] >= 128) { memcpy(art.p + 4 * i, q, 3); art.p[4 * i + 3] = 255; } else memset(art.p + 4 * i, 0, 4);
                        }
                        s = CS_JORSAL1;
                    }
                    n[s]++;
                    if (s == CS_GAP) continue;
                    mask[c >> 3] |= (uint8_t)(1 << (c & 7));
                    covered++;
                    for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++)
                        memcpy(o + ((size_t)((c >> 4) * 32 + y) * 512 + (c & 15) * 32 + x) * 4, art.p + ((y >> 1) * 16 + (x >> 1)) * 4, 4);
                }
            }
            if (jr) stbi_image_free(jr);
            free(nn);
            /* the gaps: the fill step (g_fill, pluggable), drawn only under rule C (or B); a sheet with nothing but gaps is convert_auto's */
            int fills = 0;
            const int tone = o && A && is_tone(id, k);
            icpi_t ti;
            if ((covered || tone) && n[CS_GAP] && icp_read_indexed(obb, dat, &ti) == 0) {
                fill_ctx_t fc = {&ti, sheet120(obb, id, k), NULL, id, k, mask, g_nchip[id] ? g_chip[id][0] : NULL};
                if (g_fill->begin(&fc) == 0) {
                    uint8_t gap[256];
                    tone_t tn = {0};
                    for (int c = 0; c < 256; c++) gap[c] = has[c] && !(mask[c >> 3] >> (c & 7) & 1);
                    if (tone) tone_open(&tn, o, A, mask, id, k);
                    for (int c = 0; c < 256; c++) {
                        if (!gap[c]) continue;
                        if (tone) { tone_chip(&fc, &tn, c, o); mask[c >> 3] |= (uint8_t)(1 << (c & 7)); fills++; covered++; }
                        else fills += g_fill->chip(&fc, c, o) != 0;
                    }
                    free(tn.bin);
                    g_fill->end(&fc);
                }
                free(ti.idx);
            }
            free(A);
            if (covered) lawn_step(obb, id, k, o);
            if (covered && write_png(name, 512, 512, o) == 0) {
                char m[65];
                for (int q = 0; q < 32; q++) snprintf(m + 2 * q, 3, "%02x", mask[q]);
                static const char *const label[CS_N] = {NULL, "2010", "borrow", "jorsal1", "derived", "twin"};
                int top = CS_2010;  /* the sheet's source: the most common one */
                for (int s = CS_2010; s < CS_N; s++) if (n[s] > n[top]) top = s;
                manifest(mf, "file %s %s %s", name, label[top], g_nchip[id] ? g_chiplab[id] : "-");
                for (int s = CS_2010; s < CS_N; s++) if (n[s]) manifest(mf, " %s %d", label[s], n[s]);
                if (fills) manifest(mf, " filled %d %s", fills, tone ? "tone" : g_fill->name);
                manifest(mf, "\nchips %s %s\n", name, m);
                g_chipdone[id][k] = 1;
                (*nout)++;
                if (fills) (*nfillsheets)++;
            }
            free(o);
        }
    sheets_free();
}

/* the palettes k of a character / monster sheet looked at: 1.2.0 has fldchr2_k / fldchr4_k (Jobless, one palette per character) up to k 21
 * (W 12-21, the #19 matrix: k 16-21 had no pixel version, those characters fell back to the HD art when Jobless) */
#define NKC 32
static uint8_t g_chr_done[MAX_ID][NKC];  /* fldchr<id>_<k> written from 2010 art */
static uint8_t g_mon_done[MAX_ID][NKC];  /* mon<id>_<k> written */
static int g_notes;  /* the stand-in pack's overlay (the harp's notes) was drawn */
static int g_female;  /* issue #19: the female job sheets written (Warrior / Monk / Thief palettes 3, 5, 6 from the 2010 sheets 31, 33, 35) */
/* ---- characters ---- */
static int frame_cell(int w, int h, int cols120, int k) {  /* B105 5.2: the 2010 frame -> 1.2.0 cell, by sheet shape; -1 = not mapped */
    int cols = w / 16, r = k / cols, c = k % cols;
    if (w == 80 && h == 144 && cols120 == 5) return k == 26 ? -2 : k == 27 ? 26 : k;  /* party 5x6; 2010 frame 26 is empty */
    if (h == 72 && (w == 48 || w == 64 || w == 80) && cols120 == 5) return r * 5 + c;  /* NPC 3x3 / 4x3 / 5x3 */
    if (w == 112 && h == 48 && cols120 == 10) return k;                              /* job 7x2: the same linear index */
    return -1;
}
/* B106 one-off sheets (scratch tools/oneoff.py, cov/oneoff_frames.csv): 2010 rect -> 1.2.0 rect (x, y, w, h); src w 0 = a 1.2.0-only rect */
typedef struct { short id, s[4], d[4]; } oneoff_t;
static const oneoff_t k_oneoff[] = {
#define F61(i) {i, {0, 0, 32, 33}, {0, 0, 64, 64}}, {i, {32, 0, 32, 33}, {64, 0, 64, 64}}, {i, {64, 0, 32, 33}, {192, 0, 64, 64}}, {i, {64, 0, 32, 33}, {128, 0, 64, 64}}, \
    {i, {96, 0, 48, 33}, {256, 0, 96, 64}}
    F61(61), F61(161),
    /* the wings' frames (issue #31): each figure's own box; up to converter 3 both sheets were cut as if they were alike, through wings and heads.
     * 79 high, not 80: the row above the next cell stays empty, as in 1.2.0's own art, for the game's smoothing reads it (a thin line over the gliding ones) */
    {61, {0, 33, 64, 40}, {0, 65, 160, 79}}, {61, {64, 33, 64, 40}, {160, 65, 160, 79}}, {61, {0, 73, 58, 39}, {0, 145, 160, 79}}, {61, {58, 73, 60, 39}, {160, 145, 160, 79}},
    {161, {0, 33, 64, 44}, {0, 65, 160, 79}}, {161, {64, 33, 64, 44}, {160, 65, 160, 79}}, {161, {0, 77, 64, 35}, {0, 145, 160, 79}}, {161, {64, 77, 80, 35}, {160, 145, 160, 79}},
    {85, {0, 0, 16, 24}, {8, 0, 32, 48}}, {85, {16, 0, 16, 24}, {56, 0, 32, 48}}, {85, {32, 0, 16, 24}, {104, 0, 32, 48}}, {85, {48, 0, 16, 24}, {152, 0, 32, 48}},
    {86, {0, 0, 16, 24}, {0, 0, 48, 48}}, {86, {16, 0, 16, 24}, {48, 0, 48, 48}}, {86, {32, 0, 16, 24}, {96, 0, 48, 48}},
    {88, {0, 0, 13, 13}, {0, 0, 26, 26}}, {155, {0, 0, 12, 12}, {0, 0, 26, 26}}, {108, {0, 0, 13, 9}, {0, 0, 26, 18}},
    {92, {1, 0, 14, 16}, {0, 0, 32, 28}}, {92, {17, 0, 14, 16}, {32, 0, 32, 28}}, {92, {33, 0, 14, 16}, {64, 0, 32, 28}},
    {119, {0, 0, 16, 24}, {1, 1, 48, 48}}, {119, {16, 0, 16, 24}, {51, 1, 48, 48}}, {119, {0, 24, 16, 24}, {1, 51, 48, 48}}, {119, {16, 24, 16, 24}, {51, 51, 48, 48}},
    {119, {0, 48, 16, 24}, {1, 101, 48, 48}}, {119, {16, 48, 16, 24}, {51, 101, 48, 48}},
#define F141(r, c) {141, {24 * c, 24 * r, 24, 24}, {1 + 50 * c, 1 + 50 * r, 48, 48}}
    F141(0, 0), F141(0, 1), F141(0, 2), F141(1, 0), F141(1, 1), F141(1, 2), F141(2, 0), F141(2, 1), F141(2, 2),
    {151, {0, 0, 16, 16}, {0, 0, 32, 32}}, {151, {16, 0, 16, 16}, {32, 0, 32, 32}}, {151, {32, 0, 16, 16}, {64, 0, 32, 32}},
    {163, {0, 0, 16, 16}, {0, 0, 32, 32}}, {163, {16, 0, 16, 16}, {32, 0, 32, 32}}, {163, {32, 0, 16, 16}, {64, 0, 32, 32}},
    {159, {0, 0, 24, 24}, {0, 0, 40, 48}},
    {199, {0, 0, 40, 40}, {0, 0, 96, 96}}, {199, {40, 0, 40, 40}, {96, 0, 96, 96}}, {199, {80, 0, 40, 40}, {192, 0, 96, 96}},
    {200, {4, 4, 24, 24}, {0, 0, 64, 64}}, {200, {35, 3, 26, 26}, {64, 0, 64, 64}}, {200, {66, 2, 28, 28}, {128, 0, 64, 64}},
    {206, {2, 1, 24, 31}, {0, 0, 64, 64}}, {206, {30, 0, 24, 32}, {64, 0, 64, 64}}, {206, {58, 1, 24, 31}, {128, 0, 64, 64}},
    {138, {0, 0, 9, 19}, {0, 0, 32, 48}}, {138, {9, 0, 14, 17}, {32, 0, 32, 48}}, {138, {0, 19, 16, 6}, {0, 48, 32, 16}},
};
static const short k_straight2x[] = {9, 10, 100, 102, 107, 109, 111, 134, 147, 154};
#include "pix2010_blits.h"
static const short k_keep120[] = {64, 65, 211};  /* the others of B106's list are the same objects after all (k_blit) */
/* one table pair (oneoff.py place): the 2010 pixels of the src rect whose 8-connected component lies at least 30 % inside it; their box at
 * 2x, centred in x on the dst rect, its bottom on the rect's bottom, cropped evenly; the dst rect is cleared first */
static void oneoff_place(plane_t *pl, const img_t *im, const short *s, const short *d) {
    int W = im->w, H = im->h, sx = s[0], sy = s[1], sw = s[2] < W - sx ? s[2] : W - sx, sh = s[3] < H - sy ? s[3] : H - sy;
    int *lab = calloc((size_t)W * H, sizeof *lab), *stk = malloc((size_t)W * H * sizeof *stk), n = 0;
    uint8_t *keep = calloc((size_t)W * H, 1);
    if (!lab || !stk || !keep) { free(lab); free(stk); free(keep); return; }
    for (int p0 = 0; p0 < W * H; p0++) {
        if (lab[p0] || !im->px[p0]) continue;
        int top = 0, tot = 0, in = 0, first = p0;
        lab[p0] = ++n; stk[top++] = p0;
        while (top) {
            int p = stk[--top], px = p % W, py = p / W;
            tot++; in += px >= sx && px < sx + sw && py >= sy && py < sy + sh;
            for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
                int qx = px + dx, qy = py + dy, q = qy * W + qx;
                if (qx >= 0 && qy >= 0 && qx < W && qy < H && !lab[q] && im->px[q]) { lab[q] = n; stk[top++] = q; }
            }
        }
        if (in && in * 10 >= tot * 3)
            for (int p = first; p < W * H; p++) if (lab[p] == n) keep[p] = 1;
    }
    /* frames that touch their neighbours (61, 85): no component belongs to this rect, so it takes its own pixels */
    int any = 0;
    for (int y = sy; y < sy + sh; y++) for (int x = sx; x < sx + sw; x++) any |= keep[y * W + x];
    if (!any) {  /* its components, cut at the rect's edge: those of at least a tenth of the biggest one (the rest are a neighbour's tips) */
        memset(lab, 0, (size_t)W * H * sizeof *lab);
        int big = 0;
        for (int pass = 0; pass < 2; pass++) {
            if (pass) memset(lab, 0, (size_t)W * H * sizeof *lab);
            for (int y = sy; y < sy + sh; y++) for (int x = sx; x < sx + sw; x++) {
                if (lab[y * W + x] || !im->px[y * W + x]) continue;
                int top = 0, tot = 0;  /* stk holds the whole component: the part before `top` is done */
                lab[y * W + x] = 1; stk[tot++] = y * W + x;
                while (top < tot) {
                    int q0 = stk[top++];
                    for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
                        int qx = q0 % W + dx, qy = q0 / W + dy;
                        if (qx >= sx && qy >= sy && qx < sx + sw && qy < sy + sh && !lab[qy * W + qx] && im->px[qy * W + qx]) { lab[qy * W + qx] = 1; stk[tot++] = qy * W + qx; }
                    }
                }
                if (!pass) { if (tot > big) big = tot; }
                else if (tot * 10 >= big) for (int i = 0; i < tot; i++) keep[stk[i]] = 1;
            }
        }
    }
    int bx0 = W, by0 = H, bx1 = 0, by1 = 0;
    for (int y = sy; y < sy + sh; y++) for (int x = sx; x < sx + sw; x++)
        if (keep[y * W + x]) { if (x < bx0) bx0 = x; if (y < by0) by0 = y; if (x + 1 > bx1) bx1 = x + 1; if (y + 1 > by1) by1 = y + 1; }
    for (int y = d[1]; y < d[1] + d[3]; y++) for (int x = d[0]; x < d[0] + d[2]; x++) if (x < pl->cw && y < pl->ch) pl->idx[(size_t)y * pl->tw + x] = 0;
    if (bx1 > bx0) {
        int bw = 2 * (bx1 - bx0), bh = 2 * (by1 - by0), ox = d[0] + (d[2] - bw) / 2, oy = d[1] + d[3] - bh;
        for (int j = 0; j < bh; j++) for (int i = 0; i < bw; i++) {
            int tx = ox + i, ty = oy + j, X = bx0 + i / 2, Y = by0 + j / 2;
            if (tx < d[0] || tx >= d[0] + d[2] || ty < d[1] || ty >= d[1] + d[3] || tx >= pl->cw || ty >= pl->ch) continue;
            if (X < sx || X >= sx + sw || Y < sy || Y >= sy + sh || !keep[Y * W + X]) continue;
            pl->idx[(size_t)ty * pl->tw + tx] = im->px[Y * W + X];
        }
    }
    free(lab); free(stk); free(keep);
}
/* the character layout (shared by our 2010 sheets and Jorsal1's): the 2010 sheet `im` into the 1.2.0 sheet's plane: exactly 2x, B106's
 * one-off table (table id `tid`: Jorsal1's 164 is laid out as 141), or the standard frame map at cell + (9, 1). keep120: rects without a
 * 2010 frame keep 1.2.0's pixels (pl->keep). mf: log the 1.2.0 cells no frame filled (NULL = quiet). 1 = placed */
static int blit_plane(int mon, int tid, const img_t *im, plane_t *pl) {  /* k_blit: 1 = placed, 0 = no rows for this sheet, -1 = another 2010 layout */
    int n = 0;
    for (size_t i = 0; i < sizeof k_blit / sizeof k_blit[0]; i++) {
        if (k_blit[i].mon != mon || k_blit[i].id != tid) continue;
        if (k_blit[i].sx + k_blit[i].w > im->w || k_blit[i].sy + k_blit[i].h > im->h) return -1;
        n = 1;
    }
    const int glow = n && im->w > 31 && im->h > 25 && im->px[25 * im->w + 31];
    for (size_t i = 0; n && i < sizeof k_blit / sizeof k_blit[0]; i++) {
        if (k_blit[i].mon != mon || k_blit[i].id != tid || (k_blit[i].only && k_blit[i].only != (glow ? 1 : 2))) continue;
        for (int y = 0; y < 2 * k_blit[i].h; y++)
            for (int x = 0; x < 2 * k_blit[i].w; x++) {
                int u = x / 2, X = k_blit[i].dx + x, Y = k_blit[i].dy + y;
                uint8_t v = im->px[(size_t)(k_blit[i].sy + y / 2) * im->w + k_blit[i].sx + (k_blit[i].flip ? k_blit[i].w - 1 - u : u)];
                if (v && X >= k_blit[i].cx && Y >= k_blit[i].cy && X < k_blit[i].cx + k_blit[i].cw && Y < k_blit[i].cy + k_blit[i].ch && X < pl->cw && Y < pl->ch)
                    pl->idx[(size_t)Y * pl->tw + X] = v;
            }
    }
    return n;
}
static int cell_art(const icp_t *t0, int m, int cols120) {  /* the 1.2.0 sheet has any pixel in its 50x50 cell m */
    int x0 = (m % cols120) * 50, y0 = (m / cols120) * 50;
    for (int y = 0; y < 50 && y0 + y < t0->ch; y++) for (int x = 0; x < 50 && x0 + x < t0->tw; x++) if (t0->rgba[((size_t)(y0 + y) * t0->tw + x0 + x) * 4 + 3]) return 1;
    return 0;
}
static int chara_plane(int id, int tid, const img_t *im, const icp_t *t0, plane_t *pl, int *keep120, SDL_IOStream *mf) {
    int w = im->w, h = im->h, cols120 = t0->cw / 50, nf = (w / 16) * (h / 24), straight = 0, oneoff = 0;
    for (size_t i = 0; i < sizeof k_straight2x / sizeof k_straight2x[0]; i++) straight |= k_straight2x[i] == tid;
    for (size_t i = 0; i < sizeof k_oneoff / sizeof k_oneoff[0]; i++) oneoff |= k_oneoff[i].id == tid;
    *keep120 = 0;
    const int bl = blit_plane(0, tid, im, pl);
    if (bl) return bl > 0;
    if (straight || (t0->cw == 2 * w && t0->ch == 2 * h)) { plane_put2x(pl, im, 0, 0, w, h, 0, 0); return 1; }  /* objects: exactly 2x */
    if (oneoff) {  /* B106 hand table; rects without a 2010 frame keep the 1.2.0 pixels */
        pl->keep = calloc((size_t)t0->tw * t0->th, 1);
        for (size_t i = 0; pl->keep && i < (size_t)t0->tw * t0->th; i++) pl->keep[i] = 1;
        for (size_t i = 0; i < sizeof k_oneoff / sizeof k_oneoff[0]; i++) {
            if (k_oneoff[i].id != tid) continue;
            oneoff_place(pl, im, k_oneoff[i].s, k_oneoff[i].d);
            const short *d = k_oneoff[i].d;
            for (int y = d[1]; pl->keep && y < d[1] + d[3] && y < t0->ch; y++) for (int x = d[0]; x < d[0] + d[2] && x < t0->cw; x++) pl->keep[(size_t)y * t0->tw + x] = 0;
        }
        *keep120 = 1;
        return 1;
    }
    if (cols120 < 1 || w % 16 || h % 24 || frame_cell(w, h, cols120, 0) == -1) return 0;
    /* B106: every 1.2.0 character draw (field persons, battle poses, the multi-part enemies) cuts the 48x48 rect at (1, 1) of its 50x50
     * cell, the figure 32 wide at x 9..40: the 2x 2010 frame (32x48) goes at cell offset (9, 1), its bottom row on y 48 */
    int ncell = cols120 * (t0->ch / 50);
    uint8_t used[96] = {0};
    for (int f = 0; f < nf; f++) {
        int m = frame_cell(w, h, cols120, f);
        if (m < 0 || m >= ncell || m >= 96 || (m / cols120) * 50 + 50 > t0->ch) continue;
        /* W 12-21 (the #19 matrix): a blank 2010 frame does not take its cell (Frey's cell 14 stayed empty: the stand-in below never ran),
         * and a cell 1.2.0 leaves empty stays empty (the Jobless sheets got a stray 2010 arm piece in cell 8, a cell 1.2.0 never fills) */
        int sx = (f % (w / 16)) * 16, sy = (f / (w / 16)) * 24, sw = 16, ox = 9, ink = 0;
        if (w == 80) {  /* B149 (12-22, the 2010 battle data's own rects): two poses are wider than the 16 px frame */
            if (f == 25 && h == 144) { sx = 0; sw = 24; ox = 1; }  /* KO, lying: 24 x 24, into the half of frame 26 we called empty (the head or legs were cut) */
            else if (f == 9) { sx = 60; sw = 20; ox = 1; }         /* the wave: the raised hand reaches 4 px into frame 8; the body stays at 9 */
            else if (f == 8) continue;                              /* holds only that hand (below for the two sheets that use the cell) */
        }
        for (int y = 0; y < 24 && !ink; y++) for (int x = 0; x < sw; x++) if (im->px[(size_t)(sy + y) * w + sx + x]) { ink = 1; break; }
        if (!ink || (t0->rgba && !cell_art(t0, m, cols120))) continue;
        plane_put2x(pl, im, sx, sy, sw, 24, (m % cols120) * 50 + ox, (m / cols120) * 50 + 1);
        used[m] = 1;
    }
    if (w == 80 && ncell > 8 && !used[8] && t0->rgba && cell_art(t0, 8, cols120)) {  /* review 5 (12-22): the two guests of Chapter 5 (26, 27) have the wave's first pose
        * there: in 1.2.0 it is cell 0 again, the figure standing in front */
        plane_put2x(pl, im, 0, 0, 16, 24, (8 % cols120) * 50 + 9, (8 / cols120) * 50 + 1);
        used[8] = 1;
    }
    if (w == 80 && h == 144 && id == 23 && ncell > 14 && !used[14]) {  /* B106: a pose 1.2.0 added (side-on standing): frame 10 stands in */
        plane_put2x(pl, im, 0, 48, 16, 24, (14 % cols120) * 50 + 9, (14 / cols120) * 50 + 1);
        used[14] = 1;
    }
    for (int m = 0; mf && t0->rgba && m < ncell && m < 96; m++) {  /* 1.2.0 cells with art no 2010 frame filled: listed */
        int x0 = (m % cols120) * 50, y0 = (m / cols120) * 50, art = 0;
        for (int y = 0; y < 50 && !art && y0 + y < t0->ch; y++) for (int x = 0; x < 50; x++) if (t0->rgba[((size_t)(y0 + y) * t0->tw + x0 + x) * 4 + 3]) { art = 1; break; }
        if (art && !used[m]) manifest(mf, "gap fldchr%d cell %d (1.2.0 art, no 2010 frame)\n", id, m);
    }
    return 1;
}
/* Jorsal1's sheet for 1.2.0's <base>_k (characters: through chara_plane, their RGBA as an indexed image; monsters: bottom-centred), RGBA of the
 * 1.2.0 texture size; NULL = no file, or one this import cannot place (the caller then keeps our derived palette, owner 12-16) */
static uint8_t *j_rgba(void *obb, const char *base, int k) {
    if (!j_has(base, k)) return NULL;
    int mon = !strncmp(base, "mon", 3), id = atoi(base + (mon ? 3 : 6)), w, h;
    char rel[200], dat[56];
    if (mon) snprintf(rel, sizeof rel, "imode_battle/%s_%d.png", base, k);
    else snprintf(rel, sizeof rel, "imode_extract/sprites/characters/Postgame/%03d_%02d.png", id, k);
    snprintf(dat, sizeof dat, "%s_%d.dat", base, k);
    icp_t t;
    if (icp_read(obb, dat, &t, 1)) return NULL;
    uint8_t *px = j_load(rel, &w, &h), *o = px ? calloc((size_t)t.tw * t.th * 4, 1) : NULL;
    int ok = 0;
    if (o && mon) {
        int X = 2 * w >= t.cw ? (t.cw - 2 * w) / 2 : ((t.cw - 2 * w) / 2) & ~1, Y = t.ch - 2 * h;  /* bottom-centred, as ours */
        for (int yy = 0; yy < 2 * h; yy++) for (int xx = 0; xx < 2 * w; xx++) {
            int tx = X + xx, ty = Y + yy; const uint8_t *sp = px + ((size_t)(yy / 2) * w + xx / 2) * 4;
            if (tx >= 0 && ty >= 0 && tx < t.cw && ty < t.ch && sp[3] >= 128) { memcpy(o + ((size_t)ty * t.tw + tx) * 4, sp, 3); o[((size_t)ty * t.tw + tx) * 4 + 3] = 255; }
        }
        ok = 1;
    } else if (o) {
        /* their RGBA as an indexed image (index 0 clear; more than 255 colours: not placed) */
        static uint8_t pal[256][3];
        img_t im = {w, h, 1, {{0}}, calloc((size_t)w * h, 1)};
        int nc = 1;
        for (size_t i = 0; im.px && i < (size_t)w * h && nc <= 255; i++) {
            const uint8_t *c = px + i * 4;
            if (c[3] < 128) continue;
            int v = 1;
            while (v < nc && memcmp(pal[v], c, 3)) v++;
            if (v == nc) { if (nc == 256) { nc = 257; break; } memcpy(pal[nc++], c, 3); }
            im.px[i] = (uint8_t)v;
        }
        plane_t pl = {t.tw, t.th, t.cw, t.ch, calloc((size_t)t.tw * t.th, 1), NULL};
        int keep120 = 0;
        if (im.px && nc <= 256 && pl.idx && chara_plane(id, id == 164 ? 141 : id, &im, &t, &pl, &keep120, NULL)) {  /* B: their 164 = 141's layout */
            for (size_t i = 0; i < (size_t)t.tw * t.th; i++) {
                int v = pl.idx[i];
                if (v) { memcpy(o + i * 4, pal[v], 3); o[i * 4 + 3] = 255; }
                else if (keep120 && pl.keep && pl.keep[i]) memcpy(o + i * 4, t.rgba + i * 4, 4);
            }
            ok = 1;
        }
        free(im.px); free(pl.idx); free(pl.keep);
    }
    if (px) stbi_image_free(px);
    free(t.rgba);
    if (!ok) { free(o); return NULL; }
    return o;
}
/* ---- an override-layout pack: <dir>/<1.2.0 name>.png in the 1.2.0 sheet's layout at a whole-number fraction of its content size (cell
 * size = image size / grid), drawn nearest at the scale that makes it the content size. Used for our own stand-ins (owner 12-16: "ffd-standin",
 * B110: the five sheets nobody has; a MANIFEST.txt naming "ffd-standin" marks the folder): after Jorsal1's pack, before derived palettes.
 * Like the 2010 art and Jorsal1's pack: the player's separate download, never in our repo or package ---- */
static char g_sdir[1200];
static uint8_t *s_rgba(void *obb, const char *name, const char *suffix, int *tw, int *th) {
    if (!g_sdir[0]) return NULL;
    /* an older stand-in pack had these two with 2010 pixels; the import builds them from the player's own download now (B114) */
    if (!suffix[0] && (!strcmp(name, "fldchr212_0") || !strcmp(name, "fldchr214_0"))) return NULL;
    char p[1400], dat[64]; int w, h, c;
    snprintf(p, sizeof p, "%s/%s%s.png", g_sdir, name, suffix); snprintf(dat, sizeof dat, "%s.dat", name);
    size_t n = 0;
    void *d = SDL_LoadFile(p, &n);
    if (!d) return NULL;
    uint8_t *px = stbi_load_from_memory(d, (int)n, &w, &h, &c, 4);
    SDL_free(d);
    icp_t t;
    if (!px || icp_read(obb, dat, &t, 0)) { if (px) stbi_image_free(px); return NULL; }
    int sc = w > 0 ? t.cw / w : 0;
    uint8_t *o = NULL;
    if (sc >= 1 && w * sc == t.cw && h * sc == t.ch && (o = calloc((size_t)t.tw * t.th * 4, 1)))
        for (int y = 0; y < t.ch; y++) for (int x = 0; x < t.cw; x++) {
            const uint8_t *sp = px + ((size_t)(y / sc) * w + x / sc) * 4;
            if (sp[3] >= 128) { memcpy(o + ((size_t)y * t.tw + x) * 4, sp, 3); o[((size_t)y * t.tw + x) * 4 + 3] = 255; }
        }
    stbi_image_free(px);
    if (o) { *tw = t.tw; *th = t.th; }
    return o;
}

/* the planes of the characters: every 1.2.0 <base>_k written from the plane; pixels the plane does not cover keep 1.2.0's (rects marked
 * 1.2.0-only on the one-off sheets) when `keep120`. kmask: the k written (bit k; ~0u = all) */
static int emit_plane(void *obb, SDL_IOStream *mf, const char *base, const plane_t *pl, const asset_t *a, const char *label, const char *extra,
                      int keep120, uint8_t done[NKC], uint32_t kmask) {
    int n = 0;
    /* W 12-21 (the #19 matrix): a 2010 swap palette repeated within one character sheet (Ranger 41: Nacht's, Alba's and Diana's are one
     * palette in every chapter) while 1.2.0 colours those k differently: the later k take the derived palette, so each character keeps
     * their own colours. 2010 palettes already given out here, with a hash of the 1.2.0 sheet they went to */
    static uint8_t seen_pal[NKC][256][3];
    uint64_t seen_h[NKC];
    int nseen = 0;
    for (int k = 0; k < NKC; k++) {
        if (!(kmask >> k & 1)) continue;
        char name[48], dat[56];
        snprintf(name, sizeof name, "%s_%d", base, k); snprintf(dat, sizeof dat, "%s.dat", name);
        icp_t tk;
        if (icp_read(obb, dat, &tk, keep120 || !strncmp(base, "fldchr", 6)) || tk.tw != pl->tw || tk.th != pl->th) continue;  /* (characters: the
                                * 1.2.0 colours for the repeated-palette check below) */
        uint8_t pal[256][3];
        const char *src;
        if (asset_pal(a, k, pal) == 0) src = "2010";
        else if (!strncmp(base, "fldchr", 6) ? derive_hsv(obb, base, k, a, pl->idx, pl->tw, pl->th, pal) == 0 : derive_nn(obb, base, k, a, pal) == 0) src = "derived";
        else { free(tk.rgba); continue; }
        if (!strcmp(src, "2010") && !strncmp(base, "fldchr", 6) && tk.rgba) {
            uint64_t h = 1469598103934665603ull;
            for (size_t i = 0; i < (size_t)tk.tw * tk.th * 4; i++) h = (h ^ tk.rgba[i]) * 1099511628211ull;
            int dup = 0;
            for (int j = 0; j < nseen && !dup; j++) dup = seen_h[j] != h && !memcmp(seen_pal[j], pal, sizeof pal);
            uint8_t dp[256][3];
            if (dup && derive_hsv(obb, base, k, a, pl->idx, pl->tw, pl->th, dp) == 0) { memcpy(pal, dp, sizeof pal); src = "derived"; }
            else if (nseen < NKC) { memcpy(seen_pal[nseen], pal, sizeof pal); seen_h[nseen++] = h; }
        }
        if (!strcmp(src, "derived")) {  /* ORCH 12-16 priority: Jorsal1's file before our derived palette, which stays when theirs cannot be placed */
            uint8_t *jr = j_rgba(obb, base, k);
            if (jr) {
                if (write_png(name, pl->tw, pl->th, jr) == 0) {
                    if (!strncmp(base, "fldchr", 6)) manifest(mf, "file %s %s Postgame/%03d_%02d\n", name, j_kind(atoi(base + 6), k), atoi(base + 6), k);
                    else manifest(mf, "file %s jorsal1\n", name);
                    n++; if (done) done[k] = 1;
                }
                free(jr); free(tk.rgba);
                continue;
            }
            int sw, sh;
            uint8_t *sr = s_rgba(obb, name, "", &sw, &sh);  /* our stand-in: after Jorsal1, before derived */
            if (sr) {
                if (write_png(name, sw, sh, sr) == 0) { manifest(mf, "file %s ffd-standin\n", name); n++; if (done) done[k] = 1; }
                free(sr); free(tk.rgba);
                continue;
            }
        }
        size_t np = (size_t)pl->tw * pl->th;
        uint8_t *o = calloc(np * 4, 1);
        for (size_t i = 0; o && i < np; i++) {
            int v = pl->idx[i];
            if (v) { memcpy(o + i * 4, pal[v], 3); o[i * 4 + 3] = 255; }
            else if (keep120 && pl->idx[i] == 0 && tk.rgba && pl->keep && pl->keep[i]) memcpy(o + i * 4, tk.rgba + i * 4, 4);
            if (pl->over && pl->over[i * 4 + 3]) memcpy(o + i * 4, pl->over + i * 4, 4);
        }
        if (o && write_png(name, pl->tw, pl->th, o) == 0) { manifest(mf, "file %s %s %s%s\n", name, src, label, extra ? extra : ""); n++; if (done) done[k] = 1; }
        free(o); free(tk.rgba);
    }
    return n;
}
/* issue #19 (B, ISSUE19-B.md; 12-22: all jobs, found with Jorsal1's sprite table): gender is the palette. 1.2.0 / 1.1.3 draw a job with a
 * woman's body in palettes 3 (Sarah), 5 (Alba) and 6 (Diana); the 2010 data has that body as a sheet of its own, with the same swap palettes.
 * Each one is in the same downloads as the men's (the side jobs from Chapter 3, 4 or 5 or the Gladiators' Hall on), 112x48, the same cell layout.
 * Seer's and Magus's hold the same art as the men's. White Mage, Black Mage and Summoner 36 to 38 have one sheet for everyone in 2010 too */
static const uint8_t k_female[][2] = {{30, 31}, {32, 33}, {34, 35}, {39, 5}, {40, 123}, {41, 124}, {42, 126}, {43, 132}, {44, 143}, {45, 135}, {46, 144}, {47, 142}, {48, 145}, {49, 146}};
static void convert_chara(chap_t *ch, int nch, void *obb, SDL_IOStream *mf, int *nout, int *nskip) {
    int maxid = 0;
    for (int c = 0; c < nch; c++) { int n = pack_count(ch[c].chpk.d, ch[c].chpk.n); if (n > maxid) maxid = n; }
    for (int id = 0; id < maxid && id < MAX_ID; id++) {
        pct_to(PCT_CHARA + (PCT_MON - PCT_CHARA) * id / maxid);
        int keep = 0;
        for (size_t i = 0; i < sizeof k_keep120 / sizeof k_keep120[0]; i++) keep |= k_keep120[i] == id;
        asset_t *a = malloc(sizeof *a);
        int from = a ? pick_entry(ch, nch, 0, id, obb, a) : -1;
        if (from < 0) { free(a); continue; }
        if (keep) { manifest(mf, "skip fldchr%d 1.2.0 shows another object (B106)\n", id); (*nskip)++; asset_free(a); free(a); continue; }
        char dat0[40]; snprintf(dat0, sizeof dat0, "fldchr%d_0.dat", id);
        icp_t t0;
        if (icp_read(obb, dat0, &t0, 1)) { asset_free(a); free(a); continue; }  /* no 1.2.0 sheet (a 2010-only id) */
        plane_t pl = {t0.tw, t0.th, t0.cw, t0.ch, calloc((size_t)t0.tw * t0.th, 1), NULL};
        int keep120 = 0, ok = pl.idx && chara_plane(id, id, &a->im, &t0, &pl, &keep120, mf);
        int w = a->im.w, h = a->im.h;
        if (ok && id == 212) {  /* B114: the harp's two notes are 1.2.0's addition: our hand-drawn ones when the stand-in pack is there, else 1.2.0's */
            int ow, oh;
            pl.over = s_rgba(obb, "fldchr212_0", ".overlay", &ow, &oh);
            if (pl.over && (ow != pl.tw || oh != pl.th)) { free(pl.over); pl.over = NULL; }
            g_notes = pl.over != NULL;
            if (!pl.over && (pl.keep = calloc((size_t)pl.tw * pl.th, 1))) {
                for (int y = 0; y < pl.ch; y++) for (int x = 26; x < pl.cw; x++) pl.keep[(size_t)y * pl.tw + x] = 1;
                keep120 = 1;
            }
        }
        if (ok) {
            char base[24]; snprintf(base, sizeof base, "fldchr%d", id);
            /* issue #19: palettes 3, 5 and 6 come from the women's sheet (k_female; the best chapter that has it, placed with id's frame table).
             * No such sheet in the downloads: those palettes stay in the 1.2.0 art (the right woman) instead of the man's body */
            uint32_t fmask = 0, fskip = 0;
            if (id == 109) { fskip = 1u << 1 | 1u << 2; manifest(mf, "skip fldchr109_1 fldchr109_2 1.2.0 shows other objects (a tank, a crate), not the cabinet in other colours\n"); }
            int fid = 0;
            for (size_t i = 0; i < sizeof k_female / sizeof k_female[0]; i++) if (k_female[i][0] == id) fid = k_female[i][1];
            plane_t pf = {t0.tw, t0.th, t0.cw, t0.ch, NULL, NULL};
            asset_t *af = NULL;
            int ffrom = -1, fkeep = 0;
            if (fid) {
                af = malloc(sizeof *af);
                ffrom = af ? pick_entry(ch, nch, 0, fid, obb, af) : -1;
                if (ffrom >= 0 && af->im.w == a->im.w && af->im.h == a->im.h && (pf.idx = calloc((size_t)t0.tw * t0.th, 1)) &&
                    chara_plane(id, id, &af->im, &t0, &pf, &fkeep, NULL))
                    fmask = 1u << 3 | 1u << 5 | 1u << 6;
                else { fskip |= 1u << 3 | 1u << 5 | 1u << 6; manifest(mf, "note fldchr%d: no 2010 sheet %d of the same size, palettes 3 5 6 keep the 1.2.0 art (#19)\n", id, fid); }
            }
            *nout += emit_plane(obb, mf, base, &pl, a, ch[from].label, NULL, keep120, g_chr_done[id], ~0u & ~fmask & ~fskip);
            if (fmask) {
                char lab[200]; snprintf(lab, sizeof lab, "%s sheet %d", ch[ffrom].label, fid);
                int nf = emit_plane(obb, mf, base, &pf, af, lab, NULL, fkeep, g_chr_done[id], fmask);
                *nout += nf;
                g_female += nf;
            }
            free(pf.idx); free(pf.keep);
            if (af) { if (ffrom >= 0) asset_free(af); free(af); }
            if (id == 138) {  /* B 12-16: 1.2.0's 211 is the gold version of the 138 bow sheet (same 64x64 layout; our own 2010 211, a blue bow
                               * 1.2.0 never shows, stays unused): our 2010 138 with its two bow frames h-flipped inside their rects (211 faces
                               * the other way; the arrow does not), recoloured by B's fixed map onto 211's gold ramp; other colours in
                               * the rects (flame-arrow sparks) dropped. Reference: scratch-b\ffl2010\expected\fldchr211_0.png */
                static const uint32_t map[8][2] = {{0x101010, 0x000000}, {0x71430a, 0x724607}, {0xac771f, 0xb58e18}, {0xe3a82a, 0xf2d349},
                                                   {0xffca3f, 0xf2d349}, {0xf3d163, 0xfdf8a4}, {0xa0b4b9, 0xf2d349}, {0xd2ebdc, 0xfdf8a4}};
                icp_t t2;
                img_t im2 = a->im;
                im2.px = malloc((size_t)a->im.w * a->im.h);
                uint8_t pal2[256][3] = {{0}}, keepv[256] = {0};
                for (int v = 1; v < a->im.nc; v++) {
                    uint32_t c = (uint32_t)a->im.pal[v][0] << 16 | (uint32_t)a->im.pal[v][1] << 8 | a->im.pal[v][2];
                    for (int m = 0; m < 8; m++) if (map[m][0] == c) { pal2[v][0] = (uint8_t)(map[m][1] >> 16); pal2[v][1] = (uint8_t)(map[m][1] >> 8); pal2[v][2] = (uint8_t)map[m][1]; keepv[v] = 1; }
                }
                if (im2.px && icp_read(obb, "fldchr211_0.dat", &t2, 1) == 0 && t2.cw == t0.cw && t2.ch == t0.ch) {
                    for (size_t i = 0; i < (size_t)a->im.w * a->im.h; i++) im2.px[i] = keepv[a->im.px[i]] ? a->im.px[i] : 0;
                    static const short flip[2][4] = {{0, 0, 9, 19}, {9, 0, 14, 17}};
                    for (int r = 0; r < 2; r++)
                        for (int y = flip[r][1]; y < flip[r][1] + flip[r][3] && y < im2.h; y++)
                            for (int x = 0; x < flip[r][2] / 2; x++) {
                                uint8_t *l = im2.px + (size_t)y * im2.w + flip[r][0] + x, *rr = im2.px + (size_t)y * im2.w + flip[r][0] + flip[r][2] - 1 - x;
                                uint8_t tmp = *l; *l = *rr; *rr = tmp;
                            }
                    plane_t p2 = {t2.tw, t2.th, t2.cw, t2.ch, calloc((size_t)t2.tw * t2.th, 1), NULL};
                    int kp = 0;
                    if (p2.idx && chara_plane(211, 138, &im2, &t2, &p2, &kp, NULL)) {
                        /* B 12-16: two flame-arrow spark blocks in a mapped colour sit in the drawn-bow rect: clear the 8-connected
                         * components smaller than 6 px inside dst rect (32, 0, 32, 48) */
                        int lab[48][32] = {{0}}, n = 0;
                        for (int y0 = 0; y0 < 48; y0++)
                            for (int x0 = 0; x0 < 32; x0++) {
                                if (lab[y0][x0] || !p2.idx[(size_t)y0 * p2.tw + 32 + x0]) continue;
                                int sx[48 * 32], sy[48 * 32], top = 0, cnt = 0;
                                lab[y0][x0] = ++n; sx[top] = x0; sy[top++] = y0;
                                while (top) {
                                    int x = sx[--top], y = sy[top]; cnt++;
                                    for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
                                        int xx = x + dx, yy = y + dy;
                                        if (xx >= 0 && yy >= 0 && xx < 32 && yy < 48 && !lab[yy][xx] && p2.idx[(size_t)yy * p2.tw + 32 + xx]) { lab[yy][xx] = n; sx[top] = xx; sy[top++] = yy; }
                                    }
                                }
                                if (cnt < 6) for (int y = 0; y < 48; y++) for (int x = 0; x < 32; x++) if (lab[y][x] == n) p2.idx[(size_t)y * p2.tw + 32 + x] = 0;
                            }
                        size_t np = (size_t)p2.tw * p2.th;
                        uint8_t *o = calloc(np * 4, 1);
                        for (size_t i = 0; o && i < np; i++) {
                            int v = p2.idx[i];
                            if (v) { memcpy(o + i * 4, pal2[v], 3); o[i * 4 + 3] = 255; }
                            else if (kp && p2.keep && p2.keep[i]) memcpy(o + i * 4, t2.rgba + i * 4, 4);
                        }
                        if (o && write_png("fldchr211_0", p2.tw, p2.th, o) == 0) {
                            manifest(mf, "file fldchr211_0 2010 %s sheet 138 + fixed recolour + flip (B 12-16)\n", ch[from].label);
                            g_chr_done[211][0] = 1; (*nout)++;
                        }
                        free(o);
                    }
                    free(p2.idx); free(p2.keep); free(t2.rgba);
                }
                free(im2.px);
            }
        } else { manifest(mf, "skip fldchr%d %dx%d -> %dx%d no frame table (1.2.0 art)\n", id, w, h, t0.cw, t0.ch); (*nskip)++; }
        free(pl.idx); free(pl.keep); free(pl.over); free(t0.rgba); asset_free(a); free(a);
    }
    /* B125: the fan (fldchr185_0) is not in chpk.dat: bip.dat group 2, entry 83, one 16x32 picture that fills the 1.2.0 sheet at 2x */
    for (int oi = 0; oi < nch && !g_chr_done[185][0]; oi++) {
        chap_t *c = &ch[g_order[oi]];
        buf_t bip = {0}, g = {0};
        asset_t *a = calloc(1, sizeof *a);
        icp_t t0;
        uint32_t s, e;
        if (a && chap_file(c, "bip.dat", &bip) == 0 && pack_count(bip.d, bip.n) > 2 && (pack_ent(bip.d, 2, &s, &e), e > s && e <= bip.n)) {
            g.d = bip.d + s; g.n = e - s;
            if (asset_entry(&g, 83, a) == 0) {
                if (icp_read(obb, "fldchr185_0.dat", &t0, 1) == 0) {
                    plane_t pl = {t0.tw, t0.th, t0.cw, t0.ch, calloc((size_t)t0.tw * t0.th, 1), NULL};
                    if (pl.idx && 2 * a->im.w == t0.tw && 2 * a->im.h == t0.th) {  /* the content size (22x52) is smaller, the art is at its place */
                        for (int y = 0; y < t0.th; y++) for (int x = 0; x < t0.tw; x++) pl.idx[(size_t)y * t0.tw + x] = a->im.px[(size_t)(y / 2) * a->im.w + x / 2];
                        *nout += emit_plane(obb, mf, "fldchr185", &pl, a, c->label, NULL, 0, g_chr_done[185], ~0u);
                    }
                    free(pl.idx); free(t0.rgba);
                }
                asset_free(a);
            }
        }
        free(a); buf_free(&bip);
    }
}

/* ---- half-size versions of the 1.2.0 sheets nothing above covers (source "auto"): drawn only under rule B (or the character option) ---- */
static int auto_sheet(void *obb, SDL_IOStream *mf, const char *name, int cell) {
    char dat[48]; snprintf(dat, sizeof dat, "%s.dat", name);
    icpi_t t;
    if (icp_read_indexed(obb, dat, &t)) return 0;
    uint8_t *half = halfres_edge(&t, cell);
    int ok = 0;
    size_t np = (size_t)t.tw * t.th;
    uint8_t *o = half ? calloc(np * 4, 1) : NULL;
    for (int y = 0; o && y < t.ch; y++)
        for (int x = 0; x < t.cw; x++) {
            int v = half[(size_t)(y / 2) * ((t.cw + 1) / 2) + x / 2];
            if (v) { memcpy(o + ((size_t)y * t.tw + x) * 4, t.pal[v], 3); o[((size_t)y * t.tw + x) * 4 + 3] = 255; }
        }
    if (o && write_png(name, t.tw, t.th, o) == 0) { manifest(mf, "file %s auto 1.2.0-half\n", name); ok = 1; }
    free(o); free(half); free(t.idx);
    return ok;
}
/* their character sheets (2010 layout, RGBA) and monsters for the 1.2.0 files our dump left open */
static void convert_jorsal(void *obb, SDL_IOStream *mf, int *nchr, int *nmon) {
    if (!g_jdir[0]) return;
    for (int mon = 0; mon < 2; mon++)
        for (int id = 0; id < (mon ? MAX_ID : 256); id++)
            for (int k = 0; k < NKC; k++) {
                if (mon ? g_mon_done[id][k] : g_chr_done[id][k]) continue;
                char base[24], name[40]; snprintf(base, sizeof base, "%s%d", mon ? "mon" : "fldchr", id); snprintf(name, sizeof name, "%s_%d", base, k);
                uint8_t *o = j_rgba(obb, base, k);
                if (!o) continue;
                char dat[48]; snprintf(dat, sizeof dat, "%s.dat", name);
                icp_t t;
                if (icp_read(obb, dat, &t, 0) == 0 && write_png(name, t.tw, t.th, o) == 0) {
                    if (mon) { manifest(mf, "file %s jorsal1\n", name); g_mon_done[id][k] = 1; (*nmon)++; }
                    else { manifest(mf, "file %s %s Postgame/%03d_%02d\n", name, j_kind(id, k), id, k); g_chr_done[id][k] = 1; (*nchr)++; }
                }
                free(o);
            }
}
static void convert_auto(void *obb, SDL_IOStream *mf, int *nmc, int *nchr) {
    for (int id = 0; id < 100; id++)
        for (int k = 0; k < 16; k++) {
            if (g_chipdone[id][k]) continue;
            char name[24]; snprintf(name, sizeof name, "mc%d_%d", id, k);
            *nmc += auto_sheet(obb, mf, name, 32);
        }
    for (int id = 0; id < 256 && id < MAX_ID; id++)
        for (int k = 0; k < NKC; k++) {
            /* owner 12-16: never a half-size character; a character with no 2010 / Jorsal1 sheet keeps its 1.2.0 sprite (recorded) */
            if (g_chr_done[id][k]) continue;
            char dat[32]; snprintf(dat, sizeof dat, "fldchr%d_%d.dat", id, k);
            icp_t t;
            if (icp_read(obb, dat, &t, 0) == 0) manifest(mf, "keep fldchr%d_%d 1.2.0 (no 2010 or Jorsal1 sheet)\n", id, k);
            (void)nchr;
        }
}

/* ---- monsters ---- */
static void convert_mon(chap_t *ch, int nch, void *obb, SDL_IOStream *mf, int *nout, int *nskip) {
    int maxid = 0;
    for (int c = 0; c < nch; c++) { int n = pack_count(ch[c].ene.d, ch[c].ene.n); if (n > maxid) maxid = n; }
    for (int id = 0; id < maxid && id < MAX_ID; id++) {
        pct_to(PCT_MON + (PCT_AUTO - PCT_MON) * id / maxid);
        asset_t *a = malloc(sizeof *a);
        int from = a ? pick_entry(ch, nch, 1, id, obb, a) : -1;
        if (from < 0) { free(a); continue; }
        char d0[40]; snprintf(d0, sizeof d0, "mon%d_0.dat", id);
        icp_t t;
        if (a->parts > 1) { manifest(mf, "skip mon%d %d parts (1.2.0 art)\n", id, a->parts); (*nskip)++; }
        else if (icp_read(obb, d0, &t, 0) == 0) {
            /* B106: exact when the 2010 image at 2x is the 1.2.0 canvas; else its picture (the opaque box: ic images are padded to 8)
             * bottom-centred, "override" when bigger than the canvas (the engine's size override shows it whole; clipped until then) */
            int exact = 2 * a->im.w == t.cw && 2 * a->im.h == t.ch, repack = id == 81 && t.cw == 160 && t.ch == 104 && a->im.h == 72 && a->im.w <= 40, bx0 = a->im.w, by0 = a->im.h, bx1 = 0, by1 = 0;
            for (int y = 0; y < a->im.h; y++) for (int x = 0; x < a->im.w; x++)
                if (a->im.px[(size_t)y * a->im.w + x]) { if (x < bx0) bx0 = x; if (y < by0) by0 = y; if (x + 1 > bx1) bx1 = x + 1; if (y + 1 > by1) by1 = y + 1; }
            if (bx1 <= bx0) bx0 = by0 = 0;
            int pw = bx1 - bx0, ph = by1 - by0;
            plane_t pl = {t.tw, t.th, t.cw, t.ch, calloc((size_t)t.tw * t.th, 1), NULL};
            const int bl = pl.idx ? blit_plane(1, id, &a->im, &pl) : 0;  /* the fairy (80): 2010 pieces -> 1.2.0's three frames */
            if (bl) {
                char base[24]; snprintf(base, sizeof base, "mon%d", id);
                if (bl > 0) *nout += emit_plane(obb, mf, base, &pl, a, ch[from].label, " pieces", 0, g_mon_done[id], ~0u);
                else { manifest(mf, "skip mon%d another 2010 layout\n", id); (*nskip)++; }
                free(pl.idx);
            } else if (pl.idx) {
                int over = !exact && !repack && (2 * pw > t.cw || 2 * ph > t.ch) && 2 * pw <= t.tw && 2 * ph <= t.th;
                if (id == 81 && t.cw == 160 && t.ch == 104 && a->im.h == 72 && a->im.w <= 40) {
                    /* B106: a 2-frame running chocobo laid out differently: 2010 rows 0-51 = frame A, rows 52-71 = frame B's lower body;
                     * 1.2.0 = frames side by side. Frame 1 = rows 0-29 then 52-71 (the 30 / 20 split makes its 100 rows exact) */
                    plane_put2x(&pl, &a->im, 0, 0, a->im.w, 52, 0, 0);
                    plane_put2x(&pl, &a->im, 0, 0, a->im.w, 30, 80, 0);
                    plane_put2x(&pl, &a->im, 0, 52, a->im.w, 20, 80, 60);
                    exact = 1;
                } else if (exact) plane_put2x(&pl, &a->im, 0, 0, a->im.w, a->im.h, 0, 0);
                else if (over) { pl.cw = 2 * pw; pl.ch = 2 * ph; plane_put2x(&pl, &a->im, bx0, by0, pw, ph, 0, 0); }  /* whole: the engine sets this size */
                else plane_put2x(&pl, &a->im, bx0, by0, pw, ph, ((t.cw - 2 * pw) / 2) & ~1, t.ch - 2 * ph);
                char base[24], extra[96];
                snprintf(base, sizeof base, "mon%d", id);
                snprintf(extra, sizeof extra, " picture %dx%d canvas %dx%d %s", exact ? 2 * a->im.w : 2 * pw, exact ? 2 * a->im.h : 2 * ph, t.cw, t.ch,
                         repack ? "repacked" : exact ? "exact" : over ? "override" : 2 * pw > t.cw || 2 * ph > t.ch ? "clipped" : "placed");
                *nout += emit_plane(obb, mf, base, &pl, a, ch[from].label, extra, 0, g_mon_done[id], ~0u);
                free(pl.idx);
            }
        }
        asset_free(a); free(a);
    }

}

static void convert_auto_mon(void *obb, SDL_IOStream *mf, int *nauto) {
    for (int id = 0; id < MAX_ID; id++)  /* every 1.2.0 mon file still without a picture: its half-size "edge" version (owner: liked for monsters) */
        for (int k = 0; k < NKC; k++) {
            if (g_mon_done[id][k]) continue;
            char name[40], dat[48];
            snprintf(name, sizeof name, "mon%d_%d", id, k); snprintf(dat, sizeof dat, "%s.dat", name);
            icpi_t t;
            if (icp_read_indexed(obb, dat, &t)) continue;
            uint8_t *half = halfres_edge(&t, 0);
            plane_t pl = {t.tw, t.th, t.cw, t.ch, half ? calloc((size_t)t.tw * t.th, 1) : NULL, NULL};
            if (pl.idx) {
                img_t hi = {(t.cw + 1) / 2, (t.ch + 1) / 2, 0, {{0}}, half};
                plane_put2x(&pl, &hi, 0, 0, hi.w, hi.h, 0, 0);
                size_t np = (size_t)t.tw * t.th;
                uint8_t *o = calloc(np * 4, 1);
                for (size_t i = 0; o && i < np; i++) { int v = pl.idx[i]; if (v) { memcpy(o + i * 4, t.pal[v], 3); o[i * 4 + 3] = 255; } }
                if (o && write_png(name, t.tw, t.th, o) == 0) { manifest(mf, "file %s auto 1.2.0-half\n", name); (*nauto)++; }
                free(o);
            }
            free(pl.idx); free(half); free(t.idx);
        }
}

/* ---- per-map tile coverage (B105 2): each drawn cell (1.2.0 chip art not clear) of every 1.2.0 map, covered when its sheet was written
 * and the chip has 2010 art. "map <scenario> <id> <covered> <drawn>": the engine's field rule reads it */
static uint8_t *g_opaque[MAX_ID][16];  /* 1.2.0 mc<id>_<k>: 256 chips, 1 = the chip has art (lazy) */
static const uint8_t *chip_opaque(void *obb, int set, int pal) {
    if (set < 0 || set >= MAX_ID || pal < 0 || pal >= 16) return NULL;
    if (!g_opaque[set][pal]) {
        char dat[32]; snprintf(dat, sizeof dat, "mc%d_%d.dat", set, pal);
        icp_t t;
        if (icp_read(obb, dat, &t, 1) && (pal == 0 || (snprintf(dat, sizeof dat, "mc%d_0.dat", set), icp_read(obb, dat, &t, 1)))) return NULL;
        g_opaque[set][pal] = calloc(256, 1);
        for (int chip = 0; g_opaque[set][pal] && chip < 256; chip++) {
            int cx = (chip & 15) * 32, cy = (chip >> 4) * 32, any = 0;
            for (int y = 0; y < 32 && !any; y++) for (int x = 0; x < 32; x++) if (t.rgba[((size_t)(cy + y) * t.tw + cx + x) * 4 + 3]) { any = 1; break; }
            g_opaque[set][pal][chip] = (uint8_t)any;
        }
        free(t.rgba);
    }
    return g_opaque[set][pal];
}
/* every 1.2.0 map: its drawn layers' cells (u16 LE: chip slot << 8 | chip) and its two (chipset, palette) slots */
typedef void (*map_fn)(void *u, int sc, int id, const uint8_t *const *cells, int ncl, size_t cn, const int set[2], const int pal[2]);
static void map_walk(void *obb, map_fn fn, void *u) {
    for (int sc = 0; sc < 16; sc++) {
        char nm[32]; snprintf(nm, sizeof nm, "mpkh%d.dat", sc);
        size_t hl = 0;
        uint8_t *h = ffobb_read(obb, nm, &hl);
        if (!h) continue;
        int cs = hl >= 8 ? h[4] : 0, is = hl >= 8 ? h[5] : 0, ls = hl >= 8 ? h[6] : 0, G = hl >= 8 ? h[7] : 0;
        size_t p = 8;
        for (int g = 0; g < G && cs > 0 && cs <= 4 && is > 0 && is <= 4 && ls > 0 && ls <= 4; g++) {
            if (p + (size_t)cs > hl) break;
            uint32_t n = rd_be(h + p, cs); p += (size_t)cs;
            snprintf(nm, sizeof nm, "mpk%d_%d.dat", sc, g);
            size_t fl = 0, o = 0;
            uint8_t *f = ffobb_read(obb, nm, &fl);
            for (uint32_t i = 0; i < n && p + (size_t)is + ls <= hl; i++) {
                int id = (int)rd_be(h + p, is); size_t size = rd_be(h + p + is, ls); p += (size_t)is + ls;
                if (!f || o > fl || size > fl - o) { o += size; continue; }
                const uint8_t *b = f + o, *e;
                o += size;
                /* the blob (edgefill.c parse_map): u32 BE info size, info: 4, W, H, 2, 4 + 7, layer count, 7 flags each, the present
                 * layers' u16 LE cells (+ W*H bytes per attribute flag), 6, then two (set s8, palette u8) */
                if (size < 4) continue;
                uint32_t info = be32(b);
                if (info > size - 4) continue;
                e = b + 4 + info;
                const uint8_t *q = b + 4 + 4;
                if (q + 4 > e) continue;
                int W = (int16_t)be16(q), H = (int16_t)be16(q + 2);
                q += 4 + 2 + 4 + 7;
                if (q >= e || W <= 0 || H <= 0) continue;
                int nl = *q++;
                if (q + 7 * nl > e) continue;
                const uint8_t *rec = q; q += 7 * nl;
                const uint8_t *cells[8]; int ncl = 0, bad = 0;
                size_t cn = (size_t)W * H;
                for (int l = 0; l < nl && !bad; l++) {
                    if (!rec[7 * l]) continue;
                    if ((size_t)(e - q) < 2 * cn) { bad = 1; break; }
                    if (ncl < 8) cells[ncl++] = q;
                    q += 2 * cn;
                    if (rec[7 * l + 2]) q += cn;
                    if (rec[7 * l + 1]) q += cn;
                }
                if (bad || q + 6 + 4 > e) continue;
                q += 6;
                int set[2] = {(int8_t)q[0], (int8_t)q[2]}, pal[2] = {q[1], q[3]};
                fn(u, sc, id, cells, ncl, cn, set, pal);
            }
            free(f);
        }
        free(h);
    }
}
static void uses_map(void *u, int sc, int id, const uint8_t *const *cells, int ncl, size_t cn, const int set[2], const int pal[2]) {
    (void)u; (void)sc; (void)id;
    for (int l = 0; l < ncl; l++)
        for (size_t c = 0; c < cn; c++) {
            uint32_t v = le16(cells[l] + 2 * c), slot = v >> 8;
            if (v && slot <= 1 && set[slot] >= 0 && set[slot] < 100 && pal[slot] < 16) g_uses[set[slot]][pal[slot]][v & 255]++;
        }
}
typedef struct { void *obb; SDL_IOStream *mf; int nfull, n95, nmaps; } cov_t;
static void coverage_map(void *u, int sc, int id, const uint8_t *const *cells, int ncl, size_t cn, const int set[2], const int pal[2]) {
    cov_t *k = u;
    long drawn = 0, cov = 0;
    for (int l = 0; l < ncl; l++)
        for (size_t c = 0; c < cn; c++) {
            uint32_t v = le16(cells[l] + 2 * c), slot = v >> 8, chip = v & 255;
            if (!v || slot > 1 || set[slot] < 0) continue;
            const uint8_t *op = chip_opaque(k->obb, set[slot], pal[slot]);
            if (!op || !op[chip]) continue;
            drawn++;
            int sp = pal[slot] < 16 && set[slot] < MAX_ID && g_chiphas[set[slot]][pal[slot]] ? pal[slot] : 0;  /* the game falls back to _0 */
            if (set[slot] < MAX_ID && g_chipdone[set[slot]][sp] && (g_chipmask[set[slot]][sp][chip >> 3] >> (chip & 7) & 1)) cov++;
        }
    if (!drawn) return;
    manifest(k->mf, "map %d %d %ld %ld\n", sc, id, cov, drawn);
    k->nmaps++;
    if (cov == drawn) k->nfull++;
    if (cov * 100 >= drawn * 95) k->n95++;  /* rule C: these maps draw the pack */
}

/* ---- the chapter line: which 1.2.0 scenario the dump's maps are (B105 1) ---- */
static const char *const k_scen[16] = {"Prologue", "Chapter 1: Dawn", "Chapter 2: The Dragoon", "Chapter 2: The Ranger", "Chapter 2: The Bard",
                                       "Chapter 2: The Dark Knight", "Chapter 3: The Memorist", "Chapter 3: The Dancer", "Chapter 3: The Paladin",
                                       "Chapter 3: The Ninja", "Chapter 4: Dusk", "Finale (part 1)", "Finale (part 2)", "", "Ending", "Gladiators' Hall"};
typedef struct { int ids[2048]; int n; } idset_t;
static void map_cb(void *u, int id, int g, uint32_t off, uint32_t sz) { (void)g; (void)off; (void)sz; idset_t *s = u; if (s->n < 2048) s->ids[s->n++] = id; }
static int scen_ids(void *obb, int sc, idset_t *s) {
    char nm[24]; snprintf(nm, sizeof nm, "mpkh%d.dat", sc);
    size_t len = 0;
    uint8_t *h = ffobb_read(obb, nm, &len);
    s->n = 0;
    if (!h) return -1;
    if (len >= 8) {
        int cs = h[4], is = h[5], ls = h[6], G = h[7];
        size_t p = 8;
        for (int g = 0; g < G && cs > 0 && cs <= 4 && is > 0 && is <= 4 && ls > 0 && ls <= 4; g++) {
            if (p + (size_t)cs > len) break;
            uint32_t n = rd_be(h + p, cs); p += (size_t)cs;
            for (uint32_t i = 0; i < n && p + (size_t)is + ls <= len; i++) { if (s->n < 2048) s->ids[s->n++] = (int)rd_be(h + p, is); p += (size_t)is + ls; }
        }
    }
    free(h);
    return 0;
}

/* ---- finding the chapters ---- */
typedef struct { char sp[MAX_CH][1200]; int n, more; } found_t;  /* more: found past MAX_CH, not read */
static SDL_EnumerationResult find_cb(void *u, const char *dir, const char *fname) {
    found_t *f = u;
    char p[1400];
    snprintf(p, sizeof p, "%s%s", dir, fname);
    SDL_PathInfo pi;
    if (!SDL_GetPathInfo(p, &pi)) return SDL_ENUM_CONTINUE;
    if (pi.type == SDL_PATHTYPE_DIRECTORY) {
        int depth = 0;
        for (const char *q = p; *q; q++) depth += *q == '/' || *q == '\\';
        if (depth < 32) SDL_EnumerateDirectory(p, find_cb, u);
    } else if (pi.type == SDL_PATHTYPE_FILE && pi.size >= SP_SIZE && pi.size <= SP_SIZE + 64) {
        size_t l = strlen(fname);
        if (l > 3 && !SDL_strcasecmp(fname + l - 3, ".sp")) { if (f->n < MAX_CH) snprintf(f->sp[f->n++], sizeof f->sp[0], "%s", p); else f->more++; }
    }
    return SDL_ENUM_CONTINUE;
}

/* the app version: the jar next to the .sp (<chapter>/bin/<name>.jar, B: the Keitai World layout) by its SHA-256, else the .jam's AppVer */
static const struct { const char *sha; int ver; } k_jars[] = {
    {"5d7da062975ca5492b9e246df18570d515c873015695585ff055819771cb530d", 100},
    {"24a94a6d73b15b09e5a56b1effac4119c9e80b2e7bb2df27b9493f347dac6acd", 130},
    {"83bca60ee71ab558e5b700f1abf6971b2e2bd87675ac911bf31e40410a811eb7", 170},
};
static SDL_EnumerationResult bin_cb(void *u, const char *dir, const char *fname) {
    int *ver = u;
    size_t l = strlen(fname);
    char p[1400];
    snprintf(p, sizeof p, "%s%s", dir, fname);
    if (l > 4 && !SDL_strcasecmp(fname + l - 4, ".jar")) {
        size_t n = 0;
        void *d = SDL_LoadFile(p, &n);
        if (d) {
            sha256_t s; char hex[65];
            sha256_init(&s); sha256_update(&s, d, n); sha256_hex(&s, hex);
            for (size_t i = 0; i < sizeof k_jars / sizeof k_jars[0]; i++) if (!strcmp(hex, k_jars[i].sha)) ver[0] = k_jars[i].ver;
            if (!ver[0]) ver[2] = 1;  /* a jar of another version */
            SDL_free(d);
        }
    } else if (l > 4 && !SDL_strcasecmp(fname + l - 4, ".jam")) {
        size_t n = 0;
        char *d = SDL_LoadFile(p, &n);
        if (d) {
            const char *v = strstr(d, "AppVer");
            int a, b, c;
            if (v && (v = strchr(v, '=')) && sscanf(v + 1, " %d.%d.%d", &a, &b, &c) == 3 && a == 1) ver[1] = 100 + 10 * b + c;
            SDL_free(d);
        }
    }
    return SDL_ENUM_CONTINUE;
}
static int chapter_version(const char *sp_path, char *label, size_t ln) {
    char dir[1200], *s;
    snprintf(dir, sizeof dir, "%s", sp_path);
    for (int up = 0; up < 2; up++) { s = strrchr(dir, '/'); char *t = strrchr(dir, '\\'); if (t > s) s = t; if (!s) break; *s = 0; }
    s = strrchr(dir, '/'); { char *t = strrchr(dir, '\\'); if (t > s) s = t; }
    snprintf(label, ln, "%s", s ? s + 1 : dir);
    int ver[3] = {0, 0, 0};
    char bin[1300];
    snprintf(bin, sizeof bin, "%s/bin", dir);
    SDL_EnumerateDirectory(bin, bin_cb, ver);
    if (ver[0]) return ver[0];
    if (ver[2]) return -1;  /* a jar we do not know: refuse */
    return ver[1] == 100 || ver[1] == 130 || ver[1] == 170 ? ver[1] : 0;
}

/* ---- i-mode battle backgrounds (owner 12-18, Pixel mode phase 2 step 1; docs/PIXEL-MODE-PHASE2.md) ----
 * The 1.2.0 OBB still holds the i-mode battle backgrounds: bg.dat (per background a pack: the picture, then its palettes) and bganm.dat
 * (per id a layout: rects of the picture, frame 0's parts). Frame 0 is drawn at 240 x 184 (B128's bg.py / cmpbg.py comp) and laid into
 * the 1024 x 512 texture as the engine's pixel path reads it (wsaxis.h PIXBG_*: column c = i-mode column c - 256, row r = i-mode row
 * r - 128 above the split at 144, a plain floor band below it; rows 472..511 = i-mode rows 144..183), one PNG per 1.2.0 btlbg<N>_<k>.dat.
 * Port of W's genbg.py with B's ext2.py rule (per id: sideways mirror / repeat / plain). */
#define BG_W 240
#define BG_H 184
enum { BG_TW = 1024, BG_TH = 512, BG_CX = 256, BG_CY = 128, BG_SPLIT = 144, BG_IDS = 20 };
static const char k_bg_mode[BG_IDS] = {'m','m','m','m','r','r','r','r','r','r','r','m','r','m','m','r','r','m','m','p'};  /* B128 ext2.py TAB */
static int s16be(const uint8_t *p) { return (int16_t)be16(p); }
typedef struct { int sx, sy, sw, sh; } bgrect_t;
/* the layout's frame 0 drawn with picture im and palette pal (RGB x 256): 240 x 184 RGBA, opaque black where nothing is drawn */
static int bg_frame(const uint8_t *b, size_t n, const img_t *im, const uint8_t pal[256][3], uint8_t *o) {
    if (n < 6) return -1;
    size_t O = be16(b), P = be16(b + 2), Q = be16(b + 4);
    if (O + 2 > n || P + 1 > n || Q + 3 > n) return -1;
    int nid = b[O], st = nid > 1 ? 5 : 4, nr = b[P];
    bgrect_t R[256];
    for (int i = 0; i < nr; i++) {
        size_t q = P + 1 + (size_t)i * st;
        if (q + 4 > n) return -1;
        R[i] = (bgrect_t){b[q], b[q + 1], b[q + 2], b[q + 3]};
        if (nid > 1 && b[q + 4] != 0) R[i].sw = 0;  /* a rect of another picture: comp draws picture 0 only */
    }
    for (int i = 0; i < BG_W * BG_H; i++) { o[4 * i] = o[4 * i + 1] = o[4 * i + 2] = 0; o[4 * i + 3] = 255; }
    if (!b[Q]) return 0;
    size_t A = Q + be16(b + Q + 1);
    if (A + 5 > n || !b[A]) return -1;
    size_t p = A + be16(b + A + 3);
    if (p + 2 > n) return -1;
    int np = b[p + 1];
    p += 2;
    for (int k = 0; k < np; k++) {
        if (p >= n) return -1;
        int fl = b[p++];
        if ((fl & 3) == 1) {  /* a fill */
            if (p + 9 > n) return -1;
            int x0 = s16be(b + p), y0 = s16be(b + p + 2), w = b[p + 4], h = b[p + 5];
            for (int y = y0 < 0 ? 0 : y0; y < y0 + h && y < BG_H; y++)
                for (int x = x0 < 0 ? 0 : x0; x < x0 + w && x < BG_W; x++) memcpy(o + 4 * ((size_t)y * BG_W + x), b + p + 6, 3);
            p += 9;
            continue;
        }
        if ((fl & 3) != 0 || p + 1 > n) return -1;
        int r = b[p++], x0, y0, fp = 0, al = 255;
        if (fl & 8) x0 = (int8_t)b[p++] * 8; else if (fl & 128) x0 = (int8_t)b[p++]; else { x0 = s16be(b + p); p += 2; }
        if (fl & 4) y0 = (int8_t)b[p++] * 8; else if (fl & 64) y0 = (int8_t)b[p++]; else { y0 = s16be(b + p); p += 2; }
        if (fl & 32) fp = b[p++];
        if (fl & 16) al = b[p++];
        if (p > n || r >= nr) return -1;
        const bgrect_t *q = &R[r];
        for (int y = 0; y < q->sh; y++)
            for (int x = 0; x < q->sw; x++) {
                int a = fp & 1 ? q->sw - 1 - x : x, c = fp & 2 ? q->sh - 1 - y : y, X = x0 + x, Y = y0 + y;
                if (q->sx + a >= im->w || q->sy + c >= im->h) continue;
                int v = im->px[(size_t)(q->sy + c) * im->w + q->sx + a];
                if (!v || X < 0 || X >= BG_W || Y < 0 || Y >= BG_H) continue;
                uint8_t *d = o + 4 * ((size_t)Y * BG_W + X);
                for (int j = 0; j < 3; j++) d[j] = al == 255 ? pal[v][j] : (uint8_t)((d[j] * (255 - al) + pal[v][j] * al) / 255);
            }
    }
    return 0;
}
/* B128 ext2.py plainrow: 16 rows x 32 px of plain floor for the cell row at y0 (the most common 16 x 16 cell of the even, then the odd columns) */
static void bg_plainrow(const uint8_t *p, int y0, uint8_t out[16][32 * 4]) {
    for (int par = 0; par < 2; par++) {
        int best = -1, bestn = 0;
        for (int cx = par; cx < 15; cx += 2) {
            int cnt = 0;
            for (int cy = par; cy < 15; cy += 2) {
                int same = 1;
                for (int y = 0; y < 16 && same; y++) same = !memcmp(p + 4 * ((size_t)(y0 + y) * BG_W + cx * 16), p + 4 * ((size_t)(y0 + y) * BG_W + cy * 16), 64);
                cnt += same;
            }
            if (cnt > bestn) { bestn = cnt; best = cx; }  /* ties: the first (Counter.most_common keeps insertion order) */
        }
        for (int y = 0; y < 16; y++) memcpy(out[y] + par * 64, p + 4 * ((size_t)(y0 + y) * BG_W + best * 16), 64);
    }
}
/* the 1024 x 512 texture picture for id i from the 240 x 184 frame p (genbg.py build) */
static void bg_build(int i, const uint8_t *p, uint8_t *t) {
    char mode = k_bg_mode[i];
    static uint8_t plain[32][BG_W * 4];
    if (i == 5 || i == 6 || i == 15) for (int k = 0; k < 32; k++) memcpy(plain[k], p + 4 * (size_t)(BG_SPLIT - 16 + k % 16) * BG_W, BG_W * 4);
    else {
        uint8_t a[32][32 * 4];
        int y0 = i == 8 ? 80 : i == 1 || i == 12 ? BG_SPLIT - 16 : BG_SPLIT - 32, y1 = i == 8 ? 80 : BG_SPLIT - 16;
        bg_plainrow(p, y0, (uint8_t (*)[128])a[0]);
        bg_plainrow(p, y1, (uint8_t (*)[128])a[16]);
        for (int k = 0; k < 32; k++) for (int x = 0; x < BG_W; x++) memcpy(plain[k] + 4 * x, a[k] + 4 * (x % 32), 4);
    }
    memset(t, 0, (size_t)BG_TW * BG_TH * 4);
    for (int r = 0; r < BG_TH; r++) {
        const uint8_t *src;
        int y = r - BG_CY;
        if (r < 440) src = y < BG_SPLIT ? p + 4 * (size_t)(y < 0 ? 0 : y) * BG_W : mode != 'p' ? plain[(y - BG_SPLIT) % 32] : p + 4 * (size_t)2 * BG_W;
        else if (r < 472) continue;  /* unused rows stay clear */
        else src = p + 4 * (size_t)(BG_SPLIT + r - 472) * BG_W;
        uint8_t *d = t + 4 * (size_t)r * BG_TW;
        for (int c = 0; c < BG_TW; c++) {
            int x = c - BG_CX;
            if (mode == 'p') x = 2;
            else if (mode == 'r') x = ((x % BG_W) + BG_W) % BG_W;
            else { int m = ((x % (2 * BG_W)) + 2 * BG_W) % (2 * BG_W); x = m < BG_W ? m : 2 * BG_W - 1 - m; }
            memcpy(d + 4 * c, src + 4 * x, 4);
        }
    }
}
/* owner 12-18 step 2 (TEST FFD_BTLBG_DERIVE=1 until the owner approves the look): btlbg<N>_<k> with no i-mode palette (10_1, 11_2) gets
 * palette 0 recoloured the way 1.2.0's own _0 -> _k sheets change: for each used colour, the 1.2.0 _0 pixels nearest to it in Lab
 * (the art differs, the colours line up), their median hue shift / saturation and value ratios (as derive_hsv) */
typedef struct { double d; int i; } bgnear_t;
static int cmp_near(const void *a, const void *b) { double x = ((const bgnear_t *)a)->d, y = ((const bgnear_t *)b)->d; return x < y ? -1 : x > y; }
static int bg_derive_pal(void *obb, int id, int k, const img_t *im, uint8_t pal[256][3]) {
    char d0[40], dk[40];
    snprintf(d0, sizeof d0, "btlbg%d_0.dat", id); snprintf(dk, sizeof dk, "btlbg%d_%d.dat", id, k);
    icp_t t0, tk;
    if (icp_read(obb, d0, &t0, 1)) return -1;
    if (icp_read(obb, dk, &tk, 1) || tk.tw != t0.tw || tk.th != t0.th) { free(t0.rgba); free(tk.rgba); return -1; }
    int cw = t0.cw < tk.cw ? t0.cw : tk.cw, ch = t0.ch < tk.ch ? t0.ch : tk.ch, n = 0;
    size_t cap = (size_t)(cw / 2 + 1) * (ch / 2 + 1);
    int *at = malloc(cap * sizeof *at);
    double (*lab)[3] = malloc(cap * sizeof *lab);
    bgnear_t *nr = malloc(cap * sizeof *nr);
    double *dh = malloc(cap * sizeof *dh), *rs = malloc(cap * sizeof *rs), *rv = malloc(cap * sizeof *rv), *sk = malloc(cap * sizeof *sk);
    int used[256] = {0};
    for (size_t q = 0; q < (size_t)im->w * im->h; q++) used[im->px[q]] = 1;
    for (int y = 0; at && lab && y < ch; y += 2)
        for (int x = 0; x < cw; x += 2) {
            size_t i = (size_t)y * t0.tw + x;
            if (!t0.rgba[i * 4 + 3] || !tk.rgba[i * 4 + 3]) continue;
            at[n] = (int)i; lab_of(t0.rgba + i * 4, lab[n]); n++;
        }
    int keep = n < 300 ? n : 300;
    for (int j = 1; nr && dh && rs && rv && sk && n && j < im->nc && j < 256; j++) {
        if (!used[j]) continue;
        double L[3];
        lab_of(im->pal[j], L);
        for (int q = 0; q < n; q++) { double a = lab[q][0] - L[0], b = lab[q][1] - L[1], c = lab[q][2] - L[2]; nr[q] = (bgnear_t){a * a + b * b + c * c, at[q]}; }
        qsort(nr, (size_t)n, sizeof *nr, cmp_near);
        for (int q = 0; q < keep; q++) {
            size_t i = (size_t)nr[q].i;
            double h0, s0, v0, h1, s1, v1;
            rgb_hsv(t0.rgba + i * 4, &h0, &s0, &v0); rgb_hsv(tk.rgba + i * 4, &h1, &s1, &v1);
            double d = fmod(h1 - h0 + 0.5, 1.0); if (d < 0) d += 1.0;
            dh[q] = d - 0.5; rs[q] = s0 <= 0.05 ? 1 : s1 / s0; rv[q] = v0 <= 0.05 ? 1 : v1 / v0; sk[q] = s1;
        }
        double h, sv, v, mdh = median_d(dh, keep), mrs = median_d(rs, keep), mrv = median_d(rv, keep), msk = median_d(sk, keep);
        rgb_hsv(im->pal[j], &h, &sv, &v);
        double ns = sv <= 0.05 ? msk : sv * mrs, nv = v * mrv, nh = fmod(h + mdh, 1.0);
        if (nh < 0) nh += 1;
        hsv_rgb(nh, ns < 0 ? 0 : ns > 1 ? 1 : ns, nv < 0 ? 0 : nv > 1 ? 1 : nv, pal[j]);
    }
    int ok = at && lab && nr && dh && rs && rv && sk && n;
    free(at); free(lab); free(nr); free(dh); free(rs); free(rv); free(sk); free(t0.rgba); free(tk.rgba);
    return ok ? 0 : -1;
}
/* every 1.2.0 btlbg<N>_<k>.dat with an i-mode picture and palette: <g_out>/btlbg<N>_<k>.png (+ a manifest line); returns how many */
static int convert_btlbg(void *obb, SDL_IOStream *mf) {
    size_t nb = 0, na = 0;
    uint8_t *bg = ffobb_read(obb, "bg.dat", &nb), *an = ffobb_read(obb, "bganm.dat", &na);
    uint8_t *fr = malloc((size_t)BG_W * BG_H * 4), *tex = malloc((size_t)BG_TW * BG_TH * 4);
    int nbg = pack_count(bg, bg ? nb : 0), nan = pack_count(an, an ? na : 0), made = 0;
    for (int i = 0; fr && tex && i < BG_IDS && i < nan; i++) {
        uint32_t as, ae;
        pack_ent(an, i, &as, &ae);
        if (ae <= as || ae > na || ae - as < 6) continue;
        const uint8_t *b = an + as;
        size_t bn = ae - as, O = be16(b);
        if (O + 4 > bn) continue;
        int id = b[O + 1] ? s16be(b + O + 2) : -1;  /* the layout's picture 0 (ids[0]) */
        if (id < 0 || id >= nbg) continue;
        uint32_t ps, pe;
        pack_ent(bg, id, &ps, &pe);
        if (pe <= ps || pe > nb) continue;
        const uint8_t *s = bg + ps;
        int nsub = pack_count(s, pe - ps);
        if (nsub < 1) continue;
        uint32_t s0, e0;
        pack_ent(s, 0, &s0, &e0);
        img_t im;
        if (e0 <= s0 || e0 > pe - ps || img_decode(s + s0, e0 - s0, &im)) continue;
        for (int k = 0; k < 16; k++) {
            char name[40], dat[48];
            snprintf(name, sizeof name, "btlbg%d_%d", i, k); snprintf(dat, sizeof dat, "%s.dat", name);
            size_t dl = 0;
            uint8_t *d = ffobb_read(obb, dat, &dl);
            if (!d) continue;
            free(d);
            uint8_t pal[256][3] = {{0}};
            memcpy(pal, im.pal, sizeof pal);
            if (k) {  /* palette k replaces the first entries (cmpbg.py comp); none = no i-mode colours (10_1, 11_2) */
                uint32_t a = 0, c = 0;
                if (k < nsub) pack_ent(s, k, &a, &c);
                if (k >= nsub || c <= a || c > pe - ps || (c - a) % 3 || c - a > 768) {
                    static int derive = -1;
                    if (derive < 0) { const char *e = test_getenv("FFD_BTLBG_DERIVE"); derive = e && *e == '1'; }
                    if (!derive || bg_derive_pal(obb, i, k, &im, pal)) { SDL_Log("pix2010: %s: no i-mode colours", name); continue; }
                    SDL_Log("pix2010: %s: colours derived from 1.2.0's _0 -> _%d", name, k);
                } else memcpy(pal, s + a, c - a);
            }
            if (bg_frame(b, bn, &im, (const uint8_t (*)[3])pal, fr)) { SDL_Log("pix2010: %s: layout not read", name); continue; }
            bg_build(i, fr, tex);
            if (write_png(name, BG_TW, BG_TH, tex) == 0) { if (mf) manifest(mf, "file %s imode\n", name); made++; }
        }
        img_free(&im);
    }
    free(fr); free(tex); free(bg); free(an);
    return made;
}
/* the airship's shadow, the world map's sky and clouds (B154, docs/decomp/IMODE-SKY-B154.md in the decomp notes): the 1.2.0 OBB still holds the
 * i-mode feimg.dat (a pack per id: the picture, then its raw palettes). Its own pictures have the colours of the World of Light only; those of
 * the World of Darkness (_1) and of Dusk (_2) are in the feimg.dat of a download of Chapter 3 or later. ch NULL (a pack imported before: the
 * downloads are gone) or no such palette: only the Light pictures, 1.2.0's stay for the others. In the size and places of the 1.2.0 pictures */
#define FEIMG_FILES 7
static int feimg_pic(const uint8_t *d, size_t n, int id, img_t *im) {  /* picture id of a feimg.dat */
    uint32_t s, e, s0, e0;
    if (!d || pack_count(d, n) <= id) return -1;
    pack_ent(d, id, &s, &e);
    if (e <= s || e > n || pack_count(d + s, e - s) < 1) return -1;
    pack_ent(d + s, 0, &s0, &e0);
    return e0 > s0 && e0 <= e - s ? img_decode(d + s + s0, e0 - s0, im) : -1;
}
static int feimg_pal(const uint8_t *d, size_t n, int id, int k, uint8_t pal[256][3]) {  /* its palette k over pal; 0 = there */
    uint32_t s, e, a, c;
    if (!d || pack_count(d, n) <= id) return -1;
    pack_ent(d, id, &s, &e);
    if (e <= s || e > n || pack_count(d + s, e - s) <= k) return -1;
    pack_ent(d + s, k, &a, &c);
    if (c <= a || c > e - s || (c - a) % 3 || c - a > 768) return -1;
    memcpy(pal, d + s + a, c - a);
    return 0;
}
static int convert_feimg(void *obb, chap_t *ch, int nch, SDL_IOStream *mf) {
    static const struct { int id, w, h, iw, ih; } k_f[] = {{1, 32, 16, 16, 8}, {3, 320, 120, 240, 160}, {4, 142, 96, 144, 72}};
    static const struct { int from, to, at, x1; } k_cloud[] = {{0, 23, 0, 142}, {23, 45, 36, 142}, {45, 61, 64, 142}, {61, 72, 83, 64}};  /* strips of rows; the last only left of x 64 (its rectangle in feanm.dat cuts the right cloud) */
    size_t n = 0;
    uint8_t *d = ffobb_read(obb, "feimg.dat", &n);
    buf_t cf = {0};
    for (int i = 0; i < nch && !cf.d; i++) {  /* the first download with all four extra palettes */
        uint8_t t[256][3];
        if (chap_file(&ch[g_order[i]], "feimg.dat", &cf)) { buf_free(&cf); continue; }
        if (feimg_pal(cf.d, cf.n, 3, 1, t) || feimg_pal(cf.d, cf.n, 3, 2, t) || feimg_pal(cf.d, cf.n, 4, 1, t) || feimg_pal(cf.d, cf.n, 4, 2, t)) buf_free(&cf);
    }
    int made = 0;
    for (size_t f = 0; d && f < sizeof k_f / sizeof k_f[0]; f++) {
        const int id = k_f[f].id, w = k_f[f].w, h = k_f[f].h;
        img_t im;
        if (feimg_pic(d, n, id, &im)) continue;
        uint8_t *o = im.w == k_f[f].iw && im.h == k_f[f].ih ? malloc((size_t)w * h * 4) : NULL;
        for (int k = 0; o && k < (id == 1 ? 1 : 3); k++) {
            char name[40], dat[48];
            snprintf(name, sizeof name, "feimg%d_%d", id, k); snprintf(dat, sizeof dat, "%s.dat", name);
            uint8_t pal[256][3];
            memcpy(pal, im.pal, sizeof pal);
            if (!obb_has(obb, dat) || (k && feimg_pal(cf.d, cf.n, id, k, pal))) continue;
            memset(o, 0, (size_t)w * h * 4);
            if (id == 4) {
                for (size_t s = 0; s < sizeof k_cloud / sizeof k_cloud[0]; s++)
                    for (int y = k_cloud[s].from; y < k_cloud[s].to; y++)
                        for (int x = 0; x < k_cloud[s].x1; x++) {
                            int v = im.px[y * im.w + x];
                            uint8_t *q = o + ((size_t)(k_cloud[s].at + y - k_cloud[s].from) * w + x) * 4;
                            if (v) { memcpy(q, pal[v], 3); q[3] = 255; }
                        }
            } else
                for (int y = 0; y < h; y++)
                    for (int x = 0; x < w; x++) {
                        int v = id == 1 ? im.px[y / 2 * im.w + x / 2] : im.px[(y + 40) * im.w + x % 80];  /* the sky: rows 40 .. 159, its columns repeat every 80 */
                        uint8_t *q = o + ((size_t)y * w + x) * 4;
                        if (v || id == 3) { memcpy(q, pal[v], 3); q[3] = 255; }
                    }
            if (write_png(name, w, h, o) == 0) { if (mf) manifest(mf, "file %s imode\n", name); made++; }
        }
        free(o);
        img_free(&im);
    }
    free(d); buf_free(&cf);
    return made;
}
/* the i-mode item and status icons, damage digits and battle signs (B156, docs/decomp/IMODE-ICONS-B156.md in the decomp notes): icon_all.bmp and
 * btl_system.bmp in the downloads' app (bin/<name>.jar), at 2x into 1.2.0's own sheets sysimg0_0 / sysimg1_0. The rest of the sheets
 * (windows, hand, arrows, touch buttons, the translated MISS / STUN, icons the i-mode game does not have) stays 1.2.0's. The pictures are
 * the same in the known app versions, so any download with its app will do */
typedef struct { const char *want[2]; buf_t f[2]; } jarpic_t;
static SDL_EnumerationResult jarpic_cb(void *u, const char *dir, const char *fname) {
    jarpic_t *j = u;
    size_t l = strlen(fname), n = 0;
    char p[1400];
    if (l <= 4 || SDL_strcasecmp(fname + l - 4, ".jar")) return SDL_ENUM_CONTINUE;
    snprintf(p, sizeof p, "%s%s", dir, fname);
    uint8_t *d = SDL_LoadFile(p, &n);
    if (!d) return SDL_ENUM_CONTINUE;
    int ok = !unzip_entry(d, n, j->want[0], &j->f[0]);
    ok = ok && !unzip_entry(d, n, j->want[1], &j->f[1]);
    SDL_free(d);
    if (ok) return SDL_ENUM_SUCCESS;
    buf_free(&j->f[0]); buf_free(&j->f[1]);
    return SDL_ENUM_CONTINUE;
}
static int bmp_decode(const uint8_t *b, size_t n, int w, int h, img_t *m) {  /* 8 bits, uncompressed, bottom row first, of this size; colour 0 is clear */
    memset(m, 0, sizeof *m);
    if (n < 54 || b[0] != 'B' || b[1] != 'M' || le32(b + 14) < 40 || le32(b + 14) > 256 || (int)le32(b + 18) != w || (int)le32(b + 22) != h || le16(b + 28) != 8 || le32(b + 30) != 0) return -1;
    const size_t po = 14 + (size_t)le32(b + 14), off = le32(b + 10), st = ((size_t)w + 3) & ~(size_t)3;
    if (po + 1024 > n || off > n || st * h > n - off || !(m->px = malloc((size_t)w * h))) return -1;
    for (int k = 0; k < 256; k++) { m->pal[k][0] = b[po + k * 4 + 2]; m->pal[k][1] = b[po + k * 4 + 1]; m->pal[k][2] = b[po + k * 4]; }
    for (int y = 0; y < h; y++) memcpy(m->px + (size_t)y * w, b + off + st * (h - 1 - y), (size_t)w);
    m->w = w; m->h = h; m->nc = 256;
    return 0;
}
/* clears w x h of a 256 x 256 sheet at (dx, dy) and draws the picture's part from (sx, sy) there at 2x; flip 1 = turned by 180 degrees */
static void icon_put(uint8_t *o, const img_t *m, int sx, int sy, int dx, int dy, int w, int h, int flip) {
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint8_t *q = o + ((size_t)(dy + y) * 256 + dx + x) * 4;
            const int v = m->px[(sy + (flip ? h - 1 - y : y) / 2) * m->w + sx + (flip ? w - 1 - x : x) / 2];
            if (v) { memcpy(q, m->pal[v], 3); q[3] = 255; } else memset(q, 0, 4);
        }
}
static int convert_icons(void *obb, chap_t *ch, int nch, SDL_IOStream *mf) {
    jarpic_t j = {{"icon_all.bmp", "btl_system.bmp"}, {{0}}};
    for (int i = 0; i < nch && !j.f[0].d; i++) {
        char bin[1300];
        snprintf(bin, sizeof bin, "%s", ch[g_order[i]].path);
        for (int up = 0; up < 2; up++) { char *s = strrchr(bin, '/'), *t = strrchr(bin, '\\'); if (t > s) s = t; if (!s) break; *s = 0; }
        size_t l = strlen(bin);
        snprintf(bin + l, sizeof bin - l, "/bin");
        SDL_EnumerateDirectory(bin, jarpic_cb, &j);
    }
    img_t ic = {0}, bt = {0};
    int made = 0;
    if (j.f[0].d && !bmp_decode(j.f[0].d, j.f[0].n, 208, 56, &ic) && !bmp_decode(j.f[1].d, j.f[1].n, 80, 72, &bt))
        for (int k = 0; k < 2; k++) {
            char name[16], dat[24];
            snprintf(name, sizeof name, "sysimg%d_0", k); snprintf(dat, sizeof dat, "%s.dat", name);
            icp_t t;
            if (icp_read(obb, dat, &t, 1)) continue;
            if (t.tw == 256 && t.th == 256) {
                uint8_t *o = t.rgba;
                if (k == 0) {  /* the rectangles 52 .. 125 of sysanm.dat's block 0 */
                    for (int c = 0; c < 5; c++) icon_put(o, &ic, c * 8, 0, 1 + c * 16, 1, 15, 15, 0);  /* potion, glasses, speech, two signs */
                    for (int c = 0; c < 26; c++)  /* the item types: bright, dark */
                        for (int d = 0; d < 2; d++) { const int n = 2 + c * 2 + d; icon_put(o, &ic, c * 8, 8 + d * 8, n % 16 * 16, 16 + n / 16 * 16, 16, 16, 0); }
                    for (int c = 0; c < 14; c++) icon_put(o, &ic, c * 8, 24, c * 16, 97, 16, 15, 0);  /* status signs (row 112: the window's line) */
                } else {
                    /* from, to, size on the sheet, turned: turn arrows, blind, poison, hits, silence, sleep, confusion, death, the ring */
                    static const uint8_t k_sign[][7] = {
                        {2, 57, 164, 1, 24, 14, 0}, {18, 57, 196, 1, 24, 14, 0}, {34, 57, 228, 1, 24, 14, 0}, {0, 2, 192, 32, 32, 12, 0}, {0, 10, 224, 32, 32, 12, 0},  /* (the glasses on the eyes, as 1.2.0's) */
                        {48, 56, 160, 48, 16, 16, 0}, {56, 56, 176, 48, 16, 16, 0}, {72, 64, 192, 48, 16, 16, 0}, {32, 48, 208, 48, 16, 16, 0}, {40, 48, 224, 48, 16, 16, 0},
                        {48, 48, 240, 48, 16, 16, 0}, {48, 0, 128, 64, 32, 32, 0}, {64, 56, 160, 16, 32, 16, 1}, {64, 56, 192, 16, 32, 16, 0}, {64, 56, 224, 16, 16, 16, 0}};
                    static const uint8_t k_part[][6] = {{16, 0, 3, 73, 28, 18}, {20, 9, 36, 68, 8, 8}, {26, 9, 50, 64, 12, 14}, {32, 0, 68, 64, 10, 32}, {38, 0, 84, 64, 8, 32}, {42, 0, 100, 64, 10, 32}};
                    for (int c = 0; c < 10; c++) for (int d = 0; d < 4; d++) icon_put(o, &bt, c * 8, 16 + d * 8, c * 16, d * 16, 16, 16, 0);  /* the digits in four colours */
                    for (int y = 64; y < 96; y++) memset(o + ((size_t)y * 256) * 4, 0, 112 * 4);  /* the parts below fill only some of their rectangles */
                    for (int y = 32; y < 48; y++) memset(o + ((size_t)y * 256 + 192) * 4, 0, 64 * 4);
                    for (size_t i = 0; i < sizeof k_part / sizeof k_part[0]; i++) { const uint8_t *a = k_part[i]; icon_put(o, &bt, a[0], a[1], a[2], a[3], a[4], a[5], 0); }
                    for (size_t i = 0; i < sizeof k_sign / sizeof k_sign[0]; i++) { const uint8_t *a = k_sign[i]; icon_put(o, &bt, a[0], a[1], a[2], a[3], a[4], a[5], a[6]); }
                    for (int y = 16; y < 32; y++)  /* the ring's third picture: its left half and the mirror, open at the bottom as 1.2.0's */
                        for (int x = 0; x < 16; x++) {
                            uint8_t *q = o + ((size_t)y * 256 + 224 + x) * 4;
                            if (y >= 24 && x >= 8) memset(q, 0, 4);
                            memcpy(o + ((size_t)y * 256 + 255 - x) * 4, q, 4);
                        }
                }
                if (write_png(name, 256, 256, o) == 0) { if (mf) manifest(mf, "file %s imode\n", name); made++; }
            }
            free(t.rgba);
        }
    img_free(&ic); img_free(&bt);
    buf_free(&j.f[0]); buf_free(&j.f[1]);
    return made;
}
static void feimg_mark(const char *dir, int n) {
    char p[1300], t[64];
    snprintf(p, sizeof p, "%s/feimg-1.txt", dir);
    as_save(p, t, (size_t)snprintf(t, sizeof t, "feimg 1 %d\n", n));
}
static void btlbg_mark(const char *dir, int n) {  /* the backgrounds are done for this pack (also when the OBB has none: not tried again) */
    char p[1300];
    snprintf(p, sizeof p, "%s/btlbg-1.txt", dir);
    char t[64];
    as_save(p, t, (size_t)snprintf(t, sizeof t, "btlbg 1 %d\n", n));
}
const char *pix2010_dir(void);
/* a pack imported before the backgrounds existed (v0.6.x): they are made once, into the pack folder, before Pixel mode starts */
int pix2010_game_ready(void) { return datadir_ready(FFD_V120) || datadir_ready(FFD_V113); }
void *pix2010_game_obb(void) {
    static const ffd_ver_t order[2] = {FFD_V120, FFD_V113};  /* (1.2.0 first: with it the result is the one of before 12-25; a 1.2.0 whose .obb cannot be opened does not stand in 1.1.3's way) */
    for (int i = 0; i < 2; i++) {
        ffd_paths_t pth;
        if (!datadir_ready(order[i])) continue;
        datadir_paths(order[i], &pth);
        /* (whole: datadir_ready asks that only where the main program has set its check, not in the 1.1.3 library and not in the commands
         * without a window. From a cut-off .obb the import took every picture behind the cut for "not used by this game" and said it was done) */
        void *obb = ffobb_whole(pth.obb) ? ffobb_open(pth.obb) : NULL;
        if (obb) return obb;
        SDL_Log("pix2010: the %s game files are imported, but their .obb is cut off or cannot be opened", order[i] == FFD_V120 ? "1.2.0" : "1.1.3");
    }
    return NULL;
}
void pix2010_topup(void) {
    if (datadir_open() != 0 || !pix2010_ready()) return;
    char p[1300], q[1300];
    SDL_PathInfo pi;
    snprintf(p, sizeof p, "%s/btlbg-1.txt", pix2010_dir());
    snprintf(q, sizeof q, "%s/feimg-1.txt", pix2010_dir());
    const int bg = !SDL_GetPathInfo(p, &pi), fe = !SDL_GetPathInfo(q, &pi);
    if (!bg && !fe) return;
    void *obb = pix2010_game_obb();
    if (!obb) return;
    snprintf(g_out, sizeof g_out, "%s", pix2010_dir());
    uint64_t t0 = SDL_GetTicks();
    as_begin();
    int n = bg ? convert_btlbg(obb, NULL) : 0, nf = fe ? convert_feimg(obb, NULL, 0, NULL) : 0;
    ffobb_close(obb);
    if (as_failed()) { SDL_Log("pix2010: the battle backgrounds / the sky could not be written"); return; }  /* no marker: tried again at the next start */
    if (bg) btlbg_mark(g_out, n);
    if (fe) feimg_mark(g_out, nf);
    SDL_Log("pix2010: %d battle backgrounds, %d sky pictures added to the pack (%u ms)", n, nf, (unsigned)(SDL_GetTicks() - t0));
}
/* tests only (`ffd --pixel-btlbg OUTDIR`): the battle backgrounds alone into OUTDIR */
/* W 12-20 (touch settings, B SETTINGS-B.md "Touch Config parts"): one of the game's pictures (e.g. sysimg0_0.dat), decoded from the player's
 * own main.obb of that version; RGBA at the texture's size, free() it */
uint8_t *pix2010_sheet(int v113, const char *name, int *w, int *h) {
    ffd_paths_t pth;
    ffd_ver_t v = v113 ? FFD_V113 : FFD_V120;
    if (!datadir_root()[0] || !datadir_ready(v)) return NULL;
    datadir_paths(v, &pth);
    void *obb = ffobb_open(pth.obb);
    if (!obb) return NULL;
    icp_t t;
    int r = icp_read(obb, name, &t, 1);
    ffobb_close(obb);
    if (r != 0) return NULL;
    *w = t.tw; *h = t.th;
    return t.rgba;
}
int pix2010_btlbg(const char *outdir) {
    if (datadir_open() != 0) return -2;
    void *obb = pix2010_game_obb();
    if (!obb) return -3;
    snprintf(g_out, sizeof g_out, "%s", outdir);
    SDL_CreateDirectory(g_out);
    as_begin();
    int n = convert_btlbg(obb, NULL);
    ffobb_close(obb);
    return n;
}

/* ---- public ---- */
static char g_dir[1200];
const char *pix2010_dir(void) {
    const char *r = datadir_root();
    snprintf(g_dir, sizeof g_dir, "%s/pixel2010", r ? r : ".");
    return g_dir;
}
static SDL_AtomicInt g_pct;  /* 0..100, for the progress bars */
static int g_cov95, g_covmaps;
int pix2010_progress(void) { return SDL_GetAtomicInt(&g_pct); }
void pix2010_coverage(int *n95, int *maps) { *n95 = g_cov95; *maps = g_covmaps; }
static void pct_to(int p) { if (p > SDL_GetAtomicInt(&g_pct)) SDL_SetAtomicInt(&g_pct, p > 100 ? 100 : p); }
/* tests only (`ffd --pixel-import FOLDER PACK [STANDINS]`): the player's import takes the 2010 downloads alone (owner 12-16) */
void pix2010_set_pack(const char *assets) { snprintf(g_jdir, sizeof g_jdir, "%s", assets ? assets : ""); }
void pix2010_set_standins(const char *dir) { snprintf(g_sdir, sizeof g_sdir, "%s", dir ? dir : ""); }
int pix2010_ready(void) {
    char p[1300];
    snprintf(p, sizeof p, "%s/manifest.txt", pix2010_dir());
    SDL_PathInfo pi;
    return SDL_GetPathInfo(p, &pi) && pi.type == SDL_PATHTYPE_FILE;
}

/* the pack folder holds only our files and our sub-folders (c120/): delete them, then the folder. B review 12-20 (critical): the glob does
 * not go into a sub-folder, so c120 stayed, the folder could not be removed and the swap below lost the pack; one level of sub-folders now */
static void rm_dir_level(const char *d, int depth) {
    if (datadir_is_link(d)) { SDL_RemovePath(d); return; }  /* the link, not what it points to (Fable B2) */
    int count = 0;
    char **list = SDL_GlobDirectory(d, "*", 0, &count);
    for (int i = 0; list && i < count; i++) {
        char p[1400];
        SDL_PathInfo pi;
        snprintf(p, sizeof p, "%s/%s", d, list[i]);
        if (depth > 0 && !datadir_is_link(p) && SDL_GetPathInfo(p, &pi) && pi.type == SDL_PATHTYPE_DIRECTORY) rm_dir_level(p, depth - 1);
        else SDL_RemovePath(p);
    }
    SDL_free(list);
    SDL_RemovePath(d);
}
static void rm_dir_files(const char *d) { rm_dir_level(d, 2); }
int pix2010_converter(void) {
    char p[1300];
    snprintf(p, sizeof p, "%s/converter.txt", pix2010_dir());
    char *t = SDL_LoadFile(p, NULL);
    int v = t ? SDL_atoi(t) : 0;
    SDL_free(t);
    return v;
}
void pix2010_recover(void) { as_recover(pix2010_dir(), rm_dir_files); as_tidy(pix2010_dir(), rm_dir_files); }
/* owner 12-20: Remove pixel art: the converted i-mode art (with its recoloured copies and menu portraits); 0 = gone */
int pix2010_remove(void) {
    if (!datadir_root()[0]) return -1;
    rm_dir_files(pix2010_dir());
    SDL_PathInfo pi;
    return SDL_GetPathInfo(pix2010_dir(), &pi) ? -1 : 0;
}

static int import_inner(const char *folder, char *msg, size_t n);
static char g_used[MAX_CH][1200];
static int g_nused;
const char *pix2010_source(int i) { return i >= 0 && i < g_nused ? g_used[i] : NULL; }
static int colours_pass(void *obb, SDL_IOStream *mf);
static void import_reset(void) {  /* a second import in one session (another folder, a pack added) starts clean */
    for (int id = 0; id < MAX_ID; id++) {
        for (int i = 0; i < g_nchip[id]; i++) { asset_free(g_chip[id][i]); free(g_chip[id][i]); g_chip[id][i] = NULL; }
        g_nchip[id] = 0; g_chiplab[id] = NULL;
    }
    memset(g_chipmask, 0, sizeof g_chipmask); memset(g_chipdone, 0, sizeof g_chipdone); memset(g_chiphas, 0, sizeof g_chiphas);
    memset(g_chr_done, 0, sizeof g_chr_done); memset(g_mon_done, 0, sizeof g_mon_done);
    for (int i = 0; i < 2; i++) { SDL_free(g_jlist[i]); g_jlist[i] = NULL; }
    g_jlisted = 0; g_notes = 0; g_nlawn = 0; g_female = 0;
}
/* issue #18 (owner 12-20; B SETTINGS-B.md "Menu portraits", V on the data): the main menu, the job pages and the save list draw the
 * strips fldchr<id>_<k>_1 (LoadCharaImage), which no pixel set has. 727 of the 728 strip frames are exact copies of a part of the 1.2.0
 * sheet fldchr<id>_<k> (50 x 50 cells), so a pixel strip is made from the pixel sheet: each frame is found in the 1.2.0 sheet and its cell
 * of the pixel sheet is copied at the same offset from the cell's corner (by cell: the 2x pixel figure stands a little differently in its
 * cell), clipped to the cell and to the frame's slot in the strip (halfway to the next frame). A strip with a frame not found (the one miss:
 * fldchr179_0_1, its header is damaged) keeps the 1.2.0 art. A strip already in the folder (the player's own) is kept. 0 = none made */
#define PORT_CELL 50
static int port_find(const icp_t *sh, const icp_t *st, int x0, int y0, int w, int h, int *mx, int *my) {
    int fx = -1, fy = -1;  /* the frame's first opaque pixel: the quick test */
    for (int y = 0; y < h && fx < 0; y++) for (int x = 0; x < w; x++) if (st->rgba[((size_t)(y0 + y) * st->tw + x0 + x) * 4 + 3]) { fx = x; fy = y; break; }
    if (fx < 0) return -1;
    const uint8_t *fc = st->rgba + ((size_t)(y0 + fy) * st->tw + x0 + fx) * 4;
    for (int sy = 0; sy + h <= sh->ch; sy++)
        for (int sx = 0; sx + w <= sh->cw; sx++) {
            if (memcmp(sh->rgba + ((size_t)(sy + fy) * sh->tw + sx + fx) * 4, fc, 4)) continue;
            int ok = 1;
            for (int y = 0; y < h && ok; y++)
                for (int x = 0; x < w; x++) {
                    const uint8_t *a = st->rgba + ((size_t)(y0 + y) * st->tw + x0 + x) * 4, *b = sh->rgba + ((size_t)(sy + y) * sh->tw + sx + x) * 4;
                    if (a[3] ? memcmp(a, b, 4) != 0 : b[3] != 0) { ok = 0; break; }
                }
            if (ok) { *mx = sx; *my = sy; return 0; }
        }
    return -1;
}
int pix2010_portraits(void *obb, const char *dir, SDL_IOStream *mf) {
    int made = 0;
    for (int id = 0; id < MAX_ID; id++)
        for (int k = 0; k < NKC; k++) {
            char sname[48], tname[48], p[1400];
            snprintf(sname, sizeof sname, "fldchr%d_%d", id, k);
            snprintf(tname, sizeof tname, "fldchr%d_%d_1", id, k);
            snprintf(p, sizeof p, "%s/%s.png", dir, tname);
            SDL_PathInfo pi;
            if (SDL_GetPathInfo(p, &pi)) continue;  /* the player's own strip */
            snprintf(p, sizeof p, "%s/%s.png", dir, sname);
            if (!SDL_GetPathInfo(p, &pi)) continue;  /* no pixel sheet */
            char dat[56];
            snprintf(dat, sizeof dat, "%s.dat", tname);
            icp_t st, sh;
            if (icp_read(obb, dat, &st, 1) != 0) continue;  /* no such strip (or fldchr179_0_1) */
            snprintf(dat, sizeof dat, "%s.dat", sname);
            if (icp_read(obb, dat, &sh, 1) != 0) { free(st.rgba); continue; }
            size_t len = 0;
            void *file = SDL_LoadFile(p, &len);
            int pw = 0, ph = 0, nn = 0;
            uint8_t *px = file ? stbi_load_from_memory(file, (int)len, &pw, &ph, &nn, 4) : NULL;
            SDL_free(file);
            uint8_t *out = px ? calloc((size_t)st.tw * st.th, 4) : NULL;
            int fr[16][4], nf = 0, ok = out != NULL;
            for (int x = 0, s = -1; ok && x <= st.cw; x++) {  /* the frames: runs of columns with any opaque pixel */
                int on = 0;
                for (int y = 0; x < st.cw && y < st.ch && !on; y++) on = st.rgba[((size_t)y * st.tw + x) * 4 + 3] != 0;
                if (on && s < 0) s = x;
                if (!on && s >= 0) { if (nf < 16) { fr[nf][0] = s; fr[nf][1] = x - 1; nf++; } s = -1; }
            }
            for (int f = 0; ok && f < nf; f++) {
                int y0 = -1, y1 = -1;
                for (int y = 0; y < st.ch; y++)
                    for (int x = fr[f][0]; x <= fr[f][1]; x++) if (st.rgba[((size_t)y * st.tw + x) * 4 + 3]) { if (y0 < 0) y0 = y; y1 = y; break; }
                int mx, my;
                if (y0 < 0 || port_find(&sh, &st, fr[f][0], y0, fr[f][1] - fr[f][0] + 1, y1 - y0 + 1, &mx, &my) != 0) { ok = 0; break; }
                const int dx = mx - fr[f][0], dy = my - y0, cx = mx / PORT_CELL * PORT_CELL, cy = my / PORT_CELL * PORT_CELL;
                const int L = f ? (fr[f - 1][1] + fr[f][0]) / 2 + 1 : 0, R = f + 1 < nf ? (fr[f][1] + fr[f + 1][0]) / 2 : st.cw - 1;
                for (int y = 0; y < st.ch; y++)
                    for (int x = L; x <= R; x++) {
                        int sx = x + dx, sy = y + dy;
                        if (sx < cx || sx >= cx + PORT_CELL || sy < cy || sy >= cy + PORT_CELL || sx < 0 || sy < 0 || sx >= pw || sy >= ph) continue;
                        memcpy(out + ((size_t)y * st.tw + x) * 4, px + ((size_t)sy * pw + sx) * 4, 4);
                    }
            }
            if (ok && nf) {
                snprintf(p, sizeof p, "%s/%s.png", dir, tname);
                long k9 = as_failed() ? -1 : as_png(p, st.tw, st.th, out);
                if (k9 >= 0) { g_nbytes += (int)k9; made++; if (mf) manifest(mf, "file %s portrait from %s\n", tname, sname); }
            } else if (nf) SDL_Log("pix2010: %s kept in the 1.2.0 art (a frame not found in %s)", tname, sname);
            free(out);
            if (px) stbi_image_free(px);
            free(st.rgba); free(sh.rgba);
        }
    if (made) {  /* the marker the settings menu reads (an older import has none: its help says to import again) */
        char p[1400];
        snprintf(p, sizeof p, "%s/portraits.txt", dir);
        char t[32];
        as_save(p, t, (size_t)snprintf(t, sizeof t, "%d\n", made));
    }
    return made;
}

int pix2010_import(const char *folder, char *msg, size_t n) {
    import_reset();
    SDL_SetAtomicInt(&g_pct, 0);
    int r = import_inner(folder, msg, n);
    import_reset();
    g_jdir[0] = g_sdir[0] = 0;  /* pack folders found or set for this import only */
    return r;
}
static int import_inner(const char *folder, char *msg, size_t n) {
    g_msg = msg; g_msgn = n; g_msgl = 0; g_nused = 0;
    if (msg && n) msg[0] = 0;
    if (datadir_open() != 0) { say("no data folder"); return 2; }
    void *obb = pix2010_game_obb();
    if (!obb) { say("Import the game files first: pixel mode builds its images in their shapes."); return 3; }
    found_t *fd = calloc(1, sizeof *fd);
    chap_t *ch = calloc(MAX_CH, sizeof *ch);
    if (!fd || !ch) { ffobb_close(obb); free(fd); free(ch); return 4; }
    SDL_PathInfo pi;
    if (!folder || !SDL_GetPathInfo(folder, &pi) || pi.type != SDL_PATHTYPE_DIRECTORY) { SDL_Log("pix2010: not a folder: %s", folder ? folder : "(none)"); say(NO_FILES); ffobb_close(obb); free(fd); free(ch); return 5; }
    SDL_EnumerateDirectory(folder, find_cb, fd);
    if (fd->more) say("%d more downloads in this folder were not read (at most %d): choose a folder with one copy of each chapter.", fd->more, MAX_CH);  /* Fable G4 */
    int nch = 0;
    for (int i = 0; i < fd->n; i++) {
        chap_t *c = &ch[nch];
        int ver = chapter_version(fd->sp[i], c->label, sizeof c->label);
        if (ver < 0) { say("%s: a version of Final Fantasy Legends this import does not know (skipped)", c->label); continue; }
        size_t len = 0;
        uint8_t *d = SDL_LoadFile(fd->sp[i], &len);
        int r = d ? chap_open(c, d, len) : -1;
        SDL_free(d);
        if (r == 1) { say("%s: no chapter data in this download", c->label); chap_close(c); continue; }
        if (r != 0) { say("%s: not a Final Fantasy Legends chapter (skipped)", c->label); chap_close(c); continue; }
        if (!ver) ver = 130;  /* no jar / jam: the data decide; GIF monsters are 1.0.0 (I) */
        c->ver = ver;
        snprintf(c->path, sizeof c->path, "%s", fd->sp[i]);
        snprintf(g_used[g_nused++], sizeof g_used[0], "%s", fd->sp[i]);
        nch++;
    }
    free(fd);
    if (!nch) { SDL_Log("pix2010: nothing in %s", folder); say(NO_FILES); ffobb_close(obb); free(ch); return 6; }
    /* B106 order (version ties): the later chapter first, Gladiators' Hall after Ch. 3, Ch. 1 last */
    for (int i = 0; i < nch; i++) g_order[i] = i;
    for (int i = 0; i < nch; i++)
        for (int j = i + 1; j < nch; j++) {
            chap_t *a = &ch[g_order[i]], *b = &ch[g_order[j]];
            if (chap_rank(b) > chap_rank(a) || (chap_rank(b) == chap_rank(a) && b->ver > a->ver)) { int t = g_order[i]; g_order[i] = g_order[j]; g_order[j] = t; }
        }
    /* the per-chapter lines */
    idset_t *sc = calloc(16, sizeof *sc), *mine = calloc(1, sizeof *mine);
    for (int s = 0; sc && s < 16; s++) scen_ids(obb, s, &sc[s]);
    for (int i = 0; i < nch && sc && mine; i++) {
        chap_t *c = &ch[i];
        mine->n = 0;
        boot_index(c, 36, map_cb, mine);
        int best = -1, bestn = 0;
        double bestj = 0;
        for (int s = 0; s < 16; s++) {  /* the scenario whose map id set is closest (shared / union): Gladiators' Hall's 10 maps are also in
                                         * the Finale's much larger set */
            int k = 0;
            for (int a = 0; a < mine->n; a++) for (int b = 0; b < sc[s].n; b++) if (mine->ids[a] == sc[s].ids[b]) { k++; break; }
            double j = k ? (double)k / (mine->n + sc[s].n - k) : 0;
            if (j > bestj) { bestj = j; bestn = k; best = s; }
        }
        chipidx_t *x = calloc(1, sizeof *x);
        if (x) boot_index(c, 48, chip_cb, x);
        int nchar = 0, nmon = 0, ne = pack_count(c->chpk.d, c->chpk.n), nm = pack_count(c->ene.d, c->ene.n);
        for (int k = 0; k < ne; k++) { uint32_t s0, e0; pack_ent(c->chpk.d, k, &s0, &e0); nchar += e0 > s0; }
        for (int k = 0; k < nm; k++) { uint32_t s0, e0; pack_ent(c->ene.d, k, &s0, &e0); nmon += e0 > s0; }
        say("%s (%d.%d.%d): %s, %d of %d maps; %d tile sheets, %d character sheets, %d monsters", c->label, c->ver / 100, c->ver / 10 % 10, c->ver % 10,
            best >= 0 ? k_scen[best] : "no chapter of the game", bestn, mine->n, x ? x->n : 0, nchar, nmon);
        free(x);
    }
    free(sc); free(mine);
    /* convert into <root>/pixel2010.new, then swap it in */
    char fin[1200];
    snprintf(fin, sizeof fin, "%s", pix2010_dir());
    snprintf(g_out, sizeof g_out, "%s.new", fin);
    rm_dir_files(g_out);
    SDL_CreateDirectory(g_out);
    char mp[1300];
    snprintf(mp, sizeof mp, "%s/manifest.txt.part", g_out);
    as_begin();
    SDL_IOStream *mf = as_open(mp);
    if (!mf) { SDL_Log("pix2010: cannot write %s", g_out); say(NO_WRITE); for (int i = 0; i < nch; i++) chap_close(&ch[i]); free(ch); ffobb_close(obb); rm_dir_files(g_out); return 7; }  /* Fable 12-20: the half-made folder goes */
    free(g_rec); g_rec = NULL; g_nrec = g_caprec = 0;
    manifest(mf, "pixel2010 1\n");
    if (g_jdir[0]) manifest(mf, "credit Jorsal1 (Reddit u/Jorsal1): art from their pixel pack, the player's own download\n");
    for (int oi = 0; oi < nch; oi++) { chap_t *c = &ch[g_order[oi]]; manifest(mf, "chapter %s %d\n", c->label, c->ver); }
    g_nfiles = 0; g_nbytes = 0;
    int nmc = 0, nchr = 0, nmon = 0, skc = 0, skm = 0, nauto = 0, nfull = 0, n95 = 0, nmaps = 0;
    int nfill = 0;
    g_uses = calloc(100, sizeof *g_uses);
    if (g_uses) map_walk(obb, uses_map, NULL);
    convert_chips(ch, nch, obb, mf, &nmc, &nfill);
    free(g_uses); g_uses = NULL;
    convert_chara(ch, nch, obb, mf, &nchr, &skc);
    if (g_female) {  /* issue #19: the marker the settings menu reads (an import from before 0.7.6 has none: its help says to import again) */
        char fp[1400];
        snprintf(fp, sizeof fp, "%s/female-jobs.txt", g_out);
        char t[32];
        as_save(fp, t, (size_t)snprintf(t, sizeof t, "%d\n", g_female));
    }
    {
        char fp[1400];
        snprintf(fp, sizeof fp, "%s/converter.txt", g_out);
        char t[16];
        as_save(fp, t, (size_t)snprintf(t, sizeof t, "%d\n", PIX2010_CONVERTER));
    }
    convert_mon(ch, nch, obb, mf, &nmon, &skm);
    int njc = 0, njm = 0, namc = 0, nachr = 0;
    convert_jorsal(obb, mf, &njc, &njm);
    int nsi = 0;
    for (int mon = 0; g_sdir[0] && mon < 2; mon++)  /* our stand-ins for what is still open (B110: the sheets nobody has) */
        for (int id = 0; id < (mon ? MAX_ID : 256); id++)
            for (int k = 0; k < NKC; k++) {
                if (mon ? g_mon_done[id][k] : g_chr_done[id][k]) continue;
                char name[40]; int sw, sh; snprintf(name, sizeof name, "%s%d_%d", mon ? "mon" : "fldchr", id, k);
                uint8_t *sr = s_rgba(obb, name, "", &sw, &sh);
                if (sr && write_png(name, sw, sh, sr) == 0) {
                    manifest(mf, "file %s ffd-standin\n", name);
                    if (mon) g_mon_done[id][k] = 1; else g_chr_done[id][k] = 1;
                    nsi++;
                }
                free(sr);
            }
    if (nsi || g_notes) say("Our stand-ins (ffd-standin): %d sheets%s", nsi, g_notes ? " and the harp's notes" : "");
    convert_auto(obb, mf, &namc, &nachr);
    convert_auto_mon(obb, mf, &nauto);
    int nbtlbg = convert_btlbg(obb, mf);  /* owner 12-18: the i-mode battle backgrounds (Pixel mode phase 2) */
    btlbg_mark(g_out, nbtlbg);
    int nfe = convert_feimg(obb, ch, nch, mf);  /* 12-22 (B154): the airship's shadow, the world map's sky and clouds */
    feimg_mark(g_out, nfe);
    int nicon = convert_icons(obb, ch, nch, mf);  /* 12-22 (B156): item and status icons, damage digits, battle signs */
    int ncol = colours_pass(obb, mf);  /* owner 12-20: the Colours row's 1.2.0-colour copies */
    {   /* issue #18 (owner 12-20): the menu and save-list faces (fldchr<id>_<k>_1) from the pixel sheets just written, the colour copies too */
        char c120[1300];
        int np = pix2010_portraits(obb, g_out, mf);
        snprintf(c120, sizeof c120, "%s/c120", g_out);
        SDL_PathInfo pi;
        if (SDL_GetPathInfo(c120, &pi) && pi.type == SDL_PATHTYPE_DIRECTORY) pix2010_portraits(obb, c120, NULL);
        if (np) SDL_Log("pix2010: %d menu portraits made from the pixel sheets", np);
    }
    cov_t cov = {obb, mf, 0, 0, 0};
    map_walk(obb, coverage_map, &cov);
    nfull = cov.nfull; n95 = cov.n95; nmaps = cov.nmaps;
    g_cov95 = n95; g_covmaps = nmaps;
    pct_to(99);
    as_close(mf);
    for (int i = 0; i < nch; i++) chap_close(&ch[i]);
    free(ch);
    ffobb_close(obb);
    char mfin[1300];
    snprintf(mfin, sizeof mfin, "%s/manifest.txt", g_out);
    if (as_failed() || !SDL_RenamePath(mp, mfin)) { say(NO_WRITE); rm_dir_files(g_out); return 8; }
    /* the swap: the old pack aside first, the new one in, then the old one deleted; a failure puts the old pack back (never no pack) */
    if (as_swap(fin, rm_dir_files)) { say(NO_SWAP); rm_dir_files(g_out); return 9; }
    if (g_jdir[0]) say("From Jorsal1's pack (Reddit u/Jorsal1): %d character sheets, %d monsters, and tile chips in the sheets above", njc, njm);
    say("Final Fantasy Legends Pixel Assets (i-mode): %d tile sheets, %d character sheets, %d monsters; at half size from the HD Redrawn art: %d monsters and %d tile "
        "sheets (%d files, %.1f MB); %d of %d maps draw pixel art (95 %% or more of their tiles have it), %d of them in every tile", nmc, nchr, nmon, nauto, namc, g_nfiles,
        g_nbytes / 1048576.0, n95, nmaps, nfull);
    if (nfe) say("World map: %d of %d sky, cloud and shadow pictures%s", nfe, FEIMG_FILES, nfe < FEIMG_FILES ? " (the dark and dusk skies need a download of Chapter 3 or later)" : "");
    say(nicon == 2 ? "Icons, damage numbers and battle signs: added" : "Icons, damage numbers and battle signs: not added (they are in the .jar file of a download, next to its .sp)");
    say("Colours: %d pictures differ from the HD Redrawn colours (recoloured copies for Pixel Mode > Colours)", ncol);
    (void)skc; (void)skm;
    return 0;
}
/* what the player reads after a failed import, in the page and in Android's dialog: the title, *text = the line below */
/* ---- Colours (owner 12-20, B SETTINGS-B.md "Colours"): a recoloured copy in 1.2.0's colours of each picture whose colours differ ----
 * Per i-mode colour (one 2x2 block of the imported picture = one i-mode pixel): the opaque 1.2.0 pixels under it in coarse bins (top 3
 * bits of R, G, B); the biggest bin's mean is the counterpart. Differs: Lab a/b distance > 18. Guards: outlines (L < 15), weak match
 * (biggest bin < 25 % of the samples), a coloured trim inside white/grey (chroma > 25 vs < 10: the biggest coloured bin, chroma >= 10 and
 * >= 10 % of the samples, else none). A picture differs at >= 5 % of its opaque pixels; the copy: new a, b = the counterpart's, L halfway.
 * Map sheets: only the chips with i-mode art (the manifest's chips line). Skipped: 1.2.0-half monsters / sheets, other sizes, backgrounds */
typedef struct { uint32_t rgb; int n, pix, ix; uint32_t out; } pc_t;  /* ix: the colour's bins (dense, so the bins fit the colours found) */
/* Issue #22 (12-22): on characters and monsters small parts (an eye, a face, hair, a glove) do not lie exactly on the 1.2.0 picture's, so the most common
 * colour under them was the cap's, the hood's or the robe's. A colour the rules above would change now stays i-mode when
 * - the 1.2.0 picture has that colour too (at least 35 % of its share, within ab 18 and L 20) and fewer than 65 % of the samples agree on the new one, or
 * - it covers under 3 % and nothing speaks for it: no larger colour of its family (hue within 20 degrees, or both grey) changes the same way, and its own
 *   samples do not agree clearly (75 %, from 1 % on, with L within 30).
 * Monsters stand the same way in both games: 55 % is enough there. k_c22: the few seen by eye (0 change, 1 keep, 2 change with 1.2.0's own brightness, not halfway) */
typedef struct { int s, big, keep, bright; double li[3], lc[3], agree; } cand_t;
static const struct { const char *name; uint32_t rgb; int how; } k_c22[] = {
    {"fldchr32_6", 0x4b76d8, 0},                                                             /* Diana's Monk: the dress, as blue as her hair */
    {"fldchr49_6", 0xd8d001, 1}, {"fldchr49_6", 0xae8414, 1}, {"fldchr49_6", 0x6c520d, 1},   /* Magus: the hat's moon, where 1.2.0 has hair */
    {"fldchr49_7", 0xd8d001, 1}, {"fldchr49_7", 0xae8414, 1}, {"fldchr49_7", 0x6c520d, 1},
    {"fldchr61_1", 0xac2b3f, 1},                                                             /* the red drake (issue #31): the dark red of its body, in reach of 1.2.0's blue wings */
    {"fldchr72_1", 0x641e32, 2}};                                                            /* the White Mage in pink: a dark red robe in the i-mode game */
static int pc_find(pc_t *t, int cap, uint32_t rgb, int *nc) {
    uint32_t h = (rgb * 2654435761u) & (uint32_t)(cap - 1);
    while (t[h].n >= 0 && t[h].rgb != rgb) h = (h + 1) & (uint32_t)(cap - 1);
    if (t[h].n < 0) { if (*nc >= cap / 2) return -1; t[h].rgb = rgb; t[h].n = 0; t[h].pix = 0; t[h].out = rgb; t[h].ix = (*nc)++; }
    return (int)h;
}
/* sets cd[].keep. O the picture, R 1.2.0's (both w x h), tab its colours (cap entries) */
static int colours_small(const char *name, const uint8_t *O, const uint8_t *R, int w, int h, pc_t *tab, int cap, int nc, int opaque, cand_t *cd, int n) {
    const int mon = !strncmp(name, "mon", 3);
    const double agree = mon ? 0.55 : 0.65;
    int hcap = 64, hn = 0, *of = malloc((size_t)w * h * sizeof *of), *at = malloc((size_t)cap * sizeof *at);  /* of: a 1.2.0 pixel's colour; at: a colour's candidate */
    while (hcap < 2 * w * h) hcap *= 2;
    pc_t *ht = malloc((size_t)hcap * sizeof *ht);
    double (*hl)[3] = NULL;
    int ok = of && at && ht, ropaque = 0;
    if (ok) {
        for (int i = 0; i < hcap; i++) ht[i].n = -1;
        for (int i = 0; i < w * h; i++) {
            const uint8_t *c = R + (size_t)i * 4;
            of[i] = -1;
            if (c[3] < 128) continue;
            int s = pc_find(ht, hcap, (uint32_t)c[0] << 16 | c[1] << 8 | c[2], &hn);
            if (s < 0) { ok = 0; break; }
            ht[s].pix++; ropaque++;
            of[i] = ht[s].ix;
        }
        ok = ok && hn && (hl = malloc((size_t)hn * sizeof *hl)) != NULL;
    }
    if (ok) {
        for (int i = 0; i < hcap; i++) if (ht[i].n >= 0) { uint8_t c[3] = {(uint8_t)(ht[i].rgb >> 16), (uint8_t)(ht[i].rgb >> 8), (uint8_t)ht[i].rgb}; to_lab(c, hl[ht[i].ix]); }
        for (int i = 0; i < cap; i++) at[i] = -1;
        for (int k = 0; k < n; k++) at[cd[k].s] = k;
        for (int y = 0; y + 1 < h; y += 2)
            for (int x = 0; x + 1 < w; x += 2) {
                const uint8_t *o = O + ((size_t)y * w + x) * 4;
                int k = o[3] < 128 ? -1 : at[pc_find(tab, cap, (uint32_t)o[0] << 16 | o[1] << 8 | o[2], &nc)];
                for (int q = 0; k >= 0 && q < 4; q++) {
                    int r = of[(size_t)(y + q / 2) * w + x + q % 2];
                    if (r >= 0 && len2(hl[r][1] - cd[k].lc[1], hl[r][2] - cd[k].lc[2]) <= 18) cd[k].agree += 1;
                }
            }
        for (int k = 0; k < n; k++) {
            cand_t *c = &cd[k];
            long has = 0, own = 0;  /* pixels near this colour, there and here */
            c->agree /= tab[c->s].n;
            for (int i = 0; i < hcap; i++) if (ht[i].n >= 0) { const double *l = hl[ht[i].ix]; if (len2(l[1] - c->li[1], l[2] - c->li[2]) <= 18 && fabs(l[0] - c->li[0]) <= 20) has += ht[i].pix; }
            for (int i = 0; i < cap; i++) if (tab[i].n >= 0) {
                uint8_t v[3] = {(uint8_t)(tab[i].rgb >> 16), (uint8_t)(tab[i].rgb >> 8), (uint8_t)tab[i].rgb};
                double l[3];
                to_lab(v, l);
                if (len2(l[1] - c->li[1], l[2] - c->li[2]) <= 18 && fabs(l[0] - c->li[0]) <= 20) own += tab[i].pix;
            }
            c->keep = (double)has / ropaque >= 0.35 * own / opaque && c->agree < agree;
            c->big = !c->keep && tab[c->s].pix * 100L >= 3L * opaque;
        }
        for (int k = 0; k < n; k++) {
            cand_t *c = &cd[k];
            if (c->big) continue;
            const double cc = len2(c->li[1], c->li[2]);
            int go = !c->keep && (mon ? c->agree >= 0.55 : tab[c->s].pix * 100L >= opaque && c->agree >= 0.75 && fabs(c->li[0] - c->lc[0]) <= 30);
            for (int b = 0; b < n && !go; b++) {
                const cand_t *g = &cd[b];
                if (!g->big || len2(c->lc[1] - g->lc[1], c->lc[2] - g->lc[2]) > 25) continue;
                const double gc = len2(g->li[1], g->li[2]);
                if (cc < 15 && gc < 15) go = 1;
                else if (!c->keep && cc >= 15 && gc >= 15) go = c->li[1] * g->li[1] + c->li[2] * g->li[2] >= 0.93969262078590838 * cc * gc;  /* cos 20 degrees */
            }
            c->keep = !go;
        }
        for (int k = 0; k < n; k++) for (size_t q = 0; q < sizeof k_c22 / sizeof *k_c22; q++) if (tab[cd[k].s].rgb == k_c22[q].rgb && !strcmp(name, k_c22[q].name)) { cd[k].keep = k_c22[q].how == 1; cd[k].bright = k_c22[q].how == 2; }
    }
    free(of); free(at); free(ht); free(hl);
    return ok;
}
/* the colours of O (w x h) changed in place after R, 1.2.0's picture. 1 = at least 5 % of its pixels changed */
static int colours_px(const char *name, uint8_t *O, const uint8_t *R, int w, int h, const char *chips, int chip_auto, int *pct, int *nd) {
    int mc = !strncmp(name, "mc", 2);
    uint8_t mask[32];
    memset(mask, 0xff, sizeof mask);
    if (mc && chips && chips[0]) for (int q = 0; q < 32; q++) { unsigned v = 0; sscanf(chips + 2 * q, "%2x", &v); mask[q] = (uint8_t)v; }
    if (mc && chip_auto && w == 512 && h == 512) {  /* the player's sheet: a chip is theirs when >= 10 % of its pixels differ from 1.2.0's */
        memset(mask, 0, sizeof mask);
        for (int c = 0; c < 256; c++) {
            int nd_ = 0, cx = c % 16 * 32, cy = c / 16 * 32;
            for (int y = cy; y < cy + 32; y++)
                for (int x = cx; x < cx + 32; x++) {
                    const uint8_t *a = O + ((size_t)y * w + x) * 4, *b = R + ((size_t)y * w + x) * 4;
                    if ((a[3] >= 128) != (b[3] >= 128) || (a[3] >= 128 && abs(a[0] - b[0]) + abs(a[1] - b[1]) + abs(a[2] - b[2]) > 48)) nd_++;
                }
            if (nd_ * 10 >= 32 * 32) mask[c >> 3] |= (uint8_t)(1 << (c & 7));
        }
    }
    #define PC_IN(x, y) (!mc || (w == 512 && h == 512 && (mask[((y) / 32 * 16 + (x) / 32) >> 3] >> (((y) / 32 * 16 + (x) / 32) & 7) & 1)))
    enum { CAP = 8192 };
    pc_t *tab = malloc(CAP * sizeof *tab);
    uint32_t (*bins)[512][4] = NULL;  /* per colour found (pc_t.ix): count, sum R, G, B (8 KB each; mc28_1 has 2316 colours) */
    int nc = 0, opaque = 0, ok = tab != NULL;
    if (ok) for (int i = 0; i < CAP; i++) tab[i].n = -1;
    for (int y = 0; ok && y < h; y++)
        for (int x = 0; x < w; x++) {
            const uint8_t *o = O + ((size_t)y * w + x) * 4;
            if (o[3] < 128 || !PC_IN(x, y)) continue;
            int s = pc_find(tab, CAP, (uint32_t)o[0] << 16 | o[1] << 8 | o[2], &nc);
            if (s < 0) { ok = 0; break; }
            tab[s].pix++;
            opaque++;
        }
    if (ok && opaque) ok = (bins = calloc((size_t)nc, sizeof *bins)) != NULL;
    for (int y = 0; ok && opaque && y + 1 < h; y += 2)
        for (int x = 0; x + 1 < w; x += 2) {
            const uint8_t *o = O + ((size_t)y * w + x) * 4;
            if (o[3] < 128 || !PC_IN(x, y)) continue;
            int s = pc_find(tab, CAP, (uint32_t)o[0] << 16 | o[1] << 8 | o[2], &nc);
            for (int q = 0; s >= 0 && q < 4; q++) {
                const uint8_t *c = R + ((size_t)(y + q / 2) * w + x + q % 2) * 4;
                if (c[3] < 128) continue;
                uint32_t *b = bins[tab[s].ix][(c[0] >> 5) << 6 | (c[1] >> 5) << 3 | c[2] >> 5];
                b[0]++; b[1] += c[0]; b[2] += c[1]; b[3] += c[2];
                tab[s].n++;
            }
        }
    int ndiff = 0, diffpix = 0, ncd = 0;
    cand_t *cd = ok && opaque ? calloc((size_t)nc, sizeof *cd) : NULL;
    if (ok && opaque && !cd) ok = 0;
    for (int s = 0; ok && opaque && s < CAP; s++) {
        if (tab[s].n <= 0) continue;
        uint32_t (*B_)[4] = bins[tab[s].ix];
        uint8_t ic[3] = {(uint8_t)(tab[s].rgb >> 16), (uint8_t)(tab[s].rgb >> 8), (uint8_t)tab[s].rgb};
        double li[3], lc[3];
        to_lab(ic, li);
        if (li[0] < 15) continue;  /* outlines */
        int best = -1;
        for (int b = 0; b < 512; b++) if (B_[b][0] && (best < 0 || B_[b][0] > B_[best][0])) best = b;
        if (best < 0) continue;
        {   /* a weak match: the biggest bin < 25 % of the samples, unless >= 75 % lie within ab 18 of its mean (B143 hue cluster, owner 12-20:
             * a shade spread over neighbouring bins, the mc0_2 lava reds) */
            int weak = B_[best][0] * 4 < (uint32_t)tab[s].n;
            if (weak) {
                uint8_t cb[3];
                double lq[3], lb2[3];
                for (int k = 0; k < 3; k++) cb[k] = (uint8_t)(B_[best][k + 1] / B_[best][0]);
                to_lab(cb, lq);
                uint64_t cl = 0;
                for (int b = 0; b < 512; b++) {
                    uint32_t *v = B_[b];
                    if (!v[0]) continue;
                    uint8_t m[3] = {(uint8_t)(v[1] / v[0]), (uint8_t)(v[2] / v[0]), (uint8_t)(v[3] / v[0])};
                    to_lab(m, lb2);
                    if (len2(lb2[1] - lq[1], lb2[2] - lq[2]) <= 18) cl += v[0];
                }
                weak = cl * 4 < (uint64_t)tab[s].n * 3;
            }
            if (weak) continue;
        }
        uint8_t cc[3];
        for (int k = 0; k < 3; k++) cc[k] = (uint8_t)(B_[best][k + 1] / B_[best][0]);
        to_lab(cc, lc);
        if (len2(li[1], li[2]) > 25 && len2(lc[1], lc[2]) < 10) {  /* a coloured trim inside white / grey: the biggest coloured bin */
            int bc = -1;
            double lb[3];
            for (int b = 0; b < 512; b++) {
                uint32_t *v = B_[b];
                if (!v[0] || v[0] * 10 < (uint32_t)tab[s].n || (bc >= 0 && v[0] <= B_[bc][0])) continue;
                uint8_t m[3] = {(uint8_t)(v[1] / v[0]), (uint8_t)(v[2] / v[0]), (uint8_t)(v[3] / v[0])};
                to_lab(m, lb);
                if (len2(lb[1], lb[2]) >= 10) bc = b;
            }
            if (bc < 0) continue;
            for (int k = 0; k < 3; k++) cc[k] = (uint8_t)(B_[bc][k + 1] / B_[bc][0]);
            to_lab(cc, lc);
        }
        if (len2(li[1] - lc[1], li[2] - lc[2]) <= 18) continue;
        cand_t *c = &cd[ncd++];
        c->s = s;
        memcpy(c->li, li, sizeof li); memcpy(c->lc, lc, sizeof lc);
    }
    if (ok && ncd && !mc) ok = colours_small(name, O, R, w, h, tab, CAP, nc, opaque, cd, ncd);
    for (int k = 0; ok && k < ncd; k++) {
        if (cd[k].keep) continue;
        uint8_t nc3[3];
        from_lab(cd[k].bright ? cd[k].lc[0] : (cd[k].li[0] + cd[k].lc[0]) / 2, cd[k].lc[1], cd[k].lc[2], nc3);
        tab[cd[k].s].out = (uint32_t)nc3[0] << 16 | nc3[1] << 8 | nc3[2];
        ndiff++;
        diffpix += tab[cd[k].s].pix;
    }
    free(cd);
    int made = 0;
    if (ok && opaque && diffpix * 20 >= opaque) {  /* 5 % */
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                uint8_t *o = O + ((size_t)y * w + x) * 4;
                if (o[3] < 128 || !PC_IN(x, y)) continue;
                int s = pc_find(tab, CAP, (uint32_t)o[0] << 16 | o[1] << 8 | o[2], &nc);
                if (s >= 0) { o[0] = (uint8_t)(tab[s].out >> 16); o[1] = (uint8_t)(tab[s].out >> 8); o[2] = (uint8_t)tab[s].out; }
            }
        *pct = diffpix * 100 / opaque; *nd = ndiff; made = 1;
    }
    #undef PC_IN
    free(bins); free(tab);
    return made;
}
int pix2010_colours_px(const char *name, uint8_t *px, const uint8_t *hd, int w, int h) { int a, b; return colours_px(name, px, hd, w, h, NULL, 0, &a, &b); }
/* one picture: name = the 1.2.0 file's, src = the PNG to recolour, chips = a map sheet's chips to recolour (64 hex digits) or NULL (every
 * chip; with chip_auto, the chips whose pixels differ from 1.2.0's: the player's own art, owner 12-20), out = where the copy goes (NULL:
 * c120/<name> in the pack being made). 1 = a copy was written (*pct, *nd: its share of differing pixels, colours) */
static int colours_core(void *obb, const char *name, const char *p, const char *chips, int chip_auto, const char *out, int *pct, int *nd) {
    char dat[64];
    size_t len = 0;
    void *d = SDL_LoadFile(p, &len);
    int w = 0, h = 0, nn;
    uint8_t *O = d ? stbi_load_from_memory(d, (int)len, &w, &h, &nn, 4) : NULL;
    SDL_free(d);
    if (!O) return 0;
    icp_t t;
    snprintf(dat, sizeof dat, "%s.dat", name);
    if (icp_read(obb, dat, &t, 1) || t.tw != w || t.th != h) { if (t.rgba) free(t.rgba); stbi_image_free(O); return 0; }  /* another size: keep i-mode */
    const int made = colours_px(name, O, t.rgba, w, h, chips, chip_auto, pct, nd);
    char nm[64];
    snprintf(nm, sizeof nm, "c120/%s", name);
    const int put = made && (out ? !as_failed() && as_png(out, w, h, O) >= 0 : write_png(nm, w, h, O) == 0);
    free(t.rgba); stbi_image_free(O);
    return put;
}
static int colours_one(void *obb, const rec_t *r, SDL_IOStream *mf) {
    int mc = !strncmp(r->name, "mc", 2), chr = !strncmp(r->name, "fldchr", 6), mon = !strncmp(r->name, "mon", 3);
    if ((!mc && !chr && !mon) || !strcmp(r->src, "auto")) return 0;
    char p[1400];
    snprintf(p, sizeof p, "%s/%s.png", g_out, r->name);
    int pct = 0, nd = 0;
    if (!colours_core(obb, r->name, p, r->chips, 0, NULL, &pct, &nd)) return 0;
    manifest(mf, "colours %s %d %d\n", r->name, pct, nd);
    return 1;
}
/* owner 12-20 (via ORCH): the player's own art recoloured too (the Complete pack), the same rules: map sheets, characters and monsters of the
 * 1.2.0 texture's size, a sheet's chips that are theirs; the menu faces are made after it from the recoloured sheets (pix2010_portraits).
 * art = <custom>/art, out = <custom>/c120 (made.txt: the count). Returns the pictures written */
static int g_ccol_seen;
static SDL_EnumerationResult SDLCALL ccol_cb(void *u, const char *dir, const char *name) {
    void **a = u;
    size_t n = strlen(name);
    if (n < 5 || n > 60 || strcmp(name + n - 4, ".png")) return SDL_ENUM_CONTINUE;
    char nm[64], src[1400], dst[1400];
    snprintf(nm, sizeof nm, "%.*s", (int)(n - 4), name);
    if (strncmp(nm, "mc", 2) && strncmp(nm, "mon", 3) && strncmp(nm, "fldchr", 6)) return SDL_ENUM_CONTINUE;
    if (!strncmp(nm, "fldchr", 6) && pixpack_cat_of(nm) == PXC_PORTRAIT) return SDL_ENUM_CONTINUE;  /* made from the recoloured sheets below */
    snprintf(src, sizeof src, "%s%s%s", dir, dir[0] && dir[strlen(dir) - 1] == '/' ? "" : "/", name);
    snprintf(dst, sizeof dst, "%s/%s", (const char *)a[1], name);
    int pct, nd;
    g_ccol_seen++;
    *(int *)a[2] += colours_core(a[0], nm, src, NULL, 1, dst, &pct, &nd);
    return SDL_ENUM_CONTINUE;
}
int pix2010_colours_art(void *obb, const char *art, const char *out) {
    int n = 0;
    void *a[3] = {obb, (void *)out, &n};
    SDL_CreateDirectory(out);
    g_ccol_seen = 0;
    SDL_EnumerateDirectory(art, ccol_cb, a);
    int np = n ? pix2010_portraits(obb, out, NULL) : 0;
    char p[1400];
    snprintf(p, sizeof p, "%s/made.txt", out);
    char l[80];
    as_save(p, l, (size_t)snprintf(l, sizeof l, "%d recoloured pictures\nrule %d\n", n + np, PIX2010_COLOURS));
    SDL_Log("custom: Colours: %d of %d pictures differ from the HD Redrawn colours (+ %d menu faces)", n, g_ccol_seen, np);
    return n + np;
}
static int colours_pass(void *obb, SDL_IOStream *mf) {
    char dir[1300];
    snprintf(dir, sizeof dir, "%s/c120", g_out);
    SDL_CreateDirectory(dir);
    int n = 0;
    for (int i = 0; i < g_nrec; i++) n += colours_one(obb, &g_rec[i], mf);
    snprintf(dir, sizeof dir, "%s/c120/made.txt", g_out);  /* the marker pixpack_colours_made reads */
    char l[80];
    as_save(dir, l, (size_t)snprintf(l, sizeof l, "%d recoloured pictures\nrule %d\n", n, PIX2010_COLOURS));
    free(g_rec); g_rec = NULL; g_nrec = g_caprec = 0;
    return n;
}

const char *pix2010_failed(int rc, const char **text) {
    *text = rc == 6 || rc == 5 ? "Choose the folder that holds your downloads." : rc == 3 ? "Import the game files first." : rc == 9 ? NO_SWAP : NO_WRITE;
    return rc == 6 || rc == 5 ? NO_FILES : rc == 3 ? "The game files are needed" : "The import did not work";
}

/* ---- the pages ---- */
void pix2010_page(bp_page_t *p, int which, const char *a, int rc) {
    char t[200];
    memset(p, 0, sizeof *p);
    p->nbtn = 2;
    if (which == PIXP_CHOOSE) {
        p->title = "Add Final Fantasy Legends Pixel Assets (i-mode)";
        bp_line(p, BP_BODY, "Choose the folder with your", NULL);
        bp_line(p, BP_BODY, "Final Fantasy Legends (i-mode) downloads.", NULL);
        p->btn[0] = "Choose folder"; p->btn[1] = p->esc = "Back";
    } else if (which == PIXP_FAILED) {
        p->btn[0] = "Choose another folder"; p->btn[1] = p->esc = "Back";
        const char *t2;
        p->title = pix2010_failed(rc, &t2);
        bp_line(p, BP_TEXT, t2, NULL);
        if (rc == 3) { p->btn[0] = p->esc; p->nbtn = 1; }
        else if (a) bp_line(p, BP_PATH, a, NULL);
    } else {
        p->title = "Pixel art is ready";
        snprintf(t, sizeof t, "%d,%03d of %d,%03d maps can use them.", g_cov95 / 1000, g_cov95 % 1000, g_covmaps / 1000, g_covmaps % 1000);
        if (g_cov95 < 1000) snprintf(t, sizeof t, "%d of %d,%03d maps can use them.", g_cov95, g_covmaps / 1000, g_covmaps % 1000);
        bp_line(p, BP_BODY, t, NULL);
        bp_line(p, BP_PAIR, "Pixel mode: ", "On");
        bp_line(p, BP_NOTE, which == PIXP_DONE && rc ? "You will see them from the next map on." : "You can change this in the settings (F1).", NULL);
        p->btn[0] = a; p->nbtn = 1;
    }
}
