/* Dimensional Job Fiesta (docs/decomp/FIESTA-SPEC-B151.md on the decomp branch): the draw, the run code, the on-screen check and the job mask. Plain C,
 * no engine, no files, no allocation: shared by both engines and the settings menu. The reference is fiesta_ref.py next to the spec; the results
 * must stay the same for every run code ever given out: a change to the draw needs a new FJ_FORM. Test: tools/win/fourjob-test.c. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "jobpoints.h"

#define FJ_FORM 3           /* of the run code. 2 was a test form; never 7: the code would start like "FFD" */
#define FJ_FORM_TOPS 4      /* the same and, behind all parts, the player's own top level of each job (tops 2): 16 characters more */
#define FJ_MAX 6            /* jobs per side, at most */
#define FJ_CODE_CHARS 60    /* at most, without "FFD" and the dashes: 12, 8 more for each of the four parts, 16 for own top levels */
#define FJ_CODE_OLD 44      /* the most a version before job points can read: a longer one is "not a valid code" there, not "needs a newer version" */
#define FJ_CODE_SIZE 80     /* "FFD-" + them in groups of four + 0 */
#define FJ_CHECK_SIZE 7     /* six characters + 0 */
/* the job sets: bit 0 = job id 2 .. bit 16 = job id 18; no other pool is valid */
#define FJ_ALL_JOBS 0x1ffffu
#define FJ_CLASSIC 0x5fu    /* Warrior, Monk, Thief, White, Black, Red Mage */
#define FJ_MAGIC 0x18a78u   /* the four mages, Bard, Memorist, Seer, Magus */
#define FJ_NO_MAGIC 0x7587u /* the others */

enum { FJ_LIGHT, FJ_DARK, FJ_SHARED };                         /* sides; FJ_SHARED only as the stream of a shared draw */
enum { FJ_REVEAL_CHAPTERS, FJ_REVEAL_START };                  /* reveal */
enum { FJ_DRAW, FJ_ANY_JOB, FJ_OWN_CHOICE };                      /* nodraw. Own choice: jobs = what the player picked (any bits), for everyone the game
                                                                * allows it, as the story gives them. njobs 0 with a draw = everyone stays Jobless */
enum { FJ_LAST_ALL, FJ_LAST_CHOOSE, FJ_LAST_RANDOM };           /* last: the jobs once the sides have joined: all, five the player chooses, five the
                                                                * code picks; split 1 = then too, each side takes only its own draw's */
enum { FJ_RULE_ALL_USED, FJ_RULE_ANY, FJ_RULE_FIXED, FJ_RULE_NEWEST };  /* rule */

enum { FJ_TOPS_STANDARD, FJ_TOPS_SHUFFLED, FJ_TOPS_OWN };       /* tops: 20 for all; drawn from the seed; the player's (top[]) */

/* the run code's fields (docs/decomp/ALLJOBS-SPEC-B162.md 5 on the decomp branch): X(bits, name, standard, highest value), in the code's order. A part
 * is only in the code when something in it is not standard. The standard is a part of the form: never change it without a new FJ_FORM.
 * exp, gil, ap: steps of rewardrate.h (0 = off, 2 = 1x, 8 = 4x, since 0.9.8 up to 14 = 16x); encounters: halves (up to 8 = 4x); speed 0..6 = 1x..4x in halves; difficulty 0 easy, 1 normal, 2 hard; levelcap 99, 150,
 * 255; follow: the enemies follow the party's level (rewards.h). Job points (jobpoints.h): tops FJ_TOPS_*, how high each job can go; story JP_STORY_*, what the
 * story gives; movejp 1 = spent points can be moved; extrajp 1 = extra ones can be added.
 * stealrate (in the jobs' part: the rules' is full) 0 .. 12 = 1x .. 4x by 0.25x (lootrate.h); the
 * drop rate the same, in two pieces, where bits were free: fj_droprate */
#define FJ_JOB_FIELDS(X) \
    X(3, njobs, 4, FJ_MAX) X(17, jobs, FJ_ALL_JOBS, FJ_ALL_JOBS) X(1, shared, 0, 1) X(1, late, 0, 1) X(2, reveal, 0, 1) X(1, res1, 0, 0) X(2, nodraw, 0, 2) \
    X(2, rule, 1, 3) X(1, dup, 0, 1) X(1, freelancer, 0, 1) X(1, forbidden, 0, 1) X(1, cross, 0, 1) X(2, last, 0, 2) X(1, split, 0, 1) X(4, stealrate, 0, 12)
