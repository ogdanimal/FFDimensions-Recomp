/* See mapplace.h. */
#include "mapplace.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WORLD_MAPS = 100, HALF = 50, ALIKE = 80, OWN_NAMES = 11, TOP = 1000, OPEN = 1000,
       ROOM = 19, ROOM2 = 3, STONE = 55, CAVE = 7 };  /* grounds (md_map set[0]): rooms in houses; the stone town, the same outdoors and in its houses; a cave that has houses */  /* maps below 100 are the worlds; ALIKE: per cent of the tiles; chapter 11 */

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
            if (j >= 0 && m->exit[i].world && !c->all[j].nexit) continue;  /* a scene on the way out to the world */
            if (j >= 0 && !to[j]) { to[j] = 1; st[k++] = j; }
        }
    }
    free(st);
    return to;
}

typedef struct { mp_area a; int order, name, floor; } item;

/* ---- the numbers ---- */
static int area_of(const item *it, int k, int map) { for (int i = 0; i < k; i++) for (int q = 0; q < it[i].a.ncopy; q++) if (it[i].a.copy[q] == map) return i; return -1; }
/* the first door from one area to another, on the first of its copies that has one: 0 = none, else the higher, the lower down, then the more to the right */
static int door(const ctx *c, const item *from, const item *to) {
    for (int q = 0; q < from->a.ncopy; q++) {
        const md_map *m = &c->all[find(c, from->a.copy[q])];
        int best = 0;
        for (int i = 0; i < m->nexit; i++) {
            const md_exit *e = &m->exit[i];
            const int at = 1 + (e->y << 8 | e->x);
            if (e->plain && !e->world && area_of(to, 1, e->to) == 0 && (!best || at < best)) best = at;
        }
        if (best) return best;
    }
    return 0;
}
static int ways(const ctx *c, const item *it, int world) {  /* how many plain ways it has, or how many to the world */
    int n = 0;
    for (int q = 0; q < it->a.ncopy; q++) { const md_map *m = &c->all[find(c, it->a.copy[q])]; for (int i = 0; i < m->nexit; i++) n += m->exit[i].plain && (m->exit[i].world || !world); }
    return n;
}
static int inn(const ctx *c, const item *it) { for (int q = 0; q < it->a.ncopy; q++) if (c->all[find(c, it->a.copy[q])].inn) return 1; return 0; }
static int entered(const ctx *c, const item *it) {  /* has it a way in or out at all? (else a room for a scene) */
    if (ways(c, it, 0)) return 1;
    for (int i = 0; i < c->n; i++) for (int j = 0; j < c->all[i].nexit; j++) if (c->all[i].exit[j].plain && !c->all[i].exit[j].world && area_of(it, 1, c->all[i].exit[j].to) == 0) return 1;
    return 0;
}
static int leaves(const ctx *c, const item *it) { for (int q = 0; q < it->a.ncopy; q++) if (c->all[find(c, it->a.copy[q])].nexit) return 1; return 0; }  /* (no way out: a scene, no house) */
static uint8_t small(int v) { return (uint8_t)(v > 255 ? 255 : v); }
static void in_order(const ctx *c, item **r, int n) {
    int next = 0;
    for (int pass = 1; pass >= 0; pass--) for (int i = 0; i < n; i++) if (entered(c, r[i]) == pass) { r[i]->a.num = small(++next); r[i]->a.room = 0; r[i]->a.town = MP_AREAS; }
}
static void houses(const ctx *c, item **r, int n, int town) {  /* r: the areas of a row, by map number; town: its place has an inn */
    int out = 0, best = -1, next = 0, k = 0, behind = 0;
    for (int i = 0; i < n; i++) {  /* outdoors: a way to the world, else the most houses */
        int v = ways(c, r[i], 1) ? OPEN : 0;
        for (int j = 0; j < n; j++) v += j != i && door(c, r[i], r[j]);
        if (v > best) { best = v; out = i; }
    }
    int doors = 0, rest = 0;
    for (int j = 0; j < n; j++) if (j != out && leaves(c, r[j]) && door(c, r[out], r[j])) { if (r[j]->a.house) doors++; else rest++; }
    if (!town && (r[out]->a.house || doors <= rest)) { in_order(c, r, n); return; }
    int *st = malloc((size_t)n * sizeof *st), *rooms = calloc((size_t)n + 1, sizeof *rooms);
    uint8_t *done = calloc((size_t)n, 1);
    if (st && rooms && done) {
        done[out] = 1; st[k++] = out;
        for (int i = 0; i < k; i++)
            for (;;) {  /* what lies behind it, by the doors */
                int to = -1, at = 0;
                for (int j = 0; j < n; j++) { const int d = done[j] || !leaves(c, r[j]) ? 0 : door(c, r[st[i]], r[j]); if (d && (to < 0 || d < at)) { to = j; at = d; } }
                if (to < 0) break;
                done[to] = 1; st[k++] = to;
                if (!i) r[to]->a.num = small(++next);
                else { behind++; r[to]->a.num = r[st[i]]->a.num; r[to]->a.room = small(++rooms[r[to]->a.num <= n ? r[to]->a.num : 0] + 1); }
            }
        const int front = next, ground = c->all[find(c, r[out]->a.copy[0])].set[0], stone = ground == STONE;
        const uint8_t kind = best >= OPEN || (doors > rest && ground != CAVE) ? MP_TOWN : MP_INDOORS;
        for (int i = 0; i < n; i++) { r[i]->a.town = done[i] ? kind : MP_INDOORS; r[i]->a.house |= stone && done[i] && i != out; if (!done[i]) r[i]->a.num = small(++next); }  /* no way in: the last ones */
        if (front < behind) in_order(c, r, n);  /* a castle: one door, everything lies behind it */
    }
    free(st); free(rooms); free(done);
}
static void numbers(const ctx *c, item *it, int k) {
    item **r = malloc(((size_t)k + 1) * sizeof *r);
    int town = 0;
    for (int i = 0; i < k; i++) town |= !it[i].floor && inn(c, &it[i]);
    for (int i = 0; r && i < k; i++) {
        int n = 0, first = 1;
        for (int j = 0; j < k; j++) {
            if (it[j].floor != it[i].floor || (!it[i].floor && it[j].name != it[i].name)) continue;
            first &= j >= i;
            int at = n++;
            for (; at && r[at - 1]->a.copy[0] > it[j].a.copy[0]; at--) r[at] = r[at - 1];
            r[at] = &it[j];
        }
        if (!first || n < 2) continue;
        if (!it[i].floor) houses(c, r, n, town); else in_order(c, r, n);
    }
    free(r);
}
static int at_map(const mp_place *o, int map) { for (int i = 0; i < o->narea; i++) for (int q = 0; q < o->area[i].ncopy; q++) if (o->area[i].copy[q] == map) return i; return -1; }
int mp_number(const mp_place *o, int from, const md_exit *e) {
    const int a = at_map(o, from), b = e->world ? -1 : at_map(o, e->to);
    int row = -1;
    if (a < 0 || b < 0 || a == b) return 0;
    for (int i = 0; i < o->nrow; i++) if (a >= o->row[i].first && a < o->row[i].first + o->row[i].n) row = i;
    if (row < 0 || b < o->row[row].first || b >= o->row[row].first + o->row[row].n) return 0;
    if (o->area[a].town == MP_TOWN && o->area[b].town != MP_TOWN) return 0;  /* a scene */
    return o->area[b].town && o->area[b].num == o->area[a].num ? 0 : o->area[b].num;
}
int mp_house(const mp_place *o, int from, const md_exit *e) {
    const int a = at_map(o, from), b = e->world ? -1 : at_map(o, e->to);
    return a >= 0 && b >= 0 && o->area[b].house && !o->area[a].house;
}

