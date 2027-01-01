/* Battle reward rates, the 1.2.0 engine side (rewards.h). Generator HOST_REPLACE entries (tools/recomp/ffdrecomp.py):
 *   0x39c4f8 BattleClass::AddEnemyDropData(BTLACT&)  per defeated enemy: EXP, Gil, AP (= JP) and the drop roll
 *   0x39c950 AddDropExp(int), 0x39c9ac AddDropGil(int), 0x39ca08 AddDropAP(int)  (no direct callers found; covered anyway)
 * Each reads GameClass+0x169d4 / d8 / dc (a percentage, 100 in play) as total += n * pct / 100 (floor), capped. We set those three to
 * pct * rate / 100 for the one call and restore them, so nothing is scaled twice and the item drop roll is untouched. */
#include "runtime.h"
#include "rewards.h"
#include "lootrate.h"
#include "bstnote.h"
#include "interp_core.h"
#include "savelimit.h"
#include "sheetahead.h"
#include "../gfx/gl1.h"
#include "testhooks.h"

#include <stdlib.h>
#include <string.h>

static uint64_t rd64(uint64_t a) { uint64_t v; memcpy(&v, (void *)(uintptr_t)a, 8); return v; }
static int32_t rd32(uint64_t a) { int32_t v; memcpy(&v, (void *)(uintptr_t)a, 4); return v; }
static void wr32(uint64_t a, int32_t v) { memcpy((void *)(uintptr_t)a, &v, 4); }

#define RATE_OFF 0x169d4u

static uint64_t game_class(void) {
    uint64_t app = rd64(IMG(0x465268));  /* g_myApplet */
    return app ? rd64(app) : 0;
}

int rewards_is_hook(uint64_t off) { return off == 0x399ac8 || off == 0x39f1fc || off == 0x39fd44 || off == 0x3a1314 || off == 0x3b780c || off == 0x3ba3f0 || off == 0x3b8cbc || off == 0x3b8e74 || off == 0x3bb03c || off == 0x3d292c || off == 0x389d34 || off == 0x38a760 || off == 0x3a2904 || off == 0x3cf588 || off == 0x39c4f8 || off == 0x39c950 || off == 0x39c9ac || off == 0x39ca08 || off == 0x3ab008 || off == 0x3ab5e8; }

static int encounter_hook(ctx_t *c) {  /* FieldClass::GetReferenceMap(field, kind, a, b): (a, b) = (0, 0) reads the encounter ratio +0xad0 */
    static int inside, tlog = -1;
    if (tlog < 0) { const char *e = getenv("FFD_ENCOUNTER_LOG"); tlog = e && *e == '1'; }
    if (inside || c->x[2] != 0 || c->x[3] != 0 || (g_encounter_pct == 100 && !tlog)) return 0;
    inside = 1;
    uint64_t lr = c->x[30];
    call_indirect(c, IMG(0x3cf588));
    c->x[30] = lr;
    inside = 0;
    int r = (int)c->x[0], v = encounter_scale(r);
    if (tlog) rt_log("encounter: ratio %d -> %d (rate %d%%)\n", r, v, g_encounter_pct);
    c->x[0] = (uint64_t)(uint32_t)v;
    return 1;
}

static int damage_hook(ctx_t *c) {  /* BattleClass::ReflectionDamageOne(battle, BTLACT&): HP += pending (+0xc8 + +0xcc) (rewards.h, Invincible) */
    static int tlog = -1, told;
    if (tlog < 0) { const char *e = getenv("FFD_DAMAGE_LOG"); tlog = e && *e == '1'; }
    if (!g_invincible && !tlog) return 0;
    uint64_t b = c->x[0], t = c->x[1];
    int pend = rd32(t + 0xc8) + rd32(t + 0xcc), lose_ok = (rd32(b + 0x7dd4) & 2) != 0;
    int party = t - b >= 0x1a8 && t - b < 0x2ae8;  /* party BTLACTs +0x1a8 + i * 0x840 (5 slots); enemies from +0x2ae8 */
    if (tlog && pend) rt_log("damage: target +%#llx %s pending %d hp %d/%d lose-continues %d\n", (unsigned long long)(t - b), party ? "party" : "enemy",
                             pend, rd32(t + 0x30), rd32(t + 0x2c), lose_ok);
    if (g_invincible && party) {
        if (lose_ok) {
            if (!told && (pend < 0 || (rd32(t + 0xe4) | rd32(t + 0xe0)) & INVINCIBLE_STATUS_MASK)) { rt_log("invincible: off in this battle (losing continues the story)\n"); told = 1; }
            return 0;
        }
        if (pend < 0) { wr32(t + 0xc8, 0); wr32(t + 0xcc, 0); }
        uint32_t add = (uint32_t)rd32(t + 0xe0) | (uint32_t)rd32(t + 0xe4);
        if (tlog && (add & INVINCIBLE_STATUS_MASK || rd32(t + 0xbc) & 0x10000))
            rt_log("invincible: blocked status %#x / instant death %d on +%#llx\n", add & INVINCIBLE_STATUS_MASK, (rd32(t + 0xbc) >> 16) & 1, (unsigned long long)(t - b));
        wr32(t + 0xe0, (int32_t)((uint32_t)rd32(t + 0xe0) & ~INVINCIBLE_STATUS_MASK));
        wr32(t + 0xe4, (int32_t)((uint32_t)rd32(t + 0xe4) & ~INVINCIBLE_STATUS_MASK));
        wr32(t + 0xbc, (int32_t)((uint32_t)rd32(t + 0xbc) & ~0x10000u));  /* the instant-death flag (ReflectionDamageOne -> DeadBtlCharacter) */
    }
    return 0;  /* the game's body applies what is left */
}

