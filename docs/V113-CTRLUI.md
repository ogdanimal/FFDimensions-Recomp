# 1.1.3 controller UI: port plan (Worker M, 2026-12-09, no code yet)

Inputs read: `src/runtime/padui.c`, `ctrlui_hooks.c`, `ctrlui.c`, `keys.c`, `docs/CONTROLLER-UI.md` (0, 11, 12), `docs/decomp/GAMEPAD.md`, `tools/recomp/ffdrecomp.py`
(CTRLUI_HOOKS 11 entries, CTRLUI_PRE 105, HOST_OBSERVE 1), `docs/V113-PROTO.md` / `V113-WIDESCREEN.md` / `V113-ENHANCE.md`, `docs/decomp/v113-hookmap.tsv`,
`V113-OFFSETS.md`, `V113-OPEN-ROWS-B47.md`. Not read in detail (time): `promptbar.c`, `controls_page.c`, `textbox.c`, the bodies of most `rt_ctrlui_pre` cases
(rows marked "body not re-read" take their purpose from the TSV note / generator comment). `?` = unknown or unverified; nothing here was run.

Address rule: every 1.1.3 address below is the `v113` column of `v113-hookmap.tsv` (Thumb bit cleared, function names matched BY NAME, not by number),
or from B45/B47/V113-WIDESCREEN where marked. There is no 1.1.3 function list file (`analysis/functions.tsv` is 1.2.0 only), so name checks are against the TSV.
Shapes (V113-PROTO): **O** observe (cheap, may be hot), **D** decide (one halt + single step; per-frame OK, per-draw costly), **R** replace (set r0, PC = LR).
Calling convention: soft-float; `this` = r0; args > 4 on the stack (`g32_arg`); `vector2` returns by hidden pointer.

## 0. How input reaches the game (the first thing to port)

| | 1.2.0 | 1.1.3 |
|---|---|---|
| Key words | App `+0x24` held, `+0x28` trigger (Java back key writes 0x400000), `+0x2c` held-in, `+0x30` trigger-in; `GameClass::SetKeyData` (inlined in `run`) merges them once per 30 Hz tick into GameClass `+0x17544/48/4c` (held / trigger / repeat) and clears the four. padui `write_bits` ORs pulses into `+0x2c/+0x30` | B47 row 20: App `+0x18` held, `+0x1c` trigger, `+0x20` held-in, `+0x24` trigger-in (V). `SetKeyData` is a real function in 1.1.3, address `?` (not in TSV). GameClass-side merged words `?` |
| Tick | Java `getKeyEvent` called once per tick (`padui_tick`) | `jni32.c` answers `getKeyEvent` with 0; whether 1.1.3 calls it per tick is `?`. Fallback tick = an observe hook on `SetKeyData` (address `?`) or on `MainScene::Run`-equivalent |
| Back key | `assignBackButton`/`getKeyEvent` bit 1 -> App `+0x28 = 0x400000` | same Java names exist (stubbed to 0). Plan: do not use Java; write 0x400000 into the trigger word, as padui does for B |
| Field walking | `CalcDir` 0x419010 / `CalcSubDir` 0x4199bc overridden from `keys.c` (HOST_OVERRIDES) | `JobsMenuSlidePad::CalcDir` **0xedc2d**, `CalcSubDir` **0xee4cd** (TSV V). Shape R (return direction + magnitude through `float*` arg r1; direction bits 1 up 2 down 4 left 8 right, sub-sector 10/9/5/6: same code? `?` verify by observe) |
| Pointer | `padui_touch` = host `game_touch` | `proto_touch(action, x, y)` (surface px) exists; `to_surface` virtual 640x384 -> px needs the 1.1.3 canvas (gl1 canvas, W = 384 x aspect from enhance113) |
| Window host keys | `main_sdl.c`: `button_of_scancode`/`button_of_pad` -> `padui_button(src, PB_*, down)`, sticks -> `padui_stick`/`stick2` | `main_win.c` has only F1/F11/F12/Tab/Esc (= quit, `main_win.c:135`; Esc closes the settings menu while it is open) and mouse = touch. `winopts_button_of_scancode` is already shared (settings menu buttons) |
| Title | 1.2.0 title cloud + press area | 1.1.3 `TitleScene` 0xbd881 has no tap test beyond `GetTouchInfo()+4` presses (B47 rows 1-3 ABSENT) |

## 1. Hook inventory (1.2.0 controller UI -> 1.1.3)

Offsets column: V = verified in V113-OFFSETS/B47 (both static and/or runtime), I = inferred, `?` = unknown. "Feat" = controller-UI feature that needs it.
Grouped by function; the site count is the number of TSV rows in the group (about 160 sites, 83 groups). IDs are for the B list in section 5.

### 1.1 Input / identification (padui core)

| # | 1.2.0 addr / name | does (1.2.0) | 1.1.3 addr | shape | offsets needed | Feat |
|---|---|---|---|---|---|---|
| H1 | 0x4134a4 `MenuWidget::Update` (HOST_OBSERVE) | records x0 = widget, x30 = caller LR, per tick, to find which screen drives which widgets | **0xe90ed** (V) | O (LR = r14, widget r0) | MenuWidget list head +0x10 (node next +0, item +8), pressed +0xc, result +0x24/+0x28/+0x2c (V) | focus frame on every touch-only screen |
| H2 | caller table (20 functions, `k_callers[]`: BattleMain, StartBattleMenuSkill, SelectTargetExec, BattleMenuMain/Skill/Item/EquipChange, MoveMainProcess, MoveConnectCertify, MoveMessageSelect, DialogExec, SaveSceneExec, TitleScene, MenuFunc, ItemFunc, MagicFunc, ConfigFunc, ExecWorldMap, PurchaseScene::Exec, PasswordScene::Exec) | LR range -> screen class (keypad / focus frame / aux) | starts: BattleMain 0x7ee81, StartBattleMenuSkill 0x8a471, SelectTargetExec 0x8b439, BattleMenuMain 0x8bf91, Skill 0x8c8d1, Item 0x8ce2d, EquipChange 0x8d395, MoveMainProcess 0xa3731, MoveConnectCertify 0xac505, MoveMessageSelect 0xaee79, DialogExec 0xbcbf9, SaveSceneExec 0xbcce5, TitleScene 0xbd881, MenuFunc 0xd46cd, ItemFunc 0xd7b21, MagicFunc 0xd8bc9, ConfigFunc 0xdaa51, NameInputFunc 0xdb32d, ExecWorldMap 0xdb545 (all V, TSV). PurchaseScene::Exec 0xea941, PasswordScene::Exec 0xec451 (dead code in 1.2.0) | data | function **sizes** `?` (needs 1.1.3 function list); Thumb: LR has bit 0 set, mask it | all focus-frame screens |
| H3 | SetKeyData / getKeyEvent tick | pulse write + tick count | `?` (see section 0) | D or O | App `+0x18..+0x24` V | all pad input |
| H4 | 0x419010 / 0x4199bc `CalcDir` / `CalcSubDir` | pad walking | **0xedc2d / 0xee4cd** (V) | R | slide pad finger `+0x5c`, centre `+0x9c` (V) | phase (a) |
| H5 | `MtxTouchPanel::SetTouchRect` 0x37f984 | battle tap rect shift (rt_battle_tap_y), enhance | **0x7be7f** (V; widescreen already hooks it, shape C) | D | none | battle |
| H6 | `GameClass::MainDraw` +0xf8 after `DialogDraw` (0x3d8c70) | end-of-frame: draw the game's hand at the focused item (`padui_hand_draw`), then host overlay | **0xbc0b6** (V) | D (after-call) | none | hand cursor (all) |
| H7 | `MenuWidget::Draw` 0x4138e4 (CTRLUI_HOOKS) | skip the battle drawer widget (BattleClass +0x6e38) | **0xe93af** (V) | D (per-draw) | BattleClass drawer widget `+0x640c` (V); GC+0x40518 = BattleClass base | battle (b) |
| H8 | `JobsMenuButton::Draw` 0x3ac178 (CTRLUI_HOOKS) | hide field Menu/Save buttons, Back pills, battle Back / group pill (`btl_hidden_pill`: rect y 8 w 136 h 40; pill icon 0xa3 at item+0xa8, y 233) | **0x9db19** (V) | D (per-draw) | MenuItem x,y,w,h `+0x1c..0x28`, visible `+9`, JobsMenuButton type `+0x94` (V); icon id `+0xa8` -> `?`; BattleClass flag `+0x7c4c` -> `?`; FieldClass menu/save buttons `+0xd880/+0xd884` (V) | a, b, c |
| H9 | `JobsMenuSlidePad::Draw` 0x419458 | slide pad not drawn | **0xee079** (V) | D | FieldClass slide pad `+0xd87c` (V) | a |
| H10 | `JobsMenuMemberInfoItem::Draw` 0x3ae7fc (+0xb8 border 0x3ae8b4, +0x1f4 cursor 0x3ae9f0) | member-pick hand follows pad member (+0x38) | **0x9fca9**; border call **0x9fd46** (V); cursor **0x9fe6a** (V) | D / C | member `+0x38` -> `?`; flags `+0xb8/+0xb9` -> `?` | c |

### 1.2 Battle (phase b)

| # | 1.2.0 | does | 1.1.3 | shape | offsets | Feat |
|---|---|---|---|---|---|---|
| B1 | `BattleClass::BattleDraw` +0x34 / +0x38 (0x385278 / 0x38527c) | bg translate up by `band_up()` (idle while no prompt bar in battle: `k_battle_bar = 0`) | **0x7fb1a / 0x7fb1e** (V). NOTE widescreen already hooks the single `DrawImageEx` at 0x80fcc | C | none | band |
| B2 | BattleDraw +0x318 (0x38555c) | after `DrawEnemyParamWindowTargetMode` call | **0x7fd3e** (V) | C | | band |
| B3 | `MtxSpriteManager::Draw` 0x37ba38, `MtxParticleManager::Draw` 0x3776b8, `StatusDispDraw` 0x386f3c, `DrawBtlIconAnime` 0x3f3a04, `DrawTargetCursor` 0x397850 | draw through translate up (gl1 matrix push/translate/pop) | **0x79a61, 0x76ee5, 0x8103d, 0xcf105, 0x8ee4d** (V) | D (per-frame/per-draw) | gfx pointer GC `+0x172f8` -> **GC+0x164dc** (likely, OFFSETS) | band; inactive while `k_battle_bar=0` so may be skipped initially |
| B4 | `DrawPlayerParamWindow` 0x387f48 (+0xb4 0x387ffc, +0x17c 0x3880c4, +0x420 0x388368, +0x59c/+0x5d8/+0x674/+0x6cc four FillRect, +0x700 epilogue 0x388648) | docked party window: DrawWindow/BorderWindow rects, rows width, icons, FillRects | **0x81fc1**; +0xb4 **0x8203e**; +0x17c **0x820f2**; +0x420 **0x8234a**; FillRects **0x824c6 / 0x824f8 / 0x82578 / 0x825c8**; epilogue **0x82606** (all V) | D / C (call-site args) | x4 = row width (arg slot differs: stack args in 1.1.3, 1.2.0 x4); `g_ActivePartyCount` **GC+0x28c0e0** (V) | b |
| B5 | `DrawPlayerParamWindowTargetMode` 0x38778c (+0x50, +0x10c, +0x430) | same for target mode | **0x81859**; **0x81880**; **0x81924**; epilogue **0x81b9e** (V) | D / C | | b |
| B6 | `DrawEnemyParamWindow` 0x388654 (+0x48, +0x4c, +0xac, +0xd0) | enemy name window slot | **0x8262d**; **0x82660**; after **0x82664**; DrawString **0x826a4**; DrawValueString **0x826c0** (V) | D / C | | b |
| B7 | `SetBtlPlayerCommand` +0x154 / +0x194 / +0x198 (0x393ff0 / 0x394030 / 0x394034), +0x228 0x3940c4 (I) | dock the command list, name tab, rect literal (498,54,140,220) | **0x8be68 / 0x8beac / 0x8beb0 / 0x8bf14** (V; last I). Rect literal at **0x8bf5c** (V, code-local literal, B47 row 11) | C | BattleClass `who` `+0x63f8`, cmd list `+0x6418` (V); list rect `+0x28..` -> MenuItem x `+0x1c..`, cell w/h `+0xb8/+0xbc`, half `+0xc0/+0xc4` (V/I), cols `+0x98`, rows `+0x94`, count `+0xb0`, row array `+0xb4` (V) | b |
| B8 | `InitTargetCursor` +0x304 0x3971e8 | dock target list | **0x8e944** (V); rect literal **0x8eb14** (V) | C | as B7; selection `+0xe0` V | b |
| B9 | `BattleClass::BattleMain` 0x384164, `BattleScene` 0x383b08 | LR range (H2); escape / auto / pause via pad | **0x7ee81 / 0x7e9b5** (V) | O | BattleClass state `+0x6de8` (pause = 5) -> `?`; auto flag `+0x6409` V | b |
| B10 | Side switch (`target_side`, commits 6bfab70 / f44f7ed): taps pill id -5 (ally list shows it, goes to enemies) / -3 (enemy list, goes to allies); mirrored when `BattleClass+0x7de8` bit 2 | Left/Right = to enemies / allies | the pill is a `JobsMenuButton` found by id in the widget walk (H1); ids -5 / -3 in 1.1.3 `?` (confirm by observe); back-attack byte **BattleClass+0x7390 & 4** (D, widescreen P2, never hit at run time) | O + tap injection | pill y > 200, `MenuItem+0x1c..` V; id `+4` V | b |
| B11 | `padui_target_badge` / "all" pill id -2 / -4 icon 0xa1 | X taps single <-> all | ids `?`; icon `+0xa8` `?` | O | | b |

