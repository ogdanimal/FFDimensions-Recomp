/* Places for the map page: which maps belong together, their floors and areas, and what the party can get to now. Pure logic on the maps of a chapter (mapdata.h).
 * No list of the game's places: it follows from the map numbers, the English names' floors ("B3F") and the ways between the maps.
 * - A place = the maps of a hundred; its halves (00-49, 50-99) are two places when their names have nothing in common; in chapter 11 every name is its own.
 * - An area = one map, together with its copies for other times of the story (the same name and size, most tiles alike).
 * - A row of the list = a floor, or a name where there are no floors.
 * - Known = the party has been there. Not known, but in the list: the party can walk there from where it stands, by ways that are switched on now. Everything else
 *   (rooms for scenes, what the story has closed) is not in the list, so no "???" stays for ever. */
#pragma once
#include "mapdata.h"

typedef struct { int map, ncopy, copy[8]; uint8_t known; } mp_area;      /* map: the copy to show: the party's, else one it can get to, else one it has seen */
typedef struct { int first, n, order; uint16_t name; uint8_t known, floor; } mp_row;  /* its areas; name: of the first (md_map name); floor: the name ends in one (mp_part) */
typedef struct { mp_area *area; int narea; mp_row *row; int nrow; int area_here, row_here; } mp_place;

/* the English names of the maps, from the player's own system_message.dat (section 10) */
typedef struct { uint8_t *file; int n; const char **name; } mp_names;
int mp_names_read(mp_names *o, md_read read, void *u);  /* 1 = there */
void mp_names_free(mp_names *o);
int mp_floor(const char *english, int *base);           /* "Cave B3F": -3 and *base = the bytes before it; the top floor 1000; no floor: 0 and the whole name, or what is before ':'.
                                                         * "B3F" alone (1.1.3): *base = 0 */

/* all maps of the chapter, the one the party is on, seen(u, map), the flags. 1 = ok; free with mp_free */
int mp_build(mp_place *o, const md_map *all, int n, int here, const mp_names *names, int (*seen)(void *u, int map), md_flag set, void *u);
void mp_free(mp_place *o);
/* the floor's own part of a name in any of the game's languages: "B3F", "SS3"; the whole name where the English one has none */
const char *mp_part(const char *name, int has_floor);
