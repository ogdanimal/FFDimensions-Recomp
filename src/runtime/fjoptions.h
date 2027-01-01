/* Dimensional Job Fiesta's run options as a list: names, values, help lines, and which option switches another one off (docs/decomp/ALLJOBS-SPEC-B162.md 4 on
 * the decomp branch). Plain C, for the setup pages, the run's summary and the unit test. The settings themselves: fourjob.h. */
#pragma once
#include "fourjob.h"

enum { FO_DRAW, FO_CROSS, FO_NJOBS, FO_SET, FO_DUP, FO_SHARED, FO_LATE, FO_REVEAL, FO_JOBLESS, FO_RULE, FO_FORBIDDEN, FO_LAST, FO_SHARE,
       FO_TOPS, FO_STORY, FO_MOVEJP, FO_EXTRAJP,
       FO_PRESET, FO_CHESTS, FO_COLLECT, FO_BOXES, FO_SHOPS, FO_SPELLS, FO_PRICES, FO_ORDER, FO_ABILITIES, FO_GROWTH, FO_GEAR, FO_FOES, FO_EASYSTART, FO_BOSSES, FO_DROPS, FO_STEALS,
       FO_EXP, FO_GIL, FO_AP, FO_DROPRATE, FO_STEALRATE, FO_ENCOUNTERS, FO_SPEED, FO_DIFFICULTY, FO_FOLLOW, FO_LEVELCAP, FO_RUN, FO_INVINCIBLE, FO_REFILL, FO_ADDGIL,
       FO_SAVES, FO_SAVESPER, FO_QUICKSAVE, FO_CHAPSAVE, FO_RESTORE, FO_GAMEOVER, FO_COUNT };
enum { FOP_JOBS, FOP_POINTS, FOP_RANDOM, FOP_RULES, FOP_SAVING, FOP_COUNT };  /* the pages */
typedef int (*fo_plays_fn)(const fj_settings_t *s);            /* 1 = this version plays such a run (datadir_run_plays) */

int fo_page(int o);                                            /* FOP_* */
const char *fo_name(int o);
int fo_picks(const fj_settings_t *s, int o);  /* 1 = the row opens the page to pick the jobs (own choice) */
const char *fo_value(const fj_settings_t *s, int o);           /* as the run plays it: of fj_normal(s) */
const char *fo_help(const fj_settings_t *s, int o);            /* one line: what it does at the value shown, also when it is greyed */
const char *fo_more(int o);                                    /* "More info": lines ("\n" between them), the last one "Example: .." */
const char *fo_grey(const fj_settings_t *s, int o);            /* NULL = can be changed, else why not */
const char *fo_note(const fj_settings_t *s, int o);            /* a second line for a row that can be changed: why a value is left out. NULL = none */
int fo_shown(int o, fo_plays_fn plays);                        /* 1 = this version has more than the standard for it */
int fo_step(fj_settings_t *s, int o, int d, fo_plays_fn plays);  /* the next value (d < 0: the one before) that this version plays and no other option
                                                                * switches off; 1 = changed. d +-1: a press. While the direction is held: +-2 the same, but
                                                                * a number stops at its ends; +-5 a number moves in fives */
int fo_number(int o);                                          /* 1 = the values are Normal, None / Off and 1 to 99 */
void fo_text(const fj_settings_t *s, char *o, size_t n);       /* the job options that are not standard: "5 jobs, magic jobs only, .."; "" = none */
void fo_save_text(const fj_settings_t *s, char *o, size_t n);  /* the limits on saving: "3 saves for each chapter, .."; "" = none */
void fo_shuffle_text(const fj_settings_t *s, char *o, size_t n);  /* what the run shuffles: "Balanced preset", "chests, prices (wild), .."; "" = nothing */
int fo_no_healer(const fj_settings_t *s);                      /* 1 = a side draws neither White Mage nor Red Mage */
