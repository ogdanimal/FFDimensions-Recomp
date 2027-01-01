/* jobgifts.h */
#include "jobgifts.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define JG_LONG 1000  /* lines: the game's longest scene that gives points has under 500; more is a strange file, and comparing takes lines x lines */
#define JG_LAST 12  /* the story ends there; 14 and 15 are read when they are there */

typedef struct { const uint8_t *p, *end; int bad; } jg_rd;
static uint32_t num(jg_rd *r, int n) {
    if (r->end - r->p < n) { r->bad = 1; r->p = r->end; return 0; }
    uint32_t v = 0;
    while (n--) v = v << 8 | *r->p++;
    return v;
}
static const uint8_t *skip(jg_rd *r, size_t n) {
    if ((size_t)(r->end - r->p) < n) { r->bad = 1; r->p = r->end; return r->end; }
    const uint8_t *q = r->p;
    r->p += n;
    return q;
}

/* one scene that gives points to a side: its script as the row of its lines' kinds, to know its copies by */
typedef struct { uint16_t scen, map; uint8_t side, amount, group, *kinds; int n; } scene;
typedef struct { scene s[JG_PLACES]; int n, full; } scenes;

static void skill(jg_story *o, int hero, int kind, int id) {
    if (hero > 7 || jg_keeps(o, hero, kind, id)) return;
    if (o->nskill == JG_SKILLS) return;
    o->skill[o->nskill].hero = (uint8_t)hero; o->skill[o->nskill].kind = (uint8_t)kind; o->skill[o->nskill++].id = (uint16_t)id;
}

static int event(jg_rd *r, int scen, int map, jg_story *o, scenes *all) {
    skip(r, 0x3f);
    const int lines = (int)num(r, 2);
    const uint8_t *first = r->p;
    int amount[2] = {0, 0};
    for (int i = 0; i < lines && !r->bad; i++) {
        const int len = (int)num(r, 1);
        const uint8_t *l = skip(r, (size_t)len);
        if (r->bad) break;
        if (len >= 4 && l[0] == 0x73 && !l[1] && l[2] < 8) amount[l[2] / 4] = l[3];  /* one hero, a plain number. (To everyone: a Mog Coin) */
        if (len >= 4 && l[0] == 0x0d && (l[3] & 3) == 1) skill(o, l[1], JG_ABILITY, l[2]);
        if (len >= 5 && l[0] == 0x0e && (l[4] & 3) == 1) skill(o, l[1], JG_SPELL, l[2] << 8 | l[3]);
    }
    if (r->bad) return -1;
    for (int k = 0; k < 2; k++) {
        if (!amount[k] || scen < 1 || scen > JG_CHAPTERS) continue;
        if (all->n == JG_PLACES) { all->full = 1; return 0; }
        scene *s = &all->s[all->n];
        *s = (scene){(uint16_t)scen, (uint16_t)map, (uint8_t)k, (uint8_t)amount[k], 0, malloc((size_t)lines), lines};
        if (!s->kinds) return -1;
        all->n++;
        const uint8_t *p = first;
        for (int i = 0; i < lines; i++) { s->kinds[i] = *p ? p[1] : 0xff; p += 1 + *p; }
    }
    return 0;
}

static int chapter(jg_read read, void *u, int scen, jg_story *o, scenes *all) {
    char name[32];
    size_t hl = 0;
    snprintf(name, sizeof name, "mpkh%d.dat", scen);
    uint8_t *h = read(u, name, &hl);
    if (!h) return scen > JG_LAST ? 0 : -1;  /* 13 isn't in the game */
    jg_rd r = {h, h + hl, 0};
    skip(&r, 4);
    const int cs = (int)num(&r, 1), is = (int)num(&r, 1), ls = (int)num(&r, 1), groups = (int)num(&r, 1);
    int bad = r.bad || cs < 1 || cs > 4 || is < 1 || is > 4 || ls < 1 || ls > 4;
    for (int g = 0; !bad && g < groups; g++) {
        const uint32_t cnt = num(&r, cs);
        size_t at = 0, fl = 0;
        snprintf(name, sizeof name, "mpk%d_%d.dat", scen, g);
        uint8_t *f = cnt ? read(u, name, &fl) : NULL;
        for (uint32_t i = 0; !bad && i < cnt; i++) {
            const int id = (int)num(&r, is);
            const size_t size = num(&r, ls);
            if (r.bad || (size && (!f || at > fl || size > fl - at))) { bad = 1; break; }
            if (size) {
                jg_rd m = {f + at, f + at + size, 0};
                skip(&m, num(&m, 4));  /* the map itself */
                for (int left = (int)num(&m, 1); left > 0 && !bad; left--) bad = event(&m, scen, id, o, all) != 0;
                if (m.bad) bad = 1;
            }
            at += size;
        }
        free(f);
    }
    free(h);
    return bad ? -1 : 0;
}

