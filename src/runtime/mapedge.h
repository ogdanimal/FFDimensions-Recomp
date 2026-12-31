/* Map edges outdoors (owner v0.1.5, ORCH 12-14; docs/decomp/B62-MAP-EDGES.md option B). With widescreen or the field zoom the view
 * shows more than the original 640x384 and the camera is not clamped to the map, so the cells past the edge show the map's outside
 * chip, black on most outdoor maps (the prologue forest). FieldClass::GetUpdateChipIDOfPosition(layer, col, row) (1.2.0 0x3be308,
 * 1.1.3 0x0a9bec; called only by DrawMapChips, not by collision or scripts) gets the cell clamped to the map on those maps, so the edge
 * tiles repeat outward. Only while DrawMapField draws a wider / zoomed pass (both engines set g_mapedge_pass there), only on the
 * outdoor tilesets B judged from the chip sheets whose outside chip is black or empty, only layers that scroll with the map (rate 16;
 * wrapping axes never arrive out of range: DrawMapChips wraps them first). Which maps and sides: mapedge_map_ok / mapedge_kept_sides
 * (B62 / B64 / B65). Shared by both engines. */
#pragma once
#include <stdint.h>

/* B65 (ORCH 12-14, owner shot 3: scenario 0 map 200's cliffs striped): the cliff sets 5, 9 and 40 are off the list; the castle-wall maps
 * 0-400 / 0-450 / 14-1411 and the desert town 0-1400 keep the game's outside, 0-100 keeps its bottom side, 0-2600 its top (the ship's
 * mast repeated upward). B64 / B65 rendered every black-edged map with this rule. */
static inline int mapedge_outdoor(int set, int chip) {
    static const int k_sets[] = {2, 10, 13, 15, 24, 26, 50, 58, 74};
    int in = 0;
    for (unsigned i = 0; i < sizeof k_sets / sizeof k_sets[0]; i++) in |= k_sets[i] == set;
    return in && (chip == 0 || (set == 2 && chip == 0x67) || (set == 50 && chip == 0x101));
}
static inline int mapedge_excluded(int scenario, int map) {
    return (scenario == 0 && (map == 400 || map == 450 || map == 1400)) || (scenario == 14 && map == 1411);
}
enum { ME_LEFT = 1, ME_RIGHT = 2, ME_TOP = 4, ME_BOTTOM = 8 };
static inline int mapedge_kept_sides(int scenario, int map) {  /* sides that keep the game's outside on a map that extends the others */
    if (scenario == 0 && map == 100) return ME_BOTTOM;
    if (scenario == 0 && map == 2600) return ME_TOP;
    return 0;
}
/* B65 B (owner shot 1, black wedges beside the field's 3D view): on a narrow 3D-view map the wedges are the map's own side edges (the
 * tile range already reaches the screen sides; the outside chip is 0). W judged B's renders: 0-101 (the owner's map) and its twin 3-10
 * carry on cleanly; 4-2 (the sea), 4-101, 4-103, 12-12, 14-1, 14-2, 14-3 stripe or band; 8-1 has black edges anyway. */
static inline int mapedge_3d_ok(int scenario, int map) { return (scenario == 0 && map == 101) || (scenario == 3 && map == 10); }
/* the map extends its edges: no wrapping layer (a sky or sea that scrolls forever: the airship deck 1500 smeared its railing into the
 * sky); in the 3D view only the listed maps with an empty outside chip (the far picture is their sky); else an outdoor tileset with a
 * black / empty outside chip, no far picture (DrawFar, FieldClass+0xdaf8 / 1.1.3 +0xbe0c), not excluded */
static inline int mapedge_map_ok(int view3d, int far, int wrap, int set, int chip, int scenario, int map) {
    if (wrap) return 0;
    if (view3d) return chip == 0 && mapedge_3d_ok(scenario, map);
    return !far && mapedge_outdoor(set, chip) && !mapedge_excluded(scenario, map);
}
/* owner 12-14 (main 0b365e6, the prologue forest): the game parks event actors outside the map (a second Sol at the top-left), where
 * the original only showed black. On a map whose edges are extended, an actor whose map position (FieldClass::DrawChara: x = record
 * +0x34 + +0x54, y = +0x58, 32 per cell; same offsets in 1.1.3) is outside the map is not drawn (nor its shadow). */
