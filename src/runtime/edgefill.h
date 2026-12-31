/* edgefill (B82): what to draw past the edges of the game's maps, derived at run time from the user's own game data. A port of
 * tools/datafiles/edgefill.py; the algorithm is written out as numbered steps in docs/decomp/B80-EDGE-FILL.md section 3. The
 * neighbour counts need every map and sheet, so the module reads the data files itself through a callback. No globals: build once
 * (on any thread), then the lookups only read. */
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct {
    /* a whole file by name ("mpkh0.dat", "mpk0_1.dat", "mc9_0.dat"), malloc'd; NULL if absent; the module calls free() on it */
    uint8_t *(*read)(void *u, const char *name, size_t *len);
    void *u;
} ef_files;

/* outdoor_sets: tile sets whose maps complete walls and structures too (step 13) and get fill lines (B83); sky_rule: skip backdrop
 * maps (step 7) */
typedef struct {
    const uint8_t *outdoor_sets;
    int n_outdoor;
    int sky_rule;
} ef_config;

typedef struct ef_tables ef_tables;

ef_tables *ef_build(const ef_files *fs, const ef_config *cfg);  /* all scenarios; NULL on failure (no maps, bad data, no memory) */
void ef_free(ef_tables *t);

#define EF_EMPTY 0xffffu  /* a key is set << 8 | index; EF_EMPTY = empty cell */
enum { EF_L, EF_R, EF_T, EF_B };
#define EF_GAME 0xfffeu   /* ef_cell: draw what the game draws outside (ground: its outside chip; upper layers: nothing) */
/* chain flags: the object repeats; no whole example (flip the tile); a trunk or shadow baked into the edge tile */
enum { EF_REPEATS = 1, EF_MIRROR = 2, EF_BASE = 4 };

typedef struct {
    uint8_t n, flags;
    uint8_t period;   /* EF_REPEATS: past n, cycle the last `period` entries of [edge tile, key[0..n-1]] */
    uint16_t key[4];  /* tiles to draw outward from the edge cell, nearest first, same layer */
} ef_chain;

/* the edge cell at pos (y for L / R, x for T / B) of a layer (the map's layer record index); NULL = nothing to complete */
const ef_chain *ef_object(const ef_tables *t, int scen, int map, int layer, int side, int pos);

typedef struct {
    uint8_t n, period;  /* fill outward; past n keep repeating the last `period` cells; n 0 = nothing */
    uint8_t caps;       /* B88: the first `caps` cells end a structure (its cap); a corner does not spread them sideways */
    uint8_t trees;      /* B89: the line finishes the trees its edge cuts; a corner repeats a pair of such lines, never one alone */
    uint8_t side;       /* B90: a left / right line of whole trees; a corner does not run it on up / down */
    uint16_t key[8];
} ef_fill;

/* the seamless fill of one edge line (row for L / R, column for T / B) of a scrolling layer of an outdoor map; NULL = no line (indoor,
 * backdrop, wrapping or non-scrolling); n 0 = as the game */
const ef_fill *ef_line(const ef_tables *t, int scen, int map, int layer, int side, int line);

/* What to draw at a cell outside a w x h map (col / row in cells) on that layer: a key, EF_EMPTY (nothing) or EF_GAME. THE call
 * for drawing: it applies ef_cell on a side and handles the corners (a building's row is finished there, not smeared). */
uint16_t ef_outside(const ef_tables *t, int scen, int map, int layer, int w, int h, int col, int row);

/* What to draw k >= 1 cells past `side` on that line of that layer: a key, EF_EMPTY (nothing) or EF_GAME. This is the whole rule
 * combining ef_object and ef_line. */
uint16_t ef_cell(const ef_tables *t, int scen, int map, int layer, int side, int line, int k);

/* B90: key is a set-13 tree / forest tile or a lake tile (set 14 under 0x80): the left / right fill of a line whose edge cell or fill
 * holds one belongs to tree_sides / lake_sides (the band closure leaves such lines alone) */
int ef_tree_or_water(uint16_t key);

int ef_kept(const ef_tables *t, int scen, int map);  /* the sides (1 << EF_L ..) that keep the game's own outside, our choice */
int ef_backdrop(const ef_tables *t, int scen, int map);  /* step 7: only the game's own outside goes past this map's edges */

/* TEST: the three tsvs of edgefill.py, byte for byte, into dir; 0 = ok */
int ef_dump_tsv(const ef_tables *t, const char *dir);
