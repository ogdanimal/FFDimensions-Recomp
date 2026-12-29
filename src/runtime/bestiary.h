/* The bestiary, for its page and for the notice after a battle. Every monster of the player's own game files that a player can meet, and which of them this
 * player has met. No list of the game's in here: names, values, pictures and places are read when the page opens. docs/decomp/BESTIARY-DATA.md on the decomp branch.
 * Main thread only, between two steps of the game. One source for both versions.
 *
 * A monster that was not met gives nothing away: bst_get fills only its number, the functions for its picture, ground and places give nothing. */
#pragma once
#include <stdint.h>

/* All of it may be called at any time, on the title too, with no save loaded. Names and texts stay good until bst_change() gives another number or bst_close */
int bst_open(void);            /* 1 = the book is there, 0 = the game's files cannot be read (then: 0 entries). The others open it by themselves; this one is for saying so */
void bst_close(void);          /* the page is left: gives the memory back. The list of what was met stays */
unsigned bst_change(void);     /* another number whenever something of the below may be different: a monster met, a place visited, a reset, the language, the art */
int bst_count(void);           /* entries; e below is 0 .. count - 1, the same order in every language */
int bst_met(void);             /* how many of them were met */

/* bits of kind, and of weak / half / none / absorb, as the game has them */
enum { BST_DRAGON = 1, BST_MACHINE = 2, BST_DEMON = 4, BST_PLANT = 8, BST_CONSTRUCT = 16, BST_BEAST = 32, BST_HUMAN = 64, BST_UNDEAD = 128 };
enum { BST_FIRE = 1, BST_ICE = 2, BST_LIGHTNING = 4, BST_DARK = 8, BST_LIGHT = 16, BST_WIND = 32, BST_EARTH = 64, BST_WATER = 128 };
const char *bst_kind(int bit);     /* 0 .. 7: "Dragon", .. */
const char *bst_element(int bit);  /* 0 .. 7: "Fire", .. */

typedef struct {
    int number;                /* what the list shows, e + 1. The only thing there is when met == 0: then the rest is unknown ("???"), not "none" */
    uint8_t met, beaten;
    uint8_t fresh;             /* met, and its entry was not looked at yet (bst_looked) */
    uint8_t boss;
    const char *name;          /* in the game's language; up to 17 letters, 13 in Japanese */
    int level, hp, exp, gil, ap;        /* the record's own numbers: up to 2, 8, 6, 4, 3 digits. No difficulty or reward rate in them */
    int attack, defense, magic_defense, evade;   /* up to 3 digits */
    uint8_t kind, weak, half, none, absorb;      /* any number of bits at once, 0 = nothing */
    int ndrop;                                   /* 0 .. 2 */
    struct { const char *item; int percent; } drop[2];   /* percent: of all battles won against it, at least 1 */
    const char *steal;         /* NULL = nothing to steal */
    int nknown, nhidden;       /* places: where the party has been, and how many more there are ("???") */
    int form, nform;           /* some bosses have the same name several times with other numbers: this is number form (1 ..) of nform; 1 of 1 for nearly all */
} bst_entry;
void bst_get(int e, bst_entry *o);          /* of several forms: the one met last */
void bst_looked(int e);                     /* the player has it open: no longer fresh */

/* a place the party has been, k = 0 .. nknown - 1, in the order of the story: "Northern Cave 2F". There can be up to about 20 */
const char *bst_place(int e, int k);

/* The picture: RGBA, malloc'd (free it), 16 .. 270 dots a side, cut to what is drawn, its feet at the bottom edge. NULL = not met, or there is none in this art */
enum { BST_HD, BST_PIXEL };                 /* the game's own; the imported pixel art */
uint8_t *bst_picture(int e, int art, int *w, int *h);
int bst_both(int e);                        /* 1 = there are two pictures and they differ: only then a key to swap them */
int bst_art(void);                          /* the one the player's settings show in a battle: BST_HD or BST_PIXEL */
/* The battle ground of its first known place: RGBA, malloc'd. NULL = no place known, or no such picture */
uint8_t *bst_ground(int e, int art, int *w, int *h);

/* The notice: the monsters that were new in the battle just over, once: the next call gives 0 (as nearly every call: ask every frame if you like). Up to max
 * entries into e, in the order they stood there; returned: how many there are in all. Nothing comes while the battle still runs */
int bst_news(int *e, int max);
const char *bst_name(int e);   /* the name alone, NULL when not met */

/* The list belongs to the player, not to a save: one for all normal saves and both versions, and one of its own for every Rift run. Loading an older save takes
 * nothing away. For the row in the settings */
int bst_in_run(void);          /* 1 = a Rift run is on, and the list in use is this run's; 0 = the one for all saves. For the words of the question */
int bst_reset(void);           /* empties the list in use (bst_met() says before how many are lost). The old file stays beside it as one backup. 1 = done, 0 = it could not be written: nothing changed */
