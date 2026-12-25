/* Unit test of src/runtime/rando.c (tools/ci/host-checks.sh runs it) on MADE-UP files built here; no game data. The digests come from the Python
 * reference (rando_light_ref.py, decomp branch) reading the same made-up files.
 *   cc -O1 -Wall -Werror -o rando-test tools/win/rando-test.c && ./rando-test
 *   ./rando-test --dump DIR        writes the made-up files there (for the reference)
 *   ./rando-test --dir DIR         a folder of files, "seed what" lines on stdin -> "changes digest"; what = two bits per option: its level
 * With -DRANDO_TEST_PACK and edgeload.c + edgefill.c (tools/smoke/rando-pack.sh, the player's own pack):
 *   ./rando-test --pack PACK           as --dir, through the real reader and the known-data check
 *   ./rando-test --damage PACK OUT N   N damaged copies of the pack (OUT, overwritten each time): each is refused, or gives the same list */
#ifdef RANDO_TEST_PACK
#define _GNU_SOURCE  /* memmem */
#include <unistd.h>
#endif
#include "../../src/runtime/rando.c"

enum { NOPT = 16, RANDO_ALL = 0x1555555, RANDO_WILD = 0x2566a95 };  /* two bits per option, in the order of the random streams (the reference's OPTS), then hardstart and cross: its level */
static void levels(unsigned what, fj_settings_t *s) {
    uint32_t *f[NOPT] = {&s->chests, &s->shops, &s->spells, &s->prices, &s->abils, &s->growth, &s->gear, &s->order, &s->foes, &s->drops, &s->steals, &s->collect, &s->boxes, &s->bosses, &s->hardstart, &s->cross};
    for (int i = 0; i < NOPT; i++) *f[i] = what >> 2 * i & 3;
}
static const char *wrong(const rando_world *w, unsigned what, const rando_list *l) {
    fj_settings_t s = {0};
    levels(what, &s);
    return rando_wrong(w, &s, l);
}
static int build(const rando_world *w, uint64_t seed, unsigned what, rando_list *l) {
    fj_settings_t s = {.seed = seed};
    levels(what, &s);
    return rando_build(w, &s, l);
}

static int g_fail;
#define OK(c, name) do { if (c) printf("PASS %s\n", name); else { printf("FAIL %s\n", name); g_fail = 1; } } while (0)

/* ---- files in memory */
typedef struct { char name[24]; uint8_t *b; size_t len; } mf_t;
typedef struct { mf_t f[80]; int n; } mem_t;
static uint8_t *mem_read(void *u, const char *name, size_t *len) {
    mem_t *m = u;
    for (int i = 0; i < m->n; i++) if (!strcmp(m->f[i].name, name)) {
        uint8_t *b = malloc(m->f[i].len ? m->f[i].len : 1);  /* exactly as long as the file: ASan sees one byte too far */
        if (m->f[i].len) memcpy(b, m->f[i].b, m->f[i].len);
        *len = m->f[i].len;
        return b;
    }
    return NULL;
}
static uint8_t *dir_read(void *u, const char *name, size_t *len) {
    char p[1200];
    snprintf(p, sizeof p, "%s/%s", (const char *)u, name);
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc(n > 0 ? (size_t)n : 1);
    *len = fread(b, 1, (size_t)n, f);
    fclose(f);
    return b;
}

