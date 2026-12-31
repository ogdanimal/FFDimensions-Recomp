/* Test of the map page's reader (src/runtime/mapdata.c) on made-up maps, no game data. tools/ci/host-checks.sh runs it.
 *   cc -O1 -Wall -Werror -o mapdata-test tools/win/mapdata-test.c && ./mapdata-test          (with -fsanitize=address,undefined: no report) */
#include "../../src/runtime/mapdata.c"

static uint8_t g_h[256], g_f[8192];
static size_t g_hl, g_fl, g_cut_h = ~(size_t)0, g_cut_f = ~(size_t)0;
static int g_sc = 7;  /* the chapter the made-up files are of */
static uint8_t *file(void *u, const char *name, size_t *len) {  /* a block of just that size: a read past its end is a report */
    (void)u;
    const int head = !strncmp(name, "mpkh", 4);
    if (strcmp(name, head ? g_sc == 6 ? "mpkh6.dat" : "mpkh7.dat" : g_sc == 6 ? "mpk6_0.dat" : "mpk7_0.dat")) return NULL;
    size_t n = head ? g_hl : g_fl;
    const size_t cut = head ? g_cut_h : g_cut_f;
    if (n > cut) n = cut;
    uint8_t *p = malloc(n ? n : 1);
    memcpy(p, head ? g_h : g_f, n);
    *len = n;
    return p;
}

static uint8_t *g_p;  /* where the made-up map is written */
static void put(uint32_t v, int n) { while (n--) *g_p++ = n < 4 ? (uint8_t)(v >> 8 * n) : 0; }
static uint8_t *g_lines;
static void event(int id, int x, int y, int boot) { put((uint32_t)id, 2); put((uint32_t)x, 1); put((uint32_t)y, 1); put(1, 1); put(1, 1); put(0, 2); put((uint32_t)boot, 1); memset(g_p, 0, 0x3f - 9); g_p += 0x3f - 9; g_lines = g_p; put(0, 2); }
static void when(int slot, int group, int id, int want) { uint8_t *hd = g_lines - 0x3f + 9 + 5 * slot; hd[0] = 1; hd[1] = (uint8_t)group; hd[2] = (uint8_t)(id >> 8); hd[3] = (uint8_t)id; hd[4] = (uint8_t)want; }
static void line(int n) { put((uint32_t)n, 1); g_lines[1]++; }
static void list(int n, const int (*r)[2]) { line(3 + 6 * n); put(0x6b, 1); put(2, 1); put((uint32_t)n, 1); for (int i = 0; i < n; i++) { put((uint32_t)r[i][0], 2); put((uint32_t)r[i][1], 4); } }
static void call(int ev) { line(7); put(0x660100, 3); put((uint32_t)ev, 2); put(0, 2); }
static void var(int group, int id, int v) { line(17); put(0x030900, 3); put((uint32_t)group, 2); put((uint32_t)id, 2); put(0, 6); put((uint32_t)v, 4); }
static void math(int kind, int how, int a, int b, int v) { line(17); put(3, 1); put((uint32_t)kind, 1); put(0, 1); put(2, 2); put(0, 2); put((uint32_t)how, 2); put((uint32_t)a, 2); put((uint32_t)b, 2); put((uint32_t)v, 4); }  /* register 0 */
static void iff(int group, int id, int v) { line(26); put(0x3d000001, 4); put(0, 2); put((uint32_t)group, 2); put((uint32_t)id, 4); put(0x0802, 2); put(0, 4); put((uint32_t)v, 4); put(0, 2); put(9, 4 - 2); }
static void say(void) { line(7); put(0, 4); put(0x72, 2); put(0, 1); }
static void pos(int ev, int x, int y) { line(9); put(0x200f, 2); put((uint32_t)ev, 2); put(0, 1); put((uint32_t)x, 1); put((uint32_t)y, 1); put(0, 2); }
static void shop(int entry) { line(8); put(0x4f02, 2); put((uint32_t)entry, 2); put(0, 4); }
static void flag(int group, int id) { line(8); put(0x0400, 2); put((uint32_t)group, 2); put((uint32_t)id, 2); put(1, 2); }

