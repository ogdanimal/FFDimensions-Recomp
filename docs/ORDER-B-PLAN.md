# Order B plan: screens narrower than 5:3 (4:3, 3:2, 16:10) fill the screen

Worker M, 2026-12-10. PLAN and estimate only; no code until ORCH says go. Order A (5:3 and wider, no border art, fit by default) is done
(11b1b50). Starting points: M-HANDOFF-1210k "Not done" item 2.

## Today
`ws_width()` (enhance.c) clamps W at 640: below 5:3 the frame is not a wide frame and the 640x384 box is fitted to the window **width**, with
black bars top and bottom (the border art is not drawn any more). Bar height per side, in game units (dy = (H - 384) / 2, H = 640 / aspect):

| aspect | H | dy | bars at a real size |
|---|---|---|---|
| 16:10 | 400 | 8 | 1280x800: 2 x 16 px |
| 3:2 | 426.7 | 21.3 | 1440x960: 2 x 48 px |
| 4:3 | 480 | 48 | 1024x768: 2 x 77 px; RP5 `wm size 1440x1080`: 2 x 108 px |

## The model (mirror of the x axis)
A second axis: **H = 640 / aspect** when the window is narrower than 5:3, **dy = (H - 384) / 2**; the game keeps its 640x384 coordinates and
its stored viewport / touch numbers (as for x), virtual y 0..384 stays where it is, and the clip rectangle reaches y in [-dy, 384 + dy].

## Parts: what it takes, risks, what can stay letterboxed

