# Controller-first presentation mode: proposal (2026-12-08, worker M)

Status: **BUILT (see section 0)**; the sections below are the original proposal and inventory. Requested by the orchestrator 12-08 with the owner's words:
"It's more than a menu reskin, it's making it controller friendly and making not look like a touch screen game."

Goal: a presentation mode for players on a pad or keyboard. Touch-only art (on-screen buttons, drawers, drag bars, the slide pad, "tap"
wording) gives way to a classic console look: windows, a cursor that is always visible, button-prompt glyphs and a prompt bar.
The touch look stays available. Like every enhancement it is a `settings.ini` option, off by default, and off = today's look bit for bit.

Sources: the inventory below was made by reading docs/decomp/GAMEPAD.md, src/runtime/padui.c, docs/decomp/WIDESCREEN.md, docs/decomp/INPUT.md,
NOTES "Gamepad UI" / "Widescreen gen 14" and enhance.c, plus headless 16:9 screenshots of every screen. Rows marked (inferred) are not
confirmed in code. The decompiler questions (Q1-Q62) go to B through the orchestrator.

## 0. Status summary (2026-12-08, worker M)

**Done** (all controller_ui=on / auto only; off pixel-identical to the touch build; each step RP5 refdiff-identical unless marked; details per step in
docs/NOTES.md "Controller UI step ..."):
- Settings `controller_ui` off / auto / on and `button_glyphs`; glyphs (Xbox / PlayStation / Nintendo / keyboard); prompt bar with the game's own
  labels (step 1). `auto` switches the whole look by the last input (6j; layout hooks latch per screen build).
- Touch furniture hidden: field Menu / Save buttons, slide pad, title cloud, "TOUCH TO START" (12-10: replaced by "PRESS (A) TO START", see below), table pills, scrollbar caps, battle drawer (Y Auto,
  Start Pause, hold LB+RB Escape), Item Use / Discard pills (LB / RB tag), Back pills on help / config / world map / formation (2a-2e, 4b, 5a, 6g, 6j).
- The game's own hand on every focused item (3); main menu as one command window (4a); frameless rows on Item / Ability / Magic / Equip / Help (4b),
  shops (6a), YES_NO / DIVERGE (6b), battle command / skill / item / target lists (6e).
- Help "Controls" page (glyph table, pill in the Help title strip) + help list scroll follows the pad + page Up / Down scroll (5a-5c).
- Compact save list, 6 rows with touch on all 6 (6c); config sliders as 10-step meters, touch-only Control row dropped, L / R pages, tabs hidden
  (6d, 6g, 6h); world-map viewer zoom Y / X and right-stick / IJKL pan (6f, 6h); formation hint hidden (6i); name entry box opens by itself (6i).
- Tests: `tools/enhance/oncheck.sh` (on regression set vs build/controller-ui/onbase), `tools/enhance/autocheck.sh` (auto key == on, tap == off).

- Owner layout fixes 12-08: battle party rows reach the wide edge (drawer hole closed); main menu command window sized to the widest label
  (all languages); party rows: HP / MP values next to their labels, groups spaced evenly, two shared lines centred, **job centred between
  the two lines (owner pick B)**; widescreen battles: enemies shifted left (B37, in progress).

**Open**:
- Card minigame d-pad: FIXED 12-08 (18b94ad, B36 gate FieldClass+0xe46c > 0, one held bit, on and off; RP5 9/9 green; NOTES "Pad d-pad in
  field-UI-suspended events"). Still open: a real sliding floor and the left stick in the minigame not driven.
- Not RP5-checked yet: 6j (auto). Not driven on a device: help screens, right-stick pan, name entry (no device routes).
- Owner-side: real PlayStation / Nintendo pads, Android pad-type mapping, pan speed feel.
- Cosmetic: skill / item Back pill in battle; empty 4th config row frame on page 1 (who draws it: Q-a to B). Mode 9: no entry found.
  PurchaseScene / PasswordScene: dead code (no test).
- Battle: the prompt bar covers the band's 5th row (y 365..384): harmless unless a 5th member can appear (Q-b to B). The bar's LB / RB
  (previous / next member) stays unlabelled (owner, section 5).

**Done 12-08 evening** (NOTES "Controller UI 12-08 evening"): ja / fr pass over every restyled screen (fits; tight but no overlap in fr skill /
ability headers); name entry keyboard: kana pages for Japanese, labels in all six languages; save rows centred + "Empty" in its row; name tab in
target select; title prompt as a small plate (copyright visible); battle list focused-row bar; no slab on the inactive shop tab (gen 94c33a43);
F1 help lines up to date.

## 1. Proposed settings

| Key | Values | Meaning |
|---|---|---|
| `controller_ui` | `off` / `auto` (default since 12-11 for a new settings.ini or one without the key; a saved value stays) / `on` | `on`: always the controller presentation. `auto`: switch to it when a pad or keyboard button is pressed and back to the touch look when the screen is touched or the mouse is clicked (padui already tracks this for its focus frame: `g_show`). `off`: today. |
| `button_glyphs` | `auto` (default) / `xbox` / `playstation` / `nintendo` / `keyboard` | Glyph set for prompts. `auto` follows the last used device: the SDL controller type on desktop, the InputDevice vendor on Android, key caps after keyboard use. Nintendo style swaps the confirm/back labels to the face positions (A right, B bottom) but keeps the game's confirm on the south button unless the player remaps. |

Touch keeps working in controller mode: hiding an element skips its draw and leaves its hit rect live. A touch in `auto` brings the
touch art back at once, so a player is never left with a hidden target they meant to tap.

## 2. Shared building blocks (needed by every screen)

1. **Glyph atlas + prompt bar (host side, S/M).** A small RGBA atlas per glyph set (A/B/X/Y, L/R or LB/RB or L1/R1, ZL/ZR, Start/Options/+,
   d-pad, stick), drawn by the host like padui's focus frame. The prompt bar is a slim strip along the bottom edge of the canvas (in
   widescreen it spans the full width; at 4:3 it sits over the bottom 20 px of the frame), listing "glyph + verb" pairs that the screen
   table gives per padui context (padui already knows the screen: caller table + menu mode). Prerequisite: gl1 takes one overlay image per
   frame today (padui.c focus frame); the overlay needs either several images or one composed image (M, host code only, no decomp).
2. **Always-visible cursor (M).** Where the game draws its own hand (`DrawCursor` 0x3e18d0, main menu, shops, save list, lists in
   select-first mode after the first tap), show it from the first frame (select-first lists: the first move or a pre-select). Where the game
   draws nothing (battle command rows, YES_NO rows before a tap, title rows, formation state 0), draw the game's hand art at the padui focus
   target instead of the thin host outline. Questions Q2, Q32.
3. **Button-art skips (S each).** Two draw systems cover almost every touch button (B29): the `MenuClass` widget table drawn by
   `DrawWidget` 0x405ed8 (Back, Change, Use, Discard, Organize, Row, Optimize, Remove all, Details, Delete, Accept, Yes/No ...) and the
   `MenuWidget`/`MenuItem` classes that draw themselves (field Menu button, battle pane, AUTO/PAUSE/ESCAPE, title rows, tabs). One hook in
   `DrawWidget` keyed by widget id, plus one per MenuItem class, removes the frames while the hit rects stay (Q13 for the arrow icon).
4. **Text swaps (S/M).** Strings that say "touch"/"tap": "TOUCH TO START" (Q1), the formation help (Q60), the battle swipe pill (Q41).
   Replacement texts need every language the game ships; the proposal is to hide them and let the prompt bar say it (no new translations)
   unless the owner wants rewritten lines.
5. **Restyle of lists and frames (M/L).** Framed tall rows, drag scrollbars with arrow caps, 2x5 grids: the classic look is one window per
   list, text rows, a hand cursor and a thin position bar. This needs the row/scrollbar art sites (Q12, Q18) and is the biggest piece.

## 3. Treatment summary (the full per-element tables are in sections 7-8; row ids such as M1, B4 refer to them)

| Screen | Hide | Glyph (prompt bar) | Restyle | Biggest item |
|---|---|---|---|---|
| Title | cloud icon (T3) | "TOUCH TO START" -> "Press (A)" (T1) | rows get the hand at once (T2), dialog buttons (T5) | S |
| Field / world map | Menu button(s) (F1, F2), slide pad (F3) | "(Start) Menu" hint, optional, first seconds | none | S |
| World-map viewer | scrollbar caps (P4), Back pill (P5) | L/R Town/Dungeon, B Back, zoom (new) | tabs (P2), place rows (P3) | M (pad zoom/pan, Q9) |
| Main menu | Change, Back (M3, M4) | A/B/X | 2x5 grid of tall buttons -> classic command window (M1), party rows (M2) | M/L (Q14) |
| Item / Ability / Magic / Equip / Status / Job | bottom button bars (I1, A1, E1, S1, J5), page triangles (J1) | L/R member, X/Start actions, B Back | framed rows (Q18), scrollbars (Q12), member strip (J2) | M |
| Config | Control row (touch walk style, C2), page tabs (C3) | L/R page | sliders -> stepped meter (C1), segmented buttons (C2) | M |
| Help | scrollbar | up/down, L/R page | rows | M |
| Battle | pane handle (B1), AUTO/PAUSE/ESCAPE block (B4, B5), swipe pill (B9), Back pills (B8, B10) | Start Pause, X Auto (Y until 12-28), hold B Escape (proposal), L/R ready member, B Back | command pane -> classic command window with the hand (B2), skill/item lists (B10, B11) | M/L (Q30, Q34-Q37) |
| Shops | Buy/Sell tab frames, Details/Equipment/Back pills, +/- buttons | first the hand on Buy / Sell (left / right, A into the list, B back to it), L/R Buy/Sell, X Details, Start Equip, arrows for quantity | rows, quantity page (SH6) | M |
| Save / load | Delete, Back pills | X Delete (needs a key, Q52), B Back | compact rows, 6-8 slots per page (SV1) | M |
| Dialogs | host outline once the hand is the cursor | "(A)" instead of the "more" triangle (D1) | YES_NO / DIVERGE rows (D4), two-button dialogs (T5, SV6) | S/M |
| Name entry | | X Reset, Start Accept, A Edit | buttons -> text options; open the keyboard on entry (N2) | S/M |
| Formation | "Tap a different location..." text (FM2) | A pick/swap, left/right row | hand in state 0 (FM1) | M |
| Card game | | d-pad move, A flip (if a key path exists, Q61) | | M |

## 4. Plan in small steps (each a separate worker, each checked against "off = identical")

1. **Infrastructure (host only, no decomp):** settings keys, glyph atlases (3 pad styles + keyboard), multi-image overlay in gl1, prompt bar
   drawn per padui context. Shows on every screen already, with the touch art still there. S/M.
   Status 12-08: step 1a done (settings keys, `ctrlui_active()` / `ctrlui_glyph_style()` state, multi-overlay check; docs/NOTES.md "Controller UI step 1a"). Step 1b done 12-08: glyph renderer (`ov_glyph`, drawn in code, no atlas files; docs/NOTES.md "Controller UI step 1b"). Step 1c done 12-08: prompt bar (docs/NOTES.md "Controller UI step 1c"; Backspace = Start on the keyboard). Step 1 complete.