static void map(int name, int w, int h, int layers) {  /* the map part */
    uint8_t *at = g_p;
    put(0, 4); put(0, 2); put((uint32_t)name, 2); put((uint32_t)w, 2); put((uint32_t)h, 2); put(0, 13 - 4); put(0, 4); put((uint32_t)layers, 1);
    for (int i = 0; i < layers; i++) { put(i != 1, 1); put(i == 0, 1); put(i == 2, 1); put(0, 2); put(i == 0, 1); put(i == 2, 1); }
    for (int i = 0; i < layers; i++) if (i != 1) { for (int k = 0; k < w * h; k++) { *g_p++ = (uint8_t)(k + i); *g_p++ = (uint8_t)(k & 1); } memset(g_p, 7, (size_t)(w * h)); g_p += w * h; }
    put(0, 4); put(0, 2); put(12, 1); put(3, 1); put(0xff, 1); put(0, 1); put(0, 4); put(0, 4); put(0, 4); put(1, 1); put(0, 1); put(0, 1);
    uint32_t n = (uint32_t)(g_p - at - 4);
    for (int i = 0; i < 4; i++) at[i] = (uint8_t)(n >> 8 * (3 - i));
}

static int g_bad;
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "PASS" : "FAIL", what); g_bad += !ok; }
static int g_set[4][3], g_nset;  /* type, bank, id */
static int is_set(void *u, int type, int bank, int id) { (void)u; for (int i = 0; i < g_nset; i++) if (g_set[i][0] == type && g_set[i][1] == bank && g_set[i][2] == id) return 1; return 0; }
static void only(int type, int bank, int id) { g_nset = 1; g_set[0][0] = type; g_set[0][1] = bank; g_set[0][2] = id; }