/* ---- the made-up files: the format of the real ones, every value from one random stream */
static uint64_t g_x;
static uint32_t rnd(uint32_t n) { return below(&g_x, n); }
static mf_t *g_o;
static void w8(uint32_t v) { if (!(g_o->len & (g_o->len - 1))) g_o->b = realloc(g_o->b, g_o->len ? g_o->len * 2 : 1); g_o->b[g_o->len++] = (uint8_t)v; }
static void w16(uint32_t v) { w8(v >> 8); w8(v & 255); }
static void w32(uint32_t v) { w16(v >> 16); w16(v & 65535); }
static mf_t *new_file(mem_t *m, const char *name) { mf_t *f = &m->f[m->n++]; memset(f, 0, sizeof *f); snprintf(f->name, sizeof f->name, "%s", name); return g_o = f; }
static void records(int n, int price_at) {
    w16((uint32_t)n);
    for (int i = 0; i < n; i++) {
        for (int k = 0; k < 2; k++) { uint32_t l = rnd(9); w8(l); while (l--) w8(rnd(256)); }
        size_t at = g_o->len;
        for (int k = 0; k < BODY; k++) w8(rnd(256));
        g_o->b[at] = (uint8_t)rnd(26);
        uint32_t p = rnd(5) ? rnd(3) ? rnd(20000) : rnd(200) : rnd(2) ? 0 : 999990 + rnd(20);
        for (int k = 0; k < 4; k++) g_o->b[at + (size_t)price_at + (size_t)k] = (uint8_t)(p >> 8 * (3 - k));
    }
}
#define NITEM 460
#define NMAGIC 60
#define NMON 120
#define NFORM 40
static uint32_t rnd_item(void) { return rnd(6) ? 1 + rnd(NITEM - 1) : 436 + rnd(12); }
static void chest_line(uint32_t flag) {
    int missing = !rnd(12);
    uint32_t gil = !rnd(8), it = rnd_item();
    w8(3 + 6 * (missing ? 14 : 15)); w8(0x6b); w8(rnd(20) ? 2 : 0); w8(missing ? 14 : 15);
    for (uint32_t r = 0; r < 15; r++) {
        if (missing && r == 8) continue;
        w16(r);
        w32(r == 8 ? gil ? 0 : it : r == 9 ? gil ? 0 : rnd(20) ? 1 + rnd(2) : 0 : r == 10 ? gil ? 100 * rnd(9) : 0 : r == 12 ? flag : r == 14 ? !rnd(15) : rnd(3));
    }
}
static void other_line(void) { uint32_t n = rnd(6); w8(n); if (n) { w8(5 + rnd(0x3b)); while (--n) w8(rnd(256)); } }
static void call_line(uint32_t ev) { w8(7); w8(0x66); w8(1); w8(0); w16(ev); w16(0); }
static void flag_lines(int own) {  /* a flag group switch (sometimes), then one or two writers */
    uint32_t sw = rnd(4), n = 1 + rnd(2);
    if (sw) { w8(17); w8(3); w8(rnd(12) ? 9 : 1); w8(0); w16(5); w16(2); w16(0); w16(0); w16(0); w32(sw == 1 ? 0xff : (uint32_t)(own / 3 + (int)rnd(2))); }
    else { w8(1); w8(0x57); }
    for (uint32_t i = 0; i < 2; i++) {
        if (i >= n) { w8(1); w8(0x57); continue; }
        w8(8); w8(4); w8(rnd(6) ? 0 : 2); w16(rnd(5) ? 3 : 1); w16(rnd(40)); w16(rnd(2));
    }
}
static int g_scn, g_gift;  /* g_gift: the job this map gives, 0 = none */
static uint8_t g_stock[4][64]; static int g_nstock;
static void shop_line(void) {
    if (g_nstock && !rnd(4)) { uint8_t *s = g_stock[rnd((uint32_t)g_nstock)]; for (int i = 0; i <= s[0]; i++) w8(s[i]); return; }  /* one shop, two states */
    size_t at = g_o->len;
    int magic = !rnd(3), n = 1 + (int)rnd(8);
    uint32_t kind = 11 + rnd(5), base = magic ? rnd(8) : rnd(NITEM - 40);
    w8((uint32_t)(10 + 2 * n)); w8(0x4f); w8((uint32_t)magic); w16(kind); w16(0); w16(0); w8(1); w8((uint32_t)n);  /* (the kind word is a text number and must not matter) */
    for (int i = 0; i < n; i++) w16(base + 2 * (uint32_t)i);  /* neighbours share ids: repeats to avoid */
    if (g_nstock < 4) { memcpy(g_stock[g_nstock], g_o->b + at, g_o->len - at); g_nstock++; }
}
static void map_blob(void) {
    uint32_t nev = 1 + rnd(9);
    size_t start = g_o->len;
    w32(0);  /* the first part: a head with the size, the layers, 24 bytes, the table of random fights */
    for (int i = 4; i < 8; i++) w8(rnd(256));
    uint32_t mw = 1 + rnd(5), mh = 1 + rnd(5), layers = rnd(4), has = 0, nenc = rnd(3) ? rnd(12) : 0;
    w16(mw); w16(mh);
    for (int i = 12; i < 25; i++) w8(rnd(256));
    w8(layers);
    while (layers--) { uint32_t on = rnd(4) != 0, a = rnd(2), b = rnd(2); w8(on); w8(a); w8(b); w32(rnd(256)); if (on) has += 2 + a + b; }
    for (has *= mw * mh; has--; ) w8(rnd(256));
    for (int i = 0; i < 24; i++) w8(rnd(256));
    w8(nenc);
    while (nenc--) { w16(rnd(20) ? 1 + rnd(NFORM) : rnd(2) ? 0 : 400); w8(rnd(9)); w32(rnd(256)); }
    for (int k = 0; k < 4; k++) g_o->b[start + (size_t)k] = (uint8_t)((g_o->len - start - 4) >> 8 * (3 - k));
    w8(nev);
    for (uint32_t e = 0; e < nev; e++) {
        w16(e); for (int i = 2; i < 0x3f; i++) w8(rnd(256));
        size_t at = g_o->len;
        uint32_t lines = 0;
        w16(0);
        for (uint32_t k = rnd(4); k--; ) { other_line(); lines++; }
        if (!rnd(6)) { flag_lines(k_scn[g_scn]); lines += 3; }
        if (!e && g_gift) { w8(4); w8(0x6d); w8(0); w8((uint32_t)g_gift); w8(3); lines++; if (!rnd(2)) { w8(4); w8(0x6d); w8(0); w8(2 + rnd(7)); w8(2 + rnd(2)); lines++; } }  /* (the common seven, given or taken, stay) */
        switch (rnd(4)) {
        case 0: shop_line(); lines++; break;
        case 1: chest_line(rnd(40)); if (!rnd(8)) { other_line(); lines++; } call_line(rnd(9) ? 259 : 260); lines += 2; break;
        case 2: { size_t from = g_o->len, n; chest_line(rnd(40)); call_line(259); lines += 2; n = g_o->len - from;  /* twice: one chest, two lines */
                  if (!rnd(3)) { for (size_t i = 0; i < n; i++) w8(g_o->b[from + i]); lines += 2; } break; }
        default: other_line(); lines++;
        }
        g_o->b[at] = 0; g_o->b[at + 1] = (uint8_t)lines;
    }
}
static void job_rec(int j) {
    size_t at;
    for (int k = 0; k < 2; k++) { uint32_t l = rnd(9); w8(l); while (l--) w8(rnd(256)); }
    at = g_o->len;
    for (int k = 0; k < JOB; k++) w8(rnd(256));
    g_o->b[at + 5] = 0; g_o->b[at + 6] |= 0x49; g_o->b[at + 8] |= 1;  /* every job has a weapon, a hat, clothes */
    for (int i = 0; i < 20; i++) {
        uint8_t *r = g_o->b + at + 24 + 5 * i;
        uint32_t t = i == 9 || i == 18 ? 3 : rnd(3), id = t == 1 ? 4 + rnd(67) : t == 2 ? 1 + rnd(230) : t == 3;
        r[2] = (uint8_t)t; r[3] = 0; r[4] = (uint8_t)id;
    }
    if (j == 17 || j == 18) {
        uint32_t a = rnd(9), b = 10 + rnd(8);
        if (rnd(2)) { uint32_t t = a; a = b; b = t; }
        uint8_t *r = g_o->b + at + 24;
        r[5 * a + 2] = 1; r[5 * a + 4] = j == 17 ? 71 : 85;
        r[5 * b + 2] = 2; r[5 * b + 4] = (uint8_t)(j == 17 ? 234 + rnd(9) : 243 + rnd(8));
    }
}
static void monster(uint32_t level) {
    uint32_t l = rnd(9);
    w8(l); while (l--) w8(rnd(256));
    size_t at = g_o->len;
    for (int k = 0; k < MON; k++) w8(rnd(256));
    uint8_t *b = g_o->b + at;
    b[0] = (uint8_t)level; b[46] = (uint8_t)(rnd(4) ? 10 : 0); b[53] = (uint8_t)(rnd(4) ? 100 : 0);
    static const uint8_t item_at[3] = {48, 51, 54};
    for (int k = 0; k < 3; k++) { uint32_t i = rnd(8) ? 1 + rnd(60) : rnd(2) ? 436 + rnd(12) : 0; b[item_at[k]] = (uint8_t)(i >> 8); b[item_at[k] + 1] = (uint8_t)i; }
}
static void le(uint8_t *b, uint32_t v) { for (int k = 0; k < 4; k++) b[k] = (uint8_t)(v >> 8 * k); }
static void form_file(mem_t *m) {
    new_file(m, "form.bin");
    for (int i = 0; i < 4 + 4 * NGROUP; i++) w8(0);
    le(g_o->b, NGROUP);
    for (int s = 0; s < NGROUP; s++) {
        size_t at = g_o->len;
        le(g_o->b + 4 + 4 * s, (uint32_t)at);
        for (int i = 0; i <= NFORM; i++) w16(0);
        for (int i = 1; i <= NFORM; i++) {
            if (!rnd(12)) continue;
            size_t o = g_o->len - at;
            g_o->b[at + 2 * (size_t)i] = (uint8_t)(o >> 8); g_o->b[at + 2 * (size_t)i + 1] = (uint8_t)o;
            uint32_t n = 1 + rnd(4);
            w8(rnd(2)); w16(rnd(10) ? 0 : 1000); w8(n);
            while (n--) { w16(1 + rnd(NMON - 1)); for (int k = 0; k < 5; k++) w8(rnd(256)); }
        }
    }
}
static void made_up(mem_t *m) {
    memset(m, 0, sizeof *m);
    g_x = 12345;
    mf_t *boot = new_file(m, "boot_data.dat");
    w32(0x0f000000);
    for (int i = 0; i < 16; i++) w32(0);
    size_t scen = boot->len;
    w16(NGROUP);
    for (int i = 0; i < NGROUP; i++) {
        for (int k = 0; k < 4; k++) { uint32_t l = rnd(6); w8(l); while (l--) w8(rnd(256)); }
        for (int k = 0; k < 64; k++) w8(k == 7 ? (uint32_t)i / 3 : rnd(256));
    }
    size_t magic = boot->len; records(NMAGIC, 2);
    size_t item = boot->len; records(NITEM, 1);
    size_t jobs = boot->len; w16(33); for (int i = 0; i < 33; i++) job_rec(i);
    size_t mons = boot->len; w16(NMON); for (int i = 0; i < NMON; i++) if (i && rnd(15)) monster(1 + rnd(70)); else w8(0xff);
    le(boot->b + 4 + 4 * 5, (uint32_t)jobs); le(boot->b + 4 + 4 * 8, (uint32_t)mons);
    for (int k = 0; k < 4; k++) { boot->b[4 + k] = (uint8_t)(scen >> 8 * k); boot->b[4 + 4 + k] = (uint8_t)(magic >> 8 * k); boot->b[4 + 16 + k] = (uint8_t)(item >> 8 * k); }
    form_file(m);
    for (int i = 0; i < NSCN; i++) {
        char name[24];
        uint32_t id = 100, maps[2] = {4 + rnd(6), 3 + rnd(3)}, size[2][16];
        g_nstock = 0; g_scn = i;
        for (int g = 0; g < 2; g++) {
            snprintf(name, sizeof name, "mpk%d_%d.dat", k_scn[i], g);
            new_file(m, name);
            for (uint32_t k = 0; k < maps[g]; k++) { size_t at = g_o->len; g_gift = k || i < 1 || i > 12 ? 0 : g ? (i > 9 ? 10 + i % 3 : 0) : i <= 10 ? 8 + i : 0; if (rnd(8) || g_gift) map_blob(); size[g][k] = (uint32_t)(g_o->len - at); }
        }
        snprintf(name, sizeof name, "mpkh%d.dat", k_scn[i]);
        new_file(m, name);
        w32(0); w8(1); w8(2); w8(3); w8(2);
        for (int g = 0; g < 2; g++) { w8(maps[g]); for (uint32_t k = 0; k < maps[g]; k++) { w16(id++); w8(size[g][k] >> 16); w16(size[g][k] & 65535); } }
    }
}

