/* Custom asset import, see custom_assets.h and docs/CUSTOM-ASSETS-PLAN.md (owner 12-18). Platform-neutral SDL3 + libc.
 * A pick is read as a handoff (Inventory.csv: its texture rows; Keep-originals.csv, selection Hold and Review/ keep the game's art) or as
 * plain PNGs named like the game's textures; plus one .ttf / .otf. Every picture is checked against the 1.2.0 texture it replaces (its
 * size from main.obb): the texture's size, half of it (written at 2x nearest) or the picture's own size (pixpack pads it). The result
 * goes to <data dir>/custom.new and replaces <data dir>/custom whole only when the import worked (artstore.h). */
#include "../runtime/win32.h"  /* Windows: setenv (nothing elsewhere) */
#include "custom_assets.h"
#include "artstore.h"  /* checked writes, the swap */
#include "datadir.h"
#include "pix2010.h"     /* pix2010_portraits */
#include "../runtime/edgeload.h"  /* ffobb_* */
#include "../runtime/font.h"      /* font_probe */
#include "../runtime/sha256.h"
#include "../runtime/runtime.h"   /* rt_log */
#include "../third_party/stb/stb_image.h"        /* declarations: the implementation is in jni.c */
#include "../third_party/stb/stb_image_write.h"  /* declarations: the implementation is in gl1.cpp */

#include <SDL3/SDL.h>
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char g_dir[1200];
static SDL_AtomicInt g_pct;
int custom_progress(void) { return SDL_GetAtomicInt(&g_pct); }
const char *custom_dir(void) {
    const char *r = datadir_root();
    snprintf(g_dir, sizeof g_dir, "%s/custom", r ? r : ".");
    return g_dir;
}
static int is_file(const char *p) { SDL_PathInfo pi; return SDL_GetPathInfo(p, &pi) && pi.type == SDL_PATHTYPE_FILE; }
static int is_dir(const char *p) { SDL_PathInfo pi; return SDL_GetPathInfo(p, &pi) && pi.type == SDL_PATHTYPE_DIRECTORY; }
int custom_ready(void) { char p[1300]; snprintf(p, sizeof p, "%s/import.txt", custom_dir()); return is_file(p); }

static SDL_EnumerationResult SDLCALL first_cb(void *u, const char *dir, const char *name) {
    char *out = u;
    if (name[0] != '.') { snprintf(out, 1300, "%s%s%s", dir, dir[0] && dir[strlen(dir) - 1] == '/' ? "" : "/", name); return SDL_ENUM_SUCCESS; }
    return SDL_ENUM_CONTINUE;
}
int custom_font_file(char *out, size_t n) {
    char d[1300], f[1300] = "";
    snprintf(d, sizeof d, "%s/fonts", custom_dir());
    if (!is_dir(d)) return 0;
    SDL_EnumerateDirectory(d, first_cb, f);
    if (!f[0] || !is_file(f)) return 0;
    snprintf(out, n, "%s", f);
    return 1;
}
/* owner 12-21 (Pixel lookup order): each picture of the player's art against the i-mode conversion of the same name, written to
 * custom/groups.txt ("<name> <group>") for pixpack.c:
 *   x  superseded: the old conversion of a picture the converter now draws right (k_old_conv): never shown
 *   m  the conversion's own pixels (byte copy or re-save): not needed, the conversion shows
 *   c  colours only (same shape): the player's colours, shown with Colours = HD Redrawn
 *   s  shape changed (a fix or redraw): shown with both Colours settings
 *   b  no conversion of that name (fills a blank): shown with both
 * A character sheet is also compared with the conversion as converters 1 and 2 (up to 0.7.6) cropped it (crop_as_v2): the same pixels = x, the
 * same shape = c. Without a conversion of that name nothing is superseded (their old copy is better than none).
 * Remade when missing, made by other rules (GROUPS_RULE), or older than the art or the conversion (a later import of either). */
static int old_conversion(const char *name, const char *hex);  /* (below, with its list) */
static long long mtime_of(const char *p) { SDL_PathInfo i; return SDL_GetPathInfo(p, &i) ? (long long)i.modify_time : -1; }
static uint8_t *png_rgba(const char *p, int *w, int *h, uint8_t **raw, size_t *rn) {
    size_t n = 0; uint8_t *d = SDL_LoadFile(p, &n), *px = NULL; int c;
    if (d) px = stbi_load_from_memory(d, (int)n, w, h, &c, 4);
    if (raw) { *raw = d; *rn = n; } else SDL_free(d);
    return px;
}
/* a pure recolour: every colour of a is always the same colour of b, and back */
static int recolour_only(const uint8_t *a, const uint8_t *b, size_t np) {
    size_t cap = 1024;
    while (cap < np * 2) cap *= 2;
    uint64_t *t = calloc(cap * 2, sizeof *t);  /* a -> b, then b -> a; a used slot has bit 63 */
    int ok = t != NULL;
    uint32_t lx = 0, ly = 0;  /* the last pair (runs of one colour) */
    for (size_t i = 0; ok && i < np; i++) {
        uint32_t c[2];
        memcpy(&c[0], a + i * 4, 4); memcpy(&c[1], b + i * 4, 4);
        c[0] &= 0xffffffu; c[1] &= 0xffffffu;  /* (every platform is little-endian) */
        if (i && c[0] == lx && c[1] == ly) continue;
        lx = c[0]; ly = c[1];
        for (int d = 0; d < 2 && ok; d++) {
            uint64_t *h = t + (d ? cap : 0), v = 1ull << 63 | (uint64_t)c[d] << 31 | (c[!d] & 0x7fffffffu);
            size_t k = (c[d] * 2654435761u) & (cap - 1);
            while (h[k] && (h[k] >> 31) != (v >> 31)) k = (k + 1) & (cap - 1);
            if (!h[k]) h[k] = v; else ok = h[k] == v;
        }
    }
    free(t);
    return ok;
}
/* 0 = another shape, 1 = the same shape (opaque pixels), 2 = the same pixels. A picture whose rows are all opaque or all clear (a sky; a
 * battle background, clear below row 440) has no outline to compare: there only a pure recolour is "the same shape" (12-22: 25 redrawn backgrounds of a pack counted as colour edits and never
 * showed with Colours = i-mode) */
static int same_art(const uint8_t *a, const uint8_t *b, int w, int h) {
    int same = 2, outline = 0;
    for (size_t i = 0, np = (size_t)w * h; i < np; i++) {
        const uint8_t *x = a + i * 4, *y = b + i * 4;
        if ((x[3] != 0) != (y[3] != 0)) return 0;
        if (x[3] && memcmp(x, y, 4)) same = 1;
        outline |= i % (size_t)w && (x[3] != 0) != (x[-1] != 0);  /* (the pixel left of it) */
    }
    return same == 1 && !outline && !recolour_only(a, b, (size_t)w * h) ? 0 : same;
}
/* B149 (12-22): converters 1 and 2 cut three 50 x 50 cells of the 5-column character sheets: the KO pose (cell 25: its first 16 of 24 px,
 * drawn 8 units further right) and the wave (cell 9: no hand left of the body; hand: that piece of it stood in cell 8). `now` cropped the
 * same way: what a set built from the old conversion holds. free() it; NULL = not such a sheet */
