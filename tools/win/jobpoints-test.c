/* Unit test of src/runtime/jobpoints.c, the rules of the job points (tools/ci/host-checks.sh runs it). No game data: all numbers are made up.
 *   cc -O1 -g -fsanitize=address,undefined -Wall -Werror -o jobpoints-test tools/win/jobpoints-test.c && ./jobpoints-test */
#include "../../src/runtime/jobpoints.c"
#include <stdio.h>

static int g_fail;
#define OK(c, name) do { if (c) printf("PASS %s\n", name); else { printf("FAIL %s\n", name); g_fail = 1; } } while (0)
#define ALL 0x7fffcu
static jp_hero hero(void) {
    jp_hero h = {.points = 2};
    for (int j = 0; j < JP_JOBS; j++) h.reach[j] = 3;
    h.level[2] = 12; h.reach[2] = 15; h.ap[2] = 40;
    h.level[5] = 14; h.reach[5] = 14; h.ap[5] = 77;
    h.level[1] = 20;  /* Freelancer after mastering everything: never touched */
    return h;
}
static int worth_paid(const jp_hero *h) { int n = h->points; for (int j = JP_FIRST; j <= JP_LAST; j++) n += h->reach[j] > jp_free(h) ? h->reach[j] - jp_free(h) : 0; return n; }
static int worth(const jp_hero *h) { int n = h->points; for (int j = JP_FIRST; j <= JP_LAST; j++) n += h->reach[j] - jp_free(h); return n; }
static int same(const jp_hero *a, const jp_hero *b) {
    return a->points == b->points && !memcmp(a->level, b->level, sizeof a->level) && !memcmp(a->reach, b->reach, sizeof a->reach) && !memcmp(a->ap, b->ap, sizeof a->ap);
}
static uint64_t g_x = 7;
static int rnd(int n) { return (int)below(&g_x, (uint32_t)n); }