#define FJ_RULE_FIELDS(X) \
    X(4, exp, 2, 14) X(4, gil, 2, 14) X(4, ap, 2, 14) X(4, encounters, 2, 8) \
    X(3, speed, 0, 6) X(2, difficulty, 1, 2) X(2, levelcap, 0, 2) X(1, run, 0, 1) X(1, invincible, 0, 1) X(1, refill, 0, 1) X(1, addgil, 0, 1) \
    X(1, drophigh, 0, 1) X(1, follow, 0, 1) X(2, tops, 0, 2) X(4, story, 0, JP_STORY_COUNT - 1) X(1, movejp, 0, 1) X(1, extrajp, 0, 1) X(3, droplow, 0, 7)
/* the randomizer (Dimensional Shuffle; levels: 0 off, 1 light, 2 wild). Two parts of its own; an option of a later version has the highest value 0 here:
 * "needs a newer version". First the world and the jobs: chests, fangs and Mog coins, monster chests, weapon and armour shops, item shops, spell shops, prices, spells from the story,
 * the order of the jobs, jobs per hero, starting jobs, abilities of a job, their levels, growth, equipment, how far things move (chapter ..), version.
 * preset: 1 .. 3 = a named setup (light, balanced, chaos: fj_shuffle); then everything else of both parts is standard, so its code stays short, and the version
 * says what the preset meant when the code was made. hardstart 1 = "Easier start" off: counts only with foes on wild; the preset chaos has it off */
#define FJ_WORLD_FIELDS(X) \
    X(2, chests, 0, 1) X(2, collect, 0, 1) X(2, boxes, 0, 2) X(2, shops, 0, 2) X(2, goods, 0, 0) X(2, spells, 0, 2) X(2, prices, 0, 2) X(2, taught, 0, 0) \
    X(2, order, 0, 1) X(2, herojobs, 0, 0) X(2, startjob, 0, 0) X(2, abils, 0, 2) X(2, abillv, 0, 0) X(2, growth, 0, 2) X(2, gear, 0, 2) X(2, scope, 0, 0) \
    X(4, randver, 0, 0) X(2, preset, 0, 3) X(2, hardstart, 0, 1)
/* then the enemies and the small things: who attacks, their numbers, drops, steals, bosses, music, colours, battle backgrounds, version */
#define FJ_FOE_FIELDS(X) \
    X(2, foes, 0, 2) X(2, foestats, 0, 0) X(2, drops, 0, 1) X(2, steals, 0, 1) X(2, bosses, 0, 3) X(2, music, 0, 0) X(2, colours, 0, 0) X(2, backs, 0, 0) \
    X(4, foever, 0, 0)
/* limited saving (the owner, 12-24; docs/decomp/SAVE-LIMIT-PLAN.md on the decomp branch): the last 20 bits of the enemies' part, but nothing here shuffles, and
 * a preset leaves it alone. saves: 0 normal, 1 none, 2 .. 100 = 1 .. 99 of them (value - 1); quicksave: 0 normal, 1 off, 2 .. 100 = one can be loaded
 * 1 .. 99 times; savesper: 0 each chapter, 1 the whole run; chapsave: the save at the end of a chapter 0 is free, 1 counts too; restore: a save backup
 * 0 allowed, 1 locked; gameover: what is there after a Game Over: 0 only the player's saves, 1 the last map too */
#define FJ_SAVE_FIELDS(X) \
    X(7, saves, 0, 100) X(7, quicksave, 0, 100) X(1, savesper, 0, 1) X(1, chapsave, 0, 1) X(1, restore, 0, 1) X(1, gameover, 0, 1) X(2, res5, 0, 0)
typedef struct {
    uint64_t seed;          /* 40 bits */
#define X(bits, name, std, max) uint32_t name;
    FJ_JOB_FIELDS(X)        /* nodraw: see FJ_DRAW; cross = jobs from both sides (the idea: Jorsall1); last, split: see FJ_LAST_* */
    FJ_RULE_FIELDS(X)
    FJ_WORLD_FIELDS(X)
    FJ_FOE_FIELDS(X)
    FJ_SAVE_FIELDS(X)
#undef X
    uint8_t top[17];        /* FJ_TOPS_OWN: 0 .. 20 for the job ids 2 .. 18; else all 20 (fj_normal) */
} fj_settings_t;

