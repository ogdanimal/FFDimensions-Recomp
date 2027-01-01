/* The rules the game is played with: everything that changes the game itself (not picture, sound or controls). In a Dimensional Job Fiesta run they come from the
 * run's code and nowhere else, from Start until the run is left; else they are the player's settings. docs/decomp/ALLJOBS-SPEC-B162.md 2 on the
 * decomp branch. Both engines have their own copy of this file and of the lock (fourjob.c). */
#pragma once
#include "fourjob.h"

typedef struct {
    int exp, gil, ap, encounters;  /* percent, 0 = off */
    int drops, steals;             /* percent, 100 = the original (lootrate.h) */
    int battle_speed;              /* percent, 100 .. 400 */
    int difficulty;                /* 0 easy, 1 normal, 2 hard */
    int follow;                    /* 1 = the enemies follow the party's level (rewards.h) */
    int level_cap;                 /* 99, 150, 255 */
    int always_run, invincible;
    int refill, add_gil;           /* the two cheats may be used */
    int job_story;                 /* the story's job points: JP_STORY_*, and what they are drawn from (jobwork.h) */
    uint64_t job_seed;
    int job_free;                  /* a new game's free levels */
    int job_costs, job_all, job_forget;  /* raising a job uses a point; points for levels it has can be taken back; it then loses the abilities */
    int job_move, job_extra;       /* the page may be used; extra points may be added */
    const uint8_t *job_top;        /* a run's top level of each job, by its id; NULL = 20 */
    int any_job;                   /* the other side's jobs too (anyjob.h) */
    int save_anywhere;             /* a normal save without a save point (savelimit.h); never in a run: it has its own rules for saving */
} game_rules_t;

const game_rules_t *game_rules(void);
int game_rules_locked(void);       /* 1 = a run is played: the rules are fixed */
/* hands the rules to the engine hooks. settings_apply_enhancements does it; a host that knows its run only after that calls it again (1.1.3) */
void game_rules_apply(void);
/* a run's rules in words, only what is not standard: "EXP 2x, Hard, .." or "standard." */
void game_rules_text(const fj_settings_t *s, char *o, size_t n);
