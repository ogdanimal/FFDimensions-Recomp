/* Test of the bestiary's reader (src/runtime/bstdata.c) on made-up files, no game data. tools/ci/host-checks.sh runs it.
 *   cc -O1 -Wall -Werror -o bstdata-test tools/win/bstdata-test.c && ./bstdata-test          (with -fsanitize=address,undefined: no report) */
#include "../../src/runtime/bstdata.c"

typedef struct { char name[24]; uint8_t b[6000]; size_t n, cut; } file_t;
static file_t g_f[40];
static int g_nf;
static uint8_t *g_p;
static void put(uint32_t v, int n) { while (n--) *g_p++ = n < 4 ? (uint8_t)(v >> 8 * n) : 0; }
static void putle(uint8_t *p, size_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> 8 * i); }
static file_t *begin(const char *name) { file_t *f = &g_f[g_nf++]; snprintf(f->name, sizeof f->name, "%s", name); f->cut = ~(size_t)0; g_p = f->b; return f; }
static void end(file_t *f) { f->n = (size_t)(g_p - f->b); }
static uint8_t *file(void *u, const char *name, size_t *len) {  /* a block of just that size: a read past its end is a report */
    (void)u;
    for (int i = 0; i < g_nf; i++) if (!strcmp(g_f[i].name, name)) {
        const size_t n = g_f[i].n < g_f[i].cut ? g_f[i].n : g_f[i].cut;
        uint8_t *p = malloc(n ? n : 1);
        memcpy(p, g_f[i].b, n);
        *len = n;
        return p;
    }
    return NULL;
}
static int g_bad;
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "PASS" : "FAIL", what); g_bad += !ok; }

/* ---- maps */
static uint8_t *g_map, *g_nev, *g_nline;
static void map(int name, int ratio, int bg, int n, const int *form) {
    g_map = g_p;
    put(0, 6); put((uint32_t)name, 2); put(3, 2); put(2, 2); put(0, 8); put((uint32_t)bg, 1); put(0, 1); put((uint32_t)bg + 1, 1); put(0, 1); put((uint32_t)ratio, 1); put(2, 1);
    put(0x01010000, 4); put(0, 3); put(0, 7); memset(g_p, 1, 18); g_p += 18;                         /* two layers, one with tiles: 3 x 2 cells of 3 bytes */
    put(0, 24); put((uint32_t)n, 1);
    for (int i = 0; i < n; i++) { put((uint32_t)form[i], 2); put(1, 1); put(0, 4); }
    const uint32_t k = (uint32_t)(g_p - g_map - 4);
    for (int i = 0; i < 4; i++) g_map[i] = (uint8_t)(k >> 8 * (3 - i));
    g_nev = g_p; put(0, 1);
}
static void event(void) { ++*g_nev; put(0, HEAD); g_nline = g_p; put(0, 2); }
static void line(int n) { g_nline[1]++; put((uint32_t)n, 1); }
static void list(int n, const int (*r)[2]) { line(3 + 6 * n); put(0x6b02, 2); put((uint32_t)n, 1); for (int i = 0; i < n; i++) { put((uint32_t)r[i][0], 2); put((uint32_t)r[i][1], 4); } }
static void call(int ev) { line(7); put(0x660100, 3); put((uint32_t)ev, 2); put(0, 2); }
static void var(int kind, int v) { line(17); put(3, 1); put((uint32_t)kind, 1); put(0, 1); put(2, 2); put(0, 8); put((uint32_t)v, 4); }

