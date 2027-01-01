/* Portraits from the player's art pack (portraits.h). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "portraits.h"
#include "softface.h"
#include "font.h"
#include "testhooks.h"
#include "../gfx/gl1.h"
#include "../third_party/stb/stb_image.h"

void rt_log(const char *fmt, ...);

#define PT_SET "powerpanda"
enum { PT_FILES = 64, PT_NAME = 48, PT_MEMBER = 160, PT_MAX = 1024 /* a picture's longest side */ };
static struct { char name[PT_NAME]; uint32_t tex, grey; int w, h, x0, x1; } g_pt[PT_FILES];  /* x0, x1: the first and last column with something drawn */  /* grey: the same picture without colour, made when first asked for */
static struct { uint32_t tex; soft_face_t s; } g_soft[PT_FILES];  /* g_pt[i] with soft edges, as it was last asked for */
static int g_n, g_dir_ok;
static char g_dir[1200];

/* The folder: <the further sets' folder>/powerpanda/portraits (FFD_SETS_DIR is the host's word for both engines, artsets_env). TEST
 * FFD_PORTRAITS_DIR: another folder, for pictures without an imported pack. */
const char *portraits_dir(void) {
    if (!g_dir_ok) {
        const char *t = test_getenv("FFD_PORTRAITS_DIR"), *s = getenv("FFD_SETS_DIR");
        g_dir[0] = 0;
        if (t && *t) snprintf(g_dir, sizeof g_dir, "%s", t);
        else if (s && *s) snprintf(g_dir, sizeof g_dir, "%s/" PT_SET "/portraits", s);
        struct stat st;  /* only a folder that is there counts: without it nothing of the menu changes */
        if (g_dir[0] && (stat(g_dir, &st) != 0 || !(st.st_mode & S_IFDIR))) g_dir[0] = 0;
        g_dir_ok = 1;
    }
    return g_dir[0] ? g_dir : NULL;
}
static void small_forget(void);
void portraits_forget(void) {
    small_forget();
    for (int i = 0; i < g_n; i++) {
        if (g_pt[i].tex) gl1_delete_textures(1, &g_pt[i].tex);
        if (g_pt[i].grey) gl1_delete_textures(1, &g_pt[i].grey);
        if (g_soft[i].tex) gl1_delete_textures(1, &g_soft[i].tex);
        g_soft[i].tex = 0;
    }
    g_n = 0; g_dir_ok = 0;
}
static uint32_t upload_as(const uint8_t *px, int pw, int ph, int filter) {
    const uint32_t bound = gl1_bound_texture();
    uint32_t t = 0;
    gl1_gen_textures(1, &t);
    if (t) {
        gl1_bind_texture(0xde1, t);
        gl1_tex_image_2d(0xde1, 0, 0x1908, pw, ph, 0x1908, 0x1401, px);
        gl1_tex_parameteri(0xde1, 0x2801, filter); gl1_tex_parameteri(0xde1, 0x2800, filter);
        gl1_tex_parameteri(0xde1, 0x2802, 0x812f); gl1_tex_parameteri(0xde1, 0x2803, 0x812f);  /* clamped */
        gl1_bind_texture(0xde1, bound);
    }
    return t;
}
static uint32_t upload(const uint8_t *px, int pw, int ph) { return upload_as(px, pw, ph, 0x2601 /* linear */); }
static uint8_t *read_px(const char *name, int *pw, int *ph, int *there) {
    char p[1300];
    snprintf(p, sizeof p, "%s/%s", g_dir, name);
    FILE *f = fopen(p, "rb");
    uint8_t *file = f ? malloc(4 << 20) : NULL, *px = NULL;
    const size_t len = file ? fread(file, 1, 4 << 20, f) : 0;
    int k = 0;
    if (f) fclose(f);
    *there = f != NULL;
    if (len > 0 && len < (4 << 20) && stbi_info_from_memory(file, (int)len, pw, ph, &k) && *pw > 0 && *ph > 0 && *pw <= PT_MAX && *ph <= PT_MAX)
        px = stbi_load_from_memory(file, (int)len, pw, ph, &k, 4);
    free(file);
    return px;
}
static uint32_t file_tex(const char *name, int *w, int *h, int grey) {
    if (w) *w = 0;
    if (h) *h = 0;
    if (!name || !*name || strlen(name) >= PT_NAME || strpbrk(name, "/\\") || !portraits_dir()) return 0;
    int i = 0;
    for (; i < g_n; i++) if (!strcmp(g_pt[i].name, name)) break;
    if (i == g_n) {  /* asked for the first time: read once, a missing file is remembered too */
        if (g_n == PT_FILES) return 0;
        snprintf(g_pt[i].name, PT_NAME, "%s", name);
        g_pt[i].tex = 0; g_pt[i].w = g_pt[i].h = 0;
        g_n++;
        int pw = 0, ph = 0, there = 0;
        uint8_t *px = read_px(name, &pw, &ph, &there);
        if (px) {
            g_pt[i].tex = upload(px, pw, ph);
            if (g_pt[i].tex) {
                g_pt[i].w = pw; g_pt[i].h = ph; g_pt[i].x0 = pw; g_pt[i].x1 = -1;
                for (int y = 0; y < ph; y++)
                    for (int x = 0; x < pw; x++)
                        if (px[(y * pw + x) * 4 + 3] >= 64) { if (x < g_pt[i].x0) g_pt[i].x0 = x; if (x > g_pt[i].x1) g_pt[i].x1 = x; }
                if (g_pt[i].x1 < 0) g_pt[i].x0 = 0, g_pt[i].x1 = pw - 1;
            }
            stbi_image_free(px);
        } else if (there) rt_log("portraits: %s is not a picture that can be used (PNG, at most %d x %d): left out\n", name, PT_MAX, PT_MAX);
    }
    if (grey && g_pt[i].tex && !g_pt[i].grey) {  /* without colour (a member who is knocked out): the picture's own light and dark, see-through as it was */
        int pw = 0, ph = 0, there = 0;
        uint8_t *px = read_px(name, &pw, &ph, &there);
        if (px) {
            for (int k = 0; k < pw * ph; k++) {
                const int y = (px[k * 4] * 77 + px[k * 4 + 1] * 150 + px[k * 4 + 2] * 29) >> 8;
                px[k * 4] = px[k * 4 + 1] = px[k * 4 + 2] = (uint8_t)y;
            }
            g_pt[i].grey = upload(px, pw, ph);
            stbi_image_free(px);
        }
    }
    if (w) *w = g_pt[i].w;
    if (h) *h = g_pt[i].h;
    return grey ? g_pt[i].grey : g_pt[i].tex;
}
uint32_t portraits_file(const char *name, int *w, int *h) { return file_tex(name, w, h, 0); }
uint32_t portraits_file_soft(const char *name, const void *soft) {
    const soft_face_t *const s = soft;
    int w = 0, h = 0, i = 0, there = 0;
    const uint32_t plain = file_tex(name, &w, &h, 0);
    if (!plain || w != h) return plain;
    while (i < g_n && strcmp(g_pt[i].name, name)) i++;
    if (i == g_n) return plain;
    if (g_soft[i].tex && !memcmp(&g_soft[i].s, s, sizeof *s)) return g_soft[i].tex;
    if (g_soft[i].tex) gl1_delete_textures(1, &g_soft[i].tex);
    g_soft[i].tex = 0;
    uint8_t *px = read_px(name, &w, &h, &there);
    if (px && w == h) { soft_face(px, w, s); g_soft[i].tex = upload(px, w, h); g_soft[i].s = *s; }
    if (px) stbi_image_free(px);
    return g_soft[i].tex ? g_soft[i].tex : plain;
}
int portraits_file_span(const char *name, float *left, float *right) {
    if (!file_tex(name, NULL, NULL, 0)) return 0;
    for (int i = 0; i < g_n; i++)
        if (!strcmp(g_pt[i].name, name)) { *left = (float)g_pt[i].x0 / (float)g_pt[i].w; *right = (float)(g_pt[i].x1 + 1) / (float)g_pt[i].w; return 1; }
    return 0;
}
int portraits_span(int member, float *left, float *right) {
    char name[24];
    if (member < 0 || member > 99) return 0;
    snprintf(name, sizeof name, "member-%02d.png", member);
    return portraits_file_span(name, left, right);
}
uint32_t portraits_file_grey(const char *name, int *w, int *h) { return file_tex(name, w, h, 1); }
static uint32_t member_tex(int member, int grey) {
    if (member < 0 || member > 99) return 0;
    char name[24];
    int w, h;
    snprintf(name, sizeof name, "member-%02d.png", member);
    const uint32_t t = file_tex(name, &w, &h, grey);
    return t && w == PT_MEMBER && h == PT_MEMBER ? t : 0;  /* (another size: the figure stays, as agreed with B) */
}
uint32_t portraits_tex(int member) { return member_tex(member, 0); }
uint32_t portraits_tex_grey(int member) { return member_tex(member, 1); }

