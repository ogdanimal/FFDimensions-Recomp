/* Controller UI: the host "Controls" entry of the Help list and its page (docs/CONTROLLER-UI.md section 5 item 7).
 * The row sits in the header strip above the game's first help row (the panel has no free space above row 0); padui (padui_help_focus)
 * owns its focus. The page is a glyph table (button -> action) in the live glyph style, labels are the game's own strings
 * (padui_sysmsg), glyph alone where the game has none. Drawn in window pixels, scaled by the window height. */
#include <stdio.h>
#include <string.h>
#include "controls_page.h"
#include "overlay.h"
#include "../gfx/gl1.h"
#include "../runtime/runtime.h"
#include "../runtime/placebtn.h"
#include "remap.h"

static ov_canvas g_row, g_pg;
static int g_open;

static void page_pad(int b) {
    if (b == PB_A || b == PB_B) { g_open = 0; padui_modal = NULL; }  /* the game list stays as it was */
}
enum { KEEP_SLOT = 0 };  /* gl1_overlay_rgba_keep's */
void controls_page_open(void) { g_open = 1; padui_modal = page_pad; }
int controls_page_active(void) { return g_open; }

enum { E_END, E_G, E_PLUS, E_SLASH };
typedef struct { int kind, g; } part_t;
typedef struct { part_t in[5]; int sys[2]; int sys_alt; } entry_t;

static int draw_parts(ov_canvas *c, int x, int y, int gh, int style, const part_t *p, float ts, int do_draw) {
    int x0 = x;
    for (; p->kind != E_END; p++) {
        if (p->kind == E_G) {
            if (do_draw) ov_glyph(c, x, y, gh, style, p->g);
            x += ov_glyph_width(gh, style, p->g);
        } else {
            if (do_draw) ov_text(c, x + gh / 8, y + (gh - ov_font_height(ts)) / 2, ts, "+", 0xffffff);
            x += ov_text_width(ts, "+") + gh / 4;
        }
        if (p[1].kind != E_END) x += gh / 6;
    }
    return x - x0;
}

/* host row in the header strip */
static void row_draw(int win_w, int win_h, int focus) {
    int tall = win_w * 3 <= win_h * 4;
    int rh = (int)(win_h * (tall ? 0.050f : 0.057f));
    if (rh < 22) rh = 22;
    int style = ctrlui_glyph_style(), gh = rh * 4 / 5, pad = rh / 3;
    const char *word = padui_controls_word();  /* v0.1.5: the pill says what it is */
    float ts = gh * 0.62f;
    int gw = ov_glyph_width(gh, style, OVG_DPAD) + pad / 2 + ov_glyph_width(gh, style, OVG_A);
    int tw = pad + gw + pad / 2 + ov_text_width(ts, word) + pad;
    ov_begin(&g_row, tw, rh, focus ? 0xe0603c20u : 0xa0100c08u);
    ov_outline(&g_row, 0, 0, tw, rh, focus ? 2 : 1, focus ? 0xffffe8c0u : 0xff504838u);  /* lit plate when focused */
    int x = pad + ov_glyph(&g_row, pad, (rh - gh) / 2, gh, style, OVG_DPAD) + pad / 2;
    x += ov_glyph(&g_row, x, (rh - gh) / 2, gh, style, OVG_A) + pad / 2;
    ov_text(&g_row, x, (rh - ov_font_height(ts)) / 2, ts, word, 0xffffff);
    int cw = tall ? win_w : win_h * 16 / 9;
    int left = (win_w - cw) / 2 + (int)(cw * (tall ? 0.012f : 0.033f));
    int top = (int)(win_h * (tall ? 0.103f : 0.004f));
    int tb[4];
    if (padui_title_box(tb)) { left = tb[2] + rh * 3 / 4; top = (tb[1] + tb[3] - rh) / 2; }  /* finding 14: after the page's title window, on its middle */
    if (focus) {  /* a pointer triangle in front of the lit row (the game's own hand stays on its row 0) */
        int s = rh / 2, ax = left - s - 2 > 0 ? left - s - 2 : 0;
        static ov_canvas g_ptr;
        ov_begin(&g_ptr, s + 2, rh, 0);
        for (int j = 0; j < rh; j++) {
            int half = j < rh / 2 ? j : rh - 1 - j, w = half * (s + 1) / (rh / 2) + 1;
            ov_fill(&g_ptr, 0, j, w > s ? s : w, 1, 0xfff0f0f0u);
        }
        gl1_overlay_rgba(g_ptr.px, g_ptr.w, g_ptr.h, ax, top);
    }
    gl1_overlay_rgba(g_row.px, g_row.w, g_row.h, left, top);
}

