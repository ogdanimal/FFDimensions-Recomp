/* The port's own word on the title screen (owner 12-24): "Recomp" in Lantern Pixel, the owner's own font, over the logo the game draws from the player's files,
 * between its two figures and below the line under the title. gl1.cpp adds it to the logo's own draw (title_word), so it fades and moves with it.
 * Only this word is here, no picture of the game. Places are pixels of the logo's 512 x 512 sheet (1 = a unit of the game's 640 x 384). Plain C, for the unit
 * test tools/win/titleword-test.c. */
#ifndef FFD_TITLEWORD_H
#define FFD_TITLEWORD_H
#include <stdint.h>
#include <string.h>

enum { TW_SHEET = 512, TW_W = 37, TW_H = 10 };  /* the letters, in pixels of the font */
static const char *const k_title_word[TW_H] = {
    "####                                 ",
    "#   #                                ",
    "#   #  ###   ###   ###  ### ##  # ## ",
    "#   # #   # #   # #   # #  #  # ##  #",
    "####  ##### #     #   # #  #  # #   #",
    "# #   #     #     #   # #  #  # #   #",
    "#  #  #   # #   # #   # #  #  # ##  #",
    "#   #  ###   ###   ###  #  #  # # ## ",
    "                                #    ",
    "                                #    ",
};
/* its box with the outline (x0, y0, x1, y1): over the HD Redrawn logo a pixel of the font is 3 of the sheet and the outline 2; over a pixel art logo it is one pixel
 * of that art, 2 of the sheet, the outline as well. (HD: one clear pixel to the figures at every side, for their soft edge) */
static const int k_tw_box[2][4] = {{112, 173, 227, 207}, {132, 172, 210, 196}};

/* is there room for it on this logo (RGBA, TW_SHEET square)? The box is clear, and right above it is the line under the title. The Japanese logo has its second
 * title there: no word on it, nor on a player's own logo of another shape */
static int titleword_room(const uint8_t *rgba, int pixel_art) {
    const int *b = k_tw_box[pixel_art != 0];
#define TW_A(x, y) rgba[((size_t)(y) * TW_SHEET + (size_t)(x)) * 4 + 3]
    for (int y = b[1]; y < b[3]; y++)
        for (int x = b[0]; x < b[2]; x++) if (TW_A(x, y)) return 0;
    for (int y = b[1] - 1; y > b[1] - 20; y--) {
        int x = b[0];
        while (x < b[2] && TW_A(x, y) > 200) x++;
        if (x == b[2]) return 1;
    }
#undef TW_A
    return 0;
}
static int titleword_w(int px, int line, int rim) { return TW_W * px + 2 * (line + rim); }
static int titleword_h(int px, int line, int rim) { return TW_H * px + 2 * (line + rim); }
/* the word with px pixels to one of the font, an outline of line pixels and a clear rim around it: RGBA into out (w * h * 4). The clear part has the outline's
 * colour, for a linear filter */
static void titleword_draw(uint8_t *out, int px, int line, int rim) {
    const int w = titleword_w(px, line, rim), h = titleword_h(px, line, rim), at = line + rim;
    for (int i = 0; i < w * h; i++) { out[i * 4] = 6; out[i * 4 + 1] = 9; out[i * 4 + 2] = 27; out[i * 4 + 3] = 0; }
    for (int pass = 0; pass < 2; pass++)  /* the outline: every pixel grown by line; then the letters */
        for (int r = 0; r < TW_H; r++)
            for (int c = 0; c < TW_W; c++) {
                if (k_title_word[r][c] != '#') continue;
                const int g = pass ? 0 : line, x0 = at + c * px - g, y0 = at + r * px - g;
                for (int y = y0; y < y0 + px + 2 * g; y++)
                    for (int x = x0; x < x0 + px + 2 * g; x++) {
                        uint8_t *p = out + ((size_t)y * (size_t)w + (size_t)x) * 4;
                        if (pass) p[0] = p[1] = p[2] = 255;
                        p[3] = 255;
                    }
            }
}
/* over the HD Redrawn logo, drawn at scale window pixels to one of the sheet: whole window pixels, rounded down, so that it never reaches the figures */
static void titleword_size(float scale, int *px, int *line) {
    *px = (int)(3 * scale + .01f); if (*px < 1) *px = 1;
    *line = (int)(2 * scale + .5f); if (*line < 1) *line = 1;
}
#endif
