/* Small pictures of the game in a chosen look (lookpic.h). A picture is a piece of one of the game's maps with a figure on it, put together here from the
 * map file, its two tile sheets and the figure's sheet, or a scene of sheet pieces at the places where the game draws them: the game itself does not have to run. Each sheet is the one the game would show with that choice
 * (pixpack_example: a picture the art does not have is 1.2.0's, as in the game). Both versions have the same maps and sheets. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>
#include "lookpic.h"
#include "settings.h"
#include "../runtime/wsaxis.h"  /* PIXBG_* */
#include "../third_party/stb/stb_image.h"
#include "../runtime/edgeload.h"
#include "../runtime/jobart.h"
#include "../runtime/pixpack.h"
#include "../runtime/testhooks.h"
#include "../runtime/tilefill.h"

enum { CELL = 32, FIG = 50, FIG_X = -9, FIG_Y = -17 };  /* a map cell; a figure's picture, and where it stands from the cell's corner (as FieldClass::DrawChara does) */
/* the places: scenario, map, the middle of the picture in cells, the figure's sheet, picture (column, row) and cell. 0-500 = the first town */
typedef struct { int sc, map; float x, y; int fig, fc, fr, fx, fy, across; } place_t;  /* across: the art's pixels across the picture, about; 0 = 166, ten cells */
static const place_t k_place = {0, 500, 31, 31, 13, 0, 0, 32, 30}, k_cave = {0, 900, 23.5f, 20, 13, 0, 0, 23, 21},
    k_talk = {0, 500, 31, 32.5f, 19, 0, 0, 32, 30, 320},  /* (the message window lies over the lower part) */
    k_world = {0, 1, 69.5f, 66, 13, 0, 0, 69, 65, 320};  /* the first world: a castle, a town, a forest and a river around the party */
enum { HERO_FIG = 13 };  /* the party's figures: sheet 13 + the member's number, their first clothes */
static const int k_hero[3] = {0, 6, 7};  /* Sol, Diana, Glaive */

/* ---- the map ---- */
typedef struct { int sc, id, w, h, n, set[2], pal[2]; uint16_t *cell[8]; } map_t;
static map_t g_maps[2];  /* the town, the cave */
static map_t *g_m = g_maps;
#define g_map (*g_m)
static uint32_t be(const uint8_t *p, int n) { uint32_t v = 0; while (n--) v = v << 8 | *p++; return v; }
static void map_free(void) { for (int i = 0; i < g_map.n; i++) free(g_map.cell[i]); memset(&g_map, 0, sizeof g_map); g_map.id = -1; }
/* the blob (edgefill.c parse_map): u32 BE size, 4 bytes, W, H, 13 bytes, the number of layers, 7 flags each, the present layers' u16 LE cells (with W * H
 * bytes more per flag 1 and 2), 6 bytes, two times (tile set, palette) */
static int map_parse(const uint8_t *b, size_t size) {
    if (size < 24) return 0;
    const uint32_t info = be(b, 4);
    if (info > size - 4) return 0;
    const uint8_t *e = b + 4 + info, *q = b + 8;
    if (e - q < 18) return 0;
    const int w = (int16_t)be(q, 2), h = (int16_t)be(q + 2, 2);
    q += 17;
    const int nl = *q++;
    if (w <= 0 || h <= 0 || e - q < 7 * nl) return 0;
    const uint8_t *rec = q;
    const size_t cn = (size_t)w * (size_t)h;
    q += 7 * nl;
    g_map.w = w; g_map.h = h;
    for (int l = 0; l < nl; l++, rec += 7) {
        if (!rec[0]) continue;
        const size_t need = 2 * cn + (rec[2] ? cn : 0) + (rec[1] ? cn : 0);
        if ((size_t)(e - q) < need) return 0;
        if (g_map.n < 8) {
            uint16_t *c = malloc(2 * cn);
            if (!c) return 0;
            for (size_t i = 0; i < cn; i++) c[i] = (uint16_t)(q[2 * i] | q[2 * i + 1] << 8);
            g_map.cell[g_map.n++] = c;
        }
        q += need;
    }
    if (e - q < 10) return 0;
    q += 6;
    for (int i = 0; i < 2; i++) { g_map.set[i] = (int8_t)q[2 * i]; g_map.pal[i] = q[2 * i + 1]; }
    return 1;
}
static int map_load(int sc, int id) {
    g_m = &g_maps[id != k_place.map];
    if (g_map.n && g_map.sc == sc && g_map.id == id) return 1;
    map_free();
    void *obb = ffobb_open(edge_obb());
    char nm[32];
    size_t hl = 0, p = 8;
    int ok = 0, seen = 0;
    snprintf(nm, sizeof nm, "mpkh%d.dat", sc);
    uint8_t *h = ffobb_read(obb, nm, &hl);
    const int cs = h && hl > 8 ? h[4] : 0, is = cs ? h[5] : 0, ls = cs ? h[6] : 0, groups = cs ? h[7] : 0;
    for (int g = 0; g < groups && !seen && cs <= 4 && is > 0 && is <= 4 && ls > 0 && ls <= 4 && p + (size_t)cs <= hl; g++) {
        const uint32_t n = be(h + p, cs);
        size_t at = 0, fl = 0;
        p += (size_t)cs;
        for (uint32_t i = 0; i < n && p + (size_t)(is + ls) <= hl; i++, p += (size_t)(is + ls)) {
            const size_t size = be(h + p + is, ls);
            if (!seen && (int)be(h + p, is) == id) {
                seen = 1;
                snprintf(nm, sizeof nm, "mpk%d_%d.dat", sc, g);
                uint8_t *f = ffobb_read(obb, nm, &fl);
                ok = f && at <= fl && size <= fl - at && map_parse(f + at, size);
                free(f);
            }
            at += size;
        }
    }
    free(h);
    ffobb_close(obb);
    if (!ok) { map_free(); return 0; }
    g_map.sc = sc; g_map.id = id;
    return 1;
}

