/* Job points in the running game: what jobpoints.h decides, read from and written to the heroes, for both engines. docs/decomp/JOBPOINTS.md on the decomp
 * branch. The game's own places (1.2.0 / 1.1.3): a hero's record + 0xc0 .. (the same in both), the job table GameClass + 0x4ddd0 / 0x4888c, SetJobStatus
 * 0x3e0f90 / 0xc2508, InitMemberAbilitySlot 0x3e3bc8 / 0xc44d0, ChangeJob 0x3e0f74 / 0xc24f4, AddJp 0x3e7024 / 0xc6588, ReadStartData 0x3dffac / 0xc1a00. */
#pragma once
#include "jobpoints.h"

/* the rules, the run's or the player's (game_rules_apply). seed: what Shuffled and Random are drawn from. top: the highest level of each job, NULL = 20 */
void jobwork_set(int story, uint64_t seed, int free_levels, const uint8_t *top);
int jobwork_story_on(void);        /* the story's points aren't the game's own: the scenes' texts need their hook */

/* the pages. A hero = 0 .. 7. All of it may be asked while the game stands still */
int jobwork_heroes(uint8_t id[8]); /* the heroes of the party who can have jobs, in its order; how many */
int jobwork_read(int hero, jp_hero *h, uint32_t *jobs);  /* jobs: the ones the Job page would list and that can be raised. 1 = read */
const uint8_t *jobwork_tops(void); /* NULL = 20 for all */
typedef struct { uint8_t kind, job; uint16_t id; } jw_skill;  /* kind: JG_ABILITY, JG_SPELL */
int jobwork_lost(int hero, const jp_edit *e, jw_skill *o, int max);  /* what "Forget abilities" would take; how many (may be more than max) */
const char *jobwork_name(int kind, int id);                          /* in the game's language; "" = none */
int jobwork_undresses(int hero, const jp_edit *e, int forget);       /* 1 = the hero wears something and it would go into the bag */
int jobwork_slots_lost(int hero, const jp_edit *e);                  /* ability slots that go: only of the job the hero has now */

enum { JW_NONE, JW_WAITING, JW_DONE, JW_CHANGED /* the hero isn't as the page saw them: nothing done */, JW_BAG /* an ability that allows equipment would go, and the bag has no
                                                  * room for it */, JW_LOCKED /* .. or the story holds the equipment */ };
void jobwork_apply(int hero, const jp_edit *e, int forget);          /* carried out in the game's next moment in which the party can walk (mapnow_quiet); until then
                                                                      * jobwork_read gives what is waited for. If it can't be done the player is told there (anyjob_note) */
int jobwork_state(int hero);                                         /* of its last jobwork_apply */

/* the hooks */
int jobwork_gift(int member, int amount);              /* AddJp: the amount it gets instead */
void jobwork_table(const uint8_t *t, size_t limit, int per, int nlang);  /* a chapter's texts as the game loads them (as dlgfaces_table): which ones tell of points */
const char *jobwork_text(int entry, const char *text); /* a message begins: its text with the right number, NULL = as it is. Valid until the next call */
/* JobFunc's entry (1.2.0 0x3fcc5c, 1.1.3 0xd6738) in a run with top levels: in the list of "Max JLV up" the jobs that are at their top look like 20 to the game for this one
 * call, so it refuses them itself. The hero, or -1 = nothing was changed; jobwork_uncap afterwards puts it back */
int jobwork_cap(uint64_t menu, uint8_t keep[JP_JOBS]);
void jobwork_uncap(int hero, const uint8_t keep[JP_JOBS]);
/* the game's own Job page (JobFunc 0x3fcc5c / 0xd6738): the hero it shows while it is at its choice or its job list, else -1. There it reads points and levels anew each
 * time and holds nothing it worked out from them, so a change is carried out there too. Not while it compares two jobs or asks "raise it by 1?" */
int jobwork_page(void);
void jobwork_ask(void);                                /* Start or the button on that page: our page, please */
int jobwork_asked(void);                               /* once: the hero it was asked for, else -1 */
void jobwork_drop(void);                               /* a save is loaded or the title comes: a change that waited was for the game before */
void jobwork_new_game(void);                           /* ReadStartData begins (the title comes up): InitGameData has just written the free levels. Changed there, jobwork_set writes them again */
void jobwork_frame(void);                              /* each frame, on the game's thread (anyjob_frame) */
