/* Battle reward rates, the 1.1.3 engine side (src/runtime/rewards.h). Call hooks on BattleClass::AddEnemyDropData 0x92525 (per defeated
 * enemy: EXP, Gil, AP = JP) and AddDropExp / Gil / AP 0x92765 / 0x927a9 / 0x927ed. Each reads GameClass+0x15d8c / 90 / 94 (a percentage,
 * 100 in play; 1.2.0: +0x169d4) as total += n * pct / 100, capped. We set those to pct * rate / 100 for the one call, run the body and
 * restore them. Installed with every look and widescreen setting (enhance113_install calls it first); at 1x the hook only returns. */
#include "g32.h"
#include "proto_game.h"
#include "../runtime/rewards.h"
#include "../runtime/lootrate.h"
#include "../runtime/runtime.h"
#include "../runtime/bstnote.h"
#include "../runtime/interp_core.h"
#include "../runtime/savelimit.h"
#include "../runtime/sheetahead.h"
#include "../gfx/gl1.h"
#include "../runtime/testhooks.h"

#include <stdlib.h>

#define RATE_OFF 0x15d8cu
#define PARTY_END 0x2700u  /* party BTLACTs +0x180 + i * 0x780 (5 slots), enemies from +0x2700 */

static gaddr game_class(void) {  /* *(*g_myApplet), g_myApplet at 1.1.3 vaddr 0x28c808 */
    gaddr app = gld32(IMG32(0x28c808));
    return app ? gld32(app) : 0;
}

static int hk_reward(g32 *c, gaddr pc, void *u) {
    static int inside, logged, tlog = -1;
    (void)u;
    if (tlog < 0) { const char *e = getenv("FFD_REWARD_LOG"); tlog = e && *e == '1'; }  /* tests: the totals after every call, 1x too */
    if ((pc | 1u) == IMG32(0x92525) && !inside && gld32(c->r[1] + 0x10) == 1) bst_beaten((int)gld32(c->r[1] + 0xc));
    if (inside || (!rewards_active() && !tlog)) return G32_HOOK_CONTINUE;
    gaddr gc = game_class(), battle = c->r[0];
    if (!gc) return G32_HOOK_CONTINUE;
    int keep[3];
    for (int i = 0; i < 3; i++) {
        keep[i] = (int)gld32(gc + RATE_OFF + 4u * i);
        if (g_reward_pct[i] > 100) gst32(gc + RATE_OFF + 4u * i, (uint32_t)rewards_scale_pct(keep[i], g_reward_pct[i]));
    }
    int t0[3];
    for (int i = 0; i < 3; i++) t0[i] = (int)gld32(battle + 0x73ac + 4u * i);  /* BattleClass+0x73ac / b0 / b4: EXP / Gil / AP */
    if (!logged) {
        g32_log("rewards: %#x with exp %d%% gil %d%% ap %d%% (the game's own rates %d / %d / %d)\n", (unsigned)pc, g_reward_pct[0],
                g_reward_pct[1], g_reward_pct[2], keep[0], keep[1], keep[2]);
        logged = 1;
    }
    uint32_t a[4] = {c->r[0], c->r[1], c->r[2], c->r[3]};
    inside = 1;
    c->r[0] = (uint32_t)g32_call(c, pc | 1u, 2, a);  /* the game's own body (Thumb) */
    inside = 0;
    for (int i = 0; i < 3; i++) {
        gst32(gc + RATE_OFF + 4u * i, (uint32_t)keep[i]);
        if (g_reward_pct[i] < 100)
            gst32(battle + 0x73ac + 4u * i, (uint32_t)(t0[i] + rewards_below_increase((int)gld32(battle + 0x73ac + 4u * i) - t0[i], g_reward_pct[i])));
    }
    if (tlog) g32_log("rewards: after %#x: battle exp %d gil %d ap %d\n", (unsigned)pc, (int)gld32(battle + 0x73ac), (int)gld32(battle + 0x73b0),
                      (int)gld32(battle + 0x73b4));
    return G32_HOOK_RETURN;
}

/* FieldClass::GetReferenceMap(field, kind, a, b) 0xb5891: (a, b) = (0, 0) = the map's encounter ratio (1.2.0 0x3cf588, rewards.h) */
static int hk_encounter(g32 *c, gaddr pc, void *u) {
    static int inside, tlog = -1;
    (void)u;
    if (tlog < 0) { const char *e = getenv("FFD_ENCOUNTER_LOG"); tlog = e && *e == '1'; }
    if (inside || c->r[2] != 0 || c->r[3] != 0 || (g_encounter_pct == 100 && !tlog)) return G32_HOOK_CONTINUE;
    uint32_t a[4] = {c->r[0], c->r[1], c->r[2], c->r[3]};
    inside = 1;
    int r = (int)g32_call(c, pc | 1u, 4, a);
    inside = 0;
    int v = encounter_scale(r);
    if (tlog) g32_log("encounter: ratio %d -> %d (rate %d%%)\n", r, v, g_encounter_pct);
    c->r[0] = (uint32_t)v;
    return G32_HOOK_RETURN;
}

/* BattleClass::ReflectionDamageOne(battle, BTLACT&) 0x96585: HP += pending (+0xc4 + +0xc8); Invincible (src/runtime/rewards.h, 1.2.0 0x3a2904).
 * Party BTLACTs +0x180 + i * 0x780, enemies from +0x2700; the lose byte (losing continues the story) is BattleClass+0x737c bit 1. */
