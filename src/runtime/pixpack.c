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
#include "artkeep.h"
#include "sheetahead.h"
#include "jobart.h"
#include "pixpack.h"
#include "tilefill.h"
#include "wsaxis.h"
#include "sha256.h"
#include "../third_party/stb/stb_image.h"

void rt_log(const char *fmt, ...);  /* each engine defines it */

static char g_dir[1100];
static unsigned g_art_gen;  /* the art or its choice changed (map_of_set) */
static int g_grp_checked;  /* custom/groups.txt read again (pixpack_take): after the setting or a refresh, when it changed */
static char g_cdir[1100];  /* owner 12-18: the player's custom art (<data dir>/custom/art, FFD_CUSTOM_DIR), looked up before g_dir */
static char g_sdir[1100];  /* 12-22: the further art sets (<data dir>/custom.sets, FFD_SETS_DIR), each <id>/art, <id>/groups.txt, ... like custom/ */
static char g_stdir[1100];  /* the imported menu styles (FFD_STYLES_DIR; without it custom/styles) */
static int any_art(void) { return g_dir[0] || g_cdir[0] || g_sdir[0]; }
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
int pixpack_on(void) { return any_art(); }
/* settings: on = the folder the host found (FFD_PIXEL_DIR: <data dir>/pixel2010 once imported; both engines read it); the custom art
 * (FFD_CUSTOM_DIR, set by the host while Settings > Game > Custom assets is On) layers over it, also without an i-mode pack */
static int g_custom_on = 1;
static int g_refresh_want;  /* pixpack_refresh (below) */
/* owner 12-18 (v30 Variants): a map sheet with its own version on one map (custom/variants/<scenario>_<map>_<slot>_<name>.png). The engines
 * set the hint around FieldClass::LoadChipImage and force its reload when a variant is in or out (it skips a sheet already in the slot) */
static int g_vsc = -1, g_vmap = -1, g_vslot = -1;
void pixpack_chip_hint(int scenario, int map, int slot) { g_vsc = scenario; g_vmap = map; g_vslot = slot; }
static int g_variants = 1;  /* (pixpack_variants, below) */
static int variant_path(char *out, size_t n, const char *art, const char *name) {  /* art: the set's art folder (set_art) */
    if (!g_variants || !art || g_vsc < 0 || strncmp(name, "mc", 2)) return 0;
    snprintf(out, n, "%s/../variants/%d_%d_%d_%s.png", art, g_vsc, g_vmap, g_vslot, name);
    FILE *f = fopen(out, "rb");
    if (f) fclose(f);
    return f != NULL;
}
/* owner 12-19 (v30 Menu-styles, "All of it, thick too"): 0 Original 1.2.0 (the game / custom sheet), 1 i-mode thin, 2 i-mode thick.
 * custom/styles/<thin|thick>/: sysimg0_0.png (the i-mode UI sheet: hand, arrows, page marker, frame cells), Bands.csv (the window fill),
 * Frame.png (thick: the 32 x 32 frame tile). Latched at the first UI sheet load (the sheet stays loaded): a change shows from the next start */
