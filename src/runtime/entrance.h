/* B68 (owner 12-14): scripted walk-ins on wide / zoomed views, a runtime rule (no table: ORCH 12-14, the scripts are game data).
 * The original 640x384 view hid an actor that a scene placed or showed just off screen and then walked in; a wider view shows it
 * standing there first. During an event, an actor that appears (or is moved) outside the original view but inside the current one is
 * not drawn until it starts walking; then it is drawn moved back along its path (slide) so it enters from outside the current view and
 * reaches its real position at the end of the first straight leg, or fades in over 12 frames when that would be more than twice as
 * fast or start off the map. Only the drawing changes (FieldClass::DrawChara): positions, timing and collision are the game's.
 * Never: the player (record 0), an actor seen in the view outside a scene, anything while the camera moves (the last 20 frames), an
 * actor the camera brings into the original view (it is then on screen in the original too). Record fields (B, 12-14; same offsets in 1.1.3): +0x74 state (4 = event
 * commands), +0x78 action (2 = walk), +0x54 / +0x58 pixel x / y, +0x50 queue slot, +0x84 next command index, +0x88 count; commands
 * 0 up, 1 down, 2 left, 3 right (one cell each), 4.. diagonals. Shared by both engines (enhance.c / enhance113.c glue). */
#pragma once
#include <math.h>
#include <string.h>
#include "testhooks.h"
#include "ff.h"  /* ff_eng_ref_ns (each engine defines it) */

#define ENT_N 64
#define ENT_FADE 12

typedef struct {
    int idx;             /* record index (0 = the player) */
    int x, y;            /* pixel position (+0x54 / +0x58) */
    int state, action;   /* +0x74 / +0x78 */
    int cmd, n1;         /* the walk command running (cmds[idx - 1]) and the cells left on its straight leg (-1 = none) */
    int relx, rely;      /* the position relative to the view's centre, units (x - layer scroll - view offset) */
    int halfw, halfh;    /* the current view's half size, units (the view offset) */
    int mapw, maph;      /* the map, pixels */
    int event;           /* an event is running */
    int door;            /* B86: it stands inside another event's step-on rect (boot 6: a map exit / door): it steps out of a door the
                          * wide view shows, so it stays as the game */
    int done;            /* B97: its scripted walk is over: the queue used up (+0x88 <= +0x84) and the last step's frames run (+0x68 <= +0x44) */
    int drawx, drawy;    /* v0.5.1: the position this render draws (motion smoothing's blend); x / y / relx / rely and the camera are the game's real
                          * values (interp_core_real32), so the decisions are the same with smoothing on or off; only the slide's fraction follows the
                          * drawn position, so the slide stays as smooth as the walk */
    int kind;            /* its kind of animation (+0xac): 1 people, 14 / 41 fire, 19 a ship's propeller ... */
    int nowhere;         /* its cell has no tile at all, or only the moving sky's */
} ent_in;

typedef struct { int skip, dx, dy, alpha; } ent_out;  /* alpha 0..256 (256 = as the game) */

typedef struct { int mode, seen, lx, ly, sx, sy, dirx, diry, e, n1, t0, before, why, walk, a0, shown; } ent_slot;  /* why: TEST, the last rejected candidate's reason */
/* mode 0 none, 1 hidden, 2 slide, 3 fade in (from alpha a0), 4 done, 5 walked out (B97: fading out, then hidden while outside the original view) */
/* frame = field renders (seen / newly: one draw per render). tick = 60-per-second steps while the field draws (Fable S2 12-15): every
 * duration (the fades, the 60 s reveal, the map-start windows, the camera window) counts ticks, so Frame rate 90-240 does not shorten
 * them; under the fixed clock (one 60 Hz frame per render) tick == frame, so those runs are unchanged. first / cam_moved / t0 are ticks. */
static struct { int map, frame, first, camx, camy, look, cam_moved, tick; int64_t tick_ref; ent_slot s[ENT_N]; } g_ent = {-1, 0, 0, 0, 0, -1, 0, 0, -1, {{0}}};

/* once per field frame; camx / camy = the camera relative to the followed character (look), so following a walk is not a camera
 * move; a scroll away from it or a new look target is (B68's "camera op") */
