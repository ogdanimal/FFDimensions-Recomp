/* saves.h: the save-file rules shared by both engines (saves.c, plain C). docs/NOTES.md "Saves". */
#ifndef FFD_SAVES_H
#define FFD_SAVES_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

void rt_log(const char *fmt, ...);                                       /* each engine defines it */
void rt_error_exit(const char *title, const char *fmt, ...) __attribute__((noreturn));  /* stderr + rt_error_hook, then _exit(1) */
extern void (*rt_error_hook)(const char *title, const char *msg);       /* a window host shows the message box */
/* The end of rt_fatal (1.2.0) and g32_fatal (1.1.3), after their FATAL line went to stderr: the log file drained, then the window host's
 * message for the player (rt_fatal_hook, src/host/hostfatal.c) and _exit(1). Without a hook or with FFD_NO_DIALOGS: abort(), as before
 * (tests, debuggers). A second FATAL while the first is on screen waits (another thread) or aborts (inside the message). */
extern void (*rt_fatal_hook)(const char *detail);
/* a message that ends nothing (a damaged save was hidden): the host shows a box with OK. Not set: the log only */
extern void (*saves_notice_hook)(const char *title, const char *msg);
void rt_fatal_end(const char *detail) __attribute__((noreturn));
/* FFD_NO_DIALOGS=1 (or the older FFD_NO_ERROR_BOX=1): no system dialog at all, for tests and gates on every platform and in both engines.
 * The text goes to stderr instead; a message box acts as OK (one button) or as its Escape default (two buttons), a file / folder picker as
 * cancelled. Checked by rt_error_exit, the window hosts' error boxes and src/host/import.c. */
int rt_no_dialogs(void);
int rt_no_boxes(void);  /* the same for the error boxes, and with FFD_HIDDEN_WINDOW: nobody is there to close one, the test would hang */

/* The games put folder + "/" + name into 256 bytes, unchecked. A longer folder gets a short name (slot 0, 1), which saves_fopen turns back. */
const char *saves_dir_for_game(int slot, const char *dir);
const char *saves_real_path(const char *path, char *buf, size_t n);
FILE *saves_fopen(const char *path, const char *mode);       /* the guest's fopen: write opens go through <path>.tmp */
int saves_fclose(FILE *f, int *rc);                          /* 1 = f was a tracked save file (closed, *rc = result) */
/* The save the game makes by itself on every map (not a Quick Save): save.bin gets these bytes at this place, on a thread of its own. 1 = taken; 0 = the game writes
 * it itself, as ever (limited saving, no thread, FFD_SAVE_ON_MAIN=1). The game's thread only */
int saves_map_save(long at, const void *bytes, size_t n);
/* A save by hand (a slot, a Quick Save), here and now: 1 = it is on the drive. The game's own saveFile answers only whether the file could be OPENED: a save that failed
 * after that (the drive, another program that holds save.bin) was shown as saved, and limited saving counted it. With 0 the game shows its own "Failed to save."; one line in the log names the
 * kind, the step and the error */
int saves_hand_save(int quick, long at, const void *bytes, size_t n);
/* Before anything else reads, writes, copies or moves the save folder, and before the program ends: until no such save waits or is being written, or for
 * max_ms (0 = without a limit). 1.1.3 is a library with a copy of saves.c of its own, and the thread is in THAT copy: call this on the engine's side
 * (settings_ui.c, datadir.c, the end of main_win.c's loop), not in the program's import.c or launcher.c */
void saves_idle(int max_ms);
/* The same wait for the game's own saves alone, without the file below: for everything that only reads or writes save.bin or place.bin, and for the menu */
void saves_idle_game(void);
/* For a file of our own beside the saves (mapseen.c). saves_after: this runs on a thread of its own once no save of the game is under way, or at once where there is no
 * thread; asked again before it ran, it runs once. It must not touch the game, and must not open a save: on Windows an open file cannot be swapped. No save or load of the
 * game waits for it; saves_idle does. saves_last = saves_idle at an orderly end or pause of the program: saves_last_hook first hands over what is not yet;
 * after an error nothing new is begun. saves_put: a whole new file in the save folder, written beside the
 * old one, then swapped: 0, or an errno and the old one is still there. saves_path: a name in the save folder; 0 = there is no such folder (yet) */
void saves_after(void (*job)(void));
void saves_last(int max_ms);
extern void (*saves_last_hook)(void);
int saves_put(const char *name, const void *bytes, size_t n);
int saves_path(char *out, size_t n, const char *name);
#define SAVES_MAP_THREAD 1  /* tools/win/mapsave-test.c */
int saves_check_dir(const char *dir, char *err, size_t en);  /* before the game starts: 0 = fine, else the reason in err */
void saves_load_check(const char *path);                     /* loadSaveFile's open / whole read, before the game's body: exits as the game's Error Code dialog */
/* Limited saving in a run (savelimit.h): the Quick Save stays in save.bin (slot 16); the game's own save on each map goes to place.bin beside it, a file with
 * the same layout and only that slot: "where you were". Both are GameClass::SaveSuspendData, the engines tell them apart by the caller. Without a limit nothing
 * here does anything */
void saves_suspend(int quick);       /* right before SaveSuspendData's body ... */
void saves_suspended(int quick, int ok);  /* ... and right after it */
enum { SAVES_PLACE = 1, SAVES_QUICK = 2 };
int saves_resume_have(void);         /* what the title's Resume can load now: SAVES_* bits */
int saves_resume_quick(void);        /* 1 = there is a Quick Save, also one without loads left */
int saves_resume_chapter(void);      /* the chapter (scenario) of what Resume would load, else of the slot used last; -1 = nothing there */
int saves_resume_ask(void);          /* the title is about to open its Resume page: 1 = the player chooses first (saves_resume_hook has opened its window) */
extern int (*saves_resume_hook)(int have, int quick_left);  /* the host's window, 1 = open; quick_left -1 = not counted */
void saves_resume_pick(int which);   /* the window's answer, SAVES_*; 0 = back to the title */
int saves_resume_go(void);           /* once per tick: 1 = the answer is there, open the page now */
void saves_resume_load(void);        /* right before LoadSuspendData's body ("Yes" on the title's Resume page): a Quick Save becomes "where you were" ... */
void saves_resume_loaded(int ok);    /* ... and right after it: only a save that has loaded is counted */
void saves_over(int what);           /* a lost battle that ends the game: SAVES_FALLEN = the party has fallen, SAVES_ON = the story goes on after all, SAVES_OVER */
enum { SAVES_FALLEN, SAVES_ON, SAVES_OVER };
void saves_test_kill(int at);
void saves_after_load(const char *name, const char *path, uint8_t *buf, uint32_t size);  /* after the body: wipe backup + damaged slots hidden */
#endif