/* ---- the sheets: kept until lookpic_free, the next value needs most of them again ---- */
typedef struct { char name[24], id[PXSET_ID]; int src, w, h, pixel, lay, iw, ih; uint8_t *px; } sheet_t;  /* lay, iw, ih: a battle background's layout (wsaxis.h PIXBG_*) */
static sheet_t g_sheet[16];  /* (more than one picture needs) */
static int g_nsheet;
static void sheets_free(void) { for (int i = 0; i < g_nsheet; i++) free(g_sheet[i].px); g_nsheet = 0; }
/* the game's own picture: a job sheet's format, or a plain picture (its texture is the next power of two, the picture at the top left) */
static uint8_t *game_file(const char *file, size_t *len) {
    void *obb = ffobb_open(edge_obb());
    uint8_t *f = ffobb_read(obb, file, len);
    ffobb_close(obb);
    return f;
}
static void texture_size(int pw, int ph, int *w, int *h) {
    for (*w = 1; *w < pw; *w *= 2) {}
    for (*h = 1; *h < ph; *h *= 2) {}
}
static int plain_size(const char *file, int *w, int *h) {  /* a plain picture's texture size, without unpacking it (a battle background takes a frame's time) */
    size_t len = 0;
    int pw = 0, ph = 0, n;
    uint8_t *f = game_file(file, &len);
    const int ok = f && len > 4 && !memcmp(f, "INP", 3) && stbi_info_from_memory(f + 4, (int)len - 4, &pw, &ph, &n);
    free(f);
    if (ok) texture_size(pw, ph, w, h);
    return ok;
}
static uint8_t *game_sheet(const char *file, int *w, int *h) {
    uint8_t *px = jobart_game_sheet(file, w, h), *o = NULL, *f;
    if (px) return px;
    size_t len = 0;
    int pw = 0, ph = 0, n;
    f = game_file(file, &len);
    if (f && len > 4 && !memcmp(f, "INP", 3)) px = stbi_load_from_memory(f + 4, (int)len - 4, &pw, &ph, &n, 4);
    free(f);
    texture_size(pw, ph, w, h);
    if (px && *w <= 1024 && *h <= 1024 && (o = calloc((size_t)*w * (size_t)*h, 4))) for (int y = 0; y < ph; y++) memcpy(o + (size_t)y * (size_t)*w * 4, px + (size_t)y * (size_t)pw * 4, (size_t)pw * 4);
    stbi_image_free(px);
    return o;
}
static const sheet_t *sheet(const char *name, int src, const char *id, int *made) {  /* *made = 1: read now. px NULL = there is none */
    if (src == PXS_ORIG) id = "";
    for (int i = 0; i < g_nsheet; i++) if (g_sheet[i].src == src && !strcmp(g_sheet[i].name, name) && !strcmp(g_sheet[i].id, id)) return &g_sheet[i];
    if (g_nsheet == (int)SDL_arraysize(g_sheet)) sheets_free();
    sheet_t *s = &g_sheet[g_nsheet++];
    memset(s, 0, sizeof *s);
    snprintf(s->name, sizeof s->name, "%s", name); snprintf(s->id, sizeof s->id, "%s", id);
    s->src = src;
    *made = 1;
    char nm[32];
    snprintf(nm, sizeof nm, "%s.dat", name);
    const int tile = !strncmp(name, "mc", 2), known = tile || !strncmp(name, "fldchr", 6);
    uint8_t *own = NULL;
    if (known) { s->w = tile ? 512 : 256; s->h = 512; }
    else if (src == PXS_ORIG || !plain_size(nm, &s->w, &s->h)) own = game_sheet(nm, &s->w, &s->h);  /* the texture's size: the game's own picture tells it */
    if (src != PXS_ORIG && s->w) {
        s->px = pixpack_example(name, src, id, s->w, s->h, g_map.sc, g_map.id, g_map.set, g_map.pal);
        s->pixel = s->px != NULL;
        if (s->px) s->lay = pixpack_bg_layout(&s->iw, &s->ih);
    }
    if (s->px) { free(own); return s; }
    s->px = own ? own : game_sheet(nm, &s->w, &s->h);
    if (s->px && tile) tilefill_sheet(name, s->px, s->w, s->h, 4, NULL);
    return s;
}

