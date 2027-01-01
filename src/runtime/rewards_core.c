/* Battle reward rates: the state shared by both engines (rewards.h). The engine hooks: rewards.c (1.2.0), src/v113/rewards113.c. */
#include "rewards.h"
#include "lootrate.h"
#include "rewardrate.h"
#include "interp_core.h"
#include "saves.h"
#include "testhooks.h"
#include "runtime.h"
#include "../host/settings.h"

#include <stdlib.h>
#include <string.h>

int g_reward_pct[3] = {100, 100, 100};

static int clamp_rate(int v) { return v == 0 ? 0 : v < 50 ? 50 : v > REWARD_TOP ? REWARD_TOP : v; }  /* 0 = Off (owner v0.1.5) */

void rewards_set(int exp_pct, int gil_pct, int jp_pct) {
    g_reward_pct[0] = clamp_rate(exp_pct);
    g_reward_pct[1] = clamp_rate(gil_pct);
    g_reward_pct[2] = clamp_rate(jp_pct);
}

int g_drop_pct = 100, g_steal_pct = 100;
void loot_set(int drop_pct, int steal_pct) {
    g_drop_pct = loot_pct((unsigned)loot_index(drop_pct));
    g_steal_pct = loot_pct((unsigned)loot_index(steal_pct));
}
int loot_log(void) {
    static int on = -1;
    if (on < 0) { const char *e = getenv("FFD_REWARD_LOG"); on = e && *e == '1'; }
    return on;
}
int loot_drop_hook(int t, int *roll) {
    const int v = loot_threshold(t, g_drop_pct);
    static int test = -2;  /* TEST FFD_TEST_DROP_ROLL=N: every roll for an item is N */
    if (test == -2) { const char *e = test_getenv("FFD_TEST_DROP_ROLL"); test = e ? atoi(e) : -1; }
    if (test >= 0) *roll = test;
    if (loot_log()) rt_log("loot: drop %d -> %d (%d%%), roll %d: %s\n", t, v, g_drop_pct, *roll, *roll <= v ? "an item" : "none");
    return v;
}
int loot_steal_hook(int f) {
    const int v = loot_steal(f, g_steal_pct);
    if (loot_log()) rt_log("loot: steal byte %d -> %d (%d%%)\n", f, v, g_steal_pct);
    return v;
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
    if (q <= 0) return 0;  /* Off (owner v0.1.5): the battle total does not grow */
    int v = (int)((long long)d * q / 100);
    return v < 1 ? 1 : v;
}

int g_encounter_pct = 100;
/* owner 12-19: Off, 0.5x .. 4x by 0.5x (B SETTINGS-B.md section 2: the roll is common event 262, rand(0..254) < ratio; above 255 it acts
 * as 255, nothing wraps; the largest real case is 40 x 4). The old 0.25x reads as 0.5x */
void encounter_set(int pct) { g_encounter_pct = pct == 25 ? 50 : pct >= 0 && pct <= 400 && pct % 50 == 0 ? pct : 100; }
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
/* Enemies follow your level (owner 12-23): one factor a battle, from the levels at its first hit */
static int g_follow, g_follow_pct = 100;
void follow_set(int on) { g_follow = on != 0; if (!g_follow) g_follow_pct = 100; }
int follow_on(void) { return g_follow; }
int follow_pct(int party, int enemy) {
    const int band = 4 + enemy / 10, d = party - enemy;  /* a party that fights what comes along ends a dungeon of the Prologue about 4 to 5 levels above it (estimate from the groups' EXP) */
    const int p = d > band ? 100 + (d - band) * 5 : d < -band ? 100 + (d + band) * 5 : 100;
    return party < 1 || enemy < 1 ? 100 : p > 150 ? 150 : p < 75 ? 75 : p;
}
int follow_battle(int party_sum, int heroes, int enemy) { return g_follow_pct = g_follow && heroes > 0 ? follow_pct((party_sum + heroes / 2) / heroes, enemy) : 100; }
int fight_scaled(void) { return g_difficulty != 1 || g_follow; }
int difficulty_scale_hp(int hp) {
    if (hp <= 0 || !fight_scaled()) return hp;
    long long v = (long long)hp * difficulty_hp_pct() * g_follow_pct / 10000;
    return v < 1 ? 1 : v > 999999 ? 999999 : (int)v;
}
int difficulty_scale_hit(int d) {
    if (d >= 0 || !fight_scaled()) return d;
    long long v = (long long)d * (g_difficulty == 0 ? 50 : g_difficulty == 2 ? 150 : 100) * g_follow_pct / 10000;
    return v > -1 ? -1 : v < -9999 ? -9999 : (int)v;
}

