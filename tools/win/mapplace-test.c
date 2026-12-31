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

static md_map g_m[64];
static int g_k;
static uint16_t g_cells[64][16];
static md_exit g_e[64][8];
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
static md_exit *spot(md_exit *e, int x, int y) { e->x = (uint8_t)x; e->y = (uint8_t)y; e->plain = 1; e->world = e->to < 100; return e; }
static void house(int town, int id, int x, int y) { spot(way(town, id), x, y); spot(way(id, town), 1, 3); }
static int sign(int from, int to) { const md_exit e = {.to = (uint16_t)to, .world = to < 100}; return mp_number(&g_p, from, &e); }
static int door_is(int from, int to) { const md_exit e = {.to = (uint16_t)to, .world = to < 100}; return mp_house(&g_p, from, &e); }
static int is(int m, int town, int num, int room) { const mp_area *a = area(m); return a && a->town == town && a->num == num && a->room == room; }
static const char *text(int entry) { static const char *const t[] = {"Weapons", "Armor", "Spells", "Weapons", ""}; return entry >= 0 && entry < 5 ? t[entry] : ""; }
static int says(int m, int known, const char *label, const char *brief) {
    char l[64], b[64];
    mp_area *a = &g_p.area[area(m) - g_p.area];
    const uint8_t was = a->known;
    a->known = (uint8_t)known;
    mp_label(l, sizeof l, &g_p, (int)(a - g_p.area), g_m, g_k, text); mp_short(b, sizeof b, a);
    a->known = was;
    if (strcmp(l, label) || strcmp(b, brief)) printf("  %d: \"%s\", \"%s\"\n", m, l, b);
    return !strcmp(l, label) && !strcmp(b, brief);
}
static float letters(const char *s) { float n = 0; for (; *s; s++) n += ((unsigned char)*s & 0xc0) != 0x80; return n; }  /* every letter is one wide */
static int cut(const char *s, float room, const char *to) { char b[160]; snprintf(b, sizeof b, "%s", s); mp_cut(b, sizeof b, letters, room); if (strcmp(b, to)) printf("  \"%s\" in %g: \"%s\"\n", s, (double)room, b); return !strcmp(b, to); }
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
    /* a town: 600 outside; 601 the inn (two doors), 602 behind it, 603 shops, 604 a house shut for now, 605 at another time = 606, 607 no way in */
    map(600, 6, 0); map(601, 6, 20)->inn = 1; map(602, 6, 40); map(603, 6, 60); map(604, 6, 80); map(605, 6, 100); map(606, 6, 100); map(607, 6, 120);
    md_map *sh = &g_m[g_k - 5];
    sh->nshop = 2; sh->shop[0] = 1; sh->shop[1] = 0;
    spot(way(600, 1), 0, 0); house(600, 601, 3, 2); spot(way(600, 601), 0, 3); house(600, 603, 1, 1); house(601, 602, 2, 2); house(600, 605, 1, 2); spot(way(600, 606), 1, 2);
    when(spot(way(600, 604), 0, 1), 1, 7, 1); spot(way(604, 600), 1, 3); way(607, 600);
    check(at(600) && g_p.nrow == 1 && is(600, MP_TOWN, 0, 0) && is(603, MP_TOWN, 2, 0) && is(605, MP_TOWN, 3, 0) && is(601, MP_TOWN, 4, 0) && is(602, MP_TOWN, 4, 2), "a town: its houses by their first door, from the top, then the left; the room behind one");
    check(!area(604) && !area(607) && g_p.narea == 5 && g_p.area[0].map == 600 && g_p.area[1].map == 603 && g_p.area[3].map == 601 && g_p.area[4].map == 602, "a house that is shut leaves its number free; the list goes by the numbers");
    check(sign(600, 603) == 2 && sign(600, 606) == 3 && sign(600, 601) == 4 && !sign(601, 602) && !sign(601, 600) && !sign(600, 1) && !sign(600, 604), "the signs: a number for a house, none for outdoors, the world, a room of the same house");
    check(says(600, 1, "Outside", "Outside") && says(601, 1, "Inn", "House #4") && says(602, 1, "House #4, room 2", "House #4, room 2") /* (the inn itself was not entered) */ && says(603, 1, "Armor / Weapons", "House #2") && says(605, 1, "House #3", "House #3") && says(601, 0, "House #4: ???", "House #4"), "their names");
    g_seen[0] = 601; g_ns = 1;
    check(at(600) && says(602, 1, "Inn, room 2", "House #4, room 2"), "a room without a name of its own has the house's");
    g_ns = 0;
    sh->nshop = 3; sh->shop[2] = 3;
    check(says(603, 1, "Armor / Weapons", "House #2"), "two shops of one name are named once");
    sh->shop[2] = 4;
    check(says(603, 1, "Armor / Weapons", "House #2"), "a title without a text is left out");
    sh->shop[2] = 2;
    check(says(603, 1, "Shops", "House #2"), "three shops");
    sh->inn = 1;
    check(says(603, 1, "Inn / Shops", "House #2"), "an inn with three");
    sh->inn = 0; sh->nshop = 1; sh->shop[0] = 1; sh[2].nshop = 1; sh[2].shop[0] = 1; g_seen[0] = 603; g_seen[1] = 605; g_ns = 2;
    check(at(600) && says(603, 1, "Armor #2", "House #2") && says(605, 1, "Armor #3", "House #3") && says(601, 1, "Inn", "House #4"), "two shops of one name in a town: with their numbers");
    g_ns = 0;
    check(at(600) && says(603, 1, "Armor", "House #2"), "the other one not entered yet: no number");
    sh[2].nshop = 0;
    check(cut("Inn / Sundries", 14, "Inn / Sundries") && cut("Inn / Sundries", 12, "Inn / Sun...") && cut("Inn / Sundries", 9, "Inn /...") && cut("Auberge / \303\211p\303\251es", 15, "Auberge / \303\211p\303\251es") && cut("Auberge / \303\211p\303\251es", 14, "Auberge / \303\211...") && cut("Auberge / \303\211p\303\251es", 13, "Auberge /...") && cut("Auberge \303\211\303\251\303\251\303\251\303\251", 12, "Auberge \303\211..."), "a name too long: whole letters, then dots");
    check(cut("Inn / Sundries, room 2", 18, "Inn / S..., room 2") && cut("House #3, room 2", 16, "House #3, room 2") && cut("House #3, room 2", 15, "#3, room 2") && cut("House #3, room 3", 15, "#3, room 3") && cut("Auberge / \303\211p\303\251es, room 2", 20, "Auberge /..., room 2") && cut("House #13, room 12", 9, "..., room 12") && cut("Area 2, room 3", 13, "Ar..., room 3"), "the room always stays");
    g_flag = 7;
    check(at(603) && is(604, MP_TOWN, 1, 0) && is(603, MP_TOWN, 2, 0) && is(601, MP_TOWN, 4, 0), "the house is open: the others keep their numbers, from wherever one looks");
    g_flag = 0; g_seen[0] = 607; g_ns = 1;
    check(at(600) && is(607, MP_INDOORS, 5, 0) && says(607, 1, "Area 5", "Area 5"), "no way in, but seen: the last number, no house");
    g_ns = 0;
    map(608, 6, 140); spot(way(600, 608), 3, 3)->world = 1;
    check(at(600) && !area(608) && is(600, MP_TOWN, 0, 0) && is(601, MP_TOWN, 4, 0), "a scene on the way out: not in the list");
    spot(way(600, 608), 2, 3);
    check(at(600) && is(608, MP_INDOORS, 6, 0) && is(601, MP_TOWN, 4, 0) && !sign(600, 608) && says(608, 0, "Area 6: ???", "Area 6"), "a map without a way out is no house");
    /* the same without a way to the world: 700 the hall, 701, 702; and a castle: one door, all the others behind it */
    map(700, 9, 0); map(701, 9, 20)->inn = 1; map(702, 9, 40); house(700, 701, 1, 1); house(700, 702, 1, 0);
    check(at(701) && is(700, MP_INDOORS, 0, 0) && is(702, MP_INDOORS, 1, 0) && is(701, MP_INDOORS, 2, 0) && says(700, 1, "Main area", "Main area") && says(702, 1, "Area 1", "Area 1") && says(701, 1, "Inn", "Area 2"), "indoors: no \"outside\", no \"houses\"");
    map(800, 6, 0); map(801, 6, 20)->inn = 1; map(802, 6, 40); map(803, 6, 60); spot(way(800, 1), 0, 0); house(800, 801, 1, 1); house(801, 802, 1, 1); house(802, 803, 1, 1);
    check(at(800) && is(800, MP_AREAS, 1, 0) && is(801, MP_AREAS, 2, 0) && is(803, MP_AREAS, 4, 0) && says(801, 1, "Area 2", "Area 2"), "a castle: areas by the maps' numbers");
    /* no inn: 900 two houses and a cellar: a town by its grounds; 910 a cave with one house and two caves is none; 920 a stone town (its inn makes it one) */
    map(900, 6, 0)->set[0] = 13; map(901, 6, 20)->set[0] = 19; map(902, 6, 40)->set[0] = 3; map(903, 6, 60)->set[0] = 32; map(904, 6, 80)->set[0] = 19;
    spot(way(900, 1), 0, 0); house(900, 901, 2, 1); house(900, 902, 1, 1); house(900, 903, 0, 3); house(901, 904, 2, 2);
    check(at(900) && is(900, MP_TOWN, 0, 0) && is(902, MP_TOWN, 1, 0) && is(901, MP_TOWN, 2, 0) && is(903, MP_TOWN, 3, 0) && is(904, MP_TOWN, 2, 2) && says(902, 1, "House #1", "House #1"), "a town without an inn: most doors lead into houses");
    check(door_is(900, 901) && door_is(900, 902) && !door_is(900, 903) && !door_is(900, 1) && !door_is(901, 904) && !door_is(901, 900), "doors: into houses only, not to a cellar, the world, a room behind, outdoors");
    g_m[g_k - 5].nexit--;  /* (the last way it has: to 903; now two houses only) */
    g_m[g_k - 5].exit[0].to = MD_BACK; g_m[g_k - 5].exit[0].world = 0;
    check(at(900) && is(900, MP_TOWN, 0, 0) && is(902, MP_TOWN, 1, 0), "no way to the world, but outdoors among houses: still a town");
    g_m[g_k - 5].set[0] = 7;
    check(at(900) && is(900, MP_INDOORS, 0, 0) && is(902, MP_INDOORS, 1, 0) && door_is(900, 902) && says(900, 1, "Main area", "Main area"), "houses in a cave: not outside, but doors");
    map(910, 6, 0)->set[0] = 13; map(911, 6, 20)->set[0] = 19; map(912, 6, 40)->set[0] = 32; map(913, 6, 60)->set[0] = 32;
    spot(way(910, 1), 0, 0); house(910, 911, 1, 1); house(910, 912, 2, 1); house(910, 913, 3, 1);
    g_seen[0] = 0;
    g_m[g_k - 4].name = g_m[g_k - 3].name = g_m[g_k - 2].name = g_m[g_k - 1].name = 10;  /* (their own row beside the town's) */
    check(at(910) && is(910, MP_AREAS, 1, 0) && is(911, MP_AREAS, 2, 0) && is(913, MP_AREAS, 4, 0) && door_is(910, 911) && !door_is(910, 912), "one hut among caves: areas, but the hut has its door");
    map(920, 10, 0)->set[0] = 13; map(921, 9, 20)->set[0] = 19; house(920, 921, 1, 1);
    check(at(920) && g_p.nrow == 2 && !sign(920, 921) && door_is(920, 921) && !door_is(921, 920), "a hut with a name of its own: no number, but a door");
    map(1000, 6, 0)->set[0] = 55; map(1001, 6, 20)->set[0] = 55; map(1002, 6, 40)->set[0] = 55; g_m[g_k - 2].inn = 1;
    spot(way(1000, 1), 0, 0); house(1000, 1001, 1, 1); house(1001, 1002, 2, 1);
    check(at(1000) && is(1000, MP_TOWN, 0, 0) && is(1001, MP_TOWN, 1, 0) && door_is(1000, 1001) && !door_is(1001, 1002) && !door_is(1001, 1000), "the stone town: the same ground everywhere, and still doors");
    check(at(101) && is(101, MP_AREAS, 1, 0) && is(102, MP_AREAS, 2, 0) && is(104, MP_AREAS, 4, 0) && sign(101, 102) == 2 && !sign(101, 100), "a floor with several areas; another floor has no number");
    check(at(200) && is(200, MP_AREAS, 0, 0) && says(200, 1, "", ""), "one area on its floor: no number, no name");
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
