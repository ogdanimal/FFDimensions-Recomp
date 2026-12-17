/* The blue game window's pages, see bluepage.h. Positions are those of the approved mockups, a 1920x1080 page scaled to the view. */
#include "bluepage.h"
#include "../runtime/runtime.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RGBC(r, g, b) (0xff000000u | (uint32_t)(b) << 16 | (uint32_t)(g) << 8 | (uint32_t)(r))
static const uint32_t C_WHITE = RGBC(255, 255, 255), C_SOFT = RGBC(190, 200, 232), C_GOOD = RGBC(150, 232, 170), C_BAD = RGBC(255, 190, 120), C_SHADOW = RGBC(4, 6, 30);

static ov_canvas *V;        /* the view being drawn */
static float K = 1, OX, OY; /* page -> canvas pixels */
static struct { float x0, y0, x1, y1; } g_hit[2];
static int g_nhit;

void bp_view(ov_canvas *c, float k, float ox, float oy) { V = c; K = k; OX = ox; OY = oy; }

static void blend(int x, int y, uint32_t col, float a) {
    if (x < 0 || y < 0 || x >= V->w || y >= V->h || a <= 0) return;
    if (a > 1) a = 1;
    uint8_t *d = V->px + ((size_t)y * V->w + x) * 4;
    float under = (float)d[3] / 255 * (1 - a), all = a + under;  /* straight alpha: over the game the view starts out clear */
    for (int i = 0; i < 3; i++) d[i] = (uint8_t)(((float)(col >> (8 * i) & 0xff) * a + (float)d[i] * under) / all + .5f);
    d[3] = (uint8_t)(all * 255 + .5f);
}
static float rr_dist(float px, float py, float x, float y, float w, float h, float r) {  /* signed distance to a rounded rectangle */
    float qx = fabsf(px - x - w / 2) - w / 2 + r, qy = fabsf(py - y - h / 2) - h / 2 + r, ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
    return sqrtf(ox * ox + oy * oy) + (qx > qy ? (qx < 0 ? qx : 0) : (qy < 0 ? qy : 0)) - r;
}
static uint32_t mix(uint32_t a, uint32_t b, float t) {
    uint32_t o = 0xff000000u;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    for (int i = 0; i < 3; i++) { float u = (float)(a >> (8 * i) & 0xff), v = (float)(b >> (8 * i) & 0xff); o |= (uint32_t)(u + (v - u) * t + .5f) << (8 * i); }
    return o;
}
/* a rounded rectangle in page units, colour a at its top to b at its bottom; soft > 0: a shadow that fades over that distance */
static void rrect(float x, float y, float w, float h, float r, uint32_t a, uint32_t b, float soft, float alpha) {
    x = OX + x * K; y = OY + y * K; w *= K; h *= K; r *= K; soft *= K;
    for (int py = (int)floorf(y - soft - 1); py <= (int)ceilf(y + h + soft + 1); py++) {
        if (py < 0 || py >= V->h) continue;
        uint32_t c = a == b ? a : mix(a, b, (py + .5f - y) / h);
        for (int px = (int)floorf(x - soft - 1); px <= (int)ceilf(x + w + soft + 1); px++) {
            float d = rr_dist(px + .5f, py + .5f, x, y, w, h, r), cov = .5f - d;
            if (soft > 0) { float t = (soft - d) / (2 * soft); t = t < 0 ? 0 : t > 1 ? 1 : t; cov = t * t * (3 - 2 * t); }
            blend(px, py, c, (cov > 1 ? 1 : cov) * alpha);
        }
    }
}
/* text with its baseline at y (page units); ax 0 = left, 1 = centre, 2 = right edge at x */
static int t_width(const char *s, float z) { return ov_text_width(z * K, s); }
static void text(float x, float y, const char *s, float z, uint32_t c, int ax) {
    int w = ax ? t_width(s, z) : 0, px = (int)(OX + x * K + .5f) - (ax == 1 ? w / 2 : ax == 2 ? w : 0), py = (int)(OY + y * K - .927734f * z * K + .5f), o = (int)(2 * K + .5f);
    ov_text(V, px + (o ? o : 1), py + (o ? o : 1), z * K, s, C_SHADOW);
    ov_text(V, px, py, z * K, s, c);
}
/* the pointing hand, our own drawing: rounded shapes in a 110 x 80 box, the finger tip at (105, 22) */
static float hand_dist(float x, float y) {
    static const float S[][5] = {{30, 14, 72, 16, 8}, {24, 12, 42, 50, 15}, {40, 28, 34, 14, 7}, {38, 39, 32, 13, 6.5f}, {34, 49, 30, 12, 6}, {6, 18, 24, 40, 6}};
    float d = 1e9f;
    for (size_t i = 0; i < sizeof S / sizeof S[0]; i++) d = fminf(d, rr_dist(x, y, S[i][0], S[i][1], S[i][2], S[i][3], S[i][4]));
    float vx = 14, vy = -12, wx = x - 43, wy = y - 17, t = (wx * vx + wy * vy) / (vx * vx + vy * vy);  /* the thumb */
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    return fminf(d, sqrtf((wx - t * vx) * (wx - t * vx) + (wy - t * vy) * (wy - t * vy)) - 5.5f);
}
static void hand(float tx, float ty, float k) {
    float s = k * K, x0 = OX + tx * K - 105 * s, y0 = OY + ty * K - 22 * s;
    for (int pass = 0; pass < 2; pass++)
        for (int py = (int)(y0 - 8 * s); py < (int)(y0 + 84 * s); py++)
            for (int px = (int)(x0 - 8 * s); px < (int)(x0 + 118 * s); px++) {
                float hx = (px + .5f - x0) / s, hy = (py + .5f - y0) / s;
                if (!pass) { blend(px, py, 0xff000000u, .43f * fminf(1, .5f - (hand_dist(hx - 4 / k, hy - 5 / k) - 3) * s)); continue; }
                float d = hand_dist(hx, hy);
                blend(px, py, RGBC(22, 24, 52), .5f - (d - 3) * s);
                if (d * s > .5f) continue;
                blend(px, py, RGBC(246, 247, 252), .5f - d * s);
                float cuff = rr_dist(hx, hy, 9, 50, 51, 9, 4) * s;
                if (hx < 60) blend(px, py, RGBC(206, 211, 232), fminf(.5f - cuff, .5f - d * s));
                static const float L[][4] = {{46, 28.5f, 27, 0}, {44, 40.5f, 27, 0}, {42, 51, 24, 0}, {30, 20, 0, 37}};  /* the lines between the fingers */
                for (int i = 0; i < 4; i++) blend(px, py, i < 3 ? RGBC(120, 128, 168) : RGBC(150, 158, 196), .5f - rr_dist(hx, hy, L[i][0] - 1, L[i][1] - 1, L[i][2] + 2, L[i][3] + 2, 1) * s);
            }
}
static void blue_window(float x, float y, float w, float h) {
    rrect(x, y + 10, w, h, 20, 0xff000000u, 0xff000000u, 30, .59f);
    rrect(x, y, w, h, 20, RGBC(96, 104, 140), RGBC(96, 104, 140), 0, 1);
    rrect(x + 2, y + 2, w - 4, h - 4, 18, C_WHITE, C_WHITE, 0, 1);
    rrect(x + 7, y + 7, w - 14, h - 14, 13, RGBC(150, 158, 190), RGBC(150, 158, 190), 0, 1);
    rrect(x + 9, y + 9, w - 18, h - 18, 11, RGBC(44, 62, 176), RGBC(8, 12, 62), 0, 1);
}
/* the key line, h pixels high at the canvas's bottom edge: what the player used last, keys or their pad's buttons */
void bp_keys(ov_canvas *c, float k, int style, const int *btn, const char *const *label, int n) {
    float z = 24 * k, gh = 34 * k, barh = 54 * k;
    int y0 = c->h - (int)(barh + .5f), x = c->w - (int)(36 * k);
    ov_fill(c, 0, y0, c->w, c->h - y0, RGBC(10, 14, 24));
    for (int i = n - 1; i >= 0; i--) {
        x -= ov_text_width(z, label[i]);
        ov_text(c, x, y0 + (int)((barh - 1.17f * z) / 2), z, label[i], RGBC(225, 230, 245));
        x -= (int)(14 * k) + ov_glyph_width((int)gh, style, btn[i]);
        ov_glyph_raw(c, x, y0 + (int)((barh - gh) / 2), (int)gh, style, btn[i]);
        x -= (int)(34 * k);
    }
}
void bp_page_keys(ov_canvas *c, float k, int style, const bp_page_t *p) {
    static const int B[2] = {OVG_A, OVG_B};
    const char *const L[2] = {"Select", p->esc};
    bp_keys(c, k, style, B, L, p->esc ? 2 : 1);
}

