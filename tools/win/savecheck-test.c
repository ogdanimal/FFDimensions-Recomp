/* Unit test of src/runtime/savecheck.c (tools/ci/host-checks.sh runs it) on made-up slots, no game data: what is refused, and what never is.
 *   cc -O1 -g -fsanitize=address,undefined -Wall -Werror -o savecheck-test tools/win/savecheck-test.c && ./savecheck-test [SAVE.BIN ...]   (real saves: strict and lenient) */
#include "../../src/runtime/savecheck.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_fail;
#define OK(c, name) do { if (c) printf("PASS %s\n", name); else { printf("FAIL %s\n", name); g_fail = 1; } } while (0)
static uint8_t g_f[SAVE_FILE_SIZE];
static uint8_t *slot(int n) { return g_f + SLOT0 + n * SLOT_SIZE; }
static void sum(uint8_t *s) { unsigned z = 0; for (int i = 0; i < SLOT_SIZE - 1; i++) z += s[i]; s[SLOT_SIZE - 1] = (uint8_t)z; }
static void name(uint8_t *s, int h, const char *t) { uint8_t *r = s + HERO + h * HERO_SIZE; memset(r, 0, 0x30); r[0] = (uint8_t)strlen(t); memcpy(r + 1, t, strlen(t)); }
static uint8_t *fresh(int n) {  /* a slot as a new game has it */
    uint8_t *s = slot(n);
    memset(s, 0, SLOT_SIZE);
    s[0] = 3;
    memset(s + PARTY, 0xff, 24);
    s[PARTY] = 0; s[PARTY + 8] = 4;
    for (int h = 0; h < 21; h++) { name(s, h, h < 8 ? "Hero" : "Guest"); s[HERO + h * HERO_SIZE + 0x30] = (uint8_t)(h < 8 ? 1 : 12 + h); }
    sum(s);
    return s;
}
static int is(uint8_t *s, int lenient, int strict) {  /* 1 = each of the two says so */
    sum(s);
    return save_slot_whole(s) && (save_slot_wrong(s, SAVE_LENIENT) == NULL) == lenient && (save_slot_wrong(s, SAVE_STRICT) == NULL) == strict;
}
int main(int argc, char **argv) {
    uint8_t *s = fresh(2);
    OK(is(s, 1, 1) && save_file_ok(g_f, sizeof g_f, NULL), "a new game");
    static const char *const good[] = {"", "A", "\xe3\x82\xbd\xe3\x83\xab", "\xc3\x89lo\xc3\xafse", "\xe7\xb4\xa2\xe5\xb0\x94", "\xec\x86\x94", "\xc3\xb1", "\xf0\x9f\x98\x80", "12345678901234567890123456789012345678901234567"};
    int ok = 1;
    for (size_t i = 0; i < sizeof good / sizeof *good; i++) { s = fresh(2); name(s, 0, good[i]); ok &= is(s, 1, 1); }
    OK(ok, "names in every language, none, and the longest one");
    ok = 1;
    for (int c = 0; c <= 15; c++) { s = fresh(2); s[CHAPTER] = (uint8_t)c; if (c != 13) ok &= is(s, 1, 1); }
    for (int w = 0; w < 3; w++) { s = fresh(2); s[WORLD] = (uint8_t)w; s[PARTY_NOW] = (uint8_t)w; s[PARTY + 16] = 0; ok &= is(s, 1, 1); }
    s = fresh(2); s[PARTY + 4] = 19; s[PARTY + 1] = 23; ok &= is(s, 1, 1);  /* guests */
    s = fresh(2); memset(s + 0x21, 99, 640); for (int i = 0; i < 640; i++) { s[ITEMS + 2 * i] = (uint8_t)(i >> 8); s[ITEMS + 2 * i + 1] = (uint8_t)i; } ok &= is(s, 1, 1);
    OK(ok, "every chapter, both worlds and all together, guests, 99 of everything");
    static const char *const bad[] = {"A\xff", "\xfe", "\xe3\x82", "\x80", "a\nb", "\xc0\x80", "\xf8\x80\x80\x80"};
    ok = 1;
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) { s = fresh(2); name(s, 5, bad[i]); ok &= is(s, 1, 0); }
    s = fresh(2); s[HERO] = 48; ok &= is(s, 1, 0); s = fresh(2); s[HERO + 23 * HERO_SIZE] = 255; ok &= is(s, 1, 0);
    OK(ok, "a name that is no text: not from outside; one that is here stays");
    ok = 1;
    s = fresh(2); s[HERO + 0x30] = JOBS; ok &= is(s, 1, 0); s = fresh(2); s[WORLD] = 3; ok &= is(s, 1, 0);
    s = fresh(2); s[ITEMS + 0x780] = 2; s[ITEMS + 0x781] = 0x80; ok &= is(s, 1, 0); s = fresh(2); s[PARTY + 9] = 24; ok &= is(s, 1, 0);
    OK(ok, "a job, world, item or hero of another party that does not exist: not from outside; one that is here stays");
    ok = 1;
    s = fresh(2); memset(s + PARTY, 0xff, 8); ok &= is(s, 0, 0); s = fresh(2); s[PARTY_NOW] = 3; ok &= is(s, 0, 0); s = fresh(2); s[PARTY + 1] = 24; ok &= is(s, 0, 0);
    s = fresh(2); s[CHAPTER] = 13; ok &= is(s, 0, 0); s = fresh(2); s[CHAPTER] = 16; ok &= is(s, 0, 0);
    OK(ok, "no hero, no such party, hero or chapter: refused everywhere");
    const char *why;
    fresh(2); fresh(15);
    OK(save_file_ok(g_f, sizeof g_f, &why) && !why && !save_file_ok(g_f, sizeof g_f - 1, &why) && why, "a file: its size");
    slot(2)[100] ^= 1;
    OK(!save_slot_whole(slot(2)) && save_file_ok(g_f, sizeof g_f, NULL), "a slot with a wrong checksum does not count, the other one does");
    slot(15)[PARTY_NOW] = 9; sum(slot(15)); fresh(2);
    OK(!save_file_ok(g_f, sizeof g_f, NULL), "one good and one wrong slot: refused");
    memset(g_f, 0, sizeof g_f);
    OK(!save_file_ok(g_f, sizeof g_f, NULL), "no slot at all: refused");
    /* the Quick Save's back part (made up: each figure at its own list, as the game writes it) */
    uint8_t *q = fresh(15), *back = q + SLOT_SIZE;
    for (int i = 0; i < FIGURES; i++) back[i * FIGURE_SIZE + FIGURE_STEPS] = (uint8_t)i;
    ok = save_place_wrong(q) == NULL;
    memset(back, 0, 0x5a9d - SLOT_SIZE);
    OK(ok && save_place_wrong(q) == NULL, "a Quick Save's back part as the game writes it, and an empty one");
    ok = 1;
    for (int i = 0; i <= FIGURES; i++) {  /* each of the 65 numbers at its border */
        uint8_t *v = i < FIGURES ? back + i * FIGURE_SIZE + FIGURE_STEPS : back + FIGURES * (FIGURE_SIZE + STEPS_SIZE);
        *v = FIGURES - 1; ok &= save_place_wrong(q) == NULL;
        *v = FIGURES; ok &= save_place_wrong(q) != NULL;
        *v = 255; ok &= save_place_wrong(q) != NULL;
        *v = 0;
    }
    OK(ok, "a list of steps or a camera figure that does not exist: refused, 63 is the last");
    memset(back, 255, 0x5a9d - SLOT_SIZE);
    for (int i = 0; i < FIGURES; i++) back[i * FIGURE_SIZE + FIGURE_STEPS] = 0;
    back[FIGURES * (FIGURE_SIZE + STEPS_SIZE)] = 0;
    OK(save_place_wrong(q) == NULL && save_file_ok(g_f, sizeof g_f, NULL), "nothing else in the back part is looked at");
    memset(g_f, 0, sizeof g_f);
    int files = 0, slots = 0, hidden = 0, refused = 0;
    for (int i = 1; i < argc; i++) {  /* real saves, by hand */
        FILE *f = fopen(argv[i], "rb");
        const size_t n = f ? fread(g_f, 1, sizeof g_f, f) : 0;
        if (f) fclose(f);
        if (n != sizeof g_f) continue;
        files++;
        for (int k = 0; k < SAVE_SLOTS; k++) { if (!save_slot_whole(slot(k))) continue; slots++; const char *w = save_slot_wrong(slot(k), SAVE_LENIENT); if (w) { hidden++; printf("hidden: %s slot %d: %s\n", argv[i], k, w); } }
        if (!save_file_ok(g_f, sizeof g_f, &why)) { refused++; printf("refused: %s: %s\n", argv[i], why); }
    }
    if (argc > 1) printf("%d files, %d slots, %d hidden, %d files refused\n", files, slots, hidden, refused);
    return g_fail;
}
