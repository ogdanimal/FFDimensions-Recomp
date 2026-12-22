/* Pixel mode, engine side (docs/PIXEL-MODE-ENGINE.md, job W41): the player's converted 2010 art (host pix2010.c writes
 * <data dir>/pixel2010/<1.2.0 file name>.png in the 1.2.0 texture's size) replaces a texture at its upload. Both engines:
 *   1.2.0: enhance.c's entry hook on MtxTexture::LoadTextureFromICPFile (0x37eb1c, x1 = the file name) calls pixpack_tag; the
 *          glCompressedTexImage2D import (imports_gl.c) takes the tag only when the upload is inside that function (guest stack).
 *   1.1.3: hooks113.c runs LoadTextureFromICPFile (0x7b384, r1 = the name) as a nested call with the tag set (the LoadChipImage pattern).
 * gl1 then uploads the pack image instead (gl1_tex_pack_rgba): nearest filtering, never upscaled. Off (no folder set) = nothing changes. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pixpack.h"
#include "../third_party/stb/stb_image.h"

void rt_log(const char *fmt, ...);  /* each engine defines it */

static char g_dir[1100];
static int g_grp_checked;  /* custom/groups.txt read again (pixpack_take): after the setting or a refresh, when it changed */
static char g_cdir[1100];  /* owner 12-18: the player's custom art (<data dir>/custom/art, FFD_CUSTOM_DIR), looked up before g_dir */
static void load_manifest(void);
static char g_tag[64];
static int g_log = -1;

void pixpack_set(const char *dir) {
    int was = g_dir[0] && dir && !strcmp(g_dir, dir);
    if (dir && *dir) snprintf(g_dir, sizeof g_dir, "%s", dir);
    else g_dir[0] = 0;
    g_tag[0] = 0;
    if (g_dir[0] && !was) load_manifest();
}
int pixpack_on(void) { return g_dir[0] != 0 || g_cdir[0] != 0; }
/* settings: on = the folder the host found (FFD_PIXEL_DIR: <data dir>/pixel2010 once imported; both engines read it); the custom art
 * (FFD_CUSTOM_DIR, set by the host while Settings > Game > Custom assets is On) layers over it, also without an i-mode pack */
static int g_custom_on = 1;
static int g_refresh_want;  /* pixpack_refresh (below) */
/* owner 12-18 (v30 Variants): a map sheet with its own version on one map (custom/variants/<scenario>_<map>_<slot>_<name>.png). The engines
 * set the hint around FieldClass::LoadChipImage and force its reload when a variant is in or out (it skips a sheet already in the slot) */
static int g_vsc = -1, g_vmap = -1, g_vslot = -1;
void pixpack_chip_hint(int scenario, int map, int slot) { g_vsc = scenario; g_vmap = map; g_vslot = slot; }
static int g_variants = 1;  /* (pixpack_variants, below) */
static int variant_path(char *out, size_t n, const char *name) {
    if (!g_variants || !g_cdir[0] || g_vsc < 0 || strncmp(name, "mc", 2)) return 0;
    snprintf(out, n, "%s/../variants/%d_%d_%d_%s.png", g_cdir, g_vsc, g_vmap, g_vslot, name);
    FILE *f = fopen(out, "rb");
    if (f) fclose(f);
    return f != NULL;
}
/* owner 12-19 (v30 Menu-styles, "All of it, thick too"): 0 Original 1.2.0 (the game / custom sheet), 1 i-mode thin, 2 i-mode thick.
 * custom/styles/<thin|thick>/: sysimg0_0.png (the i-mode UI sheet: hand, arrows, page marker, frame cells), Bands.csv (the window fill),
 * Frame.png (thick: the 32 x 32 frame tile). Latched at the first UI sheet load (the sheet stays loaded): a change shows from the next start */