### 1.3 Field, title, save, dialogs (phases a, d)

| # | 1.2.0 | does | 1.1.3 | shape | offsets | Feat |
|---|---|---|---|---|---|---|
| F1 | `MoveMessageSelect` 0x3c5834 (+0x20 after `MenuWidget::Update` 0x3c5854) | YES_NO / DIVERGE select list; B result written (`padui_select_apply`) | **0xaee79; 0xaee8e** (V) | C | select widget `FieldClass+0xd88c`, select list `+0xd890` (V); result `+0x24..+0x2c` V | a / d |
| F2 | `MoveMainProcess` 0x3b43c4, `MoveConnectCertify` 0x3c1a84 | callers (H2) | **0xa3731, 0xac505** (V) | O | | a |
| F3 | `TitleSceneDraw` +0x42c 0x3dbd20 (I), +0x588 0x3dbe7c | hide cloud icon / "TOUCH TO START" | +0x42c **0xbe4d2** (I); +0x588 **ABSENT** (no icon in 1.1.3) | C | title text drawn by DrawString: what must be hidden `?` (owner question) | a |
| F4 | `DialogExec` 0x3d9ba8 / `DialogDraw` | Yes / No dialogs | **0xbcbf9**; DialogDraw `?` | O | dialog byte GC`+0x4def0` -> `?` | d |
| F5 | `SaveSceneExec` 0x3d9d1c; `UpdateSaveSceneMode` (+0x150/+0x1b8/+0x220/+0x288/+0x28c AddWidget x4, +0x2c0 SetScroll 0x3ecec0); `DrawSaveSlot` (+0x34 0x3eebb0, +0xe0 0x3eec5c) | compact save list: 6 rows of pitch 44; rows 5, 6 added by a nested `AddWidget` call (ids 0x4e24/25) | **0xbcce5**; the 5 AddWidget sites all map to **0xcaaa8 (function, per-site `?`)**, SetScroll **0xcaae0**; DrawSaveSlot **0xcbf20 (function, per-site `?`)** (TSV I/V, B47: "per site") | C (arg edits) | save-active byte GC`+0x4e0c8` -> **0x48a58 (I)**, `+0x4e0ec` -> **0x48a7c (I)**, Yes/No cursor `+0x4e0f8` -> **0x48a88 (I)** | d |
| F6 | `DrawScrollBar` +0x164/+0x1d4/+0x24c (0x3ea424 / 494 / 50c) | scrollbar caps hidden | **0xc8f04 / 0xc8f7e / 0xc9002** (I) | C (call sites of `DrawImageEx`) | | d |
| F7 | `GameClass::DrawMoveCursor` 0x3e918c | field/card cursor | **0xc7e89** (V) | O | card game: FieldClass `+0xe46c` (B36) -> `?` | d (cards) |
| F8 | `FieldClass::SetTriggerKeyPush` (card game, widescreen hooks 0xacf2e / 0xacf34, 0 hits so far) | card d-pad | 0xacf2e / 0xacf34 (I) | C | | d |

### 1.4 Menus and shops (phase c)

| # | 1.2.0 | does | 1.1.3 | shape | offsets | Feat |
|---|---|---|---|---|---|---|
| M1 | `MenuClass::MenuFunc` 0x3fa684, `MoveWidget` 0x3fa9d4, `ItemFunc` 0x3fe0c0, `MagicFunc` 0x3ff258, `ConfigFunc` 0x4013d0, `NameInputFunc` 0x401c50, `ExecWorldMap` 0x401f10 | callers (H2) | **0xd46cd, 0xd49ad, 0xd7b21, 0xd8bc9, 0xdaa51, 0xdb32d, 0xdb545** (V) | O | MenuClass base **GC+0x3204c**, mode `+0x10`, prev `+0xc`, next `+0x14`, state `+0x40/+0x44`, item mode `+0x2bc` (V); menu byte at base | c |
| M2 | `MenuClass::AddWidget(int x6)` 0x411644 (CTRLUI_PRE save rows, `f_411644` called nested) | add widget rows | **0xe7b8a** (V). Not the widescreen site: widescreen P10 patches mid-function at 0xdee70 = `AddWidget(int,int)+0xac` (1.2.0 0x406624, same +0xac), a different overload; no conflict. | C | | c, d |
| M3 | `MenuWidget::AddItem` 0x413988, `JobsMenuButton::JobsMenuButton` 0x3abf0c, `operator new` | target-tab: build a name button in target select | **0xe9439**; ctor **0x9d938**; `operator new` = import `_Znwj` (V) | nested guest call (`g32_call`, ctor has 9 args) | | b |
| M4 | `MenuClass::DrawWidget` +0xa4 / +0x128 / +0x228 / +0x25c / +0x2c4 (0x405f7c / 0x406000 / 0x406100 / 0x406134 / 0x40619c) | frameless buttons: DrawIcon/DrawString/FillRect skip; DrawButton | **0xdea4a / 0xdeaba / 0xde974 / 0xde99c / 0xde8a6** (V; 1.1.3 draws DrawButton first) | C (per-draw) | widget table `+0x810`, id `+4` V | c |
| M5 | `DrawMainMenu` +0xd4, +0x23c, +0x490, +0x5a8, +0x848 | main menu as one command window; hand x -22 | **0xe1c90, 0xe1d20 (I), 0xe1de8, 0xe1e92 (I), 0xe2006** (TSV; fn 0xe1bcd) | C | layout.dat table GC`+0x488dc` (V), records 0x33..0x3c: 1.2.0 `rt_cmd_layout` in enhance.c; 1.1.3 enhance113 "not ported: member-row / command-window records" | c |
| M6 | `InitMenuItemCtrl` +0x638, +0x7fc, +0x85c, +0x8b4, +0x900, +0x914, +0xae8, +0xba0 (config page rows, 0x3f82bc..0x3f8824) | config option rows as meters / frameless values | +0x638 **0xd2c1c** (I), +0x7fc **0xd2d50** (I), +0x85c **? (OPEN)**, +0x8b4 **0xd33c6** (I), +0x900 / +0x914 **0xd32a2** (I), +0xae8 **? (OPEN)**, +0xba0 **0xd33c6** (I) | C | label loop data `?` | c (config) |
| M7 | `AbilityFunc` +0x22c/+0x7b4, `EquipFunc` +0x138 / +0x590, `SelectMember` +0xcc, `NameInputFunc` +0x13c | "B returns" fix, touch id compare, name box auto-open (GetTouchInfo()+0x10 byte forced to 1) | **0xd71d6, 0xd793c** (I); **0xd98e2 / 0xd9aea** (V); **0xdc2e8** (I); **0xdb424** (V) | C | touch id `m+0xb14` (V) | c, d |
| M8 | `DrawHelpColumn` +0x190 / +0x1f4 | Help list, Controls row | **0xde54c** (V) / **0xde5a2** (I) | C | help table GC`+0x74f18` (V), page `+0x7fc`, `+0x7f8`, `+0x800` (V), HelpColumnCount `+0x74f14` | d |
| M9 | `DrawShop` +0xe0; `DrawShopBg` +0x2b4 / +0x310 / +0x314 / +0x388 / +0x3f4 / +0x3f8; `DrawShopItemBuy` +0x10c; `DrawShopItemSeal` +0x140; `PurchaseItemCell::Draw` +0x17c | shop header hand, Buy / Sell tabs (loop in 1.1.3: second iteration r6 == 0xc9), label shift, quantity arrows | **0xe065c** (V); **0xe03ce** (I, tab 1) / **0xe0444 / 0xe0448** (V, tab 1); +0x388 **0xe03ce**, +0x3f4 **0xe0444**, +0x3f8 **0xe0448** (2nd iteration, r6 selects, flag `[sp,#0x40]`); **0xe094c**; **0xe12d2**; **0xec302** (V) | C (loop-aware) | shop mode 13 in MenuClass mode; purchase byte GC`+0x4d968` -> `?` | c |
| M10 | `DrawItem` +0x134/+0x14c/+0x1e8/+0x278/+0x310/+0x49c; `DrawMagic` +0x2c0/+0x424/+0x8a8; `DrawEquip` +0x25c/+0xb68; `DrawAbility` +0x398; `DrawJob` +0xf34/+0xfc4; `DrawStatus` +0x4e4/+0x788; `DrawAbilityWindow` +0x4103e0/+0x4105a8; `DrawLR` 0x40f06c; `DrawPlayerIconList` 0x40fcc0 | per-page frameless rows, hands, LB/RB tabs | **0xe3568, 0xe357e (I), 0xe3584, 0xe358c, 0xe3600 (I), 0xe372c**; **0xe425e (I), 0xe4382, 0xe4642 (I)**; **0xe4ade, 0xe529a**; **0xe3018**; **0xe2d04, 0xe2d0a**; **0xe583c (I), 0xe599c (I)**; **0xe6d62, 0xe6f0e**; **0xe5af9**; **0xe6729** (TSV) | C | | c |
| M11 | `JobsMenuListControl::Draw` 0x3f4980 (+0x288, +0x3ec, +0x60c, +0x738, +0x798), `::TouchDown` 0x3f4278, `SetViewEnableItemID` 0x3f5344; `JobsMenuItemListControl::TouchDown` 0x3f583c; `JobsMenuEquipList::Draw` +0x12c / +0x164; `MenuPanel::TouchDown` 0x412d00; scroll bars (`JobsMenuScrollBar` 0x4184f4, `HolizontalBar` 0x4189b0 + Draw +0xec/+0xf0/+0x128/+0x15c, `SlidePad::TouchDown` 0x418e44) | list hand at focused cell, frame / bleed, scroll to cell, hide scroll caps | **0xcff31**; +0x288 **0xd0260 (I)**, +0x3ec **0xd05c8 (I)**, +0x60c **0xd0624 (I)**, +0x738 **0xd0794**, +0x798 **0xd07f4**; **0xcf865; 0xd0995; 0xd0e15; 0x9f5fa / 0x9f63a; 0xe8d15; 0xed069; 0xed491; 0xed7c0 / 0xed7c4 / 0xed814 / 0xed844; 0xed995** (V unless marked) | O (TouchDown, observe for focus) / C (draw) | list selection `+0xe0`, item list sel `+0xec` -> `?`, child array `+0xa0` (V) | b, c |
| M12 | `MenuClass::DrawPlayerIconList`, `ExecWorldMap` touches | world-map viewer: Y/X zoom, right-stick pan | ExecWorldMap **0xdb545**; pan `+0xba4..+0xbb8` (V) | O + writes | zoom/pan words V | d |
| M13 | Data words | `g_ActivePartyCount` 0x45ca60 -> **GC+0x28c0e0**; battle list rect literal; help table | V | | | b, d |

### 1.5 enhance.c parts the controller UI relies on

| 1.2.0 | use | 1.1.3 status |
|---|---|---|
| `rt_ws_dx()` | `band_rects`, hand positions | exists in enhance113 (dx); expose through the engine interface |
| layout.dat table patching (`enhance.c` ~108, 297, 333, 361, 471: command records 0x33..0x3c as one window; config rows; name-entry `layout_name` record 0x160; member rows) | controller layout | `layout_apply` pristine-copy machinery exists in enhance113 (table GC+0x488dc, V); the controller-only records are "not ported" |
| `rt_gfx_matrix / rt_gfx_translate` | battle band raise | 1.1.3: guest PushMatrix 0x725a1 / Translate 0x72679 / PopMatrix 0x725dd (TSV V; widescreen P4 already calls them nested) |

## 2. Shared-code plan (no copies in src/v113)

Owner rule (V113-ENHANCE): share host code through an engine interface. padui.c / ctrlui_hooks.c currently read guest memory as raw 64-bit host pointers (`rd64(IMG(x))`, `ctx_t *c` with `c->x[n]`). They cannot be linked unchanged; the work is an accessor layer, not a rewrite.