static void ellipsis(char *out, size_t n, const char *s, float z, float maxw) {  /* "D:\Games\...\files": cut out of the middle until it fits */
    snprintf(out, n, "%s", s);
    size_t len = strlen(s), cut = 0;
    while (t_width(out, z) > maxw * K && cut + 8 < len) {
        cut += 2;
        size_t a = (len - cut) / 2, b = a + cut;
        while (a > 0 && ((unsigned char)s[a] & 0xC0) == 0x80) a--;  /* whole UTF-8 characters only */
        while (b < len && ((unsigned char)s[b] & 0xC0) == 0x80) b++;
        snprintf(out, n, "%.*s...%s", (int)a, s, s + b);
    }
}
static const struct { float size, gap, first; } k_kind[] = {{36, 58, 80}, {26, 68, 80}, {32, 54, 70}, {26, 86, 70}, {32, 54, 70}, {32, 54, 70}, {36, 58, 80}};  /* baseline distances */

typedef struct { int kind; char t[640]; const char *right; float y, z; } row_t;
/* wraps the page's lines for a window `w` wide; returns its height, *by = the buttons' baseline (both from the window's top) */
static float layout(const bp_page_t *p, float w, row_t *r, int *nr, int max, float *by) {
    float y = 134, inner = w - 200;
    *nr = 0;
    for (int i = 0; i < p->n; i++) {
        int k = p->line[i].kind, again = 0;
        float z = k_kind[k].size, mw = k == BP_BODY || k == BP_NOTE || k == BP_PAIR ? w - 80 : inner;
        const char *s = p->line[i].left;
        do {
            row_t *q = &r[*nr];
            if (*nr >= max) break;
            q->z = z; q->kind = k; q->right = again ? NULL : p->line[i].right;
            if (k == BP_PATH) { ellipsis(q->t, sizeof q->t, s, z, mw); s = ""; }
            else if (k == BP_FOUND || k == BP_BAD) {  /* a long file name is drawn smaller first: it is what the player looks for */
                while (q->z > 24 && t_width(s, q->z) > (mw - 220) * K) q->z--;
                ellipsis(q->t, sizeof q->t, s, q->z, mw - 220);
                s = "";
            }
            else {
                size_t take = strlen(s), n;
                if (take >= sizeof q->t) take = sizeof q->t - 1;
                for (;;) {  /* the longest start of s that fits, cut at a space */
                    snprintf(q->t, sizeof q->t, "%.*s", (int)take, s);
                    if (t_width(q->t, z) <= mw * K) break;
                    for (n = take; n > 0 && s[n - 1] != ' '; n--) {}
                    while (n > 0 && s[n - 1] == ' ') n--;
                    if (!n) { ellipsis(q->t, sizeof q->t, s, z, mw); take = strlen(s); break; }
                    take = n;
                }
                s += take;
                while (*s == ' ') s++;
            }
            int row = k == BP_FOUND || k == BP_BAD, prow = *nr && (r[*nr - 1].kind == BP_FOUND || r[*nr - 1].kind == BP_BAD);
            y += !*nr ? k_kind[k].first : again ? z * 1.45f : row && !prow ? 66 : k == BP_NOTE && r[*nr - 1].kind != BP_NOTE ? 64 : k_kind[k].gap;
            q->y = y;
            again = 1;
            (*nr)++;
        } while (*s);
    }
    *by = y + (p->column ? 100 : p->n > 2 ? 108 : 118);
    return p->nbtn ? *by + (p->column ? 66 * (float)(p->nbtn - 1) : 0) + 72 : y + 78;
}
float bp_draw(const bp_page_t *p, float minh, int focus) {  /* the window with title and text; returns its top, g_hit = the buttons */
    row_t r[24];
    int nr;
    float w = p->title_size ? 1240 : 1140, by, h = layout(p, w, r, &nr, 24, &by), y, x = 960 - w / 2;
    if (h < minh) h = minh;
    y = 532 - h / 2;
    blue_window(x, y, w, h);
    float tz = p->title_size ? (float)p->title_size : 50;
    while (tz > 30 && t_width(p->title, tz) > (w - 140) * K) tz--;  /* a long title */
    text(960, y + 97, p->title, tz, C_WHITE, 1);
    rrect(x + 80, y + 133, w - 160, 2, 0, RGBC(120, 134, 206), RGBC(120, 134, 206), 0, 1);
    for (int i = 0; i < nr; i++) {
        int k = r[i].kind;
        if (k == BP_PAIR) {  /* "Pixel mode: On" */
            float a = (float)t_width(r[i].t, 36) / K, b = (float)t_width(r[i].right, 36) / K;
            text(960 - (a + b) / 2, y + r[i].y, r[i].t, 36, C_WHITE, 0);
            text(960 - (a + b) / 2 + a, y + r[i].y, r[i].right, 36, C_GOOD, 0);
        } else if (k == BP_BODY || k == BP_NOTE) text(960, y + r[i].y, r[i].t, k_kind[k].size, k == BP_BODY ? C_WHITE : C_SOFT, 1);
        else {
            int row = k == BP_FOUND || k == BP_BAD;
            text(x + (row ? 140 : 100), y + r[i].y, r[i].t, r[i].z, k == BP_BAD ? C_BAD : k == BP_PATH ? C_SOFT : C_WHITE, 0);
            if (r[i].right) text(x + w - 100, y + r[i].y, r[i].right, k_kind[k].size, k == BP_FOUND ? C_GOOD : C_BAD, 2);
        }
    }
    float tw = p->column ? 0 : 150 * (float)(p->nbtn - 1), bx;
    for (int i = 0; i < p->nbtn; i++) { float q = (float)t_width(p->btn[i], 40) / K; tw = p->column ? fmaxf(tw, q) : tw + q; }
    bx = 960 + (p->column ? 50 : p->nbtn > 1 ? 30 : 45) - tw / 2;
    g_nhit = p->nbtn;
    for (int i = 0; i < p->nbtn; i++) {
        float bw = (float)t_width(p->btn[i], 40) / K, b = y + by + (p->column ? 66 * (float)i : 0);
        text(bx, b, p->btn[i], 40, i == focus ? C_WHITE : C_SOFT, 0);
        if (i == focus) hand(bx - 14, b - 14, .92f);
        g_hit[i].x0 = bx - (p->column ? 120 : 60); g_hit[i].x1 = bx + bw + 40; g_hit[i].y0 = b - (p->column ? 46 : 56); g_hit[i].y1 = b + (p->column ? 20 : 30);
        if (!p->column) bx += bw + 150;
    }
    return y;
}
void bp_bar(float y, int pct) {  /* the progress page's moving part; y = its window's top */
    char t[16];
    snprintf(t, sizeof t, "%d%%", pct);
    text(1430, y + 210, t, 32, C_WHITE, 2);
    rrect(490, y + 238, 940, 34, 17, C_WHITE, C_WHITE, 0, 1);
    rrect(493, y + 241, 934, 28, 14, RGBC(10, 14, 58), RGBC(10, 14, 58), 0, 1);
    if (pct > 0) rrect(493, y + 241, fmaxf(28, 9.34f * (float)pct), 28, 14, RGBC(170, 220, 255), RGBC(70, 130, 240), 0, 1);
}
float bp_progress(const char *title, const char *phase, const char *note) {
    bp_page_t p = {.title = title};
    float y = bp_draw(&p, 430, 0);
    text(490, y + 210, phase, 32, C_WHITE, 0);
    text(960, y + 352, note, 28, C_SOFT, 1);
    return y;
}
int bp_at(float x, float y) {  /* canvas pixels -> the button there, -1 = none */
    x = (x - OX) / K; y = (y - OY) / K;
    for (int i = 0; i < g_nhit; i++) if (x >= g_hit[i].x0 && x < g_hit[i].x1 && y >= g_hit[i].y0 && y < g_hit[i].y1) return i;
    return -1;
}
void bp_line(bp_page_t *p, int kind, const char *left, const char *right) {
    if (p->n >= BP_LINES) return;
    p->line[p->n].kind = kind;
    snprintf(p->line[p->n].left, sizeof p->line[p->n].left, "%s", left);
    p->line[p->n++].right = right;
}
