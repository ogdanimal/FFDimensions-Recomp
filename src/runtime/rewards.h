/* Battle reward rates (owner 12-11, RC3): EXP / Gil / JP x0.5..x4. Both engines scale the game's OWN reward percentages
 * (GameClass+0x169d4 / d8 / dc in 1.2.0, +0x15d8c / 90 / 94 in 1.1.3; normally 100) around BattleClass::AddEnemyDropData (once per
 * defeated enemy) and the AddDropExp / Gil / AP helpers, then put them back. The game's own math and caps apply unchanged:
 * per enemy reward * pct / 100 (floor); below 1x the game adds the full reward and the battle total's increase is scaled instead
 * (floor, but >= 1 when it was > 0); battle totals capped at 9,999,999 (EXP, Gil), 999 per enemy for AP; the results screen
 * shows the scaled numbers. At 100 / 100 / 100 the hooks return at once (the original, byte-identical). */
#pragma once
#include <stdint.h>

/* Is a blocking event running on the field? 1 yes, 0 no, -1 the field has no event lists now (no game function may be asked). f = FieldClass.
 * The same answer as the game's FieldClass::CheckSyncEventActive (1.2.0 0x3d051c, 1.1.3 0xb5fa8), read here with every pointer tested. The game's
 * function reads the lists without a test, and ReleaseEvent leaves them null from the battle until the field is loaded again: on the field's
 * first frames after a battle (GameClass scene = field already, the field's mode word still battle) it crashed (12-22: a language change that
 * waited for a quiet moment; M on the Mac and the RP5, W under ASan). Never call the game's function from our code */
int field_sync_event(uint64_t f);       /* rewards.c */
int field113_sync_event(uint32_t f);    /* v113/rewards113.c */

void rewards_set(int exp_pct, int gil_pct, int jp_pct);  /* settings_apply_enhancements; 50..400, or 0 = Off (no battle EXP / Gil / AP) */
extern int g_reward_pct[3];  /* exp, gil, jp in percent */
void loot_set(int drop_pct, int steal_pct);  /* lootrate.h */
extern int g_drop_pct, g_steal_pct;
int loot_drop_hook(int threshold, int *roll);  /* both engines: the number the roll is compared with (the roll itself only changes in a test); the answer about the steal byte */
int loot_steal_hook(int factor);
int loot_log(void);                  /* TEST FFD_REWARD_LOG=1 */
int rewards_active(void);    /* any rate != 100 */
/* the game's percentage p scaled by our rate q (percent): p * q / 100, at least 1 when p > 0 */
int rewards_scale_pct(int p, int q);
int menu_se_off(int id, int from_script);  /* 1 = Menu sounds is off and this is one of them */
int howto_skip(int op, int scenario, int map, int event, int line);  /* 1 = "How to Play" would open by itself here: leave it out (owner 12-23) */
int rewards_below_increase(int d, int q);  /* rates < 100: the total's increase d scaled, >= 1 when d > 0 */

/* Encounter rate (owner 12-11): 100 (default, the original), 50, 25, 0 = no random battles. The map's encounter ratio
 * (FieldClass+0xad0 in 1.2.0: set from the map info on LoadMap or by script op 0x3a) is what the field's event script reads with
 * map(.., 0, 0) through FieldClass::GetReferenceMap; that read returns ratio * pct / 100. Scripted battles (op 0x50 with a fixed
 * formation) do not read it. */
extern int g_encounter_pct;
void encounter_set(int pct);
int encounter_scale(int ratio);

/* Invincible (owner 12-11): party members take no HP damage. The pending HP change (1.2.0 BTLACT+0xc8 + +0xcc, 1.1.3 +0xc4 + +0xc8)
 * is cleared before BattleClass::ReflectionDamageOne applies it, when it is negative and the target is a party member. Exempt: battles
 * whose "losing continues the story" bit is set (1.2.0 BattleClass+0x7dd4 bit 1, 1.1.3 +0x737c bit 1, read by BattleScaduleLose: no
 * game over), so a battle meant to be lost still ends. Owner 12-11: KO, Petrify, Slow Petrify and Doom (status bits 7, 6, 8, 15 of the
 * status word, 1.2.0 BTLACT+0xb4 / 1.1.3 +0xb0) are stripped from the pending ADD word (1.2.0 +0xe0 | +0xe4, 1.1.3 +0xdc | +0xe0; AddStatus),
 * the instant-death flag (bit 16 of 1.2.0 +0xbc / 1.1.3 +0xb8) is cleared, and BattleClass::DeadBtlCharacter does nothing for a party
 * member (HP kept >= 1, KO bit cleared). Other statuses (poison, sleep, blind, ...) are unchanged. */
