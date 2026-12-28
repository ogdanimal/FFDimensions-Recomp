/* See custpage.h. */
#include "custpage.h"
#include <stdio.h>
#include <string.h>
#include "menukit.h"

/* page units (1920 x 1080), in menukit.h's window */
enum { TITLE_Y = 251, ROW_X = 190, ROW_Y = 302, ROW_W = 950, ROW_H = 57, ROW_STEP = 62, NAME_X = 240, VAL_X0 = 800, VAL_X1 = 1116, ARROW = 24, GAP = 10,
       PIC_X = 1184, PIC_Y = 306, PIC_W = 582, PIC_H = 327, TEXT_Y = 691, TEXT_STEP = 36, TEXT_END = 830, HINT_Y = 868, STAR_STEP = 38 };
static const char TITLE[] = "Customize Pixel Mode", HINT[] = "The picture changes with your choice.";
#define ARROW_SOFT 0xffd0a894u

/* the words of s on lines no wider than room, in the middle of the picture; draw 0 = only counted. Returns the lines */
static int lines(const char *s, float z, float room, int draw) {
    char line[256] = "";
    int n = 0;
    while (*s) {
        const size_t len = strcspn(s, " "), had = strlen(line);
        if (had + len + 2 > sizeof line) break;
        snprintf(line + had, sizeof line - had, "%s%.*s", had ? " " : "", (int)len, s);
        if (had && bp_text_width(line, z) > room) {
            line[had] = 0;
            if (draw) bp_text(PIC_X + PIC_W / 2.f, (float)(TEXT_Y + n * TEXT_STEP), line, z, mk_soft(), 1);
            n++;
            line[0] = 0;
            continue;  /* the same word begins the next line */
        }
        s += len;
        while (*s == ' ') s++;
    }
    if (line[0]) { if (draw) bp_text(PIC_X + PIC_W / 2.f, (float)(TEXT_Y + n * TEXT_STEP), line, z, mk_soft(), 1); n++; }
    return n;
}
/* the size of the text below the picture, and the narrowest width with as many lines: no single word on the last one. Kept until the text, the font or the
 * window's size is another (all of them change its width) */
static float text_fit(const char *s, float *wide) {
    static char was[256];
    static float w_was, z, w;
    const float all = bp_text_width(s, MK_LINE);
    if (strcmp(s, was) || all != w_was) {
        snprintf(was, sizeof was, "%s", s);
        w_was = all;
        for (z = MK_LINE; z > 16 && lines(s, z, PIC_W, 0) > (TEXT_END - TEXT_Y) / TEXT_STEP + 1;) z -= 1;
        const int n = lines(s, z, PIC_W, 0);
        for (w = PIC_W; w > 200 && lines(s, z, w - 10, 0) == n;) w -= 10;
    }
    *wide = w;
    return z;
}
static const char *shorter(const char *v, char *out, size_t n) {  /* "Somebody's pack": "Somebody's" */
    const size_t len = strlen(v);
    if (len <= 5 || strcmp(v + len - 5, " pack")) return v;
    snprintf(out, n, "%.*s", (int)(len - 5), v);
    return out;
}
void custpage_draw(void *page) {
    const custpage_t *g = page;
    float wide;
    const float room = VAL_X1 - VAL_X0 - 2 * (ARROW / 2 + GAP);
    bp_text(960, TITLE_Y, TITLE, mk_fit(TITLE, MK_TITLE, 30, MK_WIN_W - 4 * MK_EDGE), MK_WHITE, 1);
    float name = MK_BUTTON, value = MK_BUTTON;  /* one size for all rows; a pack's name goes without its " pack" before the values get smaller */
    int brief = 0;
    for (int i = 0; i < g->n; i++) { name = mk_fit(g->row[i].name, name, 18, VAL_X0 - NAME_X - 20); brief |= bp_text_width(g->row[i].value, value) > room; }
    char t[64];
    for (int i = 0; i < g->n; i++) value = mk_fit(brief ? shorter(g->row[i].value, t, sizeof t) : g->row[i].value, value, 16, room);
    for (int i = 0; i < g->n; i++) {
        const float y = (float)(ROW_Y + i * ROW_STEP), mid = y + ROW_H / 2.f;
        const int on = i == g->focus;
        if (on) mk_bar(ROW_X, y, ROW_W, ROW_H);
        bp_text_vc(NAME_X, y, ROW_H, g->row[i].name, name, MK_WHITE, 0);
        mk_arrow(VAL_X0, mid, ARROW, -1, on || g->touch ? MK_WHITE : ARROW_SOFT);
        mk_arrow(VAL_X1, mid, ARROW, 1, on || g->touch ? MK_WHITE : ARROW_SOFT);
        bp_text_vc((VAL_X0 + VAL_X1) / 2.f, y, ROW_H, brief ? shorter(g->row[i].value, t, sizeof t) : g->row[i].value, value, MK_WHITE, 1);
        if (on && !g->touch) mk_hand(NAME_X, mid, 0);
    }
    mk_picture(PIC_X, PIC_Y, PIC_W, PIC_H, g->kind, g->src, g->id);
    const float z = text_fit(g->text, &wide);
    lines(g->text, z, wide, 1);
    /* a page with starred values: the hint one line higher, and below it whose art the chosen row's mix shows (the hint stays where it is as the hand moves) */
    const float hz = mk_fit(HINT, z < MK_HINT ? z : MK_HINT, 16, 1200);
    bp_text(960, g->stars ? HINT_Y - STAR_STEP : HINT_Y, HINT, hz, mk_soft(), 1);
    if (g->credit) bp_text(960, HINT_Y + 2, g->credit, mk_fit(g->credit, hz - 2, 14, 1200), mk_soft(), 1);
}
int custpage_at(const custpage_t *g, float x, float y) {
    if (x < ROW_X || x >= ROW_X + ROW_W || y < ROW_Y) return -1;
    const int i = (int)((y - ROW_Y) / ROW_STEP);
    if (i >= g->n) return -1;
    return i * 4 + (x < VAL_X0 - 40 ? 0 : x < VAL_X0 + 60 ? CUST_LEFT : CUST_RIGHT);
}
