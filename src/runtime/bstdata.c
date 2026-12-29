/* bstdata.h. A map's blob as in mapdata.c; its table of random battles as in rando.c (read_encounters), the groups of monsters too (read_forms).
 * Common event 257 starts a battle: register 0 = the group, 1 and 2 = the ground. Common event 259 with register 14 = 1: a monster jumps out of a chest */
#include "bstdata.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { SCENS = 16, FORMS = 2048, HEAD = 0x3f, COMMON = 10000, OP_VARIABLE = 3, OP_CALL = 0x66, OP_VARLIST = 0x6b, CALL_BATTLE = 257, CALL_CHEST = 259, DEMO = 1 };
/* fights whose group a script rolls: the groups it can come to, in these maps (rando/bosses.md 1) */
static const struct { uint8_t scen; uint16_t map, to, form, last; } k_rolled[] = {
    {0, 2600, 2699, 136, 144}, {5, 2000, 2099, 210, 245}, {6, 1600, 1699, 270, 281}, {6, 1600, 1699, 285, 287}, {7, 1100, 1199, 210, 218}, {10, 1000, 1099, 171, 178}};
static const uint16_t k_unseen[] = {449, 515};  /* they are only in rows that start hidden, and no script ever shows them (BATTLE-B38.md 2.4) */