static int hk_damage(g32 *c, gaddr pc, void *u) {
    static int tlog = -1, told;
    (void)pc; (void)u;
    if (tlog < 0) { const char *e = getenv("FFD_DAMAGE_LOG"); tlog = e && *e == '1'; }
    if (!g_invincible && !tlog) return G32_HOOK_CONTINUE;
    gaddr b = c->r[0], t = c->r[1];
    int pend = (int)gld32(t + 0xc4) + (int)gld32(t + 0xc8), lose_ok = (gld32(b + 0x737c) & 2) != 0;
    int party = t - b >= 0x180 && t - b < PARTY_END;
    if (tlog && pend) g32_log("damage: target +%#x %s pending %d hp %d slot %d lose-continues %d\n", (unsigned)(t - b), party ? "party" : "enemy",
                              pend, (int)gld32(t + 0x2c), (int)gld32(t + 4), lose_ok);
    if (g_invincible && party) {
        if (lose_ok) {
            if (!told && pend < 0) { g32_log("invincible: off in this battle (losing continues the story)\n"); told = 1; }
            return G32_HOOK_CONTINUE;
        }
        if (pend < 0) { gst32(t + 0xc4, 0); gst32(t + 0xc8, 0); }
        uint32_t add = gld32(t + 0xdc) | gld32(t + 0xe0);
        if (tlog && (add & INVINCIBLE_STATUS_MASK || gld32(t + 0xb8) & 0x10000))
            g32_log("invincible: blocked status %#x / instant death %d on +%#x\n", add & INVINCIBLE_STATUS_MASK, (gld32(t + 0xb8) >> 16) & 1, (unsigned)(t - b));
        gst32(t + 0xdc, gld32(t + 0xdc) & ~INVINCIBLE_STATUS_MASK);  /* the pending ADD word (AddStatus); 1.2.0 +0xe0 / +0xe4 */
        gst32(t + 0xe0, gld32(t + 0xe0) & ~INVINCIBLE_STATUS_MASK);
        gst32(t + 0xb8, gld32(t + 0xb8) & ~0x10000u);  /* the instant-death flag */
    }
    return G32_HOOK_CONTINUE;
}

/* the bestiary (runtime/bstnote.h; rewards.c who_is_there): slots 5 .. 12, +0xc the monster, +0xb8 bit 26 = it began hidden, +0x5f8 what is drawn: byte +0x76 (BSC_SetDrawFlag 0x9d41c) */
static unsigned g_test_hp;  /* as in rewards.c */
static void test_hp(gaddr b) {
    for (uint32_t i = 0; i < 13; i++) {
        const gaddr e = b + 0x180u + 0x780u * i;
        const int hp = gld8(e) && !(g_test_hp >> i & 1) && (int)gld32(e + 0x2c) > 0 ? test_battle_hp(gld32(e + 0x10) == 1, (int)gld32(e + 0x28)) : 0;
        if (hp) { gst32(e + 0x2c, (uint32_t)hp); g_test_hp |= 1u << i; }
    }
}
static void who_is_there(gaddr b) {
    for (uint32_t i = 5; i < 13; i++) {
        const gaddr e = b + 0x180u + 0x780u * i, o = gld32(e + 0x5f8);
        if (gld8(e) && gld32(e + 0x10) == 1) bst_saw((int)gld32(e + 0xc), gld32(e + 0xb8) >> 26 & 1, o && gld8(o + 0x76), (int)gld32(e + 0x2c), (int)gld32(e + 0x28));
    }
}
int rt_battle_look(void) {
    const gaddr gc = game_class();
    if (!gc || gld32(gc + 0x166dcu) != 4) return 0;
    test_hp(gc + 0x40518u);
    who_is_there(gc + 0x40518u);
    bst_battle(BST_GOES_ON);
    return 1;
}  /* rewards.c */
static void hk_battle_end(g32 *c, gaddr pc, void *u) { (void)pc; (void)u; who_is_there(c->r[5]); bst_ended(gld32(c->r[5] + 0x7394), (int)gld32(c->r[5] + 0x8010)); battle_ended(gld32(c->r[5] + 0x7394), gld32(c->r[5] + 0x737c), (int)c->r[1]); }  /* EndBattle: r5 = the battle, r1 = the mode after it */
static int hk_dead(g32 *c, gaddr pc, void *u) {  /* BattleClass::DeadBtlCharacter 0x83795: any KO path; 1.2.0 0x389d34 */
    (void)pc; (void)u;
    gaddr b = c->r[0], t = c->r[1];
    if (!g_invincible || t - b < 0x180 || t - b >= PARTY_END || (gld32(b + 0x737c) & 2)) return G32_HOOK_CONTINUE;
    g32_log("invincible: KO of party +%#x blocked\n", (unsigned)(t - b));
    if ((int)gld32(t + 0x2c) < 1) gst32(t + 0x2c, 1);
    gst32(t + 0xb0, gld32(t + 0xb0) & ~INVINCIBLE_STATUS_MASK);
    return G32_HOOK_RETURN;
}

static int hk_slow(g32 *c, gaddr pc, void *u) {  /* BattleClass::AddSlowlyStone 0x83f55 (1.2.0 0x38a760, rewards.c slow_hook): party stone step sets
                                                  * Petrify itself (counter +0x1ec >= 20), no KO call: Invincible removes Slow Petrify, returns 0 */
    (void)pc; (void)u;
    gaddr b = c->r[0], t = c->r[1];
    if (!g_invincible || t - b < 0x180 || t - b >= PARTY_END || (gld32(b + 0x737c) & 2)) return G32_HOOK_CONTINUE;
    if (gld32(t + 0xb0) & 0x100) g32_log("invincible: slow petrify of party +%#x removed\n", (unsigned)(t - b));
    gst32(t + 0xb0, gld32(t + 0xb0) & ~0x100u);
    gst32(t + 0x1ec, 0);
    c->r[0] = 0;
    return G32_HOOK_RETURN;
}

/* ---- difficulty (src/runtime/rewards.h, owner 12-12; 1.2.0 rewards.c hit_hook). InitBtlStatus 0x90691 (a new battle), SetNormalPhysicAttack 0x94071,
 * SetNormalMagicAttack 0x947d3, SetMagicDamage 0x957b9 (r0 battle, r1 attacker, r2 target): after the outermost one, an enemy -> party change of
 * the target's display / pending HP (+0xc4, read by the damage popup) is scaled; the enemies' HP (max +0x28, current +0x2c) once per battle
 * before its first hit. BTLACT side +0x10 (0 party, 1 enemy), slots +0x180 + i * 0x780 (13); battles meant to be lost (+0x737c bit 1) stay. */
