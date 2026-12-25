/* What a run of Dimensional Rifts counts for its picture ("Your run"): battles won, Game Overs, and the moment it was finished. Plain C on a struct, no files:
 * tools/win/runcount-test.c. Its lines in run.txt (runfile.c writes and reads them, datadir_runs.inc says when):
 *   won=, over=          battles won, Game Overs. No won= line: nothing was ever counted in this run (0.9.0 and older)
 *   since=<version>      only then: the first version that counted, the numbers are "at least"
 *   finished=YYYY-MM-DD HH:MM, finished_play=<seconds>, finished_party=<job>:<level>,.. (the eight heroes by number, 0:0 = not there)
 * With the end of the story everything stands still: a save made after it plays on in the final part, but the picture is about the run. */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define RC_MOST 9999999
#define RC_HEROES 8
#define RC_JOBS 18
typedef struct {
    int counted;                                /* 0 = no won= line yet */
    int won, over;
    char since[16];                             /* "" = from the first battle on */
    char day[20];                               /* finished; "" = not yet */
    int play;                                   /* seconds, then */
    uint8_t job[RC_HEROES], level[RC_HEROES];   /* then; job 0 = not there */
} run_count_t;

int rc_line(const char *key, const char *value, run_count_t *c);  /* one key=value of run.txt: 1 = it is one of these (a bad value is left out) */
int rc_text(const run_count_t *c, char *t, size_t n);             /* the lines; their length */
/* The rest returns 1 = something changed, write it down. */
int rc_open(run_count_t *c, const char *version, int played);     /* the run is opened to be played; played = it has a save already */
int rc_battle(run_count_t *c, unsigned result, int next);         /* the end of a battle (rewards.h battle_ended) */
int rc_finish(run_count_t *c, const char *day, int play, const uint8_t job[RC_HEROES], const uint8_t level[RC_HEROES]);
/* Two windows on one run: mine takes what the file says where that is more: battles won, Game Overs; a finish that the file has and mine has not; that
 * the run counts at all, with its since= */
int rc_merge(run_count_t *mine, const run_count_t *file);
/* The end of the story: the flag's change from 0 to 1 while a save is being played. now: -1 = none is, else the flag. 1, once = now. A save made after the
 * end has the flag from its first moment on */
int rc_ending(int *was, int now);
int rc_stamp_ok(const char *s);                                   /* YYYY-MM-DD HH:MM */
void rc_number(int v, int least, char *o, size_t n);              /* 1206 -> "1,206"; least: "1,206+" */
void rc_day(const char *stamp, char *o, size_t n);                /* "2027-01-17 21:40" -> "17 Jan 2027": the same for every reader */
void rc_time(int seconds, char *o, size_t n);                     /* "47h 05m", "12m" */
