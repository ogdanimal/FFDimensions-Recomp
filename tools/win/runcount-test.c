/* Unit test of src/host/runcount.c, what a run counts for its picture (tools/ci/host-checks.sh runs it). No game data.
 *   cc -O1 -g -fsanitize=address,undefined -Wall -Werror -o runcount-test tools/win/runcount-test.c && ./runcount-test */
#include "../../src/host/runcount.c"

static int g_fail;
#define OK(c, name) do { if (c) printf("PASS %s\n", name); else { printf("FAIL %s\n", name); g_fail = 1; } } while (0)
static int same(const run_count_t *a, const run_count_t *b) {
    return a->counted == b->counted && a->won == b->won && a->over == b->over && !strcmp(a->since, b->since) && !strcmp(a->day, b->day) && a->play == b->play &&
           !memcmp(a->job, b->job, 8) && !memcmp(a->level, b->level, 8);
}
static run_count_t read_back(const char *t) {
    run_count_t c = {0};
    char b[512], *q = b;
    snprintf(b, sizeof b, "%s", t);
    for (char *l; (l = strsep(&q, "\n")) != NULL; ) { char *v = strchr(l, '='); if (v) { *v++ = 0; rc_line(l, v, &c); } }
    return c;
}
static int one(const char *key, const char *v, run_count_t *c) { memset(c, 0, sizeof *c); return rc_line(key, v, c); }
int main(void) {
    static const uint8_t job[8] = {2, 9, 5, 8, 12, 3, 6, 18}, lv[8] = {62, 61, 63, 61, 255, 64, 61, 1};
    run_count_t c = {0}, d;
    char t[512], s[32];
    OK(rc_text(&c, t, sizeof t) == 0 && !t[0], "nothing counted: no line");
    OK(!rc_battle(&c, BATTLE_WON, 3) && !c.won && !rc_finish(&c, "2027-01-17 21:40", 5, job, lv), "not opened yet: nothing counts");
    OK(rc_open(&c, "0.9.1", 0) && c.counted && !c.since[0], "a new run counts from its first battle");
    OK(!rc_open(&c, "0.9.2", 1) && !c.since[0], "opened again: nothing changes");
    d = (run_count_t){0};
    OK(rc_open(&d, "0.9.1", 1) && !strcmp(d.since, "0.9.1") && !rc_open(&d, "0.9.2", 1) && !strcmp(d.since, "0.9.1"), "a run of an older version: since= once, the first one stays");

    /* the five kinds, as the game gave them (12-24, both versions) */
    OK(rc_battle(&c, 0x100, 3) && c.won == 1 && !c.over, "won");
    OK(!rc_battle(&c, 0x401, 3) && c.won == 1 && !c.over, "escaped: neither");
    OK(!rc_battle(&c, 0x200, 3) && c.won == 1 && !c.over, "lost, the story goes on: neither");
    OK(rc_battle(&c, 0x200, 1) && c.won == 1 && c.over == 1, "lost, back to the title: a Game Over");
    OK(!rc_battle(&c, 0, 1) && !rc_battle(&c, 0, 3) && c.won == 1 && c.over == 1, "no result: neither");
    rc_text(&c, t, sizeof t);
    OK(!strcmp(t, "won=1\nover=1\n"), "a run in progress: two lines");
    d = read_back(t);
    OK(same(&c, &d), "there and back");

    OK(!rc_finish(&c, "yesterday", 5, job, lv) && !c.day[0], "finished: only with a date");
    OK(rc_finish(&c, "2027-01-17 21:40", 169500, job, lv) && c.play == 169500 && !memcmp(c.job, job, 8), "finished");
    d = c;
    OK(!rc_finish(&c, "2027-02-01 10:00", 1, lv, job) && !rc_battle(&c, 0x100, 3) && !rc_battle(&c, 0x200, 1) && same(&c, &d), "after the end everything stands still");
    c.won = c.over = RC_MOST; c.play = RC_MOST; snprintf(c.since, sizeof c.since, "123456789.12345"); memset(c.job, 18, 8); memset(c.level, 255, 8);
    const int n = rc_text(&c, t, sizeof t);
    d = read_back(t);
    OK(n > 0 && n < 256 && same(&c, &d), "the longest there and back, within runfile.c's room");
    int line = 0, most = 0;
    for (const char *q = t; *q; q++) { line = *q == '\n' ? 0 : line + 1; if (line > most) most = line; }
    OK(most < 127, "no line longer than an older version reads");
    c = (run_count_t){.counted = 1, .won = RC_MOST, .over = RC_MOST};
    OK(!rc_battle(&c, 0x100, 3) && !rc_battle(&c, 0x200, 1) && c.won == RC_MOST, "the largest number stays");
    static const uint8_t half[8] = {2, 0, 19, 5, 1, 0, 0, 0}, hl[8] = {9, 9, 9, 0, 9, 0, 0, 0};
    c = (run_count_t){.counted = 1};
    rc_finish(&c, "2027-01-17 21:40", -5, half, hl);
    OK(!c.play && c.job[0] == 2 && c.level[0] == 9 && !c.job[1] && !c.level[1] && !c.job[2] && !c.job[3] && c.job[4] == 1, "a hero who is not there, or a job that is none: left out");

    /* a stranger's file */
    static const char *const bad[][2] = {{"won", ""}, {"won", "-1"}, {"won", "12x"}, {"won", "10000000"}, {"won", " 5"}, {"over", "0x10"}, {"since", ""}, {"since", "1.0 <b>"}, {"since", "1234567890123456"},
        {"finished", "2027-13-17 21:40"}, {"finished", "2027-01-00 21:40"}, {"finished", "2027-01-17"}, {"finished", "2027-01-17 21:40 "}, {"finished_play", "-3"}, {"finished_party", ""},
        {"finished_party", "2:62"}, {"finished_party", "2:62,9:61,5:63,8:61,12:62,3:64,6:61,19:1"}, {"finished_party", "2:62,9:61,5:63,8:61,12:62,3:64,6:61,8:256"},
        {"finished_party", "2:62,9:61,5:63,8:61,12:62,3:64,6:61,8:62,"}, {"finished_party", "2:62,9:61,5:63,8:61,12:62,3:64,6:61,8"}, {"finished_party", "0:5,9:61,5:63,8:61,12:62,3:64,6:61,8:62"}};
    static const run_count_t none;
    int wrong = 0;
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) if (one(bad[i][0], bad[i][1], &d) != 1 || !same(&d, &none)) { printf("  %s=%s\n", bad[i][0], bad[i][1]); wrong = 1; }
    OK(!wrong, "a bad value is left out, whole");
    OK(!one("code", "FFD-1", &d) && !one("saves_used", "3", &d) && !one("quick_used", "3", &d) && !one("won ", "3", &d), "the other lines are not touched");

    int was = -1;
    OK(!rc_ending(&was, 0) && !rc_ending(&was, 0) && rc_ending(&was, 1) && !rc_ending(&was, 1), "the end of the story: once");
    was = -1;
    OK(!rc_ending(&was, 1) && !rc_ending(&was, 1), "a save made after the end: not again");
    was = -1;
    OK(!rc_ending(&was, 0) && !rc_ending(&was, -1) && !rc_ending(&was, 1), "from the title into such a save: not either");

    int ok = 1;
    static const struct { int v, least; const char *want; } num[] = {{0, 0, "0"}, {999, 0, "999"}, {1000, 0, "1,000"}, {1206, 1, "1,206+"}, {1000005, 0, "1,000,005"}, {9999999, 1, "9,999,999+"}, {0, 1, "0+"}};
    for (size_t i = 0; i < sizeof num / sizeof *num; i++) { rc_number(num[i].v, num[i].least, s, sizeof s); ok &= !strcmp(s, num[i].want); }
    OK(ok, "numbers");
    {   /* two windows on one run */
        static const uint8_t job[8] = {1, 2, 3, 4, 0, 0, 0, 0}, lv[8] = {50, 51, 52, 53, 0, 0, 0, 0};
        run_count_t a = {0}, b = {0}, f;
        rc_open(&a, "0.9.1", 1); rc_open(&b, "0.9.1", 1);
        a.won = 10; a.over = 1; b.won = 7; b.over = 3;
        f = a; ok = rc_merge(&b, &f) && b.won == 10 && b.over == 3 && !strcmp(b.since, "0.9.1");
        f = b; ok &= rc_merge(&a, &f) && a.won == 10 && a.over == 3;
        f = b; ok &= !rc_merge(&a, &f);                                   /* nothing more: nothing to write */
        ok &= rc_finish(&a, "2026-12-24 21:40", 3600, job, lv) == 1;      /* A finishes the run */
        f = a; ok &= rc_merge(&b, &f) && !strcmp(b.day, "2026-12-24 21:40") && b.play == 3600 && b.job[3] == 4 && b.level[3] == 53;
        b.won = 99; f = b; ok &= rc_merge(&a, &f) && a.won == 99 && !strcmp(a.day, "2026-12-24 21:40") && a.play == 3600;
        run_count_t c = {0}, n = {0};                                     /* one that never counted takes the file's since= */
        rc_open(&c, "0.9.1", 1); f = c; ok &= rc_merge(&n, &f) && n.counted && !strcmp(n.since, "0.9.1");
        OK(ok, "two windows: the higher counts, a finish stays, nothing is put back");
    }
    rc_day("2027-01-07 21:40", s, sizeof s); ok = !strcmp(s, "7 Jan 2027");
    rc_day("2026-12-24 00:00", s, sizeof s); ok &= !strcmp(s, "24 Dec 2026");
    rc_day("", s, sizeof s); ok &= !strcmp(s, "?");
    OK(ok, "days");
    rc_time(169500, s, sizeof s); ok = !strcmp(s, "47h 05m");
    rc_time(3599, s, sizeof s); ok &= !strcmp(s, "59m");
    rc_time(-1, s, sizeof s); ok &= !strcmp(s, "0m");
    rc_time(530000, s, sizeof s); ok &= !strcmp(s, "147h 13m");
    OK(ok, "times");
    return g_fail;
}
