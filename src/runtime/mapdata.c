/* mapdata.h. The blob of a map: u32 BE size of the map part, that part (4 bytes, W, H, 13 bytes, layers ..., as edgefill.c parse_map), then the events: their
 * number, and for each a head of 0x3f bytes, the number of lines (u16) and the lines (length byte, bytes). Numbers are big-endian, tiles little-endian. */
#include "mapdata.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { const uint8_t *p, *end; int bad; } rd;
static uint32_t be(const uint8_t *p, int n) { uint32_t v = 0; while (n--) v = v << 8 | *p++; return v; }
static uint32_t num(rd *r, int n) {
    if (r->bad || r->end - r->p < n) { r->bad = 1; return 0; }
    r->p += n;
    return be(r->p - n, n);
}
static const uint8_t *take(rd *r, size_t n) {  /* n bytes, NULL = not there */
    if (r->bad || (size_t)(r->end - r->p) < n) { r->bad = 1; return NULL; }
    r->p += n;
    return r->p - n;
}

enum { HEAD = 0x3f, OP_VARIABLE = 3, OP_FLAG = 4, OP_PUT = 0x20, OP_SHOW = 0x21, OP_IF = 0x3d, OP_MAP = 0x41, OP_SHOP = 0x4f, OP_CALL = 0x66, OP_VARLIST = 0x6b, CALL_CHEST = 259, CALL_MAP = 260, CALL_INN = 264, REG_FLAG = 12, REG_KIND = 13 };
typedef struct { const uint8_t *p; int n; } line_t;  /* p[0] = the command */

static md_when when_of(const uint8_t *hd) {
    md_when w = {0};
    for (int i = 9; i <= 14; i += 5)
        if (hd[i]) { w.f[w.n].type = hd[i + 1]; w.f[w.n].id = (uint16_t)be(hd + i + 2, 2); w.f[w.n++].want = hd[i + 4] != 0; }
    w.other = hd[19] || hd[28] || hd[31] || hd[34];
    return w;
}

/* one number of a list of registers (type 2: the running call's); 0 = the line does not set it. Only the numbers asked for by name are ever looked at */
static int list_reg(line_t l, int reg, int *v) {
    if (l.n < 3 || l.p[0] != OP_VARLIST || l.p[1] != 2) return 0;
    for (int k = 0; k < l.p[2] && 3 + 6 * k + 6 <= l.n; k++)
        if ((int)be(l.p + 3 + 6 * k, 2) == reg) { *v = (int)be(l.p + 5 + 6 * k, 4); return 1; }
    return 0;
}
static int is_list(line_t l) { return l.n >= 3 && l.p[0] == OP_VARLIST && l.p[1] == 2; }
static int calls(line_t l, int ev) { return l.n >= 5 && l.p[0] == OP_CALL && !(l.p[2] & 1) && (int)be(l.p + 3, 2) == ev; }

static void *more(void *arr, int n, size_t size) {  /* room for one more; grows at 0, 8, 16, 32 ... */
    if (n && (n < 8 || n & (n - 1))) return arr;
    return realloc(arr, (n ? (size_t)n * 2 : 8) * size);
}
#define ADD(arr, n) (tmp = more((arr), (n), sizeof *(arr)), tmp ? ((arr) = tmp, memset(&(arr)[n], 0, sizeof *(arr)), &(arr)[(n)++]) : NULL)

static int chest_line(md_map *m, const uint8_t *hd, const line_t *ls, int j) {
    void *tmp;
    int flag, kind, k = j - 1;
    while (k >= 0 && !is_list(ls[k])) k--;
    if (k < 0 || !list_reg(ls[k], REG_FLAG, &flag) || !list_reg(ls[k], REG_KIND, &kind)) return 1;
    for (int i = 0; i < m->nchest; i++) if (m->chest[i].event == be(hd, 2) && m->chest[i].flag == flag) return 1;  /* a script that picks what is inside: one line for each */
    const md_when w = when_of(hd);
    for (int i = 0; i < w.n; i++) if (w.f[i].type == 3 && w.f[i].id == flag && w.f[i].want) return 1;  /* there only once it is taken: it gives nothing */
    if (kind == 1 && hd[8] == 0) return 1;  /* a script hands it over (called by others): no chest stands here; the one with this flag is on another map */
    md_chest *c = ADD(m->chest, m->nchest);
    if (!c) return 0;
    c->kind = kind == 1 && hd[8] != 4 ? MD_BOX : MD_FIND;  /* (4: a scene gives it, there is no chest to see) */
    c->x = hd[2]; c->y = hd[3]; c->event = (uint16_t)be(hd, 2); c->flag = c->one = (uint16_t)flag;
    c->when.other = w.other;
    for (int i = 0; i < w.n; i++)
        if (w.f[i].type != 3 || w.f[i].id != flag) c->when.f[c->when.n++] = w.f[i];
    return 1;
}

