/* Which maps the party has been on, for the map page: the game keeps no such list. It is kept beside the saves in a file of our own, mapseen.bin; the game's
 * save is never touched. Both engines (saves_rt.c, v113/hooks113.c). The game's thread only */
#pragma once
#include <stddef.h>
#include <stdint.h>
void mapseen_new(void);                             /* the game's data is emptied (the title, New Game) */
void mapseen_loaded(const uint8_t *save);           /* it is filled from this save (GetGameData; at least MAPSEEN_SAVE bytes) */
unsigned mapseen_loads(void);                       /* how many saves were loaded since the start */
void mapseen_saved(const void *save, size_t n, int by_map);  /* the game hands over this save for writing: a slot, a Quick Save or (by_map) the one it makes on every map */
void mapseen_tick(void);                            /* once a frame: is the party on a map it has not been on? Is there something to write? */
int mapseen_was(int chapter, int map);
enum { MAPSEEN_SAVE = 0x3b5c };                     /* what every kind of save begins with: a slot's bytes */