static void keycap(ov_canvas *c, int x, int y, int h, const char *t, int *w_out) {
    float ts = h * 0.46f;
    int tw = ov_text_width(ts, t) + h * 3 / 5;
    if (tw < h) tw = h;
    ov_fill(c, x, y, tw, h, 0xff504838u);
    ov_fill(c, x + 1, y + 1, tw - 2, h - 2, 0xfff0ece4u);
    ov_text(c, x + (tw - ov_text_width(ts, t)) / 2, y + (h - ov_font_height(ts)) / 2, ts, t, 0x302820);
    *w_out = tw;
}

static void page_draw(int win_w, int win_h) {  /* into g_pg; after ov_note it is only noted */
    int style = ctrlui_glyph_style(), kb = style == CTRLUI_KEYBOARD;
    int rh = win_h * 8 / 100;  /* row pitch */
    if (rh < 30) rh = 30;
    const part_t MOVE_K[] = {{E_G, OVG_DPAD}, {E_G, OVG_STICK_L}, {E_END}};
    const part_t PA[] = {{E_G, OVG_A}, {E_END}}, PB[] = {{E_G, OVG_B}, {E_END}}, PX[] = {{E_G, OVG_X}, {E_END}}, PY[] = {{E_G, OVG_Y}, {E_END}};
    const part_t PS[] = {{E_G, OVG_START}, {E_END}}, PLR[] = {{E_G, OVG_L}, {E_G, OVG_R}, {E_END}}, PESC[] = {{E_G, OVG_L}, {E_PLUS}, {E_G, OVG_R}, {E_END}};
    /* owner 12-28: the buttons with a job of their own while walking and in a battle, as the player has them */
    const part_t PM[] = {{E_G, OVG_P_MAP}, {E_G, OVG_R}, {E_END}}, PRUN[] = {{E_G, OVG_P_SPRINT}, {E_G, OVG_ZL}, {E_END}}, PRUN1[] = {{E_G, OVG_ZL}, {E_END}}, PR1[] = {{E_G, OVG_R}, {E_END}};
    const part_t PMM[] = {{E_G, OVG_P_MINIMAP}, {E_END}}, PRB[] = {{E_G, OVG_P_RANDOM}, {E_END}}, PAU[] = {{E_G, OVG_P_AUTO}, {E_END}}, PALL[] = {{E_G, OVG_P_ALL}, {E_END}}, PNX[] = {{E_G, OVG_P_NEXT}, {E_END}};
#define HAS(a) (kb ? remap_key[a][0] > 0 : remap_pad[a] >= 0 || remap_pad2[a] >= 0)
    /* owner 12-11: the field's script buttons are hidden in this look: X = Disembark / Embark (the vehicle pill, 484 / 488), Map (489); the game's strings where it has them */
    typedef struct { const part_t *p; int s[3]; } row_t;
    row_t rows[16];
    int n = 0;
#define ROW(P, ...) rows[n++] = (row_t){P, {__VA_ARGS__}}
    ROW(MOVE_K, 0); ROW(PA, 441); ROW(PB, 440);
    if (ctrlui_active()) ROW(PX, 484, 488); else ROW(PX, 448, 484, 488);  /* (no Change in the controller look's main menu) */
    ROW(PY, 443); ROW(PS, 443, 469); ROW(PLR, -1);  /* -1: "Character" in the controller look (owner 12-14), else Change 448; -2 ..: placebtn_word */
    ROW(HAS(RM_MAP) && remap_pad[RM_MAP] != remap_pad[RM_R] ? PM : PR1, 489);
    ROW(HAS(RM_SPRINT) ? PRUN : PRUN1, -2);
    if (HAS(RM_MINIMAP)) ROW(PMM, -3);
    if (HAS(RM_RANDOM)) ROW(PRB, -4);
    if (HAS(RM_AUTO)) ROW(PAU, 471);
    if (HAS(RM_NEXT)) ROW(PNX, -6);
    if (HAS(RM_ALL)) ROW(PALL, -5);
    ROW(PESC, 470);
#undef ROW
#undef HAS
    int half = (n + 1) / 2;
    int gh, gap, pad, between, kbh, pw, ph, cw[2], colw[2], glw[2];
    float ts;
    const char *lab[16][3];
    for (int pass = 0;; pass++) {  /* owner 12-11: every word stays; too wide for the window -> shorter spacing first, then a smaller page */
        gh = rh * 3 / 4; gap = rh / 3; pad = rh / 2; ts = rh * 0.46f; between = rh;
        if (pass > 0) { gap = rh / 5; between = rh / 2; }
        /* measure */
        colw[0] = colw[1] = glw[0] = glw[1] = 0;
        for (int i = 0; i < n; i++) {
            int c = i / half;
            int w = draw_parts(NULL, 0, 0, gh, style, rows[i].p, ts, 0);
            if (w > glw[c]) glw[c] = w;
        }
        for (int i = 0; i < n; i++) {
            int c = i / half, w = 0;
            for (int k = 0; k < 3; k++) {
                lab[i][k] = rows[i].s[k] < -1 ? placebtn_word(-2 - rows[i].s[k]) : rows[i].s[k] == -1 ? (ctrlui_active() ? padui_char_word() : padui_sysmsg(448)) : rows[i].s[k] ? padui_sysmsg(rows[i].s[k]) : NULL;
                if (lab[i][k]) w += (k ? ov_text_width(ts, " / ") : 0) + ov_text_width(ts, lab[i][k]);
            }
            if (w > colw[c]) colw[c] = w;
        }
        cw[0] = glw[0] + gap * 2 + colw[0]; cw[1] = glw[1] + gap * 2 + colw[1];
        kbh = kb ? rh + gap : 0;  /* the keyboard-only line (Tab, F1) */
        pw = pad + cw[0] + between + cw[1] + pad; ph = pad + half * rh + kbh + rh + pad / 2;
        if (pw <= win_w * 95 / 100 || rh <= 12) break;
        if (pass > 0) rh = rh * 9 / 10;
    }
    ov_begin(&g_pg, pw, ph, 0xff100c08u);
    ov_outline(&g_pg, 0, 0, pw, ph, 2, 0xff504838u);
    int xs[2] = {pad, pad + cw[0] + between};
    for (int i = 0; i < n; i++) {
        int c = i / half, y = pad + (i % half) * rh, x = xs[c];
        draw_parts(&g_pg, x, y + (rh - gh) / 2, gh, style, rows[i].p, ts, 1);
        x += glw[c] + gap * 2;
        int ty = y + (rh - ov_font_height(ts)) / 2;
        for (int k = 0; k < 3; k++) {
            if (!lab[i][k]) continue;
            if (k) x += ov_text(&g_pg, x, ty, ts, " / ", 0x909090);
            x += ov_text(&g_pg, x, ty, ts, lab[i][k], 0xffffff);
        }
    }
    int y = pad + half * rh;
    if (kb) {  /* keyboard only: Tab (hold) = fast forward, F1 = settings; there is no pad glyph for them */
        int x = pad, w;
        ov_fill(&g_pg, pad, y + gap / 2 - 1, pw - 2 * pad, 1, 0xff504838u);
        y += gap;
        keycap(&g_pg, x, y + (rh - gh) / 2, gh, "Tab", &w);
        x += w + gap;
        const char *t = padui_sysmsg(171);
        if (t) x += ov_text(&g_pg, x, y + (rh - ov_font_height(ts)) / 2, ts, t, 0xffffff);
        x += between;
        keycap(&g_pg, x, y + (rh - gh) / 2, gh, "F1", &w);
        x += w + gap;
        t = padui_sysmsg(30);
        if (t) ov_text(&g_pg, x, y + (rh - ov_font_height(ts)) / 2, ts, t, 0xffffff);
        y += rh;
    }
    {  /* bottom right: B Back (the only way out besides A) */
        const char *t = padui_sysmsg(440);
        int w = ov_glyph_width(gh, style, OVG_B) + (t ? gap + ov_text_width(ts, t) : 0), x = pw - pad - w;
        x += ov_glyph(&g_pg, x, y + (rh - gh) / 2, gh, style, OVG_B);
        if (t) ov_text(&g_pg, x + gap, y + (rh - ov_font_height(ts)) / 2, ts, t, 0xffffff);
    }
}
static void page_show(int win_w, int win_h) {  /* drawn again only when something in it is another one: its buttons, words, language, font, size */
    static ov_notes notes;
    ov_note(&notes);
    page_draw(win_w, win_h);
    const int anew = ov_noted(&notes, &g_pg);
    for (int i = 0; i < anew; i++) { ov_pass(&notes, i); page_draw(win_w, win_h); }
    ov_clip.on = 0;
    gl1_overlay_rgba_keep(g_pg.px, g_pg.w, g_pg.h, (win_w - g_pg.w) / 2, (win_h - g_pg.h) / 2, KEEP_SLOT, anew > 0);
}

void controls_page_draw(int win_w, int win_h) {
    padui_controls_open = controls_page_open;
    if (!ctrlui_active()) { if (g_open) { g_open = 0; padui_modal = NULL; } return; }
    if (g_open) { page_show(win_w, win_h); return; }
    int f = padui_help_focus();
    if (f >= 0) row_draw(win_w, win_h, f);
}