/* is it plainly a way? By what its script does, and for what one has to check, by its figure (docs/orch/MAP-PAGE-REVIEW.md) */
enum { OP_SAY = 0, OP_SAY2 = 1, OP_CAMERA = 0x1b, OP_BGM = 0x35, OP_STAGE = 0x64, OP_STAGE2 = 0x43, OP_PICTURE = 0x26 };
static int plain_way(const uint8_t *hd, const line_t *ls, int n) {
    static const uint8_t thing[] = {8, 99, 102, 113, 134, 151};  /* a door, a light, a lift's button, a ship's wheel, a stone, a whirl in the water */
    const int check = hd[8] == 1 || hd[8] == 8;
    int said = 0, scene = 0;
    for (int j = 0; j < n; j++) {
        if (ls[j].n < 1) continue;
        const uint8_t *p = ls[j].p;
        said += p[0] == OP_SAY;
        scene |= p[0] == OP_SAY2 || p[0] == OP_CAMERA || p[0] == OP_BGM || p[0] == OP_STAGE || p[0] == OP_STAGE2 || p[0] == OP_PICTURE || p[0] == OP_PUT || p[0] == OP_SHOW;
        for (int i = 9; check && i <= 14; i += 5)  /* it goes only once: a scene */
            if (hd[i] && !hd[i + 4] && ls[j].n >= 8 && p[0] == OP_FLAG && be(p + 2, 2) == hd[i + 1] && be(p + 4, 2) == be(hd + i + 2, 2)) return 0;
    }
    if (said > 2) return 0;
    if (hd[8] == 7) return !scene && !said && (hd[2] > 1 || hd[3] > 1);  /* (scenes wait in the corner cell: a script puts the party there) */
    if (!check) return 1;  /* stepped on */
    if (!hd[2] || !hd[3]) return 0;
    for (size_t i = 0; i < sizeof thing; i++) if (be(hd + 0x2b, 2) == thing[i]) return 1;
    return hd[7] != 0;  /* no figure: a spot */
}
static int exit_of(md_map *m, const uint8_t *hd, const line_t *ls, int n) {
    void *tmp;
    md_exit *e = NULL;
    int to = -1;  /* register 0 of the running script: a map, MD_BACK = a number only the game knows, -1 = never given */
    if (hd[8] < 1 || hd[8] == 4 || hd[8] == 5 || hd[8] > 8) return 1;  /* only what the hero touches, stands on or talks to: no script that runs by itself */
    for (int j = 0; j < n; j++) {
        const line_t l = ls[j];
        int v, go = -1;
        if (is_list(l)) { if (list_reg(l, 0, &v)) to = v; }
        else if (l.n >= 17 && l.p[0] == OP_VARIABLE && be(l.p + 3, 2) == 2 && be(l.p + 5, 2) == 0) {  /* = a number, = this map (party value 0, 1, 5), += or -= a number */
            const int kind = l.p[1], how = (int)be(l.p + 7, 2), val = (int)be(l.p + 13, 4), plain = !l.p[2] && (kind == 9 || kind == 10) && val >= 0 && val < MD_BACK;
            if (how == 0) to = plain ? val : !l.p[2] && kind == 5 && !be(l.p + 9, 2) && be(l.p + 11, 2) == 1 && val == 5 ? m->id : MD_BACK;
            else to = to >= 0 && to < MD_BACK && plain && (how == 1 || how == 2) ? how == 1 ? to + val : to - val : MD_BACK;
        }
        else if (l.n >= 4 && l.p[0] == OP_MAP && !(l.p[1] & 1)) go = (int)be(l.p + 2, 2);
        else if (calls(l, CALL_MAP)) go = to;
        if (go < 0 || go == m->id || go > MD_BACK) continue;
        if (e) { e->world |= go < 100; continue; }
        for (int i = 0; i < m->nexit; i++) if (m->exit[i].x == hd[2] && m->exit[i].y == hd[3] && m->exit[i].event == be(hd, 2)) return 1;  /* one mark an event */
        e = ADD(m->exit, m->nexit);
        if (!e) return 0;
        e->x = hd[2]; e->y = hd[3]; e->w = hd[4] ? hd[4] : 1; e->h = hd[5] ? hd[5] : 1; e->event = (uint16_t)be(hd, 2); e->to = (uint16_t)go; e->when = when_of(hd); e->plain = (uint8_t)plain_way(hd, ls, n); e->world = go < 100;
    }
    return 1;
}