static int g_diff_done, g_hit_depth;
static int hk_battle_init(g32 *c, gaddr pc, void *u) { (void)pc; (void)u; g_diff_done = 0; g_test_hp = 0; who_is_there(c->r[0]); bst_battle(BST_BEGINS); return G32_HOOK_CONTINUE; }
static void diff_battle_start(gaddr b) {
    if (g_diff_done) return;
    g_diff_done = 1;
    follow_battle(0, 0, 0);
    if (gld32(b + 0x737c) & 2) { g32_log("difficulty: not in this battle (losing continues the story)\n"); return; }
    int n = 0, sum = 0, heroes = 0, top = 0;
    for (int i = 0; i < 13; i++) {  /* +0x24 = the level */
        gaddr e = b + 0x180u + 0x780u * (uint32_t)i;
        if (!gld8(e) || (int)gld32(e + 0x28) <= 0) continue;
        if (gld32(e + 0x10) == 1) top = (int)gld32(e + 0x24) > top ? (int)gld32(e + 0x24) : top;
        else if (gld32(e + 0x10) == 0) sum += (int)gld32(e + 0x24), heroes++;
    }
    const int pct = follow_battle(sum, heroes, top);
    if (follow_on()) g32_log("enemies follow your level: %d heroes, levels %d together, enemies %d: %d%%\n", heroes, sum, top, pct);
    for (int i = 0; i < 13; i++) {
        gaddr e = b + 0x180u + 0x780u * (uint32_t)i;
        if (gld32(e + 0x10) != 1 || (int)gld32(e + 0x28) <= 0) continue;
        gst32(e + 0x28, (uint32_t)difficulty_scale_hp((int)gld32(e + 0x28)));
        gst32(e + 0x2c, (uint32_t)difficulty_scale_hp((int)gld32(e + 0x2c)));
        n++;
    }
    g32_log("difficulty: %s, %d enemies' HP x%d%%\n", g_difficulty == 1 ? "normal" : g_difficulty ? "hard" : "easy", n, difficulty_hp_pct());
}
/* Fable N20 (B57; 1.2.0 rewards.c setparam_hook): BattleClass::BSC_SetParamValue(battle, param, value) 0x9cb5d. After the first hit, a
 * battle script's max HP (param 3) for an enemy is scaled like the start (Tobikage, s9 f179); HP (param 5) never. Target battler
 * [battle + 0x7630 + [battle + 0x7614] * 0x2c]. */
static int hk_setparam(g32 *c, gaddr pc, void *u) {
    static int tlog = -1;
    (void)pc; (void)u;
    if (tlog < 0) { const char *e = getenv("FFD_DIFF_LOG"); tlog = e && *e == '1'; }
    if (tlog && ((int32_t)c->r[1] == 3 || (int32_t)c->r[1] == 5))  /* tests: every script write of a max HP / HP */
        g32_log("bsc: param %d = %d for battler %u (scaled %d)\n", (int32_t)c->r[1], (int32_t)c->r[2], gld32(c->r[0] + 0x7630u + gld32(c->r[0] + 0x7614u) * 0x2cu), g_diff_done);
    if (!fight_scaled() || !g_diff_done || (int32_t)c->r[1] != 3) return G32_HOOK_CONTINUE;
    gaddr b = c->r[0];
    if (gld32(b + 0x737c) & 2) return G32_HOOK_CONTINUE;
    uint32_t i = gld32(b + 0x7630u + gld32(b + 0x7614u) * 0x2cu);
    if (i >= 13 || gld32(b + 0x180u + 0x780u * i + 0x10) != 1) return G32_HOOK_CONTINUE;  /* enemies only */
    int v = (int32_t)c->r[2], s = v > 1 ? difficulty_scale_hp(v) : v;
    if (s != v) g32_log("difficulty: battle script max HP of enemy %u: %d -> %d\n", i, v, s);
    c->r[2] = (uint32_t)s;
    return G32_HOOK_CONTINUE;  /* the game's body runs with the scaled value */
}
/* the drop and steal rates (src/runtime/lootrate.h) */
static int hk_drop(g32 *c, gaddr pc, void *u) {  /* cmp r4, r0 (the roll) */
    int roll = (int)c->r[0];
    (void)pc; (void)u;
    c->r[4] = (uint32_t)loot_drop_hook((int)c->r[4], &roll);
    c->r[0] = (uint32_t)roll;
    return G32_HOOK_CONTINUE;
}
static int hk_steal(g32 *c, gaddr pc, void *u) {  /* BSC_GetParamValue(battle, BTLACT&, what) */
    static int inside;
    (void)u;
    if (inside || (int)c->r[2] != LOOT_ASK_STEAL || (g_steal_pct == 100 && !loot_log())) return G32_HOOK_CONTINUE;
    uint32_t a[4] = {c->r[0], c->r[1], c->r[2], c->r[3]};
    inside = 1;
    const int v = (int)g32_call(c, pc | 1u, 3, a);  /* the game's own body (Thumb) */
    inside = 0;
    c->r[0] = (uint32_t)loot_steal_hook(v);
    return G32_HOOK_RETURN;
}
static int hk_hit(g32 *c, gaddr pc, void *u) {
    static int tlog = -1;
    (void)u;
    if (tlog < 0) { const char *e = getenv("FFD_DIFF_LOG"); tlog = e && *e == '1'; }
    if (!fight_scaled() || g_hit_depth) return G32_HOOK_CONTINUE;
    gaddr b = c->r[0], a = c->r[1], t = c->r[2];
    diff_battle_start(b);
    int t0 = (int)gld32(t + 0xc4), a0 = (int)gld32(a + 0xc4);
    uint32_t args[6] = {c->r[0], c->r[1], c->r[2], c->r[3], gld32(c->r[13]), gld32(c->r[13] + 4)};  /* SetNormalMagicAttack has 5 args */
    g_hit_depth = 1;
    c->r[0] = (uint32_t)g32_call(c, pc | 1u, 6, args);  /* the game's own body (Thumb) */
    g_hit_depth = 0;
    if (!(gld32(b + 0x737c) & 2)) {
        gaddr who[2] = {t, a}, oth[2] = {a, t};
        int before[2] = {t0, a0};
        for (int k = 0; k < (a == t ? 1 : 2); k++) {  /* the target, or the attacker when the hit was turned back on it */
            int d = (int)gld32(who[k] + 0xc4) - before[k];
            if (d >= 0 || gld32(who[k] + 0x10) != 0 || gld32(oth[k] + 0x10) != 1) continue;
            int v = before[k] + difficulty_scale_hit(d);
            gst32(who[k] + 0xc4, (uint32_t)(v < -9999 ? -9999 : v));
            if (tlog) g32_log("difficulty: hit on +%#x %d -> %d\n", (unsigned)(who[k] - b), d, difficulty_scale_hit(d));
        }
    }
    return G32_HOOK_RETURN;
}

