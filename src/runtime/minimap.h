/* The world map's mini map: where it sits and how big it is (owner 12-26: Settings > Interface > Mini map). Shared by both engines (enhance.c 0x3caf38,
 * v113/enhance113.c 0xb27ad), the settings menu and tools/smoke/minimap-place.c. Plan: docs/decomp/MINIMAP-PLACE.md on the decomp branch.
 *
 * FieldClass::DrawMiniMap draws the picture, the event marks and the hero's mark in one 120 x 120 square of the 640 x 384 box: x 514, y 52 (right,
 * under the Menu button; the game's data says right and nothing in the code changes it) or x 6, y 6 (left). One move and one scale around that call
 * take everything along. Standard at 100 % is the game's own place, only moved out to the side by dx as before. */
#ifndef FFD_MINIMAP_H
#define FFD_MINIMAP_H

enum { MM_STANDARD, MM_TOP_LEFT, MM_TOP_RIGHT, MM_BOTTOM_LEFT, MM_BOTTOM_RIGHT, MM_PLACES };
/* the picture whose edges it keeps to (owner 12-26, Screen area): a centred 4:3 one, a centred 16:9 one (the default: where the field's own buttons are, as
 * before), the whole window; never further out than the window */
enum { MM_AREA_4_3, MM_AREA_16_9, MM_AREA_FULL, MM_AREAS };
enum { MM_SIDE = 120, MM_EDGE = 6 };  /* the square; the gap to the screen's edge in a corner (the game's own on the left) */

/* host/settings.c: the settings mini_map_place / mini_map_size / mini_map_area. g_mm_pad: Android's on-screen gamepad stands over the game (settings_ui.c; kept while the
 * settings are open, where it hides). g_mm_prompt: a line of button hints is at the bottom of this picture (promptbar.c) */
extern int g_mm_place, g_mm_size, g_mm_area, g_mm_pad, g_mm_prompt;
/* the buttons of that gamepad (M, Nova, 12-26: on a 4:3 screen A B X Y stood on the map): one box each, left, top, right, bottom as parts of the window.
 * 0 = none are drawn (settings_ui.c mm_covers_poll) */
enum { MM_COVERS = 16 };
extern int g_mm_ncover;
extern float g_mm_cover[MM_COVERS][4];

static inline int mm_bottom(int place) { return place == MM_BOTTOM_LEFT || place == MM_BOTTOM_RIGHT; }
/* the place that is drawn: with touch controls (the touch look: the game's slide pad; the on-screen gamepad: its stick and A B X Y) the two lower corners
 * are under the player's thumbs, so a lower corner is drawn as Standard. The setting itself stays */
static inline int mm_drawn(int place, int touch) { return place <= MM_STANDARD || place >= MM_PLACES || (touch && mm_bottom(place)) ? MM_STANDARD : place; }
static inline int mm_is_standard(int place, int size, int area) { return place == MM_STANDARD && size == 100 && area == MM_AREA_16_9; }

typedef struct {
    int right;     /* the game's own side: 1 right (x 514, y 52), 0 left (x 6, y 6) */
    int dx, dy;    /* the room beside / above and below the 640 x 384 box that the field's own buttons use (dx: at most a 16:9 picture's) */
    int wide;      /* the room beside the box up to the window's edge, less its side inset (a notch) */
    int touch;     /* touch controls are on the screen (mm_drawn); the strip of buttons at the top (Menu, Save, Map, Embark, L, R) keeps its room */
    int timer;     /* the countdown stands at the bottom right (y 366) */
    int money;     /* the Gil window at the left: 0 none, 1 below a message at the top (y 92), 2 above one at the bottom (up to y 268) */
    float low;     /* units at the window's bottom that are taken: the screen's own inset, or the line of button hints */
} mm_in_t;