static int g_style_req, g_style = -1;
static uint32_t g_bands[8];  /* 0xRRGGBB00 */
static const char *style_dir(int st) { return st == 1 ? "thin" : st == 2 ? "thick" : NULL; }
static int g_style_refresh;  /* W 12-20: the style changed after it was latched: pixpack_refresh swaps the UI sheet's replacement */
static int g_src_pick[PXC_COUNT], g_refresh_all;  /* the art source per category (PXS_*); a file choice changed: rebuild every pixel version */
int pixpack_cat_has_imode(int cat) { return cat == PXC_TILES || cat == PXC_FIELDCHR || cat == PXC_BATTLECHR || cat == PXC_MON || cat == PXC_BTLBG || cat == PXC_PORTRAIT || cat == PXC_ICONS || cat == PXC_DIGITS; }  /* #18: portraits made from the sheets */
static int file_pick(int s) { return s == PXS_ORIG ? PXS_AUTO : s; }  /* 1.2.0 keeps the Auto file (hidden per draw), so switching back is instant */
void pixpack_source(int cat, int src) {
    if (cat <= 0 || cat >= PXC_COUNT) return;
    src = src == PXS_ORIG ? PXS_ORIG : PXS_AUTO;  /* owner 12-20: Pixel art or 1.2.0 (older i-mode / your art = Pixel art) */
    if (file_pick(src) != file_pick(g_src_pick[cat])) g_refresh_all = 1;
    g_src_pick[cat] = src;
}
int pixpack_cat_of(const char *n) {  /* B section 6 */
    if (!strncmp(n, "mc", 2)) return PXC_TILES;
    if (!strncmp(n, "feimg", 5)) return PXC_TILES;  /* owner 12-21 (v31, B): the field layers (shadows, world-map sky and clouds, voids) with the map */
    if (!strncmp(n, "fldchr", 6)) { size_t l = strlen(n); return l > 2 && !strcmp(n + l - 2, "_1") && strchr(n + 6, '_') != strrchr(n, '_') ? PXC_PORTRAIT : PXC_FIELDCHR; }
    if (!strncmp(n, "mon", 3)) return PXC_MON;
    if (!strncmp(n, "btlbg", 5)) return PXC_BTLBG;
    if (!strncmp(n, "efcimg3", 7)) return PXC_CARDS;
    if (!strncmp(n, "efcimg", 6)) return PXC_EFFECT;
    if (!strcmp(n, "sysimg0_0")) return PXC_ICONS;
    if (!strcmp(n, "sysimg1_0")) return PXC_DIGITS;
    return PXC_OTHER;
}
void pixpack_menu_style(int st) {
    st = st >= 0 && st <= 2 ? st : 0;
    if (st != g_style_req && g_style >= 0) g_style_refresh = 1;
    g_style_req = st;
}
int pixpack_menu_style_started(void) { return g_style; }
int pixpack_style_path(char *out, size_t n, const char *file) {  /* the started style's file (custom/styles/<s>/<file>); 0 = none */
    const char *d = style_dir(g_style);
    if (!d || !g_cdir[0]) return 0;
    snprintf(out, n, "%s/../styles/%s/%s", g_cdir, d, file);
    FILE *f = fopen(out, "rb");
    if (f) fclose(f);
    return f != NULL;
}
static void style_latch(void) {
    if (g_style >= 0) return;
    g_style = g_custom_on && g_cdir[0] ? g_style_req : 0;
    char p[1300];
    FILE *f = g_style > 0 && pixpack_style_path(p, sizeof p, "Bands.csv") ? fopen(p, "rb") : NULL;
    int n = 0;
    if (f) {
        char line[128];
        while (fgets(line, sizeof line, f) && n < 8) {
            int b, r, g, bl;
            if (sscanf(line, "\"%d\",\"%d\",\"%d\",\"%d\"", &b, &r, &g, &bl) == 4 || sscanf(line, "%d,%d,%d,%d", &b, &r, &g, &bl) == 4)
                if (b >= 0 && b < 8) { g_bands[b] = (uint32_t)(r & 255) << 24 | (uint32_t)(g & 255) << 16 | (uint32_t)(bl & 255) << 8; n++; }
        }
        fclose(f);
    }
    if (g_style > 0 && n < 8) {  /* the handoff's eight bands (Menu-styles/i-mode-thin/Bands.csv) when the file is missing */
        static const uint8_t k[8][3] = {{56,56,160},{50,50,149},{44,44,139},{38,38,129},{33,33,118},{27,27,108},{21,21,98},{16,16,88}};
        for (int i = 0; i < 8; i++) g_bands[i] = (uint32_t)k[i][0] << 24 | (uint32_t)k[i][1] << 16 | (uint32_t)k[i][2] << 8;
    }
    if (g_log) rt_log("pixpack: menu style %d\n", g_style);
}
/* i-mode thick: its 32 x 32 frame tile sits at (224, 224) of the style's UI sheet (the importer puts it there; no sysanm rect uses that
 * block). Window skin 0x14 = 8 rects of sysanm block 0 (s16 texture, x, y, w, h): TL, TR, BL, BR, top, bottom, left, right edge; stock
 * 8 x 8 pieces of the 16 x 16 cell at (0, 80). Thick: 16 x 16 pieces of its 32 x 32 tile (6 px border). 0 = not thick */
