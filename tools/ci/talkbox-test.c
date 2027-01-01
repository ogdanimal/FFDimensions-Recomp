/* the message window of talks (src/runtime/talkbox.h, softface.h): the start values are the game's own numbers, and in every mix of the settings the name, the lines,
 * the list above and the face stand where they fit. cc -std=gnu11 -Wall -o t tools/ci/talkbox-test.c && ./t */
#include "../../src/runtime/softface.h"
#include <stdio.h>
static int bad, n;
#define OK(c, ...) do { n++; if (!(c)) { bad++; printf("FAIL %s: ", #c); printf(__VA_ARGS__); printf("\n"); } } while (0)
enum { INK_TOP = 3, INK_END = 16 };  /* a line's letters, tails included, under its y (measured on pictures: 3.5 .. 15.9) */
/* a made-up face, 160 x 160, one colour: whole where it is drawn, else see-through. with a gap closed all round (60 .. 79, 100 .. 119) and one that is open
 * to the lower edge (100 .. 109, 130 ..) */
static uint8_t g_px[160 * 160 * 4], g_was[160 * 160 * 4];
static int alpha(int x, int y) { return g_px[(y * 160 + x) * 4 + 3]; }
static void made_up(int from_x, int to_x, int from_y) {
    for (int y = 0; y < 160; y++) for (int x = 0; x < 160; x++) {
        const int gap = (x >= 60 && x < 80 && y >= 100 && y < 120) || (x >= 100 && x < 110 && y >= 130), in = x >= from_x && x < to_x && y >= from_y && !gap;
        memcpy(g_px + (y * 160 + x) * 4, (uint8_t[4]){in ? 200 : 0, 0, 0, in ? 255 : 0}, 4);
    }
    memcpy(g_was, g_px, sizeof g_px);
}
static void soft_tests(void) {
    soft_face_t s;
    talk_set_t set = {1, TALK_FACE_SMALL, 0, TALK_MIDDLE};
    talk_box_t b = talk_box(&set, 1, 1, 1);
    talk_face_t f = talk_face(TALK_FACE_SMALL, 0, 0, 0, 1, 1);
    OK(!talk_soft(&s, &f, &b, 1, 4), "Small in the window stays as it is");
    f = talk_face(TALK_FACE_LARGE, 0, 0, 0, 1, 1);
    OK(talk_soft(&s, &f, &b, 1, 4) && s.win_x < 0 && s.left_to > 40 && s.left_to < 50, "Large, inside: the left edge above the window (%.1f), no gap", (double)s.left_to);
    made_up(0, 160, 0); soft_face(g_px, 160, &s);
    OK(alpha(0, 20) < 10 && alpha(0, 100) == 255 && alpha(159, 100) < 10 && alpha(80, 0) < 10 && alpha(80, 159) == 255 && alpha(80, 80) == 255, "inside: right, top, left above the window; never the lower edge");
    OK(alpha(70, 110) == 0, "inside: a gap stays a gap");
    f = talk_face(TALK_FACE_LARGE, 1, 80, 1, 1, 1);
    OK(talk_soft(&s, &f, &b, 1, 4) && s.win_x == 63 && s.left_to == 160, "Large, outside: the window begins %.1f in", (double)s.win_x);
    for (int i = 0; i < SOFT_ROWS; i++) s.fill[i] = 0x0000ff80u;
    made_up(0, 160, 0); soft_face(g_px, 160, &s);
    OK(alpha(0, 20) < 10 && alpha(0, 100) < 10 && alpha(80, 159) == 255, "outside: all of the left edge");
    OK(alpha(62, 110) == 128 && alpha(64, 110) == 255 && alpha(66, 110) == 255 && alpha(75, 110) == 0, "a closed gap over the border: left of it as the window, over it solid, right of it free: %d %d %d %d", alpha(62, 110), alpha(64, 110), alpha(66, 110), alpha(75, 110));
    OK(g_px[(110 * 160 + 64) * 4 + 2] == 255 && !g_px[(110 * 160 + 64) * 4], "in the window's colour");
    OK(!alpha(105, 150), "an open gap stays");
    for (int i = 0, k = 0; i < 160; i++) { k = alpha(i, 60); OK(i < 6 ? k < 255 && (!i || k >= alpha(i - 1, 60)) : i > 153 || k == 255, "a smooth edge of 6 pixels, at %d: %d", i, k); }
    made_up(4, 156, 4); soft_face(g_px, 160, &s);
    for (int i = 0; i < 160; i++) OK(alpha(i, 80) == g_was[(80 * 160 + i) * 4 + 3], "art that doesn't touch the edge is not changed, at %d", i);
}
int main(void) {
    soft_tests();
    for (int cui = 0; cui < 2; cui++) {
        const talk_set_t start = {0, TALK_FACE_SMALL, 0, TALK_MIDDLE};
        for (int named = 0; named < 2; named++) for (int bottom = 0; bottom < 2; bottom++) {
            const talk_box_t b = talk_box(&start, named, bottom, cui);
            OK(b.top == 292 && b.h == 92 && !b.inside && !b.line_dy && b.step == 24 && b.clip == 300 && b.clip_h == 77 && b.list_max == 288 && !b.tight, "start values, cui %d", cui);
        }
        const talk_face_t f = talk_face(TALK_FACE_SMALL, 0, 200, 0, 1, cui), none = talk_face(0, 1, 200, 1, 1, cui);
        OK(f.size == 86 && f.x == 3 && f.y == 295 && f.text == 102 && f.right == (cui ? 16 : 42) && !f.shift && !f.name_box, "the start face, cui %d", cui);
        OK(!none.size && none.text == (cui ? 16 : 42) && none.right == none.text && !none.shift && !none.name_box, "no face, cui %d", cui);
        for (int inside = 0; inside < 2; inside++) for (int h = 0; h < TALK_HEIGHTS; h++) for (int face = 0; face < TALK_FACES; face++) for (int out = 0; out < 2; out++)
        for (int wide = 0; wide < 3; wide++) {  /* the old 4:3 box; Fit's width at the screen's edge; the same with room beside it (Pixel-perfect) */
            const talk_set_t s = {inside, face, out, h};
            const float room = wide == 0 ? 80 : wide == 1 ? 0 : 138;
            const int width = wide == 0 ? 480 : 682;
            const talk_box_t b = talk_box(&s, 1, 1, cui), sign = talk_box(&s, 0, 1, cui), up = talk_box(&s, 1, 0, cui);
            const talk_face_t f = talk_face(face, out, room, wide == 0, 1, cui), t = talk_face(face, out, room, wide == 0, 0, cui);
#define MIX "cui %d inside %d height %d face %d outside %d box %d", cui, inside, h, face, out, wide
            OK(sign.top == 292 && !sign.inside && up.top == 292 && !up.inside, MIX);
            OK(b.top + b.h == TALK_BOTTOM, MIX);
            if (b.inside) {
                OK(b.name_y + INK_TOP >= b.top + 5, MIX);
                OK(b.line + INK_TOP >= b.name_y + INK_END + 2, MIX);
                OK(b.clip >= b.name_y + INK_END && b.clip < b.line + INK_TOP, MIX);
                OK(b.line + 2 * b.step + INK_END <= TALK_CLIP_END && b.clip + b.clip_h == TALK_CLIP_END, MIX);
                OK(b.line + 2 * b.step + INK_END - 80 <= b.clip, MIX);  /* a page scrolls 80 units: its last line is gone by then */
                OK(b.top - b.list_max >= 4 && b.list_max % 48 == 4, MIX);
                if (h == TALK_MIDDLE) OK(!b.line_dy, MIX);
            }
            if (face) {
                OK(room + (float)f.x >= 3, MIX);          /* on the screen, at its left .. */
                OK(f.y >= 221 && f.y + (float)f.size <= TALK_BOTTOM, MIX);  /* .. and up and down */
                OK(f.text == f.x + f.size + 13, MIX);
                OK(out ? f.y + (float)f.size == TALK_BOTTOM : f.y + (float)f.size <= 382, MIX);
                OK(!(f.shift && f.x < 0), MIX);           /* the window moves or the face leans out, never both */
                OK(!out == (!f.shift && f.x == 3), MIX);
                OK(f.shift < f.x + f.size, MIX);          /* the face stands over the window's edge */
                OK(face == TALK_FACE_SMALL || f.name_box >= f.x + f.size, MIX);
                OK(width - f.text - f.right >= 262, MIX); /* room for a line */
                OK(t.size == 86 && t.y == 3 && t.text == f.text, MIX);
            }
        }
    }
    printf(bad ? "talkbox: %d of %d checks FAILED\n" : "talkbox: all right (%d of %d wrong)\n", bad, n);
    return bad != 0;
}
