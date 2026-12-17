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

static unsigned char *slurp(const char *path) {
#ifdef __ANDROID__
    return SDL_LoadFile(path, NULL);  /* fonts are APK assets (assets/fonts): SDL reads them through the AssetManager */
#endif
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *b = malloc((size_t)n);
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    fclose(f);
    return b;
}

static void load(font_t *f, const char *dir, const char *name) {
    char p[1200];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    f->data = slurp(p);
    f->ok = f->data && stbtt_InitFont(&f->info, f->data, stbtt_GetFontOffsetForIndex(f->data, 0));
    if (!f->ok) rt_log("[font] cannot load %s: text will be blank\n", p);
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

int font_draw(const char *utf8, int len, float size, int cell, int32_t *out, int out_n) {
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
    if (g_latin.ok && (glyph = stbtt_FindGlyphIndex(&g_latin.info, (int)cp))) f = &g_latin;
    else if ((f = cjk_font(cp, &glyph)) != NULL) {}
    else if (g_latin.ok) { f = &g_latin; glyph = 0; }  /* .notdef box, as Android shows tofu */
    if (!f) return h;
    float scale = stbtt_ScaleForMappingEmToPixels(&f->info, size);  /* Paint textSize = em size in px */
    int adv, lsb;
    stbtt_GetGlyphHMetrics(&f->info, glyph, &adv, &lsb);
    out[0] = (int)(adv * scale);  /* (int)measureText */
    if (cp == ' ' || cp == 0x3000) return h;
    float base = 0.927734f * size;
    int base_i = (int)floorf(base);
    float shift_y = base - (float)base_i;
    int x0, y0, x1, y1;
    stbtt_GetGlyphBitmapBoxSubpixel(&f->info, glyph, scale, scale, 0, shift_y, &x0, &y0, &x1, &y1);
    int gw = x1 - x0, gh = y1 - y0;
    if (gw <= 0 || gh <= 0) return h;
    unsigned char *bm = calloc((size_t)gw * gh, 1);
    stbtt_MakeGlyphBitmapSubpixel(&f->info, bm, gw, gh, gw, scale, scale, 0, shift_y, glyph);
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
    free(bm);
    return h;
}
