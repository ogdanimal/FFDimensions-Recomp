/* Motion smoothing, more sources: see interp_more.h (v0.5.0, worker M). The timing is interp_core's (interp_core_alpha); nothing here
 * changes it. */
#include "interp_more.h"
#include "interp_core.h"

#include <string.h>

void rt_log(const char *fmt, ...);

static int g_step_seq;  /* logic steps seen (interp_more_step) */

typedef struct {
    uintptr_t owner;
    int have, n, last_render, seen_step;  /* have: 0 none, 1 cur, 2 prev + cur; seen_step: g_step_seq at the last snapshot */
    uint32_t prev[IM_MAXV], cur[IM_MAXV];
} src_t;
static src_t g_src[IM_NSRC];

static uint8_t *r_addr[IM_MAXV * 4];
static uint32_t r_val[IM_MAXV * 4];
static int r_n;

static uint32_t rd(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static void wr(uint8_t *p, uint32_t v) {
    if (r_n < (int)(sizeof r_addr / sizeof r_addr[0])) { r_addr[r_n] = p; r_val[r_n] = rd(p); r_n++; memcpy(p, &v, 4); }
}
static float f32(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static uint32_t u32(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

void interp_more_step(void) { g_step_seq++; }

/* B107: the unrounded blend of every IM_I32 value blended this render (whether or not its rounded value was written), for the code
 * that turns the int into a float (interp_more_exact); mem = what memory holds after the blend */
typedef struct { const uint8_t *a; uint32_t mem; float v; } exact_t;
static exact_t g_exact[IM_MAXV * 2];
static int g_exact_n;

void interp_more_render_end(void) {
    while (r_n > 0) { r_n--; memcpy(r_addr[r_n], &r_val[r_n], 4); }
    g_exact_n = 0;
}

int interp_more_exact(const void *addr, float *out) {
    for (int i = g_exact_n - 1; i >= 0; i--)
        if (g_exact[i].a == addr) {
            if (rd(addr) != g_exact[i].mem) return 0;  /* changed since the blend: the game's own value */
            *out = g_exact[i].v;
            return 1;
        }
    return 0;
}

int interp_more_cam(const void *addr, const char *what, float *out) {
    int ok = interp_more_exact(addr, out);
    if (g_interp_log) {
        int32_t m;
        memcpy(&m, addr, 4);
        rt_log("interp+: r%d cam %s a %.3f mem %d drawn %.4f\n", interp_core_render_count(), what, interp_core_alpha(), m, ok ? *out : (float)m);
    }
    return ok;
}

/* snapshot (once per step) and the blend factor; returns -1 when nothing may be blended this render */
static float take(src_t *s, uintptr_t owner, const im_val_t *v, int n) {
    int render = interp_core_render_count();
    if (render == s->last_render && owner == s->owner) return -1;  /* drawn twice in one render: the first call blended it */
    if (owner != s->owner || n != s->n || render != s->last_render + 1) { s->owner = owner; s->n = n; s->have = 0; }
    s->last_render = render;
    if (s->seen_step != g_step_seq || !s->have) {
        if (s->have) memcpy(s->prev, s->cur, sizeof(uint32_t) * (size_t)n);
        for (int i = 0; i < n; i++) s->cur[i] = v[i].a ? rd(v[i].a) : 0;
        s->have = s->have ? 2 : 1;
        s->seen_step = g_step_seq;
    }
    if (!g_interp_smooth || s->have < 2) return -1;
    float a = interp_core_alpha();
    return a >= 1.0f ? -1 : a;
}

int interp_more_blend(int src, uintptr_t owner, const im_val_t *v, int n) {
    if (src < 0 || src >= IM_SRC_RATIO0 || n > IM_MAXV) return 0;
    src_t *s = &g_src[src];
    float a = take(s, owner, v, n);
    if (a < 0) return 0;
    uint32_t snap_groups[8] = {0};  /* bit per group (256 groups) */
    for (int i = 0; i < n; i++) {
        if (s->prev[i] == s->cur[i]) continue;
        int bad = v[i].kind == IM_GUARD;
        if (!bad) {
            double d = v[i].kind == IM_F32 ? (double)f32(s->cur[i]) - f32(s->prev[i]) : (double)(int32_t)s->cur[i] - (int32_t)s->prev[i];
            bad = d > v[i].thr || -d > v[i].thr || d != d;
        }
        if (bad) snap_groups[v[i].group >> 5] |= 1u << (v[i].group & 31);
    }
    int blended = 0;
    for (int i = 0; i < n; i++) {
        uint32_t p = s->prev[i], q = s->cur[i];
        if (p == q || v[i].kind == IM_GUARD || !v[i].a) continue;
        if (snap_groups[v[i].group >> 5] >> (v[i].group & 31) & 1) continue;
        if (rd(v[i].a) != q) continue;  /* changed outside the step (a touch, a hook): leave it */
        uint32_t out;
        if (v[i].kind == IM_F32) out = u32(f32(p) + (f32(q) - f32(p)) * a);
        else {
            double x = (double)(int32_t)p + ((double)(int32_t)q - (int32_t)p) * a;
            out = (uint32_t)(int32_t)(x + (x >= 0 ? 0.5 : -0.5));
            if (g_exact_n < (int)(sizeof g_exact / sizeof g_exact[0])) g_exact[g_exact_n++] = (exact_t){v[i].a, out, (float)x};
        }
        if (out == q) continue;
        wr(v[i].a, out);
        blended++;
    }
    if (g_interp_log && blended) rt_log("interp+: r%d src %d a %.3f blended %d\n", interp_core_render_count(), src, a, blended);
    return blended;
}

int interp_more_ratio(uintptr_t owner, uint8_t *cnt, uint8_t *dur, int thr) {
    if (!cnt || !dur) return 0;
    src_t *s = NULL;  /* the slot of this struct, else the least recently drawn one */
    for (int k = IM_SRC_RATIO0; k < IM_NSRC; k++) if (g_src[k].owner == owner) { s = &g_src[k]; break; }
    if (!s) {
        s = &g_src[IM_SRC_RATIO0];
        for (int k = IM_SRC_RATIO0; k < IM_NSRC; k++) if (g_src[k].last_render < s->last_render) s = &g_src[k];
    }
    im_val_t v[2] = {{cnt, IM_I32, 0, (float)thr}, {dur, IM_GUARD, 0, 0}};
    float a = take(s, owner, v, 2);
    if (a < 0) return 0;
    int32_t p = (int32_t)s->prev[0], q = (int32_t)s->cur[0], d = (int32_t)s->cur[1];
    if (p == q || s->prev[1] != s->cur[1] || d <= 0 || d > (1 << 20) || q - p > thr || p - q > thr) return 0;
    if ((int32_t)rd(cnt) != q || (int32_t)rd(dur) != d) return 0;
    double x = ((double)p + (double)(q - p) * a) * 16.0;
    wr(cnt, (uint32_t)(int32_t)(x + 0.5));
    wr(dur, (uint32_t)(d * 16));
    if (g_interp_log) rt_log("interp+: r%d fade %#lx a %.3f cnt %d->%d (x16 %d/%d)\n", interp_core_render_count(), (unsigned long)owner, a, p, q,
                             (int)(x + 0.5), d * 16);
    return 1;
}

void interp_more_field(uint8_t *field, uintptr_t owner, unsigned chara_off, unsigned oblique_off, unsigned zoom_off, unsigned view_off) {
    if (!field) return;
    static im_val_t v[INTERP_NCHARA * 2];
    for (int i = 0; i < INTERP_NCHARA; i++) {
        uint8_t *r = field + chara_off + (size_t)i * INTERP_CHARA_SZ;
        v[2 * i] = (im_val_t){r + 0x14, IM_I32, (uint8_t)i, 32};      /* height z: hop parabola, +-32/N per step on stairs / take-off */
        v[2 * i + 1] = (im_val_t){r + 0x38, IM_I32, (uint8_t)i, 32};  /* pixel offset y (script) */
    }
    interp_more_blend(IM_SRC_FIELDZ, owner, v, INTERP_NCHARA * 2);
    uint32_t view;
    memcpy(&view, field + view_off, 4);
    if (view == 1) {  /* the world map's 3D view: Set3DMode reads both at every draw */
        im_val_t w[3] = {{field + oblique_off, IM_I32, 0, 30}, {field + zoom_off, IM_I32, 0, 8192}, {field + view_off, IM_GUARD, 0, 0}};
        interp_more_blend(IM_SRC_WMAP, owner, w, 3);
    }
}

static float g_value[IM_NSRC];
void interp_more_note(int src, uintptr_t owner, uint8_t *addr, int thr) {
    if (src < 0 || src >= IM_SRC_RATIO0 || !addr) return;
    src_t *s = &g_src[src];
    if (s->last_render == interp_core_render_count() && s->owner == owner) return;  /* already noted this render: keep its value */
    im_val_t v = {addr, IM_I32, 0, (float)thr};
    float a = take(s, owner, &v, 1);
    int32_t p = (int32_t)s->prev[0], q = (int32_t)s->cur[0], now;
    memcpy(&now, addr, 4);
    g_value[src] = (float)now;
    if (a < 0 || p == q || now != q || q - p > thr || p - q > thr) return;
    g_value[src] = (float)p + (float)(q - p) * a;
    if (g_interp_log) rt_log("interp+: r%d value src %d a %.3f %d->%d = %.3f\n", interp_core_render_count(), src, a, p, q, g_value[src]);
}
float interp_more_value(int src) { return src >= 0 && src < IM_NSRC ? g_value[src] : 0; }
