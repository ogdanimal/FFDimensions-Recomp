/* What the story gives, read once from the player's own event files: job points (the script line 0x73: 1.2.0 0x3d46e0, 1.1.3 inside MoveScript, 0xb90e0 and
 * 0xb9834) and the skills a hero gets at the start or from a scene (lines 0x0d and 0x0e, chara_set.dat). So no list of the game's stands in this source, and
 * both versions are right by themselves. No engine, no globals: any thread. docs/decomp/JOBPOINTS.md 19 to 24 on the decomp branch. Test: tools/win/jobgifts-test.c */
#pragma once
#include "jobpoints.h"

typedef uint8_t *(*jg_read)(void *u, const char *name, size_t *len);  /* a whole file of the archive, malloc'd, NULL = absent (ffobb_read) */
#define JG_PLACES 64
#define JG_SKILLS 256
#define JG_CHAPTERS 10  /* the story up to the final part's start: the scenarios where the points are given */
enum { JG_ABILITY = 1, JG_SPELL = 2 };  /* as the job table names its rewards */

typedef struct {
    jp_gifts side[2];       /* the heroes 0 .. 3, 4 .. 7 */
    int nplace;
    struct { uint16_t scen, map; uint8_t side, gift; } place[JG_PLACES];  /* a scene may stand on several maps: all of them are the one gift */
    int nskill;
    struct { uint8_t hero, kind; uint16_t id; } skill[JG_SKILLS];  /* not from a job level: "Forget abilities" never takes these */
} jg_story;

/* 0 = read; -1 = files missing or damaged (*o is empty: every gift keeps its amount) */
int jg_load(jg_read read, void *u, jg_story *o);
int jg_even(const jg_story *o);  /* both sides have as many gifts and the same total: the list can be right. Else Half and Shuffled leave the amounts alone */
int jg_gift(const jg_story *o, int scen, int map, int hero);  /* the gift's place in side[hero / 4], -1 = none of the list */
int jg_keeps(const jg_story *o, int hero, int kind, int id);
