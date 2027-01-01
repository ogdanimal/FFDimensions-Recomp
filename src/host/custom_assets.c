/* Custom asset import, see custom_assets.h and docs/CUSTOM-ASSETS-PLAN.md (owner 12-18). Platform-neutral SDL3 + libc.
 * A pick is read as a handoff (Inventory.csv: its texture rows; Keep-originals.csv, selection Hold and Review/ keep the game's art) or as
 * plain PNGs named like the game's textures; plus one .ttf / .otf. Every picture is checked against the 1.2.0 texture it replaces (its
 * size from main.obb): the texture's size, half of it (written at 2x nearest) or the picture's own size (pixpack pads it). The result
 * goes to <data dir>/custom.new and replaces <data dir>/custom whole only when the import worked (artstore.h). Loose pictures and handoffs without a
 * Set.txt are the player's own: they are added to custom.sets/own, which no pack touches (ORCH 12-26; before, they and a pack replaced each other). */
#include "artsets.h"
#include "../runtime/win32.h"  /* Windows: setenv (nothing elsewhere) */
#include "custom_assets.h"
#include "artstore.h"  /* checked writes, the swap */
#include "datadir.h"
#include "packkeep.h"
#include "pix2010.h"     /* pix2010_portraits */
#include "../runtime/edgeload.h"  /* ffobb_* */
#include "../runtime/jobart.h"    /* jobart_pair */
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
static int g_pc0, g_pcn = 100;  /* the part of the bar the set being imported has */
static void pct(int v) { SDL_SetAtomicInt(&g_pct, g_pc0 + v * g_pcn / 100); }
const char *custom_dir(void) {
    const char *r = datadir_root();
    snprintf(g_dir, sizeof g_dir, "%s/custom", r ? r : ".");
    return g_dir;
}
static int is_file(const char *p) { SDL_PathInfo pi; return SDL_GetPathInfo(p, &pi) && pi.type == SDL_PATHTYPE_FILE; }
static int is_dir(const char *p) { SDL_PathInfo pi; return SDL_GetPathInfo(p, &pi) && pi.type == SDL_PATHTYPE_DIRECTORY; }
int custom_ready(void) { char p[1300]; snprintf(p, sizeof p, "%s/import.txt", custom_dir()); return is_file(p); }
int custom_any(void) { return custom_ready() || artsets(NULL) > 0; }
static const char *own_dir(char *out, size_t n) { return artset_dir(PXSET_OWN, out, n); }
int custom_own_there(void) { char d[1300]; return SDL_GetPathInfo(own_dir(d, sizeof d), NULL); }
/* custom/ holds the player's own pictures: an import of a version before 0.9.3 without a Set.txt (loose pictures, or a pack older than 0.8.0) */
static int first_is_own(void) {
    char p[1300];
    artset_t s;
    snprintf(p, sizeof p, "%s/Set.txt", custom_dir());
    return custom_ready() && (artset_read(p, &s) != 0 || !strcmp(s.id, PXSET_OWN));
}
/* ... a pack's all the same: the record has what only a pack's lists give */
static int first_was_pack(void) {
    char p[1300];
    int n = 0, pack = 0;
    snprintf(p, sizeof p, "%s/import.txt", custom_dir());
    char *t = SDL_LoadFile(p, NULL);
    for (char *l = t; l; l = strchr(l, '\n'), l = l ? l + 1 : NULL)
        pack |= (sscanf(l, "map variants %d", &n) == 1 || sscanf(l, "menu styles %d", &n) == 1 || sscanf(l, "kept %d", &n) == 1 || sscanf(l, "held %d", &n) == 1) && n > 0;
    SDL_free(t);
    return pack;
}

static SDL_EnumerationResult SDLCALL first_cb(void *u, const char *dir, const char *name) {
    char *out = u;
    if (name[0] != '.') { snprintf(out, 1300, "%s%s%s", dir, dir[0] && dir[strlen(dir) - 1] == '/' ? "" : "/", name); return SDL_ENUM_SUCCESS; }
    return SDL_ENUM_CONTINUE;
}
static int styles_in(const char *dir) {
    static const char *const nm[2] = {"thin", "thick"};
    char p[1500];
    int st = 0;
    for (int i = 0; i < 2; i++) { snprintf(p, sizeof p, "%s/%s/sysimg0_0.png", dir, nm[i]); st |= is_file(p) << i; }
    return st;
}
const char *custom_styles_dir(void) {
    static char d[1400];
    char o[1300];
    snprintf(d, sizeof d, "%s/styles", custom_dir());
    if (!styles_in(d)) {
        snprintf(o, sizeof o, "%s", own_dir(d, sizeof d)); snprintf(d, sizeof d, "%s/styles", o);
        if (!styles_in(d)) snprintf(d, sizeof d, "%s/styles", custom_dir());
    }
    return d;
}
int custom_styles(void) { return styles_in(custom_styles_dir()); }
static int font_in(const char *set, char *out, size_t n) {
    char d[1400], f[1300] = "";
    snprintf(d, sizeof d, "%s/fonts", set);
    if (!is_dir(d)) return 0;
    SDL_EnumerateDirectory(d, first_cb, f);
    if (!f[0] || !is_file(f)) return 0;
    snprintf(out, n, "%s", f);
    return 1;
}
int custom_font_file(char *out, size_t n) {  /* the player's own font, else the pack's */
    char d[1300];
    return font_in(own_dir(d, sizeof d), out, n) || font_in(custom_dir(), out, n);
}
/* owner 12-21 (Pixel lookup order): each picture of the player's art against the i-mode conversion of the same name, written to
 * custom/groups.txt ("<name> <group>") for pixpack.c:
 *   x  never shown: superseded, the old conversion of a picture the converter now draws right (k_old_conv, or its shape in any colours, below); or a
 *      picture of something else than its name says (k_wrong_art)
 *   m  the conversion's own pixels (byte copy or re-save): not needed, the conversion shows
 *   c  colours only (same shape): the player's colours, shown with Colours = HD Redrawn; a map sheet with both
 *   t  a map sheet of the conversion's outline and mostly its pixels, some chips drawn anew: shown with both, with HD Redrawn its recoloured copy
 *   s  shape changed (a fix or redraw): shown with both Colours settings
 *   b  no conversion of that name (fills a blank): shown with both
 * After the group, for a few map sheets: what else pixpack.c does with it (k_sheet_fix).
 * A character sheet is also compared with the conversion as converters 1 and 2 (up to 0.7.6) cropped it (crop_as_v2): the same shape = x. Without a conversion of that name nothing is superseded (their old copy is better than none).
 * The drake and the eagle (issue #31, old_cut below): the conversion's own old pixels, now that it has them whole: x in every pack's set,
 * b (shown as they are) among the player's own pictures.
 * Remade when missing, made by other rules (GROUPS_RULE), or older than the art or the conversion (a later import of either). */
static int old_conversion(const char *name, const char *hex), wrong_art(const char *name, const char *hex);  /* (below, with their lists) */
static const char *sheet_fix(const char *name, const char *hex);  /* hex NULL: whether there is any for that name */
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
        memset(c8, 0, 50 * 4);  /* (12-22: the two guests' standing figure there is new too) */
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
/* a map sheet with the conversion's outline: most of its pixels are the conversion's own, so it is in the 2010 colours and only some chips are drawn anew */
static int same_colours(const uint8_t *a, const uint8_t *b, size_t np) {
    size_t n = 0, same = 0;
    for (size_t i = 0; i < np; i++) if (a[i * 4 + 3]) { n++; same += !memcmp(a + i * 4, b + i * 4, 4); }
    return n && same * 2 >= n;
}
static char grp_of_art(const uint8_t *a, const uint8_t *now, int w, int h, int sheet) {  /* x, m, c or s (same size) */
    int k = same_art(a, now, w, h);
    if (k) return k == 2 ? 'm' : 'c';
    char g = 's';
    if (sheet) {  /* converter 3 before its last change (its packs were tested, not released): as now, only without the guests' figure in cell 8 */
        uint8_t *o = w == 256 && h >= 100 ? malloc((size_t)w * h * 4) : NULL;
        if (o) { memcpy(o, now, (size_t)w * h * 4); for (int y = 50; y < 100; y++) memset(o + ((size_t)y * w + 150) * 4, 0, 50 * 4); }
        if (o && same_art(a, o, w, h)) g = 'x';
        free(o);
    }
    for (int hand = 0; sheet && hand < 2 && g != 'x'; hand++) {
        uint8_t *o = crop_as_v2(now, w, h, hand);
        if (o && same_art(a, o, w, h)) g = 'x';  /* recoloured or not (review 8: the pack's toads and minis lay cut with HD Redrawn colours) */
        free(o);
    }
    return g;
}
/* issue #31: the drake's and the eagle's sheets as converters up to 3 made them, cut through wings and heads; converter 4 has them whole. Known by their
 * pixels (SHA-256 of the RGBA, see-through ones as 0): the packs hold them in files of different bytes */