static inline void ent_new_frame(int map, int camx, int camy, int look) {
    g_ent.frame++;
    {   int64_t r = (ff_eng_ref_ns() * 3 + 25000000) / 50000000;  /* the reference clock in 60 Hz steps, rounded (fixed clock: the frame) */
        int64_t d = g_ent.tick_ref < 0 ? 1 : r - g_ent.tick_ref;
        if (d > 30 || d < 0) d = 1;  /* the field was not drawn for a while (a menu, a battle): one step, as the render count had it */
        g_ent.tick += (int)d; g_ent.tick_ref = r; }
    if (map != g_ent.map) { memset(g_ent.s, 0, sizeof g_ent.s); g_ent.map = map; g_ent.first = g_ent.tick; g_ent.cam_moved = g_ent.tick; }
    else if (camx != g_ent.camx || camy != g_ent.camy || look != g_ent.look) { g_ent.cam_moved = g_ent.tick;  /* TEST FFD_ENT_CAMLOG=1: every B68 camera move */
        if (test_getenv("FFD_ENT_CAMLOG")) rt_log("entcam: frame %d cam %d,%d (was %d,%d) look %d\n", g_ent.frame, camx, camy, g_ent.camx, g_ent.camy, look); }
    g_ent.camx = camx; g_ent.camy = camy; g_ent.look = look;
}
static inline int ent_cam_still(void) { return g_ent.tick - g_ent.cam_moved > 20; }  /* ORCH 12-14: nothing starts during a camera move */

static inline int ent_outside_orig(int relx, int rely) { return relx < -336 || relx > 336 || rely < -208 || rely > 208; }  /* half a cell past 320 x 192 */

/* owner, 12-28 (the great ship's propellers and fires): what a scene walks in is of these kinds (all 66 walk-ins of the scripts); anything else, a thing, is never hidden */
static inline int ent_walks_in(int kind) { return kind == 0 || kind == 1 || kind == 11 || kind == 28; }

/* the great ship's third fire (chapter 0, map 2603, event 25) stands behind a solid piece of the deck; only its last row of dots shows below it, a flat orange line, in the
 * original too (there paler). Not drawn (owner, 12-28: it looks wrong) */
static inline int ent_flat_fire(int chapter, int map, int event) { return !chapter && map == 2603 && event == 25; }

