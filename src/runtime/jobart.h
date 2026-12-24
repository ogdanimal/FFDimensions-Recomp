/* The pictures of a job worn by a hero of the other side: see jobart.c */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define JOBART_SHEET 512     /* a job sheet's texture size; the menu strip fldchr<job>_<hero>_1: 256 x 64 */
int jobart_pair(const char *name, int *job, int *hero, int *strip);  /* "fldchr40_4", "fldchr40_4.dat", "fldchr40_4_1.dat": 1 = such a pair */
/* one sheet or strip as w x h x 4 bytes (malloc), NULL = not there */
typedef uint8_t *(*jobart_read_fn)(void *u, int job, int hero, int strip, int *w, int *h);
uint8_t *jobart_make_pixel(jobart_read_fn rd, void *u, int job, int hero);   /* the made sheet from i-mode sheets */
uint8_t *jobart_make_hd(int job, int hero);                                  /* the made sheet from the game's own, 1.2.0 look; the caller frees */
uint8_t *jobart_strip(const uint8_t *from, const uint8_t *made, uint8_t *strip, int w, int h);  /* the source hero's strip (changed in place) in the made sheet's colours */
/* the engine side: LoadCharaImage(slot, image, palette, strip) starts; LoadTextureFromICPFile opens `name` (changed in place to the source
 * hero's file; the pair's own name goes to pair[64]; 1 = a pair); loadTexture decoded that file */
void jobart_want(int image, int palette, int strip);
int jobart_open(char *name, char *pair);
void jobart_done(void);
void jobart_pixels(uint32_t *argb, int w, int h);
#ifdef __cplusplus
}
#endif