/* the start script of a map in the last chapters: var5[2] = an old chapter's group; IF flag3[old] == 1; var5[2] = 255; flag3[own] <- set */
static int copies_of(md_map *m, const uint8_t *hd, const line_t *ls, int n) {
    void *tmp;
    int group = -1, old = -1, from = -1;
    if (hd[8] != 4) return 1;
    for (int j = 0; j < n; j++) {
        const line_t l = ls[j];
        if (l.n < 1) continue;
        if (l.p[0] == OP_VARIABLE && l.n >= 17 && be(l.p + 3, 2) == 5 && be(l.p + 5, 2) == 2) { group = (int)be(l.p + 13, 4); continue; }
        if (l.p[0] == OP_IF && l.n >= 24) {
            old = !l.p[1] && l.p[3] == 1 && be(l.p + 6, 2) == 3 && be(l.p + 18, 4) == 1 && !be(l.p + 22, 2) && group >= 0 && group < 255 ? (int)be(l.p + 8, 4) : -1;
            from = group;
            continue;
        }
        if (l.p[0] == OP_FLAG && l.n >= 8 && !l.p[1] && be(l.p + 2, 2) == 3 && be(l.p + 6, 2) == 1 && old >= 0 && group == 255) {
            md_copy *c = ADD(m->copy, m->ncopy);
            if (!c) return 0;
            c->flag = (uint16_t)be(l.p + 4, 2); c->old = (uint16_t)old; c->group = (uint8_t)from;
        }
        old = -1;
    }
    return 1;
}

static void trade(md_map *m, line_t l) {  /* what one can do in there. SHOP: its kind, then the title's entry */
    m->inn |= calls(l, CALL_INN);
    if (l.n < 4 || l.p[0] != OP_SHOP || m->nshop == 4) return;
    /* the counter in there lacks the mark (0x20) that lets one talk across it, and the seller stands closed in: nobody can use that shop, so the map must not name one. The inn beside it
     * works, and in the map's copy 1610 the shop opens. The only one of the 174 shops and inns with a person to talk to; tried in both versions, 12-29 */
    if (m->scen == 6 && m->id == 1600) return;
    const uint16_t t = (uint16_t)be(l.p + 2, 2);
    for (int i = 0; i < m->nshop; i++) if (m->shop[i] == t) return;
    m->shop[m->nshop++] = t;
}

static int events(md_map *m, rd *r) {
    const int n = (int)num(r, 1);
    line_t *ls = NULL;
    int cap = 0, ok = !r->bad;
    uint8_t shown[256] = {0};  /* events whose figure a script hides, shows or moves */
    struct { uint8_t is, x, y; } put[256] = {{0, 0, 0}};  /* where the start script puts it; 0, 0 = out of the way */
    for (int i = 0; ok && i < n; i++) {
        const uint8_t *hd = take(r, HEAD);
        const int nl = (int)num(r, 2);
        if (r->bad) { ok = 0; break; }
        if (nl > cap) {
            line_t *t = realloc(ls, (size_t)nl * sizeof *ls);
            if (!t) { ok = 0; break; }
            ls = t; cap = nl;
        }
        for (int j = 0; j < nl; j++) { ls[j].n = (int)num(r, 1); ls[j].p = take(r, (size_t)ls[j].n); }
        if (r->bad) { ok = 0; break; }
        for (int j = 0; ok && j < nl; j++) if (calls(ls[j], CALL_CHEST)) ok = chest_line(m, hd, ls, j);
        for (int j = 0; j < nl; j++) {
            const uint8_t *p = ls[j].p;
            trade(m, ls[j]);
            if (ls[j].n >= 3 && p[0] == OP_SHOW) shown[p[1]] = 1;
            if (ls[j].n < 7 || p[0] != OP_PUT || p[2]) continue;
            shown[p[3]] = 1;
            if (hd[8] == 4 && (p[5] || p[6]) && p[5] < m->w && p[6] < m->h) { put[p[3]].is = 1; put[p[3]].x = p[5]; put[p[3]].y = p[6]; }
        }
        ok = ok && exit_of(m, hd, ls, nl) && copies_of(m, hd, ls, nl);
    }
    for (int i = 0; i < m->nchest; i++) {
        md_chest *c = &m->chest[i];
        if (c->event > 255) continue;
        c->hides = shown[c->event];
        if (c->kind != MD_BOX || !put[c->event].is) continue;
        c->moved = 1; c->hx = c->x; c->hy = c->y; c->x = put[c->event].x; c->y = put[c->event].y;
        for (int j = 0; j < i; j++) if (m->chest[j].moved && m->chest[j].x == c->x && m->chest[j].y == c->y) { c->one = m->chest[j].one; break; }
    }
    free(ls);
    return ok;
}

