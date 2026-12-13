# Level cap (v0.1.1, owner via ORCH 12-13; worker M)

F1 > Gameplay > **Level cap**: LV 99 (default: the original game), LV 150, LV 255. Settings key `level_cap=99|150|255`.

## Rules
- **Growth past 99.** The game's level table has 99 records of 9 bytes (`docs/decomp/SAVES.md` B20.b2): HP s16 BE at +2, MP s16 BE
  at +4, a stat byte at +6, and threshold(i) = u32 BE at +7 = the total EXP of level i + 1. `levelcap_extend` (src/runtime/rewards_core.c,
  shared by both engines) adds records 99..254:
  - The EXP delta per level keeps growing by the mean LV90-99 step: delta(L) = delta(99) + (delta(99) - delta(90)) * (L - 99) / 9.
    LV100 = 11,797,613 EXP, LV128 = 30,647,633, LV150 = 52,706,263, LV200 = 126,559,913, LV255 = 245,850,403 (fits int32).
  - HP / MP / stat follow the LV90-99 slope: at LV255 the table gives HP 8848, MP 1449, stat 216.
  - The job rates and the game's own caps then apply unchanged: 9999 HP, 999 MP, 255 for the other stats. Past about LV200 these caps
    limit the gain.
- **The level comes from EXP.** It is never stored in the save (SAVES.md: recomputed by SetJobStatus after loading). The level is
  1 + the number of thresholds at or below the EXP, counted up to the cap.
- **EXP is never lowered.** AddExp clamps the new EXP to max(threshold(cap), the EXP before). A save made at LV255 and loaded with the
  cap at 99 shows LV99 and keeps its EXP; raising the cap again restores the level. A cap change takes effect on the next load, level-up
  or job change.
- **At cap 99 the game behaves exactly as the original.** The only differences are:
  - the unsigned loads, which give the same values for LV1..128;
  - the EXP clamp, which differs only for EXP above LV99, which the original game can't produce;
  - the extended table, whose records past 98 are never read at cap 99.
- **The 3-digit level** shows on the main-menu party list, the status screen and the battle results without any layout change; the game
  formats it as a number. Checked on screen, see below.

## 1.2.0 (generated code; tools/recomp/ffdrecomp.py LEVEL_PATCH / LEVEL_PRE, src/runtime/rewards.c)
- **Unsigned loads.** The member level index byte (MEMBER_STATUS+0x114) is loaded with `ldrsb`, so LV129+ would read as negative. The
  13 sites below, plus SetLV's `sxtb`, are generated as unsigned loads:
  - BattleClass::SetMemberStatus
  - FieldClass::GetCharaData / GetReferenceChara / MoveScript / SetMemberLevel
  - GameClass::SetLV / SetMemberEquipStatus / CalcViewAtc / LevelUp / GetUserMemberString (x3)
  - MenuClass::UseMagic
- **Loop bound.** The last level index `#0x62` is `g_lv_bound` (cap - 1) in SetJobStatus, both GetLevel functions, LevelUp, and the
  AddExp clamp index. GetUserMemberString's EXP-to-next test `#0x61` is `g_lv_bound - 1`: at the cap the status screen shows the game's
  own at-max text.
- **Pre-hooks** (rt_level_pre):
  - LoadBootData 0x3dd240 swaps the table pointer GameClass+0x213f8 for the extended copy.
  - SetLV 0x3e350c clamps a script level-up to the cap (only when the cap is above 99; the game has no upper clamp).
  - AddExp 0x3e69e8 raises the min() bound to the EXP before.

## 1.1.3 (g32 hooks, src/v113/rewards113.c levelcap113_install)
- **Layout.** Members are at GameClass+0x19208, the level byte is at +0x114, and the table pointer is at GameClass+0x20474. Loops count
  r = 1.. up to `#0x63` (Thumb imm8).