static uint8_t *crop_as_v2(const uint8_t *now, int w, int h, int hand) {
    if (w != 256 || h < 100) return NULL;
    uint8_t *o = malloc((size_t)w * h * 4);
    if (!o) return NULL;
    memcpy(o, now, (size_t)w * h * 4);
    for (int y = 0; y < 50; y++) {
        uint8_t *c8 = o + ((size_t)(50 + y) * w + 150) * 4, *c9 = c8 + 50 * 4;
        const uint8_t *n9 = now + ((size_t)(50 + y) * w + 200) * 4;
        if (hand) memcpy(c8 + 33 * 4, n9 + 1 * 4, 8 * 4);
        memset(c9, 0, 9 * 4);
        if (h < 300) continue;
        uint8_t *c25 = o + ((size_t)(250 + y) * w) * 4;
        const uint8_t *n25 = now + ((size_t)(250 + y) * w) * 4;
        memset(c25, 0, 50 * 4);
        memcpy(c25 + 9 * 4, n25 + 1 * 4, 32 * 4);
    }
    return o;
}
static char grp_of_art(const uint8_t *a, const uint8_t *now, int w, int h, int sheet) {  /* x, m, c or s (same size) */
    int k = same_art(a, now, w, h);
    if (k) return k == 2 ? 'm' : 'c';
    char g = 's';
    for (int hand = 0; sheet && hand < 2 && g != 'x'; hand++) {
        uint8_t *o = crop_as_v2(now, w, h, hand);
        k = o ? same_art(a, o, w, h) : 0;
        if (k) g = k == 2 ? 'x' : 'c';
        free(o);
    }
    return g;
}
/* a menu strip made by the import from a sheet of group sg: when the strip differs from the conversion's in one frame only (the cut KO pose),
 * it goes with its sheet */
static int one_frame_differs(const uint8_t *a, const uint8_t *b, int w, int h) {
    int x0 = w, x1 = -1;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        size_t i = ((size_t)y * w + x) * 4;
        if ((a[i + 3] != 0) != (b[i + 3] != 0)) { if (x < x0) x0 = x; if (x > x1) x1 = x; }
    }
    return x1 >= x0 && x1 - x0 < 50;
}
typedef struct { const char *art, *pix; SDL_IOStream *out; int n[5]; } grp_ctx_t;
static char grp_sheet(const char *art, const char *pix, const char *name) {  /* the group of a character sheet, for its strips; 0 = none */
    char pa[1400], pp[1400], g = 0;
    snprintf(pa, sizeof pa, "%s/%s.png", art, name);
    snprintf(pp, sizeof pp, "%s/%s.png", pix, name);
    uint8_t *ad = NULL; size_t an = 0; int aw = 0, ah = 0, pw = 0, ph = 0;
    uint8_t *a = png_rgba(pa, &aw, &ah, &ad, &an), *p = a ? png_rgba(pp, &pw, &ph, NULL, NULL) : NULL;
    if (p) {
        sha256_t sh; char hex[65];
        sha256_init(&sh); sha256_update(&sh, ad, an); sha256_hex(&sh, hex);
        g = old_conversion(name, hex) ? 'x' : aw == pw && ah == ph ? grp_of_art(a, p, aw, ah, 1) : 's';
    }
    if (a) stbi_image_free(a);
    if (p) stbi_image_free(p);
    SDL_free(ad);
    return g;
}
static SDL_EnumerationResult SDLCALL grp_cb(void *ud, const char *dir, const char *fn) {
    grp_ctx_t *g = ud;
    size_t L = strlen(fn);
    if (L < 5 || L > 60 || strcmp(fn + L - 4, ".png")) return SDL_ENUM_CONTINUE;
    char name[64], pa[1400], pp[1400];
    snprintf(name, sizeof name, "%.*s", (int)(L - 4), fn);
    snprintf(pa, sizeof pa, "%s/%s", g->art, fn);
    snprintf(pp, sizeof pp, "%s/%s", g->pix, fn);
    char grp = 'b';
    size_t an = 0, pn = 0;
    uint8_t *ad = NULL, *pd = NULL;
    int aw = 0, ah = 0, pw = 0, ph = 0;
    uint8_t *apx = png_rgba(pa, &aw, &ah, &ad, &an);
    /* 12-22 (B156): the two UI sheets are whole pages with the 1.2.0 windows and buttons in them: the player's own always shows, as before the
     * import made them (and a menu style's sheet replaces only a sheet that is theirs, pixpack_take) */
    if (g->pix[0] && is_file(pp) && strncmp(name, "sysimg", 6)) {
        uint8_t *ppx = png_rgba(pp, &pw, &ph, &pd, &pn);
        int sid, sk, sn = 0, st = 0;  /* a menu strip (fldchr<id>_<k>_1, made from the sheet by the import) */
        const int strip = sscanf(name, "fldchr%d_%d_1%n", &sid, &sk, &sn) == 2 && sn && name[sn] == 0;
        const int sheet = !strip && sscanf(name, "fldchr%d_%d%n", &sid, &sk, &st) == 2 && name[st] == 0;
        if (ad) { sha256_t sh; char hex[65]; sha256_init(&sh); sha256_update(&sh, ad, an); sha256_hex(&sh, hex); if (old_conversion(name, hex)) grp = 'x'; }
        if (grp == 'x') {}
        else if (an == pn && ad && pd && !memcmp(ad, pd, an)) grp = 'm';
        else if (!apx || !ppx || aw != pw || ah != ph) grp = 's';  /* (a picture of another size: theirs) */
        else grp = grp_of_art(apx, ppx, aw, ah, sheet);
        if (strip && grp != 'm' && grp != 'x') {
            char sname[40];
            snprintf(sname, sizeof sname, "fldchr%d_%d", sid, sk);
            char sg = grp_sheet(g->art, g->pix, sname);
            if (sg == 'x') grp = 'x';  /* of a superseded sheet: superseded too */
            else if (grp == 's' && (sg == 'c' || sg == 'm') && apx && ppx && aw == pw && ah == ph && one_frame_differs(apx, ppx, aw, ah)) grp = sg;
        }
        if (ppx) stbi_image_free(ppx);
    }
    if (apx) stbi_image_free(apx);
    SDL_free(ad); SDL_free(pd);
    (void)dir;
    char line[80];
    as_write(g->out, line, (size_t)snprintf(line, sizeof line, "%s %c\n", name, grp));
    g->n[grp == 'x' ? 0 : grp == 'm' ? 1 : grp == 'c' ? 2 : grp == 's' ? 3 : 4]++;
    if (grp == 'x') rt_log("custom: %s is an old i-mode conversion: superseded, the conversion shows\n", name);
    return SDL_ENUM_CONTINUE;
}
#define GROUPS_RULE "groups-rule 2\n"  /* the file's first line; another one (the rules changed): made again. (pixpack.c reads it as a name it never asks for) */
static int groups_rule_ok(const char *gp) {
    char l[sizeof GROUPS_RULE] = "";
    SDL_IOStream *io = SDL_IOFromFile(gp, "rb");
    if (io) { SDL_ReadIO(io, l, sizeof l - 1); SDL_CloseIO(io); }
    return !strcmp(l, GROUPS_RULE);
}
void custom_groups(int force) {
    char art[1300], gp[1300], tmp[1310], pm[1300];
    snprintf(art, sizeof art, "%s/art", custom_dir());
    snprintf(gp, sizeof gp, "%s/groups.txt", custom_dir());
    if (!is_dir(art)) return;
    const char *pix = pix2010_dir();
    snprintf(pm, sizeof pm, "%s/manifest.txt", pix ? pix : "");
    long long tg = mtime_of(gp), ta = mtime_of(art), tp = pix ? mtime_of(pm) : -1;
    if (!force && tg >= 0 && tg >= ta && tg >= tp && groups_rule_ok(gp)) return;
    snprintf(tmp, sizeof tmp, "%s.new", gp);
    as_begin();
    grp_ctx_t g = {art, pix && is_dir(pix) ? pix : "", as_open(tmp), {0}};
    if (!g.out) return;
    as_write(g.out, GROUPS_RULE, sizeof GROUPS_RULE - 1);
    SDL_EnumerateDirectory(art, grp_cb, &g);
    if (as_close(g.out) || as_failed() || !SDL_RenamePath(tmp, gp)) { SDL_RemovePath(tmp); return; }
    rt_log("custom: groups (vs the i-mode conversion): %d superseded, %d same as the conversion, %d colours, %d shape, %d fill blanks\n",
           g.n[0], g.n[1], g.n[2], g.n[3], g.n[4]);
}
void custom_env(void) {
    as_recover(custom_dir(), custom_rm_tree);  /* an import that was cut off between its two renames */
    as_tidy(custom_dir(), custom_rm_tree);
    custom_groups(0);
    char p[1300];
    snprintf(p, sizeof p, "%s/art", custom_dir());
    if (is_dir(p)) setenv("FFD_CUSTOM_DIR", p, 0);
    if (custom_font_file(p, sizeof p)) setenv("FFD_FONT_FILE", p, 0);
}

