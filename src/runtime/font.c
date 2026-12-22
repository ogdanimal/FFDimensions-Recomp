/* Java drawFont / getFontHeight replacement (docs/decomp/TEXT.md).
 *
 * Android draws each character with the default Paint (Roboto, CJK falls back to Noto CJK) into an
 * h x h ARGB bitmap, baseline at -ascent. The game normalises its text size by the reported line
 * height, so we report Roboto's vertical metrics (h = ceil(1.171875 * size), baseline 0.927734 * size
 * from the top) while drawing Noto glyphs (owner decision 12-07: Noto Sans + Noto Sans CJK).
 * Glyph lookup: Noto Sans first, then the CJK subset for the game language (Japanese for the
 * Latin-script languages, which only need it for symbols). */
#include "win32.h"
#include "runtime.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "../third_party/stb/stb_truetype.h"

#include "font.h"
#ifdef __ANDROID__
#include <SDL3/SDL.h>
#endif

typedef struct { stbtt_fontinfo info; unsigned char *data; int ok; } font_t;
static font_t g_latin, g_cjk[4];  /* JP, SC, TC, KR: the game language's first, the others loaded on demand */
static const char *const k_cjk_files[4] = {"NotoSansJP-Regular.otf", "NotoSansSC-Regular.otf", "NotoSansTC-Regular.otf",
                                           "NotoSansKR-Regular.otf"};
static int g_cjk_order[4], g_cjk_tried[4];
static char g_font_dir[1024];
static int g_font_init;

static unsigned char *slurp(const char *path, size_t *len) {
#ifdef __ANDROID__
    return SDL_LoadFile(path, len);  /* fonts are APK assets (assets/fonts): SDL reads them through the AssetManager */
#endif
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *b = n > 0 ? malloc((size_t)n) : NULL;
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    fclose(f);
    *len = b ? (size_t)n : 0;
    return b;
}
/* stb_truetype trusts the file: a player's font that is empty, cut off or damaged was read past its end (Fable E2). Checked first: the table
 * directory and every table inside the file, the tables stb reads, the character maps inside cmap, the glyphs inside glyf */
