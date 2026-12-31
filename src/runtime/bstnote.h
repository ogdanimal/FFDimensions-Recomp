/* The battle tells the bestiary who stands there (rewards.c, v113/rewards113.c; the list: bstseen.h). The game's thread */
#pragma once
enum { BST_BEGINS, BST_GOES_ON };  /* all rows are there, nothing has happened yet; a step of it */
/* rec: its number; hidden: it began as a hidden row (it stands there without HP, a script may show it later: the boss's second form); drawn: it can be seen now; hp of full */
void bst_saw(int rec, int hidden, int drawn, int hp, int full);
void bst_beaten(int rec);     /* one of them has fallen and is paid for. It is only noted: the end of the battle says whether it counts */
void bst_tick(void);          /* once a step (settings_map.inc): looks again while a battle runs, for what a script shows and takes away between two hits */
int rt_battle_look(void);     /* the enemies that stand there now; 0 = no battle is on. rewards.c, v113/rewards113.c */
void bst_battle(int moment);  /* after the bst_saw of that moment */
void bst_ended(unsigned result, int formation);  /* the end, after a last bst_saw of all: the battle's own word for how (bstcount.h BC_WON ..) and which fight of the game's it was. Counts, then writes */
