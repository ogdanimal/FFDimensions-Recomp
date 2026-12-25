/* One run of Dimensional Rifts in one file ("Export this run", "Import a run"; owner 12-23). Pure text and bytes, no files: tools/win/runfile-test.c.
 *   FFD-RUN 1                    the format's number: a new one when an older program would lose something
 *   sum=<16 hex digits>          over every byte after this line
 *   game=                        the version of the game that was played, for a report only
 *   code=, created=, final=, five=, shuffle=, and the counts (runcount.h)   as in run.txt
 *   save=<0 or 260000>
 *   (an empty line, then the bytes of save.bin)
 * FFD-RUN 2: a run with limited saving, the only difference is
 *   place=<0 or 23197>         where the player was (place.bin, savelimit.h): its bytes after those of the save. 0 = nowhere, after a Game Over
 *   and these bytes are packed: again and again <zeros, 2 bytes BE> <bytes that follow, 2 bytes BE> <those bytes>. v0.9.0 reads 261024 bytes at most and calls
 *   anything longer "not a run", so a 2 must stay below that to be told as a newer one (a save with every slot in use: about 31000)
 * Every other run stays a 1, which v0.9.0 reads; to a 2 it says "needs a newer version".
 * Nothing else is in it: no settings, no other save, no names or paths. What comes in is a stranger's file: fixed sizes, known keys, and the caller
 * still has to try the code (fj_decode), the save's slots and the shuffle. */
#pragma once
#include <stddef.h>
#include "datadir.h"

#define RUNFILE_SAVE 260000
#define RUNFILE_HEAD 1024                       /* the text before the save */
#define RUNFILE_PLACE 0x5a9d                    /* slot 16 of place.bin */
#define RUN_TEXT 768                            /* run.txt at its longest, and room */
#define RUNFILE_MAX (RUNFILE_HEAD + RUNFILE_SAVE + RUNFILE_PLACE + 64)  /* 64: the worst that packing can add */
enum { RUNFILE_OK, RUNFILE_NO_RUN, RUNFILE_DAMAGED, RUNFILE_NEWER };

void run_text_line(char *line, datadir_run_t *r);                 /* one key=value of run.txt; an unknown key or a bad value is left out */
int run_text(const datadir_run_t *r, char *t, size_t n);          /* the whole run.txt; its length */
/* save NULL = the run has none yet; limited: a 2, place NULL = nowhere. out: RUNFILE_MAX bytes. The length, 0 = it does not fit */
size_t runfile_pack(const datadir_run_t *r, const char *game, const unsigned char *save, int limited, const unsigned char *place, unsigned char *out);
/* r: the fields of run.txt (id, set and state stay empty); *save points into b, NULL = none */
int runfile_parse(const unsigned char *b, size_t n, datadir_run_t *r, const unsigned char **save, int *limited, const unsigned char **place);  /* limited: it is a 2; its save and place are unpacked into a block that the next call uses again */
void runfile_name(const datadir_run_t *r, const char *mode, const char *date, char *out, size_t n);  /* FFD-run-<mode>-<first group of the code>-<date>.ffdrun */