static int g_run_src, g_run_always;
void run_hold(int src, int on) { g_run_src = on ? g_run_src | src : g_run_src & ~src; }
void run_always_set(int on) { g_run_always = on != 0; }
int run_always(void) { return g_run_always; }

int g_cheat_refill = 1, g_cheat_gil = 1;
void cheats_set(int refill, int gil) { g_cheat_refill = refill != 0; g_cheat_gil = gil != 0; }
int run_active(void) { return g_run_src != 0 || g_run_always; }
int run_scale_frames(int frames) {  /* half; an odd count alternates the rounding (5 -> 2, 3, 2, ...: 2.5 a tile = exactly 2x) */
    static int odd;
    interp_core_run(frames);
    if (frames <= 1) return frames;
    if (!(frames & 1)) return frames / 2;
    odd ^= 1;
    return frames / 2 + odd;
}

/* issue #8 step guard (rewards.h) */
static struct { int valid, tested, logmap; stepguard_cell t, last; } g_sg = {0, 0, -1, {0}, {0}};
int stepguard_mode(void) {
    static int m = -1;
    if (m < 0) { const char *e = test_getenv("FFD_STEP_GUARD"); m = !e ? 2 : !strcmp(e, "off") ? 0 : !strcmp(e, "log") ? 1 : 2; }
    return m;
}
int stepguard_log_on(void) { static int l = -1; if (l < 0) l = test_getenv("FFD_STEP_LOG") != NULL; return l; }
static int same_cell(const stepguard_cell *a, const stepguard_cell *b) { return a->map == b->map && a->layer == b->layer && a->x == b->x && a->y == b->y; }
int stepguard_need_test(int skip, const stepguard_cell *cur) {
    if (skip || !g_sg.tested || cur->map != g_sg.t.map) {  /* placed (map entry, script, lock, ride): this cell is the game's, the last one gone */
        if (skip || cur->map != g_sg.t.map) g_sg.valid = 0;
        g_sg.t = *cur; g_sg.tested = 1;
        return 0;
    }
    if (same_cell(cur, &g_sg.t)) return 0;
    g_sg.t = *cur;
    return 1;
}
int stepguard_result(int result, int centred, const stepguard_cell *cur, stepguard_cell *back) {
    if (result != 1) { g_sg.last = *cur; g_sg.valid = 1; return 0; }  /* 2 = a chara there: the map itself passes */
    if (!centred) { g_sg.t.x = -100000; return 0; }  /* mid-step: tested again each frame until the step ends there */
    if (!g_sg.valid || stepguard_mode() < 2) return 0;  /* the first step after a placement: logged only */
    *back = g_sg.last;
    g_sg.t = g_sg.last;
    return 1;
}
int stepguard_log_once(int map) { if (map == g_sg.logmap) return 0; g_sg.logmap = map; return 1; }

/* level cap (rewards.h) */
int g_level_cap = 99;
int g_hp_ceiling = 9999, g_mp_ceiling = 999;  /* party max HP / MP: 32767 / 9999 with a raised cap (both engines) */
int g_lv_bound = 0x62;  /* 1.2.0 generated code (ffd_rt.h) */
void levelcap_set(int cap) { g_level_cap = cap == 150 || cap == 255 ? cap : 99; g_lv_bound = g_level_cap - 1;
    g_hp_ceiling = g_level_cap > 99 ? LEVELCAP_HP_MAX : 9999; g_mp_ceiling = g_level_cap > 99 ? LEVELCAP_MP_MAX : 999; }
int levelcap_bound(void) { return g_level_cap - 1; }

