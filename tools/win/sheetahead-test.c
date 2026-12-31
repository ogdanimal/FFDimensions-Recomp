/* Test of src/runtime/sheetahead.c. For every map of an archive: the map's data goes to sheetahead_map as the game's hook does it, then every sheet it names is asked for
 * in the game's order, and both pictures must be, byte for byte, what stb makes of the files directly. Now and then the asking is slow, leaves sheets out, or stops
 * half way, as the next map comes. Every third map's sheets come again as a battle's: loaded, called off, cut short by another battle, a stop or the next map.
 *   cc -O1 -Wall -Werror -o sheetahead-test tools/win/sheetahead-test.c -lm && ./sheetahead-test        an archive made up here, in <program>.d (tools/ci/host-checks.sh)
 *   ./sheetahead-test MAIN.OBB PIXELFOLDER [EVERY N-TH MAP]                                              the player's own files (never in CI)
 *   the same with -g -fsanitize=thread or address,undefined: no report */
#define _GNU_SOURCE
#define FFD_TESTHOOKS_H
#include <stdio.h>
#include <stdlib.h>
static const char *test_getenv(const char *n) { return getenv(n); }
#define STB_IMAGE_IMPLEMENTATION
#include "../../src/third_party/stb/stb_image.h"
#undef STB_IMAGE_IMPLEMENTATION
#define now_ms of_now_ms
#include "../../src/runtime/obbfile.c"
#undef now_ms
#define lock ak_lock
#define unlock ak_unlock
#define g_lock ak_g_lock
#define g_round ak_g_round
#define g_room ak_g_room  /* (one file here, two in the program) */
#include "../../src/runtime/artkeep.c"
#undef lock
#undef unlock
#undef g_lock
#undef g_round
#undef g_room
#define BATTLE_MS 20  /* (500 in the program) */
#include "../../src/runtime/sheetahead.c"
#undef OBB_KEY
#undef near  /* (windows.h takes both words; edgefill.c has names like that) */
#undef far
#include "../../src/runtime/edgefill.c"
#define OBB_KEY 0x14
#undef OBB_KEY
#define g_obb el_g_obb
#include "../../src/runtime/edgeload.c"
#undef g_obb
#include <stdarg.h>
static int g_fail, g_loud;
void rt_log(const char *f, ...) { if (!g_loud) return; va_list a; va_start(a, f); vfprintf(stderr, f, a); va_end(a); }
/* the archive as edgeload.c reads it, and no Dimensional Shuffle */
static const char *g_art;
int ov_apply_quiet(int64_t at, void *b, size_t n) { (void)at; (void)b; (void)n; return 0; }
int pixpack_paths(const char *file, int sc, int map, int slot, char (*p)[PIXPACK_PATH]) {  /* two tries: one that is never there, then the picture */
    (void)sc; (void)map; (void)slot;
    snprintf(p[0], sizeof p[0], "%s/none/%s.png", g_art, file);
    snprintf(p[1], sizeof p[1], "%s/%.*s.png", g_art, (int)strcspn(file, "."), file);
    return 2;
}
static uint8_t *whole(const char *p, size_t *n) { FILE *f = fopen(p, "rb"); if (!f) return NULL; fseek(f, 0, SEEK_END); *n = (size_t)ftell(f); rewind(f); uint8_t *b = malloc(*n); if (fread(b, 1, *n, f) != *n) abort(); fclose(f); return b; }
static int same(const uint8_t *a, int w, int h, const uint8_t *file, size_t n) {
    int fw, fh, k;
    uint8_t *b = stbi_load_from_memory(file, (int)n, &fw, &fh, &k, 4);
    const int ok = a && b && fw == w && fh == h && !memcmp(a, b, (size_t)w * h * 4);
    stbi_image_free(b);
    return ok;
}
static long n_sheets, n_own, n_kept, n_begun, n_cut;
static unsigned g_x = 1;
static void ask(list_t *l, void *obb, int s, int id, long maps) {  /* every sheet of the list, as the game would */
    char names[JOBS][32];
    const int n = l->n;
    for (int i = 0; i < n; i++) snprintf(names[i], sizeof names[i], "%s", l->job[i].name);  /* (the names do not change) */
    for (int i = 0; i < n; i++) {
        g_x = g_x * 1103515245u + 12345u;
        if (g_x >> 16 & 1 && maps % 7 == 0) usleep(g_x >> 16 & 2047);
        if ((g_x >> 16) % 23 == 0) continue;   /* not asked for */
        if ((g_x >> 16) % 97 == 0) break;      /* the next map comes */
        size_t bn, on = 0;
        sheetahead_want(names[i]);
        uint8_t *b = ffobb_read(obb, names[i], &bn);
        const size_t head = !memcmp(b, "ICP", 3) ? 12 : 4;
        int w = 0, hh = 0, t = 0;
        void *held = NULL;
        artkeep_key k;
        artkeep_key_bytes(&k, b + head, bn - head);
        const uint8_t *px = artkeep_take(&k, &w, &hh, &held);
        pthread_mutex_lock(&g_m);
        const int done = l->job[i].state == OURS || l->job[i].state == DONE;
        pthread_mutex_unlock(&g_m);
        if (done && !px) { printf("FAIL %d-%d %s: unpacked, but not to be found\n", s, id, names[i]); g_fail = 1; }
        if (px) n_kept++; else px = artkeep_png(&k, b + head, bn - head, &w, &hh, &held);
        if (!same(px, w, hh, b + head, bn - head)) { printf("FAIL %d-%d %s: the game's\n", s, id, names[i]); g_fail = 1; }
        artkeep_give_back(held);
        free(b);
        n_sheets++;
        char p[PIXPACK_TRIES][PIXPACK_PATH];
        const int np = pixpack_paths(names[i], s, id, 0, p);
        held = NULL;
        if (!sheetahead_ours(names[i], p[0], sizeof p[0], np, &t, &px, &w, &hh, &held)) continue;
        uint8_t *o = whole(p[1], &on);
        if (t != 1 || !o || !same(px, w, hh, o, on)) { printf("FAIL %d-%d %s: ours\n", s, id, names[i]); g_fail = 1; }
        free(o);
        artkeep_give_back(held);
        n_own++;
    }
}
static int held_now(void) { int n = 0; pthread_mutex_lock(&g_m); for (int i = 0; i < g_battle.n; i++) n += g_battle.job[i].held != NULL; pthread_mutex_unlock(&g_m); return n; }
static void battle(void *obb, int s, int id, long maps) {  /* the map's own sheets again, as a battle's, and what may come in between */
    sheetahead_sheet want[12];
    char kind[12][16];
    int n = 0;
    for (int i = 0; i < g_map.n && n < 12; i++) if (sscanf(g_map.job[i].name, "%15[a-z]%d_%d", kind[n], &want[n].a, &want[n].b) == 3) { want[n].kind = kind[n]; n++; }
    for (int i = 0; i < 4 || g_map.n; i++) { sheetahead_frame(); if (i > 3) usleep(500); }  /* the map's list goes */
    artkeep_forget();
    sheetahead_battle(s, id, want, n);
    if (!g_battle.n) { if (n) { printf("FAIL %d-%d: no list for the battle\n", s, id); g_fail = 1; } return; }
    n_begun++;
    for (int i = 0; i < 40; i++) { sheetahead_battle_comes(); sheetahead_frame(); if (i % 8 == 0) usleep(1000); }
    if (!g_battle.n) { printf("FAIL %d-%d: the list went while the battle was coming\n", s, id); g_fail = 1; }
    const double step = now_ms();
    for (int i = 0; i < 4 * BATTLE_FRAMES; i++) sheetahead_frame();  /* the step before the battle loads, on a very fast screen */
    if (!g_battle.n && now_ms() - step < BATTLE_MS / 2) { printf("FAIL %d-%d: the list went before the battle loaded\n", s, id); g_fail = 1; }
    switch (maps / 3 % 5) {
    case 0: case 1: ask(&g_battle, obb, s, id, 1); break;
    case 2: sheetahead_battle(s, id, want, n); n_cut++; break;  /* another one at once */
    case 3: sheetahead_stop(); n_cut++; if (g_battle.n || g_battle.busy) { printf("FAIL %d-%d: not stopped\n", s, id); g_fail = 1; } break;
    case 4: n_cut++; return;                                    /* the next map comes */
    }
    for (int i = 0; i < 2000 && g_battle.n; i++) { sheetahead_frame(); if (i > BATTLE_FRAMES) usleep(500); }
    if (g_battle.n || held_now()) { printf("FAIL %d-%d: the battle's list stays\n", s, id); g_fail = 1; }
}
static int all_maps(const char *path, const char *art, int every, int rounds) {
    void *obb = ffobb_open(path);
    g_art = art; g_loud = getenv("LOUD") != NULL;
    if (!obb) { printf("FAIL no archive\n"); return 1; }
    sheetahead_open(path);
    long maps = 0, seen = 0;
    for (int s = 0; s < 15 * rounds; s++) {
        char nm[40];
        size_t hn;
        snprintf(nm, sizeof nm, "mpkh%d.dat", s % 15);
        uint8_t *h = ffobb_read(obb, nm, &hn);
        if (!h) continue;
        const uint8_t *q = h + 8;
        for (int g = 0; g < h[7]; g++) {
            size_t pn, off = 0;
            snprintf(nm, sizeof nm, "mpk%d_%d.dat", s % 15, g);
            uint8_t *pack = ffobb_read(obb, nm, &pn);
            int c = q[0] << 8 | q[1];
            for (q += 2; c > 0; c--, q += 6) {
                const int id = q[0] << 8 | q[1];
                const size_t z = (size_t)q[2] << 24 | (size_t)q[3] << 16 | (size_t)q[4] << 8 | q[5];
                const uint8_t *blob = pack + off;
                off += z;
                if (seen++ % every) continue;
                if (maps % 2) artkeep_forget();  /* nothing from the maps before: what is there then comes from the threads */
                sheetahead_map(s, id, blob + 4);
                maps++;
                ask(&g_map, obb, s, id, maps);
                if (maps % 3 == 0) battle(obb, s, id, maps);
                if (maps % 5 == 0) for (int i = 0; i < 4; i++) sheetahead_frame();
                if (maps % 301 == 0) artkeep_forget();
            }
            free(pack);
        }
        free(h);
    }
    sheetahead_stop();
    ffobb_close(obb);
    const int bad = g_fail || !n_kept || !n_own || !n_begun || !n_cut;
    printf("%s %ld maps, %ld battles (%ld cut short), %ld sheets (%ld from the store), %ld of ours handed over by a thread\n", bad ? "FAIL" : "PASS", maps, n_begun, n_cut, n_sheets, n_kept, n_own);
    return bad;
}

