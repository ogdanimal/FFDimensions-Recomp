/* Pixel mode, engine side: see pixpack.c */
#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
void pixpack_set(const char *dir);   /* the pixel2010 folder, or NULL / "" = off */
int pixpack_on(void);
void pixpack_reimported(void);  /* a new import: the manifest again, every pixel version rebuilt */
void pixpack_custom(int on);       /* the custom art layer (FFD_CUSTOM_DIR) on (default) / off; before pixpack_setting */
void pixpack_setting(int on);      /* settings pixel_mode: on uses FFD_PIXEL_DIR (set by the host when the pack exists) */
void pixpack_tag(const char *name);  /* LoadTextureFromICPFile's file name (entry hook) */
void pixpack_untag(void);
enum { PIXPACK_PATH = 1300, PIXPACK_TRIES = 16 };
/* the files that pixpack_take would look for, for this sheet on this map (slot: which tile sheet, -1 = no tile sheet); -> how many. The game's thread */
int pixpack_paths(const char *file, int scenario, int map, int slot, char (*paths)[PIXPACK_PATH]);
uint8_t *pixpack_other(const char *name, int w, int h);  /* another image's Pixel Mode picture as pixpack_take gives it ("mc77_0"), RGBA, malloc'd; NULL = none */
uint8_t *pixpack_example(const char *name, int src, const char *id, int w, int h, int sc, int map, const int set[2], const int pal[2]);  /* the same for a chosen source, on that map; NULL = 1.2.0's (lookpic.c) */
int pixpack_now(int cat, char *id  /* [PXSET_ID] */);  /* 1 = the game shows this category in pixel art now; id: the set chosen for it, for pixpack_example, also when it does not */
unsigned pixpack_example_key(void);
const char *pixpack_seen(void);  /* the image file being loaded (tagged by the loader, Pixel mode on or off), "" = none */
void pixpack_note(uint32_t tex, int w, int h);  /* after a game image's upload (on or off): remembered for pixpack_refresh */
void pixpack_forget(uint32_t tex);              /* a texture re-uploaded outside the image loader */
int pixpack_refresh_wanted(void);               /* Pixel mode / custom art turned on since: refresh at the next frame start */
void pixpack_refresh(int (*has_alt)(uint32_t), void (*put_alt)(uint32_t, int, int, const uint8_t *, int, int), void (*drop_alt)(uint32_t));
enum { PIX_OTHER, PIX_TILE, PIX_CHARA, PIX_MON };
/* owner 12-19 / issue #17 (W 12-20): the art source per category (B SETTINGS-B.md section 6: the category from the texture name). The
 * category rides in the kind's high bits (kind = PIX_* | category << 4) */
enum { PXC_OTHER, PXC_TILES, PXC_FIELDCHR, PXC_BATTLECHR, PXC_MON, PXC_BTLBG, PXC_EFFECT, PXC_CARDS, PXC_PORTRAIT, PXC_ICONS, PXC_DIGITS, PXC_COUNT };
enum { PXS_AUTO, PXS_SET, PXS_ORIG, PXS_COUNT };  /* PXS_AUTO "Pixel art": the host's default set (artsets.c); PXS_SET: the art set the player named
                                                  * (docs/orch/MIX-AND-MATCH.md); PXS_ORIG: 1.2.0 */
