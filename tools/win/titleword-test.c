/* Unit test of src/gfx/titleword.h (tools/ci/host-checks.sh runs it): the word's shape and outline, whole sizes that stay inside its box at every scale, and
 * which logos have room for it. The logos here are made up.
 *   cc -O1 -Wall -Werror -o titleword-test tools/win/titleword-test.c && ./titleword-test */
#include "../../src/gfx/titleword.h"
#include <stdio.h>
#include <stdlib.h>

static int g_fail;
#define OK(c, name) do { if (c) printf("PASS %s\n", name); else { printf("FAIL %s\n", name); g_fail = 1; } } while (0)
static uint8_t g_logo[TW_SHEET * TW_SHEET * 4];
static void fill(int x0, int y0, int x1, int y1, int a) { for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) g_logo[(y * TW_SHEET + x) * 4 + 3] = (uint8_t)a; }
static int near_letter(int c, int r) {
    for (int y = r - 1; y <= r + 1; y++) for (int x = c - 1; x <= c + 1; x++) if (y >= 0 && y < TW_H && x >= 0 && x < TW_W && k_title_word[y][x] == '#') return 1;
    return 0;
}
int main(void) {
    int ok = 1;
    for (int r = 0; r < TW_H; r++) ok &= strlen(k_title_word[r]) == TW_W;
    OK(ok, "every row of the word is as wide as the word");

    uint8_t *p = malloc((size_t)titleword_w(40, 30, 1) * (size_t)titleword_h(40, 30, 1) * 4);
    ok = 1;
    titleword_draw(p, 1, 1, 0);
    for (int y = 0; y < TW_H + 2; y++)
        for (int x = 0; x < TW_W + 2; x++) {
            const uint8_t *q = p + (y * (TW_W + 2) + x) * 4;
            const int in = x > 0 && y > 0 && x <= TW_W && y <= TW_H && k_title_word[y - 1][x - 1] == '#';
            ok &= in ? q[0] == 255 && q[1] == 255 && q[2] == 255 && q[3] == 255 : q[0] == 6 && q[1] == 9 && q[2] == 27 && q[3] == (near_letter(x - 1, y - 1) ? 255 : 0);
        }
    OK(ok, "one pixel each: white letters, the outline is the letters grown by one, the rest is clear");
    ok = 1;
    titleword_draw(p, 2, 2, 1);
    const int w = titleword_w(2, 2, 1), h = titleword_h(2, 2, 1);
    for (int i = 0; i < w; i++) ok &= !p[i * 4 + 3] && !p[((h - 1) * w + i) * 4 + 3];
    for (int i = 0; i < h; i++) ok &= !p[i * w * 4 + 3] && !p[(i * w + w - 1) * 4 + 3];
    OK(ok && w == k_tw_box[1][2] - k_tw_box[1][0] + 2 && h == k_tw_box[1][3] - k_tw_box[1][1] + 2, "over pixel art: as large as its box, with a clear rim");

    ok = 1;
    for (int i = 20; i < 1200; i++) {
        const float s = (float)i / 100;
        int px, line;
        titleword_size(s, &px, &line);
        ok &= px >= 1 && line >= 1 && px <= 3 * s + 1 && line <= 2 * s + 1;
        if (s >= .5f) ok &= titleword_w(px, line, 0) <= (k_tw_box[0][2] - k_tw_box[0][0]) * s + 2 && titleword_h(px, line, 0) <= (k_tw_box[0][3] - k_tw_box[0][1]) * s + 2;
    }
    OK(ok, "over the HD Redrawn logo: whole pixels, never larger than its box by more than a pixel at each side");

    OK(!titleword_room(g_logo, 0) && !titleword_room(g_logo, 1), "an empty picture is no title logo");
    fill(26, 157, 402, 163, 255);
    OK(titleword_room(g_logo, 0) && titleword_room(g_logo, 1), "the line under the title, nothing below it: room");
    fill(230, 163, 380, 250, 255); fill(40, 163, 100, 185, 255);
    OK(titleword_room(g_logo, 0) && titleword_room(g_logo, 1), "the figures at both sides: room");
    fill(140, 180, 141, 181, 1);
    OK(!titleword_room(g_logo, 0) && !titleword_room(g_logo, 1), "one faint pixel in the box: no room (the Japanese logo's second title)");
    fill(140, 180, 141, 181, 0); fill(180, 157, 190, 163, 0);
    OK(!titleword_room(g_logo, 0) && !titleword_room(g_logo, 1), "a broken line: another logo");
    free(p);
    return g_fail;
}