/* ---- the layout's numbers (portraits.h) ---- */
int ctrlui_active(void);
extern int g_menu_faces;  /* host/settings.c: the setting menu_portraits, PT_SPRITES .. PT_HD (it only acts with the pack) */

/* ---- the small pixel portraits, portraits/menu/member-NN.png (PT_SMALL x PT_SMALL). The size: portraits_small_size. One that is
 * no whole multiple: enlarged with hard edges to a whole number of screen pixels an art pixel, then down to the size, which is each screen pixel's exact share of the art under
 * it: at most one mixed pixel between two of the art's */
static struct { uint8_t tried, *px; } g_small[100];
static struct { int member, grey, n, head; uint32_t tex; unsigned used; } g_cut[40];  /* the sizes made; the one unused for longest goes */
static unsigned g_cut_tick;
static int g_there = -1;  /* portraits_small_there: asked for every record a page draws */
static struct { uint8_t tried, *px; int n; } g_head[100];  /* the HD heads for the menus, portraits/menu-hd/member-NN.png */
static int g_heads = -1;
static void small_forget(void) {
    g_there = g_heads = -1;
    for (int i = 0; i < 100; i++) { if (g_small[i].px) stbi_image_free(g_small[i].px); g_small[i].px = NULL; g_small[i].tried = 0; if (g_head[i].px) stbi_image_free(g_head[i].px); g_head[i].px = NULL; g_head[i].tried = 0; }
    for (size_t i = 0; i < sizeof g_cut / sizeof g_cut[0]; i++) { if (g_cut[i].tex) gl1_delete_textures(1, &g_cut[i].tex); g_cut[i].tex = 0; }
}
const uint8_t *portraits_small_px(int member) {
    if (member < 0 || member > 99 || !portraits_dir()) return NULL;
    if (!g_small[member].tried) {
        char name[32];
        int w = 0, h = 0, there;
        g_small[member].tried = 1;
        snprintf(name, sizeof name, "menu/member-%02d.png", member);
        uint8_t *px = read_px(name, &w, &h, &there);
        if (px && (w != PT_SMALL || h != PT_SMALL)) { rt_log("portraits: %s is %d x %d, not %d x %d: left out\n", name, w, h, PT_SMALL, PT_SMALL); stbi_image_free(px); px = NULL; }
        g_small[member].px = px;
    }
    return g_small[member].px;
}
int portraits_small_there(void) {
    if (!portraits_dir()) return 0;
    if (g_there < 0) { g_there = 0; for (int i = 0; i < 24 && !g_there; i++) g_there = portraits_small_px(i) != NULL; }
    return g_there;
}
int portraits_small_size(float px) {
    const int n = (int)(px + .5f), k = n / PT_SMALL;
    return k >= 2 ? k * PT_SMALL : n;
}
void portraits_small_cut(const uint8_t *px, int n, int grey, uint8_t *out) {
    for (int y = 0; y < n; y++) for (int x = 0; x < n; x++, out += 4) {
        /* in n-ths of an art pixel: this pixel covers PT_SMALL of them, so four of the art's at most when it is enlarged */
        const int u0 = x * PT_SMALL, u1 = u0 + PT_SMALL, v0 = y * PT_SMALL, v1 = v0 + PT_SMALL;
        float sum[3] = {0}, a = 0;
        for (int v = v0 / n; v * n < v1; v++) for (int u = u0 / n; u * n < u1; u++) {
            const int w = (u1 < (u + 1) * n ? u1 : (u + 1) * n) - (u0 > u * n ? u0 : u * n), h = (v1 < (v + 1) * n ? v1 : (v + 1) * n) - (v0 > v * n ? v0 : v * n);
            const uint8_t *q = px + (v * PT_SMALL + u) * 4;
            const float g = (float)w * (float)h * (float)q[3];
            for (int k = 0; k < 3; k++) sum[k] += g * (float)q[k];
            a += g;
        }
        float c[3] = {0};
        for (int k = 0; k < 3 && a > 0; k++) c[k] = sum[k] / a;
        if (grey) c[0] = c[1] = c[2] = (c[0] * 77 + c[1] * 150 + c[2] * 29) / 256;
        for (int k = 0; k < 3; k++) out[k] = (uint8_t)(c[k] + .5f);
        out[3] = (uint8_t)(a / (float)(PT_SMALL * PT_SMALL) + .5f);
    }
}
/* ---- the HD heads: square, any size from PT_HEAD_MIN (the first pack has 80 x 80). Drawn smooth at the size the page needs */
const uint8_t *portraits_head_px(int member, int *n) {
    if (member < 0 || member > 99 || !portraits_dir()) return NULL;
    if (!g_head[member].tried) {
        char name[32];
        int w = 0, h = 0, there;
        g_head[member].tried = 1;
        snprintf(name, sizeof name, "menu-hd/member-%02d.png", member);
        uint8_t *px = read_px(name, &w, &h, &there);
        if (px && (w != h || w < PT_HEAD_MIN)) { rt_log("portraits: %s is %d x %d, not a square from %d on: left out\n", name, w, h, PT_HEAD_MIN); stbi_image_free(px); px = NULL; }
        g_head[member].px = px; g_head[member].n = w;
    }
    if (n) *n = g_head[member].n;
    return g_head[member].px;
}
int portraits_heads_there(void) {
    if (!portraits_dir()) return 0;
    if (g_heads < 0) { g_heads = 0; for (int i = 0; i < 24 && !g_heads; i++) g_heads = portraits_head_px(i, NULL) != NULL; }
    return g_heads;
}
static float cubic(float x) { x = fabsf(x); return x < 1 ? (1.5f * x - 2.5f) * x * x + 1 : x < 2 ? ((-.5f * x + 2.5f) * x - 4) * x + 2 : 0; }  /* Catmull-Rom */
void portraits_head_cut(const uint8_t *px, int m, int n, int grey, uint8_t *out) {
    const float step = (float)m / (float)n, wide = step > 1 ? step : 1;  /* made smaller: each pixel takes in all of the art under it */
    const int taps = (int)ceilf(4 * wide) + 1;
    float *const w = malloc((size_t)n * (size_t)taps * sizeof *w), *const mid = malloc((size_t)m * (size_t)n * 4 * sizeof *mid);
    int *const at = malloc((size_t)n * sizeof *at);
    memset(out, 0, (size_t)n * (size_t)n * 4);
    if (!w || !mid || !at) { free(w); free(mid); free(at); return; }
    for (int i = 0; i < n; i++) {
        const float c = ((float)i + .5f) * step - .5f;
        float sum = 0;
        at[i] = (int)ceilf(c - 2 * wide);
        for (int k = 0; k < taps; k++) sum += w[i * taps + k] = cubic(((float)(at[i] + k) - c) / wide);
        for (int k = 0; k < taps; k++) w[i * taps + k] /= sum;
    }
    #define IN(v) ((v) < 0 ? 0 : (v) >= m ? m - 1 : (v))  /* past the edge: the edge goes on (the heads are cut off straight there) */
    for (int y = 0; y < m; y++) for (int x = 0; x < n; x++) {
        float s[4] = {0};
        for (int k = 0; k < taps; k++) {
            const uint8_t *q = px + ((size_t)y * (size_t)m + (size_t)IN(at[x] + k)) * 4;
            const float g = w[x * taps + k] * (float)q[3];
            for (int j = 0; j < 3; j++) s[j] += g * (float)q[j];
            s[3] += g;
        }
        memcpy(mid + ((size_t)y * (size_t)n + (size_t)x) * 4, s, sizeof s);
    }
    for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
        float s[4] = {0};
        for (int k = 0; k < taps; k++) {
            const float *q = mid + ((size_t)IN(at[y] + k) * (size_t)n + (size_t)x) * 4, g = w[y * taps + k];
            for (int j = 0; j < 4; j++) s[j] += g * q[j];
        }
        uint8_t *o = out + ((size_t)y * (size_t)n + (size_t)x) * 4;
        if (s[3] < .5f) continue;
        for (int j = 0; j < 3; j++) s[j] /= s[3];
        if (grey) s[0] = s[1] = s[2] = (s[0] * 77 + s[1] * 150 + s[2] * 29) / 256;
        for (int j = 0; j < 4; j++) o[j] = (uint8_t)(s[j] <= 0 ? 0 : s[j] >= 255 ? 255 : s[j] + .5f);
    }
    #undef IN
    /* what is see-through beside the art gets its colour: made larger on the screen, the edge would turn dark */
    for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
        uint8_t *o = out + ((size_t)y * (size_t)n + (size_t)x) * 4;
        for (int d = 0; d < 9 && !o[3]; d++) {
            const int u = x + d % 3 - 1, v = y + d / 3 - 1;
            const uint8_t *q = out + ((size_t)v * (size_t)n + (size_t)u) * 4;
            if (u >= 0 && v >= 0 && u < n && v < n && q[3]) { memcpy(o, q, 3); break; }
        }
    }
    free(w); free(mid); free(at);
}
/* what the menus show: 0 the sprites or the large ones, 1 the small pixel ones, 2 the HD heads. A pack without the pixel ones shows the heads for them too */
static int crop_kind(void) {
    if (!g_menu_faces || !ctrlui_active()) return 0;
    return g_menu_faces == PT_PIXEL && portraits_small_there() ? 1 : portraits_heads_there() ? 2 : 0;
}
static uint32_t crop_tex(int member, int grey, int n) {
    const int head = crop_kind() == 2;
    int m = 0;
    const uint8_t *px = head ? portraits_head_px(member, &m) : portraits_small_px(member);
    if (!px || n < 1) return 0;
    if (head) { if (n > PT_HEAD_MAX) n = PT_HEAD_MAX; }  /* (larger: the screen does the rest) */
    else if (n % PT_SMALL == 0 || n > PT_MAX) n = PT_SMALL;  /* a whole multiple: the picture itself, the screen makes the hard edges (so on a huge screen, where a pixel more or less can't be seen) */
    size_t old = 0;
    for (size_t i = 0; i < sizeof g_cut / sizeof g_cut[0]; i++) {
        if (g_cut[i].tex && g_cut[i].head == head && g_cut[i].member == member && g_cut[i].grey == grey && g_cut[i].n == n) { g_cut[i].used = ++g_cut_tick; return g_cut[i].tex; }
        if (!g_cut[i].tex) { if (g_cut[old].tex) old = i; }
        else if (g_cut[old].tex && g_cut[i].used < g_cut[old].used) old = i;
    }
    uint8_t *cut = malloc((size_t)n * (size_t)n * 4);
    if (!cut) return 0;
    if (head) portraits_head_cut(px, m, n, grey, cut); else portraits_small_cut(px, n, grey, cut);
    if (g_cut[old].tex) gl1_delete_textures(1, &g_cut[old].tex);
    g_cut[old].member = member; g_cut[old].head = head; g_cut[old].grey = grey; g_cut[old].n = n; g_cut[old].used = ++g_cut_tick;
    g_cut[old].tex = upload_as(cut, n, n, head ? 0x2601 /* linear */ : 0x2600 /* nearest */);
    free(cut);
    return g_cut[old].tex;
}


