/* The pieces of a page over the menu that has one wide window: "How should your game look?" (lookpage.c) and "Customize Pixel Mode". The window is the one the
 * settings menu shows now: its menu style (Original, i-mode thin, i-mode thick), its colour; the text in the menu's font. So a page made of these pieces follows
 * the player's choices by itself. Places and sizes in page units: 1920 x 1080 in the middle of the screen. Texts: bluepage.h (bp_text, bp_text_vc, bp_text_box) */
#pragma once
#include "bluepage.h"

enum { MK_TITLE = 50, MK_NAME = 34, MK_BUTTON = 32, MK_LINE = 25, MK_HINT = 24 };  /* text sizes: the page's title, a card's or a row's name, a button, the lines below a name, the small line at the foot */
#define MK_WHITE 0xffffffffu
#define MK_WIN_X 100
#define MK_WIN_Y 170
#define MK_WIN_W 1720
#define MK_WIN_H 740
#define MK_EDGE 26           /* keep this clear inside the window: the widest frame (i-mode thick, 18) and some air */

typedef struct {
    float x, y, w, h;              /* the window; w 0 = MK_WIN_* */
    int bare;                      /* 1: no window of its own: only the room its draw may use (it draws its windows itself, mk_window) */
    int full;                      /* 1: all of the screen, without the key line (a page in the settings' touch look): draw begins with mk_touch(TP_PAGE ..) */
    int back;                      /* 1: "Back" at the foot, on the right (the touch look, which has no key line): mk_back_at */
    void (*draw)(void *user);      /* what is in it. Called twice for a new picture and once for every other frame (bluepage.h bp_sig): it only draws */
    void *user;
    struct { void (*draw)(void *user), (*at)(void *user, float xywh[4]); } over;  /* a window over the page (a question, More info); draw NULL = none. at: its place, asked once each
                                    * frame before it is drawn, when texts can be measured already; draw begins with mk_window there and may be called more than once.
                                    * The graphics card darkens all above the key line (full: all of the screen); the page below stays as it is. Never darken in a page's own draw:
                                    * every dot of it would be another one, 34 ms at 4K (M 12-31) */
    int nkey, style;               /* the key line, as for bp_keys; nkey 0 = the empty line */
    const int *btn;
    const char *const *label;
} mk_page_t;
void mk_page(const mk_page_t *p, int win_w, int win_h);  /* each frame: draws when something is another than in the last picture; then goes on with the pictures of lookpic.h */
int mk_back_at(float wx, float wy);                      /* 1 = that point of the screen is on the page's "Back" */
int mk_point(float wx, float wy, float *x, float *y);    /* a point of the screen in units of the page drawn last; 1 = it is in its window */

/* the same page on a canvas of the caller's, without the game's renderer (the first run, firstrun.c): the view and the page's window; then the caller
 * draws what is in it with the pieces below, and goes on with the pictures itself (lookpic_step) */
void mk_canvas(ov_canvas *c, float k, float ox, float oy, float x, float y, float w, float h);
void mk_canvas_back(void);  /* "Back" at the window's foot, as mk_page_t.back draws it; then mk_back_at answers for it */
int mk_waits(void);         /* how many pictures (mk_picture) were still being made since the last mk_canvas */
void mk_window(float x, float y, float w, float h);      /* one more window (mk_page draws the page's own) */
void mk_touch(int part, float x, float y, float w, float h, int state);  /* a part of the settings' touch look: settings_ui.h TP_* */
uint32_t mk_soft(void);                                  /* the colour of the lines below a name that is not chosen, and of the small line; white on a bright menu colour */
void mk_bar(float x, float y, float w, float h);         /* the lighter box under the card or row that is chosen */
void mk_hand(float text_x, float mid_y, int dim);        /* the hand, pointing at a text that begins at text_x; dim: that part has not the focus. It needs 100 to the left,
                                                          * 22 above and 42 below mid_y */
void mk_arrow(float x, float mid_y, float h, int d, uint32_t c);  /* a value's arrow, h high and h / 2 wide, in the middle of (x, mid_y); d < 0 points left */
float mk_fit(const char *s, float z, float least, float room);  /* the size for s, z or smaller until it is no wider than room */
/* a picture of lookpic.h with its thin frame (outside of the place given). 0 = it is there, 1 = still being made (a dark box), 2 = cannot be made */
int mk_picture(float x, float y, float w, float h, int kind, int src, const char *id);