/* ---- hold to run (src/runtime/rewards.h; 1.2.0 rewards.c run_hook): FieldClass::MoveCharaControl 0xa5ab9 marks the player's own walk;
 * CalcCharaAnimeSpeed 0xa7451 (frames of one tile step) is halved inside it while run is held, unless faster than the normal walk
 * (field table GC+0x40474, byte +0x11e; a ride). The wrapper runs always: the issue #8 step guard after the body. */
static int g_in_ctrl, g_in_speed;
static int walk_frames(void) { gaddr gc = game_class(), tab = gc ? gld32(gc + 0x40474) : 0; return tab ? (int)gld8(tab + 0x11e) : 0; }

/* issue #8 step guard (1.2.0 rewards.c step_guard, B95): CheckMovePass 0xa5195 (dx = dy = 0, flags +0x48 | 0xc40 for the test),
 * SetCharaPosition 0xa54fd (the 6-argument one), field113_sync_event (rewards.h); controlled chara FieldClass+0x8bc4, map +0xbf00,
 * view mode +0xa5c, control lock / UI suspend +0xc350 / +0xc354, vehicle var0[4] +0xc6a4. The chara record is the same as 1.2.0's. */
int field113_sync_event(uint32_t f) {  /* src/runtime/rewards.h; 1.2.0: rewards.c field_sync_event */
    if ((gld32(f + 0xb74) >> 16) == 4) return -1;  /* battle */
    gaddr ev = gld32(f + 0xd2dc), depth = gld32(f + 0xd2e0);
    int n = (int)gld32(f + 0xd2bc) + (int)gld32(f + 0xd2cc);  /* the map's events + the common ones */
    if (!ev || !depth) return -1;
    for (int i = 0; i < n; i++) {
        if ((int)gld32(depth + (gaddr)i * 4) <= 0) continue;
        gaddr e = gld32(ev + (gaddr)i * 4), info = e ? gld32(e) : 0;
        if (!info) return -1;
        if (gld32(info + 16) == 0 && gld32(info) == 1) return 1;
    }
    return 0;
}
static void step_guard(g32 *c, gaddr f, gaddr ch) {
    int mode = stepguard_mode();
    if (!mode || !f || !ch || ch != gld32(f + 0x8bc4)) return;
    stepguard_cell cur = {(int)gld32(f + 0xbf00), (int)gld32(ch + 8), (int)gld32(ch + 0xc), (int)gld32(ch + 0x10), (int)gld32(ch + 0x14) >> 5, (int)gld32(ch + 0x5c)};
    int ride = gld32(f + 0xc6a4) != 0;  /* B95 5: script var0[4] = the vehicle, 0 on foot */
    int skip = gld32(f + 0xa5c) == 1 || (int)gld32(f + 0xc350) > 0 || (int)gld32(f + 0xc354) > 0 || ride;
    if (!skip) skip = field113_sync_event(f) != 0;
    if (!stepguard_need_test(skip, &cur)) return;
    uint32_t flags = gld32(ch + 0x48);
    gst32(ch + 0x48, flags | 0xc40);
    uint32_t t[7] = {f, ch, (uint32_t)cur.layer, (uint32_t)cur.x, (uint32_t)cur.y, 0, 0};
    int r = (int)g32_call(c, IMG32(0xa5195), 7, t);
    gst32(ch + 0x48, flags);
    int centred = (gld32(ch + 0x54) & 31) == 16 && (gld32(ch + 0x58) & 31) == 16;
    if (stepguard_log_on()) g32_log("step: map %d cell %d,%d layer %d height %d pass %d centred %d flags %#x\n", cur.map, cur.x, cur.y, cur.layer, cur.h, r, centred, flags);
    if ((flags & 0xc40) != 0xc40 && stepguard_log_once(cur.map))
        g32_log("step guard: map %d the player walks with collision flags %#x (no wall test) at %d,%d\n", cur.map, flags, cur.x, cur.y);
    stepguard_cell back;
    int move = stepguard_result(r, centred, &cur, &back);
    int nocoll = (flags & 0xc40) != 0xc40;  /* Fable N4: a walk the game itself runs without collision is its own: log, never move back */
    if (nocoll) move = 0;
    if (r == 1 && centred && (move || stepguard_log_once(cur.map) || stepguard_log_on()))
        g32_log("step guard: %s from %d,%d (map %d layer %d, flags %#x)%s\n", move ? "moved back" : "blocked cell, not moved", cur.x, cur.y, cur.map, cur.layer,
                flags, move ? "" : mode < 2 ? " [log only]" : nocoll ? " [the game walks without collision here: log only]" : " [no earlier cell on this map]");
    if (!move) return;
    uint32_t p[7] = {f, ch, (uint32_t)back.layer, (uint32_t)back.x, (uint32_t)back.y, (uint32_t)back.dir, (uint32_t)back.h};
    g32_call(c, IMG32(0xa54fd), 7, p);
    g32_log("step guard: now at %d,%d\n", (int)gld32(ch + 0xc), (int)gld32(ch + 0x10));
}
static int hk_run_ctrl(g32 *c, gaddr pc, void *u) {
    (void)u;
    if (g_in_ctrl) return G32_HOOK_CONTINUE;
    uint32_t a[2] = {c->r[0], c->r[1]};
    g_in_ctrl = 1;
    uint32_t ret = (uint32_t)g32_call(c, pc | 1u, 2, a);
    g_in_ctrl = 0;
    step_guard(c, a[0], a[1]);
    c->r[0] = ret;
    return G32_HOOK_RETURN;
}
static int hk_run_speed(g32 *c, gaddr pc, void *u) {
    static int tlog = -1;
    (void)u;
    if (tlog < 0) { const char *e = getenv("FFD_RUN_LOG"); tlog = e && *e == '1'; }
    if (!g_in_ctrl || g_in_speed) return G32_HOOK_CONTINUE;
    uint32_t a[2] = {c->r[0], c->r[1]};
    g_in_speed = 1;
    int f = (int)g32_call(c, pc | 1u, 2, a);
    g_in_speed = 0;
    interp_core_run(0);
    int walk = walk_frames(), v = run_active() && f >= walk ? run_scale_frames(f) : f;
    if (tlog && run_active()) g32_log("run: speed %d frames %d -> %d (walk %d)\n", (int)a[1], f, v, walk);
    c->r[0] = (uint32_t)v;
    return G32_HOOK_RETURN;
}