static unsigned g_imports;  /* new art was imported (pixpack_example_key) */
static int g_style_req, g_style = -1;
static uint32_t g_bands[8];  /* 0xRRGGBB00 */
static const char *style_dir(int st) { return st == 1 ? "thin" : st == 2 ? "thick" : NULL; }
static int g_style_refresh;  /* W 12-20: the style changed after it was latched: pixpack_refresh swaps the UI sheet's replacement */
static int g_orig[PXC_COUNT];  /* the category in 1.2.0 art (per draw, pixpack_use: the file stays, so switching back is instant) */
static struct { char id[PXSET_ID]; } g_pick[PXC_COUNT];  /* the art set per category ("" = the first) */
static struct { char id[PXSET_ID]; int orig; } g_base[PXC_COUNT];  /* with the own set chosen: what shows where it has no picture ("" = the first set) */
static int g_refresh_all;  /* the art source per category (PXS_*); a file choice changed: rebuild every pixel version */
int pixpack_cat_has_imode(int cat) { return cat == PXC_TILES || cat == PXC_FIELDCHR || cat == PXC_BATTLECHR || cat == PXC_MON || cat == PXC_BTLBG || cat == PXC_PORTRAIT || cat == PXC_ICONS || cat == PXC_DIGITS; }  /* #18: portraits made from the sheets */
void pixpack_source(int cat, int src, const char *id) {
    if (cat <= 0 || cat >= PXC_COUNT) return;
    g_orig[cat] = src == PXS_ORIG;
    if (src == PXS_ORIG) return;
    if (!id || !*id) id = PXSET_FIRST;
    if (strcmp(g_pick[cat].id[0] ? g_pick[cat].id : PXSET_FIRST, id)) { g_refresh_all = 1; g_art_gen++; }
    snprintf(g_pick[cat].id, sizeof g_pick[cat].id, "%s", id);
}
void pixpack_own_base(int cat, int src, const char *id) {
    if (cat <= 0 || cat >= PXC_COUNT) return;
    const int orig = src == PXS_ORIG;
    if (!id || orig) id = "";
    if (g_base[cat].orig == orig && !strcmp(g_base[cat].id, id)) return;
    g_base[cat].orig = orig;
    snprintf(g_base[cat].id, sizeof g_base[cat].id, "%s", id);
    if (!strcmp(g_pick[cat].id, PXSET_OWN)) { g_refresh_all = 1; g_art_gen++; }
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
/* ---- the art sets ---- */
static const char *set_art(const char *id) {  /* its art folder; NULL = not there (an id is letters, digits and hyphens: the host checked it) */
    static char p[2][1200];
    static int k;
    if (!strcmp(id, PXSET_FIRST)) return g_cdir[0] ? g_cdir : NULL;
    if (!g_sdir[0] || !*id || !strcmp(id, PXSET_IMODE) || strpbrk(id, "/\\.")) return NULL;
    k ^= 1;
    snprintf(p[k], sizeof p[k], "%s/%s/art", g_sdir, id);
    return p[k];
}
/* Mixed.txt: "default=<id>", then "<picture>=<id>" */
typedef struct { char name[40], id[PXSET_ID]; } mixrow_t;
static mixrow_t *g_mix; static int g_nmix, g_mix_read; static char g_mix_def[PXSET_ID];
static int cmp_mix(const void *a, const void *b) { return strcmp(((const mixrow_t *)a)->name, ((const mixrow_t *)b)->name); }
static void mix_load(void) {
    if (g_mix_read) return;
    g_mix_read = 1;
    free(g_mix); g_mix = NULL; g_nmix = 0;
    snprintf(g_mix_def, sizeof g_mix_def, "%s", PXSET_FIRST);
    char p[1200], line[160];
    snprintf(p, sizeof p, "%s/" PXSET_MIXED "/Mixed.txt", g_sdir);
    FILE *f = g_sdir[0] ? fopen(p, "rb") : NULL;
    int cap = 0;
    while (f && fgets(line, sizeof line, f)) {
        char nm[40], id[PXSET_ID];
        if (sscanf(line, " %39[a-z0-9_] = %23[a-z0-9-]", nm, id) != 2 || !strcmp(nm, "id") || !strcmp(nm, "name")) continue;
        if (!strcmp(nm, "default")) { snprintf(g_mix_def, sizeof g_mix_def, "%s", id); continue; }
        if (g_nmix == cap) { mixrow_t *n = realloc(g_mix, (size_t)(cap = cap ? cap * 2 : 64) * sizeof *n); if (!n) break; g_mix = n; }
        snprintf(g_mix[g_nmix].name, sizeof g_mix->name, "%s", nm); snprintf(g_mix[g_nmix++].id, sizeof g_mix->id, "%s", id);
    }
    if (f) fclose(f);
    if (g_nmix) qsort(g_mix, (size_t)g_nmix, sizeof *g_mix, cmp_mix);
}
/* the sets to look in for a picture, in order (then the i-mode conversion, then 1.2.0; never another set). Mixed: the set its line names, then
 * its default, then the first set (a mix based on another one: what that one lacks); a menu strip (fldchr<id>_<k>_1) follows its sheet */
typedef struct { const char *id; } cand_t;
enum { CANDS = 4 };  /* the most set_cands gives */
static int cands_of(const char *id, const char *name, cand_t *c) {
    if (!strcmp(id, PXSET_IMODE)) return 0;
    if (strcmp(id, PXSET_MIXED)) { c[0].id = id; return 1; }
    mix_load();
    mixrow_t k, *r;
    snprintf(k.name, sizeof k.name, "%s", name);
    if (pixpack_cat_of(name) == PXC_PORTRAIT) *strrchr(k.name, '_') = 0;
    r = g_nmix ? bsearch(&k, g_mix, (size_t)g_nmix, sizeof *g_mix, cmp_mix) : NULL;
    int n = 0;
    if (r) c[n++].id = r->id;
    if (!r || strcmp(r->id, g_mix_def)) c[n++].id = g_mix_def;
    if (strcmp(g_mix_def, PXSET_FIRST) && (!r || strcmp(r->id, PXSET_FIRST))) c[n++].id = PXSET_FIRST;
    return n;
}
/* The own set (the player's loose pictures) is often one picture or a few: where it has none, what was chosen before it was imported (ORCH 12-26);
 * every other set gives way to the conversion only */
static int own_pick(int cat) { return !strcmp(g_pick[cat].id, PXSET_OWN); }
static const char *pick_id(int cat) {  /* the set that stands for the kind: with the own set the one below it */
    const char *id = own_pick(cat) ? g_base[cat].id : g_pick[cat].id;
    return *id ? id : PXSET_FIRST;
}
static int set_cands(int cat, const char *name, cand_t c[CANDS]) {
    if (!own_pick(cat)) return cands_of(pick_id(cat), name, c);
    c[0].id = PXSET_OWN;
    return g_base[cat].orig ? 1 : 1 + cands_of(pick_id(cat), name, c + 1);
}
int pixpack_style_path(char *out, size_t n, const char *file) {  /* the started style's file (custom/styles/<s>/<file>); 0 = none */
    const char *d = style_dir(g_style);
    if (!d || !g_stdir[0]) return 0;
    snprintf(out, n, "%s/%s/%s", g_stdir, d, file);
    FILE *f = fopen(out, "rb");
    if (f) fclose(f);
    return f != NULL;
}
static int style_want(void) { return g_custom_on && g_stdir[0] ? g_style_req : 0; }  /* (no custom folder while Pixel mode is off) */
static void style_latch(void) {
    if (g_style >= 0) return;
    g_style = style_want();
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
    if ((!g_cdir[0] && !g_sdir[0]) || chipset < 0) return 0;
    char nm[48], p[1300];
    int s0 = g_vsc, m0 = g_vmap, k0 = g_vslot, r = 0;
    snprintf(nm, sizeof nm, "mc%d_%d", chipset, palette);
    g_vsc = scenario; g_vmap = map; g_vslot = slot;
    cand_t c[CANDS];
    const int nc = set_cands(PXC_TILES, nm, c);
    for (int i = 0; i < nc && !r; i++) r = variant_path(p, sizeof p, set_art(c[i].id), nm);
    g_vsc = s0; g_vmap = m0; g_vslot = k0;
    return r;
}
void pixpack_custom(int on) { g_custom_on = on != 0; }
void pixpack_setting(int on) {
    g_grp_checked = 0;
    g_art_gen++;
    g_mix_read = 0;
    const char *d = getenv("FFD_PIXEL_DIR"), *cd = getenv("FFD_CUSTOM_DIR"), *sd = getenv("FFD_SETS_DIR");
    if (on && ((d && *d && !g_dir[0]) || (g_custom_on && ((cd && *cd && !g_cdir[0]) || (sd && *sd && !g_sdir[0]))))) g_refresh_want = 1;  /* turned on: the images already loaded */
    if (on && g_custom_on && cd && *cd) snprintf(g_cdir, sizeof g_cdir, "%s", cd); else g_cdir[0] = 0;
    if (on && g_custom_on && sd && *sd) snprintf(g_sdir, sizeof g_sdir, "%s", sd); else g_sdir[0] = 0;
    const char *st = getenv("FFD_STYLES_DIR");
    if (on && g_custom_on && st && *st) snprintf(g_stdir, sizeof g_stdir, "%s", st);
    else if (g_cdir[0]) snprintf(g_stdir, sizeof g_stdir, "%.1080s/../styles", g_cdir);
    else g_stdir[0] = 0;
    pixpack_set(on && d && *d ? d : NULL);
    if (g_style >= 0 && g_style != style_want()) g_style_refresh = 1;  /* Pixel mode off / on: the windows' bands and the UI sheet go with it at once */
}

static char g_seen[64];  /* the last image file name the loader opened, Pixel mode on or off (pixpack_note) */
void pixpack_tag(const char *name) {
    sheetahead_want(name);
    g_tag[0] = 0;
    g_seen[0] = 0;
    if (!name) return;
    size_t n = strnlen(name, sizeof g_tag);
    if (n == 0 || n >= sizeof g_tag) return;
    memcpy(g_seen, name, n + 1);
    if (!any_art()) return;
    memcpy(g_tag, name, n + 1);
}
const char *pixpack_seen(void) { return g_seen; }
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
    artkeep_forget();
    g_imports++;
    if (g_dir[0]) load_manifest();
    g_mix_read = 0;
    g_refresh_all = 1;
    g_art_gen++;
}
int pixpack_refresh_wanted(void) { return g_refresh_want || g_style_refresh || g_refresh_all; }
void pixpack_refresh(int (*has_alt)(uint32_t), void (*put_alt)(uint32_t, int, int, const uint8_t *, int, int), void (*drop_alt)(uint32_t)) {
    g_grp_checked = 0;
    g_art_gen++;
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
            uint8_t *pk = any_art() ? pixpack_take(g_known[i].w, g_known[i].h, &kind, &aut) : NULL;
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
    if (all) artkeep_forget();  /* other art from here on: the old sheets only take room */
    if (!any_art()) return;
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
/* .. and only on a map that is drawn with the pack's tiles (issue 30, 12-26): with Pixel mode on and no map art (a folder with a font or faces, a map the
 * pack does not have, Maps = 1.2.0's) the 1-unit HD art moved in 2-unit steps, uneven to the eye */
int pixpack_field_art(void) { return pixpack_on() && g_field_ok && !g_orig[PXC_TILES]; }
int pixpack_grid_on(void) { return g_grid && pixpack_field_art(); }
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
    if (!f && g_sdir[0]) { snprintf(p, sizeof p, "%s/" PXSET_OWN "/c120/made.txt", g_sdir); f = fopen(p, "rb"); }
    if (f) fclose(f);
    return f != NULL;
}
static char grp_of(const char *id, const char *art, const char *name);  /* (below) */
static int g_force_cat = -1, g_force_mode = -1;
void pixpack_force_cat(int cat, int mode) { g_force_cat = mode < 0 ? -1 : cat; g_force_mode = mode; }
typedef struct { int key; int cov, drawn; } mapcov_t;
static mapcov_t *g_maps; static int g_nmaps;
typedef struct { char name[24]; char src; short ow, oh; } srcrow_t;  /* src: 'r' 2010, 'd' 2010 in guessed colours, 'a' half-size 1.2.0; ow / oh: a monster's size override */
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
            g_src[g_nsrc].src = !strcmp(src, "auto") ? 'a' : !strcmp(src, "derived") ? 'd' : 'r';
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
/* 12-22 (Pixel Mode review 1): the manifest's "map" lines count the conversion only. A map one of whose two tile sheets comes from the chosen art
 * set is pixel art throughout, its people too: 45 maps (Hagakure, Mysidia, the Rended Voids ...) have a sheet in the sets and under 95 % in the
 * conversion. Asked once per map and choice of art (a file check); chipset / palette: the field's two slots, -1 = none */
