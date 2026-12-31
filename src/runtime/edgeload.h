/* Wide-view map edges from the game's own tiles (owner 12-14, findings 25 / 26; docs/decomp/B80-EDGE-FILL.md): the edgefill tables
 * (edgefill.c, B82) built once per launch on a background thread from the user's own main.obb, and the per-cell answer both engines'
 * GetUpdateChipIDOfPosition hooks use. Until the tables are ready (or if the build fails) the hooks keep the B65 behaviour. */
#pragma once
#include <stdint.h>

extern void (*edge_first)(const char *obb);  /* on that thread, before the tables: sheetahead_open */
void edge_start(const char *obb_path);  /* once, after the engine knows its obb; TEST FFD_NO_EDGEFILL=1: never built */
const char *edge_obb(void);             /* that archive (jobart.c) */
void edge_obb_hint(const char *obb_path);  /* before any engine runs (the first run's look page, lookpic.c): edge_obb() only; edge_start still comes and decides */

/* a cell outside the map (col / row in cells) on layer `layer` (the layer record index), map W x H cells, set0 / set1 = the tile sets of
 * the map's two chip sheets (-1 = none). B83 (every edge; replaces the B65 clamp): 1 = draw *cell (slot << 8 | index; 0 = empty),
 * 3 = draw what the game draws outside (no clamp), 0 = no tables yet (the caller keeps the B65 rule). Not for 3D-view maps. */
int edge_cell(int scen, int map, int layer, int w, int h, int col, int row, int set0, int set1, uint32_t *cell);
int edge_kept(int scen, int map, int side);  /* past this side (EF_L ..) the game's own outside is the right one, by choice (edgefill.c, k_fallback) */

/* the user's main.obb, read by name (pix2010.c): a malloc'd file, NULL if absent; the handle from ffobb_open */
#include <stddef.h>
void *ffobb_open(const char *path);
int ffobb_whole(const char *path);  /* it opens and is not cut off */
uint8_t *ffobb_read(void *h, const char *name, size_t *len);
int ffobb_find(void *h, const char *name, int64_t *at, size_t *len);  /* where the file starts in the archive (its bytes are stored scrambled there); 0 = found */
void *ffobb_list(const char *path);  /* only its list of files, for ffobb_find on any thread: the archive itself is closed again */
void ffobb_close(void *h);