static const char *const k_name[14][2] = {{"-", "-"}, {"A", "Ant"}, {"B", "Bee"}, {"C", "Cat"}, {"D", "Dog"}, {"A", "Ant"}, {"F", "Ant"}, {"?", "???"}, {"", ""}, {"I", "Imp"}, {"J", "Jay"}, {"K", "Kit"}, {"L", "Lark"}, {"M", "Mole"}};
static void files(void) {
    file_t *f = begin("boot_data.dat");
    memset(g_p, 0, 64); putle(g_p + 36, 70); g_p += 70;
    put(14, 2);
    for (int i = 0; i < 14; i++) { put((uint32_t)i % 3, 1); put(0x202020, i % 3); for (int k = 0; k < 64; k++) *g_p++ = (uint8_t)(i * 16 + k); }
    end(f);
    f = begin("system_message.dat");
    memset(g_p, 0, 64); putle(g_p + 4 + 48, 64); g_p += 64;
    put(14, 2);
    for (int i = 0; i < 14; i++) for (int l = 0; l < 6; l++) { const char *t = k_name[i][l != 0]; put((uint32_t)strlen(t), 2); memcpy(g_p, t, strlen(t) + 1); g_p += strlen(t) + 1; }
    putle(f->b + 4 + 52, (size_t)(g_p - f->b)); end(f);
    f = begin("form.bin");  /* the same groups in every chapter: group g (1 ..) has monster g, group 3 also a 1, 14 is not there; 141: 12 */
    putle(g_p, SCENS); g_p += 4 + 4 * SCENS;
    for (int s = 0; s < SCENS; s++) {
        uint8_t *at = g_p;
        putle(f->b + 4 + 4 * s, (size_t)(at - f->b));
        const int n = s < 1 ? 142 : 15;
        memset(g_p, 0, 2 * (size_t)n); g_p += 2 * n;
        for (int g = 0; g < n; g++) {
            const int m = g == 141 ? 12 : g >= 1 && g < 14 ? g : 0, x = (int)(g_p - at);
            if (!g) { at[0] = (uint8_t)(2 * n >> 8); at[1] = (uint8_t)(2 * n); continue; }  /* the first place is also the length of the list */
            if (!m) continue;
            at[2 * g] = (uint8_t)(x >> 8); at[2 * g + 1] = (uint8_t)x;
            put(0, 3); put(g == 3 ? 2 : 1, 1); put((uint32_t)m, 2); put(0, 5); if (g == 3) { put(1, 2); put(0, 5); }
        }
    }
    end(f);
    for (int s = 0; s < SCENS; s++) {
        char nm[24];
        size_t at[5] = {0};
        if (s == 13) continue;
        snprintf(nm, sizeof nm, "mpk%d_0.dat", s);
        f = begin(nm);
        int n = 0;
        if (s == 0) {
            map(50, 0, 1, 1, (const int[]){9});                                                      /* 100: a table, but no battles here */
            event(); list(3, (const int[][2]){{0, 2}, {1, 7}, {2, 8}}); call(257);                   /*      a story fight with a ground of its own */
            event(); list(1, (const int[][2]){{0, 9}}); call(260);                                   /*      9 = a map: no fight */
            event(); list(1, (const int[][2]){{0, 4}}); list(1, (const int[][2]){{0, 7}}); call(257); call(260); call(257);  /* two branches, one call */
            at[++n] = (size_t)(g_p - f->b);
            map(51, 5, 3, 3, (const int[]){0, 3, 14}); at[++n] = (size_t)(g_p - f->b);               /* 101: a divider, group 3, one that is not there */
            map(52, 0, 3, 0, NULL); event(); var(15, 100); call(257); event(); var(15, 1); list(1, (const int[][2]){{0, 10}}); call(257); at[++n] = (size_t)(g_p - f->b);  /* 2604: rolled; and not rolled after all */
            map(0, 0, 3, 0, NULL); event(); var(15, 1); list(1, (const int[][2]){{0, 2}}); call(257); event(); call(257); at[++n] = (size_t)(g_p - f->b);                   /* 2605 */
        } else if (s == 1) { map(1, 1, 0, 1, (const int[]){9}); at[++n] = (size_t)(g_p - f->b); }    /* the demo's: never looked at */
        else if (s == 2) {
            map(60, 9, 5, 2, (const int[]){5, 6}); event(); list(2, (const int[][2]){{0, 11}, {14, 1}}); line(1); put(0, 1); call(259); at[++n] = (size_t)(g_p - f->b);     /* 100: a monster in a chest */
            map(60, 9, 5, 1, (const int[]){9}); at[++n] = (size_t)(g_p - f->b);                      /* 10000: the scripts for all: not a place */
        }
        end(f);
        snprintf(nm, sizeof nm, "mpkh%d.dat", s);
        file_t *h = begin(nm);
        put(0, 4); put(0x01020300, 4); h->b[7] = 1; put((uint32_t)n, 1);
        static const int id[2][4] = {{100, 101, 2604, 2605}, {100, 10000, 0, 0}};
        for (int i = 0; i < n; i++) { put((uint32_t)id[s == 2][i], 2); put((uint32_t)(at[i + 1] - at[i]), 3); }
        end(h);
    }
}
static char *line_of(const bd_book *o, int e, char *t) {
    char *p = t + sprintf(t, "%s", o->name[o->of[o->entry[e].rec] * BD_LANGS + 1]);
    for (int i = 0; i < o->entry[e].nrec; i++) p += sprintf(p, ",%d", o->of[o->entry[e].rec + i]);
    for (int i = 0; i < o->entry[e].nsite; i++) { const bd_site *s = &o->site[o->entry[e].site + i]; p += sprintf(p, " %d:%d(%d)%d_%d%s", s->scen, s->map, s->name, s->bg[0], s->bg[1], s->fight ? "f" : ""); }
    return t;
}
static void bosses(void) {
    static const struct { uint8_t flags; int gil, boss; const char *what; } k[] = {
        {4, 500, 1, "the long death alone"}, {2, 0, 1, "HP hidden and no Gil"}, {6, 0, 1, "both"}, {2, 500, 0, "HP hidden, but it gives Gil"},
        {2, 0x10000, 0, "HP hidden and much Gil"}, {0, 0, 0, "no Gil alone"}, {1, 0, 0, "the other mark and no Gil"}, {0xf8, 0, 0, "other bits"} };
    enum { N = sizeof k / sizeof *k };
    uint8_t rec[N * BD_BYTES] = {0};
    const bd_book o = {.nrec = N, .rec = rec};
    char t[80];
    for (int i = 0; i < N; i++) { uint8_t *r = rec + i * BD_BYTES; r[BD_FLAGS] = k[i].flags; for (int b = 0; b < 4; b++) r[BD_GIL + b] = (uint8_t)(k[i].gil >> (24 - 8 * b)); }
    for (int i = 0; i < N; i++) { snprintf(t, sizeof t, "%s: %s", k[i].what, k[i].boss ? "a boss" : "no boss"); check(bd_boss(&o, i) == k[i].boss, t); }
    check(!bd_boss(&o, N) && !bd_boss(&o, -1), "a record that is not there: no boss");
}
int main(void) {
    bosses();
    static const char *const want[] = {
        "Ant,1,5 0:101(51)3_4 2:100(60)5_6",                 /* two records of one name, from two chapters */
        "Bee,2 0:100(50)7_8f 0:2605(0)3_4f",
        "Cat,3 0:101(51)3_4",
        "Dog,4 0:100(50)1_2f",
        "Jay,10 0:2604(52)3_4f",
        "Lark,12 0:2604(52)3_4f",                            /* only by the roll: 136 .. 144 */
        "Ant,6 2:100(60)5_6",                                /* the same English, another Japanese name: another monster */
        "Kit,11 2:100(60)5_6f",                              /* out of a chest */
    };
    char t[400];
    bd_book o;
    files();
    check(bd_read(&o, file, NULL), "the made-up files are read");
    check(o.nrec == 14 && o.nentry == 8, "8 of the 14 can be met: not 0, the nameless, ???, nor what only the demo, a dead table or a map's number names");
    for (int e = 0; e < o.nentry && e < 8; e++) { const int ok = !strcmp(line_of(&o, e, t), want[e]); check(ok, want[e]); if (!ok) printf("     is: %s\n", t); }
    check(o.entry_of && o.entry_of[5] == 0 && o.entry_of[6] == 6 && o.entry_of[9] == -1 && o.entry_of[8] == -1, "from a record to its entry");
    check(bd_num(&o, 2, BD_HP, 4) == 0x22232425u && bd_num(&o, 14, 0, 1) == 0 && bd_num(&o, 1, 63, 2) == 0, "numbers of a record; none outside it");
    bd_free(&o);
    int whole = 0, tried = 0, forms = 0, demo = 0, hollow = 0;
    for (int i = 0; i < g_nf; i++) {
        for (size_t c = 0; c < g_f[i].n; c++) { g_f[i].cut = c; tried++; if (bd_read(&o, file, NULL)) { if (!strcmp(g_f[i].name, "mpk1_0.dat") || !strcmp(g_f[i].name, "mpkh1.dat")) demo++; else if (!strcmp(g_f[i].name, "form.bin")) forms++; else whole++; bd_free(&o); } }
        g_f[i].cut = ~(size_t)0;
    }
    check(tried > 6000 && !whole, "every file cut off at every place: refused");
    if (whole) printf("     %d of %d were read\n", whole, tried);
    check(demo == 91 + 14, "the demo's two files are never opened");
    check(forms < 300, "but form.bin, when only groups are gone that nobody asks for");
    unsigned r = 1;
    for (int k = 0; k < 20000; k++) {
        r = r * 1103515245u + 12345u; file_t *f = &g_f[(r >> 16) % (unsigned)g_nf];
        if (!f->n) continue;
        r = r * 1103515245u + 12345u; const size_t at = (r >> 8) % f->n;
        r = r * 1103515245u + 12345u; const uint8_t old = f->b[at];
        f->b[at] = (uint8_t)(r >> 16);
        if (bd_read(&o, file, NULL)) { for (int e = 0; e < o.nentry; e++) if (o.entry[e].nrec < 1 || o.entry[e].nsite < 1) hollow++; bd_free(&o); }
        f->b[at] = old;
    }
    check(!hollow, "20000 damaged files: refused or read, no entry without a record or a place");
    return g_bad != 0;
}