static int sheet_of_set(int chipset, int palette) {
    char nm[48], p[1300];
    snprintf(nm, sizeof nm, "mc%d_%d", chipset, palette);
    cand_t c[CANDS];
    const int nc = set_cands(PXC_TILES, nm, c);
    for (int i = 0; i < nc; i++) {
        const char *art = set_art(c[i].id);
        if (!art) continue;
        char a[1200];
        snprintf(a, sizeof a, "%s", art);
        if (grp_of(c[i].id, a, nm) == 'x') continue;
        snprintf(p, sizeof p, "%s/%s.png", a, nm);
        FILE *f = fopen(p, "rb");
        if (f) { fclose(f); return 1; }
    }
    return 0;
}
static int map_of_set(int scenario, int map, const int set[2], const int pal[2]) {
    static struct { int sc, map, s[2], p[2], theirs; unsigned gen; } l = {.map = -1};
    if (l.gen == g_art_gen && l.sc == scenario && l.map == map && !memcmp(l.s, set, sizeof l.s) && !memcmp(l.p, pal, sizeof l.p)) return l.theirs;
    l.sc = scenario; l.map = map; memcpy(l.s, set, sizeof l.s); memcpy(l.p, pal, sizeof l.p); l.gen = g_art_gen;
    l.theirs = 0;
    for (int i = 0; i < 2 && !l.theirs; i++) if (set[i] >= 0) l.theirs = sheet_of_set(set[i], pal[i]);
    return l.theirs;
}
void pixpack_scene(int scenario, int map, const int set[2], const int pal[2]) {  /* the field draws (FieldClass::SceneDraw): its map's rule for this frame */
    g_in_field = 1;
    mapcov_t k = {scenario * 100000 + map, 0, 0}, *m = g_maps ? bsearch(&k, g_maps, (size_t)g_nmaps, sizeof *g_maps, cmp_map) : NULL;
    if (g_rule == 'B' || (g_rule == 'C' && map_of_set(scenario, map, set, pal))) g_field_ok = 1;
    else if (!m || m->drawn <= 0) g_field_ok = 0;
    else if (g_rule == 'A') g_field_ok = m->cov == m->drawn;
    else g_field_ok = (long)m->cov * 100 >= (long)g_thresh * m->drawn;
}
void pixpack_frame_end(void) { g_in_field = 0; sheetahead_frame(); }
/* after LoadTextureFromICPFile: a monster whose 2010 picture is bigger than the 1.2.0 canvas gets its own size (MtxTexture +0x38 / +0x3c,
 * B106: the same offsets in 1.1.3) so the game draws it whole; the static enemy is centred on its place (B37), so it grows around it */
int pixpack_override(int *w, int *h) {
    if (!g_ovw || !g_ovh) return 0;
    *w = g_ovw; *h = g_ovh;
    g_ovw = g_ovh = 0;
    return 1;
}
int pixpack_use(int kind, int is_auto) {
    if (!any_art()) return 0;
    int cat = kind >> 4;
    if (cat == PXC_FIELDCHR && !g_in_field) cat = PXC_BATTLECHR;  /* the same sheet: the field or a battle */
    if (cat == g_force_cat && g_force_mode == 0) return 0;
    if (cat > 0 && cat < PXC_COUNT && g_orig[cat] && !(cat == g_force_cat && g_force_mode == 1)) return 0;  /* this category in 1.2.0 art */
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
 * i-mode conversion: x superseded, m the conversion's pixels, c colours only, t a map sheet with chips of its own, s shape changed, b fills a blank; then, for a few
 * map sheets, what else to do: k_sheet_fix there). Read again when it changes */