static int dead_hook(ctx_t *c) {  /* BattleClass::DeadBtlCharacter(battle, BTLACT&, bool): any KO path (HP 0, instant death, stone, doom) */
    uint64_t b = c->x[0], t = c->x[1];
    if (!g_invincible || t - b < 0x1a8 || t - b >= 0x2ae8 || (rd32(b + 0x7dd4) & 2)) return 0;
    rt_log("invincible: KO of party +%#llx blocked\n", (unsigned long long)(t - b));
    if (rd32(t + 0x30) < 1) wr32(t + 0x30, 1);
    wr32(t + 0xb4, (int32_t)((uint32_t)rd32(t + 0xb4) & ~INVINCIBLE_STATUS_MASK));
    return 1;  /* the body is skipped */
}

/* BattleClass::AddSlowlyStone(battle, BTLACT&, int add) -> int (1 = stoned). M 12-11 (Fable 2.2 tail): for a party member (BTLACT+0x14 != 1) the
 * stone step at counter +0x1f8 >= 20 ORs Petrify 0x40 into +0xb4 itself: neither DeadBtlCharacter nor ReflectionDamageOne sees it. Invincible
 * blocks Slow Petrify like the other INVINCIBLE_STATUS_MASK statuses: the status and its counter are cleared and the body skipped (returns 0). */
static int slow_hook(ctx_t *c) {
    uint64_t b = c->x[0], t = c->x[1];
    if (!g_invincible || t - b < 0x1a8 || t - b >= 0x2ae8 || (rd32(b + 0x7dd4) & 2)) return 0;
    if (rd32(t + 0xb4) & 0x100) rt_log("invincible: slow petrify of party +%#llx removed\n", (unsigned long long)(t - b));
    wr32(t + 0xb4, (int32_t)((uint32_t)rd32(t + 0xb4) & ~0x100u));
    wr32(t + 0x1f8, 0);
    c->x[0] = 0;
    return 1;
}

/* ---- difficulty (rewards.h, owner 12-12). Hooks (generator HOST_REPLACE): InitBtlStatus 0x399ac8 (a new battle),
 * SetNormalPhysicAttack 0x39f1fc (Attack and the dances that use it; the game's own wake is in it), SetNormalMagicAttack 0x39fd44 and
 * SetMagicDamage 0x3a1314 (abilities, magic, items). Each returns at once (the game's body runs) on Normal. */
#define BT_PARTY0 0x1a8u
#define BT_STRIDE 0x840u
#define BT_SLOTS 13
static int g_diff_done, g_hit_depth;
static int lose_bit(uint64_t b) { return (rd32(b + 0x7dd4) & 2) != 0; }
static void diff_battle_start(uint64_t b) {  /* once per battle, before its first hit: enemy max / current HP */
    if (g_diff_done || !fight_scaled()) return;
    g_diff_done = 1;
    follow_battle(0, 0, 0);
    if (lose_bit(b)) { rt_log("difficulty: not in this battle (losing continues the story)\n"); return; }
    int n = 0, sum = 0, heroes = 0, top = 0;
    for (int i = 0; i < BT_SLOTS; i++) {  /* +0x28 = the level */
        uint64_t e = b + BT_PARTY0 + (uint64_t)i * BT_STRIDE;
        if (!*(uint8_t *)(uintptr_t)e || rd32(e + 0x2c) <= 0) continue;
        if (rd32(e + 0x14) == 1) top = rd32(e + 0x28) > top ? rd32(e + 0x28) : top;
        else if (rd32(e + 0x14) == 0) sum += rd32(e + 0x28), heroes++;
    }
    const int pct = follow_battle(sum, heroes, top);
    if (follow_on()) rt_log("enemies follow your level: %d heroes, levels %d together, enemies %d: %d%%\n", heroes, sum, top, pct);
    for (int i = 0; i < BT_SLOTS; i++) {
        uint64_t e = b + BT_PARTY0 + (uint64_t)i * BT_STRIDE;
        if (rd32(e + 0x14) != 1 || rd32(e + 0x2c) <= 0) continue;  /* enemies only, with HP */
        wr32(e + 0x2c, difficulty_scale_hp(rd32(e + 0x2c)));
        wr32(e + 0x30, difficulty_scale_hp(rd32(e + 0x30)));
        n++;
    }
    rt_log("difficulty: %s, %d enemies' HP x%d%%\n", g_difficulty == 1 ? "normal" : g_difficulty ? "hard" : "easy", n, difficulty_hp_pct());
}
/* Fable N20 (B57, docs/decomp/MIDBATTLE-B57.md): BattleClass::BSC_SetParamValue(battle, param, value) 0x3ab008, a battle script writing a
 * parameter of its battler. After the battle's HP were scaled (first hit), a max HP (param 3) written to an enemy is scaled the same way:
 * only the Tobikage battle (s9 f179) writes one, a literal 10000 on each swap, while the HP it carries over is already scaled. HP (param
 * 5) never: its values are then saved (scaled) HP, a share of max, 0 or 1. Max 0 / 1 stay (difficulty_scale_hp keeps 1). Normal: no-op. */
