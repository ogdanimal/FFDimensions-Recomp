# saveedit and the test fixtures (worker M, 12-07)

`tools/saveedit/saveedit.py` (python3, stdlib only) reads and edits `save.bin` (260,000 bytes, layout in `docs/decomp/SAVES.md`) and
recomputes the checksums: slot byte 0x3b5b (sum of bytes 0..0x3b5a, low byte) and, for the suspend slot 15, the tail byte 0x5a9c
(sum of bytes 1..0x5a9b; the game does not verify it). Saves are game data: fixtures live in `build/fixtures/<name>/` (gitignored).

```
saveedit.py dump SAVE [--slot N] [--all] [--flags]   party, exp, HP/MP, gil, items, map, player tile, flags
saveedit.py set  SAVE [-o OUT] [--slot N] --map ID --pos X,Y[,DIR] --gil N --item potion:10 --exp M=N --hp M=N --mp M=N --jp M=N
                      --party 0=1,2,5 --party-index N --flag T:G:I=1 --var T:G:I=V --set-member M.0xOFF:SIZE=V
                      (B20 fields, below) --scenario N --level M=N --jobs-available 1-18 --job M=JOB --job-level M.JOB=LV[/CAP]
                      --ap M.JOB=N --magic M=IDS --ability M=IDS --global-magic IDS --equip M=ID,.. --passive M=ID,.. --cursor-memory 1
saveedit.py check SAVE | copy-slot SAVE FROM TO | raw SAVE OFF:HEX
```
B20 fields (round 2; layout in `docs/decomp/SAVES.md` B20, `V` there = read in code):
- `--flag T:I=1` / `--var T:I=V` (no group) use the group of the slot's scenario (0-1 -> 0; 2,4,6,8 -> 1; 3,5,7,9 -> 2; 10 -> 3; 11-15 -> 4); `T:G:I` still
  names the group. Flag type 5 (`--flag 5:I`) is the 16 saved bits at slot+0x17 (bit 10 hides the town shop NPCs: keep 0); `--var 5:0=N` = `--scenario N`
  (slot+0x13; the map id in the slot must exist in that scenario's maps, so only change it together with a played-there suspend save).
- `--level M=N` sets the exp to the threshold of level N, read from `orig/obb/boot_data.dat` (extract the obb first: `tools/obb-extract.py orig/assets/main.obb orig/obb`);
  `dump` shows the level for every member. The level table is also checked against B20's samples (LV10 1555, LV50 522,442, LV60 1,199,933).
- Jobs: `--jobs-available LIST` = the party bitset slot+0x1758..0x175a (`1-18` = `fe ff 07`; job 0 is never listed), `--job M=JOB` (id or name: warrior, "white mage"),
  `--job-level M.JOB=LV[/CAP]` (record +0x81+job and cap +0x95+job; the cap defaults to max(old cap, LV)), `--ap M.JOB=N` (u16 at +0xa9+2*job), `--jp M=N`.
- Learned sets: `--magic M=IDS` (record +0x50, 256 bits) and `--ability M=IDS` (+0x70, 128 bits) replace the member's set (`37,1-6`, `all`, `none`);
  `--global-magic IDS` replaces the "learned by everyone" set a magic shop writes (slot+0x16c8 + bank*0x20). `--equip M=a,b,c,d,e` the five equipment ids
  (item ids or names, `0` keeps a slot empty), `--passive M=a,b,..` the six passive slots (+0x4a..), `--cursor-memory 0|1` the config byte slot+0x1c.
- `dump` prints per member: level, job, equipment, passives, JP, magic and ability sets as ranges, and `id:level/cap+AP` of every touched job.
Round trip: `set` with no option rewrites a byte-identical file (checked on the world-map and town fixtures). Edited saves load: party, items,
gil, HP/MP/exp (levels follow the exp: 1,200,000 = LV 60, max HP ~2960) show up in the menus, shops and battles.

What is verified (by looking at the game's own screens after an edit): gil = the 4 bytes at slot+7 (+4 per item bank); item counts at
slot+0x21+bank*0x780 (byte per item id) with the list order at slot+0x2a1 (u16 per slot, `AddItem` fills the first empty one); member
record at 0x1761+i*0xd1: name (len byte + text), +0x32 exp (u32), +0x36 current HP, +0x38 current MP, +0x80 JP (one byte); party lists;
map id at 0x2bfa. Item ids seen: Potion 420, Hi-Potion 421, X-Potion 422, Ether 423, Dry Ether 424, Elixir 425, Phoenix Down 426, Antidote 432,
Tent 435, weapons from 1 (Knife), armour about 240-330 (names table in the script). The player's tile in the suspend slot is several fields of
record 0 (0x3b5c: tile x/y, pixel x/y = tile*32+16, packed y<<8|x, direction 0 = up); `--pos` writes all of them. **A suspend save of another
map id crashes `LoadMap`** (NPC state of the old map), so a fixture on another map is played there (`mkfixtures.py`), then only the tile is edited.
Flags verified in round 2 by watching the game: `--flag 1:201=1` (type 1, group 0 = word 6 bit 9 of the area) makes the NPC of map 2301 event 10
(appear condition `flag1[201]==0`) disappear; `--flag 5:10=1` (slot+0x17) removes the armorer's clerk (the shop no longer opens). So the layout of
the flags area at 0x2c2a, the bit order and the type-5 byte match B20. Variables are decoded the same way (`var5[0]` = scenario byte) but no map was
found that shows one on screen.

**Scenarios (round 3 update).** `--scenario N` only edits the byte, and that is **not enough on a suspend save made elsewhere**: the world-map fixture with
`--scenario 6 --map 1125` crashes `LoadMap` on resume (SIGSEGV at 0x4; the suspend slot also carries the old map's NPC state). What works (B21.4, checked 12-07):
- **A suspend save written inside the scenario** resumes fine: `slot+0x13` = N is copied into var5[3] by `GetGameData`, the pack switches before the flags are read.
  Make it by playing there with the host option below (the game writes the suspend save on the map entry), then edit that file (`mkfixtures.py` `_at_map(..., scn=N)`).
  `saveedit dump` shows `scenario N (max N, flag group G)`. Banked flags (`--flag T:I`, no group) follow the slot's scenario, flag type 2 is not banked.
- **x and y do not place the player** (B73; checked again by M 12-24, both versions): with `--map` the player always stands at the map's own entrance. For an exact cell:
  enter the map once with `--map`, let the game write its suspend save there, then `saveedit.py set --pos X,Y` on that save and resume it (maps whose scene keeps the field
  busy write no save, e.g. 14:1421).
- **`--map N:id[:x:y:dir[:scenario]]`** (`game.c`): with a scenario it writes var5[3] (`GameClass+0x43534`) and calls `FieldClass::SetMapChangeLoad` (type 1; six register
  arguments, so the ref flavour runs it too); without, the round 2 `SetMapChange` (type 0, scenario 0 only). Every map of scenarios 1-12, 14 and 15 loads this way
  (1,482 maps; 3 of them crash the recompiled build and the original alike, see COVERAGE.md: scenario 4 map 2 (and 2011, which exits into it), scenario 6 map 625 after walking; `run-desktop.py tour NAME FIXTURE SCENARIO`), the scenario's own text, tiles, shops and formations (`form.bin` section N) come with it. The scenario
  stays after a battle and later map changes. Scenario 13 has no pack (`LoadStoryGameData` returns 0, nothing switches).
- **`--flag N:type:index:value` / `--var N:type:index:value`** (`game.c`): `FieldClass::SetFlag` (one bit; **not** `SetFlagValue`, which writes a whole word) /
  `SetVariable` at frame N from the field (guest_call, works in the ref flavour). `--flag 1300:0:3:1` + `--flag 1300:0:20:1` starts common event 265 (the debug menu).

## Fixtures (`tools/coverage/mkfixtures.py`, needs `build/fixtures/worldmap-mac/save.bin` and `make`)
Party 0 = Aigis (Red Magic: Cure Libra Poisona Fire Blizzard Thunder), Dusk (White Magic), Alba (Black Magic), hurt (HP 90/60/40, MP low), 20000 gil,
Potions, Hi-Potions, Ethers, Phoenix Downs, Antidotes, Tents, a few weapons/armour.
`world-magic` (map 1), `world-strong` (same at LV 60), `town500` (Lux, 33,33), `armorer503` (7,5 up: press confirm = Armorer shop),
`sundries507` (3,5 up), `inn506` (4,6 up: innkeeper YES_NO). Scenes use keys on field/keypad screens and taps on touch-only screens, so both
flavours run them; `refdiff.py` routes: `shop sundries inn wmview magic boss menus`. New host test option `--battle N:formation` (game.c; STATE.md's
four calls): formations 1-34 and 40-118 are the ordinary monsters of chapter 1, 151 Manatortoise, 152 Watchbeast, 155 shadow boss, 159 Hell Minion,
232 Tor Aevis, 156 = scripted fight with a message (Aigis); ids 35-39 do nothing. `FFD_PADUI_NOFRAME=1` (set by refdiff) hides the host's focus frame:
the ref flavour has no `rt_observe`, so it never draws one and every keyed touch-only screen would differ.
`tools/coverage/sheet.py` makes contact sheets of shots.

### Round 2 fixtures (12-07)
New host test option **`--map N:id[:x:y:dir]`** (`game.c`, `EV_MAP`; the player lands at the map's entrance, not at x,y: see above): `FieldClass::SetMapChange(field, 0, id, -1, x, y, dir, false, false)` at frame N from the field
(the ninth argument is put on the guest stack). The map's own start event decides where the player stands (x/y/dir are the game's own arguments, not forced), and the game
writes its normal suspend save on the map entry, so the fixture is that save plus `saveedit` edits. Works in the recomp builds (the ref flavour has no such code path yet: the
9th argument would need native stack setup, so fixtures are played on the desktop and only resumed on the device). Every map of scenario 0 loads this way (182 of 182); maps of other
scenarios are not reachable (the maps come from scenario 0's pack anyway). Fixtures (`mkfixtures.py <function>`):
`magic2304a` (map 2304, magic shop event 1 at (6,4): stand (6,6) facing up), `magic2304b` (event 3 at (3,4), Poison pre-learned for the "Already learned" branch), `jobs_all`
(jobs 1-18 available, LV 40, 250 JP, all magic / abilities 1-100: Job, Ability, Equipment screens incl. Optimize and Remove all), `ether` (bag = Ether + Dry Ether only, Alba knows Aspir,
low MP: item cells 1/2 are the Ethers, magic cell 1 = Aspir), `job_battle` (LV 60 in jobs Warrior / White Mage / Black Mage, caps 20: a won battle pays AP), `evmaps` -> `ev902 ev1009 ev2010
ev2503 ev500` (the five scenario-0 maps with most distinct script opcodes that leave a suspend save; 2011 2601 2603 3100 1700 do not). In the battle menu the **Item command opens
a list whose top bar is the equipment tab** (R-Hand / L-Hand: that is `BattleMenuEquipChange`, tap the bar at (230,147)); the consumables start one row below.

### Round 3 fixtures (12-07, evening)
`mkfixtures.py normalmagic normalmagic99 evfix`. All edits by `saveedit`; the player tile of the event fixtures is written with `--pos` into the suspend save the game wrote on the map entry.
- **`normalmagic`**: Aigis = Summoner (job 7, `--job 1=summoner`, level 1/20) knowing magic 50 (Chocobo; the **Summon** command, slot 2 of her list, spell list cell 2), Dusk = Monk (job 3) knowing
  113 (Vacuum Wave; **Martial Arts**, slot 2, cell 1), Alba = Black Mage; LV 60, HP 2000, MP 200. `normalmagic99`: LV 99, HP 9999, MP 999. Who acts first depends on the formation
  (Dusk in formation 2, Aigis in 151); the member arrows at the top (1205,50) cycle Dusk -> Alba -> Aigis. Casting Chocobo / Vacuum Wave in a battle runs
  `SetTargetNormalMagicAttack`, `SetNormalMagicAttack`, `CalcNormalMagicAttackDmg` (route `nmagic`).
- **`evfix`** (`EVFIX` table in the script; `find_stand()` finds the tile by trying the four neighbours of an event cell and grepping the hook log): `yn505` (14,18 up; YES_NO inn), `yn508` (11,5 up),
  `yn2501` (19,8 **down**: the NPC cell (19,9) is entered from above), `div902` (26,13 down; DIVERGE then SHOP), `div2517` (4,6 up), `div2612` (4,5 up), `crystal2011` (21,9 down; needs `flag1[114]=1`,
  written with `--flag 1:114=1`, else the event only prints the "shards" message; JOB_CONTROL + MAGIC + the crystal sparkle; the save needs 40 confirms to leave the entry cutscene,
  `confirms=40`), `rnd2002` / `rnd2004` (scenario 5, `--flag 2:41=1`: GOTO_RANDOM on arrival, ev 16 / ev 1 of those maps).
- Not placed: map 800 ev 3 (MP restore, area 12x10, `select`): no tile / facing around or inside the area triggers it (it is the chocobo forest spring; probably a touch on the area), so HP/MP/PARTY_EDIT/WORLD_MAP
  come from common event 265 instead (route `dbg`: `flag0[20]` = HP/MP + COND (the screen fades blue), `flag0[24]` = PARTY_EDIT (it opens the field menu with the party list), `flag0[25]` = WORLD_MAP viewer; each with
  `flag0[3]`). SAVE (scenario 2/3/4/6 arrival events) has no suspend save (the entry event keeps the field busy), so those routes are `--map` runs with taps (`s2m1201` ... `s6m1301`: "Continuing on to Chapter 2 ... Save your progress?" Yes
  -> the save file list -> the chapter's opening scene).
