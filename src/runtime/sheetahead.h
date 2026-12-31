/* A map's and a battle's picture sheets unpacked ahead on threads: see sheetahead.c */
#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
void sheetahead_open(const char *obb);  /* once, any thread: the archive's list of files */
/* the game's thread, right before FieldClass::LoadMapInfo: info = its data (the map's block without the four bytes of its size, which stand before it) */
void sheetahead_map(int scenario, int map, const uint8_t *info);
/* the game's thread: a battle is coming. Its pictures in the order they are worth it ("btlbg", 8, 0). Then, as long as it is coming, in every picture sheetahead_battle_comes */
typedef struct { const char *kind; int a, b; } sheetahead_sheet;
void sheetahead_battle(int scenario, int map, const sheetahead_sheet *s, int n);
void sheetahead_battle_comes(void);
void sheetahead_want(const char *name);  /* the game is about to load this sheet ("mc6_0.dat"): waits when it is being unpacked right now, takes it off the list when nobody has begun */
/* our own picture for it, when a thread has looked through exactly these files: *t = which one it is; 0 = look for yourself. held: artkeep_give_back */
int sheetahead_ours(const char *name, const char *paths, size_t stride, int n, int *t, const uint8_t **px, int *w, int *h, void **held);
void sheetahead_frame(void);  /* every picture: what a map or a battle did not need is dropped */
void sheetahead_stop(void);   /* nothing is read any more from here on, until the next map: before files are replaced, removed or moved */
#ifdef __cplusplus
}
#endif
