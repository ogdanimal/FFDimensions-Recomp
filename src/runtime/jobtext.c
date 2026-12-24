/* jobtext.h: the texts of the story's job gifts when the jobs come in another order. */
#include "jobtext.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void rt_log(const char *fmt, ...);  /* each engine defines it */
int langpack_active(void);
uint8_t *langpack_patch(const uint8_t *t, size_t limit, int per, int nlang, int lang, size_t *out_len);

enum { FIRST = 9, NJOB = 10, NLANG = 6 };
static const struct { uint8_t scn; uint16_t entry; } k_at[NJOB] = {{2, 40}, {3, 352}, {4, 523}, {5, 355}, {6, 397}, {7, 670}, {8, 674}, {9, 672}, {10, 1134}, {10, 1193}};  /* job 9 .. 18: msg<scn>.dat */
typedef struct { uint8_t *s; uint16_t n; } str_t;
static str_t g_text[NJOB][NLANG];
static uint8_t g_now[NJOB];  /* index of the job whose text stands there now */
static int g_on;

static int find(const uint8_t *b, size_t len, int entry, str_t o[NLANG]) {  /* u16 count; per entry and language two strings: u16 length, bytes, 0 */
    if (len < 2 || entry >= (b[0] << 8 | b[1])) return -1;
    size_t at = 2;
    for (int e = 0; e <= entry; e++)
        for (int k = 0; k < NLANG * 2; k++) {
            if (at + 3 > len) return -1;
            const size_t n = (size_t)b[at] << 8 | b[at + 1];
            if (n > len - at - 3) return -1;
            if (e == entry && !(k & 1)) {
                if (!n || !(o[k / 2].s = malloc(n))) return -1;
                memcpy(o[k / 2].s, b + at + 2, n);
                o[k / 2].n = (uint16_t)n;
            }
            at += n + 3;
        }
    return 0;
}
void jobtext_stop(void) {
    for (int j = 0; j < NJOB; j++) for (int l = 0; l < NLANG; l++) { free(g_text[j][l].s); g_text[j][l] = (str_t){0}; }
    g_on = 0;
}
int jobtext_start(const uint8_t now[19], uint8_t *(*read)(void *u, const char *name, size_t *len), void *u) {
    jobtext_stop();
    for (int j = 0; j < NJOB; j++) {
        char name[24];
        size_t len = 0;
        if (now[FIRST + j] < FIRST || now[FIRST + j] >= FIRST + NJOB) return -1;
        g_now[j] = (uint8_t)(now[FIRST + j] - FIRST);
        snprintf(name, sizeof name, "msg%d.dat", k_at[j].scn);
        uint8_t *b = read(u, name, &len);
        const int bad = !b || find(b, len, k_at[j].entry, g_text[j]);
        free(b);
        if (bad) { jobtext_stop(); rt_log("jobtext: the text for job %d is not in %s\n", FIRST + j, name); return -1; }
    }
    g_on = 1;
    return 0;
}

static const str_t *other(const uint8_t *s, size_t n, int lang) {  /* the text that stands there in this run, NULL = as it is */
    for (int j = 0; j < NJOB; j++)
        if (g_now[j] != j && g_text[j][lang].n == n && !memcmp(g_text[j][lang].s, s, n)) return &g_text[g_now[j]][lang];
    return NULL;
}
static uint8_t *swap_texts(const uint8_t *t, size_t limit, int per, int nlang, size_t *out_len) {
    if (!g_on || per != 2 || nlang != NLANG || limit < 2) return NULL;
    const long strings = (long)(t[0] << 8 | t[1]) * per * nlang;
    size_t r = 2, w = 2;
    int hits = 0;
    uint8_t *o = NULL;
    for (int pass = 0; pass < 2; pass++) {  /* measure, then write */
        if (pass) {
            if (!hits || !(o = malloc(w + 16))) return NULL;
            memcpy(o, t, 2);
        }
        r = w = 2;
        for (long i = 0; i < strings; i++) {
            if (r + 3 > limit) { free(o); return NULL; }
            const size_t n = (size_t)t[r] << 8 | t[r + 1];
            if (n > limit - r - 3) { free(o); return NULL; }
            const str_t *x = i % 2 ? NULL : other(t + r + 2, n, (int)(i / 2 % NLANG));
            if (pass && x) { o[w] = (uint8_t)(x->n >> 8); o[w + 1] = (uint8_t)x->n; memcpy(o + w + 2, x->s, x->n); o[w + 2 + x->n] = 0; }
            else if (pass) memcpy(o + w, t + r, n + 3);
            else hits += x != NULL;
            w += (x ? x->n : n) + 3;
            r += n + 3;
        }
    }
    *out_len = w;
    rt_log("jobtext: %d texts of job gifts changed\n", hits);
    return o;
}
int text_patch_on(void) { return g_on || langpack_active(); }
uint8_t *text_patch(const uint8_t *t, size_t limit, int per, int nlang, int lang, size_t *out_len) {
    size_t n = 0;
    uint8_t *a = swap_texts(t, limit, per, nlang, &n), *b = langpack_patch(a ? a : t, a ? n : limit, per, nlang, lang, out_len);
    if (b) { free(a); return b; }
    if (a) *out_len = n;
    return a;
}