typedef struct { char name[40]; char g, fix[80]; } grp_t;
typedef struct { char id[PXSET_ID], of[1100]; grp_t *g; int n, checked; long long stamp; } grps_t;
static grps_t g_grps[8];  /* per art set, read at its first picture (more sets than 8: the slots are used in turn) */
static int grp_cmp(const void *a, const void *b) { return strcmp(((const grp_t *)a)->name, ((const grp_t *)b)->name); }
static void grp_load(grps_t *s, const char *art) {
    char p[1200]; snprintf(p, sizeof p, "%s/../groups.txt", art);
    FILE *f = fopen(p, "rb");
    long long st = -1;
    if (f && fseek(f, 0, SEEK_END) == 0) st = ftell(f);
    if (f) { uint64_t h = 0; int c; fseek(f, 0, SEEK_SET); while ((c = fgetc(f)) != EOF) h = h * 131 + (uint64_t)c; st = (long long)((uint64_t)st * 1000003u + h); fseek(f, 0, SEEK_SET); }
    if (st == s->stamp && !strcmp(s->of, art)) { if (f) fclose(f); return; }
    s->stamp = st; snprintf(s->of, sizeof s->of, "%s", art);
    free(s->g); s->g = NULL; s->n = 0;
    if (!f) return;
    int cap = 0; char nm[64], gc, line[200], fix[80];
    while (fgets(line, sizeof line, f)) {
        fix[0] = 0;
        if (sscanf(line, "%63s %c %79s", nm, &gc, fix) < 2) continue;
        if (strlen(nm) >= sizeof s->g->name) continue;
        if (s->n == cap) { grp_t *n = realloc(s->g, (size_t)(cap = cap ? cap * 2 : 1024) * sizeof *n); if (!n) break; s->g = n; }
        snprintf(s->g[s->n].name, sizeof s->g->name, "%s", nm); memcpy(s->g[s->n].fix, fix, sizeof fix); s->g[s->n++].g = gc;
    }
    fclose(f);
    if (s->n) qsort(s->g, (size_t)s->n, sizeof *s->g, grp_cmp);
    if (g_log > 0) rt_log("pixpack: %d groups for the art set %s\n", s->n, s->id);
}
static const char *g_grp_fix = "";  /* of the last grp_of */
static char grp_of(const char *id, const char *art, const char *name) {  /* 0 = not listed (no groups file: an import before 0.7.6 not yet grouped: theirs first, as then) */
    static int next;
    if (!g_grp_checked) { for (int i = 0; i < 8; i++) g_grps[i].checked = 0; g_grp_checked = 1; }
    grps_t *s = NULL;
    for (int i = 0; i < 8 && !s; i++) if (!strcmp(g_grps[i].id, id)) s = &g_grps[i];
    for (int i = 0; i < 8 && !s; i++) if (!g_grps[i].id[0]) s = &g_grps[i];
    if (!s) s = &g_grps[next++ % 8];
    if (strcmp(s->id, id)) { snprintf(s->id, sizeof s->id, "%s", id); s->stamp = -2; s->checked = 0; }
    if (!s->checked) { grp_load(s, art); s->checked = 1; }
    grp_t k; snprintf(k.name, sizeof k.name, "%s", name);
    grp_t *r = s->n ? bsearch(&k, s->g, (size_t)s->n, sizeof *s->g, grp_cmp) : NULL;
    g_grp_fix = r ? r->fix : "";
    return r ? r->g : 0;
}
enum { NO_FILE = -2 };
static uint8_t *file_bytes(const char *p, long *len) {  /* malloc'd; NULL = none (*len = NO_FILE), or 64 MB and more */
    FILE *f = fopen(p, "rb");
    uint8_t *d = NULL;
    if (!f) { *len = NO_FILE; return NULL; }
    *len = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
    if (*len > 0 && *len < (64L << 20) && fseek(f, 0, SEEK_SET) == 0 && (d = malloc((size_t)*len)) && fread(d, 1, (size_t)*len, f) != (size_t)*len) { free(d); d = NULL; }
    fclose(f);
    return d;
}
/* the chips of a set's map sheet (16 x 16 of them) that come from the conversion's: "N" as it is, "N/S" on the set's chip S: the pixels
 * close to the ground there (its commonest colour) become S's. "<set>@<its sheet's SHA-256, 16 digits>:N,N": from that set's sheet instead, when
 * it is exactly that one */
static void sheet_chips(uint8_t *px, int w, int h, const char *list, const char *name) {
    char p[1200];
    int cw, ch, n;
    const char *dir = g_dir, *at = strchr(list, '@'), *q0 = list;
    if (at) {
        char id[PXSET_ID];
        snprintf(id, sizeof id, "%.*s", (int)(at - list), list);
        dir = set_art(id);
        if (strlen(at) < 19 || at[17] != ':') return;
        q0 = at + 18;
    }
    snprintf(p, sizeof p, "%s/%s.png", dir ? dir : "", name);
    long len = 0;
    uint8_t *file = dir && dir[0] && w == h && w % 16 == 0 ? file_bytes(p, &len) : NULL;
    if (file && at) {
        sha256_t sh; char hex[65];
        sha256_init(&sh); sha256_update(&sh, file, (size_t)len); sha256_hex(&sh, hex);
        if (strncmp(hex, at + 1, 16)) { free(file); return; }
    }
    void *held = NULL;
    artkeep_key key;
    const uint8_t *c = file && stbi_info_from_memory(file, (int)len, &cw, &ch, &n) && cw == w && ch == h && artkeep_key_file(&key, p) ? artkeep_png(&key, file, (size_t)len, &cw, &ch, &held) : NULL;
    free(file);
    const int s = w / 16;
    int done = 0;
    for (const char *q = q0; c && *q; q += *q == ',') {
        char *e;
        const long k = strtol(q, &e, 10), on = *e == '/' ? strtol(e + 1, &e, 10) : -1;
        if (e == q || k < 0 || k > 255 || on > 255) break;
        q = e;
        const uint8_t *from = c + ((size_t)(k / 16) * s * w + (size_t)(k % 16) * s) * 4;
        uint8_t *to = px + ((size_t)(k / 16) * s * w + (size_t)(k % 16) * s) * 4;
        const uint8_t *ground = on < 0 ? NULL : px + ((size_t)(on / 16) * s * w + (size_t)(on % 16) * s) * 4, *base = from;
        int most = 0;
        for (int i = 0; ground && i < s * s; i++) {
            const uint8_t *a = from + ((size_t)(i / s) * w + i % s) * 4;
            int same = 0;
            for (int j = 0; j < s * s; j++) same += !memcmp(a, from + ((size_t)(j / s) * w + j % s) * 4, 4);
            if (same > most) { most = same; base = a; }
        }
        for (int i = 0; i < s * s; i++) {
            const size_t o = ((size_t)(i / s) * w + i % s) * 4;
            const int near_ = ground && abs(from[o] - base[0]) + abs(from[o + 1] - base[1]) + abs(from[o + 2] - base[2]) <= 30;
            memcpy(to + o, near_ ? ground + o : from + o, 4);
        }
        done++;
    }
    artkeep_give_back(held);
    if (g_log > 0) rt_log("pixpack: %s: %d chips from another sheet (%s)\n", name, done, list);
}

/* B154 (ORCH for the owner, 12-22): Dusk's haze behind the land (0xffffae88) is orange and the i-mode sky pink. While the conversion's
 * feimg3_2 is the sky on screen the engines draw the haze in the colour of its horizon (DrawMapField); a sky from the player's art or from
 * 1.2.0 keeps the game's */
static int g_dusk_imode;
uint32_t pixpack_haze(uint32_t argb) {
    return argb == 0xffffae88u && g_dusk_imode && pixpack_on() && pixpack_use(PIX_OTHER | PXC_TILES << 4, 0) ? 0xfffdcadfu : argb;  /* 253, 202, 223 */
}
/* the image for the tagged upload (w x h = the texture the game uploads), malloc'd RGBA; NULL = the game's own pixels. Clears the tag */
/* A job worn by a hero of the other side (jobart.c): the player's own picture of that pair when a chosen set has one, else made here from the
 * sheets this mode shows. Colours HD Redrawn: made from the i-mode sheets, then recoloured by the importer's rules after the made HD sheet */
