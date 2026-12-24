/* Unit test of src/runtime/textsafe.c (tools/ci/host-checks.sh runs it): real letters as in the game, anything else as a question mark. No game data.
 *   cc -O1 -g -fsanitize=address,undefined -Wall -Werror -o textsafe-test tools/win/textsafe-test.c && ./textsafe-test [FILE: strings, each ended by 0] */
#include "../../src/runtime/textsafe.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_fail;
#define OK(c, name) do { if (c) printf("PASS %s\n", name); else { printf("FAIL %s\n", name); g_fail = 1; } } while (0)
/* the game's own two functions */
static int old_size(const uint8_t *s) { const unsigned b = s[0]; return b < 0x80 ? 1 : ((b + 0x3e) & 0xff) < 0x1e ? 2 : (b & 0xf0) == 0xe0 ? 3 : b < 0xf8 ? 4 : b < 0xfc ? 5 : b < 0xfe ? 6 : 0; }
static uint32_t old_char(const uint8_t *s) { uint32_t v = 0; memcpy(&v, s, (size_t)(old_size(s) > 4 ? 4 : old_size(s))); return v; }
static int walk(const uint8_t *t, size_t n) {  /* letters of a text of exactly n bytes + 0, in a block of its own; -1 = a step that is wrong */
    uint8_t *b = malloc(n + 1);
    memcpy(b, t, n);
    b[n] = 0;
    int k = 0;
    size_t at = 0;
    while (at < n && b[at]) {
        const int z = utf8_size(b + at);
        const uint32_t v = utf8_char(b + at);
        if (z < 1 || z > 4 || at + (size_t)z > n || !v || v == ~0u) { k = -1; break; }
        at += (size_t)z;
        k++;
    }
    free(b);
    return k;
}
int main(int argc, char **argv) {
    static const char real[] = "Az0 \xc2\xa9\xc3\xa9\xdf\xbf \xe3\x81\x82\xe4\xb8\xad\xed\x95\x9c \xf0\x9f\x98\x80";
    int same = 1;
    for (const uint8_t *s = (const uint8_t *)real; *s; s += old_size(s)) same &= utf8_size(s) == old_size(s) && utf8_char(s) == old_char(s);
    OK(same, "real letters of 1 to 4 bytes: as in the game");
    OK(utf8_size(NULL) == -1 && utf8_char(NULL) == ~0u && utf8_size((const uint8_t *)"") == 1 && utf8_char((const uint8_t *)"") == 0, "no text, an empty text: as in the game");
    int bad = 0;
    for (int a = 0; a < 256; a++) for (int b = 0; b < 256; b++) { const uint8_t t[4] = {(uint8_t)a, (uint8_t)b, 0x81, 'x'}; for (size_t n = 1; n < 5; n++) bad += walk(t, n) < 0; }
    OK(!bad, "every pair of bytes, cut off anywhere: moves on, stays inside");
    bad = 0;
    for (int a = 0x80; a < 256; a++) if (a < 0xc2 || a > 0xf7) { const uint8_t t[2] = {(uint8_t)a, 0}; bad += utf8_size(t) != 1 || utf8_char(t) != '?'; }
    OK(!bad, "a byte that is no letter: one long, a question mark");
    unsigned r = 1;
    for (int i = 0; i < 200000; i++) { uint8_t t[48]; size_t n = 0; for (r = r * 1103515245u + 12345u; n < (r >> 16) % 48; n++) t[n] = (uint8_t)((r = r * 1103515245u + 12345u) >> 16); bad += walk(t, n) < 0; }
    OK(!bad, "200000 texts of any bytes");
    if (argc > 1) {  /* the game's own texts, taken out by hand: old against new */
        FILE *f = fopen(argv[1], "rb");
        long texts = 0, letters = 0, differ = 0;
        static uint8_t t[1 << 20];
        size_t n = 0;
        for (int c; f && (c = fgetc(f)) != EOF;) {
            if (n < sizeof t - 1) t[n++] = (uint8_t)c;
            if (c) continue;
            for (size_t at = 0; at < n - 1; ) { const int z = old_size(t + at); letters++; differ += z != utf8_size(t + at) || old_char(t + at) != utf8_char(t + at); at += (size_t)(z > 0 ? z : 1); }
            texts++;
            n = 0;
        }
        if (f) fclose(f);
        printf("%ld texts, %ld letters, %ld different\n", texts, letters, differ);
        OK(texts && !differ, "the texts of the file: the same");
    }
    return g_fail;
}
