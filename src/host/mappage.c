/* See mappage.h. Positions in page units, 1920 x 1080 (menukit.h). */
#include "mappage.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL_timer.h>
#include "mappic.h"
#include "mapview.h"
#include "menukit.h"
#include "settings.h"
#include "../gfx/gl1.h"
#include "../runtime/edgeload.h"
#include "../runtime/testhooks.h"
#include "../runtime/mapnow.h"
#include "../runtime/mapplace.h"
#include "../runtime/mapseen.h"
#include "../runtime/pixpack.h"
#include "../runtime/runtime.h"

enum { M_EXIT, M_CLOSED, M_OPEN, M_YOU, M_KINDS };
typedef struct { uint8_t kind; float x, y; } mark_t;  /* the middle, in cells */
typedef struct { int n, got; } num_t;
static struct {
    md_map *all; int nall;                   /* the maps of the chapter */
    mp_names eng;
    mp_place p;
    int here, row, area;                     /* the party's map; the chosen row and area (of p) */
    const md_map *m;                         /* the map that is shown; NULL = the party has not been there */
    uint16_t *copy[8];                       /* the tiles of the party's map as the game has them now, by its layers */
    mark_t *mark; int nmark;                 /* on m */
    num_t box, find, box_all, find_all;      /* on m; in all areas of the list */
    char name[160];
    int hx, hy;
    mv_box v;                                /* the part of m that is not empty ground around it, in cells */
    int zoom; float cx, cy;                  /* the middle of the picture, in cells */
    int can_zoom, t;                         /* as drawn last */
    ov_canvas pic; uint32_t gen;
    int ready; struct { const md_map *m; int w, h, t, ox, oy, ready; } is;  /* what the picture shows */
} G;

static struct { int on, what, moved, row; float x0, y0, x, y; } T;  /* a finger's or the mouse's press: where it began (page units), the row that was chosen then */

/* ---- the marks: dots of the map's own size, so they stay sharp ---- */
typedef struct { int w, h; const char *const *row; const char *key; const uint32_t *col; } icon_t;  /* col: ABGR */
static const char *const k_closed[] = {"..kkkkkkkk..", ".krrrrrrrrk.", "krrrryyrrrrk", "krrrryyrrrrk", "kyyyykkyyyyk", "kkkkkyykkkkk", "krrrryyrrrrk", "krrrrrrrrrrk", "kddddddddddk", ".kkkkkkkkkk."};
static const char *const k_open[] = {".kkkkkkkkkk.", "kggggggggggk", "kgnnnnnnnngk", "knnnnnnnnnnk", "kkkkkkkkkkkk", "khhhhhhhhhhk", "kggggggggggk", "kggggggggggk", "kddddddddddk", ".kkkkkkkkkk."};
static const char *const k_exit[] = {"kkkkkkkkkkk", "kwwwkkkkkkk", "kwwwkkkkkkk", "kccckkkkkkk", "kwwwwwwkkkk", "kwwwwwwkkkk", "kcccccckkkk", "kwwwwwwwwwk", "kwwwwwwwwwk", "kccccccccck", "kkkkkkkkkkk"};
static const char *const k_you[] = {"kkkkkkkkkkk", "kyyyyyyyyyk", "kyyyyyyyyyk", ".kyyyyyyyk.", ".kyyyyyyyk.", "..kyyyyyk..", "..kyyyyyk..", "...kyyyk...", "...kyyyk...", "....kyk....", ".....k....."};
static const icon_t k_icon[M_KINDS] = {
    [M_EXIT] = {11, 11, k_exit, "kwc", (const uint32_t[]){0xff283808u, 0xffa0f060u, 0xff68a828u}},
    [M_CLOSED] = {12, 10, k_closed, "kryd", (const uint32_t[]){0xff081020u, 0xff2838d8u, 0xff70e0ffu, 0xff182090u}},
    [M_OPEN] = {12, 10, k_open, "kghnd", (const uint32_t[]){0xff201818u, 0xffa89890u, 0xffdcd0c8u, 0xff403430u, 0xff807068u}},
    [M_YOU] = {11, 11, k_you, "ky", (const uint32_t[]){0xff003040u, 0xff38e8ffu}},
};
static uint32_t dot(const icon_t *i, int x, int y) { const char c = i->row[y][x], *p = c == '.' ? NULL : strchr(i->key, c); return p ? i->col[p - i->key] : 0; }
static void put(ov_canvas *c, const icon_t *i, int x, int y, int s) {
    for (int b = 0; b < i->h * s; b++)
        for (int a = 0; a < i->w * s; a++) {
            const uint32_t v = dot(i, a / s, b / s);
            const int px = x + a, py = y + b;
            if (v && px >= 0 && py >= 0 && px < c->w && py < c->h) memcpy(c->px + ((size_t)py * (size_t)c->w + (size_t)px) * 4, &v, 4);
        }
}
static float g_k = 1;  /* pixels a page unit */
static void legend_icon(const icon_t *i, float cx, float cy, float s) {
    s = fmaxf(roundf(s * g_k), 1) / g_k;  /* whole pixels a dot, on whole pixels: no seams */
    cx = roundf((cx - (float)i->w / 2 * s) * g_k) / g_k + (float)i->w / 2 * s; cy = roundf((cy - (float)i->h / 2 * s) * g_k) / g_k + (float)i->h / 2 * s;
    for (int y = 0; y < i->h; y++)
        for (int x = 0, n; x < i->w; x += n) {
            const uint32_t v = dot(i, x, y);
            for (n = 1; x + n < i->w && dot(i, x + n, y) == v; n++) {}
            if (v) bp_rect(cx + ((float)x - (float)i->w / 2) * s, cy + ((float)y - (float)i->h / 2) * s, (float)n * s, s, 0, v, v, 1);
        }
}

