/* textwrap.c: wide message text (v0.1.2, BACKLOG #1; docs/decomp/TEXTWRAP-B50.md, docs/TEXTWRAP.md). Plain C, shared by both engines.
 *
 * The battle bottom message (battle-script op 0x0f) shows system_message section 3 text that is broken by hand for the 4:3 box and
 * is laid out with no width at all (only the '\n's break). On a wide screen the box is wider but the lines stay short. tw_reflow
 * joins the hand breaks back into running text, so the game's own word wrap (given the box's real width by the engine hooks) can
 * break it again where the box ends. Kept as written:
 *   - a speaker line keeps its own line: one ending in ':' or the full-width '：' (at most 24 bytes: "Elgo:", French "Elgo :"), or
 *     any line followed by one that opens a quote (Japanese / Chinese / Korean name the speaker without a colon: "エルゴ\n「フフ...」");
 *   - an empty line (a paragraph / page gap the writer put in) stays;
 * Joined: every other break. A space goes in between, except where either side is a CJK character (Chinese / Japanese text has no
 * spaces; Hangul does) or the line ends in a hyphen (the 4:3 wrap breaks after '-'). The hanging indent of a continuation line (a full-width
 * space under the 「 in Japanese, a space in Korean) is dropped: the game's wrap does not indent. */
#include "textwrap.h"
#include <string.h>

/* the code point that starts at s (UTF-8; a bad byte counts as itself) */
static unsigned cp_at(const unsigned char *s, int *len) {
    unsigned c = s[0];
    if (c < 0x80) { *len = 1; return c; }
    if ((c & 0xe0) == 0xc0 && (s[1] & 0xc0) == 0x80) { *len = 2; return (c & 0x1f) << 6 | (s[1] & 0x3f); }
    if ((c & 0xf0) == 0xe0 && (s[1] & 0xc0) == 0x80 && (s[2] & 0xc0) == 0x80) { *len = 3; return (c & 0x0f) << 12 | (s[1] & 0x3f) << 6 | (s[2] & 0x3f); }
    if ((c & 0xf8) == 0xf0 && (s[1] & 0xc0) == 0x80 && (s[2] & 0xc0) == 0x80 && (s[3] & 0xc0) == 0x80) {
        *len = 4;
        return (c & 0x07) << 18 | (s[1] & 0x3f) << 12 | (s[2] & 0x3f) << 6 | (s[3] & 0x3f);
    }
    *len = 1;
    return c;
}

/* the last code point of [b, e) */
static unsigned cp_before(const unsigned char *b, const unsigned char *e) {
    const unsigned char *p = e;
    while (p > b && (p[-1] & 0xc0) == 0x80 && e - p < 3) p--;
    if (p > b) p--;
    int l;
    return p < e ? cp_at(p, &l) : 0;
}

static int is_cjk(unsigned c) {  /* no space between: kana, CJK ideographs and punctuation, full-width forms (not Hangul) */
    return (c >= 0x3000 && c <= 0x30ff) || (c >= 0x3400 && c <= 0x9fff) || (c >= 0xf900 && c <= 0xfaff) || (c >= 0xff00 && c <= 0xffef);
}

static int opens_quote(const unsigned char *b, const unsigned char *e) {  /* 「 『 “ ‘ « " ( */
    if (b >= e) return 0;
    int l;
    unsigned c = cp_at(b, &l);
    return c == 0x300c || c == 0x300e || c == 0x201c || c == 0x2018 || c == 0xab || c == '"' || c == 0xff08;
}

static int is_speaker(const unsigned char *b, const unsigned char *e) {
    if (e - b < 2 || e - b > 24) return 0;
    unsigned c = cp_before(b, e);
    return c == ':' || c == 0xff1a;
}

