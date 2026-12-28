/* Test of the map page's places and floors (src/runtime/mapplace.c) on made-up maps and names, no game data. tools/ci/host-checks.sh runs it.
 *   cc -O1 -Wall -Werror -o mapplace-test tools/win/mapplace-test.c && ./mapplace-test          (with -fsanitize=address,undefined: no report) */
#include "../../src/runtime/mapdata.c"
#include "../../src/runtime/mapplace.c"

static int g_bad;
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "PASS" : "FAIL", what); g_bad += !ok; }
static uint8_t g_f[8192];
static size_t g_n;
static uint8_t *file(void *u, const char *name, size_t *len) { (void)u; if (strcmp(name, "system_message.dat")) return NULL; uint8_t *p = malloc(g_n ? g_n : 1); memcpy(p, g_f, g_n); *len = g_n; return p; }
static const char *const k_name[] = {"none", "Cave B1F", "Cave B2F", "Tower 1F", "Tower 2F", "Tower Top Floor", "Wood", "Town: Inn", "Town", "Hill", "World", ""};
enum { NAMES = sizeof k_name / sizeof *k_name };
static void names(void) {  /* section 10 of 15, six languages */
    memset(g_f, 0, 64);
    size_t at = 64;
    g_f[at++] = 0; g_f[at++] = NAMES;
    for (int i = 0; i < NAMES; i++) for (int l = 0; l < 6; l++) { const char *s = l == 1 ? k_name[i] : "x"; const size_t n = strlen(s); g_f[at++] = 0; g_f[at++] = (uint8_t)n; memcpy(g_f + at, s, n + 1); at += n + 1; }
    for (int i = 0; i < 15; i++) { const size_t v = i <= 10 ? 64 : at; g_f[4 + 4 * i] = (uint8_t)v; g_f[5 + 4 * i] = (uint8_t)(v >> 8); }
    g_n = at;
}

static md_map g_m[32];
static int g_k;
static uint16_t g_cells[32][16];
static md_exit g_e[32][4];
static md_map *map(int id, int name, int look) {
    md_map *m = &g_m[g_k];
    for (int i = 0; i < 16; i++) g_cells[g_k][i] = (uint16_t)(1 + look + i);
    *m = (md_map){.scen = 2, .id = id, .w = 4, .h = 4, .name = name, .nlayers = 1, .exit = g_e[g_k]};
    m->layer[0].cell = g_cells[g_k++];
    return m;
}
static md_exit *way(int from, int to) { for (int i = 0; i < g_k; i++) if (g_m[i].id == from) { md_exit *e = &g_m[i].exit[g_m[i].nexit++]; *e = (md_exit){.w = 1, .h = 1, .to = (uint16_t)to}; return e; } return NULL; }
static void both(int a, int b) { way(a, b); way(b, a); }
static void when(md_exit *e, int type, int id, int want) { e->when.f[e->when.n].type = (uint8_t)type; e->when.f[e->when.n].want = (uint8_t)want; e->when.f[e->when.n++].id = (uint16_t)id; }
static int g_flag, g_seen[8], g_ns;
static int set(void *u, int type, int bank, int id) { (void)u; (void)bank; return type == 1 && id == g_flag; }
static int seen(void *u, int m) { (void)u; for (int i = 0; i < g_ns; i++) if (g_seen[i] == m) return 1; return 0; }

static mp_names g_nm;
static mp_place g_p;
static int at(int here) { mp_free(&g_p); return mp_build(&g_p, g_m, g_k, here, &g_nm, seen, set, NULL); }
static const mp_area *area(int map) { for (int i = 0; i < g_p.narea; i++) for (int k = 0; k < g_p.area[i].ncopy; k++) if (g_p.area[i].copy[k] == map) return &g_p.area[i]; return NULL; }
static int row_is(int r, int name, int n) { return r < g_p.nrow && g_p.row[r].name == name && g_p.row[r].n == n; }

