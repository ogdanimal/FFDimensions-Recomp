/* the finger's way to the game (src/host/touchq.c) against a made-up game that looks once in a step, as MtxTouchPanel does (0x37f7bc notes, 0x37f858 looks).
 * cc -std=gnu11 -Wall -o t tools/ci/touchq-test.c && ./t */
#include <stdarg.h>
#include <stdio.h>
double padui_menu_off_touch(void);
void ctrlui_hide_pad(int on);
void rt_log(const char *f, ...);
#define FFD_TOUCHQ_TEST 1
#include "../../src/host/touchq.c"
double padui_menu_off_touch(void) { return 0; }
void ctrlui_hide_pad(int on) { (void)on; }
static char said[4000];
static int lines;
void rt_log(const char *f, ...) { va_list a; va_start(a, f); const size_t n = strlen(said); vsnprintf(said + n, sizeof said - n, f, a); va_end(a); lines++; }
static int bad, n;
#define OK(c, ...) do { n++; if (!(c)) { bad++; printf("FAIL %s: ", #c); printf(__VA_ARGS__); printf("\n"); } } while (0)
static struct { int fresh, noted, held; float x; int presses, releases, steps_held; float seen[64]; int nseen; } P;
static void deliver(int action, float x, float y) { (void)y; if (action == 2) P.noted = 0; else { P.x = x; if (!action) P.noted = P.fresh = 1; } }
static int peek(void) { return (P.fresh ? TOUCHQ_NEW : 0) | (P.held ? TOUCHQ_HELD : 0); }
static void step(void) {
    if (P.noted) { if (!P.held && P.fresh) P.presses++; P.held = 1; P.steps_held++; if (P.nseen < 64) P.seen[P.nseen++] = P.x; }
    else { if (P.held) P.releases++; P.held = 0; }
    P.fresh = 0;
}
static void reset(void) { P.noted = P.fresh = P.held = 0; }
static void begin(int with_look) { memset(&P, 0, sizeof P); touchq_clear(); g_reset_due = 0; g_up_out = 0; g_down_ms = 0; g_known = g_waits = g_blind = 0; g_l.press = g_l.up = 0; touchq_set_look(with_look ? peek : NULL); touchq_set_reset(reset); }
/* frames of `ms` each; a step of the game every `every` frames, the first one after `first` */
static uint64_t run(uint64_t t, int ms, int frames, int first, int every) { for (int i = 0; i < frames; i++) { touchq_flush(t, deliver); if (i >= first && (i - first) % every == 0) step(); t += (uint64_t)ms; } return t; }
int main(void) {
    for (int first = 0; first < 4; first++) {
        begin(1); touchq_push(0, 5, 5); touchq_push(2, 5, 5); run(1000, 16, 30, first, 2);
        OK(P.presses == 1 && P.releases == 1, "60 frames a second, first step after %d frames: %d presses, %d releases", first, P.presses, P.releases);
        begin(1); touchq_push(0, 5, 5); touchq_push(2, 5, 5); run(1000, 66, 30, first, 2);
        OK(P.presses == 1 && P.releases == 1, "15 frames a second, first step after %d: %d presses, %d releases", first, P.presses, P.releases);
    }
    begin(1); touchq_push(0, 5, 5); touchq_push(2, 5, 5); run(1000, 16, 200, 12, 2);
    OK(P.presses == 1 && P.releases == 1 && P.steps_held <= 2, "the game hangs for 0.2 s: one tap (%d, %d), not a long press (%d steps)", P.presses, P.releases, P.steps_held);
    begin(1); touchq_push(0, 5, 5); touchq_push(2, 5, 5); run(1000, 16, 200, 120, 2);
    OK(P.presses == 0, "the game loads for two seconds: a tap from its beginning does nothing afterwards (%d)", P.presses);
    /* a load, and somebody taps every 0.2 s (50 ms each), on and on while it lasts */
    for (int ms = 16; ms <= 64; ms += 16) for (int load = 1000; load <= 3000; load += 1000) for (int shift = 0; shift < 200; shift += 25) {
        int last = 0;
        begin(1);
        for (int t = 0; t < load + 2000; t += ms) {
            for (int at = shift; at < load; at += 200) for (int up = 0; up < 2; up++) if (at + 50 * up > t - ms && at + 50 * up <= t) touchq_push(up ? 2 : 0, 5, 5);
            touchq_flush((uint64_t)(5000 + t), deliver);
            const int was = P.presses;
            if (t >= load && (t / ms) % 2 == 0) step();
            if (P.presses > was) last = t - load;
        }
        const int sure = P.presses <= 2 && last <= 300 && !P.held && !P.noted && !g_qn;
        OK(sure, "a load of %d ms, %d ms a frame, taps from %d ms: %d presses afterwards, the last %d ms after it, finger %d, %d left", load, ms, shift, P.presses, last, P.held, g_qn);
    }
    /* the finger is still down when the load is over */
    for (int down = 100; down < 1500; down += 100) {
        begin(1); touchq_push(0, 1, 5); touchq_push(2, 1, 5);
        uint64_t t = run(1000, 16, down / 16, 9999, 2);
        touchq_push(0, 7, 5); t = run(t, 16, (1600 - down) / 16, 9999, 2); run(t, 16, 20, 0, 2);
        OK(P.held && P.x == 7, "a finger put down %d ms into a load and still there counts as held (%d, at %.0f)", down, P.held, (double)P.x);
        touchq_push(2, 7, 5); run(t + 320, 16, 20, 0, 2);
        OK(!P.held && !g_qn, "and its release comes (%d, %d left)", P.held, g_qn);
    }
    /* the finger was down before the load and goes up in it */
    begin(1); touchq_push(0, 5, 5); run(1000, 16, 4, 0, 2); touchq_push(2, 5, 5); touchq_push(0, 6, 5); touchq_push(2, 6, 5); run(1064, 16, 100, 9999, 2); run(2664, 16, 20, 0, 2);
    OK(!P.held && !g_qn && P.releases == 1, "a release within a load is not lost (%d held, %d releases)", P.held, P.releases);
    /* after a load a quick tap waits for the game again */
    begin(1); touchq_push(0, 5, 5); touchq_push(2, 5, 5); run(1000, 16, 60, 9999, 2); run(1960, 16, 10, 0, 2); { const int was = P.presses; touchq_push(0, 5, 5); touchq_push(2, 5, 5); run(2120, 66, 12, 1, 2); OK(P.presses == was + 1, "after a load the next quick tap counts (%d)", P.presses - was); }
    begin(0); touchq_push(0, 5, 5); touchq_push(2, 5, 5); run(1000, 16, 200, 120, 2);
    OK(P.presses == 0, "the test finds the old fault: without a look that tap is lost (%d)", P.presses);
    for (int first = 0; first < 3; first++) for (int ms = 7; ms < 105; ms += 7) {
        begin(1); for (int i = 0; i < 2; i++) { touchq_push(0, 5, 5); touchq_push(2, 5, 5); }
        run(1000, ms, 80, first, 2);
        OK(P.presses == 2 && P.releases == 2, "two quick taps at %d ms a frame, first step %d: %d, %d", ms, first, P.presses, P.releases);
    }
    begin(1); touchq_push(0, 1, 5);
    uint64_t t = run(1000, 16, 4, 0, 2);
    for (int i = 2; i <= 20; i++) { touchq_push(1, (float)i, 5); t = run(t, 16, 2, 0, 2); }
    touchq_push(2, 20, 5); run(t, 16, 6, 0, 2);
    int up = 1; for (int i = 1; i < P.nseen; i++) up &= P.seen[i] >= P.seen[i - 1];
    OK(P.presses == 1 && P.releases == 1 && P.nseen >= 20 && up && P.seen[P.nseen - 1] == 20, "a drag is one press, step by step (%d places)", P.nseen);
    begin(1); touchq_push(0, 0, 5); for (int i = 1; i < 2000; i++) touchq_push(1, (float)i, 5); touchq_push(2, 2000, 5); run(1000, 16, 40, 10, 2);
    OK(P.presses == 1 && P.releases == 1 && P.x == 1999, "a long drag while the game stands still: its release is not lost (%d, %d, at %.0f)", P.presses, P.releases, (double)P.x);
    begin(1); touchq_push(0, 5, 5); t = run(1000, 16, 3, 0, 2); touchq_cancel(); t = run(t, 16, 4, 0, 2);
    OK(P.presses == 1 && P.releases == 0, "a cancelled press ends without a release (%d)", P.releases);
    touchq_push(0, 5, 5); touchq_push(2, 5, 5); run(t, 16, 20, 1, 2);
    OK(P.presses == 2 && P.releases == 1, "and the next tap counts (%d, %d)", P.presses, P.releases);
    OK(!lines, "nothing is written without FFD_LOG_TOUCH (%d lines)", lines);
    g_log = 1;
    #define SAYS(w) OK(strstr(said, w), "the log should say '%s', it says: %s", w, said)
    said[0] = 0; begin(1); for (int i = 0; i < 2; i++) { touchq_push(0, 5, 5); touchq_push(2, 5, 5); } run(1000, 63, 20, 1, 2);
    SAYS("press at 1000 ms: the game looked after 126 ms\n"); SAYS("release at 1126 ms: the game looked after 126 ms, the next press waited for it\n"); SAYS("press at 1252 ms: the game looked after 126 ms\n"); OK(!strstr(said, "not seen"), "both were seen: %s", said);
    said[0] = 0; begin(1); touchq_push(0, 5, 5); touchq_push(2, 5, 5); run(1000, 16, 60, 9999, 2);
    SAYS("press at 1000 ms: not seen, let go after "); OK(!strstr(said, "looked"), "nobody looked: %s", said);
    printf("%d checks, %d bad\n", n, bad);
    return bad != 0;
}
