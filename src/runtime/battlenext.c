/* The battle that is coming (M 12-29, goal 2: smoother play). One source for both versions; the game's side is mapnow_battle.
 *
 * Every battle, random or by a script, is one line of a script (FieldClass::ScriptEncount). From then on the game knows the background, the monsters and the song, and
 * shows its transition: 72 pictures, 128 before a boss (at 60 a second). Only then it loads all of it, in one picture: 48 to 53 ms on the Retroid Pocket Nova, of these
 * 15 to 16 for unpacking. Here its pictures go to the threads that unpack a map's (sheetahead.c). The game loads them in the same step and the same order as ever. */
#include "battlenext.h"
#include "mapnow.h"
#include "sheetahead.h"

void battlenext_tick(void) {
    static int was;
    const int now = mapnow_battle(0), begins = now == 1 && !was;  /* (after the battle the map's scene is back before it has left this mode: nothing begins then) */
    was = now;
    if (now == 1) sheetahead_battle_comes();
    if (!begins) return;
    mapnow_battle_t b;
    if (mapnow_battle(&b) != 1) return;
    sheetahead_sheet s[1 + 8 + 8];
    int n = 0;
    s[n++] = (sheetahead_sheet){"btlbg", b.bg[0], b.bg[1]};  /* the largest by far: first */
    for (int i = 0; i < b.nhero; i++) s[n++] = (sheetahead_sheet){"fldchr", b.hero[i][0], b.hero[i][1]};
    for (int i = 0; i < b.nmon; i++) s[n++] = b.mon[i][0] < 0x200 ? (sheetahead_sheet){"mon", b.mon[i][0], b.mon[i][1]} : (sheetahead_sheet){"fldchr", b.mon[i][0] - 0x200, b.mon[i][1]};
    sheetahead_battle(b.scen, b.map, s, n);
}