static int (*g_recolour)(const char *name, uint8_t *px, const uint8_t *hd, int w, int h);
void pixpack_recolour(int (*fn)(const char *, uint8_t *, const uint8_t *, int, int)) { g_recolour = fn; }
static int same_file(const char *a, const char *b) {
    FILE *f = fopen(a, "rb"), *g = fopen(b, "rb");
    int same = f && g, x = 0;
    while (same && x != EOF) { x = getc(f); same = x == getc(g); }
    if (f) fclose(f);
    if (g) fclose(g);
    return same;
}
static int pair_own(int cat, const char *name, int job, int hero, int strip) {
    cand_t cand[CANDS];
    const int nc = set_cands(cat, name, cand);
    for (int i = 0; i < nc; i++) {
        const char *art = set_art(cand[i].id);
        char p[1300], q[1300];
        if (!art) continue;
        snprintf(p, sizeof p, "%s/%s.png", art, name);
        snprintf(q, sizeof q, "%s/fldchr%d_4%s.png", art, job, strip ? "_1" : "");
        FILE *f = fopen(p, "rb");
        if (!f) continue;
        fclose(f);
        if (hero == 0 && same_file(p, q)) continue;  /* 41_0 .. 49_0 of the game are copies of Nacht's */
        return 1;
    }
    return 0;
}
static int g_pair_kind, g_pair_auto;
static uint8_t *pair_rd(void *u, int job, int hero, int strip, int *w, int *h) {
    (void)u;
    int kind = 0, aut = 0;
    *w = strip ? 256 : JOBART_SHEET; *h = strip ? 64 : JOBART_SHEET;
    snprintf(g_tag, sizeof g_tag, "fldchr%d_%d%s", job, hero, strip ? "_1" : "");
    uint8_t *px = pixpack_take(*w, *h, &kind, &aut);
    if (job >= 40) { g_pair_kind = kind; g_pair_auto = aut; }
    return px;
}
static uint8_t *pair_take(const char *name, int job, int hero, int strip, int w, int h, int *kind, int *is_auto) {
    const int c120 = g_c120, src = hero == 3 || hero == 5 || hero == 6 ? (job % 2 ? 5 : 3) : job % 2 ? 4 : 0, size = strip ? 256 : JOBART_SHEET;
    int a, b;
    if (w != size || h != (strip ? 64 : JOBART_SHEET)) return NULL;
    char sheet[32];
    snprintf(sheet, sizeof sheet, "fldchr%d_%d", job, hero);
    const int own = strip && pair_own(PXC_FIELDCHR, sheet, job, hero, 0);  /* the player's own sheet, no strip: cut from it, as the importer does */
    const int blue = c120 && job == 49 && src == 4;  /* in 1.2.0 every man's Magus robe is the same blue, only the hair differs, and the hat hides it here: Nacht's */
    const int asis = own || blue || (job == 49 && hero == 3);  /* Sarah's Magus: the small robe under 1.2.0's big hair gives patches; as Alba's, it stays i-mode */
    g_c120 = own || blue ? c120 : 0;
    uint8_t *made = own ? pair_rd(NULL, job, hero, 0, &a, &b) : blue ? pair_rd(NULL, job, src, 0, &a, &b) : jobart_make_pixel(pair_rd, NULL, job, hero), *s = NULL;
    const int own_auto = g_pair_auto;
    g_c120 = 0;
    if (made && strip) {
        uint8_t *from = pair_rd(NULL, job, src, 0, &a, &b);
        s = pair_rd(NULL, job, src, 1, &a, &b);
        if (c120 && g_recolour && !asis) {
            uint8_t *hd = jobart_make_hd(job, hero);
            if (hd) g_recolour("", made, hd, JOBART_SHEET, JOBART_SHEET);
            free(hd);
        }
        if (from && s) jobart_strip(from, made, s, a, b); else { free(s); s = NULL; }
        free(from); free(made);
        made = s;
    } else if (made && c120 && g_recolour && !asis) {
        uint8_t *hd = jobart_make_hd(job, hero);
        if (hd) g_recolour("", made, hd, w, h);
        free(hd);
    }
    g_c120 = c120;
    g_tag[0] = 0;
    g_ovw = g_ovh = 0;
    *kind = (g_pair_kind & 15) | pixpack_cat_of(name) << 4;
    *is_auto = own ? own_auto : g_pair_auto;
    if (g_log > 0) rt_log("pixpack: %s %s\n", name, made ? "made from the other side's sheet" : "can't be made: 1.2.0's art");
    return made;
}
/* Owner 12-23: a battle background's rows PIXBG_MAIN .. 471 are unused and clear. With Picture size Fit the bottom strip's first row (472) was
 * blended with the clear row above it: a thin dark line across the screen (y 877 at 1080p). The unused rows repeat their neighbours instead
 * (in memory only: the files stay as they are) */
static void btlbg_gutter(uint8_t *px) {
    const int strip = PIXBG_H - PIXBG_STRIP, mid = (PIXBG_MAIN + strip) / 2;
    for (int y = PIXBG_MAIN; y < strip; y++) memcpy(px + (size_t)y * PIXBG_W * 4, px + (size_t)(y < mid ? PIXBG_MAIN - 1 : strip) * PIXBG_W * 4, (size_t)PIXBG_W * 4);
}
/* issue #25: the i-mode styles' UI sheet has the game's hand cell filled with the 16 x 16 i-mode hand at 1.5x: every second pixel of it is two texels wide and
 * high, the others one (the tip became a spike). At 2x the sheet has room for it at 3x, all pixels alike. The hand is read back from the cell, so what the player
 * imported before needs nothing; a cell that is not such a hand (the game's own, another artist's) stays. Its shadow (the rows below) was drawn for the cell */
