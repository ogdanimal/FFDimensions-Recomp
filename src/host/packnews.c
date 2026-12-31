/* see packnews.h */
#include "packnews.h"
#include "artsets.h"
#include "datadir.h"
#include "packkeep.h"
#include "packsrc.h"
#include "../runtime/runtime.h"
#include "../runtime/sha256.h"
#include "../runtime/testhooks.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>

static const struct { const char *id, *name, *version; } k_set[] = {PACK_NEWS_SETS};
static const struct { const char *name, *sha256; } k_pic[] = {PACK_NEWS_PICTURES};

static int older(const char *a, const char *b) {  /* 1.0.0 is older than 1.1.0 */
    int x[3] = {0}, y[3] = {0};
    if (sscanf(a, "%d.%d.%d", &x[0], &x[1], &x[2]) < 1) return 0;
    sscanf(b, "%d.%d.%d", &y[0], &y[1], &y[2]);
    for (int i = 0; i < 3; i++) if (x[i] != y[i]) return x[i] < y[i];
    return 0;
}
static int set_has(const char *id, const char *name, char *version, size_t n) {  /* 1 = that set with this name is there */
    char p[1500], d[1300], m[48] = "";
    snprintf(p, sizeof p, "%s/Set.txt", artset_dir(id, d, sizeof d));
    char *t = SDL_LoadFile(p, NULL);
    version[0] = 0;
    for (char *l = t, *nx; l && *l; l = nx) {
        nx = strpbrk(l, "\r\n");
        if (nx) *nx++ = 0;
        if (!strncmp(l, "name=", 5)) snprintf(m, sizeof m, "%s", l + 5);
        if (!strncmp(l, "version=", 8)) snprintf(version, n, "%s", l + 8);
    }
    SDL_free(t);
    return !strcmp(m, name);
}
static int first_pack(void) {  /* art without a Set.txt: all pictures of k_pic are ours */
    char p[1500], d[1300], hex[65];
    for (int i = 0; i < (int)SDL_arraysize(k_pic); i++) {
        size_t n = 0;
        snprintf(p, sizeof p, "%s/art/%s", artset_dir(PXSET_FIRST, d, sizeof d), k_pic[i].name);
        void *b = SDL_LoadFile(p, &n);
        if (!b) return 0;
        sha256_t s;
        sha256_init(&s); sha256_update(&s, b, n); sha256_hex(&s, hex);
        SDL_free(b);
        if (strcmp(hex, k_pic[i].sha256)) return 0;
    }
    return 1;
}
static int has_set_txt(void) {
    char p[1500], d[1300];
    snprintf(p, sizeof p, "%s/Set.txt", artset_dir(PXSET_FIRST, d, sizeof d));
    return SDL_GetPathInfo(p, NULL);
}
static const char *mark(char *p, size_t n) { snprintf(p, n, "%s/.pack-asked-%.12s", datadir_root(), pack_source()->sha256); return p; }
int packnews_older(void) {
    const pack_source_t *src = pack_source();
    char kept[65], v[24], p[1400];
    if (!src || !PACK_NEWS_TEXT[0] || (strcmp(src->sha256, PACK_NEWS_FOR) && !test_getenv("FFD_TEST_PACK_NEWS"))) return 0;
    /* the art in custom/ is ours; else it is the player's own, whatever else is still there (a kept download, the second set) */
    if (has_set_txt() ? !set_has(k_set[0].id, k_set[0].name, v, sizeof v) : !first_pack()) return 0;
    if (PACK_NEWS_FILE[0]) { snprintf(p, sizeof p, "%s/" PACK_NEWS_FILE, datadir_root()); if (!SDL_GetPathInfo(p, NULL)) return 1; }
    if (pk_kept(kept) && !strcmp(kept, src->sha256)) return 0;  /* it is this pack */
    for (int i = 0; i < (int)SDL_arraysize(k_set); i++) if (!set_has(k_set[i].id, k_set[i].name, v, sizeof v) || older(v, k_set[i].version)) return 1;
    return 0;
}
int packnews_due(void) {
    char p[1400];
    return pack_source() && !SDL_GetPathInfo(mark(p, sizeof p), NULL) && packnews_older();
}
void packnews_asked(void) {
    char p[1400];
    SDL_IOStream *f = SDL_IOFromFile(mark(p, sizeof p), "wb");
    if (f) SDL_CloseIO(f);
}