int pixpack_thick_rects(int16_t r[8][5]) {
    if (g_style != 2) return 0;
    static const int8_t k[8][2] = {{0, 0}, {16, 0}, {0, 16}, {16, 16}, {8, 0}, {8, 16}, {0, 8}, {16, 8}};
    for (int i = 0; i < 8; i++) { r[i][0] = 0; r[i][1] = (int16_t)(224 + k[i][0]); r[i][2] = (int16_t)(224 + k[i][1]); r[i][3] = 16; r[i][4] = 16; }
    return 1;
}
/* i-mode thick, owner 12-19 (ORCH option b: the frame over the content, no layout change): the windows drawn this frame (DrawWindow), and
 * a row cell (DrawBorderWindow) inside one is trimmed to keep clear of its 6 px border, as if the thick frame covered the row's outer edge.
 * Text and hit areas stay where they are. */
#define THICK_BORDER 6
static struct { int x, y, w, h; } g_tw[48];
static int g_ntw, g_tw_frame = -1;
void pixpack_thick_window(int frame, int x, int y, int w, int h) {
    if (g_style != 2) return;
    if (frame != g_tw_frame) { g_tw_frame = frame; g_ntw = 0; }
    if (g_ntw < 48) { g_tw[g_ntw].x = x; g_tw[g_ntw].y = y; g_tw[g_ntw].w = w; g_tw[g_ntw].h = h; g_ntw++; }
}
int pixpack_thick_clip(int frame, int *x, int *y, int *w, int *h) {
    if (g_style != 2 || frame != g_tw_frame) return 0;
    for (int i = g_ntw - 1; i >= 0; i--) {  /* the latest window holding the row */
        int wx = g_tw[i].x, wy = g_tw[i].y, wr = wx + g_tw[i].w, wb = wy + g_tw[i].h;
        if (*x < wx || *y < wy || *x + *w > wr || *y + *h > wb) continue;
        int l = *x, t = *y, r = *x + *w, b = *y + *h, B = THICK_BORDER;
        if (l < wx + B) l = wx + B;
        if (t < wy + B) t = wy + B;
        if (r > wr - B) r = wr - B;
        if (b > wb - B) b = wb - B;
        if (r - l < 4 || b - t < 4) return 0;  /* a cell too small to trim: as it is */
        if (l == *x && t == *y && r == *x + *w && b == *y + *h) return 0;
        *x = l; *y = t; *w = r - l; *h = b - t;
        return 1;
    }
    return 0;
}
const uint32_t *pixpack_menu_bands(void) { return g_style > 0 ? g_bands : NULL; }  /* the window fill's 8 bands, top first (NULL = the game's gradient) */
int pixpack_variant(int scenario, int map, int slot, int chipset, int palette) {
    if (!g_cdir[0] || chipset < 0) return 0;
    char nm[48], p[1300];
    int s0 = g_vsc, m0 = g_vmap, k0 = g_vslot, r;
    snprintf(nm, sizeof nm, "mc%d_%d", chipset, palette);
    g_vsc = scenario; g_vmap = map; g_vslot = slot;
    r = variant_path(p, sizeof p, nm);
    g_vsc = s0; g_vmap = m0; g_vslot = k0;
    return r;
}
void pixpack_custom(int on) { g_custom_on = on != 0; }
void pixpack_setting(int on) {
    g_grp_checked = 0;
    const char *d = getenv("FFD_PIXEL_DIR"), *cd = getenv("FFD_CUSTOM_DIR");
    if (on && ((d && *d && !g_dir[0]) || (g_custom_on && cd && *cd && !g_cdir[0]))) g_refresh_want = 1;  /* turned on: the images already loaded */
    if (on && g_custom_on && cd && *cd) snprintf(g_cdir, sizeof g_cdir, "%s", cd); else g_cdir[0] = 0;
    pixpack_set(on && d && *d ? d : NULL);
}

static char g_seen[64];  /* the last image file name the loader opened, Pixel mode on or off (pixpack_note) */
void pixpack_tag(const char *name) {
    g_tag[0] = 0;
    g_seen[0] = 0;
    if (!name) return;
    size_t n = strnlen(name, sizeof g_tag);
    if (n == 0 || n >= sizeof g_tag) return;
    memcpy(g_seen, name, n + 1);
    if (!g_dir[0] && !g_cdir[0]) return;
    memcpy(g_tag, name, n + 1);
}
void pixpack_untag(void) { g_tag[0] = 0; }

/* W 12-20 (settings step 6, owner: Pixel mode changes live): every game image the loader uploads is noted with its GL texture and size,
 * Pixel mode on or off; when Pixel mode or the custom art turns on later, pixpack_refresh builds the pixel versions of the images already
 * loaded (the same pixpack_take as at load) beside them. An image with a content size override (some monsters) waits for its next load:
 * its game object is not reachable here. A texture re-uploaded outside the image loader is forgotten (pixpack_forget) */
