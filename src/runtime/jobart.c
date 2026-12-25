/* Dimensional Job Fiesta / any job for either side: the pictures (docs/decomp/ALLJOBS-SPEC-B162.md 3.5 on the decomp branch).
 * The game has job sheets fldchr<30..49>_<hero 0-7>, but the ten side jobs (40-49: Dragoon, Ranger, Bard, Dark Knight, Memorist, Dancer, Paladin,
 * Ninja, Seer, Magus) only for the four heroes of their own side; 41_0, 43_0, .. 49_0 are there, but they are copies of Nacht's. The other 40
 * pairs are made here, in memory, from a hero of the job's own side: the game opens the source hero's file, and its colours change.
 * Pixel mode: Jorsall1's method and touch-ups (MIT, see THIRD-PARTY.txt; the same pixels as their 40 sprites): the colours learned from the two
 *   heroes' Warrior sheets; a colour the sheets of the job share stays. Mine on top: an unclear grey stays grey.
 * 1.2.0's art: learned from the seven jobs both heroes have, in Lab; a colour nothing was learned for follows the larger colours of its hue.
 * A picture that can't be made: the source hero's own (never an empty cell). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "edgeload.h"
#include "jobart.h"
#include "testhooks.h"
#include "../third_party/stb/stb_image.h"

void rt_log(const char *fmt, ...);

#define N (JOBART_SHEET * JOBART_SHEET)
static int woman(int h) { return h == 3 || h == 5 || h == 6; }
static int source(int job, int hero) { return woman(hero) ? (job % 2 ? 5 : 3) : (job % 2 ? 4 : 0); }

int jobart_pair(const char *name, int *job, int *hero, int *strip) {
    /* exactly fldchr4<d>_<k>[_1][.dat] */
    if (!name || strncmp(name, "fldchr4", 7) || name[7] < '0' || name[7] > '9' || name[8] != '_' || name[9] < '0' || name[9] > '7') return 0;
    const char *e = name + 10;
    const int s = !strncmp(e, "_1", 2);
    if (s) e += 2;
    if (*e && strcmp(e, ".dat")) return 0;
    const int j = 40 + name[7] - '0', k = name[9] - '0';
    if ((k >= 4) == (j % 2)) return 0;  /* its own side */
    if (job) *job = j;
    if (hero) *hero = k;
    if (strip) *strip = s;
    return 1;
}

/* ---- both methods: the pixels every sheet of the job shares ---- */
static int cmp32(const void *a, const void *b) { uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b; return (x > y) - (x < y); }
static uint32_t rgb_of(const uint8_t *p) { return (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2]; }
/* keep[i] = 1: this pixel of X (the source hero's sheet) stays */
static int shared(jobart_read_fn rd, void *u, int job, int hero, const uint8_t *X, uint8_t *keep) {
    const int lo = job % 2 ? 4 : 0;
    int same[4], n = 0, w, h;
    const int men = woman(hero) && !lo;  /* Sarah is the one woman of her side: the colours the men's sheets share instead */
    for (int k = lo; k < lo + 4; k++) if (woman(k) == (men ? 0 : woman(hero))) same[n++] = k;
    uint8_t *A = rd(u, job, same[0], 0, &w, &h);
    if (!A || w != JOBART_SHEET || h != JOBART_SHEET) { free(A); return -1; }
    const uint8_t *base = men ? A : X;
    for (int i = 0; i < N; i++) keep[i] = base[4 * i + 3] > 0;
    for (int q = 1; q < n; q++) {
        uint8_t *B = rd(u, job, same[q], 0, &w, &h);
        if (B && w == JOBART_SHEET && h == JOBART_SHEET) for (int i = 0; i < N; i++) keep[i] &= !memcmp(A + 4 * i, B + 4 * i, 4);
        free(B);
    }
    if (men) {
        uint32_t *cs = malloc(N * sizeof *cs);
        int m = 0;
        if (!cs) { free(A); return -1; }
        for (int i = 0; i < N; i++) if (keep[i]) { uint32_t c = rgb_of(A + 4 * i); if (!m || cs[m - 1] != c) cs[m++] = c; }
        qsort(cs, (size_t)m, sizeof *cs, cmp32);
        for (int i = 0; i < N; i++) { uint32_t c = rgb_of(X + 4 * i); keep[i] = X[4 * i + 3] > 0 && m && bsearch(&c, cs, (size_t)m, sizeof *cs, cmp32); }
        free(cs);
    }
    free(A);
    return 0;
}
/* the different colours of the opaque pixels, in the order they come; at most cap */
typedef struct { uint32_t c; int n; } col_t;
static int find_col(const col_t *u, int n, uint32_t c) { for (int i = 0; i < n; i++) if (u[i].c == c) return i; return -1; }
static int colours_of(const uint8_t *X, col_t *u, int cap) {
    int n = 0, last = -1;
    for (int i = 0; i < N; i++) {
        if (!X[4 * i + 3]) continue;
        const uint32_t c = rgb_of(X + 4 * i);
        if (last < 0 || u[last].c != c) { last = find_col(u, n, c); if (last < 0) { if (n == cap) return -1; last = n++; u[last].c = c; u[last].n = 0; } }
        u[last].n++;
    }
    return n;
}
static void put_rgb(uint8_t *p, uint32_t c) { p[0] = (uint8_t)(c >> 16); p[1] = (uint8_t)(c >> 8); p[2] = (uint8_t)c; }
static void apply(uint8_t *X, const uint8_t *keep, const col_t *u, const uint32_t *to, int n) {
    int last = 0;
    for (int i = 0; i < N; i++) {
        if (!X[4 * i + 3] || keep[i]) continue;
        const uint32_t c = rgb_of(X + 4 * i);
        if (u[last].c != c) last = find_col(u, n, c);
        if (last < 0) { last = 0; continue; }
        put_rgb(X + 4 * i, to[last]);
    }
}