static inline uint32_t fj_droprate(const fj_settings_t *s) { return s->drophigh << 3 | s->droplow; }
static inline void fj_droprate_set(fj_settings_t *s, uint32_t step) { s->drophigh = step >> 3; s->droplow = step & 7; }

typedef struct {
    int n;                    /* slots */
    uint8_t job[2][FJ_MAX];   /* [FJ_LIGHT / FJ_DARK][slot]: job ids 2..18 (a shared draw: both the same) */
    uint8_t forbidden[2];     /* 0 = none */
} fj_draw_t;

void fj_defaults(fj_settings_t *s);                 /* the standard run, seed 0 (rule: any mix) */
int fj_same(const fj_settings_t *a, const fj_settings_t *b);
int fj_ready(const fj_settings_t *s);               /* 1 = this version can play it; the randomizer options not built yet: "needs a newer version" */
void fj_shuffle(const fj_settings_t *in, fj_settings_t *out);  /* what the run shuffles: fj_normal(in) with the preset spelled out (out->preset = 0) */
int fj_limits(const fj_settings_t *s);              /* 1 = something about saving is not normal (FJ_SAVE_FIELDS) */
int fj_shuffles(const fj_settings_t *s);            /* 1 = something is shuffled: the run needs its list of changes */
void fj_normal(fj_settings_t *s);                   /* options another one switches off go back to their standard (the rows the setup pages grey) */
int fj_has_draw(const fj_settings_t *s);            /* 1 = jobs are drawn: from the seed */
int fj_encode(const fj_settings_t *s, char out[FJ_CODE_SIZE]);  /* of fj_normal(s). 0 ok, -1 = a field out of range (out = "") */
int fj_decode(const char *code, fj_settings_t *s);  /* 0 ok, -1 = not a run code (typo, damaged), -2 = whole, but this version cannot play it (a newer
                                                     * version's code); s untouched. Case, dashes and spaces do not matter */
const char *fj_validate(const fj_settings_t *s);    /* NULL = playable, else the reason in one sentence */
int fj_draw(const fj_settings_t *s, fj_draw_t *d);  /* 0 ok, -1 = a slot has no job left (or a field out of range) */
int fj_check(const fj_settings_t *s, char out[FJ_CHECK_SIZE]);  /* the six characters two players compare; 0 ok */

/* how high each job can go, by its id (0 .. 19). 0 = 20 for all of them. Shuffled keeps two promises: a side's first job reaches 10 or more, and one of its jobs
 * reaches 20; where the code draws no jobs, a third of the jobs a side can have reach 20 */
int fj_tops(const fj_settings_t *s, const fj_draw_t *d, uint8_t top[JP_JOBS]);
int fj_low(const fj_settings_t *s);                 /* 1 = a side has no job that goes past 10: a really hard run */
int fj_needs_seed(const fj_settings_t *s);          /* 1 = something is drawn from the seed (of fj_normal(s)) */

int fj_given(int job);                       /* the reveal point (1 Prologue, 2..5 Chapters 1-4, 6 final part) at which the game gives the job */
int fj_revealed(uint32_t learned, int side); /* the highest reveal point reached; learned = the save's 20 learned-job bits (bit = job id) */
/* the job bits a member may see in the Job list: side = FJ_LIGHT / FJ_DARK, current = the member's job id */
uint32_t fj_allowed(const fj_settings_t *s, const fj_draw_t *d, int side, uint32_t learned, int current);

/* the party rules (docs/decomp/ALLJOBS-SPEC-B162.md 4.3a on the decomp branch). state = what the run has reached: FJ_FINAL
 * = the final part, from then on the forbidden job is out; FJ_JOINED = in the save being played Light and Dark have joined; bits 2..18 = the five jobs the
 * player chose then, 0 = none */
