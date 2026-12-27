/* Unit test of src/runtime/artkeep.c (tools/ci/host-checks.sh runs it on Linux), on pictures it makes itself
 *   cc -O1 -Wall -Werror -o artkeep-test tools/win/artkeep-test.c && ./artkeep-test [FOLDER] */
#define FFD_TESTHOOKS_H
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <unistd.h>
static const char *test_getenv(const char *n) { return !strcmp(n, "FFD_TEST_ARTKEEP_MB") ? "3" : NULL; }  /* 3 MB, so that the oldest have to go */
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../../src/third_party/stb/stb_image.h"
#undef STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../../src/third_party/stb/stb_image_write.h"
#pragma GCC diagnostic pop
#include "../../src/runtime/artkeep.c"
void rt_log(const char *f, ...) { (void)f; }
static int g_fail;
#define OK(c, name) do { if (c) printf("PASS %s\n", name); else { printf("FAIL %s\n", name); g_fail = 1; } } while (0)
enum { N = 24, W = 256, H = 128 };  /* 128 KB each unpacked: 24 of them are the 3 MB, and a little more */
typedef struct { uint8_t *d; size_t n; } buf_t;
static buf_t g_png[N];
static uint8_t *g_px[N];
static char g_file[700], g_other[700];
static void more(void *u, void *d, int n) { buf_t *b = u; b->d = realloc(b->d, b->n + (size_t)n); memcpy(b->d + b->n, d, (size_t)n); b->n += (size_t)n; }
static int same(int i, const uint8_t *p, int w, int h) { return p && w == W && h == H && !memcmp(p, g_px[i], W * H * 4); }
static const uint8_t *get(int i, int *w, int *h, void **ref) { artkeep_key k; artkeep_key_bytes(&k, g_png[i].d, g_png[i].n); return artkeep_png(&k, g_png[i].d, g_png[i].n, w, h, ref); }
static int there(int i) { artkeep_key k; int w, h; void *r; artkeep_key_bytes(&k, g_png[i].d, g_png[i].n); const int y = artkeep_take(&k, &w, &h, &r) != NULL; artkeep_give_back(r); return y; }
static uint8_t *copy(int i) { uint8_t *p = malloc(W * H * 4); memcpy(p, g_px[i], W * H * 4); return p; }
static void save(const char *p, int i, time_t t) { FILE *f = fopen(p, "wb"); if (!f || fwrite(g_png[i].d, 1, g_png[i].n, f) != g_png[i].n) exit(2); fclose(f); struct timeval tv[2] = {{t, 0}, {t, 0}}; utimes(p, tv); }
static void *work(void *a) {
    unsigned s = (unsigned)(size_t)a;
    for (int q = 0; q < 4000; q++) {
        s = s * 1103515245u + 12345u;
        const int i = (int)(s >> 16) % N;
        int w, h; void *r; artkeep_key k;
        if (q % 3 == 0) { const unsigned round = artkeep_round(); artkeep_key_bytes(&k, g_png[i].d, g_png[i].n); artkeep_put(&k, W, H, copy(i), round); }
        if (q % 211 == 0) artkeep_forget();
        const uint8_t *p = get(i, &w, &h, &r);
        if (!same(i, p, w, h)) return (void *)1;
        artkeep_give_back(r);
    }
    return NULL;
}
int main(int c, char **v) {
    char here[600];
    snprintf(here, sizeof here, "%s", v[0]);
    char *e = strrchr(here, '/');
    if (e) *e = 0; else snprintf(here, sizeof here, ".");
    snprintf(g_file, sizeof g_file, "%.500s/artkeep-a.png", c > 1 ? v[1] : here); snprintf(g_other, sizeof g_other, "%.500s/artkeep-b.png", c > 1 ? v[1] : here);
    for (int i = 0; i < N; i++) {
        g_px[i] = malloc(W * H * 4);
        for (int j = 0; j < W * H * 4; j++) g_px[i][j] = (uint8_t)((j * 7 + j / W * 13) ^ (i * 29));
        stbi_write_png_to_func(more, &g_png[i], W, H, 4, g_px[i], W * 4);
    }
    int w, h, all = 1; void *r, *r2; artkeep_key k, k2;
    const uint8_t *p = get(0, &w, &h, &r), *q = get(0, &w, &h, &r2);
    OK(same(0, p, w, h) && p == q, "unpacked once, then from memory");
    artkeep_give_back(r); artkeep_give_back(r2);
    for (int t = 0; t < 3; t++) for (int i = 0; i < N; i++) { p = get(i, &w, &h, &r); all &= same(i, p, w, h) && g_room <= limit_bytes(); artkeep_give_back(r); }
    OK(all, "all pictures right, never over the limit");
    OK(there(N - 1) && !there(0), "the oldest goes first");
    p = get(5, &w, &h, &r);
    artkeep_forget();
    OK(!g_first && !g_last && !g_room && same(5, p, w, h), "forgotten: empty, and one that is handed out stays good until it is given back");
    artkeep_give_back(r);
    unsigned round = artkeep_round();
    artkeep_key_bytes(&k, g_png[1].d, g_png[1].n);
    artkeep_forget();
    artkeep_put(&k, W, H, copy(1), round);
    OK(!there(1), "a put that began before a forget does not land after it");
    round = artkeep_round();
    artkeep_put(&k, W, H, copy(1), round); artkeep_put(&k, W, H, copy(1), round);
    OK(there(1) && g_first == g_last, "put twice: there once");
    artkeep_put(&k2, 1024, 1024, calloc(1024 * 1024, 4), (artkeep_key_bytes(&k2, g_png[2].d, g_png[2].n), artkeep_round()));
    OK(!there(2) && there(1), "one that is larger than half of the room is not kept");
    buf_t b = {malloc(g_png[3].n), g_png[3].n}; memcpy(b.d, g_png[3].d, b.n); b.d[b.n - 9] ^= 1;
    get(3, &w, &h, &r); artkeep_give_back(r); artkeep_key_bytes(&k, b.d, b.n);
    OK(!artkeep_take(&k, &w, &h, &r) && !r, "one byte differs: another picture");
    OK(!artkeep_png(&k, b.d, 20, &w, &h, &r) && !r, "one that cannot be read");
    artkeep_forget();
    save(g_file, 4, 1700000000); save(g_other, 5, 1700000000);
    OK(artkeep_key_file(&k, g_file) && artkeep_key_file(&k2, g_other), "a file's key");
    p = artkeep_png(&k, g_png[4].d, g_png[4].n, &w, &h, &r); artkeep_give_back(r);
    OK(artkeep_take(&k, &w, &h, &r) == p, "found by path, size and time"); artkeep_give_back(r);
    OK(!artkeep_take(&k2, &w, &h, &r), "the same name elsewhere is another file");
    save(g_file, 4, 1700000001);
    OK(artkeep_key_file(&k, g_file) && !artkeep_take(&k, &w, &h, &r), "changed since: not the old one");
    remove(g_file); remove(g_other);
    OK(!artkeep_key_file(&k, g_file) && !artkeep_key_file(&k, "/"), "no file, or a folder");
    pthread_t t[4]; void *x; all = 1;
    for (size_t i = 0; i < 4; i++) pthread_create(&t[i], NULL, work, (void *)(i + 1));
    for (int i = 0; i < 4; i++) { pthread_join(t[i], &x); all &= !x; }
    OK(all && g_room <= limit_bytes(), "four threads");
    artkeep_forget();
    for (int i = 0; i < N; i++) { free(g_png[i].d); free(g_px[i]); }
    free(b.d);
    return g_fail;
}
