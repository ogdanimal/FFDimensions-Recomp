/* A run of Dimensional Rifts for its picture: what it says (runpic.h draws it), the picture's bytes and file, and the moment the story ends. Both versions. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "datadir.h"
#include "runpic.h"

typedef struct { ov_canvas c; uint8_t *png; size_t n; char path[1400]; } run_picture_t;  /* c: to show it; png: to copy or store; path "" = no file yet */
/* st: rt_fourjob_state / fourjob113_state, for the jobs' names in the game's language; NULL = English */
void run_result_init(int (*st)(folly_state_t *));                      /* once, when the engine has started */
void run_result_frame(void);                                           /* after each game frame: notes the end of the story */
int run_result_ask(int take);                                          /* 1 = the story has ended since the start and nobody was asked about the picture yet; take = that is done now */
/* what the picture of run r says. A finished run: as it was then. Else the one being played, as it is now, with a save loaded. NULL = ok, else why not */
const char *run_result_fill(const datadir_run_t *r, runpic_t *p);
const char *run_result_picture(const datadir_run_t *r, run_picture_t *o);  /* the same, drawn and packed */
void run_result_name(const datadir_run_t *r, char *o, size_t n);       /* a file name for it: the code's start, the run's number */
int run_result_store(const datadir_run_t *r, run_picture_t *o);        /* into <data folder>/screenshots, one file for a run; o->path; 0 ok */
int run_result_share_file(const datadir_run_t *r, const run_picture_t *o, char *path, size_t n);  /* a copy for Android's share window, in the app's cache; 0 ok */
void run_result_free(run_picture_t *o);
const char *run_result_chapter(int scenario);