#define FJ_FINAL 1u
#define FJ_JOINED 2u
uint32_t fj_rule_jobs(const fj_settings_t *s, const fj_draw_t *d, int side, int hero, uint32_t learned, uint32_t state);  /* the jobs hero 0..7 may take now */
typedef struct { uint8_t hero, side, job; } fj_hero_t;  /* member index 0..7, FJ_LIGHT / FJ_DARK, job id */
typedef struct {
    uint32_t wrong;             /* bit = member index: in a job the rules no longer allow (never changed by force) */
    uint32_t free;              /* "Every job used": jobs nobody has, while heroes who could take them share one or have none */
} fj_party_t;
void fj_party(const fj_settings_t *s, const fj_draw_t *d, uint32_t learned, uint32_t state, const fj_hero_t *h, int n, fj_party_t *o);  /* h = the heroes who fight */
typedef struct {              /* the final part, once the sides have joined (4.3a, 5a): the same for everyone with the code */
    uint32_t pool[2];         /* what the heroes of a side may take */
    uint32_t there;           /* the jobs that can be among the five: given by the story by then, not forbidden */
    int n;                    /* further jobs, drawn so that there are five and each side can take three of them */
    uint8_t extra[8];
    uint32_t five;            /* FJ_LAST_RANDOM: the five; 0 = no limit */
} fj_final_t;
void fj_final(const fj_settings_t *s, const fj_draw_t *d, fj_final_t *f);
int fj_jobs_count(uint32_t jobs);

/* the lock both engines use while MenuClass::CreateJobList runs (fourjob_hook.c, v113/fourjob113.c) */
int fj_lock_set(const fj_settings_t *s);     /* NULL = off (0); 1 = on, -1 = this run cannot be drawn */
int fj_lock_on(void);
const fj_settings_t *fj_lock_settings(void);  /* the run being played, NULL = none */
int fj_lock_cross(void);                     /* 1 = the run is played with jobs from both sides: the list is made with side 3 */
const fj_draw_t *fj_lock_draw(void);         /* its draw */
void fj_lock_final_set(int on, void (*keep)(void));  /* after fj_lock_set: 1 = the run has reached the final part before; keep = writes it down */
void fj_lock_reached_final(void);            /* now */
int fj_lock_final(void);
const fj_final_t *fj_lock_last(void);        /* its final part */
void fj_lock_five_set(uint32_t five);       /* the player's choice (kept in run.txt), 0 = not made yet */
uint32_t fj_lock_five(void);                /* the five in force once the sides have joined, chosen or random; 0 = no limit */
int fj_lock_joined(void);
void fj_lock_joined_set(int on);            /* the save being played: Light and Dark have joined */
int fj_lock_must_choose(void);              /* 1 = joined, and the five are not chosen yet */
uint32_t fj_lock_state(void);
int rt_fourjob_set(const fj_settings_t *s);  /* 1.2.0: fj_lock_set + the generated hook's flag (fourjob_hook.c) */
/* b = the save's three learned-job bytes, member = MEMBER_STATUS (+0x30 index, +0x32 side, +0x34 job): b becomes what this member may see. 0 = a
 * guest (or no run): b untouched. The caller puts the bytes back right after the list is built */
int fj_lock_mask(uint8_t b[3], const uint8_t *member);
void fj_lock_text(char *o, size_t n, const uint8_t *menu, const uint8_t *member, const uint8_t b[3]);  /* tests */

typedef struct {  /* Dimensional Job Fiesta's Run page (settings_folly.inc) */
    int in_game;                    /* a save is being played (scene field or battle): the rest holds */
    int chapter;                    /* the save's scenario number, as savelimit.h takes it; -1 = no game loaded */
    uint32_t learned;               /* the save's 20 learned-job bits */
    uint8_t used[8], side[8], job[8];  /* the heroes, by member index: in one of the three parties, side (1 Light, 2 Dark), job id */
    char hero[8][32], jobname[20][32];  /* the game's own names, its language ("" = not there yet) */
    char rule[2][240];              /* what the party rules have to say about the heroes who fight now ("" = nothing) */
} folly_state_t;
void anyjob_rule_text(folly_state_t *st);     /* anyjob.c: fills rule */
typedef struct {  /* the save being played, for a run's picture (host/runresult.c). Cheap: read each frame */
    int in_game;                    /* as above; 0 = nothing else holds */
    int ended;                      /* the story's last flag (type 5, number 12: set at the very end of the ending) */
    int scenario, play;             /* 0 Prologue .. 14 Ending; seconds */
    int nfight; uint8_t fight[5];   /* the heroes who fight now, in their order */
    uint8_t job[8], level[8];       /* all eight by number, whoever fights: at the end of the story they have all been there */
} run_now_t;
int anyjob_run_now(run_now_t *o);             /* anyjob.c, both versions; o->in_game */
int rt_fourjob_state(folly_state_t *st);     /* 1.2.0 (fourjob_hook.c); 1 = filled */
int fourjob113_state(folly_state_t *st);     /* 1.1.3 (v113/fourjob113.c) */
