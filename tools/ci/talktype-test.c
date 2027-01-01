/* the text of talks letter by letter (src/runtime/talktype.h). cc -std=gnu11 -Wall -o t tools/ci/talktype-test.c && ./t */
#include "../../src/runtime/talktype.h"
#include <stdio.h>
static int bad, n;
#define OK(c, ...) do { n++; if (!(c)) { bad++; printf("FAIL %s: ", #c); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define S 1000000000ll
/* a page of `total` letters, `fps` looks a second, the clock `ff` times as fast: the milliseconds of real time until it is whole */
static int ms_of(int total, int rate, int fps, int ff) {
    talktype_t t = {0};
    int64_t now = 5 * S;
    int i = 0;
    for (; i < 100000; i++) { tt_see(&t, 1, 0, total, rate, now + S * i * ff / fps); if (t.done) break; }
    return i * 1000 / fps;
}
int main(void) {
    const int fps[] = {30, 60, 144, 240};
    for (int v = TT_SLOW; v < TT_SPEEDS; v++) for (int i = 0; i < 4; i++) {
        const int want = 90 * 1000 / tt_rate(v), got = ms_of(90, tt_rate(v), fps[i], 1), quick = ms_of(90, tt_rate(v), fps[i], 4);
        OK(got >= want - 5 && got <= want + 40, "speed %d at %d a second: %d ms, %d expected", v, fps[i], got, want);
        OK(quick >= want / 4 - 5 && quick <= want / 4 + 40, "speed %d at %d, fast forward: %d ms", v, fps[i], quick);
    }
    OK(tt_rate(TT_INSTANT) == 0 && tt_rate(-1) == 0 && tt_rate(9) == 0 && tt_rate(TT_SLOW) == 15 && tt_rate(TT_NORMAL) == 30 && tt_rate(TT_FAST) == 60, "the speeds");
    talktype_t t = {0};
    int64_t c = 9 * S;
    tt_see(&t, 1, 0, 40, 30, c);
    OK(tt_left(&t) == 0, "a new page begins empty");
    OK(!tt_press(&t, 1) && !t.done, "the press that opened the talk is still down: it does nothing");
    tt_see(&t, 1, 0, 40, 30, c += S / 10);
    OK(tt_left(&t) == 3, "a tenth of a second at Normal: 3 letters (%d)", tt_left(&t));
    OK(!tt_press(&t, 1), "still the same press");
    tt_press(&t, 0);
    OK(tt_press(&t, 1) && tt_left(&t) == -1, "the next press shows all");
    OK(!tt_press(&t, 1), "and does it once");
    tt_see(&t, 1, 0, 40, 30, c += S / 30);
    OK(tt_left(&t) == -1, "it stays whole");
    tt_idle(&t, c += S / 2);
    tt_see(&t, 1, 1, 40, 30, c += S / 30);
    OK(tt_left(&t) == 0, "the next page after the scroll begins empty");
    tt_see(&t, 1, 1, 40, 30, c += 60 * S);
    OK(tt_left(&t) == 4, "a minute in the settings: no leap (%d)", tt_left(&t));
    tt_see(&t, 1, 1, 40, 0, c += S / 30);
    tt_see(&t, 1, 1, 40, 60, c += S / 30);
    OK(tt_left(&t) == -1, "Instant and back with the page open: it stays whole");
    tt_see(&t, 2, 0, 40, 60, c += 30 * S);
    OK(tt_left(&t) == 0, "a new message much later begins empty");
    tt_whole(&t, 3);
    tt_see(&t, 2, 3, 55, 60, c += S / 30);
    OK(tt_left(&t) == -1, "wrapped again while open: whole");
    tt_see(&t, 2, 4, 40, 60, c += 20 * S);
    OK(tt_left(&t) == -1, "a page that was not seen to begin is whole");
    tt_see(&t, 3, 0, 0, 60, c += S / 30);
    OK(tt_left(&t) == -1, "a page without a letter is whole at once");
    talktype_t z = {0};
    tt_see(&z, 0, 0, 40, 60, 100 * S);
    OK(z.done || tt_left(&z) >= 0, "no fault without a message");
    memset(&z, 0, sizeof z);
    tt_see(&z, 0, 1, 40, 60, 100 * S);
    OK(tt_left(&z) == -1, "switched on with a page open that nobody counted: whole");
    char o[1024], lng[3001];
    const char *ja = "\xe3\x81\x82\xe3\x81\x84\xe3\x81\x86", *fr = "\xc3\xa9t\xc3\xa9";  /* three letters each */
    OK(tt_letters(ja) == 3 && tt_letters(fr) == 3 && tt_letters("") == 0 && tt_letters(NULL) == 0, "letters, not bytes");
    OK(tt_cut(ja, 2, o, sizeof o) && !memcmp(o, ja, 6) && !o[6], "two Japanese letters are six bytes");
    OK(tt_cut(fr, 1, o, sizeof o) && strlen(o) == 2, "an accent stays whole");
    OK(tt_cut("abc", 0, o, sizeof o) && !*o, "no letter yet");
    OK(!tt_cut("abc", 3, o, sizeof o) && !tt_cut("", 0, o, sizeof o), "nothing to cut");
    for (int i = 0; i < 1000; i++) memcpy(lng + 3 * i, ja, 3);
    lng[3000] = 0;
    OK(tt_cut(lng, 900, o, sizeof o) && strlen(o) == 1023 && tt_letters(o) == 341, "a very long line ends at a whole letter (%zu)", strlen(o));
    lng[0] = 'x'; lng[1] = 'y'; lng[2] = 'z';
    OK(tt_cut(lng, 900, o, 1025) && strlen(o) == 1023, "also where the end falls inside one (%zu)", strlen(o));
    printf("%d checks, %d bad\n", n, bad);
    return bad != 0;
}
