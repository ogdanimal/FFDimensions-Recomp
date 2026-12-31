/* Pages in the look of a classic blue game window (owner 12-16, v0.6.0): the first-run screens (firstrun.c, the app's own window) and the 2010
 * pixel art import in the F1 menu (settings_ui.c, over the game's picture, both engines). Drawn into a host canvas, no art files; text in the
 * Noto fonts of deps/fonts. Positions are those of the approved mockups, a 1920x1080 page. */
#pragma once
#include "overlay.h"

enum { BP_BODY, BP_NOTE, BP_TEXT, BP_PATH, BP_FOUND, BP_BAD, BP_PAIR, BP_MID, BP_NEAR, BP_FACT, BP_TIP, BP_KEY, BP_MORE };  /* big centred / small centred / left / small left, shortened in the middle /
                                                                 * a file row: name left, state right (green), the same in orange / centred, right part green /
                                                                 * BP_TEXT centred, over lines of about one length (a BP_PATH on the same page is centred too) /
                                                                 * BP_NEAR: a BP_NOTE close below the line before it /
                                                                 * BP_FACT: two columns, "What stays" | "The story ..": one size and one second column for all of the page's /
                                                                 * BP_TIP: centred and yellow, what to do now: close above the buttons, always one line /
                                                                 * BP_KEY: three columns, "Walking" | a button's sign and a word | "Map" (bp_key) /
                                                                 * BP_MORE: centred, below BP_TEXT lines: X's sign, what it opens (left) and a softer word (right); a click on it is bp_at's BP_AT_MORE */
enum { BP_AT_MORE = 100 };
extern int bp_more_style;    /* whose sign, CTRLUI_*: the host sets it before it draws */
#define BP_LINES 10
typedef struct {
    const char *title;
    int title_size;              /* 0 = 50 */
    int note_size;               /* of the BP_NOTE and BP_NEAR lines, 0 = 26 */
    int focus;                   /* the button the hand starts on (first run) */
    int n, nbtn, column;         /* column: the buttons below each other */
    struct { int kind; char left[600]; const char *right, *after; int glyph; } line[BP_LINES];
    int style;                   /* BP_KEY: the signs, CTRLUI_* */
    const char *btn[4];
    const char *soft[4];         /* column: said after a button's words, smaller and softer: "(via Google Drive)" */
    const char *brief[4];        /* column: shorter words, used when the button's line does not fit */
    const char *tip[4];          /* column: said in the BP_TIP line while the hand is on this button; NULL = the line's own words. Nothing moves with it */
    const char *foot;            /* column: one small line below the buttons */
    const char *spare, *spare_soft;  /* not NULL: no line of this page may touch the next one (a pixel font on a small screen). When it gets too high for that, its last BP_TEXT
                                  * lines are left out, down to two, and the page has a BP_MORE line with these words (if it has none) */
    const char *esc;             /* Esc / the pad's B = the last button, with this word in the key line; NULL = they do nothing */
} bp_page_t;

/* how the settings are opened, for the pages' texts: BP_WAY's \1 becomes the key, the pad's button or Android's Back when it is drawn, as the player has
 * set them up (remap_menu_key / _pad). The host sets bp_way_style (CTRLUI_*: what the player used last, or BP_WAY_TOUCH) before it draws */
#define BP_WAY_TOUCH -1
#define BP_WAY "Settings (\1), then Pixel Mode."
extern int bp_way_style;
const char *bp_words(const char *s);  /* s with that filled in (one buffer: valid until the next call) */
void bp_line(bp_page_t *p, int kind, const char *left, const char *right);
void bp_key(bp_page_t *p, const char *left, int glyph, const char *after, const char *right);  /* glyph: OVG_*, as the player bound it */
void bp_view(ov_canvas *c, float k, float ox, float oy);          /* page point (x, y) = canvas pixel (ox + x * k, oy + y * k), for all calls below */
void bp_view_keep(int back);  /* 0: remember the view (one), 1: take it back: for a picture drawn between two pages */
/* not NULL: nothing is drawn, every drawing call below goes into this number instead (what, where, how). A page that is drawn each frame runs once
 * like that and is only drawn when the number is another one: nothing it shows can be forgotten. Measuring (bp_text_width ..) works as always */
extern uint64_t *bp_sig;
extern dirty_t *bp_dirty;   /* together with bp_sig: each shape's box, too, so that only what changed is drawn again (dirty.h; mk_page) */
int bp_shape(char what, uint32_t a, uint32_t b, float x, float y, float w, float h);  /* a shape that is drawn elsewhere (menukit.c): 1 = noted, or not to be seen in the part that is drawn now. what: 'W' a window, 'a' an arrow with its middle at x, y, w high */
void bp_solid(dirty_box_t b);  /* while noting: this part of the canvas will be covered for certain (a window), so it need not be cleared */
/* A page that draws and sends only what changed on it (owner 12-28: never the whole page). `draw` draws all of it with bp_*, on the canvas it is given, and sets the
 * view (bp_view) itself; it is called once to note the shapes and once for each part that changed (ov_clip). page: a number of all that changes everything (sizes, font).
 * The canvas is c, w x h; slot: gl1_overlay_rgba_keep's. Gives back that call's `upload`: 1 = send all, 0 = the parts are sent, or nothing changed.
 * Test builds: FFD_TEST_PARTS=1 compares each time with all of it drawn anew ("FAULT: parts"). FFD_PARTS_SLOW=ms: a line for each that took so long */
