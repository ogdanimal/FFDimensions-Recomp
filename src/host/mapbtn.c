/* See mapbtn.h. It is there when the game's own Menu button is: not in a scene, a message, a shop, nor below the banner with a place's name.
 * Its look and size are those of the game's button, 96 x 40 of its 640 x 384; its usual place is right under the Menu button (owner, 12-28: not in the middle of
 * the screen), also on the world map, where the game's own in the middle isn't drawn. Moved, it stays where the player put it, whatever lies there (the
 * game's buttons win a tap: touch_info_local). With the on-screen gamepad up it is one of the gamepad's buttons and looks like them (TouchControl.MAP):
 * then this file only says whether there is a map here, and takes the tap. */
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_timer.h>
#include "mapbtn.h"
#include "bluepage.h"
#include "mappage.h"
#include "settings.h"
#include "settings_ui.h"
#include "textbox.h"
#include "../gfx/gl1.h"
#include "../runtime/font.h"
#include "../runtime/minimap.h"
#include "../runtime/runtime.h"
#include "../runtime/testhooks.h"
#include "../runtime/wsaxis.h"

enum { KEEP_SLOT = 11, BX = 540, BY = 6, BW = 96, BH = 40, NEAR = 6 };  /* gl1_overlay_rgba_keep's; NEAR: a finger may miss it by so much */
typedef struct { float x, y, w, h, s; } box_t;  /* window pixels; s: a unit of the button there */
static box_t g_at;             /* where it was drawn last; w 0 = not on the screen */
static int g_press;            /* 1 = a finger that began on it is down, 2 = and is still on it, 3 = one that began on the game's own, which is not drawn */
static float g_cover[4];       /* on the world map, where the mini map is: left, top, right, bottom, 0..1 of the window. It stays while a message hides the button */
static _Atomic uint64_t g_shown;  /* g_at for mapbtn_at: left, top, right, bottom in 1/65535 of the window */

/* what the layout says: set[0] moved, [1] [2] its middle, 0..1 of the window, [3] its own size, [4] the editor is open and draws it, [5] the gamepad
 * is up and draws it */