void mp_short(char *o, size_t n, const mp_area *a) {
    char room[16] = "";
    if (a->room) snprintf(room, sizeof room, ", room %d", a->room);
    if (a->num) snprintf(o, n, "%s%d%s", a->town == MP_TOWN ? "House #" : "Area ", a->num, room);
    else snprintf(o, n, "%s", a->town == MP_TOWN ? "Outside" : a->town == MP_INDOORS ? "Main area" : "");
}
static int all_name(int map, const md_map *all, int nall) { for (int i = 0; i < nall; i++) if (all[i].id == map) return all[i].name; return -1; }  /* (its row) */
/* what one finds in there: "Inn", "Inn / Shops", "Spells / Armor"; "" = nothing with a name */
static void trades(char *o, size_t n, int map, const md_map *all, int nall, const char *(*text)(int entry)) {
    const char *t[4];
    int k = 0, inn = 0;
    for (int i = 0; i < nall; i++) {
        if (all[i].id != map) continue;
        inn = all[i].inn;
        for (int j = 0; j < all[i].nshop; j++) {
            const char *s = text(all[i].shop[j]);
            int twice = !s || !*s;
            for (int q = 0; q < k && !twice; q++) twice = !strcmp(s, t[q]);
            if (!twice) t[k++] = s;
        }
    }
    if (k + inn > 2) snprintf(o, n, "%sShops", inn ? "Inn / " : "");
    else snprintf(o, n, "%s%s%s%s%s", inn ? "Inn" : "", inn && k ? " / " : "", k ? t[0] : "", k > 1 ? " / " : "", k > 1 ? t[1] : "");
}
static void named(char *o, size_t n, const mp_place *p, int area, const md_map *all, int nall, const char *(*text)(int entry)) {
    const mp_area *a = &p->area[area];
    trades(o, n, a->map, all, nall, text);
    for (int i = 0; i < p->narea && a->room && !o[0]; i++) {  /* the house in front of it, if the party has seen that */
        const mp_area *b = &p->area[i];
        if (b->num == a->num && !b->room && b->known && b->town == a->town && all_name(b->map, all, nall) == all_name(a->map, all, nall)) trades(o, n, b->map, all, nall, text);
    }
}
void mp_cut(char *o, size_t n, float (*wide)(const char *), float room) {
    char full[160], tail[24] = "";
    if (wide(o) <= room) return;
    snprintf(full, sizeof full, "%s", o);
    char *t = strstr(full, ", room ");
    if (t && strlen(t) < sizeof tail) {
        strcpy(tail, t); *t = 0;
        if (!strncmp(full, "House #", 7)) { snprintf(o, n, "%s%s", full + 6, tail); if (wide(o) <= room) return; }
    }
    for (size_t k = strlen(full); k && wide(o) > room;) {
        do k--; while (k && (((unsigned char)full[k] & 0xc0) == 0x80 || full[k - 1] == ' '));  /* whole letters, no space before the dots */
        snprintf(o, n, "%.*s...%s", (int)(k < 150 ? k : 150), full, tail);
    }
}
void mp_label(char *o, size_t n, const mp_place *p, int area, const md_map *all, int nall, const char *(*text)(int entry)) {
    const mp_area *a = &p->area[area];
    char what[128], other[128], room[16] = "";
    int twin = 0;
    if (!a->num || a->town == MP_AREAS) { mp_short(o, n, a); return; }
    if (!a->known) { snprintf(o, n, "%s%d: ???", a->town == MP_TOWN ? "House #" : "Area ", a->num); return; }
    named(what, sizeof what, p, area, all, nall, text);
    if (!what[0]) { mp_short(o, n, a); return; }  /* owner 12-29: "House #4", but only "Inn": that place has a name */
    for (int i = 0; i < p->narea && !twin; i++) {  /* two of one name: with their numbers */
        const mp_area *b = &p->area[i];
        if (!b->known || !b->num || b->num == a->num || b->town != a->town || all_name(b->map, all, nall) != all_name(a->map, all, nall)) continue;
        named(other, sizeof other, p, i, all, nall, text);
        twin = !strcmp(what, other);
    }
    if (a->room) snprintf(room, sizeof room, ", room %d", a->room);
    if (twin) snprintf(o, n, "%s #%d%s", what, a->num, room); else snprintf(o, n, "%s%s", what, room);
}

static const ctx *g_c;  /* (qsort has no argument of its own; one place is built at a time, on one thread) */
static int by_row(const void *x, const void *y) {
    const item *a = x, *b = y;
    if (a->order != b->order) return a->order > b->order ? -1 : 1;  /* the highest floor first; names without a floor (order <= -10000) after them, by map number */
    if (a->a.num != b->a.num) return a->a.num < b->a.num ? -1 : 1;
    if (a->a.room != b->a.room) return a->a.room < b->a.room ? -1 : 1;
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
    for (int j = 0; j < k; j++) {
        const md_map *m = &all[find(&c, it[j].a.copy[0])];
        int base;
        it[j].floor = mp_floor(english(&c, m), &base); it[j].name = m->name; it[j].order = it[j].floor ? it[j].floor : -10000;
        it[j].a.house = m->set[0] == ROOM || m->set[0] == ROOM2;
    }
    numbers(&c, it, k);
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
