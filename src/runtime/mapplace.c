/* See mapplace.h. */
#include "mapplace.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WORLD_MAPS = 100, HALF = 50, ALIKE = 80, OWN_NAMES = 11, TOP = 1000 };  /* maps below 100 are the worlds; ALIKE: per cent of the tiles; chapter 11 */

/* ---- the names ---- */
int mp_names_read(mp_names *o, md_read read, void *u) {
    size_t len = 0, at, end;
    memset(o, 0, sizeof *o);
    uint8_t *f = read(u, "system_message.dat", &len);
    if (!f) return 0;
    if (len < 64) { free(f); return 0; }
#define LE32(p) ((size_t)(p)[0] | (size_t)(p)[1] << 8 | (size_t)(p)[2] << 16 | (size_t)(p)[3] << 24)
    at = LE32(f + 4 + 4 * 10); end = LE32(f + 4 + 4 * 11);
    if (end > len || at > end || end - at < 2) { free(f); return 0; }
    const int n = f[at] << 8 | f[at + 1];
    const char **name = calloc((size_t)n + 1, sizeof *name);
    at += 2;
    for (int i = 0; name && i < n; i++)
        for (int l = 0; l < 6; l++) {  /* six languages, English the second: length (u16 BE), text, 0 */
            const size_t s = end - at >= 3 ? (size_t)(f[at] << 8 | f[at + 1]) : end;
            if (s > end - at || end - at - s < 3 || f[at + 2 + s]) { free(name); free(f); return 0; }
            if (l == 1) name[i] = (const char *)f + at + 2;
            at += 3 + s;
        }
    if (!name) { free(f); return 0; }
    o->file = f; o->n = n; o->name = name;
    return 1;
}
void mp_names_free(mp_names *o) { free(o->file); free(o->name); memset(o, 0, sizeof *o); }
int mp_floor(const char *s, int *base) {
    const int n = (int)strlen(s);
    static const char top[] = " Top Floor";
    if (n > (int)sizeof top - 1 && !strcmp(s + n - (sizeof top - 1), top)) { *base = n - (int)(sizeof top - 1); return TOP; }
    if (!strcmp(s, top + 1)) { *base = 0; return TOP; }
    int i = n - 1, v = 0, mul = 1;
    if (i > 0 && s[i] == 'F') {
        for (i--; i >= 0 && s[i] >= '0' && s[i] <= '9' && mul < 1000; i--, mul *= 10) v += (s[i] - '0') * mul;
        const int under = i >= 0 && s[i] == 'B';
        i -= under;
        if (v && (i < 0 || s[i] == ' ')) { while (i > 0 && s[i - 1] == ' ') i--; *base = i < 0 ? 0 : i; return under ? -v : v; }
    }
    const char *c = strchr(s, ':');
    *base = c ? (int)(c - s) : n;
    while (*base > 0 && s[*base - 1] == ' ') --*base;
    return 0;
}
const char *mp_part(const char *s, int has_floor) {
    const char *dash = strstr(s, " - "), *p = s;
    if (!has_floor) return s;
    if (dash) return dash + 3;
    for (const char *c = s; *c; c++) {
        if (*c == ' ' && c[1]) p = c + 1;
        else if (!strncmp(c, "\xe3\x80\x80", 3) && c[3]) p = c + 3;  /* the wide space of Japanese and Chinese */
    }
    return p;
}

/* ---- the maps that belong together ---- */
typedef struct { const md_map *all; int n; const mp_names *names; } ctx;
static const char *english(const ctx *c, const md_map *m) { return m->name > 0 && m->name < c->names->n ? c->names->name[m->name] : ""; }
static int base_is(const ctx *c, const md_map *a, const md_map *b) {
    int x, y;
    const char *s = english(c, a), *t = english(c, b);
    mp_floor(s, &x); mp_floor(t, &y);
    return !x || !y || (x == y && !strncmp(s, t, (size_t)x));  /* (1.1.3 often says only "B3F": that belongs to its neighbours) */
}
static int could(const ctx *c, const md_map *m) { return m->id >= WORLD_MAPS && m->id < 9999 && !m->view3d && english(c, m)[0]; }
/* the game left the name of its Challenge Dungeons empty (jobtext.c fills it in for the player): such maps of one hundred are a place too */
static int blank(const ctx *c, const md_map *m) { return m->id >= WORLD_MAPS && m->id < 9999 && !m->view3d && m->name > 0 && m->name < c->names->n && !english(c, m)[0]; }
static int together(const ctx *c, const md_map *a, const md_map *b, int halves) {
    if (blank(c, a)) return blank(c, b) && a->id / 100 == b->id / 100;
    if (!could(c, b) || a->id / 100 != b->id / 100) return 0;
    if (a->scen == OWN_NAMES) return base_is(c, a, b);
    return !halves || a->id % 100 / HALF == b->id % 100 / HALF;
}
static int two_halves(const ctx *c, int hundred) {  /* no name of the first half is one of the second's */
    int lo = 0, hi = 0;
    for (int i = 0; i < c->n; i++) {
        const md_map *a = &c->all[i];
        if (a->id / 100 != hundred || !could(c, a)) continue;
        if (a->id % 100 >= HALF) { hi = 1; continue; }
        lo = 1;
        for (int j = 0; j < c->n; j++) { const md_map *b = &c->all[j]; if (b->id / 100 == hundred && b->id % 100 >= HALF && could(c, b) && base_is(c, a, b)) return 0; }
    }
    return lo && hi;
}
static int copies(const md_map *a, const md_map *b) {
    long n = 0, same = 0;
    if (a->name != b->name || a->w != b->w || a->h != b->h || a->nlayers != b->nlayers) return 0;
    for (int l = 0; l < a->nlayers; l++)
        for (int i = 0; i < a->w * a->h; i++) {
            const int x = a->layer[l].cell[i] & 255, y = b->layer[l].cell[i] & 255;
            if (x || y) { n++; same += x == y; }
        }
    return n && same * 100 >= n * ALIKE;
}

