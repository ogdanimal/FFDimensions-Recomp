/* The two art imports (custom_assets.c, pix2010.c) write into a new folder next to the set in use and swap it in at the end.
 * Checked writes (Fable G1 / B10): every write of an import goes through as_*; the first one that fails (full disk) is remembered, the rest
 * are skipped, and the import must end with as_failed() == 0 before it may swap.
 * The swap (Fable B1 / G5): SET -> SET.old, SET.new -> SET, SET.old deleted. Nothing of the old set is deleted before the new one is in place. */
#pragma once
#include <SDL3/SDL.h>
#include <stddef.h>
#include <stdint.h>

#define AS_NO_WRITE "The images could not be written. Is the disk full?"
#define AS_NO_SWAP "The new pictures could not be put in place, so nothing was changed. Is a file of the old set open in another program?"

void as_begin(void);   /* start of an import: no failure yet */
int as_failed(void);   /* a write since as_begin failed */
void as_fail(const char *what, const char *path);  /* something else an import cannot do without did not work (a picture to keep cannot be read) */
SDL_IOStream *as_open(const char *path);                      /* "wb"; NULL = failed (remembered) */
int as_write(SDL_IOStream *io, const void *d, size_t n);      /* 0 = all of it written */
int as_close(SDL_IOStream *io);                               /* 0 = closed with everything written */
int as_save(const char *path, const void *d, size_t n);       /* a whole file; 0 = ok */
long as_png(const char *path, int w, int h, const uint8_t *rgba);  /* its size in bytes, -1 = not written */

int as_move(const char *from, const char *to);  /* a rename, tried for half a second (Windows: a file of the folder open somewhere); 0 = done */
typedef void (*as_rm_t)(const char *dir);  /* deletes one of our folders with everything in it (a link as a link) */
/* SET.new becomes SET. 0 = done; -1 = SET is what it was before (SET.new stays: the caller deletes it) */
int as_swap(const char *set, as_rm_t rm);
/* a swap that was interrupted (crash, power cut, a rename that could not be undone): SET missing and SET.old there = SET.old goes back;
 * both there = SET.old is a leftover and goes. At start and before an import */
void as_recover(const char *set, as_rm_t rm);
/* at start, after as_recover: SET.new of an import that did not end (a full set of space) goes, when SET is in place, no SET.old is left and
 * nothing was written into SET.new for ten minutes (an import may be running in another process) */
void as_tidy(const char *set, as_rm_t rm);
