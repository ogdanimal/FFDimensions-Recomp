# Settings menu redesign: build plan (W, 12-19)

Sources: docs/orch/SETTINGS-REDESIGN-DRAFT.md (main eb9a430, owner decisions), docs/decomp/SETTINGS-B.md (decomp, B132) and
docs/decomp/SETTINGS-MAP-B.md (every current row). Branch `settings` from win 3c7cc1a; `win` stays the v0.7.0 code for hotfixes.

## Where the code is

- `src/host/settings_ui.c` (one file, shared by the desktop host, Android and the 1.1.3 host): the row model (`R_*`, `row_visible`,
  `row_label`, `row_value`, `row_help`, `change`, `press`), today's tabbed drawing (`draw_grouped`, `draw_row`), input, the remap page,
  the import pages.
- `src/host/bluepage.c`: the first-start windows (blue gradient, rounded frame, the hand). `src/host/overlay.c`: the CPU canvas.
- `src/host/settings.c`: the ini file and `settings_apply_enhancements`.

## Order of work

| step | what | files | shared |
|---|---|---|---|
| 1 | This plan | docs | |
| 2 | **Frame + navigation**, behind a switch (`FFD_SETTINGS_V2=1`, then a hidden ini key): left window (Settings, the 9 categories, Back / Quit), right window (the category's groups, light-blue group names, label left, ◀ value ▶ right), bottom help window, key line. Every EXISTING row in its new place with a short label; no new rows. LB/RB categories, A / B in and out, touch / mouse hit areas. Old menu stayed the default until 12-20: since then (owner) the new menu is the default and `FFD_SETTINGS_V2=0` brings back the old one in test builds only (`test_getenv`, not in release builds). | new `src/host/settings_v2.c` (layout + input) on top of the row model; `settings_ui.c` keeps the model and gains a short-label table and a category table | desktop first; Android + 1.1.3 compile the same file |
| 3 | Pop-ups: Menu colour (R/G/B + Reset), Cheats (Refill, Add Gil); action rows open centred pages like the first start | settings_v2.c, bluepage.c | all |
| 4 | Menu style look for the menu itself + previews of style / colour / font (B section 8: `ov_blit`, UI sheet copy, `win_preview`). Owner 12-19: the menu's windows follow **Menu colour** (blue stays the default) and change live while the R/G/B sliders move; the colour pop-up is its own preview. Original style: the first-start gradient drawn from the colour; i-mode thin / thick: the fill takes the colour, the frame art stays | overlay.c, gl1 upload hook (1.2.0 imports_gl.c, 1.1.3 shims_gl.c) | all |
| 5 | Peek ("hold to see the game") + miniature screens (picture / windows), with the window geometry made shared pure functions (enhance.c / enhance113.c) | enhance.c, enhance113.c, settings_v2.c | both engines |
| 6 | Live changes (engine work, B sections 3-5 + 7): font cache, menu sheet swap, battle / dialog windows mid-battle and on an open message, Pixel mode / custom on-off texture swap, language at quiet moments | runtime + v113 hooks | both engines; ask B before any guess at game internals |
| 7 | New rows: rates Off..4x by 0.5 (encounter: B section 2, cap at the game's check), battle speed 2.5x / 3.5x if the owner wants them, Pixel mode customization rows (pixpack per-category rules) | settings.c, rewards*.c, battle_speed.c, pixpack.c | both engines |
| 8 | Prelude on the settings screen (B section 1) | audio host | both engines |
| 9 | **Touch layout** (owner 12-19: "a touch version too", a SEPARATE layout): used when the touch look is on (and on phones); owner: "it should mimic the touch UI, probably make use of those assets": the game's own 1.2.0 smartphone menu look (its buttons, tabs, list rows, toggles from the game's UI sheets, the player's own files at run time), not a new look of ours; the same rows and model underneath; sheets / rects of the touch UI parts from B. Mockup first, owner OK, then build; M checks on the RP5 | settings_menu.inc (a second layout) | Android + desktop touch look |
| 10 | Switch over: the new menu becomes the default; the old drawing and the switch go | settings_ui.c | all |

Engine work (step 6-8) can move ahead of 3-5 if ORCH wants the live changes first (the draft's own order).

## Layout and previews (owner 12-20)

- **Layout = the owner-approved mockups** (ORCH's scratch folder settings-mock: preview-compact / -full / -large, interface, display,
  pixel-mode): a title window and the category window on the right (owner 12-22; before: on the left); the left window with the category's name, a line, its groups;
  below it a **Preview window** (help left, the real picture right in a framed box, "The picture changes as you change the value.")
  for rows with a preview, else a help window; the game dimmed dark; a dark key bar along the bottom.
- **Help is never cut**: the largest size from 31 down to 24 that fits whole; the generic note goes first when space is short; the
  help window grows. The navigation pass logs every row's fit (help bottom < note top < window bottom).
- **Previews are the real game** ("use actual images, not grids"): a draw-only frame (MainScene::Paint, B 12-20) after a value changes,
  copied for the Preview box (gl1_capture). Hold X (or press and hold the picture) = the preview large. Y = see the game.
- **Pixel Mode page** (owner 12-20): the same Preview window for each row (Pixel mode On / Off, Menu style, Font, later the per-category
  art sources of issue #17, Colours, Missing art, Pixel grid), from the draw-only frame with the textures swapped live (step 6).
- **A row the current scene cannot show** (battle backgrounds on the field): a saved picture, not a "can't show" note. The last captured
  frame of each scene kind (field, world map, town, battle, a message) is kept in the data folder (the player's own pixels, never
  shipped); where the art choice itself must show, the preview is built from the player's files of that category over the saved frame.
  Nothing saved yet: the current scene. A value a saved picture cannot show honestly goes back to ORCH / the owner.

## Risks

- **Per-frame cost:** today the whole menu canvas is redrawn and uploaded every frame (5.5 MB at 1080p). Three rounded windows with a
  per-pixel distance test: cache the windows, redraw only on change (matters on Android).
- **Help length:** one help window; 5 texts already run long (Turn marker 238, Menu style 202, import 202, Pixel mode 195, Battle window
  size 191). Measure every help text against the new window's width (the Noto Sans fit check used for 8c3c84e); shorten where needed.
- **Things the frame must keep:** two-press rows (Remove game files, Restore, Remove custom assets, cheats, Quit), the restart notes, rows
  that both open and take Left / Right (Data folder, Restore), per-row visibility (a category without visible rows is not listed), the
  remap and import pages, the test hook `FFD_TEST_F1_PIXIMP`.
- **Tests that know the old layout** (pixel-sweep `f1` / `mf1`, F1 scripts): the old menu stays the default until step 10, so they keep
  working; the new menu gets its own scenes.
- **Android:** a phone in landscape is short (e.g. 2400x1080 at a high density): the right window scrolls; confirm the three windows fit
  before step 9.
- **1.1.3:** the same rows except Widescreen applies after a restart (SHF_WS_RESTART): its value / help says so.

## Test plan (owner rules: reuse baselines, trim grids)

- **Each step:** shots of every category, 1.2.0, 1920x1080 + 1280x720 + 2560x1440, controller look on; one 4:3 size and one touch-look
  pass; one 1.1.3 spot check (log must say "launcher: playing 1.1.3").
- **Navigation pass (new scene):** open every row once with pad, keyboard, mouse and touch; change a value and back; Back / Quit; LB/RB
  through all categories. Log check: every row reached, no row unreachable.
- **Help fit:** every help text measured against the help window (script), none cut.
- **Old menu unchanged** until step 10: existing `f1` / `mf1` shots as the baseline (no re-run of the old build).
- **Engine steps:** the scene the change touches only (battle windows mid-battle, an open message, a map swap), A/B against the newest
  existing shots.
- M: Mac + RP5 pass after steps 2, 4 and 9.