enum { HAND_X = 165, HAND_Y = 118, HAND_W = 16, HAND_H = 12 };
static int hand_at(int k) { return k + k / 2; }  /* pixel k's first texel: 0, 1-2, 3, 4-5, 6 .. */
uint8_t *pixpack_even_hand(int w, int h, const uint8_t *px, int kind) {
    if (w != 256 || h != 256 || kind >> 4 != PXC_ICONS) return NULL;
    const uint32_t *s = (const uint32_t *)(const void *)px;
    int solid = 0;
    #define AT(c, r) s[(HAND_Y + (r)) * 256 + HAND_X + (c)]
    for (int r = 0; r < HAND_H; r++)
        for (int c = 0; c < HAND_W; c++) {
            const int x = hand_at(c), y = hand_at(r), dx = c & 1, dy = r & 1;
            const uint32_t v = AT(x, y);
            if (AT(x + dx, y) != v || AT(x, y + dy) != v || AT(x + dx, y + dy) != v) return NULL;
            solid += v >> 24 == 255;
        }
    if (solid < 80) return NULL;  /* (an empty cell is even already) */
    uint32_t *o = malloc(512 * 512 * 4);
    if (!o) return NULL;
    for (int y = 0; y < 512; y++) for (int x = 0; x < 512; x++) o[y * 512 + x] = s[(y / 2) * 256 + x / 2];
    for (int y = 0; y < HAND_H * 3; y++) for (int x = 0; x < HAND_W * 3; x++) o[(HAND_Y * 2 + y) * 512 + HAND_X * 2 + x] = AT(hand_at(x / 3), hand_at(y / 3));
    #undef AT
    return (uint8_t *)o;
}
/* 0.9.3: how the battle background that pixpack_take gave last is laid out (wsaxis.h PIXBG_*); gl1 keeps it with the texture */
static int g_bg_layout, g_bg_iw, g_bg_ih;
int pixpack_bg_layout(int *iw, int *ih) { if (iw) *iw = g_bg_iw; if (ih) *ih = g_bg_ih; return g_bg_layout; }
/* the set a picture file belongs to (<set>/art/x.png, <set>/c120/x.png) says backgrounds=whole in its Set.txt */
static int bg_whole(const char *file) {
    char p[1320];
    snprintf(p, sizeof p, "%s", file);
    for (int k = 0; k < 2; k++) { char *s = strrchr(p, '/'); if (!s) return 0; *s = 0; }
    const size_t n = strlen(p);
    snprintf(p + n, sizeof p - n, "/Set.txt");
    FILE *f = fopen(p, "rb");
    if (!f) return 0;
    char l[160];
    int whole = 0;
    while (!whole && fgets(l, sizeof l, f)) { l[strcspn(l, "\r\n")] = 0; whole = !strcmp(l, "backgrounds=whole"); }
    fclose(f);
    return whole;
}
/* PIXBG_OWN: the texels around the picture repeat its edges (the right and bottom neighbours, and the texture's far side for a sampler that
 * wraps), so a scale that blends two texels shows no dark line at the picture's edges or where its mirrored copies meet */
static void bg_own_edges(uint8_t *px, int w, int h, int iw, int ih) {
    for (int y = 0; y < ih; y++) {
        uint8_t *r = px + (size_t)y * w * 4;
        if (iw < w) memcpy(r + (size_t)iw * 4, r + (size_t)(iw - 1) * 4, 4);
        if (iw < w - 1) memcpy(r + (size_t)(w - 1) * 4, r, 4);
    }
    if (ih < h) memcpy(px + (size_t)ih * w * 4, px + (size_t)(ih - 1) * w * 4, (size_t)w * 4);
    if (ih < h - 1) memcpy(px + (size_t)(h - 1) * w * 4, px, (size_t)w * 4);
}
typedef struct {
    char p[PIXPACK_TRIES][PIXPACK_PATH];
    const char *from[PIXPACK_TRIES];  /* the set; NULL = the conversion */
    char recol[PIXPACK_TRIES], fix[80], grp;  /* fix: a set's sheet with chips from another one (sheet_chips), fixat: its place in the order */
    int fixat, n;
} tries_t;
/* the files that can stand for this sheet, the first one that is there and fits counts. The game's thread only */
static void tries_of(const char *name, int cat, tries_t *o) {
    /* The order (docs/orch/MIX-AND-MATCH.md): the chosen art set (Mixed: up to three), the i-mode conversion, the 1.2.0 art (no file). 1.2.0 for a
     * whole category is a per-draw choice (pixpack_use), so the file is the same either way.
     * Within a set (owner 12-21): Colours i-mode = its shape fixes, then the conversion, then its art for blanks; Colours HD Redrawn = its shape
     * fixes and colour edits, then the conversion recoloured, then its art for blanks. Superseded and conversion-equal pictures: the conversion.
     * Its colour edits show with both Colours settings
     * - of a further set (not custom/ itself; owner 12-22): a map can use one of its sheets with other shapes next to one with other colours only,
     *   and the conversion in between made patches (B: map 9-404);
     * - of a map sheet (12-22, the review's 2): "the same outline" says nothing there. The first set's keep every real 2010 chip as it is and draw
     *   the others anew, where the conversion has a half-size stand-in or a guess. With HD Redrawn colours: its recoloured copy (group t);
     * - where the conversion had to guess the colours (its 'd' pictures: a flame was green).
     * A picture that cannot be read, or is too large, gives way to the next in the order (12-22; it was 1.2.0's) */
    #define TRY(who, rc, ...) do { if (nt < PIXPACK_TRIES) { snprintf(o->p[nt], sizeof o->p[nt], __VA_ARGS__); o->from[nt] = who; o->recol[nt++] = rc; } } while (0)
    char path[1200], *const fix = o->fix;
    const int tile = !strncmp(name, "mc", 2);
    int nt = 0, fixat = -1;
    char grp = 0;
    fix[0] = 0;
    int style = 0;
    if (!strcmp(name, "sysimg0_0")) {
        style_latch();
        if (g_style > 0 && pixpack_style_path(path, sizeof path, "sysimg0_0.png")) { TRY("the menu style", 0, "%s", path); style = 1; }
    }
    srcrow_t key, *r;
    snprintf(key.name, sizeof key.name, "%.23s", name);
    if (cat == PXC_PORTRAIT) *strrchr(key.name, '_') = 0;  /* a menu strip: made from its sheet */
    r = g_src ? bsearch(&key, g_src, (size_t)g_nsrc, sizeof *g_src, cmp_src) : NULL;
    const int guessed = r && r->src == 'd';
    cand_t cand[CANDS];
    const int nc = style ? 0 : set_cands(cat, name, cand);
    int conv = !(own_pick(cat) && g_base[cat].orig);  /* 0: HD was chosen for what the own set lacks, so no i-mode picture either */
    /* owner 12-27: Mixed shows the i-mode damage numbers (the whole sheet, with its battle signs), whatever its list says; the list's where they are not there */
    const int digits = conv && g_dir[0] && cat == PXC_DIGITS && !strcmp(pick_id(cat), PXSET_MIXED) ? own_pick(cat) : -1;  /* the place in the order: after the own set */
    for (int i = 0; i < nc; i++) {
        if (i == digits) {
            if (g_c120) TRY(NULL, 1, "%s/c120/%s.png", g_dir, name);
            TRY(NULL, 0, "%s/%s.png", g_dir, name);
        }
        const char *art = set_art(cand[i].id);
        if (!art) continue;
        char apath[1200];
        snprintf(apath, sizeof apath, "%s", art);
        const int first = !strcmp(cand[i].id, PXSET_FIRST);
        const char g = grp_of(cand[i].id, apath, name);
        if (!nt) grp = g;
        if (g == 'x') continue;  /* an old copy: as if the set had no such picture */
        if (variant_path(path, sizeof path, apath, name)) TRY(cand[i].id, 0, "%s", path);  /* (before the groups: they are about the sheet it replaces) */
        if (g == 'm') { conv = 1; break; }     /* the conversion's own pixels */
        if (g == 'c' && !g_c120 && first && !tile && !guessed) break;
        const char *const fx = g_grp_fix;  /* "", "own" or a list of chips; another set's: in Mixed only, which stands for the best of both */
        if (g_c120 && !*fx && (g == 't' ? first : g != 'c' && g != 's')) TRY(cand[i].id, 1, "%s/../c120/%s.png", apath, name);  /* owner 12-20: their art, recoloured */
        if (((*fx >= '0' && *fx <= '9') || (strchr(fx, '@') && !strcmp(pick_id(cat), PXSET_MIXED))) && fixat < 0) { snprintf(fix, sizeof o->fix, "%s", fx); fixat = nt; }
        TRY(cand[i].id, 0, "%s/%s.png", apath, name);
    }
    const int sky120 = g_c120 && (!strncmp(name, "feimg3", 6) || !strncmp(name, "feimg4", 6));  /* B154: with 1.2.0's colours, 1.2.0's sky and clouds (they fit its haze) */
    if (conv && !sky120 && g_dir[0] && g_c120) TRY(NULL, 1, "%s/c120/%s.png", g_dir, name);
    if (conv && !sky120 && g_dir[0]) TRY(NULL, 0, "%s/%s.png", g_dir, name);
    #undef TRY
    o->n = nt; o->fixat = fixat; o->grp = grp;
}
/* a file name as the game asks for it -> the plain one; 0 = not one of ours */
static int plain_name(char *out, size_t n, const char *file) {
    snprintf(out, n, "%s", file);
    char *dot = strrchr(out, '.');
    if (dot && !strcmp(dot, ".dat")) *dot = 0;
    for (const char *p = out; *p; p++)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '_')) return 0;
    return 1;
}
int pixpack_paths(const char *file, int scenario, int map, int slot, char (*paths)[PIXPACK_PATH]) {  /* sheetahead.c */
    static tries_t t;
    char name[64];
    int pj, pk, ps;
    if (!any_art() || !plain_name(name, sizeof name, file)) return 0;
    const int cat = pixpack_cat_of(name), sc = g_vsc, m = g_vmap, sl = g_vslot;
    if (jobart_pair(name, &pj, &pk, &ps) && !pair_own(cat, name, pj, pk, ps)) return 0;
    if (slot >= 0) pixpack_chip_hint(scenario, map, slot);
    tries_of(name, cat, &t);
    pixpack_chip_hint(sc, m, sl);
    memcpy(paths, t.p, (size_t)t.n * sizeof t.p[0]);
    return t.n;
}
/* The damage digits: 10 x 4 cells of 16 x 16. The games draw 15 x 15 of each; the last column and row are 1.2.0's empty gap between them. The i-mode
 * digits (8 x 8 at 2x) fill it, and a thin line of the "0" showed beside the "1" */