| Module | Shared as is (host-only logic) | Needs an engine accessor |
|---|---|---|
| `src/runtime/padui.c` focus/nav (target list, move_focus, repeat, pulses, `padui_button/stick`, `padui_prompts`, `padui_draw`) | yes (state machine, geometry, prompt lists) | memory reads (`rd32/rd64/rdf/rd8`) and pointer width; struct offsets as a table (`cui_off_t`: 1.2.0 vs 1.1.3 values, section 1); key word writes; `observe(widget, lr)`; call/step of guest functions (hand draw, `AddItem`) |
| `src/runtime/ctrlui_hooks.c` | the decision logic (`btl_hidden_pill`, band rects, dock) | `ctx_t` arg/return access (`arg(c,i)`, `set_arg(c,i,v)`, float args are int bits in 1.1.3), call nested guest function, gfx matrix ops. 1.2.0 side keeps `rt_ctrlui(c, off)`; 1.1.3 registers D/C hooks that call the same decision functions through the accessor |
| `ctrlui.c`, `keys.c` | yes (pure state; `keys.c` answers CalcDir from a vector, needs only R hook) | none |
| `promptbar.c`, `controls_page.c`, `textbox.c` | yes (host overlays, gl1) | `padui_prompts` source (sysmsg ids -> the game's own label: `padui_sysmsg(id)` needs GC help/system-message table; 1.1.3 `GetSystemMessage` address `?`); textbox needs `createEditText` / `getEditText` flow in `jni32.c` (today stubs: "Sol") |
| `settings.c` | already shared; `ctrlui_configure(mode, glyph)` is a no-op stub in `settings113.c:14` | replace by the shared `ctrlui.c` |

Engine interface to define (header e.g. `src/runtime/cui_eng.h`, implemented once per engine; 1.1.3 side in a new `src/v113/ctrlui113.c`, thin):
`cui_rd32/rdf/rd8/rd_ptr(addr)`, `cui_wr32/wrf/wr_ptr`, `cui_gc()` (GameClass), `cui_off(id)` (offset table), `cui_arg/set_arg/set_ret`, `cui_call(fn, n, args)`, `cui_observe_widget_update(fn)`, `cui_key_word_or(trig, held)`, `cui_touch(action, x, y)` (= `proto_touch`), `cui_surface()` (canvas size for `to_surface`), `cui_dx()` (widescreen), `cui_gfx_push/translate/pop`, `cui_log`. Smallest first cut: 1.1.3 gets phase (a) with a ~10-function version of this (no draw hooks).
Generated-code detail: 1.2.0 patches by address in recompiled code; 1.1.3 patches by the hook table keyed by guest address (V113-PROTO). `g_cui_on` gating (hooks inert at `controller_ui=off`) = install hooks only when the setting is on (like enhance113 "off installs nothing"), which gives the byte-identical guarantee for free.

## 3. Phases

### (a) Keyboard / gamepad input + field walking, playable without a mouse
- Hooks: H1 (observe) + H2 table, H3 (tick), H4 (walk), F1, F3, F2, M1 callers; H6 (hand draw) optional; H8/H9 to hide field Menu / slide pad (cosmetic, can come later).
- Window host: add to `main_win.c` the same event mapping as `main_sdl.c` (`winopts_button_of_scancode` shared; `button_of_pad`, stick, right stick, focus loss -> `padui_release_all`). **Esc**: today `main_win.c:135` quits (unless the settings menu is open). Plan: Esc = B (`PB_B`, writes 0x400000), quit = window close / Shift+Esc (already coded as `ev.key.mod & SHIFT`) or Alt+F4; owner to confirm (Owner Q1). `--key` test names exist: `up down left right a b`.
- Shared: `padui.c`, `keys.c`, `ctrlui.c`, `promptbar.c`; engine: key-word write, observe, CalcDir R hook, touch injection.
- Gate: new `tools/v113/padcheck.sh` (oncheck equivalent): scripted `--key` route through title -> New Game -> field walk -> main menu open (Y / Start) -> back -> a YES_NO; shots compared against the touch path where the screen is the same. With `controller_ui=off` all route shots (`tools/v113/route.sh`) byte-identical to the pre-hook binary (hooks not installed). `autocheck` equivalent: auto + key press == on, touch == off.
- Risks: tick source (H3 `?`), `CalcDir` semantics (magnitude, sub-sector) unchanged but unverified, LR-range table needs function sizes (B), game's own title flow differs (no cloud): title needs "press anything" confirm, the title menu 2-tap behaviour must be re-observed, Thumb LR bit.

**Status (12-09, step 1 = a1 DONE; a2 open).** Done: shared `keys.c` linked into v113core (`keys_answer()` split out of 1.2.0's `rt_pad_override`; the override stays behind `#ifndef FFD_V113`); `src/v113/pad113.c` = CalcDir 0xedc2d / CalcSubDir 0xee4cd call hooks (finger flag pad+0xb) + key-word tick; `winopts_button_of_pad` / `winopts_stick_as_dpad` moved to `src/host/winopts.c` (main_sdl.c uses them too); `main_win.c`: keyboard (winopts mapping), gamepad add/remove/buttons/left stick, focus loss releases, Esc = B, Shift+Esc / window close quits, gamepad Back = F1 menu; test hooks `--map/--battle/--flag/--var/--mode` and `FFD_NO_PACE=1` in the window host. Runtime answers (section 0 rows):
- Tick: `getKeyEvent` is called by `MainScene::Run` every frame (probed: clock frames 0, 2, 4, ... under the fixed clock; B48 item 4). The jni32 stub calls `pad113_tick()`; no guest hook.
- Key words: pulses written into App+0x24 (trigger-in) / +0x20 (held-in) work (App = `*g_myApplet` at vaddr 0x28c808): trigger 0x400000 on the town field opens the field menu (813k px differ), 0x100020 (A) acts (71k px, the NPC/talk path); the 1.2.0 bit values are the same. +0x18 / +0x1c are zeroed by Run (not used).
- CalcDir / CalcSubDir contract: dir 1/2/4/8, sub 10/9/5/6, magnitude via `float *r1` (NULL from Update / Draw callers) all consistent with keys.c (walk right/down/diagonal-with-corner-slide verified on town 500: `keys: walk right (CalcDir 8, key bit 0x40000, magnitude 1.00, angle 90)`, diagonal angle 50 + corner slide down). Finger flag is pad+0xb (1.2.0 +0xf).
- Not yet: A/B/Start are the only buttons written (no context detection); directions only walk (keypad screens, focus frame, YES_NO = a2).

### (b) Battle (command lists, targets, side switch)
- Hooks: B1-B9, H5, H7, H8 (hide Back / group pill), M3 (name tab), B10 side switch via the game's own pill, B11 all pill.
- Side switch (commits 6bfab70, f44f7ed): Left / Right = tap pill -5 (ally list shows it, goes to enemies) / -3 (enemy list, goes to allies); only while the pill is up; mirrored (Right = enemies) when the back-attack bit is set (1.1.3 byte `BattleClass+0x7390 & 4`, D, never hit at run time: gate needs a real back attack, e.g. `--battle` + flag poke). 1.1.3 pill ids and the window (y > 200) must be re-observed (pill ids may differ).
- Docked band (owner fixes 12-08: 3 slots 120:252:140, 5 party rows via `g_ActivePartyCount`, 1.1.3 party rows can be fewer; `k_battle_bar = 0` so no raise yet): only the pad focus / hand / hidden pills are in scope for the first cut; the "docked band" restyle (B4-B8, B3) as a second step. 1.1.3 has 12 BTLACT slots, not 16; list cells in different layout widths (V113-WIDESCREEN P2).
- Gate: `--battle 1` fixtures, target select, skill / item list, side switch on a spell that can hit both sides, back attack; `oncheck`-style set vs `controller_ui=off` identical.
- Risks: per-draw D hooks (DrawWindow/FillRect rows) cost (budget <= 0.25 us observe, step-once is too slow per draw; use call-site C where possible), unverified BattleMain / drawer offsets, drawer widget `+0x640c`, pause state `?`.

### (c) Menus and shops (incl. the 2 hidden menu rows)
- Hooks: M1, M2, M4, M5, M6 (OPEN rows), M7, M9 (loop aware), M10, M11.
- "2 hidden menu rows" (resolved 12-09, M): NOT game rows. They are the F1 settings rows controller_ui and button_glyphs, which ffd113-win hides through settings_ui `SHF_NO_CONTROLLER` (V113-ENHANCE step 5). Show them again (drop SHF_NO_CONTROLLER) once settings113.c `ctrlui_configure` is the shared ctrlui.c: last a-step.
- Gate: per page shot at 16:9 vs `controller_ui=off`, pad-only walk (as section 11 of CONTROLLER-UI.md: every screen by keys only).
- Risks: M6 config loop is OPEN (rows 4, 5); 1.1.3 menu uses touch pills that may have no counterpart in the controller look.

### (d) The rest
World map viewer (M12), name entry (M7, textbox, `createEditText` flow in `jni32.c`), card game (F7, F8), save scene (F5, F6; Yes/No cursor words I), dialogs (F4), Help + Controls page (M8, `controls_page.c` shared), formation (touch-only picks via the focus frame), battle results, config.
Gate: same per-screen walk; save compact list vs 1.2.0 layout.
Risks: save words I (`0x48a58`, `0x48a7c`, `0x48a88`); `DialogDraw` / DrawSaveSlot per-site addresses `?`.

## 4. Test gates (all phases)
1. Identity: route shots (`tools/v113/route.sh`) with `controller_ui=off` byte-identical to HEAD (hooks not installed when off).
2. `padcheck.sh` (new) for phase scripts; each phase adds shots under `build/v113-probe/ctrlui/`.
3. Compare 1.1.3 vs 1.2.0 screens only where the game state is the same (1.1.3 route has 1 party member; use the late save).
4. Cost: render avg vs 0.74 ms baseline; hot hooks measured.
5. Every hook point hit at runtime with a shot (the widescreen lesson: 0-hit points stayed unverified).

## 5. Blockers and `?` list for B (one line each)

1. `MenuClass::InitMenuItemCtrl` 0xd2a64 (1.2.0 0x3f7c84), sites 1.2.0 +0x85c (0x3f84e0) and +0xae8 (0x3f876c): the config-page label loop points in 1.1.3 (OPEN rows 4, 5).
2. Sizes (or end addresses) of the 20 `MenuWidget::Update` caller functions (H2 list, starts in 1.1) in 1.1.3, to build the LR-range table; plus `PurchaseScene::Exec`, `PasswordScene::Exec`.
3. `GameClass::SetKeyData` in 1.1.3: address, and the GameClass words it merges to (1.2.0 +0x17544 held / +0x17548 trigger / +0x1754c repeat).
4. Does 1.1.3 call Java `getKeyEvent` once per logic tick (MainScene::Run equivalent address)? Which function is the tick entry?
5. `BattleClass+0x7de8` (1.2.0, bit 2 = back attack / mirrored) -> 1.1.3: widescreen used +0x7390 (D); confirm V.
6. `BattleClass+0x7c4c` (1.2.0, group-swipe pill flag) -> 1.1.3.
7. JobsMenuButton icon id field (1.2.0 `+0xa8`, pill icon 0xa1 / 0xa3) -> 1.1.3 offset; are the pill ids -5 / -3 (side switch) and -2 / -4 (all) the same in 1.1.3?
8. `BattleClass+0x6de8` (1.2.0 battle state, 5 = pause) -> 1.1.3.
9. GameClass dialog byte `+0x4def0`, purchase byte `+0x4d968`, save-scene active byte `+0x4e0c8` -> 1.1.3 (save: B47 row 67 gives 0x48a58 / 0x48a7c / 0x48a88 as I; confirm).
10. `JobsMenuMemberInfoItem` member `+0x38`, flags `+0xb8 / +0xb9`; `JobsMenuItemListControl` selection `+0xec` -> 1.1.3.
11. `GameClass::DialogDraw` 0x3dc084 and `GameClass::GetSystemMessage` in 1.1.3 (addresses), for the prompt labels.
12. `FieldClass+0xe46c` (card game gate, B36) -> 1.1.3; 1.1.3 card mini-game entry (`SetTriggerKeyPush` sites 0xacf2e / 0xacf34 are I).
13. Per-site 1.1.3 addresses for `UpdateSaveSceneMode` (5 AddWidget sites) and `DrawSaveSlot` (2 sites): TSV gives only the function (0xcaaa8, 0xcbf20).
14. (resolved by M, no B question) 0xdee70 = widescreen P10 mid-function patch in `AddWidget(int,int)` +0xac, matching 1.2.0 0x406624; the controller UI hooks the 6-int entry 0xe7b8a. Different sites, no conflict.
15. `JobsMenuSlidePad::CalcDir` 0xedc2d / `CalcSubDir` 0xee4cd: same return contract (1 up, 2 down, 4 left, 8 right; sub 10/9/5/6, magnitude zones 0.05 / 0.075 / 0.15)?
16. Does 1.1.3 have the touch-id / "GetTouchInfo()+0x10" byte used by NameInputFunc 0xdb424 as the "auto open the name box" lever, and what does `createEditText` expect (modal host box)?
17. The 2 "hidden menu rows" (see phase c): which rows of the 1.1.3 menus exist only as touch zones?

Count: 83 hook groups / about 160 hook sites (TSV rows with controller-UI users), 17 `?` items; rows with `?` offsets or addresses: H2 sizes, H3, H8, H10, B7 list, B10, B11, F4, F5, F7, M6 (2 OPEN sites), M9 purchase byte, M11.

## 6. Owner questions (what the owner would SEE differently)

**Answered 12-09 by ORCH (owner decisions already made): rule = PARITY. Whatever 1.2.0 shows with controller_ui=on, 1.1.3 shows the same.**
- Q1 Esc = B, quit = Shift+Esc / window close: OK (done in a1).
- Q2 title: show what 1.2.0 shows at its title in controller mode, with the shared promptbar / plates. A missing cloud is fine (1.2.0 hides it). Only if the title cannot match, bring side-by-side shots to ORCH.
- Q3 field HUD / Q6 config pages: FYI. Check against shots; bring anything that visibly differs to ORCH.
- Q4 shops: the same frameless shop look as 1.2.0.
- Q5 battle band: the same 1.2.0 docked band (owner-approved v2). The 12 actor slots are internal; the visible party is what counts.
- Q8 scope: EVERYTHING, incl. the Help Controls page and the compact 6-row save list. Phases a-c first, the extras as phase d.
- B48 answers: docs/decomp/V113-CTRLUI-B48.md (fold its 13 runtime checks into the phases; offsets 0x6e10, 0xe468, 0x4def8, 0x4e0e8, 0x1a140 and its "New rows" still need TSV rows: add them as they are ported). Ghidra sizes are wrong for ItemFunc / SaveSceneExec / StartBattleMenuSkill: use the B48 LR-range table.

Original questions:

1. Esc: today closes ffd113-win. For pad / keyboard play Esc = B (back). OK to move "quit" to Shift+Esc / window close (the code already has Shift+Esc)?
2. 1.1.3 has no title cloud icon, no "TOUCH TO START" press area (B47 1-3): the title controller look has nothing to hide there; show a "press A" prompt plate like 1.2.0's, or leave the title as is?
3. 1.1.3 draws no border art and no Menu / Save button positions identical to 1.2.0? (FieldClass buttons exist at +0xd880 / +0xd884, but 1.1.3's field has no minimap-side layout identical to 1.2.0.) Expect small layout differences in field HUD hiding.
4. 1.1.3 shops: Buy / Sell tabs are a loop (2 iterations), no separate tab layout; the quantity page and Details may differ; owner to confirm the "frameless shop" look is wanted on 1.1.3 the same way.
5. 1.1.3 has 12 enemy / actor slots in battle and a smaller party (the test party is 1 member): the docked band's 5 party rows (`g_ActivePartyCount`) may show fewer rows; same band layout or a 1.1.3-specific one?
6. Config pages: 1.1.3 config rows (OPEN rows 4, 5) may differ in count from 1.2.0 (1.2.0 has the touch-only Control row dropped); owner to see the 1.1.3 page before the meters / frameless rows are copied.
7. Back-attack side switch and pill ids are asserted from 1.2.0; if 1.1.3's battle offers no both-sides target spells in the first chapters, the feature may be invisible until later in the game.
8. Dreamcast-like extras that exist only in 1.2.0 (Help "Controls" page, save compact list of 6 rows) assume the 1.2.0 menus; port them to 1.1.3 as is, or only the input / hand / frameless-rows subset (phases a-c)?

## a2b status (12-09, worker M2): ANALYSIS ONLY, no code changed (context budget); next step = a2b proper

Nothing in src/ was touched, so 1.2.0 and 1.1.3 controller_ui=off are unchanged by construction (gates not re-run).
Findings for whoever codes it:
- Guest memory is a flat host mapping (g_base + 32-bit addr, g32.h G2H): cui_hptr works as `G2H(a)`; no accessor loops needed. cui_ptr_size 4.
- Plan for cui_eng.h: `#ifdef FFD_V113` branch with X(id, v120, v113) third column; unknown = a sentinel `1ull<<32` returned by a 64-bit cui_off, and the 1.1.3 cui_rd*/wr* /hptr treat any address >= 2^32 as "unknown id": read 0 (hptr: static zero buffer), write dropped, log once. This keeps every padui chain inert without touching padui.c.
- padui.c externs still needed by v113core: padui_modal, padui_touch (= proto_touch via a wrapper to surface px), g_hook_mark, g_hook_frame, font_language, promptbar users (padui_draw uses gl1_overlay_rgba, available in gl1.cpp), cui_sw/cui_sh. Link and read undefined symbols.
- Tick/frame: padui_tick() in the getKeyEvent stub; padui_frame() must run AFTER the logic tick has observed widgets, i.e. before the next proto_render in main_win.c (as main_sdl.c does), not inside the stub. rt_observe = observe hook at 0xe90ed: widget r0, LR r14; k_callers[] needs the 1.1.3 LR-range table from B48 item 2 (compare `lr & ~1`), as a per-engine table.
- 1.1.3 column values already known (V/I, from v113-hookmap.tsv + B48 + V113-OFFSETS): APP_HELD 0x20 V, APP_TRIG 0x24 V; GAME_175F8 0x166dc V, 17634 0x16710 I(STRONG), 169e8 0x15da0 I?, 16a0c 0x15dbc I, 17540 0x16640 V, 19fe0 0x190c0 V, MENU 0x3204c V, FIELD 0x32c08 V, BATTLE 0x40518 I, 4D968 0x48544 V, 4DE00 0x488a4 I, 4DE60 0x488dc V, 4DEE8 0x48934 I, 4DEF0 0x48938 V, 4E0C8 0x48a58 V, 4E0EC 0x48a7c V, 4E0F8 0x48a88 I, 7BFD8 0x74f18 V; FIELD_DC10 0xbf00 I, E46C 0xc354 V, 390 0x348 I?, 39C 0x368 I?, 3A8 0x360 V, FC00 0xd88c I, FC08 0xd890 I; MENU_88C 0x7f8 I, 890 0x7fc V, ZONES 0x810 V, BF4 0xb60 I, BF8 0xb64 I?, BE4 0xb50 I, C10 0xb78 I, C18 0xb74 I, C48 0xb94 I, C58 0xba4 V, C5C 0xba8 V, C60/C64 0xbb0 (I?/V), C68 0xbc4 I, C6C 0xbb8 V, 2BC 0x2bc V, 2C4 0x2c4 I?; BATTLE_6DE8 0x63c4, 6E0D 0x63e9, 6E18 0x63f4, 6E20 0x63f8, 7DE8 0x7390, 7FE8/EC/F0 0x74e8/0x74ec/0x74f0 (B48 V). Item header: id +4 (1.2.0 +8), flag bytes C/D/12/14 -> 8/9/0xe/0x10 (hookmap rows 0xd->0x9, 0x12->0xe V; 0xc, 0x14 per site), rect x/y/w/h 0x28/2C/30/34 -> 0x1c/0x20/0x24/0x28 (rule, 0x30/0x34 V), ITEM_A4 -> 0x94, ITEM_A8 -> 0x98 (button icon), ITEM_B8..BB -> 0xa0..a3 (MemberInfoItem), ITEM_F8 -> 0xe0 V, ITEM_C0 0xb0 I, C8 -> 0xb4 V, D0/D4 0xb8/0xbc V, B0 0xa0, AC 0x9c. UNKNOWN (leave sentinel): MENU_10/14/28/40 (1.2.0 offsets 0x10 etc.; likely unchanged because 0x2bc is unchanged, but unverified: probe with a log), GAME_SOUND, WIDGET_20/40/44/48 (MenuWidget list head: H1 says +0x10 for the list head), NODE_ITEM, OWNER_ITEM, VT_TOUCHDOWN (vtable slot index x 4), ZONE_* (stride 0x18 -> ?), CUI_FIELD_3A8_LINE/STRIDE, ROW_STRIDE, LIST_C8, TP_REC_*, ROWS_8. Each needs a getenv-gated log probe on the title menu / YES_NO before use.
- Image ids: MYAPPLET 0x28c808 V; TD_* (TouchDown fn addresses) and FN_* (hand draw 0xc7e89 V, SetViewEnableItemID, ReserveSE) need hookmap lookups by name.
- Title menu in 1.1.3 may not use 16a0c-style second-tap logic (V113-CTRLUI F3: no tap test beyond GetTouchInfo()+4): probe TitleScene before assuming parity; YES_NO B-cancel needs the 0xaee8e after-Update hook (padui_select_apply), optional.
- settings113.c: ctrlui_configure is still a stub; wire to src/runtime/ctrlui.c (add to CMake), drop SHF_NO_CONTROLLER in main_win.c only after padui is linked. Not done.

## a2b-2 status (12-09, worker M3): title menu focus works; YES_NO not exercised

Done: k_callers (padui.c FFD_V113 branch) filled from B48 item 2 as [start, start+size) ranges (V); `cui_hook_lr` on 1.1.3 masks the Thumb bit. `padui_touch = proto_touch` (cui113_install), `padui_surface` fed from `proto_size` (window pixels; to_surface's 640x384 letterbox matches the 1.1.3 view at widescreen off: tap (1015,488) at 1280x720 hit New Game). pad113.c routes button/stick/release/tick to padui when `cui113_on()` (controller_ui != off), so the window host and `--key` scripts reach padui; with controller_ui=off pad113 is unchanged. A mouse press calls `padui_pointer` (focus frame hides).
Ids confirmed at run time (V): WIDGET_20 0x10 (list head; node word 0 = next), NODE_ITEM 0x8, OWNER_ITEM 0x8 (widget+8 = current item, set after a tap), GAME_17634 0x16710 (=3 on the title menu), GAME_169E8 0x15da0 (title widget), GAME_16A0C 0x15dbc (-1 until a row is touched, then the row id), GAME_175F8 0x166dc (=1). VT_TOUCHDOWN 0x18 (I, vtable slot 6 x 4, unused until TD_* images exist). The unknown access logged at 0x120035064 is CUI_GAME_SOUND (GameClass+0xb0, padui.c:808, the sound path) = unknown on 1.1.3.
Title (keys only, controller_ui=on, 1280x720): `padui: 3 targets [TitleScene]`, focus moves with down/up (frames 2002/2102/2202), A = tap (1015,488) on New Game starts the game (field at 2340). With a save the title rows are Resume (id 2), New Game (id 0), Help. There is NO Yes/No after New Game on 1.1.3 (with or without a save), and the opening route never reaches MoveMessageSelect (only TitleScene, MoveMainProcess, BattleMain, BattleMenuMain, SelectTargetExec callers seen), so YES_NO (FIELD_390/39C/3A8, FC00/FC08, LIST_C8, ROWS_8, ROW_STRIDE, widget +0x40/44/48) stays CUI_UNK. The title hand is drawn by the game itself (focus writes 16a0c).
a2b-3 needs: a reachable YES_NO (map 505 inn spawn is just a room; need the NPC position, or an own 1.1.3 save next to the innkeeper); then FIELD_* ids and the select-widget words; TD_* image addresses (hookmap names) for lists/panels; MENU_10/14/28/40 probe on the field main menu; FN_HAND_DRAW (0xc7e89 V) for the hand; F1 controller rows; widescreen dx in to_surface (only 4:3-shaped view assumed now); ctrlui_btl_hidden is a stub returning 0 (battle).

## a2b-3a status (12-09, worker M4): NPC YES_NO answerable by keys on 1.1.3

Route (build/v113-probe/a2b3/yn.sh): yn505 save as data/files/save.bin, controller_ui=on; 2102 A (keypad), 2300 click-1015-398 (title Resume; the Resume confirm Yes/No is a menu-class dialog with NO padui targets yet: a2b-3b), 2600 click-1080-340 (Yes), 3200 A, 3400 A (talk) -> `padui: 2 targets [MoveMessageSelect]`, list cells 0/1, focus cell 0. down moves to No; A = tap on the focused cell answers (one A is enough); B = last row (No) via select_apply. Yes vs No runs differ (inn rest fade vs field: 432393 px at 4300), B == No (303 px, player only), reruns deterministic (0 px).
Ids: FIELD_39C 0x354 (V by dump: count 2, the earlier 0x368 guess was wrong), FIELD_390 0x348 (V, 0 = YES_NO; = 39C-0xc), FIELD_3A8 0x360 + LINE 4 / STRIDE 8 (I, same layout), FIELD_FC00 0xd88c (V: widget pointer non-null, B result written and accepted). TD_* = vtable Thumb addresses IMG32(0xed995 slidepad, 0xed069 scrollbar, 0xcf865 list V, 0xe8d15 panel, 0xd0e15 itemlist, 0xed491 hbar), TD_LIST confirmed by cells. Hook 0xaee8f (MoveMessageSelect after Update, Thumb) calls padui_select_apply_field (reads the widget from FieldClass+0xd88c, no register). FN_HAND_DRAW 0xc7e89 via g32_call; hook_call at 0xbc0b7 (MainDraw after DialogDraw) calls padui_hand_draw: installed, but no T_ITEM screen exercised; NOT drawn for list cells.
B does NOT cancel yet (a no-input run == a B run, 0 px): the hook fires and padui writes the result, but WIDGET_40/44/48 are still CUI_UNK (writes dropped); trying the 1.2.0 values 0x40/44/48 on the 1.1.3 widget also did nothing. A dump of the widget at the after-Update hook (frame 3407): +0x10 list head, +0x18 = 1, +0x40 = 32768, +0x44 = 1, +0x48 = 0, the object ends ~0x50. Needs the MenuWidget::Update disassembly (result fields) to place them. Also unknown: LIST_C8, ROW_STRIDE, ROWS_8 (sel_last_text only).
Gates: 1.2.0 oncheck 13/13, autocheck 6/6; 1.1.3 off route 5/5 identical to ws/base, walk 789476 px; quitgate fixed-term and real-close exit 0.
a2b-3b: field main menu (MENU_10/14/28/40 probe), F1 controller rows, Resume-confirm dialog and save-scene Yes/No (menu-class, no targets on 1.1.3 now), list-cell hand (needs the register patch in JobsMenuListControl::Draw 0xd0624 I), B cancel (widget result offsets), widescreen dx in to_surface.

## a2b-3b-1 status (12-09, worker M5): B cancel + list-cell hand + list/item-list ids on 1.1.3

Ids filled in the 1.1.3 column of CUI_OFFSETS (src/runtime/cui_eng.h; V/I as B47/B49): WIDGET_40/44/48 0x24/0x28/0x2c V (result words), LIST_C8 0xb4 V, ROW_STRIDE 0x14 V, ROWS_8 0x8 V, ITEM_18 0x14 V (mode), ITEM_50/54 0x44/0x48 I (scroll), PANEL_50/54 0x44/0x48 I, ITEM_78 0x6c V (text), ITEM_B8 0xa8 V (list header flag; was 0xa0, the MemberInfoItem map, wrong for the list uses), OWNER_EC 0xc8 V (item-list selection), MENU_10/14/28/40 unchanged (B47: MenuClass below 0x300 same, I), ZONE_STRIDE 0x18 V. Left CUI_UNK: GAME_SOUND, BATTLE_6E34/6E40/7E84/7E88, CHAR_4, DRAWER_B0, MENU_C60, PANEL_A8/B0 (MenuPanel), TP_REC_*, ZONE_X/Y/W/H/14.
B cancel works: with the result words placed, B on the NPC YES_NO == No (0 px at frame 4300), differs from idle (197605 px) and from Yes (259726 px).
List hand: call hook at 0xd062b (Thumb, 0xd062a `cmp r0,#0` not yet run) in src/v113/cui_eng113.c: if padui_list_hand(r6): r0 = 1, [sp+0x68] = row, [sp+0x64] = col. Only installed with controller_ui != off. YES_NO focus row 0 vs row 1 (no answer): 2034 px, bbox x 1021..1063, y 384..513 (the hand column), no unknown-offset log except 0xd88c reads from FIELD_FC00 path (line "access to unknown ... 0x12003588c" = FIELD_FC00+? is logged once, benign).
Harness: build/v113-probe/a2b3b1/t.sh (yes/no/b), hand.sh.
Gates: 1.2.0 oncheck 13/13, autocheck 6/6; 1.1.3 off route 5/5 identical to ws/base, walk 789476 px; quitgate fixed-term and real-close exit 0.
Open (a2b-3b-2): item-list hand/targets runtime check (battle command list, item list), field main menu probe, Resume-confirm dialog and save-scene Yes/No, F1 rows, widescreen dx, battle pills.

## a2b-3b-2 status (12-09, worker M6): field menu by keys, F1 rows + live switch, Resume dialog by keys

- Field main menu (V, town500, controller_ui=on, keys only): Y opens it (`Y on field -> trigger 0x400000`, menu 1/0), down moves the game's own cursor (2343 px, the hand), A enters a sub-page (Magic/Skills, 53421 px), B backs out (== the top level, 0 px), B closes (856806 px). The main menu is a keypad screen (no padui targets, `targets 0`; main_menu_grid + the game's keys), so no new ids were needed: MENU_10/14/40, GAME_MENU, 4DEF0, 4E0C8 are confirmed by the grid logic working. ZONE_X/Y/W/H/14 = 4/8/0xc/0x10/0x14 are in the 1.1.3 column by the B45 record layout (id,x,y,w,h,flags, stride 0x18) but not yet exercised (menu_zone_targets only runs on config/formation/name/world-map; not reached).
- F1 rows: SHF_NO_CONTROLLER dropped in main_win.c; "Controller look" and "Button icons" show. Live switch: cui113_poll (cui_eng113.c, in cui113_frame, main thread between renders; NOT inside a guest stub, where g32_invalidate makes the JIT stop: "JIT stopped without an SVC") installs the 4 hooks on the first switch-on and invalidates the JIT blocks; g_on follows the setting, the hooks check g_on. Off at start installs nothing. Off -> Auto in F1 gave padui targets on the title afterwards (checked, `build/v113-probe/a2b3b2/f1.sh`). ctrlui_configure is the shared one via settings_apply_enhancements.
- Resume game? dialog (title, save-scene mode 10 = menu-class): answerable by keys with the existing padui_save_yn path: A alone = No (back to title), Left then A = Yes (loads). No new targets needed on 1.1.3 (the Yes/No rows are not padui targets). Save-scene Yes/No in-game: not tried (needs a save point).
- Widescreen dx in to_surface: tried and REVERTED. The letterbox formula is already exact: the view is centred, so ox + vx*s equals (W - sc*vw)/2 + (vx+dx)*sc whenever widescreen is active (a window narrower than 5:3 never widens). Taps checked at 16:9 (1280x720, 1280x540, 1000x720): Resume dialog opens each time (tap 1015,398 at 1280x720).
- Gates: 1.2.0 oncheck 13/13, autocheck 6/6; 1.1.3 off route 5/5 identical to ws/base, walk 789476 px; quitgate fixed-term and real-close exit 0.
- Open: field-menu pages that use zone targets (config/formation/name entry/world map) and item/battle hands on 1.1.3, battle pills (a2b-4), restyled look.

## b1 status (12-09, worker M7): battle by keys works on 1.1.3 (function only)

No padui.c / cui_eng.h change was needed: the a2b ids already cover the battle (list cells, hand, result words). Only src/v113/cui_eng113.c changed: FN_SET_VIEW_ENABLE_ITEM = 0xd0995 (V, hookmap; list scroll into view; before it every guest fn but the hand returned 0), FN_RESERVE_SE stays unknown (silent now, no log spam). 1.2.0 untouched (no shared file edited).
Harness: build/v113-probe/b1/bt.sh NAME FRAMES --key ... (town500 save, title Resume by keys, `--battle 3600:1`, FIX= / CUI= env), rounds.sh NAME N (N command+target A,A rounds). Note: zsh does not word-split an unquoted $VAR of args, use bash arrays; --key is limited to 32 keys per run (main_win.c g_keys[64]).
Runtime (V, controller_ui=on, keys only, FFD_LOG_PAD):
- Command list `[BattleMenuMain]`: 6 targets = the 5 command cells (498,54.. 136x43) + the char-name item (id 7); hand drawn by the game; down/up move (3021 px), A = tap on the cell (Attack, White Magic, Item, Defend, Change all enter their level).
- Magic/skill list `[BattleMenuSkill]`: 6 cells in a 3x2 grid (196x42), focus 0, down/right move, A casts, B back to the command list (focus restored). Cure on Aigis by keys: HP 90 -> 161, MP 15 -> 11.
- Item list `[BattleMenuItem]`: cell 0 = full-width "Equipment" header (588x42), cell 1 skipped (header mode, ITEM_B8), items cells 2.., 2 columns; focus starts on the first item, A = Potion -> ally target (`SelectTargetExec`, 5 targets), B back to the item list, B back to the command list. The 8th cell is an empty slot and is focusable (A does nothing).
- Target pick `[SelectTargetExec]`: enemy list cells (498,54 / 498,97), down moves the game's hand to the 2nd Goblin (76831 px vs idle), A confirms, B returns to the command / skill / item list. The single/all pill (id -2) and the side pill (id -3 / -5) are targets 4/5 here (b2).
- A fight by keys: 8 rounds of A,A killed both Goblins and returned to the field (frames in t4: BattleMenuMain -> SelectTargetExec x2 per char).
- Unknown ids still CUI_UNK on 1.1.3: GAME_SOUND / ReserveSE, BATTLE_6E34/6E40/7E84/7E88 (Auto/Escape pill logic, later look step). Benign log: one `unknown 1.1.3 offset 0x12003588c` (FIELD_FC00 path).
- Not exercised: list scroll past the visible rows (no fixture has more than 6 spells / 5 items; SetViewEnableItemID is wired but unproven), back attack, side switch (b2), hidden pills / docked band (look step).
Gates: 1.2.0 unchanged by construction (not re-run); 1.1.3 off route 5/5 identical to ws/base, walk 789476 px; quitgate fixed-term and real-close exit 0.

## b2 status (12-09, worker M8): side switch, list scroll, cursor SE, Auto/Escape ids on 1.1.3

Changed: src/runtime/cui_eng.h 1.1.3 column only (GAME_SOUND 0xa0, DRAWER_B0 0xa0, BATTLE_6E34 0x6408 I, 6E40 0x6410, 7E84/7E88 0x742c/0x7430 per V113-OPEN-ROWS-B47 rows 51-57), src/v113/cui_eng113.c (CUI_FN_RESERVE_SE = 0xeeef9 V; FFD_PADUI_LOG logs `cui: ReserveSE(this, id)`). padui.c unchanged (a temporary getenv poke for the back attack was used and removed). 1.2.0 identical.
Runtime (V, controller_ui=on, keys only, harness build/v113-probe/b2/bt.sh, FIX=many = build/fixtures/many: town500 + consumables 420-445 x5, magic all + MP 999 on members 0-3; not in git):
- Side switch works with no code change: Item -> Potion -> ally list shows pill -5 at (4,233); Left taps it (frame log "target Left = tap pill -5") -> enemy list (4 targets, pill -3); Right taps -3 -> allies; Left on the enemy list / Right on the ally list do nothing. Mirrored (back-attack bit FORCED by a temp poke of BattleClass+0x7390 |= 4): Right = to the enemies, Left ignored there, the pill then sits at x 422 (id -3), Right on enemies ignored.
- Scroll: Dusk's ability list (62 cells, 2 columns, 5 visible rows): 8 downs -> cell 16 focused, list scrolled, description follows; 5 downs -> Smash (cell 10) + A -> single-enemy SelectTargetExec. Item list (18 targets, 26 kinds): 6 downs -> cell 14 Eye Drops, A -> SelectTargetExec. SetViewEnableItemID works on 1.1.3.
- Cursor SE: `cui: ReserveSE(this 0x200030b8, id 1)` on each list focus move (this = GameClass + 0xa0 by construction; the game itself calls it with GameClass+0xa0 at 43 sites); audio not checked (muted).
- Auto / Escape: L+R held 300 ms -> "escape on", +0x742c counts to +0x7430 (0 .. 22), release -> off (the 1.1.3 drawer child[3] via +0x6410/+0xa0 works). Auto pill (child[1]) not separately tested.
Gates: 1.2.0 oncheck 13/13, autocheck 6/6; 1.1.3 off route 5/5 identical to ws/base, walk 789476 px; quitgate fixed-term + real-close exit 0.

## c1 status (12-09, worker M9): shops + config pages by keys on 1.1.3 (function only)

Changed: src/runtime/cui_eng.h (1.1.3 column: ZONE_X/Y/W/H/14 = 0x4/0x8/0xc/0x10/0x14, V by the zone dump), src/v113/cui_eng113.c (5 config hooks, below). padui.c unchanged. 1.2.0 identical.
Runtime (V, controller_ui=on, keys only; harness build/v113-probe/c1/sh.sh NAME FIXTURE FRAMES --key ...; fixtures armorer503, town500):
- Shop = MenuClass mode 13 (menu 1, purchase byte 0x48544 stays 0), zone table at +0x810 reads right (0x2710/0x2711 tabs, 0x4e20.. list rows flag 8, 0x18b/0x18c/0x186, qty 0x193..0x195). L/R = tap Buy/Sell tab (menu_zone_button), Up/Down = the game's list, A on an item opens the quantity page, Up adds 10 (X 11 = 880 Gil), A accepts: gil 20000 -> 19120, inventory 11; Sell tab: A,A sold a Potion (gil 20015, 10 -> 9); X = Details, Start = Equipment zone, B back / leave. No new ids needed.
- Config (field menu Y, 5 downs from the remembered cursor = Config, A): mode 8, 11 targets then 8 after the hooks; L/R = tab 1/2/3 (config_tab_tap, ends clamp), Up/Down focus rows, Left/Right on a meter changes it (BGM 100 -> 90 -> 80), A on an option button sets it (minimap Off, cursor Return lit), B back to the field menu.
- Control row: InitMenuItemCtrl hooks (B48 item 1, Thumb addrs 0xd2e80 id, 0xd2ece label y, 0xd2f1e frame y, 0xd3338 group start, 0xd33ac option y) drop the touch-only Control row and move the minimap row up 65 in controller mode, as 1.2.0 (confirmed by effect: 8 targets, minimap at y 212). Page-0 check = [sp+0x1c] == 0x1aa.
- Not done: cui_str_width stays 0 on 1.1.3 (padui_config_row value layout = look step; the layout used here is the game's own). Config shows two hands on a meter row (game hand at the label + slider hand): check vs 1.2.0 in the look step. Item-list scroll beyond visible rows in the shop not exercised separately (the game's own keys). Magic shop (mshop) not run.
Gates: 1.2.0 oncheck 13/13, autocheck 6/6; 1.1.3 off route 5/5 identical to ws/base, walk 789476 px; quitgate fixed-term and real-close exit 0.

## b3 status (12-09, worker M10): real back attack, Auto pill, L/R ready queue on 1.1.3

Changed: src/v113/script113.c + hooks113.c (test-only `--force-back FRAME`: call hook at GameClass::Rand entry 0xca629, r1 = n; the two Rand(256) of the battle start from clock frame FRAME return 255 via G32_HOOK_RETURN; nothing unless given; both Rand(256) came in the same frame, as 1.2.0), src/runtime/padui.c (one FFD_PADUI_LOG line in target_side: back-attack bit and pill id; no behaviour change). cui_eng.h unchanged (7FE8/7FEC/7FF0 = 0x74e8/0x74ec/0x74f0, ptr size 4, already in from b2). Harness build/v113-probe/b3/ (bt.sh, run1/2/3.sh; FIX=many).
1. Back attack by the game's own flip (`--force-back 3500`, battle at 3600): log `force-back ... (2 of 2) at frame 3670`, then `back-attack bit 1 (BattleClass flags 0x4)` (set by the game, no poke); screen flipped (party left, enemies right, crop fb2/s.png), pill tap at x 891 (unforced 108). Enemy list: Left -> allies (pill -3), Right ignored; ally list: Right -> enemies (pill -5). Unforced control (nb2): bit 0, Left ignored on enemies, Right -> allies, taps at x 108.
2. Auto: Y in the command menu -> `battle Y = Auto on` (child[1]+0x12); the game queues the three commands itself (queue 2 -> 0 waiting within 8 frames, party attacks, "Auto Mode" pill, crop au1/b.png); the control run (au0) stays on the menu; Y again = off.
3. L/R: with 2 waiting, R,R,L,L cycle the queue ([2 0] -> [2 1] -> [2 0] -> [0 1] -> [1 2]) and the command list switches (Dusk -> Aigis, F-Ability/Red Magic lists differ; crops lr/a.png, lr/b.png). The 1.2.0 `+0x6e34` guard = 0x6408 works.
Limit: CUI_CHAR_4 stays unknown on 1.1.3, so the log's "menu character N" always reads 0 (log only; the queue ids are right).
Gates: 1.2.0 oncheck 13/13, autocheck 6/6; 1.1.3 off route 5/5 identical to ws/base, walk 789476 px; quitgate fixed-term and real-close exit 0.

## c2 status (12-09, worker M11): equipment, item/magic/ability/status/job pages, formation by keys on 1.1.3 (function only)

Changed: src/runtime/cui_eng.h 1.1.3 column (CUI_MENU_C60 = 0xbac V, CUI_MENU_C68 = 0xbb4 V; C68 was 0xbc4 = wrong, B47 row 49: target x 0xbb4), src/runtime/padui.c (inside `#ifdef FFD_V113`, itemlist_children: target mode 0 instead of 3 while g_formation, so select_sync does not tap on a focus move). 1.2.0 identical. Harness build/v113-probe/c2/sh.sh, run.sh (cursor starts on Item 0x35; Down = +1: Magic, Equipment (2), Status (3), Row = formation (4); Up: Ability, Job).
Runtime (V, controller_ui=on, keys only):
- Equipment (mode 5): A member, A slot, zones 0xa8 Optimize / 0xa9 Remove all live. Y = Optimize (ATK 41 -> 90, all slots filled), Start = Remove all (slots empty, ATK 25), A on slot opens the item list, A equips (Iron Sword back, ATK 41), B backs. The shop Equipment button (Start in the shop) was done in c1. No new ids.
- Item (mode 3): item list = the game's keypad; A on an item opens the use-on-member list (ItemFunc, 8 targets, touch-only focus frame), A uses it (Ether: Aigis MP 20 -> 49, count 5 -> 4), B back.
- Magic/Skills (mode 4): keypad (MagicFunc is C_KP as in 1.2.0): member, spell list, use-on-member list by the game keys; Cure on Aigis HP 90 -> 161, MP 49 -> 45. B back x2.
- Ability, Status, Job: keypad screens, member pick + page by A, Down/Right/B work (screens checked in crops; Job list A/B ok). No padui targets (as 1.2.0).
- Formation (Row, mode 7): 1.1.3 builds the 8 member rows as one item list (not a MenuPanel; PANEL_B0 stays CUI_UNK, unneeded), so they come through itemlist_children: 9 targets (Back zone + 8 rows, 5 visible). Before the fix a focus move tapped the member (select_sync) and swapped by itself; now A picks, Down moves the focus, A swaps (Aigis,Dusk -> Dusk,Aigis), B back to the menu.
Gates: 1.2.0 oncheck 13/13, autocheck 6/6; 1.1.3 off route 5/5 identical to ws/base, walk 789476 px; quitgate fixed-term and real-close exit 0.
NOT done (c3): world map viewer (LB/RB tabs, zoom/pan with C58..C6C: C60/C68 corrected here but not run; C10/C18 = 0xb78/0xb74 look odd vs the uniform shift, check them there), save list + Yes/No (padui_save_yn, needs a save-point fixture, inn506), X Delete 0x191, formation "same location changes rows" tap not checked.

## c3 status (12-09, worker M12): world map viewer + save list by keys on 1.1.3 (function only)

Changed: src/v113/main_win.c only (1.1.3 window host): I J K L = right stick (padui_stick2_key), right gamepad stick axes = padui_stick2, script key names stick2-up/down/left/right. Before, the 1.1.3 host never fed the right stick, so the pan did nothing. padui.c and cui_eng.h unchanged (the c2 C60/C68 values were right). 1.2.0 identical. Harness build/v113-probe/c3/sh.sh (as c2; world map opened by `--mode 3300:0x30007` on fixture world-strong, the event-0xaa path; save list = field menu Y, Up x3, A on worldmap-mac).
- World map viewer (V, controller_ui=on, keys only): list select follows focus (Down: focus list cell 1, the game's hand moves); R = tap Dungeon tab (list 1 up, focus reset), L = Town tab; Y zoom 1.0 -> 2.5 (0.5 per press), X out; stick2-right / stick2-down pan (target +0xbb4/+0xbb8 moves, clamped at 384 - zoom*384; the picture follows, crop w4_c.png); B leaves the viewer (to the field). List rows are blank on 1.1.3 as already known (CreateWorldMapPlaceList names).
- Save list (V): it is a keypad scene as on 1.2.0 (game cursor). Down moves the slot, A on an empty slot saves at once ("Save complete", save.bin written in the run dir), A on a filled slot opens "save over?" with Yes | No on one row (the game's own layout on 1.1.3); Left sends the game's Up (cursor to Yes, hand on Yes, crop s4_b.png), A writes (mtime 19:34 -> 19:35, "Save complete"). X taps zone 0x191 (Delete): log `X = tap zone 0x191`, no visible effect on empty slots (a filled slot Delete not exercised). B backs (log only).
- C10/C18 (0xb78/0xb74): NOT resolved. MenuClass dump (mode 3) shows widget pointers at +0xb78, +0xb7c, +0xb80 (4-byte pitch; 1.2.0 +0xc08/c10/c18 would be b78/b7c/b80, i.e. C10 = 0xb7c, C18 = 0xb80 by pitch), but hookmap B45 says 0xc18 -> 0xb74. Only used by padui_frameless_button, which no 1.1.3 draw hook calls yet, so no behaviour depends on it; left unchanged (look step: find a type-5 / type-7 item).
Gates: 1.1.3 off route 5/5 identical to ws/base, walk 789476 px; quitgate fixed-term and real-close exit 0. oncheck/autocheck not run (padui.c, cui_eng.h textually unchanged; temporary probe edits were reverted).

### Phase (c) function summary (c1-c3, 1.1.3, controller_ui=on, keys only)
Works: shops (buy / sell / quantity / details / equipment), config (tabs, meters, option buttons), equipment (member / slot / item, Optimize, Remove all), item / magic use-on-member, ability / status / job pages, formation swap, world map viewer (tabs, focus, zoom, pan, B), save list (slots, overwrite Yes | No by Left / Right + A, empty-slot save, X = Delete tap).
Not exercised: magic shop, formation "same location changes rows", Delete on a filled slot, Load list, name entry, card game, quick save, save-point (inn506) flow (the menu Save is the same scene), right stick on a real pad, frameless type-5/7 buttons (C10/C18), the look (hands: two hands on config meters, hand overlapping No on the Yes | No row, label widths cui_str_width = 0).

## Lb1a status (12-09, worker M): dispatch + hint bar + 6 entry hooks on 1.1.3 (partial)
- `src/runtime/ctrlui_hooks.c` is linked into v113core (FFD_V113): `rt_ctrlui` / `rt_ctrlui_pre` are renamed `rt_ctrlui113*` and take a `cui_hook_t` (1.2.0: the same `ctx_t *`, no change). `cui_eng.h` has the 1.1.3 hook API (reg / argf as soft-float bits / sp / regs_save / call_orig); `cui_site`, `cui_hook_invoke`, `cui_gfx_*` are logging placeholders until their Lb step. `cui_hook_set_lr` ORs bit 0 (Thumb): losing it crashed the caller after a nested call_orig.
- `cui_eng113.c`: 6 g32 call hooks (user data = the 1.2.0 address), installed with the padui hooks on the first switch-on only: MenuWidget::Draw 0xe93ae, JobsMenuButton::Draw 0x9db18, MemberInfoItem::Draw 0x9fca8, DrawLR 0xe5af8, DrawPlayerIconList 0xe6728, SlidePad::Draw 0xee078. `cui_hook_call_orig` = g32_call of the Thumb entry.
- ids: CUI_ITEM_MB8 (new: 0xb8 / 0xa0, MemberInfoItem row hand), B8 stays the list header flag (0xb8 / 0xa8); B9 0xa1, B4 0xa4, BATTLE_6E38 0x640c, FIELD_FBE0/E8/F0 0xd87c/80/84, GAME_172F8 0x164dc, MENU_38/44/2B4 and CAP_8 as 1.2.0.
- Hint bar: `promptbar.c` is in v113host, drawn after proto_render in main_win.c; `textbox_active` stub (0). Labels via padui_sysmsg (table GAME+0x488a4 read directly; GetSystemMessage 0xc248c does ldr table[id] then a PLT call, the strings read fine).
- Seen in lookpair: hint bar identical to 1.2.0 on mainmenu/savelist/shop/config; field Menu pill gone. NOT gone: main-menu Change / Back, shop Details / Equipment / Back, save-list Back, config Back pills. They are the MenuClass widget-table pills (padui_pill_hidden at the DrawWidget sites 0x40619c.. = Lb1b+), not JobsMenuButton::Draw. Battle pills / band need ctrlui_btl_hidden inputs (CUI_BATTLE_7C4C unknown) and the band hooks.
- Open check 7 (type-0 label alpha) not looked at yet.

## Lb1b status (12-09, worker M): item 1 done (DrawWidget zone-table pills); items 2, 3, 5 done (5 partly); item 4 open
- Mid-function site machinery (`src/v113/cui_eng113.c`): table `k_pre[]` = {1.2.0 address, 1.1.3 pc, reg map, arg map}; one g32 call hook per site at pc|1 (runs before the instruction), user data = the 1.2.0 address, calls `rt_ctrlui_pre113`. `cui_eng.h` (FFD_V113): `cui_hook_reg` / `cui_hook_arg` / `set_arg(f)` go through `g_cui_regmap` / `g_cui_argmap` (stored r+1, 0 = identity; set only around the case call); arg index >= 4 reads/writes the outgoing stack slot [sp + 4*(i-4)]. The shared case code is unchanged.
- Item 1 sites (x26 -> r5 everywhere; icon: arg 0 (s0) -> r3 bits): 0x40619c -> 0xde8a6, 0x406100 -> 0xde974, 0x406134 -> 0xde99c, 0x405f7c -> 0xdea4a, 0x406000 -> 0xdeaba. Seen in lookpair: main-menu Change/Back, shop Details/Equipment/Back, save-list Back, config Back pills gone (hint bar only), like 1.2.0.
- Gates: oncheck 13/13, autocheck 6/6, 1.1.3 off 5/5 identical + wd 789476, quitgate fixed-term / real-close exit 0. Screens still work (menu, save Yes|No, shop render fine in the lookpair runs).
- Remaining differences vs 1.2.0 (sheet): main menu is the 2-column grid with framed rows (item 4); save-list Yes|No framed? no, similar, but row layout/pitch (item 2); list row frames and scroll bar (item 5, shop shows frames and the full scroll bar); config sliders (volume bar segments differ, item 5/other); battle band/commands (later).

### Lb1b items 2, 3, 5 (12-09, worker M)
- Machinery: k_pre rows share a pc (one hook per pc; `when_r1` picks the save-list loop iteration by id); reg map targets 32..95 = frame word [sp+4*(t-32)], 96..99 = g_cui_vreg (a row `fix` fills it); arg map target 32+r = register r. Skip rows (`SKIP`): r2 gets a sentinel, the case's "x = -2000" is read back, and the hook returns the new `G32_HOOK_JUMP` (cpu.cpp: execution continues at c->r[15] = pc+4, past the Thumb bl). `cui_hook_invoke` implements ADD_WIDGET (0x10628c) and FILL_RECT (0x104a6c; 4th colour = 3rd); `cui_site` returns 0.
- Item 2 (1.2.0 -> 1.1.3): 0x3ecd50/0x3ecdb8/0x3ece20/0x3ece88 -> 0xcaaa8 (r1 = 0x4e20..0x4e23); 0x3ece8c -> 0xcaabe; 0x3ecec0 -> 0xcaae0; 0x3eebb0 -> 0xcbf20 (reg 10 -> r5); 0x3eec5c -> 0xcbf20 (arg 4 -> r5).
- Item 3: frameless rows 0x40c51c e372c, 0x40bb5c e3018, 0x40d208 e425e, 0x40d7f0 e4642, 0x40dda0 e4ade, 0x40e6ac e529a, 0x405c4c de54c, 0x405cb0 de5a2, 0x408164(+0x408238) e03ce, 0x408874 e094c, 0x409354 e12d2, 0x3ae07c 9f63a, 0x4103e0 e6d62, 0x4105a8 e6f0e, 0x40c1b4 e3568, 0x40c1cc e357e, 0x40c390 e3600, cursors 0x3ac854 9e2de, 0x3ae9f0 9fe6a, 0x417278 ec302 (identity maps); skip rows 0x40c268 e3584, 0x40c2f8 e358c, 0x40b640 e2d04, 0x40b6d0 e2d0a.
- Item 5: 0x3f4c08 -> 0xd05c8 (x20 -> [sp+0x54]); 0x3f4d6c -> 0xd0260 (x20 [sp+0x54], w22 [sp+0xac], x28 [sp+0xd0]); DrawScrollBar 0x3ea424 -> 0xc8f04 (w22 [sp+0xb8], x27 [sp+0x68], x28 [sp+0x54], w21 = vreg0 = [sp+0xbc] - caps; s1 -> r3, s3 -> [sp+4]), 0x3ea494 -> 0xc8f7e, 0x3ea50c -> 0xc9002 (s1 -> r3).
- Item 4 (main menu single list, rt_cmd_layout = enhance.c layout system: records 0x33..0x3c, window shrink, label measuring) NOT done; the rows 0x40a0bc/0x40a428 (skip, 0xe1d20/0xe1e92) and 0x40a6c8 (0xe2006) are ready to add once rt_cmd_layout works.
- Gates: oncheck 13/13, autocheck 6/6, 1.1.3 off 5/5 identical + wd 789476, quitgate both exit 0. Sheet: save Yes|No plain with hand, shop tab / row frames gone, battle list frames hidden.

### Lb1b item 4 (12-09, worker M): (A) cui_str_width + shop label centring DONE; (B) main-menu single list NOT started
- `cui_str_width` on 1.1.3 (`src/v113/cui_eng113.c`): g32_call of MtxGraphics3D::GetStringWidth 0x102dfc|1 (gfx, str), gfx = GameClass + 0x164dc (CUI_GAME_172F8), GameClass = *g_myApplet; result outside 1..399 = 0 (as rt_str_width). Widths of the Buy / Sell labels read 23 / 19 here (same call as 1.2.0's, so the same numbers feed padui).
- Shop tab labels (1.2.0 0x4081c0 / 0x4082a4 -> 0xe0444, one bl DrawString for both passes): new k_pre rows with `when_r6` (0xc8 Buy / 0xc9 Sell; new field) and a `fix` that fills vreg0 = x8 = the string table *(GC + 0x488a4), GC = ***([sp+0x44]) (e0422-e0426). `fix` now returns int (0 = skip the row, e.g. table not loaded: the first version crashed on a null table). `cui_eng.h`: CUI_SHOPBG_640 / 648 = 0x320 / 0x324 (table slots 200 / 201 x 4). The shared case in ctrlui_hooks.c is unchanged. Seen: Buy / Sell at x 727 / 877 on 1280 px, same as 1.2.0.
- Remaining on the shop: the tab hand (left, dimmed) still draws at the old x; 1.2.0 has none there (DrawShopTopCursor 0xe065c row not done).
- (B): rt_cmd_layout / layout_apply in enhance.c edit the guest layout table with 64-bit guest-pointer reads (rd64 / game_class), cmd_measure, widget_ctrl, pl_sync (MenuItemList records) and 1.2.0 widget struct offsets; it needs an engine-neutral split (cui_* accessors for the layout record table: 1.1.3 format and address still to be found by an AddWidget 0xe7b8a / 0x10628c probe with ids 0x33..0x3c) before 1.1.3 can use it. Not attempted; the rows 0x40a0bc / 0x40a428 (skip) and 0x40a6c8 (hand) stay unadded, so the main menu is still the 2-column grid and the d-pad order is unchanged.
- Gates: oncheck 13/13, autocheck 6/6, 1.1.3 off 5/5 identical to ws/base + wd 789476, lookpair mainmenu/shop run (shop: labels centred like 1.2.0), c2 8 runs no fatal, quitgate fixed-term / real-close exit 0.


### Lb1b item 4B (12-09, worker M): main-menu single list on 1.1.3, layout system shared
- New `src/runtime/cmdlay.c` / `cmdlay.h` (compiled for both engines; v113core adds it with FFD_V113): the main-menu layout block moved out of enhance.c unchanged in behaviour (g_lay table, layout_apply, layout_ctrl, cmd_rects, widget_ctrl, cmd_measure, pl_note / pl_sync, scope / member scope, hold logic, rt_cmd_layout). Engine access only via cui_*: LAYOUT_TAB = CUI_GAME_4DE60 (0x4de60 / 0x488dc), message table CUI_GAME_4DE00 with cui_ptr_size entries, MenuClass CUI_GAME_MENU + CUI_MENU_ZONES (+ CUI_ZONE_X/Y/W/H, STRIDE), item CUI_ITEM_8 / 28 / 30 / AC / B0, string width cui_str_width; new `cui_cur_hook()` (1.2.0 ctx_current, 1.1.3 `proto_ctx()` = the render-thread g32). enhance.c keeps save / cfgbody / name layouts and the anchor / widget resync and calls cmdlay_sync(dx, ctrlui_active()).
- enhance113.c: its own g_lay / layout_apply / layout_scope removed (the 1.2.0 table, incl. 0x2a and the member rows, now also serves widescreen P3); hooks AddItem 0xe9439 (list note: lr 0xd2c1c = party list, 0xd2d50 = member-pick list), DrawMainMenu, InitMenuItemCtrl and the new DrawMemberInfo 0xcc554 (4 register args) are installed with widescreen off too; frame_begin syncs the layout with widescreen off.
- k_pre rows: 0x40a0bc -> 0xe1d20, 0x40a428 -> 0xe1e92 (SKIP), 0x40a6c8 -> 0xe2006 (hand).
- Seen in lookpair mainmenu: one text column Job..Save, hand on the focused entry, window sized to the widest label, like 1.2.0.
- Gates: oncheck 13/13, autocheck 6/6, 1.1.3 off 5/5 identical to ws/base + wd 789476, c2 run 0 fatal, quitgate fixed-term / real-close see report.
- Not checked: the d-pad order with controller_ui on (c2 runs the grid look), widescreen 16:9 shot, lookpair -s. Known unrelated: fix_scrollbar in cui_eng113.c has no return statement (warning).


## Lb3 status (12-09, worker M): config sliders + shop tab hand on 1.1.3 (look)

Changed: src/v113/cui_eng113.c (k_pre rows), src/runtime/ctrlui_hooks.c case 0x418c38 (FFD_V113 branches only: 1.1.3 keeps h and the colours in the stack words [sp..sp+0x10], saved before the segment loop and put back after; the 1.2.0 `[sp]` colour writes stay for 1.2.0). Hooks added (maps: reg 20 -> r5 means the widget; arg identity = r0..r3 / [sp+4(i-4)]):
- 0x418c38 -> 0xed7c0 slider segments (reg {20,r5}; FillRect via cui_hook_invoke, the game's own call moved off screen by x = -2000 in r1). cui_site(SLIDER_SEG) stays 0 on 1.1.3: the nested g32_call has its own return address, not needed.
- 0x418c74 -> 0xed814 thumb icon (arg 0 float -> r3 bits); 0x418ca8 -> 0xed844 thumb frame (arg 3 = r3).
- 0x407d88 -> 0xe065c DrawShopTopCursor tab hand (x = r1).
Not added: page-0 rows 0x3f84e0 / 0x3f8538 / 0x3f8584 / 0x3f876c / 0x3f8824 (the c1 InitMenuItemCtrl hooks already do them, same effect; left as is). Page tabs 1/2/3 and options text needed no change (hidden / plain already by the existing hooks); one hand on the meter row (matches 1.2.0 position within 3 px).
Checked: lookpair config + shop (segments, plain options, tabs hidden, one hand; shop tab hand gone); config by keys (build/v113-probe/Lb3/cfg.sh: BGM 100 -> 90 -> 80, minimap Off by A, R / L pages, B back). Remaining differences: the game's own background below the rows (1.1.3 has a plain panel, 1.2.0 the window ends after row 3), shop scroll bar art, "6Slow" label overlap on config page 2 (game's own layout, unchecked vs 1.2.0).

## Lb4 status (12-09, worker M): battle band on 1.1.3 (look; items a, b done, c partly)

Changed: `src/v113/cui_eng113.c` (5 entry hooks in `k_look`, 27 new `k_pre` rows, `cui_gfx_matrix` / `cui_gfx_translate` = MtxGraphics3D Push 0x725a1 / Translate 0x72679 / Pop 0x725dd, `cui_hook_invoke` NEW / BUTTON_CTOR / ADD_ITEM / DRAW_ENEMY_PARAM, `fix_cmdarrow`), `src/runtime/cui_eng.h` (1.1.3 ids: BATTLE_6E50/58/60 = 0x6418/0x641c/0x6420, 7C4C = 0x7200, ITEM_D8/DC = 0xc0/0xc4, WHO_8 = 8, GOT slot 0x289750 for g_ActivePartyCount (reads 5, so the loader fills it); new `CUI_TGT_MENU_SLOT` 0x20 / 0x30 and `CUI_BTN_SIZE` 0xc0 / 0xb0), `src/runtime/ctrlui_hooks.c` (1.2.0-identical refactors: target_tab menu slot / pill size, FFD_V113 ctor branch with the 9-arg stack layout, the 0x38555c invoke reads the mapped regs 20 / 19), `tools/v113/lookpair.sh` (new `config2`).
- Entry hooks (g32 call hooks, 1.2.0 address as user data): 0x37ba38 -> 0x79a60, 0x3776b8 -> 0x76ee4, 0x386f3c -> 0x8103c, 0x3f3a04 -> 0xcf104, 0x397850 -> 0x8ee4c. `cui_hook_call_orig` now passes 8 args (r0-r3 + 4 stack words). Like 1.2.0 they are idle: `band_up()` is 0 (no prompt bar in battle).
- k_pre rows (1.2.0 -> 1.1.3): 0x388648 0x82606, 0x387bbc 0x81b9e, 0x385278 0x7fb1a, 0x38527c 0x7fb1e, 0x3886a0 0x82664, 0x3880c4 0x820f2, 0x387f48 0x81fc0, 0x38778c 0x81858, 0x3877dc 0x81880, 0x387898 0x81924, 0x387ffc 0x8203e, 0x38869c 0x82660, 0x388700 0x826a4, 0x388724 0x826c0, 0x394034 0x8beb0 (x19 [sp+0x18], x21 r4), 0x3940c4 0x8bf14 (fix: only when r1 == *(BC+0x6420)), 0x38555c 0x7fd3e (x20 r5, x19 r4), 0x3f50b8 0xd0794 / 0x3f5118 0xd07f4 (x20 [sp+0x54], arg0 -> r3), gauges 0x388368 0x8234a (arg0 -> r3), 0x3884e4 0x824c6, 0x388520 0x824f8, 0x3885bc 0x82578, 0x388614 0x825c8, 0x3971e8 0x8e944 (x21 r5).
- Not done: SetTouchRect 0x37f984 (0x7be7e already hooked by enhance113.c, touch hit rects only, no look effect); the docked list's window + selection bar (0x3f4980 list Draw entry, not in the Lb4 row list) so the command / target list has no frame and the focused-row bar; `ctrlui_btl_hidden` pills were not looked at separately (the Back pill does not show in lookpair battlecmd / battletgt).
- Seen (lookpair battlecmd / battletgt): band enemy | party (5 rows, hand-less) | commands at the 1.2.0 positions and sizes, name pill above the command list with the L / R arrows, gauge bars. Differences left: the command list window frame + highlight bar (above), 1.1.3 starts on Dusk, 1.2.0 on Aigis (fixture timing), side-border art of 1.2.0's widescreen frame.
- Config page 2 "6Slow" label overlap: `lookpair.sh config2`: 1.2.0 shows the same overlap, so it is game art.
- Gates: oncheck 13/13, autocheck 6/6, 1.1.3 off 5/5 identical + wd 789476, battle by keys (build/v113-probe/Lb4/key.sh: Attack, target hand, B back, Right / Left, A A, fight won to the result screen; no fatal), quitgate fixed-term / real-close exit 0.

## Lb4c / Lb5 status (12-09, worker M)

Changed: `src/v113/cui_eng113.c` (k_pre rows 0x3f4980 -> 0xcff30 [list Draw entry, this r0 / gfx r1], 0x3f4f8c -> 0xd062a [after-rows; shares the pc with padui's `hk_listhand`, which now calls `hk_pre` itself and the install loop skips that pc], 0x3dbd20 -> 0xbe572 [TOUCH TO START: arg 3 -> stack slot 4 = [sp,#0]], 0x40a310 -> 0xe1de8 [tap hint, y = r3]; `cui_hook_invoke` RESET_SCISSOR = thunk 0x102ddc, DRAW_WINDOW = GameClass::DrawWindow 0xc2c11 with 7 args), `src/runtime/ctrlui_hooks.c` (1.2.0-identical: `list_sel_bar` reads x / y / w / h through `cui_hook_arg`, so 1.1.3 gets w / h from the stack).
- Lb4c: the docked command / target list now has its window frame and the focused-row bar (lookpair battlecmd / battletgt). The case is a pre hook at the list Draw entry, not an entry hook (an entry hook goes to `rt_ctrlui113`, which has no such case).
- Lb5: "TOUCH TO START" is hidden in controller mode (title shot at frame 1880: on = no text + A chip, off = text); the title after Start matches 1.2.0 (the thin separators / lower hand seen earlier came from the old fixture timing: none left in the pair).
- Not done: SetTouchRect 0x37f984 -> 0x7be7e: enhance113.c already owns that pc (`hk_touchrect`, one hook per pc) and the case reads four float args (r1, r2, r3, [sp,#0]) but a k_pre row maps only 3 arg pairs. Needs: a 4th arg pair in `pre_site_t` (all rows) plus a dispatch from `hk_touchrect` into `hk_pre` like `hk_listhand`. Touch hit rects only; no click test done.
- Gates: oncheck 13/13, autocheck 6/6; 1.1.3 off 5/5 identical to ws/base, wd 789476; battle by keys won, 0 fatal; quitgate fixed-term / real-close exit 0.
- Remaining differences (lookpair): title / field / mainmenu / yn / savelist / shop / config / config2: none visible besides the 1.2.0 widescreen side-border art. battlecmd / battletgt: 1.1.3 starts on Dusk (1.2.0 Aigis, fixture timing), command names differ (class), window tint slightly more purple on 1.1.3 vs darker blue, border art.

## SetTouchRect status (12-09, worker M)

Changed: `src/v113/cui_eng113.c` (`pre_site_t.arg` has 4 pairs; a zero-filled pair {0, 0} = identity = end, so rows written with 3 pairs stay valid; k_pre row 0x37f984 -> 0x7be7e
with args 0..3 -> r1, r2, r3, stack slot 4 = [sp,#0]; `cui113_pre_at(c, pc)` runs the k_pre rows of a pc another hook owns), `src/v113/enhance113.c` (`hk_touchrect` calls
`cui113_pre_at` after its widescreen edit, on both paths, the 1.2.0 order rt_enhance_pre -> rt_ctrlui_pre; `g_enh113_touchrect` = it is installed. With widescreen off it is not,
and the k_pre install loop hooks 0x7be7f itself). No shared file changed.
- When it runs: 1.1.3 calls SetTouchRect (through the PLT veneer 0x10234c; callers SelectTargetExec 0x8b68c / 0x8b6a4 / 0x8b750, BattleMenuMain 0x8c618 / 0x8c632 / 0x8ca88 /
  0x8cfb6, BattleMenuEquipChange 0x8d4e0, CalcPlayerIconTapIndex 0xdc844) only while a touch is hit-tested on the field, not for taps on the list rows. Logged (temp debug, removed):
  4:3 `0 0 498 384` kept (the case only trims a widened rect, x + w in 600..700, as on 1.2.0), `498 274 142 110 -> x -3000`; 16:9 / 21:9 at 1280x720 (dx 22):
  `-22 0 542 384` kept, `520 274 -> -3000`; 21:9 at 1680x720 (dx 128): `-128 0 754 384 -> w 651` (ends at slot 3, x 523), `626 274 -> -3000`.
- Clicks in controller look (bt.sh, town500, widescreen off): Attack (1071, 538) -> SelectTargetExec, Item (1071, 614) -> BattleMenuItem, target screen Back (1105, 52) ->
  BattleMenuMain, Goblin 2 sprite (370, 380) -> hand + list row on Goblin 2. Same tap on 1.2.0 (scene.sh --tap) = the same result (pair: hand on Goblin 2 in both).
  A tap on target list row 2 (1071, 615) does not move the cursor on either version (parity, not a port gap).
- Gates: 1.1.3 off route 5/5 identical to ws/base, wd 789476; quitgate fixed-term / real-close exit 0. oncheck / autocheck / RP5 not run: no shared or 1.2.0 file changed.

## Battle look pair, same member (12-09, worker M)

`tools/v113/lookpair.sh` battlecmd / battletgt: 1.1.3 has every gauge full at the battle start and gives the first turn to Dusk (1.2.0: Aigis). One R (ready queue) at 3900 puts 1.1.3
on Aigis; the shots move to 4100 / 4200, before the goblins' first attack (a "0" pops at ~4300). Both pairs now start on Aigis with the same commands (Attack, Battle Arts, Red Magic,
Item, Defend) and the same target list. Sheet: build/v113-look/sheet-1209-q2.png.
- Remaining difference: the 1.2.0 side-border art only.
- The lower-right mark of the command window (gold on 1.2.0, dark green on 1.1.3 in the first pair) is NOT a port gap: it animates between two images on both versions
  (8 shots 10 frames apart each: 1.2.0 gold at 2200 / 2230 / 2260, 1.1.3 gold at 4110 / 4120 / 4150). The pair caught different phases; battlecmd now shoots 1.1.3 at
  4110 and the 4x crop matches 1.2.0. B50 check 7 (type-0 button label alpha) stays open; it is not this mark.

## Phase (d) 1: name entry (12-10, worker M)

Changed: `src/v113/jni32.c` (createEditText / isEditTextExec / getEditText = the 1.2.0 jni.c protocol: with a host box (`jni_edit_open`) the box is open,
isEditTextExec 1, until `jni_edit_close`; without one, the headless proto keeps the old stub "Sol" / FFD_NAME, so the route gates stay identical),
`src/v113/main_win.c` (links the shared `src/host/textbox.c` unchanged: SDL text input, keys Backspace / Enter / Esc / arrows, clicks, drawn under the hint
bar; pad buttons reach it through padui_modal with the controller UI on, directly in touch mode), `src/v113/CMakeLists.txt` (textbox.c in v113host),
`src/v113/cui_eng113.c` (k_pre row 0x401d8c -> 0xdb424, w8 -> r0: the one fake touch per entry that opens the box), SHARED `src/runtime/cmdlay.c` /
`cmdlay.h` / `src/runtime/enhance.c` (enhance.c `layout_name` moved unchanged to `cmdlay_name()`, engine access through cui_eng.h; 1.1.3 enhance113
`layout_sync` calls it before cmdlay_sync, the 1.2.0 order). Without the move, 1.1.3's controller-mode name screen had the portrait / name line at the
game's own place (right of centre) instead of 1.2.0's centred column.
- Pair (town500, `--field-mode 1250:0x30003` / `--mode 3500:0x30003`, controller_ui=on, 1280x720): the box opens by itself on both (`createEditText("", 6): text box
  open`), same keyboard / hint line / layout; right, A, Start -> `text box OK -> "B"` on both; the closed screen (name B, portrait column, Reset | Accept row with the
  hand on Accept) matches 1.2.0.
- Gates: oncheck 13/13, autocheck 6/6; 1.1.3 off route 5/5 identical to ws/base, wd 789476; quitgate fixed-term / real-close exit 0; RP5 gate 9/9 IDENTICAL + cui-on 5/5 IDENT (APKs 00:07:57 / 00:07:58 after the 00:07:48 commit).

## Phase (d) 2: card game by keys (12-10, worker M). No code change.

The B36 d-pad path (padui.c CX_FIELD, FieldClass+0xe46c > 0 -> one held d-pad bit) is shared and already carries the 1.1.3 offset (CUI_FIELD_E46C = 0xc354).
Harness build/v113-probe/d2/cd.sh (town500 resumed by keys, `--map 3500:350:10:10:0:7`, `--var 3900:1:40:1000`; a var write at the map-change frame is lost).
- 1.1.3, controller_ui=on: the bet list takes the keys (hand on Ten coins, hint A Select / B Leave), A bets (coins 1000 -> 990), A on "Start", then right, right,
  down moves the hand to column 3 row 2 and A flips that card. 1.2.0 with the same keys (scene.sh, map at 1250): the same card, flipped. The face differs (shuffle = RNG).

## Phase (d) 3: Help -> Controls page + scroll-bar track fix (12-10, worker M)

Changed (src/v113 only): `main_win.c` calls the shared `controls_page_draw` after `promptbar_draw` (as main_sdl.c; it sets `padui_controls_open`), `CMakeLists.txt`
links `src/host/controls_page.c` unchanged, `cui_eng113.c` `pre_site_t.reg` has 4 pairs too ({0, 0} = end) and the DrawScrollBar track row 0x3ea424 maps
w21 -> vreg0 (`{21, 96}`). Before, w21 had no pair (3 were taken by 22 / 27 / 28), read 0, and every 1.1.3 scroll bar in controller look had a track only
as tall as the two caps (Help list, shop list: thumb over the window, no dark track below it).
- Pair (title -> Help by keys; oncheck's help route): list, Up to the host "Controls" row, A opens the page: same rows, glyphs and Back hint on both.
  Scroll-bar crop of the Help list now matches 1.2.0 (full dark track, grey thumb). 1.1.3 controller_ui=off had the full track already.
- Full lookpair (10 screens): all pairs match except the 1.2.0 border art; sheet build/v113-look/sheet-1210-d.png.
- Gates: 1.1.3 off route 5/5 identical, wd 789476; quitgate fixed-term / real-close exit 0. No shared file changed (no oncheck / RP5 needed).

## Phase (d) 4: compact 6-row save list contents + config body (12-10, worker M)

Changed: SHARED `src/runtime/cmdlay.c` / `cmdlay.h` / `src/runtime/enhance.c` (enhance.c `save_rec` + `layout_save` + `layout_cfgbody` moved unchanged to `cmdlay_save(on)` /
`cmdlay_cfgbody()`, engine access via cui_eng.h, CUI_MENU_28 for the config page), `src/v113/enhance113.c` (`layout_sync` = cmdlay_save(rt_save_compact()),
cmdlay_cfgbody, cmdlay_name, cmdlay_sync: the 1.2.0 order).
- Before: 1.1.3's compact list had the 6 rows (pitch 44, rows 5 / 6) but each slot drew its contents with the game's 88-high layout (4 lines, JLV, three party
  sprites), so the slots overlapped. Now the slot records 0x120..0x138 get the 1.2.0 two-line layout: the pair (save-filled, field mode 0x30005, top and after 4 downs)
  matches 1.2.0 row for row.
- Config page 0: the body record 0x19a now ends one row earlier in controller mode, as on 1.2.0. The "empty lower panel" listed as game art in M-HANDOFF-1209e was
  this missing patch.
- Gates: oncheck 13/13, autocheck 6/6; 1.1.3 off route 5/5 identical, wd 789476; quitgate exit 0 both; RP5 gate 9/9 IDENTICAL + cui-on 5/5 IDENT (APKs 00:38:33 after the 00:38:25 commit).

## Phase (d) 5: battle results, dialogs, quick save (12-10, worker M). No code change.

- Battle results (job-battle, `--battle`, Y = Auto): the Gil / EXP / AP and NEXT / EXP / AP panels, the Auto chip and the party rows match 1.2.0 (gauges differ by ATB timing).
- Dialog + quick save (jobs-all, main menu by keys, six downs to Quick Save, A): the WARNING Yes | No dialog (DialogDraw) matches 1.2.0 (text, hand on No, no hint bar);
  A = No returns to the menu with the hand on Quick Save, hint bar back, on both.
- Phase (d) is complete: name entry, card game, Help Controls, compact save list (+ config body), battle results, dialogs. Formation and the world-map viewer were phase (c).

## Docked list taps (ORCH queue 12-10 item 1): no bug; 21:9 band bleed fixed on 1.1.3 (12-10, worker M)

- The "target list row 2 takes no tap" report (SetTouchRect status above) was a test error: the tap went to y 615 px = 328 units, the empty third row. Docked rows
  are at 275 + 21k (row 2 centre 306 = 575 px). With the right y, on BOTH versions at 4:3 (1280x720), 16:9 (1280x720) and 21:9 (1680x720): tap Attack -> target
  select, tap row 2 -> the hand moves to Goblin 2, tap row 2 again -> the attack runs and the next member's command list comes up. No code change for taps.
  Cell rects (game units): command / target rows x 465 w 171 (4:3), 474 w 166 (16:9 at 1280), 523 w 117 (21:9 at 1680); px = box x + 1.875 u (box x 40 at 1280, 240 at 1680).
- Found on the way: at 21:9 in a 1680 window, 1.1.3 drew the band's windows with the wide-edge bleed (a translucent copy over the party window's HP / MP columns,
  a wider enemy window frame). 1.2.0 skips the bleed while `g_band_nobleed` is set (enhance.c FillRect rule and DrawWindow case); 1.1.3's `hk_drawwindow` and
  FillRect `edge_rule_ok` never read it. Both now do (src/v113/enhance113.c). The 21:9 command screen matches 1.2.0.
- Gates (src/v113 only): 1.1.3 off route 5/5 identical, wd 789476; quitgate fixed-term / real-close exit 0.
