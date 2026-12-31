/* Places for the map page: which maps belong together, their floors and areas, and what the party can get to now. Pure logic on the maps of a chapter (mapdata.h).
 * No list of the game's places: it follows from the map numbers, the English names' floors ("B3F") and the ways between the maps.
 * - A place = the maps of a hundred; its halves (00-49, 50-99) are two places when their names have nothing in common; in chapter 11 every name is its own.
 * - An area = one map, together with its copies for other times of the story (the same name and size, most tiles alike).
 * - A row of the list = a floor, or a name where there are no floors.
 * - Numbers: where a row has several areas, each has one, the same at any time of the story (every area and every door counts, also what is not in the list). A town (a
 *   place with an inn, or a row where most doors lead into houses; not a castle, where most rooms lie behind others): the area outside has none, its houses 1, 2, 3 by their doors on that map, from the top, then from the left; a room behind a house has
 *   the house's number and is its room 2. Anything else: 1, 2, 3 by the maps' own numbers.
 * - Known = the party has been there. Not known, but in the list: the party can walk there from where it stands, by ways that are switched on now. Everything else
 *   (rooms for scenes, what the story has closed) is not in the list, so no "???" stays for ever. */
#pragma once
#include "mapdata.h"

enum { MP_AREAS, MP_TOWN, MP_INDOORS };  /* MP_INDOORS: numbered as a town, but under a roof (a casino, a ship, a cave: no way to the world, few houses), or (one area of a town) no door: not "outside", no "houses" */
/* map: the copy to show: the party's, else one it can get to, else one it has seen. town: MP_*. num: 0 = none (the only area of its row, or a town's outside).
 * room: 0, or 2, 3 .. = a room behind that house. house: it is a room in a house (by its ground's tiles), not a cave, a hall, a ship */
typedef struct { int map, ncopy, copy[8]; uint8_t known, town, num, room, house; } mp_area;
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
/* the number for the sign of a way on map `from`: that of the area it leads to, if it is in the same row; 0 = none (outdoors, the world, another floor, a room of the same house) */
int mp_number(const mp_place *o, int from, const md_exit *e);
int mp_house(const mp_place *o, int from, const md_exit *e);  /* is that way a house's door, not stairs or a passage? (a hut that is a part of its own in the list has no number, but a door) */
/* the name of p->area[area] for the bar: "Outside", "Inn", "Weaponsmith / Armorer", "House #4" (nothing in it with a name), "House #4: ???" (not entered yet), "Inn, room 2" (a room without a shop has the
 * house's name), "Armor #2" (two of one name in the town), "Area 2"; "" = the only area of its row. all = the chapter's maps; text = a text of the chapter in the game's language (mapnow_text).
 * mp_short: "House #7", "Area 2" */
void mp_label(char *o, size_t n, const mp_place *p, int area, const md_map *all, int nall, const char *(*text)(int entry));
void mp_short(char *o, size_t n, const mp_area *a);
/* a label that is wider than `room`, made shorter in place: "Inn / Sund...", but its room stays, so that two rooms of a house stay apart: "Inn / Su..., room 2", "#3, room 2" */
void mp_cut(char *o, size_t n, float (*wide)(const char *), float room);
/* the floor's own part of a name in any of the game's languages: "B3F", "SS3"; the whole name where the English one has none */
const char *mp_part(const char *name, int has_floor);