static int setparam_hook(ctx_t *c) {
    static int tlog = -1;
    if (tlog < 0) { const char *e = getenv("FFD_DIFF_LOG"); tlog = e && *e == '1'; }
    if (tlog && ((int32_t)c->x[1] == 3 || (int32_t)c->x[1] == 5))  /* tests: every script write of a max HP / HP */
        rt_log("bsc: param %d = %d for battler %d (scaled %d)\n", (int32_t)c->x[1], (int32_t)c->x[2],
               rd32(c->x[0] + 0x81dc + (uint64_t)(uint32_t)rd32(c->x[0] + 0x81c0) * 0x2c), g_diff_done);
    if (!fight_scaled() || !g_diff_done || (int32_t)c->x[1] != 3) return 0;
    uint64_t b = c->x[0];
    if (lose_bit(b)) return 0;
    uint32_t i = (uint32_t)rd32(b + 0x81dc + (uint64_t)(uint32_t)rd32(b + 0x81c0) * 0x2c);
    if (i >= BT_SLOTS || rd32(b + BT_PARTY0 + (uint64_t)i * BT_STRIDE + 0x14) != 1) return 0;  /* enemies only */
    int v = (int32_t)c->x[2], s = v > 1 ? difficulty_scale_hp(v) : v;
    if (s != v) rt_log("difficulty: battle script max HP of enemy %u: %d -> %d\n", i, v, s);
    c->x[2] = (uint32_t)s;
    return 0;  /* the game's body runs with the scaled value */
}
/* the bestiary (bstnote.h): the enemies' rows are slots 5 .. 12; +0x10 the monster, +0xbc bit 26 = it began hidden (BATTLE-B38.md 2.1), +0x648 what is drawn: byte +0x8e */
static unsigned g_test_hp;  /* the rows that have been set in this battle */
static void test_hp(uint64_t b) {
    for (int i = 0; i < BT_SLOTS; i++) {
        const uint64_t e = b + BT_PARTY0 + (uint64_t)i * BT_STRIDE;
        const int hp = *(uint8_t *)(uintptr_t)e && !(g_test_hp >> i & 1) && rd32(e + 0x30) > 0 ? test_battle_hp(rd32(e + 0x14) == 1, rd32(e + 0x2c)) : 0;
        if (hp) { wr32(e + 0x30, hp); g_test_hp |= 1u << i; }
    }
}
static void who_is_there(uint64_t b) {
    for (int i = 5; i < BT_SLOTS; i++) {
        const uint64_t e = b + BT_PARTY0 + (uint64_t)i * BT_STRIDE, o = rd64(e + 0x648);
        if (*(uint8_t *)(uintptr_t)e && rd32(e + 0x14) == 1) bst_saw(rd32(e + 0x10), rd32(e + 0xbc) >> 26 & 1, o && *(uint8_t *)(uintptr_t)(o + 0x8e), rd32(e + 0x30), rd32(e + 0x2c));
    }
}
int rt_battle_look(void) {
    const uint64_t gc = game_class();
    if (!gc || rd32(gc + 0x175f8) != 4) return 0;
    test_hp(gc + 0x44d80);
    who_is_there(gc + 0x44d80);
    bst_battle(BST_GOES_ON);
    return 1;
}  /* the scene is a battle; BattleClass is a part of GameClass */
static int hit_hook(ctx_t *c, uint64_t off) {
    static int tlog = -1;
    if (tlog < 0) { const char *e = getenv("FFD_DIFF_LOG"); tlog = e && *e == '1'; }
    if (off == 0x399ac8) { g_diff_done = 0; g_test_hp = 0; who_is_there(c->x[0]); bst_battle(BST_BEGINS); return 0; }  /* InitBtlStatus: a new battle; the body runs */
    if (tlog && !g_hit_depth)  /* tests: which damage path hit whom (physical 0x39f1fc, magic 0x39fd44, ability / item 0x3a1314) */
        rt_log("hit: %s on +%#llx\n", off == 0x39f1fc ? "physical" : off == 0x39fd44 ? "magic" : "ability", (unsigned long long)(c->x[2] - c->x[0]));
    if (!fight_scaled() || g_hit_depth) return 0;  /* off, or nested in an outer hit (that one measures) */
    uint64_t b = c->x[0], a = c->x[1], t = c->x[2];
    diff_battle_start(b);
    int t0 = rd32(t + 0xc8), a0 = rd32(a + 0xc8);
    g_hit_depth = 1;
    uint64_t lr = c->x[30];
    call_indirect(c, IMG(off));  /* the game's own body */
    c->x[30] = lr;
    g_hit_depth = 0;
    if (!lose_bit(b)) {
        uint64_t who[2] = {t, a}, oth[2] = {a, t};
        int before[2] = {t0, a0};
        for (int k = 0; k < (a == t ? 1 : 2); k++) {  /* the target, or the attacker when the hit was turned back on it */
            int d = rd32(who[k] + 0xc8) - before[k];
            if (d >= 0 || rd32(who[k] + 0x14) != 0 || rd32(oth[k] + 0x14) != 1) continue;  /* enemy -> party damage only */
            int v = before[k] + difficulty_scale_hit(d);
            wr32(who[k] + 0xc8, v < -9999 ? -9999 : v);
            if (tlog) rt_log("difficulty: hit on +%#llx %d -> %d\n", (unsigned long long)(who[k] - b), d, difficulty_scale_hit(d));
        }
    }
    return 1;
}