/* ---- our own folders: removed file by file (only below the data folder's custom*, never anything the player picked) ---- */
static int own_path(const char *p) {
    const char *r = datadir_root();
    size_t L = r ? strlen(r) : 0;
    return L && !strncmp(p, r, L) && (p[L] == '/' || p[L] == '\\') && !strncmp(p + L + 1, "custom", 6);
}
static SDL_EnumerationResult SDLCALL rm_cb(void *u, const char *dir, const char *name) {
    int *depth = u;
    char p[1400];
    snprintf(p, sizeof p, "%s%s%s", dir, dir[0] && dir[strlen(dir) - 1] == '/' ? "" : "/", name);
    if (!datadir_is_link(p) && is_dir(p)) { if (*depth < 16) { (*depth)++; SDL_EnumerateDirectory(p, rm_cb, depth); (*depth)--; } }
    SDL_RemovePath(p);  /* a link: the link itself (Fable B2) */
    return SDL_ENUM_CONTINUE;
}
static int rm_tree(const char *p) {
    if (!own_path(p)) return -1;
    if (datadir_is_link(p)) return SDL_RemovePath(p) ? 0 : -1;  /* the link, not what it points to (Fable B2) */
    if (!is_dir(p)) { if (is_file(p)) SDL_RemovePath(p); return 0; }
    int depth = 0;
    SDL_EnumerateDirectory(p, rm_cb, &depth);
    return SDL_RemovePath(p) ? 0 : -1;
}
static int g_art_gen;
void custom_art_changed(void) { g_art_gen++; }
int custom_art_gen(void) { return g_art_gen; }
int custom_remove(void) { return rm_tree(custom_dir()) == 0 && !is_dir(custom_dir()) ? 0 : -1; }

static void mkparents(const char *p) {
    char d[1400];
    snprintf(d, sizeof d, "%s", p);
    char *s = strrchr(d, '/');
    if (s) { *s = 0; SDL_CreateDirectory(d); }
}

/* ---- a .zip: every entry unpacked below <data dir>/custom.unzip (stored / deflate; names with .. or a drive / root refused) ---- */
static uint32_t rd16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t rd32le(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t crc32_of(const uint8_t *p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) { c ^= p[i]; for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1))); }
    return ~c;
}
static int safe_name(const char *n) {
    if (!n[0] || n[0] == '/' || n[0] == '\\' || strchr(n, ':') || strchr(n, '\\')) return 0;
    for (const char *q = n; *q; q++) if ((unsigned char)*q < 0x20) return 0;
    for (const char *q = n; (q = strstr(q, "..")); q += 2) if ((q == n || q[-1] == '/') && (q[2] == '/' || !q[2])) return 0;
    return 1;
}
static int unzip_all(const char *zip, const char *dest, char *err, size_t en) {
    FILE *f = fopen(zip, "rb");
    if (!f) { snprintf(err, en, "The .zip could not be opened."); return -1; }
    int rc = -1;
    uint8_t *tail = NULL, *cd = NULL;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    long tn = size < 65557 ? size : 65557, e = -1;
    if (size < 22 || !(tail = malloc((size_t)tn)) || fseek(f, size - tn, SEEK_SET) || fread(tail, 1, (size_t)tn, f) != (size_t)tn) goto bad;
    for (long i = tn - 22; i >= 0; i--) if (rd32le(tail + i) == 0x06054b50) { e = i; break; }
    if (e < 0) goto bad;
    uint32_t n = rd16(tail + e + 10), cds = rd32le(tail + e + 12), cdo = rd32le(tail + e + 16);
    if (n == 0xFFFF || cdo == 0xFFFFFFFFu || (int64_t)cdo + cds > size || n > 60000 || !(cd = malloc(cds ? cds : 1)) || fseek(f, (long)cdo, SEEK_SET) || fread(cd, 1, cds, f) != cds) goto bad;
    uint64_t total = 0;
    for (uint32_t i = 0, p = 0; i < n; i++) {
        if ((uint64_t)p + 46 > cds || rd32le(cd + p) != 0x02014b50) goto bad;
        uint32_t meth = rd16(cd + p + 10), crc = rd32le(cd + p + 16), cs = rd32le(cd + p + 20), us = rd32le(cd + p + 24), off = rd32le(cd + p + 42);
        uint32_t nl = rd16(cd + p + 28), step = 46 + nl + rd16(cd + p + 30) + rd16(cd + p + 32);
        if ((uint64_t)p + step > cds) goto bad;
        char name[512];
        snprintf(name, sizeof name, "%.*s", (int)(nl < sizeof name - 1 ? nl : sizeof name - 1), (const char *)cd + p + 46);
        p += step;
        if (nl == 0 || name[strlen(name) - 1] == '/') continue;  /* a folder entry */
        if (!safe_name(name) || us > (64u << 20) || cs > (64u << 20) || (total += us) > (3ull << 30)) { snprintf(err, en, "The .zip has an entry this game does not unpack: %.200s", name); goto out; }
        uint8_t lh[30];
        if ((int64_t)off + 30 > size || fseek(f, (long)off, SEEK_SET) || fread(lh, 1, 30, f) != 30 || rd32le(lh) != 0x04034b50) goto bad;
        if (fseek(f, (long)off + 30 + (long)rd16(lh + 26) + (long)rd16(lh + 28), SEEK_SET)) goto bad;
        uint8_t *cb = malloc(cs ? cs : 1), *ub = malloc(us ? us : 1);
        int ok = cb && ub && fread(cb, 1, cs, f) == cs;
        if (ok && meth == 0) ok = cs == us && (memcpy(ub, cb, us), 1);
        else if (ok && meth == 8) ok = us == 0 || stbi_zlib_decode_noheader_buffer((char *)ub, (int)us, (const char *)cb, (int)cs) == (int)us;
        else ok = 0;
        ok = ok && crc32_of(ub, us) == crc;
        char out[1400];
        snprintf(out, sizeof out, "%s/%s", dest, name);
        if (ok) { mkparents(out); ok = as_save(out, ub, us) == 0; }
        free(cb); free(ub);
        if (as_failed()) { snprintf(err, en, "%s", AS_NO_WRITE); goto out; }
        if (!ok) { snprintf(err, en, "A file in the .zip could not be unpacked (damaged or unsupported): %.200s", name); goto out; }
        SDL_SetAtomicInt(&g_pct, (int)(20 * (i + 1) / n));
    }
    rc = 0;
    goto out;
bad:
    snprintf(err, en, "The .zip could not be read (damaged, or not a .zip).");
out:
    free(tail); free(cd);
    fclose(f);
    return rc;
}

