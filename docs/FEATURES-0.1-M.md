# 0.1.0 additions, worker M: design note (owner questions at the end)

Four features, both engines, every platform. Nothing here is built yet; code follows the owner's answers.

## 1. Automatic save backups
- **When:** at every start, after the save migration and import (datadir.c, `datadir_init`: after `datadir_import_save`), before the
  game reads the save. Copy `saves/files/save.bin` to `saves/backups/save-YYYYMMDD-HHMMSS.bin` (local time). The copy is crash-safe:
  a temporary file, then rename. **Skipped when it is byte-identical to the newest backup**, so N starts without play don't push out older states.
- **Keep the last N = 10** (2.6 MB). Older ones are deleted after the new copy is in place.
- **Never blocks the start:** any failure (no space, read-only folder) logs one `datadir: backup: ...` line and the game starts as usual.
- **Data folder:** `saves/backups` lives under the data root, so a move (desktop, or Android "Shared (Android/data)") carries it
  like the rest of `saves/`. A move made while the game runs takes the backups too. In Shared, a PC (USB) can reach them.
- **Restore:** a new F1 Game-tab row, "Restore a save backup...", lists the backups, newest first, with date, time and the play time of
  the last slot used. A from-file read: slot status 3 + play time BE32 at slot+3. A choice stages that file as `<root>/import/save.bin`,
  the tested import path. The current save is kept as `save.bin.before-import`, and the restore takes effect at the next start.
  By file: copy a backup to `<data folder>/import/save.bin` (desktop; Android: `Android/data/<id>/files/import/`) and start the game.
  README gets both ways.

## 2. Controller / keyboard remapping
- **Actions:** Up, Down, Left, Right, A (OK), B (Back), X, Y, L, R (Map), Start (Pause), Menu (F1), Fast-forward (hold),
  Run (hold, item 3).
  - Gamepad: one button per action.
  - Keyboard: two keys per action (the defaults keep today's pairs: arrows + WASD, Enter + Z, Esc + X, ...).
  - The left stick always walks (and moves in menus).
- **Where:** a "Remap buttons..." row on the Controls tab opens a page. It is a table of action, gamepad glyph and keyboard keys,
  drawn like the Help "Controls" page. Gamepad only:
  - d-pad: pick a row; A: "Press a button..." (5 s, or Menu cancels); the next button pressed is bound.
  - If the button already had an action, the two swap, so no action is left unbound.
  - "Reset to defaults" and "Back" rows at the bottom.
  - Keyboard: the same page, and the next key pressed is bound.
- **Settings:** a `[controls]` group in settings.ini (`pad_a=south`, `key_a=Return,Z`, ...). A missing key = its default.
- **Dead zone:** a Controls-tab row "Stick dead zone": 10..50 % in steps of 5, default 25 % (today's padui value). It applies to
  walking and to the stick-as-d-pad in menus.
- **Two gamepads:** both are already opened and either one plays. Each pad will keep its own stick state, so a resting second pad
  can't cancel the first. The glyph style follows the pad used last.
- **Glyphs:** the remap goes in the host layer (winopts button tables), before padui, so the game and padui still see PB_* buttons.
  `ov_glyph` maps the action to the bound physical button. The hint bar, the Controls page and the controller look's glyphs all go
  through it, so they show the bound button. The keyboard look shows the key's name.
- **One always stays (0.9.3.1):** the gamepad's Back/Select button and F1 open the settings until the player gives them another job. If then no key (or no
  button) opens the settings any more, F1 (or Back) does it again, so a bad remap can't lock a player out: `remap_keep_menu` in src/host/remap.c, after
  every change on the Remap page and after settings.ini is read. Until 0.9.3 this was only meant to be so.

## 3. Hold to run (field only)
- **Effect:** 2x walk speed while held, on the field and the world map on foot. Chocobo and airship are unchanged, and so is battle.
  - It doubles the player's own step set in `FieldClass::MoveCharaControl` (0x3b780c, 1.1.3 0xa5ab8), not the clock. That code runs only
    for the player-controlled walk and returns early while an event holds the field lock (`FieldClass+0xe468`).
  - So scripted moves (cutscenes, events that move the player) are untouched by construction.
- **Motion smoothing:** one step per tick stays (about 13 map units at 2x; the smoothing snaps only above 32), so it still blends.
- **Defaults:**
  - Gamepad: hold the left trigger (unused by the game; the right trigger is fast-forward).
  - Keyboard: hold Shift.
  - Touch: an "Always run" row (Off by default) on the Gameplay tab, which also serves keyboard and pad players who want it always on.
  - Remappable (item 2).
- **Still to find:** the step field written by `SetCharaCommand` / `MoveCharaActionOfWalk`. Each engine is checked with a timed walk
  (tiles per second at 1x / 2x), and doors, stairs and event triggers are checked at 2x.

## 4. Difficulty + helpers (Gameplay tab)
- **Difficulty:** Easy / Normal (default) / Hard.
  - Easy: enemy max HP x0.75, damage to the party x0.5.
  - Hard: enemy max HP x1.5, damage to the party x1.5.
  - Normal = the original, byte-identical (gate routes).
  - Enemy HP: scaled once after the enemies are set (the existing post-`InitBtl` point 0x383fe8, 1.1.3 0x7ecb6).
  - Damage: scaled in the `ReflectionDamageOne` hook that Invincible already uses (party targets, pending HP < 0). Healing untouched.
  - Rules as Invincible: not in battles where losing continues the story (the `lose_ok` bit). Changes apply from the next battle.
- **Helpers:** two action rows on the Gameplay tab.
  - "Refill HP/MP" sets every party member to max.
  - "Add Gil" adds 10,000, capped at 9,999,999, through the game's `AddMoney`.
  - Both are enabled only on the field with no event, battle or game menu running (field lock and menu flags clear). Otherwise the row
    says "Not now: only on the field". Press twice, like Quit. One log line each.
  - To find: the max HP/MP the game recomputes (`SetJobStatus`), so a refill writes the real maximum.

## Owner questions
1. Backups: N = 10 and "skip identical" OK? Restore at the next start (no live reload) OK?
2. Remap: Back/Select + F1 always open the menu as well OK? Two keyboard keys per action, one pad button?
3. Run: left trigger / Shift / an "Always run" row OK? 2x OK? On the world map on foot only, not chocobo or airship?
4. Difficulty numbers (Easy 0.75 HP / 0.5 dmg, Hard 1.5 / 1.5)? Should Hard also leave story battles alone, as Invincible does?
5. Add Gil amount 10,000 per press? Should the helpers be marked as cheats in the row text, like Invincible?

## F1 areas this touches (for clean merges with W)
- settings_ui.c: the row enum (`R_*`), `k_groups` (Game: +1 row; Gameplay: +4 rows; Controls: +2 rows), `row_change`, `row_name`,
  `row_value`, `row_help`. Each new row gets its own block, added at the end of each switch.
- settings.c / settings.h: new fields (difficulty, always_run, deadzone, the controls table), load/save keys.
- New files: `src/host/remap.c/.h`, `src/host/backup.c` and the remap page.