/* ---- hold to run (rewards.h): MoveCharaControl 0x3b780c marks the player's own walk; CalcCharaAnimeSpeed 0x3ba3f0 (the frames of one tile
 * step, read by SetCharaAction into the chara's +0x68) is halved inside it while run is held. The wrapper runs always (issue #8 step guard
 * after the body); the speed is scaled only while run is held. */
static int g_in_ctrl, g_in_speed;  /* call_indirect of a replaced function re-enters this hook: the flags let the body run */
static int walk_frames(void) {
    uint64_t gc = game_class(), tab = gc ? rd64(gc + 0x44c90) : 0;  /* the field table: +0x11e = the normal walk's frames */
    return tab ? *(uint8_t *)(uintptr_t)(tab + 0x11e) : 0;
}

/* issue #8 step guard (owner 12-15, B95 docs/decomp/ISSUE8-GUARD-B95.md): after MoveCharaControl(field, chara) the hero's cell is tested
 * once per new cell with the game's own CheckMovePass 0x3b6a14 (dx = dy = 0: can this cell be stood on; the flags +0x48 forced to the
 * normal wall set 0xc40 for the test, then restored). A cell the map blocks (1) under the player's control, with the step over (on the
 * cell centre): SetCharaPosition 0x3b6f38 back to the last cell a controlled step left them on that passed. Never during a script
 * (field_sync_event, rewards.h), a control lock / UI suspend (+0xe468 / +0xe46c), the 3D view (+0xaf0 == 1: the world maps) or a ride
 * (var0[4] +0xe7bc != 0); a placement (map entry, script) is not a "last cell". Chara ints: [2] layer, [3] / [4] cell, [5] height * 32,
 * [0x12] flags, [0x15] / [0x16] pixel position, [0x17] facing. */
int field_sync_event(uint64_t f) {  /* rewards.h */
    if (((uint32_t)rd32(f + 0xc18) >> 16) == 4) return -1;  /* battle */
    uint64_t ev = rd64(f + 0xf418), depth = rd64(f + 0xf420);
    int n = rd32(f + 0xf3d8) + rd32(f + 0xf3f8);  /* the map's events + the common ones */
    if (!ev || !depth) return -1;
    for (int i = 0; i < n; i++) {
        if (rd32(depth + (uint64_t)i * 4) <= 0) continue;
        uint64_t e = rd64(ev + (uint64_t)i * 8), info = e ? rd64(e) : 0;
        if (!info) return -1;
        if (rd32(info + 16) == 0 && rd32(info) == 1) return 1;
    }
    return 0;
}
static void step_guard(ctx_t *c, uint64_t f, uint64_t ch) {
    int mode = stepguard_mode();
    if (!mode || !f || !ch || ch != rd64(f + 0x9a68)) return;
    stepguard_cell cur = {rd32(f + 0xdc10), rd32(ch + 8), rd32(ch + 0xc), rd32(ch + 0x10), rd32(ch + 0x14) >> 5, rd32(ch + 0x5c)};
    int ride = rd32(f + 0xe7bc) != 0;  /* B95 5: script var0[4] = the vehicle (1..5; ship, airship, chocobo ...), 0 on foot (common event 12) */
    int skip = rd32(f + 0xaf0) == 1 || rd32(f + 0xe468) > 0 || rd32(f + 0xe46c) > 0 || ride;
    if (!skip) skip = field_sync_event(f) != 0;
    if (!stepguard_need_test(skip, &cur)) return;
    int32_t flags = rd32(ch + 0x48);
    wr32(ch + 0x48, flags | 0xc40);
    uint64_t t[7] = {f, ch, (uint64_t)(uint32_t)cur.layer, (uint64_t)(uint32_t)cur.x, (uint64_t)(uint32_t)cur.y, 0, 0};
    int r = (int)guest_call(c, IMG(0x3b6a14), 7, t);
    wr32(ch + 0x48, flags);
    int centred = (rd32(ch + 0x54) & 31) == 16 && (rd32(ch + 0x58) & 31) == 16;
    if (stepguard_log_on()) rt_log("step: map %d cell %d,%d layer %d height %d pass %d centred %d flags %#x\n", cur.map, cur.x, cur.y, cur.layer, cur.h, r, centred, (unsigned)flags);
    if ((flags & 0xc40) != 0xc40 && stepguard_log_once(cur.map))  /* B93 re-trace: without them the game's own test passes every cell */
        rt_log("step guard: map %d the player walks with collision flags %#x (no wall test) at %d,%d\n", cur.map, (unsigned)flags, cur.x, cur.y);
    stepguard_cell back;
    int move = stepguard_result(r, centred, &cur, &back);
    int nocoll = (flags & 0xc40) != 0xc40;  /* Fable N4: a walk the game itself runs without collision is its own: log, never move back */
    if (nocoll) move = 0;
    if (r == 1 && centred && (move || stepguard_log_once(cur.map) || stepguard_log_on()))
        rt_log("step guard: %s from %d,%d (map %d layer %d, flags %#x)%s\n", move ? "moved back" : "blocked cell, not moved", cur.x, cur.y, cur.map, cur.layer,
               (unsigned)flags, move ? "" : mode < 2 ? " [log only]" : nocoll ? " [the game walks without collision here: log only]" : " [no earlier cell on this map]");
    if (!move) return;
    uint64_t p[7] = {f, ch, (uint64_t)(uint32_t)back.layer, (uint64_t)(uint32_t)back.x, (uint64_t)(uint32_t)back.y, (uint64_t)(uint32_t)back.dir,
                     (uint64_t)(uint32_t)back.h};
    guest_call(c, IMG(0x3b6f38), 7, p);
    rt_log("step guard: now at %d,%d\n", rd32(ch + 0xc), rd32(ch + 0x10));
}