typedef struct { uint32_t tex; int w, h; char name[24]; } known_t;
static known_t *g_known;
static int g_nknown, g_capknown;
void pixpack_note(uint32_t tex, int w, int h) {
    if (!tex || !g_seen[0] || strlen(g_seen) >= sizeof g_known[0].name) return;
    int k = -1;
    for (int i = 0; i < g_nknown; i++) if (g_known[i].tex == tex) { k = i; break; }
    if (k < 0) {
        if (g_nknown == g_capknown) {
            int nc = g_capknown ? g_capknown * 2 : 256;
            known_t *nk = realloc(g_known, (size_t)nc * sizeof *nk);
            if (!nk) return;
            g_known = nk; g_capknown = nc;
        }
        k = g_nknown++;
    }
    g_known[k].tex = tex; g_known[k].w = w; g_known[k].h = h;
    snprintf(g_known[k].name, sizeof g_known[k].name, "%s", g_seen);
    g_seen[0] = 0;
}
void pixpack_forget(uint32_t tex) {
    for (int i = 0; i < g_nknown; i++) if (g_known[i].tex == tex) { g_known[i] = g_known[--g_nknown]; return; }
}
/* B review 12-20: a new import replaced the files: read its manifest again and rebuild the pixel versions already made (pixpack_refresh) */
void pixpack_reimported(void) {
    if (g_dir[0]) load_manifest();
    g_refresh_all = 1;
}
int pixpack_refresh_wanted(void) { return g_refresh_want || g_style_refresh || g_refresh_all; }
void pixpack_refresh(int (*has_alt)(uint32_t), void (*put_alt)(uint32_t, int, int, const uint8_t *, int, int), void (*drop_alt)(uint32_t)) {
    g_grp_checked = 0;
    if (g_style_refresh) {  /* the menu style (B section 5): latch again (bands), rebuild the UI sheet's replacement or drop it */
        g_style_refresh = 0;
        g_style = -1;
        style_latch();
        int found = 0;
        for (int i = 0; i < g_nknown; i++) {
            const char *nm = g_known[i].name;
            if (strncmp(nm, "sysimg0_0", 9) || (nm[9] && nm[9] != '.')) continue;  /* the loader's name may carry ".dat" */
            found = 1;
            snprintf(g_tag, sizeof g_tag, "%s", nm);
            int kind = 0, aut = 0;
            uint8_t *pk = g_dir[0] || g_cdir[0] ? pixpack_take(g_known[i].w, g_known[i].h, &kind, &aut) : NULL;
            g_tag[0] = 0;
            if (pk) { put_alt(g_known[i].tex, g_known[i].w, g_known[i].h, pk, kind, aut); free(pk); }
            else drop_alt(g_known[i].tex);
            rt_log("pixpack: menu style %d, UI sheet %s\n", g_style, pk ? "replaced" : "the game's own");
        }
        if (!found) rt_log("pixpack: menu style %d, the UI sheet is not loaded yet\n", g_style);
    }
    if (!g_refresh_want && !g_refresh_all) return;
    int all = g_refresh_all;
    g_refresh_want = g_refresh_all = 0;
    if (!g_dir[0] && !g_cdir[0]) return;
    int made = 0, skipped = 0;
    for (int i = 0; i < g_nknown; i++) {
        known_t *k = &g_known[i];
        if (!all && has_alt(k->tex)) continue;
        snprintf(g_tag, sizeof g_tag, "%s", k->name);
        int kind = 0, aut = 0, ow, oh;
        uint8_t *pk = pixpack_take(k->w, k->h, &kind, &aut);
        /* a monster with its own size (pixpack_override): its pixel version stays as made at its load, the new one comes with its next
         * load (Fable 12-20: dropping it first lost it until then) */
        if (pk && pixpack_override(&ow, &oh)) { free(pk); skipped++; continue; }
        if (all) drop_alt(k->tex);  /* an art source changed: every pixel version from its file again */
        if (pk) { put_alt(k->tex, k->w, k->h, pk, kind, aut); free(pk); made++; }
    }
    g_tag[0] = 0;
    rt_log("pixpack: refresh: %d pixel versions made, %d wait for their next load (%d images known)\n", made, skipped, g_nknown);
}

/* ---- the rule: which draws use the pack. Owner 12-16: C at 95 % (the default; FFD_PIX_RULE / FFD_PIX_THRESH only for test shots) ----
 *   A: tiles + field characters on maps whose drawn tiles are all 2010 art (manifest "map" lines), else the 1.2.0 art
 *   B: everywhere, gaps from half-size 1.2.0 art (chips, whole sheets, characters)
 *   C: as A on maps at least FFD_PIX_THRESH % covered (default 95), their few 1.2.0-only chips at half size
 * Monsters, and characters outside the field (battle), always use the pack. */
