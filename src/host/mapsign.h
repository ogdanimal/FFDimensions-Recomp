/* The signs on the map page: chests and the wooden door as the game draws them, the party's leader as they look now, the stairs sign, the numbers of the houses. Each is a
 * ready picture with a dark edge, made once for a size. From the player's own game files and in the look the people on the field have now (pixpack.c); kept in memory only. */
#pragma once
#include "overlay.h"

enum { MS_STAIRS, MS_DOOR, MS_CLOSED, MS_OPEN, MS_ARROW, MS_HERO, MS_KINDS };
void mapsign_begin(int picture, int colour);  /* the page opens; the leader's picture (mapnow_hero), < 0 = not known. The pictures are read when they are first asked for */
void mapsign_free(void);
int mapsign_there(int kind);                  /* 1 = there is a picture (always for the stairs and the arrow) */
const ov_canvas *mapsign_pic(int kind, int dot);  /* `dot` screen dots for one of the pixel art's; NULL = no picture */
const ov_canvas *mapsign_number(int n, int dot);  /* 1 .. 999 in a small box */
void mapsign_put(ov_canvas *c, const ov_canvas *pic, int x, int y);  /* onto a solid picture, its upper left corner at x, y (may lie outside) */
void mapsign_put_up(ov_canvas *c, const ov_canvas *pic, int x, int y, int up);  /* up: upside down */
