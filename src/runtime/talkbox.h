/* talkbox.h: the message window of talks (Settings > Interface > Dialog windows, 0.9.7.5): where the window, the name, the lines and the speaker's face stand, as
 * pure functions of the settings. Both engines (enhance.c fm_hook, enhance113.c hk_fmsg) and the settings' example (settings_examples.inc) use these:
 * no second copy of a number. Unit test: tools/ci/talkbox-test.c.
 * The game's units (640 x 384). The game's own window: 92 high at 292, the first line 12 under its top edge (6 in the controller look, ctrlui_hooks.c),
 * 24 from line to line, the name in a box of its own above it. With the start values nothing here differs from that.
 * Plain C, header only, no state. */
#ifndef FFD_TALKBOX_H
#define FFD_TALKBOX_H
#ifdef __cplusplus
extern "C" {
#endif
enum { TALK_FACE_OFF, TALK_FACE_SMALL, TALK_FACE_MEDIUM, TALK_FACE_LARGE, TALK_FACES };
enum { TALK_LOW, TALK_MIDDLE, TALK_HIGH, TALK_HEIGHTS };
typedef struct {
    int inside;   /* settings.ini talk_name: 0 = the name in its own box (the game's), 1 = the first line in the window */
    int face;     /* dialog_portraits: TALK_FACE_* */
    int outside;  /* talk_portrait_place: 0 = in the window, 1 = it leans out on the left */
    int height;   /* talk_height: TALK_LOW .. TALK_HIGH; only with the name inside */
} talk_set_t;
extern talk_set_t g_talk;  /* host settings.c */
#ifdef __cplusplus
}
#endif

enum { TALK_BOTTOM = 384, TALK_TOP = 292, TALK_H = TALK_BOTTOM - TALK_TOP };  /* the game's window */
enum { TALK_LINE = 12, TALK_UP = 6, TALK_STEP = 24, TALK_CLIP_END = 377 };    /* the first line under the top edge; the controller look's lift of it; line to line; the text's clip ends */
#define TALK_NAME_RGBA 0xa5cdfaffu  /* the name in the window: a light blue (r << 24 | g << 16 | b << 8 | a, GameClass::GetColor 0x3dc444 / 0xbeb80) */

typedef struct {
    int top, h;        /* the window; its bottom is always TALK_BOTTOM */
    int inside;        /* the name is the first line in the window, not a box of its own */
    int name_y;        /* its y (DrawString's, the same kind of number as line) */
    int line, step;    /* the first text line's y; from line to line */
    int line_dy;       /* line - the y the game (and the controller look) gives the first line */
    int clip, clip_h;  /* the text's clip: under the name, so a page that scrolls never runs through it */
    int list_max;      /* the tallest list above the window (the game: 288); 5 rows of 48 + 4 above a higher window */
    int tight;         /* no room for the key hints beside a list */
} talk_box_t;

/* named: this message has a speaker's name that is shown. bottom: it stands at the bottom (FieldClass +0x368 / +0x330 = 1); one at the top of the screen
 * (no message of the game's scripts does) stays as the game has it. cui: the controller look (its text stands TALK_UP higher) */
static inline talk_box_t talk_box(const talk_set_t *s, int named, int bottom, int cui) {
    static const short top[TALK_HEIGHTS] = {284, 268, 254}, step[TALK_HEIGHTS] = {21, 24, 25}, after[TALK_HEIGHTS] = {0, 0, 5};
    /* the name's line under the top edge. Low: name and lines in the middle. Middle: the text stays where it is without a name inside. High: the
     * middle, in the controller look 3 higher (a letter's tail stays clear of the key hints) */
    static const short name[2][TALK_HEIGHTS] = {{9, 12, 15}, {9, 6, 12}};
    const int own = TALK_TOP + TALK_LINE - (cui ? TALK_UP : 0);
    talk_box_t b = {TALK_TOP, TALK_H, 0, 0, own, TALK_STEP, 0, TALK_TOP + 8, 77, 288, 0};
    if (!s->inside || !named || !bottom) return b;
    const int k = s->height < 0 || s->height >= TALK_HEIGHTS ? TALK_MIDDLE : s->height;
    b.inside = 1;
    b.top = top[k]; b.h = TALK_BOTTOM - top[k];
    b.step = step[k];
    b.name_y = b.top + name[cui != 0][k];
    b.line = b.name_y + b.step + after[k];
    b.line_dy = b.line - own;
    b.clip = b.line - 1; b.clip_h = TALK_CLIP_END - b.clip;
    b.list_max = 5 * 48 + 4;
    b.tight = k == TALK_LOW;
    return b;
}

/* ---- the speaker's face: a square, its numbers from the window's left edge as the window stands without "Outside" */
enum { TALK_IN = 3, TALK_GAP = 13 };  /* the face from the window's edges; from the face to the text */
typedef struct {
    int size;      /* 0 = no face */
    int x;         /* from the window's left edge (negative: over it) */
    float y;       /* the top edge, absolute */
    int text;      /* the text's left edge, from the window's left edge */
    int right;     /* the text ends this far from the window's right edge */
    int shift;     /* the window's own left edge moves right by this (no room beside the window); the face, the text and the right side stay */
    int name_box;  /* the name's own box moves right by this */
    int outside;   /* it leans out, or would (shift) */
} talk_face_t;

/* the room beside the window for a face that leans out: the old 4:3 box stands 80 in; a wide one has some only with Pixel-perfect (pk: its whole scale, 0 = Fit;
 * Fit's box keeps to the edge, wider than 16:9 too). left_px: the window's left edge in window pixels, without a cutout; unit: a game unit in pixels */
static inline float talk_room(int narrow, int pk, float left_px, float unit) {
    return narrow ? 80 : pk > 0 && unit > 0 && left_px > 0 ? left_px / unit : 0;
}
/* face: the size chosen (TALK_FACE_*), 0 = this speaker has none. room: how much of the screen is free left of the window (units); 0 = none, it reaches
 * the edge or stands Fit's margin away from it. narrow: the old 4:3 box. bottom: as above; at the top of the screen a face larger than Small would
 * leave the screen (the text keeps its place: the lines are wrapped before the game says where the message goes) */
static inline talk_face_t talk_face(int face, int outside, float room, int narrow, int bottom, int cui) {
    static const short size[TALK_FACES] = {0, 86, 128, 160}, out[TALK_FACES] = {0, 28, 34, 66};
    const int k = face < 0 || face >= TALK_FACES ? 0 : face, margin = cui ? 42 - 26 : 42;
    talk_face_t f = {0, 0, 0, margin, margin, 0, 0, 0};
    if (!k) return f;
    const int lean = outside && room >= (float)(out[k] + TALK_IN);
    f.outside = outside != 0;
    f.size = size[k];
    f.x = TALK_IN - (lean ? out[k] : 0);
    f.y = outside ? (float)(TALK_BOTTOM - f.size) : k == TALK_FACE_SMALL ? (float)(TALK_TOP + TALK_IN) : (float)(TALK_BOTTOM - f.size) - 2.6f;
    f.text = f.x + f.size + TALK_GAP;
    if (lean && narrow) f.right = 42;
    if (outside && !lean) f.shift = out[k];
    f.name_box = k > TALK_FACE_SMALL ? f.x + f.size + 4 : f.shift;
    if (!bottom) { f.size = size[TALK_FACE_SMALL]; f.y = TALK_IN; }
    return f;
}
#endif