/* ---- issue #8 (B93; 1.2.0 rewards.c stale_step_hook): MoveCharaActionOfWalk 0xa6561 / OfJump 0xa664d (field r0, chara r1): a finished
 * 2-frame step (counter +0x44 past the frames +0x68) is not re-run while the held direction is blocked: it would move the hero into the wall */
static int hk_stale_step(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    gaddr ch = c->r[1];
    if (!ch) return G32_HOOK_CONTINUE;
    int k = (int)gld32(ch + 0x44), n = (int)gld32(ch + 0x68);
    static int tl = -1, off = -1;  /* TEST: FFD_STEP_LOG=1 logs each re-run of a finished step; FFD_STEP_FIX_OFF=1 lets it run (the bug) */
    if (tl < 0) { tl = test_getenv("FFD_STEP_LOG") != NULL; off = test_getenv("FFD_STEP_FIX_OFF") != NULL; }
    if (tl && k > n) g32_log("step: re-run chara %#x counter %d frames %d at %d,%d%s\n", (unsigned)ch, k, n, (int)gld32(ch + 0x54), (int)gld32(ch + 0x58),
                             n <= 2 && !off ? " (skipped)" : "");
    return n <= 2 && k > n && !off ? G32_HOOK_RETURN : G32_HOOK_CONTINUE;
}

/* ---- crash guards (1.2.0 rewards.c guard_hook; owner 12-12, always on, only where the game would read through NULL).
 * 1) FieldClass::LoadMapInfo 0xa7d29: layer records at FieldClass+0xbf2c (0x1c bytes, count +0xbf28), flags +0 / +1 / +2 for the arrays
 *    +0x10 / +0x14 / +0x18 (tiles, sub, attributes): after the load, a flag whose array was not allocated is cleared.
 * 2) FieldClass::MoveScript 0xb74e9: op 0x20 / 0x5A on an event id without a character is skipped (script variables at +0xc894,
 *    GetCharaOfEventID = 64 records of 0xc8 bytes at +0xbc4). */
static gaddr chara_of_event113(gaddr fc, int id) {
    for (int i = 0; i < 64; i++) if ((int)gld32(fc + 0xbc4u + 0xc8u * (uint32_t)i) == id) return fc + 0xbc4u + 0xc8u * (uint32_t)i;
    return 0;
}
static int hk_menu_se(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    const gaddr lr = c->r[14] & ~1u;
    if (lr == IMG32(0xd131e) && (int)c->r[1] == 1 && padui_hero_tap()) return G32_HOOK_RETURN;  /* as saves_rt.c: the list's own click for our tap */
    return menu_se_off((int)c->r[1], lr >= IMG32(0xb74e8) && lr < IMG32(0xb90d6)) ? G32_HOOK_RETURN : G32_HOOK_CONTINUE;
}
static int hk_guard_script(g32 *c, gaddr pc, void *u) {
    static int told;
    (void)pc; (void)u;
    gaddr fc = c->r[0], op = c->r[1];
    uint32_t code = op ? gld8(op) : 0;
    if (op && test_getenv("FFD_LOG_OPS")) g32_log("op %02x %02x %02x %02x: scenario %d map %d event %d line %d\n", code, gld8(op + 1), gld8(op + 2), gld8(op + 3), (int)gld32(fc + 0xc34cu), (int)gld32(fc + 0xbf00u), (int)gld32(c->r[2] + 8), (int)gld32(c->r[2] + 12));
    if (code == 0x3b) {  /* limited saving: no save left at the end of a chapter (the line's own bytes, as in 1.2.0) */
        uint8_t l[6];
        for (uint32_t i = 0; i < 6; i++) l[i] = (uint8_t)gld8(op + i);
        if (sl_script(l, (int)gld32(fc + 0xc34cu), (int)gld32(fc + 0xbf00u))) for (uint32_t i = 0; i < 6; i++) gst8(op + i, l[i]);
    }
    if ((code == 0x76 || code == 0x36) && c->r[2] && howto_skip((int)code, (int)gld32(fc + 0xc34cu), (int)gld32(fc + 0xbf00u), (int)gld32(c->r[2] + 8), (int)gld32(c->r[2] + 12))) return G32_HOOK_RETURN;
    if (code != 0x5a && code != 0x20) return G32_HOOK_CONTINUE;
    int id, id2 = 0, two = 0;
    if (code == 0x20) { uint32_t m = gld8(op + 2), a = gld8(op + 3); id = m & 1 ? (int)gld32(fc + 0xc894u + 4u * a) : (int)a; }  /* CHARA_POSITION */
    else {  /* EVENT_ANIME_CHANGE */
        uint32_t m = gld8(op + 3), a = gld8(op + 4), b = gld8(op + 5);
        id = m & 1 ? (int)gld32(fc + 0xc894u + 4u * a) : (int)a;
        id2 = m & 2 ? (int)gld32(fc + 0xc894u + 4u * b) : (int)b;
        two = gld8(op + 1) == 3;
    }
    if (chara_of_event113(fc, id) && (!two || chara_of_event113(fc, id2))) return G32_HOOK_CONTINUE;
    if (!told++) g32_log("guard: script op %#x for event %d without a character: skipped (the game would crash)\n", code, id);
    return G32_HOOK_RETURN;
}
static int hk_guard_mapinfo(g32 *c, gaddr pc, void *u) {  /* LoadMapInfo(this, data, int): after it, clear flags of arrays it did not allocate */
    static int told, inside;
    (void)u;
    if (inside) return G32_HOOK_CONTINUE;  /* g32_call of the hooked function comes back here: let the body run */
    uint32_t args[3] = {c->r[0], c->r[1], c->r[2]};
    gaddr fc = c->r[0];
    gl1_shelf_map(battles_ended);
    {   /* its sheets are unpacked ahead (runtime/sheetahead.c) */
        const gaddr app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0;
        if (args[1]) sheetahead_map(gc ? (int)gld32(gc + 0x190c0) : 0, (int)gld32(fc + 0xbf00), (const uint8_t *)G2H(args[1]));
    }
    inside = 1;
    g32_call(c, pc | 1u, 3, args);
    inside = 0;
    gaddr arr = gld32(fc + 0xbf2cu);
    int n = (int)gld32(fc + 0xbf28u);
    for (int k = 0; arr && k < n && k < 64; k++) {
        gaddr rec = arr + 0x1cu * (uint32_t)k;
        for (int f = 0; f < 3; f++)  /* flag +f, array +0x10 + 4f (tiles, sub, attributes) */
            if (gld8(rec + (uint32_t)f) && !gld32(rec + 0x10u + 4u * (uint32_t)f)) {
                if (!told++) g32_log("guard: map layer %d has array %d flagged but not loaded: read as empty (the game would crash on it)\n", k, f);
                *(uint8_t *)G2H(rec + (uint32_t)f) = 0;
            }
    }
    return G32_HOOK_RETURN;
}

