/* "How should your game look?": three looks side by side, each with a picture of the player's own game (lookpic.h), and "Customize...". The page is drawn
 * here, in pieces of menukit.h; the menu opens it and does what is chosen (settings_look.inc) */
#pragma once
#include "settings.h"

enum { LOOK_PIXEL, LOOK_HEROES, LOOK_HD, LOOK_CUSTOM, LOOK_BUTTONS };
typedef struct { int focus, touch, hint; const char *pack; } lookpage_t;  /* focus: LOOK_*; touch: no hand; hint: "You can change this any time .."; pack: the art set in the pictures */
void lookpage_draw(void *page);       /* mk_page_t.draw with a lookpage_t */
int lookpage_at(float x, float y);    /* the LOOK_* at a page point, -1 = none */
/* the same three cards as a page of the first run (firstrun.c fr_look): "Customize...", "Start game" and "Back" below them */
enum { LOOK1_CUSTOM = LOOK_CUSTOM, LOOK1_START, LOOK1_BACK, LOOK1_N };
typedef struct { int focus, chosen; const char *pack; } lookfirst_t;  /* focus: where the hand is, LOOK_PIXEL .. LOOK_HD or LOOK1_*; chosen: look_now, LOOK_CUSTOM = an own mix */
void lookpage_first_draw(const lookfirst_t *g);
int lookpage_first_at(float x, float y);        /* a card, LOOK1_CUSTOM, LOOK1_START, LOOK1_BACK or -1 */

int look_now(const settings_t *s);          /* the look that is set; LOOK_CUSTOM = the player's own mix */
const char *look_pack(const settings_t *s); /* the art set the pixel kinds show; when they differ, the usual one */
void look_set(settings_t *s, int look);     /* LOOK_PIXEL, LOOK_HEROES: Pixel Mode on, each kind in look_pack or in HD. LOOK_HD: Pixel Mode off, the kinds stay as they are */
