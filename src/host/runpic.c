/* See runpic.h. */
#include "runpic.h"
#include "bluepage.h"
#include "../runtime/font.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RGB(r, g, b) (0xff000000u | (uint32_t)(b) << 16 | (uint32_t)(g) << 8 | (uint32_t)(r))
/* ---- the look: places in pixels, y of a text = its baseline */
enum { W = RUNPIC_W, H = RUNPIC_H, LEFT = 44, RIGHT = W - 44, WIDE = RIGHT - LEFT };
static const uint32_t WHITE = RGB(255, 255, 255), SOFT = RGB(208, 217, 242), GOOD = RGB(150, 232, 170), DARK = RGB(8, 12, 52), LINE = RGB(120, 134, 206), PALE = RGB(220, 245, 210),
                      GREEN = RGB(30, 92, 66), STAGE_TOP = RGB(70, 92, 196), STAGE_LOW = RGB(38, 54, 140), SHADE = RGB(4, 8, 40);
static const struct { int y, size; } MODE = {64, 38}, STATE = {62, 28}, DONE = {62, 26}, FOOT = {642, 23}, MADE = {642, 21}, CHECK = {47, 28};
enum { DONE_Y = 30, DONE_H = 46, LINE_Y = 88,
       STAGE_Y = 100, STAGE_H = 284, FEW = 5,                         /* up to so many heroes are drawn large */
       TILE_Y = 396, TILE_H = 84, TILE_GAP = 16, VALUE_Y = 42, LABEL_Y = 71,
       RULES_Y = 514, CODE_Y = 534, CODE_H = 72, CODE_BASE = 49, CODE_SIZE = 38 };
static const struct { int zoom, foot, job, level; } LARGE = {4, 82, 26, 22}, SMALL = {3, 96, 22, 20};   /* foot: the ground above the stage's lower edge */
static const int POSE[2][2] = {{0, 0}, {0, 1}};                       /* the sheet's cell: standing; done: an arm raised */
static const char HOW[] = "Play the same run: Dimensional Rifts > Type a code";

