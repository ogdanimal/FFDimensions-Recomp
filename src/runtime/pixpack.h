/* Pixel mode, engine side: see pixpack.c */
#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
void pixpack_set(const char *dir);   /* the pixel2010 folder, or NULL / "" = off */
int pixpack_on(void);
void pixpack_custom(int on);       /* the custom art layer (FFD_CUSTOM_DIR) on (default) / off; before pixpack_setting */
void pixpack_setting(int on);      /* settings pixel_mode: on uses FFD_PIXEL_DIR (set by the host when the pack exists) */
void pixpack_tag(const char *name);  /* LoadTextureFromICPFile's file name (entry hook) */
void pixpack_untag(void);
enum { PIX_OTHER, PIX_TILE, PIX_CHARA, PIX_MON };
uint8_t *pixpack_take(int w, int h, int *kind, int *is_auto); /* the pack image for the tagged upload, malloc'd RGBA w x h, or NULL; clears the tag */
void pixpack_chip_hint(int scenario, int map, int slot);  /* around LoadChipImage: the map whose sheets load (-1 = none) */
int pixpack_variant(int scenario, int map, int slot, int chipset, int palette);  /* a custom variant exists for this map's sheet */
void pixpack_menu_style(int st);          /* owner 12-19: 0 Original 1.2.0, 1 i-mode thin, 2 i-mode thick (custom/styles); from the next start */
int pixpack_menu_style_started(void);     /* the style this run uses (-1 = not decided yet: before the UI sheet loads) */
const uint32_t *pixpack_menu_bands(void);
int pixpack_thick_rects(int16_t r[8][5]);
void pixpack_thick_window(int frame, int x, int y, int w, int h);  /* i-mode thick: a window drawn (DrawWindow) */
int pixpack_thick_clip(int frame, int *x, int *y, int *w, int *h);  /* a row cell inside one keeps clear of its 6 px border; 1 = changed */  /* i-mode thick: window skin 0x14's 8 sysanm rects (texture, x, y, w, h); 0 = not thick */ /* the window fill's 8 bands (0xRRGGBB00, top first); NULL = the game's gradient */
int pixpack_style_path(char *out, size_t n, const char *file);  /* the started style's file in custom/styles; 0 = none */
void pixpack_scene(int scenario, int map);  /* FieldClass::SceneDraw: this frame's field map */
void pixpack_frame_end(void);               /* gl1, each frame */
int pixpack_use(int kind, int is_auto);     /* gl1 record(): draw the pack version */
int pixpack_override(int *w, int *h);       /* after the texture load: its content size override (once) */
#ifdef __cplusplus
}
#endif
