# Coverage of the recompiled code

Which of the 3,833 guest functions (and which branch-target blocks) a run actually executes. Opt-in; the normal build and its
generated C are unchanged (build/gen hash identical with and without this feature in the tree).

## Generator

`FFD_COVERAGE=1 .venv/bin/python -I tools/recomp/ffdrecomp.py ... <out>` (or `-DFFD_COVERAGE=ON` in CMake, which sets it for the
generator and writes `build/gen-cov`): every function starts with `g_cov_fn[i]++;`, every label (branch target the generator
already emits) with `g_cov_bb[j]++;` (plain `uint64_t`, single-threaded in practice), and `cov.c` holds the arrays and the table
(function offset, size, first block, block count; block offsets). `funcs.h` gets the two `extern` lines. Without the variable
nothing changes.

## Runtime

`src/runtime/cov.c` (built only with `-DFFD_COVERAGE`): `rt_cov_dump()` writes the text file `FFD_COV_OUT` (default `ffd-cov.txt`
in the working directory): `f <offset> <size> <count>` for every function and `b <offset> <count>` for every block (zero counts
included). Called at the end of `main_headless.c` and `main_sdl.c` (before `--done-file` is written) and from `atexit`.
Headless now also takes `--fixed-clock` / `FFD_FIXED_CLOCK=1` (as `main_sdl.c`: virtual clock, 800 audio frames per render, no
pacing), so runs are deterministic and take 1-4 s.

## Building

- Desktop: `make cov` (build/obj-cov, gen in build/gen-cov): `build/ffd-headless-cov`, `build/ffd-cov`.
- Android: `cd android && ./gradlew assembleCovDebug` (third flavour `cov`, app id `com.ffdimensions.recomp.cov`; needs `make cov`
  first for build/gen-cov). `tools/refdiff/refdiff.py setup-cov`, then `refdiff.py cov ROUTE` runs the refdiff route and pulls
  `files/ffd-cov.txt` to `build/coverage/dumps/android-ROUTE.txt`.

## Running and reporting

- `tools/coverage/run-desktop.py [title story world battle newgame pad]`: the refdiff routes scaled to 1280x720, the README New
  Game route, ten gamepad menu runs (one per field-menu entry) and a gamepad battle. Dumps in `build/coverage/dumps/`.
- `.venv/bin/python -I tools/coverage/covreport.py DUMP... [--out DIR]`: merges dumps (counts add), writes `report.md` and
  `functions.csv`. Names: exported C++ symbols (c++filt), then Ghidra names from `analysis/functions.tsv` (local, gitignored);
  class = outermost scope; the hot list is the difftest one (`HOT_RE` in tools/difftest/funcdiff.py).
- "Region bytes" (code between two branch targets, counted when its first block ran) is an upper bound for line coverage: the
  generator only has counters at labels, not after a conditional branch that falls through.

## Scene routes (12-07)
`refdiff.py` routes `shop sundries inn wmview magic boss menus` (fixtures: docs/SAVEEDIT.md) run on both desktop (`run-desktop.py shop ...`, `COV_SHOTS=all` keeps every
shot) and the RP5 (`refdiff.py cov ROUTE`). Merged result with all dumps: functions 1371 -> 1454 of 3833 (35.8% -> 37.9%), function bytes 543,212 -> 582,992
(54.2% -> 58.2%; with the taps-only `menus` route; the first keyed version reached 1456 / 584,440 / 8932 blocks). Per class (covered functions): MenuClass 63 -> 95 (shops, world map viewer), BattleClass 159 -> 173 (BattleMenuSkill,
StartBattleMenuSkill, CheckBattleMenuSkill, BattleMenuItem, boss death), GameClass 205 -> 216, FieldClass 310 -> 321 (MoveMessageSelect), JobsMenuScrollBar 0 -> 5, MtxParticle +5.
Still 0: `BattleMenuEquipChange` / `StartBattleMenuEquipChange` (the "Change" command is something else), `CalcNormalMagicAttackDmg`, `CalcMagicMpDamage`
(no MP-damage spell in this party), `MenuClass::UseItem`, `SetEquipStrong`, `EquipTakeOffAll`, the Seal shop entry points beyond Armorer, PurchaseScene/PasswordScene.