/* the list itself: sorted, nothing overlaps, and "was" is what the files hold */
static int sound(const rando_list *l, const rando_files *f) {
    uint8_t *b = NULL;
    size_t len = 0;
    int ok = 1;
    for (int i = 0; i < l->n && ok; i++) {
        const rando_patch *p = &l->p[i], *q = i ? p - 1 : NULL;
        if (!q || strcmp(q->file, p->file)) { free(b); b = f->read(f->u, p->file, &len); if (q && strcmp(q->file, p->file) > 0) ok = 0; }
        else if (q->off + q->len > p->off) ok = 0;
        if (!b || (size_t)p->off + p->len > len || (p->len == 1 ? b[p->off] : p->len == 2 ? be16(b + p->off) : be32(b + p->off)) != p->was) ok = 0;
    }
    free(b);
    return ok;
}
static void answer(const rando_world *w) {
    unsigned long long seed; unsigned what;
    while (scanf("%llu %u", &seed, &what) == 2) {
        rando_list l;
        if (build(w, seed, what, &l)) { puts("no memory"); continue; }
        if (wrong(w, what, &l)) { printf("WRONG %s\n", wrong(w, what, &l)); rando_list_free(&l); continue; }
        printf("%d %016llx\n", l.n, (unsigned long long)rando_digest(&l));
        rando_list_free(&l);
    }
}