int bp_parts(dirty_t *list, ov_canvas *c, int w, int h, int slot, uint64_t page, void (*draw)(void *user, ov_canvas *c), void *user);
float bp_draw(const bp_page_t *p, float min_height, int focus);   /* returns the window's top (page units) */
float bp_progress(const char *title, const char *phase, const char *note);  /* the progress page without its bar; returns the same */
float bp_progress_cancel(const char *title, const char *phase, const char *note, const char *btn);  /* the same with a button (bp_at 0) */
float bp_progress_tell(const char *title, const char *phase, const char *note, const char *btn);  /* the same, btn NULL = none, with a note the player has to read: white, as large as a page's text, right under the bar */
void bp_bar(float top, int pct);
int bp_more_there(void);   /* the page drawn last has a BP_MORE line */
int bp_at(float x, float y);                                      /* the button of the page drawn last at a canvas pixel, -1 = none */
void bp_keys(ov_canvas *c, float k, int style, const int *btn, const char *const *label, int n);
extern int g_bp_keys_lift, g_bp_keys_right;  /* pixels the key line sits above the canvas bottom / its words left of the right edge (safe-area insets) */
void bp_keys_z(ov_canvas *c, float k, int style, const int *btn, const char *const *label, int n, float tz);  /* 54 * k pixels at the canvas's bottom; style CTRLUI_* */
/* the first-start look's pieces, in page units of bp_view's view (the settings menu's three windows) */
void bp_window(float x, float y, float w, float h);                                  /* the window of our own pages, in the menu style and colour */
void bp_window_rgb555(float x, float y, float w, float h, int rgb555);               /* the same in a menu colour (R, G, B 0..31) */
void bp_window_under(float x, float y, float w, float h);  /* before a window that gets a solid picture (bp_image) there: its fill is left out below it. After the window: w = 0 */
int bp_window_solid(float x, float y, float w, float h, dirty_box_t *o);  /* the canvas pixels bp_window_rgb555 covers for certain; 0 = none */
/* pieces that follow the window: the line below a title, the dark box of a code, the row with the hand, a round spot */
void bp_rule(float x, float y, float w);
void bp_dark_box(float x, float y, float w, float h, float r);
void bp_row_mark(float x, float y, float w, float h, float r);
void bp_dot(float x, float y, float d);
void bp_window_colours(uint32_t *top, uint32_t *bottom);  /* what the settings menu's windows go from and to (0xAABBGGRR), in the player's menu colour */
void bp_rect(float x, float y, float w, float h, float r, uint32_t top, uint32_t bottom, float alpha);  /* a rounded rectangle */
void bp_image(float x, float y, float w, float h, const ov_canvas *im, uint32_t gen);  /* a picture without see-through parts, made to fit; gen: another number = another picture (for bp_sig) */
void bp_hole_window(float x, float y, float w, float h);  /* the same for all the inside of the window that stands there: its rim and its round corners stay */
void bp_hole(float x, float y, float w, float h);  /* see-through there, exactly where bp_image would stand: for a picture that lies below the page (what is drawn after it, a shadow too, falls on that) */
void bp_covered(int x0, int y0, int x1, int y1);  /* the canvas pixels a solid shape will cover next: what is drawn now leaves them out; all 0 = none */
void bp_sprite_exact(float cx, float cy, const ov_canvas *im, uint32_t gen);  /* a picture in its own size, dot for dot, its middle at cx, cy; what is see-through in it stays the page */
void bp_sprite(float x, float y, float w, float h, const ov_canvas *im, int dots, uint32_t gen);  /* a picture with see-through parts, over what is there; dots: pixel art, each dot stays one colour */
void bp_text(float x, float y, const char *s, float z, uint32_t c, int ax);          /* baseline y; ax 0 left, 1 centre, 2 right */
void bp_text_vc(float x, float by, float bh, const char *s, float z, uint32_t c, int ax);  /* vertically centred by its ink in by..by+bh */
void bp_text_line(float x, float by, float bh, const char *s, float z, uint32_t c);  /* one of several lines: the same by the ink of a capital, so a bracket moves none of them */
void bp_text_box(float bx, float by, float bw, float bh, const char *s, float z, uint32_t c);  /* centred in the box by its ink (FFD_CENTRE_LOG) */
float bp_text_width(const char *s, float z);
float bp_para(float x, float y, float w, const char *s, float z, float step, uint32_t c, int draw);  /* on as many lines as it needs, from baseline y; the y of the next line. draw 0 = only that */
/* "More info" over a page (owner 12-23): a title, why the row cannot be changed now (NULL = it can), the text; its lines end with \n, one that starts with
 * "Example" stands apart in green, one that starts with a bullet gets a dot, the words before its colon brighter. As high as it needs, in the middle of the page */
void bp_info(const char *title, const char *why, const char *text);
typedef struct { float y, h, z, step; } bp_info_t;  /* the same box in a window of the caller's: 1080 wide from x 420, y and h as fitted */
bp_info_t bp_info_fit(const char *why, const char *text);
void bp_info_text(const bp_info_t *b, const char *title, const char *why, const char *text);
float bp_keys_width(float k, int style, const int *btn, const char *const *label, int n, float tz);  /* what bp_keys_z needs, in pixels */
void bp_hand(float tx, float ty, float k);                                           /* the hand, its finger tip at (tx, ty) */
#define BP_HAND_DIM .4f
/* an arrow of the i-mode menu style from the imported art: its middle at (cx, cy), about h high; dir: 'l' 'r' 'd' 'u'; c dims it (white: as it is).
 * 0 = nothing drawn, there is none: draw your own */
int bp_arrow_art(float cx, float cy, float h, int dir, uint32_t c);
void bp_hand_dim(float tx, float ty, float k);  /* the hand of the part without the focus */
extern int bp_keys_mapped;
void bp_page_keys(ov_canvas *c, float k, int style, const bp_page_t *p);