int tw_reflow(const char *in, char *out, size_t n) {
    if (!in || !out || n < 2) return 0;
    const unsigned char *s = (const unsigned char *)in;
    size_t len = strlen(in);
    if (len + 1 > n || !memchr(in, '\n', len)) return 0;  /* one line (or too long to copy): leave it */
    size_t o = 0;
    int changed = 0;
    const unsigned char *line = s;
    for (;;) {
        const unsigned char *nl = (const unsigned char *)strchr((const char *)line, '\n');
        const unsigned char *end = nl ? nl : line + strlen((const char *)line);
        /* trailing spaces of a joined line are dropped (one space is put back below) */
        const unsigned char *te = end;
        while (te > line && (te[-1] == ' ' || te[-1] == '\r')) te--;
        memcpy(out + o, line, (size_t)(te - line));
        o += (size_t)(te - line);
        if (!nl) break;
        const unsigned char *next = nl + 1, *ne = (const unsigned char *)strchr((const char *)next, '\n');
        if (!ne) ne = next + strlen((const char *)next);
        int keep = te == line || next == ne || is_speaker(line, te) || is_speaker(next, ne) || opens_quote(next, ne);
        if (keep) {
            if (te != end) changed = 1;
            out[o++] = '\n';
        } else {
            changed = 1;
            for (;;) {  /* the continuation's indent: spaces, U+3000 */
                if (*next == ' ') next++;
                else if (next[0] == 0xe3 && next[1] == 0x80 && next[2] == 0x80) next += 3;
                else break;
            }
            int l;
            unsigned a = cp_before(line, te), b = *next ? cp_at(next, &l) : 0;
            if (a != '-' && !is_cjk(a) && !is_cjk(b)) out[o++] = ' ';
        }
        line = next;
    }
    out[o] = 0;
    return changed;
}

/* ---- line-start rules for Chinese / Japanese (kinsoku) ----
 * The game's wrap breaks CJK text between any two characters (CalcWordEnd), so a closing mark can start a line ("！！」" alone). The
 * hand breaks of the data avoided that; after tw_reflow the game's wrap decides, so the finished lines are fixed here: a line that
 * starts with a no-start character gets the previous line's last character in front of it ("push out"), and a line that ends with an
 * opening bracket gives it to the next line. Lines only get shorter or a few characters longer at a paragraph's end, so nothing runs
 * past the box. The longer line is a new block from the engine's own allocator (grow): the game frees its lines itself. */
static int no_start(unsigned c) {
    switch (c) {
    case 0x3001: case 0x3002: case 0xff0c: case 0xff0e: case 0xff01: case 0xff1f: case 0xff1a: case 0xff1b: case 0x300d: case 0x300f:
    case 0xff09: case 0x3011: case 0x3009: case 0x300b: case 0x201d: case 0x2019: case 0x30fc: case 0x2026: case 0x2025: case 0x3005:
    case 0x3041: case 0x3043: case 0x3045: case 0x3047: case 0x3049: case 0x3063: case 0x3083: case 0x3085: case 0x3087: case 0x308e:
    case 0x30a1: case 0x30a3: case 0x30a5: case 0x30a7: case 0x30a9: case 0x30c3: case 0x30e3: case 0x30e5: case 0x30e7: case 0x30ee:
    case 0x30f5: case 0x30f6: case 0xff5e: case 0x301c: case '!': case '?': case ',': case '.':
        return 1;
    default:
        return 0;
    }
}
static int no_end(unsigned c) { return c == 0x300c || c == 0x300e || c == 0xff08 || c == 0x3010 || c == 0x3008 || c == 0x300a || c == 0x201c || c == 0x2018; }

static size_t last_cp_len(const char *s, size_t n) {  /* bytes of the last code point of s[0..n) */
    size_t k = n;
    while (k > 0 && ((unsigned char)s[k - 1] & 0xc0) == 0x80 && n - k < 3) k--;
    return k > 0 ? n - k + 1 : 0;
}

static int cp_count(const char *s) {
    int n = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) n += (*p & 0xc0) != 0x80;
    return n;
}
/* move the last code point of line[k] to the front of line[k + 1] (0 ok) */
static int carry_last(char **line, int k, char *(*grow)(char *old, size_t size, void *ud), void *ud) {
    char *a = line[k], *b = line[k + 1];
    size_t la = strlen(a), lb = strlen(b), m = la ? last_cp_len(a, la) : 0;
    if (!m || la == m) return -1;
    char *nb = grow(b, lb + m + 1, ud);
    if (!nb) return -1;
    memmove(nb + m, nb, lb + 1);
    memcpy(nb, a + la - m, m);
    a[la - m] = 0;
    line[k + 1] = nb;
    return 0;
}