uint8_t *portraits_member_px(int member) { return g_menu_faces ? portraits_member_any(member) : NULL; }
uint8_t *portraits_member_any(int member) {
    char name[24];
    int w = 0, h = 0, there;
    if (member < 0 || member > 99 || !portraits_dir()) return NULL;
    snprintf(name, sizeof name, "member-%02d.png", member);
    uint8_t *px = read_px(name, &w, &h, &there);
    if (px && (w != PT_MEMBER || h != PT_MEMBER)) { stbi_image_free(px); px = NULL; }
    return px;
}
float portraits_units(int what) {
    static const struct { const char *test; float px; } k[PT_LAYOUT_N] = {
#define X(n, v) {"FFD_PORTRAITS_" #n, v},
        PT_LAYOUT(X)
#undef X
    };
    static float val[PT_LAYOUT_N];
    static int ok;
    if (!ok) {
        for (int i = 0; i < PT_LAYOUT_N; i++) { const char *e = test_getenv(k[i].test); val[i] = (e && *e ? (float)atof(e) : k[i].px) / 1.875f; }
        ok = 1;
    }
    return what >= 0 && what < PT_LAYOUT_N ? val[what] : 0;
}
int portraits_rows_on(void) { return ctrlui_active(); }
static int faces_on(void) { return g_menu_faces && ctrlui_active() && portraits_dir() != NULL; }
int portraits_pixel_on(void) { return crop_kind() == 1; }
int portraits_crop_on(void) { return crop_kind() != 0; }
int portraits_crop_has(int member) { const int k = crop_kind(); return k == 1 ? portraits_small_px(member) != NULL : k == 2 && portraits_head_px(member, NULL); }
uint32_t portraits_menu_tex(int member, int grey) { return faces_on() ? member_tex(member, grey) : 0; }
int portraits_faces_on(void) { return faces_on(); }
int cmdlay_menu_mode(void);
int portraits_item_pick(void) { return faces_on() && cmdlay_menu_mode() == 3; }
int portraits_save_rows(void) { return portraits_rows_on() && cmdlay_menu_mode() < 0; }
int portraits_rows_text_dx(void) { return portraits_rows_on() ? (int)(portraits_units(PT_ROW_TEXT) + 0.5f) : 0; }
/* TEST FFD_PORTRAITS_REC="id:x:y,id:x:y,.." (hex id, game units): places for the rows' records while the layout around the portraits is worked out */
int portraits_row_rec(int id, int *x, int *y) {
    static int ok, n, ids[32], xs[32], ys[32];
    if (!ok) {
        const char *e = test_getenv("FFD_PORTRAITS_REC");
        ok = 1;
        while (e && *e && n < 32) {
            int a, b, c2, used = 0;
            if (sscanf(e, "%x:%d:%d%n", &a, &b, &c2, &used) < 3) break;
            ids[n] = a; xs[n] = b; ys[n] = c2; n++;
            e += used;
            if (*e == ',') e++;
        }
    }
    if (!portraits_rows_on()) return 0;
    for (int i = 0; i < n; i++) if (ids[i] == id) { *x = xs[i]; *y = ys[i]; return 1; }
    static const struct { int id, x, y; } k[] = {
#define X(i, px, py) {i, px, py},
        PT_ROW_RECS(X)
#undef X
    };
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++) if (k[i].id == id) { *x = k[i].x; *y = k[i].y; return 1; }
    return 0;
}
int cmdlay_member_rows(void);
int cmdlay_menu_mode(void);
int cmdlay_rec_xy(int id, int *x, int *y);
int cmdlay_menu_state(void);
void cmdlay_rec_dump(int from, int to);
int portraits_status_top(void) { return portraits_crop_on() ? PT_PX_ST_TOP_Y0 : PT_ST_TOP_Y0; }
static int status_page(void) { return portraits_rows_on() && cmdlay_menu_mode() == 6; }
static int job_page(void) { return portraits_rows_on() && cmdlay_menu_mode() == 1; }
static int job_cmp(void) { return job_page() && cmdlay_menu_state() == 2; }  /* .. the two jobs side by side */
static int ability_page(void) { return portraits_rows_on() && cmdlay_menu_mode() == 2; }
static int magic_page(void) { return portraits_rows_on() && cmdlay_menu_mode() == 4; }
static int hero_top(void) { return ability_page() || magic_page(); }  /* DrawMemberInfoSub's hero in the top window */
static int g_cast_rows;
int portraits_cast_rows(int set) { if (set >= 0) g_cast_rows = set; return g_cast_rows; }
static int g_no_face;
void portraits_no_face(int none) { g_no_face = none; }
int portraits_face_at(int id, int ko, int low, float left_u, float mid_v, float size_px) {
    const uint32_t t = id < 24 ? portraits_menu_tex(id, ko) : 0;
    if (!t) return 0;
    const float sz = size_px / 1.875f, tint = ko ? 0.62f : low ? 0.72f : 1;
    float l = 0, r = 1;
    portraits_span(id, &l, &r);  /* lined up by what is drawn: the see-through margin differs from face to face */
    gl1_host_quad(t, left_u - l * sz, mid_v - sz / 2, sz, sz, tint, tint, tint, 1);
    return 1;
}
float portraits_font_dy(int where) {
    static const float dy[PT_AT_N] = {
#define X(n, px, font) font,
        PT_PX_SIZES(X)
#undef X
    };
    return font_custom_started > 0 ? dy[where] / 1.875f : 0;
}
int portraits_crop_face(int id, int ko, int low, float mid_u, float mid_v, int where) {
    static const float size[PT_AT_N] = {
#define X(n, px, font) px,
        PT_PX_SIZES(X)
#undef X
    };
    if (id < 0 || id >= 24 || where < 0 || where >= PT_AT_N || !portraits_crop_on()) return 0;
    const float tint = ko ? 0.62f : low ? 0.72f : 1;
    float px, py, unit;
    mid_v += portraits_font_dy(where);
    gl1_place_px(mid_u, mid_v, &px, &py, &unit);
    if (portraits_crop_has(id) && unit > 0) {
        const float g = (float)gl1_supersample();  /* whole pixels of the window, not only of the picture that is averaged down to it */
        const float room = size[where] / 1.875f * unit / g;
        const int n = (int)((float)(portraits_pixel_on() ? portraits_small_size(room) : (int)(room + .5f)) * g);
        const uint32_t t = crop_tex(id, ko, n);
        if (t) {
            const float left = floorf((px - (float)n / 2) / g + .5f) * g, top = floorf((py - (float)n / 2) / g + .5f) * g;
            gl1_host_quad(t, mid_u + (left - px) / unit, mid_v + (top - py) / unit, (float)n / unit, (float)n / unit, tint, tint, tint, 1);
            return 1;
        }
    }
    const uint32_t t = member_tex(id, ko);
    if (!t) return 0;
    const float sz = size[where] / 1.875f;
    gl1_host_quad(t, mid_u - sz / 2, mid_v - sz / 2, sz, sz, tint, tint, tint, 1);
    return 1;
}
int portraits_hero_face(int id, int ko, int low, float u0, float v0, float mid_px) {
    const int eq = mid_px == PT_MID_EQ_PX, job = cmdlay_menu_mode() == 1;
    if (portraits_crop_on()) return portraits_crop_face(id, ko, low, PT_PX_HERO_MID / 1.875f + u0, (eq ? PT_PX_EQ_Y : job ? PT_PX_JOB_Y : PT_PX_AB_Y) / 1.875f + v0, eq ? PT_AT_EQUIP : PT_AT_TOP);
    return portraits_face_at(id, ko, low, PT_HERO_LEFT_PX / 1.875f + u0, (mid_px + (eq ? 0 : job ? PT_HD_JOB_DY : PT_HD_AB_DY)) / 1.875f + v0 + (eq ? 0 : portraits_font_dy(PT_AT_TOP)), PT_HERO_FACE_PX);
}
/* ---- the bottom window's lines */
static int g_low_next, g_low_left, g_low_i, g_low_big, g_low_keep;  /* keep: the touch look (portraits_low_rec 3): the lines stay where the game has them */
void portraits_low_next(int big) { g_low_next = big; }
void portraits_low_block(int lines, int w) {
    {   /* TEST FFD_PORTRAITS_LOG: every text's lines and width, once each */
        static int on = -1, was; static uint8_t seen[8][8][640 / 8 + 1];
        if (on < 0) on = test_getenv("FFD_PORTRAITS_LOG") != NULL;
        const int m = cmdlay_menu_mode() & 7, l = lines < 0 ? 0 : lines > 7 ? 7 : lines, k = w < 0 ? 0 : w > 640 ? 80 : w / 8;
        if (on && g_low_next && !(seen[m][l][k] >> (w & 7) & 1)) { seen[m][l][k] |= (uint8_t)(1 << (w & 7)); was++; rt_log("portraits: low text: page %d, %d lines, width %d%s (%d)\n", m, lines, w, g_low_next == 2 ? " big" : "", was); }
    }
    g_low_keep = g_low_next == 3;
    g_low_left = g_low_next && (!g_low_keep || lines == 3) ? lines : 0; g_low_big = g_low_next == 2 && font_custom_started <= 0; g_low_next = 0; g_low_i = 0;
    if (g_low_left > 0 && g_low_big) gl1_text_fit(PT_LOW_BIG, PT_LOW_BIG, 0);
}
int portraits_low_on(void) { return g_low_left > 0; }
int portraits_low_join(void) { return (cmdlay_menu_mode() == 1 || cmdlay_menu_mode() == 2 || cmdlay_menu_mode() == 4) && g_low_i + g_low_left == 3 && g_low_i ? g_low_i : 0; }
int portraits_low_line(int y) {
    static int second;
    const int j = portraits_low_join(), i = j == 2 ? 1 : g_low_i;
    g_low_i++;
    if (g_low_keep) { if (j == 1) second = y; return j == 2 ? second : y; }
    return PT_LOW_Y + PT_LOW_STEP * i;
}
void portraits_low_line_end(void) { if (g_low_left > 0 && !--g_low_left && g_low_big) gl1_text_fit_off(); }
static int equip_page(void) { return portraits_rows_on() && cmdlay_menu_mode() == 5; }
/* the Equipment page's records: *x, *y = the place in the page; 0 = none of them */
static int equip_rec(int id, int *x, int *y) {
    static const int col[2] = PT_EQ_STAT_X;
    const int line = id == 0xaf ? 1 : id == 0xb0 ? 2 : id == 0xbc || id == 0xbd ? 3 : 0;  /* name, job, "Double Hand" / "Dual Wield" */
    if (line) { *x = PT_HN; *y = (int)lroundf(PT_EQ_SLOT_Y0 + PT_EQ_SLOT_STEP * (float)line + (portraits_crop_on() ? PT_PX_EQ_NAME_DY : 0)); return 1; }
    if (id == 0xb1) { *x = g_no_face ? PT_EQ_FIG_X : 0; *y = g_no_face ? PT_EQ_FIG_Y : -2000; return 1; }  /* the figure: where the face would be (equippage.c) */
    if (id >= 0xaa && id <= 0xae) { *x = PT_EQ_LABEL_X; *y = (int)lroundf(PT_EQ_SLOT_Y0 + PT_EQ_SLOT_STEP * (float)(id - 0xaa)); return 1; }
    const int i = id >= 0xb2 && id <= 0xbb ? id - 0xb2 : id >= 0xbf && id <= 0xc8 ? id - 0xbf : -1;
    if (i < 0) return 0;
    *x = col[i / 5] + (id >= 0xbf ? PT_EQ_VAL_DX : 0); *y = (int)lroundf(PT_EQ_STAT_Y0 + PT_EQ_STAT_STEP * (float)(i % 5));
    return 1;
}
/* .. and in the touch look the Job page's text on a job: its third line (Spanish) is where "Equip OK" stands (ORCH 12-26): it goes on after the second */
int portraits_low_rec(int id) { return id == 0x5c && cmdlay_menu_mode() == 1 ? (portraits_rows_on() ? 2 : 3) : id == 0xcd && equip_page() ? 1 : 0; }
static int g_equip_w;  /* the Job page's "Equip OK" at the top, as wide as it was just drawn */
static int status_value(int id) {  /* the right-aligned values of the Status page and the page beside it: the job, and the records with flag 4 (a number's x is its right edge) */
    if (!status_page()) return 0;
    return id == 0xdd || id == 0xd6 || id == 0xd8 || id == 0xda || id == 0xdc || id == 0xdf || id == 0xe1 || id == 0xe2 || id == 0xe4 || id == 0xe6 || id == 0xe8 || id == 0xea || id == 0xec || id == 0xee ||
           id == 0xf0 || id == 0x107 || (id >= 0xf2 && id <= 0x104 && !(id & 1));
}
static int g_four_w;  /* Status: how wide four digits are (portraits_status_digits) */
void portraits_status_digits(int w) { g_four_w = w; }
static int status_slash(int id) { return (id == 0xeb || id == 0xef || id == 0xe0 || id == 0xe5) && status_page(); }
int portraits_wants_width(int id) { return status_slash(id) || (id == 0x7e && job_cmp()) || ((id == 0x4e || id == 0x53) && job_page()) || ((id == 1 || id == 3) && portraits_rows_on()) || (id == 0x17 && g_cast_rows) || (id >= 0xaa && id <= 0xbe && equip_page()) || (id >= 0x10f && id <= 0x113 && status_page()) || status_value(id); }
int portraits_layout_delta(int id, int *ddx, int *ddy) {
    if ((id == 1 || id == 3 || id == 4) && portraits_save_rows()) { *ddx = PT_SAVE_TEXT; *ddy = 0; return 1; }
    static const struct { int id, x, y; } k[] = {
#define X(i, px, py) {i, px, py},
        PT_STATUS_RECS(X)
#undef X
    };
    {   /* TEST FFD_PORTRAITS_RECLOG=1: every record a menu page draws, once each, with its own place (to lay a page out) */
        static uint8_t seen[0x200]; static int on = -1;
        if (on < 0) on = test_getenv("FFD_PORTRAITS_RECLOG") != NULL;
        static int dumped;
        if (on && !dumped && cmdlay_menu_mode() >= 0) { dumped = 1; cmdlay_rec_dump(0x01, 0x16); cmdlay_rec_dump(0x41, 0x7b); cmdlay_rec_dump(0xd0, 0x116); }  /* .. and the table's records of the pages that are laid out, drawn or not */
        if (on && id >= 0 && id < 0x200 && !seen[id] && cmdlay_menu_mode() >= 0) { int rx = 0, ry = 0; seen[id] = 1; cmdlay_rec_xy(id, &rx, &ry); rt_log("portraits: record %#x at %d, %d (menu page %d)\n", id, rx, ry, cmdlay_menu_mode()); }
    }
    if (id >= 0x65 && id <= 0x82 && job_cmp()) {
        static const struct { int id, x, y; } j[] = {
#define X(i, px, py) {i, px, py},
            PT_CMP_RECS(X)
#undef X
        };
        for (size_t i = 0; i < sizeof j / sizeof j[0]; i++)
            if (j[i].id == id) {
                int rx, ry;
                if (!cmdlay_rec_xy(id, &rx, &ry)) return 0;
                const int row = *ddy;  /* an ability's row comes in the call's dy, in the game's step */
                *ddx = j[i].x - rx; *ddy = j[i].y - ry + (id >= 0x7c ? (int)lroundf((float)row * PT_CMP_STEP) - row : 0);
                return 1;
            }
        return 0;
    }
    if (((id >= 0x48 && id <= 0x57) || id == 0x19 || id == 0x1a || id == 0x59 || (id >= 0x5a && id <= 0x64)) && job_page()) {
        static const struct { int id, x, y; } j[] = {
#define X(i, px, py) {i, px, py},
            PT_JOB_RECS(X) PT_JOB_LOW_RECS(X)
#undef X
        };
        for (size_t i = 0; i < sizeof j / sizeof j[0]; i++)
            if (j[i].id == id) {
                int rx, ry;
                if (!cmdlay_rec_xy(id, &rx, &ry)) return 0;
                *ddx = j[i].x - rx; *ddy = j[i].y - ry + (portraits_pixel_on() && (j[i].y == 6 || j[i].y == 54));  /* (the first and the last line) */
                if (id == 0x59 && PT_JOB_X2 + g_equip_w + PT_JOB_ICON_GAP > j[i].x) *ddx = PT_JOB_X2 + g_equip_w + PT_JOB_ICON_GAP - rx;
                return *ddx || *ddy;
            }
        return 0;
    }
    if (id >= 0x17 && id <= 0x22 && g_cast_rows && magic_page()) {  /* a hero's row on the Magic page (DrawMemberInfoSub2 at -64, -2, + 30) */
        static const struct { int id, x, y; } j[] = {
#define X(i, px, py) {i, px, py},
            PT_MG_RECS(X)
#undef X
        };
        int rx, ry;
        if (!cmdlay_rec_xy(id, &rx, &ry)) return 0;
        *ddx = j[id - 0x17].x + 34 - rx; *ddy = j[id - 0x17].y + 2 - ry;
        return *ddx || *ddy;
    }
    if (id >= 0x17 && id <= 0x22 && portraits_item_pick() && portraits_pixel_on()) { *ddx = PT_PX_IT_TEXT_DX; *ddy = 0; return 1; }
    if (id >= 0x17 && id <= 0x22 && hero_top()) {
        static const struct { int id, x, y; } j[] = {
#define X(i, px, py) {i, px, py},
            PT_AB_RECS(X)
#undef X
        };
        int rx, ry;
        if (!cmdlay_rec_xy(id, &rx, &ry)) return 0;
        *ddx = j[id - 0x17].x - rx; *ddy = j[id - 0x17].y - ry + (portraits_pixel_on() && j[id - 0x17].y != 8);  /* (8: the line in the middle) */
        return *ddx || *ddy;
    }
    if (id >= 0xaa && id <= 0xc8 && equip_page()) {
        int x, y, rx, ry;
        if (!equip_rec(id, &x, &y) || !cmdlay_rec_xy(id, &rx, &ry)) return 0;
        *ddx = x - rx; *ddy = y - ry;
        return *ddx || *ddy;
    }
    if (id >= 0x10f && id <= 0x114 && status_page()) {  /* the page beside Status: the slots' labels, and an item (its row comes in the call's dy, 20 a row) */
        int rx, ry;
        if (!cmdlay_rec_xy(id, &rx, &ry)) return 0;
        const int item = id == 0x114, row = item ? *ddy / 20 : id - 0x10f;
        *ddx = (item ? PT_ST2_ITEM_X : PT_ST2_SLOT_X) - rx;
        *ddy = (int)lroundf((float)(portraits_status_top() + PT_ST_TOP_STEP * row) / 1.875f - (item ? PT_ST2_ITEM_DY : PT_ST2_SLOT_DY)) - ry - (item ? *ddy : 0);
        return 1;
    }
    if (id < 0xd3 || id > 0x107 || !status_page()) return 0;
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++)
        if (k[i].id == id) {
            int rx, ry;
            if (!cmdlay_rec_xy(id, &rx, &ry)) return 0;
            *ddx = k[i].x - rx; *ddy = k[i].y - ry - (portraits_pixel_on() && k[i].y < 130 ? k[i].y == 34 ? 5 : 4 : 0);  /* (the upper part: 8 px higher) */
            return *ddx || *ddy;
        }
    return 0;
}
int portraits_rec_box(int id, const int own[4], int want[4]) {
    if (id == 0xd0 && status_page()) {
        static const int box[4] = PT_STATUS_BOX;
        for (int k = 0; k < 4; k++) want[k] = box[k];
        return 1;
    }
    if (status_page()) {  /* the page beside Status: the game's windows */
        if (id == 0x115 || id == 0x116) { want[1] = PT_ST2_OFF; return 1; }
    }
    if (ability_page()) {
        static const int top[4] = PT_JOB_TOP_BOX, list[4] = PT_AB_LIST_BOX, low[4] = PT_AB_LOW_BOX;
        const int *b = id == 0x86 ? top : id == 0x87 ? list : id == 0x88 ? low : NULL;
        if (b) { for (int k = 0; k < 4; k++) want[k] = b[k]; return 1; }
        return 0;
    }
    if (magic_page()) {
        static const int top[4] = PT_JOB_TOP_BOX, left[4] = PT_AB_LEFT_BOX, list[4] = PT_AB_LIST_BOX, low[4] = PT_AB_LOW_BOX;
        const int *b = id == 0x9a ? top : id == 0x9d ? left : id == 0x9b || id == 0x9f ? list : id == 0x9c ? low : NULL;
        if (b) { for (int k = 0; k < 4; k++) want[k] = b[k]; return 1; }
        return 0;
    }
    if (equip_page()) {
        static const int top[4] = PT_EQ_TOP_BOX, list[4] = PT_EQ_LIST_BOX, stat[4] = PT_EQ_STAT_BOX, low[4] = PT_EQ_LOW_BOX, text[4] = PT_EQ_TEXT_BOX;
        const int *b = id == 0xa4 ? top : id == 0xa3 ? list : id == 0xa2 ? stat : id == 0xa5 ? low : id == 0xcd ? text : NULL;
        if (b) { for (int k = 0; k < 4; k++) want[k] = b[k]; return 1; }
        return 0;
    }
    if (job_page() && id == 0x41) {
        static const int box[4] = PT_JOB_TOP_BOX;
        for (int k = 0; k < 4; k++) want[k] = box[k];
        return 1;
    }
    if (job_page()) {
        static const int mid[4] = PT_JOB_MID_BOX, low[4] = PT_JOB_LOW_BOX;
        if (job_cmp() && id == 0x197) { want[0] = PT_CMP_OFF; return 1; }  /* the box of the touch look's "Change jobs" button */
        if (job_cmp() && id >= 0x6d && id <= 0x73) { want[0] = PT_JOB_X2; want[1] = PT_CMP_Y0 + own[1] - 180; return 1; }  /* HP .. MND; the game takes the row's y from here */
        if (job_cmp() && id == 0x75) { want[0] = PT_CMP_ARROW_X; return 1; }
        const int *b = id == 0x44 || id == 0x7b || id == 0x196 ? mid : id == 0x42 || id == 0x198 ? low : NULL;
        if (b) { for (int k = 0; k < 4; k++) want[k] = b[k]; return 1; }
        if (id == 0x43 || id == 0x45 || id == 0x46) { want[1] = own[1] + PT_JOB_POP_DY; if (id == 0x43) want[3] = own[3] + PT_JOB_POP_DH; return 1; }
    }
    return 0;
}
int portraits_fill_inside(int x, int y, int w, int h) {
    static const int job[4] = PT_JOB_TOP_BOX, eq[4] = PT_EQ_TOP_BOX, status[4] = PT_STATUS_BOX;
    const int e = equip_page(), st = status_page(), *box = e ? eq : st ? status : job;
    return (e || st || job_page() || hero_top()) && x >= box[0] - 2 && x + w <= box[0] + box[2] + 2 && y >= box[1] - 2 && y + h <= box[1] + box[3] + 2;
}
/* ---- the Job page's grid */
static void job_centre(int i, int *px, int *py) {  /* the middle of job i's figure, window pixels at 1280 x 720 */
    *px = PT_JOB_X0 + PT_JOB_STEP * (i % PT_JOB_PER) + (i >= PT_JOB_PER ? PT_JOB_STEP / 2 : 0);
    *py = i >= PT_JOB_PER ? PT_JOB_Y1 : PT_JOB_Y0;
}
int portraits_job_cell(int i, int *cx, int *cy) {
    if (i < 0 || i > 13 || !job_page()) return 0;
    int px, py;
    job_centre(i, &px, &py);
    *cx = (int)floorf((float)px / 1.875f - 20.3f + 0.5f) - 30; *cy = (int)floorf((float)py / 1.875f - 18.0f + 0.5f) - 28;
    return 1;
}
int portraits_job_move(int i, int n, int down) {
    if (!down) return i >= PT_JOB_PER ? i - PT_JOB_PER : i;
    if (i >= PT_JOB_PER || n <= PT_JOB_PER) return i;  /* nothing under it */
    return i + PT_JOB_PER < n ? i + PT_JOB_PER : n - 1;
}
void portraits_job_zone(int i, int own[4], int r[4]) {
    own[0] = i < 8 ? 66 + 127 * (i & 3) : 127 * i - 1014; own[1] = i < 8 ? 162 + 57 * (i >> 2) : 276; own[2] = 127; own[3] = 57;  /* ResetWidget's literals */
    int cx, cy;
    if (!portraits_job_cell(i, &cx, &cy)) { for (int k = 0; k < 4; k++) r[k] = own[k]; return; }
    r[0] = cx + 30 - 44; r[1] = cy + 28 - 30; r[2] = 88; r[3] = 78;  /* a step wide, a row high: no gap between two jobs */
}
int portraits_title_box(int id, int *x, int *y, int *w, int *h) {
    if ((id == 0xd2 && status_page()) || (id == 0x47 && job_page()) || (id == 0x89 && ability_page()) || (id == 0x99 && magic_page()) || (id == 0xa6 && equip_page())) {
        static const int box[4] = PT_PAGE_TAB_BOX;
        *x = box[0]; *y = box[1]; *h = box[3];
        if (*w <= box[2]) *w = box[2];
        else *x = box[0] + box[2] - *w;
        return 1;
    }
    return 0;
}
int cmdlay_status_view(void);
int langpack_active(void);
uint64_t cmdlay_rec_string(int id);
const char *portraits_status_word(int k, int *id) {
    /* The game's own strings where it has them: 23 "Job", 466 (in every language but English and Spanish it says "job abilities"), 24 "Ability", 90 "Command".
     * The title is ours in all of them: nothing in the game names a page with equipment, abilities and commands */
    static const char *const title[] = {
        "\u6226\u95d8\u6e96\u5099",                         /* ja */
        "Battle Setup",
        "Pr\u00e9paration",                                  /* fr */
        "\u6218\u6597\u51c6\u5907", "\u6230\u9b25\u6e96\u5099",  /* zh-Hans, zh-Hant */
        "\uc804\ud22c \uc900\ube44",                       /* ko */
        "Preparaci\u00f3n",                                  /* es */
    };
    const int l = font_language == 0 ? 0 : font_language == 2 ? 2 : font_language == 6 ? 3 : font_language == 7 ? 4 : font_language == 8 ? 5 : langpack_active() ? 6 : 1;
    const int en = l == 1, es = l == 6;
    *id = 0;
    switch (k) {
    case PT_SW_TITLE: return title[l];
    case PT_SW_JOB: *id = 23; return l == 2 ? "Classe" : 0;  /* (the game's French word there is the plural) */
    case PT_SW_JOB_ABIL: *id = 466; return en ? "Job abilities" : es ? "Habilidades de trabajo" : 0;
    case PT_SW_OWN_ABIL: *id = 24; return en ? "Your abilities" : es ? "Tus habilidades" : 0;
    default: *id = en || es ? 466 : 90; return 0;
    }
}
uint64_t portraits_title_str(int id) {
    if (id == 0x99 && magic_page()) return cmdlay_rec_string(0x36);  /* the Magic page: in every step the entry's name (the game: the kind, and the caster) */
    return id == 0xd2 && status_page() && !cmdlay_status_view() ? cmdlay_rec_string(0x38) : 0;  /* record 0x38: the main menu's entry "Status" */
}
static int status_text(int id) {  /* the status page and the Job page's top window: 1 a label, 2 the name, 3 the job, 0 none of them */
    if ((id == 0x5a || id == 0x5d || id == 0x5e) && job_page()) return 1;  /* the bottom window: "Equip OK" (ORCH 12-26: light blue everywhere), JLV, AP */
    if ((id == 0x19 || (id >= 0x6d && id <= 0x73) || id == 0x7c) && job_page()) return 1;
    if (id >= 0x48 && id <= 0x57 && job_page()) return id == 0x48 ? 2 : id == 0x49 ? 3 : id == 0x4f || id == 0x54;  /* (JP's label keeps the game's cyan) */
    if ((id == 0x19 || id == 0x1b || id == 0x1f) && portraits_item_pick()) return 1;  /* the Item page's heroes: LV, HP, MP light blue as in the other rows with faces */
    if (id >= 0x17 && id <= 0x22 && hero_top()) return id == 0x17 ? 2 : id == 0x18 ? 3 : id == 0x19 || id == 0x1b || id == 0x1f;
    if (id < 0xd3 || id > 0x104 || !status_page()) return 0;
    if (id == 0xd3) return 2;
    if (id == 0xdd) return 3;
    return id == 0xd5 || id == 0xd7 || id == 0xd9 || id == 0xdb || id == 0xde || id == 0xe3 || id == 0xe7 || id == 0xe9 || id == 0xed || (id >= 0xf1 && id <= 0x103 && (id & 1));
}
int portraits_row_text(int id, int w, int *dx) {
    if (dx) *dx = 0;
    if (id >= 0xaa && id <= 0xbe && equip_page()) {  /* the Equipment page: name, job and note; the slots' and stats' labels light blue; an item in a slot */
        static const float rgb[3] = {PT_LABEL_RGB};
        const int label = id <= 0xae || (id >= 0xb2 && id <= 0xbb), room = id <= 0xae ? PT_EQ_LABEL_ROOM : label ? PT_EQ_STAT_ROOM : id == 0xbe ? PT_EQ_ITEM_ROOM : PT_EQ_NAME_ROOM;
        float s = font_custom_started > 0 ? 1 : id == 0xaf ? PT_EQ_NAME_PX / PT_FONT_PX : id == 0xb0 || id == 0xbc || id == 0xbd ? PT_ROW_LABEL_PX / PT_FONT_PX : 1;
        if (w > 0 && (float)w * s > (float)room) s = (float)room / (float)w;
        gl1_text_fit(s, s, 0);
        if (label) gl1_text_tint(rgb[0] / 255, rgb[1] / 255, rgb[2] / 255);
        if (dx) *dx = id <= 0xae ? w / 2 : 0;  /* (a slot's label: the record centres it by the full width) */
        return 1;
    }
    if (id == 0x17 && g_cast_rows) {
        const float s = w > PT_MG_NAME_ROOM ? (float)PT_MG_NAME_ROOM / (float)w : 1;
        gl1_text_fit(s, s, 0);
        return 1;
    }
    if (id == 0x7e && job_cmp()) {
        gl1_text_fit(w > PT_CMP_NAME_ROOM ? (float)PT_CMP_NAME_ROOM / (float)w : 1, 1, 0);
        return 1;
    }
    if (id == 0x105 && status_page()) {  /* the Status page's "Equip OK": its size as it is, light blue like the labels above it */
        static const float rgb[3] = {PT_LABEL_RGB};
        gl1_text_fit(1, 1, 0);
        gl1_text_tint(rgb[0] / 255, rgb[1] / 255, rgb[2] / 255);
        return 1;
    }
    if ((id == 0x4e || id == 0x53) && job_page()) {  /* the Job page's top: "Equip OK" (the size of the one below, light blue) and "Mastered!" (its record is centred) */
        static const float rgb[3] = {PT_LABEL_RGB};
        const float s = id == 0x4e && font_custom_started <= 0 ? PT_LOW_BIG : 1;
        gl1_text_fit(s, s, 0);
        if (id == 0x4e) { gl1_text_tint(rgb[0] / 255, rgb[1] / 255, rgb[2] / 255); g_equip_w = (int)ceilf((float)w * s); }
        else if (dx) *dx = w / 2;
        return 1;
    }
    if (id >= 0x10f && id <= 0x113 && status_page()) {  /* the page beside Status: a slot's label, light blue as the others (grey: the game's, for a slot that cannot be used) */
        static const float rgb[3] = {PT_LABEL_RGB};
        float s = font_custom_started > 0 ? 1 : PT_ROW_LABEL_PX / PT_FONT_PX;
        if ((float)w * s > PT_ST2_LABEL_ROOM) s = PT_ST2_LABEL_ROOM / (float)w;
        gl1_text_fit(s, s, 0);
        gl1_text_tint(rgb[0] / 255, rgb[1] / 255, rgb[2] / 255);
        if (dx) *dx = w / 2;  /* (the record centres it by the full width) */
        return 1;
    }
    if (status_slash(id) && w > 0 && g_four_w > 0) {  /* "/" in the middle between the two numbers: the left one ends 8 units before its place, the right one starts four digits before its end, 40 after */
        gl1_text_fit(1, 1, 0);
        gl1_text_right((float)(32 - g_four_w + w + 1) / 2);
        return 1;
    }
    if (id != 0xdd && status_value(id)) { gl1_text_fit(1, 1, 0); gl1_text_right((float)w); return 1; }
    const int st = status_text(id), low = id >= 0x5a && id <= 0x63 && job_page();  /* low: the Job page's bottom window, one text size on every page */
    if (st || low) {
        static const float rgb[3] = {PT_LABEL_RGB};
        const float s = font_custom_started > 0 ? 1 : low ? PT_LOW_BIG : (st == 1 ? PT_ROW_LABEL_PX : st == 2 ? PT_STATUS_NAME_PX : PT_STATUS_JOB_PX) / PT_FONT_PX;
        gl1_text_fit(s, s, 0);
        if (id == 0xdd && st == 3) { if (dx) *dx = -(int)lroundf((float)w * s); gl1_text_right((float)w); }  /* Status: the job, its right edge on the values' */
        if (st == 1) gl1_text_tint(rgb[0] / 255, rgb[1] / 255, rgb[2] / 255);
        return 1;
    }
    if (id == 1 && w > 0 && portraits_save_rows() && (float)w > PT_SAVE_NAME_ROOM_PX / 1.875f) { const float f = PT_SAVE_NAME_ROOM_PX / 1.875f / (float)w; gl1_text_fit(f, f, 0); return 1; }
    if (id < 1 || id > 0x15 || !portraits_rows_on() || !cmdlay_member_rows()) return 0;
    const int label = id == 3 || id == 5 || id == 9 || id == 0xd || id == 0x12;  /* LV, HP, MP, JLV, AP */
    if (!label && id != 1) return 0;
    static const float rgb[3] = {PT_LABEL_RGB};
    float s = (label ? PT_ROW_LABEL_PX : PT_ROW_NAME_PX) / PT_FONT_PX;
    if (font_custom_started > 0) s = 1;  /* the player's own font (a pixel font as a rule): at its own size, every stroke whole; the colour alone tells a label */
    if (id == 1 && w > 0 && (float)w * s > PT_ROW_NAME_ROOM_PX / 1.875f) s = PT_ROW_NAME_ROOM_PX / 1.875f / (float)w;  /* a long name: smaller, to fit */
    if (id == 3 && dx && w > 0 && (float)w * s * 1.875f > PT_ROW_LV_WIDE_PX) *dx = -(int)(PT_ROW_LV_WIDE_DX_PX / 1.875f + 0.5f);
    gl1_text_fit(s, s, 0);
    if (label) gl1_text_tint(rgb[0] / 255, rgb[1] / 255, rgb[2] / 255);
    return 1;
}
uint32_t portraits_white(void) {
    static uint32_t t;
    if (!t) {
        static const uint8_t px[4] = {255, 255, 255, 255};
        const uint32_t bound = gl1_bound_texture();
        gl1_gen_textures(1, &t);
        if (t) {
            gl1_bind_texture(0xde1, t);
            gl1_tex_image_2d(0xde1, 0, 0x1908, 1, 1, 0x1908, 0x1401, px);
            gl1_tex_parameteri(0xde1, 0x2801, 0x2600); gl1_tex_parameteri(0xde1, 0x2800, 0x2600);
            gl1_bind_texture(0xde1, bound);
        }
    }
    return t;
}
uint32_t portraits_dots(void) {
    static uint32_t t;
    if (!t) {
        static uint8_t px[512 * 4];
        for (int i = 0; i < 512; i++) { px[i * 4] = px[i * 4 + 1] = px[i * 4 + 2] = 255; px[i * 4 + 3] = (i & 7) < 3 ? 255 : 0; }
        const uint32_t bound = gl1_bound_texture();
        gl1_gen_textures(1, &t);
        if (t) {
            gl1_bind_texture(0xde1, t);
            gl1_tex_image_2d(0xde1, 0, 0x1908, 512, 1, 0x1908, 0x1401, px);
            gl1_tex_parameteri(0xde1, 0x2801, 0x2600); gl1_tex_parameteri(0xde1, 0x2800, 0x2600);  /* nearest: every dot whole */
            gl1_tex_parameteri(0xde1, 0x2802, 0x812f); gl1_tex_parameteri(0xde1, 0x2803, 0x812f);
            gl1_bind_texture(0xde1, bound);
        }
    }
    return t;
}