/* the room beside the box in the chosen area; 4:3 is narrower than the box unless the window is taller (384 units high: 512 wide, 64 inside it) */
static inline int mm_side(int area, const mm_in_t *in) {
    if (area == MM_AREA_FULL) return in->wide > in->dx ? in->wide : in->dx;
    if (area != MM_AREA_4_3) return in->dx;
    const int m = ((384 + 2 * in->dy) * 4 / 3 - 640) / 2;
    return m < in->dx ? m : in->dx;
}
/* the game's point p is drawn at p * k + t */
static inline void mm_layout(int place, int size, int area, const mm_in_t *in, float *tx, float *ty, float *k) {
    const int dx = mm_side(area, in);
    const int x0 = in->right ? 514 : 6, y0 = in->right ? 52 : 6;
    const float f = (float)(size < 75 ? 75 : size > 150 ? 150 : size) / 100.0f, w = MM_SIDE * f;
    float x, y;
    place = mm_drawn(place, in->touch);
    if (place == MM_STANDARD) {  /* it grows from its corner at the screen's side */
        x = in->right ? (float)(x0 + MM_SIDE + dx) - w : (float)(x0 - dx);
        y = (float)y0;
    } else {
        const int left = place == MM_TOP_LEFT || place == MM_BOTTOM_LEFT;
        x = left ? (float)(MM_EDGE - dx) : (float)(640 + dx - MM_EDGE) - w;
        if (mm_bottom(place)) {
            float b = (float)(384 + in->dy - MM_EDGE);
            if (in->low > 0 && b > (float)(384 + in->dy) - in->low - 2) b = (float)(384 + in->dy) - in->low - 2;
            if (!left && in->timer && b > 362) b = 362;
            if (left && in->money == 2 && b > 216) b = 216;
            y = b - w;
        } else {
            y = (float)((in->touch ? 52 : MM_EDGE) - in->dy);
            if (left && in->money == 1 && y < 144) y = 144;
        }
        if (y < (float)(MM_EDGE - in->dy)) y = (float)(MM_EDGE - in->dy);
    }
    *k = f;
    *tx = x - f * (float)x0;
    *ty = y - f * (float)y0;
}
/* how much of the map drawn like this stands under buttons, in pixels (0 = clear). W x H: the window, s: its pixels per unit, the 640 x 384 box in the middle */
static inline float mm_covered(const mm_in_t *in, float tx, float ty, float k, float W, float H, float s) {
    const float x = W / 2 + ((float)(in->right ? 514 : 6) * k + tx - 320) * s, y = H / 2 + ((float)(in->right ? 52 : 6) * k + ty - 192) * s, side = MM_SIDE * k * s;
    float sum = 0;
    for (int i = 0; i < g_mm_ncover && i < MM_COVERS; i++) {
        const float *b = g_mm_cover[i];
        const float l = b[0] * W > x ? b[0] * W : x, r = b[2] * W < x + side ? b[2] * W : x + side, t = b[1] * H > y ? b[1] * H : y, u = b[3] * H < y + side ? b[3] * H : y + side;
        if (r - l > 1 && u - t > 1) sum += (r - l) * (u - t);
    }
    return sum;
}
/* where it is drawn: the chosen place, or while a button of the on-screen gamepad stands on it there the top left; from there to the right until it is clear
 * (Nova, 4:3: the stick reaches into the corner, M 12-27), but not onto the hero in the middle; a big map as big as there is room for. Nowhere clear: the one
 * of the two places with less under buttons */
enum { MM_HERO = 24 };  /* half the hero's room, units */
static inline void mm_free_layout(int place, int size, int area, const mm_in_t *in, float W, float H, float s, float *tx, float *ty, float *k) {
    float x, y, f;
    mm_layout(place, size, area, in, tx, ty, k);
    const float here = g_mm_ncover > 0 ? mm_covered(in, *tx, *ty, *k, W, H, s) : 0;
    if (here <= 0) return;
    for (int z = size; z >= 75; z -= 5) {
        mm_layout(MM_TOP_LEFT, z, area, in, &x, &y, &f);
        if (mm_covered(in, x, y, f, W, H, s) <= 0) { *tx = x; *ty = y; *k = f; return; }
        const float end = 320 - MM_HERO - MM_SIDE * f - (float)(in->right ? 514 : 6) * f;
        for (float m = x; m <= end; m += 1) if (mm_covered(in, m, y, f, W, H, s) <= 0) { *tx = m; *ty = y; *k = f; return; }
    }
    mm_layout(MM_TOP_LEFT, size, area, in, &x, &y, &f);
    if (mm_covered(in, x, y, f, W, H, s) < here) { *tx = x; *ty = y; *k = f; }
}
#endif