/* ---- pixel mode ---- */
enum { MAXC = 512, MAXV = 24 };
typedef struct { uint32_t c; int nv, tot; col_t v[MAXV]; } learn_t;
static int chroma(uint32_t c) { int r = c >> 16, g = c >> 8 & 255, b = c & 255, a = r > g ? r : g, z = r < g ? r : g; return (a > b ? a : b) - (z < b ? z : b); }
static uint32_t vote(const learn_t *l) {
    int best = -1;
    if (l->nv > 1 && chroma(l->c) <= 16)
        for (int i = 0; i < l->nv; i++) if (chroma(l->v[i].c) <= 16 && l->v[i].n * 10 >= l->tot && (best < 0 || l->v[i].n > l->v[best].n)) best = i;
    if (best < 0) for (int i = best = 0; i < l->nv; i++) if (l->v[i].n > l->v[best].n) best = i;
    return l->v[best].c;
}
static int head(int i) { return i / JOBART_SHEET % 50 < 27; }  /* the cells are 50 px high; the head: the top 27 rows */
uint8_t *jobart_make_pixel(jobart_read_fn rd, void *u, int job, int hero) {
    const int src = source(job, hero);
    int w, h, w2, h2, nl = 0, ok = 0;
    uint8_t *X = rd(u, job, src, 0, &w, &h), *A = NULL, *T = NULL, *keep = malloc(N), *S6 = NULL;
    learn_t *L = calloc(MAXC, sizeof *L);
    col_t *c = malloc(MAXC * sizeof *c);
    uint32_t to[MAXC];
    if (!X || !keep || !L || !c || w != JOBART_SHEET || h != JOBART_SHEET) goto out;
    A = rd(u, 30, src, 0, &w, &h);
    T = rd(u, 30, hero, 0, &w2, &h2);
    if (!A || !T || w != JOBART_SHEET || h != JOBART_SHEET || w2 != w || h2 != h) goto out;
    for (int i = 0; i < N; i++) {
        if (A[4 * i + 3] <= 127 || T[4 * i + 3] <= 127) continue;
        const uint32_t a = rgb_of(A + 4 * i), t = rgb_of(T + 4 * i);
        int k = 0;
        while (k < nl && L[k].c != a) k++;
        if (k == nl) { if (nl == MAXC) continue; L[nl++].c = a; }
        L[k].tot++;
        int v = find_col(L[k].v, L[k].nv, t);
        if (v < 0) { if (L[k].nv == MAXV) continue; v = L[k].nv++; L[k].v[v].c = t; L[k].v[v].n = 0; }
        L[k].v[v].n++;
    }
    const int n = colours_of(X, c, MAXC);
    if (!nl || n < 0 || shared(rd, u, job, hero, X, keep)) goto out;
    for (int i = 0; i < n; i++) {
        int best = 0, bd = 1 << 30;
        for (int k = 0; k < nl; k++) {
            int d = 0;
            for (int s = 0; s <= 16; s += 8) { int e = (int)(L[k].c >> s & 255) - (int)(c[i].c >> s & 255); d += e * e; }
            if (d < bd) { bd = d; best = k; }
        }
        const uint32_t v = vote(&L[best]);
        to[i] = 0;
        for (int s = 0; s <= 16; s += 8) { int e = (int)(v >> s & 255) + (int)(c[i].c >> s & 255) - (int)(L[best].c >> s & 255); to[i] |= (uint32_t)(e < 0 ? 0 : e > 255 ? 255 : e) << s; }
    }
    uint8_t *moon = NULL;
    if (hero == 3 && job == 49) {  /* Jorsall1's touch-ups: Sarah's Magus keeps the golden moon .. */
        S6 = rd(u, 49, 6, 0, &w, &h);
        if (S6 && w == JOBART_SHEET && h == JOBART_SHEET && (moon = malloc(N)))
            for (int i = 0; i < N; i++) moon[i] = X[4 * i + 3] && ((rgb_of(X + 4 * i) == 0xd9bf0e && head(i)) || rgb_of(S6 + 4 * i) == 0xd8d001);
    }
    apply(X, keep, c, to, n);
    if (hero == 5 && (job == 44 || job == 46)) {  /* .. and Alba's hair in Memorist and Paladin */
        static const uint32_t hair[][2] = {{0xe0c86b, 0xe1cf78}, {0xf7d27a, 0xfad983}, {0xafb757, 0xc3af50}, {0xafb756, 0xc3af50},
                                           {0x8f8c4a, 0x9e813f}, {0x8f8c49, 0x9e813f}, {0x55665f, 0x5d4e3f}, {0x56665e, 0x5d4e3f}};
        for (int i = 0; i < N; i++) if (X[4 * i + 3] && head(i))
            for (size_t q = 0; q < sizeof hair / sizeof *hair; q++) if (rgb_of(X + 4 * i) == hair[q][0]) { put_rgb(X + 4 * i, hair[q][1]); break; }
    }
    if (moon) for (int i = 0; i < N; i++) if (moon[i]) put_rgb(X + 4 * i, 0xd8d001);
    free(moon);
    ok = 1;
out:
    free(A); free(T); free(S6); free(keep); free(L); free(c);
    if (!ok) { free(X); X = NULL; }
    return X;
}

