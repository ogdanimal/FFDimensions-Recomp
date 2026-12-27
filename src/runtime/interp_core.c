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
 * Values: 64 chara records (+0x34 offset, +0x54 x, +0x58 y), 4 layers (+0 / +4 and the DrawMapChips scroll +0x28 / +0x2c).
 *
 * Even walking (issue 30, W 12-27; the causes and numbers: docs/decomp/EVEN-WALK.md). The game keeps these positions as whole units, and a blend rounded to
 * them moved the picture by 3, 3, 4 units in turns at 60 pictures a second (1, 2 at 120). Memory still gets the rounded value; what is missing to the exact
 * one (g_res, at most half a unit) is added where the game turns the int into a float for the draw: interp_core_res_layer in DrawMapChips,
 * interp_core_res_chara in DrawChara (both engines). Everything that reads the ints sees what it saw before.
 * The walk itself is uneven too: a tile of 32 units in N = 5 steps goes 6, 6, 7, 6, 7. The game cuts the fraction off its own sum, so walk_frac puts it
 * back: the positions between which the blend runs are the exact ones, and so are the scrolls of the layers that follow the hero (layer_fracs). */
#include "../gfx/gl1.h"
#include "pixpack.h"
#include "interp_core.h"
#include "interp_more.h"
#include "testhooks.h"
#include "ff.h"  /* ff_eng_ref_ns: monotonic ns, the fixed clock in fixed-clock runs (each engine defines it) */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void rt_log(const char *fmt, ...);

int g_interp_smooth, g_interp_log;
static int g_pinned = -2;  /* FFD_MOTION_SMOOTH: -2 not read yet, -1 not set, else 0/1 */

#define NVAL (INTERP_NCHARA * 3 + INTERP_NLAYER * 4)
static int g_render, g_stepped;

/* snapshot history (per field object) */
static uintptr_t h_field;
static int h_have;  /* 0 none, 1 cur only, 2 prev and cur, 3 old too */
static int32_t h_old[NVAL], h_prev[NVAL], h_cur[NVAL];
static int64_t t_step, t_interval = 33333333;  /* last step time, smoothed step interval (ns) */
static int64_t t_render;                        /* this render's start (ff_eng_ref_ns): the blend's present time */
static int64_t t_start;                         /* the same moment by the clock, before even_time() (the log) */
/* restore list of this render */
static uint8_t *r_addr[NVAL];
static int32_t r_val[NVAL];
static int r_n;

/* the exact positions at the two snapshots, and this render's exact drawn value minus the int in memory (0 = the int is exact) */
static double e_old[NVAL], e_prev[NVAL], e_cur[NVAL];  /* (e_old: the step before e_prev, for a picture just before its step, see even_time) */
static float g_res[NVAL];
static int g_res_on, g_view3d;
static double g_part = 64;  /* parts of a unit the exact places are rounded to */
static const uint8_t *g_chara0, *g_layers;

static int32_t rd32(const uint8_t *p) { int32_t v; memcpy(&v, p, 4); return v; }
static void wr32(uint8_t *p, int32_t v) { memcpy(p, &v, 4); }

/* MoveCharaActionOfWalk 0x3b8cbc (1.1.3 0xa6560), action +0x78 == 2: in step k (+0x44) of N (+0x68) a chara moves on each axis by
 * trunc(32 k d / N) - trunc(32 (k - 1) d / N), d = -1, 0, 1 by the direction +0x5c (s_MoveDirToMoves). So it stands rem(32 k d, N) / N past its int. Only when
 * this step's move on that axis is exactly that one: not after a teleport, a script's write, the map's edge or the seam of a looping map */