static char g_rule = 'C';
static int g_thresh = 95, g_in_field, g_field_ok;
static int g_halfsize = -1, g_grid = 1;  /* W 12-20 (owner 12-19 rule rows): half-size stand-ins (-1 = as the rule: B), the
                                                          * 2-unit pixel grid, the map variants */
void pixpack_rule(int r) { if (!getenv("FFD_PIX_RULE")) g_rule = r == 1 ? 'A' : r == 2 ? 'B' : 'C'; }  /* 0: 95 % covered, 1: complete maps, 2: always */
void pixpack_halfsize(int on) { g_halfsize = on != 0; }
void pixpack_grid(int on) { g_grid = on != 0; }
int pixpack_grid_on(void) { return g_grid && pixpack_on(); }
void pixpack_variants(int on) { g_variants = on != 0; }
/* owner 12-20: Colours "1.2.0 where they differ": the importer's recoloured copies (pixel2010/c120/<name>.png, B SETTINGS-B.md "Colours")
 * in place of the i-mode pictures that differ from 1.2.0; the others stay. A change rebuilds every pixel version */
static int g_c120;
void pixpack_colours(int c120) { if ((c120 != 0) != g_c120) { g_c120 = c120 != 0; g_refresh_all = 1; } }
int pixpack_colours_made(void) {
    char p[1200];
    FILE *f = NULL;
    if (g_dir[0]) { snprintf(p, sizeof p, "%s/c120/made.txt", g_dir); f = fopen(p, "rb"); }  /* the importer's marker (pix2010.c colours_pass) */
    if (!f && g_cdir[0]) { snprintf(p, sizeof p, "%s/../c120/made.txt", g_cdir); f = fopen(p, "rb"); }  /* the player's art (pix2010_colours_art) */
    if (f) fclose(f);
    return f != NULL;
}
static int g_force_cat = -1, g_force_mode = -1;
void pixpack_force_cat(int cat, int mode) { g_force_cat = mode < 0 ? -1 : cat; g_force_mode = mode; }
typedef struct { int key; int cov, drawn; } mapcov_t;
static mapcov_t *g_maps; static int g_nmaps;
typedef struct { char name[24]; char src; short ow, oh; } srcrow_t;  /* src: 'r' 2010 / derived, 'a' half-size 1.2.0; ow / oh: a monster's size override */
static int g_ovw, g_ovh;  /* the size override of the last pack upload, for the texture object (pixpack_override) */
static srcrow_t *g_src; static int g_nsrc;
static int cmp_map(const void *a, const void *b) { return ((const mapcov_t *)a)->key - ((const mapcov_t *)b)->key; }
static int cmp_src(const void *a, const void *b) { return strcmp(((const srcrow_t *)a)->name, ((const srcrow_t *)b)->name); }
static void load_manifest(void) {
    free(g_maps); free(g_src); g_maps = NULL; g_src = NULL; g_nmaps = g_nsrc = 0;
    const char *r = getenv("FFD_PIX_RULE"), *t = getenv("FFD_PIX_THRESH"), *ca = getenv("FFD_PIX_CHARA");
    if (r && (*r == 'A' || *r == 'B' || *r == 'C')) g_rule = *r;
    if (t && atoi(t) > 0 && atoi(t) <= 100) g_thresh = atoi(t);
    (void)ca;
    char path[1200];
    snprintf(path, sizeof path, "%s/manifest.txt", g_dir);
    FILE *f = fopen(path, "rb");
    if (!f) return;
    char line[800];
    int capm = 0, caps = 0;
    while (fgets(line, sizeof line, f)) {
        int sc, id, cov, drawn;
        char name[64], src[24];
        if (sscanf(line, "map %d %d %d %d", &sc, &id, &cov, &drawn) == 4) {
            if (g_nmaps == capm) { capm = capm ? capm * 2 : 2048; mapcov_t *n = realloc(g_maps, (size_t)capm * sizeof *n); if (!n) break; g_maps = n; }
            g_maps[g_nmaps++] = (mapcov_t){sc * 100000 + id, cov, drawn};
        } else if (sscanf(line, "file %63s %23s", name, src) == 2 && strlen(name) < sizeof g_src[0].name) {
            if (g_nsrc == caps) { caps = caps ? caps * 2 : 2048; srcrow_t *n = realloc(g_src, (size_t)caps * sizeof *n); if (!n) break; g_src = n; }
            snprintf(g_src[g_nsrc].name, sizeof g_src[0].name, "%s", name);
            g_src[g_nsrc].src = strcmp(src, "auto") ? 'r' : 'a';
            int pw, ph, cw, ch;
            const char *pp = strstr(line, " picture ");
            g_src[g_nsrc].ow = g_src[g_nsrc].oh = 0;
            if (pp && strstr(line, " override") && sscanf(pp, " picture %dx%d canvas %dx%d", &pw, &ph, &cw, &ch) == 4) { g_src[g_nsrc].ow = (short)pw; g_src[g_nsrc].oh = (short)ph; }
            g_nsrc++;
        }
    }
    fclose(f);
    qsort(g_maps, (size_t)g_nmaps, sizeof *g_maps, cmp_map);
    qsort(g_src, (size_t)g_nsrc, sizeof *g_src, cmp_src);
}
void pixpack_scene(int scenario, int map) {  /* the field draws (FieldClass::SceneDraw): its map's rule for this frame */
    g_in_field = 1;
    mapcov_t k = {scenario * 100000 + map, 0, 0}, *m = g_maps ? bsearch(&k, g_maps, (size_t)g_nmaps, sizeof *g_maps, cmp_map) : NULL;
    if (g_rule == 'B') g_field_ok = 1;
    else if (!m || m->drawn <= 0) g_field_ok = 0;
    else if (g_rule == 'A') g_field_ok = m->cov == m->drawn;
    else g_field_ok = (long)m->cov * 100 >= (long)g_thresh * m->drawn;
}
void pixpack_frame_end(void) { g_in_field = 0; }
/* after LoadTextureFromICPFile: a monster whose 2010 picture is bigger than the 1.2.0 canvas gets its own size (MtxTexture +0x38 / +0x3c,
 * B106: the same offsets in 1.1.3) so the game draws it whole; the static enemy is centred on its place (B37), so it grows around it */