/* ---- 1.2.0's art ---- */
typedef struct { double l, a, b; } lab_t;
static double lin(double v) { v /= 255; return v <= .04045 ? v / 12.92 : pow((v + .055) / 1.055, 2.4); }
static double labf(double x) { return x > .008856 ? cbrt(x) : 7.787 * x + 16.0 / 116; }
static lab_t to_lab(uint32_t c) {
    const double r = lin(c >> 16), g = lin(c >> 8 & 255), b = lin(c & 255);
    const double x = labf((.4124 * r + .3576 * g + .1805 * b) / .95047), y = labf(.2126 * r + .7152 * g + .0722 * b), z = labf((.0193 * r + .1192 * g + .9505 * b) / 1.08883);
    return (lab_t){116 * y - 16, 500 * (x - y), 200 * (y - z)};
}
static double unf(double f) { const double q = f * f * f; return q > .008856 ? q : (f - 16.0 / 116) / 7.787; }
static uint32_t unlin(double v) { v = v < 0 ? 0 : v > 1 ? 1 : v; v = v <= .0031308 ? 12.92 * v : 1.055 * pow(v, 1 / 2.4) - .055; v = rint(v * 255); return v < 0 ? 0 : v > 255 ? 255 : (uint32_t)v; }
static uint32_t from_lab(lab_t q) {
    const double fy = (q.l + 16) / 116, x = unf(fy + q.a / 500) * .95047, y = unf(fy), z = unf(fy - q.b / 200) * 1.08883;
    return unlin(3.24062548 * x - 1.53720797 * y - .4986286 * z) << 16 | unlin(-.96893071 * x + 1.87575606 * y + .04151752 * z) << 8 | unlin(.05571012 * x - .20402105 * y + 1.05699594 * z);
}
/* a job sheet of the game's archive: colour numbers + 256 colours */
typedef struct { int w, h; uint8_t pal[1024], *ix; } hd_t;
static int hd_file(void *obb, const char *nm, hd_t *t) {
    size_t len = 0;
    int pw = 0, ph = 0, n = 0;
    memset(t, 0, sizeof *t);
    uint8_t *d = ffobb_read(obb, nm, &len), *px = NULL;
    if (d && len > 12) { t->w = d[8] | d[9] << 8; t->h = d[10] | d[11] << 8; px = stbi_load_from_memory(d + 12, (int)len - 12, &pw, &ph, &n, 4); }
    free(d);
    const size_t need = 1028 + (size_t)t->w * (size_t)t->h, have = (size_t)pw * (size_t)ph * 3;
    if (px && t->w > 0 && t->h > 0 && t->w <= JOBART_SHEET && t->h <= JOBART_SHEET && have > 1028 && (t->ix = calloc((size_t)t->w, (size_t)t->h)))
        for (size_t i = 4; i < need && i < have; i++) { const uint8_t v = px[i / 3 * 4 + 2 - i % 3]; if (i < 1028) t->pal[i - 4] = v; else t->ix[i - 1028] = v; }
    stbi_image_free(px);
    return t->ix ? 0 : -1;
}
static int hd_read(void *obb, int job, int hero, int strip, hd_t *t) {
    char nm[48];
    snprintf(nm, sizeof nm, "fldchr%d_%d%s.dat", job, hero, strip ? "_1" : "");
    return hd_file(obb, nm, t);
}
static uint8_t *hd_colours(hd_t t, int *w, int *h) {
    uint8_t *o = malloc((size_t)t.w * (size_t)t.h * 4);
    for (int i = 0; o && i < t.w * t.h; i++) memcpy(o + 4 * i, t.pal + 4 * t.ix[i], 4);
    free(t.ix);
    *w = t.w; *h = t.h;
    return o;
}
static uint8_t *hd_rgba(void *obb, int job, int hero, int strip, int *w, int *h) {
    hd_t t;
    return hd_read(obb, job, hero, strip, &t) ? NULL : hd_colours(t, w, h);
}
uint8_t *jobart_game_sheet(const char *name, int *w, int *h) {
    hd_t t;
    void *obb = ffobb_open(edge_obb());
    const int bad = !obb || hd_file(obb, name, &t);
    ffobb_close(obb);
    return bad ? NULL : hd_colours(t, w, h);
}
/* what the seven jobs both heroes have say: colour a of the source hero is colour t of this one, n pixels */
typedef struct { lab_t a, t; double n; } rule_t;
static struct { rule_t *r; int n, src; } g_rules[8];
static int rules(void *obb, int src, int hero) {
    static const int both[] = {30, 32, 34, 36, 37, 38, 39};
    if (g_rules[hero].r && g_rules[hero].src == src) return 0;
    free(g_rules[hero].r); g_rules[hero].r = NULL; g_rules[hero].n = 0;
    int *cnt = malloc(65536 * sizeof *cnt), cap = 0, bad = !cnt;
    rule_t *R = NULL;
    int n = 0;
    for (size_t q = 0; q < sizeof both / sizeof *both && !bad; q++) {
        hd_t A, T;
        const int ra = hd_read(obb, both[q], src, 0, &A), rt = hd_read(obb, both[q], hero, 0, &T);
        if (!ra && !rt && A.w == T.w && A.h == T.h) {
            uint8_t ca[256], ct[256];  /* the first number with this colour */
            for (int i = 0; i < 256; i++) {
                for (ca[i] = 0; memcmp(A.pal + 4 * ca[i], A.pal + 4 * i, 3); ca[i]++) {}
                for (ct[i] = 0; memcmp(T.pal + 4 * ct[i], T.pal + 4 * i, 3); ct[i]++) {}
            }
            memset(cnt, 0, 65536 * sizeof *cnt);
            for (int i = 0; i < A.w * A.h; i++) if (A.pal[4 * A.ix[i] + 3] > 200 && T.pal[4 * T.ix[i] + 3] > 200) cnt[ca[A.ix[i]] << 8 | ct[T.ix[i]]]++;
            for (int i = 0; i < 65536 && !bad; i++) {
                if (cnt[i] < 3) continue;
                if (n == cap) { rule_t *m = realloc(R, (size_t)(cap = cap ? cap * 2 : 1024) * sizeof *m); if (!m) { bad = 1; break; } R = m; }
                R[n].a = to_lab(rgb_of(A.pal + 4 * (i >> 8))); R[n].t = to_lab(rgb_of(T.pal + 4 * (i & 255))); R[n++].n = cnt[i];
            }
        }
        free(A.ix); free(T.ix);
    }
    free(cnt);
    if (bad || !n) { free(R); return -1; }
    g_rules[hero].r = R; g_rules[hero].n = n; g_rules[hero].src = src;
    return 0;
}
static double hyp(double a, double b) { return sqrt(a * a + b * b); }
static int learned(const rule_t *R, int nr, lab_t c, lab_t *out, double *w, int *k) {
    double sum = 0, max = 0, bs = -1;
    int nk = 0, b = 0;
    for (int i = 0; i < nr; i++) {
        const double dl = (R[i].a.l - c.l) * .7, da = R[i].a.a - c.a, db = R[i].a.b - c.b, d = sqrt(dl * dl + da * da + db * db);
        w[i] = d <= 11 ? R[i].n * exp(-(d / 4) * (d / 4)) : 0;
        sum += w[i];
        if (w[i] > max) max = w[i];
    }
    if (sum < 1) return 0;  /* nothing like it was learned */
    for (int i = 0; i < nr; i++) if (w[i] > max * .02) k[nk++] = i;
    #define FAR(p, q) (sqrt(pow((R[p].t.l - R[p].a.l) - (R[q].t.l - R[q].a.l), 2) + pow((R[p].t.a - R[p].a.a) - (R[q].t.a - R[q].a.a), 2) + pow((R[p].t.b - R[p].a.b) - (R[q].t.b - R[q].a.b), 2)) > 14)
    for (int i = 0; i < nk; i++) {  /* the change most of the weight agrees on */
        double s = 0;
        for (int j = 0; j < nk; j++) if (!FAR(k[i], k[j])) s += w[k[j]];
        if (s > bs) { bs = s; b = k[i]; }
    }
    lab_t m = {0, 0, 0};
    double mw = 0, stay = 0;
    for (int i = 0; i < nk; i++) {
        const rule_t *r = &R[k[i]];
        if (FAR(b, k[i])) continue;
        m.l += (r->t.l - r->a.l) * w[k[i]]; m.a += (r->t.a - r->a.a) * w[k[i]]; m.b += (r->t.b - r->a.b) * w[k[i]]; mw += w[k[i]];
    }
    #undef FAR
    m.l /= mw; m.a /= mw; m.b /= mw;
    for (int i = 0; i < nr; i++) if (hyp(R[i].t.a - R[i].a.a, R[i].t.b - R[i].a.b) <= 8) stay += w[i];
    const double move = sum - stay;
    if (hyp(m.a, m.b) <= 8 && move >= .3 * stay && !(stay >= 1000 && stay >= 2 * move)) return 0;  /* a disputed "stays" is no answer: its family decides */
    *out = (lab_t){c.l + m.l, c.a + m.a, c.b + m.b};
    return 1;
}
/* a colour nothing was learned for follows the larger learned colours of its own hue (as the importer's rule for small spots, issue #22) */
static void family(const lab_t *L, const lab_t *in, lab_t *out, const col_t *u, const uint8_t *known, int n) {
    long tot = 0;
    for (int i = 0; i < n; i++) { tot += u[i].n; out[i] = in[i]; }
    for (int i = 0; i < n; i++) {
        const double C = hyp(L[i].a, L[i].b);
        if (known[i] || L[i].l < 8 || C < 10) continue;
        long pf = 0, pu = 0;
        int big = 0, top[6], nt = 0;
        double tw[6], cmax = 1, ws = 0, sa = 0, sb = 0, sl = 0;
        for (int k = 0; k < n; k++) {
            const double ck = hyp(L[k].a, L[k].b), cs = (L[k].a * L[i].a + L[k].b * L[i].b) / fmax(ck * C, 1e-6);
            if (cs < .97 || ck < 10) continue;
            if (!known[k] && L[k].l >= 8) pu += u[k].n;
            if (hyp(in[k].a - L[k].a, in[k].b - L[k].b) <= 8) continue;
            pf += u[k].n;
            big |= u[k].n * 100L >= tot;
            const double dl = (L[k].l - L[i].l) / 15, w = u[k].n * exp(-dl * dl) + 1e-9;
            int p = nt < 6 ? nt++ : 6;
            while (p > 0 && tw[p - 1] < w) { if (p < 6) { tw[p] = tw[p - 1]; top[p] = top[p - 1]; } p--; }
            if (p < 6) { tw[p] = w; top[p] = k; }
        }
        if (!nt || !big || pf < pu) continue;  /* the learned part must be the larger one */
        for (int q = 0; q < nt; q++) {
            const int k = top[q];
            const double f = C / fmax(hyp(L[k].a, L[k].b), 1);
            sa += in[k].a * f * tw[q]; sb += in[k].b * f * tw[q]; sl += (in[k].l - L[k].l) * tw[q]; ws += tw[q];
            cmax = fmax(cmax, hyp(in[k].a, in[k].b));
        }
        sa /= ws; sb /= ws;
        const double z = fmin(1, 1.15 * cmax / fmax(hyp(sa, sb), 1e-6));
        out[i] = (lab_t){L[i].l + sl / ws * fmin(1, L[i].l / 40), sa * z, sb * z};
    }
}
static uint8_t *hd_rd(void *u, int job, int hero, int strip, int *w, int *h) { return hd_rgba(u, job, hero, strip, w, h); }
static uint8_t *make_hd(void *obb, int job, int hero) {
    const int src = source(job, hero);
    int w = 0, h = 0, ok = 0, n = 0;
    uint8_t *X = hd_rgba(obb, job, src, 0, &w, &h), *keep = malloc(N), known[MAXC];
    col_t u[MAXC];
    static lab_t L[MAXC], A[MAXC], B[MAXC];
    uint32_t to[MAXC];
    double *wt = NULL;
    int *ix = NULL;
    if (!X || !keep || w != JOBART_SHEET || h != JOBART_SHEET || rules(obb, src, hero) || (n = colours_of(X, u, MAXC)) < 0 || shared(hd_rd, obb, job, hero, X, keep)) goto out;
    wt = malloc((size_t)g_rules[hero].n * sizeof *wt);
    ix = malloc((size_t)g_rules[hero].n * sizeof *ix);
    if (!wt || !ix) goto out;
    for (int i = 0; i < n; i++) {
        L[i] = A[i] = to_lab(u[i].c);
        known[i] = L[i].l >= 8 && learned(g_rules[hero].r, g_rules[hero].n, L[i], &A[i], wt, ix);
    }
    family(L, A, B, u, known, n);
    for (int i = 0; i < n; i++) {
        const lab_t c = L[i];
        if (job == 42 && c.a < -18 && c.b > 18) B[i] = c;                    /* by eye: the Bard's leaf stays green, */
        if (job == 49 && !woman(hero) && c.b > 25 && c.b > c.a) B[i] = c;    /* the Magus' moon, hem and pumpkin golden */
        to[i] = B[i].l == c.l && B[i].a == c.a && B[i].b == c.b ? u[i].c : from_lab(B[i]);
        if (job == 47 && hero == 3) {  /* Sarah's Ninja star: gold as Diana's (blue on her blue hair can't be seen) */
            static const uint32_t star[][2] = {{0x1e2d54, 0x64520a}, {0x324575, 0x87710a}, {0x425688, 0xae951d}, {0x536799, 0xc3af51}, {0x687ba9, 0xe1cf78}};
            for (int q = 0; q < 5; q++) if (u[i].c == star[q][0]) to[i] = star[q][1];
        }
    }
    apply(X, keep, u, to, n);
    ok = 1;
out:
    free(wt); free(ix); free(keep);
    if (!ok) { free(X); X = NULL; }
    return X;
}
uint8_t *jobart_make_hd(int job, int hero) {
    void *obb = ffobb_open(edge_obb());
    uint8_t *r = obb ? make_hd(obb, job, hero) : NULL;
    if (obb) ffobb_close(obb);
    return r;
}