/* (action 4, a jump: MoveCharaActionOfJump 0x3b8e74 / 0xa664c, the same sum with the jump's tiles +0x8c x, +0x90 y in place of d) */
static double walk_frac(const uint8_t *rec, int axis, int32_t dq) {
    static const int8_t dir[2][8] = {{0, 0, -1, 1, -1, -1, 1, 1}, {-1, 1, 0, 0, -1, 1, -1, 1}};
    const int32_t N = rd32(rec + 0x68), t = rd32(rec + 0x5c), act = rd32(rec + 0x78);
    int32_t k = rd32(rec + 0x44);
    if ((act != 2 && act != 4) || N <= 0 || N > 4096 || t < 0 || t > 7) return 0;
    if (k > N) k = N;
    const int32_t m = 32 * (act == 2 ? dir[axis][t] : rd32(rec + (axis ? 0x90 : 0x8c)));
    if (k < 1 || k >= N || !m || m > 32 * 64 || m < -32 * 64 || dq != k * m / N - (k - 1) * m / N) return 0;
    return (double)(k * m % N) / N;
}
static int g_look = -1, g_info_sz, g_info_n;
static const uint8_t *g_info;
void interp_core_look(int idx, const uint8_t *info, int stride, int n) {
    g_look = idx >= 0 && idx < INTERP_NCHARA ? idx : -1; g_info = info; g_info_sz = stride; g_info_n = n < 0 ? 0 : n > INTERP_NLAYER ? INTERP_NLAYER : n;
}
/* the layers: scroll = trunc(S * f / 16), S = the look chara's position less half the view, f = the layer's factor (its info record +8 x, +0xc y;
 * GetScrollPosX 0x3c8af0). f = 16: the map itself, it goes with the look chara and has its fraction (at the map's edge it stands: none). Any other f (a far
 * layer): the exact S * f / 16, S from a layer with 16, when the ints agree with that and the map moves (it rests on a whole unit, as before). The drawn scroll (+0x28 / +0x2c) is that one plus whole numbers, and
 * for a layer that drifts by itself (clouds: speed +0x10 / +0x14, place +0x18 / +0x1c in 1/4096 unit, MoveScroll 0x3c908c) plus that place >> 12: it stood for some
 * steps and jumped a unit; the cut-off part belongs to it */
static void layer_fracs(const uint8_t *layers) {
    if (g_look < 0 || !g_info || !layers) return;
    for (int ax = 0; ax < 2; ax++) {
        const int c = g_look * 3 + 1 + ax, L = INTERP_NCHARA * 3 + ax;
        const double fr = e_cur[c] - h_cur[c];
        int main = -1;
        for (int l = 0; l < g_info_n; l++)
            if (rd32(g_info + (size_t)l * (size_t)g_info_sz + 8 + 4 * ax) == 16) {
                const int i = L + l * 4;
                if (h_cur[i] - h_prev[i] == h_cur[c] - h_prev[c]) e_cur[i] += fr;
                if (main < 0) main = i;
            }
        for (int l = 0; l < g_info_n; l++) {
            const int i = L + l * 4;
            const int32_t f = rd32(g_info + (size_t)l * (size_t)g_info_sz + 8 + 4 * ax);
            if (main >= 0 && h_cur[main] != h_prev[main] && f != 16 && f && f > -256 && f < 256 && (int64_t)h_cur[main] * f / 16 == h_cur[i]) e_cur[i] = e_cur[main] * f / 16;
            e_cur[i + 2] += e_cur[i] - h_cur[i];
            const uint8_t *y = layers + (size_t)l * INTERP_LAYER_SZ;
            if (rd32(y + 0x10) || rd32(y + 0x14)) e_cur[i + 2] += (rd32(y + 0x18 + 4 * ax) & 0xfff) / 4096.0;
        }
    }
}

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
    g_interp_log = e && *e ? atoi(e) : 0;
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

/* The time a picture stands for. The screen shows the pictures in even steps, but a render starts when the frame limiter wakes: a little earlier or later each
 * time, and with a changing lead before its place on the screen. With whole units nobody saw that; the exact blend would draw it (1 ms = 0.2 unit). So: the last
 * picture's time plus the pictures' own period (the median of the last five; a dropped picture counts), and only a tenth of what is left between that and the
 * clock. A late picture does not count as a new pace: the next ones are back in step. Far off, or off for four in a row (another rate, a pause, a slow
 * stretch): the clock. Recorded on a busy PC (Windows, 60 a second): 97 of 100 pictures within 3 % of an even step, 40 with the start of the render */
