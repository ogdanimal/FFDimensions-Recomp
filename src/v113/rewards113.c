/* Battle reward rates, the 1.1.3 engine side (src/runtime/rewards.h). Call hooks on BattleClass::AddEnemyDropData 0x92525 (per defeated
 * enemy: EXP, Gil, AP = JP) and AddDropExp / Gil / AP 0x92765 / 0x927a9 / 0x927ed. Each reads GameClass+0x15d8c / 90 / 94 (a percentage,
 * 100 in play; 1.2.0: +0x169d4) as total += n * pct / 100, capped. We set those to pct * rate / 100 for the one call, run the body and
 * restore them. Installed with every look and widescreen setting (enhance113_install calls it first); at 1x the hook only returns. */
#include "g32.h"
#include "proto_game.h"
#include "../runtime/rewards.h"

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
        g32_log("rewards: %#x with exp %d%% gil %d%% jp %d%% (the game's own rates %d / %d / %d)\n", (unsigned)pc, g_reward_pct[0],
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
    if (tlog) g32_log("rewards: after %#x: battle exp %d gil %d jp %d\n", (unsigned)pc, (int)gld32(battle + 0x73ac), (int)gld32(battle + 0x73b0),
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
static int hk_battle_init(g32 *c, gaddr pc, void *u) { (void)c; (void)pc; (void)u; g_diff_done = 0; return G32_HOOK_CONTINUE; }
static void diff_battle_start(gaddr b) {
    if (g_diff_done) return;
    g_diff_done = 1;
    if (gld32(b + 0x737c) & 2) { g32_log("difficulty: not in this battle (losing continues the story)\n"); return; }
    int n = 0;
    for (int i = 0; i < 13; i++) {
        gaddr e = b + 0x180u + 0x780u * (uint32_t)i;
        if (gld32(e + 0x10) != 1 || (int)gld32(e + 0x28) <= 0) continue;
        gst32(e + 0x28, (uint32_t)difficulty_scale_hp((int)gld32(e + 0x28)));
        gst32(e + 0x2c, (uint32_t)difficulty_scale_hp((int)gld32(e + 0x2c)));
        n++;
    }
    g32_log("difficulty: %s, %d enemies' HP x%d%%\n", g_difficulty ? "hard" : "easy", n, difficulty_hp_pct());
}
static int hk_hit(g32 *c, gaddr pc, void *u) {
    static int tlog = -1;
    (void)u;
    if (tlog < 0) { const char *e = getenv("FFD_DIFF_LOG"); tlog = e && *e == '1'; }
    if (g_difficulty == 1 || g_hit_depth) return G32_HOOK_CONTINUE;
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
 * (field table GC+0x40474, byte +0x11e; a ride). */
static int g_in_ctrl, g_in_speed;
static int hk_run_ctrl(g32 *c, gaddr pc, void *u) {
    (void)u;
    if (!run_active() || g_in_ctrl) return G32_HOOK_CONTINUE;
    uint32_t a[2] = {c->r[0], c->r[1]};
    g_in_ctrl = 1;
    g32_call(c, pc | 1u, 2, a);
    g_in_ctrl = 0;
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
    gaddr gc = game_class(), tab = gc ? gld32(gc + 0x40474) : 0;
    int walk = tab ? (int)gld8(tab + 0x11e) : 0, v = f >= walk ? run_scale_frames(f) : f;
    if (tlog) g32_log("run: speed %d frames %d -> %d (walk %d)\n", (int)a[1], f, v, walk);
    c->r[0] = (uint32_t)v;
    return G32_HOOK_RETURN;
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
static int hk_guard_script(g32 *c, gaddr pc, void *u) {
    static int told;
    (void)pc; (void)u;
    gaddr fc = c->r[0], op = c->r[1];
    uint32_t code = op ? gld8(op) : 0;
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
int rewards113_helper(int kind) {
    gaddr gc = game_class();
    if (!gc) return -1;
    gaddr fc = gc + 0x32c08u;
    if (gld32(gc + 0x166dc) != 3 || gld8(gc + 0x3204c) || gld8(gc + 0x48938) || gld8(gc + 0x48544) || gld8(gc + 0x48a58) ||
        (int)gld32(fc + 0xc350) > 0 || (int)gld32(fc + 0xc354) > 0) {
        g32_log("cheat: not now (only on the field with nothing running)\n");
        return 0;
    }
    if (kind == 0) {
        int pi = (int)gld32(gc + 0x2049c), n = 0;
        for (int j = 0; j < 8 && pi >= 0 && pi < 3; j++) {
            int id = (int)gld32(gc + 0x204a0u + 0x20u * (uint32_t)pi + 4u * (uint32_t)j);
            if (id < 0 || id >= 24) break;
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

void rewards113_install(void) {
    g32_hook_call(IMG32(0x90691), hk_battle_init, NULL, "BattleClass::InitBtlStatus(difficulty)");
    g32_hook_call(IMG32(0x94071), hk_hit, NULL, "BattleClass::SetNormalPhysicAttack(difficulty)");
    g32_hook_call(IMG32(0x947d3), hk_hit, NULL, "BattleClass::SetNormalMagicAttack(difficulty)");
    g32_hook_call(IMG32(0x957b9), hk_hit, NULL, "BattleClass::SetMagicDamage(difficulty)");
    g32_hook_call(IMG32(0xa5ab9), hk_run_ctrl, NULL, "FieldClass::MoveCharaControl(run)");
    g32_hook_call(IMG32(0xa7d29), hk_guard_mapinfo, NULL, "FieldClass::LoadMapInfo(guard)");
    g32_hook_call(IMG32(0xb74e9), hk_guard_script, NULL, "FieldClass::MoveScript(guard)");
    g32_hook_call(IMG32(0xa7451), hk_run_speed, NULL, "FieldClass::CalcCharaAnimeSpeed(run)");
    g32_hook_call(IMG32(0x83f55), hk_slow, NULL, "BattleClass::AddSlowlyStone(invincible)");
    g32_hook_call(IMG32(0x83795), hk_dead, NULL, "BattleClass::DeadBtlCharacter(invincible)");
    g32_hook_call(IMG32(0x96585), hk_damage, NULL, "BattleClass::ReflectionDamageOne(invincible)");
    g32_hook_call(IMG32(0xb5891), hk_encounter, NULL, "FieldClass::GetReferenceMap(encounter rate)");
    g32_hook_call(IMG32(0x92525), hk_reward, NULL, "BattleClass::AddEnemyDropData(rewards)");
    g32_hook_call(IMG32(0x92765), hk_reward, NULL, "BattleClass::AddDropExp(rewards)");
    g32_hook_call(IMG32(0x927a9), hk_reward, NULL, "BattleClass::AddDropGil(rewards)");
    g32_hook_call(IMG32(0x927ed), hk_reward, NULL, "BattleClass::AddDropAP(rewards)");
}
