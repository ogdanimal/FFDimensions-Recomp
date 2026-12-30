/* newstext.c: a version's notes as rows: headings, points, wrapping, the letters of the game's other languages. No SDL.
 * cc -o t tools/win/newstext-test.c && ./t */
#include "../../src/host/newstext.c"
#include <stdio.h>
#include <stdlib.h>
static int bad;
static void ok(int c, const char *what) { printf("%s %s\n", c ? "PASS" : "FAIL", what); bad |= !c; }
static float ten(void *u, const char *s, int n, int kind) {  /* made up: every letter 10 wide, a Chinese or Japanese one 20 */
    float w = 0;
    (void)u; (void)kind;
    for (int i = 0, k; i < n; i += k) { k = letter(s + i, n - i); w += wide(code(s + i, k)) ? 20 : 10; }
    return w;
}
static nt_row_t R[NT_ROWS];
static int N;
static void make(const char *t, float room) { N = nt_rows(t, room, 20, ten, NULL, R, NT_ROWS); }
static int row(const char *t, int i, int kind, const char *want) { return i < N && R[i].kind == kind && R[i].len == (int)strlen(want) && !memcmp(t + R[i].at, want, strlen(want)); }
static int whole(const char *t) {  /* every row: inside the text, no half letter, not wider than it may be (but for a single letter) */
    const int n = (int)strlen(t);
    for (int i = 0; i < N; i++) {
        if (R[i].at < 0 || R[i].len < 0 || R[i].at + R[i].len > n) return 0;
        if (R[i].kind == NT_GAP) { if (R[i].len) return 0; continue; }
        if (!R[i].len || ((unsigned char)t[R[i].at] & 0xc0) == 0x80 || ((unsigned char)t[R[i].at + R[i].len] & 0xc0) == 0x80) return 0;
    }
    return 1;
}
static int narrow(const char *t, float room) {
    for (int i = 0; i < N; i++) if (ten(NULL, t + R[i].at, R[i].len, 0) > (R[i].kind == NT_SUB ? room - 40 : R[i].kind == NT_POINT ? room - 20 : room)) return 0;
    return 1;
}
static int kept(const char *t) {  /* nothing but blanks, line ends and the points' "- " is left out, nothing comes twice */
    int at = 0;
    for (int i = 0; i < N; i++) {
        if (R[i].kind == NT_GAP) continue;
        if (R[i].at < at) return 0;
        for (; at < R[i].at; at++) if (!strchr(" \t\r\n-", t[at])) return 0;
        at += R[i].len;
    }
    return !t[at + (int)strspn(t + at, " \t\r\n")];
}
int main(void) {
    make("", 1000); ok(N == 0 && nt_lines("") == 0, "empty: no row");
    make(" \n\t\n\r\n", 1000); ok(N == 0 && nt_lines(" \n\t\n\r\n") == 0, "only blanks: no row");
    const char *t = "- One\n- Two\n\nBestiary\n- A book\nMenus\n- Shops\n";
    make(t, 1000);
    ok(N == 8 && row(t, 0, NT_POINT, "One") && row(t, 1, NT_POINT, "Two") && R[2].kind == NT_GAP && row(t, 3, NT_HEAD, "Bestiary") && row(t, 4, NT_POINT, "A book") && R[5].kind == NT_GAP && row(t, 6, NT_HEAD, "Menus") && row(t, 7, NT_POINT, "Shops"), "points and headings, an empty row above a heading");
    ok(nt_lines(t) == 6, "six lines that aren't blank");
    t = "Bestiary\n- A book"; make(t, 1000); ok(N == 2 && row(t, 0, NT_HEAD, "Bestiary"), "a heading first: no empty row above it, no line end at the end");
    t = "The game can now update itself.\nNothing in the game itself has changed.\n"; make(t, 1000); ok(N == 2 && R[0].kind == NT_TEXT && R[1].kind == NT_TEXT, "sentences are text (0.9.6's own notes)");
    t = "New in this version:\n- One\nThe end"; make(t, 1000); ok(N == 3 && R[0].kind == NT_TEXT && R[2].kind == NT_TEXT, "what ends like a sentence, and a last line, are no headings");
    t = "- \n-x\n-\n"; make(t, 1000); ok(whole(t) && N == 3 && R[0].kind != NT_POINT, "a dash without words is no point");
    t = "- aaa bbb ccc ddd"; make(t, 100); ok(N == 2 && row(t, 0, NT_POINT, "aaa bbb") && row(t, 1, NT_POINT, "ccc ddd") && R[0].first && !R[1].first, "wrapped at a blank; the second row belongs to the first");
    t = "Soon\n- One\n  - A sign\n  - aaa bbb ccc\n- Two\n - Three\n"; make(t, 120);
    ok(N == 7 && row(t, 0, NT_HEAD, "Soon") && row(t, 1, NT_POINT, "One") && row(t, 2, NT_SUB, "A sign") && row(t, 3, NT_SUB, "aaa bbb") && row(t, 4, NT_SUB, "ccc") && R[3].first && !R[4].first &&
       row(t, 5, NT_POINT, "Two") && row(t, 6, NT_POINT, "Three"), "two blanks before a point: a point below it, with less room; one blank doesn't count");
    t = "Soon\n  - A sign\n"; make(t, 1000); ok(N == 2 && row(t, 0, NT_HEAD, "Soon") && row(t, 1, NT_SUB, "A sign"), "a heading with a lower point right after it");
    t = "- a\r\n- b\r\n"; make(t, 1000); ok(N == 2 && row(t, 0, NT_POINT, "a") && row(t, 1, NT_POINT, "b"), "Windows line ends");
    t = "https://example.org/a/very/long/address/without/a/single/blank/in/it now"; make(t, 200); ok(whole(t) && narrow(t, 200) && kept(t) && N == 4, "a word longer than a row is cut inside");
    t = "- \xe3\x83\xa2\xe3\x83\xb3\xe3\x82\xb9\xe3\x82\xbf\xe3\x83\xbc\xe5\x9b\xb3\xe9\x91\x91\xe3\x80\x82\xe6\x96\xb0"; make(t, 180);  /* 8 letters have room: the full stop would come first in the second row */
    ok(whole(t) && narrow(t, 180) && kept(t) && N == 2 && code(t + R[1].at, 3) != 0x3002, "Japanese: cut between letters, a full stop never begins a row");
    static const char *const many[] = {"- \xe6\x80\xaa\xe7\x89\xa9\xe5\x9b\xbe\xe9\x89\xb4\xef\xbc\x9a\xe6\x89\x80\xe6\x9c\x89\xe6\x80\xaa\xe7\x89\xa9", "- \xeb\xaa\xac\xec\x8a\xa4\xed\x84\xb0 \xeb\x8f\x84\xea\xb0\x90\xec\x9d\xb4 \xec\x83\x88\xeb\xa1\x9c",
        "- Bestiaire : d\xc3\xa9g\xc3\xa2ts, \xc5\x93uvre, No\xc3\xabl", "- \xc2\xbfQu\xc3\xa9 hay de nuevo? \xc2\xa1Un bestiario! Ma\xc3\xb1" "ana", "- \xf0\xa0\xae\xb7\xf0\xa0\xae\xb7\xf0\xa0\xae\xb7"};
    int good = 1;
    for (int i = 0; i < 5; i++) for (float w = 25; w < 400; w += 5) { make(many[i], w); good &= whole(many[i]) && kept(many[i]) && (w < 45 || narrow(many[i], w)); }
    ok(good, "Chinese, Korean, French, Spanish, letters of four bytes: at 75 widths whole letters, nothing lost, nothing too wide");
    static char b[NT_BYTES + 1];
    srand(7); good = 1; int most = 0;
    for (int k = 0; k < 400; k++) {  /* 4096 bytes of anything a release may have */
        static const char *const bit[] = {"- ", "\n", "\n  - ", "\n\n", " ", "a", "word ", "longerword ", "\xc3\xa9", "\xe3\x82\xa2", "\xe3\x80\x82", "\xf0\xa0\xae\xb7", ".", "Heading\n- "};
        int n = 0;
        for (;;) { const char *q = bit[rand() % (int)(sizeof bit / sizeof *bit)]; const int m = (int)strlen(q); if (n + m > NT_BYTES) break; memcpy(b + n, q, (size_t)m); n += m; }
        while (n < NT_BYTES) b[n++] = 'x';
        b[n] = 0;
        make(b, 900);
        if (N > most) most = N;
        good &= whole(b) && narrow(b, 900) && (N == NT_ROWS || kept(b));
    }
    printf("     (the most rows: %d)\n", most);
    ok(good, "400 texts of exactly 4096 bytes: whole letters, nothing lost, nothing too wide");
    for (int i = 0; i < NT_BYTES; i++) b[i] = i % 2 ? '\n' : 'a';
    make(b, 900); ok(N == 2048 && whole(b) && kept(b), "2048 lines of one letter: all of them"); N = nt_rows(b, 900, 20, ten, NULL, R, 100); ok(N == 100, "never more rows than there is room for");
    memset(b, 'a', NT_BYTES); make(b, 900); ok(whole(b) && kept(b) && narrow(b, 900) && N == 46, "one word of 4096 letters");
    make("\xe3\x82", 5); ok(N == 1 && R[0].len == 2, "a broken letter at the very end: not read past the end");
    return bad;
}