uint8_t *jobart_sheet(int sheet, int hero, int *w, int *h) {
    char nm[48];
    snprintf(nm, sizeof nm, "fldchr%d_%d", sheet, hero);
    if (jobart_pair(nm, NULL, NULL, NULL)) { *w = *h = JOBART_SHEET; return jobart_make_hd(sheet, hero); }
    void *obb = ffobb_open(edge_obb());
    uint8_t *px = obb ? hd_rgba(obb, sheet, hero, 0, w, h) : NULL;
    if (obb) ffobb_close(obb);
    return px;
}

/* ---- the menu strips: five poses cut from the sheet ---- */
static const uint8_t *find_pose(const uint8_t *from, const uint8_t *s, int w, int x0, int x1, int y0, int y1) {
    for (int y = 0; y + y1 - y0 < JOBART_SHEET; y++)
        for (int x = 0; x + x1 - x0 < JOBART_SHEET; x++) {
            int same = 1;
            for (int b = y0; b <= y1 && same; b++) for (int a = x0; a <= x1; a++) {
                const uint8_t *p = s + 4 * ((size_t)b * w + a), *q = from + 4 * ((size_t)(y + b - y0) * JOBART_SHEET + x + a - x0);
                if (p[3] ? memcmp(p, q, 4) != 0 : q[3] != 0) { same = 0; break; }
            }
            if (same) return from + 4 * ((size_t)y * JOBART_SHEET + x);
        }
    return NULL;
}
uint8_t *jobart_strip(const uint8_t *from, const uint8_t *made, uint8_t *s, int w, int h) {
    for (int x = 0, x0 = -1; x <= w; x++) {
        int on = 0;
        for (int y = 0; x < w && y < h && !on; y++) on = s[4 * ((size_t)y * w + x) + 3] != 0;
        if (on && x0 < 0) x0 = x;
        if (on || x0 < 0) continue;
        int y0 = h, y1 = -1;
        for (int y = 0; y < h; y++) for (int a = x0; a < x; a++) if (s[4 * ((size_t)y * w + a) + 3]) { if (y < y0) y0 = y; y1 = y; }
        const uint8_t *at = find_pose(from, s, w, x0, x - 1, y0, y1);
        for (int y = y0; y <= y1; y++) for (int a = x0; a < x; a++) {
            uint8_t *p = s + 4 * ((size_t)y * w + a);
            if (!p[3]) continue;
            if (at) { memcpy(p, made + (at - from) + 4 * ((size_t)(y - y0) * JOBART_SHEET + a - x0), 3); continue; }
            for (int i = 0; i < N; i++) if (from[4 * i + 3] && !memcmp(from + 4 * i, p, 3)) { memcpy(p, made + 4 * i, 3); break; }  /* not found: colour by colour */
        }
        x0 = -1;
    }
    return s;
}