/* ---- owner 12-12 cheats (F1 Gameplay rows; rewards.c rewards_helper): only on the field with nothing running (1.1.3 offsets of padui's CX_FIELD). */
static int field_idle113(gaddr gc) {
    gaddr fc = gc + 0x32c08u;
    return gld32(gc + 0x166dc) == 3 && !gld8(gc + 0x3204c) && !gld8(gc + 0x48938) && !gld8(gc + 0x48544) && !gld8(gc + 0x48a58) &&
           (int)gld32(fc + 0xc350) <= 0 && (int)gld32(fc + 0xc354) <= 0;
}
int rt_field_shown(void) {  /* runtime.h: field_idle113 without the script's locks */
    gaddr gc = game_class();
    if (!gc || gld32(gc + 0x166dc) != 3 || gld8(gc + 0x3204c) || gld8(gc + 0x48938) || gld8(gc + 0x48544) || gld8(gc + 0x48a58)) return 0;
    return gld32(gc + 0x32c08u + 0x308) ? 2 : 1;
}
int rt_field_idle(void) { gaddr gc = game_class(); return gc && field_idle113(gc); }  /* anyjob.c */
int rewards113_helper(int kind) {
    if (!(kind == 0 ? g_cheat_refill : g_cheat_gil)) { g32_log("cheat: not allowed in this run\n"); return 0; }
    gaddr gc = game_class();
    if (!gc) return -1;
    if (!field_idle113(gc)) {
        g32_log("cheat: not now (only on the field with nothing running)\n");
        return 0;
    }
    if (kind == 0) {
        int pi = (int)gld32(gc + 0x2049c), n = 0;
        for (int j = 0; j < 8 && pi >= 0 && pi < 3; j++) {
            int id = (int)gld32(gc + 0x204a0u + 0x20u * (uint32_t)pi + 4u * (uint32_t)j);
            if (id < 0 || id >= 24) continue;  /* an empty place: the others stand after it */
            gaddr m = gc + 0x19208u + 0x4c4u * (uint32_t)id;
            if ((int)gld32(m + 0x118) > 0) gst32(m + 0x118, gld32(m + 0x1f0));
            gst32(m + 0x11c, gld32(m + 0x1f4));
            n++;
        }
        g32_log("cheat: refill HP / MP of %d party members\n", n);
        return 1;
    }
    gaddr a = gc + 0x20500u + 4u * gld32(gc + 0x207a8);
    int v = (int)gld32(a), nv = v >= 9999999 ? v : v + 10000 > 9999999 ? 9999999 : v + 10000;
    gst32(a, (uint32_t)nv);
    g32_log("cheat: gil %d -> %d\n", v, nv);
    return 1;
}

/* ---- level cap (src/runtime/rewards.h, owner v0.1.1; 1.2.0: rewards.c + the generator's LEVEL_PATCH / LEVEL_PRE). 1.1.3: MEMBER_STATUS at
 * GameClass+0x19208 (stride 0x4c4), level index byte +0x114, EXP +0x38; the level table pointer GameClass+0x20474 (same 9-byte records).
 * The level loops count r = 1.. while EXP >= threshold(r) up to 0x63 (Thumb-1 imm8), level index = r - 1. */
#define LV_MEMBERS 0x19208u
#define LV_TABLE 0x20474u

static uint32_t lv_thr(gaddr gc, int r) {  /* threshold(r) = the EXP of level r + 1 (big-endian at record r + 7) */
    gaddr t = gld32(gc + LV_TABLE) + 9u * (uint32_t)r + 7u;
    return gld8(t) << 24 | gld8(t + 1) << 16 | gld8(t + 2) << 8 | gld8(t + 3);
}

/* the signed byte loads of the level index (ldrsb rt, [rn, rm]) and the SetLV / ReadStartData sxtb tail (asrs rd, rm, #24): done unsigned,
 * the same for LV1..128 (so always on) */
static int hk_lv_unsigned(g32 *c, gaddr pc, void *u) {
    (void)u;
    uint32_t h = gld16(pc);
    if ((h & 0xfe00u) == 0x5600u) c->r[h & 7] = gld8(c->r[(h >> 3) & 7] + c->r[(h >> 6) & 7]);
    else if ((h & 0xf800u) == 0x1000u) c->r[h & 7] = c->r[(h >> 3) & 7] >> ((h >> 6) & 31);
    else return G32_HOOK_CONTINUE;
    c->r[15] = (uint32_t)pc + 2;
    return G32_HOOK_JUMP;
}

