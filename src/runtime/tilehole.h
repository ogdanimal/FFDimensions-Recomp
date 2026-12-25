/* Cave holes (owner 12-24, "Fill"). Two tiles of the cave sheets (sets 7 and 32) are empty: the maps put them on the layer above the ground where nothing
 * stands over it, always above the rock 34 (tile 46) or the ground 18 / 1 (tile 111). In eight cells of five maps (0:3001, 2:1402, 4:2020, 5:2000, 6:2008) one of
 * them is the lowest thing in the cell instead, so nothing is drawn there: a black square in the rock above a cave's entrance. There the cell gets the tile
 * that lies under it everywhere else. Per cell of the map in memory, never in the sheet: the 22 cells where they lie over other ground stay as they are, in
 * whatever art is shown. Map files, events and walking are not touched. Tile numbers only, no game data. Plain C: tools/win/tilehole-test.c */
#pragma once
#include <stdint.h>

static inline int tilehole_set(int set) { return set == 7 || set == 32; }
static inline unsigned tilehole_fill(int set, unsigned tile) { return !tilehole_set(set) ? 0 : tile == 46 ? 34 : tile == 111 ? 1 : 0; }  /* 0 = not one of them */
/* A map: n layers, the lowest first, each w * h cells of two bytes (low first: tile, then the sheet's slot; 0 = nothing), NULL = a layer that is not there.
 * set: the sheets of slot 0 and 1. Returns the number of cells filled */
static inline int tilehole_map(int w, int h, int n, uint8_t *const *cells, const int set[2]) {
    int filled = 0;
    if (w < 1 || h < 1 || n < 1 || (!tilehole_set(set[0]) && !tilehole_set(set[1]))) return 0;
    for (long i = 0; i < (long)w * h; i++)
        for (int l = 0; l < n; l++) {
            uint8_t *const c = cells[l] ? cells[l] + 2 * i : 0;
            if (!c || !(c[0] | c[1])) continue;  /* nothing here: the next layer up */
            const unsigned to = c[1] < 2 ? tilehole_fill(set[c[1]], c[0]) : 0;
            if (to) { c[0] = (uint8_t)to; filled++; }
            break;  /* (only the lowest thing drawn) */
        }
    return filled;
}