/* ---- the map ---- */
static void add(int kind, float x, float y) {
    if (G.nmark % 32 == 0) {
        mark_t *p = realloc(G.mark, (size_t)(G.nmark + 32) * sizeof *p);
        if (!p) return;
        G.mark = p;
    }
    G.mark[G.nmark++] = (mark_t){(uint8_t)kind, x, y};
}
/* exits side by side that lead to the same map are one: one mark in their middle */
static void exits(const md_map *m) {
    uint8_t *done = calloc((size_t)m->nexit + 1, 1);
    for (int i = 0; done && i < m->nexit; i++)  /* none to the player's eye (a scene, a person), or switched off now: on the party's map the game says so, on another one what the save knows (else: no mark) */
        done[i] = !m->exit[i].plain || (m->id == G.here ? mapnow_there(m->exit[i].event) == 0 : md_there(&m->exit[i].when, 0, mapnow_flag, NULL) != 1);
    for (int i = 0; done && i < m->nexit; i++) {
        if (done[i]) continue;
        done[i] = 1;
        int x0 = m->exit[i].x, y0 = m->exit[i].y, x1 = x0 + m->exit[i].w, y1 = y0 + m->exit[i].h;
        for (int again = 1; again;) {
            again = 0;
            for (int j = 0; j < m->nexit; j++) {
                const md_exit *e = &m->exit[j];
                if (done[j] || e->to != m->exit[i].to) continue;
                const int a0 = e->x, b0 = e->y, a1 = a0 + e->w, b1 = b0 + e->h;
                if (a0 > x1 || a1 < x0 || b0 > y1 || b1 < y0 || ((a0 == x1 || a1 == x0) && (b0 == y1 || b1 == y0))) continue;  /* (not over a corner) */
                x0 = a0 < x0 ? a0 : x0; y0 = b0 < y0 ? b0 : y0; x1 = a1 > x1 ? a1 : x1; y1 = b1 > y1 ? b1 : y1;
                done[j] = again = 1;
            }
        }
        x1 = x1 > m->w ? m->w : x1; y1 = y1 > m->h ? m->h : y1;
        add(M_EXIT, (float)(x0 + x1) / 2, (float)(y0 + y1) / 2);
    }
    free(done);
}
static int memory(const md_chest *c) {  /* what only a Memorist finds: it does not count, or the number could never be full */
    for (int i = 0; i < c->when.n; i++) if (c->when.f[i].type == 2 && c->when.f[i].id == 10) return 1;
    return 0;
}
/* counts: it is opened, or it can be there by what the save knows (what depends on a flag of its own map counts, so that no number changes with the party's place) */
static int counts(const md_map *m, const md_chest *c, int *got) {
    *got = md_opened(m, c, mapnow_flag, NULL);
    return !memory(c) && (*got || md_there(&c->when, 0, mapnow_flag, NULL) != 0);  /* (some come later in the story) */
}
static void chests(const md_map *m) {
    for (int i = 0; i < m->nchest; i++) {
        const md_chest *c = &m->chest[i];
        int got, twice = 0, drawn = 0, x = c->x, y = c->y;
        if (!counts(m, c, &got)) continue;
        for (int j = 0; j < i; j++) {  /* one chest, two places in the script; or two chests in one place, of which the script shows one */
            const md_chest *b = &m->chest[j];
            if (b->one != c->one || b->kind != c->kind) continue;
            twice = 1;
            drawn |= b->x == x && b->y == y;
        }
        num_t *n = c->kind == MD_BOX ? &G.box : &G.find;
        if (!twice) { n->n++; n->got += got; }
        if (c->kind != MD_BOX) continue;
        /* a closed one only while the game shows it, and where it stands now: lava or a scene can hide it or put it out of the way */
        if (got ? drawn : c->hides && m->id != G.here) continue;
        if (!got && m->id == G.here) {
            int nx = x, ny = y;
            const int is = mapnow_seen(c->event, &nx, &ny);
            if (!is || (c->hides && (is < 0 || !(nx || ny) || nx < 0 || ny < 0 || nx >= m->w || ny >= m->h || (c->moved && nx == c->hx && ny == c->hy)))) continue;
            if (c->hides) { x = nx; y = ny; }
        }
        add(got ? M_OPEN : M_CLOSED, (float)x + .5f, (float)y + .5f);
    }
}
static const md_map *map_of(int id) { for (int i = 0; i < G.nall; i++) if (G.all[i].id == id) return &G.all[i]; return NULL; }
/* every chest of the list once: rooms at different times of the story, and some neighbours, share one flag */
static void totals(void) {
    uint8_t *done = calloc(2, 65536);
    for (int a = 0; done && a < G.p.narea; a++) {
        const md_map *m = map_of(G.p.area[a].map);
        for (int i = 0; m && i < m->nchest; i++) {
            const md_chest *c = &m->chest[i];
            uint8_t *d = &done[(size_t)(c->kind == MD_BOX) << 16 | c->one];
            int got;
            if (*d || !counts(m, c, &got)) continue;
            *d = 1;
            num_t *n = c->kind == MD_BOX ? &G.box_all : &G.find_all;
            n->n++; n->got += got;
        }
    }
    free(done);
}
static int seen(void *u, int id) {  /* has the party been on that map? */
    const md_map *m = map_of(id);
    (void)u;
    if (m && mapseen_was(m->scen, id)) return 1;
    for (int i = 0; m && i < m->nchest; i++) if (md_opened(m, &m->chest[i], mapnow_flag, NULL)) return 1;  /* somebody took what was in there */
    return 0;
}
static const char *after_colon(const char *s) {  /* "Shipyard: Upper Level"; French writes " - ", Japanese a wide colon or space, Korean two spaces */
    static const char *const sep[] = {":", "\xef\xbc\x9a", " - ", "\xe3\x80\x80", "  "};
    const char *c = NULL, *at = NULL;
    for (int i = 0; i < 5; i++) { const char *p = strstr(s, sep[i]); if (p && p > s && (!at || p < at)) { at = p; c = p + strlen(sep[i]); } }
    while (c && (*c == ' ' || !strncmp(c, "\xe3\x80\x80", 3))) c += *c == ' ' ? 1 : 3;
    return c && *c ? c : NULL;
}
static const char *line(const char *s) {  /* without the breaks of the game's banner (one buffer) */
    static char o[160];
    size_t n = strlen(s);
    if (n >= sizeof o) for (n = sizeof o - 1; n && ((unsigned char)s[n] & 0xc0) == 0x80; n--) {}  /* too long: it ends before a letter, never inside one */
    memcpy(o, s, n); o[n] = 0;
    for (char *p = o; *p; p++) if (*p == '\n' || *p == '\r') *p = ' ';
    return o;
}
/* the place's name: the map's without its floor or part. 1.1.3 calls many maps just "B3F": then the first of the place that has a name */
static void title(const md_map *m) {
    int base, fl = 0;
    for (int i = -1; i < G.p.narea; i++) {
        const md_map *a = i < 0 ? m : map_of(G.p.area[i].map);
        if (!a) continue;
        fl = mp_floor(a->name < G.eng.n ? G.eng.name[a->name] : "", &base);
        if (base) { m = a; break; }
    }
    snprintf(G.name, sizeof G.name, "%s", line(mapnow_name(m->name)));
    const char *p = fl ? mp_part(G.name, 1) : after_colon(G.name);
    size_t n = p && p > G.name ? (size_t)(p - G.name) : strlen(G.name);
    static const char *const end[] = {" - ", ":", "\xef\xbc\x9a", " ", "\xe3\x80\x80"};
    for (int again = p && p > G.name; again;) {
        again = 0;
        for (int i = 0; i < 5; i++) { const size_t l = strlen(end[i]); if (n > l && !strncmp(G.name + n - l, end[i], l)) { n -= l; again = 1; } }
    }
    G.name[n] = 0;
}
static void used(const md_map *m) {  /* the rooms and the marks */
    mv_used(m, m->id == G.here ? (const uint16_t *const *)G.copy : NULL, &G.v);
    for (int i = 0; i < G.nmark; i++) mv_add(&G.v, (int)G.mark[i].x, (int)G.mark[i].y);
    mv_rim(m, &G.v);
}
void mappage_close(void) {
    if (G.nall) rt_log("map page: closed, %d maps given back\n", G.nall);
    mappic_free();
    mp_free(&G.p);
    mp_names_free(&G.eng);
    md_free(G.all, G.nall);
    for (int i = 0; i < 8; i++) free(G.copy[i]);
    free(G.mark); free(G.pic.px);
    const uint32_t gen = G.gen;
    memset(&G, 0, sizeof G);
    G.gen = gen;
}
static void show(int area) {  /* an area of the list */
    const settings_t *s = &g_settings;
    G.area = area;
    for (G.row = 0; G.row + 1 < G.p.nrow && G.p.row[G.row + 1].first <= area; G.row++) {}
    const md_map *m = G.p.area[area].known ? map_of(G.p.area[area].map) : NULL;
    if (m == G.m && m) return;
    G.m = m;
    G.nmark = 0; G.zoom = 0; G.can_zoom = 0;
    G.box = G.find = (num_t){0, 0};
    if (!m) return;
    exits(m);
    chests(m);
    used(m);
    mappic_begin(m, s->pixel_mode ? s->pix_src[PXC_TILES] : PXS_ORIG, settings_art_set(s, PXC_TILES));
    G.ready = 0;
}
/* has the map the party is on a page? By its name (mapplace.c: the maps with number 0 are rooms for scenes; an empty name is a Challenge Dungeon). Read once for a map, for the touch look's button */
int mappage_can(void) {
    static int scen = -1, map = -1, can;
    mapnow_t now;
    if (!mapnow_get(&now) || now.view3d) return 0;
    if (now.scen == scen && now.map == map) return can;
    scen = now.scen; map = now.map; can = 0;
    const uint64_t t0 = SDL_GetTicksNS();
    void *obb = ffobb_open(edge_obb());
    mp_names eng = {0};
    int n = 0;
    md_map *m = obb ? md_load(ffobb_read, obb, scen, map, map, &n) : NULL;
    const int name = n == 1 ? m->name : 0;
    if (name > 0 && mp_names_read(&eng, ffobb_read, obb)) { can = name < eng.n; mp_names_free(&eng); }
    md_free(m, n);
    if (obb) ffobb_close(obb);
    rt_log("map page: %d:%d %s (%.1f ms)\n", scen, map, can ? "has one" : "has none", (double)(SDL_GetTicksNS() - t0) / 1e6);
    return can;
}
int mappage_open(void) {
    const uint64_t t0 = SDL_GetTicksNS();
    mapnow_t now;
    if (!mapnow_get(&now) || now.view3d) return 0;  /* (the world maps have the game's own page) */
    mappage_close();
    memset(&T, 0, sizeof T);
    void *obb = ffobb_open(edge_obb());
    if (!obb) return 0;
    G.all = md_load(ffobb_read, obb, now.scen, 0, 9999, &G.nall);
    const int named = mp_names_read(&G.eng, ffobb_read, obb);
    ffobb_close(obb);
    const md_map *m = map_of(now.map);
    G.here = now.map;
    if (!m || !named || m->w != now.w || m->h != now.h || !mp_build(&G.p, G.all, G.nall, now.map, &G.eng, seen, mapnow_flag, NULL)) { rt_log("map page: no page for map %d:%d (%d maps, names %d, %s, %dx%d, name '%s')\n", now.scen, now.map, G.nall, named, m ? "there" : "not in the chapter", now.w, now.h, m && m->name < G.eng.n ? G.eng.name[m->name] : "-"); mappage_close(); return 0; }
    const size_t bytes = (size_t)m->w * (size_t)m->h * 2;
    int changed = 0;
    for (int l = 0; l < m->nlayers; l++) {
        const uint16_t *src = m->layer[l].index < 8 ? now.layer[m->layer[l].index] : NULL;
        if (!src || !(G.copy[l] = malloc(bytes))) continue;
        memcpy(G.copy[l], src, bytes);
        for (int i = 0; i < m->w * m->h; i++) changed += G.copy[l][i] != m->layer[l].cell[i];
    }
    title(m);
    G.hx = now.x; G.hy = now.y;
    totals();
    show(G.p.area_here);
    if (G.m) { G.zoom = 1; G.cx = (float)G.hx + .5f; G.cy = (float)G.hy + .5f; }  /* it opens closer, on the hero (owner, 12-28); other areas are shown whole. A small map: picture() */
    int ne = 0, nc = 0, np = 0;
    for (int i = 0; i < m->nexit; i++) np += m->exit[i].plain;
    for (int i = 0; i < G.nmark; i++) { ne += G.mark[i].kind == M_EXIT; nc += G.mark[i].kind != M_EXIT; }
    rt_log("map page: %d:%d %dx%d hero %d,%d, %d marks at %d exits, %d chest marks, chests %d / %d of %d / %d, hidden %d / %d of %d / %d, %d tiles changed by scripts, %d rows, %d areas, %.1f ms\n", m->scen, m->id, m->w, m->h,
           now.x, now.y, ne, np, nc, G.box.got, G.box.n, G.box_all.got, G.box_all.n, G.find.got, G.find.n, G.find_all.got, G.find_all.n, changed, G.p.nrow, G.p.narea, (double)(SDL_GetTicksNS() - t0) / 1e6);
    return 1;
}
static void to_row(int row) {  /* the party's area in it, else the first one it has seen, else the first */
    if (row < 0 || row >= G.p.nrow) return;
    const mp_row *w = &G.p.row[row];
    int a = w->first;
    for (int i = w->n; i--;) if (G.p.area[w->first + i].known) a = w->first + i;
    show(row == G.p.row_here ? G.p.area_here : a);
}
static void to_area(int d) {
    const mp_row *w = &G.p.row[G.row];
    if (G.area + d >= w->first && G.area + d < w->first + w->n) show(G.area + d);
}