/* the loop exits of SetJobStatus 0xc2532 (r5 = index + 1, r4 = EXP, r6 = game), GetLevel(MEMBER_STATUS&) 0xc44ca (r4, r6, r5),
 * GetLevel(int) 0xc6080 (r5, r6, r4): with a raised cap the count goes on to the cap */
static int hk_lv_loop(g32 *c, gaddr pc, void *u) {
    (void)u;
    if (g_level_cap == 99) return G32_HOOK_CONTINUE;
    uint32_t off = (uint32_t)(pc - IMG32(0));
    int ri = off == 0xc2532 ? 5 : off == 0xc44ca ? 4 : 5, re = off == 0xc2532 ? 4 : 6, rg = off == 0xc2532 ? 6 : off == 0xc44ca ? 5 : 4;
    int exp = (int)c->r[re], r = 1;
    while (r < g_level_cap && exp >= (int)lv_thr(c->r[rg], r)) r++;
    c->r[ri] = (uint32_t)r;
    return G32_HOOK_CONTINUE;
}

static int hk_lv_misc(g32 *c, gaddr pc, void *u) {
    static int tlog = -1;
    (void)u;
    if (tlog < 0) { const char *e = getenv("FFD_LEVEL_LOG"); tlog = e && *e == '1'; }
    uint32_t off = (uint32_t)(pc - IMG32(0));
    if (off == 0xbf5d2) {  /* LoadBootData: after the level table copy (r6 = game): the extended copy */
        static gaddr ext;
        gaddr old = gld32(c->r[6] + LV_TABLE);
        if (!old) return G32_HOOK_CONTINUE;
        if (!ext) ext = g_data_alloc(LEVELCAP_TABLE_BYTES, 4);
        uint8_t src[9 * 98 + 11];
        for (uint32_t i = 0; i < sizeof src; i++) src[i] = (uint8_t)gld8(old + i);
        levelcap_extend((uint8_t *)G2H(ext), src);
        gst32(c->r[6] + LV_TABLE, ext);
        g32_log("level: table extended to LV%d (LV%d: EXP %u), cap LV%d\n", LEVELCAP_MAX, LEVELCAP_MAX, lv_thr(c->r[6], LEVELCAP_MAX - 1), g_level_cap);
    } else if (off == 0xc614a) {  /* AddExp, after movs r0, #0x62 (the clamp index) */
        if (g_level_cap != 99) c->r[0] = (uint32_t)(g_level_cap - 1);
    } else if (off == 0xc6178) {  /* AddExp: r1 = threshold(clamp), r5 = EXP + n, then min(): raised to the EXP before (r4 = game) */
        gaddr gc = c->r[4];
        int idx = (int)gld32(gc + (gld32(gc + 0x2049cu) << 5) + gld32(c->r[13] + 8) + 0x204a0u);
        int before = (int)gld32(gc + LV_MEMBERS + 0x4c4u * (uint32_t)idx + 0x38), thr = (int)c->r[1];
        if (tlog) g32_log("level: AddExp member %d exp %d -> %d (threshold LV%d %d)\n", idx, before, (int)c->r[5], g_level_cap, thr);
        if (before > thr) c->r[1] = (uint32_t)before;
    } else if (off == 0xc6e14) {  /* GetUserMemberString: cmp r1 (level), #0x62; ble = EXP to next 0xc6e1a, else the at-cap text 0xc7024 */
        if (g_level_cap == 99) return G32_HOOK_CONTINUE;
        c->r[15] = (int)c->r[1] <= g_level_cap - 1 ? IMG32(0xc6e1a) : IMG32(0xc7024);
        return G32_HOOK_JUMP;
    } else if (off == 0xc40e0) {  /* SetLV after max(0, n - 1): no upper clamp in the game; with a raised cap clamped to it */
        if (g_level_cap > 99 && (int)c->r[0] > g_level_cap - 1) c->r[0] = (uint32_t)(g_level_cap - 1);
    }
    return G32_HOOK_CONTINUE;
}

/* party max HP / MP ceiling (rewards.h, HPCAP-B52.md; the literal pool words are at the objdump vaddrs, B52's 1.1.3 column + 0x10000):
 * each `ldr rt, [pc, #imm]` of a 9999 / 999 / 9998 / 998 literal loads the ceiling instead while the cap is above 99. The battle full-heal
 * specials (SetMagicDamage 0x958d6.., target BTLACT at [sp, #0x14]) load the target's max when that is higher. */
static int hk_hp_literal(g32 *c, gaddr pc, void *u) {
    (void)u;
    if (g_level_cap == 99) return G32_HOOK_CONTINUE;
    uint32_t h = gld16(pc), rt = (h >> 8) & 7, lit = ((pc + 4u) & ~3u) + (h & 0xffu) * 4u, v = gld32(lit), off = (uint32_t)(pc - IMG32(0));
    int n = v == 9999 ? g_hp_ceiling : v == 999 ? g_mp_ceiling : v == 9998 ? g_hp_ceiling - 1 : v == 998 ? g_mp_ceiling - 1 : (int)v;
    if (off >= 0x958d6 && off <= 0x958fe) {  /* a full heal fills to the target's max (1.1.3 BTLACT max HP +0x28, max MP +0x30) */
        int max = (int)gld32(gld32(c->r[13] + 0x14) + (v == 999 ? 0x30u : 0x28u));
        n = max > (int)v ? max : (int)v;
    }
    c->r[rt] = (uint32_t)n;
    c->r[15] = (uint32_t)pc + 2;
    return G32_HOOK_JUMP;
}