typedef struct { const uint8_t *p; size_t n, at; int bad; } cur;
static uint32_t be(const uint8_t *p, int n) { uint32_t v = 0; while (n--) v = v << 8 | *p++; return v; }
static uint32_t le(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static const uint8_t *take(cur *c, size_t n) {
    if (c->bad || c->n - c->at < n) { c->bad = 1; return NULL; }
    c->at += n;
    return c->p + c->at - n;
}
static uint32_t num(cur *c, int n) { const uint8_t *p = take(c, (size_t)n); return p ? be(p, n) : 0; }

typedef struct { uint16_t rec; bd_site s; } hit;
typedef struct { bd_book *o; const uint8_t *form; size_t nform; hit *h; int n, cap, bad; } work;

static void met(work *w, int scen, uint32_t form, const bd_site *s) {  /* this group can be met there */
    const uint32_t at = le(w->form + 4 + 4 * scen), end = scen + 1 < SCENS ? le(w->form + 8 + 4 * scen) : (uint32_t)w->nform;
    const uint8_t *p = w->form + at;
    if (!form || form >= be(p, 2) / 2) return;  /* (some tables name groups that are not there) */
    const uint32_t x = be(p + 2 * form, 2);
    if (!x || x + 4 > end - at || x + 4 + 7u * p[x + 3] > end - at) return;
    for (int i = 0; i < p[x + 3]; i++) {
        const uint32_t rec = be(p + x + 4 + 7 * i, 2);
        if (!rec || rec >= (uint32_t)w->o->nrec) continue;
        if (w->n == w->cap) {
            const int cap = w->cap ? 2 * w->cap : 4096;
            hit *h = realloc(w->h, (size_t)cap * sizeof *h);
            if (!h) { w->bad = 1; return; }
            w->h = h; w->cap = cap;
        }
        w->h[w->n++] = (hit){(uint16_t)rec, *s};
    }
}
static int forms_ok(const uint8_t *b, size_t n) {
    if (n < 4 + 4 * SCENS || le(b) != SCENS) return 0;
    for (int s = 0; s < SCENS; s++) {
        const uint32_t at = le(b + 4 + 4 * s), end = s + 1 < SCENS ? le(b + 8 + 4 * s) : (uint32_t)n;
        if (at > end || end > n || end - at < 2 || be(b + at, 2) / 2 > FORMS || be(b + at, 2) > end - at) return 0;
    }
    return 1;
}

/* ---- the maps */
static int reg(const uint8_t *l, size_t n, uint32_t r, uint32_t *v) {  /* a list of the script's registers sets r? */
    for (size_t k = 0; k < l[2] && 9 + 6 * k <= n; k++) if (be(l + 3 + 6 * k, 2) == r) { *v = be(l + 5 + 6 * k, 4); return 1; }
    return 0;
}
static int one_map(work *w, int scen, uint32_t id, const uint8_t *b, size_t len) {
    if (len < 26) return 0;
    const size_t end = (size_t)be(b, 4) + 4, area = (size_t)be(b + 8, 2) * be(b + 10, 2);
    size_t p = 26 + 7 * (size_t)b[25];
    if (end > len || p > end) return 0;
    for (int i = 0; i < b[25]; i++) { const uint8_t *l = b + 26 + 7 * i; if (l[0]) p += area * (size_t)(2 + (l[1] != 0) + (l[2] != 0)); }
    p += 24;
    if (p >= end || p + 1 + 7 * (size_t)b[p] != end) return 0;
    if (id == COMMON) return 1;
    bd_site s = {.map = (uint16_t)id, .name = (uint16_t)be(b + 6, 2), .scen = (uint8_t)scen, .bg = {b[20], b[22]}};
    for (int i = 0; b[24] && i < b[p]; i++) met(w, scen, be(b + p + 1 + 7 * i, 2), &s);  /* (b[24]: how often; 0 = no battles here, whatever the table says) */
    s.fight = 1;
    cur c = {b, len, end, 0};
    for (uint32_t n = num(&c, 1); n && !c.bad; n--) {
        take(&c, HEAD);
        uint32_t lines = num(&c, 2), set[32][3];
        int nset = 0, now = 0, rolled = 0;  /* register 0 as the lines before set it: the last value of every branch (now: only one is left once a call has used them) */
        for (; lines && !c.bad; lines--) {
            const size_t k = num(&c, 1);
            const uint8_t *l = take(&c, k);
            uint32_t v, bg;
            if (!l || !k) continue;
            if (k >= 3 && l[0] == OP_VARLIST && l[1] == 2 && reg(l, k, 0, &v)) {
                if (now) nset = now = 0;
                rolled = 0;
                if (nset < 32) {
                    set[nset][0] = v; set[nset][1] = reg(l, k, 1, &bg) ? bg : s.bg[0]; set[nset][2] = reg(l, k, 2, &bg) ? bg : s.bg[1]; nset++;
                }
                if (reg(l, k, 14, &bg) && bg == 1) { bd_site q = s; q.bg[0] = (uint8_t)set[nset - 1][1]; q.bg[1] = (uint8_t)set[nset - 1][2]; met(w, scen, v, &q); }
            } else if (k >= 17 && l[0] == OP_VARIABLE && be(l + 3, 2) == 2 && !be(l + 5, 2) && !be(l + 7, 2) && !l[2] && (l[1] == 9 || l[1] == 10)) {
                if (now) nset = now = 0;
                rolled = 0;
                if (nset < 32) { set[nset][0] = be(l + 13, 4); set[nset][1] = s.bg[0]; set[nset][2] = s.bg[1]; nset++; }
            } else if (k >= 17 && l[0] == OP_VARIABLE && be(l + 3, 2) == 2 && !be(l + 5, 2)) {
                rolled = 1;
            } else if (k >= 5 && l[0] == OP_CALL && !(l[2] & 1)) {
                const uint32_t ev = be(l + 3, 2);
                if (ev == CALL_BATTLE) {
                    for (int i = 0; i < nset; i++) { bd_site q = s; q.bg[0] = (uint8_t)set[i][1]; q.bg[1] = (uint8_t)set[i][2]; met(w, scen, set[i][0], &q); }
                    for (size_t i = 0; rolled && i < sizeof k_rolled / sizeof *k_rolled; i++)
                        if (k_rolled[i].scen == scen && id >= k_rolled[i].map && id <= k_rolled[i].to) for (uint32_t f = k_rolled[i].form; f <= k_rolled[i].last; f++) met(w, scen, f, &s);
                }
                now = 1;
            }
        }
    }
    return !c.bad;
}
static int chapter(work *w, md_read read, void *u, int scen) {  /* mpkh<n>.dat: the widths of its numbers, then for each group the maps and their sizes in mpk<n>_<group>.dat */
    char name[40];
    size_t hl = 0;
    snprintf(name, sizeof name, "mpkh%d.dat", scen);
    uint8_t *h = read(u, name, &hl);
    if (!h) return scen == 13;  /* (the game has no chapter 13) */
    cur c = {h, hl, 0, 0};
    take(&c, 4);
    const int wn = (int)num(&c, 1), wi = (int)num(&c, 1), ws = (int)num(&c, 1), groups = (int)num(&c, 1);
    int ok = !c.bad && wn > 0 && wn <= 4 && wi > 0 && wi <= 4 && ws > 0 && ws <= 4;
    for (int g = 0; g < groups && ok; g++) {
        size_t len = 0, at = 0;
        snprintf(name, sizeof name, "mpk%d_%d.dat", scen, g);
        uint8_t *b = read(u, name, &len);
        uint32_t n = num(&c, wn);
        ok = b != NULL;
        for (; n && ok; n--) {
            const uint32_t id = num(&c, wi), size = num(&c, ws);
            ok = !c.bad && size <= len - at && id <= COMMON && one_map(w, scen, id, b + at, size);
            at += size;
        }
        free(b);
    }
    free(h);
    return ok && !c.bad;
}

/* ---- records and names */
static int records(bd_book *o, const uint8_t *b, size_t n) {  /* boot_data.dat section 8: how many, then a name (length, Japanese) and 64 bytes each */
    if (n < 64) return 0;
    cur c = {b, n, le(b + 4 * 9), 0};
    if (c.at > n) return 0;
    o->nrec = (int)num(&c, 2);
    uint8_t *r = malloc((size_t)o->nrec * BD_BYTES + 1);
    o->rec = r;
    for (int i = 0; r && i < o->nrec && !c.bad; i++) {
        take(&c, num(&c, 1));
        const uint8_t *p = take(&c, BD_BYTES);
        if (p) memcpy(r + i * BD_BYTES, p, BD_BYTES);
    }
    return r && o->nrec > 0 && !c.bad;
}
static int names(bd_book *o, const uint8_t *b, size_t n) {  /* system_message.dat section 12: one line a record, in six languages: length, text, 0 */
    if (n < 64) return 0;
    const size_t end = le(b + 4 + 4 * 13);
    cur c = {b, end, le(b + 4 + 4 * 12), 0};
    if (end > n || c.at > end || (int)num(&c, 2) != o->nrec || c.bad) return 0;
    if (!(o->name = calloc((size_t)o->nrec * BD_LANGS, sizeof *o->name))) return 0;
    for (int i = 0; i < o->nrec * BD_LANGS; i++) {
        const uint32_t k = num(&c, 2);
        const uint8_t *p = take(&c, (size_t)k + 1);
        if (!p || p[k]) return 0;
        o->name[i] = (const char *)p;
    }
    return 1;
}
uint32_t bd_num(const bd_book *o, int rec, int at, int bytes) { return rec >= 0 && rec < o->nrec && at >= 0 && at + bytes <= BD_BYTES ? be(o->rec + rec * BD_BYTES + at, bytes) : 0; }
/* BD_FLAGS: bit 2 = it dies the long death of a boss; that or bit 1 = Libra shows ????? for its HP. Many bosses of the story (Captain, Hecatoncheir) have only bit 1, and so
 * have strong monsters of random battles, but those give Gil and no such boss does */
int bd_boss(const bd_book *o, int rec) {
    const uint32_t f = bd_num(o, rec, BD_FLAGS, 1);
    return f & 4 || (f & 2 && !bd_num(o, rec, BD_GIL, 4));
}

/* ---- the list */
static int by_rec(const void *a, const void *b) {
    const hit *x = a, *y = b;
    const int k[5] = {x->rec - y->rec, x->s.scen - y->s.scen, x->s.map - y->s.map, x->s.fight - y->s.fight, memcmp(x->s.bg, y->s.bg, 2)};
    for (int i = 0; i < 5; i++) if (k[i]) return k[i];
    return 0;
}
static int same_map(const bd_site *a, const bd_site *b) { return a->scen == b->scen && a->map == b->map; }
static int by_map(const void *a, const void *b) {
    const bd_site *x = a, *y = b;
    return x->scen != y->scen ? x->scen - y->scen : x->map != y->map ? x->map - y->map : x->fight - y->fight;
}
typedef struct { int scen, rec; } order;
static int by_order(const void *a, const void *b) { const order *x = a, *y = b; return x->scen != y->scen ? x->scen - y->scen : x->rec - y->rec; }
static int listed(const bd_book *o, int rec) {
    const char *const *n = (const char *const *)o->name + rec * BD_LANGS;
    if (!n[0][0] || !n[1][0] || !strcmp(n[1], "???")) return 0;
    for (size_t i = 0; i < sizeof k_unseen / sizeof *k_unseen; i++) if (k_unseen[i] == rec) return 0;
    return 1;
}
static int build(bd_book *o, hit *h, int n) {
    qsort(h, (size_t)n, sizeof *h, by_rec);
    int *first = malloc((size_t)(o->nrec + 1) * sizeof *first), *lead = malloc((size_t)o->nrec * sizeof *lead), ok = 0, k = 0, nof = 0, ns = 0, ne = 0;
    order *ord = malloc((size_t)o->nrec * sizeof *ord);
    o->entry_of = malloc((size_t)o->nrec * sizeof *o->entry_of);
    o->entry = malloc((size_t)o->nrec * sizeof *o->entry);
    o->of = malloc((size_t)o->nrec * sizeof *o->of);
    o->site = malloc((size_t)n * sizeof *o->site + 1);
    if (!first || !lead || !ord || !o->entry_of || !o->entry || !o->of || !o->site) goto end;
    for (int r = 0; r <= o->nrec; r++) { while (k < n && h[k].rec < r) k++; first[r] = k; }
    for (int r = 0; r < o->nrec; r++) {  /* lead: the first record with this name, or -1 */
        o->entry_of[r] = -1; lead[r] = -1;
        if (first[r] == first[r + 1] || !listed(o, r)) continue;
        lead[r] = r;
        for (int q = 0; q < r; q++)
            if (lead[q] == q && !strcmp(o->name[q * BD_LANGS], o->name[r * BD_LANGS]) && !strcmp(o->name[q * BD_LANGS + 1], o->name[r * BD_LANGS + 1])) { lead[r] = q; break; }
        const int scen = h[first[r]].s.scen;
        if (lead[r] == r) ord[ne++] = (order){scen, r};
        else for (int i = 0; i < ne; i++) if (ord[i].rec == lead[r] && ord[i].scen > scen) ord[i].scen = scen;
    }
    qsort(ord, (size_t)ne, sizeof *ord, by_order);
    for (int e = 0; e < ne; e++) {
        bd_entry *x = &o->entry[e];
        *x = (bd_entry){nof, 0, ns, 0};
        for (int r = ord[e].rec; r < o->nrec; r++) {
            if (lead[r] != ord[e].rec) continue;
            o->of[nof++] = (uint16_t)r; o->entry_of[r] = (int16_t)e; x->nrec++;
            for (int i = first[r]; i < first[r + 1]; i++) o->site[ns++] = h[i].s;
        }
        qsort(o->site + x->site, (size_t)(ns - x->site), sizeof *o->site, by_map);
        int to = x->site;
        for (int i = x->site; i < ns; i++) if (i == x->site || !same_map(&o->site[i], &o->site[to - 1])) o->site[to++] = o->site[i];
        ns = to;
        x->nsite = ns - x->site;
    }
    o->nentry = ne;
    ok = ne > 0;
end:
    free(first); free(lead); free(ord);
    return ok;
}

int bd_read(bd_book *o, md_read read, void *u) {
    size_t bl = 0, sl = 0, fl = 0;
    memset(o, 0, sizeof *o);
    uint8_t *boot = read(u, "boot_data.dat", &bl), *msg = read(u, "system_message.dat", &sl), *form = read(u, "form.bin", &fl);
    o->msg = msg; o->nmsg = sl;
    int ok = boot && msg && form && records(o, boot, bl) && names(o, msg, sl) && forms_ok(form, fl);
    work w = {o, form, fl, NULL, 0, 0, 0};
    for (int s = 0; s < SCENS && ok; s++) if (s != DEMO) ok = chapter(&w, read, u, s);  /* (1 is the demo's copy of 2: no way leads there) */
    ok = ok && !w.bad && build(o, w.h, w.n);
    free(w.h); free(boot); free(form);
    if (!ok) bd_free(o);
    return ok;
}
void bd_free(bd_book *o) {
    free((void *)o->rec); free(o->name); free(o->entry); free(o->of); free(o->site); free(o->entry_of); free(o->msg);
    memset(o, 0, sizeof *o);
}