int tw_kinsoku(char **line, int n, char *(*grow)(char *old, size_t size, void *ud), void *ud) {
    int moved = 0;
    /* Fable N10 (12-13): a push-out made line k up to 3 glyphs longer than the game's wrap. CJK glyphs are all full width in this font, so
     * the longest line as laid out (in code points) is the wrap width: a line pushed past it carries its overflow to the next line (the
     * next step checks the kinsoku rules there again); the last line has no next one, so a push that would overflow it is not made. */
    int wmax = 0;
    for (int k = 0; k < n; k++) if (line[k]) { int c = cp_count(line[k]); if (c > wmax) wmax = c; }
    for (int k = 1; k < n; k++) {
        char *a = line[k - 1], *b = line[k];
        if (!a || !b) continue;
        size_t la = strlen(a), lb = strlen(b);
        int l;
        unsigned first = lb ? cp_at((const unsigned char *)b, &l) : 0;
        size_t m = la ? last_cp_len(a, la) : 0;
        unsigned last = m ? cp_at((const unsigned char *)a + la - m, &l) : 0;
        if (!m || la == m) continue;  /* never empty a line */
        if (!(no_start(first) && is_cjk(last)) && !no_end(last)) continue;
        /* move the last code point down; again while the one moved may not start a line either ("。」"), up to 3, never emptying line k-1 */
        size_t take = m;
        for (int i = 0; i < 2; i++) {
            unsigned c = cp_at((const unsigned char *)a + la - take, &l);
            if (!no_start(c) || la - take == 0) break;
            size_t m2 = last_cp_len(a, la - take);
            if (!m2 || la - take == m2) break;
            take += m2;
        }
        if (k == n - 1 && cp_count(b) + cp_count(a + la - take) > wmax) continue;
        char *nb = grow(b, lb + take + 1, ud);  /* line k, take bytes longer (the engine's allocator: the game frees its lines) */
        if (!nb) continue;
        memmove(nb + take, nb, lb + 1);
        memcpy(nb, a + la - take, take);
        a[la - take] = 0;
        line[k] = nb;
        moved++;
        while (k + 1 < n && line[k + 1] && cp_count(line[k]) > wmax && carry_last(line, k, grow, ud) == 0) {}
    }
    return moved;
}

/* ---- page starts for speaker lines ----
 * A message with two speakers ("Vata :\n...\nVata :\n...") had the second one at the top of page 2 in the data (4 lines per page).
 * After the reflow the first speech may take fewer lines, so the second speaker line can land at the bottom of a page, cut off from its
 * text. tw_page_pad gives, for each line, the empty lines to put before it so that every speaker line after the first starts a page. */
int tw_page_pad(char *const *line, int n, int per_page, int *pad) {
    int total = 0;
    for (int k = 0; k < n; k++) {
        pad[k] = 0;
        const unsigned char *a = (const unsigned char *)(line[k] ? line[k] : "");
        const unsigned char *e = a + strlen((const char *)a);
        const unsigned char *b = (const unsigned char *)(k + 1 < n && line[k + 1] ? line[k + 1] : "");
        int speaker = is_speaker(a, e) || (e - a <= 24 && e > a && opens_quote(b, b + strlen((const char *)b)));
        if (k > 0 && speaker && total % per_page) pad[k] = per_page - total % per_page;
        total += pad[k] + 1;
    }
    return total;
}

/* ---- empty lines as page breaks (field dialogue) ----
 * The field text pads its pages with empty lines ("「...\n　...\n\n　さあ..." = page 2 starts with さあ). After the reflow the lines before
 * such a gap may be fewer, so the gap no longer reaches a page end. tw_blank_runs marks, in the original text, each run of blank lines
 * that ended on a page start (a page pad); tw_blank_pages then drops those runs from the new lines and starts the next page there.
 * Other blank runs (spacing inside a page) stay. map[j] = the line shown at j, or -1 for a new padding line. */
