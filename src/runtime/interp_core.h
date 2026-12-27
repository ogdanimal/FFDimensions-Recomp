/* Motion smoothing core, shared by both engines (1.2.0 src/runtime/interp.c, 1.1.3 src/v113/interp113.c). Worker W, 12-11.
 * The engines find the field object and its records (offsets differ: 64-bit vs 32-bit FieldClass) and call these at the same four
 * points of every render(); everything else (snapshot history, blend, snap rules, restore) lives here. Host pointers only. */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define INTERP_NCHARA 64    /* chara records (docs/decomp/SAVES.md: 64 x 200 bytes; no pointers, so the same layout in 1.1.3) */
#define INTERP_CHARA_SZ 200
#define INTERP_NLAYER 4     /* layerCount is always 4 (docs/decomp/GFX-B43.md); 0x30-byte records in both versions */
#define INTERP_LAYER_SZ 0x30

extern int g_interp_smooth;  /* blending on (settings motion_smoothing / FFD_MOTION_SMOOTH); the snapshots run either way */
extern int g_interp_log;     /* FFD_INTERP_LOG=1: one line per blended render; 2: also everybody who moves */

void interp_core_init(void);                 /* reads FFD_INTERP_LOG / FFD_MOTION_SMOOTH (the env pins the setting) */
void interp_core_set(int on);                /* the setting; ignored while FFD_MOTION_SMOOTH pins it */
void interp_core_render_begin(void);         /* render() entry */
void interp_core_step(void);                 /* App::run: this render runs a logic step */
void interp_core_loadmap(void);              /* FieldClass::LoadMap: no history to blend from */
/* FieldClass::SceneDraw entry: field = the field object's address (any unique id), chara0 = host pointer of chara record 0,
 * layers = host pointer of layer record 0 (NULL if none). Blends in place; returns how many values were changed. */
int interp_core_scene_draw(uintptr_t field, uint8_t *chara0, uint8_t *layers);
int interp_core_freed(uint64_t p, const void *host, size_t n);  /* freed.c: the guest frees p .. p + n (in this process: host): no late write there */
void interp_core_render_end(void);           /* after render() returned: the real values back (call after every render()) */
int interp_core_render_count(void);
int32_t interp_core_real32(const void *p);  /* the game's value at p while a render's blended values are in memory (B68 reads) */
/* before interp_core_scene_draw: the chara the camera follows (GetCharaOfLook) and the map's layer info records (host pointer, may be NULL; their size and number) */
void interp_core_look(int idx, const uint8_t *info, int stride, int n);
float interp_core_res_layer(int layer, int axis);            /* even walking (issue 30): what the ints in memory lack to the exact place this render, for the */
float interp_core_res_chara(const uint8_t *rec, int axis);   /* game's int-to-float conversions in DrawMapChips and DrawChara; 0 = nothing (off, still) */
float interp_core_res_mem(const uint8_t *p);                 /* the same for an int of interp_more.c (a chara's height +0x14, y offset +0x38) */
void interp_core_view(int view3d);                           /* 1 = the field's 3D view (FieldClass+0xaf0 / +0xa5c) */
void interp_core_run(int walk_frames);        /* the hero's next tile: our run halved these frames (rewards_core.c); 0 = it did not */
float interp_core_follow(int chara, int ax, float a);  /* after interp_core_scene_draw: this person's drawn place on the screen less the plain blend at a (1: the newest step's) */
float interp_core_alpha(void);               /* this render's blend factor 0..1 (1 = the newest state): read it for any blended source */
