/* "How should your game look?": three looks side by side, each with a picture of the player's own game (lookpic.h), and "Customize...". The page is drawn
 * here, in pieces of menukit.h; the menu opens it and does what is chosen (settings_look.inc) */
#pragma once
#include "settings.h"

enum { LOOK_PIXEL, LOOK_HEROES, LOOK_HD, LOOK_CUSTOM, LOOK_BUTTONS };
typedef struct { int focus, touch, hint; const char *pack; } lookpage_t;  /* focus: LOOK_*; touch: no hand; hint: "You can change this any time .."; pack: the art set in the pictures */
void lookpage_draw(void *page);       /* mk_page_t.draw with a lookpage_t */
int lookpage_at(float x, float y);    /* the LOOK_* at a page point, -1 = none */

int look_now(const settings_t *s);          /* the look that is set; LOOK_CUSTOM = the player's own mix */
const char *look_pack(const settings_t *s); /* the art set the pixel kinds show; when they differ, the usual one */
void look_set(settings_t *s, int look);     /* LOOK_PIXEL, LOOK_HEROES: Pixel Mode on, each kind in look_pack or in HD. LOOK_HD: Pixel Mode off, the kinds stay as they are */
