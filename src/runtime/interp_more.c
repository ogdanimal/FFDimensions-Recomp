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

static void efc_log(void);
void interp_more_render_end(void) {
    if (g_interp_log) efc_log();
    while (r_n > 0) { r_n--; if (r_addr[r_n]) memcpy(r_addr[r_n], &r_val[r_n], 4); }
    g_exact_n = 0;
}
#define SMALL_N 32
typedef struct { uintptr_t owner; int n, have, last_render, seen_step, drawn_render; uint32_t v[2][IM_SMALL]; float off[IM_SMALL]; } small_t;
static small_t g_sm[SMALL_N];
static long g_sm_blended;

static void pt_clear(void);

/* ---- effects (interp_more.h) ---- */
#define EFC_N 32
#define EFC_L 40  /* layers per effect; the rest of a larger one is drawn as it is */
enum { EV = 14, EG = 8 };
static const uint16_t k_ev[EV] = {0x5c, 0x60, 0x64, 0x68, 0x6c, 0x70, 0x74, 0x78, 0x98, 0x9c, 0xa0, 0xa4, 0xa8, 0xac};  /* rotation, scale, colour, anchor, position */
static const float k_ethr[EV] = {45, 1, 1, 1, 1e9f, 1e9f, 1e9f, 1e9f, 96, 96, 96, 96, 96, 96};  /* a larger change per step snaps the layer */
/* a layer before its first key frame: a drawn one is caught by "visible"; a parent (others hang from it) is never visible, so without this its
 * children flew in from the effect's origin (Bahamut's Mega Flare: the star at the muzzle, 12-22) */
