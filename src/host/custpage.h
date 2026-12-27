/* "Customize Pixel Mode": a row for each kind of picture, HD or pixel art, and beside them a picture of the player's own game with the chosen row's art
 * (lookpic.h). The page is drawn here, in pieces of menukit.h; settings_cust.inc fills it in and does what is chosen */
#pragma once

enum { CUST_ROWS = 8, CUST_LEFT = 1, CUST_RIGHT = 2, CUST_BACK = 100 };
typedef struct {
    int n, focus, touch;                /* touch: no hand */
    struct { const char *name; char value[64]; } row[CUST_ROWS];
    const char *text;                   /* one or two short lines about the chosen row's value */
    int stars;                          /* some row's value ends in a star (the mix, with somebody to name) */
    const char *credit;                 /* "* Art by ..." for the chosen row, while it stands on the mix; NULL = none */
    int kind, src;                      /* the picture: lookpic.h's */
    const char *id;
} custpage_t;
void custpage_draw(void *page);         /* mk_page_t.draw with a custpage_t */
int custpage_at(const custpage_t *g, float x, float y);  /* row * 4 (+ CUST_LEFT, CUST_RIGHT: on its arrow or value), -1 = nothing */
/* the list for a page outside the menu (the first run), from the menu's own rows and rules (settings_cust.inc) */
int custpage_fill(custpage_t *g, int focus);  /* returns the number of rows; touch stays 0 */
void custpage_step(int row, int d);           /* that row's value one on (d > 0) or back: g_settings only */
