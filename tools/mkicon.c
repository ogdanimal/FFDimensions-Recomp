/* Placeholder app icon: a blue rounded square with "FFD" in Noto Sans. No game art.
 * Build: clang -O2 -o mkicon tools/mkicon.c -lm ; run: mkicon NotoSans-Regular.ttf out.png */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define STB_TRUETYPE_IMPLEMENTATION
#include "../src/third_party/stb/stb_truetype.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../src/third_party/stb/stb_image_write.h"

#define S 1024
int main(int argc, char **argv) {
    if (argc < 3) return 2;
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 1;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *ttf = malloc(n);
    if (fread(ttf, 1, n, f) != (size_t)n) return 1;
    fclose(f);
    stbtt_fontinfo fi;
    stbtt_InitFont(&fi, ttf, 0);
    static unsigned char px[S * S * 4], cov[S * S];
    /* macOS icon grid: the rounded square covers ~80% of the canvas */
    float m = S * 0.1f, r = S * 0.18f;
    for (int y = 0; y < S; y++)
        for (int x = 0; x < S; x++) {
            float dx = fabsf(x + 0.5f - S / 2) - (S / 2 - m - r), dy = fabsf(y + 0.5f - S / 2) - (S / 2 - m - r);
            float d = sqrtf((dx > 0 ? dx : 0) * (dx > 0 ? dx : 0) + (dy > 0 ? dy : 0) * (dy > 0 ? dy : 0)) - r;
            float a = 0.5f - d;  /* 1px antialiased edge */
            a = a < 0 ? 0 : a > 1 ? 1 : a;
            float t = (float)y / S;
            unsigned char *p = px + 4 * (y * S + x);
            p[0] = (unsigned char)(40 + 30 * t);
            p[1] = (unsigned char)(90 + 50 * t);
            p[2] = (unsigned char)(200 - 40 * t);
            p[3] = (unsigned char)(a * 255);
        }
    /* text, centred */
    const char *txt = "FFD";
    float sc = stbtt_ScaleForPixelHeight(&fi, S * 0.36f);
    int asc, desc, gap;
    stbtt_GetFontVMetrics(&fi, &asc, &desc, &gap);
    float w = 0;
    for (const char *c = txt; *c; c++) { int adv, lsb; stbtt_GetCodepointHMetrics(&fi, *c, &adv, &lsb); w += adv * sc; }
    float x0 = (S - w) / 2, base = S / 2 + (asc + desc) * sc / 2 * 0.0f + S * 0.13f;
    for (const char *c = txt; *c; c++) {
        int adv, lsb, ix0, iy0, ix1, iy1;
        stbtt_GetCodepointHMetrics(&fi, *c, &adv, &lsb);
        stbtt_GetCodepointBitmapBox(&fi, *c, sc, sc, &ix0, &iy0, &ix1, &iy1);
        int gw = ix1 - ix0, gh = iy1 - iy0;
        unsigned char *bm = calloc(gw * gh, 1);
        stbtt_MakeCodepointBitmap(&fi, bm, gw, gh, gw, sc, sc, *c);
        for (int y = 0; y < gh; y++)
            for (int x = 0; x < gw; x++) {
                int X = (int)x0 + ix0 + x, Y = (int)base + iy0 + y;
                if (X < 0 || Y < 0 || X >= S || Y >= S) continue;
                float a = bm[y * gw + x] / 255.0f;
                unsigned char *p = px + 4 * (Y * S + X);
                for (int k = 0; k < 3; k++) p[k] = (unsigned char)(p[k] * (1 - a) + 255 * a);
            }
        free(bm);
        x0 += adv * sc;
    }
    (void)cov;
    return !stbi_write_png(argv[2], S, S, 4, px, S * 4);
}