int pixpack_override(int *w, int *h) {
    if (!g_ovw || !g_ovh) return 0;
    *w = g_ovw; *h = g_ovh;
    g_ovw = g_ovh = 0;
    return 1;
}
int pixpack_use(int kind, int is_auto) {
    if (!g_dir[0] && !g_cdir[0]) return 0;
    int cat = kind >> 4;
    if (cat == PXC_FIELDCHR && !g_in_field) cat = PXC_BATTLECHR;  /* the same sheet: the field or a battle */
    if (cat == g_force_cat && g_force_mode == 0) return 0;
    if (cat > 0 && cat < PXC_COUNT && g_src_pick[cat] == PXS_ORIG && !(cat == g_force_cat && g_force_mode == 1)) return 0;  /* this category in 1.2.0 art */
    kind &= 15;
    if (is_auto == 2) return 1;  /* the player's custom art: always (they chose it; no coverage rule) */
    if (kind == PIX_MON) return 1;
    if (cat == PXC_ICONS || cat == PXC_DIGITS) return 1;  /* B156: icons and signs are not the map's art: the same on every map */
    if (!g_in_field) return 1;  /* battles, menus over no field */
    if (!g_field_ok) return 0;
    if (!is_auto) return 1;
    if (kind == PIX_CHARA) return 0;  /* owner 12-16: never a half-size character (an older pack may hold some): the 1.2.0 sprite */
    return g_halfsize >= 0 ? g_halfsize : g_rule == 'B';  /* Missing art: half size, or the 1.2.0 art as it is */
}

/* the same as in a battle (the kept battle frame replayed in the settings Preview, gl1_replay_kept) */
int pixpack_use_battle(int kind, int is_auto) {
    int f = g_in_field;
    g_in_field = 0;
    int r = pixpack_use(kind, is_auto);
    g_in_field = f;
    return r;
}

/* owner 12-21 (Pixel lookup order): the host's custom/groups.txt (custom_assets.c custom_groups: each picture of the player's art against the
 * i-mode conversion: x superseded, m the conversion's pixels, c colours only, s shape changed, b fills a blank). Read again when it changes */
