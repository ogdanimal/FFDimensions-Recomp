/* overlay.h: Dimensional Shuffle's changes laid over the reads of main.obb. */
#include "overlay.h"
#include "jobtext.h"
#include "edgeload.h"
#include "rando.h"
#include "saves.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void rt_log(const char *fmt, ...);  /* each engine defines it */

#define OBB_KEY 0x14
typedef struct { int64_t at; uint8_t was[4], now[4], len; } change_t;  /* at: in the obb; the bytes as they are in the file (scrambled) */
static change_t *g_ch;
static int g_nch;
static uint64_t g_digest, g_expect;

static uint8_t *read_file(void *u, const char *name, size_t *len) { return ffobb_read(u, name, len); }
static int by_place(const void *a, const void *b) {
    const change_t *p = a, *q = b;
    return p->at < q->at ? -1 : p->at > q->at;
}
static int make(const char *obb, const fj_settings_t *s, change_t **out, int *n, uint64_t *digest, const char **why) {
    fj_settings_t t;
    *why = NULL; *out = NULL; *n = 0; *digest = 0;
    if (!s) return 0;
    fj_shuffle(s, &t);
    if (!fj_shuffles(&t)) return 0;
    void *h = ffobb_open(obb);
    rando_files f = {read_file, h};
    rando_world *w = NULL;
    rando_list l = {0};
    int rc = -1;
    if (!h) { *why = "The game data cannot be read. Import the game again."; return -1; }
    if (!(w = rando_load(&f, why))) goto end;
    if (rando_build(w, &t, &l)) { *why = "There is not enough memory for this run."; goto end; }
    if (rando_wrong(w, &t, &l)) {
        rt_log("shuffle: %s\n", rando_wrong(w, &t, &l));
        *why = "This code makes a run that could not be finished. Please take a new code.";
        goto end;
    }
    if (!(*out = calloc((size_t)l.n + 1, sizeof **out))) { *why = "There is not enough memory for this run."; goto end; }
    const char *name = NULL;
    int64_t base = 0;
    size_t size = 0;
    for (int i = 0; i < l.n; i++) {
        const rando_patch *p = &l.p[i];
        if (p->file != name && ffobb_find(h, name = p->file, &base, &size)) break;
        if ((size_t)p->off + p->len > size) break;
        change_t *c = &(*out)[(*n)++];
        c->at = base + p->off; c->len = p->len;
        for (int k = 0; k < p->len; k++) {
            c->was[k] = (uint8_t)(p->was >> 8 * (p->len - 1 - k)) ^ OBB_KEY;
            c->now[k] = (uint8_t)(p->now >> 8 * (p->len - 1 - k)) ^ OBB_KEY;
        }
    }
    if (*n != l.n) { *why = "The game data cannot be read. Import the game again."; goto end; }
    qsort(*out, (size_t)*n, sizeof **out, by_place);
    *digest = rando_digest(&l);
    rc = 0;
end:
    if (rc) { free(*out); *out = NULL; *n = 0; }
    rando_list_free(&l);
    rando_free(w);
    ffobb_close(h);
    return rc;
}
static const char k_other[] = "This run was started with another version of the program or other game files. Play it with that version, or start a new run with the same code.";
int ov_check(const char *obb, const fj_settings_t *s, uint64_t expect, const char **why) {
    change_t *c;
    int n;
    uint64_t d;
    int rc = make(obb, s, &c, &n, &d, why);
    free(c);
    if (!rc && expect && expect != d) { *why = k_other; return -1; }
    return rc;
}
int ov_start(const char *obb, const fj_settings_t *s, uint64_t expect, const char **why) {
    free(g_ch); g_ch = NULL; g_nch = 0; g_digest = 0;
    int rc = make(obb, s, &g_ch, &g_nch, &g_digest, why);
    if (!rc && expect && expect != g_digest) {
        free(g_ch); g_ch = NULL; g_nch = 0; g_digest = 0;
        *why = k_other;
        return -1;
    }
    if (!rc && s) {  /* the story's texts name the jobs it gives */
        fj_settings_t t;
        uint8_t now[19];
        fj_shuffle(s, &t);
        void *h = t.order ? ffobb_open(obb) : NULL;
        if (h) { rando_order(t.seed, now); jobtext_start(now, read_file, h); ffobb_close(h); } else jobtext_stop();
    }
    if (!rc && g_nch) rt_log("shuffle: %d changes, digest %016llx\n", g_nch, (unsigned long long)g_digest);
    return rc;
}
uint64_t ov_digest(void) { return g_digest; }
void ov_expect(uint64_t digest) { g_expect = digest; }
void ov_boot(const char *obb) {
    const char *why;
    if (ov_start(obb, fj_lock_settings(), g_expect, &why)) rt_error_exit("Dimensional Rifts", "%s\n\nYour saves are not affected.", why);
}

static int lay(int64_t at, void *buf, size_t n, int *laid) {
    int lo = 0, hi = g_nch;  /* the first change that ends after `at` (they don't overlap) */
    while (lo < hi) {
        int m = (lo + hi) / 2;
        if (g_ch[m].at + g_ch[m].len > at) hi = m; else lo = m + 1;
    }
    const int first = lo;
    for (; lo < g_nch && g_ch[lo].at < at + (int64_t)n; lo++) {
        const change_t *c = &g_ch[lo];
        for (int k = 0; k < c->len; k++) {
            const int64_t i = c->at + k - at;
            if (i < 0 || i >= (int64_t)n) continue;
            uint8_t *b = (uint8_t *)buf + i;
            if (*b != c->was[k]) return -1;
            *b = c->now[k];
        }
    }
    *laid = lo - first;
    return 0;
}
int ov_apply_quiet(int64_t at, void *buf, size_t n) { int k; return lay(at, buf, n, &k); }
void ov_apply(int64_t at, void *buf, size_t n) {
    int k = 0;
    if (lay(at, buf, n, &k)) rt_error_exit("Dimensional Rifts", "The game's files have changed while the game was running. Please close the game and import them again.\n\nYour saves are not affected.");
    if (k > 0) rt_log("shuffle: %d changes laid over a read of %zu bytes\n", k, n);
}