#define PXSET_ID 24           /* an art set's id with its 0 byte: small letters, digits, hyphen */
#define PXSET_FIRST "complete"  /* custom/ itself: the first set, and every import before v0.8.0 */
#define PXSET_IMODE "imode"     /* no art set: the i-mode conversion alone */
#define PXSET_OWN "own"         /* custom.sets/own/: the player's own loose pictures and font; a pack may not use the name */
#define PXSET_MIXED "mixed"     /* custom.sets/mixed/Mixed.txt: per picture the set it comes from */
/* the art of a category: PXS_ORIG, or the pictures of set `id`. Live: a changed file choice rebuilds the pixel versions at the next frame start */
void pixpack_source(int cat, int src, const char *id);
void pixpack_own_base(int cat, int src, const char *id);  /* what category cat shows where the own set (PXSET_OWN) has no picture: the choice of before */
int pixpack_cat_has_imode(int cat);
int pixpack_cat_of(const char *name);  /* the PXC_* of a 1.2.0 picture name (sysimg0_0, mc12_0, ...) */
void pixpack_rule(int r);       /* the map switch rule: 0 95 % covered (default), 1 complete maps only, 2 always (FFD_PIX_RULE wins) */
void pixpack_halfsize(int on);  /* missing art: half-size 1.2.0 stand-ins (1) or the 1.2.0 art as it is (0) */
void pixpack_grid(int on);      /* the 2-unit pixel grid of motion smoothing in Pixel mode (interp_core.c) */
int pixpack_grid_on(void);
int pixpack_field_art(void);    /* this frame's field map (pixpack_scene, before the blend) is drawn with the pack's tiles */
void pixpack_variants(int on);
void pixpack_colours(int c120);   /* owner 12-20: 1 = the importer's 1.2.0-colour copies where a picture differs (c120/) */
int pixpack_colours_made(void);   /* 1 if this import made them */
void pixpack_force_cat(int cat, int mode);  /* savedpics: one category forced to the pixel art (1) or 1.2.0 (0) for a hidden frame; -1 off */  /* the map variants (custom/variants) */     /* the i-mode importer makes this category (tiles, characters, monsters, battle backgrounds) */
uint8_t *pixpack_even_hand(int w, int h, const uint8_t *px, int kind);  /* the UI sheet at 2x with even pixels in the i-mode hand (malloc), NULL = nothing to do */
int pixpack_bg_layout(int *iw, int *ih);  /* the picture pixpack_take gave last: 0, or a battle background's layout (wsaxis.h PIXBG_WHOLE, PIXBG_OWN with its own size) */
uint8_t *pixpack_take(int w, int h, int *kind, int *is_auto); /* the pack image for the tagged upload, malloc'd RGBA w x h, or NULL; clears the tag */
uint8_t *pixpack_sheet(int sheet, int hero, int w, int h);  /* the figure's sheet as it is on screen now, w x h RGBA (jobart_sheet gives the size), malloc'd: Pixel mode's or the player's own; NULL = 1.2.0's */
void pixpack_recolour(int (*fn)(const char *name, uint8_t *px, const uint8_t *hd, int w, int h));  /* the importer's 1.2.0 colours for one picture in memory (pix2010_colours_px) */
void pixpack_chip_hint(int scenario, int map, int slot);  /* around LoadChipImage: the map whose sheets load (-1 = none) */
int pixpack_variant(int scenario, int map, int slot, int chipset, int palette);  /* a custom variant exists for this map's sheet */
void pixpack_menu_style(int st);          /* owner 12-19: 0 Original 1.2.0, 1 i-mode thin, 2 i-mode thick (custom/styles); live since W 12-20 */
int pixpack_menu_style_started(void);     /* the style this run uses (-1 = not decided yet: before the UI sheet loads) */
const uint32_t *pixpack_menu_bands(void);
int pixpack_thick_rects(int16_t r[8][5]);
void pixpack_thick_window(int frame, int x, int y, int w, int h);  /* i-mode thick: a window drawn (DrawWindow) */
int pixpack_thick_clip(int frame, int *x, int *y, int *w, int *h);  /* a row cell inside one keeps clear of its 6 px border; 1 = changed */  /* i-mode thick: window skin 0x14's 8 sysanm rects (texture, x, y, w, h); 0 = not thick */ /* the window fill's 8 bands (0xRRGGBB00, top first); NULL = the game's gradient */
int pixpack_style_path(char *out, size_t n, const char *file);  /* the started style's file in custom/styles; 0 = none */
void pixpack_scene(int scenario, int map, const int set[2], const int pal[2]);  /* FieldClass::SceneDraw: this frame's field map, and the chipset (-1 = none) and
                                                                                * palette in its two tile slots */
void pixpack_frame_end(void);               /* gl1, each frame */
uint32_t pixpack_haze(uint32_t argb);       /* the world map's haze colour for the sky on screen (0xAARRGGBB; the same = as the game) */
int pixpack_use(int kind, int is_auto);     /* gl1 record(): draw the pack version */
int pixpack_use_battle(int kind, int is_auto);  /* as in a battle (gl1_replay_kept) */
int pixpack_override(int *w, int *h);       /* after the texture load: its content size override (once) */
#ifdef __cplusplus
}
#endif
