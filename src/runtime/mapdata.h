/* What the map page needs to know of a town or dungeon, read from the player's own game files: size, tiles, name, chests, hidden finds, exits. No engine, no
 * globals: any thread, before the game runs, one source for both versions (their maps are the same byte for byte). docs/decomp/MAP-PAGE.md on the decomp branch.
 * THE RULE of this reader: what a chest holds, and whether a monster sits in it, is never read. So nothing the page shows can give it away. */
#pragma once
#include <stddef.h>
#include <stdint.h>

/* a whole file of the archive by name, malloc'd, NULL = absent (ffobb_read of edgeload.h fits) */
typedef uint8_t *(*md_read)(void *u, const char *name, size_t *len);

/* when an event is there: all of these flags have the value `want`. other = it also asks for something else (a variable, an item, a member, a timer), which
 * only the running game can answer. Flag types: 1, 3 and 5 are saved (3 = the chests, by chapter), 0 and 2 belong to the map the party is on */
typedef struct { uint8_t n, other; struct { uint8_t type, want; uint16_t id; } f[2]; } md_when;

enum { MD_FIND, MD_BOX };
/* moved: a chest waits at hx, hy, out of sight, and the map's start script puts it at x, y (12 maps). one: its flag, or that of another chest at the same moved spot:
 * the script shows one of them, so they are one chest */
typedef struct { uint8_t kind, x, y, hides, moved, hx, hy; uint16_t event, flag, one; md_when when; } md_chest;  /* hides: a script of the map hides or shows it (lava, a scene): whether it is seen, only
                                                                                    * the running game knows (mapnow_seen); on another map: no mark until it is opened. flag: of type 3, set = opened. Its own "not opened yet" is not in `when`.
 * Exits have no such thing: every one the game has switched on is in plain view (all 193 under an upper layer looked at, 12-28) */
/* plain: a way the player can see as one (it gets a mark). 0 = a scene that ends on another map, a person who takes the party along, a chain or a lever that shows
 * what it opens: the party can get there by it, but it is no exit */
typedef struct { uint8_t x, y, w, h, plain, world; uint16_t event, to; md_when when; } md_exit;     /* to: the map it leads to (same chapter), MD_BACK = where the party came from, or as the story has it */
/* world: it leads to a world map (below 100), maybe only once a scene is over: then `to` is the scene's map, the first one its script names */
#define MD_BACK 0xffff
typedef struct { uint16_t flag, old; uint8_t group; } md_copy;                        /* chapters 11 and 12: `flag` also counts as set when the old chapter's flag is */

typedef struct {
    int scen, id, w, h, name;      /* name: system_message section 10, 0 = none */
    int view3d;
    int set[2], pal[2];            /* the two tile sheets, set -1 = none */
    uint16_t outside;              /* the tile the game draws past the map's end (as in a cell of layer 0) */
    int nlayers;
    struct { uint8_t index, round; uint16_t *cell; } layer[8];  /* w * h: sheet (0, 1) << 8 | tile; tile 0 = empty but on layer 0. round: past its end the game begins it again: 1 sideways, 2 up and down */
    md_chest *chest; int nchest;
    md_exit *exit; int nexit;
    md_copy *copy; int ncopy;
    uint16_t shop[4]; uint8_t nshop, inn;  /* its shops' titles: entries of the chapter's texts (mapnow_text), each once, at most four; an inn */
} md_map;

/* the maps lo..hi of a chapter, in the file's order, malloc'd; *n = how many. NULL = none or damaged files. A place = the hundred a map is in */
md_map *md_load(md_read read, void *u, int scen, int lo, int hi, int *n);
void md_free(md_map *m, int n);

/* Is a flag set? Asked of the caller: type as above; bank = the chapters' group of flags it is in (each has its own types 1 and 3), -1 = the running chapter's */
typedef int (*md_flag)(void *u, int type, int bank, int id);
int md_opened(const md_map *m, const md_chest *c, md_flag set, void *u);
/* is the event there now? here: the party is on that map. 1 yes, 0 no, -1 only the game can tell (here), or nobody (another map: treat it as no) */
int md_there(const md_when *w, int here, md_flag set, void *u);