| part | what it takes | risk | estimate |
|---|---|---|---|
| **B0 infra** (shared) | `rt_enhance_frame_begin`: H, dy, `rt_ws_dy()`; `gl1_set_canvas` gets a y factor (the viewport grows about its centre vertically, same `in_box` test); `gl1_set_wide` gets y for the field pass. 1.1.3 calls the same gl1 entry from enhance113's frame begin. | low: off and 5:3+ keep factor 1 = today's code path; gates prove it byte for byte | 0.5 d |
| **Fills** (all screens) | the FillRect edge rule gets y: a rect with y <= 0 grows to -dy, y + h >= 384 grows to 384 + dy. That covers fades, flashes, wipes, the title's black / white, the boot logos' white, and DrawMenuBG's two 320x384 halves (menus, shop, save, help, name entry get their background to the edges). The menu bleed guards (`g_band_nobleed`, docked lists) need the y rule switched off the same way. | low | 0.5 d |
| **Field rows** | `FieldClass+0x10` = view height (SceneDraw stores w, h as one pair at +0xc / +0x10, 0x3b03a4 `stur d0`): write H next to W, and widen the field pass vertically. Tile batches: 18 rows x (W/32 + 3) at 4:3 = 414 tiles, inside the 0x3330 re-init. Then find the field's literal-384 uses as the x pass found the 640s: camera clamp at map top / bottom, `MoveScript`'s centring, the encounter zoom, `DrawFar`, the scripted map-300 sway, the event message window (stays in the box). The world map in 3D (field map 1): its perspective follows +0xc / +0x10, so a taller view shows more sky / ground, not a stretch; to check by eye. | **medium**: a missed 384 shows as a camera that stops early at the bottom of a map, or a row of unrendered tiles at the top / bottom | 1-1.5 d |
| **Menus** | content stays in the box (main menu, Job, Item, Status, Config, shop, save, help): the background reaches the edges through the fill rule; the box itself is not moved. Owner 12-10 (with the order B go): items anchored to the bottom edge (the Back pill, the controller prompt bar's band, the docked lists) move down by dy, as the x pass moves right-edge items by dx; the menu box stays. | low | 0.25 d (0.75 d with the bottom anchor) |
| **Battle** | background: btlbg is 650x398 (only 7 game px of slack each side vertically), so the top / bottom margins need mirrored copies like the left / right ones (a vertical flip in `draw_image_ex`, or a second mirror pass); the UI band at the bottom (party window, command pane) stays in the box, below it the band colour or the mirrored bg (owner's call). Effects drawn at literal 640x384 are not enumerated (WIDESCREEN.md open item): a flash that is not a FillRect would show bars for its frames. | medium (effects) | 1 d |
| **Title** | nothing beyond the fills: logo and lines stay centred, the clear is black. The copyright plate stays at its place. | low | (in Fills) |
| **Dialogs** | message / yes-no windows stay in the box; their dim / fade through the fill rule. | low | (in Fills) |
| **World map pane** | the 384x384 square stays; the top / bottom margins get the flat edge colour (the 12-08 owner decision for the side gap). | low | 0.25 d |
| **Touch mapping** | nothing in the game changes (its touch scale / offset are the box's). The host maps window -> game with the same box rule (fminf), so a touch in the top / bottom margin arrives as y < 0 or y > 384. Widen the "anywhere" tests in y exactly as in x: MenuWidget::Update's IsPointIn(0, 0, 640, 384) (0x4135a8 hook), the battle's full-screen SetTouchRects (0x37f984: (0,0,640,384), (0,0,498,384), (0,38,498,346)), the field's SetTriggerKeyPush conversion (`/H * 384 - 26`). Slide pad: its clamp literal 402 (= 384 + 18) keeps the drawn pad inside the box; a drag that starts in a margin is accepted after the IsPointIn change. The controller UI maps with the same box (`to_surface`), so badges / the title glyph need nothing. | low-medium: an "anywhere" rect not found = dead strip at the top / bottom | 0.5 d |
| **1.1.3 parity** | enhance113.c mirrors each 1.2.0 site (fill rule, field +0x10 on the 1.1.3 FieldClass, btlbg, touch rects at 0x7be7e and the IsPointIn site), through the existing hook tables; the shared parts (gl1 axis, frame begin, settings) are one copy. Each new 1.2.0 site needs its 1.1.3 address row (the V113-LOOK lookups; most are rows we already have for x). | medium: struct offsets differ, every site needs a looked-up row | 1-1.5 d |
| **Tests** | wsmatrix / wsmatrix113 at 1024x768, 1440x960, 1280x800 (touch + ctrl), gates (off byte-identical, 5:3 and wider byte-identical to the 12-10 sheets, oncheck, autocheck, route113), rp5gate, then RP5 at `wm size 1440x1080` and `1280x800` (only with the owner's OK: they play on it; reset after). | | 0.5 d + device |

**Total: about 4.5-5.5 worker days** (1.2.0 3-3.5, 1.1.3 1-1.5, device 0.5).

## What could stay letterboxed (cheapest acceptable result)
- **16:10** has 8 game px per side (16 px at 1280x800). Fills alone (B0 + Fills, ~1 day, both engines ~1.5) make menus, title, dialogs and
  fades edge to edge; the field and battle would keep 8 px bars. That is the cheapest visible win.
- Menu content, the world map square and the battle UI band can stay in the box at every aspect (only their backgrounds extend).
- The field and the battle background are the parts that need real work (field rows, vertical mirror); at 4:3 their 48 px bars are the
  most visible, so they are worth doing if 4:3 devices matter (owner's call).

## Suggested order
B0 + Fills (both engines) -> field rows -> touch -> battle bg -> world map margins -> menu bottom anchor (if wanted) -> RP5.
Each step gated as order A: off byte-identical, 5:3 and wider unchanged.

## Mock shots
Not made: a narrower-than-5:3 frame cannot show anything but bars without the B0 code (no-code order). After B0 + Fills, the first sheet
would be the 4:3 / 3:2 / 16:10 matrix of the 8 screens.

## Owner questions (for ORCH)
1. 16:10 first with fills only, or all three aspects with field rows and battle?
2. Battle: below the UI band, the band colour or the mirrored background?
3. Menus: move bottom-edge items down by dy, or keep the whole menu in the box? **Decided (owner 12-10 ~20:40 ET, relayed by ORCH 12-11): bottom-edge items move down by dy; the box stays.**

## Status
- **B0 + Fills done (6b5ca0a, 12-10)**, both engines. Shared `src/runtime/wsaxis.h` (axes + the FillRect 3x3 edge grid), gl1
  `gl1_set_wide_y` / `gl1_set_canvas_y`, `rt_ws_dy()`. Gates: rp5gate 9/9 IDENTICAL + cui-on 5/5; oncheck 13/13; autocheck 6/6;
  route113 5/5; wsmatrix A/B (old vs new binary) at 1280x768 (exactly 5:3), 1920x1080, 3840x1080: 1.2.0 48/48, 1.1.3 96/96 IDENT.
  4:3 / 3:2 / 16:10 sheets: build/orderb/sheets/{120,113}-{touch,ctrl}.png (rows 1024x768, 1440x960, 1280x800). Title, menus, shop,
  save list, dialog backgrounds reach the edges; field, battle and world map keep bars until their parts.
- A/B lesson: a copied 1.2.0 binary needs `FFD_FONTS=$PWD/build/deps/fonts` (fonts are found next to the executable) and an absolute BIN.
- Next: field rows.
- **Battle UI flush with the bottom edge (owner 12-11), both engines.** Below 5:3 the whole battle UI sits dy lower; the scene (fighters,
  enemies, effects, the turn marker, the target hand) and the zoomed bg stay. Draws: BattleDraw's BottomMsgDraw and window block (party,
  enemy, target mode, skill info, BattleMenuDraw's bands) run through one translate by dy (1.2.0 ENHANCE_PRE push 0x38540c / 0x385548,
  pop 0x385418; 1.1.3 push 0x7fcc4 / 0x7fd28, pop 0x7fcd0, gfx r4). Widgets are not translated: their items get y + dy at AddItem
  (pane: BattleSceneInit, SetBtlPlayerCommand, InitTargetCursor; y only: StartBattleMenuSkill 0x392344 / 0x8a470, StartBattleMenuEquipChange
  0x392f60 / 0x8afbc, and 1.2.0 InitTargetCursor in the controller look), so draw and hit test move together; a widget drawn inside the
  translated block has the translate undone around it (1.2.0 MenuWidget::Draw 0x4138e4 hook; 1.1.3 pops / pushes at its six call sites
  0x8273c, 0x8e17c, 0x8e1d6, 0x8e246, 0x8e2ca, 0x8dfe2: the veneer 0x1016ac cannot carry a hook, the run hangs). 1.2.0 anchors re-apply y
  on a resize (anchor_resync dx, dy). Controller band (ctrlui_hooks.c, shared): window draws keep BAND_Y (translated), widget items take
  BAND_YI = BAND_Y + dy; the right L/R arrow gets its dy at AddItem (as dx). Touch rects: back / cancel (498,274,142,110) y + dy;
  (0,38,498,346) keeps h + dy (reaches the bottom edge, unchanged); the controller look's rect test accepts the widened rects.
  Checked 4:3 / 3:2 / 16:10, both engines, both looks: tap a command (Attack, Red Magic list), tap a target (damage), Back from target
  select, d-pad focus on the band, the drawer (AUTO / PAUSE / ESCAPE), a back attack (--force-back).