static int be16s(const uint8_t *p) { return (int16_t)(uint16_t)(p[0] << 8 | p[1]); }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void put16(uint8_t *p, int v) { p[0] = (uint8_t)((unsigned)v >> 8); p[1] = (uint8_t)v; }
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void levelcap_extend(uint8_t *dst, const uint8_t *src) {
    enum { N = 99, A = 89, B = 98 };  /* records 0..98; the slope from LV90 (index 89) to LV99 (index 98) */
    memset(dst, 0, LEVELCAP_TABLE_BYTES);
    memcpy(dst, src, 9 * (N - 1) + 11);  /* the 99 records as the game has them (record 98's threshold ends at byte 893) */
    const uint8_t *a = src + 9 * A, *b = src + 9 * B;
    /* integer slopes in 1/9 steps so both engines compute the same numbers */
    int64_t dA = (int64_t)be32(a + 7) - be32(a - 2), dB = (int64_t)be32(b + 7) - be32(b - 2);  /* the EXP deltas into LV90 / LV99 */
    for (int i = N; i < LEVELCAP_MAX; i++) {
        uint8_t *r = dst + 9 * i;
        int k = i - B;  /* levels past LV99 */
        put16(r + 2, clampi(be16s(b + 2) + (be16s(b + 2) - be16s(a + 2)) * k / (B - A), 1, 32767));
        put16(r + 4, clampi(be16s(b + 4) + (be16s(b + 4) - be16s(a + 4)) * k / (B - A), 1, 32767));
        r[6] = (uint8_t)clampi(b[6] + (b[6] - a[6]) * k / (B - A), 1, 255);
        int64_t d = dB + (dB - dA) * k / (B - A), prev = be32(r - 2);
        put32(r + 7, (uint32_t)(prev + d > 0x7fffffff ? 0x7fffffff : prev + d));
    }
}

/* Settings > Sound > Menu sounds = Off (owner 12-23): the game's cursor sound (1) and its "not possible" (3) are not reserved. The scripts play both as well, in
 * scenes, all from inside FieldClass::MoveScript: those stay (from_script). "It worked" (2), buying and selling (4) and the battle's own effects
 * (ReserveSE2) are other sounds (B 12-23) */
int menu_se_off(int id, int from_script) {
    static int log = -1;
    const int off = !g_settings.menu_sounds && (id == 1 || id == 3) && !from_script;
    if (log < 0) log = test_getenv("FFD_LOG_MENU") != NULL;
    if (log) rt_log("game sound: %d%s%s\n", id, from_script ? " (a script)" : "", off ? " left out" : "");
    return off;
}

/* owner 12-23: "How to Play" no longer opens by itself: after the opening (scenario 0, map 301, event 1, line 2) and before the next chapter's first map
 * change (scenario 1, map 200, event 1, line 104). The line before each is the sound that announces the page: it goes too. MoveEventScript has already set
 * "go on with the next line", so leaving an opcode out is as if the page had been closed at once. Every other Help page that a script opens stays, and so
 * does Help in the title and the main menu (B's HELP-SCREENS-B.md; the map files are the same in 1.1.3). TEST FFD_TEST_HOWTO=1: the page as before */
int howto_skip(int op, int scenario, int map, int event, int line) {
    if (op != 0x76 && op != 0x36) return 0;
    const int at = event != 1 ? -1 : scenario == 0 && map == 301 ? 2 : scenario == 1 && map == 200 ? 104 : -1;
    const int skip = line == (op == 0x76 ? at : at - 1) && at >= 0 && !test_getenv("FFD_TEST_HOWTO");
    if (op == 0x76) rt_log("help: a script opens Help (scenario %d, map %d, event %d, line %d)%s\n", scenario, map, event, line, skip ? ": How to Play, left out" : "");
    return skip;
}

void (*battle_ended_note)(unsigned, unsigned, int);
unsigned battles_ended;
int test_battle_hp(int foe, int full) {
    static int pct[2] = {-1, -1};
    if (pct[0] < 0) { const char *e = test_getenv("FFD_TEST_BATTLE_HP"); if (!e || sscanf(e, "%d,%d", &pct[0], &pct[1]) != 2) pct[0] = pct[1] = 0; }
    const int p = pct[!foe];
    return p <= 0 || p >= 100 || full <= 0 ? 0 : full / 100 * p + full % 100 * p / 100 + !(full / 100 * p + full % 100 * p / 100);
}
void battle_ended(unsigned result, unsigned flags, int next) {  /* rewards.h */
    battles_ended++;
    if (result & BATTLE_LOST) saves_over(next == BATTLE_NEXT_FIELD ? SAVES_ON : SAVES_OVER);  /* limited saving */
    rt_log("battle end: %s%s%s%s, result %#x flags %#x, next mode %d%s\n", result & BATTLE_WON ? "won" : "", result & BATTLE_LOST ? "lost" : "", result & BATTLE_ESCAPED ? "escaped" : "",
           result & (BATTLE_WON | BATTLE_LOST | BATTLE_ESCAPED) ? "" : "none", result, flags, next, result & BATTLE_LOST && next != BATTLE_NEXT_FIELD ? ": GAME OVER" : "");
    if (battle_ended_note) battle_ended_note(result, flags, next);
}
