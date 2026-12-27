/* Dimensional Shuffle in the running game: the list of changes (rando.h) laid over what the engine reads from the player's main.obb. The file itself is
 * never written. Both engines: 1.2.0 load_asset (jni.c), 1.1.3 fread (v113/shims_libc.c). The list is made once, before the engine reads anything, and
 * never changes after that, so any thread may read through it. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "fourjob.h"

/* before the title screen: makes the list for this run (NULL or nothing shuffled: no list, 0). -1 = the run must not start, *why = one sentence for the
 * player. expect: ov_digest() of an earlier start of the same run, 0 = the first start; another list now = -1 */
int ov_start(const char *obb, const fj_settings_t *s, uint64_t expect, const char **why);
/* the same without keeping anything: may this run be started with these files? expect as above (the New run page: 0) */
int ov_check(const char *obb, const fj_settings_t *s, uint64_t expect, const char **why);
uint64_t ov_digest(void);                                /* of the list in force; 0 = none */
void ov_expect(uint64_t digest);                         /* from the run's file, before the engine starts (ov_boot) */
void ov_boot(const char *obb);                           /* both engines: ov_start for the run in force (fj_lock_settings); ends the program with the sentence */
int ov_apply_quiet(int64_t at, void *buf, size_t n);    /* the same on any thread: 0, or -1 = the file is another one than at the start (then ov_apply says so and ends the game) */
void ov_apply(int64_t at, void *buf, size_t n);          /* buf = n bytes just read from the obb at offset `at`, still scrambled */