static int tw_blank(const unsigned char *q, const unsigned char *e) {
    while (q < e && *q) {
        if (*q == ' ' || *q == '\n' || *q == '\r') q++;
        else if (e - q >= 3 && q[0] == 0xe3 && q[1] == 0x80 && q[2] == 0x80) q += 3;  /* U+3000 */
        else return 0;
    }
    return 1;
}
int tw_blank_runs(const char *text, int per_page, unsigned char *pad, int cap) {
    int line = 0, seen = 0, inrun = 0, nrun = 0;
    const unsigned char *p = (const unsigned char *)text;
    if (!p || per_page < 1) return 0;
    for (;;) {
        const unsigned char *e = p;
        while (*e && *e != '\n') e++;
        int blank = tw_blank(p, e);
        if (blank) { if (seen) inrun = 1; }
        else {
            if (inrun && nrun < cap) pad[nrun++] = (unsigned char)(line % per_page == 0);
            inrun = 0; seen = 1;
        }
        line++;
        if (!*e) break;
        p = e + 1;
    }
    return nrun;
}
int tw_blank_pages(char *const *line, int n, int per_page, const unsigned char *pad, int npad, int *map, int cap) {
    int m = 0, seen = 0, run = 0, r = 0;
    int start = 0;  /* first old line of the current blank run */
    for (int k = 0; k < n; k++) {
        const unsigned char *q = (const unsigned char *)(line[k] ? line[k] : "");
        int blank = tw_blank(q, q + strlen((const char *)q));
        if (blank) { if (seen && !run) { run = 1; start = k; } else if (!seen && m < cap) map[m++] = k; continue; }
        if (run) {
            int is_pad = r < npad && pad[r];
            r++;
            if (is_pad) { while (m % per_page && m < cap) map[m++] = -1; }
            else for (int b = start; b < k && m < cap; b++) map[m++] = b;
            run = 0;
        }
        seen = 1;
        if (m < cap) map[m++] = k;
    }
    if (run) for (int b = start; b < n && m < cap; b++) map[m++] = b;  /* trailing blanks: as they were */
    return m;
}

/* the characters that wrapping neither adds nor drops (bytes other than blanks) in lines a .. b - 1 */
static int tw_solid(char *const *line, int a, int b) {
    int n = 0;
    for (int k = a; k < b; k++)
        for (const char *p = line[k]; p && *p; p++) n += (unsigned char)*p > ' ';
    return n;
}
void tw_place(char *const *old, int from, int nold, char *const *nw, int n, int per_page, int whole, int last, int *page, int *line) {
    int per = per_page > 0 ? per_page : 3, first = *page * per, done = first + *line, p = 0, k, m;
    if (from > first) from = first;
    if (first > nold) first = nold;
    if (done > nold) done = nold;
    const int at = tw_solid(old, from, first), typed = tw_solid(old, from, done), pages = n > 0 ? (n + per - 1) / per : 1;
    if (last) p = pages - 1;
    else while (p + 1 < pages && tw_solid(nw, 0, (p + 1) * per) <= at) p++;
    m = n - p * per;
    if (m > per) m = per;
    if (whole) k = m;
    else {
        for (k = 0; k + 1 < m && tw_solid(nw, 0, p * per + k + 1) <= typed; k++) {}
    }
    *page = p;
    *line = k > 0 ? k : 0;
}

int tw_font_due(tw_font_t *t, int box, int follow, float scale, int gen, int pending, int win_w, int win_h) {
    if (!box && !(follow && (scale != t->scale || gen != t->gen))) { t->waited = 0; return 0; }
    if ((pending || win_w != t->win_w || win_h != t->win_h) && !t->waited) { t->waited = 1; return 0; }  /* (only once: a size change can leave the font as it is) */
    t->waited = 0;
    return 1;
}
