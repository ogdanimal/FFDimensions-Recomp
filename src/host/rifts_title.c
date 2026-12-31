/* See rifts_title.h. */
#include <string.h>
#include <stdio.h>
#include "rifts_title.h"
#include "../runtime/saves.h"
#include "../runtime/savelimit.h"
#include "overlay.h"
#include "datadir.h"
#include "settings_ui.h"
#include "textbox.h"
#include "menusound.h"
#include "runresult.h"
#include "../gfx/gl1.h"
#include "../runtime/runtime.h"
#include "../runtime/font.h"

/* the title itself: press start, or its menu (New Game, Resume ...). Not its help screens, not while something of ours is open */
static int on_title(void) {
    padui_prompt_t p[16];
    if (settings_ui_active() || textbox_active() || padui_modal || !datadir_root()[0] || padui_scene() != 1) return 0;
    const int step = padui_title_step();
    if (step < 0 || step > 3) return 0;  /* it darkens under what we draw over it, ends, or shows a box of its own */
    const int n = padui_prompts(p, 16);
    return n == 1 && p[0].button == PB_A && !p[0].sysmsg && !p[0].text;
}
int rifts_on_title(void) { return on_title(); }
int rifts_title_button(int pb, int down) { return down && pb == PB_Y && on_title(); }
static int g_ask, g_ask_have, g_ask_left;
static int resume_asked(int have, int left) {  /* from the game's tick (saves.h) */
    if (settings_ui_active() || textbox_active()) return 0;
    g_ask = 1; g_ask_have = have; g_ask_left = left;
    return 1;
}
int rifts_title_resume(int *have, int *quick_left) {
    saves_resume_hook = resume_asked;
    if (!g_ask) return 0;
    g_ask = 0;
    if (settings_ui_active()) return 0;
    *have = g_ask_have; *quick_left = g_ask_left;
    return 1;
}
int rifts_title_chosen(void) {
    static int still;
    still = run_result_ask(0) && on_title() ? still + 1 : 0;
    if (still > 60) { still = 0; return 1; }  /* the story has ended and the title is back, after the credits and the game's own last save: the question (settings_runpic.inc) */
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
/* the code, and what is said above it, on lines of at most room pixels, broken after a dash or a space; returns their number */
enum { LINES = 11, LINE = 128 };
static int text_lines(const char *code, float z, int room, char line[][LINE], int max) {
    int n = 0;
    if (max < 1) return 0;
    line[0][0] = 0;
    for (const char *p = code; *p; ) {
        char t[LINE], g[32];
        size_t L = strcspn(p, "- ");
        if (L && p[L - 1] == ':' && p[L] == ' ') L += 1 + strcspn(p + L + 1, "- ");  /* "left: 99." stays in one piece */
        snprintf(g, sizeof g, "%.*s%.1s", (int)L, p, p + L);
        snprintf(t, sizeof t, "%s%s", line[n], g);
        if (line[n][0] && ov_text_width(z, t) > room) { if (++n == max) return n; snprintf(line[n], sizeof line[0], "%s", g); }
        else snprintf(line[n], sizeof line[0], "%s", t);
        p += L + (p[L] != 0);
    }
    return n + (line[n][0] != 0);
}
/* limited saving: what is left, as on the run's page (the owner, 12-24: helpful, not only a warning). The game asks nothing at "Start over" */
static char g_left[3][64];
static void left_read(void) {  /* each time the title comes up, so after a game too: files are read */
    const int scn = saves_resume_chapter(), n = sl_saves_left(scn), q = sl_quick_left(), used = sl_saves_used(), run = sl_per_run();
    memset(g_left, 0, sizeof g_left);
    if ((run || scn >= 0) && n > 0) snprintf(g_left[0], sizeof g_left[0], "Saves left: %d%s.", n, run ? "" : " in this chapter");
    else if ((run || scn >= 0) && !n && used) snprintf(g_left[0], sizeof g_left[0], "No saves left in this %s.", run ? "run" : "chapter");
    if (q >= 0 && sl_may_quick() && saves_resume_quick()) snprintf(g_left[1], sizeof g_left[1], q ? "Quick Save loads left: %d." : "No Quick Save loads left.", q);
    if (used) snprintf(g_left[2], sizeof g_left[2], "Starting over doesn't give saves back.");
    if (sl_on()) rt_log("title: %s|%s|%s\n", g_left[0], g_left[1], g_left[2]);
}
/* the first `say` sentences, then the code; *said = how many lines the sentences take */
static int block_lines(const char *code, int say, float z, int room, char line[LINES][LINE], int *said) {
    int k = 0;
    for (int i = 0; i < say; i++) if (g_left[i][0]) k += text_lines(g_left[i], z, room, line + k, LINES - 5 - k);
    *said = k;
    return k + text_lines(code, z, room, line + k, LINES - k);
}
static void put(char line[][LINE], int n, int said, float z, int lh, int x, int bottom, int white) {  /* the lines, a small gap under the sentences; bottom = where they end */
    static ov_canvas cv[2];
    ov_canvas *c = &cv[said == n];
    const int gap = said && said < n ? lh / 2 : 0;
    int w = 0;
    for (int i = 0; i < n; i++) { const int k = ov_text_width(z, line[i]); if (k > w) w = k; }
    ov_begin(c, w, n * lh + gap, 0);
    for (int i = 0; i < n; i++) ov_text(c, 0, i * lh + (i >= said ? gap : 0), z, line[i], white ? 0x404040 : 0xf2d9d0);
    gl1_overlay_rgba(c->px, c->w, c->h, x, bottom - n * lh - gap);
}
/* the controller look, where a sentence would need two lines beside the copyright line (the owner, 12-24: each on one): they stand beside the menu instead, ending
 * where it ends, all in one size, as large as fits there, down to 3/4. A pixel font has whole steps only, and its next one may be half as large: then the last
 * sentence is a shorter one before the size goes on down. The code stays as it is, or in one line of that size. 0 = not needed */
static int beside_menu(const char *code, float small, int room, int x, int bottom, int margin) {
    int box[4], n = 0, broken = 0;
    char line[LINES][LINE];
    for (int i = 0; i < 3; i++) if (g_left[i][0] && ov_text_width(small, g_left[i]) > room) broken = 1;
    if (!broken || !padui_title_menu_box(box)) return 0;
    const int wide = box[0] - margin / 2 - x;
    float z = small;
    for (int t = 0; t < 3; t++) {  /* 0 = the sentences as they are, 1 = the shorter one, 2 = that one and any size down to half */
        for (z = small; z >= small * (t == 2 ? .5f : .75f); z -= small / 40) {
            int fits = 1;
            n = 0;
            for (int i = 0; i < 3; i++) if (g_left[i][0]) {
                snprintf(line[n], LINE, "%.100s", t && i == 2 ? "Starting over gives none back." : g_left[i]);
                if (ov_text_width(z, line[n++]) > wide) fits = 0;
            }
            if (fits) { t = 3; break; }
        }
    }
    char own[LINES][LINE];
    const float cz = ov_text_width(z, code) <= room ? z : small;
    const int k = text_lines(code, cz, room, own, LINES), ch = ov_font_height(cz) * 11 / 10, lh = ov_font_height(z) * 11 / 10, top = bottom - k * ch - lh / 2;
    put(own, k, 0, cz, ch, x, bottom, 0);
    put(line, n, n, z, lh, x, box[3] < top ? box[3] : top, 0);
    return 1;
}
/* its code and, with limited saving, what is left: on as many lines as it needs, small in the lower left corner, where the title has nothing of its own */
static void draw(int win_w, int win_h, const datadir_run_t *r) {
    const int pad = ctrlui_active(), margin = win_h / 36, page = !pad && padui_title_menu();  /* the touch look's menu page is white */
    const float small = (float)win_h * .026f;
    /* the copyright line in the middle, with its glow, is about 0.47 of a 16:9 picture wide: stay left of it. The touch look's white menu page has it
     * further left: the text stands above that line */
    const float pic = (float)win_w < (float)win_h * 16 / 9 ? (float)win_w : (float)win_h * 16 / 9;
    int room = (int)((float)win_w / 2 - pic * .245f) - margin, x = margin, white = page;
    const int ph = (int)(pic * 9 / 16), lh = ov_font_height(small) * 11 / 10;
    int low = pad ? margin : (win_h - ph) / 2 + ph * 11 / 100;  /* (a 4:3 window has the picture in its middle) */
    char line[LINES][LINE];
    int say = 3, said = 0;
    if (page) {
        /* the white page can end before the window does: the text starts on it, not on the black bar. With room for all its lines under the picture (a
         * window narrower than the picture) it stands there, clear of the logo: on the page, or light on the bar below the page */
        int box[4];
        const int end = padui_title_page(box), below = box[3] > win_h ? win_h : box[3], wide = win_w - 2 * (x + (box[0] > 0 ? box[0] : 0));
        if (box[0] > 0) { x += box[0]; room -= box[0]; }
        const int n = block_lines(r->code, 3, small, wide, line, &said), need = n * lh + (said ? lh / 2 : 0) + margin * 3 / 2;
        if (below - end >= need) { put(line, n, said, small, lh, x, below - margin, white); return; }
        if (win_h - below >= need) { put(line, n, said, small, lh, x, win_h - margin, 0); return; }
        /* beside the logo its left wing ends at .59 of the picture: a block that would reach higher gives its sentences to the room under the picture, one after
         * the other, or leaves out the last of them */
        const int top = end - ph * 2 / 5;
        for (; say; say--) {
            const int m = block_lines(r->code, say, small, room, line, &said);
            if (!said || win_h - low - m * lh - lh / 2 >= top) break;
            char all[200], under[LINES][LINE];
            snprintf(all, sizeof all, "%s%s%s%s%s", g_left[0], g_left[0][0] ? " " : "", g_left[1], g_left[1][0] ? " " : "", g_left[2]);
            const int k = say == 3 ? text_lines(all, small, wide, under, LINES) : 0;
            if (k && below - end >= k * lh + margin * 5 / 4) { put(under, k, k, small, lh, x, below - margin * 3 / 4, 1); say = 0; break; }
        }
        char last[LINES][LINE];  /* the third alone may still have room there */
        if (say == 2 && g_left[2][0] && below - end >= lh + margin * 5 / 4 && text_lines(g_left[2], small, wide, last, LINES) == 1) put(last, 1, 1, small, lh, x, below - margin * 3 / 4, 1);
    }
    if (pad && beside_menu(r->code, small, room, x, win_h - low, margin)) return;
    const int n = block_lines(r->code, say, small, room, line, &said);
    put(line, n, said, small, lh, x, win_h - low, white);
}
void rifts_title_draw(int win_w, int win_h) {
    static int there;
    padui_title_run(datadir_run_info() != NULL);
    if (!on_title()) { there = 0; return; }
    if (!there) { there = 1; left_read(); }
    datadir_run_started();
    const datadir_run_t *r = datadir_run_info();
    if (!r) return;
    font_menu = font_custom_on;  /* the player's own font, as the title's own words and the pages (settings_ui_draw) */
    gl1_overlay_fade(padui_title_fade());
    draw(win_w, win_h, r);
    sign(settings_ui_run_mode(&r->set));
    gl1_overlay_fade(1);
    font_menu = 0;
}