static inline int mapedge_actor_outside(int x, int y, int w, int h, int kept) {  /* kept: sides as the game (B65): an actor there stays */
    return (x < 0 && !(kept & ME_LEFT)) || (y < 0 && !(kept & ME_TOP)) || (x >= w * 32 && !(kept & ME_RIGHT)) || (y >= h * 32 && !(kept & ME_BOTTOM));
}
/* B67 (owner 12-14, the "second Sol" on map 100 in New Game): a scene can land the player (character record 0) on a cell and point the
 * camera at another character (look index != 0), leaving the player where the original 640x384 view never reached. In a wider / zoomed
 * view the player is not drawn while the camera follows someone else and the player is more than half the original view (+ half a cell)
 * from the look character (pixel x / y at record +0x54 / +0x58, both engines); with the camera back on the player nothing changes. */
static inline int mapedge_player_parked(int look, int px, int py, int lx, int ly) {
    int dx = px - lx, dy = py - ly;
    return look != 0 && (dx > 336 || dx < -336 || dy > 208 || dy < -208);
}
/* one axis: a cell past the edge takes the cell of the edge block of p cells that continues the pattern (p 1 = the edge cell repeated:
 * single trees came out as identical vertical slices; the tilesets' fills repeat every 2 cells) */
static inline int mapedge_axis(int v, int n, int p) {
    if (p > n) p = n;
    if (v < 0) return ((v % p) + p) % p;
    if (v >= n) return n - p + (v - n) % p;
    return v;
}
#define MAPEDGE_PERIOD 2
/* owner 12-19 (BACKLOG, option a): the slot game (map 9901) wraps in x, so on a wide view the next copy of its payout row showed a stray
 * "x1" in the left margin. In the wide map pass only, its layers do not wrap (the x-wrap flags are cleared and put back after) and every
 * column past the left / right edge repeats the map's last two columns (period 2), as the outdoor edges */
static inline int mapedge_nowrap_map(int map) { return map == 9901; }
static inline void mapedge_repeat(int w, int layer, int *col, int *row) {
    /* the rows: the machine is drawn in layer 1, rows 9 .. 22 of 28, the rest of the map is empty: black bands above and below in a view
     * taller than the original (Pixel-perfect at 1080p: 124 / 91 px). Above it the plain wall goes on (row 9), below it the gold of row 21
     * (row 22 fades to black; the original view ends above it) */
    if (*row < 9) *row = layer == 1 ? 9 : 0;
    else if (*row > 21) *row = layer == 1 ? 21 : 0;
    /* owner 12-19: the left edge's first columns hold a lever slot; both margins take the right edge's plain gold pair, the left one in
     * the game's own wrap order (..., w - 2, w - 1 | 0) */
    if (w >= MAPEDGE_PERIOD && *col < 0) *col = w - MAPEDGE_PERIOD + ((*col % MAPEDGE_PERIOD) + MAPEDGE_PERIOD) % MAPEDGE_PERIOD;
    else if (w > 0) *col = mapedge_axis(*col, w, MAPEDGE_PERIOD);
}
/* the end credits (chapter 14, one map a page): a picture, over it a layer with one plain tile that covers the half where the text stands. In the original view one sees nothing
 * else; past it that layer repeats, so a wide view showed the picture again beside the text and holes in the plain area. In the wide pass that layer doesn't repeat (its x flag is
 * cleared as for the slot game): on the text's side every cell is the plain one, on the picture's side it is empty. Picture and text stay as they are.
 * edge: the plain area's last column (text at the left) or its first one (text at the right)
 * end: five pictures stop before a wide view does, cut off straight against black. From this column on their lowest layer goes on with its last `per` columns, below row `top`
 * with the last one alone: the land behind 1421 with its whole width, as the game does it itself in 1436 (below row `low` that
 * row's wood alone: 1421 has empty tiles there that nobody was meant to see); the mountains, then the wood of 1433. per 0: the dark that the game
 * draws around these rooms. 1420's sky repeats by itself, but with three empty columns: only its 33 good ones */
