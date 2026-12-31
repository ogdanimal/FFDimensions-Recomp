/* Unit test of src/runtime/oggkeep.c (tools/ci/host-checks.sh runs it): the kept beginnings of songs.
 *   cc -O1 -Wall -Werror -o oggkeep-test tools/win/oggkeep-test.c && ./oggkeep-test */
#include "../../src/runtime/oggkeep.c"
#include <stdio.h>

static int g_fail;
#define OK(c, name) do { if (c) printf("PASS %s\n", name); else { printf("FAIL %s\n", name); g_fail = 1; } } while (0)
#define SEC 44100
static uint8_t g_in[8 * SEC * 4], g_out[8 * SEC * 4];
static oggkeep_song song(int i) { return (oggkeep_song){i * 1000, 500, 60 * SEC, 4}; }
static void sound(int i) { uint32_t x = (uint32_t)i * 2654435761u + 1; for (size_t k = 0; k < sizeof g_in; k++) { x = x * 1103515245u + 12345u; g_in[k] = (uint8_t)(x >> 16); } }
static void play(int i, int secs) { oggkeep_song s = song(i); sound(i); for (int k = 0; k < secs; k++) oggkeep_put(&s, k * SEC, SEC, g_in + k * SEC * 4); }
static int right(int i, int32_t pos, int32_t n) {
    oggkeep_song s = song(i);
    sound(i);
    memset(g_out, 0, sizeof g_out);
    return oggkeep_get(&s, pos, n, g_out) && !memcmp(g_out, g_in + (size_t)pos * 4, (size_t)n * 4);
}
static int has(int i) { oggkeep_song s = song(i); return oggkeep_has(&s, 0, SEC); }

int main(void) {
    oggkeep_song s = song(1), t;
    OK(!oggkeep_get(&s, 0, SEC, g_out), "nothing kept yet");
    play(1, 8);
    int good = 1;
    for (int k = 0; k < 6; k++) good &= right(1, k * SEC, SEC);
    OK(good, "six seconds come back byte by byte");
    OK(!oggkeep_get(&s, 6 * SEC, SEC, g_out), "the seventh is not kept");
    OK(right(1, 5 * SEC, SEC) && !oggkeep_get(&s, 5 * SEC + 1, SEC, g_out), "a Read that fits only partly is not served");
    OK(right(1, 1234, 777), "any place in the middle");
    OK(!oggkeep_get(&s, -1, 5, g_out) && !oggkeep_get(&s, 0, 0, g_out), "no nonsense");
    t = s; t.size++; good = !oggkeep_has(&t, 0, SEC);
    t = s; t.at++; good &= !oggkeep_has(&t, 0, SEC);
    t = s; t.end++; good &= !oggkeep_has(&t, 0, SEC);
    OK(good, "another place, size or length is another song");
    s = song(2);
    oggkeep_put(&s, 3 * SEC, SEC, g_in);
    OK(!oggkeep_has(&s, 3 * SEC, SEC) && !has(2), "a song that did not start from 0 is not kept");
    sound(2);
    oggkeep_put(&s, 0, SEC, g_in);
    oggkeep_put(&s, 2 * SEC, SEC, g_in + 2 * SEC * 4);
    OK(right(2, 0, SEC) && !oggkeep_has(&s, 2 * SEC, SEC), "no gap");
    play(3, 6); play(4, 6);
    OK(has(1) && has(2) && has(3) && has(4), "four songs");
    OK(right(3, 0, SEC), "the third begins again");
    play(5, 6);
    OK(has(1) && has(2) && has(3) && !has(4) && has(5), "the fifth takes the room of the one without use");
    OK(right(5, 0, SEC) && right(3, 5 * SEC, SEC), "and is right, and so are the others");
    s = song(6); s.frame_bytes = 2;
    oggkeep_put(&s, 0, SEC, g_in);
    OK(!oggkeep_has(&s, 0, SEC), "only 16-bit stereo");
    oggkeep_forget();
    OK(!has(1) && !has(2) && !has(3) && !has(5), "all forgotten");
    play(1, 2);
    OK(right(1, SEC, SEC), "and kept anew");
    oggkeep_forget();

    s = song(9);  /* the area's song */
    sound(9);
    for (int k = 0; k < 8; k++) oggkeep_area(&s, 20 * SEC + k * SEC, SEC, g_in + k * SEC * 4);
    good = oggkeep_get(&s, 20 * SEC + 777, SEC, g_out) && !memcmp(g_out, g_in + 777 * 4, SEC * 4) && oggkeep_get(&s, 26 * SEC, 2 * SEC, g_out) && !memcmp(g_out, g_in + 6 * SEC * 4, 2 * SEC * 4);
    OK(good, "the area's song from any place, over the joint of two Reads");
    memset(g_out, 7, sizeof g_out);
    OK(!oggkeep_get(&s, 27 * SEC + 1, SEC, g_out) && g_out[0] == 7 && !oggkeep_has(&s, 20 * SEC - 1, 5), "a Read that fits only partly is not served, and nothing is written");
    oggkeep_area(&s, 28 * SEC, 1000, g_in);
    oggkeep_area(&s, 5 * SEC, SEC - 1000, g_in + 4000);
    OK(!oggkeep_has(&s, 20 * SEC, 1) && !oggkeep_has(&s, 21 * SEC, 1) && oggkeep_has(&s, 22 * SEC, 6 * SEC + 1000) && oggkeep_has(&s, 5 * SEC, SEC - 1000), "the oldest go; a loop's end and start");
    OK(!oggkeep_has(&s, 28 * SEC, 1001), "not over the loop's end");
    for (int k = 0; k < 20; k++) oggkeep_area(&s, 22 * SEC + 500, SEC, g_in);
    OK(oggkeep_has(&s, 22 * SEC, SEC), "what is there is not kept twice");
    t = song(10);
    oggkeep_area(&t, 0, SEC, g_in);
    OK(!oggkeep_has(&s, 22 * SEC, SEC) && oggkeep_has(&t, 0, SEC), "another song empties it");
    oggkeep_forget();
    OK(!oggkeep_has(&t, 0, SEC), "forgotten too");
    printf(g_fail ? "FAIL\n" : "PASS all\n");
    return g_fail;
}
