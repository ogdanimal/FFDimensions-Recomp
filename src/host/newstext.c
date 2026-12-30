/* See newstext.h. */
#include "newstext.h"
#include <string.h>

static int blank(const char *s, int n) { for (int i = 0; i < n; i++) if (s[i] != ' ' && s[i] != '\t') return 0; return 1; }
static int line_len(const char *s) { return (int)strcspn(s, "\r\n"); }
static const char *next_line(const char *s) { s += line_len(s); return s + strspn(s, "\r\n"); }  /* (empty lines between are skipped) */
static const char *trim(const char *s, int *n) {
    while (*n && (*s == ' ' || *s == '\t')) { s++; --*n; }
    while (*n && (s[*n - 1] == ' ' || s[*n - 1] == '\t')) --*n;
    return s;
}
static int point(const char *s, int n) { return n > 2 && s[0] == '-' && s[1] == ' '; }
static int letter(const char *s, int left) {  /* bytes of the letter at s: never past the text, never 0 */
    const unsigned char c = (unsigned char)*s;
    const int n = c < 0x80 ? 1 : (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : (c & 0xf8) == 0xf0 ? 4 : 1;
    return n > left ? left : n;
}
static unsigned code(const char *s, int n) {
    const unsigned char *u = (const unsigned char *)s;
    return n == 1 ? u[0] : n == 2 ? (u[0] & 31u) << 6 | (u[1] & 63u) : n == 3 ? (u[0] & 15u) << 12 | (u[1] & 63u) << 6 | (u[2] & 63u) : (u[0] & 7u) << 18 | (u[1] & 63u) << 12 | (u[2] & 63u) << 6 | (u[3] & 63u);
}
static int wide(unsigned c) { return (c >= 0x2e80 && c < 0xa000) || (c >= 0xf900 && c < 0xfb00) || (c >= 0xff00 && c < 0xffe0) || (c >= 0x20000 && c < 0x40000); }  /* written without blanks (Korean has them) */
static int never_first(unsigned c) {  /* what closes stays with the word before it */
    static const unsigned k[] = {0x3001, 0x3002, 0xff0c, 0xff0e, 0xff01, 0xff1f, 0xff1a, 0xff1b, 0x300d, 0x300f, 0xff09, 0x3011, 0x30fc, 0x3005};
    for (unsigned i = 0; i < sizeof k / sizeof *k; i++) if (c == k[i]) return 1;
    return 0;
}
static int ends_sentence(const char *s, int n) {
    if (n && strchr(".!?:;", s[n - 1])) return 1;
    return n >= 3 && (!memcmp(s + n - 3, "\xe3\x80\x82", 3) || !memcmp(s + n - 3, "\xef\xbc\x81", 3) || !memcmp(s + n - 3, "\xef\xbc\x9f", 3));
}
static int heading(const char *line) {
    int n = line_len(line);
    const char *s = trim(line, &n);
    if (point(s, n) || ends_sentence(s, n)) return 0;
    for (const char *q = next_line(line); *q; q = next_line(q)) {
        int k = line_len(q);
        const char *t = trim(q, &k);
        if (k) return point(t, k);
    }
    return 0;
}
int nt_lines(const char *text) {
    int n = 0;
    for (const char *s = text + strspn(text, "\r\n"); *s; s = next_line(s)) n += !blank(s, line_len(s));
    return n;
}
/* the bytes of s that go into one row */
static int cut(const char *s, int n, float room, int kind, nt_width_t *width, void *user) {
    int good = 0, last = 0;  /* the last place to cut at; the last whole letter that still has room */
    for (int i = 0; i < n;) {
        const int k = letter(s + i, n - i), e = i + k;
        const unsigned c = code(s + i, k);
        const int end = e == n || s[e] == ' ', next = e < n ? letter(s + e, n - e) : 0;
        const unsigned d = next ? code(s + e, next) : 0;
        if (width(user, s, e, kind) > room) return good ? good : last ? last : e;  /* (a letter wider than the row stands there all the same) */
        last = e;
        if (c != ' ' && (end || ((wide(c) || wide(d)) && !never_first(d)))) good = e;
        i = e;
    }
    return n;
}
int nt_rows(const char *text, float room, float indent, nt_width_t *width, void *user, nt_row_t *r, int max) {
    int n = 0;
    for (const char *line = text + strspn(text, "\r\n"); *line && n < max; line = next_line(line)) {
        int len = line_len(line);
        const char *s = trim(line, &len);
        if (!len) continue;
        const int kind = point(s, len) ? s - line > 1 ? NT_SUB : NT_POINT : heading(line) ? NT_HEAD : NT_TEXT;
        if (kind == NT_POINT || kind == NT_SUB) { s += 2; len -= 2; s = trim(s, &len); if (!len) continue; }
        if (kind == NT_HEAD && n) r[n++] = (nt_row_t){NT_GAP, 0, (int)(s - text), 0};
        for (int first = 1; len > 0 && n < max; first = 0) {
            const int k = cut(s, len, kind == NT_SUB ? room - 2 * indent : kind == NT_POINT ? room - indent : room, kind, width, user);
            r[n++] = (nt_row_t){(short)kind, (short)first, (int)(s - text), k};
            s += k; len -= k;
            s = trim(s, &len);
        }
    }
    return n;
}
