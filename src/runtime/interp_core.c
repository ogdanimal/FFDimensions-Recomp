/* Motion smoothing (60 fps), the engine-neutral part: docs/decomp/ENHANCE.md section 3, approach A (guest-state interpolation).
 * Worker W, 12-11 (moved here from interp.c so 1.1.3 shares it).
 *
 * The game renders on every render() call but runs one logic step (App::run) only every 33.3 ms, so at a 60 Hz display each logic
 * state is drawn twice. Standard fixed-timestep interpolation: at FieldClass::SceneDraw entry the moving values are snapshotted once
 * per logic step (prev = the step before, cur = now); the draw then sees lerp(prev, cur, a) with a = time since the last step / the
 * step interval (fixed clock: 0 on the step render, 0.5 on the next). That shows the scene one tick late, never ahead (no overshoot
 * when walking stops; owner approved the 1-tick lag 12-11, no extrapolation). The real values are written back right after render()
 * returns (interp_core_render_end), before any touch / logic call can read them. A value is blended only if memory still holds the
 * snapshot and it moved by at most 32 (one tile): warps, map loads (LoadMap resets the history), teleports and the first field draw after a battle or a full-screen menu (no field draw on the previous render) snap. Logic state and
 * saves are never seen blended: save writes happen inside App::run, before the draw.
 * Values: 64 chara records (+0x34 offset, +0x54 x, +0x58 y), 4 layers (+0 / +4 and the DrawMapChips scroll +0x28 / +0x2c). */
#include "pixpack.h"
#include "interp_core.h"
#include "interp_more.h"
#include "ff.h"  /* ff_eng_ref_ns: monotonic ns, the fixed clock in fixed-clock runs (each engine defines it) */

#include <stdlib.h>
#include <string.h>

void rt_log(const char *fmt, ...);

int g_interp_smooth, g_interp_log;
static int g_pinned = -2;  /* FFD_MOTION_SMOOTH: -2 not read yet, -1 not set, else 0/1 */

#define NVAL (INTERP_NCHARA * 3 + INTERP_NLAYER * 4)
static int g_render, g_stepped;

/* snapshot history (per field object) */
static uintptr_t h_field;
static int h_have;  /* 0 none, 1 cur only, 2 prev and cur */
static int32_t h_prev[NVAL], h_cur[NVAL];
static int64_t t_step, t_interval = 33333333;  /* last step time, smoothed step interval (ns) */
static int64_t t_render;                        /* this render's start (ff_eng_ref_ns): the blend's present time */
/* restore list of this render */
static uint8_t *r_addr[NVAL];
static int32_t r_val[NVAL];
static int r_n;

static int32_t rd32(const uint8_t *p) { int32_t v; memcpy(&v, p, 4); return v; }
static void wr32(uint8_t *p, int32_t v) { memcpy(p, &v, 4); }

static int pinned(void) {  /* FFD_MOTION_SMOOTH: -1 not set, else 0/1 (read once, whichever of init / set comes first) */
    if (g_pinned == -2) {
        const char *m = getenv("FFD_MOTION_SMOOTH");
        g_pinned = m && *m ? *m != '0' : -1;
        if (g_pinned >= 0) rt_log("motion smoothing: %s (FFD_MOTION_SMOOTH)\n", g_pinned ? "on" : "off");
    }
    return g_pinned;
}

void interp_core_init(void) {
    const char *e = getenv("FFD_INTERP_LOG");
    g_interp_log = e && *e && *e != '0';
    if (pinned() >= 0) g_interp_smooth = g_pinned;
}

void interp_core_set(int on) {
    if (pinned() >= 0) return;
    on = !!on;
    if (on != g_interp_smooth) rt_log("motion smoothing: %s\n", on ? "on" : "off");
    g_interp_smooth = on;
}

static uint8_t *val_addr(uint8_t *chara0, uint8_t *layers, int i) {
    if (i < INTERP_NCHARA * 3) {
        static const int off[3] = {0x34, 0x54, 0x58};
        return chara0 + (size_t)(i / 3) * INTERP_CHARA_SZ + off[i % 3];
    }
    if (!layers) return NULL;
    static const int loff[4] = {0x0, 0x4, 0x28, 0x2c};
    i -= INTERP_NCHARA * 3;
    return layers + (size_t)(i / 4) * INTERP_LAYER_SZ + loff[i % 4];
}

void interp_core_render_begin(void) {
    interp_core_render_end();  /* (normally already done by the host after the previous render) */
    g_render++;
    g_stepped = 0;
    t_render = ff_eng_ref_ns();
}

/* v0.5.0 even pacing: with the quantised game clock (ff.c) a step belongs to a 33.333 ms cell, so the blend runs from the cell's start
 * over a constant interval (33.333 ms / the fast-forward rate): the time of the render that happened to step jittered by up to a frame
 * at 144-240 Hz. The fixed test clock (and FFD_CLOCK_QUANT_OFF) keep the old way: the stepping render's time, interval smoothed. */
static void pace_stats(void) {  /* TEST FFD_PACE_STATS=1: renders between logic steps and the step spacing (v0.5.0 pacing checks) */
    static int on = -1, last, gap[12], n;
    static int64_t tl; static double s1, s2;
    if (on < 0) { const char *e = getenv("FFD_PACE_STATS"); on = e && *e && *e != '0'; }
    if (!on) return;
    int64_t now = ff_eng_ref_ns();
    if (last) { int g = g_render - last; gap[g < 0 ? 0 : g > 11 ? 11 : g]++; double d = (double)(now - tl) / 1e6; s1 += d; s2 += d * d; n++; }
    last = g_render; tl = now;
    if (n >= 600) {
        double m = s1 / n, sd = s2 / n - m * m;
        rt_log("pace: %d steps, renders between steps: 1:%d 2:%d 3:%d 4:%d 5:%d 6:%d 7:%d 8:%d 9+:%d, step ms mean %.2f sd %.2f (quant %d)\n", n,
               gap[1], gap[2], gap[3], gap[4], gap[5], gap[6], gap[7], gap[8], gap[9] + gap[10] + gap[11], m, sd > 0 ? __builtin_sqrt(sd) : 0.0, rt_clock_active());
        memset(gap, 0, sizeof gap); s1 = s2 = 0; n = 0;
    }
}