typedef struct { uint16_t map; uint8_t layer, right, edge, end, per, top, low; } mapedge_page_t;
static inline const mapedge_page_t *mapedge_credits(int scen, int map) {
    static const mapedge_page_t page[] = {
        {1411, 2, 1, 22}, {1412, 2, 0, 15}, {1413, 2, 1, 16}, {1420, 3, 1, 23, 33, 33, 0, 0}, {1421, 2, 0, 7, 30, 30, 0, 16}, {1422, 2, 1, 16}, {1423, 2, 0, 8}, {1424, 2, 1, 19},
        {1425, 2, 0, 10}, {1426, 2, 1, 20}, {1427, 2, 1, 14}, {1428, 2, 0, 3, 19, 0, 0}, {1430, 2, 1, 17}, {1431, 2, 0, 5, 23, 0, 0}, {1432, 2, 1, 14}, {1433, 2, 0, 6, 25, 6, 6},
        {1434, 2, 1, 33}, {1435, 2, 0, 13}, {1436, 2, 1, 18}, {1437, 2, 0, 14}, {1438, 2, 1, 18}, {1439, 2, 0, 13}, {1440, 2, 1, 31}, {1441, 2, 0, 5, 23, 0, 0}};
    for (int i = 0; scen == 14 && i < (int)(sizeof page / sizeof *page); i++) if (page[i].map == map) return &page[i];
    return 0;
}
static inline int mapedge_page_end(const mapedge_page_t *p, int layer, int *col, int *row) {  /* 1 = moved */
    const int per = p->top && *row >= p->top ? 1 : p->per;
    if (layer || !p->end || (*col >= 0 && *col < p->end) || (*col < 0 && !p->right)) return 0;
    if (p->right) { *col = (*col % p->end + p->end) % p->end; return 1; }
    *col = per ? p->end - per + (*col - p->end) % per : *col + 256;  /* (past the map: the game's own tile for there) */
    if (p->low && *row > p->low) *row = p->low;
    return 1;
}
static inline void mapedge_cover(const mapedge_page_t *p, int *col, int *row) {  /* that layer's cell -> the one of the map that is drawn there */
    if (p->right ? *col >= p->edge : *col <= p->edge) { *col = p->edge; *row = 1; }
    else if (!p->right) { *col = p->edge + 1; *row = 1; }  /* beside the plain area the layer is empty, all rows */
    else if (*col < 0) { *col = 0; *row = 1; }             /* ... and in its first column; between the two it may have a few tiles of the picture */
}
/* the names in the middle of the plain half (owner 12-29), in views wider than the original's 640: every page's camera puts the picture's edge 16 units of the map beside the
 * view's middle, and the game sets the page's texts around 160 (left) or 480 (right). All of a page's texts move by this one amount, so lines and columns stay as they are to each
 * other. vw = the canvas's width, zw = the map's width in the view (more than vw when zoomed out), inset = what a notch takes at the side */
static inline int mapedge_credits_dx(const mapedge_page_t *p, int vw, float zw, int inset) {
    if (!p || vw <= 640 || zw <= 0) return 0;
    const float d = (16.0f * (float)vw / zw + (float)vw * 0.5f - (float)inset) * 0.5f - 160.0f;
    return (int)(p->right ? d + 0.5f : -(d + 0.5f));
}
/* finding 27 (owner, airship deck 1-1100: propellers floating in the sky, none on the starboard side): an actor on a layer that wraps
 * (the deck's sky) is placed by FieldClass::DrawChara at ((x - layer scroll + period) mod period) - view offset, where the layer scroll is
 * the view's left edge. The original view (offset 320) is narrower than the period, so that window holds every visible actor; a wider
 * view (offset > period / 2) wraps the actors on its right half to the far left. The caller moves the layer scroll by +shift and the
 * view offset by -shift around the call (the sum, so the position mod period, is unchanged): the copy nearest the view's centre. */
static inline int mapedge_wrap_shift(int offset, int period) { return period > 0 && 2 * offset > period ? offset - period / 2 : 0; }
/* the great ship, 0-2603, seen from its lowest stairs: its steering wheel stands on the sky's layer, so a wide view showed it a second time, a map's height further down. at =
 * position - layer scroll (0 = the view's first dot). 1 = what would be drawn is such a copy and lies outside the original view (band = half of it and a bit; there the game
 * decides). Only for maps that do not go round themselves (some layer does not) */
static inline int mapedge_wrap_copy(int at, int offset, int period, int band) {
    const int s = mapedge_wrap_shift(offset, period), rel = period > 0 ? (at - s + period) % period + s - offset : 0;
    return period > 0 && rel != at - offset && (rel < -band || rel > band);
}
/* on a map that extends its edges (mapedge_map_ok): rate = the layer record's scroll rate (16 = scrolls with the map), kept = the sides
 * that stay as the game draws them. Returns 1 when col / row were moved; a cell still outside the map keeps the game's outside chip. */
static inline int mapedge_clamp(int rate, int w, int h, int kept, int *col, int *row) {
    if (rate != 16 || w <= 0 || h <= 0 || (*col >= 0 && *col < w && *row >= 0 && *row < h)) return 0;
    if (!((*col < 0 && (kept & ME_LEFT)) || (*col >= w && (kept & ME_RIGHT))))
        *col = mapedge_axis(*col, w, MAPEDGE_PERIOD);  /* 2: seamless forest fills (12-14 shots: 1 striped, 4 no better on cliffs) */
    if (!((*row < 0 && (kept & ME_TOP)) || (*row >= h && (kept & ME_BOTTOM))))
        *row = mapedge_axis(*row, h, MAPEDGE_PERIOD);
    return 1;
}