static void points(void) {
    const jp_hero h = hero();
    jp_edit e;
    jp_open(&e, &h, ALL, NULL, 0, 1);
    OK(jp_free(&h) == 3 && jp_open_points(&h, 2) == 3 && !jp_open_points(&h, 5) && !jp_changed(&e), "opened: nothing changed, 3 open points");
    OK(jp_left(&e, 2) == JP_OK && jp_left(&e, 2) == JP_OK && jp_left(&e, 2) == JP_OK && jp_left(&e, 2) == JP_REACHED && e.now.points == 5 && e.now.level[2] == 12 && e.now.ap[2] == 40,
       "open points only: they come back, the level stays");
    OK(jp_right(&e, 7) == JP_OK && e.now.reach[7] == 4 && e.now.points == 4 && jp_job_changed(&e, 7) && !jp_job_changed(&e, 8), "a point goes to another job");
    OK(jp_left(&e, 9) == JP_AT_BOTTOM && jp_right(&e, 1) == JP_AT_TOP && jp_right(&e, 0) == JP_AT_TOP && jp_right(&e, 19) == JP_AT_TOP && jp_left(&e, 0) == JP_AT_BOTTOM,
       "the free levels stay, jobs 0, 1 and 19 can't be raised");
    jp_undo(&e);
    OK(same(&e.now, &h) && !jp_changed(&e), "Undo: as it was");
    e.now.points = 0;
    OK(jp_right(&e, 2) == JP_NO_POINTS && e.now.reach[2] == 15, "no point, no step");
    jp_open(&e, &h, ALL, NULL, 1, 1);
    for (int i = 0; i < 5; i++) jp_left(&e, 5);
    OK(e.now.reach[5] == 9 && e.now.level[5] == 9 && !e.now.ap[5] && e.now.points == 7, "all points: the level goes down with them, its AP are gone");
    for (int i = 0; i < 5; i++) jp_right(&e, 5);
    OK(same(&e.now, &h) && !jp_changed(&e), "given again in the same visit: level and AP are back");
    OK(jp_take_all(&e) == 23 && e.now.points == 25 && e.now.level[2] == 3 && e.now.level[5] == 3 && e.now.level[1] == 20, "take back all: 12 + 11 points, Freelancer stays");
    jp_open(&e, &h, 1u << 5, NULL, 1, 1);
    OK(jp_take_all(&e) == 23 && e.now.reach[2] == 3, "take back all: a job the page doesn't show, too");
    jp_open(&e, &h, ALL, NULL, 1, 1);
    e.all = 0;
    OK(jp_take_all(&e) == 3 && e.now.reach[2] == 12 && e.now.reach[5] == 14 && !jp_drops(&e, 2) && !jp_take_job(&e, 5), "only levels not reached yet: from all jobs those 3");
    jp_hero f = h;
    f.points = 254;
    jp_open(&e, &f, ALL, NULL, 1, 1);
    OK(jp_left(&e, 2) == JP_OK && jp_left(&e, 2) == JP_FULL && e.now.reach[2] == 14 && !jp_take_all(&e), "never more than 255 points: nothing is lost");
    OK(!jp_extra(&e, 5) && jp_extra(&e, -300) == -255 && !e.now.points && jp_extra(&e, 1000) == 255, "extra points stay between 0 and 255");
    uint8_t top[JP_JOBS];
    memset(top, 20, sizeof top);
    top[9] = 3; top[10] = 5;
    jp_open(&e, &h, ALL, top, 1, 1);
    OK(jp_right(&e, 9) == JP_AT_TOP && jp_right(&e, 10) == JP_OK && jp_right(&e, 10) == JP_OK && jp_right(&e, 10) == JP_AT_TOP, "a run's own top level holds");
}
static void levels(void) {
    const jp_hero h = hero();
    jp_edit e;
    jp_open(&e, &h, ALL, NULL, 1, 1);
    OK(jp_set_free(&e, 10) == JP_OK && jp_free(&e.now) == 10 && e.now.reach[2] == 20 && e.now.points == 5 && e.now.reach[5] == 20 && e.now.reach[7] == 10,
       "free levels 3 to 10: paid ones on top, 2 + 1 come back");
    jp_open(&e, &h, ALL, NULL, 1, 1);
    jp_set_free(&e, 7); jp_set_free(&e, 3);
    OK(same(&e.now, &h), "free levels up and down again: as it was");
    jp_hero nine = h;
    nine.reach[0] = 10; for (int j = JP_FIRST; j <= JP_LAST; j++) if (nine.reach[j] < 10) nine.reach[j] = 10;
    nine.level[7] = 9;
    jp_edit t;
    jp_open(&t, &nine, ALL, NULL, 0, 1);
    OK(jp_set_free(&t, 3) == JP_OK && t.now.level[7] == 3 && jp_drops(&t, 7) && t.now.reach[2] == 8, "fewer free levels: a job drops, and jp_drops says it");
    OK(jp_set_free(&e, 0) == JP_OK && e.now.reach[5] == 11 && e.now.level[5] == 11 && !e.now.reach[7] && worth(&e.now) == worth(&h), "free levels 0: the paid ones stay");
    jp_open(&e, &h, ALL, NULL, 1, 1);
    jp_set_free(&e, 20);
    OK(!jp_drops(&e, 5) && e.now.points == 25 && jp_right(&e, 7) == JP_AT_TOP, "free levels 20: every point comes back");
    jp_hero f = h;
    f.points = 250;
    jp_open(&e, &f, ALL, NULL, 1, 1);
    OK(jp_set_free(&e, 20) == JP_FULL && same(&e.now, &f), "too many would come back: nothing is done");
    f = h; f.reach[0] = 77;
    OK(jp_free(&f) == 3, "nonsense in the save's entry 0: the game's 3");
}
static void nothing(void) {
    const jp_hero h = hero();
    jp_edit e;
    jp_open(&e, &h, ALL, NULL, 0, 0);
    for (int i = 0; i < 17; i++) jp_right(&e, 7);
    OK(e.now.reach[7] == 20 && e.now.points == 2 && jp_right(&e, 7) == JP_AT_TOP, "a step costs nothing: 3 to 20, the points stay");
    for (int i = 0; i < 20; i++) jp_left(&e, 7);
    OK(!e.now.reach[7] && e.now.points == 2 && jp_left(&e, 7) == JP_AT_BOTTOM, "down to 0");
    jp_undo(&e);
    for (int i = 0; i < 14; i++) jp_left(&e, 5);
    OK(!e.now.reach[5] && e.now.points == 2 && !e.now.level[5], "below what was paid: the points stay the same (owner 12-31)");
    for (int i = 0; i < 14; i++) jp_right(&e, 5);
    OK(same(&e.now, &h), "and up again: as it was");
    /* the owner's Sol, 12-31: 5 points, a job raised by 6 for nothing and taken back in each way, in the same visit and in a later one, stayed 5 only with Left in the same visit */
    jp_hero sol = {.points = 5};
    for (int i = 0; i < JP_JOBS; i++) sol.reach[i] = 3;
    int made = 0;
    for (int later = 0; later < 2; later++) for (int way = 0; way < 4; way++) {
        jp_open(&e, &sol, ALL, NULL, 1, 0);
        for (int i = 0; i < 6; i++) jp_right(&e, 5);
        const jp_hero up = e.now;
        if (later) jp_open(&e, &up, ALL, NULL, 1, 0);
        if (way == 0) for (int i = 0; i < 6; i++) jp_left(&e, 5);
        else if (way == 1) jp_take_job(&e, 5);
        else if (way == 2) jp_take_all(&e);
        else { jp_set_free(&e, 20); jp_set_free(&e, 3); jp_take_all(&e); }
        made += e.now.points != 5 || e.now.reach[5] != 3;
    }
    OK(!made, "raised for nothing, taken back in every way: no point is made");
    /* a job lowered below its free levels while that was free (reviewer, 12-31): on the way back up no point is used that could never come back */
    jp_open(&e, &sol, ALL, NULL, 1, 0);
    for (int i = 0; i < 3; i++) jp_left(&e, 5);
    const jp_hero low = e.now;
    jp_open(&e, &low, ALL, NULL, 1, 1);
    for (int i = 0; i < 3; i++) jp_right(&e, 5);
    OK(e.now.reach[5] == 3 && e.now.points == 5, "below the free levels: a step up uses no point");
    OK(jp_right(&e, 5) == JP_OK && e.now.points == 4 && jp_take_all(&e) == 1 && e.now.points == 5, "above them it does, and it comes back");
    jp_open(&e, &h, ALL, NULL, 1, 0);
    OK(jp_extra(&e, 10) == 10 && jp_left(&e, 5) == JP_OK && e.now.points == 12, "extra points still count");
    jp_hero f = h;
    f.points = 255;
    jp_open(&e, &f, ALL, NULL, 1, 0);
    OK(jp_take_all(&e) > 0 && e.now.points == 255 && e.now.reach[5] == 3 && jp_set_free(&e, 20) == JP_OK, "255 points: nothing is refused for them");
}
/* visits one after another, the modes change in between, jobs may stand below their free levels: with a step that costs a point, every point can be taken back */
static void visits(void) {
    int lost = 0, made = 0;
    for (int r = 0; r < 20000; r++) {
        jp_hero h = {.points = rnd(100)};
        for (int j = 0; j < JP_JOBS; j++) h.reach[j] = 3;
        for (int v = 0; v < 6; v++) {
            const int costs = rnd(2), before = h.points;
            jp_edit e;
            jp_open(&e, &h, ALL, NULL, rnd(2), costs);
            const int w = worth_paid(&h);
            for (int i = 0; i < 40; i++) { const int j = rnd(JP_JOBS), k = rnd(9); if (k < 4) jp_right(&e, j); else if (k < 8) jp_left(&e, j); else if (rnd(2)) jp_take_job(&e, j); else jp_take_all(&e); }
            if (costs ? worth_paid(&e.now) != w : e.now.points != before) made++;
            h = e.now;
            if (costs && w < 200) { jp_edit t; jp_open(&t, &h, ALL, NULL, 1, 1); jp_take_all(&t); if (t.now.points != w) lost++; }
        }
    }
    OK(!made, "20000 x 6 visits, modes in any order: a step that costs keeps the sum, a free one the points");
    OK(!lost, "and with \"All\" every point spent comes back");
}
static void any(void) {
    int kept = 1, inside = 1, back = 1;
    for (int r = 0; r < 20000; r++) {
        jp_hero h = {.points = rnd(256)};
        const int f = rnd(21), costs = rnd(4) > 0;
        for (int j = 0; j < JP_JOBS; j++) { h.reach[j] = (uint8_t)f; h.ap[j] = (uint16_t)rnd(900); }
        for (int j = JP_FIRST; j <= JP_LAST; j++) { h.reach[j] = (uint8_t)(f + rnd(21 - f)); h.level[j] = (uint8_t)rnd(h.reach[j] + 1); }
        jp_edit e;
        jp_open(&e, &h, ALL, NULL, rnd(2), costs);
        const int w = worth(&h);
        for (int i = 0; i < 60; i++) {
            const int j = rnd(JP_JOBS);
            const jp_hero b = e.now;
            switch (rnd(12)) {
            case 0: jp_take_job(&e, j); break;
            case 1: if (!rnd(5)) { const int a = e.all; e.all = 0; jp_take_all(&e); e.all = a; } break;
            case 2: if (!rnd(5)) jp_take_all(&e); break;
            case 3: if (!rnd(3)) jp_set_free(&e, rnd(23) - 1); break;
            case 4: case 5: case 6: if (jp_right(&e, j) == JP_OK) { jp_edit t = e; if (e.all && (jp_left(&t, j) != JP_OK || !same(&t.now, &b))) back = 0; } break;
            default: if (jp_left(&e, j) == JP_OK) { jp_edit t = e; if (jp_right(&t, j) != JP_OK || !same(&t.now, &b)) back = 0; }
            }
            if (costs ? worth(&e.now) != w : e.now.points != h.points) kept = 0;
            if (e.now.points < 0 || e.now.points > JP_MOST || e.now.level[1] != h.level[1] || e.now.reach[1] != h.reach[1] || e.now.reach[19] != h.reach[19]) inside = 0;
            for (int k = JP_FIRST; k <= JP_LAST; k++)
                if (e.now.reach[k] > JP_TOP || e.now.level[k] > e.now.reach[k] || e.now.level[k] > h.level[k] || (e.now.ap[k] && e.now.ap[k] != h.ap[k])) inside = 0;
        }
    }
    OK(kept, "20000 visits: no point is lost or made");
    OK(inside, "20000 visits: always a state the game itself could have");
    OK(back, "20000 visits: a step and its way back cancel out");
}
static int sum(int mode, uint64_t seed, int side, const jp_gifts *g, int *lo, int *hi) {
    int n = 0;
    *lo = 999; *hi = -1;
    for (int i = 0; i < g->n; i++) { const int v = jp_story(mode, seed, side, g, i, g->amount[i]); n += v; if (v < *lo) *lo = v; if (v > *hi) *hi = v; }
    return n;
}
static void story(void) {
    const jp_gifts g = {12, {2, 7, 1, 4, 4, 6, 3, 5, 2, 8, 5, 4}};  /* 51 */
    int lo, hi, all = 1, wide = 0, differ = 0, again = 1, twice = 1;
    OK(sum(JP_STORY_STANDARD, 1, 0, &g, &lo, &hi) == 51 && sum(JP_STORY_NONE, 1, 0, &g, &lo, &hi) == 0 && sum(JP_STORY_HALF, 1, 0, &g, &lo, &hi) == 26, "standard, none, half (26 of 51)");
    OK(sum(JP_STORY_16X, 1, 0, &g, &lo, &hi) == 816 && jp_story(JP_STORY_4X, 1, 0, NULL, -1, 3) == 12, "16 times, and 4 times a Mog Coin's 3");
    OK(jp_story(JP_STORY_HALF, 1, 0, NULL, -1, 3) == 2 && jp_story(JP_STORY_SHUFFLED, 1, 0, &g, -1, 3) == 3 && jp_story(JP_STORY_RANDOM, 1, 0, &g, 12, 7) == 7, "not in the list: half rounds up, the draws leave it alone");
    OK(jp_story(JP_STORY_16X, 1, 0, &g, 0, 200) == 255 && jp_story(JP_STORY_2X, 1, 0, &g, 0, -4) == -4 && jp_story(99, 1, 0, &g, 0, 5) == 5, "at most 255; a taken point and an unknown mode stay");
    long total = 0;
    for (uint64_t s = 1; s <= 3000; s++) {
        if (sum(JP_STORY_SHUFFLED, s, (int)(s & 1), &g, &lo, &hi) != 51 || lo < 1 || hi > JP_PORTION) all = 0;
        if (hi >= 10 && lo <= 1) wide++;
        total += sum(JP_STORY_RANDOM, s, 0, &g, &lo, &hi);
        for (int i = 0; i < g.n; i++) {
            const int v = jp_story(JP_STORY_RANDOM, s, 0, &g, i, g.amount[i]);
            if (v < 1 || v > 2 * g.amount[i]) twice = 0;
            if (v != jp_story(JP_STORY_RANDOM, s, 0, &g, i, g.amount[i]) || jp_story(JP_STORY_SHUFFLED, s, 1, &g, i, 1) != jp_story(JP_STORY_SHUFFLED, s, 1, &g, i, 1)) again = 0;
            differ += jp_story(JP_STORY_SHUFFLED, s, 0, &g, i, 1) != jp_story(JP_STORY_SHUFFLED, s, 1, &g, i, 1);
        }
    }
    OK(all, "shuffled: 3000 draws, always the same total, 1 to 12 a gift, never 0");
    OK(wide > 1200, "shuffled: many draws have a gift of 10 or more and one of 1");
    OK(twice && total > 3000 * 48 && total < 3000 * 54, "random: 1 to twice, about the normal total in the long run");
    OK(again && differ > 20000, "the same number gives the same gifts, the two sides differ");
    static const uint8_t sh[12] = {4, 5, 1, 6, 4, 4, 3, 5, 9, 1, 2, 7}, ra[12] = {1, 13, 1, 3, 1, 1, 1, 7, 2, 2, 6, 1};
    int as = 1;
    for (int i = 0; i < 12; i++) as &= jp_story(JP_STORY_SHUFFLED, 1, 0, &g, i, 1) == sh[i] && jp_story(JP_STORY_RANDOM, 1, 0, &g, i, g.amount[i]) == ra[i];
    OK(as, "number 1 gives what it gave on 2026-12-31 (run codes depend on it)");
    const jp_gifts few = {3, {1, 0, 1}};
    OK(jp_story(JP_STORY_SHUFFLED, 5, 0, &few, 0, 1) == 1 && jp_story(JP_STORY_SHUFFLED, 5, 0, &few, 1, 0) == 0, "fewer points than gifts: the normal amounts");
    const jp_gifts full = {2, {30, 30}};
    OK(jp_story(JP_STORY_SHUFFLED, 5, 0, &full, 0, 30) == 30, "more than the portions can hold: the normal amounts");
}
int main(void) { points(); levels(); nothing(); visits();
    any(); story(); return g_fail; }
