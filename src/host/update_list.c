/* see update_list.h; test: tools/ci/update-list-test.c */
#include "update_list.h"
#include <stdio.h>
#include <string.h>

/* ---- JSON, only as far as needed: every value is read by the rules (RFC 8259), three names are kept ---- */
enum { DEEP = 24, NAME = 120 };
typedef struct { const char *p, *end; int bad; } js_t;
typedef struct { char name[NAME]; long long size; } asset_t;
typedef struct { char s[NAME]; int odd; } text_t;  /* odd: longer, or with an escape or a byte that none of our names has */
static int no(js_t *j) { j->bad = 1; return 0; }
static int peek(js_t *j) {
    while (j->p < j->end && (*j->p == ' ' || *j->p == '\t' || *j->p == '\n' || *j->p == '\r')) j->p++;
    return j->p < j->end ? (unsigned char)*j->p : -1;
}
static int take(js_t *j, int c) { if (j->bad || peek(j) != c) return 0; j->p++; return 1; }
static int text(js_t *j, text_t *t) {
    size_t n = 0;
    t->odd = 0; t->s[0] = 0;
    if (!take(j, '"')) return no(j);
    for (;;) {
        if (j->p >= j->end) return no(j);
        const unsigned char c = (unsigned char)*j->p++;
        if (c == '"') break;
        if (c < 0x20) return no(j);
        if (c == '\\') {
            if (j->p >= j->end) return no(j);
            const char e = *j->p++;
            if (e == 'u') { for (int i = 0; i < 4; i++) { if (j->p >= j->end || !*j->p || !strchr("0123456789abcdefABCDEF", *j->p)) return no(j); j->p++; } }
            else if (!e || !strchr("\"\\/bfnrt", e)) return no(j);
            t->odd = 1;
            continue;
        }
        if (c >= 0x7f || n + 1 >= NAME) { t->odd = 1; continue; }
        t->s[n++] = (char)c; t->s[n] = 0;
    }
    if (t->odd) t->s[0] = 0;
    return 1;
}
static int digits(js_t *j) { const char *a = j->p; while (j->p < j->end && *j->p >= '0' && *j->p <= '9') j->p++; return j->p > a; }
static int word(js_t *j, const char *w) { const size_t n = strlen(w); if ((size_t)(j->end - j->p) < n || memcmp(j->p, w, n)) return 0; j->p += n; return 1; }
static int number(js_t *j) {
    if (j->p < j->end && *j->p == '-') j->p++;
    if (j->p < j->end && *j->p == '0') j->p++; else if (!digits(j)) return no(j);
    if (j->p < j->end && *j->p == '.') { j->p++; if (!digits(j)) return no(j); }
    if (j->p < j->end && (*j->p == 'e' || *j->p == 'E')) { j->p++; if (j->p < j->end && (*j->p == '+' || *j->p == '-')) j->p++; if (!digits(j)) return no(j); }
    return 1;
}
static int skip(js_t *j, int deep) {  /* one value, whatever it is */
    const int c = peek(j);
    text_t t;
    if (j->bad || deep > DEEP) return no(j);
    if (c == '"') return text(j, &t);
    if (c == '{' || c == '[') {
        const int close = c == '{' ? '}' : ']';
        j->p++;
        if (take(j, close)) return 1;
        do { if (c == '{' && (!text(j, &t) || !take(j, ':'))) return no(j); if (!skip(j, deep + 1)) return 0; } while (take(j, ','));
        return take(j, close) ? 1 : no(j);
    }
    if (c == 't' || c == 'f' || c == 'n') return word(j, c == 't' ? "true" : c == 'f' ? "false" : "null") ? 1 : no(j);
    return number(j);
}
static long long size_of(const char *a, const char *b) {  /* a plain number of at most 12 digits, else 0 */
    long long v = 0;
    if (b - a > 12) return 0;
    for (; a < b; a++) { if (*a < '0' || *a > '9') return 0; v = v * 10 + *a - '0'; }
    return v;
}
static int assets(js_t *j, asset_t *seen, int *n, int most) {  /* [{"name": .., "size": ..}, ..] */
    if (!take(j, '[')) return no(j);
    if (take(j, ']')) return 1;
    do {
        if (!take(j, '{')) return no(j);
        if (take(j, '}')) continue;
        asset_t one = {0};
        int names = 0, sizes = 0;
        do {
            text_t k, v;
            if (!text(j, &k) || !take(j, ':')) return no(j);
            if (!strcmp(k.s, "name") && peek(j) == '"') { if (!text(j, &v)) return 0; memcpy(one.name, v.s, NAME); names++; }
            else if (!strcmp(k.s, "size") && peek(j) != '"') { const char *a = j->p; if (!skip(j, 4)) return 0; one.size = size_of(a, j->p); sizes++; }
            else if (!skip(j, 4)) return 0;
        } while (take(j, ','));
        if (!take(j, '}')) return no(j);
        if (names == 1 && sizes < 2 && one.name[0] && *n < most) seen[(*n)++] = one;
    } while (take(j, ','));
    return take(j, ']') ? 1 : no(j);
}
static int newest(const char *json, size_t n, const char *own, const char *package, update_release_t *out) {
    js_t j = {json, json + n, 0};
    int found = 0;
    if (!take(&j, '[')) return -1;
    if (!take(&j, ']')) {
        do {
            static const char *const extra[3] = {"SHA256SUMS", "SHA256SUMS.minisig", "NOTES.txt"};
            update_release_t r = {0};
            asset_t seen[40];
            char want[NAME] = "";
            int have = 0, tags = 0, drafts = 0, draft = 1;  /* (a release that does not say "draft": false is not taken) */
            text_t tag = {0};
            if (!take(&j, '{')) return -1;
            if (!take(&j, '}')) {
                do {
                    text_t k;
                    if (!text(&j, &k) || !take(&j, ':')) return -1;
                    const int c = peek(&j);
                    if (!strcmp(k.s, "tag_name") && c == '"') { tags++; if (!text(&j, &tag)) return -1; }
                    else if (!strcmp(k.s, "draft") && (c == 't' || c == 'f')) { drafts++; draft = c == 't'; if (!skip(&j, 2)) return -1; }
                    else if (!strcmp(k.s, "assets") && c == '[') { if (!assets(&j, seen, &have, 40)) return -1; }
                    else if (!skip(&j, 2)) return -1;
                } while (take(&j, ','));
                if (!take(&j, '}')) return -1;
            }
            if (tags != 1 || drafts != 1 || draft || !update_ver_of_tag(tag.s, r.version)) continue;
            snprintf(want, sizeof want, package, r.version);
            for (int i = 0; i < have; i++) {
                const char *s = seen[i].name;
                if (!strcmp(s, want) && seen[i].size > 0) { r.package = 1; r.size = seen[i].size; }
                r.sums |= !strcmp(s, extra[0]); r.signature |= !strcmp(s, extra[1]); r.notes |= !strcmp(s, extra[2]);
            }
            /* a newer one without a signature hides an older signed one, on purpose: the page shows what is really the newest, and only its button is missing */
            if (r.package && update_ver_newer(r.version, found ? out->version : own)) { *out = r; found = 1; }
        } while (take(&j, ','));
        if (!take(&j, ']')) return -1;
    }
    if (peek(&j) != -1) return -1;  /* something behind the list */
    return found;
}
int update_list_newest(const char *json, size_t n, const char *own, const char *package, update_release_t *out) {
    memset(out, 0, sizeof *out);
    const int k = newest(json, n, own, package, out);
    if (k < 0) memset(out, 0, sizeof *out);  /* what stood before the odd place does not count either */
    return k;
}

static int hex_digits(const char *l) { int k = 0; while (k < 64 && ((l[k] >= '0' && l[k] <= '9') || (l[k] >= 'a' && l[k] <= 'f'))) k++; return k; }  /* (l has at least 64) */
int update_list_sum(const char *list, size_t n, const char *name, char hex[65]) {
    const size_t want = strlen(name);
    int hits = 0;
    hex[0] = 0;
    if (!want) return 0;
    for (size_t a = 0; a < n;) {
        const char *l = list + a, *e = memchr(l, '\n', n - a);
        size_t len = e ? (size_t)(e - l) : n - a;
        a += len + 1;
        if (len && l[len - 1] == '\r') len--;
        if (!len) continue;
        if (len < 67 || hex_digits(l) < 64 || l[64] != ' ' || (l[65] != ' ' && l[65] != '*')) { hex[0] = 0; return 0; }  /* not such a list */
        if (len - 66 != want || memcmp(l + 66, name, want)) continue;
        memcpy(hex, l, 64); hex[64] = 0;
        hits++;
    }
    if (hits != 1) hex[0] = 0;
    return hits == 1;
}