static int run_hook(ctx_t *c, uint64_t off) {
    static int tlog = -1;
    if (tlog < 0) { const char *e = getenv("FFD_RUN_LOG"); tlog = e && *e == '1'; }
    if (off == 0x3b780c) {
        if (g_in_ctrl) return 0;
        uint64_t lr = c->x[30], f = c->x[0], ch = c->x[1];
        g_in_ctrl = 1;
        call_indirect(c, IMG(off));
        g_in_ctrl = 0;
        c->x[30] = lr;
        uint64_t ret = c->x[0];
        step_guard(c, f, ch);
        c->x[0] = ret;
        c->x[30] = lr;
        return 1;
    }
    if (!g_in_ctrl || g_in_speed) return 0;  /* CalcCharaAnimeSpeed outside the player's control: the body runs */
    int idx = (int)c->x[1];
    uint64_t lr = c->x[30];
    g_in_speed = 1;
    call_indirect(c, IMG(off));
    g_in_speed = 0;
    c->x[30] = lr;
    int f = (int)c->x[0], walk = walk_frames();
    interp_core_run(0);
    if (!run_active()) return 1;
    int v = f >= walk ? run_scale_frames(f) : f;  /* faster than a walk (a ride set by the script's CHARA_SPEED): unchanged */
    if (tlog) rt_log("run: speed %d frames %d -> %d (walk %d)\n", idx, f, v, walk);
    c->x[0] = (uint64_t)(uint32_t)v;
    return 1;
}

/* ---- issue #8 (B93, docs/decomp/ISSUE8-RUN-CLIP-B93.md): FieldClass::MoveCharaActionOfWalk 0x3b8cbc / OfJump 0x3b8e74 (field, chara x1).
 * While a held direction is blocked the way the hero faces, MoveCharaAction re-runs the finished step every frame (counter +0x44 past the
 * step's frames +0x68). With the game's steps (>= 3 frames) the re-run snaps back to the same tile centre; a 2-frame step (only our run
 * makes them) adds 16 px and the snap puts the hero one tile on, into the wall, going right or down. Such a re-run is skipped: the step
 * already ended on its centre. Not tied to run_active(): the stale step outlives the button. */
static int stale_step_hook(ctx_t *c) {
    uint64_t ch = c->x[1];
    if (!ch) return 0;
    int k = (int)rd32(ch + 0x44), n = (int)rd32(ch + 0x68);
    static int tl = -1, off = -1;  /* TEST: FFD_STEP_LOG=1 logs each re-run of a finished step; FFD_STEP_FIX_OFF=1 lets it run (the bug) */
    if (tl < 0) { tl = test_getenv("FFD_STEP_LOG") != NULL; off = test_getenv("FFD_STEP_FIX_OFF") != NULL; }
    if (tl && k > n) rt_log("step: re-run chara %#llx counter %d frames %d at %d,%d%s\n", (unsigned long long)ch, k, n, (int)rd32(ch + 0x54), (int)rd32(ch + 0x58),
                            n <= 2 && !off ? " (skipped)" : "");
    return n <= 2 && k > n && !off;
}

/* ---- crash guards (owner 12-12, always on; the original crashes in these cases too, docs/COVERAGE.md round 3 map tour). Each only acts where the
 * game would read through a NULL pointer, so normal play is byte-identical; a one-time log line says when one fires.
 * 1) FieldClass::LoadMapInfo 0x3bb03c: a layer record (FieldClass+0xdc40, 0x28 bytes, count +0xdc38) that flags an array (tiles +0 / +0x10,
 *    sub +1 / +0x18, attributes +2 / +0x20) the loader did not allocate (it allocates only for a present layer, byte +0) has that flag cleared
 *    once after the load, so every reader takes the game's own "no data" branch (scenario 4 map 2: layer 1 not present but attributes
 *    flagged -> GetLayerOfPosition and DrawMapField read NULL + 0x400).
 * 2) FieldClass::MoveScript 0x3d292c: op 0x20 CHARA_POSITION or 0x5A EVENT_ANIME_CHANGE whose event id has no character (GetCharaOfEventID NULL,
 *    then a read of +0x10): the op is skipped, as the game itself does for op 0x1F (scenario 6 map 625: op 0x20 for id 6 on a map with events
 *    0-3). 0x5A's sub-op 3 second lookup is checked too. */
