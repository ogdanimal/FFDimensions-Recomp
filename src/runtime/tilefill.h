/* Empty tiles in the game's map sheets that its maps use as if they held a picture (black cells in the ground; 227 cells on 16 maps, and 15 on
 * 2:1401 where another layer shows through instead). The empty square of the sheet gets a copy of another tile of the same sheet: the piece the
 * game's own maps have in the same place. Map data, events and walking stay as they are. The jump spots get the game's own
 * sign for them. Tile numbers only, no game data. Always on (owner 12-24).
 * Two empty tiles of the cave sheets are no case for this: other maps lay them over ground on purpose. Their eight black cells are filled in the map itself
 * (tilehole.h), and FFD_NO_TILE_FILL=1 leaves those as the original too */
#pragma once
#include <stdint.h>
int tilefill_on(void);
/* name: the sheet's file name (mcN_P, with or without .dat); 16 x 16 tiles. px: w x h pixels of bpp bytes (4 = RGBA, 1 = numbers into pal,
 * 256 x RGBA). Only a tile without a single visible pixel is filled, from one that is not empty. Returns the number of tiles filled */
int tilefill_sheet(const char *name, uint8_t *px, int w, int h, int bpp, const uint8_t *pal);