/* ---- the made-up archive: one scenario, 40 maps with one to eighteen sheets, noise for pictures */
static uint32_t m_x = 7;
static uint32_t noise(void) { m_x = m_x * 1103515245u + 12345u; return m_x >> 16; }
typedef struct { uint8_t *b; size_t n; } buf_t;
static void put(buf_t *o, const void *p, size_t n) { o->b = realloc(o->b, o->n + n + 1); memcpy(o->b + o->n, p, n); o->n += n; }
static void be(buf_t *o, uint32_t v, int n) { for (int i = n - 1; i >= 0; i--) { uint8_t c = (uint8_t)(v >> 8 * i); put(o, &c, 1); } }
static void le(buf_t *o, uint32_t v) { for (int i = 0; i < 4; i++) { uint8_t c = (uint8_t)(v >> 8 * i); put(o, &c, 1); } }
static void png(buf_t *o, int w, int h) {  /* RGBA, stored: stb looks at no sum */
    put(o, "\x89PNG\r\n\x1a\n", 8);
    be(o, 13, 4); put(o, "IHDR", 4); be(o, (uint32_t)w, 4); be(o, (uint32_t)h, 4); put(o, "\x08\x06\0\0\0", 5); be(o, 0, 4);
    const size_t row = 1 + (size_t)w * 4;
    be(o, (uint32_t)(2 + (row + 5) * (size_t)h + 4), 4); put(o, "IDAT", 4); put(o, "\x78\x01", 2);
    for (int y = 0; y < h; y++) {
        const uint8_t head[5] = {y == h - 1, (uint8_t)row, (uint8_t)(row >> 8), (uint8_t)~row, (uint8_t)(~row >> 8)};
        put(o, head, 5); be(o, 0, 1);
        for (int x = 0; x < w; x++) be(o, noise() << 16 | noise(), 4);
    }
    be(o, 0, 4); be(o, 0, 4); be(o, 0, 4); put(o, "IEND", 4); be(o, 0, 4);
}
static buf_t f_data[64]; static char f_name[64][32]; static int f_n;
static void add_file(const char *name, buf_t b) { snprintf(f_name[f_n], sizeof f_name[0], "%s", name); f_data[f_n++] = b; }
static void write_file(const char *p, const uint8_t *b, size_t n) { FILE *f = fopen(p, "wb"); if (!f || fwrite(b, 1, n, f) != n || fclose(f) != 0) { printf("FAIL cannot write %s\n", p); exit(1); } }
static void sheet(const char *dir, const char *name, int inp) {  /* the game's file, and for two of three one of ours */
    buf_t b = {0}, p = {0};
    const int w = inp ? 48 : 64, h = 32 + (int)(noise() % 64), pow2 = h > 64 ? 128 : 64;
    if (inp) put(&b, "INP\0", 4);
    else { const uint8_t head[12] = {'I', 'C', 'P', 0, (uint8_t)w, 0, (uint8_t)h, 0, 64, 0, (uint8_t)pow2, 0}; put(&b, head, 12); }
    png(&b, w, h);
    char f[600];
    snprintf(f, sizeof f, "%s.dat", name);
    add_file(f, b);
    if (f_n % 3 == 0) return;
    png(&p, inp ? 64 : 64, inp && h <= 32 ? 32 : pow2);
    snprintf(f, sizeof f, "%s/%s.png", dir, name);
    write_file(f, p.b, p.n);
    free(p.b);
}
static void made(const char *dir, char *obb, size_t on) {
    static const char *const other[] = {"mc1_0", "mc2_0", "mc2_1", "feimg3_1", "feimg4_0"};
    char nm[40];
    for (int i = 0; i < 5; i++) sheet(dir, other[i], i == 4);
    for (int i = 0; i < 16; i++) { snprintf(nm, sizeof nm, "fldchr%d_%d", 5 + i / 2, i % 2); sheet(dir, nm, i == 6); }
    buf_t maps = {0}, list = {0};
    put(&list, "\0\0\2\0\2\2\4\1", 8);
    be(&list, 40, 2);
    for (int m = 0; m < 40; m++) {
        buf_t i = {0}, e = {0};
        be(&i, 0, 1); be(&i, 1, 1); be(&i, 0, 2); be(&i, 5, 2); be(&i, 4, 2); be(&i, 0, 2); be(&i, 0, 4); put(&i, "\0\0\0\0\0\0\0", 7);
        be(&i, 3, 1); put(&i, "\1\0\1\0\0\0\0" "\0\1\1\0\0\0\0" "\1\1\0\0\0\0\0", 21);
        for (int k = 0; k < 5 * 4 * 6; k++) be(&i, noise(), 1);
        be(&i, 0, 1); be(&i, 1, 2); be(&i, 2, 2); be(&i, 0, 1);
        be(&i, 1, 1); be(&i, 0, 1); be(&i, m % 3 ? 2 : 255, 1); be(&i, (uint32_t)m % 4, 1);  /* (palettes 2 and 3 have no file) */
        be(&i, m % 2, 1); be(&i, 3, 1); be(&i, 1, 1); be(&i, m % 5 == 0, 1); be(&i, 4, 1); be(&i, 0, 1); put(&i, "\0\0\0\0\0\0\0\0\0", 9);
        const int people = m % 17;
        be(&e, (uint32_t)people, 1);
        for (int k = 0; k < people; k++) {
            uint8_t ev[0x41] = {0};
            const int img = k % 7 == 6 ? -1 : 5 + (int)(noise() % 9);  /* (13 has no file) */
            ev[7] = k % 5 == 4; ev[0x2b] = (uint8_t)(img >> 8); ev[0x2c] = (uint8_t)img; ev[0x2d] = (uint8_t)(noise() % 3); ev[0x40] = (uint8_t)(k % 4);
            put(&e, ev, sizeof ev);
            for (int l = 0; l < k % 4; l++) { const int c = (int)(noise() % 30); be(&e, (uint32_t)c, 1); for (int q = 0; q < c; q++) be(&e, noise(), 1); }
        }
        be(&list, (uint32_t)m, 2); be(&list, (uint32_t)(4 + i.n + e.n), 4);
        be(&maps, (uint32_t)i.n, 4); put(&maps, i.b, i.n); put(&maps, e.b, e.n);
        free(i.b); free(e.b);
    }
    add_file("mpkh0.dat", list); add_file("mpk0_0.dat", maps);
    buf_t t = {0}, names = {0}, o = {0}, all = {0};
    put(&t, "FFDL", 4); le(&t, 16); le(&t, (uint32_t)(20 + 24 * f_n)); le(&t, 0); le(&t, (uint32_t)f_n);
    for (int i = 0; i < f_n; i++) {
        le(&t, (uint32_t)names.n); le(&t, (uint32_t)f_data[i].n); le(&t, 0); le(&t, 1); le(&t, (uint32_t)all.n); le(&t, 0);
        be(&names, (uint32_t)strlen(f_name[i]), 1); put(&names, f_name[i], strlen(f_name[i]));
        put(&all, f_data[i].b, f_data[i].n); free(f_data[i].b);
    }
    put(&t, names.b, names.n);
    put(&o, "FFDL", 4); le(&o, 0); le(&o, 2); le(&o, 24); le(&o, (uint32_t)(24 + t.n)); le(&o, (uint32_t)(24 + t.n + all.n)); put(&o, t.b, t.n); put(&o, all.b, all.n);
    for (size_t i = 4; i < o.n; i++) o.b[i] ^= 0x14;
    snprintf(obb, on, "%s/made.obb", dir);
    write_file(obb, o.b, o.n);
    free(t.b); free(names.b); free(all.b); free(o.b);
}
int main(int argc, char **argv) {
    if (argc > 2) return all_maps(argv[1], argv[2], argc > 3 ? atoi(argv[3]) : 1, 1);
    char dir[500], obb[600];
    snprintf(dir, sizeof dir, "%.480s.d", argv[0]);
    if (mkdir(dir, 0755) != 0) { printf("FAIL %s: a new folder is needed\n", dir); return 1; }
    setenv("FFD_TEST_SHEETAHEAD", "3", 1);  /* (also on a machine with one core) */
    made(dir, obb, sizeof obb);
    return all_maps(obb, dir, 1, 30);
}