static uint32_t f16(const unsigned char *p) { return (uint32_t)p[0] << 8 | p[1]; }
static uint32_t f32be(const unsigned char *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static int font_sane(const unsigned char *d, size_t n) {
    size_t at = 0;
    if (!d || n < 12) return 0;
    if (!memcmp(d, "ttcf", 4)) { if (n < 16 || (at = f32be(d + 12)) > n - 12) return 0; }  /* a collection: its first font */
    uint32_t nt = f16(d + at + 4);
    if (at + 12 + (size_t)nt * 16 > n) return 0;
    static const char *const want[] = {"cmap", "head", "hhea", "hmtx", "maxp", "loca", "glyf", "CFF "};
    size_t off[8] = {0}, len[8] = {0};
    for (uint32_t i = 0; i < nt; i++) {
        const unsigned char *e = d + at + 12 + (size_t)i * 16;
        size_t o = f32be(e + 8), l = f32be(e + 12);
        if (o > n || l > n - o) return 0;
        for (int k = 0; k < 8; k++) if (!memcmp(e, want[k], 4)) { off[k] = o; len[k] = l; }
    }
    if (len[0] < 4 || len[1] < 54 || len[2] < 36 || len[4] < 6 || !((len[5] && len[6]) || len[7])) return 0;
    uint32_t ng = f16(d + off[4] + 4), nh = f16(d + off[2] + 34), nc = f16(d + off[0] + 2);
    if (!nh || nh > ng || (size_t)nh * 4 + (size_t)(ng - nh) * 2 > len[3] || 4 + (size_t)nc * 8 > len[0]) return 0;
    for (uint32_t i = 0; i < nc; i++) {
        size_t o = f32be(d + off[0] + 4 + (size_t)i * 8 + 4);
        if (o + 8 > len[0]) return 0;
        const unsigned char *s = d + off[0] + o;
        uint32_t fm = f16(s);
        size_t l = fm == 4 ? 16 + (size_t)f16(s + 6) * 4 : fm == 14 ? f32be(s + 2) : fm >= 8 ? f32be(s + 4) : 0;  /* (4: its own 16-bit length can be wrong in good fonts) */
        if (l > len[0] - o) return 0;
    }
    if (len[5] && len[6]) {
        int wide = f16(d + off[1] + 50) != 0;
        if (((size_t)ng + 1) * (wide ? 4 : 2) > len[5]) return 0;
        size_t last = 0;
        for (uint32_t i = 0; i <= ng; i++) {
            size_t g = wide ? f32be(d + off[5] + (size_t)i * 4) : (size_t)f16(d + off[5] + (size_t)i * 2) * 2;
            if (g < last || g > len[6]) return 0;
            last = g;
        }
    }
    return 1;
}
static int font_open(font_t *f, const char *path) {
    size_t n = 0;
    f->data = slurp(path, &n);
    f->ok = font_sane(f->data, n) && stbtt_InitFont(&f->info, f->data, stbtt_GetFontOffsetForIndex(f->data, 0));
    return f->ok;
}

static void load(font_t *f, const char *dir, const char *name) {
    char p[1200];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    if (!font_open(f, p)) rt_log("[font] cannot load %s: text will be blank\n", p);
}

/* Fonts folder: $FFD_FONTS, else deps/fonts next to the executable (build/ffd -> build/deps/fonts). */
static void font_init(void) {
    if (g_font_init) return;
    g_font_init = 1;
    char dir[1024];
    const char *env = getenv("FFD_FONTS");
#ifdef __ANDROID__
    if (!env) env = "fonts";
#endif
    if (env) snprintf(dir, sizeof dir, "%s", env);
    else {
#ifdef __APPLE__
        uint32_t sz = sizeof dir - 16;
        if (_NSGetExecutablePath(dir, &sz) != 0) dir[0] = 0;
#elif defined(_WIN32)
        win32_exe_path(dir, sizeof dir - 16);
#else
        ssize_t n = readlink("/proc/self/exe", dir, sizeof dir - 16);
        if (n <= 0) n = 0;
        dir[n] = 0;
#endif
        char *slash = strrchr(dir, '/');
        if (slash) *slash = 0;
#ifdef __APPLE__
        /* inside FFDimensions.app: Contents/MacOS/ffd, fonts in Contents/Resources/fonts */
        char res[1100];
        snprintf(res, sizeof res, "%s/../Resources/fonts/NotoSans-Regular.ttf", dir);
        if (access(res, R_OK) == 0) strcat(dir, "/../Resources/fonts"); else
#endif
        strcat(dir, "/deps/fonts");
    }
    snprintf(g_font_dir, sizeof g_font_dir, "%s", dir);
    load(&g_latin, dir, "NotoSans-Regular.ttf");
    int lang = font_language;
    int first = lang == 6 ? 1 : lang == 7 ? 2 : lang == 8 ? 3 : 0;
    g_cjk_order[0] = first;
    for (int i = 0, k = 1; i < 4; i++)
        if (i != first) g_cjk_order[k++] = i;
    load(&g_cjk[first], dir, k_cjk_files[first]);
    g_cjk_tried[first] = 1;
}

/* the game language's CJK font, then the other three (host menus show every language's name; the region subsets
 * lack each other's scripts, e.g. the JP font has no Hangul) */
static font_t *cjk_font(uint32_t cp, int *glyph) {
    for (int k = 0; k < 4; k++) {
        int i = g_cjk_order[k];
        if (!g_cjk_tried[i]) {
            g_cjk_tried[i] = 1;
            load(&g_cjk[i], g_font_dir, k_cjk_files[i]);
        }
        if (g_cjk[i].ok && (*glyph = stbtt_FindGlyphIndex(&g_cjk[i].info, (int)cp))) return &g_cjk[i];
    }
    return NULL;
}

int font_language = 1;

void font_forget(void) {
    free(g_latin.data);
    for (int i = 0; i < 4; i++) free(g_cjk[i].data);
    memset(&g_latin, 0, sizeof g_latin); memset(g_cjk, 0, sizeof g_cjk); memset(g_cjk_tried, 0, sizeof g_cjk_tried);
    g_font_init = 0;
}

static uint32_t utf8_decode(const char *s, int len) {
    const unsigned char *u = (const unsigned char *)s;
    if (len <= 0) return 0;
    if (u[0] < 0x80) return u[0];
    if ((u[0] & 0xE0) == 0xC0 && len >= 2) return (uint32_t)(u[0] & 0x1F) << 6 | (u[1] & 0x3F);
    if ((u[0] & 0xF0) == 0xE0 && len >= 3) return (uint32_t)(u[0] & 0x0F) << 12 | (uint32_t)(u[1] & 0x3F) << 6 | (u[2] & 0x3F);
    if ((u[0] & 0xF8) == 0xF0 && len >= 4)
        return (uint32_t)(u[0] & 0x07) << 18 | (uint32_t)(u[1] & 0x3F) << 12 | (uint32_t)(u[2] & 0x3F) << 6 | (u[3] & 0x3F);
    return 0xFFFD;
}

int font_height(float size) { return (int)ceilf(1.171875f * size); }

/* ---- the player's own font (owner 12-18, docs/CUSTOM-ASSETS-PLAN.md): FFD_FONT_FILE = <data dir>/custom/fonts/<file>, set by the host at start
 * when Settings > Game > Font is Custom. The game's text only (font_draw_game: drawFont), glyph by glyph before Noto; the line height and
 * baseline the game is told stay Noto's (font_height), so layouts keep their places. A pixel font (outlines on a grid of P units per em,
 * e.g. Lantern Pixel's 12) is drawn at a whole multiple of P px per em, integer baseline, no subpixel shift: sharp pixels. */
static font_t g_custom;
int font_custom_on;  /* settings font = custom; read once, at the first text */
int font_custom_started = -1;  /* font_custom_on as the game's first text latched it; -1 = no text yet */
static int g_custom_tried, g_custom_grid;  /* grid: P (pixels per em of a pixel font), 0 = an outline font */
static float g_custom_cap;                 /* cap height in em ('H') */
static int gcd_i(int a, int b) { a = a < 0 ? -a : a; b = b < 0 ? -b : b; while (b) { int t = a % b; a = b; b = t; } return a; }
static void custom_measure(font_t *f, int *grid, float *cap) {
    float s1 = stbtt_ScaleForMappingEmToPixels(&f->info, 1.0f);
    int upem = s1 > 0 ? (int)lroundf(1.0f / s1) : 0, g = 0, x0, y0, x1, y1;
    int gh = stbtt_FindGlyphIndex(&f->info, 'H');
    *cap = gh && upem && stbtt_GetGlyphBox(&f->info, gh, &x0, &y0, &x1, &y1) && y1 > 0 ? (float)y1 / (float)upem : 0.7f;
    const char *probe = "HOgx08";
    for (const char *q = probe; *q; q++) {
        int gi = stbtt_FindGlyphIndex(&f->info, *q);
        stbtt_vertex *v = NULL;
        int n = gi ? stbtt_GetGlyphShape(&f->info, gi, &v) : 0;
        for (int i = 0; i < n; i++) { g = gcd_i(g, v[i].x); g = gcd_i(g, v[i].y); if (v[i].type != STBTT_vline && v[i].type != STBTT_vmove) g = 1; }
        if (v) stbtt_FreeShape(&f->info, v);
    }
    *grid = g > 1 && upem % g == 0 && upem / g >= 5 && upem / g <= 48 ? upem / g : 0;
}
static font_t *custom_font(void) {
    if (!g_custom_tried) {
        g_custom_tried = 1;
        font_custom_started = font_custom_on;
        const char *p = font_custom_on ? getenv("FFD_FONT_FILE") : NULL;
        if (p && *p) {
            if (font_open(&g_custom, p)) custom_measure(&g_custom, &g_custom_grid, &g_custom_cap);
            rt_log("[font] custom font %s: %s (pixel grid %d per em)\n", p, g_custom.ok ? "loaded" : "cannot load, the game's font stays", g_custom_grid);
        }
    }
    return g_custom.ok ? &g_custom : NULL;
}
/* W 12-20 (B SETTINGS-B.md section 3, settings step 6): the font changes live. The latch is reset here; the engine then empties the game's
 * glyph cache (MtxFont::InitGlyphData, font_reset_want) between frames, and the next text is drawn in the new font. force = the font file
 * changed (a new import) with the setting unchanged */
int font_reset_want;
int font_gen;   /* W 12-20: +1 whenever the custom font changes (the settings menu's text caches key on it) */
int font_menu;  /* owner 12-20: the settings menu draws now (set by settings_ui_draw): its text in the custom font too, when Font = Custom */
void font_custom_set(int on, int force) {
    on = on != 0;
    if (on == font_custom_on && !force) return;
    font_custom_on = on;  /* (at start, before the game's first text, the reset finds no font yet and does nothing) */
    free(g_custom.data);
    memset(&g_custom, 0, sizeof g_custom);
    g_custom_tried = 0; g_custom_grid = 0; g_custom_cap = 0;
    font_reset_want = 1;
    font_gen++;
    rt_log("[font] custom font %s: the game's glyphs are redrawn\n", on ? "on" : "off");
}
/* the custom font's pixels per em for the game's text size: its 'H' as tall as Noto Sans's (0.714 em), on its pixel grid */
static float custom_ppem(float size, int up) {  /* up: the settings menu rounds up (never smaller than its layout's size) */
    float ppem = 0.714f * size / (g_custom_cap > 0.2f ? g_custom_cap : 0.7f);
    if (g_custom_grid) { long m = up ? (long)ceilf(ppem / (float)g_custom_grid - .05f) : lroundf(ppem / (float)g_custom_grid); ppem = (float)(m < 1 ? 1 : m) * (float)g_custom_grid; }
    return ppem;
}
int font_probe(const char *path, char *family, size_t n, int *nchars) {
    font_t f = {0};
    if (family && n) family[0] = 0;
    if (nchars) *nchars = 0;
    if (!font_open(&f, path)) { free(f.data); return -1; }
    int len = 0;
    const char *nm = stbtt_GetFontNameString(&f.info, &len, STBTT_PLATFORM_ID_MICROSOFT, STBTT_MS_EID_UNICODE_BMP, STBTT_MS_LANG_ENGLISH, 4);
    if (!nm) nm = stbtt_GetFontNameString(&f.info, &len, STBTT_PLATFORM_ID_MICROSOFT, STBTT_MS_EID_UNICODE_BMP, STBTT_MS_LANG_ENGLISH, 1);
    size_t o = 0;
    for (int i = 0; nm && family && i + 1 < len && o + 1 < n; i += 2) {  /* UTF-16BE, printable ASCII kept */
        unsigned c = (unsigned)(unsigned char)nm[i] << 8 | (unsigned char)nm[i + 1];
        if (c >= 0x20 && c < 0x7f) family[o++] = (char)c;
    }
    if (family && n) family[o < n ? o : n - 1] = 0;
    int k = 0;
    for (int cp = 0x21; cp < 0x30000 && nchars; cp++) k += stbtt_FindGlyphIndex(&f.info, cp) != 0;
    if (nchars) *nchars = k;
    free(f.data);
    return 0;
}

/* Fable 12-20 (menu fps): the advance alone, as draw_core's out[0] (the same font choice and rounding), without rasterising */
int font_advance(const char *utf8, int len, float size) {
    font_init();
    uint32_t cp = utf8_decode(utf8, len);
    font_t *f = NULL;
    int glyph = 0;
    font_t *cf = font_menu ? custom_font() : NULL;
    if (cf && cp != ' ' && (glyph = stbtt_FindGlyphIndex(&cf->info, (int)cp))) f = cf;
    else if (g_latin.ok && (glyph = stbtt_FindGlyphIndex(&g_latin.info, (int)cp))) f = &g_latin;
    else if ((f = cjk_font(cp, &glyph)) != NULL) {}
    else if (g_latin.ok) { f = &g_latin; glyph = 0; }
    if (!f) return 0;
    const int own = f == &g_custom;
    float scale = stbtt_ScaleForMappingEmToPixels(&f->info, own ? custom_ppem(size, 1) : size);
    int adv, lsb;
    stbtt_GetGlyphHMetrics(&f->info, glyph, &adv, &lsb);
    return own ? (int)lroundf(adv * scale) : (int)(adv * scale);
}

static int draw_core(const char *utf8, int len, float size, int cell, int32_t *out, int out_n, int game) {
    font_init();
    int h = font_height(size);
    if (cell > 0 && h > cell) h = cell;  /* the guest copies h x h into a cell x cell buffer */
    if (h < 1) h = 1;
    if (out_n < h * h + 2) return -1;
    memset(out, 0, sizeof(int32_t) * (size_t)(h * h + 2));
    out[1] = h;
    uint32_t cp = utf8_decode(utf8, len);
    font_t *f = NULL;
    int glyph = 0;
    font_t *cf = game || font_menu ? custom_font() : NULL;  /* the game's text, and the settings menu's (font_menu) */
    if (cf && cp != ' ' && (glyph = stbtt_FindGlyphIndex(&cf->info, (int)cp))) f = cf;  /* the player's font first (game text only) */
    else if (g_latin.ok && (glyph = stbtt_FindGlyphIndex(&g_latin.info, (int)cp))) f = &g_latin;
    else if ((f = cjk_font(cp, &glyph)) != NULL) {}
    else if (g_latin.ok) { f = &g_latin; glyph = 0; }  /* .notdef box, as Android shows tofu */
    if (!f) return h;
    const int own = f == &g_custom;
    float scale = stbtt_ScaleForMappingEmToPixels(&f->info, own ? custom_ppem(size, !game) : size);  /* Paint textSize = em size in px */
    int adv, lsb;
    stbtt_GetGlyphHMetrics(&f->info, glyph, &adv, &lsb);
    out[0] = own ? (int)lroundf(adv * scale) : (int)(adv * scale);  /* (int)measureText; the custom font: whole pixels */
    if (cp == ' ' || cp == 0x3000) return h;
    float base = 0.927734f * size;
    int base_i = (int)floorf(base);
    float shift_y = own ? 0.0f : base - (float)base_i;  /* the custom font on the pixel grid */
    int x0, y0, x1, y1, gw, gh;
    unsigned char *bm = NULL;
    /* Fable 12-20 (menu fps): the settings menu's glyphs (game = 0, the host's main thread) are rasterised once and kept: the same font, glyph
     * and size give the same bitmap. The game's own text (game = 1) goes on as before */
    enum { GC_N = 2048 };
    static struct { const font_t *f; int glyph, sizeq, gen, x0, y0, gw, gh; unsigned char *bm; } gc[GC_N];
    unsigned gh_ = 0;
    if (!game) {
        gh_ = ((unsigned)glyph * 2654435761u ^ (unsigned)(size * 64) * 40503u ^ (unsigned)(uintptr_t)f) % GC_N;
        for (unsigned i = 0, j = gh_; i < 8; i++, j = (j + 1) % GC_N)
            if (gc[j].bm && gc[j].f == f && gc[j].glyph == glyph && gc[j].sizeq == (int)(size * 64) && gc[j].gen == font_gen) { gh_ = j; bm = gc[j].bm; break; }
    }
    if (bm) { x0 = gc[gh_].x0; y0 = gc[gh_].y0; gw = gc[gh_].gw; gh = gc[gh_].gh; }
    else {
        stbtt_GetGlyphBitmapBoxSubpixel(&f->info, glyph, scale, scale, 0, shift_y, &x0, &y0, &x1, &y1);
        gw = x1 - x0; gh = y1 - y0;
        if (gw <= 0 || gh <= 0) return h;
        bm = calloc((size_t)gw * gh, 1);
        if (!bm) return h;
        stbtt_MakeGlyphBitmapSubpixel(&f->info, bm, gw, gh, gw, scale, scale, 0, shift_y, glyph);
        if (!game) {  /* kept: a free slot of the 8 probed, else the first one (replaced) */
            unsigned j = gh_, k = gh_;
            for (unsigned i = 0; i < 8; i++, k = (k + 1) % GC_N) if (!gc[k].bm) { j = k; break; }
            free(gc[j].bm);
            gc[j].f = f; gc[j].glyph = glyph; gc[j].sizeq = (int)(size * 64); gc[j].gen = font_gen;
            gc[j].x0 = x0; gc[j].y0 = y0; gc[j].gw = gw; gc[j].gh = gh; gc[j].bm = bm;
        }
    }
    for (int y = 0; y < gh; y++) {
        int ty = base_i + y0 + y;
        if (ty < 0 || ty >= h) continue;
        for (int x = 0; x < gw; x++) {
            int tx = x0 + x;
            if (tx < 0 || tx >= h) continue;
            unsigned a = bm[y * gw + x];
            if (a) out[2 + ty * h + tx] = (int32_t)(a << 24);  /* black text, the guest reads alpha only */
        }
    }
    if (game) free(bm);  /* (the menu's are kept, above) */
    return h;
}

int font_draw(const char *utf8, int len, float size, int cell, int32_t *out, int out_n) { return draw_core(utf8, len, size, cell, out, out_n, 0); }
int font_draw_game(const char *utf8, int len, float size, int cell, int32_t *out, int out_n) { return draw_core(utf8, len, size, cell, out, out_n, 1); }
