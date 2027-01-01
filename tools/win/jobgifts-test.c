/* Unit test of src/runtime/jobgifts.c: the story's gifts and skills found in event files (tools/ci/host-checks.sh runs it). The files are made up here.
 *   cc -O1 -g -fsanitize=address,undefined -Wall -Werror -o jobgifts-test tools/win/jobgifts-test.c && ./jobgifts-test */
#include "../../src/runtime/jobpoints.c"
#include "../../src/runtime/jobgifts.c"

static int g_fail;
#define OK(c, name) do { if (c) printf("PASS %s\n", name); else { printf("FAIL %s\n", name); g_fail = 1; } } while (0)

typedef struct { uint8_t b[60000]; size_t n; } buf;
static void put(buf *o, uint32_t v, int n) { while (n--) o->b[o->n++] = (uint8_t)(v >> 8 * n); }
static void line(buf *o, int n, const uint8_t *l) { put(o, (uint32_t)n, 1); for (int i = 0; i < n; i++) put(o, l[i], 1); }
/* a scene of `len` lines of its own kind of script (seed), in it: `amount` points for four heroes from `hero`; hero 99 = for everyone, -1 = none */
static void scene_(buf *o, int len, int seed, int odd, int hero, int amount) {
    for (int i = 0; i < 0x3f; i++) put(o, 0, 1);
    const int gifts = hero < 0 ? 0 : hero == 99 ? 1 : 4;
    put(o, (uint32_t)(len + gifts), 2);
    for (int i = 0; i < len; i++) {
        if (i == len / 2) for (int k = 0; k < gifts; k++) line(o, 4, (uint8_t[]){0x73, hero == 99, (uint8_t)(hero == 99 ? 0 : hero + k), (uint8_t)amount});
        line(o, 1 + i % 3, (uint8_t[]){(uint8_t)(0x20 + (i * seed + i / 5 * (seed % 7)) % 50 + (i < odd ? 60 : 0)), 7, 7});
    }
}
static buf g_head[16], g_file[16], g_start;
static int g_maps[16], g_lost = -1, g_cut = -1;
static void map_(int scen, int id, void (*fill)(buf *), int events) {
    buf *f = &g_file[scen], *h = &g_head[scen];
    const size_t at = f->n;
    put(f, 5, 4); put(f, 0, 4); put(f, 1, 1);  /* the map itself */
    put(f, (uint32_t)events, 1);
    fill(f);
    put(h, (uint32_t)id, 2); put(h, (uint32_t)(f->n - at), 4);
    g_maps[scen]++;
}
static void one(buf *f) { scene_(f, 80, 11, 0, 0, 4); }
static void one_long(buf *f) { scene_(f, 80, 11, 3, 0, 4); }                 /* 3 of 84 lines differ: a copy */
static void other(buf *f) { scene_(f, 80, 11, 12, 0, 4); }                   /* 12 differ: a scene of its own */
static void two(buf *f) { scene_(f, 10, 3, 0, -1, 0); scene_(f, 60, 13, 0, 0, 5); }
static void dark(buf *f) { scene_(f, 80, 11, 0, 4, 4); }                     /* the same script for the other side: not a copy */
static void dark2(buf *f) { scene_(f, 80, 17, 0, 4, 4); }
static void dark3(buf *f) { scene_(f, 50, 19, 0, 4, 5); }
static void both(buf *f) { scene_(f, 40, 23, 0, 0, 6); scene_(f, 40, 29, 0, 4, 6); }
static void stray(buf *f) { scene_(f, 70, 31, 0, 0, 9); }                    /* a Light scene in Dark's chapter */
static void coin(buf *f) { scene_(f, 20, 37, 0, 99, 3); }
static void more(buf *f) { scene_(f, 80, 11, 0, 0, 7); }                     /* the first one's script with another number: a gift of its own */
static void more2(buf *f) { scene_(f, 80, 11, 0, 4, 7); }
static void late(buf *f) { scene_(f, 55, 47, 0, 0, 7); }
static void extra(buf *f) { scene_(f, 45, 43, 0, 0, 2); }
static void longest(buf *f) { scene_(f, 996, 53, 0, 0, 3); }
static void longer(buf *f) { scene_(f, 997, 59, 0, 0, 3); }
static void none(buf *f) { scene_(f, 30, 41, 0, -1, 0); }
static void skills(buf *f) {
    for (int i = 0; i < 0x3f; i++) put(f, 0, 1);
    put(f, 6, 2);
    line(f, 4, (uint8_t[]){0x0d, 3, 44, 1});          /* hero 3 learns ability 44 */
    line(f, 4, (uint8_t[]){0x0d, 3, 45, 0});          /* .. forgets 45 */
    line(f, 4, (uint8_t[]){0x0d, 0, 46, 3});          /* everyone learns 46 */
    line(f, 5, (uint8_t[]){0x0e, 5, 0, 200, 1});      /* hero 5 learns spell 200 */
    line(f, 5, (uint8_t[]){0x0e, 17, 0, 201, 1});     /* a guest */
    line(f, 5, (uint8_t[]){0x0e, 5, 0, 200, 1});      /* again */
}
static void world(void) {
    memset(g_head, 0, sizeof g_head); memset(g_file, 0, sizeof g_file); memset(g_maps, 0, sizeof g_maps); memset(&g_start, 0, sizeof g_start);
    for (int c = 0; c < 16; c++) { put(&g_head[c], 0, 4); put(&g_head[c], 2, 1); put(&g_head[c], 2, 1); put(&g_head[c], 4, 1); put(&g_head[c], 1, 1); put(&g_head[c], 0, 2); }
    map_(0, 5, stray, 1);                             /* not in the story */
    map_(1, 100, one, 1); map_(1, 101, none, 1); map_(1, 200, two, 2);
    map_(2, 100, one_long, 1); map_(2, 300, other, 1); map_(2, 400, more, 1);
    map_(3, 100, dark, 1); map_(3, 110, dark2, 1); map_(3, 120, dark3, 1); map_(3, 130, stray, 1); map_(3, 140, more2, 1);
    map_(10, 700, both, 2);
    map_(11, 50, coin, 1); map_(11, 60, skills, 1); map_(11, 70, late, 1);
    for (int c = 0; c < 16; c++) { g_head[c].b[8] = (uint8_t)(g_maps[c] >> 8); g_head[c].b[9] = (uint8_t)g_maps[c]; }
    buf *s = &g_start;  /* its offsets are little-endian */
    for (int i = 0; i < 12; i++) put(s, i == 8 ? 12 : 0, 1);
    put(s, 4, 1);
    put(s, 2, 1); put(s, 5, 2); put(s, 9, 2); put(s, 1, 1); put(s, 77, 2);   /* hero 0: abilities 5 and 9, spell 77 */
    put(s, 0, 1); put(s, 1, 1); put(s, 78, 2);                                 /* hero 1: spell 78 */
}
static uint8_t *file(void *u, const char *name, size_t *n) {
    int c, g;
    const buf *b = NULL;
    (void)u;
    if (!strcmp(name, "chara_set.dat")) b = &g_start;
    else if (sscanf(name, "mpkh%d.dat", &c) == 1) b = c == g_lost || c == 13 ? NULL : &g_head[c];
    else if (sscanf(name, "mpk%d_%d.dat", &c, &g) == 2) b = &g_file[c];
    *n = 0;
    if (!b) return NULL;
    *n = g_cut >= 0 && b == &g_file[3] ? (size_t)g_cut : b->n;
    uint8_t *p = malloc(*n ? *n : 1);
    memcpy(p, b->b, *n);
    return p;
}
int main(void) {
    static jg_story o;
    world();
    OK(jg_load(file, NULL, &o) == 0, "read");
    const jp_gifts *l = &o.side[0], *d = &o.side[1];
    OK(l->n == 5 && l->amount[0] == 4 && l->amount[1] == 5 && l->amount[2] == 4 && l->amount[3] == 7 && l->amount[4] == 6, "Light: 5 gifts in the story's order");
    OK(d->n == 5 && d->amount[0] == 4 && d->amount[1] == 4 && d->amount[2] == 5 && d->amount[3] == 7 && d->amount[4] == 6, "Dark: 5 gifts");
    OK(jg_gift(&o, 1, 100, 0) == 0 && jg_gift(&o, 2, 100, 3) == 0 && jg_gift(&o, 2, 300, 1) == 2 && jg_gift(&o, 2, 400, 0) == 3, "a copy is the same gift, a different scene is not");
    OK(jg_gift(&o, 3, 100, 4) == 0 && jg_gift(&o, 3, 100, 0) == -1 && jg_gift(&o, 10, 700, 2) == 4 && jg_gift(&o, 10, 700, 7) == 4, "each side has its own");
    OK(jg_gift(&o, 3, 130, 0) == -1 && jg_gift(&o, 0, 5, 0) == -1 && jg_gift(&o, 11, 70, 0) == -1 && jg_gift(&o, 11, 50, 0) == -1 && jg_gift(&o, 1, 100, -1) == -1, "left out: the other side's chapter, outside the story, coins");
    OK(jg_even(&o), "both sides alike: 5 gifts, 26 points");
    OK(jg_keeps(&o, 0, JG_ABILITY, 5) && jg_keeps(&o, 0, JG_ABILITY, 9) && jg_keeps(&o, 0, JG_SPELL, 77) && jg_keeps(&o, 1, JG_SPELL, 78) && !jg_keeps(&o, 0, JG_SPELL, 5), "the start's skills");
    OK(jg_keeps(&o, 3, JG_ABILITY, 44) && jg_keeps(&o, 5, JG_SPELL, 200) && !jg_keeps(&o, 3, JG_ABILITY, 45) && !jg_keeps(&o, 0, JG_ABILITY, 46) && o.nskill == 6, "the story's skills, each once; no guest, nothing forgotten");
    map_(1, 210, extra, 1);
    g_head[1].b[9]++;
    OK(jg_load(file, NULL, &o) == 0 && l->n == 6 && !jg_even(&o), "one side has more: not even");
    world();
    map_(4, 1, longest, 1); map_(4, 2, longest, 1); map_(4, 3, longer, 1); map_(4, 4, longer, 1);
    g_head[4].b[9] = 4;
    OK(jg_load(file, NULL, &o) == 0 && l->n == 8 && jg_gift(&o, 4, 1, 0) == jg_gift(&o, 4, 2, 0) && jg_gift(&o, 4, 3, 0) != jg_gift(&o, 4, 4, 0), "1000 lines are compared, 1001 are not");
    world();
    int safe = 1, empty = 1;
    for (g_cut = 0; g_cut < (int)g_file[3].n; g_cut += 7) { if (jg_load(file, NULL, &o) != -1) safe = 0; if (o.nplace || o.nskill || o.side[0].n) empty = 0; }
    g_cut = -1;
    OK(safe && empty, "a file cut off anywhere: refused, nothing half read");
    g_lost = 4;
    OK(jg_load(file, NULL, &o) == -1, "a chapter is missing: refused");
    g_lost = 14;
    OK(jg_load(file, NULL, &o) == 0, "14 may be missing");
    g_lost = -1;
    uint64_t x = 3;
    for (int i = 0; i < 3000; i++) { world(); for (int k = 0; k < 4; k++) { buf *b = below(&x, 3) ? &g_file[below(&x, 12)] : &g_head[below(&x, 12)]; if (b->n) b->b[below(&x, (uint32_t)b->n)] = (uint8_t)below(&x, 256); } jg_load(file, NULL, &o); for (int s = 0; s < 2; s++) if (o.side[s].n > JP_GIFTS) safe = 0; }
    OK(safe, "3000 damaged worlds: no crash");
    return g_fail;
}