static int64_t even_time(int64_t now) {
    static int64_t last;
    static double t, per, d[5], noise;
    static int n, off = -1, strikes;
    if (off < 0) off = test_getenv("FFD_TEST_RAW_TIME") != NULL;  /* TEST: the start of the render, as before */
    if (off) return now;
    const double gap = (double)(now - last);
    last = now;
    if (gap <= 0 || gap > 1e8) { n = 0; per = 0; strikes = 0; noise = 0; t = (double)now; return now; }
    d[n++ % 5] = gap;
    if (n >= 10) n -= 5;
    if (n < 5) { t = (double)now; return now; }
    double s[5];
    for (int i = 0; i < 5; i++) { int j = i; for (; j > 0 && s[j - 1] > d[i]; j--) s[j] = s[j - 1]; s[j] = d[i]; }
    per = per <= 0 || fabs(s[2] - per) > 0.15 * per ? s[2] : per + (s[2] - per) * 0.05;
    double k = floor(((double)now - t) / per + 0.35);
    if (k < 1) k = 1;
    const double next = t + k * per, err = (double)now - next;
    strikes = fabs(err) > 0.25 * per ? strikes + 1 : 0;
    /* a machine that cannot hold any rate has no even step to find: the more restless the times, the closer to the clock */
    noise += (fabs(err) / per - noise) * 0.1;
    const double pull = noise < 0.08 ? 0.1 : noise > 0.2 ? 1 : 0.1 + (noise - 0.08) * 7.5;
    double v = (double)now;
    if (fabs(err) <= 0.6 * per && strikes < 4) v = next + err * pull; else strikes = 0;
    if (v > t) t = v;  /* (never back) */
    return (int64_t)t;
}
void interp_core_render_begin(void) {
    interp_core_render_end();  /* (normally already done by the host after the previous render) */
    g_render++;
    g_stepped = 0;
    t_start = ff_eng_ref_ns();
    t_render = even_time(t_start);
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
/* 1.5 ms behind the picture's time: a picture whose even time is a little before or after its step's own moment is still drawn at its place on the way
 * (place()), not held at the step */
static double blend_at(void) {
    return !t_step || t_interval <= 0 ? 1 : (double)((t_render ? t_render : ff_eng_ref_ns()) - 1500000 - t_step) / (double)t_interval;
}
float interp_core_alpha(void) {  /* for what else is blended (interp_more.c): the same moment, so that an effect stays on the one it belongs to */
    const double a = blend_at();
    return a <= 0 ? 0.0f : a >= 1 ? 1.0f : (float)a;
}

void interp_core_loadmap(void) {
    h_have = 0;
    interp_more_scene_reset();
    if (g_interp_log) rt_log("interp: r%d LoadMap (history reset)\n", g_render);
}

/* TEST FFD_TEST_INTERP_PHASE=0..1: where the pictures fall inside a logic step (the fixed test clock alone knows only 0 and the even parts of a step; a
 * player's pictures come a few ms after it: the uneven patterns of issue 30 need 0.1 to 0.25) */
static double test_phase(void) {
    static double p = -1;
    if (p < 0) { const char *e = test_getenv("FFD_TEST_INTERP_PHASE"); p = e ? atof(e) : 0; if (!(p > 0 && p < 1)) p = 0; }
    return p;
}

/* Hold to run: twice as fast makes 2.5 steps of the 5 a tile takes, so the tiles take 2 and 3 steps in turns (run_scale_frames), 16 and 10.7 units a step: a change
 * of speed at every tile. The hero and the map are drawn a little earlier in time than the rest (at most 0.4 step, 13 ms), and that earlier moment runs on so
 * that the speed stays 12.8: slower through a tile of 2 steps, faster through one of 3. Every place is still one the game made (between two steps), so turns,
 * walls, stops and the map's edge need nothing of their own. A stop or a walk uses the rest up at once. TEST FFD_TEST_RUN_RAW=1: as before */
static int g_run_walk, g_run_on;  /* the frames a tile takes at a walk, the last time running halved an odd number of them; on: the hero's tile is such a one */
void interp_core_run(int walk_frames) { g_run_on = walk_frames > 2 && (walk_frames & 1); if (g_run_on) g_run_walk = walk_frames; }
static double run_speed[3];  /* the hero's units a step: old -> prev, prev -> cur ([1], [2]); 0 = stands */
static int run_tile[3];      /* that step belongs to a tile whose steps our run halved */
static double run_lag;       /* steps the drawn moment is behind */
static void run_step(const uint8_t *rec) {  /* once a logic step: the speed of the step just made */
    const int32_t N = rd32(rec + 0x68), act = rd32(rec + 0x78);
    const int c = g_look * 3;
    const int32_t dx = h_cur[c + 1] - h_prev[c + 1], dy = h_cur[c + 2] - h_prev[c + 2];
    run_speed[1] = run_speed[2]; run_tile[1] = run_tile[2];
    run_speed[2] = act == 2 && N > 0 && (dx || dy) ? 32.0 / N : 0;
    run_tile[2] = g_run_on && act == 2 && (N == g_run_walk / 2 || N == g_run_walk / 2 + 1);
}
static double run_blend(double a, int steps) {  /* this picture's blend factor for the hero and the map */
    static double last;  /* the blend factor of the last picture */
    static int off = -1, look = -1;
    if (off < 0) off = test_getenv("FFD_TEST_RUN_RAW") != NULL;
    if (look != g_look) { look = g_look; run_lag = 0; }
    double dt = steps + a - last;
    last = a;
    if (off || g_look < 0 || h_have < 3 || steps > 1 || dt < 0 || dt > 2) { run_lag = 0; return a; }
    if (!g_run_walk || (!run_lag && !run_tile[2] && !run_tile[1])) return a;
    const double v = 64.0 / g_run_walk;
    double at = a - dt - run_lag;  /* where the last picture's moment lies, on this picture's scale: -1 .. 0 = old -> prev, 0 .. 1 = prev -> cur */
    if (at < -1) at = -1;
    while (dt > 1e-9) {
        const int k = at >= 0 ? 2 : 1;
        const double sp = run_speed[k], lag = a - dt - at;
        double rate = sp <= 0 ? 1e6 : sp > v && !run_tile[k] ? 1.25 : v / sp;  /* steps of the hero for one step of the clock */
        if (rate > 1 && lag < 1e-9) rate = 1;  /* nothing left to make up */
        double d = k == 1 ? -at / rate : dt;
        if (rate > 1 && lag / (rate - 1) < d) d = lag / (rate - 1);  /* until the rest is made up */
        if (d > dt) d = dt;
        at += d * rate; dt -= d;
        if (k == 1 && at > -1e-9) at = 0;
    }
    if (at > a) at = a;
    run_lag = a - at;
    return at;
}

/* the exact place of value i at the blend factor a: between the last two steps; a < 0: still between the two before; 1 and more: the newest */
static double place(int i, double a) {
    return a >= 1 ? e_cur[i] : a >= 0 ? e_prev[i] + (e_cur[i] - e_prev[i]) * a : e_old[i] + (e_prev[i] - e_old[i]) * (1 + a);
}

/* A looping map (world maps, 444 others): a walk over its edge goes on at the other side, a map's width away. The places before it move along by that width (the
 * nearest whole tiles), so that the step is blended like any other: the drawing takes any scroll there. It was drawn as a jump: ahead, a stop, on. The layers
 * follow when the hero goes over */
static void seam(int i) {
    const int32_t d = h_cur[i] - h_prev[i], rest = ((d % 32) + 48) % 32 - 16, w = d - rest;
    h_prev[i] += w; e_prev[i] += w; h_old[i] += w; e_old[i] += w;
}
static void seams(const uint8_t *chara0) {
    for (int c = 0; c < INTERP_NCHARA; c++) {
        const int32_t act = rd32(chara0 + (size_t)c * INTERP_CHARA_SZ + 0x78);
        if (act != 2 && act != 4) continue;
        for (int ax = 0; ax < 2; ax++) {
            const int i = c * 3 + 1 + ax;
            if (abs(h_cur[i] - h_prev[i]) < 256) continue;
            seam(i);
            if (c == g_look)
                for (int l = INTERP_NCHARA * 3 + ax; l < NVAL; l += 2)
                    if (abs(h_cur[l] - h_prev[l]) >= 64) seam(l);
        }
    }
}

float interp_core_follow(int chara, int ax, float a) {
    if (!g_res_on || h_have < 2 || !g_chara0 || !g_layers || chara < 0 || chara >= INTERP_NCHARA) return 0;
    const int l = rd32(g_chara0 + (size_t)chara * INTERP_CHARA_SZ + 8), c = chara * 3 + 1 + ax;
    if (l < 0 || l >= INTERP_NLAYER) return 0;
    const int at[2] = {c, INTERP_NCHARA * 3 + l * 4 + ax};  /* the person; the layer's plain scroll, +0 / +4 (ToScreenX 0x3b5f94) */
    double v[2];
    for (int i = 0; i < 2; i++) {
        const int k = at[i], d = h_cur[k] - h_prev[k];
        v[i] = rd32(val_addr((uint8_t *)g_chara0, (uint8_t *)g_layers, k)) + (double)g_res[k] - h_cur[k] + (d <= 32 && d >= -32 ? (double)d * (1 - a) : 0);
    }
    const double d = v[0] - v[1];
    return d < 40 && d > -40 ? (float)d : 0;
}

int interp_core_scene_draw(uintptr_t field, uint8_t *chara0, uint8_t *layers) {
    static int last_draw;  /* render of the last field draw: a gap (battle, full-screen menu) starts a new history */
    if (field != h_field || g_render != last_draw + 1) { h_field = field; h_have = 0; }
    last_draw = g_render;
    if (g_stepped || !h_have) {
        if (h_have > 1) { memcpy(h_old, h_prev, sizeof h_old); memcpy(e_old, e_prev, sizeof e_old); }
        if (h_have) memcpy(h_prev, h_cur, sizeof h_cur);
        for (int i = 0; i < NVAL; i++) { uint8_t *a = val_addr(chara0, layers, i); h_cur[i] = a ? rd32(a) : 0; }
        memcpy(e_prev, e_cur, sizeof e_cur);
        for (int i = 0; i < NVAL; i++) e_cur[i] = h_cur[i];
        if (h_have) {
            seams(chara0);
            for (int c = 0; c < INTERP_NCHARA; c++)
                for (int ax = 0; ax < 2; ax++) e_cur[c * 3 + 1 + ax] += walk_frac(chara0 + (size_t)c * INTERP_CHARA_SZ, ax, h_cur[c * 3 + 1 + ax] - h_prev[c * 3 + 1 + ax]);
            layer_fracs(layers);
            if (g_look >= 0) run_step(chara0 + (size_t)g_look * INTERP_CHARA_SZ);
        }
        h_have = h_have < 3 ? h_have + 1 : 3;
    }
    double a = rt_clock_active() ? blend_at() : (double)(ff_eng_ref_ns() - t_step) / (double)t_interval;
    a += test_phase();
    if (a < 0 && (h_have < 3 || a < -1)) a = 0;
    int blended = 0, snapped = 0;
    g_chara0 = chara0; g_layers = layers;
    g_res_on = 0;
    const int grid = pixpack_grid_on();
    /* the step the exact place is rounded to. Where one unit is a whole number of screen pixels (Pixel-perfect, some window sizes): one pixel, or the picture would
     * turn soft and sharp again in turns while the map moves. Elsewhere it is resampled anyway: 1/64 unit; the game adds multiples of 32 to these floats for the
     * corners of the tiles, so every sum is exact (no crack between two tiles) */
    const double ppu = gl1_map_ppu(), whole = floor(ppu + 0.5), part = g_part = whole >= 1 && fabs(ppu - whole) < 0.004 ? whole : 64;
    /* off or no history yet: draw the real values. A late render (a >= 1): the newest state, at its exact place */
    if (g_interp_smooth && h_have >= 2) {
        memset(g_res, 0, sizeof g_res);
        g_res_on = 1;
        const double ar = run_blend(a, g_stepped);  /* the hero's and the map's moment */
        /* Pixel grid = Sharp, on a map with pixel art (one 2010 pixel = 2 units, the tiles start at multiples of 32): the map and the hero glide with it, everybody
         * else stands on the map's pixels. All three at once cannot be had while the hero walks: a gliding map, everyone on its pixels, a hero who does not
         * tremble (EVEN-WALK.md section 5). TEST FFD_TEST_SHARP_ALL=1: the hero and the map in whole 2010 pixels too (4, 4, 2, 4, 2 units a picture at 60) */
        static int all = -1;
        if (all < 0) all = test_getenv("FFD_TEST_SHARP_ALL") != NULL;
        double look_d[2] = {0, 0};
        if (grid && all && g_look >= 0)
            for (int ax = 0; ax < 2; ax++) {
                const int c = g_look * 3 + 1 + ax;
                const double x = place(c, ar);
                look_d[ax] = 2 * floor(x / 2 + 0.5) - x;
            }
        for (int i = 0; i < NVAL; i++) {
            const int32_t p = h_prev[i], q = h_cur[i];
            const double at = i / 3 == g_look || i >= INTERP_NCHARA * 3 ? ar : a;
            const int32_t o = at < 0 ? h_old[i] : p;
            if (e_prev[i] == e_cur[i] && e_cur[i] == q && o == q) continue;  /* still */
            if (p - q > 32 || q - p > 32 || o - p > 32 || p - o > 32) { snapped++; continue; }  /* a jump: snap */
            uint8_t *ad = val_addr(chara0, layers, i);
            if (!ad || rd32(ad) != q) continue;  /* changed outside the step (a tap moved it): leave it */
            const double x = place(i, at);
            double e = floor(x * part + 0.5) / part;
            if (grid) {
                const int chara = i < INTERP_NCHARA * 3, ax = chara ? i % 3 - 1 : (i - INTERP_NCHARA * 3) % 2;
                if (chara && ax >= 0 && (i / 3 != g_look || all)) e = 2 * floor(x / 2 + 0.5);
                else if (!chara && all) e = floor(x + look_d[ax] + 0.5);
            }
            const int32_t v = (int32_t)floor(e + 0.5);
            g_res[i] = (float)(e - v);
            if (v == q) continue;
            r_addr[r_n] = ad; r_val[r_n] = q; r_n++;
            wr32(ad, v);
            blended++;
        }
    }
    if (g_interp_log) {  /* + the drawn layer 0 scroll and the clock: drawn motion against time (real-clock checks) */
        uint8_t *sx = val_addr(chara0, layers, INTERP_NCHARA * 3 + 2), *sy = val_addr(chara0, layers, INTERP_NCHARA * 3 + 3);
        rt_log("interp: r%d step %d a %.3f blended %d snapped %d L0 %d,%d t %.2f start %.3f\n", g_render, g_stepped, a, blended, snapped, sx ? rd32(sx) : 0,
               sy ? rd32(sy) : 0, (double)ff_eng_ref_ns() / 1e6, (double)t_start / 1e6);
        if (g_look >= 0) {  /* the look chara's walk and the exact drawn values (memory + what the draw adds), for tools/smoke/even-walk.sh */
            const uint8_t *rec = chara0 + (size_t)g_look * INTERP_CHARA_SZ;
            const int c = g_look * 3, l = INTERP_NCHARA * 3 + 2;
            const double on = g_res_on;
            char far[160] = ""; int k = 0;
            for (int j = 1; layers && j < INTERP_NLAYER; j++)
                k += snprintf(far + k, sizeof far - (size_t)k, " L%d %.4f %.4f", j, rd32(val_addr(chara0, layers, l + j * 4)) + on * g_res[l + j * 4], rd32(val_addr(chara0, layers, l + j * 4 + 1)) + on * g_res[l + j * 4 + 1]);
            rt_log("even: r%d step %d a %.4f look %d act %d k %d N %d x %.4f y %.4f scroll %.4f %.4f grid %d part %g lag %.3f%s\n", g_render, g_stepped, a, g_look, rd32(rec + 0x78), rd32(rec + 0x44), rd32(rec + 0x68),
                   rd32(rec + 0x54) + on * g_res[c + 1], rd32(rec + 0x58) + on * g_res[c + 2], (sx ? rd32(sx) : 0) + on * g_res[l], (sy ? rd32(sy) : 0) + on * g_res[l + 1], grid, part, run_lag, far);
        }
        if (g_interp_log > 1) {  /* =2: everybody whose place changes between two steps, one line each: the exact drawn x, y and height */
            for (int c = 0; c < INTERP_NCHARA; c++) {
                const uint8_t *rec = chara0 + (size_t)c * INTERP_CHARA_SZ;
                const int i = c * 3;
                if (h_have < 2 || (h_prev[i] == h_cur[i] && h_prev[i + 1] == h_cur[i + 1] && h_prev[i + 2] == h_cur[i + 2])) continue;
                double v[3];
                for (int j = 0; j < 3; j++) { const uint8_t *ad = val_addr(chara0, layers, i + j); v[j] = (ad ? rd32(ad) : 0) + (g_res_on ? (double)g_res[i + j] : 0); }
                rt_log("who: r%d step %d c%d act %d k %d N %d h %.4f x %.4f y %.4f\n", g_render, g_stepped, c, rd32(rec + 0x78), rd32(rec + 0x44), rd32(rec + 0x68), v[0], v[1], v[2]);
            }
        }
    }
    return blended;
}

/* the part of a unit the ints in memory lack this render: a layer's DrawMapChips scroll (axis 0 = +0x28, 1 = +0x2c) .. */
float interp_core_res_layer(int layer, int axis) {
    return g_res_on && layer >= 0 && layer < INTERP_NLAYER ? g_res[INTERP_NCHARA * 3 + layer * 4 + 2 + (axis != 0)] : 0;
}
/* .. and a chara's place on the screen: its own less its layer's (the game takes the scroll at +0 / +4 of the layer record rec +8 off the position) */
float interp_core_res_chara(const uint8_t *rec, int axis) {
    if (!g_res_on || !g_chara0 || rec < g_chara0) return 0;
    const size_t o = (size_t)(rec - g_chara0), c = o / INTERP_CHARA_SZ;
    if (o % INTERP_CHARA_SZ || c >= INTERP_NCHARA) return 0;
    const int l = rd32(rec + 8);
    float own = axis ? g_res[c * 3 + 2] : g_res[c * 3] + g_res[c * 3 + 1];
    if (axis) {  /* the height and the y offset (jumps, stairs, take-off: interp_more.c) are in the screen's y; in the 3D view the height goes its own way */
        const float dy = interp_core_res_mem(rec + 0x38) - (g_view3d ? 0 : interp_core_res_mem(rec + 0x14));
        if (dy != 0) own = (float)(floor((own + dy) * g_part + 0.5) / g_part);
    }
    return own - (g_layers && l >= 0 && l < INTERP_NLAYER ? g_res[INTERP_NCHARA * 3 + l * 4 + (axis != 0)] : 0);
}
/* .. and an int that interp_more.c blended */
float interp_core_res_mem(const uint8_t *p) {
    float v;
    return g_res_on && interp_more_exact(p, &v) ? v - (float)rd32(p) : 0;
}
void interp_core_view(int view3d) { g_view3d = view3d; }

void interp_core_render_end(void) {
    g_res_on = 0;
    interp_more_render_end();  /* M's sources (interp_more.c): their real values back too */
    while (r_n > 0) { r_n--; if (r_addr[r_n]) wr32(r_addr[r_n], r_val[r_n]); }
}
/* B153 (12-22): a block freed between the blend and the write-back above gets no write (the #21 kind of fault; not seen in play: the game
 * frees its objects in the logic step, before the draw), and a new object at its address does not inherit the history */
int interp_core_freed(uint64_t p, const void *host, size_t n) {
    const uint8_t *h = host;
    int d = interp_more_freed(p, h, n);
    for (int i = 0; i < r_n; i++) if (r_addr[i] >= h && r_addr[i] < h + n) { r_addr[i] = NULL; d++; }
    if (h_field >= p && h_field < p + n) { h_field = 0; h_have = 0; g_res_on = 0; }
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
