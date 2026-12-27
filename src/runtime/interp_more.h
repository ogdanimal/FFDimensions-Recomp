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
/* A field effect that belongs to a person or a spot of the map (the light of a torch on the wall, a sign over a head): FieldClass::MoveEffect 0x3c7a30 (1.1.3
 * 0xb0380) puts it on the screen in whole units, once a step, while people and map stand at their exact place: it trembled against them. Said once a render
 * from the field's draw; interp_more_efc then moves the whole effect by the difference. kx, ky = the view's scale. The hero's own: no difference, it stays */
void interp_more_field_effect(uintptr_t efc, int chara, float kx, float ky);
int interp_more_efc(const im_efc_t *e);
void interp_more_efc_end(void);
void interp_more_scene_reset(void);  /* a new map: every effect history goes */
/* Small things drawn by one function (12-22, B153 part 2: menu lists, the menu's page slide): up to IM_SMALL values of one object, blended before its
 * draw and put back right after it (hit tests and the next step read the real ones). All of them snap together: when one moved past its thr, when a
 * guard changed, on the first draw and after a gap. thr 0 = never between (a list under the finger). k = interp_more_small(..., &u); draw;
 * if (k) interp_more_small_end(&u). May nest (a list in a page): each call keeps its own undo */
#define IM_SMALL 6
typedef struct { int n; uint8_t *a[IM_SMALL]; uint32_t real[IM_SMALL], drawn[IM_SMALL]; } im_undo_t;
int interp_more_small(uintptr_t owner, const im_val_t *v, int n, im_undo_t *u);
void interp_more_small_end(const im_undo_t *u);
/* the item window's scroll (menu pages, shops): off under the finger and for the pad's row steps, on while it flings (MoveWidget: the speed it had
 * under the finger, less 10 % a step); while an item is carried to the edge (flag 0x20000) the window moves 8 a step */
static inline float interp_more_itemscroll_thr(uint32_t flags, int finger, float speed) { return flags & 0x20000 ? 8.0f : finger || speed == 0 ? 0.0f : 200.0f; }
/* Particles (part 4): x / y of every live particle of a manager, called for each before the manager's draw; interp_more_particles_end() after it.
 * They come from a pool without a free: it is the same one only if its life went down by exactly one step and its picture is the same. The size is
 * not blended (it is also the size of the picture area read). More than the table holds: drawn as they are */
void interp_more_particle(uintptr_t addr, uint8_t *x, uint8_t *y, int life, uint64_t tex);
int interp_more_particles_end(void);  /* how many were blended */
/* how far value i (a float) of the object was drawn from its real place this render (0 = not blended): for what we draw on top of it later */
float interp_more_small_off(uintptr_t owner, int i);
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
