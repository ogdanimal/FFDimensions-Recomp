/* Limited saving in a run (the owner, 12-24; docs/decomp/SAVE-LIMIT-PLAN.md on the decomp branch): the rules and the count. Plain C, no files, no engine; both
 * engines ask it. The options: fourjob.h FJ_SAVE_FIELDS. Test: tools/win/savelimit-test.c.
 * What is there to load in such a run: the player's saves (save.bin, slots 1 .. 15), the Quick Save (save.bin, slot 16), and where the player was (place.bin: the
 * game's own save on each map, saves.h). The count is in run.txt, never in the save: an old save gives nothing back.
 * A crash costs nothing: a save is written, then counted; a new Quick Save's count starts again before it is written; to load the Quick Save its spot becomes
 * place.bin first, and only a load that has worked is counted */
#pragma once
#include "fourjob.h"

typedef struct { uint8_t saves[16], quick; uint16_t made; } sl_state_t;  /* saves used in each scenario (chapter); loads used of the Quick Save there is now; how many Quick Saves the run has had */
enum { SL_MENU, SL_CHAPTER, SL_ENDING };                  /* who saves: the player in the menu, the question at the end of a chapter, after the ending */

void sl_start(const fj_settings_t *s, const sl_state_t *st, int (*keep)(sl_state_t *));  /* NULL = no run. keep writes it down, 0 ok; it may raise the numbers (sl_merge) */
/* Two windows on one run: each has its own numbers, and the last one to write must not put older ones back. mine takes what the file says where that is
 * more: the saves used of each chapter; of the Quick Save the newer one (made: a new Quick Save has all its loads again, so a lower number of loads can be
 * the newer one), of the same Quick Save the higher number of loads */
void sl_merge(sl_state_t *mine, const sl_state_t *file);
/* "Save anywhere" (settings, off in every run): the menu's Save, the field's Save button and the Save key work on every map. FieldClass::IsSaveEnabled (1.2.0
 * 0x3cfbfc, 1.1.3 0xb5bdc) asks a script of the game; the tents ask it too (MenuClass::IsItemSelect), so it answers yes only while one of these runs: MenuSelectFunc,
 * DrawMainMenu, IsSaveMenuEnabled, IsSaveMenuVisible. The last two first look at a switch of the scripts ("no Save button here now"): that stays.
 * (Seen in Jorsall1's decompilation, field_player.cpp, field_mode.cpp, menu_flow.cpp; the port has such an option too) */
enum { SL_RIDING = 14 };  /* the flag (type 0) of the game's scripts for "on a chocobo, a ship or the airship": its own script never saves there, so "Save anywhere" leaves that alone */
void sl_anywhere_set(int on);
int sl_anywhere(void);

int sl_on(void);                       /* 1 = saves or the Quick Save are limited: place.bin is used */
int sl_saves_left(int scn);            /* -1 = as many as you like */
int sl_per_run(void);                  /* 1 = the number is for the whole run, not for each chapter */
int sl_saves_used(void);               /* of all chapters; 0 where they are not counted */
int sl_may_save(int who, int scn);
void sl_saved(int who, int scn);       /* after it is written */
int sl_quick_left(void);               /* how often the Quick Save there is now can still be loaded; -1 = as often as you like */
int sl_quick_max(void);                /* how often one can be loaded; -1 = as often as you like */
int sl_may_quick(void);                /* a Quick Save can be made */
int sl_quick_new(void);                /* before a new one is written: its loads are all there again. Returns the loads used of the one before it */
void sl_quick_back(int had);           /* the new one could not be written, so the one before it is still the Quick Save: with its loads used */
int sl_quick_load(void);               /* its spot is place.bin and it is loaded: counts it. 0 = none left, nothing done */
int sl_who(int mode, int scn, int map);  /* the save screen: its mode (GameClass+0x4e0d0 / 1.1.3 +0x48a60), the scenario loaded and the map */
int sl_script(uint8_t *op, int scn, int map);  /* a script line about to run: with no save left the question at the end of a chapter goes on as with No; 1 = changed */
int sl_over_ends(void);                /* 1 = after a Game Over the last map is gone (place.bin) */
int sl_restore_ok(void);               /* Restore a save backup */
/* the same two numbers for any run (s = fj_normal), also one that is not being played */
int sl_saves_left_of(const fj_settings_t *s, const sl_state_t *st, int scn);
int sl_quick_left_of(const fj_settings_t *s, const sl_state_t *st);
int sl_left_text(const fj_settings_t *s, const sl_state_t *st, int scn, char *o, size_t n);  /* "Saves left: 3 in this chapter. Quick Save loads left: 2."; scn < 0 = not known. 0 = "" */
int sl_used_text(const fj_settings_t *s, const sl_state_t *st, int scn, char *o, size_t n);  /* the run's picture: "2 of 9" for the run or for chapter scn; per chapter and scn < 0
                                                                                              * (finished) all of them, "14". 1 = for the run, 2 = this chapter, 0 = saves are not counted, "" */
int sl_menu_label(int id, int scn, const char *label, char *o, size_t n);  /* the game's main menu, layout record 0x3b Quick Save, 0x3c Save: "Save (3 left)" in the run being
                                                                            * played; 0 = the label stays */
/* one line of run.txt each, "" = nothing to say; the values as they stand there */
void sl_text(const sl_state_t *st, char *o, size_t n);
void sl_line(const char *key, const char *value, sl_state_t *st);