static inline ent_out ent_actor(const ent_in *a) {
    ent_out o = {0, 0, 0, 256};
    static int off = -1;  /* TEST FFD_ENTRANCE_OFF=1: the rule off (actors drawn as before v0.2.0, for before / after footage) */
    if (off < 0) off = test_getenv("FFD_ENTRANCE_OFF") != NULL;
    if (off || a->idx <= 0 || a->idx >= ENT_N) return o;
    ent_slot *s = &g_ent.s[a->idx];
    /* Fable N4: a second draw in the same frame is not new (seen in this frame or the last) */
    int newly = s->seen != g_ent.frame && s->seen != g_ent.frame - 1, jumped = !newly && (abs(a->x - s->lx) > 24 || abs(a->y - s->ly) > 24);
    s->seen = g_ent.frame;
    if (!a->event && abs(a->relx) < a->halfw + 16 && abs(a->rely) < a->halfh + 16) s->before = 1;  /* seen in the view outside a scene: never hidden */
    int px = s->lx, py = s->ly;
    s->lx = a->x; s->ly = a->y;
    int early = g_ent.tick - g_ent.first < 8;  /* the map's first frames (the camera settles; usually under the fade from black): no decision */
    /* B97 (owner 12-15, option 1): a scripted walk that ends outside the original view. The original never shows the actor standing there; a
     * wide view did (Glaive at the bottom of 0-300). It fades out over 12 frames and stays hidden while it is outside the original view of
     * the game's current camera; it fades in when that view reaches it (the camera follows the player there, a script scroll / look change),
     * as the original shows it. Not: the player, the camera's look target, a walk outside a scene. A script placing it (a jump) or showing
     * it (drawn again after a gap) or a map change clears the mark. A new walk from outside that heads into the original view (its other
     * axis already inside it) is B68's walk-in; any other walk stays hidden (the original shows none of it: 10-100's crowd walks on down
     * the right edge) until the original view reaches it. */
    int walking = a->state == 4 && a->action == 2 && !a->done;
    if (s->mode == 5) {
        int t = g_ent.tick - s->t0, cur = t >= ENT_FADE ? 0 : 256 - 256 * t / ENT_FADE;
        int wdx = a->cmd == 2 ? -1 : a->cmd == 3 ? 1 : 0, wdy = a->cmd == 0 ? -1 : a->cmd == 1 ? 1 : 0;
        int into = (wdx && a->relx * wdx < 0 && a->rely >= -208 && a->rely <= 208) || (wdy && a->rely * wdy < 0 && a->relx >= -336 && a->relx <= 336);
        if (newly || jumped) s->mode = 0;  /* placed / shown by the script: B68 decides below as for any actor */
        else if (!ent_outside_orig(a->relx, a->rely)) { s->mode = 3; s->t0 = g_ent.tick; s->a0 = cur; o.alpha = cur; s->walk = walking; return o; }
        else if (walking && !s->walk && into) {  /* a new walk into the original view: B68's walk-in (then slide / fade in) */
            s->mode = 1; s->sx = px; s->sy = py; s->t0 = g_ent.tick;
        } else { o.alpha = cur; s->walk = walking; return o; }
    }
    if (s->walk && !walking && a->done && a->state == 4 && a->event && a->idx != g_ent.look && ent_outside_orig(a->relx, a->rely) && s->mode != 1) {
        s->mode = 5; s->t0 = g_ent.tick; s->walk = 0;
        return o;  /* this frame at full alpha; the fade runs from the next */
    }
    s->walk = walking;
    /* owner, 12-28: soldiers stood in the sky beside the great ship. Scripts keep people the scene does not need in a corner of the map, on no ground at all; the original
     * view never came near them. Such a one is not drawn until it walks or the original view has reached it; then it stays as the game has it, wherever the camera goes */
    if (newly || jumped) s->shown = 0;
    if (!early && !ent_outside_orig(a->relx, a->rely)) s->shown = 1;
    if (a->nowhere && a->kind == 1 && !s->shown && a->idx != g_ent.look && ent_outside_orig(a->relx, a->rely)) {
        if (!walking) { s->mode = 1; s->sx = a->x; s->sy = a->y; s->t0 = g_ent.tick; o.skip = 1; return o; }
        s->shown = 1;  /* it sets out: a walk-in, below */
    }
    if (s->mode == 0 || s->mode == 4) {
        int autorun = a->event && g_ent.tick - g_ent.first < 30 && s->mode == 0;  /* a scene running from the map's first frames: its cast stands there */
        if (!early && a->event && (newly || jumped || autorun) && ent_outside_orig(a->relx, a->rely) && (s->before || !ent_cam_still() || a->door))
            s->why = s->before ? 1 : a->door ? 3 : 2;
        int walking_in = newly && a->state == 4 && a->action == 2 &&  /* first drawn while walking, at the view's edge: it walks in by itself */
                         (abs(a->relx) > a->halfw - 48 || abs(a->rely) > a->halfh - 48);
        if (ent_walks_in(a->kind) && !early && !s->before && !walking_in && !a->door && ent_cam_still() && a->event && (newly || jumped || autorun) && ent_outside_orig(a->relx, a->rely) &&
            abs(a->relx) < a->halfw + 16 && abs(a->rely) < a->halfh + 16) {
            s->mode = 1; s->sx = a->x; s->sy = a->y; s->t0 = g_ent.tick;
        } else return o;
    }
    if (s->mode == 1) {  /* hidden until it walks; the camera bringing it into the original view shows it as the game */
        if ((!ent_outside_orig(a->relx, a->rely) && a->x == s->sx && a->y == s->sy) || !a->event || g_ent.tick - s->t0 > 3600) {
            s->mode = 3; s->t0 = g_ent.tick; s->a0 = 0; o.alpha = 0; return o;  /* the camera brought it into the original view, the event ended or it never
                                                                       * walked in (60 s): faded in where it stands */
        }
        int moving = a->x != s->sx || a->y != s->sy;
        if (!moving) { o.skip = 1; return o; }
        (void)px; (void)py;
        int dx = a->cmd == 2 ? -1 : a->cmd == 3 ? 1 : 0, dy = a->cmd == 0 ? -1 : a->cmd == 1 ? 1 : 0;
        if (a->state != 4 || a->action != 2 || (!dx && !dy) || a->n1 < 1 || !ent_cam_still()) {  /* not a scripted straight walk, or the camera moves: shown */
            s->mode = 3; s->t0 = g_ent.tick; s->a0 = 0; o.alpha = 0; return o;
        }
        int rel = dx ? a->relx - (a->x - s->sx) : a->rely - (a->y - s->sy), dir = dx ? dx : dy, half = dx ? a->halfw : a->halfh;
        if (rel * dir >= 0) { s->mode = 4; return o; }  /* walking away from the centre: as the game */
        int e = (int)ceilf((float)(half + 24 + rel * dir) / 32.0f);
        if (e < 1) { s->mode = 4; return o; }
        s->dirx = dx; s->diry = dy; s->e = e; s->n1 = a->n1; s->t0 = g_ent.tick;
        int bx = s->sx - dx * e * 32, by = s->sy - dy * e * 32;
        s->mode = ((float)(a->n1 + e) / (float)a->n1 > 2.0f || bx < 0 || by < 0 || bx >= a->mapw || by >= a->maph) ? 3 : 2;
        s->a0 = 0;
    }
    if (s->mode == 2) {
        int p = s->dirx ? (a->drawx - s->sx) * s->dirx : (a->drawy - s->sy) * s->diry, len = s->n1 * 32;
        if (p >= len || a->state != 4) { s->mode = 4; return o; }
        float k = 1.0f - (p < 0 ? 0.0f : (float)p / (float)len);
        o.dx = -(int)lroundf((float)(s->dirx * s->e * 32) * k); o.dy = -(int)lroundf((float)(s->diry * s->e * 32) * k);
        return o;
    }
    if (s->mode == 3) {
        int t = g_ent.tick - s->t0;
        if (t >= ENT_FADE) { s->mode = 4; return o; }
        o.alpha = s->a0 + (256 - s->a0) * t / ENT_FADE;
        return o;
    }
    return o;
}