static uint64_t chara_of_event(uint64_t fc, int id) {  /* FieldClass::GetCharaOfEventID: 64 records of 200 bytes at +0xc68, id at +0 */
    for (int i = 0; i < 64; i++) if (rd32(fc + 0xc68 + 200u * (uint32_t)i) == id) return fc + 0xc68 + 200u * (uint32_t)i;
    return 0;
}
static int guard_hook(ctx_t *c, uint64_t off) {
    static int told_layer, told_op;
    uint64_t fc = c->x[0];
    if (off == 0x3d292c) {  /* MoveScript(this, char *op, int *) */
        const uint8_t *op = (const uint8_t *)(uintptr_t)c->x[1];
        if (op && test_getenv("FFD_LOG_OPS")) rt_log("op %02x %02x %02x %02x: scenario %d map %d event %d line %d\n", op[0], op[1], op[2], op[3], rd32(fc + 0xe464), rd32(fc + 0xdc10), rd32(c->x[2] + 8), rd32(c->x[2] + 0xc));
        if (op) sl_script((uint8_t *)(uintptr_t)c->x[1], rd32(fc + 0xe464), rd32(fc + 0xdc10));  /* limited saving: no save left at the end of a chapter */
        if (op && c->x[2] && howto_skip(op[0], rd32(fc + 0xe464), rd32(fc + 0xdc10), rd32(c->x[2] + 8), rd32(c->x[2] + 0xc))) return 1;
        if (!op || (op[0] != 0x5a && op[0] != 0x20)) return 0;
        int id, id2 = 0, two = 0;
        if (op[0] == 0x20) id = op[2] & 1 ? rd32(fc + 0xe9ac + 4u * op[3]) : op[3];  /* CHARA_POSITION: mask byte 2, event id byte 3 */
        else {  /* EVENT_ANIME_CHANGE: mask byte 3, event id byte 4; sub-op 3 also looks up byte 5 */
            id = op[3] & 1 ? rd32(fc + 0xe9ac + 4u * op[4]) : op[4];
            id2 = op[3] & 2 ? rd32(fc + 0xe9ac + 4u * op[5]) : op[5];
            two = op[1] == 3;
        }
        if (chara_of_event(fc, id) && (!two || chara_of_event(fc, id2))) return 0;
        if (!told_op++) rt_log("guard: script op %#x for event %d without a character on map %d: skipped (the game would crash)\n", op[0],
                               two && chara_of_event(fc, id) ? id2 : id, rd32(fc + 0xdc10));
        return 1;
    }
    /* LoadMapInfo(this, data, ...): after the game's own body, a layer whose arrays were not allocated (LoadMapInfo allocates the tile array
     * +0x10, the sub array +0x18 and the attribute array +0x20 only when the layer's present byte +0 is set) loses the flags of what it lacks */
    static int inside;  /* call_indirect re-enters this hook: the second time the body runs */
    if (inside) return 0;
    uint64_t lr = c->x[30];
    gl1_shelf_map(battles_ended);
    {   /* its sheets are unpacked ahead (sheetahead.c) */
        const uint64_t app = rd64(IMG(0x465268)), gc = app ? rd64(app) : 0;
        sheetahead_map(gc ? rd32(gc + 0x19fe0) : 0, rd32(fc + 0xdc10), (const uint8_t *)(uintptr_t)c->x[1]);
    }
    inside = 1;
    call_indirect(c, IMG(off));
    inside = 0;
    c->x[30] = lr;
    int n = rd32(fc + 0xdc38);
    uint64_t arr = rd64(fc + 0xdc40);
    for (int k = 0; arr && k < n && k < 64; k++) {
        uint8_t *rec = (uint8_t *)(uintptr_t)(arr + 0x28u * (uint32_t)k);
        uint64_t r = (uint64_t)(uintptr_t)rec;
        int t = rec[0] && !rd64(r + 0x10), s1 = rec[1] && !rd64(r + 0x18), a = rec[2] && !rd64(r + 0x20);
        if (!t && !s1 && !a) continue;
        if (!told_layer++) rt_log("guard: map layer %d has %s flagged but not loaded: read as empty (the game would crash on it)\n", k,
                                  a ? "attributes" : t ? "tiles" : "a second array");
        if (t) rec[0] = 0;
        if (s1) rec[1] = 0;
        if (a) rec[2] = 0;
    }
    return 1;
}

/* Level cap (rewards.h). GameClass::LoadBootData 0x3dd110 copies the boot data's level table to a new buffer at GameClass+0x213f8 (inlined
 * ReadLevelData; 99 records used) and hands it to Java setupLevelTbl (a no-op here). At 0x3dd240, after both, that pointer is swapped
 * for the extended copy (the old buffer is left alone). Below the cap the game reads the same bytes as before. */
static void level_table(ctx_t *c) {
    uint64_t at = c->x[25] + 0x7420;
    if (at != c->x[19] + 0x213f8) { rt_log("level: table pointer not at GameClass+0x213f8 (%#llx), not extended\n", (unsigned long long)(at - c->x[19])); return; }
    uint64_t old = rd64(at);
    uint8_t *t = old ? malloc(LEVELCAP_TABLE_BYTES) : NULL;
    if (!t) return;
    levelcap_extend(t, (const uint8_t *)(uintptr_t)old);
    uint64_t v = (uint64_t)(uintptr_t)t;
    memcpy((void *)(uintptr_t)at, &v, 8);
    const uint8_t *r = t + 9 * (LEVELCAP_MAX - 1);
    rt_log("level: table extended to LV%d (LV%d: EXP %u, HP %d MP %d stat %d), cap LV%d\n", LEVELCAP_MAX, LEVELCAP_MAX,
           (unsigned)r[7] << 24 | (unsigned)r[8] << 16 | (unsigned)r[9] << 8 | r[10], (int16_t)(r[2] << 8 | r[3]), (int16_t)(r[4] << 8 | r[5]), r[6], g_level_cap);
}