int mappage_press(int pb) {
    const float step = 4;
    switch (pb) {
    case PB_B: case PB_START: case PB_R: case PB_X: return 1;
    case PB_Y:
        if (!G.can_zoom) break;
        G.zoom = !G.zoom;
        if (G.m->id == G.here) { G.cx = (float)G.hx + .5f; G.cy = (float)G.hy + .5f; }
        break;
    case PB_LEFT: if (G.zoom) G.cx -= step; else to_area(-1); break;
    case PB_RIGHT: if (G.zoom) G.cx += step; else to_area(1); break;
    case PB_UP: if (G.zoom) G.cy -= step; else to_row(G.row - 1); break;
    case PB_DOWN: if (G.zoom) G.cy += step; else to_row(G.row + 1); break;
    default: break;
    }
    return 0;
}
/* ---- the page ---- */
enum { X0 = 66, X1 = 1326, SX = 1335, SW = 525, IN = 8, PAD = 33, T_NAME = 45, T_ROW = 42, T_SIGN = 38, FOOT_W = 300 };
/* the heights. The touch look has fewer and higher rows and larger arrows, for a finger, and its buttons below the map; where the screen is taller than 16:9 it
 * uses all of it: a higher map, longer lists, larger buttons. The same parts in the same order everywhere */
