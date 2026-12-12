/* Battle reward rates: the state shared by both engines (rewards.h). The engine hooks: rewards.c (1.2.0), src/v113/rewards113.c. */
#include "rewards.h"

int g_reward_pct[3] = {100, 100, 100};

static int clamp_rate(int v) { return v < 50 ? 50 : v > 400 ? 400 : v; }

void rewards_set(int exp_pct, int gil_pct, int jp_pct) {
    g_reward_pct[0] = clamp_rate(exp_pct);
    g_reward_pct[1] = clamp_rate(gil_pct);
    g_reward_pct[2] = clamp_rate(jp_pct);
}

int rewards_active(void) { return g_reward_pct[0] != 100 || g_reward_pct[1] != 100 || g_reward_pct[2] != 100; }

int rewards_scale_pct(int p, int q) {
    if (p <= 0) return p;
    long long v = (long long)p * q / 100;
    return v < 1 ? 1 : v > 100000 ? 100000 : (int)v;
}

/* below 1x the game adds the full reward (its percentage untouched) and the battle total's increase d becomes d * q / 100, at least 1
 * when d > 0 (owner: a non-zero reward stays non-zero); above 1x the percentage itself is scaled, so the game's own caps apply */
int rewards_below_increase(int d, int q) {
    if (d <= 0 || q >= 100) return d;
    int v = (int)((long long)d * q / 100);
    return v < 1 ? 1 : v;
}

int g_encounter_pct = 100;
void encounter_set(int pct) { g_encounter_pct = pct == 50 || pct == 25 || pct == 0 ? pct : 100; }
int encounter_scale(int ratio) {  /* Fable 2.3: a non-zero ratio stays at least 1 at 0.5x / 0.25x (only Off gives 0) */
    if (g_encounter_pct == 100 || ratio <= 0) return ratio;
    if (g_encounter_pct == 0) return 0;
    int v = (int)((long long)ratio * g_encounter_pct / 100);
    return v < 1 ? 1 : v;
}

int g_invincible;
void invincible_set(int on) { g_invincible = on != 0; }

int g_difficulty = 1;
void difficulty_set(int d) { g_difficulty = d == 0 || d == 2 ? d : 1; }
int difficulty_hp_pct(void) { return g_difficulty == 0 ? 75 : g_difficulty == 2 ? 150 : 100; }
int difficulty_scale_hp(int hp) {
    if (hp <= 0 || g_difficulty == 1) return hp;
    long long v = (long long)hp * difficulty_hp_pct() / 100;
    return v < 1 ? 1 : v > 999999 ? 999999 : (int)v;
}
int difficulty_scale_hit(int d) {
    if (d >= 0 || g_difficulty == 1) return d;
    long long v = (long long)d * (g_difficulty == 0 ? 50 : 150) / 100;
    return v > -1 ? -1 : v < -9999 ? -9999 : (int)v;
}

static int g_run_src, g_run_always;
void run_hold(int src, int on) { g_run_src = on ? g_run_src | src : g_run_src & ~src; }
void run_always_set(int on) { g_run_always = on != 0; }
int run_active(void) { return g_run_src != 0 || g_run_always; }
int run_scale_frames(int frames) {  /* half; an odd count alternates the rounding (5 -> 2, 3, 2, ...: 2.5 a tile = exactly 2x) */
    static int odd;
    if (frames <= 1) return frames;
    if (!(frames & 1)) return frames / 2;
    odd ^= 1;
    return frames / 2 + odd;
}