typedef struct { char name[40]; char g; } grp_t;
static grp_t *g_grp; static int g_ngrp; static long long g_grp_stamp = -2; static char g_grp_for[1100];
static int grp_cmp(const void *a, const void *b) { return strcmp(((const grp_t *)a)->name, ((const grp_t *)b)->name); }
static void grp_load(void) {
    char p[1200]; snprintf(p, sizeof p, "%s/../groups.txt", g_cdir);
    FILE *f = fopen(p, "rb");
    long long st = -1;
    if (f && fseek(f, 0, SEEK_END) == 0) st = ftell(f);
    if (f) { long long h = 0; int c; fseek(f, 0, SEEK_SET); while ((c = fgetc(f)) != EOF) h = h * 131 + c; st = st * 1000003 + h; fseek(f, 0, SEEK_SET); }
    if (st == g_grp_stamp && !strcmp(g_grp_for, g_cdir)) { if (f) fclose(f); return; }
    g_grp_stamp = st; snprintf(g_grp_for, sizeof g_grp_for, "%s", g_cdir);
    free(g_grp); g_grp = NULL; g_ngrp = 0;
    if (!f) return;
    int cap = 0; char nm[64], gc;
    while (fscanf(f, "%63s %c", nm, &gc) == 2) {
        if (strlen(nm) >= sizeof g_grp->name) continue;
        if (g_ngrp == cap) { grp_t *n = realloc(g_grp, (size_t)(cap = cap ? cap * 2 : 1024) * sizeof *n); if (!n) break; g_grp = n; }
        snprintf(g_grp[g_ngrp].name, sizeof g_grp->name, "%s", nm); g_grp[g_ngrp++].g = gc;
    }
    fclose(f);
    qsort(g_grp, (size_t)g_ngrp, sizeof *g_grp, grp_cmp);
    if (g_log > 0) rt_log("pixpack: %d groups for the player's art\n", g_ngrp);
}
static char grp_of(const char *name) {  /* 0 = not listed (no groups file: an import before 0.7.6 not yet grouped: theirs first, as then) */
    grp_t k; snprintf(k.name, sizeof k.name, "%s", name);
    grp_t *r = g_ngrp ? bsearch(&k, g_grp, (size_t)g_ngrp, sizeof *g_grp, grp_cmp) : NULL;
    return r ? r->g : 0;
}

/* B154 (ORCH for the owner, 12-22): Dusk's haze behind the land (0xffffae88) is orange and the i-mode sky pink. While the conversion's
 * feimg3_2 is the sky on screen the engines draw the haze in the colour of its horizon (DrawMapField); a sky from the player's art or from
 * 1.2.0 keeps the game's */