static int g_touch;  /* the page is drawn for the touch look */
static struct {
    int title, y0, y1;                  /* the title; the map's window */
    int list_h, num_y, num_h, sign_y;   /* the list from y0, the numbers, the signs to y1 */
    int row_y, rows, foot_y, foot_h;
    float h, arrow, left, right;        /* a row; the arrows' size, and where their middles are */
} g_l;
static void layout(int touch, int h) {
    g_touch = touch;
    const float more = touch ? fminf(((float)h / g_k - 1080) / 2, 240) : 0;  /* free above and below the 1080 */
    const int e = more > 0 ? (int)more : 0, big = e < 180 ? e : 180;
    g_l.title = 21 - e; g_l.y0 = 114 - e;
    g_l.foot_h = 74 + big / 6; g_l.foot_y = 1077 + e - g_l.foot_h;
    g_l.y1 = touch ? g_l.foot_y - 7 : 996;
    const int extra = g_l.y1 - g_l.y0 - 882;
    g_l.list_h = 396 + extra * 60 / 100; g_l.num_y = g_l.y0 + g_l.list_h + 9;
    g_l.num_h = 309 + extra * 28 / 100; g_l.sign_y = g_l.num_y + g_l.num_h + 9;
    g_l.row_y = g_l.y0 + 78;
    const float room = (float)g_l.list_h - 78 - 18;
    g_l.rows = touch ? (int)(room / (75 + (float)big / 12)) : 5;
    g_l.h = touch ? fminf(room / (float)g_l.rows, 96) : 60;
    if (touch && g_l.h > 75 && !e) g_l.h = 75;
    g_l.arrow = touch ? 40 + (float)big / 15 : 26;
    g_l.left = SX + SW - (touch ? 136 + (float)big / 12 : 93); g_l.right = SX + SW - (touch ? 50 + (float)big / 20 : 45);
}
static int list_top(void) {
    int top = G.row - g_l.rows / 2;
    if (top > G.p.nrow - g_l.rows) top = G.p.nrow - g_l.rows;
    return top < 0 ? 0 : top;
}
static void picture(int w, int h) {
    const int s8 = (int)(g_k * 6 + .5f), most = (s8 > 1 ? s8 : 1) * 8, big = (int)ceilf(g_k * 2 - .1f) * 16;  /* at most 48 dots a tile at 1920 x 1080; zoomed in 32, always a whole step of the pixel art, so it is sharp */
    int t = mappic_fit(G.v.x1 - G.v.x0, G.v.y1 - G.v.y0, w, h);
    t = t > most ? most : t;
    G.can_zoom = t < big;
    if (!G.can_zoom) G.zoom = 0;
    if (G.zoom) t = big;
    const int dark = mappic_dark(), ox = mv_at(&G.cx, G.v.x0, G.v.x1, G.m->w, dark, t, w), oy = mv_at(&G.cy, G.v.y0, G.v.y1, G.m->h, dark, t, h);
    if (G.is.m == G.m && G.is.w == w && G.is.h == h && G.is.t == t && G.is.ox == ox && G.is.oy == oy && G.is.ready == G.ready && G.pic.px) return;
    if (G.pic.w != w || G.pic.h != h || !G.pic.px) {
        free(G.pic.px);
        G.pic = (ov_canvas){malloc((size_t)w * (size_t)h * 4), w, h, (size_t)w * (size_t)h * 4};
        if (!G.pic.px) return;
    }
    mappic_draw(G.pic.px, w, h, t, ox, oy, G.m->id == G.here ? (const uint16_t *const *)G.copy : NULL);
    int s = t / 8, least = (int)(g_k * 3 + .5f);
    s = s < least ? least : s; s = s < 1 ? 1 : s;
    for (int pass = M_EXIT; G.ready == 1 && pass <= M_OPEN; pass++)
        for (int i = 0; i < G.nmark; i++) {
            const icon_t *ic = &k_icon[G.mark[i].kind];
            if (G.mark[i].kind == pass) put(&G.pic, ic, (int)(G.mark[i].x * (float)t) - ox - ic->w * s / 2, (int)(G.mark[i].y * (float)t) - oy - ic->h * s / 2, s);
        }
    if (G.ready == 1 && G.m->id == G.here) put(&G.pic, &k_icon[M_YOU], (int)(((float)G.hx + .5f) * (float)t) - ox - 11 * s / 2, (int)(((float)G.hy + .25f) * (float)t) - oy - 11 * s, s);  /* its tip on the hero */
    G.is.m = G.m; G.is.w = w; G.is.h = h; G.is.t = t; G.is.ox = ox; G.is.oy = oy; G.is.ready = G.ready;
    G.t = t;
    G.gen++;
}
/* a line of the right column: all by the height of a capital, so words and numbers stand on one line; right: x is where it ends */
static void words(float x, float y, float h, const char *s, float z, uint32_t c, int right) { bp_text_line(right ? x - bp_text_width(s, z) : x, y, h, s, z, c); }
static void small_arrow(float cx, float y, int up) { for (int i = 0; i < 8; i++) { const float w = 3.f * (float)(up ? i + 1 : 8 - i); bp_rect(cx - w / 2, y + 2 * (float)i, w, 2, 0, MK_WHITE, MK_WHITE, 1); } }
static void row_label(const mp_row *w, char *o, size_t n) {
    const char *s = line(mapnow_name(w->name)), *part = w->floor ? mp_part(s, 1) : after_colon(s);
    const size_t k = strlen(G.name);
    if (!part && k && !strncmp(s, G.name, k)) {  /* "Warship Engine Room" below "Warship": only the room, in a size that can be read */
        const char *p = s + k;
        while (*p == ' ' || *p == '-' || !strncmp(p, "\xe3\x80\x80", 3)) p += *p == ' ' || *p == '-' ? 1 : 3;
        if (p > s + k && *p) part = p;
    }
    snprintf(o, n, "%s", !w->known && !test_getenv("FFD_TEST_MAP_NAMES") ? "???" : part ? part : s);  /* TEST: all names, for the widths */
    if (w->n > 1 && !strcmp(o, G.name) && bp_text_width(o, 37) > g_l.left - (float)g_l.arrow / 2 - 14 - (SX + 87)) snprintf(o, n, "Main area");  /* the place's own name stands above: no tiny copy of it beside the arrows */
}
/* this floor has more than one map: an arrow for each side that has another one (no counter: owner, 12-28) */
static void more_areas(float y) {
    const mp_row *w = &G.p.row[G.row];
    mk_arrow(g_l.left, y + g_l.h / 2, g_l.arrow, -1, G.area > w->first ? MK_WHITE : 0x50ffffffu);
    mk_arrow(g_l.right, y + g_l.h / 2, g_l.arrow, 1, G.area + 1 < w->first + w->n ? MK_WHITE : 0x50ffffffu);
}
/* the bar "More areas" of a place without floors: its upper edge; < 0 = none */
static float areas_y(void) {
    if (G.p.nrow != 1 || G.p.narea < 2) return -1;
    const char *n = line(mapnow_name(G.p.row[0].name));
    return g_l.row_y + g_l.h * ((G.p.row[0].floor ? mp_part(n, 1) : after_colon(n)) ? 1.5f : .5f);
}
static void list(void) {
    char s[160];
    const float room = SW - 2 * PAD, H = g_l.h, arrows = SX + SW - g_l.left + g_l.arrow / 2 + 14;  /* arrows: the room they need at the right */
    bp_text_vc(SX + PAD, g_l.y0 + 14, 66, G.name, mk_fit(G.name, T_NAME, 22, room), MK_WHITE, 0);
    if (G.p.nrow == 1) {  /* nothing to choose from: the floor or part, if it has one */
        const char *n = line(mapnow_name(G.p.row[0].name)), *part = G.p.row[0].floor ? mp_part(n, 1) : after_colon(n);
        if (part) words(SX + 2 * PAD, g_l.row_y, H, part, mk_fit(part, T_ROW, 22, room - PAD), mk_soft(), 0);
        const float y = areas_y();
        if (y >= 0) {  /* a wood, a town: no floors, but other maps */
            mk_bar(SX + 12, y + 3, SW - 24, H - 6);
            words(SX + PAD, y, H, "More areas", mk_fit("More areas", T_ROW, 20, SW - PAD - arrows), MK_WHITE, 0);
            more_areas(y);
        }
        return;
    }
    const int top = list_top();
    for (int i = top; i < G.p.nrow && i < top + g_l.rows; i++) {
        const mp_row *w = &G.p.row[i];
        const float y = g_l.row_y + H * (float)(i - top);
        const int on = i == G.row;
        if (on) mk_bar(SX + 12, y + 3, SW - 24, H - 6);
        if (i == G.p.row_here) legend_icon(&k_icon[M_YOU], SX + 57, y + H / 2, 2.6f);
        row_label(w, s, sizeof s);
        if (on && w->n > 1) more_areas(y);
        words(SX + 87, y, H, s, mk_fit(s, T_ROW, 20, SW - 87 - (on && w->n > 1 ? arrows : PAD)), on || w->known ? MK_WHITE : mk_soft(), 0);
    }
    if (top > 0) small_arrow(SX + SW - 24, g_l.row_y - 14, 1);
    if (top + g_l.rows < G.p.nrow) small_arrow(SX + SW - 24, g_l.y0 + g_l.list_h - 24, 0);
}
/* chests and hidden items never together: a heading each, below it one line a number that says what it counts. One size for all of it */
static void numbers(void) {
    const struct { const char *t; const num_t *here, *all; } g[2] = {{"Chests", &G.box, &G.box_all}, {"Hidden items", &G.find, &G.find_all}};
    const char *const where[2] = {"This area", G.p.row[0].floor ? "All floors" : "All areas"};
    const int two = G.p.narea > 1;
    int lines = 0;
    float z = T_ROW;
    for (int i = 0; i < 2; i++) { lines += 1 + (two && g[i].all->n ? 2 : 0); z = mk_fit(g[i].t, z, 20, 300); z = mk_fit(where[i], z, 20, 300); }
    const float gap = lines > 4 ? 6 : 12, step = lines <= 4 ? 60 : fminf(60, 46 + (float)(g_l.num_h - 309) / (float)lines);
    float y = g_l.num_y + (g_l.num_h - step * (float)lines - gap) / 2;
    char v[40];
    for (int i = 0; i < 2; i++, y += gap) {
        words(SX + PAD, y, step, g[i].t, z, mk_soft(), 0);
        if (!two || !g[i].all->n) {  /* one line: the only map's number, or nothing at all in the whole place */
            if (g[i].all->n) snprintf(v, sizeof v, "%d / %d", g[i].all->got, g[i].all->n);
            words(SX + SW - PAD, y, step, g[i].all->n ? v : "none", z, MK_WHITE, 1);
            y += step;
            continue;
        }
        y += step;
        for (int k = 0; k < 2; k++, y += step) {
            const num_t *n = k ? g[i].all : g[i].here;
            const int no = !k && !G.m;
            if (no) snprintf(v, sizeof v, "???"); else if (n->n) snprintf(v, sizeof v, "%d / %d", n->got, n->n); else snprintf(v, sizeof v, "none");
            words(SX + 2 * PAD, y, step, where[k], z, MK_WHITE, 0);
            words(SX + SW - PAD, y, step, v, z, no ? mk_soft() : MK_WHITE, 1);
        }
    }
}
static void foot(float x, const char *t) {
    mk_window(x, g_l.foot_y, FOOT_W, g_l.foot_h);
    bp_text_box(x, g_l.foot_y, FOOT_W, g_l.foot_h, t, mk_fit(t, T_ROW, 20, FOOT_W - 40), MK_WHITE);
}
static void inside(void *user) {
    (void)user;
    const float mid = (float)(g_l.y0 + g_l.y1) / 2;
    mk_window(X0, g_l.title, 201, 80);
    bp_text_box(X0, g_l.title, 201, 80, "Map", MK_TITLE, MK_WHITE);
    mk_window(X0, g_l.y0, X1 - X0, g_l.y1 - g_l.y0);
    if (G.m && G.pic.px) bp_image(X0 + IN, g_l.y0 + IN, X1 - X0 - 2 * IN, g_l.y1 - g_l.y0 - 2 * IN, &G.pic, G.gen);
    if (!G.m) {
        bp_rect(X0 + IN, g_l.y0 + IN, X1 - X0 - 2 * IN, g_l.y1 - g_l.y0 - 2 * IN, 0, 0xff0c0c0cu, 0xff0c0c0cu, 1);
        bp_text((X0 + X1) / 2.f, mid - 15, "???", 90, mk_soft(), 1);
        bp_text((X0 + X1) / 2.f, mid + 70, "You haven't been here yet.", 44, MK_WHITE, 1);
    } else if (G.ready == 2) bp_text((X0 + X1) / 2.f, (g_l.y0 + g_l.y1) / 2.f, "The map cannot be shown.", 36, MK_WHITE, 1);
    mk_window(SX, g_l.y0, SW, g_l.list_h);
    list();
    mk_window(SX, g_l.num_y, SW, g_l.num_h);
    numbers();
    mk_window(SX, g_l.sign_y, SW, g_l.y1 - g_l.sign_y);
    static const struct { int kind; const char *t; int col, row; } k[4] = {{M_YOU, "You", 0, 0}, {M_EXIT, "Exit", 0, 1}, {M_CLOSED, "Closed chest", 1, 0}, {M_OPEN, "Open chest", 1, 1}};
    float z = T_SIGN, w[2];
    for (;; z -= 1) {  /* one size for the four, as large as the two columns have room */
        w[0] = fmaxf(bp_text_width(k[0].t, z), bp_text_width(k[1].t, z)); w[1] = fmaxf(bp_text_width(k[2].t, z), bp_text_width(k[3].t, z));
        if (z <= 20 || w[0] + w[1] + 2 * 54 + 2 * 24 + 18 <= SW) break;
    }
    const float x1 = SX + SW - 24 - w[1] - 54;  /* the second column ends at the frame's inner edge, or stands near the first */
    for (int i = 0; i < 4; i++) {
        const float x = k[i].col ? fminf(x1, SX + 24 + 54 + w[0] + 60) : SX + 24, y = (float)g_l.sign_y + (float)(g_l.y1 - g_l.sign_y - 135) / 2 + 68 * (float)k[i].row;
        legend_icon(&k_icon[k[i].kind], x + 21, y + 34, 3);
        words(x + 54, y, 68, k[i].t, z, MK_WHITE, 0);
    }
    if (!g_touch) return;
    if (G.m && G.can_zoom) foot(X1 - FOOT_W, G.zoom ? "Whole map" : "Zoom");
    foot(SX + SW - FOOT_W, "Back");
}
void mappage_draw(int w, int h, int touch, int style) {
    if (!G.p.narea) return;
    int btn[4], n = 0;
    const char *label[4];
    g_k = fminf((float)w / 1920, (float)h / 1080);
    layout(touch, h);
    if (G.m) {
        const int first = !G.ready;
        const uint64_t t0 = SDL_GetTicksNS();
        while (!G.ready) G.ready = mappic_step();  /* (one or two sheets, some milliseconds: rather that than a black frame) */
        const uint64_t t1 = SDL_GetTicksNS();
        picture((int)lroundf((X1 - X0 - 2 * IN) * g_k), (int)lroundf((g_l.y1 - g_l.y0 - 2 * IN) * g_k));
        if (first) rt_log("map page: the sheets in %.1f ms, the picture in %.1f ms\n", (double)(t1 - t0) / 1e6, (double)(SDL_GetTicksNS() - t1) / 1e6);
    }
    if (G.zoom) { btn[n] = OVG_DPAD; label[n++] = "Move"; }
    if (!G.zoom && G.p.nrow > 1) { btn[n] = OVG_DPAD_UD; label[n++] = G.p.row[0].floor ? "Floor" : "Part"; }
    if (!G.zoom && G.p.row[G.row].n > 1) { btn[n] = OVG_DPAD_LR; label[n++] = "Area"; }
    if (G.m && G.can_zoom) { btn[n] = OVG_Y; label[n++] = G.zoom ? "Whole map" : "Zoom"; }
    btn[n] = OVG_B; label[n++] = "Back";
    gl1_overlay_fill(0, 0, w, h, .03f, .05f, .16f, .93f);
    const mk_page_t p = {.x = X0, .y = g_l.title, .w = SX + SW - X0, .h = (touch ? g_l.foot_y + g_l.foot_h : g_l.y1) - g_l.title, .bare = 1, .draw = inside, .nkey = touch ? 0 : n, .btn = btn, .label = label, .style = style};
    mk_page(&p, w, h);
}