static void digit_gaps(uint8_t *px, int w, int h) {
    if (w != 256 || h != 256) return;
    for (int y = 0; y < 64; y++) for (int x = 0; x < 160; x++) if (x % 16 == 15 || y % 16 == 15) memset(px + ((size_t)y * w + x) * 4, 0, 4);
}
/* Issue #41: the campfire (field_anm.dat block 18, animation 1) is a flame on a pile of wood, two cells of one sheet, in every frame. The 2010 flames have
 * their logs in the same picture and the 2010 sheet has no pile, so the converted sheet kept HD Redrawn's: two piles. Nothing draws the pile alone */
static void fire_wood(uint8_t *px, int w, int h) {
    if (w != 128 || h != 64) return;
    for (int y = 0; y < 16; y++) memset(px + ((size_t)y * w + 96) * 4, 0, 32 * 4);
}
uint8_t *pixpack_take(int w, int h, int *kind, int *is_auto) {
    g_bg_layout = g_bg_iw = g_bg_ih = 0;
    if (!g_tag[0] || !any_art()) return NULL;
    char name[64];
    const int plain = plain_name(name, sizeof name, g_tag);
    g_tag[0] = 0;
    if (!plain) return NULL;
    int cat = pixpack_cat_of(name), pj, pk, ps;
    if (jobart_pair(name, &pj, &pk, &ps) && !pair_own(cat, name, pj, pk, ps)) return pair_take(name, pj, pk, ps, w, h, kind, is_auto);
    if (!strcmp(name, "feimg3_2")) g_dusk_imode = 0;  /* (set below when the conversion's is used) */
    if (g_log < 0) { const char *e = getenv("FFD_PIXPACK_LOG"); g_log = e && *e && *e != '0'; }
    static tries_t tr;
    tries_of(name, cat, &tr);
    const int nt = tr.n, fixat = tr.fixat, tile = !strncmp(name, "mc", 2);
    const char grp = tr.grp;
    int broken = 0;
    srcrow_t key, *r;
    int iw = 0, ih = 0, t = 0, padded = 0;
    const uint8_t *px = NULL;  /* (the store's: artkeep.h; read only) */
    void *held = NULL;
    if (!sheetahead_ours(name, tr.p[0], sizeof tr.p[0], nt, &t, &px, &iw, &ih, &held)) t = 0;
    else if (iw > w || ih > h || ((iw != w || ih != h) && (iw * 2 <= w || ih * 2 <= h))) { artkeep_give_back(held); held = NULL; px = NULL; t = 0; }  /* (as below) */
    else padded = iw != w || ih != h;
    for (; !px && t < nt; t++) {
        artkeep_key key;
        if (!artkeep_key_file(&key, tr.p[t])) continue;
        iw = ih = 0;
        px = artkeep_take(&key, &iw, &ih, &held);
        if (px && (iw > w || ih > h)) { artkeep_give_back(held); held = NULL; px = NULL; }  /* (as `fits` below: never used) */
        else if (!px) {
            long len = 0;
            uint8_t *file = file_bytes(tr.p[t], &len);
            if (len == NO_FILE) continue;
            int n = 0;
            /* the size first: a picture larger than its texture is never used, and a huge one would stop the game while it is decoded (Fable E6) */
            const int fits = file && stbi_info_from_memory(file, (int)len, &iw, &ih, &n) && iw <= w && ih <= h;
            px = fits ? artkeep_png(&key, file, (size_t)len, &iw, &ih, &held) : NULL;
            free(file);
        }
        /* a picture at its own size where the game uploads it in a power-of-two texture (an INP file: the picture at the top left, the rest
         * clear, as edgeload inp_read) is padded into the texture size (owner 12-18 v2 set: title cards, three field sheets). A picture of
         * the texture's size (every importer-written pack) takes the plain copy, as before. */
        padded = px && (iw != w || ih != h) && iw <= w && ih <= h && iw * 2 > w && ih * 2 > h;
        if (px && ((iw == w && ih == h) || padded)) break;
        broken = 1;
        if (g_log) rt_log("pixpack: %s %s (%dx%d, texture %dx%d): %s\n", name, iw > 0 ? "size differs" : "unreadable", iw, ih, w, h, tr.p[t]);
        artkeep_give_back(held);
        held = NULL;
        px = NULL;
    }
    const int custom = px && tr.from[t], recol = px && tr.recol[t];
    if (g_log > 0) rt_log("pixpack: %s: %s%s%s (group %c, colours %s)\n", name, !px ? broken ? "none that can be read" : "none" : custom ? (recol ? "player art recoloured" : "player art") : "i-mode",
                          custom ? " of " : recol ? " in 1.2.0 colours" : "", custom ? tr.from[t] : "", grp ? grp : '-', g_c120 ? "HD" : "i-mode");
    if (!px) return NULL;
    uint8_t *out = padded ? calloc((size_t)w * h, 4) : malloc((size_t)w * h * 4);
    if (out && padded) for (int y = 0; y < ih; y++) memcpy(out + (size_t)y * w * 4, px + (size_t)y * iw * 4, (size_t)iw * 4);
    else if (out) memcpy(out, px, (size_t)w * h * 4);
    artkeep_give_back(held);
    if (out && t == fixat) sheet_chips(out, w, h, tr.fix, name);
    if (out && !custom && cat == PXC_DIGITS && !padded) digit_gaps(out, w, h);
    if (out && tile) tilefill_sheet(name, out, w, h, 4, NULL);
    if (out && cat == PXC_BTLBG && w == PIXBG_W && h == PIXBG_H && !padded) { btlbg_gutter(out); if (bg_whole(tr.p[t])) g_bg_layout = PIXBG_WHOLE; }
    if (out && cat == PXC_BTLBG && padded) { bg_own_edges(out, w, h, iw, ih); g_bg_layout = PIXBG_OWN; g_bg_iw = iw; g_bg_ih = ih; }
    *kind = (!strncmp(name, "mc", 2) ? PIX_TILE : !strncmp(name, "fldchr", 6) ? PIX_CHARA : !strncmp(name, "mon", 3) ? PIX_MON : PIX_OTHER) | cat << 4;
    snprintf(key.name, sizeof key.name, "%.23s", name);
    r = g_src ? bsearch(&key, g_src, (size_t)g_nsrc, sizeof *g_src, cmp_src) : NULL;
    *is_auto = custom ? 2 : r && r->src == 'a';  /* 2: custom art (pixpack_use) */
    g_ovw = r && !custom ? r->ow : 0; g_ovh = r && !custom ? r->oh : 0;
    if (out && !custom && !padded && r && r->src == 'r' && !strcmp(name, "fldchr92_0")) fire_wood(out, w, h);
    if (out && !strcmp(name, "feimg3_2")) g_dusk_imode = !custom;
    if (g_log && out) rt_log("pixpack: %s %dx%d%s%s%s\n", name, w, h, padded ? " (padded)" : "", *is_auto == 1 ? " (half-size 1.2.0)" : "", recol ? " (custom, 1.2.0 colours)" : custom ? " (custom)" : "");
    return out;
}