/* ---- a picture ---- */
static void over(uint8_t *d, const uint8_t *s) {
    const int a = s[3];
    for (int i = 0; i < 3; i++) d[i] = (uint8_t)((s[i] * a + d[i] * (255 - a) + 127) / 255);
    d[3] = (uint8_t)(a + (d[3] * (255 - a) + 127) / 255);
}
/* what is at (x, y) of a picture W x H, k = output pixels per pixel of it. Pixel art: that pixel, so all of its pixels are alike; else smooth, as the game */
static void pick(const uint8_t *px, int W, const int r4[4], float x, float y, float k, int pixel, uint8_t out[4]) {  /* r4: the piece of it that counts, x0 y0 x1 y1 */
    memset(out, 0, 4);
    if (pixel || k == 1) {
        const int a = (int)floorf(x), b = (int)floorf(y);
        if (a >= r4[0] && b >= r4[1] && a < r4[2] && b < r4[3]) memcpy(out, px + ((size_t)b * (size_t)W + (size_t)a) * 4, 4);
        return;
    }
    const float r = k < 1 ? .5f / k : .5f;  /* half of what one output pixel covers; at least a pixel: between two of them it is a mix */
    float sum[4] = {0}, all = 0;
    for (int b = (int)floorf(y - r); b <= (int)floorf(y + r); b++)
        for (int a = (int)floorf(x - r); a <= (int)floorf(x + r); a++) {
            const float ww = fminf(x + r, (float)a + 1) - fmaxf(x - r, (float)a), hh = fminf(y + r, (float)b + 1) - fmaxf(y - r, (float)b), g = ww * hh;
            if (ww <= 0 || hh <= 0) continue;
            all += g;
            if (a < r4[0] || b < r4[1] || a >= r4[2] || b >= r4[3]) continue;
            const uint8_t *q = px + ((size_t)b * (size_t)W + (size_t)a) * 4;
            const float al = g * q[3];
            for (int i = 0; i < 3; i++) sum[i] += q[i] * al;
            sum[3] += al;
        }
    if (sum[3] <= 0) return;
    for (int i = 0; i < 3; i++) out[i] = (uint8_t)(sum[i] / sum[3] + .5f);
    out[3] = (uint8_t)(sum[3] / all + .5f);
}
/* a picture is drawn row by row, as many rows in one go as fit in this time: the frame's own work needs the rest */
#define ROWS_NS 2500000u
static uint8_t *g_cells;  /* the map's cells of the picture that is being drawn */
static int g_cells_pixel;
static void cells_free(void) { free(g_cells); g_cells = NULL; }
/* into the w pixels from x0 on of `o`, whose rows are `full` pixels: the scale is the whole picture's. From row *row on; *row = h: done */
static int put_together(uint8_t *o, int full, int x0, const place_t *p, const sheet_t *t[2], const sheet_t *fig, int w, int h, int *row, Uint64 until) {
    /* the pixel art's pixels are 2 x 2 of the sheet's: each of them `d` x `d` whole pixels here, and about ten cells across */
    const int across = p->across ? p->across : 166, d = full / across > 0 ? (full + across / 2) / across : 1;
    const float k = (float)d / 2;
    const int bw = (int)ceilf((float)w / k / CELL) + 2, bh = (int)ceilf((float)h / k / CELL) + 2;
    const float left = roundf(p->x * CELL / 2 - (float)w / d / 2) * 2, top = roundf(p->y * CELL / 2 - (float)h / d / 2) * 2;  /* on the art's own grid */
    const int cx = (int)floorf(left / CELL), cy = (int)floorf(top / CELL), W = bw * CELL, H = bh * CELL;
    const int all[4] = {0, 0, W, H}, cell[4] = {p->fc * FIG, p->fr * FIG, (p->fc + 1) * FIG, (p->fr + 1) * FIG};
    const int first = !g_cells;
    if (first && !(g_cells = calloc((size_t)W * (size_t)H, 4))) return 0;
    uint8_t *b = g_cells;
    int pixel = first ? 1 : g_cells_pixel;
    for (int l = 0; l < g_map.n && first; l++)
        for (int y = 0; y < bh; y++)
            for (int x = 0; x < bw; x++) {
                const int mx = cx + x, my = cy + y;
                const uint32_t v = mx >= 0 && my >= 0 && mx < g_map.w && my < g_map.h ? g_map.cell[l][(size_t)my * (size_t)g_map.w + (size_t)mx] : 0;
                if (!v || v >> 8 > 1 || !t[v >> 8] || !t[v >> 8]->px || t[v >> 8]->w != 512 || t[v >> 8]->h != 512) continue;
                const sheet_t *s = t[v >> 8];
                pixel &= s->pixel;
                for (int r = 0; r < CELL; r++)
                    for (int c = 0; c < CELL; c++)
                        over(b + ((size_t)(y * CELL + r) * (size_t)W + (size_t)(x * CELL + c)) * 4, s->px + (((v >> 4 & 15) * CELL + (unsigned)r) * 512u + (v & 15) * CELL + (unsigned)c) * 4);
            }
    g_cells_pixel = pixel;
    const float fx = (float)(p->fx * CELL + FIG_X), fy = (float)(p->fy * CELL + FIG_Y);
    for (; *row < h && SDL_GetTicksNS() < until; ++*row)
        for (int x = 0, y = *row; x < w; x++) {
            const float sx = left + ((float)x + .5f) / k, sy = top + ((float)y + .5f) / k;
            uint8_t *q = o + ((size_t)y * (size_t)full + (size_t)(x0 + x)) * 4, c[4];
            pick(b, W, all, sx - (float)(cx * CELL), sy - (float)(cy * CELL), k, pixel, c);
            memset(q, 0, 4);
            over(q, c);
            q[3] = 255;
            if (!fig->px || sx < fx || sy < fy || sx >= fx + FIG || sy >= fy + FIG) continue;
            pick(fig->px, fig->w, cell, sx - fx + (float)(p->fc * FIG), sy - fy + (float)(p->fr * FIG), k, fig->pixel, c);
            over(q, c);
        }
    if (*row >= h) cells_free();
    return 1;
}

