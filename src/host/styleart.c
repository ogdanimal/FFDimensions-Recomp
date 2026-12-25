/* see styleart.h. The style's sheet has the places of the game's own UI sheet (256 x 256): the hand of 16 x 12 pixels at 1.5 times its size (every second
 * pixel is two wide and high, pixpack.c pixpack_even_hand), the arrows with every pixel 2 x 2. They are read back to one entry a pixel; a place that is
 * not made like that is another artist's or the game's own picture and is left alone. */
#include "styleart.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>
#include "custom_assets.h"
#include "settings_ui.h"
#include "../third_party/stb/stb_image.h"

static struct { int style, gen; uint8_t px[SA_N][16 * 12 * 4]; style_pic_t pic[SA_N]; } g = {.style = -1};
/* pixel (c, r)'s texels: first .. first + 1 for a wide one. The arrow that points down starts half a pixel up: its first row is one texel high */
typedef struct { int x, y, w, h, hand, half, solid; } place_t;
static const place_t k_place[SA_N] = {
    {165, 118, 16, 12, 1, 0, 80}, {224, 0, 8, 8, 0, 0, 20}, {0, 16, 8, 8, 0, 0, 20}, {104, 2, 8, 6, 0, 1, 20},
};
static int texel(const place_t *p, int k, int row, int *wide) {
    if (p->hand) { *wide = k & 1; return k + k / 2; }
    if (row && p->half) { *wide = k > 0; return k ? 2 * k - 1 : 0; }
    *wide = 1;
    return 2 * k;
}
static int take(const place_t *p, const uint8_t *s, uint8_t *o) {  /* s: 256 x 256 */
    int solid = 0;
    for (int r = 0; r < p->h; r++)
        for (int c = 0; c < p->w; c++) {
            int dx, dy;
            const int x = p->x + texel(p, c, 0, &dx), y = p->y + texel(p, r, 1, &dy);
            const uint8_t *q = s + (y * 256 + x) * 4;
            for (int j = 0; j <= dy; j++) for (int i = 0; i <= dx; i++) if (memcmp(q, s + ((y + j) * 256 + x + i) * 4, 4)) return 0;
            memcpy(o + (r * p->w + c) * 4, q, 4);
            solid += q[3] == 255;
        }
    return solid >= p->solid;
}
unsigned style_art_key(void) { const int st = settings_ui_window_key() >> 16; return st ? (unsigned)custom_art_gen() << 2 | (unsigned)st : 0; }
const style_pic_t *style_art(int what) {
    const int st = settings_ui_window_key() >> 16;
    if (!st || what < 0 || what >= SA_N) return NULL;
    if (g.style != st || g.gen != custom_art_gen()) {
        char path[1300];
        int w = 0, h = 0, n = 0;
        g.style = st; g.gen = custom_art_gen();
        snprintf(path, sizeof path, "%s/styles/%s/sysimg0_0.png", custom_dir(), st == 1 ? "thin" : "thick");
        size_t len = 0;
        uint8_t *f = SDL_LoadFile(path, &len);
        uint8_t *s = f && len < 1 << 22 && stbi_info_from_memory(f, (int)len, &w, &h, &n) && w == 256 && h == 256 ? stbi_load_from_memory(f, (int)len, &w, &h, &n, 4) : NULL;
        SDL_free(f);
        for (int i = 0; i < SA_N; i++) g.pic[i] = (style_pic_t){k_place[i].w, k_place[i].h, s && take(&k_place[i], s, g.px[i]) ? g.px[i] : NULL};
        stbi_image_free(s);
    }
    return g.pic[what].px ? &g.pic[what] : NULL;
}