/* ---- the files of a folder (relative paths, '/' between parts) ---- */
typedef struct { char **p; int n, cap; size_t base; } flist_t;
static SDL_EnumerationResult SDLCALL list_cb(void *u, const char *dir, const char *name) {
    flist_t *l = u;
    char p[1400];
    if (name[0] == '.' || !strcmp(name, "__MACOSX")) return SDL_ENUM_CONTINUE;
    snprintf(p, sizeof p, "%s%s%s", dir, dir[0] && dir[strlen(dir) - 1] == '/' ? "" : "/", name);
    if (is_dir(p)) {
        int depth = 0;
        for (const char *q = p + l->base; *q; q++) depth += *q == '/';
        if (depth < 12) SDL_EnumerateDirectory(p, list_cb, l);
    } else if (l->n < 60000) {
        if (l->n == l->cap) { l->cap = l->cap ? l->cap * 2 : 4096; char **np = realloc(l->p, (size_t)l->cap * sizeof *np); if (!np) return SDL_ENUM_FAILURE; l->p = np; }
        const char *rel = p + l->base;
        while (*rel == '/') rel++;
        l->p[l->n] = strdup(rel);
        if (l->p[l->n]) { for (char *q = l->p[l->n]; *q; q++) if (*q == '\\') *q = '/'; l->n++; }
    }
    return SDL_ENUM_CONTINUE;
}
static int cmp_str(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }
static void list_free(flist_t *l) { for (int i = 0; i < l->n; i++) free(l->p[i]); free(l->p); memset(l, 0, sizeof *l); }

/* ---- a small CSV reader (quoted fields, "" inside quotes, a UTF-8 BOM) ---- */
static int csv_fields(const char *line, char *buf, size_t bn, char **f, int max) {
    int n = 0;
    size_t o = 0;
    const char *r = line;
    while (n < max && o + 1 < bn) {
        f[n++] = buf + o;
        int q = *r == '"';
        if (q) r++;
        for (;;) {
            if (!*r || *r == '\n' || *r == '\r') { buf[o] = 0; return n; }
            if (q && *r == '"' && r[1] == '"') { if (o + 2 < bn) buf[o++] = '"'; r += 2; continue; }
            if (q && *r == '"') { q = 0; r++; continue; }
            if (!q && *r == ',') { buf[o++] = 0; r++; break; }
            if (o + 2 < bn) buf[o++] = *r;
            r++;
        }
    }
    if (o < bn) buf[o] = 0;
    return n;
}
static int col_of(char **f, int n, const char *name) { for (int i = 0; i < n; i++) if (!strcmp(f[i], name)) return i; return -1; }

/* ---- names ---- */
static int kind_of(const char *n) {
    if (!strncmp(n, "fldchr", 6)) return 0;
    if (!strncmp(n, "mon", 3)) return 1;
    if (!strncmp(n, "mc", 2)) return 2;
    if (!strncmp(n, "btlbg", 5)) return 3;
    if (!strncmp(n, "efcimg3_", 8)) return 5;
    if (!strncmp(n, "efcimg", 6)) return 4;
    return 6;
}
static const char *const k_kind[CUSTOM_KINDS] = {"field", "monsters", "maps", "battle backgrounds", "effects", "titles", "other"};
const char *custom_kind_name(int k) { return k >= 0 && k < CUSTOM_KINDS ? k_kind[k] : ""; }
static int kind_of_category(const char *c, const char *name) {
    static const char *const cat[CUSTOM_KINDS] = {"Field", "Monsters", "Maps", "Backgrounds", "Battle", "Titles", "Misc"};
    for (int i = 0; i < CUSTOM_KINDS; i++) if (c && !strcmp(c, cat[i])) return i;
    return kind_of(name);
}
static int good_name(const char *n) {
    size_t L = strlen(n);
    if (!L || L > 48) return 0;
    for (const char *q = n; *q; q++) if (!((*q >= 'a' && *q <= 'z') || (*q >= '0' && *q <= '9') || *q == '_')) return 0;
    return 1;
}
static void add_name(char *buf, size_t n, int *count, const char *name) {
    (*count)++;
    size_t L = strlen(buf);
    if (L + strlen(name) + 3 < n) snprintf(buf + L, n - L, "%s%s", L ? ", " : "", name);
}
static void stem_of(const char *rel, char *out, size_t n) {
    const char *b = strrchr(rel, '/');
    b = b ? b + 1 : rel;
    snprintf(out, n, "%s", b);
    char *dot = strrchr(out, '.');
    if (dot) *dot = 0;
}
static int ends_ci(const char *s, const char *ext) {
    size_t a = strlen(s), b = strlen(ext);
    if (a < b) return 0;
    for (size_t i = 0; i < b; i++) if (tolower((unsigned char)s[a - b + i]) != ext[i]) return 0;
    return 1;
}

/* ---- the 1.2.0 texture a name replaces: its size (ICP header, or an INP's PNG padded to powers of two) ---- */
static int tex_size(void *obb, const char *name, int *tw, int *th) {
    char fn[80];
    snprintf(fn, sizeof fn, "%s.dat", name);
    size_t len = 0;
    uint8_t *d = ffobb_read(obb, fn, &len);
    if (!d) return -1;
    int ok = 0;
    if (len > 12 && !memcmp(d, "ICP", 3)) { *tw = d[8] | d[9] << 8; *th = d[10] | d[11] << 8; ok = *tw > 0 && *th > 0 && *tw <= 4096 && *th <= 4096; }
    else if ((len > 4 && !memcmp(d, "INP", 3)) || (len > 8 && !memcmp(d, "\x89PNG", 4))) {  /* INP, or a plain PNG (v30: 19 indexed effect sheets) */
        int w, h, nn, o = memcmp(d, "INP", 3) ? 0 : 4;
        if (stbi_info_from_memory(d + o, (int)(len - (size_t)o), &w, &h, &nn) && w > 0 && h > 0 && w <= 4096 && h <= 4096) {
            for (*tw = 1; *tw < w; ) *tw *= 2;
            for (*th = 1; *th < h; ) *th *= 2;
            ok = 1;
        }
    }
    free(d);
    return ok ? 0 : -1;
}

typedef struct { char **name; int n, cap; } nset_t;
static int nset_has(nset_t *s, const char *n) { for (int i = 0; i < s->n; i++) if (!strcmp(s->name[i], n)) return 1; return 0; }
static void nset_add(nset_t *s, const char *n) {
    if (s->n == s->cap) { s->cap = s->cap ? s->cap * 2 : 1024; char **p = realloc(s->name, (size_t)s->cap * sizeof *p); if (!p) return; s->name = p; }
    if ((s->name[s->n] = strdup(n))) s->n++;
}
static void nset_free(nset_t *s) { for (int i = 0; i < s->n; i++) free(s->name[i]); free(s->name); memset(s, 0, sizeof *s); }