static void levelcap113_install(void) {
    static const uint32_t sx[] = {0x8dd16, 0xb3aca, 0xb4a1c, 0xb989c, 0xb9c08, 0xba1ba, 0xc40d0, 0xc40e4, 0xc481e, 0xc5fc8, 0xc60d0,
                                  0xc6dc0, 0xc6e10, 0xc6fac, 0xdd280, 0xc1b66};
    for (size_t i = 0; i < sizeof sx / sizeof sx[0]; i++) {
        uint32_t h = gld16(IMG32(sx[i]));
        if ((h & 0xfe00u) != 0x5600u && (h & 0xffc0u) != 0x1600u) { g32_log("level: %#x is not ldrsb / asrs #24 (%04x), not hooked\n", sx[i], h); continue; }
        g32_hook_call(IMG32(sx[i]), hk_lv_unsigned, NULL, "level index (unsigned)");
    }
    static const uint32_t lp[] = {0xc2532, 0xc44ca, 0xc6080};
    for (size_t i = 0; i < 3; i++) g32_hook_call(IMG32(lp[i]), hk_lv_loop, NULL, "level loop (cap)");
    static const uint32_t mi[] = {0xbf5d2, 0xc614a, 0xc6178, 0xc6e14, 0xc40e0};
    for (size_t i = 0; i < 5; i++) g32_hook_call(IMG32(mi[i]), hk_lv_misc, NULL, "level cap");
    /* SetMagicDamage full heals, MoveScript RECOVER (one member / the party), SetJobStatus, SetMemberEquipStatus, ItemEffect (max-up refusal),
     * UseMagic / item full heals */
    static const uint32_t hl[] = {0x958d6, 0x958e6, 0x958f6, 0x958fe, 0xb7dee, 0xb7e00, 0xb98f0, 0xb9902, 0xc26cc, 0xc26dc, 0xc4fd0, 0xc4fdc,
                                  0xdd0c2, 0xdd11c, 0xdd826, 0xdd86a, 0xdd88a};
    for (size_t i = 0; i < sizeof hl / sizeof hl[0]; i++) {
        uint32_t h = gld16(IMG32(hl[i]));
        if ((h & 0xf800u) != 0x4800u) { g32_log("hp cap: %#x is not ldr rt, [pc] (%04x), not hooked\n", hl[i], h); continue; }
        g32_hook_call(IMG32(hl[i]), hk_hp_literal, NULL, "HP / MP ceiling");
    }
    /* ReadMemberData: the current HP / MP high byte loaded unsigned (B52 section 1) */
    static const uint32_t rm[] = {0xccfc0, 0xccfd4};
    for (size_t i = 0; i < 2; i++) {
        uint32_t h = gld16(IMG32(rm[i]));
        if ((h & 0xfe00u) != 0x5600u) { g32_log("hp cap: %#x is not ldrsb (%04x), not hooked\n", rm[i], h); continue; }
        g32_hook_call(IMG32(rm[i]), hk_lv_unsigned, NULL, "HP / MP load (unsigned)");
    }
}

void rewards113_install(void) {
    levelcap113_install();
    g32_hook_call(IMG32(0x90691), hk_battle_init, NULL, "BattleClass::InitBtlStatus(difficulty)");
    g32_hook_call(IMG32(0x94071), hk_hit, NULL, "BattleClass::SetNormalPhysicAttack(difficulty)");
    g32_hook_call(IMG32(0x947d3), hk_hit, NULL, "BattleClass::SetNormalMagicAttack(difficulty)");
    g32_hook_call(IMG32(0x957b9), hk_hit, NULL, "BattleClass::SetMagicDamage(difficulty)");
    g32_hook_call(IMG32(0x9cb5d), hk_setparam, NULL, "BattleClass::BSC_SetParamValue(difficulty, Fable N20)");
    g32_hook_call(IMG32(0xa5ab9), hk_run_ctrl, NULL, "FieldClass::MoveCharaControl(run)");
    g32_hook_call(IMG32(0xa7d29), hk_guard_mapinfo, NULL, "FieldClass::LoadMapInfo(guard)");
    g32_hook_call(IMG32(0xeeef9), hk_menu_se, NULL, "SoundCtrlClass::ReserveSE(menu sounds)");
    g32_hook_call(IMG32(0xb74e9), hk_guard_script, NULL, "FieldClass::MoveScript(guard)");
    g32_hook_call(IMG32(0xa7451), hk_run_speed, NULL, "FieldClass::CalcCharaAnimeSpeed(run)");
    g32_hook_call(IMG32(0xa6561), hk_stale_step, NULL, "FieldClass::MoveCharaActionOfWalk(issue #8)");
    g32_hook_call(IMG32(0xa664d), hk_stale_step, NULL, "FieldClass::MoveCharaActionOfJump(issue #8)");
    g32_hook_call(IMG32(0x83f55), hk_slow, NULL, "BattleClass::AddSlowlyStone(invincible)");
    g32_hook_observe(IMG32(0x7f8a3), hk_battle_end, NULL, "BattleClass::EndBattle(end)");
    g32_hook_call(IMG32(0x83795), hk_dead, NULL, "BattleClass::DeadBtlCharacter(invincible)");
    g32_hook_call(IMG32(0x96585), hk_damage, NULL, "BattleClass::ReflectionDamageOne(invincible)");
    g32_hook_call(IMG32(0xb5891), hk_encounter, NULL, "FieldClass::GetReferenceMap(encounter rate)");
    g32_hook_call(IMG32(0x92525), hk_reward, NULL, "BattleClass::AddEnemyDropData(rewards)");
    if (gld16(IMG32(0x925ec)) == 0x4284u) g32_hook_call(IMG32(0x925ec), hk_drop, NULL, "AddEnemyDropData: cmp r4, r0 (drop rate)");
    else g32_log("loot: 0x925ec is not cmp r4, r0 (%04x), not hooked\n", gld16(IMG32(0x925ec)));
    g32_hook_call(IMG32(0x9d085), hk_steal, NULL, "BattleClass::BSC_GetParamValue(steal rate)");
    g32_hook_call(IMG32(0x92765), hk_reward, NULL, "BattleClass::AddDropExp(rewards)");
    g32_hook_call(IMG32(0x927a9), hk_reward, NULL, "BattleClass::AddDropGil(rewards)");
    g32_hook_call(IMG32(0x927ed), hk_reward, NULL, "BattleClass::AddDropAP(rewards)");
}
