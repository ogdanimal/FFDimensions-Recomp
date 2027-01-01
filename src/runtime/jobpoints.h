/* Job points (the owner, 12-30 / 12-31): move spent ones, add extra ones, levels without points, what the story gives. Plain C, no engine, no
 * files, no allocation: shared by both engines and the pages. The game's own places, how they work and why the rules are these: docs/decomp/JOBPOINTS.md on the decomp branch
 * (1.2.0 / 1.1.3: MenuClass::JobFunc 0x3fcc5c / 0xd6738, GameClass::AddJp 0x3e7024 / 0xc6588, AddAp 0x3e6a8c / 0xc61fc, SetJobStatus 0x3e0f90 /
 * 0xc2508, InitGameData 0x3dfd3c / 0xc1674). Test: tools/win/jobpoints-test.c. */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define JP_JOBS 20     /* job ids 0 .. 19; 2 .. 18 can be raised */
#define JP_FIRST 2
#define JP_LAST 18
#define JP_TOP 20      /* the game's tables end there */
#define JP_MOST 255    /* one byte in the save */
#define JP_FREE 3      /* the level a new game lets every job reach */

/* what a hero has, as the save keeps it (MEMBER_STATUS + 0xc0, + 0xc4, + 0xd8, + 0xec) */
typedef struct {
    int points;              /* to spend */
    uint8_t level[JP_JOBS];
    uint8_t reach[JP_JOBS];  /* how high the job can go. A new game writes the same number for all twenty; job 0 is never raised or shown, so its entry
                              * keeps how many levels were free, for this hero in this save */
    uint16_t ap[JP_JOBS];    /* on the way to the next level */
} jp_hero;

/* one visit of the page: a copy, nothing is written before Done */
typedef struct {
    jp_hero was;             /* when it was opened: levels and AP come back with the points */
    jp_hero now;
    uint32_t jobs;           /* bit = job: the ones the page shows */
    uint8_t top[JP_JOBS];    /* 20, or a run's own */
    int all;                 /* points can be taken back below the level the job has */
    int costs;               /* 1 = a step uses a point; 0 = free: any level from 0 to 20, and points stay as they are, up and down */
} jp_edit;

enum { JP_OK, JP_NO_POINTS, JP_AT_TOP, JP_AT_BOTTOM, JP_REACHED, JP_FULL };  /* why a step isn't done: JP_REACHED = the job has that level and `all` is off,
                                                                               * JP_FULL = 255 points */
int jp_free(const jp_hero *h);               /* the levels that were free */
int jp_open_points(const jp_hero *h, int job);  /* for levels the job hasn't reached yet */
void jp_open(jp_edit *e, const jp_hero *h, uint32_t jobs, const uint8_t *top, int all, int costs);  /* top NULL = 20 for all */
int jp_right(jp_edit *e, int job);           /* one level higher; JP_OK or why not */
int jp_left(jp_edit *e, int job);
int jp_take_job(jp_edit *e, int job);        /* the levels it took back: all, or with `all` off those it hasn't reached; each gives its point back if steps cost one */
int jp_take_all(jp_edit *e);                 /* the same from every job, also from one the page doesn't show */
int jp_drops(const jp_edit *e, int job);     /* it will lose levels at Done: the page says so first */
int jp_set_free(jp_edit *e, int n);          /* every job: n free levels, the points it paid on top; what doesn't fit comes back. JP_OK / JP_FULL (nothing done) */
int jp_extra(jp_edit *e, int n);             /* more (or, below 0, fewer) points to spend; what it really was */
void jp_undo(jp_edit *e);
int jp_changed(const jp_edit *e);
int jp_job_changed(const jp_edit *e, int job);

/* what the story gives */
enum { JP_STORY_STANDARD, JP_STORY_NONE, JP_STORY_HALF, JP_STORY_2X, JP_STORY_3X, JP_STORY_4X, JP_STORY_6X, JP_STORY_8X, JP_STORY_12X, JP_STORY_16X,
       JP_STORY_SHUFFLED, JP_STORY_RANDOM, JP_STORY_COUNT };
#define JP_GIFTS 24        /* a side's gifts, at most (the game: 15) */
#define JP_PORTION 12      /* Shuffled: the most a gift can hold */
typedef struct { int n; uint8_t amount[JP_GIFTS]; } jp_gifts;  /* one side's, in the story's order, from the player's own files (jobgifts.c) */
/* what a gift of `amount` becomes. gift = its place in g, -1 = none of them (a Mog Coin, a scene the list leaves out). Always the same for the same
 * seed: loading again changes nothing. The results are a part of the run code: never change them without a new FJ_FORM */
int jp_story(int mode, uint64_t seed, int side, const jp_gifts *g, int gift, int amount);
