/* Pixel mode, engine side: see pixpack.c */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
void pixpack_set(const char *dir);   /* the pixel2010 folder, or NULL / "" = off */
int pixpack_on(void);
void pixpack_setting(int on);      /* settings pixel_mode: on uses FFD_PIXEL_DIR (set by the host when the pack exists) */
void pixpack_tag(const char *name);  /* LoadTextureFromICPFile's file name (entry hook) */
void pixpack_untag(void);
enum { PIX_OTHER, PIX_TILE, PIX_CHARA, PIX_MON };
uint8_t *pixpack_take(int w, int h, int *kind, int *is_auto); /* the pack image for the tagged upload, malloc'd RGBA w x h, or NULL; clears the tag */
void pixpack_scene(int scenario, int map);  /* FieldClass::SceneDraw: this frame's field map */
void pixpack_frame_end(void);               /* gl1, each frame */
int pixpack_use(int kind, int is_auto);     /* gl1 record(): draw the pack version */
int pixpack_override(int *w, int *h);       /* after the texture load: its content size override (once) */
#ifdef __cplusplus
}
#endif