/* one picture: checked and written to out/art/<name>.png; returns the kind used, or -1 (counted in the report) */
static int take_picture_as(void *obb, const char *path, const char *name, const char *as, const char *sha, const char *out, custom_report_t *r, nset_t *done);
static int take_picture(void *obb, const char *path, const char *name, const char *sha, int kind, const char *out, custom_report_t *r, nset_t *done) {
    int k = take_picture_as(obb, path, name, NULL, sha, out, r, done);
    if (k >= 0) { r->n[kind]++; r->total++; }
    return k >= 0 ? kind : -1;
}
/* v0.7.6 (issue #19 + the owner's matrix, W 12-21): pictures exactly as the i-mode converter up to 0.7.5 made them, where today's converter
 * draws them differently (women's Warrior / Monk / Thief bodies, Ranger colours, a stray 2010 frame in cells 1.2.0 leaves empty). A set that
 * ships one of these byte for byte (a pack built from the old conversion) is "superseded" (custom_groups, below): the fixed conversion shows.
 * Name AND SHA-256 must match, so a player's own edit of the same picture always counts as theirs. */
static const struct { const char *name, *sha; } k_old_conv[] = {
    {"fldchr115_0", "14d236683e8c7fd10d18fd06e7a63e360ab9308b6e965ba06d26d1cf03461025"},
    {"fldchr116_0", "3aa3f2620c367b8100a1560e634251d7d70af20feddecea24626ca96eea2beb8"},
    {"fldchr118_0", "718826310a855277ddd8004dfc13b961c8f85adcc67d290e523486f5b585726e"},
    {"fldchr120_0", "cc9f981d62a7a8a635ec81869798efd520530142830fb4bdc50a3490fad11665"},
    {"fldchr12_0", "d6632efc9c0f0da20fdb78b1e3db14e5a29645bc6e97d0bd123ce02bbe79c722"},
    {"fldchr12_1", "e9bb11cb85a1c52eb6a25cae09019da2f602627aa915684a1a46f2d73c8b8092"},
    {"fldchr12_2", "e9bb11cb85a1c52eb6a25cae09019da2f602627aa915684a1a46f2d73c8b8092"},
    {"fldchr13_0", "d973d54074745f9f21b1d9f475e5a8be6d81dee1f1254e9d9f4749d939788ec0"},
    {"fldchr14_0", "7484af856c6defdf666738566f710f496f96e050c2d90940bc2d274a04b7d4f0"},
    {"fldchr153_0", "e97bbeb7326b09e1b64bf80c035f1433715b8cec10e03b7e96d235a87c47d03c"},
    {"fldchr15_0", "679f90d0416874e3e39b7bbd51aa3fd2095e74208067508f279d4f6cbf3f2e20"},
    {"fldchr16_0", "e2a7a5f1dbdb322d1e442c700f0421a39399163fcde6104795ff9d54a5cee9bd"},
    {"fldchr17_0", "9625ff46781e8ff89ded2e917a388c59df2bf12fbeddd036a0ee5c602d65eedc"},
    {"fldchr18_0", "a62a89bd7b9010ded514f219f811a82c0bdc8069d45f9e5a417cd783c839c124"},
    {"fldchr19_0", "ca0eb2970ffb600e622259cc85bef6088acb86ec35e704aa838e0109ecfd35d9"},
    {"fldchr1_0", "b580a5fa14c0bc6f3a5a5736a998442f57a62148150b6c0b20135295ce274aab"},
    {"fldchr20_0", "446532364b69eddc166054798cebf7d66cc42ed549eb27eada38c67bdc1e70ec"},
    {"fldchr21_0", "63a0def4d1022df61e9f49084d617abf1f22b1f0c00ab4a0bb08aeb782d4250e"},
    {"fldchr22_0", "1118320318b733a381757df0a9d79a01a5ab291d139329f131b94328f631baba"},
    {"fldchr23_0", "e0521390823b0d815e252da340986e48a3062cda34369e1d5c332694dffb8eb6"},
    {"fldchr24_0", "b465a1bca8b34dd1302f2f5f2219a87166b604f62a981ea94d39af551e0ed07f"},
    {"fldchr25_0", "364a7ba6790079e96c1b0e8f4954c4cdc847ae9dd2a5c41836a8ea7f7664b5db"},
    {"fldchr25_1", "df3fabdf180486d62c5f2095977ff768fc87317a4c87a68a1fd8e957c48d6a6a"},
    {"fldchr28_0", "1f0eaefdf6ec1084f7c97326b5c1e84cc302c647cf00cd7c46123e9602515f19"},
    {"fldchr29_0", "4e19484ca2e423774f978350df15e0ee539071a55f757aa7e88e175c7ce9cfdc"},
    {"fldchr30_3", "30d5ca6eafaa60d1408c0b2432defab4b627ce742e8ba6e3abcb933e6dc7cc18"},
    {"fldchr30_5", "5e259f6ca2805d4e3349ae554bf7f72cf633eebb75c1a7aa78318f603d6d539a"},
    {"fldchr30_6", "d5bc7cc16ce9aa19ba7e7b92ed7882609f1876ca084419a74354ee89538afbe0"},
    {"fldchr32_3", "33bb9e8bb8a914112b3613618748e2e9dd354ad51098c698c0f005773b003931"},
    {"fldchr32_5", "dc81ddde7ac567fbf557a8fa2fcc147b32bb21bc5cfcbab5bea39b0c45593731"},
    {"fldchr32_6", "a02d87e3042f3d5ccc8583b9a5c194f0a83689b47881734bfc160666a83b7534"},
    {"fldchr34_3", "073188ac9d6d6e9b7713843c3fb2d9a4d3a010469c70147681f812596e46089e"},
    {"fldchr34_5", "64274e03c65f7106ba845df596a9696a0a2395573cea4fc8884df4554eadc3fc"},
    {"fldchr34_6", "e9a23ba51a562f8644169902a0b832f534eb2269c4f96ae9eae910d6e352abac"},
    {"fldchr3_0", "3abdac8bd6da32ae9f5e10f220c5949a35ac5c0ade34ebdfe66119586ef7893b"},
    {"fldchr41_5", "2fb90a10b493d3eaa3358fc16f161c4a1efd13c0b7d86cb61a4bdae285653d78"},
    {"fldchr41_6", "2fb90a10b493d3eaa3358fc16f161c4a1efd13c0b7d86cb61a4bdae285653d78"},
    {"fldchr54_0", "e8a53a4dbd812759308b133b2c1ad2b7c9431639d3ee3d1897e3355fff6b175f"},
    {"fldchr54_1", "2299d63eeef00d56098a5443fdee5cdacbb6d8a75c1db3ab093399ccdf8a1db3"},
    {"fldchr54_2", "4492606e6752286ef5e788193eb9ae5657ed75f56d5692926f77b4e88f02645b"},
    {"fldchr54_3", "137c8536e73863f4b36259a81473d1be0b899374aee1d1020dedfd0e97f49bb5"},
    {"fldchr57_0", "78f71289328540d1a211529efb191a715d605b5d22275bce3d5a34f845562ce0"},
    {"fldchr57_1", "e575dac5b9d1f8bb7460f5b97b85788bd85cdd9078daec58dc30e517825299f4"},
    {"fldchr57_2", "1f9d2f5537afcd0af2145f3e2102011a51e56f5aacab6d3c3232348f5e730b74"},
    {"fldchr57_3", "8c9b3b1565619677d290c915a82465aec73af2851a70c31c23bf95de74e7b824"},
    {"fldchr57_4", "4c1177989be7f868bb2d4a7ef274315eec8f35737afce6430412c30f788936c9"},
    {"fldchr57_5", "a5b50639dda6b88de9daf5430c49167805ac67fe8d4b95ced481888df470a507"},
    {"fldchr58_0", "81f923cecbc150bbb0fbc3eda8a0c5068f3e0ceaa135d48d58f1563e666f001e"},
    {"fldchr66_0", "67d3b4e141fffb4030b9e4bf9db6a35486ae8016b5aeabd2e89f292519775699"},
    {"fldchr68_0", "8bc318644966ee61e9c70d12f79326896d1ec88226c623294863c74f8315da37"},
    {"fldchr75_0", "81012102d330f3ff1fc4d37b716028680f17958c81ba7ec7099e729f67ac886a"},
    {"fldchr75_1", "cef0795fb721d2090c0e833c7026a3d4fc9dbf72fb243264c516d487de0ec9fe"},
    {"fldchr75_2", "3e781cb9ddc5e45bd7a7c7d3dc24d795ebf3f77862a999baaeb4d2a4a3fff360"},
    {"fldchr75_3", "3dbc658287fb914de9bea044b73a6cff91372297d312479c6aa60529677c7e95"},
    {"fldchr78_0", "34e19bbaaa66c9d731a774301a05427ed36fc70cdc25b0fd70aa6c94e2d8027d"},
    {"fldchr79_0", "73a7c43783857d156e97a3561f3dbdd73e0b590126df3f027032ea97ccf50a2a"},
    {"fldchr95_0", "82d1e7b2075d65cfe8a3e63624c659425814714202fa2e70989fdd0e949645f9"},
    {"fldchr95_1", "e5bcd0ba965662ee6766ea30ca8fb8e3b3c59d1cd1cc73b8e41b2ed8f6c85107"},
    {"fldchr95_2", "5c71eb758c254fce6e47608c7c2ec70be988fa3042b3e724e08e338c600343a9"},
    {"fldchr95_3", "940b822fd0eb6a5b51384c67f602431732476d1652d79ffb12bcf7e89e6ce923"},
    {"fldchr95_4", "4835d7e83382eb4c3668212ccf44865d3948c6eae02d8c9861e3d90c62c08e39"},
};
static int old_conversion(const char *name, const char *hex) {
    for (size_t i = 0; i < sizeof k_old_conv / sizeof k_old_conv[0]; i++) if (!strcmp(k_old_conv[i].name, name) && !strcmp(k_old_conv[i].sha, hex)) return 1;
    return 0;
}
/* as: the output name below out/art ("../variants/..." for a variant), NULL = name; returns 0 when written (the caller counts it) */
static int take_picture_as(void *obb, const char *path, const char *name, const char *as, const char *sha, const char *out, custom_report_t *r, nset_t *done) {
    const int kind = 2;
    if (as_failed()) return -1;  /* the disk is full: the import ends without a swap */
    if (nset_has(done, name)) return -1;  /* the first of two files with one name */
    int tw, th;
    if (!good_name(name) || tex_size(obb, name, &tw, &th)) { add_name(r->unknown, sizeof r->unknown, &r->nunknown, name); return -1; }
    size_t len = 0;
    uint8_t *d = SDL_LoadFile(path, &len);
    int iw, ih, nn;
    if (!d) { add_name(r->missing, sizeof r->missing, &r->nmissing, name); return -1; }  /* owner 12-19: listed, but not in the folder (a partial set) */
    if ( !stbi_info_from_memory(d, (int)len, &iw, &ih, &nn)) { SDL_free(d); add_name(r->damaged, sizeof r->damaged, &r->ndamaged, name); return -1; }
    {
        sha256_t s; char hex[65];
        sha256_init(&s); sha256_update(&s, d, len); sha256_hex(&s, hex);
        if (sha && strlen(sha) == 64) {
            int same = 1;
            for (int i = 0; i < 64; i++) same &= tolower((unsigned char)sha[i]) == hex[i];
            if (!same) { SDL_free(d); add_name(r->damaged, sizeof r->damaged, &r->ndamaged, name); return -1; }
        }
    }
    char dst[1400];
    snprintf(dst, sizeof dst, "%s/art/%s.png", out, as ? as : name);
    int ok = -1;
    if ((iw == tw && ih == th) || (iw <= tw && ih <= th && iw * 2 > tw && ih * 2 > th)) ok = as_save(dst, d, len);  /* as is / padded by pixpack */
    else if ((iw * 2 == tw && ih * 2 == th) || (iw * 2 <= tw && ih * 2 <= th && iw * 4 > tw && ih * 4 > th)) {
        /* half size (the i-mode style), of the texture or of the picture inside it: 2x nearest (pixpack pads the second) */
        const int bw = iw * 2, bh = ih * 2;
        uint8_t *px = stbi_load_from_memory(d, (int)len, &iw, &ih, &nn, 4), *big = px ? malloc((size_t)bw * bh * 4) : NULL;
        for (int y = 0; big && y < bh; y++)
            for (int x = 0; x < bw; x++) memcpy(big + ((size_t)y * bw + x) * 4, px + ((size_t)(y / 2) * iw + x / 2) * 4, 4);
        if (big) ok = as_png(dst, bw, bh, big) < 0 ? -1 : 0;
        free(big);
        if (px) stbi_image_free(px);
    } else { SDL_free(d); add_name(r->size, sizeof r->size, &r->nsize, name); return -1; }
    SDL_free(d);
    if (as_failed()) return -1;
    if (ok) { add_name(r->damaged, sizeof r->damaged, &r->ndamaged, name); return -1; }
    nset_add(done, name);
    (void)kind;
    return 0;
}

