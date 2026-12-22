/* Motion smoothing, more sources (v0.5.0, worker M; docs/decomp/B98-SMOOTHNESS.md): battle sprites, field chara height / y offset,
 * world-map tilt / zoom, screen fades. Engine-neutral like interp_core.c (whose timing it reads: interp_core_alpha); the engines
 * (src/runtime/interp.c, src/v113/interp113.c) give host pointers at their draw hooks. Same rules as the field blend: snapshots once
 * per logic step, the draw sees lerp(prev, cur, alpha), a value is blended only if memory still holds the snapshot, a move past the
 * value's snap threshold (or a change of one of its group's guard values) snaps, a source not drawn on the previous render starts a new
 * history, and every blended value is written back after render() (interp_core_render_end). Smoothing off = nothing is written. */
#pragma once
#include <stddef.h>
#include <stdint.h>

enum { IM_I32, IM_F32, IM_GUARD };  /* IM_GUARD: a 32-bit value never blended; if it changed between the steps its group snaps */
typedef struct { uint8_t *a; uint8_t kind, group; float thr; } im_val_t;

enum { IM_SRC_BATTLE, IM_SRC_FIELDZ, IM_SRC_WMAP, IM_SRC_INTRO, IM_SRC_RATIO0, IM_NSRC = IM_SRC_RATIO0 + 6 };
#define IM_MAXV 192

void interp_more_step(void);        /* the engines' App::run hook: this render runs a logic step */
int interp_more_freed(uint64_t p, const uint8_t *h, size_t n);  /* from interp_core_freed */
void interp_more_render_end(void);  /* from interp_core_render_end: the real values back */
/* blend n values of source src (owner = an id of the object: a new owner starts a new history); 0 / NULL addresses are skipped */
int interp_more_blend(int src, uintptr_t owner, const im_val_t *v, int n);
/* Effects and damage numbers (12-22, B153 part 1): one MtxEfcCtrl drawn with its layers (their position, scale, rotation, colour) and its
 * anchor blended. The history holds copies only and is found by the ctrl's address; every draw passes the live pointers again. Unlike the sources
 * above the real values go back right after the draw: v = blend, draw, interp_more_efc_end(). The ctrls live in pools the game reuses without
 * a free: another effect, a restart (time went back) or a gap in the drawing starts over. Returns how many values were blended (0: draw as
 * it is, no _end needed) */
typedef struct {
    uintptr_t owner, arr;      /* guest addresses of the ctrl and of its layer array (keys only) */
    uint64_t data;             /* the effect data pointer */
    uint8_t *anchor, *time;    /* host: 3 floats; 1 float */
    uint8_t *layers;           /* host: n records of 0xb4 bytes (the same layout in both versions) */
    int n;
} im_efc_t;
int interp_more_efc(const im_efc_t *e);
void interp_more_efc_end(void);
void interp_more_scene_reset(void);  /* a new map: every effect history goes */
/* a fade drawn as colour * cnt / dur (field DrawFade, battle ScreenEffectDraw): the counter is blended and drawn at 16x resolution
 * (cnt*16 + fraction over dur*16: the game's own integer formula then gives the in-between alpha). owner = the struct; thr = the
 * largest counter change per step that still blends (a new fade snaps). */
int interp_more_ratio(uintptr_t owner, uint8_t *cnt, uint8_t *dur, int thr);
/* FieldClass::SceneDraw (after interp_core_scene_draw): the 64 charas' height z (+0x14) and y offset (+0x38) (jumps, stairs, take-off);
 * in the 3D view (field + view == 1) the camera tilt (int degrees) and zoom (4096 = 1.0). field = host pointer of FieldClass. */
void interp_more_field(uint8_t *field, uintptr_t owner, unsigned chara_off, unsigned oblique_off, unsigned zoom_off, unsigned view_off);
/* an int the game turns into a float at draw (the battle intro counter): note it once per draw (snapshot), then read the blended value
 * (a float, nothing written) at the instructions that use it; returns the real value when not blending or past thr */
void interp_more_note(int src, uintptr_t owner, uint8_t *addr, int thr);
float interp_more_value(int src);
/* B107: the unrounded blend of an IM_I32 value that interp_more_blend blended this render (memory holds it rounded), for the code that
 * turns that int into a float (the world map's Set3DMode: tilt, zoom, the look chara's height z). 0 = not blended this render, or memory
 * changed since: use the game's own value. */
int interp_more_exact(const void *addr, float *out);
/* the same for a camera input at its int-to-float conversion; FFD_INTERP_LOG logs memory's value and the drawn one ("cam") */
int interp_more_cam(const void *addr, const char *what, float *out);