#ifdef RANDO_TEST_PACK
#include <stdarg.h>
void *ffobb_open(const char *path); uint8_t *ffobb_read(void *h, const char *name, size_t *len); void ffobb_close(void *h);
void rt_log(const char *fmt, ...) { (void)fmt; }
/* edgefill.c reads PNGs with these; not used here */
unsigned char *stbi_load_from_memory(const unsigned char *b, int n, int *w, int *h, int *c, int want) { (void)b; (void)n; (void)w; (void)h; (void)c; (void)want; return NULL; }
void stbi_image_free(void *p) { (void)p; }
static rando_world *load_pack(const char *path, int any, const char **why) {
    void *h = ffobb_open(path);
    if (!h) { *why = "not a pack"; return NULL; }
    rando_files f = {ffobb_read, h};
    rando_world *w = any ? load_any(&f) : rando_load(&f, why);
    ffobb_close(h);
    return w;
}
static uint64_t list_of(const rando_world *w, uint64_t seed) { rando_list l; uint64_t d = build(w, seed, RANDO_ALL, &l) ? 0 : rando_digest(&l); rando_list_free(&l); return d; }
static int longer(const void *a, const void *b) { long x = *(const long *)a, y = *(const long *)b; return x < y ? 1 : -(x > y); }
static int damage(const char *pack, const char *out, int n) {
    const char *why;
    rando_world *w = load_pack(pack, 0, &why);
    if (!w) { printf("FAIL the pack itself: %s\n", why); return 1; }
    uint64_t good = list_of(w, 1);
    /* where the randomizer reads: the parts of the pack worth damaging (its head and file table, then the files) */
    FILE *f = fopen(pack, "rb");
    fseek(f, 0, SEEK_END); long size = ftell(f);
    FILE *o = fopen(out, "wb");
    static uint8_t buf[1 << 20];
    fseek(f, 0, SEEK_SET);
    for (size_t k; (k = fread(buf, 1, sizeof buf, f)) > 0; ) fwrite(buf, 1, k, o);
    fclose(o); fclose(f);
    void *h = ffobb_open(pack);
    struct { long at, len; } part[MAX_FILES + 16];
    int parts = 0;
    part[parts].at = 0; part[parts++].len = 200000;
    char names[MAX_FILES + 16][24]; int nn = 0;
    for (int i = 0; i < w->nfile; i++) memcpy(names[nn++], w->file[i], 24);
    for (int i = 0; i < NSCN; i++) snprintf(names[nn++], 24, "mpkh%d.dat", k_scn[i]);
    snprintf(names[nn++], 24, "form.bin");
    f = fopen(pack, "rb");
    uint8_t *all = malloc((size_t)size);
    if (fread(all, 1, (size_t)size, f) != (size_t)size) return 1;
    fclose(f);
    for (int i = 0; i < nn; i++) {  /* found by content: the test needs no second table reader */
        size_t len; uint8_t *b = ffobb_read(h, names[i], &len);
        for (size_t k = 0; k < len; k++) b[k] ^= 0x14;
        size_t key = len < 64 ? len : 64;
        for (uint8_t *q = all; b && (q = memmem(q, (size_t)(all + size - q), b, key)); q++)
            if ((size_t)(all + size - q) >= len && !memcmp(q, b, len)) { part[parts].at = q - all; part[parts++].len = (long)len; break; }
        free(b);
    }
    ffobb_close(h);
    printf("%d of %d files found\n", parts - 1, nn);
    int refused = 0, unknown = 0, same = 0, wrong = 0;
    g_x = 777;
    for (int t = 0; t < n; t++) {
        long at[8]; int k = 1 + (int)rnd(8), p = rnd(3) ? (int)rnd((uint32_t)parts) : t % 2 ? 0 : parts - 1 - (int)rnd(NSCN);
        o = fopen(out, "r+b");
        long base = part[p].at + (long)rnd((uint32_t)part[p].len);
        for (int i = 0; i < k; i++) {
            at[i] = rnd(2) ? base + i : part[p].at + (long)rnd((uint32_t)part[p].len);
            if (at[i] >= size) at[i] = size - 1;
            fseek(o, at[i], SEEK_SET); fputc(rnd(3) ? (int)rnd(256) : rnd(2) ? 0xff ^ 0x14 : 0x14, o);
        }
        fclose(o);
        rando_world *a = load_pack(out, 1, &why), *b = load_pack(out, 0, &why);
        if (a) (void)list_of(a, 1);  /* a changed world that still has the right shape must not crash the shuffle either */
        if (b) { if (list_of(b, 1) == good) same++; else wrong++; } else if (a) unknown++; else refused++;
        rando_free(a); rando_free(b);
        o = fopen(out, "r+b");
        for (int i = 0; i < k; i++) { fseek(o, at[i], SEEK_SET); fputc(all[at[i]], o); }
        fclose(o);
    }
    printf("%d altered: %d unreadable, %d unknown data, %d with an unchanged list, %d WRONG\n", n, refused, unknown, same, wrong);
    /* cut off: one byte before the end and in the middle of each part, then at random; from long to short, so one copy does */
    long cut[2 * (MAX_FILES + 16) + 60];
    int cut_ok = 0, cuts = 0, nc = 0;
    for (int i = 0; i < parts; i++) { cut[nc++] = part[i].at + part[i].len - 1; cut[nc++] = part[i].at + part[i].len / 2; }
    for (int i = 0; i < 40; i++) cut[nc++] = (long)((double)size * rnd(1000) / 1000);
    for (long i = 20; i--; ) cut[nc++] = i;
    qsort(cut, (size_t)nc, sizeof *cut, longer);
    for (int t = 0; t < nc; t++) {
        if (truncate(out, cut[t])) return 1;
        rando_world *b = load_pack(out, 0, &why);
        cuts++;
        if (!b) cut_ok++; else { if (list_of(b, 1) == good) same++; else wrong++; }
        rando_free(b);
    }
    printf("%d cut off: %d refused, the others complete up to the last byte needed\n", cuts, cut_ok);
    free(all); rando_free(w);
    puts(wrong ? "FAIL damage" : "PASS damage");
    return wrong != 0;
}
#endif