static int g_dusk_imode;
uint32_t pixpack_haze(uint32_t argb) {
    return argb == 0xffffae88u && g_dusk_imode && pixpack_on() && pixpack_use(PIX_OTHER | PXC_TILES << 4, 0) ? 0xfffdcadfu : argb;  /* 253, 202, 223 */
}
/* the image for the tagged upload (w x h = the texture the game uploads), malloc'd RGBA; NULL = the game's own pixels. Clears the tag */
uint8_t *pixpack_take(int w, int h, int *kind, int *is_auto) {
    if (!g_tag[0] || (!g_dir[0] && !g_cdir[0])) return NULL;
    char name[64], path[1200];
    snprintf(name, sizeof name, "%s", g_tag);
    g_tag[0] = 0;
    char *dot = strrchr(name, '.');
    if (dot && !strcmp(dot, ".dat")) *dot = 0;
    for (const char *p = name; *p; p++)  /* a plain file name only */
        if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '_')) return NULL;
    int custom = 0;
    FILE *f = NULL;
    int cat = pixpack_cat_of(name);
    if (!strcmp(name, "feimg3_2")) g_dusk_imode = 0;  /* (set below when the conversion's is used) */
    (void)file_pick;
    /* owner 12-20 (issue #17): one "Pixel art" set per category: the player's own art where they have it, else the i-mode art, then the 1.2.0
     * art (no file): the owner's order (12-20: their changed versions win). 1.2.0 is a per-draw choice (pixpack_use), so
     * the file is the same either way */
    int yours = 1, imode = 1;
    /* owner 12-21: Colours i-mode = their shape fixes, then the conversion, then their art for blanks; Colours HD Redrawn = their shape fixes
     * and colour edits, then the conversion recoloured, then their art for blanks. Superseded and conversion-equal pictures: the conversion */
    char grp = 0;
    if (g_cdir[0]) {
        if (!g_grp_checked) { grp_load(); g_grp_checked = 1; }
        grp = grp_of(name);
        if (grp == 'x' || grp == 'm' || (grp == 'c' && !g_c120)) yours = 0;
    }
    if (!strcmp(name, "sysimg0_0")) style_latch();
    if (yours && !strcmp(name, "sysimg0_0") && g_style > 0 && pixpack_style_path(path, sizeof path, "sysimg0_0.png")) { f = fopen(path, "rb"); custom = f != NULL; }
    if (yours && !f && variant_path(path, sizeof path, name)) { f = fopen(path, "rb"); custom = f != NULL; if (g_log && f) rt_log("pixpack: %s variant for map %d-%d\n", name, g_vsc, g_vmap); }
    int recol = 0;
    if (yours && !f && g_cdir[0] && g_c120 && grp != 'c' && grp != 's') { snprintf(path, sizeof path, "%s/../c120/%s.png", g_cdir, name); f = fopen(path, "rb"); custom = recol = f != NULL; }  /* owner 12-20: their art, recoloured */
    if (yours && !f && g_cdir[0]) { snprintf(path, sizeof path, "%s/%s.png", g_cdir, name); f = fopen(path, "rb"); custom = f != NULL; }
    if (g_c120 && (!strncmp(name, "feimg3", 6) || !strncmp(name, "feimg4", 6))) imode = 0;  /* B154: with 1.2.0's colours, 1.2.0's sky and clouds (they fit its haze) */
    if (imode && !f && g_dir[0] && g_c120) { snprintf(path, sizeof path, "%s/c120/%s.png", g_dir, name); f = fopen(path, "rb"); if (g_log > 0 && f) rt_log("pixpack: %s in 1.2.0 colours\n", name); }
    if (imode && !f && g_dir[0]) { snprintf(path, sizeof path, "%s/%s.png", g_dir, name); f = fopen(path, "rb"); }
    if (g_log > 0) rt_log("pixpack: %s: %s (group %c, colours %s)\n", name, !f ? "none" : custom ? (recol ? "player art recoloured" : "player art") : "i-mode",
                          grp ? grp : '-', g_c120 ? "HD" : "i-mode");
    if (!f) return NULL;
    uint8_t *file = NULL;
    long len = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
    if (len > 0 && len < (64L << 20) && fseek(f, 0, SEEK_SET) == 0 && (file = malloc((size_t)len)) && fread(file, 1, (size_t)len, f) != (size_t)len) { free(file); file = NULL; }
    fclose(f);
    int iw = 0, ih = 0, n = 0;
    /* the size first: a picture larger than its texture is never used, and a huge one would stop the game while it is decoded (Fable E6) */
    const int fits = file && stbi_info_from_memory(file, (int)len, &iw, &ih, &n) && iw <= w && ih <= h;
    uint8_t *px = fits ? stbi_load_from_memory(file, (int)len, &iw, &ih, &n, 4) : NULL;
    free(file);
    if (g_log < 0) { const char *e = getenv("FFD_PIXPACK_LOG"); g_log = e && *e && *e != '0'; }
    /* a picture at its own size where the game uploads it in a power-of-two texture (an INP file: the picture at the top left, the rest
     * clear, as edgeload inp_read) is padded into the texture size (owner 12-18 v2 set: title cards, three field sheets). A picture of
     * the texture's size (every importer-written pack) takes the plain copy, as before. */
    const int padded = px && (iw != w || ih != h) && iw <= w && ih <= h && iw * 2 > w && ih * 2 > h;
    if (!px || ((iw != w || ih != h) && !padded)) {
        if (g_log) rt_log("pixpack: %s %s (%dx%d, texture %dx%d)\n", name, iw > 0 ? "size differs: 1.2.0 art" : "unreadable", iw, ih, w, h);
        if (px) stbi_image_free(px);
        return NULL;
    }
    uint8_t *out = padded ? calloc((size_t)w * h, 4) : malloc((size_t)w * h * 4);
    if (out && padded) for (int y = 0; y < ih; y++) memcpy(out + (size_t)y * w * 4, px + (size_t)y * iw * 4, (size_t)iw * 4);
    else if (out) memcpy(out, px, (size_t)w * h * 4);
    stbi_image_free(px);
    *kind = (!strncmp(name, "mc", 2) ? PIX_TILE : !strncmp(name, "fldchr", 6) ? PIX_CHARA : !strncmp(name, "mon", 3) ? PIX_MON : PIX_OTHER) | cat << 4;
    srcrow_t key, *r;
    snprintf(key.name, sizeof key.name, "%s", name);
    r = g_src ? bsearch(&key, g_src, (size_t)g_nsrc, sizeof *g_src, cmp_src) : NULL;
    *is_auto = custom ? 2 : r && r->src == 'a';  /* 2: custom art (pixpack_use) */
    g_ovw = r && !custom ? r->ow : 0; g_ovh = r && !custom ? r->oh : 0;
    if (out && !strcmp(name, "feimg3_2")) g_dusk_imode = !custom;
    if (g_log && out) rt_log("pixpack: %s %dx%d%s%s%s\n", name, w, h, padded ? " (padded)" : "", *is_auto == 1 ? " (half-size 1.2.0)" : "", recol ? " (custom, 1.2.0 colours)" : custom ? " (custom)" : "");
    return out;
}