static int map_read(const uint8_t *b, size_t size, md_map *m) {
    rd r = {b, b + size, 0};
    const uint32_t info = num(&r, 4);
    const uint8_t *q = take(&r, info);
    if (!q) return 0;
    rd e = r;  /* the events follow */
    r.p = q; r.end = q + info;
    q = take(&r, 4);
    if (!q) return 0;
    m->name = (int)be(q + 2, 2);
    m->w = (int16_t)num(&r, 2); m->h = (int16_t)num(&r, 2);
    m->outside = (uint16_t)num(&r, 2);
    take(&r, 11);
    const int nl = (int)num(&r, 1);
    const uint8_t *rec = take(&r, (size_t)nl * 7);
    if (r.bad || m->w <= 0 || m->h <= 0) return 0;
    const size_t cells = (size_t)m->w * (size_t)m->h;
    for (int i = 0; i < nl; i++, rec += 7) {
        if (!rec[0]) continue;
        const uint8_t *c = take(&r, 2 * cells);
        take(&r, (rec[1] ? cells : 0) + (rec[2] ? cells : 0));
        if (r.bad) return 0;
        if (m->nlayers == 8) continue;
        uint16_t *d = malloc(2 * cells);
        if (!d) return 0;
        for (size_t k = 0; k < cells; k++) d[k] = (uint16_t)(c[2 * k] | c[2 * k + 1] << 8);
        m->layer[m->nlayers].index = (uint8_t)i;
        m->layer[m->nlayers].round = (uint8_t)((rec[5] != 0) | (rec[6] != 0) << 1);
        m->layer[m->nlayers++].cell = d;
    }
    take(&r, 6);
    for (int i = 0; i < 2; i++) { m->set[i] = (int8_t)num(&r, 1); m->pal[i] = (int)num(&r, 1); }
    take(&r, 12);
    m->view3d = (int)num(&r, 1);
    return !r.bad && events(m, &e);
}

void md_free(md_map *m, int n) {
    for (int i = 0; m && i < n; i++) {
        for (int k = 0; k < m[i].nlayers; k++) free(m[i].layer[k].cell);
        free(m[i].chest); free(m[i].exit); free(m[i].copy);
    }
    free(m);
}

md_map *md_load(md_read read, void *u, int scen, int lo, int hi, int *n) {
    char name[32];
    size_t hl = 0;
    md_map *out = NULL;
    int ok = 1;
    void *tmp;
    *n = 0;
    snprintf(name, sizeof name, "mpkh%d.dat", scen);
    uint8_t *h = read(u, name, &hl);
    if (!h) return NULL;
    rd r = {h, h + hl, 0};
    take(&r, 4);
    const int cs = (int)num(&r, 1), is = (int)num(&r, 1), ls = (int)num(&r, 1), groups = (int)num(&r, 1);
    if (r.bad || cs < 1 || cs > 4 || is < 1 || is > 4 || ls < 1 || ls > 4) ok = 0;
    for (int g = 0; ok && g < groups; g++) {
        const uint32_t cnt = num(&r, cs);
        size_t at = 0, fl = 0;
        uint8_t *f = NULL;
        for (uint32_t i = 0; ok && i < cnt; i++) {
            const int id = (int)num(&r, is);
            const size_t size = num(&r, ls);
            if (r.bad) { ok = 0; break; }
            if (id >= lo && id <= hi && size) {
                if (!f) { snprintf(name, sizeof name, "mpk%d_%d.dat", scen, g); f = read(u, name, &fl); }
                md_map *m = f && at <= fl && size <= fl - at ? ADD(out, *n) : NULL;
                if (m) { m->scen = scen; m->id = id; }
                ok = m && map_read(f + at, size, m);
            }
            at += size;
        }
        free(f);
    }
    free(h);
    if (!ok || !*n) { md_free(out, *n); *n = 0; return NULL; }
    return out;
}

static int taken(const md_map *m, int flag, md_flag set, void *u) {
    if (set(u, 3, -1, flag)) return 1;
    for (int i = 0; i < m->ncopy; i++) if (m->copy[i].flag == flag && set(u, 3, m->copy[i].group, m->copy[i].old)) return 1;
    return 0;
}
int md_opened(const md_map *m, const md_chest *c, md_flag set, void *u) {
    if (taken(m, c->flag, set, u)) return 1;
    for (int i = 0; c->moved && i < m->nchest; i++) if (m->chest[i].moved && m->chest[i].one == c->one && taken(m, m->chest[i].flag, set, u)) return 1;
    return 0;
}
int md_there(const md_when *w, int here, md_flag set, void *u) {
    int r = w->other ? -1 : 1;
    for (int i = 0; i < w->n; i++) {
        if (!here && (w->f[i].type == 0 || w->f[i].type == 2)) r = -1;
        else if (set(u, w->f[i].type, -1, w->f[i].id) != w->f[i].want) return 0;
    }
    return r;
}