static const float k_ereset[EV] = {0, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0};
static const uint16_t k_eg[EG] = {0x00, 0x04, 0x08, 0x0c, 0x10, 0x14, 0x7c, 0xb0};  /* visible, type data, blend mode, the anchor flag (a byte) */
typedef struct {
    uintptr_t owner, arr;
    uint64_t data;
    int n, have, last_render, seen_step;
    float t[2], anc[2][3], v[2][EFC_L][EV];  /* [0] the step before, [1] the newest */
    uint32_t g[2][EFC_L][EG];
} efc_t;
static efc_t g_efc[EFC_N];
static struct { uint8_t *a; uint32_t v; } g_er[EFC_L * EV + 5];
static int g_er_n;
static struct { long freed, guard, back, gap, scene, start, blended; } g_est;  /* FFD_INTERP_LOG */
static void ewr(uint8_t *p, float v) { g_er[g_er_n].a = p; g_er[g_er_n].v = rd(p); g_er_n++; memcpy(p, &v, 4); }
void interp_more_efc_end(void) { while (g_er_n > 0) { g_er_n--; if (g_er[g_er_n].a) memcpy(g_er[g_er_n].a, &g_er[g_er_n].v, 4); } }
void interp_more_scene_reset(void) { for (int i = 0; i < EFC_N; i++) if (g_efc[i].owner) { g_efc[i].owner = 0; g_est.scene++; } memset(g_sm, 0, sizeof g_sm); pt_clear(); }
static struct { uintptr_t efc; int chara, render; float kx, ky; } g_fx[13];
void interp_more_field_effect(uintptr_t efc, int chara, float kx, float ky) {
    int k = 0;
    const int render = interp_core_render_count();
    while (k < 12 && g_fx[k].render == render) k++;
    g_fx[k].efc = efc; g_fx[k].chara = chara; g_fx[k].kx = kx; g_fx[k].ky = ky; g_fx[k].render = render;
}
static int efc_blend(const im_efc_t *e);
int interp_more_efc(const im_efc_t *e) {
    const int before = g_er_n, n = efc_blend(e), render = interp_core_render_count();
    if (!g_interp_smooth || before || !e->owner || !e->layers) return n;
    for (int k = 0; k < 13; k++) {
        if (g_fx[k].efc != e->owner || g_fx[k].render != render) continue;
        const float a = n ? interp_core_alpha() : 1, dx = interp_core_follow(g_fx[k].chara, 0, a) * g_fx[k].kx, dy = interp_core_follow(g_fx[k].chara, 1, a) * g_fx[k].ky;
        if (g_interp_log > 1) rt_log("fx: r%d chara %d blended %d a %.3f by %.3f %.3f\n", render, g_fx[k].chara, n, a, dx, dy);
        if (dx != 0) ewr(e->anchor, f32(rd(e->anchor)) + dx);
        if (dy != 0) ewr(e->anchor + 4, f32(rd(e->anchor + 4)) + dy);
        break;
    }
    return g_er_n;
}
static int efc_blend(const im_efc_t *e) {
    if (!g_interp_smooth || g_er_n || !e->owner || !e->layers || e->n <= 0) return 0;
    const int render = interp_core_render_count(), n = e->n < EFC_L ? e->n : EFC_L;
    efc_t *s = NULL;
    for (int i = 0; i < EFC_N; i++) if (g_efc[i].owner == e->owner) { s = &g_efc[i]; break; }
    if (!s) {  /* a free one, else the one drawn longest ago */
        s = &g_efc[0];
        for (int i = 0; i < EFC_N; i++) { if (!g_efc[i].owner) { s = &g_efc[i]; break; } if (g_efc[i].last_render < s->last_render) s = &g_efc[i]; }
        s->owner = e->owner; s->have = 0;
    }
    float t;
    memcpy(&t, e->time, 4);
    if (s->have) {
        if (s->arr != e->arr || s->data != e->data || s->n != n) { s->have = 0; g_est.guard++; }
        else if (render - s->last_render > 1) { s->have = 0; g_est.gap++; }
        else if (t < s->t[1]) { s->have = 0; g_est.back++; }
    }
    s->arr = e->arr; s->data = e->data; s->n = n; s->last_render = render;
    if (!s->have || s->seen_step != g_step_seq) {
        if (s->have) { s->t[0] = s->t[1]; memcpy(s->anc[0], s->anc[1], sizeof s->anc[0]); memcpy(s->v[0], s->v[1], sizeof s->v[0]); memcpy(s->g[0], s->g[1], sizeof s->g[0]); }
        s->t[1] = t;
        memcpy(s->anc[1], e->anchor, sizeof s->anc[1]);
        for (int l = 0; l < n; l++) {
            const uint8_t *p = e->layers + (size_t)l * 0xb4;
            for (int i = 0; i < EV; i++) memcpy(&s->v[1][l][i], p + k_ev[i], 4);
            for (int i = 0; i < EG; i++) s->g[1][l][i] = i == EG - 1 ? p[k_eg[i]] : rd(p + k_eg[i]);
        }
        s->have = s->have ? 2 : 1;
        s->seen_step = g_step_seq;
    }
    const float a = interp_core_alpha();
    if (s->have < 2 || a >= 1.0f) return 0;
    float now[3];
    memcpy(now, e->anchor, sizeof now);
    int snap = 0;
    for (int i = 0; i < 3; i++) { float d = s->anc[1][i] - s->anc[0][i]; snap |= !(d <= 96 && d >= -96) || memcmp(&now[i], &s->anc[1][i], 4); }
    for (int i = 0; i < 3 && !snap; i++) if (s->anc[0][i] != s->anc[1][i]) ewr(e->anchor + 4 * i, s->anc[0][i] + (s->anc[1][i] - s->anc[0][i]) * a);
    for (int l = 0; l < n; l++) {
        uint8_t *p = e->layers + (size_t)l * 0xb4;
        if (memcmp(s->g[0][l], s->g[1][l], sizeof s->g[0][l])) continue;
        if (!memcmp(s->v[0][l], k_ereset, sizeof k_ereset)) { g_est.start += memcmp(s->v[1][l], k_ereset, sizeof k_ereset) != 0; continue; }
        snap = 0;
        for (int i = 0; i < EV; i++) { float d = s->v[1][l][i] - s->v[0][l][i]; snap |= !(d <= k_ethr[i] && d >= -k_ethr[i]); }
        if (snap) continue;
        for (int i = 0; i < EV; i++) {
            if (s->v[0][l][i] == s->v[1][l][i] || memcmp(p + k_ev[i], &s->v[1][l][i], 4)) continue;  /* still, or changed outside the step */
            ewr(p + k_ev[i], s->v[0][l][i] + (s->v[1][l][i] - s->v[0][l][i]) * a);
        }
    }
    g_est.blended += g_er_n;
    return g_er_n;
}
/* ---- small things (interp_more.h) ---- */
float interp_more_small_off(uintptr_t owner, int i) {
    for (int k = 0; k < SMALL_N; k++) if (g_sm[k].owner == owner) return g_sm[k].drawn_render == interp_core_render_count() ? g_sm[k].off[i] : 0;
    return 0;
}
void interp_more_small_end(const im_undo_t *u) {
    for (int i = u->n - 1; i >= 0; i--) if (rd(u->a[i]) == u->drawn[i]) memcpy(u->a[i], &u->real[i], 4);  /* (written by the draw itself: that stays) */
}
int interp_more_small(uintptr_t owner, const im_val_t *v, int n, im_undo_t *u) {
    u->n = 0;
    if (!g_interp_smooth || !owner || n > IM_SMALL) return 0;
    const int render = interp_core_render_count();
    small_t *s = NULL;
    for (int i = 0; i < SMALL_N; i++) if (g_sm[i].owner == owner) { s = &g_sm[i]; break; }
    if (!s) {
        s = &g_sm[0];
        for (int i = 0; i < SMALL_N; i++) { if (!g_sm[i].owner) { s = &g_sm[i]; break; } if (g_sm[i].last_render < s->last_render) s = &g_sm[i]; }
        memset(s, 0, sizeof *s);
        s->owner = owner;
    }
    if (s->n != n || render - s->last_render > 1) s->have = 0;
    s->n = n; s->last_render = render;
    if (!s->have || s->seen_step != g_step_seq) {
        if (s->have) memcpy(s->v[0], s->v[1], sizeof s->v[0]);
        for (int i = 0; i < n; i++) s->v[1][i] = rd(v[i].a);
        s->have = s->have ? 2 : 1;
        s->seen_step = g_step_seq;
    }
    const float a = interp_core_alpha();
    if (s->have < 2 || a >= 1.0f) return 0;
    for (int i = 0; i < n; i++) {
        if (rd(v[i].a) != s->v[1][i]) return 0;  /* changed outside the step */
        if (v[i].kind == IM_GUARD) { if (s->v[0][i] != s->v[1][i]) return 0; continue; }
        float d = v[i].kind == IM_F32 ? f32(s->v[1][i]) - f32(s->v[0][i]) : (float)((int32_t)s->v[1][i] - (int32_t)s->v[0][i]);
        if (!(d <= v[i].thr && d >= -v[i].thr)) return 0;
    }
    memset(s->off, 0, sizeof s->off);
    for (int i = 0; i < n; i++) {
        if (v[i].kind == IM_GUARD || s->v[0][i] == s->v[1][i]) continue;
        uint32_t w;
        if (v[i].kind == IM_F32) { float p = f32(s->v[0][i]), c = f32(s->v[1][i]), b = p + (c - p) * a; s->off[i] = b - c; w = u32(b); }
        else { float p = (float)(int32_t)s->v[0][i], c = (float)(int32_t)s->v[1][i], b = p + (c - p) * a; s->off[i] = b - c; w = (uint32_t)(int32_t)(b < 0 ? b - 0.5f : b + 0.5f); }
        u->a[u->n] = v[i].a; u->real[u->n] = s->v[1][i]; u->drawn[u->n] = w; u->n++;
        memcpy(v[i].a, &w, 4);
    }
    s->drawn_render = render;
    g_sm_blended += u->n;
    if (g_interp_log && u->n) rt_log("interp+: r%d small %#lx: %d values, first %g -> %g drawn at %g\n", render, (long)owner & 0xffffff, u->n, v[0].kind == IM_F32 ? f32(s->v[0][0]) : (float)(int32_t)s->v[0][0],
                                     v[0].kind == IM_F32 ? f32(s->v[1][0]) : (float)(int32_t)s->v[1][0], (double)s->off[0]);
    return u->n;
}
/* ---- particles (interp_more.h) ---- */
#define PT_N 1024   /* a power of two */
#define PT_MAX 512  /* blended per draw */
typedef struct { uintptr_t a; uint64_t tex; int render, step, have, life; float v[2][2]; } pt_t;
static pt_t g_pt[PT_N];
static struct { uint8_t *a[2]; uint32_t real[2]; } g_pu[PT_MAX];
static int g_pu_n;
static void pt_clear(void) { memset(g_pt, 0, sizeof g_pt); }
static long g_pt_blended, g_pt_new, g_pt_full;
void interp_more_particle(uintptr_t addr, uint8_t *x, uint8_t *y, int life, uint64_t tex) {
    if (!g_interp_smooth || g_pu_n >= PT_MAX) return;
    const int render = interp_core_render_count();
    unsigned h = (unsigned)((addr >> 3) * 2654435761u >> 12) & (PT_N - 1);
    pt_t *s = NULL, *spare = NULL;
    for (int k = 0; k < 16; k++) {
        pt_t *e = &g_pt[(h + (unsigned)k) & (PT_N - 1)];
        if (e->a == addr) { s = e; break; }
        if (!spare && (!e->a || render - e->render > 1)) spare = e;  /* (a slot not drawn on the last render is free again) */
    }
    if (!s) {
        if (!spare) { g_pt_full++; return; }
        s = spare;
        memset(s, 0, sizeof *s);
        s->a = addr;
    }
    if (s->have && (render - s->render > 1 || s->tex != tex || (s->step == g_step_seq ? life != s->life : life != s->life - 1))) { s->have = 0; g_pt_new++; }
    s->render = render; s->tex = tex;
    if (!s->have || s->step != g_step_seq) {
        if (s->have) memcpy(s->v[0], s->v[1], sizeof s->v[0]);
        memcpy(&s->v[1][0], x, 4); memcpy(&s->v[1][1], y, 4);
        s->have = s->have ? 2 : 1;
        s->step = g_step_seq; s->life = life;
    }
    const float a = interp_core_alpha(), dx = s->v[1][0] - s->v[0][0], dy = s->v[1][1] - s->v[0][1];
    if (s->have < 2 || a >= 1.0f || !(dx <= 96 && dx >= -96 && dy <= 96 && dy >= -96)) return;
    if (memcmp(x, &s->v[1][0], 4) || memcmp(y, &s->v[1][1], 4)) return;  /* changed outside the step */
    const float nx = s->v[0][0] + dx * a, ny = s->v[0][1] + dy * a;
    g_pu[g_pu_n].a[0] = x; g_pu[g_pu_n].real[0] = rd(x); g_pu[g_pu_n].a[1] = y; g_pu[g_pu_n].real[1] = rd(y);
    g_pu_n++;
    memcpy(x, &nx, 4); memcpy(y, &ny, 4);
}
int interp_more_particles_end(void) {
    const int n = g_pu_n;
    while (g_pu_n > 0) { g_pu_n--; for (int k = 0; k < 2; k++) memcpy(g_pu[g_pu_n].a[k], &g_pu[g_pu_n].real[k], 4); }
    g_pt_blended += n;
    return n;
}
static void efc_log(void) {
    static long was;
    static long pwas;
    if (interp_core_render_count() % 600 == 0 && g_pt_blended != pwas) {
        pwas = g_pt_blended;
        rt_log("interp+: particles: %ld blended, %ld new at an old address, %ld without a slot\n", g_pt_blended, g_pt_new, g_pt_full);
    }
    long sum = g_est.freed + g_est.guard + g_est.back + g_est.gap + g_est.scene;
    if (interp_core_render_count() % 600 || !(sum + g_est.blended) || sum + g_est.blended == was) return;
    was = sum + g_est.blended;
    rt_log("interp+: effects: %ld values blended; histories dropped: %ld freed, %ld another effect, %ld time back, %ld gap, %ld new map; %ld layers started\n", g_est.blended, g_est.freed, g_est.guard, g_est.back, g_est.gap, g_est.scene, g_est.start);
}
int interp_more_freed(uint64_t p, const uint8_t *h, size_t n) {  /* the owner's history, the pending write-backs, the unrounded values */
    int d = 0;
    for (int i = 0; i < EFC_N; i++)
        if (g_efc[i].owner && ((g_efc[i].owner >= p && g_efc[i].owner < p + n) || (g_efc[i].arr >= p && g_efc[i].arr < p + n))) { g_efc[i].owner = 0; g_est.freed++; d++; }
    for (int i = 0; i < SMALL_N; i++) if (g_sm[i].owner && g_sm[i].owner >= p && g_sm[i].owner < p + n) { memset(&g_sm[i], 0, sizeof g_sm[i]); d++; }
    for (int i = 0; i < g_er_n; i++) if (g_er[i].a >= h && g_er[i].a < h + n) g_er[i].a = NULL;
    for (int k = 0; k < IM_NSRC; k++) if (g_src[k].owner >= p && g_src[k].owner < p + n) { g_src[k].owner = 0; g_src[k].have = 0; d++; }
    for (int i = 0; i < r_n; i++) if (r_addr[i] >= h && r_addr[i] < h + n) { r_addr[i] = NULL; d++; }
    for (int i = 0; i < g_exact_n; i++) if (g_exact[i].a >= h && g_exact[i].a < h + n) g_exact[i].a = NULL;
    return d;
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
    interp_core_view(view == 1);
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