int runpic_sheet(int job) {
    static const uint8_t s[9] = {30, 30, 30, 32, 34, 36, 37, 38, 39};
    return job < 0 || job > RC_JOBS ? 30 : job < 9 ? s[job] : job + 31;
}
/* the largest size up to z that fits; at `least` the text is cut */
static float fit(char *s, float z, float least, float wide) {
    while (z > least && bp_text_width(s, z) > wide) z -= 1;
    if (bp_text_width(s, z) <= wide) return z;
    for (size_t n = strlen(s); n; ) {
        while (n && ((unsigned char)s[--n] & 0xC0) == 0x80) {}         /* one character off, then dots */
        strcpy(s + n, n ? "..." : "");
        if (bp_text_width(s, z) <= wide) break;
        s[n] = 0;
    }
    return z;
}
static void put(float x, float y, const char *t, float z, float least, float wide, uint32_t c, int ax) {
    char s[sizeof ((runpic_t *)0)->rules + 4];
    snprintf(s, sizeof s, "%.*s", (int)sizeof ((runpic_t *)0)->rules - 1, t);
    z = fit(s, z, least, wide);
    bp_text(x, y, s, z, c, ax);
}
static void figure(ov_canvas *c, const uint8_t *px, int cx, int cy, int zoom, float mid, int foot) {
    const int x0 = cx * 50, y0 = cy * 50 + (cy ? 1 : 0), y1 = cy * 50 + 50;   /* (the first row of a lower cell is a guard line) */
    int a = 50, b = -1, t = 50, u = -1;
    #define PX(x, y) (px + ((size_t)(y) * RUNPIC_CELL + (size_t)(x)) * 4)
    for (int y = y0; y < y1; y++) for (int x = 0; x < 50; x++) if (PX(x0 + x, y)[3] > 127) {
        if (x < a) a = x;
        if (x > b) b = x;
        if (y - y0 < t) t = y - y0;
        if (y - y0 > u) u = y - y0;
    }
    if (b < 0) return;
    const int left = (int)(mid - (float)((b - a + 1) * zoom) / 2), top = foot - (u - t + 1) * zoom;
    for (int y = 0; y < (u - t + 1) * zoom; y++) for (int x = 0; x < (b - a + 1) * zoom; x++) {
        const uint8_t *q = PX(x0 + a + x / zoom, y0 + t + y / zoom);
        if (q[3] > 127 && left + x >= 0 && left + x < c->w && top + y >= 0 && top + y < c->h) memcpy(c->px + ((size_t)(top + y) * (size_t)c->w + (size_t)(left + x)) * 4, q, 3);
    }
    #undef PX
}
static void shadow(ov_canvas *c, float x0, float y0, float rx, float ry) {  /* on the ground: an ellipse with a soft edge */
    for (int y = (int)(y0 - ry); y <= (int)(y0 + ry); y++) for (int x = (int)(x0 - rx); x <= (int)(x0 + rx); x++) {
        const float u = ((float)x + .5f - x0) / rx, v = ((float)y + .5f - y0) / ry, d = 1 - sqrtf(u * u + v * v);
        if (d <= 0 || x < 0 || y < 0 || x >= c->w || y >= c->h) continue;
        const float a = d > .25f ? .5f : 2 * d;
        uint8_t *p = c->px + ((size_t)y * (size_t)c->w + (size_t)x) * 4;
        for (int i = 0; i < 3; i++) p[i] = (uint8_t)((float)p[i] * (1 - a) + (float)(SHADE >> (8 * i) & 255) * a + .5f);
    }
}
static size_t line_end(const char *s, float z, float wide) {  /* how much of s one line holds, up to a space */
    char l[sizeof ((runpic_t *)0)->rules];
    size_t best = 0;
    snprintf(l, sizeof l, "%s", s);
    if (bp_text_width(l, z) <= wide) return strlen(l);
    for (size_t i = 0; l[i]; i++) {
        if (l[i] != ' ') continue;
        l[i] = 0;
        const int ok = bp_text_width(l, z) <= wide;
        l[i] = ' ';
        if (!ok) break;
        best = i;
    }
    return best;
}
/* one line, else two smaller ones. More than that: whole items only, then "and 6 more" (the code has them all) */
static void rules(const char *t) {
    char s[sizeof ((runpic_t *)0)->rules], l[sizeof s + 24];
    snprintf(s, sizeof s, "%s", t);
    for (float z = 24; z >= 19; z -= 1) if (bp_text_width(s, z) <= WIDE) { bp_text(W / 2, RULES_Y, s, z, SOFT, 1); return; }
    size_t cut = line_end(s, 19, WIDE);
    if (!cut) { put(W / 2, RULES_Y, s, 19, 17, WIDE, SOFT, 1); return; }
    s[cut] = 0;
    bp_text(W / 2, RULES_Y - 12, s, 19, SOFT, 1);
    if (!t[cut]) return;
    snprintf(l, sizeof l, "%s", t + cut + 1);
    if (bp_text_width(l, 18) > WIDE) {
        int more = 0;
        for (char *q; (q = strrchr(l, ',')) != NULL; ) {
            *q = 0; more++;
            const size_t n = strlen(l);
            snprintf(l + n, sizeof l - n, " and %d more", more);
            if (bp_text_width(l, 19) <= WIDE) break;
            l[n] = 0;
        }
    }
    put(W / 2, RULES_Y + 12, l, 19, 17, WIDE, SOFT, 1);
}
void runpic_draw(ov_canvas *c, const runpic_t *p, runpic_sheet_fn sheet) {
    const int menu = font_menu;
    const ov_clip_t clip = ov_clip;
    uint64_t *const sig = bp_sig;
    font_menu = 0; ov_clip.on = 0; bp_sig = NULL;                      /* always our own font, whatever the player's menu has: everyone has to read it */
    bp_view_keep(0);
    ov_begin(c, W, H, RGB(6, 8, 30));
    bp_view(c, 1, 0, 0);
    bp_rect(0, 0, W, H, 0, RGB(96, 104, 140), RGB(96, 104, 140), 1);
    bp_rect(2, 2, W - 4, H - 4, 16, WHITE, WHITE, 1);
    bp_rect(7, 7, W - 14, H - 14, 12, RGB(150, 158, 190), RGB(150, 158, 190), 1);
    bp_rect(9, 9, W - 18, H - 18, 10, RGB(44, 62, 176), RGB(8, 12, 62), 1);
    float side;
    if (p->done) {
        side = bp_text_width(p->state, DONE.size) + 44;
        bp_rect(RIGHT - side, DONE_Y, side, DONE_H, 9, GOOD, GOOD, 1);
        bp_rect(RIGHT - side + 3, DONE_Y + 3, side - 6, DONE_H - 6, 7, GREEN, GREEN, 1);
        bp_text(RIGHT - side / 2, DONE.y, p->state, DONE.size, PALE, 1);
    } else {
        side = bp_text_width(p->state, STATE.size);
        bp_text(RIGHT, STATE.y, p->state, STATE.size, SOFT, 2);
    }
    put(LEFT, MODE.y, p->mode, MODE.size, 24, WIDE - side - 30, WHITE, 0);
    bp_rect(LEFT, LINE_Y, WIDE, 2, 0, LINE, LINE, 1);
    bp_rect(LEFT, STAGE_Y, WIDE, STAGE_H, 14, STAGE_TOP, STAGE_LOW, 1);
    const int large = p->n <= FEW, zoom = large ? LARGE.zoom : SMALL.zoom, foot = STAGE_Y + STAGE_H - (large ? LARGE.foot : SMALL.foot);
    const float cell = (float)(WIDE - 20) / (float)(p->n > 0 ? p->n : 1);
    for (int i = 0; i < p->n; i++) {
        const float mid = LEFT + 10 + cell * ((float)i + .5f);
        shadow(c, mid, (float)foot, 15.f * (float)zoom, 3.6f * (float)zoom);
        uint8_t *px = sheet(runpic_sheet(p->who[i].job), p->who[i].hero);
        if (px) figure(c, px, POSE[p->done != 0][0], POSE[p->done != 0][1], zoom, mid, foot);
        free(px);
        char t[24];
        snprintf(t, sizeof t, "Level %d", p->who[i].level);
        put(mid, (float)foot + 38, p->who[i].name, (float)(large ? LARGE.job : SMALL.job), 15, cell - 8, WHITE, 1);
        bp_text(mid, (float)foot + 66, t, (float)(large ? LARGE.level : SMALL.level), SOFT, 1);
    }
    const float tw = p->nt > 0 ? (float)(WIDE - TILE_GAP * (p->nt - 1)) / (float)p->nt : 0;
    for (int i = 0; i < p->nt; i++) {
        const float x = LEFT + (tw + TILE_GAP) * (float)i;
        bp_rect(x, TILE_Y, tw, TILE_H, 12, DARK, DARK, 1);
        put(x + tw / 2, TILE_Y + VALUE_Y, p->tile[i].value, 36, 20, tw - 16, WHITE, 1);
        put(x + tw / 2, TILE_Y + LABEL_Y, p->tile[i].label, 21, 15, tw - 16, SOFT, 1);
    }
    rules(p->rules);
    char check[24];
    snprintf(check, sizeof check, "Check %s", p->check);
    bp_rect(LEFT, CODE_Y, WIDE, CODE_H, 14, DARK, DARK, 1);
    put(LEFT + 28, CODE_Y + CODE_BASE, p->code, CODE_SIZE, 18, WIDE - 56 - 40 - bp_text_width(check, CHECK.size), WHITE, 0);
    bp_text(RIGHT - 28, CODE_Y + CHECK.y, check, CHECK.size, GOOD, 2);
    bp_text(LEFT, FOOT.y, HOW, FOOT.size, WHITE, 0);
    bp_text(RIGHT, MADE.y, p->made, MADE.size, SOFT, 2);
    bp_view_keep(1);
    font_menu = menu; ov_clip = clip; bp_sig = sig;
}