int main(int argc, char **argv) {
    static mem_t m;
    made_up(&m);
    rando_files f = {mem_read, &m};
    const char *why = NULL;
    if (argc > 2 && !strcmp(argv[1], "--dump")) {
        for (int i = 0; i < m.n; i++) {
            char p[1200];
            snprintf(p, sizeof p, "%s/%s", argv[2], m.f[i].name);
            FILE *o = fopen(p, "wb");
            if (!o || fwrite(m.f[i].b, 1, m.f[i].len, o) != m.f[i].len || fclose(o)) { perror(p); return 1; }
        }
        return 0;
    }
    if (argc > 2 && !strcmp(argv[1], "--dir")) {
        rando_files d = {dir_read, argv[2]};
        rando_world *w = load_any(&d);
        if (!w) { puts("refused"); return 1; }
        fprintf(stderr, "known-data digest %016llx\n", (unsigned long long)world_digest(w));
        answer(w); rando_free(w);
        return 0;
    }
#ifdef RANDO_TEST_PACK
    if (argc > 2 && !strcmp(argv[1], "--pack")) {
        rando_world *w = load_pack(argv[2], 0, &why);
        if (!w) { printf("refused: %s\n", why); return 1; }
        answer(w); rando_free(w);
        return 0;
    }
    if (argc > 4 && !strcmp(argv[1], "--damage")) return damage(argv[2], argv[3], atoi(argv[4]));
#endif
    rando_world *w = load_any(&f);
    OK(w, "made-up files load");
    if (!w) return 1;
    static const struct { uint64_t seed; unsigned what; int n; uint64_t d; } v[] = {
        {1ull, 0x000001, 273, 0xbe0a870bb63da4afull},
        {1099511627775ull, 0x000001, 273, 0x3f30b24112df4e93ull},
        {1099511627775ull, 0x000004, 388, 0x042391f5889966cfull},
        {266424751946ull, 0x000004, 388, 0xc11d3dce17365a4dull},
        {731357451366ull, 0x000010, 202, 0x023159b06182a342ull},
        {704210530849ull, 0x000010, 202, 0xaca95e02f9dfdb0eull},
        {226191526626ull, 0x000040, 450, 0x075015e749657158ull},
        {838069977844ull, 0x000080, 450, 0x983f1019f09495b7ull},
        {302144031077ull, 0x000100, 396, 0xe87f6668d0fae104ull},
        {819822280773ull, 0x000200, 403, 0xaea4e9d74c698681ull},
        {899541224182ull, 0x000400, 105, 0x2decde6c7774fca8ull},
        {579943558587ull, 0x000800, 112, 0xf1c3ba05de3e8f2dull},
        {811302922622ull, 0x001000, 16, 0xb8499dab7689d1d6ull},
        {64982314345ull, 0x002000, 16, 0x64bd53e27fac7e0eull},
        {221797548951ull, 0x004000, 13, 0xa842a7414009009bull},
        {780050155796ull, 0x004000, 13, 0xd132cd6ff1762c47ull},
        {933986448975ull, 0x010000, 0, 0xcbf29ce484222325ull},
        {59966269693ull, 0x020000, 0, 0xcbf29ce484222325ull},
        {868341680853ull, 0x040000, 0, 0xcbf29ce484222325ull},
        {346194743203ull, 0x040000, 0, 0xcbf29ce484222325ull},
        {275365831424ull, 0x100000, 0, 0xcbf29ce484222325ull},
        {360629496511ull, 0x100000, 0, 0xcbf29ce484222325ull},
        {859615398933ull, 0x400000, 0, 0xcbf29ce484222325ull},
        {749527850765ull, 0x400000, 0, 0xcbf29ce484222325ull},
        {574806708798ull, 0x1000000, 100, 0xd40f7292286042f3ull},
        {1073240385318ull, 0x2000000, 0, 0xcbf29ce484222325ull},
        {447095642374ull, 0x4000000, 0, 0xcbf29ce484222325ull},
        {55307522961ull, 0xc000000, 0, 0xcbf29ce484222325ull},
        {905562290491ull, 0x10000000, 0, 0xcbf29ce484222325ull},
        {804515078800ull, 0x10000000, 0, 0xcbf29ce484222325ull},
        {368321268691ull, 0x1416610, 833, 0xd88025416f9889c5ull},
        {225845360348ull, 0x1a450190, 1048, 0x7f6b32b2491b8b96ull},
        {928937102106ull, 0x15555555, 1943, 0x731b5d8715cee422ull},
        {1003018005682ull, 0x1e566a95, 2100, 0x294607a7049d9c15ull},
        {1089087202244ull, 0xd044600, 615, 0x27816742adbc5319ull},
        {244409495335ull, 0x4042501, 790, 0xa376e52af4dab595ull},
        {880707290238ull, 0x15555555, 1943, 0xd2e41b590e607517ull},
        {259872023580ull, 0x1e566a95, 2100, 0xd83f7120b95208ecull},
        {460476313118ull, 0x18404255, 1729, 0xc966dbf9ce7fdfadull},
        {714655130086ull, 0x1a015a85, 1898, 0x6693e16c7ab363a6ull},
        {520417739911ull, 0x8, 388, 0x3f9ee9f1ece5e855ull},
        {520417739911ull, 0x40000008, 388, 0x4055f63935c78db0ull},
        {88124409ull, 0x20, 202, 0xbfda8482483db536ull},
        {733100295518ull, 0x404000a9, 1313, 0x822d12084e471eb2ull},
        {1099511627775ull, 0x18, 590, 0x6dd3adcad7ff270bull},
    };
    int good = 0, nv = (int)(sizeof v / sizeof *v), fine = 1;
    for (int i = 0; i < nv; i++) {
        rando_list l;
        if (build(w, v[i].seed, v[i].what, &l)) break;
        if (l.n == v[i].n && rando_digest(&l) == v[i].d) good++;
        else printf("seed %llu what %u: %d %016llx\n", (unsigned long long)v[i].seed, v[i].what, l.n, (unsigned long long)rando_digest(&l));
        fine &= sound(&l, &f);
        if (wrong(w, v[i].what, &l)) { printf("%s\n", wrong(w, v[i].what, &l)); fine = 0; }
        rando_list_free(&l);
    }
    printf("%d of %d vectors\n", good, nv);
    OK(good == nv, "lists as the reference");
    int missed = 0, tried = 0;
    g_x = 4711;
    for (int t = 0; t < 3000; t++) {  /* one value of a good list changed to another of the same list: the check must notice (not prices and stats: any fitting number is fine there) */
        rando_list l;
        const unsigned what = 1u << 2 * (int[]){0, 1, 2, 4, 11, 12, 7}[t % 7] | (t % 7 == 4);
        if (build(w, (uint64_t)(t / 50), what, &l) || !l.n) { rando_list_free(&l); continue; }
        rando_patch *p = &l.p[rnd((uint32_t)l.n)], *q = &l.p[rnd((uint32_t)l.n)];
        if (p->len == q->len && p->now != q->now) { p->now = q->now; tried++; if (!wrong(w, what, &l)) missed++; }
        rando_list_free(&l);
    }
    printf("%d tampered lists, %d not noticed\n", tried, missed);
    OK(tried > 1000 && !missed, "the check of the finished list notices a wrong value");
    OK(fine, "sorted, no overlap, old values as in the files");
    rando_free(w);
    w = rando_load(&f, &why);
    OK(!w && why && strstr(why, "does not know"), "whole but unknown data is refused");

    int loads = 0, none = 0;
    g_x = 99;
    for (int t = 0; t < 4000; t++) {  /* damaged files: refused, or a list without a crash (ASan build: tools/smoke/rando-pack.sh) */
        mf_t *d = &m.f[rnd(3) ? rnd((uint32_t)m.n) : 0], keep = *d;
        d->b = malloc(d->len + 1); memcpy(d->b, keep.b, d->len);
        if (rnd(3)) for (int k = 1 + (int)rnd(4); k--; ) d->b[rnd(rnd(3) ? (uint32_t)d->len : d->len < 80 ? (uint32_t)d->len : 80)] = (uint8_t)(rnd(3) ? rnd(256) : 255);
        else d->len = rnd((uint32_t)d->len);
        rando_world *q = load_any(&f);
        rando_list l;
        if (q) { loads++; if (build(q, (uint64_t)t, RANDO_ALL, &l)) none++; else { if (!sound(&l, &f)) none++; rando_list_free(&l); } }
        rando_free(q); free(d->b); *d = keep;
    }
    printf("4000 damaged: %d refused, %d still whole\n", 4000 - loads, loads);
    OK(!none && loads < 4000 && loads > 0, "damaged files");
    for (int i = 0; i < m.n; i++) free(m.f[i].b);
    return g_fail;
}
