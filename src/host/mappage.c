/* See mappage.h. Positions in page units, 1920 x 1080 (menukit.h). */
#include "mappage.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL_timer.h>
#include "custom_assets.h"
#include "holdbtn.h"
#include "mappic.h"
#include "mapsign.h"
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
typedef struct { uint8_t kind, door; int num; float x, y; } mark_t;  /* the middle of its cells, in cells; num: the number above an exit (mp_number), door: a house's (mp_house) */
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
    int view, zoom; float cx, cy;            /* view: the player wants it close up; zoom: it is (not a small map, not "???"); the middle of the picture, in cells */
    int doors, boxes;                        /* the place has doors to houses, chests: for the signs at the lower right */
    int can_zoom, t;                         /* as drawn last */
    ov_canvas pic; uint32_t gen, sent;       /* the map's window; gen: another number = another picture; sent: the one that is on the graphics card */
    int ready; struct { const md_map *m; int w, h, t, ox, oy, ready; } is;  /* what the picture shows */
    struct { const md_map *m; int win, high, t, side, x0, y0, x1, y1, made; mv_set set; uint8_t there[MV_PIECES]; } big;  /* close up: the map in pieces on the graphics card, made when the view comes near; what of it can be seen at all, in dots */
    int shown, late;                         /* what lies below the page: 0 = nothing yet, 1 = the ground of an unknown area, 2 = pic, 3 = the pieces; late: another map comes with the next frame */
    int vx, vy, gx, gy; uint64_t began;      /* the map's dot at the window's corner; where a move began, and when (0 = none) */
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
    G.mark[G.nmark++] = (mark_t){.kind = (uint8_t)kind, .x = x, .y = y};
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
        const int n = G.nmark;
        add(M_EXIT, (float)(x0 + x1) / 2, (float)(y0 + y1) / 2);
        if (G.nmark > n) { G.mark[n].num = mp_number(&G.p, m->id, &m->exit[i]); G.mark[n].door = mp_house(&G.p, m->id, &m->exit[i]) != 0; }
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
static void drop_pieces(void) {
    for (int i = 0; i < MV_PIECES; i++) if (G.big.there[i]) gl1_overlay_layer_put(GL1_LAYER_MAP + 1 + i, (const uint8_t[4]){0}, 1, 1);
    memset(&G.big, 0, sizeof G.big);
}
void mappage_close(void) {
    if (G.nall) rt_log("map page: closed, %d maps given back, %d pieces drawn\n", G.nall, G.big.made);
    if (G.sent) gl1_overlay_layer_put(GL1_LAYER_MAP, (const uint8_t[4]){0}, 1, 1);  /* (its memory on the graphics card, too) */
    drop_pieces();
    mappic_free();
    mapsign_free();
    mp_free(&G.p);
    mp_names_free(&G.eng);
    md_free(G.all, G.nall);
    for (int i = 0; i < 8; i++) free(G.copy[i]);
    free(G.mark); free(G.pic.px);
    const uint32_t gen = G.gen;
    memset(&G, 0, sizeof G);
    G.gen = gen;
}
static int g_win_w, g_win_h;  /* the map's window, in pixels, as drawn last */
static int dots(int w, int h) {  /* dots a tile with all of the map in the window; says whether it can be shown closer, and if it is. */
    const int s8 = (int)(g_k * 6 + .5f), most = (s8 > 1 ? s8 : 1) * 8, big = (int)ceilf(g_k * 2 - .1f) * 16;  /* at most 48 dots a tile at 1920 x 1080; zoomed in 32, always a whole step of the pixel art, so it is sharp */
    int t = mappic_fit(G.v.x1 - G.v.x0, G.v.y1 - G.v.y0, w, h);
    t = t > most ? most : t;
    G.can_zoom = t < big;
    G.zoom = G.view && G.can_zoom;
    return G.zoom ? big : t;
}
static void middle(void) {  /* on the hero, else on the middle of the rooms */
    if (G.m->id == G.here) { G.cx = (float)G.hx + .5f; G.cy = (float)G.hy + .5f; }
    else { G.cx = (float)(G.v.x0 + G.v.x1) / 2; G.cy = (float)(G.v.y0 + G.v.y1) / 2; }
}
static void show(int area) {  /* an area of the list, in the view the player is in */
    const settings_t *s = &g_settings;
    G.area = area;
    for (G.row = 0; G.row + 1 < G.p.nrow && G.p.row[G.row + 1].first <= area; G.row++) {}
    const md_map *m = G.p.area[area].known ? map_of(G.p.area[area].map) : NULL;
    if (m == G.m && m) return;
    G.m = m;
    G.nmark = 0; G.zoom = 0; G.can_zoom = 0; G.began = 0;
    G.box = G.find = (num_t){0, 0};
    if (!m) return;
    exits(m);
    chests(m);
    used(m);
    mappic_begin(m, s->pixel_mode ? s->pix_src[PXC_TILES] : PXS_ORIG, settings_art_set(s, PXC_TILES));
    G.ready = 0;
    middle();
    if (g_win_w) dots(g_win_w, g_win_h);  /* (a press may come before the next picture) */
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
    { const char *e = test_getenv("FFD_TEST_HERO"); if (e) sscanf(e, "%d:%d", &G.hx, &G.hy); }  /* TEST x:y: the leader's sign on this field, for the map's edges */
    G.view = 1;  /* it opens closer, on the hero (owner, 12-28) */
    totals();
    int pic = -1, col = 0;
    mapsign_begin(mapnow_hero(&pic, &col) ? pic : -1, col);
    G.boxes = G.box_all.n > 0;
    for (int a = 0; a < G.p.narea && !G.doors; a++) {
        const md_map *k = map_of(G.p.area[a].map);
        for (int i = 0; k && i < k->nexit && !G.doors; i++) G.doors = k->exit[i].plain && mp_house(&G.p, k->id, &k->exit[i]);
    }
    show(G.p.area_here);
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
/* A on a "???": the room is shown as one the party has been to; held down, all of the list (owner 12-30: until the page closes, nothing is kept) */
static hold_t g_hold;
static void reveal(int area) { G.p.area[area].known = 1; for (int r = 0; r < G.p.nrow; r++) if (area >= G.p.row[r].first && area < G.p.row[r].first + G.p.row[r].n) G.p.row[r].known = 1; }
static void reveal_now(int all) {
    for (int a = 0; a < G.p.narea; a++) if (all || a == G.area) reveal(a);
    show(G.area);
}
void mappage_release(int pb) { if (pb == PB_A) g_hold.on = 0; }
/* all of these go round: after the last one the first, before the first the last (owner, 12-30). A finger that drags the list stops at its ends */
static void next_row(int d) { if (G.p.nrow > 1) to_row((G.row + d + G.p.nrow) % G.p.nrow); }
static void to_area(int d) {  /* the areas of this row */
    const mp_row *w = &G.p.row[G.row];
    if (w->n > 1) show(w->first + (G.area - w->first + d + w->n) % w->n);
}
static void next_area(int d) { if (G.p.narea > 1) show((G.area + d + G.p.narea) % G.p.narea); }  /* all areas of the list, one after the other */

static void move(float x, float y) { G.cx += x; G.cy += y; G.gx = G.vx; G.gy = G.vy; G.began = SDL_GetTicksNS(); }  /* it glides there from where it is now */
int mappage_press(int pb) {
    const float step = 4;
    if (pb != PB_A) g_hold.on = 0;
    switch (pb) {
    case PB_A: if (!G.p.area[G.area].known) { reveal_now(0); hold_start(&g_hold); } break;
    case PB_B: case PB_START: case PB_X: return 1;
    case PB_L: next_area(-1); break;
    case PB_R: next_area(1); break;
    case PB_Y:
        if (!G.can_zoom) break;
        G.view = G.zoom = !G.zoom;
        if (G.m->id == G.here) middle();
        break;
    /* a map that can be shown closer: the D-pad moves it, and does nothing while all of it is shown. A small one, or "???": it chooses, too */
    case PB_LEFT: if (G.zoom) move(-step, 0); else if (!G.can_zoom) to_area(-1); break;
    case PB_RIGHT: if (G.zoom) move(step, 0); else if (!G.can_zoom) to_area(1); break;
    case PB_UP: if (G.zoom) move(0, -step); else if (!G.can_zoom) next_row(-1); break;
    case PB_DOWN: if (G.zoom) move(0, step); else if (!G.can_zoom) next_row(1); break;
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
/* the signs stand on the lower edge of their cell. Whole steps of the pixel art: while all of the map is shown by the page's size, close up as large as the map's own things.
 * The same in every strip of the map: nothing here may ask what part of it is drawn */
static mv_box g_to;  /* as far as the view goes on this map: a sign that would stick out there (its field at the map's edge) moves in */
static int in(int at, int size, int from, int to) { return at < from ? from : at + size > to ? to - size : at; }
typedef struct { const ov_canvas *pic; int x, y; } spot_t;
static spot_t exit_spot(const mark_t *m, int t, int big) {
    const ov_canvas *p = m->door && mapsign_there(MS_DOOR) ? mapsign_pic(MS_DOOR, big) : mapsign_pic(MS_STAIRS, (int)fmaxf(g_k < .5f ? 1 : 2, G.zoom ? (float)big : roundf(2 * g_k)));
    if (!p) return (spot_t){0};
    return (spot_t){p, in((int)(m->x * (float)t) - p->w / 2, p->w, g_to.x0, g_to.x1), in((int)((m->y + .5f) * (float)t) - p->h, p->h, g_to.y0, g_to.y1)};
}
static int touches(int x, int y, int w, int h, const spot_t *b) { return b->pic && x < b->x + b->pic->w && b->x < x + w && y < b->y + b->pic->h && b->y < y + h; }
static spot_t hero_spot(int t, int big) {  /* the party's leader; no picture = not on this map, or not known */
    const ov_canvas *h = G.m->id == G.here ? mapsign_pic(MS_HERO, big) : NULL;
    if (!h) return (spot_t){0};
    return (spot_t){h, in((int)(((float)G.hx + .5f) * (float)t) - h->w / 2, h->w, g_to.x0, g_to.x1), in((int)((float)(G.hy + 1) * (float)t) - h->h, h->h, g_to.y0, g_to.y1)};
}
static int below(const spot_t *s, const spot_t *h) {  /* the leader stands on this sign: at least half of it lies below theirs */
    if (!s->pic || !h->pic) return 0;
    const int w = (s->x + s->pic->w < h->x + h->pic->w ? s->x + s->pic->w : h->x + h->pic->w) - (s->x > h->x ? s->x : h->x), e = (s->y + s->pic->h < h->y + h->pic->h ? s->y + s->pic->h : h->y + h->pic->h) - (s->y > h->y ? s->y : h->y);
    return w > 0 && e > 0 && 2 * w * e >= s->pic->w * s->pic->h;
}
static void marks(ov_canvas *c, int t, int ox, int oy) {
    const int dot = G.zoom ? (t + 8) / 16 : (int)fmaxf(1, roundf(1.5f * g_k)), old = (int)fmaxf(1, (float)(t / 8 > (int)(g_k * 3 + .5f) ? t / 8 : (int)(g_k * 3 + .5f)));
    const spot_t hero = hero_spot(t, dot);
    for (int i = 0; i < G.nmark; i++) if (G.mark[i].kind == M_EXIT) { const spot_t s = exit_spot(&G.mark[i], t, dot); if (!below(&s, &hero)) mapsign_put(c, s.pic, s.x - ox, s.y - oy); }  /* (where the leader stands: only a rim of it would show) */
    for (int kind = M_CLOSED; kind <= M_OPEN; kind++)
        for (int i = 0; i < G.nmark; i++) {
            const mark_t *m = &G.mark[i];
            if (m->kind != kind) continue;
            const ov_canvas *p = mapsign_pic(kind == M_OPEN ? MS_OPEN : MS_CLOSED, dot);
            const icon_t *ic = &k_icon[kind];
            if (p) mapsign_put(c, p, in((int)(m->x * (float)t) - p->w / 2, p->w, g_to.x0, g_to.x1) - ox, in((int)(m->y * (float)t) - p->h / 2, p->h, g_to.y0, g_to.y1) - oy);
            else put(c, ic, (int)(m->x * (float)t) - ox - ic->w * old / 2, (int)(m->y * (float)t) - oy - ic->h * old / 2, old);
        }
    for (int i = 0; i < G.nmark; i++) {  /* the numbers: above their sign, or below it where they would cover a neighbour's */
        if (G.mark[i].kind != M_EXIT || !G.mark[i].num) continue;
        const ov_canvas *p = mapsign_number(G.mark[i].num, dot);
        const spot_t s = exit_spot(&G.mark[i], t, dot);
        if (!p || !s.pic || below(&s, &hero)) continue;
        const int x = in(s.x + s.pic->w / 2 - p->w / 2, p->w, g_to.x0, g_to.x1);
        int y = s.y - p->h, over = y < g_to.y0;
        for (int j = 0; j < G.nmark; j++) if (j != i && G.mark[j].kind == M_EXIT) { const spot_t b = exit_spot(&G.mark[j], t, dot); over |= touches(x, y, p->w, p->h, &b); }
        if (over) y = s.y + s.pic->h;
        mapsign_put(c, p, x - ox, y - oy);
    }
    if (G.m->id != G.here) return;
    const ov_canvas *h = hero.pic, *a = mapsign_pic(MS_ARROW, (int)fmaxf(1, roundf(3 * g_k)));
    const int hx = (int)(((float)G.hx + .5f) * (float)t);
    if (h && a) {  /* the leader, and a small arrow above; where the map ends there, below and pointing up */
        const int x = hero.x, y = hero.y, under = y - a->h < g_to.y0;
        mapsign_put(c, h, x - ox, y - oy);
        mapsign_put_up(c, a, x + h->w / 2 - a->w / 2 - ox, (under ? y + h->h : y - a->h) - oy, under);
    } else put(c, &k_icon[M_YOU], hx - ox - 11 * old / 2, (int)(((float)G.hy + .25f) * (float)t) - oy - 11 * old, old);  /* its tip on the hero */
}
#ifdef __ANDROID__
enum { MOST = 32 << 20 };
#else
enum { MOST = 64 << 20 };
#endif
_Static_assert(GL1_LAYER_MAP + 1 + MV_PIECES <= GL1_LAYERS, "gl1.h: more layers");
/* close up: every piece the view needs now, and then those near it, for a small part of the frame's time, so that they are there when the map moves on */
static void pieces(int w, int h, int t, int dark) {
    const uint64_t t0 = SDL_GetTicksNS();
    if (G.big.m != G.m || G.big.win != w || G.big.high != h || G.big.t != t) {
        const int side = g_k > 2.2f ? 512 : 256;
        if (G.big.side != side) drop_pieces();
        memset(&G.big.set, 0, sizeof G.big.set);  /* (another map: the places are empty, but their pictures on the graphics card stay to be written again. To make some thirty new ones took longer than to draw them) */
        G.big.m = G.m; G.big.win = w; G.big.high = h; G.big.t = t; G.big.side = side;
        mv_range(G.v.x0, G.v.x1, G.m->w, dark, t, w, &G.big.x0, &G.big.x1); mv_range(G.v.y0, G.v.y1, G.m->h, dark, t, h, &G.big.y0, &G.big.y1);
        G.big.x1 += w; G.big.y1 += h;
        g_to = (mv_box){G.big.x0, G.big.y0, G.big.x1, G.big.y1};
        const int one = G.big.side * G.big.side * 4, need = (w / G.big.side + 2) * (h / G.big.side + 2);
        G.big.set.n = MOST / one > need ? MOST / one : need;
        if (G.big.set.n > MV_PIECES) G.big.set.n = MV_PIECES;
    }
    const int side = G.big.side;
    const mv_box view = mv_pieces(G.vx, G.vy, G.vx + w, G.vy + h, side), all = mv_pieces(G.big.x0, G.big.y0, G.big.x1, G.big.y1, side);
    G.big.set.now++;
    for (int i = 0; i < G.big.set.n; i++) { mv_piece *p = &G.big.set.p[i]; if (p->seen && p->x >= view.x0 && p->x < view.x1 && p->y >= view.y0 && p->y < view.y1) p->seen = G.big.set.now; }
    ov_canvas c = {NULL, side, side, (size_t)side * (size_t)side * 4};
    int ahead = 0;
    for (int x = 0, y = 0, is; (is = mv_want(&G.big.set, view, all, &x, &y)) == 2 || (is && ahead < 4 && SDL_GetTicksNS() - t0 < 1500000); ahead++) {
        const int at = mv_place(&G.big.set, view, x, y);
        if (at < 0 || (!c.px && !(c.px = malloc(c.cap)))) break;
        mappic_draw(c.px, side, side, t, x * side, y * side, G.m->id == G.here ? (const uint16_t *const *)G.copy : NULL);
        marks(&c, t, x * side, y * side);
        gl1_overlay_layer_put(GL1_LAYER_MAP + 1 + at, c.px, side, side);
        G.big.there[at] = 1;
        G.big.made++;
    }
    free(c.px);
}
static void picture(int w, int h) {
    g_win_w = w; g_win_h = h;
    const int t = dots(w, h);
    const int dark = mappic_dark(), ox = mv_at(&G.cx, G.v.x0, G.v.x1, G.m->w, dark, t, w), oy = mv_at(&G.cy, G.v.y0, G.v.y1, G.m->h, dark, t, h);
    const float ms = G.began ? (float)(SDL_GetTicksNS() - G.began) / 1e6f : MV_MOVE;
    if (ms >= MV_MOVE || G.t != t) G.began = 0;
    G.vx = G.began ? mv_glide(G.gx, ox, ms) : ox; G.vy = G.began ? mv_glide(G.gy, oy, ms) : oy;
    G.t = t;
    if (G.zoom && G.ready == 1) { pieces(w, h, t, dark); return; }
    if (G.is.m == G.m && G.is.w == w && G.is.h == h && G.is.t == t && G.is.ox == ox && G.is.oy == oy && G.is.ready == G.ready && G.pic.px) return;
    if (G.pic.w != w || G.pic.h != h || !G.pic.px) {
        free(G.pic.px);
        G.pic = (ov_canvas){malloc((size_t)w * (size_t)h * 4), w, h, (size_t)w * (size_t)h * 4};
        if (!G.pic.px) return;
    }
    mappic_draw(G.pic.px, w, h, t, ox, oy, G.m->id == G.here ? (const uint16_t *const *)G.copy : NULL);
    g_to = (mv_box){ox, oy, ox + w, oy + h};
    if (G.ready == 1) marks(&G.pic, t, ox, oy);
    G.is.m = G.m; G.is.w = w; G.is.h = h; G.is.t = t; G.is.ox = ox; G.is.oy = oy; G.is.ready = G.ready;
    G.gen++;
}
#define NOTHING 0xff0c0c0cu  /* the ground of an area the party has not been to */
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
/* this floor has more than one map: an arrow at each side, for they go round (no counter: owner, 12-28) */
static void more_areas(float y) {
    mk_arrow(g_l.left, y + g_l.h / 2, g_l.arrow, -1, MK_WHITE);
    mk_arrow(g_l.right, y + g_l.h / 2, g_l.arrow, 1, MK_WHITE);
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
            char now[160], *more = NULL;
            mp_label(now, sizeof now, &G.p, G.area, G.all, G.nall, mapnow_text);  /* which one it is; with the hero's sign where the party is */
            if (!now[0]) snprintf(now, sizeof now, "More areas");
            const float wide = SW - 87 - arrows;
            if (mk_fit(now, T_ROW, 20, wide) < 34) more = strstr(now, " / ") ? strstr(now, " / ") + 3 : strstr(now, ", ") ? strstr(now, ", ") + 2 : NULL;  /* "Armorer / Weaponsmith": two lines rather than tiny words */
            mk_bar(SX + 12, y + 3, SW - 24, (more ? 2 * H - 10 : H) - 6);
            if (G.area == G.p.area_here) legend_icon(&k_icon[M_YOU], SX + 57, y + H / 2, 2.6f);
            if (more) { words(SX + 87, y + H - 10, H, more, mk_fit(more, T_ROW, 20, SW - 87 - PAD), MK_WHITE, 0); more[-1] = 0; }
            words(SX + 87, y, H, now, mk_fit(now, T_ROW, 20, wide), MK_WHITE, 0);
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
static float row_wide(const char *s) { return bp_text_width(s, T_ROW); }
/* chests and hidden items never together: a heading each, below it one line a number that says what it counts. One size for all of it */
static void numbers(void) {
    const struct { const char *t; const num_t *here, *all; } g[2] = {{"Chests", &G.box, &G.box_all}, {"Hidden items", &G.find, &G.find_all}};
    char now[160];
    mp_short(now, sizeof now, &G.p.area[G.area]);
    if (G.p.area[G.area].known) mp_label(now, sizeof now, &G.p, G.area, G.all, G.nall, mapnow_text);  /* the name it has in the list; where the list shows the parts of a town, it stands only here */
    float value = 0;  /* what stands at the right of that line */
    for (int i = 0; i < 2; i++) if (g[i].all->n) {
        char v[40];
        snprintf(v, sizeof v, !G.m ? "???" : g[i].here->n ? "%d / %d" : "none", g[i].here->got, g[i].here->n);
        value = fmaxf(value, bp_text_width(v, T_ROW));
    }
    const float room = SW - 3 * PAD - 18 - value;
    mp_cut(now, sizeof now, row_wide, room);  /* too long for the line: "Inn / Sund..." (owner 12-29) */
    const char *const where[2] = {now[0] ? now : "This area", G.p.row[0].floor ? "All floors" : "All areas"};
    const int two = G.p.narea > 1;
    int lines = 0;
    float z = T_ROW;
    for (int i = 0; i < 2; i++) { lines += 1 + (two && g[i].all->n ? 2 : 0); z = mk_fit(g[i].t, z, 20, 300); if (i || !now[0]) z = mk_fit(where[i], z, 20, 300); }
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
/* what the signs mean: only those this place has. Two rows, or three where it has all five */
static void signs(void) {
    struct { int kind, pic; const char *t; int col, row; } k[5] = {{M_YOU, MS_ARROW, "You", 0, 0}, {M_EXIT, MS_STAIRS, "Exit", 0, 1}};
    int n = 2;
    const int doors = G.doors && mapsign_there(MS_DOOR), three = doors && G.boxes;
    if (doors) { k[n].kind = M_EXIT; k[n].pic = MS_DOOR; k[n].t = "Door"; k[n].col = !three; k[n++].row = three ? 2 : 0; }
    if (G.boxes) { k[n].kind = M_CLOSED; k[n].pic = MS_CLOSED; k[n].t = "Closed chest"; k[n].col = 1; k[n++].row = 0; k[n].kind = M_OPEN; k[n].pic = MS_OPEN; k[n].t = "Open chest"; k[n].col = 1; k[n++].row = 1; }
    const float step = three ? fminf(56, (float)(g_l.y1 - g_l.sign_y - 20) / 3) : 68;
    float z = three ? 34 : T_SIGN, w[2];
    for (;; z -= 1) {  /* one size for all, as large as the two columns have room */
        w[0] = w[1] = 0;
        for (int i = 0; i < n; i++) w[k[i].col] = fmaxf(w[k[i].col], bp_text_width(k[i].t, z));
        if (z <= 20 || w[0] + w[1] + 2 * 54 + 2 * 24 + 18 <= SW) break;
    }
    const float x1 = SX + SW - 24 - w[1] - 54;  /* the second column ends at the frame's inner edge, or stands near the first */
    for (int i = 0; i < n; i++) {
        const float x = k[i].col ? fminf(x1, SX + 24 + 54 + w[0] + 60) : SX + 24, y = (float)g_l.sign_y + ((float)(g_l.y1 - g_l.sign_y) - step * (three ? 3 : 2)) / 2 + step * (float)k[i].row;
        const ov_canvas *p = i < 2 ? NULL : mapsign_pic(k[i].pic, (int)fmaxf(1, floorf((k[i].pic == MS_DOOR ? 2 : 1.5f) * g_k + .5f)));
        if (p) bp_sprite_exact(x + 21, y + step / 2, p, (uint32_t)(k[i].pic + 1) * 131u + ((uint32_t)custom_art_gen() * 7u ^ pixpack_example_key() ^ (uint32_t)g_settings.pixel_mode << 30));
        else legend_icon(&k_icon[k[i].kind], x + 21, y + step / 2, three ? 2.6f : 3);
        words(x + 54, y, step, k[i].t, z, MK_WHITE, 0);
    }
}
static void on_ground(float y, const char *t, float z) { const float w = bp_text_width(t, z) + 2 * z; bp_rect((X0 + X1 - w) / 2, y - 1.1f * z, w, 1.6f * z, 0, NOTHING, NOTHING, 1); }
static void inside(void *user) {
    (void)user;
    const float mid = (float)(g_l.y0 + g_l.y1) / 2;
    mk_window(X0, g_l.title, 201, 80);
    bp_text_box(X0, g_l.title, 201, 80, "Map", MK_TITLE, MK_WHITE);
    mk_window(X0, g_l.y0, X1 - X0, g_l.y1 - g_l.y0);
    bp_hole(X0 + IN, g_l.y0 + IN, X1 - X0 - 2 * IN, g_l.y1 - g_l.y0 - 2 * IN);  /* the map lies below, or the dark ground of an unknown area: under_page */
    /* (below the words the same ground: they need one that is not see-through) */
    const int unknown = !G.m || (G.late && G.shown == 1);  /* (the words stay until the map is there: never an empty window between) */
    if (unknown) { on_ground(mid - 15, "???", 90); on_ground(mid + 70, "You haven't been here yet.", 44); }
    else if (G.ready == 2) on_ground(mid, "The map cannot be shown.", 36);
    if (unknown) {
        bp_text((X0 + X1) / 2.f, mid - 15, "???", 90, mk_soft(), 1);
        bp_text((X0 + X1) / 2.f, mid + 70, "You haven't been here yet.", 44, MK_WHITE, 1);
    } else if (G.ready == 2) bp_text((X0 + X1) / 2.f, mid, "The map cannot be shown.", 36, MK_WHITE, 1);
    mk_window(SX, g_l.y0, SW, g_l.list_h);
    list();
    mk_window(SX, g_l.num_y, SW, g_l.num_h);
    numbers();
    mk_window(SX, g_l.sign_y, SW, g_l.y1 - g_l.sign_y);
    signs();
    if (!g_touch) return;
    if (!G.m) foot(X1 - FOOT_W, HOLD_WORDS);
    else if (G.can_zoom) foot(X1 - FOOT_W, G.zoom ? "Whole map" : "Zoom");
    foot(SX + SW - FOOT_W, "Back");
}
/* the map lies below the page as a picture of its own, exactly where the page has a hole for it: so a move sends only that, and the page with all its words stays as it is */
static void under_page(int w, int h) {
    const float ox = ((float)w - 1920 * g_k) / 2, oy = ((float)h - 1080 * g_k) / 2;  /* as mk_page */
    const float x = floorf(ox + (X0 + IN) * g_k + .5f), y = floorf(oy + (float)(g_l.y0 + IN) * g_k + .5f);
    if (G.shown < 2) {
        gl1_overlay_fill((int)x, (int)y, (int)lroundf((X1 - X0 - 2 * IN) * g_k), (int)lroundf((float)(g_l.y1 - g_l.y0 - 2 * IN) * g_k), (NOTHING & 255) / 255.f, (NOTHING >> 8 & 255) / 255.f, (NOTHING >> 16 & 255) / 255.f, 1);
        return;
    }
    if (G.shown == 3) {
        const int side = G.big.side;
        for (int i = 0; i < G.big.set.n; i++) {
            const mv_piece *p = &G.big.set.p[i];
            if (p->seen != G.big.set.now) continue;
            const int px = p->x * side - G.vx, py = p->y * side - G.vy;  /* where it lies in the window; what sticks out is left away */
            const int a0 = px < 0 ? -px : 0, b0 = py < 0 ? -py : 0, a1 = px + side > G.big.win ? G.big.win - px : side, b1 = py + side > G.big.high ? G.big.high - py : side;
            if (a0 < a1 && b0 < b1) gl1_overlay_layer_draw(GL1_LAYER_MAP + 1 + i, x + (float)(px + a0), y + (float)(py + b0), (float)(a1 - a0), (float)(b1 - b0), (float)a0 / (float)side, (float)b0 / (float)side, (float)a1 / (float)side, (float)b1 / (float)side, 1);
        }
        return;
    }
    if (!G.pic.px || !G.pic.w) return;
    if (G.sent != G.gen || !gl1_overlay_layer_has(GL1_LAYER_MAP, G.pic.w, G.pic.h)) { gl1_overlay_layer_put(GL1_LAYER_MAP, G.pic.px, G.pic.w, G.pic.h); G.sent = G.gen; }
    gl1_overlay_layer_draw(GL1_LAYER_MAP, x, y, (float)G.pic.w, (float)G.pic.h, 0, 0, 1, 1, 1);
}
void mappage_draw(int w, int h, int touch, int style) {
    if (!G.p.narea) return;
    int btn[6], n = 0;
    const char *label[6];
    g_k = fminf((float)w / 1920, (float)h / 1080);
    layout(touch, h);
    if (hold_due(&g_hold)) { reveal_now(1); T.moved |= T.on; }  /* (the finger that did it is no tap any more) */
    if (G.m && !G.ready && G.shown && !G.late) G.late = 1;  /* another area: its name and numbers now, its map with the next frame (at 4K each is some milliseconds of work) */
    else if (!G.m) { G.shown = 1; G.late = 0; }
    else {
        const int first = !G.ready;
        G.late = 0;
        const uint64_t t0 = SDL_GetTicksNS();
        while (!G.ready) G.ready = mappic_step();  /* (one or two sheets, some milliseconds: rather that than a black frame) */
        const uint64_t t1 = SDL_GetTicksNS();
        picture((int)lroundf((X1 - X0 - 2 * IN) * g_k), (int)lroundf((g_l.y1 - g_l.y0 - 2 * IN) * g_k));
        if (first) rt_log("map page: the sheets in %.1f ms, the picture in %.1f ms\n", (double)(t1 - t0) / 1e6, (double)(SDL_GetTicksNS() - t1) / 1e6);
        G.shown = G.ready != 1 ? 1 : G.zoom && G.big.m == G.m && G.big.t == G.t ? 3 : G.pic.px && G.pic.w ? 2 : 1;
    }
    if (G.zoom) { btn[n] = OVG_DPAD; label[n++] = "Move"; }
    if (G.p.narea > 1) { btn[n] = OVG_L; label[n++] = ""; btn[n] = OVG_R; label[n++] = G.p.nrow < 2 ? "Area" : G.p.row[0].floor ? "Floor" : "Part"; }
    if (!G.m) { btn[n] = OVG_A; label[n++] = HOLD_WORDS; }
    if (G.m && G.can_zoom) { btn[n] = OVG_Y; label[n++] = G.zoom ? "Whole map" : "Zoom"; }
    btn[n] = OVG_B; label[n++] = "Back";
    gl1_overlay_fill(0, 0, w, h, .03f, .05f, .16f, .93f);
    const mk_page_t p = {.x = X0, .y = g_l.title, .w = SX + SW - X0, .h = (touch ? g_l.foot_y + g_l.foot_h : g_l.y1) - g_l.title, .bare = 1, .draw = inside, .nkey = touch ? 0 : n, .btn = btn, .label = label, .style = style};
    under_page(w, h);
    mk_page(&p, w, h);
}

/* ---- a finger, or the mouse ---- */
enum { W_NONE, W_OUT, W_BACK, W_ZOOM, W_SHOW, W_MAP, W_LEFT, W_RIGHT, W_LIST, W_ROW };  /* W_ROW + n: the n-th row that is drawn */
static int at(float wx, float wy, float *x, float *y) {
    *x = *y = 0;  /* (mk_point leaves them alone before the first picture) */
    const int in = mk_point(wx, wy, x, y);
    if (g_touch && *y >= g_l.foot_y - 4) {  /* the buttons at the foot, down to the screen's edge */
        if (*x >= SX + SW - FOOT_W - 8 && *x < SX + SW + 8) return W_BACK;
        if ((!G.m || G.can_zoom) && *x >= X1 - FOOT_W - 8 && *x < X1 + 8) return G.m ? W_ZOOM : W_SHOW;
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
    G.view = G.zoom = 1;
}
int mappage_touch(int action, float wx, float wy) {
    float x, y;
    if (!G.p.narea || !g_l.rows) return 0;
    const int what = at(wx, wy, &x, &y);
    if (action == 0) {
        T.on = 1; T.what = what; T.moved = 0; T.row = G.row; T.x0 = T.x = x; T.y0 = T.y = y;
        if (what == W_SHOW) hold_start(&g_hold); else g_hold.on = 0;
        return 0;
    }
    if (!T.on) return 0;
    if (fabsf(x - T.x0) > 18 || fabsf(y - T.y0) > 18) T.moved = 1;
    if (T.moved || action != 1) g_hold.on = 0;
    if (action == 1) {
        if (!T.moved) return 0;
        if (T.what == W_MAP && G.zoom && G.t > 0) { G.began = 0; G.cx -= (x - T.x) * g_k / (float)G.t; G.cy -= (y - T.y) * g_k / (float)G.t; }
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
    else if (what == W_SHOW) reveal_now(0);
    else if (what == W_MAP) { if (!G.zoom && G.can_zoom) zoom_to(wx, wy); }
    else if (what == W_LEFT || what == W_RIGHT) to_area(what == W_LEFT ? -1 : 1);
    else if (what >= W_ROW && list_top() + what - W_ROW != G.row) to_row(list_top() + what - W_ROW);
    return 0;
}
void mappage_pinch(float grown, float wx, float wy) {
    T.on = 0;  /* (two fingers: no tap and no move of one) */
    if (grown > 1.2f && !G.zoom && G.can_zoom) zoom_to(wx, wy);
    if (grown < .83f && G.zoom) G.view = G.zoom = 0;
}
