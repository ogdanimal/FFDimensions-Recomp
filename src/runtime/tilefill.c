/* tilefill.h: empty tiles of the map sheets, filled with their neighbour in the same sheet */
#include "tilefill.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "jobart.h"
#include "pixpack.h"
#include "testhooks.h"

void rt_log(const char *fmt, ...);  /* each engine defines it */

static const struct { uint8_t set, empty, from; } k_fill[] = {
    {9, 0x36, 0x48},                                                        /* sand: the jump spots (2:1400, 2:1401) */
    {9, 0x61, 0x51}, {9, 0x83, 0x91},                                       /* corners of a wood (2:1401) */
    {13, 0x35, 0x31}, {13, 0x36, 0x33}, {13, 0x43, 0x54},                   /* ferns: edges and a corner (4:2011, 4:2012, 6:2003) */
    {24, 0x35, 0x31}, {24, 0x36, 0x33}, {24, 0x43, 0x54}, {24, 0x52, 0x32}, /* the same (3:1600, 3:1603, 6:2009) */
    {74, 0x36, 0x33}, {74, 0x52, 0x32},                                     /* the same (7:553) */
    {39, 0x71, 0x72}, {39, 0x75, 0x01}, {50, 0x71, 0x72}, {50, 0x75, 0x01}, /* ground at the foot of a cliff (6:2006, 6:2010, 7:1100 - 7:1104) */
};

int tilefill_on(void) {  /* TEST FFD_NO_TILE_FILL=1: as the original (pictures of before) */
    static int on = -1;
    if (on < 0) { on = !test_getenv("FFD_NO_TILE_FILL"); }
    return on;
}
static int is_empty(const uint8_t *px, int w, int s, int bpp, const uint8_t *pal, int t) {
    for (int y = 0; y < s; y++)
        for (int x = 0; x < s; x++) {
            const uint8_t *p = px + ((size_t)((t >> 4) * s + y) * w + (size_t)((t & 15) * s + x)) * bpp;
            if ((bpp == 1 ? pal[*p * 4 + 3] : p[3]) != 0) return 0;
        }
    return 1;
}
/* The jump spots of 2:1400 and 2:1401: the game's own sign on the filled piece of sand. The later mountain maps (12:1620 - 12:1622) have it at the
 * same place of their sheet, 77. It is read from the player's own files, in Pixel Mode from the same kind of art as the sheet */
enum { JUMP_SET = 9, JUMP_TILE = 0x36 };
static void jump_sign(uint8_t *px, int w, int h, int bpp, const uint8_t *pal) {
    enum { SOURCE = 77, GROUND = 60 };  /* GROUND: red over blue; the ground of the sheet with the sign has 99 and more, the sign 48 at most */
    int sw = 0, sh = 0;
    char nm[24];
    snprintf(nm, sizeof nm, "mc%d_0", SOURCE);
    uint8_t *src = bpp == 4 ? pixpack_other(nm, w, h) : NULL;
    if (src) { sw = w; sh = h; }
    else { strcat(nm, ".dat"); src = jobart_game_sheet(nm, &sw, &sh); }  /* (a set without that sheet: the game's) */
    const int s = w / 16, at = (JUMP_TILE >> 4) * s * w + (JUMP_TILE & 15) * s;
    int n = 0;
    if (src && sw == w && sh == h)
        for (int y = 0; y < s; y++)
            for (int x = 0; x < s; x++) {
                const uint8_t *q = src + (size_t)(at + y * w + x) * 4;
                uint8_t *p = px + (size_t)(at + y * w + x) * (size_t)bpp;
                if (q[3] < 128 || q[0] - q[2] >= GROUND) continue;
                n++;
                if (bpp == 4) { memcpy(p, q, 4); continue; }
                int best = 0, far = 1 << 30;  /* the nearest of the sheet's 256 colours: it has nearly the same ones for its crystal */
                for (int c = 0; c < 256; c++) {
                    const uint8_t *k = pal + 4 * c;
                    const int r = k[0] - q[0], g = k[1] - q[1], b = k[2] - q[2], d = r * r + g * g + b * b;
                    if (k[3] == 255 && d < far) { far = d; best = c; }
                }
                *p = (uint8_t)best;
            }
    free(src);
    rt_log("tilefill: the jump sign, %d pixels from %s\n", n, nm);
}
int tilefill_sheet(const char *name, uint8_t *px, int w, int h, int bpp, const uint8_t *pal) {
    int set, n = 0;
    if (!tilefill_on() || !name || !px || w != h || w % 16 || (bpp != 4 && !(bpp == 1 && pal)) || sscanf(name, "mc%d_", &set) != 1) return 0;
    const int s = w / 16;
    for (size_t i = 0; i < sizeof k_fill / sizeof *k_fill; i++) {
        const int a = k_fill[i].empty, b = k_fill[i].from;
        if (k_fill[i].set != set || !is_empty(px, w, s, bpp, pal, a) || is_empty(px, w, s, bpp, pal, b)) continue;
        for (int y = 0; y < s; y++)
            memcpy(px + ((size_t)((a >> 4) * s + y) * w + (size_t)((a & 15) * s)) * bpp, px + ((size_t)((b >> 4) * s + y) * w + (size_t)((b & 15) * s)) * bpp, (size_t)s * bpp);
        if (set == JUMP_SET && a == JUMP_TILE) jump_sign(px, w, h, bpp, pal);
        n++;
    }
    if (n) rt_log("tilefill: %s: %d empty tiles filled\n", name, n);
    return n;
}