/* the map as small as the game's own small map: each cell one pixel, its mean colour; the middle is the place's */
static void cells_row(uint8_t *o, const place_t *p, const sheet_t *t[2], int w, int h, int y) {
    for (int x = 0; x < w; x++) {
        const int mx = (int)p->x + x - w / 2, my = (int)p->y + y - h / 2;
        unsigned sum[3] = {0}, n = 0;
        for (int l = g_map.n - 1; l >= 0 && !n; l--) {
            const uint32_t v = mx >= 0 && my >= 0 && mx < g_map.w && my < g_map.h ? g_map.cell[l][(size_t)my * (size_t)g_map.w + (size_t)mx] : 0;
            if (!v || v >> 8 > 1 || !t[v >> 8] || !t[v >> 8]->px || t[v >> 8]->w != 512 || t[v >> 8]->h != 512) continue;
            for (int r = 1; r < CELL; r += 2) for (int c = 1; c < CELL; c += 2) {
                const uint8_t *q = t[v >> 8]->px + (((v >> 4 & 15) * CELL + (unsigned)r) * 512u + (v & 15) * CELL + (unsigned)c) * 4;
                if (q[3] > 127) { for (int i = 0; i < 3; i++) sum[i] += q[i]; n++; }
            }
            if (n < 128) { n = 0; memset(sum, 0, sizeof sum); }  /* (mostly see-through: the layer below it counts) */
        }
        uint8_t *q = o + ((size_t)y * (size_t)w + (size_t)x) * 4;
        for (int i = 0; i < 3; i++) q[i] = (uint8_t)(n ? sum[i] / n : 0);
        q[3] = 255;
    }
}
static void hero_row(uint8_t *o, const sheet_t *f, int w, int h, int y) {
    static const int cell[4] = {0, 0, FIG, FIG};
    const float k = (float)w / FIG;
    for (int x = 0; x < w; x++) pick(f->px, f->w, cell, ((float)x + .5f) / k, ((float)y + .5f) * FIG / (float)h, k, f->pixel, o + ((size_t)y * (size_t)w + (size_t)x) * 4);
}

