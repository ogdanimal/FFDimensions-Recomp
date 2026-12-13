/* Fast-forward (gen 13; docs/NOTES.md "Fast-forward") and battle speed (12-11, src/runtime/battle_speed.c), shared by the 1.2.0 and
 * 1.1.3 engines (plain C, engine parts in ff.h).
 *
 * The game paces its 30 Hz logic on clock_gettime (docs/decomp/TIMING.md), so the engine's clock_gettime adds rt_ff_offset_ns(),
 * which grows (rate - 100) / 100 times as fast as real time. rate (percent) = the held fast-forward speed (or 100) times the battle
 * speed while a battle is on (or 100), at most 400. Untouched (0) until the first change, so a run that never speeds up reads the
 * clocks exactly as before. Past 2x the engine's render loop runs render (k+1)/2 times per host frame (k = rt_ff_factor(), the rate
 * rounded up) and draws only the last. Play time (saved) is scaled back to real time around each render (rt_ff_render_begin / _end).
 * The music does not speed up: audio_duck fades the mixed output out while fast-forward is HELD; battle speed keeps the sound. */
#include "win32.h"  /* pthread mutex on Windows */
#include "ff.h"
#ifndef _WIN32
#include <pthread.h>
#endif

void rt_log(const char *fmt, ...);
void audio_duck(int on);

static int g_ff_speed = 2, g_hold, g_battle_pct = 100, g_rate = 100, g_ff_used;
static int64_t g_ff_acc, g_ff_anchor;  /* ns: offset so far; reference time of the last rate change */
/* rate / anchor / offset change together on the main thread and are read by every clock_gettime of the game, also on its other
 * threads (1.1.3 decoder): one lock so a reader never sees a new rate with an old anchor (Fable review 3.5) */
static pthread_mutex_t g_ff_lock = PTHREAD_MUTEX_INITIALIZER;

static void set_rate(void) {
    int r = (g_hold ? g_ff_speed * 100 : 100) * g_battle_pct / 100;
    if (r > 400) r = 400;
    if (r == g_rate) return;
    pthread_mutex_lock(&g_ff_lock);
    int64_t now = ff_eng_ref_ns();  /* inside the lock: the clock never steps back */
    if (g_ff_used) g_ff_acc += (int64_t)(g_rate - 100) * (now - g_ff_anchor) / 100;
    g_ff_anchor = now;
    g_rate = r;
    __atomic_store_n(&g_ff_used, 1, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&g_ff_lock);
}

void rt_ff_set_speed(int k) { g_ff_speed = k < 2 ? 2 : k > 4 ? 4 : k; }


void rt_ff_hold(int on) {
    on = on != 0;
    if (on == g_hold) return;
    g_hold = on;
    set_rate();
    audio_duck(on);  /* the music does not speed up (the host mixes in real time): silence it rather than skip */
    int64_t pt;
    rt_log("fast-forward %s (x%d, clock x%d.%02d), play time %d ms\n", on ? "on" : "off", on ? g_ff_speed : 1, g_rate / 100, g_rate % 100,
           ff_eng_playtime(&pt) ? (int)pt : -1);
}

/* owner 12-13 (issue #4): Settings > Controls > Fast-forward mode. Hold (default): the input holds it, as before. Toggle: each press
 * (Tab, the right trigger, the touch FF button) turns it on or off; the release does nothing. A pause (focus loss, F1, background) still
 * calls rt_ff_hold(0), so a toggled fast-forward ends there too. */
static int g_ff_toggle;
void rt_ff_set_mode(int toggle) { g_ff_toggle = toggle != 0; }
void rt_ff_press(int on) {
    if (!g_ff_toggle) { rt_ff_hold(on); return; }
    if (on) rt_ff_hold(!g_hold);
}
int rt_ff_active(void) { return g_hold; }

/* battle speed: pct while a battle is on, 100 otherwise (battle_speed.c, once per host frame) */
void rt_ff_battle(int pct) {
    if (pct == g_battle_pct) return;
    g_battle_pct = pct;
    set_rate();
    rt_log("battle speed: x%d.%02d (clock x%d.%02d)\n", pct / 100, pct % 100, g_rate / 100, g_rate % 100);
}

int rt_ff_factor(void) { return (g_rate + 99) / 100; }

/* added to every clock the game reads */
int64_t rt_ff_offset_ns(void) {
    if (!__atomic_load_n(&g_ff_used, __ATOMIC_ACQUIRE)) return 0;  /* never sped up: the old clock path, no lock */
    pthread_mutex_lock(&g_ff_lock);
    int64_t now = ff_eng_ref_ns();
    int64_t o = g_ff_acc + (int64_t)(g_rate - 100) * (now - g_ff_anchor) / 100;
    pthread_mutex_unlock(&g_ff_lock);
    return o;
}

/* play time adds the game clock's step: keep it in real time while sped up (remainder carried) */
static int64_t g_pt_before;
static int g_pt_rem;
void rt_ff_render_begin(void) {
    int64_t pt;
    g_pt_before = ff_eng_playtime(&pt) ? pt : 0;
}
void rt_ff_render_end(void) {
    int64_t pt;
    if (g_rate <= 100 || !ff_eng_playtime(&pt)) return;
    int64_t d = pt - g_pt_before;
    /* only the game's own steps are scaled: GameClass::run adds the clock time since its last call when it is 1..999 ms (TIMING.md
     * "Play time"), so anything bigger is the game loading a value (title Resume, the load menu: the save's hours) and stays as it is
     * (Fable review 2.1). 999, not less: a slow render at x4 (> 125 ms) is still a clock step the game counts */
    if (d <= 0 || d > 999) return;
    int64_t real = (d * 100 + g_pt_rem) / g_rate;
    g_pt_rem = (int)((d * 100 + g_pt_rem) % g_rate);
    ff_eng_set_playtime(g_pt_before + real);
}