enum { SETS = 6 };
static void layout(float set[SETS]) {
    set[0] = set[1] = set[2] = set[4] = set[5] = 0; set[3] = 1;
#ifdef __ANDROID__
    for (int i = 0; i < SETS; i++) {
        char name[32];
        snprintf(name, sizeof name, "ffd.map_set_%d", i);
        set[i] = SDL_GetFloatProperty(SDL_GetGlobalProperties(), name, set[i]);
    }
#else
    const char *e = test_getenv("FFD_TEST_MAP_BUTTON");  /* TEST "moved x y size editor pad"; pad 0, 1 or a frame */
    static int frame;
    if (e) sscanf(e, "%f %f %f %f %f %f", &set[0], &set[1], &set[2], &set[3], &set[4], &set[5]);
    frame++;
    if (set[5] > 1.5f) set[5] = (float)frame >= set[5];  /* over 1: the gamepad comes up at that frame, as with the first touch on Android */
#endif
    if (!(set[3] >= .3f && set[3] <= 4)) set[3] = 1;
}
static box_t place(int win_w, int win_h, const float set[SETS]) {
    static struct { int w, h; float s, at[4]; } menu;  /* the game's Menu button, as it stood last */
    float ox, oy;
    const float s = ws_box(win_w, win_h, &ox, &oy);
    if (menu.w != win_w || menu.h != win_h || menu.s != s) {
        menu.w = win_w; menu.h = win_h; menu.s = s;
        menu.at[0] = ox + BX * s; menu.at[1] = oy + (float)(BY - rt_ws_dy()) * s; menu.at[2] = menu.at[0] + BW * s; menu.at[3] = menu.at[1] + BH * s;
    }
    (void)padui_game_menu_at(menu.at);
    box_t b = {.w = BW * s * set[3], .h = BH * s * set[3], .s = s * set[3]};
    b.x = set[0] > .5f ? set[1] * (float)win_w - b.w / 2 : menu.at[2] - b.w;
    b.y = set[0] > .5f ? set[2] * (float)win_h - b.h / 2 : menu.at[3] + 6 * s;
    b.x = fmaxf(0, fminf(b.x, (float)win_w - b.w)); b.y = fmaxf(0, fminf(b.y, (float)win_h - b.h));
    return b;
}
static void make(ov_canvas *c, float s, const char *word, int down) {
    const float w = BW, h = BH, line = 1.6f;
    ov_begin(c, (int)ceilf(w * s), (int)ceilf(h * s), 0);
    ov_over = 1;
    bp_view(c, s, 0, 0);
    bp_rect(0, 0, w, h, h / 2, 0xfff4f6f4u, 0xffdce4e0u, 1);
    bp_rect(line, line, w - 2 * line, h - 2 * line, h / 2 - line, down ? 0xff8a5a3cu : 0xffba7258u, down ? 0xff4a3424u : 0xff5a3f3au, 1);
    /* the game's Menu button right above lets a seventh of the picture through its body, not through its edge */
    const float r = (h / 2 - line) * s, left = line * s + r, right = (w - line) * s - r, mid = h * s / 2;
    for (int y = 0; y < c->h; y++)
        for (int x = 0; x < c->w; x++) {
            const float px = (float)x + .5f, dx = px < left ? left - px : px > right ? px - right : 0, in = r + .5f - hypotf(dx, (float)y + .5f - mid);
            uint8_t *d = c->px + ((size_t)y * (size_t)c->w + (size_t)x) * 4 + 3;
            *d = (uint8_t)((float)*d * (1 - .14f * (in < 0 ? 0 : in > 1 ? 1 : in)) + .5f);
        }
    font_menu = font_custom_on;  /* the player's own font, as the game's button has it */
    float z = 14 * s;
    while (z > 6 * s && (float)ov_text_width(z, word) > (w - 20) * s) z -= .5f;
    int x0, y0, x1, y1, m0, m1, m2, m3;
    ov_text_ink(z, word, &x0, &y0, &x1, &y1);
    ov_text_ink(z, (unsigned char)word[0] < 0x80 ? "M" : word, &m0, &m1, &m2, &m3);  /* the middle of a capital is the button's middle, not that of the word with its "p" (owner, 12-28) */
    const int x = (int)lroundf((w * s - (float)(x1 - x0)) / 2) - x0, y = (int)lroundf((h * s - (float)(m3 - m1)) / 2) - m1, o = (int)fmaxf(s / 2, 1);
    ov_text(c, x + o, y + o, z, word, 0x302820);
    ov_text(c, x, y, z, word, 0xffffff);
    font_menu = 0;
    ov_over = 0;
}
/* to the gamepad: is there a map here; and the colours of our windows for the editor's bar. 1 = its Map button was pressed */
static int tell(int here) {
#ifdef __ANDROID__
    static int was = -1;
    static uint32_t top, bottom;
    const SDL_PropertiesID p = SDL_GetGlobalProperties();
    uint32_t t, u;
    if (here != was) SDL_SetNumberProperty(p, "ffd.map_here", was = here);
    bp_window_colours(&t, &u);
    if (t != top || u != bottom) {
        SDL_SetNumberProperty(p, "ffd.window_top", top = t);
        SDL_SetNumberProperty(p, "ffd.window_bottom", bottom = u);
    }
    if (!SDL_GetNumberProperty(p, "ffd.map_tap", 0)) return 0;
    SDL_SetNumberProperty(p, "ffd.map_tap", 0);
    return here;
#else
    (void)here;
    return 0;
#endif
}
static void open_it(void) { if (padui_game_map()) padui_tap_game_map(); else padui_ask_map(); }
static uint64_t part(float v, int of) { v = v / (float)of * 65535; return (uint64_t)(v < 0 ? 0 : v > 65535 ? 65535 : v); }
void mapbtn_draw(int win_w, int win_h) {
    static ov_canvas cv;
    static char was[96];
    float set[SETS];
    static uint64_t until;  /* so long our button still takes a tap after the gamepad came up; 0 = the gamepad is not up */
    const box_t last = g_at;
    g_at.w = 0;
    if (win_w < 1 || win_h < 1) return;
    layout(set);
    const box_t b = place(win_w, win_h, set);
    const int touch = !ctrlui_active(), editor = set[4] > .5f, pad = set[5] > .5f;
    ctrlui_own_map(touch);
    const int here = touch && !padui_modal && !settings_ui_active() && !textbox_active() && (padui_game_map() || (ctrlui_field_menu() && mappage_can()));
    if (tell(here && pad && !editor)) open_it();
    if (!touch || pad || editor) g_cover[2] = 0;
    else if (here && padui_game_map()) { g_cover[0] = b.x / (float)win_w; g_cover[1] = b.y / (float)win_h; g_cover[2] = (b.x + b.w) / (float)win_w; g_cover[3] = (b.y + b.h) / (float)win_h; }
    if (!here || pad || editor) {
        atomic_store(&g_shown, 0);
        if (here && !editor && last.w > 0) {  /* the touch that brings the gamepad up is not the gamepad's: the finger is on our button, or its press is still on the way */
            if (!until) until = SDL_GetTicks() + 400;
            if (g_press || SDL_GetTicks() < until) { g_at = last; return; }
        }
        g_press = 0;
        return;
    }
    until = 0;
    const char *word = padui_sysmsg(489);
    char key[96];
    if (!word || !*word) word = "Map";
    snprintf(key, sizeof key, "%.3f %d %d %d %s", (double)b.s, g_press == 2, font_custom_on, font_gen, word);
    const int anew = strcmp(key, was) != 0;
    if (anew) { make(&cv, b.s, word, g_press == 2); memcpy(was, key, sizeof was); }
    gl1_overlay_rgba_keep(cv.px, cv.w, cv.h, (int)lroundf(b.x), (int)lroundf(b.y), KEEP_SLOT, anew);
    g_at = b;
    atomic_store(&g_shown, part(b.x, win_w) << 48 | part(b.y, win_h) << 32 | part(b.x + b.w, win_w) << 16 | part(b.y + b.h, win_h));
}
int mapbtn_cover(float b[4]) {
    if (g_cover[2] <= 0) return 0;
    memcpy(b, g_cover, sizeof g_cover);
    return 1;
}
int mapbtn_at(float x, float y) {
    const uint64_t r = atomic_load(&g_shown);
    x *= 65535; y *= 65535;
    return r && x >= (float)(r >> 48) && y >= (float)(r >> 32 & 0xffff) && x <= (float)(r >> 16 & 0xffff) && y <= (float)(r & 0xffff);
}
int mapbtn_over(const float b[4]) {
    const uint64_t r = atomic_load(&g_shown);
    return r && b[2] * 65535 > (float)(r >> 48) && b[3] * 65535 > (float)(r >> 32 & 0xffff) && b[0] * 65535 < (float)(r >> 16 & 0xffff) && b[1] * 65535 < (float)(r & 0xffff);
}
int mapbtn_pointer(int action, float x, float y) {
    const float m = NEAR * g_at.s;
    const int on = g_at.w > 0 && x >= g_at.x - m && y >= g_at.y - m && x < g_at.x + g_at.w + m && y < g_at.y + g_at.h + m;
    if (action == 0) g_press = on ? 2 : ctrlui_own_map_on() && !ctrlui_active() && padui_game_map_at(x, y) ? 3 : 0;
    if (!g_press) return 0;
    if (action == 1 && g_press != 3) g_press = on ? 2 : 1;
    if (action == 2) {
        if (g_press == 2 && on) open_it();
        g_press = 0;
    }
    return 1;
}