/* ---- a finger, or the mouse ---- */
enum { W_NONE, W_OUT, W_BACK, W_ZOOM, W_MAP, W_LEFT, W_RIGHT, W_LIST, W_ROW };  /* W_ROW + n: the n-th row that is drawn */
static int at(float wx, float wy, float *x, float *y) {
    *x = *y = 0;  /* (mk_point leaves them alone before the first picture) */
    const int in = mk_point(wx, wy, x, y);
    if (g_touch && *y >= g_l.foot_y - 4) {  /* the buttons at the foot, down to the screen's edge */
        if (*x >= SX + SW - FOOT_W - 8 && *x < SX + SW + 8) return W_BACK;
        if (G.m && G.can_zoom && *x >= X1 - FOOT_W - 8 && *x < X1 + 8) return W_ZOOM;
        return in ? W_NONE : W_OUT;
    }
    if (!in) return W_OUT;
    if (*x >= X0 && *x < X1 && *y >= g_l.y0 && *y < g_l.y1) return W_MAP;
    if (*x < SX || *y < g_l.y0 || *y >= g_l.y0 + g_l.list_h) return W_NONE;
    const int top = list_top(), one = G.p.nrow == 1, k = (int)floorf((*y - g_l.row_y) / g_l.h);
    const float y0 = one ? areas_y() : g_l.row_y + g_l.h * (float)(G.row - top);
    if (G.p.row[G.row].n > 1 && y0 >= 0 && *y >= y0 && *y < y0 + g_l.h) {  /* the arrows: each up to the middle between them */
        const float mid = (g_l.left + g_l.right) / 2;
        if (*x >= mid) return W_RIGHT;
        if (*x >= 2 * g_l.left - mid - 10) return W_LEFT;
    }
    return !one && k >= 0 && k < g_l.rows && top + k < G.p.nrow ? W_ROW + k : W_LIST;
}
static void zoom_to(float wx, float wy) {  /* that point of the picture to the middle */
    float x = 0, y = 0;
    mk_point(wx, wy, &x, &y);
    G.cx += (x - (X0 + X1) / 2.f) * g_k / (float)(G.t > 0 ? G.t : 1);
    G.cy += (y - (g_l.y0 + g_l.y1) / 2.f) * g_k / (float)(G.t > 0 ? G.t : 1);
    G.zoom = 1;
}
int mappage_touch(int action, float wx, float wy) {
    float x, y;
    if (!G.p.narea || !g_l.rows) return 0;
    const int what = at(wx, wy, &x, &y);
    if (action == 0) {
        T.on = 1; T.what = what; T.moved = 0; T.row = G.row; T.x0 = T.x = x; T.y0 = T.y = y;
        return 0;
    }
    if (!T.on) return 0;
    if (fabsf(x - T.x0) > 18 || fabsf(y - T.y0) > 18) T.moved = 1;
    if (action == 1) {
        if (!T.moved) return 0;
        if (T.what == W_MAP && G.zoom && G.t > 0) { G.cx -= (x - T.x) * g_k / (float)G.t; G.cy -= (y - T.y) * g_k / (float)G.t; }
        if (T.what >= W_LIST && G.p.nrow > 1) {  /* the list goes with the finger */
            int r = T.row - (int)lroundf((y - T.y0) / g_l.h);
            r = r < 0 ? 0 : r >= G.p.nrow ? G.p.nrow - 1 : r;
            if (r != G.row) to_row(r);
        }
        T.x = x; T.y = y;
        return 0;
    }
    T.on = 0;
    if (action != 2 || T.moved || what != T.what) return 0;
    if (what == W_BACK || what == W_OUT) return 1;
    if (what == W_ZOOM) mappage_press(PB_Y);
    else if (what == W_MAP) { if (!G.zoom && G.can_zoom) zoom_to(wx, wy); }
    else if (what == W_LEFT || what == W_RIGHT) to_area(what == W_LEFT ? -1 : 1);
    else if (what >= W_ROW && list_top() + what - W_ROW != G.row) to_row(list_top() + what - W_ROW);
    return 0;
}
void mappage_pinch(float grown, float wx, float wy) {
    T.on = 0;  /* (two fingers: no tap and no move of one) */
    if (grown > 1.2f && !G.zoom && G.can_zoom) zoom_to(wx, wy);
    if (grown < .83f && G.zoom) G.zoom = 0;
}