/* ---- a scene ---- */
/* pieces of sheets where the game draws them, in its units (the battle's view is 640 x 384), the first one at the back. The battle is formation 8 of the
 * first town, read off the running game: two Death Flowers and Wood Eyes on grass, against Aigis, Dusk and Alba */
enum { S_FLIP = 1, S_ADD = 2, S_ARROW = 4 };  /* mirrored; added to what is there (fire); the turn arrow: on its side (it points down on its sheet), a little see-through */
typedef struct { const char *name; int sx, sy, sw, sh; float x, y; int how; } layer_t;
typedef struct { int cat; const layer_t *l; int n; float x, y; int across; uint32_t back[2]; } scene_t;  /* the asked category; the middle of the picture; the art's pixels across it; behind it all, top and bottom */
#define FIELD {"btlbg0_0", 0, 0, 650, 398, -4, -7, 0}
#define LAVA {"btlbg2_2", 0, 0, 650, 398, -4, -7, 0}  /* battle backgrounds: every art pack draws this cave in its own way */
#define FLOWERS {"mon41_0", 0, 0, 96, 132, 44, 20, 0}, {"mon41_0", 0, 0, 96, 132, 117, 140, 0}
#define TREE {"mon63_0", 0, 0, 96, 104, 218, 92, 0}
#define PARTY {"fldchr14_0", 0, 150, 50, 50, 375, 55, 0}, {"fldchr15_0", 0, 150, 50, 50, 387, 97, 0}, {"fldchr18_0", 0, 150, 50, 50, 399, 139, 0}
static const layer_t k_foes[] = {FIELD, FLOWERS, TREE}, k_battle[] = {LAVA, FLOWERS, TREE, PARTY},
    k_magic[] = {FIELD, FLOWERS, TREE, PARTY, {"efcimg2_103_0", 192, 0, 64, 64, 199, 135, S_ADD}, {"efcimg2_103_0", 192, 0, 64, 64, 269, 135, S_ADD | S_FLIP}},  /* Fira */
    k_numbers[] = {FIELD, FLOWERS, TREE, PARTY, {"sysimg1_0", 164, 1, 24, 14, 386, 110, S_ARROW}, {"sysimg1_0", 112, 0, 16, 16, 250, 182, 0}, {"sysimg1_0", 48, 0, 16, 16, 266, 182, 0}},
    k_titles[] = {{"efcimg3_%d_0", 0, 0, 320, 160, 0, 0, 0}},
    #define ICON(c, r, x, y) {"sysimg0_0", (x), (y), 16, 16, (c) * 28, (r) * 28, 0}
    k_icons[] = {ICON(0, 0, 0, 0), ICON(1, 0, 64, 16), ICON(2, 0, 224, 16), ICON(3, 0, 32, 32), ICON(4, 0, 96, 32), ICON(5, 0, 128, 32),
                 ICON(0, 1, 0, 48), ICON(1, 1, 64, 48), ICON(2, 1, 96, 48), ICON(3, 1, 192, 48), ICON(4, 1, 224, 48), ICON(5, 1, 0, 64),
                 ICON(0, 2, 176, 96), ICON(1, 2, 192, 96), ICON(2, 2, 208, 96), ICON(3, 2, 0, 112), ICON(4, 2, 16, 112), ICON(5, 2, 32, 112)};
