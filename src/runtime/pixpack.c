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
int pixpack_on(void) { return g_dir[0] != 0; }
/* settings: on = the folder the host found (FFD_PIXEL_DIR: <data dir>/pixel2010 once imported; both engines read it) */
void pixpack_setting(int on) {
    const char *d = getenv("FFD_PIXEL_DIR");
    pixpack_set(on && d && *d ? d : NULL);
}

void pixpack_tag(const char *name) {
    g_tag[0] = 0;
    if (!g_dir[0] || !name) return;
    size_t n = strnlen(name, sizeof g_tag);
    if (n == 0 || n >= sizeof g_tag) return;
    memcpy(g_tag, name, n + 1);
}
void pixpack_untag(void) { g_tag[0] = 0; }

/* ---- the rule: which draws use the pack. Owner 12-16: C at 95 % (the default; FFD_PIX_RULE / FFD_PIX_THRESH only for test shots) ----
 *   A: tiles + field characters on maps whose drawn tiles are all 2010 art (manifest "map" lines), else the 1.2.0 art
 *   B: everywhere, gaps from half-size 1.2.0 art (chips, whole sheets, characters)
 *   C: as A on maps at least FFD_PIX_THRESH % covered (default 95), their few 1.2.0-only chips at half size
 * Monsters, and characters outside the field (battle), always use the pack. */
static char g_rule = 'C';
static int g_thresh = 95, g_in_field, g_field_ok;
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
    if (!g_dir[0]) return 0;
    if (kind == PIX_MON) return 1;
    if (!g_in_field) return 1;  /* battles, menus over no field */
    if (!g_field_ok) return 0;
    if (!is_auto) return 1;
    if (kind == PIX_CHARA) return 0;  /* owner 12-16: never a half-size character (an older pack may hold some): the 1.2.0 sprite */
    return g_rule == 'B';
}

/* the image for the tagged upload (w x h = the texture the game uploads), malloc'd RGBA; NULL = the game's own pixels. Clears the tag */
uint8_t *pixpack_take(int w, int h, int *kind, int *is_auto) {
    if (!g_tag[0] || !g_dir[0]) return NULL;
    char name[64], path[1200];
    snprintf(name, sizeof name, "%s", g_tag);
    g_tag[0] = 0;
    char *dot = strrchr(name, '.');
    if (dot && !strcmp(dot, ".dat")) *dot = 0;
    for (const char *p = name; *p; p++)  /* a plain file name only */
        if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '_')) return NULL;
    snprintf(path, sizeof path, "%s/%s.png", g_dir, name);
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    uint8_t *file = NULL;
    long len = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
    if (len > 0 && len < (64L << 20) && fseek(f, 0, SEEK_SET) == 0 && (file = malloc((size_t)len)) && fread(file, 1, (size_t)len, f) != (size_t)len) { free(file); file = NULL; }
    fclose(f);
    int iw = 0, ih = 0, n = 0;
    uint8_t *px = file ? stbi_load_from_memory(file, (int)len, &iw, &ih, &n, 4) : NULL;
    free(file);
    if (g_log < 0) { const char *e = getenv("FFD_PIXPACK_LOG"); g_log = e && *e && *e != '0'; }
    if (!px || iw != w || ih != h) {
        if (g_log) rt_log("pixpack: %s %s (%dx%d, texture %dx%d)\n", name, px ? "size differs: 1.2.0 art" : "unreadable", iw, ih, w, h);
        if (px) stbi_image_free(px);
        return NULL;
    }
    uint8_t *out = malloc((size_t)w * h * 4);
    if (out) memcpy(out, px, (size_t)w * h * 4);
    stbi_image_free(px);
    *kind = !strncmp(name, "mc", 2) ? PIX_TILE : !strncmp(name, "fldchr", 6) ? PIX_CHARA : !strncmp(name, "mon", 3) ? PIX_MON : PIX_OTHER;
    srcrow_t key, *r;
    snprintf(key.name, sizeof key.name, "%s", name);
    r = g_src ? bsearch(&key, g_src, (size_t)g_nsrc, sizeof *g_src, cmp_src) : NULL;
    *is_auto = r && r->src == 'a';
    g_ovw = r ? r->ow : 0; g_ovh = r ? r->oh : 0;
    if (g_log && out) rt_log("pixpack: %s %dx%d%s\n", name, w, h, *is_auto ? " (half-size 1.2.0)" : "");
    return out;
}
