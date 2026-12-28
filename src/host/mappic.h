/* The picture of a whole town or dungeon map for the map page: any cut-out of it at any number of dots a tile, from the player's own game files, in the look
 * the field has now (mapdata.h reads the map). Kept in memory only. Main thread. */
#pragma once
#include <stdint.h>
#include "../runtime/mapdata.h"

/* begins with a map (it must stay until the next one). src PXS_*, id = the art set, as for pixpack_example. The same map in the same look: nothing is read again */
void mappic_begin(const md_map *m, int src, const char *id);
int mappic_step(void);  /* once a frame: reads one sheet. 1 = all are there, 2 = it cannot be made from these files, 0 = go on */
/* the number of dots a tile with cw x ch cells inside w x h: as many as fit; pixel art in whole steps of its own dots (16, 32 ...) where that is nearly as large */
int mappic_fit(int cw, int ch, int w, int h);
/* into w x h RGBA pixels, all of them solid: t dots a tile, (ox, oy) = the map's dot at the top left (may be outside of it). live: the layers' tiles as the running
 * game has them, in the order of m->layer, NULL = as in the files (whole, or one layer) */
void mappic_draw(uint8_t *out, int w, int h, int t, int ox, int oy, const uint16_t *const *live);
int mappic_dark(void);  /* 1 = the map's empty ground looks like what the picture has past the map's end (black, as in caves and houses) */
void mappic_free(void);