/* ---- where the party can walk to ---- */
static int find(const ctx *c, int id) { for (int i = 0; i < c->n; i++) if (c->all[i].id == id) return i; return -1; }
static uint8_t *walks(const ctx *c, int here, md_flag set, void *u) {
    uint8_t *to = calloc((size_t)c->n + 1, 1);
    int *st = malloc(((size_t)c->n + 1) * sizeof *st), k = 0;
    if (!to || !st) { free(to); free(st); return NULL; }
    to[here] = 1; st[k++] = here;
    while (k) {
        const md_map *m = &c->all[st[--k]];
        for (int i = 0; i < m->nexit; i++) {
            const int j = m->exit[i].to == MD_BACK || !md_there(&m->exit[i].when, m == &c->all[here], set, u) ? -1 : find(c, m->exit[i].to);
            if (j >= 0 && !to[j]) { to[j] = 1; st[k++] = j; }
        }
    }
    free(st);
    return to;
}

static const ctx *g_c;  /* (qsort has no argument of its own; one place is built at a time, on one thread) */
typedef struct { mp_area a; int order, name, floor; } item;
static int by_row(const void *x, const void *y) {
    const item *a = x, *b = y;
    if (a->order != b->order) return a->order > b->order ? -1 : 1;  /* the highest floor first; names without a floor (order <= -10000) after them, by map number */
    return a->a.map != b->a.map && a->a.copy[0] != b->a.copy[0] ? (a->a.copy[0] < b->a.copy[0] ? -1 : 1) : 0;
}
int mp_build(mp_place *o, const md_map *all, int n, int here_id, const mp_names *names, int (*seen)(void *u, int map), md_flag set, void *u) {
    const ctx c = {all, n, names};
    const int here = find(&c, here_id);
    memset(o, 0, sizeof *o);
    if (here < 0 || (!could(&c, &all[here]) && !blank(&c, &all[here]))) return 0;
    const md_map *h = &all[here];
    const int halves = two_halves(&c, h->id / 100);
    uint8_t *to = walks(&c, here, set, u);
    item *it = calloc((size_t)n + 1, sizeof *it);
    int k = 0;
    if (!to || !it) { free(to); free(it); return 0; }
    for (int i = 0; i < n; i++) {
        const md_map *m = &all[i];
        if (!together(&c, h, m, halves)) continue;
        int j = 0;
        for (; j < k; j++) {
            int same = 0;
            for (int q = 0; q < it[j].a.ncopy && !same; q++) { const int f = find(&c, it[j].a.copy[q]); same = f >= 0 && copies(&all[f], m); }
            if (same && it[j].a.ncopy < 8) break;
        }
        if (j == k) k++;
        it[j].a.copy[it[j].a.ncopy++] = m->id;
    }
    int out = 0;
    for (int j = 0; j < k; j++) {
        mp_area *a = &it[j].a;
        int best = -1, reach = 0, is_here = 0;
        for (int q = 0; q < a->ncopy; q++) {
            const int f = find(&c, a->copy[q]), was = seen(u, a->copy[q]) != 0, rank = a->copy[q] == here_id ? 4 : (to[f] ? 2 : 0) + was;
            a->known |= was; reach |= to[f]; is_here |= a->copy[q] == here_id;
            if (rank > best) { best = rank; a->map = a->copy[q]; }
        }
        if (is_here) a->known = 1;
        if (!a->known && !reach) continue;
        const md_map *m = &all[find(&c, a->map)];
        int base;
        const int fl = mp_floor(english(&c, m), &base);
        it[j].floor = fl; it[j].name = m->name; it[j].order = fl ? fl : -10000;
        it[out++] = it[j];
    }
    free(to);
    for (int j = 0; j < out; j++) {  /* names without a floor: one row a name, where its first map stands */
        if (it[j].floor) continue;
        for (int q = 0; q < out; q++) if (!it[q].floor && it[q].name == it[j].name && -10000 - it[q].a.copy[0] > it[j].order - (it[j].order == -10000 ? 20000 : 0)) it[j].order = -10000 - it[q].a.copy[0];
    }
    g_c = &c;
    qsort(it, (size_t)out, sizeof *it, by_row);
    g_c = NULL;
    o->area = calloc((size_t)out + 1, sizeof *o->area);
    o->row = calloc((size_t)out + 1, sizeof *o->row);
    if (!o->area || !o->row || !out) { free(it); mp_free(o); return 0; }
    for (int j = 0; j < out; j++) {
        if (!j || it[j].order != it[j - 1].order) {
            o->row[o->nrow] = (mp_row){.first = j, .order = it[j].order, .name = (uint16_t)it[j].name, .floor = it[j].floor != 0};
            o->nrow++;
        }
        mp_row *r = &o->row[o->nrow - 1];
        r->n++; r->known |= it[j].a.known;
        if (it[j].a.map == here_id) { o->area_here = j; o->row_here = o->nrow - 1; }
        o->area[o->narea++] = it[j].a;
    }
    free(it);
    return 1;
}
void mp_free(mp_place *o) { free(o->area); free(o->row); memset(o, 0, sizeof *o); }