/* A battle is over (the end of BattleClass::EndBattle, 1.2.0 0x384fb4, 1.1.3 0x7f8a2). result: the battle's own word (1.2.0 BattleClass+0x7dec, 1.1.3 +0x7394;
 * GetBattleResult reads its copy in place), flags: +0x7dd4 / +0x737c, next: the mode after it (+0x8bb0 / +0x8004): 1 = the title, the Game Over */
enum { BATTLE_WON = 0x100, BATTLE_LOST = 0x200, BATTLE_ESCAPED = 0x400 };
enum { BATTLE_NEXT_TITLE = 1, BATTLE_NEXT_FIELD = 3 };  /* next: lost, and not back to the field = a Game Over */
int test_battle_hp(int foe, int full);  /* TEST FFD_TEST_BATTLE_HP=E,P: every battle begins with so many % of the enemies' and of the party's HP, at least 1 HP. The HP to begin with, 0 = as it is */
void battle_ended(unsigned result, unsigned flags, int next);
extern unsigned battles_ended;  /* how many since the start */
extern void (*battle_ended_note)(unsigned result, unsigned flags, int next);  /* the host's (a run's counts); NULL = nobody asks */
#define INVINCIBLE_STATUS_MASK 0x81c0u  /* Doom 0x8000 | Slow Petrify 0x100 | KO 0x80 | Petrify 0x40 */
extern int g_invincible;
void invincible_set(int on);

/* Difficulty (owner 12-12, docs/FEATURES-0.1-M.md 4): 0 Easy, 1 Normal (default: the original, every hook returns at once), 2 Hard.
 * Enemy max / current HP x0.75 / x1.5, scaled once per battle before its first hit (the hit hooks below; InitBtlStatus resets).
 * Damage an enemy deals to a party member x0.5 / x1.5: the change one hit makes to the target's display/pending HP field (1.2.0 BTLACT+0xc8,
 * 1.1.3 +0xc4) right after BattleClass::SetNormalPhysicAttack / SetNormalMagicAttack / SetMagicDamage (the outermost one), so the damage
 * number shown and the HP change agree (the popup reads that field, PlayDamageEfc). A hit stays >= 1, the game's -9999 clamp is kept.
 * Battles where losing continues the story (the lose bit, as Invincible) are left alone on every setting. */
extern int g_difficulty;
void difficulty_set(int d);
int difficulty_hp_pct(void);              /* 75 / 100 / 150 */
int difficulty_scale_hp(int hp);          /* >= 1 when hp > 0 */
int difficulty_scale_hit(int d);          /* d < 0 = damage: scaled, at least -1, at most -9999 */
/* Enemies follow your level (owner 12-23): Off (standard) or On, multiplied with Difficulty, on the same hooks. One factor a battle, set at its first
 * hit: the average level of the fighting heroes (KO'd and guests too) against the highest level among the enemies. Nothing changes while they are at
 * most 4 levels and a tenth of the enemies' level apart; beyond that 5 % for each level, from 75 % to 150 %. EXP, Gil, AP and loot stay */
void follow_set(int on);
int follow_on(void);
int follow_pct(int party, int enemy);
int follow_battle(int party_sum, int heroes, int enemy);  /* a battle's first hit; gives its factor */
int fight_scaled(void);                   /* Difficulty is not Normal, or this is On: the hooks have something to do */

/* owner 12-12 cheats for the F1 rows (settings_host_t.game_helper, HELPER_* of settings_ui.h): 1 done, 0 not now (only on the field with no event,
 * menu or battle running), -1 failed. 1.2.0: rewards.c; 1.1.3: rewards113_helper (src/v113/rewards113.c). */
int rewards_helper(int kind);
/* "Return to title" (host/game.c, v113/proto_game.c): no game is loaded; it can be done now; a battle; something else is open or running */
enum { TITLE_NO_GAME = -1, TITLE_CAN, TITLE_BATTLE, TITLE_BUSY };