## Round 2 (12-07, later): B20 fields, more scenes, coverage by map and formation
Merged result with all dumps (39 desktop + 22 Android; desktop dumps of the sweeps and the tour are sums of 182 to 300 runs): functions 1454 -> **1537** of 3833 (35.8% -> 40.1% since round 0), function bytes 582,992 -> **607,924** (58.2% -> **60.7%**),
blocks 8859 -> 9833, region bytes 469,896 -> 508,460. Per class (covered functions): FieldClass 321 -> 351, BattleClass 173 -> 197, GameClass 215 -> 225, MenuClass 94 -> 99,
JobsMenuEquipList 0 -> 8, JobsMenuListControl 14 -> 17. What each addition reached (desktop `--fixed-clock` dumps, plus the Android cov flavour for the refdiff routes):
- **Round-1 "still 0" targets now reached:** `BattleMenuEquipChange`, `StartBattleMenuEquipChange` (+ `JobsMenuEquipList` x8): the battle **Item** command's top bar is the equipment tab
  (route `ether`); `CalcMagicMpDamage` (Ether / Dry Ether / Aspir in battle, route `ether`); `MenuClass::SetEquipStrong` (Optimize) and `EquipTakeOffAll` (Remove all) (route `jobs`);
  `ShopFuncItemBuyMagic`, `LearnMagicGlobal`, `IsLearnMagicGlobal` (routes `mshop`, `mshop2`); `GameClass::AddAp` (route `jobbattle`: a won battle as Warrior / White Mage / Black Mage).
- **Still 0:** `CalcNormalMagicAttackDmg` / `SetNormalMagicAttack` (no ordinary formation 1-800 of scenario 0 fires them, with the weak and the LV 60 party, 10-14 turns of Attack /
  Magic / Item / Defend; they belong to a later chapter's monsters), `MenuClass::UseItem` (dead code per B20), `PurchaseScene` / `PasswordScene` (14 + 9 functions, not on any
  menu path found), `DrawBattleMenuEquipChange` (the equip list is drawn by `JobsMenuEquipList` instead).
