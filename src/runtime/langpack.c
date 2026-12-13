/* Language packs (v0.1.2, GitHub issue #3): Spanish by joseas, src/runtime/lang_es.c (tools/lang/mkpack.py).
 *
 * The game's text tables hold six languages (docs/decomp/DATAFILES.md 3.e); Spanish is not one of them. Its getLanguage code 5 makes the
 * game show English with the font language unset (docs/decomp/TEXT.md), so the host starts the engine in English (code 1: English line
 * breaking and font) and switches this pack on. Each table the game loads (GameClass::LoadMessageData_UTF8: 1.2.0 0x3dd804 through the
 * generator's HOST_REPLACE, saves_rt.c; 1.1.3 0xbfbac, a g32 hook in enhance113.c) is copied with its English strings replaced, and the
 * loader reads the copy (it copies every string out before it returns: MyLocalStringArray::create).
 *
 * A pack line: "<crc32 of the original English string, hex> <entry> <slot> <text>" (\\ \n \t \r escaped). A string is replaced when the
 * table's English string at that entry and slot has that CRC; else, when its CRC belongs to one translation only, by its CRC alone (1.1.3
 * moved some entries); else it stays English. A line starting "=" is exact-only (1.1.3's shorter place names). The pack carries no game
 * text, only the translation. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void rt_log(const char *fmt, ...);  /* each engine defines it */

extern const char k_lang_es[];
extern const size_t k_lang_es_len;

typedef struct { uint32_t crc; int32_t entry, slot; const char *s; uint16_t n; uint8_t exact_only; } lp_rec_t;
static lp_rec_t *g_rec;
static int g_nrec, g_on, g_parsed;
static int32_t *g_exact, *g_bycrc;  /* open-addressed indexes into g_rec (-1 empty); g_bycrc: -3 - k = several translations (k = the first) */
static uint32_t g_mask;

void langpack_set(int on) { g_on = on; }
int langpack_active(void) { return g_on; }