/* GameClass::AddExp(game, slot, n) 0x3e6930, at its `bl min(exp + n, threshold(bound))` 0x3e69e8: the threshold w1 is raised to the
 * member's EXP before the call, so a cap lower than the save's level keeps its EXP (the level is clamped instead). The member: party slot
 * x25 of the current party (x22 = game + 0x213f8, its +0x2c), MEMBER_STATUS x24 + index * 0x4c4. */
void rt_level_pre(ctx_t *c, uint64_t addr) {
    static int tlog = -1;
    if (tlog < 0) { const char *e = getenv("FFD_LEVEL_LOG"); tlog = e && *e == '1'; }
    if (addr == 0x3dd240) { level_table(c); return; }
    if (addr == 0x39c6bc) {  /* AddEnemyDropData: cmp w23, w0 (the roll; lootrate.h) */
        int roll = (int)(uint32_t)c->x[0];
        c->x[23] = (uint64_t)(uint32_t)loot_drop_hook((int)(uint32_t)c->x[23], &roll);
        c->x[0] = (uint64_t)(uint32_t)roll;
        return;
    }
    if (addr == 0x384fb4) { const uint64_t b = c->x[21] - 0x7d78; who_is_there(b); bst_ended((unsigned)rd32(b + 0x7dec), rd32(b + 0x8bc4)); battle_ended((unsigned)rd32(b + 0x7dec), (unsigned)rd32(b + 0x7dd4), (int)(uint32_t)c->x[1]); return; }
    if (addr == 0x3a1470 || addr == 0x3a1480 || addr == 0x3a1494 || addr == 0x3a1498) {  /* SetMagicDamage full heal (x19 = target BTLACT) */
        if (g_level_cap == 99) return;
        int mp = addr == 0x3a1480 || addr == 0x3a1498, r = addr == 0x3a1498 ? 10 : 9, max = rd32(c->x[19] + (mp ? 0x34 : 0x2c));
        if (max > (int)(uint32_t)c->x[r]) c->x[r] = (uint64_t)(uint32_t)max;
        return;
    }
    if (addr == 0x3e350c) {  /* SetLV: no upper clamp in the game; at cap 99 left as it was */
        if (g_level_cap > 99 && (int)(uint32_t)c->x[0] > g_lv_bound) c->x[0] = (uint64_t)(uint32_t)g_lv_bound;
        return;
    }
    if (addr != 0x3e69e8) return;
    uint64_t g = c->x[19];
    int64_t party = rd32(c->x[22] + 0x2c);
    int idx = rd32(g + (uint64_t)(party << 5) + c->x[25] * 4 + 0x21428);
    int before = rd32(c->x[24] + (uint64_t)((int64_t)idx * 0x4c4) + 0x38), thr = (int)(uint32_t)c->x[1];
    if (tlog) rt_log("level: AddExp member %d exp %d -> %d (threshold LV%d %d)\n", idx, before, (int)(uint32_t)c->x[0], g_lv_bound + 1, thr);
    if (before > thr) c->x[1] = (uint64_t)(uint32_t)before;
}

static int steal_hook(ctx_t *c) {  /* BSC_GetParamValue(battle, BTLACT&, what): lootrate.h */
    static int inside;
    if (inside || (int32_t)c->x[2] != LOOT_ASK_STEAL || (g_steal_pct == 100 && !loot_log())) return 0;
    const uint64_t lr = c->x[30];
    inside = 1;
    call_indirect(c, IMG(0x3ab5e8));  /* the game's own body */
    inside = 0;
    c->x[30] = lr;
    c->x[0] = (uint64_t)(uint32_t)loot_steal_hook((int)(uint32_t)c->x[0]);
    return 1;
}