int main(void) {
    size_t at[4];
    g_p = g_f;
    map(5, 6, 4, 3); put(0, 1);                                                                    /* 7:99, another place */
    at[0] = (size_t)(g_p - g_f);
    map(300, 9, 5, 3); put(15, 1);                                                                 /* 7:100 */
    event(1, 2, 3, 1); when(0, 3, 40, 0); list(5, (const int[][2]){{8, 7}, {9, 77}, {12, 40}, {13, 1}, {14, 1}}); call(259);                        /* a box; what is in it is not our business */
    event(2, 4, 3, 1); when(0, 3, 300, 0); when(1, 2, 10, 1); list(2, (const int[][2]){{12, 300}, {13, 0}}); flag(1, 5); call(259);                 /* a find with one more condition */
    event(3, 5, 1, 1); when(0, 3, 41, 0); list(2, (const int[][2]){{12, 41}, {13, 1}}); call(259); list(2, (const int[][2]){{12, 41}, {13, 1}}); call(259);  /* the script picks: one chest */
    event(4, 1, 1, 6); list(3, (const int[][2]){{0, 101}, {1, 0}, {2, 3}}); call(260);             /* an exit */
    event(5, 2, 1, 6); when(1, 1, 7, 1); var(2, 0, 102); call(260);                                /* the same by a variable, with a condition */
    event(6, 3, 1, 2); line(12); put(0x4100, 2); put(103, 2); put(0, 8);                           /* and by the plain command */
    event(7, 4, 1, 6); list(1, (const int[][2]){{0, 100}}); call(260);                             /* within the map: none */
    event(8, 5, 1, 4); list(1, (const int[][2]){{0, 101}}); call(260);                             /* a script that runs by itself: none */
    event(9, 6, 1, 6); call(260);                                                                  /* no map given: none */
    event(10, 0, 0, 4); var(5, 2, 2); iff(3, 9, 1); var(5, 2, 255); flag(3, 40); flag(3, 41);      /* 40 also counts when group 2's 9 is set; 41 is not behind the IF */
    var(5, 2, 1); iff(3, 8, 1); flag(3, 41);                                                       /* written to the old chapter's group: none */
    event(11, 7, 1, 1); call(259);                                                                 /* no numbers: none */
    event(12, 0, 0, 4); line(3); put(0x210300, 3);                                                 /* hides the figure of event 3 */
    event(13, 0, 4, 6); math(5, 0, 0, 1, 5); math(9, 1, 0, 0, 2); call(260);                        /* this map plus two */
    event(14, 2, 4, 6); math(5, 0, 0, 1, 5); math(9, 2, 0, 0, 1); call(260);                        /* minus one */
    event(15, 4, 4, 6); math(3, 0, 1, 20, 0); call(260);                                           /* where the party came from */
    at[1] = (size_t)(g_p - g_f);
    map(0, 3, 3, 1); put(24, 1);                                                                    /* 7:150: chests that wait elsewhere, and what is none */
    event(1, 2, 0, 1); when(0, 3, 60, 0); list(2, (const int[][2]){{12, 60}, {13, 1}}); call(259);
    event(2, 2, 1, 1); when(0, 3, 61, 0); list(2, (const int[][2]){{12, 61}, {13, 1}}); call(259);  /* the script shows one of the two, at the same place */
    event(3, 0, 1, 0); when(0, 3, 62, 0); list(2, (const int[][2]){{12, 62}, {13, 1}}); call(259);  /* handed over by a script: no chest here */
    event(4, 0, 2, 4); list(2, (const int[][2]){{12, 63}, {13, 1}}); call(259);                    /* given by a scene: a find */
    event(5, 1, 2, 1); when(0, 3, 64, 1); list(2, (const int[][2]){{12, 64}, {13, 1}}); call(259);  /* only there once it is taken: none */
    event(6, 1, 0, 1); when(0, 3, 65, 0); list(2, (const int[][2]){{12, 65}, {13, 1}}); call(259);
    event(7, 0, 0, 4); pos(1, 1, 1); pos(2, 1, 1); pos(6, 0, 0); pos(4, 1, 1);                     /* the start script; 0, 0 = out of the way */
    event(8, 0, 0, 1); pos(6, 2, 2);                                                               /* a later scene: where it stands, only the game knows */
    event(9, 0, 0, 4); pos(1, 9, 1); pos(300, 1, 1);                                               /* outside of the map; no such event */
#define GO(id) list(1, (const int[][2]){{0, id}}); call(260)
    event(21, 1, 1, 1); g_lines[-0x3f + 0x2c] = 50; GO(100);                                       /* a person who takes the party along */
    event(22, 1, 1, 1); g_lines[-0x3f + 0x2c] = 99; GO(100);                                       /* a light one touches */
    event(23, 1, 1, 1); g_lines[-0x3f + 0x2c] = 100; GO(100);                                      /* a chain: it shows what it opens */
    event(24, 1, 1, 8); g_lines[-0x3f + 7] = 1; GO(100);                                           /* a spot to check, no figure */
    event(25, 1, 1, 1); when(0, 1, 30, 0); g_lines[-0x3f + 7] = 1; flag(1, 30); GO(100);           /* the same, but only once */
    event(26, 0, 1, 1); g_lines[-0x3f + 7] = 1; GO(100);                                           /* left behind in the rim */
    event(27, 1, 2, 6); say(); say(); GO(100);                                                     /* a door with a remark */
    event(28, 1, 2, 6); say(); say(); say(); GO(100);                                              /* a scene */
    event(29, 2, 2, 7); GO(100); GO(1);                                                                   /* a door */
    event(30, 1, 1, 7); GO(100);                                                                   /* a scene that waits in the corner */
    event(31, 2, 2, 7); say(); GO(100);
    event(32, 2, 2, 7); line(3); put(0x1b0015, 3); GO(100);                                        /* the camera moves: a scene */
    event(33, 1, 1, 1); line(3); put(0x4f0100, 3); shop(12); shop(13); shop(12);                   /* a shop without a title, two with one, one of them twice */
    event(34, 1, 1, 1); shop(14); shop(300); shop(16);                                             /* one too many */
    event(35, 1, 1, 1); call(264);                                                                 /* an inn */
    g_fl = at[2] = (size_t)(g_p - g_f);
    g_p = g_h;
    put(0, 4); put(2, 1); put(2, 1); put(4, 1); put(1, 1); put(3, 2); put(99, 2); put((uint32_t)at[0], 4); put(100, 2); put((uint32_t)(at[1] - at[0]), 4); put(150, 2); put((uint32_t)(at[2] - at[1]), 4);
    g_hl = (size_t)(g_p - g_h);

    int n;
    md_map *m = md_load(file, NULL, 7, 100, 199, &n);
    check(m && n == 2 && m[0].id == 100 && m[1].id == 150 && m[0].scen == 7, "a place: its maps, not the others");
    if (!m) return 1;
    check(m->w == 9 && m->h == 5 && m->name == 300 && m->view3d == 1 && m->set[0] == 12 && m->pal[0] == 3 && m->set[1] == -1, "size, name, sheets");
    check(m->nlayers == 2 && m->layer[0].round == 1 && m->layer[1].round == 2, "which layers go round, and which way");
    check(m->nlayers == 2 && m->layer[0].index == 0 && m->layer[1].index == 2 && m->layer[0].cell[3] == 0x0103 && m->layer[1].cell[4] == 6, "tiles, an absent layer left out");
    check(m->nchest == 3 && m->chest[0].kind == MD_BOX && m->chest[0].x == 2 && m->chest[0].y == 3 && m->chest[0].flag == 40 && !m->chest[0].when.n && m->chest[0].event == 1, "a box, its own flag is no condition");
    check(m->nchest == 3 && m->chest[1].kind == MD_FIND && m->chest[1].flag == 300 && m->chest[1].when.n == 1 && m->chest[1].when.f[0].type == 2 && m->chest[1].when.f[0].id == 10 && m->chest[1].when.f[0].want == 1, "a find with a second condition");
    check(m->nchest == 3 && m->chest[2].flag == 41, "contents picked by the script: one chest");
    check(m->chest[2].hides && !m->chest[0].hides && !m->chest[1].hides, "a chest a script hides");
    check(m->nexit == 6 && m->exit[3].to == 102 && m->exit[4].to == 99 && m->exit[5].to == MD_BACK, "exits: this map and so many on or back, the way back");
    check(m->nexit == 6 && m->exit[0].to == 101 && m->exit[1].to == 102 && m->exit[2].to == 103 && m->exit[0].x == 1 && m->exit[0].w == 1 && !m->exit[0].world && !m->exit[5].world, "exits: three ways to write them, no others");
    check(m->nexit == 6 && m->exit[1].when.n == 1 && m->exit[1].when.f[0].type == 1 && m->exit[1].when.f[0].id == 7 && !m->exit[0].when.n, "an exit's condition");
    check(m->ncopy == 1 && m->copy[0].flag == 40 && m->copy[0].old == 9 && m->copy[0].group == 2, "the old chapter's flag");
    static const uint8_t plain[12] = {0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 0, 0};
    int right = m[1].nexit == 12;
    for (int i = 0; right && i < 12; i++) right = m[1].exit[i].plain == plain[i] && m[1].exit[i].to == 100;
    check(right, "what is plainly a way: not a person, a chain, a scene or a leftover; the way itself is known for all of them");
    check(m->exit[0].plain && m->exit[1].plain && m->exit[2].plain && m->exit[3].plain, "the ordinary ones are");
    check(m[1].nshop == 4 && m[1].shop[0] == 12 && m[1].shop[1] == 13 && m[1].shop[2] == 14 && m[1].shop[3] == 300 && m[1].inn && !m[0].nshop && !m[0].inn, "shops, each title once, four at most; an inn");
    check(m[1].nexit == 12 && m[1].exit[8].event == 29 && m[1].exit[8].world && m[1].exit[8].to == 100 && !m[1].exit[7].world && !m[1].exit[9].world, "a scene first, the world later: one way, both are known");
    const md_chest *c = m[1].chest;
    check(m[1].nchest == 4 && c[0].flag == 60 && c[1].flag == 61 && c[2].flag == 63 && c[3].flag == 65, "what a script hands over or shows only afterwards is no chest");
    check(m[1].nchest == 4 && c[0].kind == MD_BOX && c[2].kind == MD_FIND && !c[2].moved, "what a scene gives is a find");
    check(m[1].nchest == 4 && c[0].moved && c[0].x == 1 && c[0].y == 1 && c[0].hx == 2 && c[0].hy == 0 && c[0].hides, "a chest that the start script puts in its place");
    check(m[1].nchest == 4 && !c[3].moved && c[3].hides && c[3].x == 1 && c[3].y == 0, "put out of the way, or moved by a scene: only the game knows where it is");
    only(3, -1, 61);
    check(m[1].nchest == 4 && c[1].one == 60 && c[0].one == 60 && c[3].one == 65 && md_opened(&m[1], &c[0], is_set, NULL) && !md_opened(&m[1], &c[3], is_set, NULL), "two at one place are one chest, opened when either is");
    g_nset = 0;
    check(!md_opened(m, &m->chest[0], is_set, NULL), "closed");
    only(3, 2, 9);
    check(md_opened(m, &m->chest[0], is_set, NULL) && !md_opened(m, &m->chest[2], is_set, NULL), "opened in the old chapter");
    only(3, -1, 41);
    check(!md_opened(m, &m->chest[0], is_set, NULL) && md_opened(m, &m->chest[2], is_set, NULL), "opened in this one");
    only(1, -1, 7);
    check(md_there(&m->exit[1].when, 0, is_set, NULL) == 1 && md_there(&m->exit[0].when, 0, is_set, NULL) == 1, "an exit that is there");
    g_nset = 0;
    check(!md_there(&m->exit[1].when, 1, is_set, NULL), "an exit that is not there yet");
    only(2, -1, 10);
    check(md_there(&m->chest[1].when, 1, is_set, NULL) == 1 && md_there(&m->chest[1].when, 0, is_set, NULL) == -1, "a flag of the map: known only there");
    md_when other = {.other = 1};
    check(md_there(&other, 1, is_set, NULL) == -1, "a condition that is no flag");
    md_free(m, n);
    check(!md_load(file, NULL, 7, 500, 599, &n) && !n && !md_load(file, NULL, 8, 0, 9999, &n), "no such place, no such chapter");
    int whole = 0;
    for (size_t c = 0; c < g_fl; c++) { g_cut_f = c; m = md_load(file, NULL, 7, 0, 199, &n); whole += m != NULL; md_free(m, n); }
    g_cut_f = ~(size_t)0;
    for (size_t c = 0; c < g_hl; c++) { g_cut_h = c; m = md_load(file, NULL, 7, 0, 199, &n); whole += m != NULL; md_free(m, n); }
    g_cut_h = ~(size_t)0;
    check(!whole, "a file cut off anywhere: nothing, no crash");
    uint32_t s = 1;
    for (int i = 0; i < 20000; i++) {  /* bytes changed at random: any answer, but no crash */
        uint8_t old[3]; size_t o[3];
        for (int k = 0; k < 3; k++) { s = s * 1103515245u + 12345u; o[k] = (s >> 8) % g_fl; old[k] = g_f[o[k]]; g_f[o[k]] = (uint8_t)(s >> 3); }
        m = md_load(file, NULL, 7, 0, 199, &n);
        md_free(m, n);
        for (int k = 3; k--;) g_f[o[k]] = old[k];
    }
    m = md_load(file, NULL, 7, 0, 199, &n);
    check(m && n == 3, "20000 damaged files, then the good one again");
    md_free(m, n);
    /* the one shop nobody can use: not named, the inn beside it is; the same two people in the map's copy or anywhere else count */
    static const int k_hall[] = {1600, 1601, 1610};
    size_t from[4] = {0};
    g_p = g_f;
    for (int i = 0; i < 3; i++) { map(5, 3, 3, 1); put(2, 1); event(3, 2, 2, 1); shop(14); event(4, 1, 1, 1); call(264); from[i + 1] = (size_t)(g_p - g_f); }
    g_fl = from[3];
    for (g_sc = 6; g_sc < 8; g_sc++) {
        g_p = g_h;
        put(0, 4); put(2, 1); put(2, 1); put(4, 1); put(1, 1); put(3, 2);
        for (int i = 0; i < 3; i++) { put((uint32_t)k_hall[i], 2); put((uint32_t)(from[i + 1] - from[i]), 4); }
        g_hl = (size_t)(g_p - g_h);
        m = md_load(file, NULL, g_sc, 1600, 1699, &n);
        int ok = m && n == 3;
        for (int i = 0; ok && i < 3; i++) ok = m[i].inn && (g_sc == 6 && !i ? !m[i].nshop : m[i].nshop == 1 && m[i].shop[0] == 14);
        check(ok, g_sc == 6 ? "a shop behind a counter that is a wall: not named, but the inn beside it; its copy keeps both" : "the same numbers in another chapter: shops as ever");
        md_free(m, n);
    }
    return g_bad != 0;
}