static uint32_t crc32_of(const uint8_t *p, size_t n) {
    static uint32_t t[256];
    if (!t[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
    uint32_t c = 0xffffffffu;
    while (n--) c = t[(c ^ *p++) & 0xff] ^ (c >> 8);
    return c ^ 0xffffffffu;
}

static uint32_t h_exact(uint32_t crc, int32_t e, int32_t s) { return (crc ^ ((uint32_t)e * 0x9e3779b1u) ^ ((uint32_t)s * 0x85ebca6bu)) & g_mask; }

static void parse(void) {
    g_parsed = 1;
    const char *p = k_lang_es, *end = k_lang_es + k_lang_es_len;
    int lines = 0;
    for (const char *q = p; q < end; q++) lines += *q == '\n';
    g_rec = calloc((size_t)lines + 1, sizeof *g_rec);
    char *text = malloc(k_lang_es_len + 1);  /* the unescaped strings, kept for the session */
    if (!g_rec || !text) return;
    char *w = text;
    while (p < end) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        if (!nl) nl = end;
        /* "<crc hex> <entry> <slot> <text>", one space before the text (its own leading spaces are kept); "=" first: exact only (1.1.3
         * place names, tools/lang/mkpack.py --v113). strtoul / strtol stop at the field's end (Fable N3: sscanf measured the whole pack
         * on every line, a 0.3-1 s stall on bionic / UCRT / macOS) */
        int eo = *p == '=';
        const char *f = p + eo, *t = NULL;
        char *x;
        unsigned long crc = 0;
        long e = 0, s = 0;
        if (*p != '#' && f < nl && *f != ' ' && *f != '-') {
            crc = strtoul(f, &x, 16);
            if (x > f && x - f <= 8 && x < nl && *x == ' ') {
                f = x + 1;
                e = strtol(f, &x, 10);
                if (x > f && x < nl && *x == ' ') {
                    f = x + 1;
                    s = strtol(f, &x, 10);
                    if (x > f && x <= nl && (x == nl || *x == ' ')) t = x < nl ? x + 1 : nl;
                }
            }
        }
        if (t) {
            lp_rec_t *r = &g_rec[g_nrec++];
            r->crc = (uint32_t)crc; r->entry = (int32_t)e; r->slot = (int32_t)s; r->s = w; r->exact_only = (uint8_t)eo;
            for (const char *q = t; q < nl; q++) {
                char c = *q;
                if (c == '\\' && q + 1 < nl) { c = *++q; c = c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c; }
                *w++ = c;
            }
            size_t n = (size_t)(w - r->s);
            r->n = (uint16_t)(n > 0xfff0 ? 0xfff0 : n);
            *w++ = 0;
        }
        p = nl + 1;
    }
    uint32_t cap = 1;
    while (cap < (uint32_t)g_nrec * 2 + 2) cap <<= 1;
    g_mask = cap - 1;
    g_exact = malloc(cap * sizeof *g_exact);
    g_bycrc = malloc(cap * sizeof *g_bycrc);
    if (!g_exact || !g_bycrc) { g_nrec = 0; return; }
    memset(g_exact, 0xff, cap * sizeof *g_exact);
    memset(g_bycrc, 0xff, cap * sizeof *g_bycrc);
    int amb = 0;
    for (int i = 0; i < g_nrec; i++) {
        lp_rec_t *r = &g_rec[i];
        uint32_t h = h_exact(r->crc, r->entry, r->slot);
        while (g_exact[h] >= 0) h = (h + 1) & g_mask;
        g_exact[h] = i;
        if (r->exact_only) continue;
        for (h = r->crc & g_mask; ; h = (h + 1) & g_mask) {
            int32_t k = g_bycrc[h];
            if (k == -1) { g_bycrc[h] = i; break; }
            int32_t f = k >= 0 ? k : -k - 3;  /* -3 - first index = ambiguous */
            if (g_rec[f].crc != r->crc) continue;
            if (k >= 0 && (g_rec[k].n != r->n || memcmp(g_rec[k].s, r->s, r->n))) { g_bycrc[h] = -3 - k; amb++; }
            break;
        }
    }
    rt_log("langpack: es, %d strings (%d English strings with more than one translation)\n", g_nrec, amb);
}

static const lp_rec_t *find(uint32_t crc, int32_t entry, int32_t slot, int *by_crc) {
    for (uint32_t h = h_exact(crc, entry, slot); g_exact[h] >= 0; h = (h + 1) & g_mask) {
        const lp_rec_t *r = &g_rec[g_exact[h]];
        if (r->crc == crc && r->entry == entry && r->slot == slot) return r;
    }
    for (uint32_t h = crc & g_mask; g_bycrc[h] != -1; h = (h + 1) & g_mask) {
        int32_t k = g_bycrc[h], f = k >= 0 ? k : -k - 3;
        if (g_rec[f].crc != crc) continue;
        if (k < 0) return NULL;
        *by_crc = 1;
        return &g_rec[k];
    }
    return NULL;
}

/* A copy of the table at t (u16 BE count; per entry, nlang x per strings of u16 BE length, bytes, NUL) with column lang's strings
 * replaced, malloc'd; NULL when the pack is off, the table is malformed or nothing changes. limit: the bytes readable at t. */
uint8_t *langpack_patch(const uint8_t *t, size_t limit, int per, int nlang, int lang, size_t *out_len) {
    if (!g_on || lang != 1 || per < 1 || per > 8 || nlang < 1 || nlang > 16 || limit < 2) return NULL;
    if (!g_parsed) parse();
    if (!g_nrec) return NULL;
    int count = (t[0] << 8) | t[1];
    size_t off = 2, grow = 0;
    int hits = 0, by_text = 0;
    for (int pass = 0; pass < 2; pass++) {  /* pass 0: measure and validate; pass 1: write */
        uint8_t *o = NULL;
        size_t w = 2;
        if (pass) {
            if (!hits) return NULL;
            o = malloc(off + grow + 16);
            if (!o) return NULL;
            o[0] = t[0]; o[1] = t[1];
        }
        size_t r = 2;
        for (int e = 0; e < count; e++)
            for (int l = 0; l < nlang; l++)
                for (int s = 0; s < per; s++) {
                    if (r + 2 > limit) { free(o); return NULL; }
                    size_t n = ((size_t)t[r] << 8) | t[r + 1];
                    if (r + 2 + n + 1 > limit) { free(o); return NULL; }
                    const lp_rec_t *rep = NULL;
                    int bt = 0;
                    if (l == lang) rep = find(crc32_of(t + r + 2, n), e, s, &bt);
                    if (!pass) {
                        if (rep) { hits++; by_text += bt; grow += rep->n > n ? rep->n - n : 0; }
                    } else if (rep) {
                        o[w] = (uint8_t)(rep->n >> 8); o[w + 1] = (uint8_t)rep->n;
                        memcpy(o + w + 2, rep->s, rep->n);
                        o[w + 2 + rep->n] = 0;
                        w += (size_t)rep->n + 3;
                    } else {
                        memcpy(o + w, t + r, n + 3);
                        w += n + 3;
                    }
                    r += n + 3;
                }
        if (!pass) off = r;
        else {
            *out_len = w;
            rt_log("langpack: table of %d entries (%d x %d): %d strings in Spanish (%d by text alone)\n", count, nlang, per, hits, by_text);
            return o;
        }
    }
    return NULL;
}