/* another image's picture by its name, as pixpack_take gives it; use = NULL, or 1 there = Pixel mode would show it (pixpack_use) */
static uint8_t *take_named(const char *name, int w, int h, int *use) {
    char tag[sizeof g_tag];
    int kind = 0, is_auto = 0;
    const int ow = g_ovw, oh = g_ovh;
    if (!any_art()) return NULL;
    snprintf(tag, sizeof tag, "%s", g_tag);  /* (between two frames there is none; an upload that waits would keep its own) */
    snprintf(g_tag, sizeof g_tag, "%s", name);
    uint8_t *px = pixpack_take(w, h, &kind, &is_auto);
    snprintf(g_tag, sizeof g_tag, "%s", tag);
    g_ovw = ow; g_ovh = oh;
    if (px && use) *use = pixpack_use(kind, is_auto);
    return px;
}
uint8_t *pixpack_other(const char *name, int w, int h) { return take_named(name, w, h, NULL); }
int pixpack_now(int cat, char *id) { snprintf(id, PXSET_ID, "%s", g_pick[cat].id); return any_art() && !g_orig[cat]; }
/* another number = pixpack_example may give other pictures */
unsigned pixpack_example_key(void) { return g_imports << 12 ^ (unsigned)g_rule << 4 ^ (unsigned)((g_halfsize + 1) << 2 | g_c120 << 1 | g_variants); }
/* lookpic.c: picture `name` as the game would show it on that map (sc, map, its two tile slots) with src / id chosen for its category (pixpack_source),
 * whatever is set now, also while Pixel Mode is off; NULL = 1.2.0's */
uint8_t *pixpack_example(const char *name, int src, const char *id, int w, int h, int sc, int map, const int set[2], const int pal[2]) {
    const int cat = pixpack_cat_of(name), field = g_in_field, ok = g_field_ok, orig = g_orig[cat], v0 = g_vsc, v1 = g_vmap, v2 = g_vslot;
    const char *d = getenv("FFD_PIXEL_DIR"), *cd = getenv("FFD_CUSTOM_DIR"), *sd = getenv("FFD_SETS_DIR");
    char pick[PXSET_ID], tiles[PXSET_ID];
    int use = 0, off = 0;
    if (src == PXS_ORIG) return NULL;
    if (!any_art()) {  /* Pixel Mode is off: the folders for this one picture */
        off = 1;
        if (cd) snprintf(g_cdir, sizeof g_cdir, "%s", cd);
        if (sd) snprintf(g_sdir, sizeof g_sdir, "%s", sd);
        if (d && *d) { snprintf(g_dir, sizeof g_dir, "%s", d); if (!g_nsrc) load_manifest(); }
    }
    memcpy(pick, g_pick[cat].id, sizeof pick); memcpy(tiles, g_pick[PXC_TILES].id, sizeof tiles);
    snprintf(g_pick[cat].id, sizeof g_pick[cat].id, "%s", id && *id ? id : PXSET_FIRST);
    g_orig[cat] = 0;
    g_art_gen++;
    pixpack_scene(sc, map, set, pal);  /* a map that is not pixel art keeps 1.2.0's people too */
    if (cat == PXC_TILES) for (int i = 0; i < 2; i++) { char nm[32]; snprintf(nm, sizeof nm, "mc%d_%d", set[i], pal[i]); if (set[i] >= 0 && !strcmp(nm, name)) pixpack_chip_hint(sc, map, i); }
    uint8_t *px = take_named(name, w, h, &use);
    if (px && !use) { free(px); px = NULL; }
    pixpack_chip_hint(v0, v1, v2);
    memcpy(g_pick[cat].id, pick, sizeof pick); memcpy(g_pick[PXC_TILES].id, tiles, sizeof tiles);
    g_orig[cat] = orig; g_in_field = field; g_field_ok = ok;
    if (off) g_cdir[0] = g_sdir[0] = g_dir[0] = 0;
    g_art_gen++;
    return px;
}
uint8_t *pixpack_sheet(int sheet, int hero, int w, int h) {
    char name[32];
    int use = 0;
    snprintf(name, sizeof name, "fldchr%d_%d", sheet, hero);
    uint8_t *px = take_named(name, w, h, &use);
    if (px && !use) { free(px); px = NULL; }
    return px;
}
