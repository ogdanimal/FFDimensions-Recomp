/* How often the player has beaten each monster, and what they marked by hand, for the bestiary: bestiary-count.bin beside bestiary.bin (which stays as it was: 0.9.5
 * would take anything new in it as damage). By the game's own numbers of its monsters; one list for all saves, one of its own for every Rift. Loading an older save
 * takes nothing away: only the end of a battle adds, and a lost one adds nothing. Both engines; the game's thread only */
#pragma once
#include "bstseen.h"
enum { BC_MOST = 9999 };
int bc_count(int rec);                   /* 0 .. BC_MOST: since this list began. 0 also for one that 0.9.5 saw beaten */
void bc_add(int rec, int n);
int bc_marked(int rec);                  /* marked by hand as defeated */
void bc_mark(int rec, int on);
unsigned bc_change(void);                /* another number after every change */
void bc_commit(void);                    /* written now, on a thread of its own, if there is something new */
/* Reset and Undo: what is put aside lies in the same file, so that one write does both: a count can neither be lost nor come twice */
int bc_any(void);                        /* 1 = there is something to put aside */
int bc_aside(void);                      /* 1 = something was put aside */
int bc_reset(void);                      /* puts all of it aside, to what lies there already. 1 = done, 0 = not written, nothing changed */
int bc_undo(void);                       /* brings it back, added to what has come since; then nothing is aside any more. 1 / 0 as above */

/* ---- the end of a battle: which monsters count */
enum { BC_WON = 0x100, BC_LOST = 0x200, BC_FLED = 0x400 };  /* the battle's own word (1.2.0 BattleClass+0x7dec, 1.1.3 +0x7394); none of them: a script of the story has ended it */
enum { BC_KINDS = 48 };                  /* different monsters in one battle, more than there can be */
typedef struct {
    int rec;                             /* its number */
    int fell;                            /* so many fell and were paid for */
    int hp, full;                        /* as it stood last (of several: one of them) */
    int entry, boss;                     /* its entry in the bestiary (-1: none), and whether that is a boss */
    int add;                             /* the answer: so many are added to its count */
} bc_row;
int bc_battle(bc_row *r, int n, unsigned result, int formation);  /* fills add; how many in all */