int main(void) {
    int b;
    names();
    check(mp_names_read(&g_nm, file, NULL) && g_nm.n == NAMES && !strcmp(g_nm.name[2], "Cave B2F"), "the English names");
    check(mp_floor("Cave B3F", &b) == -3 && b == 4 && mp_floor("High Tower 12F", &b) == 12 && b == 10 && mp_floor("Tower Top Floor", &b) == 1000 && b == 5, "floors");
    check(!mp_floor("Town: Inn", &b) && b == 4 && !mp_floor("Wood", &b) && b == 4 && !mp_floor("F", &b) && !mp_floor("BF", &b) && !mp_floor("", &b) && b == 0 && !mp_floor("Room BF", &b), "names without one");
    check(mp_floor("B3F", &b) == -3 && !b && mp_floor("12F", &b) == 12 && !b && mp_floor("Top Floor", &b) == 1000 && !b, "a floor alone, as 1.1.3 writes many");
    check(!strcmp(mp_part("Cave B3F", 1), "B3F") && !strcmp(mp_part("Grotte des x - SS3", 1), "SS3") && !strcmp(mp_part("A\xe3\x80\x80" "B", 1), "B") && !strcmp(mp_part("Old Wood", 0), "Old Wood"), "the floor's own words, by language");

    map(1, 10, 0)->view3d = 1;
    map(100, 1, 0); map(101, 2, 20); map(102, 2, 40); map(103, 2, 60); map(104, 2, 80); map(105, 1, 100); map(106, 2, 40);   /* a cave; 106 = 102 at another time */
    both(1, 100); both(100, 101); both(101, 102);
    when(way(101, 103), 1, 7, 1);           /* opens by a switch inside the place */
    when(way(102, 104), 2, 5, 1);           /* asks for a flag of the map itself: only known there */
    when(way(101, 106), 1, 7, 1);
    map(200, 3, 0); map(201, 4, 20); map(202, 5, 40); both(200, 201); both(201, 202);                   /* a tower */
    map(300, 6, 0); map(301, 6, 20); map(302, 6, 40); both(300, 301); both(301, 302);                   /* a wood: one name */
    map(400, 8, 0); map(401, 7, 20); map(450, 9, 40); both(400, 401); both(400, 450);                   /* a town, and a hill in the same hundred */
    map(500, 11, 0); map(501, 11, 20); map(502, 0, 40); map(410, 11, 60); both(500, 501); both(501, 502); both(400, 410);  /* maps the game gives an empty name */

    check(at(101) && g_p.nrow == 2 && row_is(0, 1, 1) && row_is(1, 2, 3) && g_p.row_here == 1 && g_p.area[g_p.area_here].map == 101, "a cave: B1F above B2F, the party's row");
    check(area(100) && !area(100)->known && area(101)->known && !area(103) && !area(105), "to be found, been there, still shut, only in the files");
    check(area(104) && !area(104)->known, "a way with a flag of another map counts as open");
    check(area(102) && area(102)->ncopy == 2 && area(102)->map == 102, "one room at two times is one area");
    g_flag = 7;
    check(at(101) && area(103) && !area(103)->known && row_is(1, 2, 4), "the switch is used: the area appears");
    g_flag = 0; g_seen[0] = 103; g_ns = 1;
    check(at(101) && area(103) && area(103)->known, "visited, then shut again: it stays");
    g_seen[0] = 106;
    check(at(101) && area(102)->known && area(102)->map == 102, "seen at another time counts; shown as it is now");
    check(at(106) && area(102)->map == 106 && g_p.area[g_p.area_here].map == 106 && !area(100), "the party's own copy is shown; no way leads on from it");
    g_seen[0] = 105;
    check(at(101) && area(105) && row_is(0, 1, 2), "a room for a scene, once seen, is in the list");
    g_ns = 0;
    check(at(200) && g_p.nrow == 3 && row_is(0, 5, 1) && row_is(1, 4, 1) && row_is(2, 3, 1) && g_p.row_here == 2, "a tower: the top floor first");
    check(at(301) && g_p.nrow == 1 && row_is(0, 6, 3) && g_p.area_here == 1 && !g_p.row[0].floor, "a wood: one row, areas in the maps' order");
    check(at(400) && g_p.nrow == 2 && g_p.narea == 2 && !area(450) && at(450) && g_p.narea == 1, "a hundred with two places");
    check(at(500) && g_p.nrow == 1 && g_p.narea == 2 && area(501) && !area(502) && row_is(0, 11, 2), "a dungeon without a name is a place too, but not with maps that have no name at all");
    check(at(410) && g_p.narea == 1 && at(400) && !area(410) && !at(502), "it does not mix with the named ones");
    check(!at(1) && !at(999), "no page for the world, none for a map that is not there");
    int ok = 1;
    for (size_t c = 0; c < g_n; c++) { mp_names t; const size_t n = g_n; g_n = c; if (mp_names_read(&t, file, NULL)) ok = 0; mp_names_free(&t); g_n = n; }
    uint32_t s = 5;
    for (int i = 0; i < 20000; i++) {
        s = s * 1103515245u + 12345u;
        const size_t o = (s >> 8) % g_n; const uint8_t old = g_f[o];
        mp_names t;
        g_f[o] = (uint8_t)(s >> 3);
        if (mp_names_read(&t, file, NULL)) for (int k = 0; k < t.n; k++) ok &= strlen(t.name[k]) < sizeof g_f;
        mp_names_free(&t);
        g_f[o] = old;
    }
    check(ok, "names cut off anywhere or damaged: no crash");
    mp_free(&g_p); mp_names_free(&g_nm);
    return g_bad != 0;
}
