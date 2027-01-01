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
int mapnow_quiet(void);             /* 1 = the party can walk: on a map, no menu, shop, message, saving, battle, script or scene (as IsMovePlayerActive 0x3d0444 / 0xb5f58) */
int mapnow_script(void);            /* 1 = a script or a scene runs (a talk is one), also behind a menu it opened */
int mapnow_get(mapnow_t *o);       /* 1 = the party stands on a map and nothing else runs: no menu, shop, message, saving, battle, script or scene */
int mapnow_where(int *scen, int *map);  /* only which map, at any time, in a battle too: 0 = none yet */
/* the battle that is coming. The game knows all of it when its script line has run (FieldClass::ScriptEncount), more than a second before it loads the first of it */
typedef struct {
    int scen, map, song;           /* song: as bgm names it, -1 = none of its own */
    int bg[2];                     /* btlbg<0>_<1> */
    int nhero, hero[8][2];         /* fldchr<0>_<1> */
    int nmon, mon[8][2];           /* mon<0>_<1>, from 0x200 on fldchr<0 - 0x200>_<1> */
} mapnow_battle_t;
static inline void mapnow_model(const uint8_t *m, int by_job, int out[2]) {  /* a hero in battle: m = their data (MEMBER_STATUS), by_job = the job's figure at their level, 0 = none */
    const int at = m[0xb0] ? 0xb2 : 0xb6;  /* turned into something else for a while; their own */
    const int own = (int16_t)(m[at] | m[at + 1] << 8);
    out[0] = !m[0xb0] && by_job ? by_job : own;
    out[1] = m[0xb0] ? m[0xb4] : by_job ? m[0xbb] : m[0xb8];
}
int mapnow_battle(mapnow_battle_t *o);  /* 0 = none, 1 = coming, the map still shows (o may be NULL; what cannot be told is left out), 2 = the scene is no longer the map's */
int mapnow_lang(void);             /* the game's column of texts: 0 ja, 1 en, 2 fr, 3 zh-Hans, 4 zh-Hant, 5 ko (Spanish: 1, with langpack_active); -1 = no game yet */
int mapnow_hero(int *picture, int *colour);  /* the figure the party walks as now, job and frog included: fldchr<picture>_<colour>; 0 = not known */
int mapnow_flag(void *u, int type, int bank, int id);  /* md_flag of mapdata.h */
const char *mapnow_name(int id);  /* a map's name (md_map name) in the game's language, "" = none */
const char *mapnow_text(int entry);  /* a text of the running chapter (md_map shop) in the game's language, "" = none. The game's own memory: use it at once */
int mapnow_seen(int event, int *x, int *y);  /* (the cell it stands on, too) 1 = the figure or thing of that event stands on the map and is shown, 0 = hidden (by its condition or by a script), -1 = there is none */
int mapnow_there(int event);       /* the game's own answer whether this event of the current map is there now: 1, 0; -1 = no such event */