#define SCENE(l) l, (int)SDL_arraysize(l)
static const scene_t k_scene[LP_KINDS] = {
    [LP_MONSTERS] = {PXC_MON, SCENE(k_foes), 196, 132, 190, {0, 0}},
    [LP_BATTLE] = {PXC_BTLBG, SCENE(k_battle), 290, 107, 190, {0, 0}},
    [LP_MAGIC] = {PXC_EFFECT, SCENE(k_magic), 262, 148, 130, {0, 0}},
    [LP_NUMBERS] = {PXC_DIGITS, SCENE(k_numbers), 336, 150, 110, {0, 0}},
    [LP_TITLES] = {PXC_CARDS, SCENE(k_titles), 160, 72, 148, {0xffffff, 0xffffff}},
    [LP_ICONS] = {PXC_ICONS, SCENE(k_icons), 78, 36, 98, {0xa03838, 0x581010}},  /* 0xBBGGRR: the menu window's blue */
};
static int title_card(void) {  /* the first chapter's, by language (Spanish has none of its own: English) */
    switch (settings_language()) { case 0: return 7; case 2: return 11; case 6: return 8; case 7: return 9; case 8: return 109; default: return 10; }
}
static void layer_name(char *out, size_t n, const layer_t *l) { if (strchr(l->name, '%')) snprintf(out, n, "efcimg3_%d_0", title_card()); else snprintf(out, n, "%s", l->name); }
static void scene_row(uint8_t *o, const scene_t *s, const sheet_t *const *sh, int w, int h, int y) {
    const int d = w / s->across > 0 ? (w + s->across / 2) / s->across : 1;
    const float k = (float)d / 2, left = roundf(s->x / 2 - (float)w / d / 2) * 2, top = roundf(s->y / 2 - (float)h / d / 2) * 2;
    uint8_t *const line = o + (size_t)y * (size_t)w * 4;
    for (int x = 0; x < w; x++) {
        for (int i = 0; i < 3; i++) { const int a = s->back[0] >> (8 * i) & 255, b = s->back[1] >> (8 * i) & 255; line[x * 4 + i] = (uint8_t)(a + (b - a) * y / h); }
        line[x * 4 + 3] = 255;
    }
    for (int n = 0; n < s->n; n++) {
        const layer_t *l = &s->l[n];
        const sheet_t *t = sh[n];
        if (!t || !t->px) continue;
        float lx = l->x, ly = l->y, per = 1;  /* per: units per pixel of the sheet */
        int r4[4] = {l->sx, l->sy, l->sx + l->sw, l->sy + l->sh};
        if (t->pixel && t->lay == PIXBG_OWN && t->iw > 0 && t->ih > 0) {  /* 0.9.3: the player's background in the shape of the game's: where pixbg_quads_own puts it */
            lx = (float)((640 - t->iw) / 2 - ((640 - t->iw) / 2 & 1)); ly = (float)((384 - t->ih) / 2 - ((384 - t->ih) / 2 & 1));
            r4[0] = r4[1] = 0; r4[2] = t->iw; r4[3] = t->ih;
        } else if (t->pixel && t->w == PIXBG_W && t->h == PIXBG_H) {  /* a battle background of the art (wsaxis.h) */
            per = 2; lx = 12 - 2 * PIXBG_CX; ly = -72 - 2 * PIXBG_CY;
            r4[0] = r4[1] = 0; r4[2] = PIXBG_W; r4[3] = PIXBG_MAIN;
        }
        const float sw = (float)(r4[2] - r4[0]), sh_ = (float)(r4[3] - r4[1]);
        const int turned = l->how & S_ARROW;
        const float lw = (turned ? sh_ : sw) * per, lh = (turned ? sw : sh_) * per, uy = top + ((float)y + .5f) / k - ly;
        if (uy < 0 || uy >= lh) continue;
        for (int x = 0; x < w; x++) {
            const float ux = left + ((float)x + .5f) / k - lx;
            if (ux < 0 || ux >= lw) continue;
            float tx = ux / per, ty = uy / per;
            if (turned) { const float a = tx; tx = sw - ty; ty = a; }
            if (l->how & S_FLIP) tx = sw - tx;
            uint8_t c[4], *q = line + x * 4;
            pick(t->px, t->w, r4, tx + (float)r4[0], ty + (float)r4[1], k * per, t->pixel, c);
            if (l->how & S_ADD) { for (int i = 0; i < 3; i++) { const int v = q[i] + c[i] * c[3] / 255; q[i] = (uint8_t)(v > 255 ? 255 : v); } continue; }
            if (turned) c[3] = (uint8_t)(c[3] * 160 / 255);
            over(q, c);
        }
    }
}

