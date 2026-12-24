/* See rifts_title.h. */
#include <string.h>
#include <stdio.h>
#include "rifts_title.h"
#include "overlay.h"
#include "datadir.h"
#include "settings_ui.h"
#include "textbox.h"
#include "menusound.h"
#include "../gfx/gl1.h"
#include "../runtime/runtime.h"
#include "../runtime/font.h"

/* the title itself: press start, or its menu (New Game, Resume ...). Not its help screens, not while something of ours is open */
static int on_title(void) {
    padui_prompt_t p[16];
    if (settings_ui_active() || textbox_active() || padui_modal || !datadir_root()[0] || padui_scene() != 1) return 0;
    const int n = padui_prompts(p, 16);
    return n == 1 && p[0].button == PB_A && !p[0].sysmsg && !p[0].text;
}
int rifts_title_button(int pb, int down) { return down && pb == PB_Y && on_title(); }
int rifts_title_chosen(void) {
    if (padui_scene() != 1 || !padui_title_rifts() || settings_ui_active() || textbox_active() || !datadir_root()[0]) return 0;
    menusound_hold(150);  /* (the title's own sound for this choice is playing) */
    return 1;
}

/* during a run: a green sign with its mode on the top edge of the title's menu (owner 12-23), so that nobody takes it for the normal game's */
static void sign(const char *name) {
    static ov_canvas cv;
    static char was[96];
    int r[4], x0, y0, x1, y1;
    if (!padui_title_menu_box(r)) return;
    const int mw = r[2] - r[0], pad = ctrlui_active(), u = (mw + 80) / 160;  /* u: about a unit of the game */
    const int w = mw - (pad ? 8 * u : 0), h = mw * (pad ? 12 : 16) / 100, t = h / 14 > 1 ? h / 14 : 1;
    if (w < 40 || h < 8) return;
    float z = (float)h * .56f;
    while (z > 6 && ov_text_width(z, name) > w - 4 * u - 4 * t) z -= .5f;
    char key[sizeof was];
    snprintf(key, sizeof key, "%s|%d|%d|%d|%d", name, w, h, font_menu, (int)(z * 2));
    if (strcmp(key, was)) {
        snprintf(was, sizeof was, "%s", key);
        ov_begin(&cv, w, h, 0);
        const float rad = (float)h * .2f;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {  /* the distance to the rounded edge: outside < 0 */
                const float ax = (float)x + .5f, ay = (float)y + .5f, dx = ax < rad ? rad - ax : ax > (float)w - rad ? ax - (float)w + rad : 0,
                            dy = ay < rad ? rad - ay : ay > (float)h - rad ? ay - (float)h + rad : 0;
                const float ex = ax < (float)w - ax ? ax : (float)w - ax, ey = ay < (float)h - ay ? ay : (float)h - ay;
                const float d = dx > 0 && dy > 0 ? rad - __builtin_sqrtf(dx * dx + dy * dy) : ex < ey ? ex : ey;
                const float a = d + .5f < 0 ? 0 : d + .5f > 1 ? 1 : d + .5f, f = d - (float)t < 0 ? 0 : d - (float)t > 1 ? 1 : d - (float)t;
                uint8_t *p = cv.px + ((size_t)y * (size_t)w + (size_t)x) * 4;
                static const int edge[3] = {150, 232, 170}, in[3] = {30, 92, 66};
                for (int k = 0; k < 3; k++) p[k] = (uint8_t)((float)edge[k] + (float)(in[k] - edge[k]) * f);
                p[3] = (uint8_t)(a * 255);
            }
        if (ov_text_ink(z, "Dh", &x0, &y0, &x1, &y1)) {  /* the letters' middle on the sign's */
            const int tw = ov_text_width(z, name), over = ov_over;
            ov_over = 1;
            ov_text(&cv, (w - tw) / 2, h / 2 - (y0 + y1) / 2, z, name, 0xd2f5dc);
            ov_over = over;
        }
    }
    /* (on the window's edge: its own frame is under the sign's; the touch look's column has no window: a little above it) */
    gl1_overlay_rgba(cv.px, cv.w, cv.h, r[0] + (mw - w) / 2, r[1] - h + (pad ? t : -3 * u));
}
/* its code, on as many lines as it needs, small in the lower left corner, where the title has nothing of its own */
static void draw(int win_w, int win_h, const datadir_run_t *r) {
    static ov_canvas cv;
    const int pad = ctrlui_active(), margin = win_h / 36, white = !pad && padui_title_menu();  /* the touch look's menu page is white */
    const float small = (float)win_h * .026f;
    /* the copyright line in the middle, with its glow, is about 0.47 of a 16:9 picture wide: stay left of it. The touch look's white menu page has it
     * further left: the text stands above that line */
    const float pic = (float)win_w < (float)win_h * 16 / 9 ? (float)win_w : (float)win_h * 16 / 9;
    const int room = (int)((float)win_w / 2 - pic * .245f) - margin;
    const int ph = (int)(pic * 9 / 16), low = pad ? margin : (win_h - ph) / 2 + ph * 11 / 100;  /* (a 4:3 window has the picture in its middle) */
    char line[6][64];
    int n = 0, w = 0;
    line[n][0] = 0;
    for (const char *p = r->code; *p && n < 6; ) {
        char t[64], g[16];
        const size_t L = strcspn(p, "-");
        snprintf(g, sizeof g, "%.*s%s", (int)L, p, p[L] ? "-" : "");
        snprintf(t, sizeof t, "%s%s", line[n], g);
        if (line[n][0] && ov_text_width(small, t) > room) { if (++n == 6) break; snprintf(line[n], sizeof line[0], "%s", g); }
        else snprintf(line[n], sizeof line[0], "%s", t);
        p += L + (p[L] == '-');
    }
    if (n < 6 && line[n][0]) n++;
    for (int i = 0; i < n; i++) { const int k = ov_text_width(small, line[i]); if (k > w) w = k; }
    const int lh = ov_font_height(small) * 11 / 10;
    ov_begin(&cv, w, n * lh, 0);
    for (int i = 0; i < n; i++) ov_text(&cv, 0, i * lh, small, line[i], white ? 0x404040 : 0xf2d9d0);
    gl1_overlay_rgba(cv.px, cv.w, cv.h, margin, win_h - low - n * lh);
}
void rifts_title_draw(int win_w, int win_h) {
    if (!on_title()) return;
    datadir_run_started();
    const datadir_run_t *r = datadir_run_info();
    if (!r) return;
    font_menu = font_custom_on;  /* the player's own font, as the title's own words and the pages (settings_ui_draw) */
    draw(win_w, win_h, r);
    sign(settings_ui_run_mode(&r->set));
    font_menu = 0;
}