/* nearly the same script: more than 95 of 100 lines in the same order (the longest row both have) */
static int copies(const scene *a, const scene *b) {
    if (a->side != b->side || a->amount != b->amount || a->n > JG_LONG || b->n > JG_LONG) return 0;
    if (2 * 100 * (long)(a->n < b->n ? a->n : b->n) <= 95 * (long)(a->n + b->n)) return 0;
    int *row = calloc((size_t)b->n + 1, sizeof *row);
    if (!row) return 0;
    for (int i = 0; i < a->n; i++)
        for (int k = 0, last = 0; k < b->n; k++) {
            const int up = row[k + 1];
            row[k + 1] = a->kinds[i] == b->kinds[k] ? last + 1 : up > row[k] ? up : row[k];
            last = up;
        }
    const int same = row[b->n];
    free(row);
    return 2 * 100 * (long)same > 95 * (long)(a->n + b->n);
}
static int by_place(const void *a, const void *b) {
    const scene *x = a, *y = b;
    return x->scen != y->scen ? x->scen - y->scen : x->map != y->map ? x->map - y->map : x->side - y->side;
}

static void sort_out(scenes *all, jg_story *o) {
    int groups = 0, first[JG_PLACES], count[JG_CHAPTERS + 1][2] = {{0}};
    qsort(all->s, (size_t)all->n, sizeof *all->s, by_place);
    for (int i = 0; i < all->n; i++) {
        int k = 0;
        while (k < i && !copies(&all->s[k], &all->s[i])) k++;
        all->s[i].group = (uint8_t)(k < i ? all->s[k].group : groups);
        if (k == i) { first[groups++] = i; count[all->s[i].scen][all->s[i].side]++; }
    }
    for (int g = 0; g < groups; g++) {
        const scene *f = &all->s[first[g]];
        if (count[f->scen][f->side] < count[f->scen][!f->side]) continue;  /* the other side's chapter: a scene only for a game in another order */
        jp_gifts *s = &o->side[f->side];
        if (s->n == JP_GIFTS) { memset(o->side, 0, sizeof o->side); o->nplace = 0; return; }
        for (int i = first[g]; i < all->n; i++) {
            if (all->s[i].group != g) continue;
            o->place[o->nplace].scen = all->s[i].scen; o->place[o->nplace].map = all->s[i].map;
            o->place[o->nplace].side = f->side; o->place[o->nplace++].gift = (uint8_t)s->n;
        }
        s->amount[s->n++] = f->amount;
    }
}

/* the skills the heroes begin with: section 1 of chara_set.dat, two lists for each member (ReadStartData 0x3dffac) */
static int start(jg_read read, void *u, jg_story *o) {
    size_t n = 0;
    uint8_t *f = read(u, "chara_set.dat", &n);
    if (!f) return -1;
    const size_t at = n >= 12 ? (size_t)f[8] | (size_t)f[9] << 8 | (size_t)f[10] << 16 | (size_t)f[11] << 24 : n;
    jg_rd r = {f + (at < n ? at : n), f + n, 0};
    const int lists = (int)num(&r, 1);
    for (int i = 0; i < lists && i < 16 && !r.bad; i++)
        for (int k = (int)num(&r, 1); k > 0; k--) { const int id = (int)num(&r, 2); if (!r.bad) skill(o, i / 2, i & 1 ? JG_SPELL : JG_ABILITY, id); }
    free(f);
    return r.bad ? -1 : 0;
}

int jg_load(jg_read read, void *u, jg_story *o) {
    scenes *all = calloc(1, sizeof *all);
    memset(o, 0, sizeof *o);
    int bad = !all || start(read, u, o);
    for (int c = 0; !bad && c < 16; c++) bad = chapter(read, u, c, o, all) != 0;
    if (!bad && !all->full) sort_out(all, o);
    if (o->nskill == JG_SKILLS) bad = 1;  /* one could be missing: better none is ever taken */
    for (int i = 0; all && i < all->n; i++) free(all->s[i].kinds);
    free(all);
    if (bad) memset(o, 0, sizeof *o);
    return bad ? -1 : 0;
}
int jg_even(const jg_story *o) {
    int t[2] = {0, 0};
    for (int s = 0; s < 2; s++) for (int i = 0; i < o->side[s].n; i++) t[s] += o->side[s].amount[i];
    return o->side[0].n && o->side[0].n == o->side[1].n && t[0] == t[1];
}
int jg_gift(const jg_story *o, int scen, int map, int hero) {
    for (int i = 0; i < o->nplace; i++) if (o->place[i].scen == scen && o->place[i].map == map && hero >= 0 && o->place[i].side == hero / 4) return o->place[i].gift;
    return -1;
}
int jg_keeps(const jg_story *o, int hero, int kind, int id) {
    for (int i = 0; i < o->nskill; i++) if (o->skill[i].hero == hero && o->skill[i].kind == kind && o->skill[i].id == id) return 1;
    return 0;
}