/* Hold to run (owner 12-12, docs/FEATURES-0.1-M.md 3): while run is held (left trigger / Shift / script key "run") or "Always run" is on,
 * the player's walk takes half the frames per tile: FieldClass::CalcCharaAnimeSpeed (the step's frame count) is halved while
 * FieldClass::MoveCharaControl (the player's own control; skipped under the event field lock) runs. Scripted moves are untouched. */
enum { RUN_KEY = 1, RUN_TRIGGER = 2, RUN_SCRIPT = 4, RUN_WALK = 8 /* placebtn.c: the sprint button of walking */ };
void run_hold(int src, int on);
void run_always_set(int on);
int run_always(void);
/* the two cheats below: 0 = refused (a Dimensional Job Fiesta run that does not allow them) */
extern int g_cheat_refill, g_cheat_gil;
void cheats_set(int refill, int gil);
int run_active(void);
int run_scale_frames(int frames);  /* halved (odd counts alternate down / up), at least 1 */

/* issue #8 step guard (owner 12-15, docs/decomp/ISSUE8-GUARD-B95.md): the engine hooks (rewards.c / rewards113.c, inside the
 * MoveCharaControl wrapper) call these; the state is shared. A cell is the hero's (map, layer, x, y). */
typedef struct { int map, layer, x, y, h, dir; } stepguard_cell;
int stepguard_mode(void);  /* 0 off, 1 log only, 2 on (default; TEST FFD_STEP_GUARD=off|log) */
int stepguard_log_on(void);  /* TEST FFD_STEP_LOG: every test and its result */
/* the hero under control this frame (skip: a script, a lock, the 3D view or a ride: nothing is tested and the cell counts as placed);
 * returns 1 when this cell must be tested now (once per cell) */
int stepguard_need_test(int skip, const stepguard_cell *cur);
/* the CheckMovePass result of that test (0 pass, 1 the map blocks, 2 a chara) and whether the hero stands on the cell centre;
 * returns 1 when the hero is to be put back on *back (the last cell a step under control left them on that passed) */
int stepguard_result(int result, int centred, const stepguard_cell *cur, stepguard_cell *back);
int stepguard_log_once(int map);  /* 1 for the first guard line on this map (the normal log gets one per map) */

/* Level cap (owner, v0.1.1): 99 (default: the original), 150 or 255. The game's level table (GameClass+0x213f8 in 1.2.0) holds 99
 * 9-byte records (HP s16 BE at +2, MP s16 BE at +4, stat u8 at +6, threshold u32 BE at +7 = the total EXP of level i + 1); it is
 * extended to LEVELCAP_MAX records once, at load: EXP deltas keep growing by the mean LV90-99 step, HP / MP / stat by the mean LV90-99
 * slope (the job rates and the 9999 / 999 / 255 caps of SetJobStatus then apply). The level is the number of thresholds below the
 * EXP, counted up to levelcap_bound() (98 = LV99, as the game). A member's level index byte is read unsigned (the same below LV128).
 * AddExp never lowers the stored EXP: it clamps to max(threshold(bound), the EXP before), so a lower cap only lowers the level. */
#define LEVELCAP_MAX 255
#define LEVELCAP_TABLE_BYTES (9 * LEVELCAP_MAX + 16)
/* Party max HP / MP ceiling (owner v0.1.1, docs/decomp/HPCAP-B52.md): with the cap above 99 the game's 9999 / 999 clamps and full-heal
 * amounts become 32767 / 9999 (the save keeps current HP / MP as u16, the loader reads them unsigned; 32767 keeps the game's int32
 * fixed-point and percent-of-HP formulas clear of overflow). Per-hit damage / heal caps stay 9999 / 999, except the battle full-heal
 * specials (Elixir type), which fill to the target's max. */
#define LEVELCAP_HP_MAX 32767
#define LEVELCAP_MP_MAX 9999
extern int g_hp_ceiling, g_mp_ceiling;
extern int g_level_cap;
void levelcap_set(int cap);               /* 99 / 150 / 255; anything else = 99 */
int levelcap_bound(void);                 /* the last level index: cap - 1 */
void levelcap_extend(uint8_t *dst, const uint8_t *src);  /* dst: LEVELCAP_TABLE_BYTES; src: the game's 99 records (893 bytes) */