void interp_core_step(void) {
    pace_stats();
    if (rt_clock_active()) {
        t_step = rt_clock_cell_start_ref_ns();
        t_interval = rt_clock_interval_ns();
        rt_clock_note_step();
    } else {
        int64_t now = ff_eng_ref_ns(), d = now - t_step;
        if (t_step && d > 1000000 && d < 200000000) t_interval = (t_interval * 3 + d) / 4;  /* smoothed (fast-forward shortens it) */
        t_step = now;
    }
    g_stepped = 1;
}

/* the blend factor of this render: 0 = the step before, 1 = the newest state (also: past the interval, or no step yet). For every
 * blended source (M's battle / UI sources read it here; the timing stays in this file) */
float interp_core_alpha(void) {
    if (!t_step || t_interval <= 0) return 1.0f;
    double a = (double)((t_render ? t_render : ff_eng_ref_ns()) - t_step) / (double)t_interval;
    return a <= 0 ? 0.0f : a >= 1 ? 1.0f : (float)a;
}

void interp_core_loadmap(void) {
    h_have = 0;
    interp_more_scene_reset();
    if (g_interp_log) rt_log("interp: r%d LoadMap (history reset)\n", g_render);
}

int interp_core_scene_draw(uintptr_t field, uint8_t *chara0, uint8_t *layers) {
    static int last_draw;  /* render of the last field draw: a gap (battle, full-screen menu) starts a new history */
    if (field != h_field || g_render != last_draw + 1) { h_field = field; h_have = 0; }
    last_draw = g_render;
    if (g_stepped || !h_have) {
        if (h_have) memcpy(h_prev, h_cur, sizeof h_cur);
        for (int i = 0; i < NVAL; i++) { uint8_t *a = val_addr(chara0, layers, i); h_cur[i] = a ? rd32(a) : 0; }
        h_have = h_have ? 2 : 1;
    }
    double a = rt_clock_active() ? (double)interp_core_alpha() : (double)(ff_eng_ref_ns() - t_step) / (double)t_interval;
    if (a <= 0) a = 0;
    int blended = 0, snapped = 0;
    /* off, no history yet, or a late render (a >= 1: the real state is the newest there is): draw the real values */
    if (g_interp_smooth && h_have == 2 && a < 1)
    for (int i = 0; i < NVAL; i++) {
        int32_t p = h_prev[i], q = h_cur[i];
        if (p == q) continue;  /* still */
        if (p - q > 32 || q - p > 32) { snapped++; continue; }  /* a jump: snap */
        uint8_t *ad = val_addr(chara0, layers, i);
        if (!ad || rd32(ad) != q) continue;  /* changed outside the step (a tap moved it): leave it */
        int32_t v = (int32_t)(p + (q - p) * a + (q > p ? 0.5 : -0.5));
        if (pixpack_grid_on()) { int32_t d = q - v; v = q - (d >= 0 ? d & ~1 : -((-d) & ~1)); }  /* W41 Pixel mode: 2-unit steps (one 2010 pixel) toward the real value */
        if (v == q) continue;
        r_addr[r_n] = ad; r_val[r_n] = q; r_n++;
        wr32(ad, v);
        blended++;
    }
    if (g_interp_log) {  /* + the drawn layer 0 scroll and the clock: drawn motion against time (real-clock checks) */
        uint8_t *sx = val_addr(chara0, layers, INTERP_NCHARA * 3 + 2), *sy = val_addr(chara0, layers, INTERP_NCHARA * 3 + 3);
        rt_log("interp: r%d step %d a %.3f blended %d snapped %d L0 %d,%d t %.2f\n", g_render, g_stepped, a, blended, snapped, sx ? rd32(sx) : 0,
               sy ? rd32(sy) : 0, (double)ff_eng_ref_ns() / 1e6);
    }
    return blended;
}

void interp_core_render_end(void) {
    interp_more_render_end();  /* M's sources (interp_more.c): their real values back too */
    while (r_n > 0) { r_n--; if (r_addr[r_n]) wr32(r_addr[r_n], r_val[r_n]); }
}
/* B153 (12-22): a block freed between the blend and the write-back above gets no write (the #21 kind of fault; not seen in play: the game
 * frees its objects in the logic step, before the draw), and a new object at its address does not inherit the history */
int interp_core_freed(uint64_t p, const void *host, size_t n) {
    const uint8_t *h = host;
    int d = interp_more_freed(p, h, n);
    for (int i = 0; i < r_n; i++) if (r_addr[i] >= h && r_addr[i] < h + n) { r_addr[i] = NULL; d++; }
    if (h_field >= p && h_field < p + n) { h_field = 0; h_have = 0; }
    return d;
}

int interp_core_render_count(void) { return g_render; }

/* v0.5.1 (M's trace 12-15): the game's own value at p during a render: interp_core_scene_draw has written blended chara / layer values into
 * game memory until interp_core_render_end, so code that judges the logic state in the same render (B68 / B97, entrance.h) reads them
 * through this: the real value for an address blended this render, else memory. */
int32_t interp_core_real32(const void *p) {
    for (int i = 0; i < r_n; i++) if (r_addr[i] == (const uint8_t *)p) return r_val[i];
    return rd32((const uint8_t *)p);
}
