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

FILE *saves_fopen(const char *path, const char *mode);       /* the guest's fopen: write opens go through <path>.tmp */
int saves_fclose(FILE *f, int *rc);                          /* 1 = f was a tracked save file (closed, *rc = result) */
int saves_check_dir(const char *dir, char *err, size_t en);  /* before the game starts: 0 = fine, else the reason in err */
void saves_load_check(const char *path);                     /* loadSaveFile's open / whole read, before the game's body: exits as the game's Error Code dialog */
void saves_after_load(const char *name, const char *path, uint8_t *buf, uint32_t size);  /* after the body: wipe backup + damaged slots hidden */
#endif
