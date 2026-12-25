/* See runfile.h. */
#include "runfile.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void run_text_line(char *line, datadir_run_t *r) {
    line[strcspn(line, "\r\n")] = 0;
    char *v = strchr(line, '=');
    if (!v) return;
    *v++ = 0;
    if (!strcmp(line, "code")) snprintf(r->code, sizeof r->code, "%s", v);
    else if (!strcmp(line, "created")) snprintf(r->created, sizeof r->created, "%s", v);
    else if (!strcmp(line, "imported")) snprintf(r->imported, sizeof r->imported, "%s", v);
    else if (!strcmp(line, "final")) r->final = *v == '1';
    else if (!strcmp(line, "saves_used") || !strcmp(line, "quick_used") || !strcmp(line, "quick_made")) sl_line(line, v, &r->used);
    else if (!strcmp(line, "shuffle")) { if (strlen(v) == 16 && strspn(v, "0123456789abcdef") == 16) r->shuffle = strtoull(v, NULL, 16); }
    else if (rc_line(line, v, &r->count)) {}
    else if (!strcmp(line, "five")) {
        r->five = 0;
        for (char *q = v; *q; q += *q == ',') { long j = strtol(q, &q, 10); if (j < 2 || j > 18 || (*q && *q != ',')) { r->five = 0; break; } r->five |= 1u << j; }
    }
}
int run_text(const datadir_run_t *r, char *t, size_t n) {
    char five[64] = "", shuffle[32] = "", imported[48] = "", used[160], count[256];
    rc_text(&r->count, count, sizeof count);
    sl_text(&r->used, used, sizeof used);
    if (r->shuffle) snprintf(shuffle, sizeof shuffle, "shuffle=%016llx\n", (unsigned long long)r->shuffle);
    if (r->imported[0]) snprintf(imported, sizeof imported, "imported=%s\n", r->imported);
    for (int j = 2; j <= 18; j++) if (r->five >> j & 1) snprintf(five + strlen(five), sizeof five - strlen(five), "%s%d", five[0] ? "," : "five=", j);
    return snprintf(t, n, "code=%s\ncreated=%s\n%s%s%s%s%s%s%s", r->code, r->created, imported, r->final ? "final=1\n" : "", five, five[0] ? "\n" : "", used, shuffle, count);
}
static unsigned long long sum(const unsigned char *b, size_t n) {
    unsigned long long h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 0x100000001b3ull;
    return h;
}
#define MAGIC "FFD-RUN "
#define SUM_AT 10  /* "FFD-RUN 1\n" */
#define SUM_END (SUM_AT + 4 + 16 + 1)
static size_t pack(const unsigned char *b, size_t n, unsigned char *out) {  /* runfile.h, "packed" */
    size_t o = 0;
    for (size_t i = 0; i < n;) {
        size_t z = i, e;
        while (z < n && !b[z] && z - i < 65535) z++;
        for (e = z; e < n && e - z < 65535; e++) {  /* up to the next five zeros, or the end */
            size_t k = e;
            while (k < n && k < e + 5 && !b[k]) k++;
            if (k == e + 5) break;
        }
        const size_t a = z - i, l = e - z;
        out[o++] = (unsigned char)(a >> 8); out[o++] = (unsigned char)a; out[o++] = (unsigned char)(l >> 8); out[o++] = (unsigned char)l;
        memcpy(out + o, b + z, l);
        o += l;
        i = e;
    }
    return o;
}
static int unpack(const unsigned char *b, size_t n, unsigned char *out, size_t want) {  /* 1 = exactly want bytes, and nothing left over */
    size_t i = 0, o = 0;
    while (i < n) {
        if (n - i < 4) return 0;
        const size_t a = (size_t)b[i] << 8 | b[i + 1], l = (size_t)b[i + 2] << 8 | b[i + 3];
        i += 4;
        if (!(a + l) || a + l > want - o || l > n - i) return 0;
        memset(out + o, 0, a);
        memcpy(out + o + a, b + i, l);
        o += a + l;
        i += l;
    }
    return o == want;
}
static unsigned char g_two[RUNFILE_SAVE + RUNFILE_PLACE];
size_t runfile_pack(const datadir_run_t *r, const char *game, const unsigned char *save, int limited, const unsigned char *place, unsigned char *out) {
    char pl[24] = "";
    if (!limited) place = NULL;
    if (limited) snprintf(pl, sizeof pl, "place=%d\n", place ? RUNFILE_PLACE : 0);
    char t[RUN_TEXT], h[RUNFILE_HEAD];
    datadir_run_t c = *r;
    c.imported[0] = 0;  /* (that is about the computer it came to) */
    run_text(&c, t, sizeof t);
    int n = snprintf(h, sizeof h, "game=%s\n%ssave=%d\n%s\n", game, t, save ? RUNFILE_SAVE : 0, pl);
    if (n <= 0 || (size_t)n + SUM_END > RUNFILE_HEAD) return 0;
    memcpy(out + SUM_END, h, (size_t)n);
    size_t all = SUM_END + (size_t)n;
    if (save && !limited) { memcpy(out + all, save, RUNFILE_SAVE); all += RUNFILE_SAVE; }
    else if (limited) {
        size_t k = 0;
        if (save) { memcpy(g_two, save, RUNFILE_SAVE); k = RUNFILE_SAVE; }
        if (place) { memcpy(g_two + k, place, RUNFILE_PLACE); k += RUNFILE_PLACE; }
        all += pack(g_two, k, out + all);
    }
    char top[SUM_END + 1];
    snprintf(top, sizeof top, MAGIC "%d\nsum=%016llx\n", limited ? 2 : 1, sum(out + SUM_END, all - SUM_END));
    memcpy(out, top, SUM_END);
    return all;
}
int runfile_parse(const unsigned char *b, size_t n, datadir_run_t *r, const unsigned char **save, int *limited, const unsigned char **place) {
    memset(r, 0, sizeof *r);
    *save = *place = NULL;
    *limited = 0;
    const size_t m = sizeof MAGIC - 1;
    if (n < m + 2 || memcmp(b, MAGIC, m)) return RUNFILE_NO_RUN;
    if (b[m] < '1' || b[m] > '9') return RUNFILE_DAMAGED;
    const int two = *limited = b[m] == '2' && b[m + 1] == '\n';
    if ((b[m] != '1' && !two) || b[m + 1] != '\n') return b[m + 1] == '\n' || (b[m + 1] >= '0' && b[m + 1] <= '9') ? RUNFILE_NEWER : RUNFILE_DAMAGED;
    char want[SUM_END + 1];
    if (n <= SUM_END || n > RUNFILE_MAX) return RUNFILE_DAMAGED;
    snprintf(want, sizeof want, MAGIC "%d\nsum=%016llx\n", 1 + two, sum(b + SUM_END, n - SUM_END));
    if (memcmp(b, want, SUM_END)) return RUNFILE_DAMAGED;
    size_t at = SUM_END;
    long size = -1, spot = -1;
    for (;;) {  /* line by line, never past the header's size */
        char line[128];
        size_t L = 0;
        while (at + L < n && at + L < RUNFILE_HEAD && b[at + L] != '\n') L++;
        if (at + L >= n || at + L >= RUNFILE_HEAD || L >= sizeof line) return RUNFILE_DAMAGED;
        memcpy(line, b + at, L);
        line[L] = 0;
        if (strlen(line) != L) return RUNFILE_DAMAGED;
        at += L + 1;
        if (!L) break;
        if (!strncmp(line, "save=", 5)) { if (size >= 0) return RUNFILE_DAMAGED; size = !strcmp(line + 5, "0") ? 0 : !strcmp(line + 5, "260000") ? RUNFILE_SAVE : -2; if (size < 0) return RUNFILE_DAMAGED; }
        else if (!strncmp(line, "place=", 6)) { if (!two || spot >= 0) return RUNFILE_DAMAGED; spot = !strcmp(line + 6, "0") ? 0 : !strcmp(line + 6, "23197") ? RUNFILE_PLACE : -2; if (spot < 0) return RUNFILE_DAMAGED; }
        else run_text_line(line, r);
    }
    if (size < 0 || !r->code[0]) return RUNFILE_DAMAGED;
    if (!rc_stamp_ok(r->created)) r->created[0] = 0;
    r->imported[0] = 0;
    if (two) {
        if (spot < 0 || !unpack(b + at, n - at, g_two, (size_t)size + (size_t)spot)) return RUNFILE_DAMAGED;
        if (size) *save = g_two;
        if (spot) *place = g_two + size;
        return RUNFILE_OK;
    }
    if (n - at != (size_t)size) return RUNFILE_DAMAGED;
    if (size) *save = b + at;
    return RUNFILE_OK;
}
void runfile_name(const datadir_run_t *r, const char *mode, const char *date, char *out, size_t n) {
    char g[8] = "", d[16] = "";
    const char *c = strchr(r->code, '-');
    if (c) for (size_t i = 0; i < 4 && ((c[1 + i] >= 'A' && c[1 + i] <= 'Z') || (c[1 + i] >= '0' && c[1 + i] <= '9')); i++) { g[i] = c[1 + i]; g[i + 1] = 0; }
    snprintf(d, sizeof d, "%.10s", date);
    snprintf(out, n, "FFD-run-%s-%s-%s.ffdrun", mode, g[0] ? g : "code", d);
}
