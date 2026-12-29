/* The map the party is on, asked of the running game, for the map page: which one, where the hero stands, its tiles as scripts have changed them, the flags.
 * Reads only. 1.2.0: mapnow.c, 1.1.3: v113/mapnow113.c. Main thread, between two steps of the game. */
#pragma once
#include <stdint.h>

typedef struct {
    int scen, map, w, h;
    int x, y;                      /* the hero's cell */
    int view3d;                    /* the view from above at an angle (the world maps) */
    const uint16_t *layer[8];      /* w * h tiles by the layer's number in the map file (md_map layer[].index), NULL = absent */
} mapnow_t;
int mapnow_get(mapnow_t *o);       /* 1 = the party stands on a map and nothing else runs: no menu, shop, message, saving, battle, script or scene */
int mapnow_where(int *scen, int *map);  /* only which map, at any time, in a battle too: 0 = none yet */
int mapnow_lang(void);             /* the game's column of texts: 0 ja, 1 en, 2 fr, 3 zh-Hans, 4 zh-Hant, 5 ko (Spanish: 1, with langpack_active); -1 = no game yet */
int mapnow_flag(void *u, int type, int bank, int id);  /* md_flag of mapdata.h */
const char *mapnow_name(int id);  /* a map's name (md_map name) in the game's language, "" = none */
int mapnow_seen(int event, int *x, int *y);  /* (the cell it stands on, too) 1 = the figure or thing of that event stands on the map and is shown, 0 = hidden (by its condition or by a script), -1 = there is none */
int mapnow_there(int event);       /* the game's own answer whether this event of the current map is there now: 1, 0; -1 = no such event */
