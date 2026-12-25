/* The light randomizer's generator (docs/decomp/RANDOMIZER-LIGHT-SPEC.md on the decomp branch): reads the player's own game files, shuffles
 * chests, shops, spells and prices from a seed and gives the bytes to change. Plain C, no engine, nothing written. Reference: rando_light_ref.py
 * next to the spec; the lists must stay the same for every run code ever given out. Tests: tools/win/rando-test.c (made-up files, no game data),
 * tools/smoke/rando-pack.sh (the player's pack). A list holds game data: never write it to a file or a log. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "fourjob.h"

/* what stays where it is although it could move (spec 9; the owner may change these: the vectors change with them) */
#define RANDO_KEEP_COUNTED 1        /* memories, fangs and Mog coins: the items scripts count */
#define RANDO_KEEP_MONSTER_BOXES 1

typedef struct {
    uint8_t *(*read)(void *u, const char *name, size_t *len);  /* a whole file of the pack, malloc'd; NULL = not there (ffobb_read) */
    void *u;
} rando_files;

typedef struct {
    const char *file;    /* lives as long as the world */
    uint32_t off;        /* in the file */
    uint32_t was, now;   /* values, stored big-endian in len bytes */
    uint8_t len;         /* 1, 2 or 4 */
} rando_patch;
typedef struct { rando_patch *p; int n; } rando_list;

typedef struct rando_world rando_world;

/* NULL = refused, *why = one sentence for the player. Only the data both supported versions share is accepted (a digest over everything the
 * generator reads), so a damaged or changed pack cannot start a run that differs from the others with the same code */
rando_world *rando_load(const rando_files *f, const char **why);
void rando_free(rando_world *w);

/* s: fj_shuffle()'s result. Sorted by file name and offset, nothing overlaps. 0 ok, -1 = no memory (l empty) */
int rando_build(const rando_world *w, const fj_settings_t *s, rando_list *l);
/* "Order of the jobs": now[id] = the job that the story gives where it normally gives job id (id itself where nothing moves) */
void rando_order(uint64_t seed, uint8_t now[19]);
/* the rules that keep every run finishable, checked on the finished list, independent of how it was made: nothing changes but what may change; a chapter
 * keeps all its chest contents and goods (shops on Wild: a thing moves one chapter at most, on its side); counted and story items, consumables in shops, groups with a battle script stay; every id is a real one; every job
 * keeps its own command, slots and costs; with "Easier start" nothing much stronger before the first jobs. s: as for rando_build. NULL = fine, else what is wrong. The program calls it at every start of a run */
const char *rando_wrong(const rando_world *w, const fj_settings_t *s, const rando_list *l);
void rando_list_free(rando_list *l);
uint64_t rando_digest(const rando_list *l);  /* the reference's digest(): for tests and for comparing two players' lists */
