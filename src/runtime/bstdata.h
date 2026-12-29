/* The monsters for the bestiary, read from the player's own game files: names, numbers, and on which maps they can be met. No engine, no globals: any thread, one
 * source for both versions (their files are the same byte for byte). docs/decomp/BESTIARY-DATA.md on the decomp branch; the page's side: bestiary.h */
#pragma once
#include "mapdata.h"

enum { BD_LANGS = 6, BD_BYTES = 64 };  /* ja, en, fr, zh-Hans, zh-Hant, ko */
/* a map where it can be met. bg: the battle ground's file, btlbg<bg[0]>_<bg[1]>.dat. fight: 1 = a script starts it, 0 = random battles */
typedef struct { uint16_t map, name; uint8_t scen, fight, bg[2]; } bd_site;  /* name: of the map, system_message section 10; 0 = none */
/* one line of the list: all records with the same Japanese and the same English name. Its records and maps: book.of[rec ..], book.site[site ..] */
typedef struct { int rec, nrec, site, nsite; } bd_entry;
typedef struct {
    int nrec; const uint8_t *rec;      /* all records of the game, BD_BYTES each (bd_num) */
    const char **name;                 /* record * BD_LANGS + language */
    int nentry; bd_entry *entry;       /* only what a player can meet, by the first chapter it is in, then by record */
    uint16_t *of; bd_site *site;       /* the maps by chapter and map, each once */
    int16_t *entry_of;                 /* record -> entry, -1 = in no line of the list */
    uint8_t *msg; size_t nmsg;         /* system_message.dat, the names are in it */
} bd_book;
int bd_read(bd_book *o, md_read read, void *u);  /* 1 = ok, else nothing is kept: files missing or damaged */
void bd_free(bd_book *o);

/* the record's numbers (BESTIARY-DATA.md 2) */
enum { BD_LEVEL = 0, BD_HP = 2, BD_EXP = 6, BD_GIL = 10, BD_AP = 14, BD_ATTACK = 15, BD_DEFENSE = 18, BD_EVADE = 19, BD_MDEFENSE = 20, BD_FLAGS = 27, BD_KIND = 28, BD_WEAK = 29, BD_HALF = 30,
       BD_NONE = 31, BD_ABSORB = 32, BD_CHANCE = 46, BD_DROP1 = 47, BD_DROP2 = 50, BD_STEAL = 53, BD_PICTURE = 56, BD_COLOUR = 58, BD_PERSON = 59 };
uint32_t bd_num(const bd_book *o, int rec, int at, int bytes);
int bd_boss(const bd_book *o, int rec);  /* 1 = a boss, by the game's own data */