- **Maps and events:** `run-desktop.py tour NAME world-magic` visits all 182 maps of scenario 0 (`--map`, one run each, confirm every 60 frames + short walks; 0 crashes) and added about
  50 functions (`FieldClass::MoveConnectCertify` / `ModeConnectPause` / `ModeScenePause` family, `GetCharaData`, `SetCharaHide`, `AddEffect`, animation helpers, message cut). Opcodes that
  still never run in these tours need an NPC conversation with choices (YES_NO, DIVERGE, MAGIC / HP / MP / PARTY_EDIT effects, JOB_CONTROL, SAVE, WORLD_MAP): the tour cannot place the
  player in front of an NPC (a map's start event decides where he stands; `--goto` is a dumb walker).
- **Formation sweeps:** `run-desktop.py formations NAME FIXTURE FIRST LAST [TURNS]` runs one battle per formation id (`--battle`, the refdiff turn cycle) and sums the dumps:
  ids 1-300 with `world-magic` (weak party) and `world-strong` (LV 60): +24 functions (AddStatus, BSC_*, BattleResultDraw, BottomMsgDraw, EneActionTransform, ...); 301-800: nothing
  (no formation). `job-battle` ids 1-120: AddAp.
- **Dead end, recorded:** `--map` cannot enter another scenario. Writing `GameClass+0x19fe0` and calling `LoadStoryGameData` (returns 1) still serves scenario 0's maps (map 1012 looks the same
  with "scenario" 0, 2, 4; maps that exist only in another scenario crash `FieldClass::UpdateEventAppear`, a null event table); formation ids give the same monsters in every scenario.
  So the chapters 1-10 maps, shops and monsters stay untested until a run plays through a chapter switch (map 2901 event 0 `var5[0]=2` is an auto event on map load that did not start when
  the map was entered with `--map`; B's call). `cov.c` now installs a crash handler (coverage builds only) that writes the counts and a host backtrace.
- Scene routes added to `refdiff.py` (all desktop + RP5 cov): `mshop mshop2 jobs ether jobbattle ev902 ev1009 ev2010 ev2503 ev500` (fixtures: docs/SAVEEDIT.md). Direction **keys do not
  move the player in the ref flavour** (no `rt_pad_override`): the first version of the `ev*` routes with keys differed from frame 1 on every map (a harness artefact: recomp walks, ref stands),
  so the routes walk with touch drags. Confirm key `a` works in both flavours (shop routes).

## Round 3 (12-07, evening): other scenarios, normal magic, event opcodes
Merged result with all dumps (round 2's 61 + 106 new desktop dumps and 24 new Android ones; the round 2 set reproduces 1537 / 607,924 / 9833 exactly): functions 1537 -> **1583** of 3833 (41.3%), function bytes 607,924 -> **617,780**
(61.7%), blocks 9833 -> **10,674**, region bytes 508,460 -> **534,552**. Per class (covered functions): FieldClass 351 -> 369, BattleClass 197 -> 213, GameClass 225 -> 235, PaletteCtrlClass 14 -> 16. The reports are in
`build/coverage/r3/` (`base` = round 2, `all` = now). Still unnamed code and libvorbis dominate what is left (as in round 2).
- **Scenario switch** (`--map N:id:x:y:dir:SCENARIO`, docs/SAVEEDIT.md; B21.4 B worked at the first try): `run-desktop.py tour tour-sN world-magic N` visits every map of scenarios 1-12, 14, 15 (1,482 maps, 6 in parallel, about a minute per
  scenario). Crashes: scenario 4 map 2 (reached by 2011's exit door too: null+0x400 in `MoveCharaAction` of a character), scenario 6 map 625 (walking + confirm: null+0x10 in `MoveScript`),
  scenario 15 map 201 with held direction keys (garbage pointer in `f_3d978c`; not reproduced with the touch route). The original library crashes at the same address in the same function for the first two (RP5 tombstones in the evidence folders), so they are
  data/game bugs, not translation bugs. `cov.c`'s crash handler now prints the fault address.
  **12-12 status (M):** all three handled. Scenario 15 map 201: **fixed 12-07** (`f_3d978c` = `GameClass::Log`; the gformat "%s unreadable -> (null)" fix
  below; the tour's inputs run 2700 frames clean). Scenario 4 map 2: map 2's header marks layer 1 not present but with attributes, and `LoadMapInfo`
  allocates arrays only for present layers, so `GetLayerOfPosition` and `DrawMapField` read NULL + 0x400 (cell 24 + 100 * 10); always-on crash guard
  after `LoadMapInfo` clears flags whose array was not allocated (rewards.c / rewards113.c `guard`; the jump and the 2000 door path now load).
  Scenario 6 map 625: script op 0x20 CHARA_POSITION for event 6, which the map does not have (`GetCharaOfEventID` NULL); always-on guard skips
  op 0x20 / 0x5A for an event without a character, as the game itself does for op 0x1F (the tour's inputs now run to the end). Both engines;
  a one-time "guard:" log line when one fires.
- **Formations per scenario** (`run-desktop.py scnform NAME FIXTURE SCENARIO`; one battle per `form.bin` id of that section after the scenario switch, 12 turns): 1,887 formations, with `world-strong` (LV 60) and `world-magic` (weak).
  New: the `BSC_*` palette / event-start helpers, `SetBtlBgEffect`, `ChrActionRibra`, `EneActionZanntetuDead`, `SetPalRotate`, `SetPaletteFade`, `SetTargetNormalPhysicAttack`, ... Scenario 10 formation 176 crashes (null in `BattleScriptExec`; the original: same, fault 0).
- **Normal magic** (fixture `normalmagic`): **`CalcNormalMagicAttackDmg`, `SetNormalMagicAttack`, `SetTargetNormalMagicAttack` reached** (count 1 each per cast): Chocobo (magic 50, Aigis as Summoner) in formation 2; Vacuum Wave (113, Dusk as Monk) in formation 151 (banner, MP 130 -> 112, damage). Route `nmagic`: identical to the ref flavour.
  Enemy side (scenario 6 formations 120 / 123 = Argy + Cid / Argy 2 + Cid, routes `enemy120` / `enemy123`, LV 99 party, 7000-12,000 frames): the fights run (Haste / Protect / Reflect / Blizzaga banners, a cutscene
  end) but **magic 450 was not cast, no normal-magic call from enemy AI in any run**; the branch guards of bsc blocks 294 / 297 are still unevaluated.
- **Event opcodes** (fixtures `evfix`, routes below): YES_NO (maps 505 / 508 / 2501 + scenario 2 SAVE prompt), DIVERGE + SHOP (902 / 2517 / 2612), JOB_CONTROL + MAGIC (2011 crystal), GOTO_RANDOM (scenario 5 maps 2002 / 2004), SAVE (scenario 2 / 3 / 4 / 6 arrival events, the
  save file list), and via common event 265 (`dbg`): HP / MP / COND, PARTY_EDIT (field menu), WORLD_MAP. New functions: `SetMemberHp/Mp/Condition/Level`, `GameClass::SetLV`, `AddJp`, `LearnJob`, `ForgetJob`, `ForgetMagic`, `SetMessageDiverge`, `IsSelectedEvent`,
  `StartEndSaveScene`, `GetSaveSceneResultCode`, `CreateStoryTitleAll`, `SetMemory/GetMemory`, `ModeEnd`, `UpdatePaletteChange`, `AddEntryPartyMember`, ...
- **Reached:** `CalcNormalMagicAttackDmg` / `SetNormalMagicAttack`. **Still 0:** `PurchaseScene` / `PasswordScene`, `MenuClass::UseItem`, `DrawBattleMenuEquipChange` (dead per B21).
- Android: `refdiff.py diff ROUTE --cov` runs the coverage flavour (recompiled code + counters) against the ref flavour and writes `build/coverage/dumps/android-ROUTE.txt`; the owner's installed recomp app is not touched.

## Round 4 (12-07, night): play routes of scenarios 1-15, forced enemy magic, big zeros
Merged result with all dumps (round 3's set + 80 new desktop dumps, 14 new Android ones): functions 1583 -> **1593** of 3833 (41.6%), function bytes 617,780 -> **618,752** (61.8%), blocks 10,674 -> **10,792**,
region bytes 534,552 -> **538,480**. New: `CallItemEvent`, `SetMemberCondition`, `IsSetMemberSlotAbility`, `IsEquipChangeAbility`, `CheckRemoveAbilityEquipChange`, `MenuWidget::SetActiveItem`, `IsCharaShow`, `vector2::operator-=`,
`JobsMenuSlidePad::GetPadSize`, `SoundCtrlClass::IsPlayBGM`. The gain is small on purpose: what is left is mostly code no play path reaches (table below). Reports: `build/coverage/r4/all`.
Tools (`tools/coverage/play.py`; needs `orig/obb` and `make cov`): `scan` lists every event of scenarios 1-12, 14, 15 (battle events = a `VAR_LIST [0]=N` before `CALL ev 257`, shops, YES_NO, SAVE, ...);
`evbattles NAME FIXTURE SCN [--goto]` hops (`--map` with the scenario switch) to every battle event, sets its appear flags (`--flag`, after the hop: the type-1 map change clears flag group 0), walks to its cell with
`--goto` (desktop only) and plays confirm / Attack / target taps plus battle turns after the `BattleMenuMain` tag; `interact` does the same for the shop / inn / save / list NPCs (stand below the cell, face up, key cycle).
Results (LV 99 `normalmagic99` and LV 60 `world-strong` parties; 7000 frames, 1-4 s per run): 222 battle events, **66 reached their battle** (auto and range events of scenarios 1-12; `select` and `call` events cannot be started
this way: the NPC's tile and the caller are not placed), 336 NPC events tried in towns, 180 ran their script. The only crashes: scenario 4 map 2 (known) and the chapter prompt below.
- **Play routes (refdiff, `refdiff.py list`: `play1 ... play15`, table `PLAY` in refdiff.py)**: one route per scenario, 2-5 phases of 2400 frames: `--map` to a town (walk below an NPC with a shop / inn / save / list event with touch drags, turn up, talk) or to a
  battle event (walk to its cell with drags, 11 frames per tile, or let its auto event run; appear flags by `--flag`), confirm / Attack / target taps, five `--back` before the next hop (a map change waits for a free field: the first version
  stalled on an open shop). Touch only, so the ref flavour runs them. Verified on the desktop first (map loads and `ENCOUNT` lines in the hook log): 1-3 battles per scenario.
  recomp (cov flavour) vs ref on the RP5, frames compared byte for byte: **play1 98, play2 98, play3 98, play4 74, play5 74, play6 122, play7 74, play8 74, play9 122, play10 98, play11 122, play12 98, play15 50: 1,222 frames, all identical.**
  (Reached: scenario 1/2 map 305/302 shops, 405 (ev 1 battle), 800; 3: 710, 700, maps 3 and 101 battles; 4: 204, 202, 524 auto battle; 5: 103, 101, 808; 6: 404, 401, 1005, 1125 (Argy / Cid), 1601; 7: 308, 303, 505; 8: 604, 603, 1130;
  9: 303, 302, 810, 813, 825 (3 battles); 10: 304, 303, 100, 441; 11: 801, 800, 600, 2430, 2435; 12: 804, 1620, 1631; 15: 200.) Two first runs (play1-3) failed only because two loops used the device at once (a harness slip, repeated cleanly: identical).
- **Chapter prompt crash on the desktop only: ROOT-CAUSED and fixed (round 5, 12-07).** Scenario 12 / 15 map 2500 event 1 (NPC at (9,10), YES_NO, then opcode 0x61 DOWNLOAD = the online chapter prompt, `MoveConnectCertify`): the recompiled desktop build crashed in
  `imp___vsprintf_chk` -> `gformat` -> `snprintf` (fault address ASCII "...FL_scen..." used as a pointer), called from `f_3d978c` (`GameClass::Log(this, fmt, ...)`, a vsprintf log formatter) via `f_3b5dd4`. Reproduce with the key-driven `play.py interact` cycle on map 2500 (the touch-only `s12m2500` / `s15m2500` routes never reach it on the desktop: they survived before and after).
  Evidence (temporary debug in `imp___vsprintf_chk`, removed): fmt `Continuing on to "%s".`, no arguments but x2 = the one `%s`; the va_list is well formed (gr_offs -48, vr_offs -128, the save area holds x2..x7 exactly as `f_3d978c` stored them at sp+0x80..0xa8), so **gformat read the right slot**. What `f_3b5dd4` passes in x2 is
  `LD64(table + idx * 0x30)` with `table` = a heap array of **7** 0x30-byte records (name pointer first, allocation of 40 + 7 * 48 = 376 bytes) and `idx` = **13** (`this+0xfbb0+8` + 1: the scenario id 12 + 1): a game **out-of-bounds read** of 6 records past the end (the source is a lookup of the next chapter's name in a short table; entries 0..6 are valid rodata name pointers). So the argument is whatever the heap holds
  `0x270` bytes after the array. Desktop (macOS malloc): the neighbouring allocations, first word `0x0000007300000001` (an ASCII-looking non-pointer) -> `snprintf` faults. **RP5 (bionic / scudo, measured with a temporary `rt_log` in the cov APK, same route, 33 frames): idx = 13 too, the same 7-entry table, and the slot reads `0`**, so bionic's `%s` prints `(null)` and the game is fine; it
  is not a translation difference and not a va_list bug, the game has the same bad index on the device and survives by the allocator's luck (a zero word). Bionic does not validate pointers: with a stray non-zero value the original would crash on the device too.
  Fix (`src/runtime/imports_libc.c`, runtime only, gen unchanged): a `%s` argument that is NULL **or not readable memory** (`host_readable`: a 1-byte `write()` into a pipe, `VirtualQuery` on Windows) prints `(null)`. For this call that is exactly the device's output; for other garbage pointers it is a desktop-only safety net (bionic would crash or print junk; the desktop heap cannot reproduce scudo's contents).
  The same pass made `gformat` match bionic where the vectors differed: `%hd/%hhd/%hu/%hhu/%hx` now truncate to 16 / 8 bits (they printed the full value), `%s` longer than 511 characters is no longer truncated, `%p` prints `0x` + lower-case hex (also NULL: `0x0`; the host's `%p` is `(nil)` on glibc and has no prefix on Windows). Other users of `gformat` (`fprintf`, `vfprintf`, `__vsnprintf_chk`, `__vsprintf_chk`, `vasprintf`, `syslog`) get the same behaviour; no other call site was wrong in the va_list handling (checked against the AAPCS64 `va_arg` algorithm: `gr_offs < 0` -> save area then `+= 8`, `vr_offs < 0` -> `+= 16`, then 8-byte stack slots in order).
  Test: `tools/difftest/fmttest.sh` (docs/DIFFTEST.md "gformat"): 21 printf vectors through a synthetic AArch64 va_list (5 register splits each, 32-bit ints with garbage upper halves) against bionic's `snprintf` output recorded on the RP5, plus the unreadable-`%s` case: 106 checks, 0 failures (the old gformat fails the `%h*` vector and crashes on the unreadable pointer).
  Routes after the fix: desktop `s12m2500`, `s15m2500`, the `interact` repro for scenario 12 and 15, `play1`, `play6`, `title`: rc 0. RP5 refdiff cov vs ref: `s12m2500` and `s15m2500` 33 / 33 frames identical.
- **Step 3: enemy normal magic forced (recomp only).** New test option `--force-rand FRAME:MAXSEQ` (game.c test-script section + a NULL-by-default hook pointer in `imp_rand`): from FRAME the three `GameClass::Rand` calls of TRIGGERS B21.9 item 2 are forced
  (`Rand(101)` -> 61..100, `Rand(40)` -> 31..39, then `Rand(101)` -> 0..20; the argument n is read from the stack of the wrapper `f_380768` that Rand calls; other Rand calls (Rand(9), ...) between the first two and up to 600 frames between the second and the third are
  allowed because script 450 runs when the cast starts); stops after MAXSEQ complete sequences. Route `run-desktop.py enemyforce [120|123]` (scenario 6, LV 99 party that only pages text, formation 120 / 123, 5000 frames): three sequences complete, 450 is cast three times (frames 3256 -> 3384, 4028 -> 4156, 4812 -> 4940),
  **`CalcNormalMagicAttackDmg` entered 3 times, `SetNormalMagicAttack` 3** (also in 123). Party alive (Aigis 3393 -> 2859 HP), Argy and Cid alive, no crash. Forcing Rand needs the guest registers, which the ref flavour's import shim does not have, so this is **recomp only**; the ref flavour runs the same fight unforced
  (routes `enemy120` / `enemy123`, identical, round 3). The default build is unchanged (hook off, gen hash 57dbf32d... with `LC_ALL=C sort`).

### Still 0 entries: the biggest functions (2,240 functions, 383,224 bytes)
Evidence: direct callers from the generated C (`f_xxxx(c)`), mentions of the address (`IMG(0x...)`) and data pointers (`R_AARCH64_RELATIVE` addends) in the ELF; classes from the export names. Counts are from the merged dumps.
| function(s) | bytes | verdict | evidence |
|---|---|---|---|
| `vorbis_encode_setup_init` (0x35c370) and the encoder: `_vp_psy_init` (0x352124), `_vp_couple_quantize_normalize`, `floor1_fit` / `floor1_encode`, `mdct_forward`, `vorbis_lpc_to_lsp` / `_from_data`, `vorbis_analysis_*`, `vorbis_bitrate_addblock`, `_ve_envelope_*`, `res1_forward` / `res2_forward`, `vorbis_staticbook_pack`, `vorbis_encode_ctl`, the unnamed 0x34f73c / 0x3528dc / 0x359340 / 0x35ad48 / 0x35de9c / 0x3564fc / 0x353dd4 / 0x349668 / 0x358ca8 / 0x35a5d4 (the encoder's psy tables, `drft_forward` / `drft_backward` and their radix passes) | about 60,000 | **dead** | libvorbis encoder linked in whole; the game only decodes (`ov_*` entered). Callers are only other zero encoder functions (`vorbis_encode_init` has 0 entries, nothing outside the library calls it); `_vp_psy_init` is called from `0x345b8c` (entered 66,277 times: the shared `_vds_shared_init`), but its own count is 0, so that call is the encoder-only branch. |
| `ov_crosslap`, `vorbis_synthesis_lapout`, `ov_raw_seek_lap` (0x362150), `ov_time_seek_lap` (0x36264c), `ov_pcm_seek_lap`, `ov_*_page_lap` | about 6,000 | **dead** (unused API) | libvorbisfile's crossfading seek calls; no game function calls any `_lap` entry (callers are the `_lap` wrappers themselves; `ov_read_float` does not reach `ov_crosslap` in the game's use). |
| `PurchaseScene::Exec` (0x415274, 5244), `::Draw` (1448), `::CheckItemState`, `GetUUID` (0x38004c), `PasswordScene::Exec` (2420) / `Draw` (1016), `MtxHttpConnection`, `MyLocalString` | about 22,000 | **dead** | NOTES.md (gen 11, checked in the binary): `PasswordScene` has no caller, PLT entry or pointer; `PurchaseScene::Start` is only reachable from the title button id 13 (never added) and two unreachable states of `MoveConnectCertify`; `MainFunc` calls `Exec` only while `GameClass+0x4d968` is set and only `Start` sets it. `GetUUID` users are those two scenes. |
| 0x41c750-0x43xxxx: `__cxa_demangle` (0x41c750, 1656) and the Itanium demangler's ~100 unnamed functions (0x41ce98 2044, 0x41d7d4 4016, 0x421668 4036, 0x4226e4 2380, 0x41e784 2692, 0x429b5c 2544, 0x42574c 1464, ...), `__gxx_personality_v0` 0x430830, `__cxa_call_unexpected`, `__dynamic_cast` 0x4322c4, libunwind / DWARF pass (0x4339c8-0x436b38: 0x4349c4 2848, 0x435cc0 2500, 0x43457c, 0x4357dc, 0x436684, ...), `std::terminate`, `__cxa_guard_*`, the `operator new(align_val_t)` family | about 110,000 | **dead in practice** (needs a thrown C++ exception or `terminate`) | the libc++abi / libunwind code statically linked in: `__cxa_demangle` is called only from `std::terminate`'s handler path (`0x41c5a4`), the personality routine and the unwinder only by `_Unwind_RaiseException` after a `throw`. The game and the generated code never throw (0 entries on every route, including 17 crash-free tours); the unnamed functions' callers are all in this range. |
| `MtxWavFileReader::Open` (0x375470, 1004) and 7 more | 1,824 | **dead** | 0 callers, no pointers; sound effects are OGG (`MtxSoundManager` entered). |
| `GameClass::InputDialogExec` (784), `GameClass::MakeEntryList` (804), `SetICPData` (672), `drawQuadTexture` (580), `BattleClass::MovePlayerTargetCursor` (624), `Quaternion::FromPitchHeadBank` (1032) + 2 | about 4,500 | **dead** | no direct caller, no `IMG` mention, no relocation (the pad / touch builds replaced `InputDialog`, the entry list and the target cursor). |
| `MenuClass::UseItem` (556) | 556 | dead (B20/B21) | only `ItemFunc` calls it, in a branch the menu never takes (the Item menu uses its own use path). |
| `BattleClass::ActionChainExprosion` (0x3a91b4, 1024), `EneActionSwap` (0x3a8c2c, 980) | 2,004 | **dead with shipped data** (B27, TRIGGERS.md) | switch targets of `ChrActionExec`: EneActionSwap (kind 0x1d) is queued only by bsc opcode 0x3c, which never occurs in bsc.dat; ActionChainExprosion (kind 0x21) needs magic body[27] == 11, which no magic has (323 Self-destruct has 10). Reachable only with patched data copies; runtime-checked 12-08 (TRIGGERS.md "B27 runtime results"): the swap patch enters `EneActionSwap`, and the chain needs magic 323's script id set to 0 as well as body[27] = 11 (`ChrActionMagicUse` is only reached for a magic whose script id is < 1). Their coverage stays 0 with shipped data. |
| `GameClass::IsSetMemberSlotAbilityToUpper` (0x3e5980, 932), `GameClass::MakeList_Mgc` (680) | 1,612 | **reachable** | callers `MenuClass::AbilityFunc` (12,146 entries) and `InitMenuMode` / `MagicFunc` are covered: the missing branch is "move the equipped ability to an upper slot" (Ability menu, an ability already in a lower slot, `--ability` save edit + L / R) and the magic list for a member while another list is open; reachable from the field menus by a longer pad script. |
| `MenuClass::DrawMagicHelp` (0x410cfc, 768) | 768 | **reachable** | called from `DrawMagic` (200 entries): the help box of the Magic menu (help toggle on a spell). Needs the pad "help" key in the field Magic menu. |
| `FieldClass::AddScriptButton` (0x3d5c54, 852) | 852 | **reachable** | opcode 0xa0 SYSTEM_BUTTON_SET (EVENTS.md); present in common events 267 / 280 of every scenario's map 10000 (`evdump.py --find opa0`), guarded by flags we never set (the on-screen "script button", e.g. the chapter select / skip button). |
| `SpriteClass::Draw` (0x41aa74, 844) and 14 more `SpriteClass` | 2,052 | unclear (probably dead) | `MainDraw` is entered 42M times but the sprite list is never non-empty; `FlushSprite` has 0 callers. |
| unnamed 0x427ffc, 0x4288c8, 0x42b734, 0x42fec8, 0x42c154, 0x431d14, 0x42c9e4 ... (callers 0, one relocation each) | about 8,000 | dead (libc++ / abi vtable entries) | referenced only from vtables in the libc++abi range, whose classes are never constructed (0 entries on every neighbour). |
Of the 2,240 functions at 0: 300 (107,164 bytes) sit in the libvorbis range 0x344000-0x36c000 (encoder + `_lap` seeks) and 464 (111,476 bytes) in the libc++abi / libunwind range 0x41c000-0x439cd0, i.e. ~57% of the uncovered bytes are library code the game cannot call; the rest is mostly unnamed code outside the Ghidra names plus the dead purchase / password / HTTP / wav / dialog code. The reachable game-code leftovers are a few dozen functions
(Ability slot-up, Magic help, script buttons, two enemy action kinds) that need pad-key scripts or a specific enemy rather than more maps and formations.