int rewards_hook(ctx_t *c, uint64_t off) {
    if (off == 0x3ab5e8) return steal_hook(c);
    if (off == 0x399ac8 || off == 0x39f1fc || off == 0x39fd44 || off == 0x3a1314) return hit_hook(c, off);
    if (off == 0x3b780c || off == 0x3ba3f0) return run_hook(c, off);
    if (off == 0x3b8cbc || off == 0x3b8e74) return stale_step_hook(c);
    if (off == 0x3bb03c || off == 0x3d292c) return guard_hook(c, off);
    if (off == 0x389d34) return dead_hook(c);
    if (off == 0x38a760) return slow_hook(c);
    if (off == 0x3a2904) return damage_hook(c);
    if (off == 0x3ab008) return setparam_hook(c);
    if (off == 0x3cf588) return encounter_hook(c);
    static int inside, logged, tlog = -1;
    if (tlog < 0) { const char *e = getenv("FFD_REWARD_LOG"); tlog = e && *e == '1'; }  /* tests: the totals after every call, 1x too */
    if (off == 0x39c4f8 && !inside && rd32(c->x[1] + 0x14) == 1) bst_beaten(rd32(c->x[1] + 0x10));
    if (inside || (!rewards_active() && !tlog)) return 0;
    uint64_t gc = game_class(), battle = c->x[0];
    if (!gc) return 0;
    int keep[3];
    for (int i = 0; i < 3; i++) {
        keep[i] = rd32(gc + RATE_OFF + 4u * i);
        if (g_reward_pct[i] > 100) wr32(gc + RATE_OFF + 4u * i, rewards_scale_pct(keep[i], g_reward_pct[i]));
    }
    int t0[3];
    for (int i = 0; i < 3; i++) t0[i] = rd32(battle + 0x7e04 + 4u * i);  /* BattleClass+0x7e04 / 08 / 0c: the battle's EXP / Gil / AP */
    if (!logged) {
        rt_log("rewards: %#llx with exp %d%% gil %d%% ap %d%% (the game's own rates %d / %d / %d)\n", (unsigned long long)off,
               g_reward_pct[0], g_reward_pct[1], g_reward_pct[2], keep[0], keep[1], keep[2]);
        logged = 1;
    }
    inside = 1;
    uint64_t lr = c->x[30];
    call_indirect(c, IMG(off));  /* the game's own body */
    c->x[30] = lr;
    inside = 0;
    for (int i = 0; i < 3; i++) {
        wr32(gc + RATE_OFF + 4u * i, keep[i]);
        if (g_reward_pct[i] < 100) wr32(battle + 0x7e04 + 4u * i, t0[i] + rewards_below_increase(rd32(battle + 0x7e04 + 4u * i) - t0[i], g_reward_pct[i]));
    }
    if (tlog)  /* BattleClass+0x7e04 / 08 / 0c = the battle's EXP / Gil / AP totals; GameClass money = [0x21488 + 4 * [0x21730]] */
        rt_log("rewards: after %#llx: battle exp %d gil %d ap %d, money %d\n", (unsigned long long)off, rd32(battle + 0x7e04),
               rd32(battle + 0x7e08), rd32(battle + 0x7e0c), rd32(gc + 0x21488 + 4u * (uint32_t)rd32(gc + 0x21730)));
    return 1;
}

/* ---- owner 12-12 cheats (F1 Gameplay rows, settings_host_t.game_helper): only on the field with nothing else running (the scene is the
 * field, no game menu / dialog / shop / save screen, the script's player lock and UI suspend counters at 0: padui's CX_FIELD + B36). */
static int field_idle(uint64_t gc) {
    uint8_t menu, dialog, shop, save;
    memcpy(&menu, (void *)(uintptr_t)(gc + 0x34460), 1); memcpy(&dialog, (void *)(uintptr_t)(gc + 0x4def0), 1);
    memcpy(&shop, (void *)(uintptr_t)(gc + 0x4d968), 1); memcpy(&save, (void *)(uintptr_t)(gc + 0x4e0c8), 1);
    return rd32(gc + 0x175f8) == 3 && !menu && !dialog && !shop && !save && rd32(gc + 0x350d0 + 0xe468) <= 0 && rd32(gc + 0x350d0 + 0xe46c) <= 0;
}
int rt_field_shown(void) {  /* runtime.h: field_idle without the script's locks */
    uint64_t gc = game_class();
    const uint8_t *g = (const uint8_t *)(uintptr_t)gc;
    if (!gc || rd32(gc + 0x175f8) != 3 || g[0x34460] || g[0x4def0] || g[0x4d968] || g[0x4e0c8]) return 0;
    return rd32(gc + 0x350d0 + 0x340) ? 2 : 1;
}
int rt_field_idle(void) { uint64_t gc = game_class(); return gc && field_idle(gc); }  /* anyjob.c */
int rewards_helper(int kind) {  /* 0 = HELPER_REFILL, 1 = HELPER_ADD_GIL (settings_ui.h) */
    uint64_t gc = game_class();
    if (!(kind == 0 ? g_cheat_refill : g_cheat_gil)) { rt_log("cheat: not allowed in this run\n"); return 0; }
    if (!gc) return -1;
    if (!field_idle(gc)) { rt_log("cheat: not now (only on the field with nothing running)\n"); return 0; }
    if (kind == 0) {  /* the party list GC+0x21428 + 0x20 * [GC+0x21424]: member ids, -1 = an empty place (the game looks at all eight); records GC+0x1a180 + id * 0x4c4 */
        int pi = rd32(gc + 0x21424), n = 0;
        for (int j = 0; j < 8 && pi >= 0 && pi < 3; j++) {
            int id = rd32(gc + 0x21428 + 0x20u * (uint32_t)pi + 4u * (uint32_t)j);
            if (id < 0 || id >= 24) continue;
            uint64_t m = gc + 0x1a180 + (uint64_t)id * 0x4c4;
            if (rd32(m + 0x118) > 0) wr32(m + 0x118, rd32(m + 0x1f0));  /* current HP = max (+0x1f0, SetJobStatus); a KO'd member stays KO'd */
            wr32(m + 0x11c, rd32(m + 0x1f4));                          /* MP = max */
            n++;
        }
        rt_log("cheat: refill HP / MP of %d party members\n", n);
        return 1;
    }
    uint64_t a = gc + 0x21488 + 4u * (uint32_t)rd32(gc + 0x21730);  /* GameClass::GetMoney */
    int v = rd32(a), nv = v >= 9999999 ? v : v + 10000 > 9999999 ? 9999999 : v + 10000;
    wr32(a, nv);
    rt_log("cheat: gil %d -> %d\n", v, nv);
    return 1;
}