static int old_cut(const char *name, const uint8_t *a, int w, int h) {
    static const struct { const char *name, *sha; } k[] = {
        {"fldchr61_0", "6d776b2413f181a099ef00476d339a799ec758b05cae61551ecfe6cbe4d444e6"},
        {"fldchr61_1", "7b734658183207f305d9e4d78fc0464b56d65e2e21c1ea5aeef2ba43879c7fac"},
        {"fldchr161_0", "8515742e0fa304309696a29cd20d4e8ae001256d29c58d55a66b56250bb2566a"},
    };
    uint8_t row[512 * 4];
    if (w != 512 || h != 256) return 0;
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++) {
        if (strcmp(name, k[i].name)) continue;
        sha256_t sh; char hex[65];
        sha256_init(&sh);
        for (int y = 0; y < h; y++) {
            memcpy(row, a + (size_t)y * sizeof row, sizeof row);
            for (int x = 0; x < w; x++) if (!row[x * 4 + 3]) memset(row + x * 4, 0, 4);
            sha256_update(&sh, row, sizeof row);
        }
        sha256_hex(&sh, hex);
        return !strcmp(hex, k[i].sha);
    }
    return 0;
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
typedef struct { const char *art, *pix; SDL_IOStream *out; int n[6], own; } grp_ctx_t;  /* own: the player's own pictures, not a pack's */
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
        if (grp == 's' && sheet && apx && old_cut(name, apx, aw, ah)) grp = g->own ? 'b' : 'x';  /* ('s': the conversion has another outline by now) */
        if (grp == 'c' && !strncmp(name, "mc", 2) && same_colours(apx, ppx, (size_t)aw * ah)) grp = 't';
        if (strip && grp != 'm' && grp != 'x') {
            char sname[40];
            snprintf(sname, sizeof sname, "fldchr%d_%d", sid, sk);
            char sg = grp_sheet(g->art, g->pix, sname);
            if (sg == 'x') grp = 'x';  /* of a superseded sheet: superseded too */
            else if (grp == 's' && (sg == 'c' || sg == 'm') && apx && ppx && aw == pw && ah == ph && one_frame_differs(apx, ppx, aw, ah)) grp = sg;
        }
        if (ppx) stbi_image_free(ppx);
    }
    const char *fix = NULL;
    if (ad && grp != 'x') { sha256_t sh; char hex[65]; sha256_init(&sh); sha256_update(&sh, ad, an); sha256_hex(&sh, hex); if (wrong_art(name, hex)) grp = 'x'; else fix = sheet_fix(name, hex); }
    if (apx) stbi_image_free(apx);
    SDL_free(ad); SDL_free(pd);
    (void)dir;
    char line[180];
    as_write(g->out, line, (size_t)snprintf(line, sizeof line, "%s %c%s%s\n", name, grp, fix ? " " : "", fix ? fix : ""));
    g->n[grp == 'x' ? 0 : grp == 'm' ? 1 : grp == 'c' ? 2 : grp == 's' ? 3 : grp == 't' ? 5 : 4]++;
    if (grp == 'x') rt_log("custom: %s is an old i-mode conversion or shows something else: not used\n", name);
    return SDL_ENUM_CONTINUE;
}
#define GROUPS_RULE "groups-rule 7\n"  /* the file's first line; another one (the rules changed): made again. (pixpack.c reads it as a name it never asks for) */
static int groups_rule_ok(const char *gp) {
    char l[sizeof GROUPS_RULE] = "";
    SDL_IOStream *io = SDL_IOFromFile(gp, "rb");
    if (io) { SDL_ReadIO(io, l, sizeof l - 1); SDL_CloseIO(io); }
    return !strcmp(l, GROUPS_RULE);
}
/* A list by rule 6 (0.9.3) becomes one by rule 7: that rule only has more entries in k_sheet_fix, so only the sheets of those names are read, not every
 * picture of every set (7 s without a window at the first start after the update, on a fast PC; W 12-28). The same file as made anew. 1 = done.
 * A later rule that groups pictures in another way must not come through here */
static int groups_from_6(const char *art, const char *gp, const char *tmp) {
    static const char k6[] = "groups-rule 6\n";
    char *t = SDL_LoadFile(gp, NULL), *l, *e;
    if (!t || strncmp(t, k6, sizeof k6 - 1)) { SDL_free(t); return 0; }
    as_begin();
    SDL_IOStream *out = as_open(tmp);
    if (!out) { SDL_free(t); return 0; }
    as_write(out, GROUPS_RULE, sizeof GROUPS_RULE - 1);
    int more = 0;
    for (l = t + sizeof k6 - 1; *l && (e = strchr(l, '\n')); l = e + 1) {  /* "<name> <group>[ <what>]" */
        const char *fix = NULL, *sp = memchr(l, ' ', (size_t)(e - l));
        char name[64];
        if (sp && sp + 2 == e && sp[1] != 'x' && (size_t)(sp - l) < sizeof name) {
            snprintf(name, sizeof name, "%.*s", (int)(sp - l), l);
            if (sheet_fix(name, NULL)) {
                char pa[1400], hex[65];
                size_t n = 0;
                snprintf(pa, sizeof pa, "%s/%s.png", art, name);
                uint8_t *d = SDL_LoadFile(pa, &n);
                if (d) { sha256_t sh; sha256_init(&sh); sha256_update(&sh, d, n); sha256_hex(&sh, hex); fix = sheet_fix(name, hex); }
                SDL_free(d);
            }
        }
        as_write(out, l, (size_t)(e - l));
        if (fix) { as_write(out, " ", 1); as_write(out, fix, strlen(fix)); more++; }
        as_write(out, "\n", 1);
    }
    const int whole = !*l;
    SDL_free(t);
    if (as_close(out) || as_failed() || !whole || !SDL_RenamePath(tmp, gp)) { SDL_RemovePath(tmp); return 0; }
    rt_log("custom: groups by rule 6 completed, %d map sheets more\n", more);
    return 1;
}
static void groups_in(const char *set, int force) {  /* set: a set's folder */
    char art[1300], gp[1300], tmp[1310], pm[1300];
    snprintf(art, sizeof art, "%s/art", set);
    snprintf(gp, sizeof gp, "%s/groups.txt", set);
    if (!is_dir(art)) return;
    const char *pix = pix2010_dir();
    snprintf(pm, sizeof pm, "%s/manifest.txt", pix ? pix : "");
    long long tg = mtime_of(gp), ta = mtime_of(art), tp = pix ? mtime_of(pm) : -1;
    const int fresh = !force && tg >= 0 && tg >= ta && tg >= tp;
    if (fresh && groups_rule_ok(gp)) return;
    snprintf(tmp, sizeof tmp, "%s.new", gp);
    if (fresh && groups_from_6(art, gp, tmp)) return;
    as_begin();
    char od[1300];
    const int own = !strcmp(set, own_dir(od, sizeof od)) || (!strcmp(set, custom_dir()) && first_is_own() && !first_was_pack());  /* (the latter: from before 0.9.3) */
    grp_ctx_t g = {art, pix && is_dir(pix) ? pix : "", as_open(tmp), {0}, own};
    if (!g.out) return;
    as_write(g.out, GROUPS_RULE, sizeof GROUPS_RULE - 1);
    SDL_EnumerateDirectory(art, grp_cb, &g);
    if (as_close(g.out) || as_failed() || !SDL_RenamePath(tmp, gp)) { SDL_RemovePath(tmp); return; }
    rt_log("custom: groups (vs the i-mode conversion): %d superseded, %d same as the conversion, %d colours, %d shape, %d map sheets with chips of their own, %d fill blanks\n",
           g.n[0], g.n[1], g.n[2], g.n[3], g.n[5], g.n[4]);
}
/* ---- the further sets, custom.sets/<id> (artsets.h) ---- */
typedef struct { char id[64][PXSET_ID + 4]; int n; } ids_t;
static SDL_EnumerationResult SDLCALL ids_cb(void *u, const char *dir, const char *name) {
    ids_t *l = u;
    (void)dir;
    if (name[0] != '.' && strlen(name) < sizeof l->id[0] && l->n < 64) snprintf(l->id[l->n++], sizeof l->id[0], "%s", name);
    return SDL_ENUM_CONTINUE;
}
static void sets_list(ids_t *l) {  /* the names in custom.sets, "<id>.old" and "<id>.new" of an import that was cut off too */
    char p[1300];
    l->n = 0;
    snprintf(p, sizeof p, "%s/custom.sets", datadir_root());
    if (is_dir(p)) SDL_EnumerateDirectory(p, ids_cb, l);
}
void custom_groups(int force) {
    static ids_t l;
    char d[1300];
    groups_in(custom_dir(), force);
    sets_list(&l);
    for (int i = 0; i < l.n; i++) if (!strchr(l.id[i], '.')) groups_in(artset_dir(l.id[i], d, sizeof d), force);
}
/* the recoloured copies of every art set (c120) that other rules made (review 11, 12-22): made again, into place in one step. check: only whether there
 * are any. Runs on packkeep.c's thread (a few seconds per set); returns how many sets were renewed */
