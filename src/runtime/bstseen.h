/* What the player has met, for the bestiary: one list for all saves, in bestiary.bin beside them (a Rift run has a save folder of its own, so a list of its own).
 * By the game's own numbers of its monsters. Loading an older save takes nothing away. The game's save is never touched. Both engines; the game's thread only */
#pragma once
#include <stdint.h>
enum { BS_MET = 1, BS_BEATEN = 2, BS_LOOKED = 4, BS_RECS = 1024 };
int bs_note(int rec, int bits);          /* adds them; 1 = met for the first time */
int bs_bits(int rec);
uint32_t bs_when(int rec);               /* a running number: the higher, the later it was met last. 0 = never */
void bs_visit(int scen, int map);        /* a map the player has been on, in any save */
int bs_visited(int scen, int map);
unsigned bs_change(void);                /* another number after every change */
void bs_commit(void);                    /* written now, on a thread of its own, if there is something new */
int bs_reset(void);                      /* empty; the old list goes to what lies in bestiary-old.bin already. 1 = done, 0 = not written, nothing changed */
int bs_undo(void);                       /* what lies there joins the list in use (it stays there: a second time changes nothing). 1 / 0 as above */
int bs_aside(void);                      /* 1 = there is something in it that the list in use hasn't. Reads the file: ask once when a page opens, not for every picture */
