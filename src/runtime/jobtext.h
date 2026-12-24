/* "Order of the jobs" on: the story's gift of a job says the name of the job it gives now. Each of the ten texts stands written out in its chapter's
 * text table, in every language; where the engine reads a table, a copy with the other job's own text takes its place. Both engines. */
#pragma once
#include <stddef.h>
#include <stdint.h>

/* now[id]: the job that the gift of job id gives in this run (ids 9 .. 18); read: a whole file of the pack, malloc'd. 0 ok, -1 = off (texts not found) */
int jobtext_start(const uint8_t now[19], uint8_t *(*read)(void *u, const char *name, size_t *len), void *u);
void jobtext_stop(void);
/* the table for the loader (langpack_patch's format): the jobs' texts, then the language pack. NULL = the game's own table is right */
int text_patch_on(void);
uint8_t *text_patch(const uint8_t *t, size_t limit, int per, int nlang, int lang, size_t *out_len);