static int colours_old(const char *set) {
    char p[1400];
    int rule = 1;
    snprintf(p, sizeof p, "%s/art", set);
    if (!is_dir(p)) return 0;
    snprintf(p, sizeof p, "%s/c120/made.txt", set);
    char *t = SDL_LoadFile(p, NULL), *r = t ? strstr(t, "\nrule ") : NULL;
    if (r) rule = atoi(r + 6);
    SDL_free(t);
    return rule != PIX2010_COLOURS;
}
int custom_recolour(int check) {
    ids_t l;
    char d[1300], a[1400], c[1400], nw[1410];
    int n = 0;
    void *obb = NULL;
    sets_list(&l);
    for (int i = -1; i < l.n; i++) {
        if (i >= 0 && strchr(l.id[i], '.')) continue;
        if (i < 0) snprintf(d, sizeof d, "%s", custom_dir()); else artset_dir(l.id[i], d, sizeof d);
        snprintf(c, sizeof c, "%s/c120", d);
        if (!check) as_recover(c, custom_rm_tree);
        if (!colours_old(d)) continue;
        if (check) return 1;
        if (!obb && !(obb = pix2010_game_obb())) return 0;
        snprintf(a, sizeof a, "%s/art", d);
        snprintf(nw, sizeof nw, "%s.new", c);
        custom_rm_tree(nw);
        as_begin();
        pix2010_colours_art(obb, a, nw);
        if (as_failed() || as_swap(c, custom_rm_tree)) { custom_rm_tree(nw); continue; }
        rt_log("custom: the recoloured copies of %s made again (rule %d)\n", i < 0 ? PXSET_FIRST : l.id[i], PIX2010_COLOURS);
        n++;
    }
    if (obb) ffobb_close(obb);
    return n;
}
void custom_env(void) {
    static ids_t l;
    char p[1300];
    as_recover(custom_dir(), custom_rm_tree);  /* an import that was cut off between its two renames */
    as_tidy(custom_dir(), custom_rm_tree);
    for (int i = 0; i < 2; i++) {  /* what an import that was cut off had unpacked: the pack, and a set in it (the same ten minutes as as_tidy: one may be running) */
        char u[1300];
        SDL_PathInfo pi;
        SDL_Time now = 0;
        snprintf(u, sizeof u, "%s/%s", datadir_root(), i ? "custom.set-unzip" : "custom.pixel-unzip");
        if (SDL_GetPathInfo(u, &pi) && SDL_GetCurrentTime(&now) && now - pi.modify_time > SDL_SECONDS_TO_NS(600)) custom_rm_tree(u);
    }
    sets_list(&l);
    for (int i = 0; i < l.n; i++) {
        char *dot = strchr(l.id[i], '.');
        if (dot) *dot = 0;
        if (!l.id[i][0]) continue;
        artset_dir(l.id[i], p, sizeof p);
        as_recover(p, custom_rm_tree);
        as_tidy(p, custom_rm_tree);
    }
    if (!pk_running()) custom_groups(0);  /* (the rebuild's thread does it at its end; never both at once: one list, one artstore) */
    snprintf(p, sizeof p, "%s/art", custom_dir());
    if (is_dir(p)) setenv("FFD_CUSTOM_DIR", p, 0);
    custom_art_changed();  /* (the sets are read again: this runs after an import too) */
    artsets_env();
    if (custom_styles()) setenv("FFD_STYLES_DIR", custom_styles_dir(), 1); else unsetenv("FFD_STYLES_DIR");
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
int custom_remove(void) {  /* every set */
    char p[1300];
    snprintf(p, sizeof p, "%s/custom.sets", datadir_root());
    int bad = rm_tree(p) != 0 || is_dir(p);
    bad |= rm_tree(custom_dir()) != 0 || is_dir(custom_dir());
    custom_art_changed();
    artsets_env();
    return bad ? -1 : 0;
}

int custom_remove_set(const char *id) {
    char p[1300];
    if (!artset_id_ok(id) || !strcmp(id, PXSET_MIXED)) return -1;
    const int mix = artset_mix_uses(id);  /* (asked while it is still there) */
    artset_dir(id, p, sizeof p);
    int bad = rm_tree(p) != 0 || is_dir(p);
    custom_art_changed();
    /* The mix has lost a source: it goes, and with it the sets that are only there for it (their own Set.txt says hidden). Never the first set: it is
     * only hidden while its mix is there (artsets.c), its folder also holds the font, the menu styles and the map variants, and without the mix it is a
     * pack of its own again. A pack the mix does not use leaves all of that alone: "The other packs stay." (B's review, 12-24) */
    if (mix) {
        const artset_t *s;
        int n = artsets(&s);
        for (int i = 0; i < n; i++) if (s[i].hidden && strcmp(s[i].id, PXSET_FIRST)) { artset_dir(s[i].id, p, sizeof p); rm_tree(p); }
        artset_dir(PXSET_MIXED, p, sizeof p);
        rm_tree(p);
        custom_art_changed();
    }
    artsets_env();
    return bad ? -1 : 0;
}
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
/* one import's zips together, the ones inside the pack too: 60,000 files, 3 GB (security review B8) */
static struct { uint32_t files; uint64_t bytes; } g_budget;
void custom_begin(void) { memset(&g_budget, 0, sizeof g_budget); }
/* the zip's bytes: a file, or a copy in memory (what was checked is what is unpacked: security review B1) */
typedef struct { FILE *f; const uint8_t *m; long size; } zsrc_t;
static int zread(const zsrc_t *z, long off, void *to, size_t n) {
    if (off < 0 || off > z->size || n > (size_t)(z->size - off)) return -1;
    if (z->m) { memcpy(to, z->m + off, n); return 0; }
    return fseek(z->f, off, SEEK_SET) || fread(to, 1, n, z->f) != n ? -1 : 0;
}
static const char *plain(char *s) { for (char *c = s; *c; c++) if ((uint8_t)*c < 32 || *c == 127) *c = '?'; return s; }  /* a name for a message or the log */
static int unzip_src(const zsrc_t *z, const char *dest, char *err, size_t en) {
    int rc = -1;
    uint8_t *tail = NULL, *cd = NULL;
    const long size = z->size;
    long tn = size < 65557 ? size : 65557, e = -1;
    if (size < 22 || !(tail = malloc((size_t)tn)) || zread(z, size - tn, tail, (size_t)tn)) goto bad;
    for (long i = tn - 22; i >= 0; i--) if (rd32le(tail + i) == 0x06054b50) { e = i; break; }
    if (e < 0) goto bad;
    uint32_t n = rd16(tail + e + 10), cds = rd32le(tail + e + 12), cdo = rd32le(tail + e + 16);
    if (n == 0xFFFF || cdo == 0xFFFFFFFFu || (int64_t)cdo + cds > size || n > 60000 || !(cd = malloc(cds ? cds : 1)) || zread(z, (long)cdo, cd, cds)) goto bad;
    if ((g_budget.files += n) > 60000) { snprintf(err, en, "The .zip holds too many files."); goto out; }
    for (uint32_t i = 0, p = 0; i < n; i++) {
        if ((uint64_t)p + 46 > cds || rd32le(cd + p) != 0x02014b50) goto bad;
        uint32_t meth = rd16(cd + p + 10), crc = rd32le(cd + p + 16), cs = rd32le(cd + p + 20), us = rd32le(cd + p + 24), off = rd32le(cd + p + 42);
        uint32_t nl = rd16(cd + p + 28), step = 46 + nl + rd16(cd + p + 30) + rd16(cd + p + 32);
        if ((uint64_t)p + step > cds) goto bad;
        char name[512];
        snprintf(name, sizeof name, "%.*s", (int)(nl < sizeof name - 1 ? nl : sizeof name - 1), (const char *)cd + p + 46);
        p += step;
        if (!name[0] || name[strlen(name) - 1] == '/') continue;  /* a folder entry; no name, or one that starts with a 0 byte (found with damaged zips, 12-22) */
        if (!safe_name(name) || us > (64u << 20) || cs > (64u << 20) || (g_budget.bytes += us) > (3ull << 30)) { snprintf(err, en, "The .zip has an entry this game does not unpack: %.200s", plain(name)); goto out; }
        uint8_t lh[30];
        if ((int64_t)off + 30 > size || zread(z, (long)off, lh, 30) || rd32le(lh) != 0x04034b50) goto bad;
        uint8_t *cb = malloc(cs ? cs : 1), *ub = malloc(us ? us : 1);
        int ok = cb && ub && !zread(z, (long)off + 30 + (long)rd16(lh + 26) + (long)rd16(lh + 28), cb, cs);
        if (ok && meth == 0) ok = cs == us && (memcpy(ub, cb, us), 1);
        else if (ok && meth == 8) ok = us == 0 || stbi_zlib_decode_noheader_buffer((char *)ub, (int)us, (const char *)cb, (int)cs) == (int)us;
        else ok = 0;
        ok = ok && crc32_of(ub, us) == crc;
        char out[1400];
        snprintf(out, sizeof out, "%s/%s", dest, name);
        if (ok) { mkparents(out); ok = as_save(out, ub, us) == 0; }
        free(cb); free(ub);
        if (as_failed()) { snprintf(err, en, "%s", AS_NO_WRITE); goto out; }
        if (!ok) { snprintf(err, en, "A file in the .zip could not be unpacked (damaged or unsupported): %.200s", plain(name)); goto out; }
        pct((int)(20 * (i + 1) / n));
    }
    rc = 0;
    goto out;
bad:
    snprintf(err, en, "The .zip could not be read (damaged, or not a .zip).");
out:
    free(tail); free(cd);
    return rc;
}
static int unzip_all(const char *zip, const char *dest, char *err, size_t en) {
    zsrc_t z = {fopen(zip, "rb"), NULL, 0};
    if (!z.f) { snprintf(err, en, "The .zip could not be opened."); return -1; }
    fseek(z.f, 0, SEEK_END);
    z.size = ftell(z.f);
    int rc = unzip_src(&z, dest, err, en);
    fclose(z.f);
    return rc;
}

/* ---- the files of a folder (relative paths, '/' between parts) ---- */
typedef struct { char **p; int n, cap; size_t base; } flist_t;
static SDL_EnumerationResult SDLCALL list_cb(void *u, const char *dir, const char *name) {
    flist_t *l = u;
    char p[1400];
    if (name[0] == '.' || !strcmp(name, "__MACOSX")) return SDL_ENUM_CONTINUE;
    /* SDL ends dir with '\\' on Windows. A '/' added after it made every separator double: Pixel-art/Inventory.csv looked four folders deep, was
     * not found, and a pack was read as loose pictures (no menu styles, no variants, other picks; 12-22) */
    const char end = dir[0] ? dir[strlen(dir) - 1] : 0;
    snprintf(p, sizeof p, "%s%s%s", dir, end == '/' || end == '\\' ? "" : "/", name);
    if (is_dir(p)) {
        int depth = 0;
        for (const char *q = p + l->base; *q; q++) depth += *q == '/' || *q == '\\';
        if (depth < 12) SDL_EnumerateDirectory(p, list_cb, l);
    } else if (l->n < 60000) {
        if (l->n == l->cap) { l->cap = l->cap ? l->cap * 2 : 4096; char **np = realloc(l->p, (size_t)l->cap * sizeof *np); if (!np) return SDL_ENUM_FAILURE; l->p = np; }
        const char *rel = p + l->base;
        while (*rel == '/' || *rel == '\\') rel++;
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
 * 12-22: also the men's sheets in the women's palettes of the Red Mage and the side jobs (converters up to 0.7.6; Seer and Magus stay the same).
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
    {"fldchr39_3", "40996efad772117cfe99aa022853816449c3a0cdc894a8ab09387dc0a9f0b5ac"},
    {"fldchr39_5", "30ea2b2a2c18d83a951942f5adc5266a47629a28e141130796d8a5d499f0b144"},
    {"fldchr39_6", "947f9f7818d7563b8641a64254d59acbd804239cf475b083e3c895574431a934"},
    {"fldchr3_0", "3abdac8bd6da32ae9f5e10f220c5949a35ac5c0ade34ebdfe66119586ef7893b"},
    {"fldchr40_3", "0e151ff53a1bf5311533e85886870efc63fb69888add8771999b3afbb28f8b70"},
    {"fldchr41_5", "2fb90a10b493d3eaa3358fc16f161c4a1efd13c0b7d86cb61a4bdae285653d78"},
    {"fldchr41_5", "5d27e1294cfbd41b5ccb3945e7a87990c6a3db644095de9d0b66f47f637c675e"},
    {"fldchr41_6", "2fb90a10b493d3eaa3358fc16f161c4a1efd13c0b7d86cb61a4bdae285653d78"},
    {"fldchr41_6", "82f3030eefca95b587d73aa984c189a6f9bbb96f74a962ed33fd523db3e1a553"},
    {"fldchr42_3", "1cd44092b5ca8ad4033121403c641131a3c2c603398cd6facab48f51f0bfc4c2"},
    {"fldchr43_5", "b358948944f208a09d0e62ce7f67153f2f59208566da99b2f8b48b31c9a85177"},
    {"fldchr43_6", "bad8693eb7befb6e8c71645616103f06cb548ba278c36c2634ee5322438fb043"},
    {"fldchr44_3", "ab5ad58cbe3593ebd12d617e4876d70c61f03b29a90f3319cd11d8e4c6e37de1"},
    {"fldchr45_5", "7ae21e02c323a75de34105e7ffa08c87ba30b42d20b712b063209d84f6e2011e"},
    {"fldchr45_6", "3d69e25e10c30dec14c579d24245555f075c45a5b4b5b1c7a7823059718ea2d0"},
    {"fldchr46_3", "873510b9dccea95e6ab223c21da54244bb603bf4eb17ff10b42e17147223f9fe"},
    {"fldchr47_5", "19726ae229001a46d6eb3a2fbf263e1e627c4e3bb56e66c8ebd5b12cb32d2ce3"},
    {"fldchr47_6", "62b5096f803f0371a1df257c9ca99cf69e9345938e3b37947f66ac60eabf1408"},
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
/* 12-22 (Pixel Mode review 6): pictures of Jorsall1's set (release 1.0.0) that show another thing than their name says: two tents (a pyramid, a dome), a toad
 * in another palette's colours, the forest and the ship deck of another time of day, eleven special weapon swings with the plain weapon. Exactly these
 * files, so a corrected set shows its own again. The usual order applies to them: the i-mode conversion, else the game's picture */
static const struct { const char *name, *sha; } k_wrong_art[] = {
    {"btlbg15_0", "81ede4e45e35e136a2e41e554f8ff669657b82ea5f5edcc88b333b6e92633a6d"},
    {"btlbg8_2", "33a2a44d655e6007b3571371e8d97e9f860eec58d7abf5899609bfe8be07fbb3"},
    {"efcimg0_15_12", "c5385ab8f3d1c6e351084b64419ac9cfa0981b2fbd33350881b554b2a168358d"},
    {"efcimg0_15_13", "c5385ab8f3d1c6e351084b64419ac9cfa0981b2fbd33350881b554b2a168358d"},
    {"efcimg0_16_12", "b3f3fa5eda1f58633b57f2414d8926ea5f742b215093cfecb3d626251389b88d"},
    {"efcimg0_2_12", "cf539ac07aab0f3cb22ac988cb71c1fa97fc837930537e743f0d81a1c19e3634"},
    {"efcimg0_2_13", "cf539ac07aab0f3cb22ac988cb71c1fa97fc837930537e743f0d81a1c19e3634"},
    {"efcimg0_2_14", "cf539ac07aab0f3cb22ac988cb71c1fa97fc837930537e743f0d81a1c19e3634"},
    {"efcimg0_3_12", "3f544fdf0a7515ddf5b5938c5cad60ccca97c3d3bb72e6a963b2364b5be91316"},
    {"efcimg0_4_12", "fd96b36932eafa5e32890fbdf0e1a04ab4149cfdcbc31f80ba666f3f708c599e"},
    {"efcimg0_4_13", "fd96b36932eafa5e32890fbdf0e1a04ab4149cfdcbc31f80ba666f3f708c599e"},
    {"efcimg0_8_12", "fcf27e4f23c357bdfd64655136dac90ae71fc52ad4c045d6bf246f06f6e38637"},
    {"efcimg0_9_12", "802aff1fce159206a955f667386469b274607758ed82975e3a68057404f21fbf"},
    {"fldchr64_0", "d53aa5a8cde65639d78b44698d79ae29d3ea791ae93ff9e2b1dcc2bb6929e55b"},
    {"fldchr65_0", "c8dfac483985070133d0ad13cf1e26a656fb9037b65a2279b3dfd0616e1054a0"},
    {"mon17_4", "d775a6ae73607fea73c952ffed947a0c48a36dc62d7f2efdc702d2d8890e4bf0"},
};
/* 12-22 (owner's pack of 12-22, ORCH's decision): map sheets with something this version puts right; exactly these files, so a corrected sheet in a later
 * pack shows as drawn. A list of chips = these come from the i-mode conversion (N/S: on the sheet's own chip S, where the conversion's has
 * its ground): the tall desert cactus, whose foot was a second whole cactus; a wall drawn as water and a pillar with a flat half.
 * "<set>@<SHA-256 of its sheet>:chips" = from that set's sheet, shown in Mixed only: olive rock in a dark red cave.
 * "own" = no recoloured copy with HD Redrawn colours, it lost the drawing: the lava cave (both its sheets), the blue cave's wall; and (the pack of 12-24)
 * the woman with blue hair, whose eyes and dress have the same white: with the dress the eyes turned yellow */
static const struct { const char *name, *sha, *what; } k_sheet_fix[] = {
    {"mc23_1", "161f15dfce647e7f931d7d66fc29658348234477a1700651de0956ddd6a5679d", "188,189,204"},
    {"mc32_2", "ba74eee6dc44f4739c0ae88fe89817eb673dedae68ff472a06aa27d48daa05a8", "own"},
    {"fldchr207_0", "4e565825d3eb265a3fbc97199b31f197b9a35b79e709976f2bb300b847ab204a", "own"},
    {"mc61_3", "9dce91868da4fe3a0839e1e72bcd7433f3f2104c3aa1fd56dd71150692c896e4", "jorsall1@3f7f3fc5fdb2e52e:19,31,35,43,51,53,59,69,195"},
    {"mc42_0", "136e10c0d2cd3c692ef90a9bf927aea67f9a685af84a32ca9e3b3711b931d8c0", "own"},
    {"mc49_2", "bdef7a4f3c0673acb7ce9a7917cb8b20738576e6d3daf8d3b105e2f2a4f9a8d2", "own"},
    {"mc50_1", "d4d7a8af3fd9510d8d59a85a9c35631730f18f01c8d3a0c3fed0e2a48dcf059f", "92,108/1"},
    {"mc50_2", "7c18a7e60b5ef44473db8dcf2fe4f5e02af0e95fc7acdbfa9bfb046c226f0792", "92,108/1"},
    /* 12-27 (owner: "the imode version has a border that the pixel mix doesn't"): washed out, half missing or something else than the game has
     * there: the tops of the crystal rooms' doors, the winch, the cannon and the metal plates of the ships, wall pieces of the thatched houses,
     * torn or tinted edges. A script compared every chip the pack of 12-27 draws anew with the i-mode art and the game's own HD art, B judged
     * the 338 it flagged on real maps. Only faults; another drawing stays */
    {"mc0_1", "b53a568c4e150ad2ba1a5654e3b8d5d097aa56d779b1ebc5b3ffe807a9b85278", "89,90,91"},
    {"mc3_0", "0bf860265ea6ae4a76d5d266318cc802ad85f881dee42d6bcb8c38789b80abda", "69"},
    {"mc6_0", "b2451f104f983091a5b649aa35d2d321aeb7aa721c137b79035ea42ea749ead3", "231"},
    {"mc9_1", "76d8cd462f09cf451391e3ddb5909913d5126a711af4a993f61f3c8347527ef9", "156,157"},
    {"mc10_0", "9a085362201811cbe31f13cfb7ac91ad7bd7df03df84691190a07589bc1c0c1c", "63,195,210,228,229,243,244,245"},
    {"mc18_0", "295b69d6b2069c05ce53d8b00456991b3324390db7cb4bf42d3e3bcade80b903", "128,129,130"},
    {"mc19_1", "3ad090287a9ea22df39143ae29921155f5b5872a217c78fa345d47cd721d365a", "91"},
    {"mc26_0", "838b43840df6c115013acf27b3ecf09eadeb30cd4b419a8bccfcd248e9aa9bd3", "138,147,151,164"},
    {"mc26_1", "58065f4a02618ae0a8d64b037ebb6e024d3e27e1cbcc2542470c8cf2fe23b597", "138,151,164,166,167,182,183"},
    {"mc31_0", "cfd83f00414e8d88548f9f88ad636f17918ffe14496e0bd09c352b88f68633ac", "54,94,110,191,200"},
    {"mc32_0", "5d7114622904faeb728f1dbec3ec3cc12f0b47b99ab73bf456c6a768aaaf0de1", "48,64"},
    {"mc32_1", "e63db7f4a569c403e5204a436eeed441e637e26963f8a81bcaa24e1eb80a2530", "120"},
    {"mc33_3", "9694bcddc6f923103e6bf088108e7bed35615736e4c9e359239f304ff41d1bf2", "118,119"},
    {"mc35_0", "157729501126f3b9e8ee389ef1c6015c54687a5d41781340a1ab293a0abbd8be", "63,225,228,229,241,243,244,245"},
    {"mc38_3", "7e5d93c239ab25b58921ebb05dd571ed0e8b95e0cf8dfc36315fbd5963cd448a", "194"},
    {"mc48_0", "7a83a67d3a7ffb17c4015685f83004f1fa2a9e00f14ef212cba02533df370c9f", "63,228,229,243,244,245"},
    {"mc54_0", "9e33ced8a5c4daead7743084a1177645c8efd105d7beda03321ed4f2942bca7a", "222"},
    {"mc58_0", "534dd24113d2948e689404d86c2108fd94c3563b735f56b152a4a64090999004", "125"},
    {"mc59_0", "99d28e2d0c3e27b196713ac264760e13fb0bef72da5c36c006828386d5b42acf", "222"},
    {"mc64_0", "e64e0e4e1d715d3fc1ce02170e72313348982b903bf874284faaee075f924266", "75,76,111,222,238"},
    {"mc64_1", "b5e64577425e3ac3dbc58d1a816f7189180e213d873ec215bc4b34ca405e8613", "222"},
    {"mc78_1", "d74ac207de0149e782e2fc43d4212a0648cc1bd1ef5635cf6f589ebaa0b7d5f4", "241"},
};
static const char *sheet_fix(const char *name, const char *hex) {
    for (size_t i = 0; i < sizeof k_sheet_fix / sizeof k_sheet_fix[0]; i++) if (!strcmp(k_sheet_fix[i].name, name) && (!hex || !strcmp(k_sheet_fix[i].sha, hex))) return k_sheet_fix[i].what;
    return NULL;
}
static int wrong_art(const char *name, const char *hex) {
    for (size_t i = 0; i < sizeof k_wrong_art / sizeof k_wrong_art[0]; i++) if (!strcmp(k_wrong_art[i].name, name) && !strcmp(k_wrong_art[i].sha, hex)) return 1;
    return 0;
}
static int old_conversion(const char *name, const char *hex) {
    for (size_t i = 0; i < sizeof k_old_conv / sizeof k_old_conv[0]; i++) if (!strcmp(k_old_conv[i].name, name) && !strcmp(k_old_conv[i].sha, hex)) return 1;
    return 0;
}
/* a PNG that is whole: every part's checksum and its end (stb_image reads neither, so a damaged file could show as garbage), and it decodes */
static int png_whole(const uint8_t *d, size_t len) {
    size_t o = 8;
    int end = 0, w, h, n;
    if (len < 8 || memcmp(d, "\x89PNG\r\n\x1a\n", 8)) return 0;
    while (!end) {
        if (len - o < 12) return 0;
        size_t l = (size_t)d[o] << 24 | (size_t)d[o + 1] << 16 | (size_t)d[o + 2] << 8 | d[o + 3];
        if (l > len - o - 12) return 0;
        const uint8_t *c = d + o + 8 + l;
        if (crc32_of(d + o + 4, l + 4) != ((uint32_t)c[0] << 24 | (uint32_t)c[1] << 16 | (uint32_t)c[2] << 8 | c[3])) return 0;
        end = !memcmp(d + o + 4, "IEND", 4);
        o += l + 12;
    }
    uint8_t *px = stbi_load_from_memory(d, (int)len, &w, &h, &n, 4);
    if (px) stbi_image_free(px);
    return px != NULL;
}
/* as: the output name below out/art ("../variants/..." for a variant), NULL = name; returns 0 when written (the caller counts it) */
static int take_picture_as(void *obb, const char *path, const char *name, const char *as, const char *sha, const char *out, custom_report_t *r, nset_t *done) {
    const int kind = 2;
    if (as_failed()) return -1;  /* the disk is full: the import ends without a swap */
    if (nset_has(done, name)) return -1;  /* the first of two files with one name */
    int tw, th, strip;
    /* (a job worn by a hero of the other side, fldchr40_4, is not in the game: the player's own picture of it goes before the made one) */
    const int pair = jobart_pair(name, NULL, NULL, &strip);
    if (pair) { tw = strip ? 256 : JOBART_SHEET; th = strip ? 64 : JOBART_SHEET; }
    if (!good_name(name) || (!pair && tex_size(obb, name, &tw, &th))) { add_name(r->unknown, sizeof r->unknown, &r->nunknown, name); return -1; }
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
    if (iw <= tw && ih <= th && !png_whole(d, len)) {}  /* damaged: not in the set, the next source shows (the size first: nothing huge is decoded) */
    else if ((iw == tw && ih == th) || (iw <= tw && ih <= th && iw * 2 > tw && ih * 2 > th)) ok = as_save(dst, d, len);  /* as is / padded by pixpack */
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

int custom_unzip(const char *zip, const char *dest, char *err, size_t en) { as_begin(); g_pc0 = 0; g_pcn = 100; return unzip_all(zip, dest, err, en); }  /* pixassets.c */
int custom_unzip_mem(const void *zip, size_t len, const char *dest, char *err, size_t en) {
    const zsrc_t z = {NULL, zip, (long)len};
    as_begin(); g_pc0 = 0; g_pcn = 100;
    return unzip_src(&z, dest, err, en);
}
void custom_rm_tree(const char *p) { rm_tree(p); }
static int fail(custom_report_t *r, const char *msg) { snprintf(r->error, sizeof r->error, "%s", msg); rt_log("custom: %s\n", msg); return -1; }

static int copy_file(const char *from, const char *to, size_t max) {  /* a small text file of the pack; 0 = there and copied */
    SDL_PathInfo pi;
    size_t len = 0;
    if (!SDL_GetPathInfo(from, &pi) || pi.type != SDL_PATHTYPE_FILE || pi.size > max) return -1;
    void *d = SDL_LoadFile(from, &len);
    int rc = d ? as_save(to, d, len) : -1;
    SDL_free(d);
    return rc;
}
/* 0.9.3: a set's faces for the menus and the dialogue (docs/orch/PACK-LAYOUT.md "Portraits"): Portraits/<name>.png, Portraits/speakers.txt
 * and those for the menus, Portraits/menu/<name>.png (pixel art) and Portraits/menu-hd/<name>.png (HD heads), go to <set>/portraits/ as they are; runtime/portraits.h reads them there. Names: small letters, digits, hyphens. Not game
 * textures, so nothing is checked against the game's files; a picture too large or with another kind of name is left out */
typedef struct { const char *from, *to; int n; } faces_t;
static SDL_EnumerationResult SDLCALL faces_cb(void *u, const char *dir, const char *name) {
    faces_t *f = u;
    char a[1500], b[1500];
    const size_t l = strlen(name);
    int ok = l > 4 && l < 60 && (!strcmp(name + l - 4, ".png") || !strcmp(name, "speakers.txt"));
    for (size_t i = 0; ok && i + 4 < l; i++) ok = (name[i] >= 'a' && name[i] <= 'z') || (name[i] >= '0' && name[i] <= '9') || name[i] == '-';
    (void)dir;
    if (!ok || f->n >= 96) return SDL_ENUM_CONTINUE;
    snprintf(a, sizeof a, "%s/%s", f->from, name); snprintf(b, sizeof b, "%s/%s", f->to, name);
    if (!f->n) SDL_CreateDirectory(f->to);
    if (copy_file(a, b, 1u << 20) == 0) f->n++;
    return SDL_ENUM_CONTINUE;
}
/* ---- the own set ---- */
typedef struct { const char *from, *to; char *made; int depth, styles; } cp_t;
static SDL_EnumerationResult SDLCALL cp_cb(void *u, const char *dir, const char *name) {
    cp_t *c = u;
    char a[1600], b[1600], ln[120];
    (void)dir;
    if (as_failed()) return SDL_ENUM_FAILURE;
    snprintf(a, sizeof a, "%s/%s", c->from, name); snprintf(b, sizeof b, "%s/%s", c->to, name);
    /* links are followed: an artist's art folder may be a link to their working folder (12-21), and what it shows must not be lost when the old
     * folder goes (rm_tree takes the link away, never what it points to). So only the files the game reads, and no folders but the two styles */
    if (is_dir(a)) {
        static const char *const part[] = {"art", "fonts", "styles", "variants"};  /* (c120, groups.txt and the records are made anew) */
        int ok = c->depth == 1 && c->styles && (!strcmp(name, "thin") || !strcmp(name, "thick"));
        for (int i = 0; i < 4 && !c->depth; i++) ok |= !strcmp(name, part[i]);
        if (!ok) return SDL_ENUM_CONTINUE;
        cp_t s = {a, b, c->made, c->depth + 1, c->styles || !strcmp(name, "styles")};
        SDL_CreateDirectory(b);
        SDL_EnumerateDirectory(a, cp_cb, &s);
    } else if (c->depth && is_file(a) && (ends_ci(name, ".png") || ends_ci(name, ".ttf") || ends_ci(name, ".otf") || ends_ci(name, ".csv"))) {
        snprintf(ln, sizeof ln, "\n%.100s\n", name);
        if ((c->made && c->depth == 1 && strstr(c->made, ln))) return SDL_ENUM_CONTINUE;  /* a strip made from a sheet: made again */
        size_t len = 0;
        void *d = SDL_LoadFile(a, &len);
        if (!d || as_save(b, d, len)) { if (!d) as_fail("cannot read", a); }
        SDL_free(d);
    }
    return SDL_ENUM_CONTINUE;
}
#define OWN_MADE "made-strips.txt"  /* the menu strips the import made from the own character sheets: "\n<file>\n" each */
static void own_copy(const char *from, const char *to) {  /* one folder of own art over what is in to */
    char p[1500], q[1500];
    if (font_in(from, p, sizeof p)) { snprintf(q, sizeof q, "%s/fonts", to); rm_tree(q); }  /* one font: the later one */
    snprintf(p, sizeof p, "%s/" OWN_MADE, from);
    cp_t c = {from, to, SDL_LoadFile(p, NULL), 0, 0};
    SDL_EnumerateDirectory(from, cp_cb, &c);
    SDL_free(c.made);
}
static void own_start(const char *to) {  /* the own pictures there are, into the new folder; the later import wins (an older version may have run in between) */
    char o[1300], a[1400], b[1400];
    own_dir(o, sizeof o);
    snprintf(a, sizeof a, "%s/import.txt", o); snprintf(b, sizeof b, "%s/import.txt", custom_dir());
    const int own = is_file(a), first = first_is_own(), last = first && mtime_of(b) > mtime_of(a);
    if (first && !last) own_copy(custom_dir(), to);
    if (own) own_copy(o, to);
    if (first && last) own_copy(custom_dir(), to);
}
static int pixpack_cat_of_file(const char *f) { char n[96]; snprintf(n, sizeof n, "%.*s", (int)strcspn(f, "."), f); return pixpack_cat_of(n); }
typedef struct { nset_t had; SDL_IOStream *out; } strips_t;
static int is_strip(const char *n) { size_t l = strlen(n); return l > 6 && !strcmp(n + l - 6, "_1.png") && pixpack_cat_of_file(n) == PXC_PORTRAIT; }
static SDL_EnumerationResult SDLCALL strips_cb(void *u, const char *dir, const char *name) {
    strips_t *s = u;
    char l[120];
    (void)dir;
    if (!is_strip(name)) return SDL_ENUM_CONTINUE;
    if (!s->out) nset_add(&s->had, name);
    else if (!nset_has(&s->had, name)) as_write(s->out, l, (size_t)snprintf(l, sizeof l, "\n%.100s\n", name));
    return SDL_ENUM_CONTINUE;
}
/* Two small files of the own set. Set.txt: its name for versions before 0.9.3 (this one knows it). show.txt: the kinds that are to show it
 * (settings_own_import), until the settings have it (custom_own_shown): an import that is cut off, or a game closed right after it, is caught up on
 * at the next start */
#define OWN_SHOW "show.txt"
static int own_notes(const char *set, unsigned fresh, unsigned moved) {
    static const char t[] = "id=" PXSET_OWN "\nname=Your pixel art\norder=1000\n";
    char p[1500], l[64], *old;
    unsigned a = 0, b = 0;
    snprintf(p, sizeof p, "%s/Set.txt", set);
    if (as_save(p, t, sizeof t - 1)) return -1;
    snprintf(p, sizeof p, "%s/" OWN_SHOW, set);
    if ((old = SDL_LoadFile(p, NULL)) && sscanf(old, "%u %u", &a, &b) == 2) { fresh |= a; moved |= b; }
    SDL_free(old);
    if (!(fresh | moved)) return 0;
    return as_save(p, l, (size_t)snprintf(l, sizeof l, "%u %u\n", fresh, moved));
}
int custom_own_pending(unsigned *fresh, unsigned *moved) {
    char d[1300], p[1400];
    *fresh = *moved = 0;
    snprintf(p, sizeof p, "%s/" OWN_SHOW, own_dir(d, sizeof d));
    char *t = SDL_LoadFile(p, NULL);
    const int ok = t && sscanf(t, "%u %u", fresh, moved) == 2;
    SDL_free(t);
    return ok;
}
void custom_own_shown(void) {
    char d[1300], p[1400];
    snprintf(p, sizeof p, "%s/" OWN_SHOW, own_dir(d, sizeof d));
    if (is_file(p)) SDL_RemovePath(p);
}
static void own_finish(void *obb, const char *to) {  /* the menu strips and the recoloured copies, for all own pictures */
    char ad[1400], p[1400];
    strips_t s = {{0}, NULL};
    snprintf(ad, sizeof ad, "%s/art", to);
    SDL_EnumerateDirectory(ad, strips_cb, &s);
    pix2010_portraits(obb, ad, NULL);
    snprintf(p, sizeof p, "%s/" OWN_MADE, to);
    if ((s.out = as_open(p))) { SDL_EnumerateDirectory(ad, strips_cb, &s); as_close(s.out); }
    nset_free(&s.had);
    snprintf(p, sizeof p, "%s/c120", to);
    pix2010_colours_art(obb, ad, p);
}
static SDL_EnumerationResult SDLCALL kinds_cb(void *u, const char *dir, const char *name) {
    (void)dir;
    if (ends_ci(name, ".png")) *(unsigned *)u |= 1u << pixpack_cat_of_file(name);
    return SDL_ENUM_CONTINUE;
}
static unsigned kinds_in(const char *set) {
    char p[1400];
    unsigned k = 0;
    snprintf(p, sizeof p, "%s/art", set);
    if (is_dir(p)) SDL_EnumerateDirectory(p, kinds_cb, &k);
    return k & ~(1u << PXC_OTHER);
}
static void own_parent(void) { char p[1300]; snprintf(p, sizeof p, "%s/custom.sets", datadir_root()); SDL_CreateDirectory(p); }
/* before a pack takes custom/: own pictures an older version left there go to the own set. Nothing is deleted here: a rename, or a copy that is
 * complete before it is used. *moved = by the rename (the caller puts it back when the pack does not come after all). 0 = custom/ is free to be replaced */
static int own_keep_first(custom_report_t *r, int *moved) {
    char o[1300], tmp[1400], p[1400], q[1400];
    *moved = 0;
    if (!first_is_own()) return 0;
    const unsigned kinds = first_was_pack() ? 0 : kinds_in(custom_dir());  /* (an old pack is kept too, but what shows is the new one) */
    own_dir(o, sizeof o);
    own_parent();
    if (!SDL_GetPathInfo(o, NULL)) {
        if (own_notes(custom_dir(), 0, kinds) || as_move(custom_dir(), o)) return -1;
        *moved = 1;
    } else {
        snprintf(tmp, sizeof tmp, "%s.new", o);
        rm_tree(tmp);
        SDL_CreateDirectory(tmp);
        void *obb = pix2010_game_obb();
        if (!obb) return -1;
        own_start(tmp);
        own_finish(obb, tmp);
        ffobb_close(obb);
        snprintf(p, sizeof p, "%s/import.txt", custom_dir()); snprintf(q, sizeof q, "%s/import.txt", tmp);
        copy_file(p, q, 65536);
        own_notes(tmp, 0, kinds);
        if (as_failed() || as_swap(o, custom_rm_tree)) { rm_tree(tmp); return -1; }
        groups_in(o, 1);
    }
    r->own_moved = kinds;
    rt_log("custom: your own pictures from before are kept as a set of their own (custom.sets/own)\n");
    return 0;
}
/* the files of one set in the folder src, to its own folder: custom/, or custom.sets/<id>/ when the Set.txt next to its Inventory.csv names a
 * further set. inner: a zip inside a pack, which must be a further set. pick: for the record */
static int import_set(const char *src, const char *pick, int inner, custom_report_t *r, artset_t *id) {
    char tmp[1400], setd[1300], p[1400];
    memset(r, 0, sizeof *r);
    memset(id, 0, sizeof *id);
    flist_t fl = {0};
    fl.base = strlen(src);
    SDL_EnumerateDirectory(src, list_cb, &fl);
    qsort(fl.p, (size_t)fl.n, sizeof *fl.p, cmp_str);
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
    char base[1300] = "";
    if (inv) {
        snprintf(base, sizeof base, "%s/%.*s", src, (int)(strrchr(inv, '/') ? strrchr(inv, '/') - inv : 0), inv);
        if (!strrchr(inv, '/')) snprintf(base, sizeof base, "%s", src);
        snprintf(p, sizeof p, "%s/Set.txt", base);
        if (artset_read(p, id)) memset(id, 0, sizeof *id);
    }
    const int bad_id = !strcmp(id->id, PXSET_MIXED) || !strcmp(id->id, PXSET_IMODE) || !strcmp(id->id, PXSET_OWN), further = id->id[0] && !bad_id && strcmp(id->id, PXSET_FIRST);
    const int own = !id->id[0] || bad_id;  /* no pack: the player's own */
    if (inner && !further) { list_free(&fl); return fail(r, "An art set inside the pack has no usable Set.txt."); }
    artset_dir(own ? PXSET_OWN : further ? id->id : PXSET_FIRST, setd, sizeof setd);
    snprintf(tmp, sizeof tmp, "%s.new", setd);
    r->own = own;
    void *obb = pix2010_game_obb();
    if (!obb) { list_free(&fl); return fail(r, "The game files could not be read."); }
    rm_tree(tmp);
    if (own) own_parent();
    snprintf(p, sizeof p, "%s/art", tmp);
    SDL_CreateDirectory(p);
    if (own) own_start(tmp);  /* what is there stays; the new pictures go over it */
    if (inv) {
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
            pct(20 + 75 * ++row / (rows ? rows : 1));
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
        for (int k = 0; k < 2 && !further; k++) {  /* (the styles and the font: of the first set only) */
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
                /* the size first: a damaged or made-up picture is not decoded into gigabytes */
                const int sz = sd0 && fd0 && stbi_info_from_memory(sd0, (int)sl, &iw, &ih, &nn) && iw == 256 && ih == 256 && stbi_info_from_memory(fd0, (int)fl2, &fw, &fh, &nn) && fw == 32 && fh == 32;
                uint8_t *sp = sz ? stbi_load_from_memory(sd0, (int)sl, &iw, &ih, &nn, 4) : NULL, *fp = sz ? stbi_load_from_memory(fd0, (int)fl2, &fw, &fh, &nn, 4) : NULL;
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
            pct(20 + 75 * (i + 1) / fl.n);
            if (!ends_ci(fl.p[i], ".png") || !strncmp(fl.p[i], "Review/", 7) || strstr(fl.p[i], "/Review/")) continue;
            char nm[96];
            stem_of(fl.p[i], nm, sizeof nm);
            snprintf(p, sizeof p, "%s/%s", src, fl.p[i]);
            take_picture(obb, p, nm, NULL, kind_of(nm), tmp, r, &done);
        }
    }
    if (own) {
        for (int i = 0; i < done.n; i++) {  /* a new sheet without a strip of its own: the strip of the old one goes, it is made from the new sheet */
            char st[100];
            const int c = pixpack_cat_of(done.name[i]);
            r->own_new |= 1u << c;
            snprintf(st, sizeof st, "%.90s_1", done.name[i]);
            if (pixpack_cat_of(st) == PXC_PORTRAIT && !nset_has(&done, st)) { snprintf(p, sizeof p, "%s/art/%s.png", tmp, st); SDL_RemovePath(p); }
        }
        r->own_new &= ~(1u << PXC_OTHER);
        own_finish(obb, tmp);
    } else {   /* issue #18 (owner 12-20): the menu / save-list strips (fldchr<id>_<k>_1) from the set's character sheets, where it has none */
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
    for (int i = 0; i < fl.n && !further; i++) {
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
        if (own) rm_tree(fd);  /* (one font: the new one) */
        SDL_CreateDirectory(fd);
        snprintf(dst, sizeof dst, "%s/%s", fd, b ? b + 1 : fl.p[i]);
        if (d && as_save(dst, d, len) == 0) { snprintf(r->font, sizeof r->font, "%s", fam[0] ? fam : (b ? b + 1 : fl.p[i])); r->font_chars = nc; }
        SDL_free(d);
    }
    list_free(&fl);
    nset_free(&done); nset_free(&keep);
    if (id->id[0] && !bad_id) {
        static const char *const txt[2] = {"Set.txt", "Credits.txt"};
        for (int i = 0; i < 2; i++) { char q[1400]; snprintf(p, sizeof p, "%s/%s", base, txt[i]); snprintf(q, sizeof q, "%s/%s", tmp, txt[i]); copy_file(p, q, 65536); }
        char fa[1400], fb[1400];
        snprintf(fa, sizeof fa, "%s/Portraits", base); snprintf(fb, sizeof fb, "%s/portraits", tmp);
        faces_t fc = {fa, fb, 0};
        if (is_dir(fa)) SDL_EnumerateDirectory(fa, faces_cb, &fc);
        char ma[1500], mb[1500];
        int more[2] = {0};
        for (int i = 0; i < 2 && fc.n; i++) {
            snprintf(ma, sizeof ma, "%s/menu%s", fa, i ? "-hd" : ""); snprintf(mb, sizeof mb, "%s/menu%s", fb, i ? "-hd" : "");
            faces_t mc = {ma, mb, 0};
            if (is_dir(ma)) SDL_EnumerateDirectory(ma, faces_cb, &mc);
            more[i] = mc.n;
        }
        if (fc.n) rt_log("custom: %d faces (portraits), %d small ones and %d HD ones for the menus of the set %s\n", fc.n, more[0], more[1], id->id);
    }
    if (!r->total && !r->font[0] && !as_failed()) { rm_tree(tmp); return fail(r, "No pictures or fonts this game uses were found there."); }
    /* the record: what was used and skipped (the summary shows the first names) */
    char rec[8192];
    int o = snprintf(rec, sizeof rec, "source %.1300s\npictures %d\nmap variants %d\nmenu styles %d\n", pick, r->total, r->nvariants, r->nstyles);
    for (int k = 0; k < CUSTOM_KINDS; k++) o += snprintf(rec + o, sizeof rec - (size_t)o, "  %s %d\n", k_kind[k], r->n[k]);
    o += snprintf(rec + o, sizeof rec - (size_t)o, "font %s (%d characters)\nkept %d: %s\nheld %d: %s\nunknown %d: %s\nsize %d: %s\ndamaged %d: %s\nmissing %d: %s\n",
                  r->font[0] ? r->font : "none", r->font_chars, r->nkept, r->kept, r->nheld, r->held, r->nunknown, r->unknown, r->nsize, r->size, r->ndamaged, r->damaged,
                  r->nmissing, r->missing);
    if (own) {
        const int older = first_is_own() && !first_was_pack();
        unsigned a, b;
        if (custom_own_pending(&a, &b)) { r->own_new |= a; r->own_moved |= b; }  /* (of an import that was cut off) */
        if (older) r->own_moved |= kinds_in(custom_dir());
        own_notes(tmp, r->own_new, r->own_moved);
    }
    snprintf(p, sizeof p, "%s/import.txt", tmp);
    as_save(p, rec, (size_t)o);
    /* Fable B1 / B10: a write that failed anywhere above, or a swap that did not work, leaves the old set as it was */
    if (as_failed()) { rm_tree(tmp); return fail(r, AS_NO_WRITE); }
    int moved = 0;
    char od[1300];
    if (!own && !further && own_keep_first(r, &moved)) { rm_tree(tmp); return fail(r, as_failed() ? AS_NO_WRITE : AS_NO_SWAP); }
    if (as_swap(setd, custom_rm_tree)) {
        if (moved && as_move(own_dir(od, sizeof od), setd) == 0) {  /* as it was, without the two notes */
            r->own_moved = 0;
            snprintf(p, sizeof p, "%s/Set.txt", setd); SDL_RemovePath(p);
            snprintf(p, sizeof p, "%s/" OWN_SHOW, setd); SDL_RemovePath(p);
        }
        rm_tree(tmp);
        return fail(r, AS_NO_SWAP);
    }
    if (moved) groups_in(own_dir(od, sizeof od), 0);
    if (own && first_is_own()) {  /* all of it is in the own set now: the old folder can go */
        rm_tree(custom_dir());
        rt_log("custom: your own pictures from before are in the own set too\n");
    }
    groups_in(setd, 1);  /* owner 12-21: each picture against the i-mode conversion, in the log (the i-mode part of one import runs first) */
    pct(100);
    if (further) rt_log("custom: the art set %s (%s)\n", id->id, id->name);
    rt_log("custom: imported %d pictures, font \"%s\"; skipped kept %d held %d unknown %d size %d damaged %d missing %d\n", r->total, r->font, r->nkept, r->nheld,
           r->nunknown, r->nsize, r->ndamaged, r->nmissing);
    return 0;
}

/* a pack's further sets (docs/orch/PACK-LAYOUT.md): Sets/<name>.zip, each a zip of its own, and the list Sets/Mixed.txt. src: the pack's folder */
typedef struct { char zip[16][700], mixed[700], rows[700]; int n; size_t base; } inner_t;
static int in_sets(const char *rel) {  /* Sets/<file>, or one folder deeper (a folder around the pack) */
    const char *s = strchr(rel, '/');
    if (s && strncmp(rel, "Sets/", 5)) { rel = s + 1; s = strchr(rel, '/'); }
    return s && !strncmp(rel, "Sets/", 5) && !strchr(s + 1, '/');
}
static void inner_find(const char *src, inner_t *in) {
    flist_t fl = {0};
    memset(in, 0, sizeof *in);
    fl.base = strlen(src);
    SDL_EnumerateDirectory(src, list_cb, &fl);
    qsort(fl.p, (size_t)fl.n, sizeof *fl.p, cmp_str);
    const char *first = NULL;
    for (int i = 0; i < fl.n; i++) {
        if (strlen(fl.p[i]) >= sizeof in->mixed || !in_sets(fl.p[i])) continue;
        const char *b = strrchr(fl.p[i], '/') + 1;
        if (!first) first = fl.p[i];
        if (strncmp(fl.p[i], first, (size_t)(strrchr(first, '/') - first) + 1)) continue;  /* (a folder with several packs in it: one of them) */
        if (ends_ci(b, ".zip") && in->n < 16) snprintf(in->zip[in->n++], sizeof in->zip[0], "%s", fl.p[i]);
        else if (!strcmp(b, "Mixed.txt") && !in->mixed[0]) snprintf(in->mixed, sizeof in->mixed, "%s", fl.p[i]);
        else if (!strcmp(b, "Rows.txt") && !in->rows[0]) snprintf(in->rows, sizeof in->rows, "%s", fl.p[i]);
    }
    list_free(&fl);
}
/* Mixed.txt checked line by line and written anew: "default=<set id>", "<picture>=<set id>"; rows: Rows.txt beside it ("" = none), kept as it is up to
 * 4 KB (artsets.c reads it with its own rules; it goes with the mix) */
static int import_mixed(const char *file, const char *rows) {
    char setd[1300], tmp[1400], p[1400];
    SDL_PathInfo pi;
    size_t len = 0;
    if (!SDL_GetPathInfo(file, &pi) || pi.size > (1u << 20)) return -1;
    char *t = SDL_LoadFile(file, &len);
    if (!t) return -1;
    artset_dir(PXSET_MIXED, setd, sizeof setd);
    snprintf(tmp, sizeof tmp, "%s.new", setd);
    rm_tree(tmp);
    SDL_CreateDirectory(tmp);
    snprintf(p, sizeof p, "%s/Mixed.txt", tmp);
    SDL_IOStream *io = as_open(p);
    int lines = 0, bad = 0;
    for (char *l = t, *nx; io && l && *l; l = nx) {
        nx = strpbrk(l, "\r\n");
        if (nx) *nx++ = 0;
        if (!strncmp(l, "\xef\xbb\xbf", 3)) l += 3;
        char *v = strchr(l, '='), out[120];
        if (!v) continue;
        *v++ = 0;
        if (!strcmp(l, "id") || !strcmp(l, "name")) continue;
        if (!good_name(l) || strlen(l) >= 40 || !artset_id_ok(v) || !strcmp(v, PXSET_MIXED) || !strcmp(v, PXSET_IMODE) || !strcmp(v, PXSET_OWN)) { bad++; continue; }
        as_write(io, out, (size_t)snprintf(out, sizeof out, "%s=%s\n", l, v));
        lines++;
    }
    SDL_free(t);
    int rc = !io || as_close(io) || as_failed() || !lines;
    if (!rc && *rows && SDL_GetPathInfo(rows, &pi) && pi.type == SDL_PATHTYPE_FILE && pi.size <= 4096 && (t = SDL_LoadFile(rows, &len))) {
        snprintf(p, sizeof p, "%s/Rows.txt", tmp);
        io = as_open(p);
        if (io) { as_write(io, t, len); as_close(io); }
        SDL_free(t);
        rc = as_failed();
    }
    if (rc || as_swap(setd, custom_rm_tree)) { rm_tree(tmp); return -1; }
    rt_log("custom: Mixed: %d lines%s\n", lines, bad ? " (some were not usable)" : "");
    return 0;
}
int custom_import_part(const char *pick, custom_report_t *r) {
    memset(r, 0, sizeof *r);
    g_pc0 = 0; g_pcn = 100;
    pct(0);
    if (!pick || !*pick) return fail(r, "Nothing was chosen.");
    if (datadir_open() != 0) return fail(r, "The data folder could not be opened.");
    if (!pix2010_game_ready()) return fail(r, "Import the game files first: the import checks each picture against them.");
    const char *root = datadir_root();
    char src[1300], unz[1300], err[300] = "";
    snprintf(unz, sizeof unz, "%s/custom.unzip", root);
    rm_tree(unz);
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
    {   /* an import that was cut off between its two renames: what was there goes back first, the own pictures are read from it */
        char od[1300];
        as_recover(custom_dir(), custom_rm_tree);
        as_recover(own_dir(od, sizeof od), custom_rm_tree);
    }
    static inner_t in;
    artset_t id;
    inner_find(src, &in);
    g_pcn = 100 / (1 + in.n);
    int rc = import_set(src, pick, 0, r, &id);
    if (!rc) { r->nsets = 1; snprintf(r->set[0].name, sizeof r->set[0].name, "%s", id.name[0] ? id.name : ""); r->set[0].total = r->total; }
    for (int i = 0; i < in.n && !as_failed(); i++) {
        static custom_report_t q;
        char z[2100], d[1300];
        g_pc0 = (i + 1) * g_pcn;
        snprintf(z, sizeof z, "%s/%s", src, in.zip[i]);
        snprintf(d, sizeof d, "%s/custom.set-unzip", root);  /* (never a name from the pack) */
        rm_tree(d);
        as_begin();
        int bad = unzip_all(z, d, err, sizeof err) ? fail(&q, err) : import_set(d, strrchr(in.zip[i], '/') + 1, 1, &q, &id);
        rm_tree(d);
        if (bad) {
            r->nsetbad++;
            if (!r->seterr[0]) snprintf(r->seterr, sizeof r->seterr, "%.80s: %.200s", strrchr(in.zip[i], '/') + 1, q.error);
            continue;
        }
        if (rc) { *r = q; r->nsets = 0; rc = 0; }  /* (a pack with nothing but further sets) */
        /* named on the last page: the sets offered as a choice, and an artist's own one that only the mix uses (PowerPanda's; not "Mix tiles") */
        if ((!id.hidden || (id.name[0] && !strcmp(id.name, id.maker))) && r->nsets < CUSTOM_SETS) { snprintf(r->set[r->nsets].name, sizeof r->set[0].name, "%s", id.name); r->set[r->nsets++].total = q.total; }
    }
    if (!rc && in.mixed[0] && !as_failed()) {
        char z[2100], rows[2100] = "";
        snprintf(z, sizeof z, "%s/%s", src, in.mixed);
        if (in.rows[0]) snprintf(rows, sizeof rows, "%s/%s", src, in.rows);
        as_begin();
        r->mixed = import_mixed(z, rows) == 0;
    }
    rm_tree(unz);
    g_pc0 = 0; g_pcn = 100;
    pct(100);
    return rc;
}
int custom_import(const char *pick, custom_report_t *r) { custom_begin(); return custom_import_part(pick, r); }