/* ---- what the pages asked for ---- */
/* what a picture is made of: the source of each category in it (PXC_*; the others stay 0) */
typedef struct { int src[PXC_COUNT]; char id[PXC_COUNT][PXSET_ID]; } from_t;
typedef struct { int kind, w, h, lang, state, half, row; from_t f; unsigned key, used, gen; uint8_t *px; } pic_t;  /* state: 1 to be made, 2 there, 3 cannot be made; half: LP_TOWN's first half is done; row: the next one to draw */
static pic_t g_pic[16];
static unsigned g_use, g_gen;
static const pic_t *g_cells_of;  /* whose cells are kept */
static void from(from_t *f, int part, int src, const char *id) {
    f->src[part] = src == PXS_ORIG ? PXS_ORIG : PXS_SET;
    if (src != PXS_ORIG) snprintf(f->id[part], sizeof f->id[part], "%s", id && *id ? id : PXSET_FIRST);
}
static void from_now(from_t *f, int cat) { from(f, cat, g_settings.pixel_mode ? g_settings.pix_src[cat] : PXS_ORIG, settings_art_set(&g_settings, cat)); }  /* as the game shows it now */
lookpic_t lookpic_get(int kind, int src, const char *id, int w, int h) {
    const unsigned key = pixpack_example_key();
    pic_t *old = g_pic, *p = NULL;
    from_t f;
    if (kind < 0 || kind >= LP_KINDS || w < 16 || h < 16 || w > 1920 || h > 1080) return (lookpic_t){0};
    memset(&f, 0, sizeof f);
    const scene_t *sc = &k_scene[kind];
    if (sc->n) {
        for (int i = 0; i < sc->n; i++) { const int c = pixpack_cat_of(sc->l[i].name); if (c != sc->cat) from_now(&f, c); }
        from(&f, sc->cat, src, id);
    }
    else if (kind == LP_TOWN) { from(&f, PXC_TILES, src, id); from_now(&f, PXC_FIELDCHR); }
    else if (kind >= LP_TALK) { if (kind < LP_HERO) from_now(&f, PXC_TILES); if (kind != LP_MINIMAP) from_now(&f, PXC_FIELDCHR); }
    else if (kind == LP_PEOPLE) { from_now(&f, PXC_TILES); from(&f, PXC_FIELDCHR, src, id); }
    else { from(&f, PXC_TILES, kind == LP_LOOK_PIXEL ? PXS_SET : PXS_ORIG, id); from(&f, PXC_FIELDCHR, kind == LP_LOOK_HD ? PXS_ORIG : PXS_SET, id); }
    const int lang = kind == LP_TITLES ? title_card() : 0;
    for (int i = 0; i < (int)SDL_arraysize(g_pic) && !p; i++) {
        pic_t *q = &g_pic[i];
        if (q->state && q->kind == kind && q->w == w && q->h == h && q->key == key && q->lang == lang && !memcmp(&q->f, &f, sizeof f)) p = q;
        else if (q->used < old->used) old = q;
    }
    if (!p) {
        p = old;
        if (g_cells_of == p) cells_free();
        free(p->px);
        memset(p, 0, sizeof *p);
        p->kind = kind; p->lang = lang; p->f = f; p->w = w; p->h = h; p->key = key; p->state = 1;
    }
    p->used = ++g_use;
    const pic_t *show = p->state == 2 ? p : NULL;
    if (p->state == 1)  /* until it is ready: the one shown before it, so that nothing blinks */
        for (int i = 0; i < (int)SDL_arraysize(g_pic); i++) { const pic_t *q = &g_pic[i]; if (q->state == 2 && q->kind == kind && q->w == w && q->h == h && q->key == key && (!show || q->used > show->used)) show = q; }
    return (lookpic_t){show ? show->px : NULL, w, h, p->state == 1, show ? show->gen : p->gen};
}
int lookpic_step(void) {
    static unsigned key, seen;
    pic_t *p = NULL;
    for (int i = 0; i < (int)SDL_arraysize(g_pic); i++) if (g_pic[i].state == 1 && g_pic[i].used > seen && (!p || g_pic[i].used < p->used)) p = &g_pic[i];  /* only what is still asked for */
    seen = g_use;
    if (!p) return 0;
    if (key != p->key) { sheets_free(); key = p->key; }
    static int logs = -1;
    if (logs < 0) logs = test_getenv("FFD_LOOKPIC_LOG") != NULL;
    const Uint64 t0 = SDL_GetTicksNS(), until = t0 + ROWS_NS;
    const place_t *pl = p->half ? &k_cave : p->kind == LP_TALK ? &k_talk : p->kind == LP_WORLD || p->kind == LP_MINIMAP ? &k_world : &k_place;
    const scene_t *sc = &k_scene[p->kind];
    char what[24] = "map";
    g_m = &g_maps[pl->map != k_place.map];
    int made = !(g_map.n && g_map.sc == pl->sc && g_map.id == pl->map);
    if (!map_load(pl->sc, pl->map)) p->state = 3;
    else if (!made && sc->n) {  /* (the map says which rule the characters follow: pixpack_scene) */
        const sheet_t *t[SDL_arraysize(k_icons)] = {0};
        int asked = 0;
        for (int i = 0; i < sc->n && !made; i++) {
            const int c = pixpack_cat_of(sc->l[i].name);
            layer_name(what, sizeof what, &sc->l[i]);
            t[i] = sheet(what, p->f.src[c], p->f.id[c], &made);
            asked |= c == sc->cat && t[i]->px;
        }
        if (!made) {
            snprintf(what, sizeof what, "picture");
            if (!p->px && asked) p->px = malloc((size_t)p->w * (size_t)p->h * 4);
            for (; p->px && p->row < p->h && SDL_GetTicksNS() < until; p->row++) scene_row(p->px, sc, t, p->w, p->h, p->row);
            if (!p->px) p->state = 3;
            else if (p->row >= p->h) p->state = 2;
        }
    } else if (!made) {
        const sheet_t *t[2] = {0}, *f = NULL;
        for (int i = 0; i < 2 && !made && p->kind < LP_HERO; i++) if (g_map.set[i] >= 0) { snprintf(what, sizeof what, "mc%d_%d", g_map.set[i], g_map.pal[i]); t[i] = sheet(what, p->f.src[PXC_TILES], p->f.id[PXC_TILES], &made); }
        const int hero = p->kind >= LP_HERO && p->kind <= LP_HERO_LAST;
        if (!made && p->kind != LP_MINIMAP) { snprintf(what, sizeof what, "fldchr%d_0", hero ? HERO_FIG + k_hero[p->kind - LP_HERO] : pl->fig); f = sheet(what, p->f.src[PXC_FIELDCHR], p->f.id[PXC_FIELDCHR], &made); }
        if (!made && (hero || p->kind == LP_MINIMAP)) {
            snprintf(what, sizeof what, "picture");
            const int can = hero ? f->px != NULL : t[0] && t[0]->px;
            if (can && !p->px) p->px = malloc((size_t)p->w * (size_t)p->h * 4);
            for (; can && p->px && p->row < p->h && SDL_GetTicksNS() < until; p->row++) { if (hero) hero_row(p->px, f, p->w, p->h, p->row); else cells_row(p->px, pl, t, p->w, p->h, p->row); }
            if (!can || !p->px) p->state = 3;
            else if (p->row >= p->h) p->state = 2;
        } else if (!made) {
            snprintf(what, sizeof what, "picture");
            const int two = p->kind == LP_TOWN, line = p->w / 300 + 1, x0 = p->half ? (p->w + line) / 2 : 0, w = two ? p->half ? p->w - x0 : (p->w - line) / 2 : p->w;
            if (!p->px) p->px = calloc((size_t)p->w * (size_t)p->h, 4);
            if (g_cells_of != p) { cells_free(); g_cells_of = p; }
            if (p->px && two && !p->half && !p->row) memset(p->px, 255, (size_t)p->w * (size_t)p->h * 4);  /* the line between them stays white, as the frame */
            const int ok = p->px && ((t[0] && t[0]->px) || (t[1] && t[1]->px)) && put_together(p->px, p->w, x0, pl, t, f, w, p->h, &p->row, until);
            if (!ok) { free(p->px); p->px = NULL; p->state = 3; }
            else if (p->row >= p->h) { if (two && !p->half) { p->half = 1; p->row = 0; } else p->state = 2; }
        }
    }
    if (p->state != 1) p->gen = ++g_gen;
    if (logs) SDL_Log("lookpic: kind %d %s %.1f ms%s", p->kind, what, (double)(SDL_GetTicksNS() - t0) / 1e6, p->state == 3 ? " (not there)" : "");
    return p->state != 1;
}
void lookpic_free(void) {
    for (int i = 0; i < (int)SDL_arraysize(g_pic); i++) free(g_pic[i].px);
    memset(g_pic, 0, sizeof g_pic);
    cells_free();
    sheets_free();
    for (int i = 0; i < 2; i++) { g_m = &g_maps[i]; map_free(); }
}