2. **Hide the pure touch furniture (S each, after B's answers):** field Menu button + slide pad, title cloud icon, battle swipe pill, pane
   handle (with auto-open, Q30), AUTO/PAUSE/ESCAPE block (with keys, Q34-Q36), Back/Change/Use/... widget-table pills (one `DrawWidget`
   hook), scrollbar caps, "TOUCH TO START".
   Status 12-08: step 2a done (field Menu button + slide pad, title cloud + "TOUCH TO START"; gen hash ec5abe75; docs/NOTES.md "Controller UI step 2a").
   Step 2b done 12-08: table pills the pad already reaches (Back, Change, Organize, Row, Details, Equipment, + / -, Accept, Job Change / Change jobs, Status toggle) and the scrollbar caps (gen hash 1adb66ab; docs/NOTES.md "Controller UI step 2b"); Use / Discard / Delete / Optimize / Remove all / Yes / No / name entry / Config tabs stay.
   Step 2c done 12-08: battle drawer hidden, Y = Auto, Start = Pause (A / Start resume), hold L+R = Escape, R = previous character, Auto shown in the prompt bar (gen hash dda394f1; docs/NOTES.md "Controller UI step 2c"); Equip Optimize / Remove all keys, save Delete and the formation / card pad paths are still open.
   Step 2d done 12-08: B cancels YES_NO and DIVERGE lists (last row, written after `MenuWidget::Update` in MoveMessageSelect; 8 lists excluded, key = scenario + map + rows' target lines; the bar shows B + the row's own text; gen hash a68958ed; docs/NOTES.md "Controller UI step 2d").
   Step 2e done 12-08: Y = Equip Optimize, Start = Equip Remove all, X = save list Delete, all by a tap on the zone (pills hidden, labels 145 / 146 / 227 in the bar; gen hash unchanged a68958ed; docs/NOTES.md "Controller UI step 2e").
   Step 3 done 12-08 (gen hash 3a6e3739): the game's own hand on the focused item in controller mode, thin outline gone wherever it shows (lists: `+0xb1` test overridden; title rows: `GameClass+0x16a0c`; everything else: guest `DrawMoveCursor` at the end of `MainDraw`); config keeps the game's tapped-row hand as well; docs/NOTES.md "Controller UI step 3".
   Step 4a done 12-08 (gen hash f674f580): main menu = one command window, ten text rows, the game hand at the selected row, no entry frames (records 0x33..0x3c repatched, composed with the widescreen dx; hit cells follow; padui left/right remap off; docs/NOTES.md "Controller UI step 4a"). Orchestrator static check 12-08: ids 0x33..0x3c reach the layout accessors (DrawLayoutData*, GetLayoutDataParam, AddWidget, LayoutDataSet) only from DrawMainMenu's add #0x33 loops and MenuClass::ResetWidget, so the global patch of those records is safe (V; register-loaded ids outside those patterns not ruled out).
   Step 4b done 12-08 (gen hash f674f580 -> 07fe7022): list rows frameless on Item / Ability / Magic / Equip / Help; Item Use / Discard pills hidden, host tag "LB Use  RB Discard" (current mode lit) at the top right; config shows one hand (the game row hand is hidden); save-scene Yes/No hand stands left of the pill, clear of the X icon (docs/NOTES.md "Controller UI step 4b").
3. **Cursor everywhere:** the game hand drawn at the padui target on every touch-only screen (replaces the thin outline in controller mode).
4. **Restyle, screen by screen (M each):** battle command window, YES_NO/DIVERGE, dialogs, shops, save list, item/ability/magic/equip rows,
   config sliders and options, main menu grid last (largest, Q14).
5. **New pad functions (M):** world-map zoom/pan, save Delete, battle Auto/Escape keys, formation pick without tap injection, card game.

Checks per step: widescreen-style defaults check (off byte-identical at 720p/4K, RP5 refdiff recomp vs ref), `controller_ui=on` shots of
every screen at 4:3 / 16:9 / 32:9, `auto` switching by a key press and a touch, touch still reaching every hidden target.

## 5. Owner decisions (12-08, relayed by the orchestrator)

1. Direction: **all of it**: hide + glyphs + prompt bar + cursor everywhere + restyle.
2. Switching: **`controller_ui=auto`** (switch by the last input) is wanted; `off` and `on` stay.
3. Battle: **auto-open the command pane** when a character is ready. **X = Auto (Y until 12-28), Start = Pause, hold L+R = Escape.**
4. Main menu: **classic single command window**: the ten entries down one side, the party beside them (as in the mockup).
5. "Tap" texts: **hide them** and let the prompt bar speak; no new translations.
6. Title cloud icon: **hidden** in controller mode.

7. Help pages (12-08): **unchanged**, plus one **host-drawn "Controls" page** as the first Help entry in controller mode: a glyph table
   (button icon -> action), no prose (no translations), following the connected pad style. Step order: after the prompt bar.

Corrections from the answers (B31-B33, docs/decomp/CTRLUI-B31/32/33.md; the inventory tables above are the pre-answer state):
- Field buttons are the other way round: x 540 = Menu (id 2, 0x400000), the one left of it = Save (id 3, 0x200000). Skip per item in
  `JobsMenuButton::Draw` by pointer (FieldClass+0xfbe8 / +0xfbf0); never clear the item's visible byte (+0xc: kills touch, rewritten each frame).
- Battle: the command list already opens by itself; the slide-out drawer holds only the handle + AUTO / PAUSE / ESCAPE, so in controller mode
  it is hidden and the keys take over (child[n]+0x12: 1 AUTO persistent, 2 PAUSE, 3 ESCAPE latched; IsEscapeOK for bosses). padui must never
  send key bit 0 in battle (KeyTrigger(1) pauses). No previous-character key: rotate the ready queue.
- Main menu: the game's keypad path is already a vertical list (up/down +-1 mod 10): the classic window = layout records 51..60 + windows 43/44
  (scoped to the main menu) and no padui left/right remap in controller mode.
- Equip Optimize (0xa8) / Remove all (0xa9) are touch only: give them pad keys by result injection; 0x200000 = Row (0x18a) in Equip and Ability.
- B as cancel in YES_NO / DIVERGE: write the list result (+0x40 = 1, +0x44 = 1, +0x48 = idx) only for YES_NO or a last row Leave / No /
  Do nothing; 6 of 87 DIVERGE lists have no exit (B does nothing there).
- Battle prompt bar (owner 12-08): the LB / RB pair (previous / next ready member) stays unlabelled ("this is normal for Final Fantasy"). Since 12-28 (owner) Y = the next ready member and LB / RB = one / all targets while a target is picked (src/runtime/placebtn.c); held together they are still the escape. In a battle's item and skill lists, on the Item page and in the save list LB / RB go one screen up / down (padui.c page_to).
- Tap texts to hide: sysmsg 35 (formation), 38 (title), 394; title cloud state 2000 is unreachable (hiding is safe).
- Card game: script-driven, already reads the d-pad / OK.

Decomp questions: Q1-Q29 -> B31, Q30-Q46 -> B32, Q47-Q62 -> B33 (answers in docs/decomp/CTRLUI-B31/32/33.md). Step 1 (infrastructure,
section 4) started 12-08; it needs no answers.

## 6. Mockups (16:9, edited screenshots)

Files (gitignored, they contain game art): `build/controller-ui/` on the Mac: `mock-mainmenu.png`, `mock-mainmenu-ps.png` (PlayStation glyphs,
same screen), `mock-battle.png`, `mock-field.png`, `mock-item.png`, `mock-diverge.png` (shop DIVERGE list). Source shots: `build/controller-ui/shots/`.
Sent to the owner 12-08. What each shows:
- **Main menu:** the 2x5 tall-button grid becomes one command window at the right with the game hand; Change / Back pills gone; prompt bar
  "(A) Select (B) Back (X) Change". Party rows kept as they are.
- **Battle:** the pane handle, AUTO / PAUSE / ESCAPE block and Back pill gone; the command list is a classic window with the hand, open at once;
  the member pill shows LB / RB; prompt bar "(A) Select (B) Back (LB/RB) Character (Y) Auto (≡) Pause (LB+RB hold) Escape".
- **Field:** Menu button replaced by a small "(≡) Menu" hint (the proposal: shown for the first seconds only); slide pad never drawn.
- **Item:** the Use / Discard / Organize / Back bar is gone; the Use / Discard mode is a small LB / RB switch at the top; rows without
  frames, slim scrollbar; prompt bar "(A) Use (B) Back (≡) Organize".
- **DIVERGE list:** one small window with text rows and the hand; prompt bar "(A) Select". The B-as-last-option idea depends on Q56.
Mockup flaws (not part of the proposal): the painted-out areas leave faint traces in field and DIVERGE.

## 7. Inventory part 1: title, field, world map, menus

### 1. Title screen

Shots: `title-b.png` (press-to-start state), `title-menu.png` (menu state; the art is white-backed here), `title.png` (first frames, logo only).

| # | Element | Why it reads as touch | Treatment | Pad today | Feasibility / where drawn | Decomp questions |
|---|---|---|---|---|---|---|
| T1 | "TOUCH TO START" string at y~332 (x centre 320) | Literal "touch" | GLYPH: swap text for "Press (Start / A)" with the pad's own glyph | any key except X/B (`TitleScene` state 1 trigger `& 0xff9fffff`, V) | S. `TitleSceneDraw` 0x3db8f4, string centred at 320,332 | Q1: which string id / literal is "TOUCH TO START" and is it a layout.dat text record or a DrawString of a system-message id? |
| T2 | Title menu: New Game / Resume / Load / Help text rows with underline rules, 144 wide at x 448 | Plain text rows are fine, but the game needs two taps (first selects, second starts) and shows the hand only after the first tap | RESTYLE (always-visible hand on the first row, one A starts it). Visual style already classic | A works through padui focus frame over `MenuWidget` items (C_FB, touch-only caller, V); frame is a host overlay, not the game hand | M for an always-on hand (host side focus already exists); S if the existing host frame is judged enough. `SetTitleSceneSelectMode` 0x3e098c builds `JobsMenuButton`s at x 448, w 144 | Q2: does the game hand (`DrawCursor` 0x3e18d0) get drawn for a title JobsMenuButton selection state, and which field says "selected"? |
| T3 | Cloud icon, 64x64 at (572,4), top right (blue gradient tile with up/down arrows) | A phone-app "sync" badge, full-colour, oversized, touch only | HIDE in controller mode (open question: keep reachable?). It opens state 2000, a web-link popup, and 1500 "waiting for cloud" | touch only: `TitleScene` 0x3daaf0 tests `572<x<640, 0<y<68` itself (V); not a padui target (no grep hit in padui.c) | S to hide the draw; the tap test is separate code in `TitleScene` and would stay live unless gated. Draw: `DrawImage(572,4,64x64)` in `TitleSceneDraw` | Q3: what does the cloud/2000 popup do on this build (links only, cloud save dead?), and can state 2000 be reached by anything but this tap? Q4: which image/texture id is the cloud tile? |
| T4 | Copyright bar (pill with (c) text) | Not touch | KEEP | n/a | n/a | none |
| T5 | Two-button dialogs on the title (Load/Resume confirm, 2000 popup): framed Yes/No buttons | Big framed tap buttons; Yes is touch only today (padui starts on No) | RESTYLE (text options with the hand; A/B) | B = No (V); Yes/A via padui tap injection | M. `DialogDraw` 0x3dc084 (window 196,106,248,172) | Q5: where are the two dialog buttons' frame art drawn (JobsMenuButton type/texture) and is there a selected-state flag? |

Cursor: hand on the first title menu row (New Game, or Resume/Continue if a save exists). Prompt bar: press-to-start state: none, or "Start Begin"; menu state: "A Select  B Back" (Back only exists on Help sub screens, so just "A Select").

---

### 2. Field (town, `town500`)

Shot: `field.png` (16:9). Slide pad does not draw while no finger is down (inferred from `JobsMenuSlidePad` drawing at the touch-down point, V for that mechanism).

| # | Element | Why it reads as touch | Treatment | Pad today | Feasibility / where drawn | Decomp questions |
|---|---|---|---|---|---|---|
| F1 | "Menu" button, top right, pill with glossy frame (x = 0x204 - text width, y 6, h 40; right edge 636) | Floating on-screen button over the map | GLYPH: small "(Start) Menu" or HIDE with a one-off hint; controller players reach it with B/Start | B / Start = 0x400000 opens the main menu (V) | S (skip the draw; hit rect irrelevant). `FieldSceneInit` 0x3af8e4 builds `JobsMenuButton` in widget `FieldClass+0xfbd8`; AddItem hook already offsets it | Q6: is the button drawn by `MenuWidget::Draw` of the field widget (skippable per item id) or by a field function; what are the result ids 2/3 and is button 2 shown only in some states (Save/other)? |
| F2 | Second field button (x 540, y 6, 96x40) when present | Same | HIDE; the save menu is X (0x200000) only if mapped, today padui leaves X unmapped in the field | none (X deliberately unmapped) | S | Q7: when is button 2 visible and what does it open (save menu, mode 0x30005)? |
| F3 | Slide pad (virtual stick drawn at the touch point; Config "Control: Default / Slide / Fix") | Literal on-screen thumbstick | HIDE (keep drawing off when a pad is the input) | pad walks through keys.c CalcDir override (V) | S. `JobsMenuSlidePad` 0x418ccc..., draw under item translate, `Update` 0x419278; created in `FieldSceneInit` as (0,0,640,384) | Q8: is the pad graphic drawn only when a finger is down, and can the Draw be skipped without disturbing `CalcDir`/Update? |
| F4 | Tap to walk / tap NPC / tap a card (map 350 minigame) | Touch is the interaction; no visible cue found | KEEP (nothing drawn). Controller already confirms with A | A = interact (V) | n/a | none |
| F5 | Message window "more" arrow (icon 0x95, literal x 544), name tag, 480-wide window | Classic JRPG look already | KEEP | any key pages | n/a | none |
| F6 | YES_NO / DIVERGE list (`MoveMessageSelect`), list rows with frame, hand | Select-first list, hand drawn only on first row, taps; no cancel key | RESTYLE (always-on hand is already there; add prompt "A Select") | host frame + A (V) | S. `DrawMessageSelect` 0x3c58b0, list `JobsMenuListControl` from `StartMessageSelect` 0x3c490c | none |
| F7 | Timer, money window, map name | HUD, not touch | KEEP | n/a | n/a | none |

Cursor: none in field. Prompt bar: none; optional faint corner hint "(Start) Menu" for the first N seconds.

### 2b. World map in the field (`worldmap-mac`)

Shot: `worldmap-field.png`. Same F1/F2/F3/F4.

| # | Element | Why it reads as touch | Treatment | Pad today | Feasibility / where drawn | Decomp questions |
|---|---|---|---|---|---|---|
| W1 **DONE (B)** | Menu button (as F1) | same | same as F1 | B/Start | S | as Q6 |
| W2 | Minimap panel (right edge, 224x224-ish with yellow/green markers; Config "Display minimap") | Overlay widget, but a plain map is not touch specific | KEEP (a player setting already exists) | n/a | S. `DrawMiniMap` 0x3caf38, +dx/-dx by corner | none |
| W3 | Vehicle/enter prompts, slide pad | same as F3 | HIDE pad | | | none new |

Cursor: none. Prompt bar: none.

---

### 3. World-map viewer panel (menu mode 0x10, `world-magic --field-mode 1250:0x30007`)

Shot: `worldmap-panel.png`. Rows in the list are blank on this fixture (known, NOTES gen 8).

| # | Element | Why it reads as touch | Treatment | Pad today | Feasibility / where drawn | Decomp questions |
|---|---|---|---|---|---|---|
| P1 | Map pane 384x384 with pan (drag) and zoom 1..3.5, place markers | Drag/pinch map | KEEP pane; RESTYLE controls: d-pad moves the map cursor between markers, L/R (or triggers) zoom | pad moves the list selection and the map hand follows (V, gen 8); no pan/zoom by pad | M for zoom/pan by pad; S if only markers. `DrawWorldMap` 0x40f640, `ExecWorldMap` 0x401f10 (pan clamp, 384/192 literals) | Q9: which fields hold zoom and pan (`+0xc58/c5c/c60/c64`) and does a pad-driven write to them survive `ExecWorldMap`'s clamps? |
| P2 | Town / Dungeon tab buttons, x 388 and 514 (126x40), top of right panel | Page tabs, filled tab look | RESTYLE (text tabs) or GLYPH "L / R" switch | none directly; focus frame reaches them (V) | M. Two `MenuWidget` buttons (`+0xc28`), built in `SetWorldMapParam` 0x3fa330 | Q10: tab selected state field and which result ids the tabs return |
| P3 | Place list (rows as framed bars, ~60 px each) | Big tappable rows | RESTYLE: keep rows, add always-on hand | select-first list: d-pad moves selection, map hand follows, A confirms (V) | S/M. `CreateWorldMapPlaceList` 0x411810 | Q11: why are the names blank (name id 0)? is it fixture-only? |
| P4 | Scrollbar with up/down arrow caps (right of list) | Drag bar | HIDE the arrow caps; keep a thin position bar | none (padui drops scroll bars) | M. `JobsMenuScrollBar` (ctor takes list pointer, own literal x) | Q12: where is the scrollbar frame/cap art drawn (texture and rects)? |
| P5 | Back, bottom right (128x40 at 512,344, pill with return arrow) | Big framed button | GLYPH: "(B) Back" | B closes (V) | S. `CreateWorldMapPlaceList` creates it as a `MenuWidget` button | Q13: is the Back arrow glyph a separate icon so only the frame can go? |
| P6 | Right panel window (388,44,252,292) | frame only | KEEP | | `DrawWindow` literal | none |

Cursor: the first place row (or the hand on the map marker). Prompt bar: "A Go  B Back  L/R Town / Dungeon  (zoom: ZL/ZR)" (zoom keys are a proposal; no pad zoom today).

---

### 4. Main menu (mode 0, `mainmenu.png`)

| # | Element | Why it reads as touch | Treatment | Pad today | Feasibility / where drawn | Decomp questions |
|---|---|---|---|---|---|---|
| M1 | 2x5 grid of ten tall framed buttons (Job, Ability, Item, Magic/Skills, Equipment, Status, Row, Config, Quick Save, Save), ~245x105 px at 1280 | Huge touch targets in a grid; the game steps them as a single list but draws a grid | RESTYLE: single column "window with rows" or compact two-column text list with the hand; keep order | d-pad (host remaps left/right = +-1, up/down = +-2), A, hand drawn by `DrawMainMenu` (V) | M. `DrawMainMenu` 0x409e80, cursor at layout entry 0x33+idx, hit cells `0x33..0x3c` (flags 0, hit only) | Q14: which layout.dat records give the button frames (and text) so a grid of different rects can be substituted; does the game rely on the grid geometry for the cursor position only? |
| M2 | Party list (3 framed rows, empty rows; each row 700x120, portrait, LV/HP/MP) | Rows are touch targets for "pick member" | KEEP content; RESTYLE frame to thinner bars, cursor highlight on member in member-select state | member select state: up/down over slots, A, B (V) | S/M. `DrawMainMenu`/`DrawMemberInfo` 0x3ef3f0 | Q15: are the member rows `DrawMemberInfo` layout records and do the empty rows have separate records? |
| M3 | Change (bottom left) | Big framed tap button | HIDE (swap member display) -> GLYPH "(X) Change" | X toggles `+0x5f0` member display (V, id 0x187) | S. Widget table entry 0x187 (record 391), `DrawWidget` flags 3 | Q16: what exactly does Change do on main menu (member-display toggle, `+0x5f0`) and what else keys off id 0x187? |
| M4 | Back (bottom right) | Big framed button with return arrow | HIDE; GLYPH "(B) Back" in the prompt bar | B closes (V, id 0x186) | S. Table entry 0x186 (record 390: 480,341,152x40) | none (answered B29) |
| M5 | Info window (name, Time, Gil) | not touch | KEEP | | | none |
| M6 | Greyed "Save" cell | Same style as the others | KEEP (greyed) | | | none |

Cursor: hand on the grid cell for the current entry (`DrawCursor`), dim blink while choosing a member; default on Item/last used. Prompt bar: "A Select  B Close  X Swap view". Top-right member strip not on this page.

---

### 5. Item (mode 3, `item.png`)

| # | Element | Why it reads as touch | Treatment | Pad today | Feasibility / where drawn | Decomp questions |
|---|---|---|---|---|---|---|
| I1 | Use / Discard / Organize / Back, a row of four big framed buttons along the bottom (Use and Discard are rectangular, Organize and Back are rounded pills with the arrow) | Bottom tool-bar of tap buttons, with a hand icon dimmed on Use | GLYPH: prompt bar "(L) Use  (R) Discard  (Start) Organize  (B) Back" and HIDE the four buttons; show the current mode as a label | L = Use, R = Discard, Start = Organize, B = back (padui, V) | S. Table entries 0x93, 0x95, 0x94 (+0x186), `DrawWidget` (V); mode state must remain visible, so Use/Discard needs a mode tag (M) | Q17: where is the current Use/Discard mode kept (`MenuClass` state) and how does the dimmed hand on the Use button get chosen? |
| I2 | 2-column item grid with framed rows (~550 x 75 px) | Big cells | RESTYLE: thinner rows, no per-row frame art; keep hand | d-pad grid (left/right +-1, up/down +-2), A (V) | M. `DrawItem` 0x40c080 + `JobsMenuItemListControl` (touch-only, children at `+0xb0`, hand follows via select-first tap injection) | Q18: where is the per-row bar art drawn (`DrawWindowFrame` style? texture rect?) |
| I3 | Scrollbar with up/down caps | Drag bar | RESTYLE: slim bar, no caps | none | M. `JobsMenuScrollBar` / `DrawWidget` bar rect (`MoveWidget` second rect at x+w-0x30..x+w) | Q12 |
| I4 | Description window | not touch | KEEP | | | none |

Cursor: hand on the selected row; swap source second cursor (`+0x2c`) when moving. Prompt bar: "A Use  B Back  L Use  R Discard  Start Organize" (one entry mode at a time).

---

### 6. Job (mode 1) and Change jobs, shots `job.png`, `job-change.png`, `job-list.png`, `job-change-list.png` (jobs-all fixture)

| # | Element | Why it reads as touch | Treatment | Pad today | Feasibility / where drawn | Decomp questions |
|---|---|---|---|---|---|---|
| J1 | White triangle arrows left/right of the member header | Swipe/page arrows (decoration, no hit rect) | GLYPH: "L" and "R" prompts in place of the triangles | L/R = prev/next member (0x82/0x208, V in Ability/Magic/Equip/Status; Job state 0 uses left/right for tab, so L/R in Job is I) | S. `DrawLR` 0x40f06c (id 0x41 Job, 0x86, 0x9a, 0xa4, 0xd0) | Q19: do Job state 0/1/2 read `0x82/0x208`? |
| J2 | Member icon strip (3 portraits + 2 blank slots, top right, 44x24 tiles) | Tab strip of tappable faces | RESTYLE: keep faces as non-framed indicators of the current member, or GLYPH L/R beside them | L/R in the other pages; tap only on this strip | S. `DrawPlayerIconList` 0x40fcc0, hit `CalcPlayerIconTapIndex` 0x403328 (640-44n) | Q20: are blank slots drawn as empty frames by the same function (can we skip them)? |
| J3 | Right-hand panel "Change jobs / Max JLV up" (two big rows in a panel at 825,300) | A popup-menu of tap buttons overlaps the job grid | RESTYLE: the pad already steps through them; show as plain list with hand | state 0: left/right chooses (Repeat 0x50050), A, B (V) | M. Hit entries `0x45/0x46` (flags 0) + the panel drawn by `DrawJob` 0x40a70c via layout records (I) | Q21: which layout records draw the two panel rows and their window, and why does the panel overlap the grid at 16:9 (is it positioned relative to the grid)? |
| J4 | Job grid (11 cells, sprites with JLV 0/3) | Big framed cells | RESTYLE: keep cells, hand on current | state 1 list: d-pad, A, B (V) | M. `DrawJob` | Q22: do the cell frames use `DrawLayoutData` records or per-cell `DrawWindowFrame`? |
| J5 | "Change jobs" button (id 0x189, 476,228,160x40, state 2) and "Change" (0x188) | Tap button | GLYPH (X) if the pad has no way today | state 2: Trigger A apply, left/right flip view (V) | S. Table entries 0x189/0x188 | Q23: in state 2, what does X (0x200000) do, if anything? |
| J6 | Back | as M4 | GLYPH | B | S | none |

Cursor: hand on the grid cell; tabs highlighted by the hand on the panel row. Prompt bar: "A Select  B Back  L/R Member  X Change" (state 2: "A Apply  <> View  B Back").

---

### 7. Ability (mode 2, `ability.png`)

| # | Element | Why it reads as touch | Treatment | Pad today | Feasibility / where drawn | Decomp questions |
|---|---|---|---|---|---|---|
| A1 | "Row" button bottom left (id 0x18a) | Framed tap button that opens the formation | GLYPH "(X) Row" if X maps to it | X (0x200000) "extra action" in Ability (I) | S. Table entry 0x18a (record 394) | Q24: what does X do in AbilityFunc/EquipFunc/ItemFunc (0x200000) and is it the Row button (id 0x18a)? |
| A2 | Back | as M4 | GLYPH | B | S | none |
| A3 | Left slot list with row bars + side label "Ability" | Rows are big bars | RESTYLE | d-pad, A (V) | M. `DrawAbility` 0x40b7c4 | Q18 |
| A4 | Right candidate list + scrollbar with caps | Drag bar | RESTYLE (slim bar) | | M | Q12 |
| A5 | Arrows + member strip | as J1/J2 | GLYPH/RESTYLE | L/R (V) | S | Q20 |

Cursor: hand on the selected slot, then in the candidate list. Prompt bar: "A Equip  B Back  L/R Member  X Row".

---

### 8. Magic (mode 4, `magic.png`, `magic2.png` for a character with spells)

| # | Element | Why it reads as touch | Treatment | Pad today | Feasibility / where drawn | Decomp questions |
|---|---|---|---|---|---|---|
| G1 | Two-column spell grid (empty cells drawn as dark frames) | Large framed cells, all drawn even if empty | RESTYLE (draw only filled rows) | d-pad, A (V) | M. `DrawMagic` 0x40cf48 | Q18 |
| G2 | Category list at right ("White Magic", "Black Magic", ...), each with "E" icon, scrollbar with caps | Tab-like list + drag bar | RESTYLE | state 0 up/down (V) | M | Q12 |
| G3 | Arrows + member strip, Back | as J1/J2/M4 | | L/R, B (V) | S | |

Cursor: two hands visible (category and spell) as in the shot. Prompt bar: "A Cast/Select  B Back  L/R Member".

---

### 9. Equip (mode 5, `equip.png`)

| # | Element | Why it reads as touch | Treatment | Pad today | Feasibility / where drawn | Decomp questions |
|---|---|---|---|---|---|---|
| E1 | Bottom row: Row, Optimize, Remove all, Back (four pills, ~280 px) | Bottom tap bar | GLYPH: "(X) Optimize / (Y) Remove all"? + HIDE buttons | X (0x200000) = "extra (I: optimize / remove-all)"; Row not on a button | S. Table entries 0x18a, 0xa8, 0xa9 (flags 3, or 7 greyed) + 0x186 | Q24, Q25: which state of EquipFunc does 0x200000 act in and which of Optimize / Remove all does it hit; is there any pad path to the other? |
| E2 | Slot list with side labels (R-Hand, L-Hand, ...) | Big bars | RESTYLE | d-pad, A | M. `DrawEquip` 0x40db44 | Q18 |
| E3 | Candidate list + scrollbar caps | Drag bar | RESTYLE | | M | Q12 |
| E4 | Arrows, strip | as J1/J2 | | L/R | | |

Cursor: hand on the slot. Prompt bar: "A Change  B Back  L/R Member  X Optimize" (Y would need a new key; see question).

---

### 10. Status (mode 6, `status.png`)

| # | Element | Why it reads as touch | Treatment | Pad today | Feasibility / where drawn | Decomp questions |
|---|---|---|---|---|---|---|
| S1 | Bottom-left pill "Ability" (page 2 flip; or "Change" id 0x188 when `+0x3ec != 0`) | Tap button for a page toggle | GLYPH "(left/right) Page" | left/right flip page (V, Trigger 0x10010/0x40040) | S. Table entries 0x188 / 0x190 | none |
| S2 | Arrows left/right of the stat block | Swipe arrows | GLYPH | L/R member (V) | S. `DrawLR` (record 0xd0) | |
| S3 | Member strip, Back | as J2/M4 | | | | |

No cursor needed. Prompt bar: "B Back  L/R Member  <> Page".

---

### 11. Config (mode 8, `config.png`)

| # | Element | Why it reads as touch | Treatment | Pad today | Feasibility / where drawn | Decomp questions |
|---|---|---|---|---|---|---|
| C1 | BGM / SE sliders: wide teal gradient bar with a light-grey thumb | Drag slider | RESTYLE (a stepped meter, left/right) | left/right step 10% + tap to commit (padui, V) | M. `JobsMenuHolizontalBar` (value `+0xa8` of `+0xa4`); `DrawConfig` 0x40f1d0 | Q26: where is the gradient/thumb art drawn (texture, rects)? |
| C2 | Option buttons (Control: Default / Slide / Fix; Display minimap: On / Off) | Segmented framed buttons | RESTYLE (text with the hand, ones that are greyed = unselected). Note: "Control" is the touch walk-style option; HIDE its row in controller mode | focus frame + A (V) | M | Q27: where is the Control row built; can it be hidden by zeroing its record? |
| C3 | Page tabs "1 2 3" at bottom left (64x40 each, `MenuWidget`s from records 397..399) | Page tabs | GLYPH: "L/R Page" | frame + A only; no L/R page today | S/M. `InitMenuItemCtrl` 0x3f7c84 (ids 0x18d..0x18f, rect x 8/80/152, y 341) | Q28: which key reaches the tab's result (can L/R write the same result id)? |
| C4 | Back | as M4 | GLYPH | B | S | |
| C5 | Row frame bars and description window | classic | KEEP | | | |

Cursor: hand on the row (drawn today). Prompt bar: "<> Change  A Toggle  L/R Page  B Back".

---

### 12. Help (title menu or event; `help.png`, `help-page.png`)

| # | Element | Why it reads as touch | Treatment | Pad today | Feasibility / where drawn | Decomp questions |
|---|---|---|---|---|---|---|
| H1 | Help list: full-width framed rows (~1100x80), scrollbar with caps | Big cells and drag bar | RESTYLE | up/down, A, B (V) | M. `DrawHelpColumn` 0x405abc (highlight via layout 0x17c) | Q12, Q18 |
| H2 | Help page text with a drag scrollbar at the right | Drag bar | GLYPH "up/down Scroll"; hide the bar | left/right/A turn page, left previous (V) | M. `DrawHelpPage` 0x405dc0 | Q29: does the page scroll by up/down in `HelpFuncPage` (bar vs pages)? |
| H3 | Back | | GLYPH | B | S | |

Cursor: hand on the list row. Prompt bar: "A Open  B Back"; page: "<> Page  B Back".

---

## 8. Inventory part 2: battle, shops, save/load, dialogs, name entry, formation, cards

V = read in the docs/code, (inferred) = my guess. Addresses are image offsets. Feasibility S/M/L as in part 1. Pad buttons as in part 1 (A confirm, B cancel, X = 0x200000, L/R = 0x82/0x208, Start = back/menu); "padui frame" = the host focus frame that part 1 calls "focus frame" (a thin outline drawn over MenuWidget items, the game hand is not drawn there).

The two draw systems from part 1 apply. Battle, the shop's tabs, YES_NO/DIVERGE and the name entry are `MenuWidget`/`MenuItem`s that draw themselves (a per-class skip or restyle); Back/Change/Details/Accept style buttons are the older `MenuClass` widget table drawn by `DrawWidget` 0x405ed8 (one `DrawButton` 0x3ea0dc from a layout.dat rect).

### 13. Battle (scene 4, `town500` + `--battle 1400:1`)

Shots: `battle.png` (pane closed, only its handle at bottom right), `battle-pane-open.png`, `battle-target.png`, `battle-skill.png`, `battle-item.png`. Not captured: result screen (no scripted win in the fixture, see Q46), flee/auto states.

Layout recap (V, WIDESCREEN B26/B28): battlefield x 0..~490, bottom bars (enemy list, party list with HP/MP/ATB) are full-width windows, command pane is a 160x109 slide-out `JobsMenuItemListControl` at the right (x 586 closed with a 54 px handle visible, 480 open), plus a member name pill above it at (498,8) 140x40.

| # | Element | Why it reads as touch | Treatment | Pad today | Feasibility / where drawn | Decomp questions |
|---|---|---|---|---|---|---|
| B1 | Pane handle: the small framed tab with a left/right triangle at the right end of the party bar (closed) / pane edge (open) | A drawer you drag or tap to open; its only function is to be touched | HIDE the tab and auto-open the pane when a character is ready (the command list is the whole reason to open it), close it on target/skill states as today | touch only; padui makes it a focus stop (item 100, sub item 0) and A taps it (V, padui `battle_panel`). Nothing opens it by key | M (needs a state write, see Q30) or S if only the art is hidden and A keeps tapping it. Slide state is the list's `+0xa8` = 8 closed / 10 open and the x is slid by `BattleMain` 0x384164 (stores at 0x384288/0x3842d4/0x3842f4/0x384834, V) | Q30: can the pane be opened by writing the slide state (`+0xa8`) when a character becomes ready, and does anything (animation, tap capture) break? Q31: is the handle art a child item (index 0 at `+0xb0`) drawn by the list or by `BattleMenuDraw` 0x388740? |
| B2 | Command pane list: Attack / skill list (Black Magic ...) / Item / Defend / Change, five framed 136x43 rows, white text, green-grey gradient | Large framed rows meant for fingers; first tap selects, second confirms (select-first list) | RESTYLE: classic window-and-cursor (one window, text rows, game hand) | padui focus frame, A taps; L = next waiting character (V). No game hand drawn | M. `BattleMenuMain` 0x39410c, list from `StartBattleMenu` 0x38670c at (498,54) 140x220; rows are `JobsMenuButton`s built with literals in `BattleSceneInit` 0x382470 | Q32: which fields hold selection (`+0xf8` list highlight), and is the highlight colour drawn by the row or by the list (so a hand can replace it)? |
| B3 | Member name pill with left/right triangles ("Alba") above the pane | Swipe/page arrows; reads as a carousel | GLYPH: "(L) Alba (R)" using next/prev-ready-character labels | L = next waiting character (0x82 via padui, V); R unmapped in battle (padui CX_BATTLE does not send R) | S for the arrows (they are `JobsMenuMoveButton` literals, B28.2); S/M to bind R to previous waiting character | Q33: does `BattleMenuExec` 0x3861d8 handle a "previous waiting character" key as well (only 0x82 documented), and what do the pill's two triangle buttons return (result id 7 = next)? |
| B4 | AUTO / PAUSE / ESCAPE: three tall framed buttons right of the party bar, ~190x65 each, always visible | Literal tap buttons; the most phone looking thing in battle | GLYPH: prompt bar entries (Start = Pause, Y = Auto, hold B / ZL+ZR = Escape) and HIDE the three boxes (keep their effect) | touch only; padui makes each a focus stop (item 100 sub items 1 AUTO, 2 PAUSE, 3 ESCAPE) reachable only while a menu is up (`C_FB_AUX`, V). PAUSE closes on A (V) | M. Items in the `+0xb0` array of the panel (item 100); rects relative to the panel (V padui). Draw by the panel's `Draw`; effects read in `BattleMain` 0x384164 (pause `+0x12`, V) | Q34: what flags do AUTO and ESCAPE set (is ESCAPE a held button with a gauge, or a single press)? Q35: can the effect be invoked by writing the same flags from a host key, and is it legal in every state (boss battles disable escape)? Q36: is "AUTO" a persistent toggle and where is its on/off state drawn? |
| B5 | Pane empty area / whole bottom-right block (dark blue panel with the three buttons) | Chrome for the buttons | HIDE with B4 (leave the party bar to run full width, or reserve the right pane for a one-line prompt) | none | M (the bar's right end is the party list window; HP bars would need to stay put) | Q37: is the right block a separate `DrawWindow` call from `BattleMenuDraw`/`BattleDraw`, so it can be skipped on its own? |
| B6 | Enemy name list (bottom left: "Goblin 2") | Not touch | KEEP | | `BattleScaduleWinDraw`-adjacent window (inferred) | none |
| B7 | Party list: name, HP / max, MP, ATB bar (white while filling, yellow when ready; name turns yellow for the active member) | Rows are not buttons (no hit rect needed); fine as is | KEEP; optional RESTYLE (tighter) | n/a | `BattleScaduleWinDraw` 0x3888a8 is the ATB list per WIDESCREEN (inferred which window); bar art in the same | Q38: which function draws the three-row party window and the ATB bars (`BattleScaduleWinDraw` or `StatusDispDraw`) and where is the "ready" yellow decided? |
| B8 | Target select: list pane at the right ("Goblin" x2, framed 136x43 rows) with a "Back" pill above it | Same rows as B2; Back is a framed tap button with arrow | RESTYLE the list to a text window, drop the Back pill, GLYPH "(B) Back"; the game's white hand already sits on the selected enemy in the field | padui frame over the target list cells; moving there moves the game's own target hand (V, gen 7/8 NOTES); A confirms; B cancels (0x400000, V) | S for the Back pill (hit rect (498,274,142,110) stays); M for the list. `SelectTargetExec` 0x393434, hand `DrawTargetCursor` 0x397850 | Q39: when more than one target group exists (enemy / ally / all), does the list change shape, and is the "all targets" option a list row? Q40: is the Back pill art a `JobsMenuButton` created in `StartBattleMenu` or in `SelectTargetExec`? |
| B9 | "hand <-> hand" pill, bottom left above the party bar, appears in target select | A phone swipe hint ("swipe the battlefield to change target") | HIDE (no equivalent on pad) | n/a; no pad action | S. Drawn during `SelectTargetExec` states (inferred from when it appears in `battle-target.png`) | Q41: which function and layout id draws the swipe-hint pill, and is it also shown in other states (single target)? |
| B10 | Skill / magic list (full width, 592x216 band, 2-3 columns of rows with a round gem icon, scrollbar with arrow caps at x 602) and Back pill | Framed cells + drag scrollbar | RESTYLE: plain text rows, hand cursor, thin position bar, GLYPH "(B) Back" | padui frame; A taps a cell (select-first list); B = back (V, 0x400000) | M. `StartBattleMenuSkill` 0x392344 (rect (0,56,592,216) literal), `BattleMenuSkill` 0x3949d8, scrollbar `JobsMenuScrollBar` | Q12 (scrollbar art), Q42: which function draws the round gem icon and are rows for empty slots drawn (the grid shows only filled)? |
| B11 | Item list (same band; a header "Equipment" row for switching category, 2-column rows with a bag icon and count) | Same | RESTYLE as B10; the "Equipment" row is a category switcher, so GLYPH "(L/R) Category" if the game has a key for it | padui frame; A; B back | M. `BattleMenuItem` 0x394f34, `BattleMenuEquipChange` 0x3954bc | Q43: what does the "Equipment" header do (switches to equipment change), is it a list row or a button, and is there a state key to flip it? |
| B12 | Skill info band and header strip: "Alba MP 12 MP req. 5" + description | Not touch | KEEP | | `DrawSkillInfoWindow` 0x387bc0 | none |
| B13 | Green/grey triangle beside the acting character (turn marker) | Not touch | KEEP | | `DrawMenuActCursor` 0x387704 | none |
| B14 | Message waits: "Press OK" wait during result lines | Not seen in screenshot; wait ends on `KeyRepeat(0x100000)` or a touch release (V) | KEEP; if a cue exists, GLYPH "(A)" instead of a tap icon | A (V, `IsBtlWait` 0x384850) | S | Q44: is there a visible "tap to continue" cue during `SetWaitKeyPress` and what string/icon is it? |
| B15 | Result screens (top bar (0,0,640,32) + panel (48,53,544,200): EXP, Gil, items, job/level lines) | Not touch except for the wait | KEEP; check the wait cue | A advances (V, `BattleResult` 0x384a8c) | S (cue only). `BattleResultDraw` 0x3855cc | Q45: does `BattleResult` have a skip-all key and does it draw any tap-to-continue icon? Q46: is a won battle scriptable in a fixture (`--battle` with kill flags) so we can shoot the result and drop screens? |
| B16 | Pause window "PAUSE" (240,168,160,48) | Closes on any touch release; shows after the PAUSE button | RESTYLE text: "Paused: press (A)" | A taps the centre to resume (V, padui `battle_paused`) | S. Drawn in `BattleSceneDraw` 0x384fd8 state 5 | none |

Cursor: the command pane gets the game hand on the first row when it opens; the target step uses the existing target hand. Prompt bar (right pane, replaces B4/B5): idle "(A) Command  (L) Next ready  (Start) Pause"; command list "(A) Select  (B) Back  (L/R) Member"; target "(A) Target  (B) Back".

Open: where would the prompt bar go. Proposal: in place of the removed button block (B5), a one-line window at the right end of the party bar (needs the rect freed by B5, see Q37).

---

### 14. Shops (mode 13, `armorer503`, `sundries507`; also the Moogle shop reached by DIVERGE)

Shots: `shop.png` (Buy list), `shop-qty.png` (quantity/Accept), `shop-sell.png` (a Sell tab tap; see note), `message-window.png` and `diverge.png` for the entry. Shop screens are keypad driven (GAMEPAD V) so much of the touch look is only art.

| # | Element | Why it reads as touch | Treatment | Pad today | Feasibility / where drawn | Decomp questions |
|---|---|---|---|---|---|---|
| SH1 | Buy / Sell tabs: two wide framed buttons across the top (hand on Buy) | Big tappable tabs | GLYPH: "(L) Buy  (R) Sell", RESTYLE to a small tab label | L / R = Buy / Sell via zones 0x2710/0x2711 (V, padui `k_zone_buttons` mode 13) | S/M. `DrawShop` 0x407ca8; `DrawShopTopCursor` 0x408470 draws the hand | Q47: are the tab frames layout records or a `DrawWindow`, and is the greyed "Sell" (no stock) state drawn by the same function? |
| SH2 | Item list: five framed rows, gold price right, scrollbar with arrow caps | Big framed rows, drag scrollbar | RESTYLE: rows without per-row frame art, slim position bar | up/down, A (V, `ShopFuncItemBuySelect` 0x406c50 / `ShopFuncItemSealSelect` 0x407478) | M. `DrawShopItemBuy` 0x408768, `DrawShopItemSeal` 0x409214; scrollbar Q12; row art Q18 | Q48: do the buy and sell lists share the row-draw helper and per-row layout rects? |
| SH3 | Details (bottom left pill) | Tap button | GLYPH "(X) Details" | X = 0x200000 toggles (V, `ShopItemDetailFunc` 0x406344) | S. Widget table entry (id not decoded) | none |
| SH4 | Equipment (bottom centre pill) | Tap button | GLYPH "(Start) Equipment" | Start tap zone 0x18c (V, padui) | S | none |
| SH5 | Back (bottom right, arrow pill) | as M4 | GLYPH "(B) Back" | B (V) | S. Table 0x186 | none |
| SH6 | Quantity page: "+" and "-" round buttons, big "X 1" and "100 Gil", wide Accept bar | Stepper buttons and a wide Accept bar are pure phone UI; keys already step (left -1, right +1, up +10, down -10, V `ShopItemNum` 0x407bcc) | HIDE the +/- buttons, show "<  X 1  >" arrows, GLYPH "(A) Accept"; RESTYLE Accept as a text row | quantity keys + A (V); +/- and Accept are touch only buttons but A confirms | M. Draw in `DrawShopItemBuy` / `DrawShopItemSeal` for quantity state; +/- are `MenuClass` widgets (ids not decoded) | Q49: which widget table ids are +, - and Accept (so they can be hidden) and which state flag selects the quantity page? |
| SH7 | Party strip left (portraits with green up / red down arrows = equip delta) | Not touch | KEEP | | | none |
| SH8 | Stat line "DEF 1 EVA 10" + "No. equipped / Number in inventory" | Not touch | KEEP | | | none |
| SH9 | Magic shop list (kind 0x407320) | Same as SH2 | same | up/down, A | same | none |

Cursor: the game hand is drawn on the first row (V, `DrawShopTopCursor` for the tabs, `DrawShop*` for rows). Prompt bar: list "(A) Buy  (B) Back  (L/R) Buy/Sell  (X) Details  (Start) Equip"; quantity "(<>) +-1  (^v) +-10  (A) Accept  (B) Back".

Note: `shop-sell.png` was captured via a tap at the Sell tab; the Sell tab is greyed when there is nothing to sell, in the fixture the shot shows quantity state (`shop-qty.png` greyed Sell tab) so the Sell list itself was not shot.

---

### 15. Save and load (`SaveSceneExec` 0x3d9d1c; field mode 0x30005 or title Load; shot via `--field-mode 1250:0x30005`)

Shots: `save.png` (slot list), `save-confirm.png` (a "Save complete." box after an A). Also see `mainmenu.png` for the in-game "Quick Save"/"Save" cells (greyed in this fixture).

| # | Element | Why it reads as touch | Treatment | Pad today | Feasibility / where drawn | Decomp questions |
|---|---|---|---|---|---|---|
| SV1 | Slot list: three tall framed rows visible (File1..File15), each ~165 px high with big "Empty" text or character name / LV / HP / location / time laid out sparsely | Big finger sized rows; 15 slots need scrolling | RESTYLE: compact rows (name, place, time on one line) so 6-8 slots fit, game hand kept | up/down wrap over 15, A, B (V, Repeat 0xa0104) | M. `DrawSaveSlotList` 0x3ee314, `DrawSaveSlot` 0x3eeb7c (hand), `DrawSaveSlotInfo` 0x3ee738; touch list item built in `UpdateSaveInfoWidget` (SetSize before AddItem, WIDESCREEN) | Q50: are the row height and the info fields (character names, LV, HP, place, play time) layout records, so a more compact row can be substituted? Q51: does the list scroll by `+0x4e0f0` alone (so more rows per page is a draw-only change)? |
| SV2 | Scrollbar with arrow caps right of the list | Drag bar | RESTYLE slim bar | none needed | M, Q12 | none |
| SV3 | Header "Select a file to save." window | Not touch | KEEP | | | none |
| SV4 | Delete (bottom left pill) | Tap button | GLYPH "(X) Delete" if X maps to it (inferred, unverified) | touch only (the keypad path has no Delete read, GAMEPAD) | S to hide/relabel, M to bind a key | Q52: what drives Delete (a MenuClass widget id) and is there any key path in `SaveSceneExec` for it; what state/dialog does it enter? |
| SV5 | Back (bottom right) | as M4 | GLYPH "(B) Back" | B (V, trigger bit 22 or id 0x186) | S | none |
| SV6 | Confirm dialogs (Yes/No for load/save/overwrite, mode 10) | Big two-button dialog | RESTYLE: text list "Yes / No", hand, default No | keypad `+0x4e0f8` (0 Yes, 1 No, default No), up/down, A, B (V, GAMEPAD 0 item 1); game draws no hand (host frame shows it) | M. `DialogDraw` 0x3dc084 / SaveSceneExec mode 10 | Q53: does mode 10's Yes/No draw through `DialogDraw`'s button widgets (so one restyle covers all dialogs, Q5) or separately? |
| SV7 | "Save complete." box with a down arrow | A "more" arrow, same as the message window | KEEP (see D1) | any key (V) | n/a | none |

Cursor: the game hand on the selected slot (V, `DrawSaveSlot`). Prompt bar: "(A) Save/Load  (X) Delete  (B) Back".

Reach notes: the shot ended with a saved file in the fixture's temp save; I did not touch build/fixtures (check the fixture hash if in doubt). The slot-detail layout with data is only half visible under the dialog in `save-confirm.png`.

---

### 16. Dialogs

#### 16a. Field message window (`message-window.png`, from div902; also `field.png`)

| # | Element | Why it reads as touch | Treatment | Pad today | Feasibility / where drawn | Decomp questions |
|---|---|---|---|---|---|---|
| D1 | Down-pointing triangle bottom right of the window (advance cue, icon 0x95 at literal x 544 in the 4:3 box) | Generic JRPG cue, not touch | GLYPH: replace with the A glyph (animated bounce) so the player sees which button | any key in 0x1f03fe (V) | S. `DrawMessageWindow` 0x3c5804 / `MoveMessage` 0x3c4c3c; cue is drawn with icon 0x95 (V, WIDESCREEN) | Q54: is the arrow an image id drawn in `MoveMessage`'s wait state or part of the window frame, and does the same icon appear in the save box and DialogDraw? |
| D2 | Name tag "Moogle" on a small window above the box | Not touch | KEEP | | `DrawMessageName` 0x3c52ac | none |
| D3 | 480-wide message window | Classic | KEEP | | | none |

#### 16b. YES_NO and DIVERGE lists (`MoveMessageSelect` 0x3c5834; shots `yesno.png`, `diverge.png`)

| # | Element | Why it reads as touch | Treatment | Pad today | Feasibility / where drawn | Decomp questions |
|---|---|---|---|---|---|---|
| D4 | List at the right above the window: framed rows (~115x45), "Yes / No" or "Weapons / Armor / Sundries / Leave", the hand drawn on the first row, a thin white focus box (host) around it | Rows are tap targets; there is no cancel key in the function | RESTYLE: one small window with plain text rows and the game hand; the host white outline is redundant once the hand is the cursor, so drop it in controller mode | padui frame, A taps (V, select-first mode 2); B/Start = 0x400000 does nothing (V, no read) | S/M. `DrawMessageSelect` 0x3c58b0, list `JobsMenuListControl` from `StartMessageSelect` 0x3c490c | Q55: can the YES_NO list draw rows without the per-row frame art (list class draw or `DrawMessageSelect`)? Q56: could B select the script's last option (No / Leave), as a cancel convention, by injecting the tap of the last row (the game never reads a key here)? |
| D5 | The 8-9 row "frame" fill of an under-filled list | Not touch | KEEP | | | none |

Cursor: the game hand on the first row. Prompt bar: "(A) Select  (B) No/Leave" (only if Q56 is a yes).

#### 16c. Generic two-button dialogs (`DialogDraw` 0x3dc084, window (196,106,248,172); title screen Resume/Load, discard, quick save, suspend)
Covered by part 1 T5 (title). Same treatment: RESTYLE to a text pair with the hand; today B = No, A on the padui frame (default No). Not re-shot (no scripted open in the fixtures I checked).

---

### 17. Name entry (menu mode 0xf, `NameInputFunc` 0x401c50; shot `nameentry.png` via `--field-mode 1250:0x30003`; the real game opens it from the NAME_INPUT script op 0x6c)

**Since 12-24 (owner):** the controller look has its own page for this scene in both versions, `src/host/namepage.c`: hero, name, the game's description and all letters at once.
The text and its rules are still `textbox.c`'s; the touch look and the box for run codes are unchanged. Test: `tools/smoke/naming.sh`. The table below is the state before.

| # | Element | Why it reads as touch | Treatment | Pad today | Feasibility / where drawn | Decomp questions |
|---|---|---|---|---|---|---|
| N1 | "Reset to default" large pill (left) and "Accept" pill (right) | Large framed buttons | RESTYLE as text options with the hand, GLYPH "(X) Reset  (Start) Accept"; the on-screen keyboard (host textbox) already maps X delete, Start OK | padui frame stops (ids 0x162 reset, 0x163 accept) and the name field stop; A on the field opens the host keyboard (V NOTES) | M. `DrawNameInput` (mode 0xf), widgets ids 0x162/0x163 | Q57: is the frame art for 0x162/0x163 drawn by `DrawWidget` (table entries) and is a text-only draw OK? |
| N2 | Name field: white underline at (444,56) 136x28, character portrait, "Use up to six characters." | The field is a tap target that opens the Java text box (`createEditText`) | GLYPH: show a caret, hint "(A) Edit"; open the host keyboard automatically on entry | field is a focus stop; A opens the keyboard (V) | S for the hint; M for auto open (needs a tap or a call into the same function) | Q58: what does a tap on the field call exactly (`createEditText` args) and can the host open it directly on entry? |
| N3 | Host keyboard (10x3 grid, three pages) | Already the host's own pad keyboard | KEEP (restyle to match); prompt bar "(A) Type  (X) Delete  (L/R) Page  (Start) OK  (B) Cancel" | all pad (V NOTES) | n/a | none |
| N4 | Title "Enter a name." strip | Not touch | KEEP | | | none |

Cursor: hand on Reset/Accept or the field. Not reachable in a plain fixture except by the `--field-mode 0x30003` trick above (it shows the screen, with a blank name).

---

### 18. Formation (Row in the main menu, mode 7; `FormationFunc` 0x400c74; shot `formation.png`)

| # | Element | Why it reads as touch | Treatment | Pad today | Feasibility / where drawn | Decomp questions |
|---|---|---|---|---|---|---|
| FM1 | Party panel (three framed member rows plus two empty rows) | Rows tapped to pick and swap | RESTYLE: hand on the row, plain rows; A picks, A again swaps | up/down moves slot (V), left/right sets front/back row (V); **pick and swap is touch only** (no 0x100020 read): padui taps the item centre (V, array `+0xb0` items) | M. `JobsMenuMemberInfoItem::Draw` 0x3ae7fc writes the cursor `+0xb9` (V) | Q59: does a write of the widget result 1 (`+0x48/+0x4c`) from a host key work equivalent to a tap (so A needs no tap injection)? |
| FM2 | Help text window (yellow) "Tap a different location: changes location. Tap the same location: changes rows." | Literal touch instructions | HIDE or REWRITE to pad words ("A: pick, A again: swap; left/right: front/back row") | n/a | S for a rewrite, text via the system message table | Q60: which message id and which function draws it (`DrawFormation` or a layout text) and can the string be swapped in controller mode? |
| FM3 | Right-hand button grid (dimmed during the Row mode) | Same as M1 (dimmed) | HIDE while in formation (leave Back) | n/a | S. Part of the menu background grid | none |
| FM4 | Back | as M4 | GLYPH "(B) Back" | B | S | none |

Cursor: the cursor flag shown only in state 1 (after a pick, V); in state 0 nothing is drawn, so controller mode needs a cursor in state 0 too (M). Prompt bar: "(A) Pick / Swap  (<>) Front/Back  (B) Back".

---

### 19. Card mini-game (SetTriggerKeyPush, scenario 7 map 350 via `tools/enhance/cards.sh`; shot `cards.png`)

| # | Element | Why it reads as touch | Treatment | Pad today | Feasibility / where drawn | Decomp questions |
|---|---|---|---|---|---|---|
| CD1 | 4x4 card grid, each card tapped to flip; the game hand drawn next to the card | The interaction is tap; the hand is a pointer | KEEP the cards; GLYPH "(A) Flip" and d-pad to move the hand between cards | A = interact on the field maps (V NOTES: the minigame accepts SetTriggerKeyPush taps); pad d-pad moves? (inferred: padui treats it as field with walking) | M. Hand moves by tap; no key path found yet | Q61: is the card game driven by field events (events 2-17 = cards) so A+facing flips them, or by touch only (`SetTriggerKeyPush`)? Q62: what draws the pointer hand and does a d-pad move it? |
| CD2 | "Misses remaining: 4" text top left | Not touch | KEEP | | | none |

Prompt bar: "(D-pad) Move  (A) Flip  (B) Leave" (leave behaviour not checked). Shot is the pre-flip state.

---

## 9. Decomp questions for B (Q1-Q62)


1. Which system-message string or literal is "TOUCH TO START" and where is it drawn (TitleSceneDraw 0x3db8f4)?
2. Does `DrawCursor` 0x3e18d0 get drawn for a title `JobsMenuButton`'s selected state, and which field holds the selected state?
3. What does the title cloud button / state 2000 popup do on this build, and can 2000 be reached any other way?
4. Which texture/image id is the cloud tile (572,4, 64x64)?
5. Where is the frame art of the two-button dialogs drawn (type/texture of the dialog `JobsMenuButton`s, `DialogDraw` 0x3dc084)?
6. Is the field Menu button drawn by `MenuWidget::Draw` of widget `FieldClass+0xfbd8` (skippable per item), what are result ids 2/3, is button 2 conditional?
7. When is field button 2 (x 540) visible and what does it open?
8. Is the slide-pad graphic drawn only while a finger is down, and can its draw be skipped without breaking `Update`/`CalcDir`?
9. Which fields hold world-map zoom/pan (`+0xc58/c5c/c60/c64`) and do pad writes survive `ExecWorldMap`'s clamps?
10. Which field marks the selected Town/Dungeon tab, and what result ids do the tabs return?
11. Why are the world-map place names blank (name id 0): fixture-only or a port issue?
12. Where is the `JobsMenuScrollBar` / list scrollbar frame, bar and up/down cap art drawn (texture, rects)?
13. Is the Back return-arrow a separate icon from the pill frame (so frame and arrow can be drawn independently)?
14. Which layout.dat records give the ten main-menu button frames and labels, and does anything but the cursor depend on the 2x5 geometry?
15. Are the party rows `DrawMemberInfo` 0x3ef3f0 layout records, and do the empty rows have their own records?
16. What does "Change" (0x187) do on the main menu (`+0x5f0` member display) and what else reads it?
17. Where is the Item Use/Discard mode stored and how is the dimmed hand on the Use button chosen?
18. Where is the per-row bar art (item, spell, ability, equipment, help rows) drawn: layout records or `DrawWindowFrame` styles, which texture rects?
19. Do Job states 0/1/2 read the L/R member keys (0x82/0x208), or only left/right?
20. Does `DrawPlayerIconList` 0x40fcc0 also draw the blank strip slots, and can the strip be drawn without frames?
21. Which layout records draw the Job state-0 right panel (Change jobs / Max JLV up) and why does it overlap the grid at 16:9?
22. Are the Job grid cell frames layout records or per-cell frame draws?
23. What does 0x200000 (X) do in Job state 2?
24. What does 0x200000 do in AbilityFunc, EquipFunc and ItemFunc; is it the Row button (0x18a)?
25. Which Equip states act on 0x200000 and does it hit Optimize (0xa8) or Remove all (0xa9)? Is there a pad path to the other?
26. Where is the config slider gradient and thumb art drawn (`JobsMenuHolizontalBar` draw, textures)?
27. Where is the Config "Control: Default/Slide/Fix" row built, and can it be dropped from the layout when a pad is the input?
28. Which result id do the Config page tabs (ids 0x18d..0x18f) return, and can L/R inject the same (page switch without touch)?
29. Does `HelpFuncPage` scroll with up/down (bar position) or only turn pages?


30. Can the battle command pane be opened by writing its slide state (`+0xa8`) when a character becomes ready, and does tap capture or the animation break?
31. Is the pane handle art a child item (array `+0xb0` index 0) drawn by the list or by `BattleMenuDraw` 0x388740?
32. Which fields hold the battle command list selection (`+0xf8`) and is the highlight drawn by the row or the list (so a hand can replace it)?
33. Does `BattleMenuExec` 0x3861d8 handle a "previous waiting character" key as well as 0x82, and what do the pill's triangle buttons return?
34. What flags do AUTO and ESCAPE set in `BattleMain` 0x384164 (single press or a held gauge)?
35. Can AUTO / ESCAPE be invoked by writing the same flags from a host key, and in which states (boss battles)?
36. Is AUTO a persistent toggle and where is its on/off state drawn?
37. Is the bottom-right block (AUTO / PAUSE / ESCAPE and the panel behind them) a separate window draw that can be skipped alone and its rect reused for a prompt bar?
38. Which function draws the party window and the ATB bars and where is the "ready" colour decided?
39. When more than one target group exists (enemy / ally / all), does the target list change shape and is "all" a row?
40. Is the Back pill in target select created in `StartBattleMenu` or `SelectTargetExec`?
41. Which function and layout id draws the "hand <-> hand" swipe pill in target select, and is it drawn in other states?
42. Which function draws the round gem icon in the skill list, and are rows for empty slots drawn?
43. What does the "Equipment" header row in the battle item list do, and is there a state key to flip it?
44. Is there a visible "tap to continue" cue during `SetWaitKeyPress` and which string or icon?
45. Does `BattleResult` 0x384a8c have a skip-all key and draw a tap cue?
46. Can a won battle be scripted in a fixture to shoot the result screen?
47. Are the shop Buy/Sell tab frames layout records or a `DrawWindow`, and is the greyed state drawn by the same function?
48. Do the shop buy and sell lists share a row-draw helper and per-row layout rects?
49. Which widget table ids are the shop's + / - / Accept, and which state flag selects the quantity page?
50. Are the save row height and info fields layout records so a compact row can be substituted?
51. Does the save list scroll by `+0x4e0f0` alone (so more rows per page is a draw-only change)?
52. What drives the save Delete button (widget id) and is there any key path for it?
53. Does save mode 10's Yes/No draw through `DialogDraw`'s button widgets or separately?
54. Is the "more" arrow an image id drawn in `MoveMessage`'s wait state, and is it shared by the save box and DialogDraw?
55. Can the YES_NO / DIVERGE list draw rows without the per-row frame art?
56. Could B select the script's last option (No / Leave) by injecting the last row's tap?
57. Is the name entry button frame art drawn by `DrawWidget` table entries (ids 0x162/0x163) and is a text-only draw acceptable?
58. What exactly does a tap on the name field call (`createEditText` args) and can the host open it on entry?
59. Does a write of the widget result 1 (`+0x48/+0x4c`) from a host key equal a tap in `FormationFunc`?
60. Which message id and function draws the formation's "Tap a different location..." text?
61. Is the card game driven by field events (A + facing) or by touch only?
62. What draws the card game's pointer hand and does a d-pad move it?


## 10. Shot reproduction

Notes on reproduction: the headless scene runs need no `timeout` here (not installed on this Mac); menu taps used 1280x720 pixels directly: Menu button 1140,48; main-menu cells (910 or 1153, 54/157/260/363/466); first member row 400,60.

Reproduction (1280x720; taps are pixels): battle `town500 --battle 1500:1 --tap 1700:1241:619 (handle) --tap 1790:1143:143 (Attack) --tap 1850:400:200 (target)`; skill list tap (1143,223); item list (1143,304); shop `armorer503 --key 1400:a:3 --key 1500:a:3`; save `town500 --field-mode 1250:0x30005`; name `--field-mode 1250:0x30003`; formation `--tap 1400:1140:48 --tap 1500:910:363`; DIVERGE/messages `div902 --key 1200:a:3 --key 1500:a:3`; yes/no `tools/enhance/yn.sh`; cards `tools/enhance/cards.sh`.

## 11. Full menu walk-through (2026-12-08 evening, worker M; owner: "still many screens that are touch UI")

Method: headless 1280x720, `controller_ui=on widescreen=16:9` (4:3 spot checks with widescreen off), every screen driven by **pad keys only**
(scene.sh `--key`; no tap was needed anywhere), gen 1ed8b1c9. About 155 shots in build/controller-ui/walk/shots/ (gitignored), contact sheets
build/controller-ui/walk/sheets/1..4 (4 = screens that need nothing). Name entry keyboard needs `FFD_TEXTBOX=1` on the headless host.

| id | screen | touch leftovers | proposed controller treatment | size |
|---|---|---|---|---|
| W1 | Member pick (Job / Ability / Magic / Equip / Status / Row) | "Change" pill bottom left, cut off by the screen edge and under the bar; right column of framed name buttons repeats the party rows (+ empty framed slots), a 2nd hand | hide the pill, X = Change (as in the main menu) with a bar label; hide or unframe the name column, one hand on the party rows | M |
| W2 **DONE (A)** | Two-button dialogs (DialogDraw 0x3dc084: Quick Save warning, Discard, Return to title, Resume) | big rounded Yes / No pills | frameless Yes / No, hand + lit selection (the 6b YES_NO look) | S-M |
| W3 **FIXED** | Config 3 action rows (Help, Return to title) | first A only selects the row (description updates), the second A acts: tap-select-then-confirm | A selects and acts in one press | S | Leftover: the description line follows the game's tap-select and lags one row while moving (left as is, orchestrator OK).
| W4 **FIXED** | Config 3 cursor | Down past "Return to title" parks the hand on an invisible row under the window | clamp / skip the hidden row | S |
| W5 **DONE (C)** | Config option rows (BGM Mode, Minimap, Battle mode, Cursor location, Battle speed / messages 1..6) | touch button pairs and button strips; hand parked left of the strip | frameless values, chosen value lit, others dim, hand on the row label, left / right changes (meters stay) | M |
| W6 **DONE (C)** | Config bar | LB / RB / d-pad glyphs without labels | labels "Page" and "Change" | S |
| W7 **DONE (B)** | Header strip on Job / Ability / Magic / Equip / Status | member portrait tabs (tap tabs) top right, edge arrows (tap arrows); LB / RB already switches member (arrow lights) but is not in the bar | tabs unframed with LB / RB glyphs at their ends (or a "LB name RB" switcher), arrows hidden, bar "LB/RB Member" | M |
| W8 **DONE (B)** | Magic type pick | two hands (dimmed spell grid + type list) | hide the inactive list's hand | S |
| W9 **DONE (B)** | Field target pick (Magic, Item Use) | big framed "All" pane (tap for all targets); framed member rows | pad key for All with a bar label (key per B), frameless rows like 6e | M |
| W10 | Item Organize | hand hidden while "Organized ..." shows | none needed (transient) | - |
| W11 **DONE (C)** | Row (formation) | empty dark box under the greyed command list after the first pick | hide the box | S |
| W12 **DONE (C)** | Status, Abilities page | many empty framed command cells | frameless rows | S |
| W13 **DONE (A)** | Job popup (Change jobs / Max JLV up) | framed button rows | frameless rows (6b look); job grid keeps its cells | S |
| W14 **DONE (B)** | B from Job / Ability / Magic / Equip / Status | lands on the main menu, skipping the member pick | only if not the game's own behaviour (Q-w1) | S? |
| W15 **DONE (A)** | Title menu | focused entry drawn as a framed button | frameless + hand (main-menu look) | S |
| W16 **DONE (C + owner layout B)** | Name entry screen | "Reset to default" / "Accept" pills; the hand covers the name text; keyboard hint line is text, not glyphs | frameless rows + hand beside the name; glyph hint line | S-M |
| W17 **DONE (D)** | Battle item list | "Equipment" header looks like a tap-only tab (equipment change in battle?) | pad key + label if it is a tab (Q-w2) — header was already Up + A from the left column; now one full-width row (Up from either column, one A opens the equipment change), no bar in battle (owner) | M? |
| W18 **DONE (D)** | Shops | dim 2nd hand on the Buy / Sell header; quantity page has no cursor or arrows at "X n" (A buys at once: game behaviour) | hide the header hand; up / down arrows beside the quantity | S |
| W19 **DONE (D)** | World-map viewer | Town / Dungeon tabs (tap look), 2 hands (map + list), bar Y / X / R glyphs unlabelled | label Zoom in / Zoom out / Pan; LB / RB tabs; one hand | S-M |
| W20 | Message windows with a list (inn, YES_NO, DIVERGE, Moogle) | prompt bar covers the window's bottom edge | bar-strip proposal (on hold) or a smaller bar there | S |
| W21 | Battle results | no continue marker (A continues) | optional blinking marker | S |
| W22 | Battle name tab | outline arrows beside the name (member switch) | owner decision stands (LB / RB unlabelled); optional LB / RB glyphs | S |
| W23 | Small indoor maps, card board (16:9) | drawn left of centre, black on the right | not touch UI: widescreen check vs the original (for A) | ? |

Already controller-friendly (no change): field (no touch buttons, minimap only), main menu, Item list + LB / RB tag, Help list / pages /
Controls pill, Save list + "Save complete", Equip bar (X Row, Y Optimize, Start Remove all), shops by pad (LB / RB Buy / Sell, quantity,
B back), inn / YES_NO / DIVERGE / Moogle lists, card game (d-pad + A), battle band / target / skill / item lists / Auto badge, 4:3 layouts.
Not reached: overwrite confirm (fixtures have empty slots), level-up screen, shop X Details / Start Equipment panels, Moogle Armor /
Sundries / Magic sub-lists, L+R escape (this party has Flee as a command).

Questions for B (screen, coordinates at 1280x720):
- Q-w1: Job / Ability / Magic / Equip / Status: where does the game's own Back return (main menu or member pick)?
- Q-w2: battle item list header "Equipment" (~(592,148)): widget, what a tap does, any key that reaches it.
- Q-w3: answered at runtime (MenuWidget+0x10 current item; NOTES "Walk fixes W3 / W4").
- Q-w4: answered at runtime (the hidden page tab 0x18f).
- Q-w5: member pick "Change" pill (~(156,674)) and the framed name column (x ~1016..1276): widget ids and drawer; field target "All" pane
  (~(172,390)): widget id and whether a key toggles all-target.
- Q-w6: header portrait tabs (~(876..1076, 22)) and edge arrows (~(60 / 1216, 126), Equip): widget ids / tap zones.
- Q-w7: world-map viewer Town / Dungeon tabs (~(926 / 1162, 40)): widget and key.

## 12. UI rework: done / left (2026-12-08 night, worker M; for the owner's next pick)

Sheets (sent as files, gitignored copies in build/controller-ui/owner/rework/): `1-DONE.png` (15 screens, touch | controller, same keys),
`2-LEFT-UI.png`, `3-LEFT-GRAPHICS.png`. Size: S = hours, M = a day, L = several days / new art.

**1. Done** (controller_ui=on / auto; off stays pixel-identical; every gen step RP5 9/9 identical; details: section 0, section 11, NOTES):
title (frameless rows, hand, cloud + TOUCH TO START hidden), help (+ Controls page), field (Menu button / slide pad hidden), main menu
(one command window), item (LB RB tag), equip (X / Y / Start, LB RB members), config (meters, LB RB pages), battle (drawer hidden, Auto
badge, LB+RB escape, docked band, 5 rows), battle lists (frameless, focus bar, Equipment row), YES_NO / DIVERGE, shops (X / Start, LB RB),
save (compact 6 rows), name entry (layout B, kana keyboard), world-map viewer (one hand, LB RB tabs, zoom / scroll), formation, card game
d-pad. All six languages checked on every restyled screen.

**2. Left, UI**
- Reached now (build/fixtures/save-filled = 2 filled slots, lvl500 = level-up on the next win; `--btl-win`, `--fpoke` boss flag):
  - Save overwrite confirm: framed Yes / No touch pills with icons (frameless everywhere else) and the left party window's HP / MP column
    is cut off at 16:9 (bug). S.
  - Shop Start -> Equipment member pick: the framed name column + "Equipment" pill (the W1 / Q-w5(b) fix is not applied on this path). S.
  - Shop X Details panel, Moogle Armor / Sundries / Spells, level-up / EXP screens, LB+RB escape (and "Cannot run!"): OK as they are.
- Consistency pass (one hand, spacing, labels): one hand on every screen reached; leftovers = the two items above, W20-W22 (not picked).
- Owner rule "windows must not stretch with width, at most grow proportionally": menus and field windows already do that (16:9 = the 4:3
  layout grown with the height plus ~7% width; wider screens stop at 16:9, content centred, edge items at the edges). The one exception is the
  battle skill / item lists + description window: full width at every aspect (21:9 too), kept by owner decision 12-08 ("lists stay
  full-screen"). Option: cap them at the 16:9 width (S) — owner's call.

**3. Left, graphics (not started)**
- Sharper text: already done by the game: fonts are drawn at output resolution (4K crop crisp). Nothing to do.
- Window frames / skin: lines and gradients are primitives (crisp at 4K). Bitmap UI art left: item icons, the hand, glyph pills. Hi-res
  versions need new art (L, owner) or the upscaler below on UI textures (M).
- Sprite / tile upscaling: today filter original / sharp / nearest, supersample 2, post crt / sharp. New option: pixel-art upscaler
  (xBRZ / ScaleFX) applied per texture at load (mockup: Scale2x x2). M-L, no B questions.
- Field tile seams (found now): at 4K each map tile is smoothed on its own and the edges do not match (visible grid on paths). S-M: draw
  the map layer to a native-resolution target, then scale. Q for B: where FieldClass::DrawMapField batches tiles and with which UVs.
- Battle background at ultrawide: mirrored copies beside the picture show a seam and repeated features. Options: dim the extension (S),
  blur + dim (S-M), stretch the edge pixels or art bars (S). Mockups dim / blur+dim are applied to the whole frame; the real version would
  treat only the background layer.

**12-08 night (owner): menu on Y.** On the field / world map the gamepad's Y (north face) or Start opens the menu, gamepad B no longer
does (keyboard Esc / X unchanged); Y also closes the main menu from its top level. Controller UI on and off. Help > Controls: Y = Menu / AUTO.

**12-09 (owner): Left / Right in battle target select = the side switch (enemies <-> allies), like the console FFs.** Before: the target
lists are one column (rows + "All"), so Left / Right only did a spatial jump to the nearest other stop; with the member name tab now 32 high
(TAB_H) the old `nav_skip` test (h <= 26) no longer skipped it and Left parked the hand on the tab, where nothing happens (fixed: h <= 32).
The game's side pill (JobsMenuButton id -5 while the ally list shows, -3 while the enemy list shows; touch mode draws it as the "hand <-> hand"
pill at the bottom left, controller mode hides it) is now tapped by the pad: **Left = to the enemies** (they stand on the left), **Right = to the
allies**, only while the matching pill is up, i.e. only where the game itself offers the switch (a spell / item that can hit both sides);
no new targeting rules. A list with more than one column would keep Left / Right for its own columns (none exists in target select today).
The host draws a small d-pad Left / Right plate left of the all pill (X plate) while the side pill is up (`padui_side_badge`, promptbar.c);
battle has no prompt bar, so it follows the X plate. X is unchanged (single <-> all). Code: `target_side` / `side_pill` / `tap_pill` in padui.c.
Checked headless (town500 battle, White Magic Cure): ally list, Right = no-op, Left = Goblin list, X = All, X = single, Right = allies, and
Left + A casts Cure on a Goblin; oncheck 13 of 13 IDENT, autocheck 6 of 6, controller_ui=off target shot IDENT vs HEAD.

**12-09 (owner): back attacks mirror the keys.** The side switch follows the screen side: in a mirrored battle (BattleClass `+0x7de8` bit 2) the enemies stand on the right, so **Right = enemies** (pill -5, shown on the ally list) and **Left = allies** (pill -3, shown on the enemy list); normal battles are unchanged (Left = enemies). The d-pad plate has no direction, so it only moves with the pill (right of the all pill in a back attack). Checked headless (`--force-back`, Cure: Right, Left, Right, X, X, Left, A casts on an ally) and on the RP5 cov app (normal and back attack Left / Right); corrected: -5 shows on the ally list, -3 on the enemy list.

## Title prompt "PRESS (A) TO START" (owner via ORCH, 12-10)
In the controller look the title's blinking "TOUCH TO START" (message 38, `TitleSceneDraw` drawString 1.2.0 0x3dbd20 / 1.1.3 0xbe572) reads
"PRESS (A) TO START", centred where the original was (320, 332), in the game's own font, size and colour: `title_prompt` in
src/runtime/ctrlui_hooks.c draws "PRESS" and "TO START" with the game's `GameClass::drawString` (1.2.0 0x3ad634, 1.1.3 0x9ecd4; both (gc, str,
x, y), top-left) and leaves a gap for the confirm glyph of the shown pad style (xbox A, PlayStation cross, Nintendo B, keyboard Enter),
which the host draws over the frame (padui_title_glyph -> promptbar.c), so it blinks with the text. The strings sit below sp during the
nested calls (guest memory on both engines). The old A plate at the bottom right of the title (and of the title menu) is gone. The touch
look (controller_ui=off, or auto after a touch) keeps the original line; before 12-10 the hook hid it in auto's touch look too. French
(the original reads "Touchez l'écran", sentence case) gets "Appuyez sur (A)", the glyph ending the line (owner via ORCH 12-10, detected by
the original string); every other language gets the English line, as the game's own line is English there too. B and X do not start the
game, so the text names the confirm button only.

