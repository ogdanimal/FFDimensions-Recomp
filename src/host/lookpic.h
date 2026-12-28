/* Pictures of the game in a chosen look, for the pages that let the player choose one (menukit.h mk_picture draws them). Made on the player's device from
 * their own game files and pixel art while such a page is open, kept in memory only. Both versions of the game. Main thread. */
#pragma once
#include <stdint.h>
#include "../runtime/pixpack.h"  /* PXS_* */

enum {
    LP_LOOK_PIXEL, LP_LOOK_HEROES, LP_LOOK_HD,  /* the same piece of a town: all pixel art / pixel people in the HD town / all HD (src has no meaning) */
    /* one row of Customize Pixel Mode: that art as src says, the rest of the picture as the game shows it now */
    LP_TOWN,      /* maps: a piece of a town and one of a cave next to each other */
    LP_PEOPLE,    /* a town with a hero: the characters */
    LP_MONSTERS, LP_BATTLE, LP_MAGIC, LP_NUMBERS,  /* a battle: the monsters, the background, a fire spell, damage and the turn arrow */
    LP_TITLES,    /* a chapter's title card, in the game's language */
    LP_ICONS,     /* the menu's small pictures: weapons, armour, elements */
    /* the examples of Settings > Interface (settings_examples.inc), as the game shows its art now (src has no meaning) */
    LP_TALK,      /* the first town with Diana on the path */
    LP_WORLD,     /* a piece of the world map with Sol, flat from above */
    LP_MINIMAP,   /* the land around that place, a pixel per map cell */
    LP_HERO, LP_HERO_LAST = LP_HERO + 2,  /* Sol, Diana, Glaive: the small figure alone, see-through around it */
    LP_KINDS
};
typedef struct {
    const uint8_t *px;  /* w x h RGBA, no see-through parts; good until the next lookpic_step. NULL = not there */
    int w, h, wait;     /* wait: it is being made, ask again in the next frame (px is then the one shown before it, if there is one); 0 without px: it cannot be made from these files */
    unsigned gen;       /* another number = another picture */
} lookpic_t;
/* src: PXS_*, id: the art set ("" = the first), as for pixpack_source; w x h: real pixels */
lookpic_t lookpic_get(int kind, int src, const char *id, int w, int h);
/* after each frame of a page that asks for pictures (mk_page does it): one small piece of the work (one sheet read, or some rows of a picture). 1 = a picture is ready now */
int lookpic_step(void);
void lookpic_free(void);  /* the pictures go (settings_ui_close) */