/* ---- the engine side ---- */
static int g_want_job, g_want_hero, g_want_strip, g_want;   /* LoadCharaImage(41, 4): it opens 41_4, or 41_0 when that is not there */
static int g_job, g_hero, g_strip, g_open;                  /* the pair whose source file is being read */
void jobart_want(int image, int palette, int strip) {
    char nm[48];
    snprintf(nm, sizeof nm, "fldchr%d_%d%s", image, palette, strip ? "_1" : "");
    g_want = jobart_pair(nm, &g_want_job, &g_want_hero, &g_want_strip);
}
int jobart_open(char *name, char *pair) {
    int j, k, s;
    const int want = g_want;
    g_want = g_open = 0;
    if (!name || strncmp(name, "fldchr4", 7)) return 0;
    if (jobart_pair(name, &j, &k, &s)) { if (want && j == g_want_job) k = g_want_hero; }
    else if (want && name[7] == '0' + g_want_job - 40 && name[8] == '_') { j = g_want_job; k = g_want_hero; s = g_want_strip; }
    else return 0;
    if (strlen(name) < 10) return 0;
    g_open = 1; g_job = j; g_hero = k; g_strip = s;
    name[9] = (char)('0' + k);
    snprintf(pair, 64, "%s", name);
    name[9] = (char)('0' + source(j, k));
    return 1;
}
void jobart_done(void) { g_open = 0; }
static uint8_t *g_strips[10][8];  /* the made strips (64 KB each): the Job page asks for many at once */
void jobart_pixels(uint32_t *d, int w, int h) {
    if (!g_open) return;
    g_open = 0;
    const size_t bytes = (size_t)w * (size_t)h * 3;
    const int tw = g_strip ? 256 : JOBART_SHEET, th = g_strip ? 64 : JOBART_SHEET;
    uint8_t *raw = NULL, *made = NULL, *M = NULL, *strip = NULL;
    void *obb = NULL;
    int a, b;
    if (bytes < 1028 + (size_t)tw * (size_t)th || !(raw = malloc(bytes))) goto fail;
    for (size_t i = 0; i < bytes; i++) raw[i] = (uint8_t)(d[i / 3] >> (i % 3 * 8));
    uint8_t *pal = raw + 4, *ix = raw + 1028;
    const uint8_t *cached = g_strip ? g_strips[g_job - 40][g_hero] : NULL;
    if (!cached) {
        if (!(obb = ffobb_open(edge_obb())) || !(made = make_hd(obb, g_job, g_hero))) goto fail;
        if (g_strip) {
            uint8_t *X = hd_rgba(obb, g_job, source(g_job, g_hero), 0, &a, &b);
            strip = hd_rgba(obb, g_job, source(g_job, g_hero), 1, &a, &b);
            if (X && strip && a == tw && b == th) jobart_strip(X, made, strip, tw, th);
            else { free(strip); strip = NULL; }
            free(X);
            if (!strip) goto fail;
            cached = g_strips[g_job - 40][g_hero] = strip;
        }
    }
    M = malloc((size_t)tw * th * 4);
    if (!M) goto fail;
    memcpy(M, cached ? cached : made, (size_t)tw * th * 4);
    /* the colours go back into the 256: a number whose pixels all change the same way keeps its place, more colours take unused numbers */
    uint8_t used[256] = {0}, first[256] = {0}, now[1024];
    int to_n = 0, lost = 0;
    static struct { uint8_t from, to; uint32_t c; } more[256];
    memcpy(now, pal, 1024);
    for (int i = 0; i < tw * th; i++) used[ix[i]] = 1;
    for (int i = 0; i < tw * th; i++) {
        const uint8_t s = ix[i];
        if (!pal[4 * s + 3]) continue;
        const uint32_t c = rgb_of(M + 4 * i);
        if (!first[s]) { first[s] = 1; put_rgb(now + 4 * s, c); continue; }
        if (rgb_of(now + 4 * s) == c) continue;
        int q = 0;
        while (q < to_n && !(more[q].from == s && more[q].c == c)) q++;
        if (q == to_n) {
            int f = 255;
            while (f >= 0 && used[f]) f--;
            if (f < 0) { lost++; continue; }
            used[f] = 1;
            memcpy(now + 4 * f, pal + 4 * s, 4);
            put_rgb(now + 4 * f, c);
            more[to_n].from = s; more[to_n].to = (uint8_t)f; more[to_n++].c = c;
        }
        ix[i] = more[q].to;
    }
    memcpy(pal, now, 1024);
    for (size_t i = 0; i < bytes / 3; i++) d[i] = (d[i] & 0xff000000u) | (uint32_t)raw[3 * i + 2] << 16 | (uint32_t)raw[3 * i + 1] << 8 | raw[3 * i];
    if (test_getenv("FFD_FJ_LOG")) rt_log("jobart: fldchr%d_%d%s made (%d colours added, %d pixels lost)\n", g_job, g_hero, g_strip ? "_1" : "", to_n, lost);
    goto out;
fail:
    rt_log("jobart: fldchr%d_%d%s: the source hero's picture as it is\n", g_job, g_hero, g_strip ? "_1" : "");
out:
    if (obb) ffobb_close(obb);
    free(raw); free(made); free(M);
}