- **Unsigned loads.** 15 `ldrsb` / `asrs #24` sites are replaced by a hook that does the load unsigned and jumps past it:
  - SetMemberStatus 0x8dd16
  - GetCharaData 0xb3aca
  - GetReferenceChara 0xb4a1c
  - MoveScript 0xb989c, 0xb9c08
  - SetMemberLevel 0xba1ba
  - SetLV 0xc40d0, 0xc40e4
  - SetMemberEquipStatus 0xc481e
  - CalcViewAtc 0xc5fc8
  - LevelUp 0xc60d0
  - GetUserMemberString 0xc6dc0, 0xc6e10, 0xc6fac
  - UseMagic 0xdd280
  - ReadStartData 0xc1b66
- **Loop exits.** SetJobStatus 0xc2532, GetLevel 0xc44ca, GetLevel(int) 0xc6080: with a raised cap the count continues to the cap.
  1.1.3 LevelUp calls GetLevel(int), so it is covered.
- **Other hooks:**
  - The table swap at LoadBootData 0xbf5d2 (into a permanent guest buffer).
  - AddExp 0xc614a (the clamp index) and 0xc6178 (the bound raised to the EXP before).
  - GetUserMemberString 0xc6e14 (the EXP-to-next test).
  - The SetLV clamp at 0xc40e0.

## Battle (static reading, 1.2.0)
- **Where the level lives.** In battle it is an int32 (BTLACT+0x28). Enemy levels come from a u8 in their data.
- **Attacker's level.** It enters physical and magic damage linearly, for party attackers only: max(0, X*L/100 + L), with no square and
  no wrap.
- **Defender's level.** It does not enter damage directly. It does enter indirectly for party defenders, through the level-table stats:
  - Physical damage taken is scaled by (256 - VIT')/256.
  - Magic damage taken is scaled by (512 - INT' - MND')/512.
  - In both, v' = v for v < 100, else 100 + (v - 100)/2 (CalcParamLimitAdjust).
  - DEF and RES come from equipment only.
- **Other uses:** back attack uses t = max(0xe1, ((P - E) >> 2) + 0xef); battle scripts get the summed levels; no EXP/JP formula reads the level.
- **Measured** at the final boss (Elgo phase 1): see docs/orch (M report 12-13).

## Max HP / MP past 9999 / 999 (owner via ORCH 12-13; docs/decomp/HPCAP-B52.md)
- With the cap above 99 the party's max HP / MP ceiling is **32,767 / 9,999** (`g_hp_ceiling` / `g_mp_ceiling`, rewards.h); at cap 99 the
  game's own 9999 / 999. 32,767 keeps the save's u16 current HP and the game's int32 fixed-point / percent-of-HP formulas safe.
- Changed literals: SetJobStatus and SetMemberEquipStatus clamps, ItemEffect's max-up refusal (9998 / 998), menu / magic full heals
  (AddHitPoint(9999) / AddMagicPoint(999)), RECOVER op 0x13 (one member, the party). Battle full-heal specials (SetMagicDamage, Elixir type)
  fill to the target's max (the popup shows that amount; never less than 9999 / 999). The loader reads current HP / MP unsigned.
  Unchanged: per-hit damage / heal caps 9999 / 999, the max-up bonus clamp (9999 per bonus field), the 99999 flag path.
- 1.1.3: the 17 `ldr rt, [pc]` loads of those literals (the words at 0x95b88/c, 0xb80d8/c, 0xc2848/c, 0xc5040/4, 0xdd1a0/ac, 0xdd940/4)
  load the ceiling; ReadMemberData 0xccfc0 / 0xccfd4 unsigned.
- Reached (LV255, the reporter's save): Monk 15,096 HP / 735 MP, White Mage 10,576 HP / 2,483 MP, the same in both engines. 5 digits fit
  without layout changes: main menu, status, battle party window (4:3 and 16:9, touch and controller look), save-slot list.
- Hard at Elgo (1.2.0): LV99 3,522 taken per hit (max 5,832) vs 8,540 HP; LV255 3,718 (max 5,446) vs 15,096 HP.