int custom_unzip(const char *zip, const char *dest, char *err, size_t en) { as_begin(); return unzip_all(zip, dest, err, en); }  /* pixassets.c */
void custom_rm_tree(const char *p) { rm_tree(p); }
static int fail(custom_report_t *r, const char *msg) { snprintf(r->error, sizeof r->error, "%s", msg); rt_log("custom: %s\n", msg); return -1; }

int custom_import(const char *pick, custom_report_t *r) {
    memset(r, 0, sizeof *r);
    SDL_SetAtomicInt(&g_pct, 0);
    if (!pick || !*pick) return fail(r, "Nothing was chosen.");
    if (datadir_open() != 0) return fail(r, "The data folder could not be opened.");
    if (!datadir_ready(FFD_V120)) return fail(r, "Import the 1.2.0 game files first: the import checks each picture against them.");
    const char *root = datadir_root();
    char src[1300], unz[1300], tmp[1300], err[300] = "";
    snprintf(unz, sizeof unz, "%s/custom.unzip", root);
    snprintf(tmp, sizeof tmp, "%s/custom.new", root);
    rm_tree(unz); rm_tree(tmp);
    as_begin();
    if (ends_ci(pick, ".zip") && is_file(pick)) {
        if (unzip_all(pick, unz, err, sizeof err)) { rm_tree(unz); return fail(r, err); }
        snprintf(src, sizeof src, "%s", unz);
    } else if (is_dir(pick)) snprintf(src, sizeof src, "%s", pick);
    else {  /* a file inside the folder: its folder */
        snprintf(src, sizeof src, "%s", pick);
        char *s = strrchr(src, '/'), *b = strrchr(src, '\\');
        if (b > s) s = b;
        if (s) *s = 0;
        if (!is_dir(src)) return fail(r, "The chosen folder could not be read.");
    }
    flist_t fl = {0};
    fl.base = strlen(src);
    SDL_EnumerateDirectory(src, list_cb, &fl);
    qsort(fl.p, (size_t)fl.n, sizeof *fl.p, cmp_str);
    ffd_paths_t pth;
    datadir_paths(FFD_V120, &pth);
    void *obb = ffobb_open(pth.obb);
    if (!obb) { list_free(&fl); rm_tree(unz); return fail(r, "The 1.2.0 game files could not be read."); }
    char p[1400];
    snprintf(p, sizeof p, "%s/art", tmp);
    SDL_CreateDirectory(p);
    nset_t done = {0}, keep = {0};
    /* a handoff: the shallowest Inventory.csv */
    const char *inv = NULL;
    int invd = 99;
    for (int i = 0; i < fl.n; i++) {
        const char *b = strrchr(fl.p[i], '/');
        if (strcmp(b ? b + 1 : fl.p[i], "Inventory.csv")) continue;
        int d = 0;
        for (const char *q = fl.p[i]; *q; q++) d += *q == '/';
        if (d < invd && d <= 2) { invd = d; inv = fl.p[i]; }
    }
    char base[1300];
    if (inv) {
        snprintf(base, sizeof base, "%s/%.*s", src, (int)(strrchr(inv, '/') ? strrchr(inv, '/') - inv : 0), inv);
        if (!strrchr(inv, '/')) snprintf(base, sizeof base, "%s", src);
        char kp[1400];
        snprintf(kp, sizeof kp, "%s/Keep-originals.csv", base);
        size_t kl = 0;
        char *kt = SDL_LoadFile(kp, &kl);
        int fcol = -1;
        for (char *line = kt, *nx; line && *line; line = nx) {
            nx = strchr(line, '\n'); if (nx) *nx++ = 0; else nx = line + strlen(line);
            if (!strncmp(line, "\xef\xbb\xbf", 3)) line += 3;
            static char fb[4096]; char *f[32]; int n = csv_fields(line, fb, sizeof fb, f, 32);
            if (fcol < 0) { fcol = col_of(f, n, "file"); continue; }
            if (fcol < n) { char nm[96]; stem_of(f[fcol], nm, sizeof nm); if (nm[0]) { nset_add(&keep, nm); add_name(r->kept, sizeof r->kept, &r->nkept, nm); } }
        }
        SDL_free(kt);
        snprintf(kp, sizeof kp, "%s/%s", src, inv);
        char *it = SDL_LoadFile(kp, &kl);
        int cf = -1, cc = -1, cs = -1, ct = -1, ch = -1, rows = 0, row = 0;
        for (char *q = it; q && *q; q++) rows += *q == '\n';
        for (char *line = it, *nx; line && *line; line = nx) {
            nx = strchr(line, '\n'); if (nx) *nx++ = 0; else nx = line + strlen(line);
            if (!strncmp(line, "\xef\xbb\xbf", 3)) line += 3;
            static char fb2[8192]; char *f[40]; int n = csv_fields(line, fb2, sizeof fb2, f, 40);
            if (cf < 0) { cf = col_of(f, n, "file"); cc = col_of(f, n, "category"); cs = col_of(f, n, "selection"); ct = col_of(f, n, "texture"); ch = col_of(f, n, "texture_sha256"); continue; }
            if (cf < 0 || ct < 0 || cf >= n) continue;
            char nm[96];
            stem_of(f[cf], nm, sizeof nm);
            SDL_SetAtomicInt(&g_pct, 20 + 75 * ++row / (rows ? rows : 1));
            if (nset_has(&keep, nm)) continue;
            if ((cs >= 0 && cs < n && !strcmp(f[cs], "Hold")) || (ct < n && !strncmp(f[ct], "Review/", 7))) { add_name(r->held, sizeof r->held, &r->nheld, nm); continue; }
            if (ct >= n || !f[ct][0]) continue;
            if (strstr(f[ct], "..")) continue;
            snprintf(p, sizeof p, "%s/%s", base, f[ct]);
            take_picture(obb, p, nm, ch >= 0 && ch < n ? f[ch] : NULL, kind_of_category(cc >= 0 && cc < n ? f[cc] : NULL, nm), tmp, r, &done);
        }
        SDL_free(it);
        /* owner 12-18 (v30): Variants/<set>/Map-assignments.csv: scenario, map, slot_zero_based, sheet, texture, texture_sha256: a sheet's
         * own version on one map, to custom/variants/<scenario>_<map>_<slot>_<name>.png (pixpack picks it while that map loads) */
        for (int i = 0; i < fl.n; i++) {
            const char *b = strrchr(fl.p[i], '/');
            if (strcmp(b ? b + 1 : fl.p[i], "Map-assignments.csv") || strncmp(fl.p[i] + (inv && strrchr(inv, '/') ? (size_t)(strrchr(inv, '/') - inv) + 1 : 0), "Variants/", 9)) continue;
            snprintf(kp, sizeof kp, "%s/%s", src, fl.p[i]);
            char *vt = SDL_LoadFile(kp, &kl);
            int vs = -1, vm = -1, vk = -1, vn = -1, vx = -1, vh = -1;
            for (char *line = vt, *nx; line && *line; line = nx) {
                nx = strchr(line, '\n'); if (nx) *nx++ = 0; else nx = line + strlen(line);
                if (!strncmp(line, "\xef\xbb\xbf", 3)) line += 3;
                static char fb3[4096]; char *f[16]; int n = csv_fields(line, fb3, sizeof fb3, f, 16);
                if (vs < 0) { vs = col_of(f, n, "scenario"); vm = col_of(f, n, "map"); vk = col_of(f, n, "slot_zero_based"); vn = col_of(f, n, "sheet");
                              vx = col_of(f, n, "texture"); vh = col_of(f, n, "texture_sha256"); if (vs < 0) break; continue; }
                if (vs >= n || vm >= n || vk >= n || vn >= n || vx < 0 || vx >= n || strstr(f[vx], "..")) continue;
                char nm[96], vname[160];
                stem_of(f[vn], nm, sizeof nm);
                snprintf(vname, sizeof vname, "../variants/%d_%d_%d_%s", atoi(f[vs]), atoi(f[vm]), atoi(f[vk]), nm);
                snprintf(p, sizeof p, "%s/%s", base, f[vx]);
                char vd[1400];
                snprintf(vd, sizeof vd, "%s/variants", tmp);
                SDL_CreateDirectory(vd);
                nset_t once = {0};  /* the variant's own name set: it may share its sheet name with the default */
                if (take_picture_as(obb, p, nm, vname, vh >= 0 && vh < n ? f[vh] : NULL, tmp, r, &once) >= 0) r->nvariants++;
                nset_free(&once);
            }
            SDL_free(vt);
        }
        /* owner 12-19 (v30 Menu-styles): the two i-mode styles to custom/styles/<thin|thick>/: the i-mode UI sheet (sized as the game's
         * sysimg0_0, from Shared/i-mode/Stock-layout), Bands.csv (the window fill) and Frame.png (the frame tile). Original 1.2.0 = the art above */
        static const char *const sty[2][2] = {{"thin", "i-mode-thin"}, {"thick", "i-mode-thick"}};
        for (int k = 0; k < 2; k++) {
            char sd[1400], sv[160], q[1400];
            snprintf(p, sizeof p, "%s/Menu-styles/Shared/i-mode/Stock-layout/sysimg0_0.png", base);
            if (!SDL_GetPathInfo(p, NULL)) break;
            snprintf(sd, sizeof sd, "%s/styles", tmp); SDL_CreateDirectory(sd);
            snprintf(sd, sizeof sd, "%s/styles/%s", tmp, sty[k][0]); SDL_CreateDirectory(sd);
            snprintf(sv, sizeof sv, "../styles/%s/sysimg0_0", sty[k][0]);
            if (k == 1) {  /* thick: its 32 x 32 Frame.png pasted at (224, 224) of the sheet (pixpack_thick_rects points window skin 0x14 there) */
                size_t sl = 0, fl2 = 0;
                int iw, ih, fw, fh, nn;
                void *sd0 = SDL_LoadFile(p, &sl);
                snprintf(q, sizeof q, "%s/Menu-styles/%s/Frame.png", base, sty[k][1]);
                void *fd0 = SDL_LoadFile(q, &fl2);
                uint8_t *sp = sd0 ? stbi_load_from_memory(sd0, (int)sl, &iw, &ih, &nn, 4) : NULL, *fp = fd0 ? stbi_load_from_memory(fd0, (int)fl2, &fw, &fh, &nn, 4) : NULL;
                int pasted = 0;
                if (sp && fp && iw == 256 && ih == 256 && fw == 32 && fh == 32) {
                    for (int y = 0; y < 32; y++) memcpy(sp + ((size_t)(224 + y) * 256 + 224) * 4, fp + (size_t)y * 32 * 4, 32 * 4);
                    snprintf(q, sizeof q, "%s/styles/thick-src.png", tmp);
                    pasted = as_png(q, 256, 256, sp) >= 0;
                }
                if (sp) stbi_image_free(sp);
                if (fp) stbi_image_free(fp);
                SDL_free(sd0); SDL_free(fd0);
                if (!pasted) continue;
                snprintf(p, sizeof p, "%s", q);
            }
            nset_t once = {0};
            int ok = take_picture_as(obb, p, "sysimg0_0", sv, NULL, tmp, r, &once) >= 0;
            nset_free(&once);
            if (k == 1) remove(p);
            static const char *const extra[2] = {"Bands.csv", "Frame.png"};
            for (int e = 0; ok && e < 2; e++) {
                size_t len = 0;
                snprintf(q, sizeof q, "%s/Menu-styles/%s/%s", base, sty[k][1], extra[e]);
                void *d = SDL_LoadFile(q, &len);
                snprintf(q, sizeof q, "%s/%s", sd, extra[e]);
                if (!d || as_save(q, d, len) != 0) ok = 0;
                SDL_free(d);
            }
            if (ok) r->nstyles++;
        }
    } else {
        for (int i = 0; i < fl.n; i++) {
            SDL_SetAtomicInt(&g_pct, 20 + 75 * (i + 1) / fl.n);
            if (!ends_ci(fl.p[i], ".png") || !strncmp(fl.p[i], "Review/", 7) || strstr(fl.p[i], "/Review/")) continue;
            char nm[96];
            stem_of(fl.p[i], nm, sizeof nm);
            snprintf(p, sizeof p, "%s/%s", src, fl.p[i]);
            take_picture(obb, p, nm, NULL, kind_of(nm), tmp, r, &done);
        }
    }
    {   /* issue #18 (owner 12-20): the menu / save-list strips (fldchr<id>_<k>_1) from the set's character sheets, where it has none */
        char ad[1400];
        snprintf(ad, sizeof ad, "%s/art", tmp);
        int np = pix2010_portraits(obb, ad, NULL);
        if (np) rt_log("custom: %d menu portraits made from the character sheets\n", np);
        char cd[1400];  /* owner 12-20 (via ORCH): Pixel Mode > Colours for the player's art too (custom/c120) */
        snprintf(cd, sizeof cd, "%s/c120", tmp);
        pix2010_colours_art(obb, ad, cd);
    }
    ffobb_close(obb);
    /* the font: the first .ttf / .otf (by path) that reads, outside Review/ */
    for (int i = 0; i < fl.n; i++) {
        if (!(ends_ci(fl.p[i], ".ttf") || ends_ci(fl.p[i], ".otf")) || strstr(fl.p[i], "Review/")) continue;
        r->nfonts++;
        if (r->font[0]) continue;
        char fam[96]; int nc = 0;
        snprintf(p, sizeof p, "%s/%s", src, fl.p[i]);
        if (font_probe(p, fam, sizeof fam, &nc)) { char nm[96]; stem_of(fl.p[i], nm, sizeof nm); add_name(r->damaged, sizeof r->damaged, &r->ndamaged, nm); continue; }
        size_t len = 0;
        void *d = SDL_LoadFile(p, &len);
        const char *b = strrchr(fl.p[i], '/');
        char dst[1400], fd[1400];
        snprintf(fd, sizeof fd, "%s/fonts", tmp);
        SDL_CreateDirectory(fd);
        snprintf(dst, sizeof dst, "%s/%s", fd, b ? b + 1 : fl.p[i]);
        if (d && as_save(dst, d, len) == 0) { snprintf(r->font, sizeof r->font, "%s", fam[0] ? fam : (b ? b + 1 : fl.p[i])); r->font_chars = nc; }
        SDL_free(d);
    }
    list_free(&fl);
    nset_free(&done); nset_free(&keep);
    rm_tree(unz);
    if (!r->total && !r->font[0] && !as_failed()) { rm_tree(tmp); return fail(r, "No pictures or fonts this game uses were found there."); }
    /* the record: what was used and skipped (the summary shows the first names) */
    char rec[8192];
    int o = snprintf(rec, sizeof rec, "source %.1300s\npictures %d\nmap variants %d\nmenu styles %d\n", pick, r->total, r->nvariants, r->nstyles);
    for (int k = 0; k < CUSTOM_KINDS; k++) o += snprintf(rec + o, sizeof rec - (size_t)o, "  %s %d\n", k_kind[k], r->n[k]);
    o += snprintf(rec + o, sizeof rec - (size_t)o, "font %s (%d characters)\nkept %d: %s\nheld %d: %s\nunknown %d: %s\nsize %d: %s\ndamaged %d: %s\nmissing %d: %s\n",
                  r->font[0] ? r->font : "none", r->font_chars, r->nkept, r->kept, r->nheld, r->held, r->nunknown, r->unknown, r->nsize, r->size, r->ndamaged, r->damaged,
                  r->nmissing, r->missing);
    snprintf(p, sizeof p, "%s/import.txt", tmp);
    as_save(p, rec, (size_t)o);
    /* Fable B1 / B10: a write that failed anywhere above, or a swap that did not work, leaves the old set as it was */
    if (as_failed()) { rm_tree(tmp); return fail(r, AS_NO_WRITE); }
    if (as_swap(custom_dir(), custom_rm_tree)) { rm_tree(tmp); return fail(r, AS_NO_SWAP); }
    custom_groups(1);  /* owner 12-21: each picture against the i-mode conversion, in the log (the i-mode part of one import runs first) */
    SDL_SetAtomicInt(&g_pct, 100);
    rt_log("custom: imported %d pictures, font \"%s\"; skipped kept %d held %d unknown %d size %d damaged %d missing %d\n", r->total, r->font, r->nkept, r->nheld,
           r->nunknown, r->nsize, r->ndamaged, r->nmissing);
    return 0;
}
