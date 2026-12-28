# Notes on the 1.2.0 binary

## Package
- `com.square_enix.android_googleplay.ffl_gp`, versionName 1.2.0, versionCode 120, minSdk 21, targetSdk 37.
- Play splits: `base` (Java, classes.dex), `asset_pack` (`assets/main.obb`, 209 MB, magic `FFDL`),
  `config.arm64_v8a` (`lib/arm64-v8a/libjniproxy.so`), `config.en`, `config.xhdpi`.
  Older releases shipped `main.obb` inside the base APK; in 1.2.0 it moved to a Play asset pack.

## libjniproxy.so
- ELF64 AArch64 shared object, Android 21, NDK r25b, clang 14.0.6 / LLD 14.0.6,
  BuildID `bb0c7e87dea04a3ac4ed70d68217c0e4f72a8163`.
- `.symtab` is stripped, but `.dynsym` exports **3401 named functions** with mangled C++ names
  (no `-fvisibility=hidden`). Classes by exported function count: FieldClass 768, GameClass 435,
  BattleClass 407, MenuClass 162, MtxGraphics3D 131, MtxFont 30, MtxParticle 29, SoundCtrlClass 28,
  PaletteCtrlClass 28, MyLocalString 26, matrix44 25, MtxTexture 25, ... `Mtx*` = the engine layer.
  libvorbis is linked in statically (`vorbis_*`).
- JNI entry points (all on `MainActivity`): `init`, `render`, `pause`, `resume`, `quit`,
  `glrelease`, `sizeChange`, `touch`, `resetTouch`, `encode`.
- 139 imports, only:
  - OpenGL ES 1.x fixed-function (`glLoadMatrixf`, `glVertexPointer`, `glTexEnvi`, `glFogf`, ...) plus
    framebuffer objects (`glBindFramebuffer`, ...)
  - OpenSL ES (`slCreateEngine`, buffer queue, play, volume)
  - libc / libm / pthread / stdio (`fopen`/`fread`/`fseek`), `__system_property_get`, liblog
  So the host layer a recomp has to supply is small: a GLES1 emulation (or GL compatibility
  profile), an audio buffer queue, file I/O, threads, and the Java-side calls made through JNIEnv.

## Ghidra 12.2 auto-analysis (tools/ghidra-analyze.sh, 1.5 min)
- 3590 real functions (plus 2038 thunks: ~1900 PLT stubs, because exported functions with default
  visibility call each other through the PLT, and the 139 imports).
- Named: 3333 of 3590 (93%). 3145 from the demangled C++ exports, 188 plain C exports (libogg/libvorbis).
  Unnamed (`FUN_*`): 257 functions, 125 KB of the 960 KB of function bytes (13%).
- Full decompile: 3590 ok, 0 failed (`analysis/decomp/libjniproxy.c`, 6 MB, not committed).
- Ghidra loads the library at image base 0x100000; offsets in `analysis/functions.tsv` are file-relative
  (`FUN_0052542c` = offset 0x42542c).

## Recompilation (2026-12-07)
- `.eh_frame` has 3,829 FDEs covering `.text` exactly; with Ghidra's starts, exported symbols and
  mid-function branch targets the recompiler uses 3,833 functions.
- Ghidra resolves 2,157 of the 2,234 `br` instructions (most are PLT stubs); the 229 game-code jump
  tables all stay inside their functions.
- Details: [RECOMPILER.md](RECOMPILER.md).

## Field slide pad (2026-12-07, worker A gen 4)
Read from the decompile (local, not committed) and checked by running it (`FFD_HOOKS=pad`, gdb watchpoint).
- The field "d-pad" is `JobsMenuSlidePad` (`0x418ccc`..`0x4199bc`), one full-screen (640x384) item of the field's
  `MenuWidget` (`FieldClass+0xfbd8`, pad at `+0xfbe0`). With the default pad setting (`App+0x1a140` = 0) it appears
  where a finger goes down (`TouchDown` sets the centre `+0xac`), and a drag of more than 1/16 of the pad graphic
  from the centre gives a direction (`CalcDir` `0x419010`: 4 directions from the angle, magnitude out; `CalcSubDir`
  adds diagonals). Mode 2 is a fixed pad, mode 1 another variant (not checked).
- The direction only counts while the item is pressed (`+0xf`) and tracking (`+0xa3`). `MenuWidget::Update`
  (`0x4134a4`) clears pressed on a touch-panel release, so any touch up (even from another script tap) stops the
  walk. Holding still keeps walking (no new move events needed); collisions stop the player (mountains).
- `FieldClass::MoveMainProcess` (`0x3b43c4`) turns the direction into key bits: it ORs them into the held-key word
  `App+0x2c` always, and into the new-key word `App+0x30` while the touch is tracking (`TouchPanel+0x14`). Direction
  1/2/4/8 from `CalcDir` -> bits 0x20000/0x80000/0x10000/0x40000; diagonals from a table at `0x179860`. Field input
  is ignored for the first 16 ticks after a map starts (`FieldClass+0xfbd0` > 0xf). Other bits written there:
  0x100020 (confirm/tap), 0x200000 and 0x400000 (widget results 3 and 2), back key 0x400000 via `App+0x28`
  (INPUT.md).
- Keyboard/gamepad walking is done (M5 start): see the next section.

## Keyboard and gamepad walking (2026-12-07, worker A gen 5)
Read from the decompile (local) and the disassembly; checked by running it (evidence `build/m5/keys/`: `headless/`
scripted keys from the opening route, `window/` real xdotool keys in the WSLg window, `vpad/` SDL virtual gamepad).
Directions verified by the player's tile (`FFD_HOOKS=pad`): up = y-1, down = y+1, left = x-1, right = x+1.
- **The game still has a phone keypad layer.** `MainScene::Run` (`0x3f678c`) clears the raw keypad words
  `App+0x24` (held) and `App+0x28` (trigger; the back key sets 0x400000 there), then each logic tick
  `GameClass::run` (inlined `SetKeyData` `0x3d8178`) merges held = `App+0x24 | App+0x2c` and trigger =
  `App+0x28 | App+0x30` into `GameClass+0x17544` / `+0x17548` (read by `KeyState` / `KeyTrigger`; `+0x1754c` is an
  auto-repeat word, first repeat after 4 ticks, read by `KeyRepeat`) and clears `+0x2c/+0x30`. Code writing
  `+0x2c/+0x30` during tick N is seen in tick N+1. `App = *g_myApplet` (`.bss` `0x465268`), `GameClass = *App`.
- **Key bits** (old keitai layout: cursor key | numpad digit): up `0x20004` (0x20000 | "2"), down `0x80100`
  (0x80000 | "8"), left `0x10010` (0x10000 | "4"), right `0x40040` (0x40000 | "6"), select/confirm `0x100020`
  (0x100000 | "5"), back `0x400000`, `0x200000` (a second soft key; the field widget result 3 sets it).
- **Slide pad directions (checked):** `Atan2ToDeg(dx, dy)` = `atan2f(dx, dy)` in degrees, so 0 = finger below
  the centre, 90 = right, 180 = up; `CalcDir` (`0x419010`) rounds up (`fcvtps`), and returns **1 up** (135..224),
  **2 down** (316..44), **4 left** (225..315), **8 right** (45..134), magnitude = distance / (pad size / `+0xb8`).
  `CalcSubDir` (`0x4199bc`) returns the diagonal sector: 10 = down|right (20..70), 9 = up|right (110..160),
  5 = up|left (200..250), 6 = down|left (290..340), else 0. `MoveMainProcess` maps 1/2/4/8 to held bits
  0x20000/0x80000/0x10000/0x40000 (table `0x79860`), i.e. up/down/left/right as above.
- **How the player walks** (`FieldClass::MoveCharaControl` `0x3b780c`): the map is a tile grid with 4 move
  directions. Pad path: magnitude below 0.05 (iPad/pad mode 1: 0.005) = no input; the main direction is tried
  (`SetMoveCharaControlParam`); if a diagonal sector is set and the main move is blocked, the other half of the
  diagonal is tried (corner slide, table `0x79840`); magnitude at most 0.075 = nothing, at most 0.15 = turn on
  the spot (command + 0x10), above = walk; `SetCharaCommand(..., true)`. Keypad path (only when `CalcDir` gives
  0): first held of 0x20000/0x80000/0x10000/0x40000, no corner slide, `SetCharaCommand(..., false)` (speed from
  the saved speed field instead of the default) and `MoveCharaActiveHit` (walking into an NPC queues an
  "active hit" trigger). So the two paths do not feel the same.
- **What the host does:** `src/runtime/keys.c` answers `CalcDir`/`CalcSubDir` through the generator's
  `HOST_OVERRIDES` while a direction key or the stick is held and no finger is on the pad (`pad+0xf` = 0): it
  builds a vector, runs the same angle sectors and returns the direction with magnitude 1 (keys); the stick
  gives 0.1 (turn on the spot) from its 0.25 dead zone up to 0.6 tilt and 1.0 (walk) above, because the magnitude
  only selects a zone (no analog speed). So keys and stick take the touch path exactly: same speed (one tile per
  ~9.5 frames = ~5 logic ticks, measured for keys and a finger), corner slide, turn on the spot. Two keys = a diagonal: the newer key is the main direction
  (40 degrees off its axis), the older one the slide. Opposite keys: the newer wins. A finger on the pad always wins.
- **Release step:** `MoveMainProcess` writes the held direction bit for the next tick, so the tick after a release
  (CalcDir now 0) takes the keypad path once: one more tile after letting go, also after a turn-only tilt (seen:
  stick turn-only tilt held 30 frames without moving, released at frame 1323, one step at 1331, `vpad/log.txt`). A
  finger runs the same code, so it should do the same (not checked separately).
- **Confirm** (Enter, gamepad south): `App+0x2c |= 0x100020` (held) and `App+0x30 |= 0x100020` (trigger), exactly
  what `MoveMainProcess` writes for a tap on the field widget. Both are needed: script waits (`KEY_INPUT`,
  `SetTriggerKeyPush` over `ObservedKeyStates`) read the held word via `KeyState`, the message windows
  (`MoveMessage`, `MoveSentence`) read `KeyTrigger(0x1f03fe)`. A trigger-only first try paged nothing; with both, confirm
  keys every 40 frames page the opening through the same nine map loads as taps, within 3 frames. Sent only in
  scene 3 (field) with no MenuClass (`GameClass+0x34460`), dialog (`+0x4def0`), purchase (`+0x4d968`) or save
  scene (`+0x4e0c8`) open; otherwise logged and dropped.
- **Back** (Escape, gamepad east) = the Android back key (INPUT.md); only while the game assigns the button.
- **Menus and battle with keys/gamepad:** built 12-07 (gen 7), see the next section.

## Gamepad UI (2026-12-07, worker A gen 7; owner option 1 "native keypad cursor")
`src/runtime/padui.c`. Hosts map their keys/buttons to PB_* buttons (`padui_button`, `padui_stick`); every logic tick
padui decides what the screen is and turns the presses into either the game's own keypad bits or taps.

| Input | Keyboard | Gamepad |
|---|---|---|
| directions | arrows, WASD | d-pad, left stick (as a d-pad in menus: 0.5 on / 0.35 off) |
| A (confirm) | Enter, Z | south (A) |
| B (cancel; field: main menu) | Escape, X (Android: back) | east (B) |
| X (secondary softkey 0x200000) | C | west (X) |
| L / R (previous / next member; battle L: next waiting character; shop Buy / Sell; Item Use / Discard) | Q / E | L1 / R1 |
| Start (cancel / menu; shop: Equipment; Item: Organize) | | Start |

- **Tick sync:** Java `getKeyEvent` is called once per 30 Hz logic tick (`MainScene::Run`), so jni.c calls
  `padui_tick()` there. `padui_frame()` runs before every render and acts once per new tick: it ORs a one-tick
  pulse into `App+0x30` (trigger) and, for the field confirm, `App+0x2c` (held); `SetKeyData` (inlined in
  `GameClass::run`) merges them in the next tick and clears them. Direction repeat is the host's: at once, after 15
  ticks, then every 5 (no held bits in menus: a held single key makes `KeyRepeat` fire every tick). A direction held
  across a screen change does not repeat until released.
- **Which screen:** the generator's `HOST_OBSERVE` calls `rt_observe` at the entry of `MenuWidget::Update`
  (`0x4134a4`) with the widget (x0) and the return address (x30); padui maps the caller to a function (table in
  padui.c) and keeps the widgets live in the last tick. Touch-only callers: `TitleScene`, `DialogExec`,
  `MoveMessageSelect`, `MoveConnectCertify`, `BattleMenuMain/Skill/Item/EquipChange`, `StartBattleMenuSkill`,
  `SelectTargetExec`, `ConfigFunc`, `ExecWorldMap`, `PurchaseScene::Exec`, `PasswordScene::Exec`, and MenuClass
  modes 7 (formation), 8 (config), 0xf (name entry), 0x10 (world map). `BattleMain`'s own panel counts only with a
  battle menu up. Keypad: `MoveMainProcess` (field), `SaveSceneExec`, `MenuFunc` and the other menu modes.
  Scene from `GameClass+0x175f8`. Script tags: `scene<n>` on scene changes, and the first touch-only function name
  when its screen appears (`BattleMenuMain+20`, `SelectTargetExec+5`, `DialogExec+10`...).
- **Field** (scene 3, nothing open): directions walk (keys.c); A = 0x100020 held + trigger; B / Start = 0x400000
  (opens the main menu, as the game's own Menu button); X does nothing (0x200000 would open the save menu).
- **Keypad screens** (menus, save list, shops, help, button-less dialogs, title "press start", battle waits):
  directions / A / B / X / L / R = 0x20000 0x80000 0x10000 0x40000 / 0x100020 / 0x400000 / 0x200000 / 0x82 / 0x208
  as trigger pulses. In battle without a menu: A = 0x100020 (message waits read `KeyRepeat(0x100000)`), B, L only;
  bit 0 is never sent. **Main menu grid:** the 10 entries are drawn 2 x 5 but `MenuSelectFunc` steps them as one
  wrapping list (up -1, down +1, left/right unused), so in that state (MenuClass mode 0, `+0x40` = 0) left/right
  send one up/down step and up/down send two (over two ticks). **Save-scene Yes/No** (`SaveSceneExec` mode 10,
  resume/load/save confirm): keypad-driven (`GameClass+0x4e0f8` 0 Yes / 1 No, default **No**, up/down toggles, A
  takes it) but Android draws no cursor, so the host draws its frame on the matching MenuClass zone (0x142 / 0x143).
- **Touch-only screens:** focus targets = the live widgets' items that are active, touchable and visible
  (`MenuItem +0xc/+0x14/+0xd`, rect `+0x28..+0x34` in 640x384 space), expanded: `JobsMenuListControl` (TouchDown
  `0x3f4278`) into its cells (columns `+0xa8`, count `+0xc0`, cell size `+0xd0/+0xd4`, scroll `+0x50/+0x54`,
  selection `+0xf8`, mode `+0x18`: 0 = a tap confirms, 1/2 = the first tap selects, a tap on the selection confirms),
  formation's party panel into its 8 member items (array at `+0xb0`), MenuPanel children; plus MenuClass's own touch
  zones (`MenuClass::MoveWidget` `0x3fa9d4`: 32 entries of 0x18 at `MenuClass+0x8a4` = id, x, y, w, h, flags; a
  release over one puts its id in `MenuClass+0xba8`) in the menu modes above. Dropped: the slide pad, scroll bars,
  full-screen catch areas, items that only frame other targets (config rows). Rects are clipped to the screen.
  D-pad: inside a list the grid step (scrolling with `SetViewEnableItemID` `0x3f5344` when needed), else the nearest
  target in that direction (distance along + 2 x across). Moving inside a select-first list (mode 1/2: battle
  targets, battle skills) also moves the list's own selection (`+0xf8`, cursor SE, scroll), as the game's own swipe
  code does, so the game draws its cursor/target hand there and one A confirms. A = a tap at the target's centre
  (down now, up two ticks later; surface = the game's letterbox `SetViewPort`). Battle: `BattleMain`'s slide-out
  panel (item 100, bottom right) is split into its sub-items (array at `+0xb0`: handle, AUTO, PAUSE, ESCAPE, rects
  relative to the panel); while the PAUSE box is up (`BattleClass` = `GameClass+0x44d80`, state `+0x6de8` = 5,
  `BattleScene` resumes on any touch release) A taps the screen centre. Config sliders
  (`JobsMenuHolizontalBar`, value `+0xa8` of `+0xa4`): left/right step 10% and tap to commit. Default focus: name
  entry OK (zone 0x163), else a list's selection, else its first cell, else the top-left target. The frame is one
  RGBA overlay (`gl1_overlay_rgba`): 2 px light line with a 1 px dark edge. Mouse / script touches hide it until the
  next pad press (that first press only shows it).
- **Checked (headless script keys and the window's SDL virtual gamepad, fixture or New Game):** title menu (frame,
  two A = select + start), resume Yes/No, "Load complete" dialog (keypad A), main menu grid, Item (2-column grid),
  Magic (member select + list), Equip (slots), Ability, Job, Status/Row (formation pick, swap), Config (sliders,
  option buttons, page tabs, Back), Quick Save dialog (Yes/No frame, B = No), save list (File1..3), story text
  paging, name entry (frame on OK), tutorial battle, random battles (command list, L = next character, skill
  list, enemy and party target lists, the AUTO/PAUSE/ESCAPE panel, pause and resume), battle result, field B/Start
  menu. New Game to the world map with only A
  presses (+ one back for the help screen). Evidence in `build/padui/`.
- **Gen 8 (12-07): towns, shops, items, name keyboard** (fixtures `town500-33-33`, `town500-potions`, README):
  - **Inn YES_NO** (`MoveMessageSelect`, select-first list mode 2): frame on Yes (the game's hand is there too),
    d-pad moves both, A = stay. DIVERGE uses the same widget (not met yet).
  - **Shops** (MenuClass mode 13, Armorer + Sundries checked): the lists, quantity (left/right 1, up/down 10), Details
    (X) and the "Not enough gil" message are keypad. Touch-only extras now on buttons: **L / R = Buy / Sell tab**
    (zones 0x2710 / 0x2711), **Start = Equipment** (0x18c, opens the Equip menu). B leaves the shop.
    The game has no keypad path to the Sell tab (docs/decomp/TRIGGERS.md "Shops": only a touch sets `MenuClass+0xba8`
    = 0x2711), so R is the only pad way in. The Sell list itself (`ShopFuncItemSealSelect`, a 2-column grid), its
    count screen (as Buy's: left/right 1, up/down 10) and the accept are keypad. Checked 12-07 (gen 10, M's fixtures, headless
    pad keys, `build/gen10/sell/`): Sundries: buy a Potion (30), R, Ether x2 sold for 1500 (= 2 x 1500 / 2; gil
    19970 → 21470, Ethers 5 → 3), the list shows "Sell 15" for a Potion; Armorer: R, right/down to Tent, sold for 100
    (half of 200), L / R / L flip the tabs; with no items (fixture edited to an empty bag) the game greys the Sell tab
    and R does nothing. On the count screens the tab zones are gone, so L / R send the keypad L/R bits, which the shop ignores.
  - **Item menu** (mode 3): **L / R = Use / Discard** (zones 0x93 / 0x95), **Start = Organize** (0x94). Using an item
    on a member is touch only: `ItemFunc`'s only widget is a `JobsMenuItemListControl` (TouchDown `0x3f583c`;
    children array `+0xb0`, count `+0xac`, rects relative to the list + scroll `+0x50`; first tap selects, `+0xec` =
    selection; a tap on the selection uses). `ItemFunc` is a touch-only caller now: the frame walks the members and,
    when it lands on one that is not the selection, padui taps it once (select only) so the game's hand follows;
    then A uses the item. Writing `+0xec` / `SetActiveItem` alone does not move `ItemFunc`'s hand. The battle's
    slide-out panel is a `JobsMenuItemListControl` too (keeps its own handling, checked first).
  - **Two-button dialogs** (`DialogExec`, "Really discard?", quick save ...) start on **No** (id 2), like the save
    scene's own keypad Yes/No.
  - **Battle item list** with Potions: Item command → list (select-first, frame on the selection) → party target
    list → A: Potion used on Diana (+100 shown).
  - **World map viewer** (MenuClass mode 0x10, `ExecWorldMap`; only the event command 0xaa opens it, tested with
    `--field-mode 0x30007`): Town/Dungeon tabs, place list (select-first: the map hand follows), Back; B closes.
    Its list rows are blank here: `CreateWorldMapPlaceList` asks `GetSystemMessage(0)` for each place (the map 1
    place events carry name id 0 in this scenario), not a port issue as far as checked (no RP5 reference).
  - **Name entry keyboard:** the name field is a focus stop of its own (`NameInputFunc` `0x401c50` opens the text
    box on any tap that is not on Reset 0x162 / Accept 0x163; host target at 444,56 136x28). A there opens the
    window's text box with an on-screen keyboard (textbox.c): 10 x 3 characters in three pages (ABC, abc, 123 +
    punctuation) and Page / Space / Del / Cancel / OK keys. While it is open `padui_modal` takes every pulse
    (directions auto-repeat): d-pad/stick move (wrap), A types, X deletes, L / R page, Start = OK, B = Cancel. Typing
    on a keyboard still works; arrows move the grid, Enter = OK, Esc = Cancel, clicks press keys. The 6 UTF-16 limit
    holds (the first key replaces the selected default). Checked headless (`FFD_TEXTBOX=1`, script keys) and in the
    window through the SDL virtual gamepad ("Uvwwww" at 6/6, X → "Uvwww", Start → the game shows it).
- **Gen 11 (12-07): story choices** (`MoveMessageSelect`, script opcodes YES_NO 0x3b and DIVERGE 0x3c, one select-first
  list): checked by pad on the inn at map 505 (event 2, YES_NO "Would you like to rest?") and the Moogle at map 902
  (event 3, DIVERGE Weapons / Armor / Sundries / Leave, each opening its shop), headless script keys and the WSLg window
  through the SDL virtual gamepad (fixtures `yesno505`, `div902`: `--map` + saveedit as M's `mkfixtures.py _at_map`;
  `build/gen11/`). The frame starts on the game's own hand (the first option), up/down move both, A takes the
  option. **B does nothing there, as in the game:** `MoveMessageSelect` reads no keys (only the widget's result), and
  the cancel is the script's own last option (No, Leave); the 0x400000 pulse B sends is ignored and opens no menu.
  Fixed: a touch-only screen that comes back now starts from its default focus again (the YES_NO list is reused at
  the same address, so a focus left on No from the last time made the first A only select No while the game's hand
  was on Yes).
- **Magic shop** (map 2304, M's fixtures `magic2304a` / `magic2304b` from `tools/coverage/mkfixtures.py`): keypad as the
  item shops, no code change: A on the spell → its Accept page → A buys it (Silence: gil 20000 → 19700, the row
  greys), and the main menu's Magic/Skills → Aigis → White Magic lists Silence as learned (greyed for a jobless
  member); a known spell (Poison in `magic2304b`) gives the game's "Already learned." box, which A closes
  (`build/gen11/ms1..ms4`).
- **Chapter prompt** (`MoveConnectCertify`, script opcode 0x61, e.g. map 9 event 1 "Continuing on to C.1: Reckoning",
  Next chapter / Save): a select-first list like YES_NO; checked by pad (A on Next chapter → the next map;
  `build/gen11/cc1`). B does nothing (no key read).
- **PurchaseScene and PasswordScene are dead code in Android 1.2.0** (checked in the binary 12-07, gen 11; no pad
  work needed). `PasswordScene` has no caller, PLT entry or pointer at all. `PurchaseScene::Start` has three
  callers (through the PLT): the title's button id 13 (never added to the title menu, FLOW.md / JNI.md),
  and two in `MoveConnectCertify`: its widget result index 2 (the prompt's list is built with two rows, system
  messages 0x215 / 0x216, so the index is only 0 or 1; indexes 2 and 3 are leftovers) and its state 6 (set only
  when `IsPaymentItemEnable` returns 0, and it always returns 1). Index 0 (Next chapter) goes to state 11 (continue),
  index 1 (Save) to a dialog and the save scene. `PurchaseScene::Initialize` / `SetItemData` run from `GameClass::init` /
  `LoadBootData`; `MainFunc` runs `Exec` / `End` only while the scene's active byte (`PurchaseScene+0x10` =
  `GameClass+0x4d968`, the `purchase` flag padui reads) is set, and only `Start` sets it. The padui caller
  table keeps both entries (harmless).
- **Not reached yet:** nothing on the list; screens of later chapters (scenarios 1+) are reached only by playing
  through (docs/COVERAGE.md).


## Settings (2026-12-07, worker A gen 9)

Window host only (`ffd`; headless keeps `FFD_LANG` and its options). Code: `src/host/settings.c` (file, system
language), `src/host/settings_ui.c` (menu), `src/host/overlay.c` (RGBA canvas + text shared with the name entry box),
`main_sdl.c` (apply functions, events).

- **File:** `settings.ini` (`key=value`, `#` comments) in the app's data folder (next to `config.txt`, `game/`,
  `ffd-data/`); with positional arguments (dev runs) `ffd-data/settings.ini` of the run folder, so a fresh run folder
  starts from defaults; `FFD_SETTINGS=<file>` overrides both. Keys: `language` (auto, ja, en, fr, zh-Hans, zh-Hant,
  ko), `window_mode` (windowed, borderless, exclusive), `window_width`, `window_height`, `vsync`, `volume` (0..100),
  `pause_unfocused`. Saved (temp file + rename) when the menu closes, on F11, and at exit if the user dragged the window
  to a new size. `--size`, `--volume`, `--lang` override it for one run.
- **Language:** the game reads `getLanguage` once at boot (docs/decomp/TEXT.md: no in-game option, live switching not
  worth it), so the host sets it before `game_load` (`jni_set_language`; `FFD_LANG` still wins) and the menu says a
  change applies after a restart (a yellow "Restart the game to play in ..." line while the choice differs from the
  running language). Auto = `SDL_GetPreferredLocales`: the first preferred language the game has; `zh` with Hant /
  TW / HK / MO = Traditional, other `zh` = Simplified; else English. Checked with `LANG=ko_KR/zh_TW/zh_CN/ja_JP/fr_CA/
  de_DE` → 8/7/6/0/2/1. Note: the real Android build ignores the device locale (a raw resource byte, 1); this is the
  owner's choice for the ports.
- **Fonts:** font.c now falls back across all four Noto CJK subsets (the language's first, the others loaded on first
  need): the JP subset has no Hangul, so the menu's language names (日本語, 简体中文, 繁體中文, 한국어) need it. Game text
  only changes where a glyph used to be tofu.
- **Window modes:** windowed = `SDL_SetWindowSize`; borderless = `SDL_SetWindowFullscreenMode(NULL)` + fullscreen;
  exclusive = the display mode closest to the chosen size (`SDL_GetClosestFullscreenDisplayMode`, else the desktop
  mode). The size row lists 16:9 window sizes that fit the display's usable area (exclusive: the display's modes). F11 /
  Alt+Enter toggle between windowed and the last fullscreen mode (borderless by default).
- **VSync:** `gl1_set_vsync` (FIFO / immediate) reconfigures the surface; the host's own 60 Hz pacing keeps running, so
  the game speed does not change. `FFD_NO_VSYNC` still forces it off.
- **Volume:** master gain on the SDL stream. BGM / SE split: not in the host: the OpenSL shim only sees anonymous players
  (one per sound), while the game itself has BGM and SE sliders in its Config menu (they set each player's mB level,
  AUDIO.md), so the menu points there.
- **Menu while open:** the game is paused like on focus loss (`game_suspend`, SDL stream paused, `render()` not called);
  gl1 replays the last game frame's draws (`gl1_replay_last_frame`: the draw list before the frame's first overlay,
  kept by swapping vectors at frame end, scissors rescaled if the window size changed since) under a 45% black
  `gl1_overlay_fill` and the menu image. Overlays now get their own texture name each (up to 16 per frame), so two
  overlays in a frame no longer show the same image. Up/down select, left/right change (held directions repeat after
  400 ms every 90 ms; the stick counts as a d-pad with hysteresis), A/Enter = step forward or activate, B/Esc/F1/pad
  Back close; mouse: hover selects (only after a real move: the first pointer event after opening or a resize is just
  noted, because resizing moves the pointer relative to the window), a click on `<` / `>` / the value changes it, a
  click outside closes. "Quit the game" needs a second press. F1 is ignored while the name entry box is open.
- **Tests:** script keys `f1`, `f11`, `click-X-Y` (pushes SDL mouse events, the real mouse path) and, with
  `FFD_VIRTUAL_PAD=1`, `pad-back`; the menu takes `up`/`down`/`left`/`right`/`a`/`b` while open. Script frames keep
  counting while the menu is open (shots work). Evidence `build/settings/` (menu/: script keys incl. borderless →
  exclusive → window → 1600x900 and the replay rescale; menu/w2/: gamepad Back + language cycle, stick, click on VSync,
  click outside; lang/: title, menu and opening text in all six languages; pkg/: the Linux tarball runs).
- **Android and macOS:** checked by worker M on the RP5 and the M4, with their platform differences (Android hides
  Display / Window size / VSync and opens the menu with Select or a long press on the black frame; macOS has one
  Fullscreen mode and follows the green button): docs/PLATFORM-ANDROID.md and docs/PLATFORM-MACOS.md, sections
  "Settings menu". Windows after those shared changes (row skipping, repeat guard): F1 menu by script keys in the
  window, all six rows, `build/gen10/win1/f1/` (12-07, gen 10).
- **Not checked:** exclusive fullscreen on real hardware (WSLg has one 3840x2160 mode, so exclusive looked like
  borderless), physical gamepad Back on the desktop.

## Saves: damaged files, safe writes (2026-12-07, worker A gen 12)

`src/runtime/saves.c`. What the original does is in docs/decomp/SAVES.md; this is what the hosts add and why.

**Damaged saves, tested** (headless and WSLg window, title → Resume / Load; cases made from the world-map fixture
with `tools/saveedit` and Python, outside git under `build/gen12/cases/`):

| Case | Original game | Now |
|---|---|---|
| truncated, zero-length, wrong size | boot rewrites save.bin as 260,000 zeros (only New Game) | same; the old file is kept as `save.bin.bak` |
| random bytes, system byte 5 != 3 | the title clears every slot's status | same; `save.bin.bak` kept first |
| slot or suspend checksum wrong, rest intact | listed; Load says "Failed to load." | **slot hidden** (not listed; no Resume / Load button if none is left) |
| slots with status 3 and garbage (bad checksums) | listing them crashes: bad UTF-8 in a name overflows `GetUTF8Char`'s buffer (stack protector abort), a wild table index segfaults in `DrawLayoutData` | hidden, no crash |
| garbage that passes the checksum (edited saves, 1 in 256 for random damage) | trusted: crashes or odd state (a map id that doesn't exist crashes in `LoadMap`) | same (trusted, as the original) |
| ffl.bin missing, short, random | recreated / ignored (nothing checks it) | same (`ffl.bin.bak` when rewritten) |
| save folder read-only, missing, save.bin a folder or unreadable | boot retries the write every frame for ever: white screen | **message box** naming the folder and the reason, then exit (check before the game starts) |
| save.bin unreadable later (loadSaveFile throws 1 / 0x65) | render's catch → Java "Error" dialog "Error Code N", OK ends the app | the same dialog as a message box ("Error Code N" + the path), then exit |

Why damaged slots are hidden: the game lists any slot whose status byte is 3 without checking its checksum
(`LoadSaveSlotInfo`), and drawing a garbage summary can crash. After each good read of save.bin, `rt_host_replace`
(generator `HOST_REPLACE`, the game's `loadSaveFile` 0x38123c) sets the status of a slot whose checksum fails to 0xfe
in the copy the game gets (any status other than 0 / 3 is "not valid" to the game); the file is not changed. The
cost: a slot with a bad checksum whose summary would have drawn fine is now hidden instead of "Failed to load.".

**Safe writes.** The game writes with stdio: `fopen("wb")` rewrites a whole file, `fopen("rb+")` + `fseek` + `fwrite`
patches a slot (SAVES.md B18 1.1). Every guest write open of a regular file now goes to `<name>.tmp` (for `r+` a copy
of the file); `fclose` flushes, `fsync`s (`_commit` on Windows), and renames it over the file (`MoveFileEx` with
`REPLACE_EXISTING | WRITE_THROUGH` on Windows), then syncs the folder (POSIX). A failure removes the .tmp and the old
file stays. Opens the game's own `fopen` would refuse (missing file for `r+`, read-only file, not a file) still fail
the same way. No room for the `r+` copy: the slot is patched in place as the original does (in-place patches don't
grow the file). A failed whole-file rewrite (the boot's makeSaveFile / CreateUUIDFile, which the game treats as done)
stops with a "disk may be full" message; 30 failed writes of one file within 10 s (the boot retry loop) do too.
`.tmp` files left by a killed run are removed at the next start. Cost: one 260 KB copy + fsync per save (system-byte
flushes, the suspend save on every map entry).

Checked: `FFD_SAVE_KILL_BEFORE_RENAME=1` (exits at the first save with the new data only in .tmp) → save.bin
unchanged, next start removes the .tmp and Resume works; a 1 MiB tmpfs filled to 64 KB free: the map-entry suspend
save lands in place (checksums ok), a truncated save.bin stays 100,000 bytes and the game stops with the message
(with `FFD_DIRECT_SAVES=1`, the original's writes, the same case leaves a 167,936-byte file of zeros and the game
carries on).

Test knobs (env, `1`): `FFD_DIRECT_SAVES` (the game's own in-place writes), `FFD_SAVE_KILL_BEFORE_RENAME`,
`FFD_SKIP_SAVE_CHECK` (no folder check: the game meets the problem itself), `FFD_NO_DIALOGS` / the older `FFD_NO_ERROR_BOX` (no system dialog in either engine, src/runtime/saves.h; window host: stderr
only).

## Audio after slow frames (2026-12-07, worker A gen 12)

Before: the window host topped an SDL3 stream up to 100 ms after each frame, so a frame over ~100 ms let the device
run dry. Measured with `FFD_STALL=frame:ms[,...]` (debug knob: sleep after that frame's render) in a hidden window
(`FFD_HIDDEN_WINDOW=1`) on SDL's dummy audio driver (real-time, silent): 150 ms stall → ~65 ms gap, 300 ms → ~218 ms
(`FFD_AUDIO_PUSH=1` logs `audio: gap of about N ms`); 0 without stalls.

The game keeps far more queued than that: the BGM player enqueues 1 s buffers, up to 6 (FFD_AUDIO_LOG), and sound
effects are enqueued whole. So the fix is to let the device's own thread pull the mixer (SDL stream callback), with
one mutex in `imports_sl.c` around every player change and the mix, as Android's mixer runs beside the game. A stall
then only delays the game's refills, which are seconds ahead. Checked: stalls of 150, 300 and 1000 ms → no
"queue empty" for the BGM player and no silent 10 ms window in the `--wav` capture after the BGM starts (the wav is
written by the device thread, so it is what the device played; 16.41 s for 15 s of frames + 1.45 s of stalls);
pulseaudio (`--volume 0`) works the same. Latency is lower than before: one device period (dummy 1024 frames =
21 ms, WSLg pulse 768 = 16 ms) instead of up to 100 ms queued ahead. `--fixed-clock` still mixes 800 frames per
frame on the game thread with no device; the headless host still mixes by the wall clock.

## Image options (2026-12-07, worker A gen 13)

`src/gfx/gl1.cpp`; settings `filter`, `supersample`, `post` (settings.ini, F1 menu rows Scaling filter / Supersampling /
Post-process); `gl1_set_image_options`. Defaults are the original picture, bit for bit (headless screenshot compare
against the gen-12 binary: title, field, menu, battle, world map at 1280x720 and 3840x2160, all identical).
- Frame path now: the game's draws → **render target** (`g_rw x g_rh` = window x render scale) → **final pass** into a
  window-sized image `out` (kPost: copy / CRT-lite / sharp upscale) → **host overlays** (settings menu, text box, padui
  focus frames: the draws after `overlay_mark`) on `out` at window resolution → blit to the surface. Screenshots read
  `out`. At the defaults the target is the window size and the copy samples nearest at 1:1, so nothing changes.
- **Filter**: Original = the game's LINEAR/NEAREST per texture. Sharp = sharp-bilinear in the game shader (flags bit 3,
  texture size in the uniform's `alpha_ref.yz`; `fwidth` of the texel position gives the scale) for every texture the
  game samples LINEAR; the font atlas and the 3D-view pixel art stay NEAREST as the game sets them. Nearest = all
  game textures nearest. Host overlay images (`Tex::host`) are never touched.
- **Supersample 2x**: the target is 2x the window (capped at 8192), game scissors scale with it (`current_scissor`,
  game phase only), the final pass averages 2x2 with linear sampling. Text stays sharp (the game rasterises it for the
  window size). Costs fill rate only.
- **Post**: CRT-lite = scanlines on the game's 384 lines (`k` = letterbox scale, phase from the 4:3 box top) and a
  faint 3-column RGB mask, brightness compensated. Sharp pixels = render scale 1/k, so the 640x384 box is drawn at
  exactly 640x384 target pixels (the font atlas is sampled linear there, it is minified), then the final pass
  scales up with sharp-bilinear. Supersampling is ignored in that mode.
- Offscreen (headless) runs now wait for the GPU every 4 frames and give a screenshot map 60 s: at 4K on llvmpipe
  hundreds of queued frames made the 10 s map time out ("screenshot: map failed", then a crash at exit).
Evidence `build/gen13/opt/<variant>/<size>/` (title, field, menu, battle), showcase `build/gen13/showcase/`.
Windows (gen 13): `tools/win/build.sh` green (no warnings; includes M's imports_libc.c `windows.h` / VirtualQuery
change), `ffd-headless.exe` on D3D12 (RTX 5080): town field with each option and 16:9 matches the Linux llvmpipe
shots (PSNR 46-61 dB, GPU rounding), F-F 4x play time kept real. Not done there: the window host, a zip, Metal (Mac).

## Fast-forward (2026-12-07, worker A gen 13)

Hold **Tab** or the gamepad's **right trigger** (the game uses no trigger; padui maps A/B/X/L1/R1/Start/Back and the
d-pad/stick) — script key `ff`. Speed 2x/3x/4x in the F1 menu / `fast_forward_speed`. `src/runtime/enhance.c`:
- Clock: `imp_clock_gettime` adds an offset that grows (k-1) times as fast as real time while held (all clock ids, also
  `--fixed-clock`); before the first use the offset is 0 and the clock path is the old one. `time()` (save date) stays
  real. The game paces logic on that clock (TIMING.md), so everything (walking, ATB, messages, effects) runs k times
  as fast; battles keep their balance.
- More than 2x: the game runs at most one logic step per `render()`, so `game_render` calls it (k+1)/2 times per host
  frame and draws only the last one (`gl1_discard_frame`).
- Sound: the host mixes in real time (music would not speed up anyway); while held the mixed output fades to silence in
  20 ms (`audio_duck`) and back after.
- Play time (`GameClass+0x1a130`, saved) is scaled back by k around each render, so it stays real time (checked: 300
  frames = 5 s held at 4x → +5004 ms).
Checked headless, fixed clock: town walk (33,33)→(33,15) 179 / 90 / 46 frames at 1x / 2x / 4x; battle start → first
command menu 237 / 119 / 59 frames; `--wav` RMS 0 while held, music back after. Evidence `build/gen13/ff/`.
The game's own Config already has battle speed (`GameClass+0x1a150`, 6 steps → ATB multiplier table 60, 76, 90, 100,
112, 124 at `0x318780`, lower = faster per B25) and message speed (`+0x1a154`, 16..56): no host row added; which end of
the Config slider is the fast one is not checked (would need the button-id → label map; low priority).

### Battle speed (2026-12-11, worker W; both engines)

F1 Gameplay row "Battle speed", key `battle_speed` = `1x` (default) / `1.5x` / `2x` / `3x` / `4x` (a multiplier like the other rate keys;
`100` would read as 100x and clamp to 4x). `src/runtime/battle_speed.c`: once per host frame, before render (`game_render`,
`proto_render`), `rt_battle_speed_frame()` reads the scene (GameClass+0x175f8 via `padui_scene()`; 4 = battle; set in every look and
widescreen mode, unlike the enhance draw hooks, which only run with widescreen or pixel on) and gives `rt_ff_battle(pct)` the speed in a
battle, 100 elsewhere. `src/runtime/ff.c` now keeps a rate in percent: (held fast-forward speed or 100) x (battle speed or 100), at most
400; the clock offset grows (rate - 100) / 100 times real time, `rt_ff_factor()` = the rate rounded up (render calls per host frame as
before), play time is scaled back by the rate (remainder carried). Only a held fast-forward ducks the sound; battle speed keeps the music.
At 1x nothing is touched (offset 0), so default runs are byte-identical. Log: `battle speed: x2.00 (clock x2.00)` on entering / leaving.
Checked (Linux app host, fixed clock, shortcut battle 1 from the 66-84 fixture, frames from the battle scene to the first command menu):
1.2.0 1x 168, 1.5x 113, 2x 94, 3x 64, 4x 46 (held fast-forward on the same battle: 2x 93, 4x 50: parts of the battle start are not
clock-paced); 1.1.3 1x 180, 2x 88, 4x 45. Back to x1.00 in the frame the field returns after a won battle (both engines). 1.5x battle +
fast-forward x2 held = clock x3, play time +3333 ms over 200 held frames (real time).

## Motion smoothing / 60 fps (2026-12-11, worker W; both engines)

The game draws on every `render()` but steps its logic every 33.3 ms, so at 60 Hz each field state is drawn twice (judder when
walking or scrolling). Setting `motion_smoothing = off | on` (F1 row "Motion smoothing", after Fast-forward; default on (owner 12-11): settings_load
sets on for a new file or one without the key, a saved off stays; without a settings file (headless tests) it is off; `FFD_MOTION_SMOOTH=0|1`
pins it, and the comparison tools (route*.sh, refdiff, scene.sh, dev.py, wsmatrix113, androidroute, orderb, coverage) pin or write off) draws the field between steps: at `FieldClass::SceneDraw` the 64 chara records
(+0x34, +0x54 x, +0x58 y) and the 4 layer records (+0 / +4, scroll +0x28 / +0x2c) are set to lerp(previous step, current step, a),
a = time since the last step / the step interval, and written back right after `render()` returns. Interpolation with a 1-tick display
lag (owner approved 12-11; no extrapolation, so no overshoot when walking stops). Logic and saves never see a blended value.
- Code: `src/runtime/interp_core.c` (shared: snapshots, blend, snap rules, restore), `src/runtime/interp.c` (1.2.0 hooks, generator
  INTERP_HOOKS), `src/v113/interp113.c` (1.1.3: chara records `FieldClass+0xbc4`, layers `*(FieldClass+0xbea0)`, from DrawMapAll
  0xaa270; hooks App::run 0x9f292, LoadMap 0xa1f64 (+2), SceneDraw 0xa10b0; render begin/end in `proto_render`).
- Snaps (no blend): a value that moved more than 32 (a tile) in one step, LoadMap, a new field object, the first field draw after a
  render without one (battles, full-screen menus), memory that no longer holds the step's value.
- `FFD_INTERP_LOG=1`: one line per field render: step, a, blended / snapped counts, the drawn layer-0 scroll and the clock in ms.
Checks (12-11, fixed clock unless named): walk picture shift per frame off 0 / 17-20 px, on 8-11 px (1.2.0 route walk, 1.1.3 route
world map); town500 walk into the inn door off 0 / 11-13, on 4-6 px every frame, history reset at the LoadMap, no blend across it.
Byte-identical on vs off at the tutorial battle end, an event warp, a random battle start and end (1.2.0, 47 frames) and at an event
warp, the world-map entry and the battle start (1.1.3, 33 frames). Fast-forward 2x / 4x: a step every render, so on = off in motion
(11-13 / 22-24 px per frame). Real clock: drawn scroll against time, rms distance from a straight line: Windows 1.2.0 hidden window
(vsync, 16.7 ms per render) off 1.55, on 0.31 units; Windows 1.1.3 window (~4 ms per render, hidden = no vsync) off 1.84, on 0.32
(0.29 = integer rounding). State: route113 5/5 GameClass hashes = the reference with smoothing on.

## Widescreen (2026-12-07, worker A gen 13; field first, all screens later per owner)

Settings `widescreen` = off / 16:9 / 21:9 / fit (F1 row "Widescreen (field)"). Host-wide logical width
**W = 384 x aspect** (aspect = the setting, never wider than the window; fit = the window's shape; 640..1536, even),
**dx = (W - 640) / 2**, the same model as docs/decomp/WIDESCREEN.md (B26). `src/runtime/enhance.c` + generator
`ENHANCE_HOOKS` (`if (g_enh_on && rt_enhance(c, off)) return;`; `g_enh_on` = widescreen not off, so off = the old
code path; gen hash with the hooks `a6ddac7e...`). A screen **opts in per frame**; today only the field
(`FieldClass::SceneDraw` 0x3b0328, which also covers the world map: it is field map 1 in the 3D view). In a wide frame:
- **Field pass** (`DrawMapField` 0x3beb1c, also the encounter zoom): `FieldClass+0xc` (view width) = W, and gl1 draws
  the pass through the GL viewport widened about its centre by W/640 (`gl1_set_wide`). The field already derives its
  ortho, 3D aspect, camera centring, culling and tile range from +0xc (the original computes it in `SceneDraw` as
  viewport width / scale, so a full-surface viewport would have given the same). Logic reads the same value (camera
  clamping at map edges, `MoveScript`'s `(W-640)/2`), so camera and drawing agree.
- **Tile batches**: `FieldSceneInit` makes 8 `MtxPrimitive` with capacity 0xccc vertices (546 tiles; `Vertex3f`
  drops past it). A 2D map needs about 16 x (W/32 + 3) tiles per batch (1x at 640: 368; 21:9: 496; W 1536: 816), so the
  hook re-inits them to 0x3330 (2,184 tiles, `MtxPrimitive::Init` via a nested guest call with the registers saved)
  the first time a wide frame draws the field. Nothing else in the field has a fixed size (DrawMapChips' row arrays
  hold 256 columns).
- **FillRect** (0x372c4c, 0x372d44): B26's edge rule, a rect with x <= 0 grows to -dx, x + w >= 640 grows to 640 + dx,
  drawn on the **wide canvas** (`gl1_set_canvas`: same mapping, the clip rectangle reaches the margins). Covers the
  field fades (doors, map changes), the encounter flash, `SceneDraw`'s own fades, the poison/damage flash and wipes.
- **Pillar art** (`SetFixViewPort` 0x370d70, called only by `Paint` right before it): the rest of the frame's game
  draws are dropped (`gl1_drop_game_draws`); host overlays still draw.
- **Touch**: the UI (menu button, slide pad, message windows) stays in the 640x384 box, so touch needs nothing. The
  one world→screen conversion in the field, `SetTriggerKeyPush` 0x3c26d0 (tapping characters on one map: scene var
  0x19fe0 == 7 and map 0x15e, the card game; card x = (W/2 + x) / W * 640, card y = (H/2 + y) / H * 384 - 26) is
  measured in the box's coordinates, the same space the touch arrives in: x = trunc(W/2 + x) - (W - 640) / 2
  (1.2.0 0x3c2974 / 0x3c297c, 1.1.3 0xacf2e / 0xacf34) and y = trunc(H/2 + y) - (H - 384) / 2 - 26 under the taller
  field pass (1.2.0 0x3c29bc, 1.1.3 0xacf88). Both are no-ops while W = 640 / H = 384. Verified 12-10 in both engines
  by forcing it (`--map N:350:10:10:0:7`, coins var, bet, then taps exactly on 4 cards' computed spots through the fit
  box) at 1280x720, 2520x1080 (W > 640) and 1024x768 (H = 480): the game's compare fires (FFD_ENH_LOG /
  FFD113_ENH_LOG "enh: card ... HIT", 4/4 each) and the hand lands on the last card. Field taps elsewhere are
  position-free (a tap = confirm, `MoveMainProcess`).
Menus, battle, title, dialogs and the shop stay the centred 4:3 picture with the pillar art (their frames do not opt
in). Checked headless at 1280x720 (16:9), 2560x1080 (21:9), 3840x1080 (fit, 32:9) and 1024x768 (4:3: no change):
town 500, world map (3D view), Mt. Lux 1800, map 1700 (event message window), Castle Lux 600, the armorer (shop over
the field), a door with fade out/in, the encounter zoom/flash into a battle. Evidence `build/gen13/ws169/`,
`build/gen13/wide/`.
Notes for gen 14 (B26 canvas): the field keeps its own viewport/ortho; a `MainScene::SetViewPort` override with a
full-surface viewport would make `SceneDraw` compute W itself (App+0x178 / App+0x184), so the +0xc write can then
go. Owner decision for battle (12-07): fighters at their original spacing, centred; the command pane moves to the
right screen edge (anchored via `MenuWidget::AddItem`); the background extended by mirroring its edges into the
margins (btlbg 650x398, dx up to ~360, one mirrored copy per side); no formation spread.


### Widescreen gen 14, steps 1-2 (2026-12-07, worker M background agent)
Every screen is now a wide frame (`rt_enhance_frame_begin` sets W from the window; off or a 4:3 window = 0 = the old path).
The B26 canvas is done in gl1 instead of by overriding `MainScene::SetViewPort` / `Set2DModeMatrix`: the game's stored viewport, touch
numbers, scissors and `DrawString`'s viewport size stay the old 4:3 box (so menu text cannot move: item 1), and `gl1_set_canvas(fx/640)`
(fx = exact 384 x aspect) widens the clip rectangle of every game draw made under the game's own letterbox viewport (+-2 px check), so
geometry at x < 0 / > 640 shows in the margins; the field pass keeps `gl1_set_wide`. `FillRect` hook (enhance.c): plain fill grows to
-dx / 640+dx (B26 edge rule, dx = ceil); 4-colour fill (DrawMenuBG and its two save-list copies) keeps its rect and gets flat strips of
its edge colours beside it. Pillar art dropped in every wide frame. `MoveSlide` (hook 0x403140, state 3 only): page travel
N = 160*ceil((640+dx)/160) (B28.1). Generator ENHANCE_HOOKS gained 0x403140: **gen hash e87557d7...** (was a6ddac7e...).
Not done (steps 3-4): battle bg mirror and window/BoxFSet bleed, AddItem anchors, title icon, touch rects. In a wide battle the background
(-7..647) and the bottom windows end at the 4:3 box, black margins beside them.
Checks (evidence build/gen14-mac, build/gen13-mac/dev/g14-169-*, gitignored): widescreen off, headless 1280x720 title/field/menu/battle/world and
field 3840x2160 byte-identical to a cde74a1 binary; 4:3 window (1024x768) with widescreen=fit identical to off; RP5 refdiff recomp vs ref at
defaults title 17, story 79, world 99, battle 193, cov yn505 23 frames all identical (with the new generator). Widescreen 16:9 / 21:9 / fit
32:9 on Metal headless and the hidden window host (1920x1080 16:9, 3840x1080 fit) and RP5 16:9: title (black / white fills reach the edges),
menu (flat navy strips beside the gradient, windows stay at the 4:3 box), battle (4:3 box content, black margins until step 3). **Runtime
item 1 = V**: the box region of title / menu / battle is pixel-identical to the off frame at 1280x720 (box 40..1240) and 2560x1080 (380..2180).
**Item 5 = V**: Status page member swipe at 3840x1080 (32:9) with the widened N: the old page leaves, the new one enters from the far margin,
settles at 0, nothing left behind. Not looked at: save/load list (DrawMenuBG copies) in a screenshot, other swipe menus.

### Widescreen gen 14, step 3: battle (2026-12-07, worker M background agent)
Owner decision implemented as given (fighters keep their spacing and stay where they are, which is centred on the wide canvas; pane to the
right edge; background mirrored). All in `src/runtime/enhance.c`, behind `g_enh_on` (off = the old code path); generator gained
`ENHANCE_PRE` (instruction-level `rt_enhance_pre`) and 8 `ENHANCE_HOOKS`: **gen hash 612809a4...** (was e87557d7...).
- `DrawBtlBg` 0x386d64: the hook draws all three quads itself (original place + one mirrored copy per side, DrawImageEx flag 1), using the
  original's own position (x0 integer) / scale (zoom intro 1.0..1.25) / tint / shake arithmetic (fmaf order kept); the original body only runs
  when the texture is missing. Seam fix (12-08, see "battle bg seam" below): u range inset half a texel (0.5 .. iw - 0.5) on all three, so no
  edge sample blends with the empty texels beside the content rect.
  Order B (12-10/11, taller canvas, dy > 0): the top / bottom margins per FFD_BTLBG_Y. Owner decision 12-11: zoom is the
  default; off (bars) / mirror / bottom are test switches: mirror = copies mirrored top-bottom above and below (DrawImageEx flag 2; 2 vs 3 picked from shots: 2
  continues the picture across the seam, 3 is a 180 turn, 4-7 rotate); zoom = the picture scaled about its centre to cover the margins,
  sides cropped; bottom = the mirrored copy below only, the top margin a FillRect gradient from the picture's top-row mean colour (at its
  edge) to 3/4 of it (screen top). The mean comes from gl1 (gl1_tex_top_avg: rows 0..3, opaque texels, computed at upload; the game's
  CPU copy at MtxTexture+0x48 is freed by then). Shared: wsaxis.h ws_btlbg_mode / ws_btlbg_quads; 1.1.3 hk_btlbg (0x80fcc) draws the
  same quads around the game's own one (zoom rewrites its args). v inset half a texel when dy. Owner sheet:
  build/orderb/sheets/battle-bg-4x3-options.png (bg 8 forest, 5 ship deck / open sky, 0 plains; FFD_TEST_BTLBG=id:variant, 1.2.0
  only, overrides InitBtl's inlined load at 0x384018). dy = 0: same draws as before.
- Window bleed: `DrawWindow` 0x3e1998 (only inside `BattleSceneDraw`, marked by a wrapper hook; menus keep their 4:3 windows) and
  `SpriteClass::BoxFSet` 0x41b244 (transition bars, error box, any scene): x <= 0 grows to -dx, x + w >= 640 grows to 640 + dx.
- Pane anchor: wrappers on `BattleSceneInit` 0x382470 (bottom-right panel list + menu button, widget +0x6e38) and `SetBtlPlayerCommand`
  0x393e9c (party command list, menu button, L/R move buttons, widget +0x6e70[0]) set a flag while they run; `MenuWidget::AddItem` 0x413988
  adds +dx to the item's +0x28 meanwhile (draw, update and hit rect read it). `BattleMain`'s two `str s0, [.., #0x28]` (0x384304,
  0x384840: 586.0 / 480.0) get +dx through `ENHANCE_PRE`, so the open/close toggle and the drag arithmetic stay in one coordinate system.
  The skill / item / equip-change lists (full-width panels) are NOT moved: they stay the 4:3 panel (list, scrollbar, Back together) in the
  middle of the bleeding window bands; moving only the Back button would split the group (B28.1 rule).
- Touch: `SetTouchRect` 0x37f984 literals (0,0,498,384), (0,38,498,346) -> x = -dx, w + 2dx; (0,0,640,384) -> same widening; (498,274,142,110)
  -> x + dx. `MenuWidget::Update`'s press-start `IsPointIn(0,0,640,384)` (0x4135a8) -> (-dx, 0, 640 + 2dx, 384) in every wide frame.
  The pane offset is taken when the widgets are built: a window resize during a fight leaves the pane where it was until the next fight.
- Test option `--force-back FRAME` (game.c, recomp flavour): both `Rand(256)` of the battle-start roll (0x499d0c) return 255 = back attack.
Checks (evidence build/gen14-mac/{b,def}/, gitignored). **Defaults identical**: headless title/field/menu/battle/world at 1280x720 and at
3840x2160 byte-identical to a 1b0f2c0 binary (scratch worktree), 1024x768 with widescreen=fit identical to off; RP5 refdiff recomp vs ref
(new APK): title 17, story 79, world 99, battle 193 frames identical. Widescreen 16:9 / 21:9 / fit 32:9 read on Metal headless: fighters at
their old places (cluster ~290-300), background continues past both edges, windows reach both edges, pane + Back at the right edge, damage
numbers on the targets, target list under the pane; the skill list stays 4:3. Hidden window host (FFD_HIDDEN_WINDOW=1, 1920x1080 16:9):
SDL mouse clicks open the pane handle and pick Attack and the target list. Save list at 16:9 and fit 32:9: gradient + flat strips reach the
edges; member swipe frames (Job, Ability, Magic, Equip, 16:9 and 32:9): the page slides out through the margin, no remnant.
RP5 (new recomp APK, Vulkan/Adreno 650, 16:9 surface): refdiff at defaults title 17 / story 79 / world 99 / battle 193 identical, cov flavour yn505 23 and enemy120 28 identical; widescreen 16:9: `tools/enhance/dev.py btl` taps the pane handle (pane opens), Attack, a Goblin: the hit lands (damage, ATB gauge reset), pane at the right edge, bg mirrored. Not done: 21:9 / 32:9 on the RP5 (surface is 16:9), card flip by touch (needs step 4's hit-zone fix; the gen-13 check stands).
Items: **2 = V** (back attack: `--force-back`, party on the left and enemies on the right, mirror axis 245 unchanged, bg unaffected, pane
at the right edge). **3 = V** (zoom intro frame sequence at 32:9: mirrored rocks / paths line up at both seams at 1.2x and 1.0x; one faint
line on the right seam while the picture is translucent: FIXED, see below). **6**: Config page 2 shows "Battle speed  Fast 1 2 3 4 5 6 Slow", stored index
(+0x1a150) 0 = button 1 = Fast = table value 60: first command ready at frame 1614 / 1638 / 1674 / 1710 for index 0 / 1 / 3 / 5 (table
60 / 76 / 100 / 124), i.e. start + 1.5 frames x table value exactly; so the gauge time scales linearly with the table. Status
durations: code only (I): `InitBtlStatus` / `SetMagicStatus` reload the per-status counters from `BattleClass+0x7de0` (the same table
value), so they scale like the gauge; not measured in frames. Normal-slot save while ff is held (headless, 300 frames at 2x, then menu ->
Save -> File1): save.bin identical to the same run without ff (play time unscaled-by-ff, V on the Mac).

### Widescreen gen 14, step 4 verified (2026-12-07 night, worker M background agent)
No code change after ad0516f (gen hash 1c883975). Defaults identical (headless 720p/4K/1024 fit, RP5 refdiff title 17, story 79, world 99, battle 193, yn505 23, enemy120 28). World-map panel, field menu button, member strip, title icon, card hit zone, slide pad in the margin: V at 16:9 / 21:9 / fit 32:9 headless, hidden window and RP5 touch (details and evidence: docs/handoffs/M-WORKER-gen14.md). B28 items 1, 2, 4 V. B29 (Back / Change via AddWidget 0x406624) not done: see the handoff for the flags test and the Use/Discard draw finding.

### No border art, the game fills the screen (2026-12-10 night, worker M, owner request via ORCH)
- **Art:** the generator emits `rt_enhance(c, 0x370d70)` (SetFixViewPort) with no `g_enh_on` test, and enhance.c always drops the draws that
  follow it (MainScene::Paint's pillar / top-bottom art). Widescreen Off = the original 5:3 picture with plain black bars. 1.1.3 has no art.
- **Default:** `widescreen=fit` (settings.c, both engines). Files get `settings_version=2`; a file without it (or below 2) that says off is moved
  to fit once (one log line) and the window hosts (main_sdl.c, v113 main_win.c) write it back; an Off saved later is kept. The headless hosts
  never write. Checked: old off -> fit (written once, other keys kept), version 2 off stays off, old 16:9 stays 16:9.
- **Gates pinned to off:** `FFD_WIDESCREEN=off|16:9|21:9|fit` wins over the file and the default (settings.c, tests). refdiff adds
  `ENV FFD_WIDESCREEN=off` unless the route brings its own FFD_SETTINGS; dev.py and scene.sh write `settings_version=2` + `widescreen=off` unless
  the run names one; tools/v113 shell / python tools and tools/coverage export it. refdiff compares with `pngdiff --art`: inside the centred
  640x384 box (inset 2 px) exact; outside, a pixel passes only where the recomp is black (the ref still draws the art). RESULT lines say
  "N with the border art not drawn, box exact".
- **Fill check:** tools/enhance/wsmatrix.sh (1.2.0 headless) and tools/v113/wsmatrix113.sh (1.1.3 hidden window host; touch look = controller_ui
  auto + one corner tap, since 1.1.3 ignores scripted keys in the off look; script taps now call padui_pointer like real ones): title, field,
  world map, main menu, battle, shop, dialog, save list at 16:9, 19.5:9, 21:9, 32:9, touch and controller look: every screen reaches the edges
  (backgrounds, fills, battle mirror, edge-anchored Menu / Back / Change / pane / slide pad). No new fill code was needed above 5:3.
- **Android F1:** two fingers held 0.7 s (longpress.c `longpress_finger`, SDL finger events in both window hosts); the one-finger frame hold
  stays where a frame is left (picture width from the widescreen setting).

### Gen-13 checks on the Mac and the RP5 (2026-12-07, worker M)
Scripts `tools/enhance/` (scene.sh / scenes.sh headless shots with a settings ini and window-scaled resume taps, yn.sh and cards.sh
for the YES_NO list and the card minigame, win.sh = window host hidden with clicks through SDL's queue, dev.py = RP5 runs through
refdiff's device flow with `ENV FFD_SETTINGS`). Evidence in `build/gen13-mac/` (gitignored). Gen hash after a clean regen
`a6ddac7e...` (a stale `build/gen` gives the gen-12 `57dbf32d`: run `make` first).
- **Defaults unchanged:** RP5 refdiff recomp vs ref at all-default settings: title 17, story 79, world 99, battle 193 frames; cov flavour
  yn505 23, s2m1201 19, play6 122, play11 122; all identical. Mac headless title/field/menu/battle/world at 1280x720 and field at 3840x2160
  byte-identical to the gen-12 binary (c1afd15 built in a scratch worktree), also after the gl1 limit fix below.
- **Every option on Metal** (headless and the hidden window host, 1920x1080; the two differ only in a small animated NPC region) and on the
  RP5 (Vulkan/Adreno 650): Filter Sharp / Nearest, Supersample 2x, Post CRT-lite / Sharp pixels, widescreen 16:9 / 21:9 / fit all render as
  intended on title, field, menu, battle, world map; widescreen leaves title / menu / battle byte-identical to the default; a 4:3 window
  (1024x768) with widescreen set = identical to off. fwidth / select / the dynamic vector index in kPost work on Metal.
  **Bug fixed:** Supersample 2x at 3840x2160 gave a black screen on Metal: Dawn's default `maxTextureDimension2D` is 4096 there and the
  7680x4320 target failed (`gl1.cpp`: the device now asks for the adapter's limit, up to 16384, and the target is clamped to the device
  limit, 8192 at most). A window wider than 4096 px would have failed the same way before.
- **Fast-forward:** 2x/3x/4x each differ on the Mac; real clock on the RP5 (no `--fixed-clock`): 4x walk goes ~4x as far. Play time stays
  real: suspend save after a held 4x gives the same play time as without (device real clock 227 s vs 227 s; headless fixed clock 263 s vs
  263 s); the pulled device save passes `saveedit check` and resumes. **Note:** in the *window host* with `--fixed-clock` (what refdiff's
  args use) the `ff` key has no effect; only the headless host and the real clock do. Not tested: a normal-slot save made while held.
- **Touch:** RP5 and Mac, 16:9 and 21:9: field and world-map walking by the slide pad is unchanged, taps in the side margins do nothing
  odd, the YES_NO list (map 505) rows answer by tap (No closes, Yes rests) at 16:9 on the RP5 and at 21:9 on the Mac (window-pixel taps
  and clicks through SDL events). The list and message windows stay in the centred 4:3 box.
- **SetTriggerKeyPush minigame** = scenario 7 map 350 (a 4x4 card flip game, events 2-17 = the cards, coins = var1[40]; reach it with
  `--map N:350:10:10:0:7 --var N:1:40:500`). Taps put the pointer on the right card at 4:3, 16:9 and 21:9 on both machines. The hit zone is
  wider than at 4:3 by about W/640 in x (the game compares in the squeezed 640 space; 1.4x at 21:9, up to ~2.4x at 32:9): a tap ~14
  logical px outside a card still picks it at 21:9, not at 4:3. Cards are 96 logical px apart, so nearest-card selection is not at risk at
  21:9; a tap in the gap at 32:9 can pick either neighbour. Open (a fix needs the hit radius, i.e. a decomp question).
- **3D-view maps:** world map (scenario 0), scenario 3 (night/cloud sea) and 12 map 1 render correctly at 16:9; the world map viewer
  (`--field-mode N:0x30007`) stays the centred 4:3 menu, as designed.
- **32:9 title tap scaling:** not reproduced. Resume taps scaled to a 3840x1080 window (title, then the load, then the world map) work
  both through headless taps and as hidden-window SDL mouse clicks with widescreen = fit.

B29 hook A (12-07 night): ENHANCE_PRE 0x406624 moves flagged AddWidget buttons (Back/Change/Organize/Yes/No) to the nearest edge (centre rule); gen hash 8a6e9c81. Defaults identical headless 720p/4K/1024; main/Item/Job/Status/Config checked at 16:9, 21:9, fit 32:9 (margin taps reach MoveWidget). Open: Use/Discard draw, Help/save/shop pages, hidden window, RP5. See docs/handoffs/M-WORKER-gen14.md.

- Gen 14 B30 scoping (c33d5af6): layout ids 0x24..0x31 (DrawMainMenu, InitMenuItemCtrl, and DrawSaveSlotInfo's 0x2a) are patched only inside DrawMainMenu/InitMenuItemCtrl and restored on exit; 0x43 DrawJob only, global. Defaults identity re-verified; pages/RP5 checks pending (see M-WORKER-gen14.md).

### Widescreen gen 14, B29/B30 desktop verification + resize fix (2026-12-08, worker M background agent)
Menu anchoring checked on desktop at 21:9 and fit 32:9 (save/load + slot info, main, Item, Equip, Job incl. Change jobs, Status, Config, Help, shop, resume Yes/No, window-host mouse): new positions hit, old-only positions do nothing. A window resize while an AddItem-anchored item or an AddWidget table entry lived kept the old dx (Menu button off-screen after 16:9 -> 4:3); fixed in enhance.c (registries re-anchored from the base position on every dx change, gen hash unchanged c33d5af6). Test option `--resize N:WxH` (game.c). Details: docs/handoffs/M-WORKER-gen14.md "Sixth worker". RP5 not re-run.

### Widescreen gen 14, RP5 verification of B29/B30 + resize fix (2026-12-08, worker M background agent)
Code 400be21, gen c33d5af6, recomp + cov APKs rebuilt and installed `-r` (owner's files/ backed up first, restored after, save.bin sha identical). RP5 refdiff recomp vs ref at defaults, all IDENTICAL: title 17, story 79, world 99, battle 193, yn505 23, cov enemy120 28 frames. Widescreen 16:9 touch (`dev.py ws16`, pixel diffs vs a no-tap run; at 16:9 dx is only 62 px, so the old-only tap point is the strip of the old button the moved one no longer covers): main grid cell, Change (left edge), Back (right edge), Item Use (after a Discard tap) and Back, Job "Change jobs" tab, world-map marker in the moved left pane + right-panel Back: the new position acts (6.4k to 2.07M px), the old-only position changes 0 px in all 8. Battle 16:9 (`dev.py btl`): pane at the right edge opens, Attack, target, hit all change the frame. Details: docs/handoffs/M-WORKER-gen14.md "RP5".

### Widescreen gen 14, step 5: field UI items (2026-12-08, worker M background agent)
Commit 1c6d7fe, gen hash **9515e3f552ae703c47e182fb6d19df2000999d55** (generator: ENHANCE_HOOKS 0x3ca910, 0x3caf38; ENHANCE_PRE 0x3ca79c, 0x3ca9f8, 0x3caa40). All behind g_enh_on, all draw-time (nothing is stored, so a window resize re-anchors by itself).
- Timer (`DrawTimer` 0x3ca5e8): window x (w21 at 0x3ca79c; all branches funnel there, the text x derives from it) 558 = right edge -> +dx; during the slide-in from the centre (279) the share dx*(x-279)/279; the centred pop-up (flag bit 3, counter <= 9) is untouched.
- Minimap (`DrawMiniMap` 0x3caf38): one PushMatrix + Translate(+dx if `g_FiledMiniMapPosition` != 0 = right corner x 514, else -dx = left corner x 6) around the whole body.
- Money window (`DrawMoneyWindow` 0x3ca910): DrawWindow x 0x28 and its DrawString x - dx (left side). The wrapper sets g_in_money so the FillRect edge rule does not widen the window (at 32:9 its x is < 0 and the rule bled a bar to the screen edge).
- Not moved (centred by design): message window, name tag, select lists (StartMessageSelect), map name. None of the three moved items is tappable.
- Test option `--fpoke N:offset:size:value` (game.c): writes into FieldClass (gc + 0x350d0) at frame N; offset 0x7fffffff = g_FiledMiniMapPosition. Timer: +0 byte 2, +4 int frames, +8 int counter >= 15; money: +0x5b0 byte 1; minimap: +0xdc33 byte 1 and gc+0x1a15c int 1 (-0x1af74).
Checks (town500): 16:9 / 21:9 / fit 32:9: timer bbox right edge 3837 of 3840, minimap right 3823, money window 112..583 px (same px at every width); left-corner minimap at 15 px; resize 16:9 -> 32:9 == native 32:9, 16:9 -> 32:9 -> 4:3 == widescreen off; yn505 list/message centred at 32:9, taps work, 4:3 identical to off; defcheck30 PASS. Evidence build/gen14-mac/s5/ (field169.png, field329.png).

### Widescreen gen 14: battle bg seam fix (2026-12-08, worker M background agent)
Root cause: the original quad is x0 (integer) .. x0 + W with W = scale * (iw + 4) and u 0..iw (iw = 650, the texture is bigger than the content
rect). The right edge samples u = iw exactly: half of that bilinear sample is the empty texel beside the content, so the last pixel column of the
original is dark (the left edge clamps and is fine). The mirrored copy abuts exactly (x0 + W is its x, no gap or overlap at any scale), so the
fault was only the sampling. The old fix (copies skip the last column + a 1.5 texel strip over the original's edge) double-blended while the
picture is translucent, and 80071f2 turned the strip off then, leaving the line. Now no strip: the hook (enhance.c) draws original place + both
copies with u 0.5 .. iw - 0.5 (first / last texel centre, nothing blended; 650/649 stretch = 0.15%, invisible), same arithmetic. Checked: with
u 0..iw and no strip the interior is byte-identical to the original's own draw (only 5 px columns at each edge differ), so the original body is no
longer needed. Wide frames only (4:3 / off still runs the original body). Generator unchanged: gen hash stays 9515e3f5.
Seam metric (tool scratch seam3.py: column-mean luminance over the top 60% of rows, |c[x] - mean(c[x-1], c[x+1])| max over seam +-2 px, seam px
from the logged x0 / W per frame, `FFD_ENH_LOG=1` now logs `enh: btlbg x0 W sc iw col`): fit 32:9 zoom intro, right seam, before / after:
sc 1.225 2.43 / 0.01, 1.15 10.36 / 0.09, 1.075 16.10 / 0.23 (the visible line, 0-255 scale; neighbouring content edges are 0.2-0.5),
settled 0.11 / 0.13; left seam 0.05-0.49 before, 0.02-0.27 after (mirror kink, not a line). 16:9, 21:9 and a back attack at fit 32:9: worst 0.27 / 0.27 / 0.27
(16:9 seams are off screen while sc > 1.05). Owner PNG of the fixed frame: build/gen14-mac/seam/fade329.png (z1481 moment, alpha c0).

### Widescreen gen 14: world-map gap fill (2026-12-08, worker M)
Owner decision (12-08): the gap between the two world-map viewer panes (left pane moved to the left edge, right panel to the right edge) gets the flat
menu colour the other menus show in their margins. The pre-hook at 0x40fc64 (the right panel's DrawWindow) now first draws one flat
`FillRect(gfx, 384 - dx, 0, 4 + 2 dx, 384)` in DrawMenuBG's edge colour (color4b 0xff382018, `ToRGBA` = byte swap = 0x182038ff). The fill sets
`g_raw_fill` so the FillRect edge rule leaves it alone (at fit 32:9 its right end passes 640). dx = 0 (off, 4:3) skips the hook, so nothing changes there.
Generator unchanged, gen hash stays 9515e3f5. Checks: gap pixel (24, 32, 56) = the menu's left-margin pixel; fit 32:9 at 2560x720 fills the whole gap;
defaults (defcheck31 = defcheck30 + the viewer panel at 4K and fit 1024x768 vs off): all identical to the b82 baseline. Shots (gitignored)
build/gen14-mac/wgap/panel169.png, panel329.png. No RP5 run (runtime only, nothing reachable at dx = 0).

## Controller UI step 1a (2026-12-08, worker M)

Plan: docs/CONTROLLER-UI.md. This step is state and settings only; nothing new is drawn.
- **Settings** (settings.c/.h, settings_ui.c): `controller_ui` = off / auto (default since 12-11, item B: settings_load presets auto, so a missing file or key gives auto; files from older builds always carry the key and keep it; headless runs without FFD_SETTINGS stay off) / on, `button_glyphs` = auto (default) / xbox /
  playstation / nintendo / keyboard. Parsed, saved (commented in settings.ini), logged in the "settings:" line, and two F1 menu rows
  ("Controller look", "Button icons") with help text. The menu rows are 33 px instead of 38 (at 720p) so 15 rows still fit the panel.
  `settings_apply_enhancements()` hands both to the runtime.
- **Runtime state** (src/runtime/ctrlui.c, declared in runtime.h; ctrlui.c is picked up by the CMake glob like padui.c):
  `ctrlui_active()`: on = 1, off = 0, auto = 1 after the last input was a pad button / stick past padui's threshold / keyboard key padui
  handles, 0 after a mouse click or touch (start state 0). `ctrlui_glyph_style()` (CTRLUI_XBOX / PLAYSTATION / NINTENDO / KEYBOARD):
  an explicit setting wins; auto = KEYBOARD after a key, else the type of the last pad. Inputs are tracked in `padui_button` (press only;
  the stick reaches it as source KEYS_SOURCES) and `padui_pointer`. main_sdl.c: mouse button down calls `padui_pointer`; on Android SDL
  turns a touch into the same mouse event (no separate finger path exists), so touch and mouse both arrive.
- **Host API**: `ctrlui_set_pad_type(style)`; main_sdl.c `note_pad_type()` maps SDL_GetGamepadType (PS3/4/5 -> PlayStation, Switch Pro /
  Joy-Con -> Nintendo, everything else incl. unknown and Android's built-in pad -> Xbox) on every pad button and axis event.
- **Log**: `ctrlui: active A, glyphs G (mode M, frame F)` whenever the effective answers change (FFD_CTRLUI_LOG=0 silences it).
- **Test options** (game.c, test-script section only): `--pad-style xbox|playstation|nintendo|keyboard` (what scripted `--key` presses
  look like; scripted keys count as pad input, `--tap` as touch), `--overlay-test N` (N 40x40 host overlay images in a row, default 0 = off;
  `game_script_after()` is called after render in both hosts, also over the settings menu).
- **gl1 overlays**: several overlay images per frame already worked (each gets its own texture name; the settings menu draws a fill and a
  panel). The name pool was 16, so image 17+ overwrote image 1+; it is now 256 (gl1.cpp). padui.c's stale "one overlay image per frame"
  comments are fixed. Checked numerically (centre pixel of each image in the PNG): headless 1280x720 N=12 and N=20: all correct (before
  the pool change N=20 had 4 wrong images); window host (hidden, FFD_VIRTUAL_PAD + SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS=1, pad-back) with
  the settings menu open over the replayed title frame and 8 test images: all drawn, menu intact.
- **Switching test** (headless, `--pad-style playstation|keyboard --key 10:a:2 --tap 20:5:5 --key 30:a:2`, controller_ui=auto):
  log shows active 0 -> 1 (frame 10) -> 0 (20) -> 1 (30) with glyphs playstation / keyboard. Window host with the virtual pad: real pad
  button -> 1, tap -> 0, key -> 1 with glyphs xbox. controller_ui=off logs no change on input.
- **Defaults check**: defcheck31 against the b82 baseline, 17 of 17 lines identical (5 scenes at 1280x720 and 3840x2160, 5 at 1024x768 fit vs off, two panels). `controller_ui=on button_glyphs=playstation` vs off, world-magic field 1280x720 after a key press: pngdiff identical.

## Controller UI step 1b (2026-12-08, worker M)

Button glyphs only; nothing is drawn in the game yet (the prompt bar is the next step).
- **API** (src/host/overlay.h/.c): `int ov_glyph(ov_canvas *c, int x, int y, int h, int style, int button)` draws one glyph h px tall with its
  top-left at x,y and returns its width; `int ov_glyph_width(h, style, button)` gives the width without drawing (c may be NULL internally).
  `style` = CTRLUI_XBOX / PLAYSTATION / NINTENDO / KEYBOARD; `button` = OVG_A, B, X, Y, L, R, ZL, ZR, START, SELECT, DPAD, DPAD_UD, DPAD_LR,
  STICK_L (OVG_A..Y mean padui's PB_A..: A = confirm = the SOUTH face button). No art files: signed-distance shapes (rounded rect, ring,
  thick segment) with 1 px coverage anti-aliasing blended over the canvas; lettering via ov_text (Noto Sans). Readable at h = 20..48
  (checked at 24 and 40).
- **Styles**: Xbox = coloured circles (A green, B red, X blue, Y yellow), LB/RB/LT/RT capsules, Start = three-bar menu symbol, Select = two
  overlapping rectangles (view). PlayStation = dark circles with drawn symbols (cross blue, circle red, square pink, triangle green), L1/R1/L2/R2
  capsules, OPTIONS / SHARE text capsules. Nintendo = neutral dark circles with letters, L/R/ZL/ZR capsules, round + / - buttons.
  Keyboard = keycaps with the first key of main_sdl.c's mapping: Enter (A), Esc (B), C (X), Q (L), E (R), WASD for the stick; the d-pad is a cross.
- **Nintendo mapping** (table `NINTENDO_LETTER` in overlay.c): our PB_A is the south button on every pad and Nintendo labels the south button "B",
  so PB_A -> "B", PB_B -> "A", PB_X -> "Y", PB_Y -> "X".
- **Placeholders**: the keyboard has no key for Y, Start, Select, ZL, ZR (button_of_scancode maps only d-pad, Enter/Z, Esc/X, C, Q, E). The sheet shows
  V, Tab, Space, Shift, Ctrl for them (`KEY_NAME`); the prompt-bar step should decide which of these it needs and add real keys or drop them.
  The d-pad _UD / _LR variants light the two arm tips of that axis with a chevron (small below h = 32).
- **Test option** (game.c test section; headless host forces the GPU path for it): `--glyph-sheet N:file.png` draws every button in every
  style (row pair per style, h = 24 then 40) on mid grey as a 1280x720 host overlay and shoots frame N. Off by default.
  Example: `tools/enhance/scene.sh OUT gs "" 1280x720 20 - --glyph-sheet 10:sheet.png`.
- **Licence**: tools/win and tools/linux THIRD-PARTY.txt say the glyphs are the project's own drawing code, lettering in the listed Noto (OFL).
  No macOS / Android notice files exist in the repo.
- **Checks**: sheet looked at (2 revision rounds: d-pad axis variants); defcheck31: 17 of 17 lines identical.

## Controller UI step 1c (2026-12-08, worker M): the prompt bar

- **What**: with `ctrlui_active()` a slim host overlay along the bottom edge of the window (window pixels, full width also in widescreen,
  height 5% of the window, min 24 px, dark translucent, entries right-aligned "glyph + label"). `src/host/promptbar.c`,
  `promptbar_draw(w, h)` is called after `textbox_draw` in main_sdl.c and main_headless.c. Hidden when `ctrlui_active()` is 0, while the
  settings menu is up (that path never calls it) and while a host box is up (`padui_modal`, `textbox_active()`). Glyph style =
  `ctrlui_glyph_style()`. Log line `promptbar: A=Select B=Back ...` whenever the entry set changes (tests read it).
- **Accessor** (padui.c, runtime.h): `int padui_prompts(padui_prompt_t *out, int max)` fills `{PB_* button, system_message id}` for the screen up
  now, from the state padui already reads (scene, MenuClass mode, dialog / purchase / save flags, `g_ctx_kind`, the touch-only caller names,
  `main_menu_grid()`, and whether the MenuClass zone for the L/R/X/Start button exists, the same zones `menu_zone_button` taps). It only lists what
  the pad does today. 0 = no bar. `const char *padui_sysmsg(int id)` returns the game's own string.
- **Labels, no new translations**: system_message section 0 (pointer table at `GameClass+0x4de00`, entry id * 8; the table already holds the running
  language, so it is read live, nothing cached, and follows a language change). The ids are the `layout.dat` type-1 records of the game's own
  buttons (record id -> string id read from `orig/obb/layout.dat`) or the section-0 entry itself. No string for an action = glyph alone.

| Screen (condition) | Entries (button = label, sysmsg id) |
|---|---|
| Main menu (MenuClass mode 0) | A = Select 441, B = Back 440, X = Change 448 (only while the 10-entry list is up: `main_menu_grid`) |
| Item (mode 3) | A Select 441, B Back 440, L = Use 121 (zone 0x93), R = Discard 123 (0x95), Start = Organize 122 (0x94) |
| Shop (mode 13) | A Select, B Back, L = Buy 200 (zone 0x2710), R = Sell 201 (0x2711), X = Details 451 (0x18b), Start = Equipment 27 (0x18c); each only while its zone exists |
| Job / Magic / Status (modes 1, 4, 6) | A Select, B Back |
| Ability / Equip (modes 2, 5) | A Select, B Back, X = Row 457 (zone 0x18a present; B31 Q24 says 0x200000 = Row) |
| Save / load list and its Yes/No (save flag) | A Select, B Back |
| Battle command / skill / item / target lists (touch-only Battle*, SelectTargetExec, StartBattleMenuSkill) | A Select, B Back, L alone (next ready member; no game string) |
| Title press-to-start / title menu | A alone |
| Field, dialogs (DialogExec), YES_NO lists, formation, config, name entry, world map, help, purchase | no bar yet (later steps) |

  Not listed on purpose (not built yet, step 2): battle Auto / Pause / Escape keys, YES_NO B, Equip Optimize, Save Delete.
- **Keyboard**: Start had no key (step 1b placeholder). Now **Backspace = PB_START** (`button_of_scancode`). Tab stays the fast-forward hold. The
  name-entry text box (`textbox_active()`) takes Backspace before this mapping (`textbox_key(TEXTBOX_BACKSPACE)`), and the settings menu is modal
  too (Start closes it, as on a pad). `KEY_NAME` Start = "Bksp". PB_Y / Select / ZL / ZR do not exist yet; their KEY_NAME placeholders are unchanged
  and the bar does not use them.

| Key | Button | What it does |
|---|---|---|
| Arrow keys, W A S D | d-pad (also walks in the field) | move cursor / walk |
| Enter, Keypad Enter, Z | A | confirm / talk / select |
| Esc, X, Android Back | B | cancel / back; field: opens the main menu |
| C | X | secondary action (main menu Change, shop Details, Row, save list Delete with the controller UI, ...) |
| Q | L | previous member; battle next ready member; Item Use; shop Buy |
| E | R | next member; Item Discard; shop Sell |
| V | Y (PB_Y, gamepad north / top face button; step 2c) | battle: Auto on / off; Equip slot page: Optimize (step 2e); both only with the controller UI active; nothing elsewhere |
| Backspace | Start | Item Organize, shop Equipment; Equip slot page Remove all (controller UI, step 2e; there Start is no longer Back); field: opens the main menu; closes the settings menu |
| Tab (hold) | none (fast-forward) | fast-forward while held |
| F1 | none | settings menu |
| F11, Alt+Enter | none | fullscreen |
| F12 | none | screenshot of the next frame |
| Shift+Esc | none | quit |
| Backspace / Enter / Esc / arrows | (name-entry text box only) | delete / OK / cancel / move on the on-screen keyboard |

- **Checks**: headless 1280x720 `controller_ui=on widescreen=16:9`, fixtures town500 / armorer503 (shots in
  `/private/tmp/claude-501/s/900876221817/scratchpad/cui/bar/`): main menu (xbox), item (playstation), battle (keyboard glyphs), shop, save, title.
  Log lines: main `A=Select B=Back X=Change`; item `A=Select B=Back L=Use R=Discard Start=Organize`; shop `... L=Buy R=Sell X=Details Start=Equipment`;
  battle `A=Select B=Back L=-`; save `A=Select B=Back`; title `A=-`. Item and battle shots looked at (labels, glyphs, spacing fine). defcheck31: 17 of 17
  identical (controller_ui off draws nothing). Not checked: a non-English language (the table read is live; French strings exist for every id),
  the window host.

## Controller UI step 2a (2026-12-08, worker M): hide the field and title touch furniture

With `ctrlui_active()` the field Menu button, the slide pad, the title cloud icon and "TOUCH TO START" are not drawn. Hide = skip the draw only:
hit tests and the items' visible byte `+0xc` are untouched, so a tap on the hidden Menu button still opens the menu.
- **Gate** (new, separate from widescreen): `g_cui_on` (ctrlui.c) = `controller_ui != off`; the generator emits `if (g_cui_on && rt_ctrlui(c, off)) return;`
  (new table `CTRLUI_HOOKS`) and `if (g_cui_on) rt_ctrlui_pre(c, addr);` (`CTRLUI_PRE`, emitted after the ENHANCE_PRE line of the same address).
  The hooks re-check `ctrlui_active()` each call (auto mode). off + widescreen off = one extra int test, nothing else. Code: `src/runtime/ctrlui_hooks.c`.
  **Gen hash 9515e3f5 -> ec5abe75** (generator change: two tables, two emit lines).
- **Hooks**: entry `JobsMenuButton::Draw` 0x3ac178 (x0 == `FieldClass+0xfbe8` Menu or `+0xfbf0` Save: return, FieldClass = GameClass+0x350d0, GameClass as enhance.c);
  entry `JobsMenuSlidePad::Draw` 0x419458 (x0 == `FieldClass+0xfbe0`: return); pre-instruction 0x3dbe7c (the cloud `DrawImage` x, s0 = -1000, runs after
  enhance.c's widescreen `+dx` at the same address, which is kept); pre-instruction 0x3dbd20 (the `drawString` of sysmsg 38, y w3 = -2000, the call at
  0x3dbd20 inside the state-1 blink branch). The title prompt bar already shows the A glyph alone in both title states, so nothing was added.
  The world-map-in-field draws the same field widget, so one hook covers it.
- **Checks** (1280x720, `--pad-style xbox --key 5:l:1`, shots in `scratchpad/cui/2a/run/`, region test `scratchpad/outside.py`): defcheck31 17 of 17 identical;
  widescreen=16:9 + controller_ui=off, 5 scenes (title field menu battle world) pngdiff identical to a HEAD baseline built in a scratch worktree
  (removed). on vs off at 16:9: field 12447 px differ, all inside the Menu button rect (x1090-1275, y10-90), 0 outside; world map 12437 / 0 outside;
  title press-to-start: only the text rect + prompt bar (0 outside); title menu state: cloud rect + bar (0 outside). Tap at the hidden Menu button
  (`--tap 1400:1140:48`) with controller_ui=on opens the main menu: frame identical to the off run except the prompt bar (46080 px, all in the bar); opening it
  with `--key b` gives the same frame. Japanese (`FFD_LANG=0`; the headless host ignores the settings key, the window host reads it): prompt bar
  A=決定 B=戻る X=表示切替, looked at once. Hidden window host (`FFD_HIDDEN_WINDOW=1 --volume 0 --mute --run-unfocused`, town500): Menu button gone, frame identical to headless on.
  Owner pair (16:9): `scratchpad/cui/2a/owner/{field-touch,field-ctrl,mainmenu-touch,mainmenu-ctrl}.png`.
  Not tested: Config Control "Fix" (no settings key, no fixture sets +0x1a140); the Save button was never drawn in town500 / worldmap-mac (disabled there; the
  hook counted Menu and pad draws, none for +0xfbf0), so its pointer compare is untested at runtime.
- **B31 runtime claims**: Q6 Menu pointer `+0xfbe8` = V (hook hit, button gone, touch opens menu, `+0xc` untouched); Q6 Save `+0xfbf0` = not testable here (never drawn);
  Q8 slide pad pointer `+0xfbe0` = V (Draw called for that item), "Draw writes nothing" = not testable (no visible effect on touch seen; the pad is only drawn after a touch);
  Q3 cloud state 2000 unreachable = not testable; Q1 title text drawn only in state 1 on the blink branch = V (text rect differs, only there); Q4 cloud drawn in the
  menu state at (572,4) = V (not drawn at press-to-start in our shots, drawn in the menu state). Nothing refuted.

## Controller UI step 2b (2026-12-08, worker M): hide the table pills and the scrollbar caps

With `ctrlui_active()` the framed tap buttons of the MenuClass widget table whose function the pad already reaches, and the scrollbar end caps, are not drawn.
Hide = draw skip only: the table entries, hit rects and `MoveWidget` are untouched, `ctrlui_active() == 0` changes nothing.
- **Mechanism**: six new `CTRLUI_PRE` addresses (generator), handled in `rt_ctrlui_pre` (ctrlui_hooks.c). **Gen hash ec5abe75 -> 1adb66ab91ae6f9d34e19807d924bca3e2b1490b**.
  `MenuClass::DrawWidget` 0x405ed8 loop, x26 = the table entry: 0x40619c (the `DrawButton` frame call, x w2 moved to -2000), 0x405f7c (the arrow icon, x s0 = -1000),
  0x406000 (the label `drawString`, x w3 = -2000); each only when `padui_pill_hidden(entry id)`. `GameClass::DrawScrollBar` 0x3ea2c0 (x27 / x28 = top / bottom cap rect
  records, w21 = bar height minus both caps, w22 = bar y): 0x3ea494 and 0x3ea50c (the two cap draws, y s1 = -1000), 0x3ea424 (the track: y = the bar's y, height = w21 + both cap
  heights, so the track runs the whole height; thumb untouched). Applies to every `DrawScrollBar` user (list scrollbar in `DrawWidget`, `JobsMenuScrollBar`: world-map viewer).
- **Id table** (`k_pills` in padui.c next to `padui_prompts`; `padui_pill_hidden(id)` reads the screen: save scene flag `GameClass+0x4e0c8`, else MenuClass mode `+0x10`, `grid` = `main_menu_grid()`):

| id | pill | screens (MenuClass mode) | pad key that replaces it | prompt bar |
|---|---|---|---|---|
| 0x186 | Back | save scene, 0..6, 13 | B (0x400000) | B = Back (existing) |
| 0x187 | main menu Change | 0 while the entry list is up | X (0x200000) | X = Change (existing) |
| 0x94 | Item Organize | 3 | Start (tap on the zone) | Start = Organize (existing) |
| 0x18a | Row | 2, 5 | X | X = Row (existing) |
| 0x18b | shop Details | 13 | X | X = Details (existing) |
| 0x18c | shop Equipment | 13 | Start | Start = Equipment (existing) |
| 0x193 / 0x194 | shop + / - | 13 (quantity pages) | right / left | NEW: d-pad left-right glyph alone (no game string for the pair; PB_LEFT draws OVG_DPAD_LR) |
| 0x195 | shop Accept | 13 | A | NEW: A = Accept (112) instead of Select while the zone exists |
| 0x188 | Job Change | 1 | left / right (Job state 2) | NEW: d-pad glyph = Change (448) while the zone exists |
| 0x188 / 0x190 | Status Change / Ability page toggle | 6 | left / right | NEW: d-pad glyph = Change (448) or Ability (24) |
| 0x189 | Job "Change jobs" | 1 | A (Job state 2) | NEW: A = Change jobs (106) instead of Select while the zone exists |

  Kept: Use 0x93 and Discard 0x95 (they show the Item mode; the restyle step replaces them), save Delete 0x191 (no key yet), Equip Optimize 0xa8 / Remove all 0xa9 (no key yet, step 2c),
  Yes / No 0x142 / 0x143 (they are the choices), name entry 0x162 / 0x163, Config tabs 0x18d..0x18f (MenuWidget items, not table), Item Accept 0x170, and Back on formation (7), config (8),
  help (0xb), name entry, world map (the Back there is a MenuWidget button, not a table entry), because the prompt bar does not list B there yet. Run through the pad key on the headless host (below): all except Organize / Details / Equipment (their keys are the step 1c bar entries, not rerun here).
- **Checks** (1280x720 16:9, headless, `--pad-style xbox`; fixtures jobs-all (main, item, ability, equip, status, job), armorer503 `--key 1400:a:3 --key 1500:a:3` (list + quantity), town500 `--field-mode 1250:0x30005` (save),
  world-magic `--field-mode 1250:0x30007` (viewer); shots + scripts in `scratchpad/cui/2b/`, `scenes.sh`, region test `out.py`):
  defcheck31 17 of 17 identical. controller_ui off vs a HEAD baseline: all 12 shots (main, item, item list, ability, equip, status, job state 0 / 2, shop list, quantity, save, world-map viewer) pngdiff identical.
  (The baseline binary must sit in `build/` to find its fonts; a copy under the scratchpad draws blank text.) on vs off: every difference is inside the pill rects, the prompt bar (y >= 684) or a scrollbar column
  (item list / ability / equip / shop / save x 1165-1213, world-map viewer x 1221-1264); item 3378 px, ability 1955, equip 1956, shop 1959, save 3468, wm 4139 px in the scrollbar columns, 0 elsewhere on main / status / job / list.
  Tap on a hidden pill's position equals the pad key (pngdiff same): Back on the item page (tap 1100,660 = B), main menu Change (tap = X), Ability Row (tap = X), shop quantity + (tap = right), Status toggle (tap = right),
  Job state 2 Change jobs (tap = A) and Change (tap = right), save list Back (tap = B). Japanese (`FFD_LANG=0`, job state 2): bar `A=ジョブチェンジ B=戻る` + d-pad `表示切替`, looked at once (fits).
  Hidden window host (`FFD_HIDDEN_WINDOW=1 --volume 0 --mute --run-unfocused`, item page): pills and caps gone; differs from the headless shot only in the hand's bounce (1171 px at the cursor, wall-clock animation).
  Owner pair: `scratchpad/cui/2b/owner/{mainmenu-touch,mainmenu-ctrl,item-touch,item-ctrl}.png`.
  Not tested: shop sell quantity (state 7, pills shifted -0x60; same ids), Equipment 0x18c / Details 0x18b taps, Back in the Magic / Equip pages by tap (same code path as Ability), Android.
- **Findings**: Job "Change jobs" (0x189) is committed by A in Job state 2 (job changed to Warrior, the game moves on to the Ability page); left / right in state 2 flips the view (0x188). The old
  B31 Q23 "tap 0x189 = commit" has the A key as an equal. Hidden-window pass differs from headless only in animation.
- **B31 / B33 runtime claims**: Q12 caps = rects 12-15, drawn by the three calls and the track by the first: V (the caps vanish, the track fills the bar; thumb unchanged). Q13 frame / icon / label are separate draws, each skippable alone: V.
  Q16 Change X = the tap: V. Q23 Job state 2: left / right toggle and A = commit "Change jobs": V (tap = key). Q24 Row on X in Ability: V (tap = key). B33 Q49 shop + / - / Accept ids and tap-equals-key on the quantity page: V
  (state 2; state 7 and the magic-shop state 3 not run). Q52 Delete: untouched, kept. Nothing refuted.


## Controller UI step 2c (2026-12-08, worker M): battle in controller mode

With `ctrlui_active()` the battle drawer is not drawn and Auto / Pause / Escape move to the pad. `ctrlui_active() == 0`: nothing changes (controller_ui=off battle shots, also with l / r / start / y keys scripted, identical to a HEAD build).
- **Drawer hidden**: `CTRLUI_HOOKS` entry 0x4138e4 (`MenuWidget::Draw`): return when scene == 4 and x0 == `BattleClass+0x6e38` (BattleClass = GameClass + 0x44d80). That widget holds the drawer, its handle and the blinking AUTO pill (498,8), so all go; B32 Q37 V: skipping only that one call leaves the full-width party window (shot). Hit rects stay: a tap on the handle opens the (invisible) drawer, a second tap where AUTO was toggles Auto (checked at 4:3: prompt bar flag turned on). **Gen hash 1adb66ab -> dda394f17bd2aa679e08f78bd2a39eeaad6aa9c0** (one table entry).
  padui no longer lists the drawer's buttons as focus stops in controller mode (they were invisible when the drawer was open).
- **PB_Y**: runtime.h `PB_Y` (after PB_START), gamepad `SDL_GAMEPAD_BUTTON_NORTH`, keyboard **V**; `--key y` in scripts; overlay KEY_NAME was already "V". Routed through padui like the others (`battle_ctl()` in padui.c, once per logic tick, before the per-screen switch; it clears the presses it takes).
- **Keys** (only battle scene, no menu / dialog; `battle_ctl`):

| Key | State | Mechanism |
|---|---|---|
| Y | BattleClass+0x6de8 == 2 | flips `child[1]+0x12` (child = `*(*(Battle+0x6e40)+0xb0)`, 8-byte entries): persistent AUTO exactly as the tap (B32 Q35; +0x6e35 is not written). An open command list closes by itself the same tick (SetAutoModeCommand) and the party acts: with Auto on a formation-1 fight ended at the EXP screen with no more input |
| Start | state 2 | one tick of key bit 0 (`write_bits(1,0)`): BattleScene state 2's own `KeyTrigger(1)` pause, with its SE and `SoundCtrlClass::Stop(2)` (the same code as the PAUSE button; chosen over writing +0x6de8 = 5 because it keeps the sound handling). Only here is bit 0 ever sent; every KB_ constant of padui is without bit 0 |
| Start or A | state 5 (paused) | a tap at the screen centre (down, up 2 ticks later): state 5 leaves on any touch release, clears `child[2]+0x12`, sets +0x6de8/+0x6dec = 2 and plays the SE (the documented-safe way; no direct write needed) |
| L + R | both held 9 ticks (300 ms) | `child[3]+0x12 = 1`; 0 as soon as either is released. CheckEscape counts +0x7e84 to +0x7e88 (22 ticks formation 1, 123..180 for the bigger ones) while nobody acts. Formation 1: held, the battle ended back on the field with no result screen (an escape) |
| L | state 2, menu open | KB_PREV (next waiting character) |
| R | state 2, menu open | previous waiting character: the ready queue (`+0x7fe8` head, `+0x7fec` tail, 13 pointers at `+0x7ff0`) is rotated once (last entry becomes the head, only with >= 2 waiting and the game's own conditions +0x6e34 / +0x6e18 > 0), then KB_PREV pops it. Checked with 3 ready: L 2 -> 0 (queue 1 2), R -> 2 (queue 1 0), L -> 1, R -> 2 |

  L / R timing (controller UI only, battle state 2; menus and controller_ui=off keep L on the press): a press is held back; it fires on release, or after **3 ticks (100 ms)** with the other one still up; if the other one goes down inside that window nothing fires (the chord). A press of one while the other is already down never fires. So a quick L tap acts at its release (about 2 frames after a 2-frame key), a hold of L alone acts after 100 ms, and L+R together switches nobody. If R joins L later than 100 ms the L action has already happened and the chord still starts the escape at 9 ticks after both are down.
  Boss block: forcing `+0x7de8 |= 0x10` (`--fpoke 1800:0x17a98:4:0x10`) with the chord held: counter stays 0, top line "Cannot run!" (message 0xff), no escape (V). The padui log (FFD_PADUI_LOG=1) prints `battle escape n / limit, flags` every 15 frames and which character's list is open and the ready queue. No real boss formation had the bit set at its start (150..165 tried, flags 0).
- **Prompt bar** (padui_prompts; `padui_prompt_t` got `flags`, `PP_ON` / `PP_PLUS_R`): labels are the game's own strings, ids from B32 verified: **471 AUTO, 469 PAUSE, 470 ESCAPE** (the same in Japanese: the game keeps English there). Lists / targets: `A Select  B Back  L  R  Y AUTO  Start PAUSE  L+R ESCAPE` (L and R glyph alone); idle battle: the last three; result chain (state 3): A alone; paused: A and Start alone. **AUTO state is visible**: while child[1]+0x12 = 1 the Y entry has a gold plate and gold text (log shows `AUTO*`); the ESCAPE entry is lit the same way while the chord is on. The promptbar draws the L+R entry as two glyphs.
- **Test option** `--btl-win FRAME[:1]` (game.c, test section): without `:1` = B32 Q46 literally (status +0xb4 |= 0x40 on every enemy slot with +0x14 != 0): the battle ends in about 60 frames and returns to the field with NO result screens (the enemies fade, then EndBattle): Q46 "the result chain should run" = refuted for the instant write. With `:1` (natural variant: each enemy HP = 1 and AUTO on, the party kills them) the fight reaches the EXP / Gil screen and waits for A (shot r1.png): use this to shoot the result screen.
- **Q44 / Q45**: the result screen (EXP panel: Gil / EXP, per-member NEXT / EXP / AP) shows no tap cue and no icon (V, shot); one A (or a tap) ended it back to the field (V). Bottom-message wait cue not seen in these runs (not looked for).
- **Checks** (1280x720 16:9, headless, town500 `--battle 1500:1`, shots in `scratchpad/cui/2c/`): defcheck31 17 of 17 identical; controller_ui=off 16:9 battle shots (menu open; and l / r / start keys at 1800-1950, new build also with y) pngdiff same as a HEAD build. controller_ui=on: drawer gone (full-width party window); Y -> Auto on at the next tick, menu closed, EXP screen reached; Start -> paused (prompt bar A / Start), Start again resumed (log tap, bar back); L+R held -> escape on at 17 frames, battle left; boss flag forced -> "Cannot run!"; L / R sequence above; tap handle + tap AUTO position at 4:3 -> Auto on. Japanese (FFD_LANG=0): bar `A=決定 B=戻る` + glyph entries, looked at once (fits). Hidden window (`FFD_HIDDEN_WINDOW=1 --volume 0 --mute --run-unfocused`): Y, Start, Start resume all fine. Owner pair (16:9, Alba's command list open): `scratchpad/cui/2c/owner/battle-touch.png` (controller_ui off) and `battle-ctrl.png` (on).
- **B32 claims touched**: Q30 (command list opens by itself) V (menu opens at tick ~1745 with no drawer drawn); Q35 AUTO child byte, menu closes on toggle: V; Q35 ESCAPE held 1 starts / 0 cancels: V (counter); boss block + message 0xff: V (forced flag); Q33 rotate the queue for previous: V; Q37 full-width party window: V; Q37 Trigger 1 pauses and a tap resumes: V (the write-resume alternative not needed); Q34 label ids order (471 AUTO, 469 PAUSE, 470 ESCAPE): V; Q44 no wait cue on the result screen / Q45 no tap cue: V; Q46 instant status write reaches the result screens: refuted (skips them), natural variant works. Q32 (`+0xb1` hand, result triple), Q41, Q42 are untouched.
- Not tested: Android, a real boss formation (flag forced instead), the Start key while a skill / target list is open (same state 2), Escape on the result of a lost fight.

### Controller UI: Fix-mode slide pad check (2026-12-08, worker M)
Config Control "Fix" (`GameClass+0x1a140` = 2) draws the slide pad permanently. Test: town500 at 16:9 with `--fpoke 1250:-0x1af90:4:2`
(FieldClass offset of +0x1a140), a key at 1300, shot 1450. controller_ui=off: the pad is drawn (61,589 px vs the same run without the poke,
box 6..396 x 322..712 = bottom-left). controller_ui=on: identical to controller_ui=on without the poke (pngdiff "same"), so step 2a's
JobsMenuSlidePad::Draw skip covers Fix mode. B31 Q8 "Fix forces the pad drawn": V.

## Controller UI step 2d (2026-12-08, worker M): B cancels YES_NO and DIVERGE lists

With `ctrlui_active()` B picks the last row of a field select list (`MoveMessageSelect` 0x3c5834). `ctrlui_active() == 0`: nothing changes (B does nothing there, as before).
- **Mechanism**: padui (`sel_list` = CX_FALLBACK screen with MoveMessageSelect, count `FieldClass+0x39c` >= 2) on a B press asks `sel_cancel_row()`; if allowed it sets a pending row (`g_sel_pending`, log `padui: B on a select list = choose the last row N`). The result is NOT written from `padui_frame`: `MoveMessageSelect` calls `MenuWidget::Update` on the widget first and that rewrites `+0x40 / +0x44` each tick (first try from padui_frame was lost: the list stayed). So a new CTRLUI_PRE entry **0x3c5854** (right after the Update call, x20 = widget `*(FieldClass+0xfc00)`) calls `padui_select_apply()`, which writes `+0x40 = 1, +0x44 = 1, +0x48 = count - 1` (log `select list result written: row N`); the game's own code then stores `+0x398`, `SetTriggerSelectEnd`, closes the list. The B key bit is not sent for that press (KB_SOFT2 does nothing there anyway). **Gen hash dda394f1 -> a68958ed9c23316ea953022b504bd74a01d9a6b4** (one table entry).
- **Rule**: YES_NO (`FieldClass+0x390 == 0`): always (last row = No). DIVERGE: allowed unless the running list is in the exclusion table (`k_nocancel` in padui.c, B33 Q56): s7 maps 399 / 9999 ev 1 line 117 (High / Low, rows 2, target lines 118 125); s7 maps 327 / 392 ev 8 line 1 (Wager / Information / Hear an explanation, 3 rows, lines 28 3 25) and ev 8 line 46 (pagination, last row Back, 5 rows, lines 48 50 52 54 0); s11 map 2113 ev 12 line 32 (story choice, 3 rows, lines 33 49 33). Language independent (numbers only).
- **Key of the list**: the game keeps no "current event / script line" for a waiting list, so the key is (scenario `GameClass+0x19fe0`, map id `FieldClass+0xdc10`, row count, the rows' target script lines `FieldClass+0x3a8+8i+4`). The target lines are the DIVERGE operand itself (pairs text id + target line, EVENTS.md), read with evdump over scenarios 0-15: 86 DIVERGE ops found (B33 says 87, one not found by my scan), 65 end with sysmsg-style id 20 'Leave', the others are Leave variants (ids 28 / 16 / 235), No (2), Do nothing (1) and exactly the 8 table lists; no allowed list collides with a table key. Row layout (read here): `FieldClass+0x390` kind (0 YES_NO, 1 DIVERGE), `+0x39c` count, `+0x3a8 + 8i` = {text id, target line}; the list control `*(FieldClass+0xfc08)` has the rows at `+0xc8` (0x18 each, string pointer at +8), count `+0xc0`.
- **Prompt bar** (`padui_prompts`): on a select list `A = Select` (441) and, when B is allowed, `B` + the last row's own string read from the list control (Leave / No / Do nothing, in the game's language; `padui_prompt_t.text`, new field, no new strings). Not allowed: only A. Log `promptbar: A=Select B=Leave`.
- **Hand from the first frame (item 3)**: already so. The list control's `+0xb1` is 1 from the start (dump) and shots with no tap yet show the hand on row 0. Nothing changed.
- **Checks** (1280x720, headless, fixtures div902 / yn505, scratchpad `cui/2d`): defcheck31 17 of 17 identical; controller_ui=off, div902 and yn505 with an a / b / a / b key script, 3 shots each, pngdiff same as a HEAD binary. controller_ui=on: **YES_NO (yn505)**: B at frame 1300 vs A on No (down, a): shots at 1500 / 1800 / 2200 same; B vs A on Yes: differ (863961 / 288129 / 330521 px) = the No branch is taken. **DIVERGE (div902, Moogle)**: B at 1620 vs Down x3 + A on Leave: shots 1640 and 1850 same; at 1700 the A path differs by 2578 px only in timing (the tap path needs a few frames; A at 1612 or 1616 gives `same`). **Excluded list**: no reachable fixture (`--map 1200:2113:10:11:D:11` for s11 map 2113 never opened the list), so the lookup is tested by faking the list state on yn505 with `--fpoke` (kind = 1, scenario 7, map 399, rows' lines 118 / 125 = the High / Low key): bar `A=Select` only, B sends the old key bit and the list stays (log); the same with the last line 126 (no match): B writes row 1 and the bar had `B`. **Japanese** (FFD_LANG=0, div902): bar `A 決定  B やめる`, hand on 武器, looked at once. **Hidden window host** (`FFD_HIDDEN_WINDOW=1 --volume 0 --mute --run-unfocused`, div902): bar `A=Select B=Leave`, B writes row 3 at frame 1602, list gone.
- **B33 claims**: Q56 mechanism (`+0x40 / +0x44 / +0x48`, count > 1 gate, the game closes the list itself) = V, with the correction that the write must come after `MenuWidget::Update` inside `MoveMessageSelect` ("no clearing between write and read" = refuted for a write made between ticks); Q56 YES_NO last row = No = V (script took the No branch); Q56 last row Leave = V (Moogle); the 8-list exclusion data = V against shipped data (86 ops found); Q54 (advance icon) and Q55 (row frames, hook gate `this == FieldClass+0xfc08`, `+0xb1` hand) = not touched here except the `+0xb1` hand (V); the 6-7 row scroll caveat = not testable (no 7-row list reached; the result write does not depend on the scroll). "I claims" list items 5/6 (`+0x44 == 1` constant result id, count > 1 gate) = V by the working write.
- **Not tested**: a real excluded list (faked state only), a 7-row list, Android, the pad-style variants, auto mode switching.

## Controller UI step 2e (2026-12-08, worker M): pad keys for Optimize, Remove all and save Delete

With `ctrlui_active()` three touch-only buttons get a pad key and lose their pill. `ctrlui_active() == 0`: nothing changes. **Gen hash unchanged (a68958ed)**, padui.c only.
- **Mechanism: a tap on the zone's centre** (`tap_zone_id`, the `menu_zone_button` path: `padui_touch` down, up 2 ticks later). That is literally what a finger does, so MoveWidget puts the id in `+0xba8` (`GameClass+0x35008`) itself and the game's own code runs (EquipFunc / SaveSceneExec). A direct write to the field was not needed (2d showed a write between ticks can be lost). Zone flag value 4 = greyed (zones show `0xa8(7)` in the page-2 state).
- **Keys** (`pad_buttons_2e`, called in the CX_KEYPAD case before the Start / L / R zone buttons):

| Key | Screen and state | Does |
|---|---|---|
| Y | Equip (MenuClass mode 5), `+0x40` == 1 (slot page), zone 0xa8 flags & 4 == 0 | Optimize (EquipFunc `SetEquipStrong`) |
| Start | same, zone 0xa9 | Remove all (`EquipTakeOffAll`). Start was `KB_SOFT2` = Back there (padui turned B and Start into 0x400000). In controller mode Start on the Equip menu is now swallowed: Remove all on the slot page, nothing on the item list (`+0x40` == 2, pills greyed). B stays Back |
| X | save scene (`GameClass+0x4e0c8`), `+0x4e0ec` == 1 (list), zone 0x191 flags & 4 == 0, no dialog | Delete: enters the delete confirm exactly as the tap (mode 2: A = Yes, B / No = back to the list). X was `KB_SOFT1`, which mode 1 never read, so nothing is lost |

  Y and X are only taken in those states (elsewhere they keep their old meaning: battle Auto for Y, KB_SOFT1 for X).
- **Pills hidden** (`k_pills`): 0xa8 and 0xa9 in mode 5, 0x191 in the save scene (all list modes; Delete is only read in mode 1 but 4 / 5 ignore it anyway). Hit rects stay.
- **Prompt bar** (`padui_prompts`): Equip slot page `A Select  B Back  X Row  Y Optimize (145)  Start Remove all (146)`; save list `A Select  B Back  X Delete (227)` only while the key works (not in the item list, not in the delete confirm, not for dialogs). The ids are the layout.dat type-1 records 0xa8 / 0xa9 / 0x191 -> string 145 / 146 / 227 (read from `orig/obb/layout.dat`; Japanese `最強` / `全部はずす`).
- **Checks** (1280x720 16:9, headless, jobs-all equip, town500 `--field-mode 1250:0x30005`; scratchpad `cui/2e`): defcheck31 17 of 17 identical; controller_ui=off (16:9 and default) Equip page with y / start / y keys and save list with an x key: pngdiff same as a HEAD binary (4 shots x 2). controller_ui=on: Y = a real tap on the Optimize pill position (pngdiff same, 20019 px change from before), Start = tap on Remove all (same, 20511 px); in the item list (greyed) Y and Start leave the screen unchanged (same as no key). Save list: the fixture slots are empty (Delete on an empty slot = error sound, no mode change; tap and X same); with a slot filled by a save in the run copy, X = tap (shots same) and opens the delete confirm (bar `A B`), B returns to the list (same as before). All fixtures' `save.bin` shasums unchanged. Japanese (`FFD_LANG=0`): bar `A=決定 B=戻る X=整列 Y=最強 Start=全部はずす`, looked at the text once. Hidden window host (`FFD_HIDDEN_WINDOW=1 --volume 0 --run-unfocused`; keyboard key for Y is V, `--key y` in scripts): Y taps Optimize, frame same as headless.
- **B31 / B33 claims**: Q24 (Row on 0x200000 in Ability and Equip) V (already 2b), Q25 "no KeyTrigger reaches Optimize / Remove all; tap injection on rect (168,341,152x40) / (324,341,152x40) reaches them" V (zones are exactly those rects, tap = Y / Start, equipped items change); Q25 "state 1 only" V (greyed in state 2). Q52 Delete id 0x191 read only in mode 1 and the tap enters mode 2: V (written through the tap, same shots); "does nothing in modes 4 / 5" not run (no key there by design); empty slot error: seen as no mode change, the sound not heard (headless, muted) = not testable.
- Not tested: Remove all / Optimize results beyond the pixel equality with the tap, the real Delete (A on the confirm, deliberately not pressed), Android, magic / other pills.

### Controller UI step 2: RP5 pass (2026-12-08, worker M)
Head 204d684, gen a68958ed (gen-cov ea086736). `make cov`, gradle assembleCovDebug, refdiff setup-cov (`install -r`, app .cov only; installed
08:46). Defaults refdiff cov vs ref, all IDENTICAL (exact): title 17, story 79, world 99, battle 193, yn505 23, div902 19, menus 31, shop 26,
wmview 13 frames. Controller mode on the device: `tools/enhance/dev.py opt cui2 controller_ui=on widescreen=16:9` (cov app, t.ini): log
`ctrlui: active 1, glyphs xbox`, prompt bar on title / menu / battle, battle drawer hidden and the full-width party window (Vulkan / Adreno 650),
field Menu button hidden. Evidence build/gen13-mac/dev/cui2-a, -b (gitignored). Device slept afterwards (keyevent 223; dev.py had left it awake).

## Controller UI step 3 (2026-12-08, worker M): the game's own hand everywhere

With `ctrlui_active()` the player sees the game's hand cursor on the focused item on every screen padui drives, and padui's thin outline is not drawn where a hand is. `ctrlui_active() == 0`: nothing changes. **Gen hash a68958ed -> 3a6e3739** (two CTRLUI_PRE entries, generator table only; the rest is padui.c / ctrlui_hooks.c).
- **Lists (battle command / skill / item / target, config / world-map / YES_NO lists, any `JobsMenuListControl` padui drives)**: CTRLUI_PRE **0x3f4f8c** (JobsMenuListControl::Draw, at the `if (+0xb1)` test): `padui_list_hand(list)` says whether padui's focus is a cell of this list; then w8 = 1 (hand on), w24 = row, [sp+0x40] = column of the focus cell (`Draw` takes them from the cell equal to `+0xf8`; the command list is mode 0 and has `+0xf8` = -1, so the override is needed). No memory write on the list, the game draws `DrawMoveCursor` itself (art, bounce, scissor at x-32). B32 Q32 / I-item 2, B33 Q55: V (see the decomp docs).
- **Select-first semantics**: mode 1 / 2 lists (battle skill, targets) get `+0xf8` = focus cell written whenever the focus lands (`set_focus`) and `cui_sync` (every padui frame, controller UI only) re-asserts it when the game reset it to -1 (list rebuilt for the next character). A tap on the selected cell confirms, so the **first A confirms** (skill list: first A on Fire opened the targets; target list: one A on the 2nd goblin acted at once). Before step 3 a default focus was written only after a move, so a list that opened with focus on cell 0 needed select-then-confirm. If the game or a mouse tap changes `+0xf8` / `0x16a0c`, the focus follows (so the mouse still works in controller mode). Mode 0 lists (battle command list, a tap confirms) are unchanged: first A = confirm as before.
- **Title rows** (state 3, `GameClass+0x17634`, widget `+0x169e8`): `GameClass+0x16a0c` is kept equal to the focused row's id (B31 Q2), so `TitleSceneDraw` draws its hand there from the first frame and the row's selected look; one A (a tap on that row) is the "second tap" and runs it (New Game / Help each ran with one A). Written on every focus change and re-checked each frame; a changed field (mouse) moves the focus.
- **Everything else** (config sliders / option buttons, world-map viewer tabs, formation members, name entry buttons, dialog buttons (DialogExec), the save-scene Yes/No shadow target): CTRLUI_PRE **0x3d8c70** (MainDraw after DialogDraw, before the wipe, x19 = gfx): `padui_hand_draw` calls `GameClass::DrawMoveCursor` 0x3e918c (the same art and `+0x17540` bounce as the lists; nested guest call with the registers saved, as enhance.c) at x = item left - 16 (title convention, min 0), y = item centre - 16. No game art copy in files. Skipped there: list cells (their own hook), title rows, mode 3 item-use members (ItemFunc draws its own hand after the select tap).
- **Outline**: `g_hand_drawn` is set by the list hook, the generic draw and the title sync; `padui_draw` skips the outline for that frame (controller UI only). Controller UI off: the outline is drawn exactly as before.
- **First press**: with the hand always visible, a pad press after a mouse / script touch now acts at once in controller mode (`was_shown = g_show || ctrlui_active()`); the outline-only first press stays with controller_ui off.
- **Checks** (1280x720 headless, shots `scratchpad/cui/3`, hand found by centroid of near-white pixels and by eye): **battle command list** (town500 `--battle 1500:1`): hand on Attack at frame 1900 with no key, after Down it is 81 px lower (y 134 -> 215 = one 43-unit row), A = tap on the focused cell (Black Magic -> skill list, hand on Fire, Down moved it, the highlight and hand coincide); **target list**: hand on cell 0 at once, Down -> cell 1, one A acted; **title menu** (fresh title, A at 500): hand on New Game at 700, Down -> Help, one A opened help (log `A = tap ... item 6`); **config** (menu -> Config): hand on the BGM slider at 1700, Down -> SE row (see left below); **world-map viewer** (`world-magic --field-mode 1250:0x30007`): hand on the first list cell, Right -> Dungeon tab; (town500: empty list, hand on the Town tab); **formation** (menu -> Row): hand on member 1, Down -> member 2; **dialog** (menu -> Quick Save): hand on No (default) and, after Left, on Yes (x 339 vs 763 in px); **save-scene Yes/No** (title Resume): hand on No (it covers the X icon of the pill); **name entry** (`--field-mode 1250:0x30003`): hand on Accept; **widescreen=16:9** battle: hand on Attack. defcheck31: **17 of 17 identical**. controller_ui=off shots vs a HEAD binary (battle with down / down / a keys, title with keys, config, YES_NO yn505, formation, quick-save dialog, world-map viewer; 19 shots): **all identical** (baseline = a copy of the HEAD-built binary placed next to the new one in build/ and removed after: a copy elsewhere loses the fonts; no worktree was needed because HEAD was clean). Hidden window host (`FFD_HIDDEN_WINDOW=1 --volume 0 --mute --run-unfocused`, battle): same focus log and hand positions (1003,134) / (1006,215) as headless, A taps cell 1.
- **Left with a second hand / the outline**: **config**: the game's own row hand (a layout entry that appears on the row after a tap selects it, existing touch behaviour) shows next to ours after the first A and stays on that row when the focus moves on; fixing it needs the config row selection (`+0xb4` of the row containers) driven by the focus. Every other padui screen listed above has the hand and no outline. Not tested: shops / purchase, password, card game (no pad path), a non-English language, Android, the pad-style variants, auto mode switching mid screen.

## Controller UI step 4a (2026-12-08, worker M): main menu = one command window

With `ctrlui_active()` the main menu (MenuClass mode 0, `DrawMainMenu` 0x409e80) shows the ten entries as plain text rows in the command window (record 0x2b, 375,0,264x279), the game's hand at the selected row, no per-entry frames; party list and the Time / Gil window (0x2c) stay. `ctrlui_active() == 0`: nothing changes (also with widescreen). **Gen hash 3a6e3739 -> f674f580** (three CTRLUI_PRE entries).
- **Records** (enhance.c `layout_ctrl`, `layout_apply`): ids 0x33..0x3c (only the main menu reads them, B31 Q14; not shared like 0x2a, so they are patched globally, not scoped; 0x2b / 0x2c are untouched, the window is already one). Controller layout: x 424, y 14 + 25 * i, w 200, h 25, label flags 0x10 (left, vertically centred; layout.dat has 0x12 = centred in the 130x55 button). y / w / h / flags are patched from their own pristine copy (the way `layout_sync` does x: a changed value that is not what we wrote = the game reloaded the table = new pristine); x goes through `layout_apply` with the controller x as the base, so the widescreen `+dx` composes on top (x = 424 + dx). Rows end at y 264, inside the mode 7 swipe scissor (record 0x2d, 268 high).
- **Frames and hand**: CTRLUI_PRE **0x40a0bc** and **0x40a428** (the two `DrawBorderWindow` calls of the normal and the mode 7 loop, w2 = x) move the entry frames off screen; **0x40a6c8** (the cursor's `DrawCursor`, w1 = record x - 8) moves the hand 22 further left so it stands before the label. These three follow `rt_cmd_layout()` (the layout that is actually applied), not `ctrlui_active()`, see the hold below.
- **Switching** (`layout_sync`, every frame, also with widescreen off): on a change the records are rewritten and the main-menu hit cells (MenuClass+0x8a4 table, ids 0x33..0x3c, only entries that still hold the old rect) are rewritten to the new ones (`widget_ctrl`), so a tap hits the row that is drawn. **Hold**: the tap that switches auto mode to the touch look is hit-tested a few frames later against the new cells (found by test: a tap on the window's Config row opened Row, the grid cell under it), so the window layout is kept for 30 frames after the pointer takes over, then the grid returns.
- **Keys**: padui's main-menu left/right = +-1 and up/down = +-2 remap is skipped with `ctrlui_active()`; up / down are the game's own (+-1 mod 10), left / right unused.
- **Checks** (1280x720 headless unless noted, `scratchpad/cui/4a`): defcheck31 **17 of 17 identical**; controller_ui=off main menu + Item shot (down, down, a) at 1024x768 widescreen=off, 1280x720 16:9, 2560x720 fit **same as a HEAD binary** (pngdiff, 6 shots); with controller_ui=on the Item, Save scene (town500 `0x30005`) shots are same as the HEAD build, and Status / Equip / Job / Config pages are same with the HEAD key sequence (HEAD steps the grid by 2, so the keys differ). controller_ui=on: 4:3 (widescreen off 1024x768), 16:9, fit 32:9 (2560x720): window as described (looked at 3); hand on Item at start (y 136), Down x2 -> Equipment (230), Up x3 from Item -> Save (hand y 465 vs row y 469 = wrap), A opens Item / Config (Down x5, A) / Status (member select, hand on Aigis) / Job (Up x2, A); a tap on the Config row (880,376) opened Config. Auto: key -> window, tap on an empty spot -> grid, key -> window; tap on a grid cell after the grid returned -> Config; tap on the window row right after a key -> Config; tap on the Config row of the window after key / tap / key -> Config. Japanese (`FFD_LANG=0`): looked at once, fits (text starts ~20 px further right than English). Hidden window (`FFD_HIDDEN_WINDOW=1 --volume 0 --mute --run-unfocused`): hand on Item at (809,137), like headless. Owner pair: `scratchpad/cui/4a/owner/{mainmenu-touch,mainmenu-ctrl}.png`.
- **Not done / not tested**: mode 7 (swipe) and mode 9 were not entered (they go through the same two loops, both hooked); Android; the 4:3 hand touches the first letter of "Item" slightly (hand art is wider than the 22 px shift).

## Controller UI step 4b (2026-12-08, worker M): frameless list rows, Item mode tag, single config hand

With `ctrlui_active()` the list pages lose the per-row frame art; the Item page's Use / Discard pills become a host tag. `ctrlui_active() == 0`: nothing changes. **Gen hash f674f580 -> 07fe7022** (CTRLUI_PRE grew by 18 addresses).
- **Frameless rows** (CTRLUI_PRE, w2 = x of the per-row `DrawBorderWindow` set to -2000; text, icons, counts are separate calls): Item list 0x40c51c, Ability 0x40bb5c + the slot bars 0x4103e0 / 0x4105a8 (`DrawAbilityWindow` 0x4101e8) and 0x3ae07c (`JobsMenuEquipList::Draw` slot bar), Magic 0x40d208 / 0x40d7f0, Equip 0x40dda0 (slots) / 0x40e6ac (list), Help `DrawHelpColumn` 0x405c4c. Status (mode 6) looked at: unchanged by the Ability-window hooks (no frames lost, nothing missing).
- **Item mode pills**: 0x40c268 / 0x40c2f8 (the two pill `DrawBorderWindow`s), 0x40c1b4 / 0x40c1cc (`DrawLayoutData` 0x93 / 0x95 labels) and 0x40c390 (the mode hand) moved off screen; `padui` k_pills 0x93 / 0x95 -> L / R so the zones stay tappable and the bar no longer lists L / R. The host tag (`item_tag_draw` in promptbar.c, `padui_item_mode()` = MenuClass+0x2bc, 0 Use, 1 Organize, 2 Discard, only on the Item page with its mode zones) sits at the top right of the page (right edge 0.967 of the window, 4:3 and 16:9) with the current mode on a lit plate; Organize shows no plate; during the member pick of Use (zone 0x93 gone) the tag stays without a plate.
- **Config single hand**: the game's row hand (the row widget with +0xb4 set by a tap) is a `DrawCursor` call at the end of `JobsMenuButton::Draw` (0x3ac854), the row container draw (0x3ae9f0) and the widget draw at 0x417278; CTRLUI_PRE at those three moves x (w1) to -2000 while the menu mode (MenuClass+0x10) is 8 (config page). padui's hand (`padui_hand_draw`) is the only one, it follows the focus.
- **Save-scene Yes/No** (keypad shadow target): `padui_hand_draw` draws the hand 52 instead of 16 px left of the pill, clear of the X / check icon.
- **Checks** (`scratchpad/cui/4b`, 1280x720 headless): defcheck31 **17 of 17 identical**; controller_ui=off, 16:9: Item, Item use (member pick), Ability, Magic, Equip, Help (2 shots), Status, Config, Save (slot list), Resume Yes/No = **11 of 11 pngdiff-identical** to a build of HEAD (`head-4b`, copied next to the new binary for the run, since a copy elsewhere loses the fonts). controller_ui=on 16:9: all pages looked at (Item Use -> LB lit, L / R -> tag follows (Use -> Discard), Start (Organize) tag without plate, member pick, Ability slot bars frameless, Status clean, config hand single, Down moves it); 4:3 (1024x768 widescreen=off): same set, looked at Item, Config, Yes/No; Japanese (`FFD_LANG=0`): Item tag reads つかう / すてる, fits; hidden window (`FFD_HIDDEN_WINDOW=1 --volume 0 --mute --run-unfocused`, ffd): R on the Item page -> Discard lit. Owner pair: `build/controller-ui/owner/4b/item-touch.png` / `item-ctrl.png`.
- **Not done**: mode 7 (V, same loops as 4a: the draw sites are in the hooked list, no swipe entry) and mode 9 (no entry found); Android; the shop / purchase pages.

### Controller UI steps 3-4b: RP5 pass (2026-12-08, worker M)
Head 49446ee, gen 07fe7022 (gen-cov 62f01546). `make cov`, gradle assembleCovDebug, refdiff setup-cov (app .cov only; installed 10:06).
Defaults refdiff cov vs ref, all IDENTICAL (exact): title 17, story 79, world 99, battle 193, yn505 23, div902 19, menus 31, shop 26,
wmview 13 frames. Controller mode on the device (`dev.py opt cui-on controller_ui=on widescreen=16:9`, cov app): log `ctrlui: active 1,
glyphs xbox`, backend 6 (Vulkan); main menu = the step-4a command window with the game hand on Item and the bar A Select / B Back / X Change;
battle = the game hand on Attack, drawer hidden, bar with Y AUTO / Start PAUSE / LB+RB ESCAPE. Evidence deleted after the check. Device slept.

## Controller UI step 5a (2026-12-08, worker M): Help "Controls" page (host only)
- **What**: with `ctrlui_active()` the Help list (MenuClass mode 0xb, +0x88c < 2; +0x88c reads 1 in the list, 2 on a page) gets a host
  "Controls" entry in the title strip (no room above row 0: list window 0x179 y 24, row 0 y 26, B34 Q64): a pill with the d-pad + A glyphs
  (no game string means "Controls"; 506 "Control" is the touch walk-style setting). padui (CX_KEYPAD branch): Up on row 0 (+0x890 == 0) moves
  the focus to the pill (pulse swallowed, no wrap); Down returns; A opens `src/host/controls_page.c` through `padui_controls_open` (padui_modal);
  A or B closes it; B on the pill leaves Help (0x400000). The page: glyph -> game string, d-pad/stick Move (glyph only), A Select 441,
  B Back 440, X Change 448, Y AUTO 471, Start Menu 443 / PAUSE 469, L/R Change 448, LB+RB ESCAPE 470; keyboard style adds Tab Fast 171 and
  F1 Config 30. Prompt bar on the Help list A Select / B Back, on a game page B Back; Back pill 0x186 hidden in mode 11.
- **Gen hash unchanged** 07fe7022 (host only; CMake globs pick up the new file).
- **Checks** (1280x720 / 3840x2160 / 1024x768 headless): controller_ui=off pngdiff identical to the pre-change binary (5 scenes at 720p and 4K,
  help list/page shots at 16:9 and 4:3). On: Up at row 0 sends no key (no wrap), Down returns, A opens the page, B closes it (list unchanged
  apart from the pill box), Down + A still opens How to Play, B on the pill leaves Help. Looked at: 16:9 pill, xbox and keyboard pages, 4:3 pill.
- **Open**: the game hand stays on row 0 while the pill is focused (two cursors; hiding it needs a pre-hook at the 0x17c highlight draw
  0x405ca0); the list does not scroll to follow the pad past row 6 (B34 Q67: write +0xbe4 or MenuClass::ScrollTo 0x4037e8); page up/down
  scroll (B34 Q29); window host and Android not run; touch while the pill or page is up untested.

## Controller UI step 5b (2026-12-08, worker M): Help list polish (one cursor, scroll follows the pad, page scroll)
- **One cursor**: CTRLUI_PRE 0x405cb0 (the 0x17c row highlight / hand draw in DrawHelpColumn) moves it off screen (x = -2000) only while
  the host Controls pill has focus (`padui_help_focus() == 1`).
- **List scroll follows the pad** (B34 Q67): `help_scroll_tick` in padui writes +0xbe4 only on a tick where +0x890 changed, so a touch drag is
  never snapped back; keeps the row inside the 308 view (pitch +0xbf4 44). 15 rows: Down x9 = scroll 132, row 14 = 352 (= 44*15-308), wrap to 0 = 0.
- **Page scroll** (B34 Q29): on a page (+0x88c == 2) Up/Down move +0xbe4 by one 24-unit line, clamp 0..24*(lines-1)-308 with lines = the
  table at GameClass+0x7bfd8 indexed by +0x890. Prompt bar on a long page: d-pad up/down glyph (no game string) + B Back (`PB_UP` -> `OVG_DPAD_UD`).
- **Gen hash e01804b2** (was 07fe7022; baseline rebuilt and reproduced 07fe7022). Off: scenes.sh 5 scenes at 720p and 4K IDENT 10/10, help
  list/page shots at 16:9 and 4:3 IDENT 6/6 (the baseline binary must sit in build/: a copy elsewhere loses the fonts). On: pill focus shows
  one cursor; "Combat" page scrolls and stops at its last line; a --drag on the list still scrolls and is not snapped back.
- **Open**: window host, Android (next RP5 pass), long pages in other languages; about one blank line of margin at a page bottom.
- **5c fix (M review)**: 5b put `case 0x405cb0` straight after the step-4b case list, so the 4b frameless-row cases fell into its condition and
  the row frames came back everywhere except while the pill had focus. Split again (4b cases unconditional as in 49446ee). The 0x17c hand now
  stays hidden while the Controls page is open too (`padui_help_host()`: the pill has the focus, modal or not). The page panel is opaque
  (0xff100c08; list text showed through). Checked: Item rows frameless again, page shot without the row-0 hand, controller_ui=off 5 scenes
  at 720p identical to the b82 baseline.

## Controller UI: oncheck (2026-12-08, worker M; orchestrator rule after 5c)
Every controller-UI step now runs `bash tools/enhance/oncheck.sh` next to the defaults check (defcheck31, controller_ui=off): controller_ui=on,
16:9, 1280x720 headless shots of title (press to start + title menu), field, battle, YES_NO (yn505), main menu, item, help (list, pill, page),
10 shots, byte-compared with the ON baseline of the last green step in build/controller-ui/onbase/ (gitignored). Screens a step did not mean to
change must be IDENT; intended diffs are listed in the step's notes; `oncheck.sh --update` refreshes the baseline once the step is green
(diff shots land in build/controller-ui/oncheck-diff/). Baseline made 12-08 from dc15da3 (gen e01804b2); two runs 10/10 IDENT (deterministic).

### Controller UI steps 5a-5c: RP5 pass (2026-12-08, worker M)
Sources as of dc15da3 (gen e01804b2, gen-cov b5cf0d75); cov APK built 10:34:42, installed 10:34:45 (.cov only). Defaults refdiff cov vs ref all
IDENTICAL (exact): title 17, story 79, world 99, battle 193, yn505 23, div902 19, menus 31, shop 26, wmview 13. Controller mode smoke on the
device (dev.py opt, 16:9): ctrlui active 1, glyphs xbox, backend 6. The Help screens themselves are not on a device route (dev.py has no Help
scene); checked headless only. Evidence deleted, device asleep.

## Controller UI step 6a (2026-12-08, worker M): shops
- **What**: CTRLUI_PRE 0x408164 / 0x408238 (DrawShopBg Buy / Sell tab frames) and 0x408874 / 0x409354 (buy / sell list row frames): the
  DrawBorderWindow x (w2) moved off screen, like the 4b rows; hand, icons, prices, tab text stay. Quantity page needed nothing new: k_pills
  already hides + / - / Accept (0x193 / 0x194 / 0x195) in mode 13 and the bar shows A Accept, B Back + the d-pad glyph.
- **Gen hash 91fa54ec** (was e01804b2). Off: scenes.sh 5 scenes at 720p and 4K IDENT 10/10, off shop shots (buy, sell, quantity, sundries)
  4/4 IDENT vs the pre-6a binary. oncheck 10/10 IDENT (run twice, worker + M). On (armorer503, sundries507, 16:9): frameless rows, tab frames
  gone; a tap on the hidden + zone still counts X 1 -> 2 (same as off).
- **Open**: on the quantity page the inactive tab keeps the game's dark alpha-0x80 FillRect (the game's own "disabled" look, kept); the tab
  strip is still the game's backing band; 4:3 shots taken but not looked at; Japanese, window host, Android not run.

## Controller UI step 6b (2026-12-08, worker M): YES_NO / DIVERGE rows
- **What**: CTRLUI_PRE 0x3f4c08 / 0x3f4d6c (JobsMenuListControl::Draw per-row DrawBorderWindow, w2 = x, x20 = list) move the row frame off
  screen only when x20 == *(FieldClass+0xfc08) (the field YES_NO / DIVERGE list); battle and other lists keep theirs. The list already has
  its own DrawWindowFrame, so the choices read as text rows with the game hand in one window.
- **Gen hash bd97a600** (was 91fa54ec). Off: 5 scenes at 720p and 4K IDENT 10/10, off yn505 / div902 shots 4/4 IDENT vs pre-6b. oncheck 9/10,
  only yn/p.png (intended, bbox 1013,365..1168,544); battle IDENT. On: B (step 2d cancel), A and a tap on a row give the same after-shots as
  the pre-6b binary (yn505, div902 at 16:9).
- **Open**: lists with more than 6 rows (scroll arrows) not covered; 4:3 shots not looked at; Japanese, window host not run.

### Controller UI steps 6a-6b: RP5 pass (2026-12-08, worker M)
7f755d5 (gen bd97a600, gen-cov fd291176); cov APK built 10:52:34 (sources 10:49:37). Defaults refdiff cov vs ref all IDENTICAL (exact): title 17,
story 79, world 99, battle 193, yn505 23, div902 19, menus 31, shop 26, wmview 13. controller_ui=on smoke: ctrlui active 1. Evidence deleted, device asleep.

## Controller UI step 6c (2026-12-08, worker M): compact save list, PLAN ONLY (waiting for B Q68)
Feasibility (no code yet). P = 44 (6 rows, 2 text lines) by CTRLUI_PRE register overrides (the hook runs before its instruction, so it sits on
the instruction after the literal's mov): DrawSaveSlot 0x3eebb0 w10 = P (row y = slot*P - scroll), 0x3eec5c w4 = P (DrawEdge height, call
0x3eec60; the cull `cmn w20,#0x58` at 0x3eebcc can stay, scissor clips), UpdateSaveSceneMode 0x3ecec0 w2 = P (SetScroll pitch), touch row
widgets AddWidget 0x3ecd50 / 0x3ecdb8 / 0x3ece20 / 0x3ece88 (w5 = h = P, w3 = y - k*(0x58-P)). Row content: layout records 0x120-0x138 (14-byte
records, x +5, y +7, h +13) are used only by DrawSaveSlot / DrawSaveSlotList / DrawSaveSlotInfo: patch them like enhance.c layout_ctrl (pristine
copy, restored when off). Line 1 (y 72): File 0x120 x32, place 0x123 x132, 0x137 x304, Time label 0x129 ~x410, value 0x138 ~x526. Line 2 (y 90):
name 0x12a x36, LV 0x126 x140 + 0x12c right at 204, job 0x12b x226, HP block 0x127/0x12d-0x12f at x330, MP block 0x128/0x130-0x132 at x470.
Dropped (y -2000): JLV 0x133-0x135, portraits 0x136. Empty box 0x122 h = P. The hand follows (row y + rec 0x120 y - 4).
**Blocker**: only 4 touch row widgets (ids 0x4e20..0x4e23); the release handlers (SaveSceneExec 0x3da08c, MenuClass 0x406d1c) map
id - 0x4e20 to the slot, so rows 5-6 would not take a tap. Q68 to B (scroll in the mapping? capacity for more widgets? other 4-row literals?);
fallback P = 66 (4 rows). Fixture with filled slots: copy build/fixtures/town500/save.bin to scratch, `tools/saveedit/saveedit.py copy-slot
SAVE 15 N`; open with --field-mode 1250:0x30005.

## Controller UI step 6d (2026-12-08, worker M): Config page
- **Sliders** (JobsMenuHolizontalBar::Draw, x20 = item, value +0xa8 of +0xa4): CTRLUI_PRE 0x418c38 draws ten segments with MtxGraphics3D::FillRect
  f_372d44 (lit up to floor(value*10/max) with the game's gradient 0x00c8c8ff -> white sampled per segment, unlit 0x2c2c3cff) and moves the
  game's own gradient call off screen; 0x418c74 (thumb icon, s0) and 0x418ca8 (thumb frame, w3) off screen. Pad step 10% and touch drag unchanged.
- **Control row dropped** (InitMenuItemCtrl case 2, page 0 = MenuClass x26+0x28 == 0): 0x3f84e0 skips label 0x1a9, 0x3f876c starts the option
  group loop at 1 (ids 0x1b4..0x1b6 never built, unreachable), 0x3f8538 / 0x3f8824 move the minimap label 0x1aa and buttons 0x1b7 / 0x1b8 up 65.
  Page 1 = BGM / SE / Display minimap. Built at page init, so an `auto` switch while the page is open takes effect at the next rebuild.
- All seven gated by `ctrlui_active()` at the top of rt_ctrlui_pre. **Gen hash 4fc549f3** (was bd97a600). Off: 5 scenes at 720p and 4K IDENT
  10/10, off config page (plain and after a drag) IDENT vs pre-6d. oncheck 10/10 (worker + M). On: Left/Right on BGM 100 -> 90 -> 80 -> 70, one
  segment each; a touch drag gives the same value as off (thumb ~37% vs 3 lit segments).
- **Open**: the empty 4th row frame stays (DrawConfig); page tabs 1 2 3 and the Back pill still drawn (config has no prompt bar yet, L/R page
  keys = B31 Q28); the hand overlaps the first segment slightly; Japanese, window host, Android not run.
**6c BUILT (2026-12-08, B35 answered Q68: MoveWidget adds the scroll, 32-entry widget table, ids 0x4e24.. free).**
- Hooks (CTRLUI_PRE): AddWidget 0x411644 callers 0x3ecd50 / 0x3ecdb8 / 0x3ece20 / 0x3ece88 get h = 44 and y - 44k; 0x3ece8c (after the 4th)
  adds rows 5-6 (ids 0x4e24 / 0x4e25, w 0x250, type 8) by calling f_411644 with the stashed menu / x / y, registers restored; SetScroll pitch at the
  `bl` 0x3ecec0 (the `mov w2,#0x58` is 0x3ecea8, w2 untouched in between); DrawSaveSlot 0x3eebb0 w10 = 44 (row y), 0x3eec5c w4 = 44 (DrawEdge h);
  only two 0x58 literals there, the `cmn` cull at 0x3eebcc stays. Records 0x120-0x138: `layout_save` in enhance.c (x / y only; record h is 0),
  pristine copy restored when off. The hand needed no change.
- **Latched** (M review): the compact layout is chosen at the first AddWidget (0x3ecd50) from ctrlui_active() and kept until the next widget
  build (`rt_save_compact()`, also drives layout_save), so widgets, scroll, rows and text agree when controller_ui=auto switches mid-scene.
- **Gen hash ceb202f2** (was 4fc549f3). Off: 5 scenes at 720p and 4K IDENT 10/10, off save list IDENT vs pre-6c. oncheck 10/10 (worker; M after
  the latch). On (filled-slot fixture, see plan above): 6 rows, two lines each; Down x7 = hand on File8, scrolled (M, after the latch); a tap on
  File6 moves the hand, a second tap opens the File6 confirm as the pad pick does; B closes.
- **Open**: text sits in the upper part of each row; scrollbar thumb size unchanged; Japanese, window host, Android not run.

### Controller UI steps 6c-6d: RP5 pass (2026-12-08, worker M)
03b6b38 (gen ceb202f2, gen-cov 08e9806e); cov APK built 11:23:45 (sources 11:22:05). Defaults refdiff cov vs ref all IDENTICAL (exact): title 17,
story 79, world 99, battle 193, yn505 23, div902 19, menus 31, shop 26, wmview 13. controller_ui=on smoke: ctrlui active 1. Evidence deleted, device asleep.

## Controller UI step 6e (2026-12-08, worker M): battle lists as a command window
- **What**: the battle command, skill, item and target lists draw their rows through the same JobsMenuListControl::Draw sites as 6b
  (0x3f4c08 / 0x3f4d6c, x20 = list). The 6b case gains an `else if` for scene 4 (GameClass+0x175f8 == 4): every list row frame / gradient moves
  off screen, the text sits in the pane's own window, the game hand (step 3) marks the row. The field YES_NO / DIVERGE branch is unchanged.
- **Gen hash unchanged ceb202f2** (no new hook address). Off: 5 scenes at 720p and 4K IDENT 10/10 vs pre-6e. oncheck 9/10, battle/p.png the
  intended diff, yn IDENT. On: Down moves the hand to Red Magic, A opens the skill list (frameless, readable over the battlefield; M check
  with bash-run keys); Down/A and a tap pick the same as pre-6e (after-shot differs only inside the pane).
- **Open**: the selected-row highlight is gone (hand only); the skill / item lists' Back pill (B8 / B10) still drawn; 4:3, Japanese, Android
  not looked at. RP5 pass batched with the next steps.

## Controller UI step 6f (2026-12-08, worker M): world-map viewer pad zoom
- **What** (padui.c only, host side): in MenuClass mode 0x10 with ctrlui_active(), Y = zoom in, X = zoom out (both unused there), 0.5 per
  press within 1..3.5: `worldmap_zoom()` writes zoom +0xc60 / +0xc64 (as the pinch does) and rescales pan now +0xc58 / +0xc5c and target
  +0xc68 / +0xc6c around the view centre (pan' = 192 - (192 - pan) * z'/z); ExecWorldMap's clamps still apply. Log `padui: world map zoom a -> b`.
  The game's +0x18 held-widget guard is not used (it read nonzero while idle and blocked every press). Prompt bar mode 0x10: A Select 441,
  B Back 440, Y and X glyphs alone (no game string for zoom).
- **No pad pan**: the SDL host forwards only the left stick (`padui_stick`, main_sdl.c ~726); a right-stick pan needs a host axis handler +
  a padui call writing the pan target +0xc68 / +0xc6c.
- **Gen hash unchanged ceb202f2.** Off: 5 scenes at 720p and 4K IDENT, viewer panel off shot IDENT vs pre-6f. oncheck 10/10. On (world-magic
  --field-mode 1250:0x30007): Y, Y = 1.0 -> 1.5 -> 2.0, X = 2.0 -> 1.5, more Y stops at 3.5 (log; M rechecked Y x2 and the bar).
- **Open**: the game's Back pill (bottom right) overlaps the prompt bar in mode 0x10 (k_pills mode bits stop at 15, bit 16 = PM_SAVE: needs
  a wider mask); pinch / drag not testable headless (touch path unchanged); right-stick pan.

## Controller UI step 6g (2026-12-08, worker M): config L / R pages, bars, Back pills in config and the world-map viewer
- **Config L / R** (mode 8): `config_tab_tap()` (padui.c, CX_FALLBACK) reads the page at MenuClass+0x28 and taps the tab id 0x18d + page +- 1
  like `tap_zone_id`; clamps at the ends (the game has no wrap). Bar mode 8: A Select 441, B Back 440, LB / RB and d-pad glyphs (no label).
- **k_pills mask** is now uint64_t: bits 0..31 = MenuClass mode, PM_SAVE bit 32, PM_GRID bit 33; Back 0x186 gains modes 8 and 0x10. The
  world-map viewer's Back is a JobsMenuButton (id 1, 128x40), not a table pill: `padui_worldmap_back(item)` in rt_ctrlui case 0x3ac178 skips its
  draw in mode 0x10 (hit rect stays).
- **Gen hash unchanged ceb202f2.** Off: 5 scenes at 720p and 4K IDENT, config and viewer off shots IDENT vs pre-6g. oncheck 10/10. On: R R L L =
  page 1 2 3 2 1, extra R on 3 / L on 1 do nothing; a tap on tab 3 switches; B leaves config and the viewer; viewer without the Back pill.
- **Open**: the config page tabs 1 2 3 (MenuWidget items, not table pills) are half under the prompt bar; the header "Config N" already shows the
  page, so hiding the tab art in controller mode (hit rects kept) is the likely fix.

## Controller UI step 6h (2026-12-08, worker M): world-map viewer right-stick pan, config tabs hidden
- **Pan**: SDL right-stick axes (main_sdl.c; Android uses the same host file) -> `padui_stick2(x, y)`; keyboard I / J / K / L (unused before) ->
  `padui_stick2_key`; headless keys `stick2-up/-down/-left/-right`. `worldmap_pan()` (padui.c, once per logic tick) acts only in mode 0x10 with
  ctrlui_active(): radial deadzone 0.25 (rescaled), 12 px per tick at full deflection, writes only the pan target +0xc68 / +0xc6c (ExecWorldMap
  clamps to [384 - zoom*384, 0]). Pan is in screen units, so a fixed step already gives the same screen speed at every zoom (orchestrator asked for
  zoom scaling; not needed). Stick right = view right (content left). The settings menu blocks it. Bar mode 0x10 gains a right-stick glyph
  (`OVG_STICK_R`; "IJKL" in keyboard style).
- **Config tabs 1 2 3** (JobsMenuButtons ids 0x18d..0x18f, mode 8): draw skipped in controller mode via rt_ctrlui 0x3ac178 (`padui_config_tab`),
  hit rects kept; the header "Config N" shows the page; L / R (6g) switch.
- **Gen hash unchanged ceb202f2.** Off: 5 scenes at 720p and 4K IDENT, viewer and config off shots IDENT vs pre-6h. oncheck 10/10. On: zoom 2, pan
  target -234 -> -384 and holds (clamp), down clamps alike, stick left back to 0; at zoom 1 the target stays (0, 0). Both builds warning-free.
- **Open**: real pad and SDL key path not exercised (scripted keys only); speed untuned.

### Controller UI steps 6e-6h: RP5 pass (2026-12-08, worker M)
a7b0397 (gen ceb202f2, gen-cov 08e9806e); cov APK built 11:50:53 (after the 6h commit 11:50:49). Defaults refdiff cov vs ref all IDENTICAL (exact):
title 17, story 79, world 99, battle 193, yn505 23, div902 19, menus 31, shop 26, wmview 13. controller_ui=on smoke: ctrlui active 1. Evidence deleted,
device asleep. The new right-stick / IJKL path and the world-map viewer were not driven on the device (no device route).

## Controller UI step 6i (2026-12-08, worker M): formation hint hidden, name entry box opens by itself
- **Formation** (main menu Row, mode 7): CTRLUI_PRE 0x40a310 (DrawMainMenu, the sysmsg 35 DrawStringMultiLine "Tap a different location ...",
  y w3) off screen while ctrlui_active(), as step 2a did for sysmsg 38. Bar mode 7: A Select 441, B Back 440.
- **Name entry**: CTRLUI_PRE 0x401d8c (NameInputFunc state 0, after `ldrb w8,[GetTouchInfo()+0x10]`): w8 = 1 once per entry (B33 Q58, one fake
  touch tick) while ctrlui_active(), so the text box opens by itself; `padui_name_auto()` resets when the screen is not name entry (mode 0xf).
- M review added ctrlui_active() tests to both cases (redundant: the general gate in rt_ctrlui_pre already covers them).
- **Gen hash 5a269aee** (was ceb202f2). Off: 5 scenes at 720p and 4K IDENT, off formation / name entry IDENT vs pre-6i. oncheck 10/10 (worker; M
  after the gate). On: formation without the hint (M: jobs-all, B, 4 downs, A; off with 2 downs shows the hint); name entry (town500
  --field-mode 1250:0x30003, FFD_TEXTBOX=1): the box opens once, B closes it and it stays closed, "AB" typed and accepted (worker).
- **Open**: formation's Back pill overlaps the bar (adding mode 7 to the 0x186 k_pills entry would also map B to the Back zone, which differs from
  the game's B there); the wider auto-mode question below.
- **Auto mode note** (corrected by 6j): WRONG as first written. rt_ctrlui and rt_ctrlui_pre already return early when !ctrlui_active() (after the 4a
  layout cases), so every draw hook follows auto; the real fault was the 6c latch cases sitting below that gate (fixed in 6j).

### Controller UI step 6i: RP5 pass (2026-12-08, worker M)
97b3c70 (gen 5a269aee, gen-cov 90f8bd20); cov APK built 12:06:00 (after the commit 12:05:36). Defaults refdiff cov vs ref all IDENTICAL (exact): title 17,
story 79, world 99, battle 193, yn505 23, div902 19, menus 31, shop 26, wmview 13. controller_ui=on smoke: ctrlui active 1. Evidence deleted, device asleep.

## Controller UI step 6j (2026-12-08, worker M): controller_ui=auto consistency, formation Back art
- Owner decision: auto switches the whole look by the last input. rt_ctrlui / rt_ctrlui_pre already gate every draw hook on ctrlui_active()
  (general early return after the 4a layout cases). Classification: LAYOUT / STATE, not behind the gate: 4a 0x40a0bc / 0x40a428 / 0x40a6c8
  (rt_cmd_layout), 6c 0x3ecd50..0x3eec5c (latch g_sv_on; MOVED above the gate in 6j: before, a tap in auto skipped the latched draw / scroll
  cases while the widgets kept the compact rows), 6d rows 0x3f84e0 / 0x3f876c / 0x3f8538 / 0x3f8824 (page init, own gate), 2d 0x3c5854,
  6i 0x401d8c. Everything else is DRAW, behind the gate (rt_ctrlui 0x4138e4 / 0x3ac178 / 0x419458; step 3 hands, 4b rows / pills / config hand,
  5b, 6a, 6b / 6e, 6d bars, 2a / 2b hides).
- Formation Back pill (0x186, mode 7): `padui_pill_hidden` returns 1 there, a draw-only path outside k_pills, so B keeps the game's meaning
  (cancel the pick) and the zone stays live; after-B shot identical to pre-6j.
- New `tools/enhance/autocheck.sh`: controller_ui=auto, main menu / item / battle: after a key == the `on` shot, after an inert tap == the `off`
  shot with the same tap (a corner tap in battle drops the cursor). 6/6 pairs, exit 0 (worker + M). The on / off looks differ at all three spots.
- Gen hash unchanged 5a269aee. Off 10/10 IDENT vs pre-6j; oncheck 10/10.

### Controller UI step 6j: RP5 pass (2026-12-08, worker M)
4929c41 (gen 5a269aee, gen-cov 90f8bd20); cov APK built 12:21:00 (after the 6j commit 12:19:30). Defaults refdiff cov vs ref all IDENTICAL (exact): title 17,
story 79, world 99, battle 193, yn505 23, div902 19, menus 31, shop 26, wmview 13. controller_ui=on smoke: ctrlui active 1. Evidence deleted, device asleep.

## Pad d-pad in field-UI-suspended events, e.g. the card minigame (2026-12-08, worker M; B36)
- Cause (B36): MoveMainProcess 0x3b43c4 writes the d-pad bits into App+0x2c from CalcDir, but it is skipped while FieldClass+0xe46c (var5[7],
  field-UI-suspended counter) > 0; map 350's parallel event 28 keeps it at 30, so the pad d-pad never reached the card script (on and off; A worked).
- Fix (padui.c `padui_step`, before the `if (!any)` return; keys.c `keys_walk_keybit()`): in CX_FIELD with +0xe46c > 0 and no A (fresh or held),
  OR one held bit into App+0x2c per tick from the dominant axis of the pad / keyboard input vector (0x10000 left, 0x20000 up, 0x40000 right,
  0x80000 down; never a diagonal, never a trigger). keys.c override and the A path unchanged. Not gated on controller_ui (the pad was broken in the
  touch look too).
- Gen hash unchanged 5a269aee. Checks: counters e468 / e46c = 0 / 0 on town500, 29 counting down in the minigame; card game one Right = one card,
  one Down = one card, A flips it, player does not walk (controller_ui off and on; pre-fix binary: no move); off scenes 10/10 IDENT, oncheck 10/10,
  autocheck 6/6; town500 walk, map 908 entry and slots 9901 IDENT vs pre-fix.
- Open: a real sliding floor not reached (the 908 entry used is not one); left stick in the minigame not driven (keys only).
- RP5 pass (2026-12-08): 18b94ad, cov APK built 12:34:32 (sources before the commit 12:34:28). Defaults refdiff all 9 routes IDENTICAL (title 17,
  story 79, world 99, battle 193, yn505 23, div902 19, menus 31, shop 26, wmview 13); smoke OK; device asleep. The card game itself has no device route.

## Controller UI: battle drawer hole closed (2026-12-08, worker M; owner request)
- The hole (16:9 only): DrawPlayerParamWindow 0x387f48 draws the party window at game (168,275,472,109) and the widescreen DrawWindow hook bleeds
  it to the wide edge, but the per-member DrawBorderWindow rows (x 170, w 466) end at the 640 box; with the drawer hidden the strip right of them
  was empty (1280x720: x 1230..1280, y 519..716; ~27 game units). 4:3 has no hole (rows end 10 px from the window edge; shot IDENT).
- Fix: CTRLUI_PRE 0x3880c4 (the row DrawBorderWindow, w4 = width) adds the wide margin (`rt_ws_dx()`, new in enhance.c) to the row width, so the
  rows and the active-row highlight reach the window edge; HP / MP / ATB positions and hit rects unchanged. In the 6d-style ctrlui_active gate list.
- Gen hash b4f2b999 (was 5a269aee). Off 10/10 IDENT; oncheck 9/10 (battle/p.png, bbox 1230,519..1280,716, intended; baseline updated); autocheck 6/6.
  Down / A on the command pane unchanged. 32:9: rows reach the edge (no before shot).
- Open: target-mode party window (DrawPlayerParamWindowTargetMode) and sub-menu windows not checked for the same strip.

## Controller UI: main menu command window sized to the widest label (2026-12-08, worker M; owner request)
- Width = 49 (hand margin) + widest of the ten labels + 19 (padding), measured once the label strings are loaded with the game's own
  MtxGraphics3D width function 0x3749c8 (`cmd_measure`, enhance.c). Game units: en 78, fr 89, ja 70, zh-Hans 60, zh-Hant 60, ko 65 (no German);
  all fit. English narrows the window by ~118. Window records 0x2b..0x31, row records 0x33..0x3c and the Time / Gil labels move right; the party
  list record 0x2a grows by the same amount (Time / Gil values stay right-anchored); DrawMemberInfo spreads the party columns (HP / MP labels by half,
  numbers by all; portraits and names stay). Row hit width = window - 57, hit cells follow via widget_ctrl, the hand follows the record x.
- Generator: the enhance scope hooks 0x409e80 / 0x3f7c84 / 0x3ef3f0 / 0x413988 now also run with the controller UI alone (`g_enh_on || g_cui_on`),
  for widescreen=off. `pl_sync` resizes the two main-page item lists and their children (+0xb0 array, +0xac count, w only when it spanned the
  list) when auto flips the look in place.
- Gen hash f86846a6 (was b4f2b999). Off 10/10 IDENT (720p, 4K); oncheck 9/10 (mainmenu, intended; baseline updated); autocheck 6/6 (M rerun);
  auto tap / key / tap double flip == off. Down x9 / Up x3 + A, tap on Config, X Change all work. Item / Magic / Ability / Equip / Status: no gap
  from the frameless rows (lists fill their windows), unchanged.
- RP5 pass for the battle-hole and main-menu-width fixes (2026-12-08): 01010ee (gen f86846a6, gen-cov eca3f7cc), cov APK built 13:01:05 (after the commit
  13:00:42). Defaults refdiff all 9 routes IDENTICAL (title 17, story 79, world 99, battle 193, yn505 23, div902 19, menus 31, shop 26, wmview 13); device asleep.

## Controller UI: main menu party rows spaced evenly (2026-12-08, worker M; owner request)
- Member-row records (pristine x): 1 name 96, 2 job 199, 3 / 4 LV label 96 / number 152; HP block label 199 (ids 5, 9, 0xd, 0x12), current 299
  (right-aligned), slash 303, max 363 (right-aligned); alt page (JLV / AP) 0xd..0x15 alike; 0x16 portrait frame.
- With s = g_cmd_s (the command-window narrowing: en 118, fr 107): labels + s + 38 (was + s/2), so a label ends ~one em before its 4-digit
  right-aligned current field; job (id 2, newly scoped {2,0,2}) + max(0, (s - 11)/2) - 31, so the gaps between name+LV / job / HP-MP block are
  equal (group widths ~72 / 80 / 126); current / slash / max unchanged (+ s): slashes line up across rows and members.
- Gen hash unchanged f86846a6. Off 10/10 IDENT (720p, 4K); oncheck 9/10 (mainmenu, intended; baseline updated); autocheck 6/6. Looked at: 16:9 en
  and fr, 4:3 en, the X Change page.
- RP5 pass (2026-12-08): 69c45f9, cov APK built 13:14:47 (after the commit 13:14:26); defaults refdiff all 9 routes IDENTICAL; device asleep.

## Controller UI: main menu party rows centred vertically (2026-12-08, worker M; owner request 3b)
- Old y (pitch 20): name / job 8, LV / HP 28, MP 48 (staggered). Now two shared lines at y 18 and 38, centred on the row like the portrait (centre 28):
  name (id 1) 8 -> 18, LV (ids 3, 4) 28 -> 38, ids 5..0x15 (HP / MP blocks, alt page JLV / AP) y - 10; job (id 2) on the name line (A, default)
  or between the lines (B, y 28). **Owner picked B (12-08): now the only behaviour, FFD_JOBMID removed.** Ids 1, 3, 4 added to g_lay as {id,0,2}; fix 3's x unchanged.
- Gen hash unchanged f86846a6. Off 10/10 IDENT; oncheck 9/10 (mainmenu; baseline updated); autocheck 6/6; 4:3 and the alt page looked at; French not shot.
  Owner sheet: before / A / B (build/controller-ui/owner/now/controller-ui-7.png); A default pending the owner's pick.

## Widescreen: enemies shifted left (2026-12-08, worker M; owner fix 4, B37)
- Widescreen only (ws_dx() > 0), any controller_ui; widescreen off byte-identical. ENHANCE_PRE hooks (rt_enhance_pre): 0x39b4b8 (SetBtlEnemyParam
  `str d0,[x26]`, enemy base = sprite centre): lane 0 - s; 0x38e518 / 0x38c790 (battle-script absolute moves, opcode 0x50 mode 3 / 0x53 mode 2,
  enemy battlers BTLACT+0x14 == 1): literal x - s; 0x397934 (after the target-hand clamp `mov w0,#6`): clamp 6 - s.
- s = clamp(dx, 0, L + dx - 8), L = min row x over the formation's visible rows (BattleClass+0x6cec / +0x6cf0; rows with flag bit0 hidden are
  skipped unless all are, else Chaos Elgo's x -100 helpers would force s = 0; x - 8 for the 15 animated enemy ids); back attack (BattleClass+0x7de8
  bit 2) s = 0. s: 16:9 22, 21:9 128, 32:9 (fit at 2560x720) 363. town500 formation 1 enemy base x: 180 / 153 (16:9), 74 / 47 (21:9).
- Gen hash d89b842b (was f86846a6; includes the 3b owner pick below). Defaults 5 scenes 720p / 4K IDENT; widescreen off + controller_ui on battle
  IDENT; oncheck 8/10 (battle = shift, mainmenu = job B; baseline updated); autocheck 6/6. 21:9 target hand on the shifted goblin, attack lands.
- Open: back attack, a boss (Omega / Chaos Elgo) and a mid-battle appearance not reached (`--battle` only gives the current scenario's formations).
- **Owner 12-08 "more space in 16:9"**: cap raised to dx + EN_EXTRA (40): s = clamp(L + dx - 8, 0, dx + 40). s (16:9 / 21:9): town500 f1 62 / 168,
  Chaos Elgo s12 f13 34 / 140 (L-limited), Dark Avatar s12 f153 62 / 168, Baugauven s11 f10 62 / 168, Tetsuya group s11 f230 26 / 132 (L-limited),
  Omega s15 f1 (map 500; s15 maps 1 / 2 exit 139) 62 / 168. Enemy right edge vs party (16:9): town500 ~172 vs ~389; Tetsuya group ~329 vs 389 (gap ~59).
- **Back attack fix**: the back-attack bit (BattleClass+0x7de8 bit 2) is set by `orr w8,w8,#4` at 0x399e28 AFTER SetBtlEnemyParam, so gating at
  0x39b4b8 never saw it. New ENHANCE_PRE 0x399e28 adds en_s back to +0x63c lane 0 of every enemy battler (BattleClass+0x1a8 + i*0x840, +0x14 == 1)
  and sets en_s = 0 (the script-move and hand-clamp hooks stop too). Forced back attack town500 f1: base x 202 / 175 at 16:9 and 21:9 (= unshifted).
- Checks: widescreen off + forced back attack IDENT vs pre (controller_ui off and on); oncheck 9/10 (battle); autocheck 6/6.
- Still not reached: a mid-battle join (Barbara / Freyr s12 f13, Gehenna s11 f15: the level-20 party wipes first) and a scripted absolute move
  (0x38e518 / 0x38c790 never fired): Q72 to B.
- RP5 pass 98a5bd6 (dx + 40, 0x399e28 undo): APK 13:44:31 after the commit; all 9 routes IDENTICAL.
- **Restructure per B38 (12-08)**: the back-attack roll is in InitBtlStatus 0x399ac8 (called at 0x383fe4, after the SetBtlEnemyParam loop at
  0x383fc4) and party passives (member +0x158 / +0x15c) can clear the bit afterwards (Rand(100)), so the 0x399e28 undo could leave a normal
  battle unshifted. Now 0x39b4b8 only computes en_s; ONE ENHANCE_PRE at 0x383fe8 (after `bl InitBtlStatus`, x19 = BattleClass) subtracts en_s
  from +0x63c lane 0 of every enemy BTLACT unless +0x7de8 bit 2, else en_s = 0; 0x399e28 hook removed. Gen 6875f09e. Checks: scenes 16:9 720p / 4K
  IDENT vs pre, widescreen off battle IDENT, oncheck 10/10, autocheck 6/6; town500 16:9 s 62 (202 -> 140, 175 -> 113), 21:9 s 168 (-> 34 / 7),
  --force-back s 0 (202 / 175); Gigantuar s15 f11 (map 500): 16:9 s 0 (L-limited), 21:9 s 60, script move x 160 -> 100 (literal - s).
  Chaos Elgo join (var3[0x20] = 3, flag2[0x20] = 0, flag2[0x2a / 0x2b] = 0 after InitBtl, 14000 frames autotap): no join fired; not reached.
  Orchestrator 12-08: the joiners are scenery (HP 0, not targets) placed by the same absolute-move opcode path verified with Gigantuar
  (literal - s): **covered by the shared opcode hook, not driven**.
- RP5 pass 645b9f7 (B38 restructure): cov APK after the commit; all 9 routes IDENTICAL; device asleep.

## Controller UI fix 5 step 1 (2026-12-08, worker M; owner-approved docked band): proportional band, enemy + party windows
- Band (controller mode, every aspect): avail = 624 + 2dx game units from -dx + 4; slots enemy : party : command = 120 : 252 : 140 (of 512), 4-unit
  gaps, all y 275 h 109 (`band_rects()`, ctrlui_hooks.c). Slot rects: 4:3 4..150 / 154..461 / 465..636; 16:9 (dx 22) -18..138 / 142..470 / 474..658;
  21:9 (dx 128) -124..82 / 86..519 / 523..764.
- CTRLUI_PRE: party window DrawPlayerParamWindow 0x387f48 (translate to the slot at entry, 0x387ffc window size, 0x3880c4 row width = window - 6,
  0x388648 pop; the pop / bleed-clear are ungated so push / pop stay balanced); enemy window 0x388654 (0x38869c rect, 0x388700 name at the left padding,
  0x388724 count 8 after the name, 0x3886a0 clears the bleed flag); target mode (B40: full-width party window) 0x38778c / 0x3877dc / 0x387898 / ret
  0x387bbc: same slot 2 and compact columns. enhance.c: `g_band_nobleed` checked by the DrawWindow / FillRect bleed rules; `rt_gfx_matrix`, `rt_str_width`.
  Party columns compact at the left (owner). Slot 3 empty until step 2 (the tall pane still draws): NOT for main before step 2.
- Gen c42ba6f3. Off 10/10 IDENT + off battle 16:9 / 21:9 IDENT; oncheck 9/10 (battle); autocheck 6/6. Shots: build/controller-ui/f5-steps/s1-*.png.
- Seen: target select fits slot 2 (no jump); skill / item / equip states: DrawSkillInfoWindow's full-width windows cover the whole band (step 2 decides);
  4:3 party gauge ends flush at the window edge; the prompt bar overlaps the windows' bottom (as before).

## Controller UI fix 5 step 2 (2026-12-08, worker M): command and target lists docked into band slot 3
- CTRLUI_PRE: 0x394034 (SetBtlPlayerCommand, after the pill's AddItem) `dock_list(list)` sets the list rect to slot 3 (y 275, height 4 rows + 4 = 88;
  pitch = the party rows' 105 / ActivePartyCount = 21 at 5 slots; cell slot-wide; built per turn, so an auto flip settles at the next turn); the name pill
  becomes a 100x24 tab at y 253 on the command window, 0x3940c4 puts the member L / R arrows beside it; 0x3971e8 (InitTargetCursor, after AddItem) docks
  the target list the same way; 0x3f4980 (list Draw entry) draws one band-style 109-high window (ResetScissor first; bleed off until 0x3f4f8c), the
  list's own frame off; 0x37f984 (SetTouchRect, battle only): the field rect (0,0,498,384) stops at slot 3's left edge, (498,274,142,110) off screen;
  0x3ac178 also skips the target Back pill (hit rect kept). 4 rows (the prompt bar covers y 365..384, a 5th row would be half hidden).
- Gen d596cb90. Off 720p / 4K 5/5 + 5/5, off battle 16:9 IDENT; oncheck 9/10 (battle); autocheck 6/6.
- Follow-ups (16:9, owner asked): Down x4 scrolls to Change (hand follows, up arrow); Attack -> target list in slot 3, hand on the enemy, A hits
  (74 damage), B back to commands; Red Magic / Item -> the game's full-width skill / item screens cover the band (unchanged); Defend / Change -> a one-row
  "Aigis" target list in slot 3 (same as the original); taps on docked rows pick them (Item, Red Magic, second Goblin), drag scrolls. Next ready member
  not run. Shots build/controller-ui/f5-steps/s2-*.png.
- Open for step 3: target mode leaves slot 1 empty (the game does not draw the enemy window there); the swipe pill floats at the left (y 233); the game's
  blink arrows overlap row 4 / the tab; the Back pill on the skill / item screens; next-member check; Android, Japanese.

## Controller UI fix 5 step 3 (2026-12-08, worker M): docked band polish
- Target mode: 0x38555c (after DrawPlayerParamWindowTargetMode returns) calls DrawEnemyParamWindow f_388654, so slot 1 keeps the enemy names while targeting.
- Swipe pill (icon 0xa3, item +0xa8, y 233, target mode): art hidden via `btl_hidden_pill()` in rt_ctrlui 0x3ac178 (hit rect kept). The "all" button 0xa1 is
  left drawn (not seen in a shot); the all-targets row is selectable in the target list.
- Blink arrows: 0x3f50b8 (up) / 0x3f5118 (down) move them to the docked list's right edge (x only: w2 is the picture id, the y is the game's own s1), still blinking. They show with more enemies than rows (6 or 7).
- Back pill (500,8,136x40) art hidden in the whole battle in controller mode (B cancels; the bar shows B Back).
- Next member: after Aigis attacks, Dusk's commands dock in slot 3 with the tab "Dusk"; L / R move tab and list.
- 4:3 gauge: 0x388368 (frame) and 0x3884e4 / 0x388520 / 0x3885bc / 0x388614 (fills) shift the ATB gauge 3 units left when the party window is under 320 wide.
- Gen a2fb4676. Off 720p / 4K 5/5 + 5/5, off battle 16:9 IDENT; oncheck 9/10 (battle); autocheck 6/6. Shots build/controller-ui/f5-steps/s3-*.png.
- Open: no name tab in target mode; skill / item screens still cover the band (game's full-screen lists, unchanged); target-mode party window has no ATB
  bars (the game's own target-mode window).
- **Name tab centred (owner 12-08)**: 0x394034 tab x = slot3 left + (width - 100) / 2; 0x3940c4 arrows at tab - 18 / tab + 102 (symmetric for the 16-wide
  arrows; the arrows slide in a few frames after the list opens). Host-only change in ctrlui_hooks.c; gen unchanged a2fb4676. oncheck 9/10 (battle, baseline
  updated), autocheck 6/6. 16:9 and 4:3 looked at.
- **Tab gap (owner 12-08)**: tab y 253 -> 248 (bottom 272, 3 units above the window top 275), arrows y 257 -> 252. oncheck 9/10 (battle; baseline updated),
  autocheck 6/6; 16:9 and 4:3 looked at (no clip, no collision).
- **Fix 5 RP5 pass (2026-12-08)**: cec2010 (gen a2fb4676, gen-cov 3584b4cc), cov APK built 14:40:31 (after the commit 14:40:11). Defaults refdiff all 9 routes
  IDENTICAL; controller_ui=on smoke: ctrlui active 1; device asleep. (An earlier pass on 7712bd4 was stopped as stale.)

## Controller UI 12-08 evening (worker M): languages, kana keyboard, target tab, cosmetics
- **ja / fr pass** (shots of 24 restyled screens in en / ja / fr, 16:9, controller_ui=on): everything fits; fr battle skill "PM néc. :" and ability
  "Emplacement(s) :" are tight (10-12 px) but do not overlap; fr "Acc." is the game's own string. Headless now reads `language=` from FFD_SETTINGS
  (no system-locale lookup; FFD_LANG still wins).
- **Save list** (enhance.c save_rec, controller mode): record 0x122 = the empty slot's "Empty" label, centred in an 88-high box whose h the game
  does not read (DrawSaveSlot draws it with DrawLayout(0x122, 0, row y) at 0x3ef398): y - 22 puts it in the 44 row; both text lines (and the hand,
  which follows 0x120) + 3 so they sit centred.
- **Name entry keyboard** (textbox.c, host): Japanese gets hiragana / katakana pages first (10 x 5, gojuon; L/R and the page key cycle kana, kana,
  ABC, abc, 123). Key ゛゜ cycles the last kana base -> dakuten -> handakuten (and u -> vu), key 小 toggles the small form (a i u e o tsu ya yu yo
  wa), ー and ・ keys; the LengthFilter limit (UTF-16 units) is unchanged. Hint line + Space / Del / Cancel / OK in the six languages
  (font_language, so the game's font draws them). Panel 900 wide: in Japanese the game's prompt line no longer shows beside it.
  Checked: あ + か゛ + ワ小 -> "あがヮ" reaches the game (text box OK -> name screen); the same name in a save shows in the battle band.
- **F1 live switch** (owner report "it didn't have the controller UI", Windows): not reproduced. Headless `--cui N:MODE` (sets controller_ui at frame
  N as the F1 row does): a live switch on the title, field and in battle is pixel-identical to starting with on (ws off and 16:9); the window
  host F1 path (script f1 / down x11 / right x2 / f1) gives the same. The F1 help line said "the screens do not change yet" (step 1 leftover):
  rewritten, with the Button icons and Widescreen lines.
- **Target select name tab** (ctrlui_hooks.c 0x3971e8): InitTargetCursor's menu is rebuilt without the command mode's name button, so the hook adds
  the same JobsMenuButton (new 0xc0, ctor f_3abf0c(3, 7, -1, [BattleClass+0x6e20]+8, x, y, w, [sp] h), AddItem f_413988 on [sp+0x20]) and places it
  as the tab after AddItem; the ctor's stack argument goes in a scratch slot below sp. A tap on it in target select does nothing.
- **Title prompt plate** (promptbar.c): on the title itself (scene 1 and the bar's lone unlabelled A) the bar is a plate sized to its entry at
  the bottom right, so the copyright line stays visible; the title's Help list and pages keep the full strip.
- **Battle list focus bar** (ctrlui_hooks.c 0x3f4d6c): the game's selected style (w7 = 2) is never set by the pad, so the cell padui_list_hand
  reports (row w22, column x28) gets a FillRect f_372d44 bar in the party window's selection colours (0x6482a6 -> 0x587aac) before the text.
- **Shop inactive tab** (gen 94c33a43, hooks 0x4081c4 / 0x4082a8 = DrawShopBg `cbz w28`): w28 = 0 in controller mode skips the dark alpha-0x80 slab.
- Checks per step: off scenes vs the pre-change binary (720p; 4K for the gen change), oncheck (baseline updated for title start / menu and battle),
  autocheck 6/6.
- **RP5 pass gen 94c33a43** (d88649a, gen-cov e595a25f): defaults refdiff 9/9 routes IDENTICAL (exact); controller_ui=on smoke: ctrlui active 1; device asleep.
- **Five party rows** (B41: g_ActivePartyCount 0x4649fc = 5, runtime log "ctrlui: battle band, g_ActivePartyCount 5"; guests fill row 5): in controller
  mode the band sits BAND_UP = 20 above y 275 (the prompt bar is 5% = 19.2 units): party window via a y translate (rt_gfx_translate, normal + target
  mode), enemy window / name / count y (w3), docked lists at BAND_Y with one row per party row (dock_rows), tab BAND_Y - 27, arrows BAND_Y - 23, scroll
  arrows at n * pitch. Fixture build/fixtures/_party5 (town500 with `--party 0=01,02,05,00,04`): Aigis / Dusk / Alba / Sol / Nacht all above the bar,
  five commands without scrolling. Touch zones of the party rows keep the game's y (touch in `on` is secondary; `auto` flips to the touch look).
- **Command window after B** from target select: g_dock_list still named the target list (no new SetBtlPlayerCommand), so the command list drew no
  window (also before this round). is_docked() accepts BattleClass+0x6e50 too.
- **Config page 1** (B41 Q-a): hook 0x3f8584 moves row 0x1aa's text-less type-7 value frame up 65 with its label (no empty band in row 4);
  enhance.c layout_cfgbody shortens the page body (record 0x19a, shared by the 3 pages) by 65 while page 0 is up in controller mode.
  Layout table note: tab + 14 * id starts 2 bytes before the record (2-byte header), so h is at +13..14: copy 16 bytes, not 14.
- Gen e79a087a (d03336a). Off scenes 720p + 4K, off config, off 5-member target IDENT; oncheck 9/10 (battle intended), autocheck 6/6.
- **Battlefield up** (2fb04f2, gen 1ed8b1c9; owner pick in M's session): with band_up() > 0 the fighters (MtxSpriteManager::Draw 0x37ba38), particles
  (0x3776b8), status icons (0x386f3c), turn marker (DrawBtlIconAnime 0x3f3a04) and target hand (DrawTargetCursor 0x397850, gfx = GameClass+0x172f8)
  draw through push / translate(0, -up) / pop (CTRLUI_HOOKS wrappers), the background through CTRLUI_PRE 0x385278 / 0x38527c around BattleDraw's
  DrawBtlBg call (pop ungated). Taps (f2ee433): game_touch -> rt_battle_tap_y adds the last drawn shift to taps above the band (in auto the tap flips
  the look before the game hit-tests it). Checked: on-mode tap on Goblin 2's drawn top selects it after the fix, not before.
- **No prompt bar in battle** (3ee9097, owner: "specifically in battle for now"): promptbar.c draws no bar in scene 4, only a top-right badge for
  entries that are on (Auto, the Escape hold); band_up() returns 0 (k_battle_bar = 0), so the band is at y 275 with 5 + 5 rows and the battlefield
  shift / tap mapping are idle (kept for a future battle bar). Party-row taps in the band were off by the raise before; with no raise they match.
- RP5 passes: 94c33a43 (d88649a) and e79a087a (d03336a) and 69e9dbd: 9/9 routes IDENTICAL each, controller_ui=on smoke active 1.
- **RP5 pass 3ee9097** (gen 1ed8b1c9, gen-cov 79cd284e): defaults refdiff 9/9 routes IDENTICAL (exact); controller_ui=on smoke: ctrlui active 1; device asleep.

## Walk fixes W3 / W4: config page 3 by pad (2026-12-08 evening, worker M; CONTROLLER-UI section 11)
- **W3** (first A on Help / Return to title only selected the row): Config items are select-first. MenuWidget+0x10 = the current item
  (pointer); a tap on another item only moves +0x10 there, a tap on the current item sets the result (+0x40 = 1, +0x44 = id, e.g. 0x1b1
  Help -> MenuClass+0x14 = 0xb). Found at runtime by a byte-diff probe of the widget and MenuClass around a pad A (no B needed; answers
  Q-w3). Fix (padui.c `cui_focus_write`): in controller mode on the Config page the focused T_ITEM's widget (kept in target_t.owner)
  gets +0x10 = the item, so the first A acts (as for list +0xf8 and the title's +0x16a0c). The description line still changes on the tap
  only (it lags one row while moving; cosmetic).
- **W4** (Down past the last row parked the hand under the window): the target was the page tab 3 (0x18f, y 341), drawn hidden under the
  bar since step 6h. `nav_skip()`: in controller mode on the Config page the tabs 0x18d..0x18f and the Back zone 0x186 are not focus stops
  (spatial move + default focus); they stay targets for the L / R tab taps and B. Answers Q-w4.
- Runtime only, gen hash unchanged 1ed8b1c9. Checks: one A on Help opens Help, one A on Return to title opens its dialog, Down stops on
  Return to title; Config pages 1-2 by pad (A on minimap, page 2 rows) IDENT vs the pre-change binary in on and off; oncheck 10/10,
  autocheck 6/6.

## Walk batch A: frameless dialogs, Job popup, title rows (2026-12-08 evening, worker M; CONTROLLER-UI section 11 W2 / W13 / W15)
- **W2 two-button dialogs** (DialogDraw: Quick Save warning, Discard, Return to title, ...): the Yes / No are JobsMenuButtons type 3
  (DrawButton pills) in the dialog widget GameClass+0x4dee8. JobsMenuButton::Draw hook 0x3ac178 (CTRLUI_HOOKS, already present): when
  `padui_frameless_button(item)` the draw runs with type +0xa4 = 0 (no frame, label at full alpha) and the type is put back (nested call
  through call_indirect with a re-entry guard). padui_hand_draw puts the hand 30 + 16 left of the button centre for these (before the label).
- **W13 Job popup** (Change jobs / Max JLV up, DrawJob state +0x40 == 0): two DrawBorderWindow calls at 0x40b640 (record 0x45) and
  0x40b6d0 (0x46): new CTRLUI_PRE entries move x (w2) off screen; the popup window (record 0x43), labels and the game's DrawCursor stay.
  (Probe note: the DrawWidget entries 0x142 / 0x143 seen while in Job are the main menu's, not the popup.)
- **Member-pick name column** (type-5 rows of the list in the party widget MenuClass+0xc10, B42 Q-w5): the buttons have no parent link, so
  the MenuWidget::Draw hook 0x4138e4 now runs every widget's draw with `g_draw_widget` = that widget (same nested-call pattern);
  padui_frameless_button accepts type 5 while g_draw_widget == MenuClass+0xc10. (Part of W1 / batch B, landed here as a side effect.)
- **W15 title rows**: the box around the focused row was padui's own focus outline (1 px dark + 2 px light), not game art; the row's type-4
  lines are also drawn frameless. The outline is skipped for title rows in controller mode (the game's hand shows the focus).
- Gen hash 1ed8b1c9 -> **edd1b63c** (2 CTRLUI_PRE). Checks: controller_ui=off scenes 720p + 4K and the batch-A screens (job pick / popup,
  quick save dialog x2, title x2, discard dialog) 17 of 17 IDENT vs the pre-change binary; oncheck 9/10 (title/menu intended: box gone,
  baseline updated), autocheck 6/6; by pad: Left + A in the Discard dialog discards (Potion 10 -> 9), A on Change jobs opens the job list.
  Owner sheet build/controller-ui/walk/sheets/batchA-before-after.png.
- **RP5 pass 032a4d5** (gen edd1b63c, gen-cov 68e0b523; bundles W3 / W4): cov APK 16:35:23 after sources 16:33:04. Defaults refdiff 9/9 routes
  IDENTICAL (exact: title 17, story 79, world 99, battle 193, yn505 23, div902 19, menus 31, shop 26, wmview 13); controller_ui=on smoke:
  ctrlui active 1; device asleep.

## Walk batch B: member pick, header strip, Magic hands, target pick, B back one step (2026-12-08 evening, worker M; W1 W7 W8 W9 W14)
- **W1 member pick** (main menu mode 0, +0x40 == 1): Change pill (zone 0x187) hidden there too (padui_pill_hidden: mode 0 without the grid
  condition; X = 0x200000 already toggles the view in MenuSelectFunc, B42); bar "X Change" (448) in the pick. The pick's two hands never
  followed the pad (the pad moves +0x38; the column hand +0xb4 and the party-row hand +0xb8 follow touch only): the column hand is off in the
  frameless wrapper; new CTRLUI_HOOK JobsMenuMemberInfoItem::Draw 0x3ae7fc draws the row hand on the row of +0x38 (rows have id 0: row index =
  list-local y / row height) and no blink hand (+0xb9). Name column frameless since batch A.
- **W7 header strip**: CTRLUI_HOOKS MenuClass::DrawLR 0x40f06c (edge arrows) and DrawPlayerIconList 0x40fcc0 (portrait tabs) skipped in
  controller mode (code-drawn, raw-touch hit tests, B42 Q-w6); bar "LB RB Change" (448, as the Help Controls page) on Job / Ability / Magic /
  Equip / Status (member_lr in padui_prompts).
- **W8 Magic**: DrawMagic's spell-grid hand (DrawCursor 0x40d36c at GameClass+0x17658) is drawn in every state; CTRLUI_PRE moves it off
  screen while the type list has the focus (MenuClass+0x40 == 0).
- **W9 field target pick** (widget MenuClass+0xc18, Magic / Item use): All pane (type 7) frameless (button wrapper, g_draw_widget);
  member rows: CTRLUI_PRE 0x3ae8b4 (JobsMenuMemberInfoItem::Draw's DrawBorderWindow, style w7) drops the unlit frames, lit ones stay as the
  target mark. All mode (+0x2b4) had no mark at all in controller mode (also before this batch): 0x3ae7fc puts the hand on every member row.
  Bar "X All" (sysmsg 0x1c6) in the Magic target pick of a spell that can target all (+0x40 == 2, +0x2c4).
- **W14 (owner)**: CTRLUI_PRE at the four `str wzr,[x19,#0x14]` returns (0x402c58 SelectMember = Job / Magic / Status, 0x3fd7e4 Ability,
  0x3fdd6c, 0x400458 Equip; B42 Q-w1) writes MenuClass+0x44 = 1 when mode (+0x10) is 1, 2, 4, 5 or 6 (never from the pick itself), so
  MenuFunc opens the member pick. Checked: B from Job / Ability / Status / Equip (after R to Dusk) lands on the pick with the hand on the
  member it came from (+0x38 kept), B again = main menu with that command focused; the hidden Back pill tapped (1123,700) on Job and Equip
  does the same. Magic run too (orchestrator): spell list -> B -> type list -> B -> pick with the hand on Dusk -> B -> main menu with
  Magic/Skills focused. Row (mode 7) has no separate member pick (the formation screen is itself the pick; its B goes to the main menu as
  before: mode 7 is not in the hook's list).
- Gen edd1b63c -> **a59136e9**. Checks: controller_ui=off 720p + 4K scenes and the batch-B screens 30 of 30 IDENT vs the batch-A binary;
  oncheck 10/10, autocheck 6/6. Owner sheet build/controller-ui/walk/sheets/batchB-before-after.png.

## Walk batch C: config values, config bar, Row box, Status page 2, name entry (2026-12-08 evening, worker M; W5 W6 W11 W12 W16)
- **W5 config values**: the option values (type-6 JobsMenuButtons on the config page, mode 8; tabs 0x18d..f excluded) draw through the
  frameless button wrapper (type 0 for the draw): text only, the game already dims the unchosen values, so the chosen one stays lit. The hand
  stays before the focused value (Left / Right move between values, A sets: the hand must show what A picks; the proposal's "hand on the row
  label" was dropped for that reason).
- **W6 config bar**: "LB RB Page" (host word in the game's language: font_language 0 ja ページ, 6 翻页, 7 翻頁, 8 페이지, else "Page": no game
  string says page) and the d-pad "Change" (448).
- **W11 Row**: DrawMainMenu's shared DrawLayoutData call 0x409f54 (w1 = 0x2e in mode 7: the window of the hidden touch Back pill): x off screen.
- **W12 Status page 2**: the two per-row DrawBorderWindow table loops (0x40ecb4 equipment rows, 0x40ef58 command rows): frameless.
- **W16 name entry**: Reset to default / Accept (DrawWidget zones 0x162 / 0x163, mode 0xf) lose the DrawButton frame (padui_frame_hidden,
  0x40619c), label and hit rect stay; the hand stands 44 left of Accept's centre and 36 left of the name field (it covered the first letter).
  Keyboard hint line (textbox.c hint_glyphs, controller mode only): the key tokens of each language's hint (A, X, L/R, Start, B) are drawn as
  glyphs in the live style + the word after them. Test note: `--name-entry 1300:0` shows the member's description and name; `--field-mode
  0x30003` alone opens the screen without a member (empty name, no description).
- **W3 leftover (description line lags one row on config page 3)**: not done: the description follows the game's tap-select, and a host tap on
  focus would now activate the row (first-A fix); left as is.
- Gen a59136e9 -> **4df84cb5**. Checks: controller_ui=off 720p + 4K scenes and the batch-C screens 21 of 21 IDENT vs the batch-B binary;
  oncheck 10/10, autocheck 6/6. Owner sheet build/controller-ui/walk/sheets/batchC-before-after.png.
- **Name entry row (owner 12-08, W16 (2))**: padui.c name_row(): on the name entry screen (mode 0xf) in controller mode the game's own "Reset to
  default" zone 0x162 (16,100 298x40) moves to (168,240 160x40) and Accept 0x163 from x 400 to 344: one row "Reset to default | Accept" centred
  in the 640 window (the zone table MenuClass+0x8a4 is what both DrawWidget and the hit test read; the original rects come back with
  controller mode off). Checked: type "AB" in the box, OK, Down, Left to Reset, A -> the name is "Sol" again (the zone does exactly the reset);
  Japanese row fits (デフォルトに戻す | 決定). controller_ui=off name entry IDENT; oncheck 10/10, autocheck 6/6. Runtime only (gen 4df84cb5).
  Centring of the content (owner's (1)): mockups A (two-column block centred) / B (one stacked column) sent, owner to pick.
- **RP5 pass e60e6bd** (batch B, gen a59136e9, gen-cov 05b42311): cov APK 16:56:32 after sources 16:53:52. Defaults refdiff 9/9 IDENTICAL (title 17,
  story 79, world 99, battle 193, yn505 23, div902 19, menus 31, shop 26, wmview 13); on-smoke ctrlui active 1; device asleep.

## Walk batch D (part) + owner's name-entry layout B (2026-12-08 evening, worker M)
- **W18 shops**: the dim blinking hand on the Buy / Sell header is DrawShop's own DrawCursor 0x407d88 (not DrawShopTopCursor): CTRLUI_PRE
  moves it off screen in controller mode (lit tab text + bar LB Buy / RB Sell show the tab). Quantity page (zone 0x193 present): padui
  qty_arrows() draws a small up / down stepper (host overlay) above / below the number (DrawShopItemCount: right-aligned at x 0x200, 0x1a0
  on the sell page +0x40 7 / 8, text centre y ~172).
- **Name entry layout B (owner pick with changes)**: enhance.c layout_name() patches records 0x15f portrait (220,58), 0x160 name line
  (268,42), 0x161 hint (268,76: right under the line), 0x15d description (320 - w/2, 145; w per language: en 208, ja 248, fr 236) while
  the screen is up in controller mode (pristine copies back otherwise); Reset | Accept row from name_row (y 240). padui's name-field target
  follows record 0x160. Accept hand 60 left of the zone centre (fr "Confirmer"). Checked en / ja / fr 16:9, en 4:3.
- Gen 4df84cb5 -> **3618eb7a**. Checks: controller_ui=off 720p + 4K scenes, shop and name-entry screens 23 of 23 IDENT vs the previous
  binary; oncheck 10/10, autocheck 6/6. Open in batch D: W19 world-map viewer tabs LB / RB + labels, W17 battle item "Equipment" row.
- **RP5 pass 1cfee69** (batches C + D part + name layout B, gen 3618eb7a, gen-cov b9cbe86f): cov APK 2026-12-08 17:10:29 after sources 17:08:28. Defaults refdiff 9/9 IDENTICAL (title 17, story 79, world 99, battle 193, yn505 23, div902 19, menus 31, shop 26, wmview 13); on-smoke ctrlui active 1; device asleep.

## Walk batch D rest: W19 world-map viewer, W17 battle Equipment row (2026-12-08 night, worker M)
- **W19 world-map viewer** (menu mode 0x10, controller mode only). Probe: the list is a JobsMenuListControl in mode 1 (select-first). Its
  selection +0xf8 already follows the pad focus (focus_to), and the game then lights the row and points its own map hand at the place, so the
  list needs no A. The map hand is the game's cursor: padui_list_hand draws no list hand here (one hand; orchestrator rule: the game's hand,
  no padui outline). Tabs = MenuClass+0xc28 items 1 / 2 at y 2 (the hidden Back is id 1 too, at y 344); +0xc48 = list type (0 Town,
  1 Dungeon). LB / RB = worldmap_tab_tap(): a host tap on the other tab (the game's own CreateWorldMapPlaceList + lit tab), swallowed at the
  ends. The list control keeps its old +0xf8 across the rebuild, so once +0xc48 shows the new list worldmap_tab_sync() (per tick) writes
  +0xf8 = 0, scrolls and focuses row 0. Items are no d-pad stops on this screen (nav_skip). Item +0x15 is 1 on both tabs (not the highlight).
  Bar: B Back, LB RB <other tab> (490 Town / 491 Dungeon), Y / X / right stick = host words wm_word() (no game string for zoom / pan:
  en Zoom in / Zoom out / Scroll, ja 拡大 / 縮小 / 移動, fr Zoom avant / Zoom arrière / Déplacer, zh-Hans / zh-Hant / ko). A no longer listed.
- **W17 battle item "Equipment" row**: it was already reachable from the left column (Up = cell 0, A = tap = result 4 row 0 ->
  StartBattleMenuEquipChange; checked: equip view opens). Bug: list_cells made a phantom cell 1 (the right half of the header row, list
  +0xb8 = 1 header mode, 2 columns), so Up from the right column put the hand mid-word and A only selected. Now the header row is one
  full-width cell 0 (cells 1..cols-1 skipped, Up from row 1 goes to 0, Left / Right on it do nothing). Also: Right from the last column parked
  the hand on the hidden battle Back pill (item 2 at (500,8), already on HEAD): ctrlui_btl_hidden() pills are no d-pad stops now. No new key,
  no bar in battle (owner): the row's own "Equipment" text + the description "Change equipment." label it.
- Runtime only (gen 3618eb7a unchanged). Checks: controller_ui=off 34 of 34 IDENT vs the HEAD binary (scenes 720p + 4K, viewer keys + a tab
  tap, battle item list keys); oncheck now 12 scenes (+ wmview, bitem; baseline updated after 10 of 10 IDENT), autocheck 6 of 6.
- **RP5 pass bbcdb87** (batch D rest W19 + W17, gen 3618eb7a, gen-cov b9cbe86f): cov APK 2026-12-08 17:34:03 after sources 17:31:52. Defaults refdiff 9/9 IDENTICAL (title 17, story 79, world 99, battle 193, yn505 23, div902 19, menus 31, shop 26, wmview 13); on-smoke ctrlui active 1; device asleep.

## Walk leftovers + battle-list 16:9 cap + save-scene Yes | No row (2026-12-08 night, worker M)
- **Overwrite / resume confirm party window (bug, controller mode)**: enhance.c member_scope spread the member-row columns (owner layout
  fix 2) whenever MenuClass+0x10 read 0; that value is stale while the save scene is up, so DrawSaveSlotInfo's narrower party window got
  the spread HP / MP columns under its File panel (cut at every aspect). Now only with the menu up (+0x34460) and no save scene (+0x4e0c8).
- **Save-scene Yes / No** (zones 0x142 / 0x143, save mode +0x4e0ec == 10: overwrite, resume, load confirm): frameless like W2 (DrawButton
  frame and the check / X icon skipped: padui_save_yn), and side by side (owner): Yes (476,165 76x40) | No (562,165 76x40), zone table
  rewritten like name_row (draw + hit follow; taps on both tested), Left / Right = the game's Up / Down (cursor +0x4e0f8), default No kept,
  hand before the label. ja / fr fit (16:9, 4:3). The W2 DialogDraw dialogs (quick save, discard, return to title) were already one row.
- **Shop Start -> Equipment member pick**: same screen as the main-menu pick (widget MenuClass+0xc10, type-5 rows frameless, one hand): no change.
- **Battle-list cap (owner)**: in battle (controller mode) the DrawWindow edge bleed is capped at the 16:9 dx (22): skill / item lists,
  description, title bar stop at the 16:9 width, centred, on 21:9 / 32:9; 4:3 / 16:9 unchanged (oncheck bitem IDENT).
- **Test resume tap moved** (scene.sh, win.sh, coverage mkfixtures.py / run-desktop.py; refdiff.py RP5 1644 -> 1448): the 1000-frame tap
  x 1096 -> 965 (1280x720 reference). The compact Yes no longer covered zone x 563; the new point is inside the old Yes AND the new Yes at
  16:9 and 4:3. Proof on the baseline binary (HEAD c555373): old tap vs new tap, town500 field + battle shots, off and on, 1280x720 and
  960x720: **8 of 8 IDENT**.
- Checks: controller_ui=off 22 of 22 IDENT vs HEAD (scenes 720p + 4K, overwrite keys, main-menu Save path, title resume, 32:9 battle lists);
  oncheck 13 scenes (+ ow, fixture build/fixtures/save-filled = town500 with slots 0 / 1 filled by saveedit copy-slot), 12 IDENT + ow new
  (baseline updated), autocheck 6 of 6. Runtime only (gen 3618eb7a).
- **RP5 pass 6c5965c** (leftovers + battle-list cap + save Yes | No row, resume tap 1448, gen 3618eb7a, gen-cov b9cbe86f): cov APK 2026-12-08 18:04:17 after sources 17:58. Defaults refdiff 9/9 IDENTICAL with the new resume tap (title 17, story 79, world 99, battle 193, yn505 23, div902 19, menus 31, shop 26, wmview 13: same frame counts as before); on-smoke ctrlui active 1, field + battle reached; device asleep.

## Gaps + centring step, part 1 (2026-12-08 night, worker M; rest in docs/handoffs/M-HANDOFF-1208e.md)
- **Config option values** (all config pages, controller mode): padui_config_row re-lays each row from the labels' real widths (game string
  width on the C string at button +0x78): rect = label + 6 each side, 56 units from one label's end to the next label's start (~20 clear =
  2-3 characters, then the hand at label - 36), the group centred on the row's old span; pristine rects written back when controller mode is
  off. Before: values on the old pill pitch (e.g. page 1 "On" / "Off" ~100 units apart, page 3 "Original" / "Arrange" ~100). Checked en / ja / fr.
- **Save-scene Yes | No** centred in the File panel: Yes (437,165 90x40) | No (527,165 60x40) (measured: panel centre zone x ~508; labels
  drawn ~7 right of the zone centre). Before (6c5965c) the en group sat ~35 units right of the panel centre.
- **Resume test tap** 965 -> 945 (RP5 refdiff 1448 -> 1418): zone x 482.7 at 16:9, 523.3 at 4:3, inside the old Yes (480..632) and the new
  (437..527). On the baseline binary (6c5965c): off old 1096 vs new 945 **4 of 4 IDENT**; controller mode 965 vs 945 **4 of 4 IDENT**
  (town500 field + battle, 1280x720 + 960x720).
- Checks: controller_ui=off 22 of 22 IDENT vs 6c5965c; oncheck 12 of 13 IDENT + ow (intended: row moved; baseline updated); autocheck 6 of 6.
  RP5 pass and the margin numbers per screen / language come with part 2.

## Gaps + centring step, part 2 (2026-12-08 night, worker M)
- **Rule** (owner): ~2-3 characters from one label's end to the next option's hand, the hand 36 units before its label, the block (visible hand
  slot ~29 + labels) centred in its window / pane. Labels from button / DrawWidget text are drawn at ~0.81 of the game string width
  (LABEL_K, fitted on Original / Arrange and On / Off), so widths are scaled before laying out.
- **Save Yes | No**: laid out per language from the measured label widths (drawString hook, zones 0x142 / 0x143), block centred on the File
  panel (zone x 507.5; labels drawn ~7 right of the zone centre); the Yes zone still covers the test resume tap at 16:9 and 4:3. Hand 36 before
  the label (was centre - 46).
- **Name entry Reset | Accept**: the same, from the measured widths (zones 0x162 / 0x163), block centred on the window (zone x 319.7); hands
  36 before the labels.
- **Config values**: block centred on the value column (+8.6 units from the game's span centre, measured), widths x LABEL_K, hand at label - 36.
- **Shop Buy / Sell** (gen change: CTRLUI_PRE 0x4081c0 / 0x4082a4 in DrawShopBg): one pair centred on the tab strip, 56 units label to label;
  zones 0x2710 / 0x2711 = label + 16 each side (game halves back when off). **Gen 3618eb7a -> 33da4845.**
- **Measured** (1280x720, 16:9, px; block = visible hand slot + labels; L / R margin or block centre vs window centre):
  | screen | en | ja | fr | before (en) |
  |---|---|---|---|---|
  | save Yes / No (hand on Yes), L / R in the File panel | 134 / 130 | 113 / 109 | 128 / 123 | group 237 / 40 (right-heavy) |
  | save: Yes end -> No hand | 46 | 46 | 46 | 53 (pill pitch) |
  | name Reset / Accept, block centre (window 639.5) | 639 | 637.5 | 640.5 | 622.5 / 614.5 / 653 |
  | name: Reset end -> Accept hand | 44 | 45 | 53 | 81 |
  | config page 1 On / Off, block centre (column 799) | 798 | 799 | 798.5 | 810 |
  | config: label -> label | 105 | 111 | 108 | 272 |
  | config page 3: label end -> next hand | 55 | 51 | 55 | n/a (hand overlapped) |
  | shop Buy / Sell centre (strip 803) | 800.5 | 800 | 800 | 800, labels 393 apart |
  | Job popup "Max JLV up" centre (popup 1053) | 1048.5 | - | - | game layout, unchanged |
  World-map tabs edge to edge (no change); title rows, member-pick column, Job popup rows: game-centred labels (within ~5 px), unchanged;
  the Job popup's two rows sit ~6 px below the popup's vertical centre (game layout, left). Inn / DIVERGE lists: owner keeps them as they are.
- Checks: controller_ui=off 22 of 22 IDENT vs 1cc72d0 (+ off old vs new resume tap 4 of 4); controller mode resume tap 945 vs the baseline at
  4:3 en / ja / fr field + battle **6 of 6 IDENT**; oncheck 12 of 13 IDENT + ow (intended, baseline updated); autocheck 6 of 6.
- **RP5 pass 81dfa84** (gaps + centring parts 1-2, gen 33da4845, gen-cov 91882e0a, resume tap 1418): cov APK 2026-12-08 18:31:39 after the commit 18:31:15. Defaults refdiff 9/9 IDENTICAL (title 17, story 79, world 99, battle 193, yn505 23, div902 19, menus 31, shop 26, wmview 13); on-smoke ctrlui active 1; device asleep.

## Menu on Y (owner 12-08 night)
- Field and world map (padui CX_FIELD): the gamepad's north face button (Y / Triangle / Nintendo X) or Start opens the main menu; a GAMEPAD B no
  longer does. Keyboard Esc / X (they arrive as B) and test scripts (--key b, KEYS_SCRIPT) keep B, so keyboard bindings and every fixture
  route are unchanged (padui_button records each press's source, g_press_src). Main menu top level (keypad, main_menu_grid): Y closes it too
  (open / close toggle); B stays Back everywhere. Applies with controller_ui on AND off (a binding, not a look). World-map viewer Y (zoom in)
  is inside menu mode 0x10: unchanged. Keyboard V (= Y) now also opens the field menu (new, harmless).
- Test keys: `--key N:gp-NAME:T` sends NAME as a gamepad press (game.c), e.g. gp-b / gp-y. Checked (town500, on and off, 16:9): pad B no menu,
  pad Y menu and pad Y again closes it, pad Start menu, script b menu; worldmap-mac pad Y menu.
- Told the player: Help > Controls page Y row = Menu / AUTO (sysmsg 443 / 471; en / ja / fr shot), README-dist (win, linux) gamepad line.
  F1 help lines name no field buttons (nothing to change).
- Checks: controller_ui=off 22 of 22 IDENT vs 1278b01; oncheck 12 of 13 IDENT + help/page (intended: the Controls page, baseline updated);
  autocheck 6 of 6. Runtime + host only (gen 33da4845 unchanged).

## Hidden pills: no pressed highlight during host taps (owner 12-08 night)
- Owner (Windows ac93c76, widescreen off): RB Discard on the Item page showed a light-blue pressed rect where the hidden Discard pill sits.
  Cause: DrawWidget 0x405ed8 draws a zone's pressed / highlight state with two 4-colour FillRects (0x406100, 0x406134) that our hooks did not
  cover (frame 0x40619c, icon 0x405f7c, label 0x406000 were). New CTRLUI_PRE 0x406100 / 0x406134: x off screen for a zone whose pill is hidden
  (k_pills) or drawn frameless (name entry, save Yes / No). Covers every injected tap on DrawWidget zones (Item LB / RB, Start Organize, Equip
  X / Y / Start, save X Delete, shop X / Start, ...). JobsMenuButton pills (battle, world-map Back, config tabs, field Menu / Save) skip their
  whole Draw already, so no pressed state can show there. Reproduced headless (jobs-all Item, RB: rect on frames 1552-1554) and gone after;
  Equip Y and save X frames +2..+5 clean; the list stays filled through Use <-> Discard (frames 1550-1560). **Gen ebc8c31a** (was 33da4845).
- Checks: controller_ui=off 22 of 22 IDENT vs ac9ae10; oncheck 13 of 13 IDENT; autocheck 6 of 6.
- **RP5 pass 6a4c60d** (pressed-highlight fix + menu on Y, gen ebc8c31a, gen-cov b3632d97): cov APK 2026-12-08 18:45:34 after the commit 18:45:14. Defaults refdiff 9/9 IDENTICAL (title 17, story 79, world 99, battle 193, yn505 23, div902 19, menus 31, shop 26, wmview 13); on-smoke ctrlui active 1; device asleep.

## Battle target select: X = single <-> all, name tab / pills no d-pad stops (owner 12-08 night)
- Up from the top target row put the hand on the member name tab (JobsMenuButton id 7, 100x24; also the target-mode tab of 6d2bf79) where
  nothing happens: nav_skip in battle for that tab (command and target modes) and for the target pills (ids -2..-5). LB / RB still switch members.
- The game's "all" pill (id -2 / -4, icon 0xa1, 64x40 at y 233; B32 ChangeTargetOne_or_All): X taps it (padui target_x): single -> all (the
  list's All row lights); X again = the game's own toggle back to one target. The host draws an X glyph plate right of the pill
  (promptbar.c, padui_target_badge) while the pill is up. Checked: Cure on allies (Aigis / Dusk / Alba / All: X, X, then A casts on one),
  Fire on enemies (Goblin / Goblin / All: X, X). Potion (one ally only) has no pill: no badge, X does nothing.
- The battle name tab at 4:3 (2400x1800): both arrows whole, but the inner blue bar sticks out past the pill's rounded ends (both sides):
  probably what looked "cut off" to the owner. Not fixed yet (who draws the bar: open).
- Checks: controller_ui=off 22 of 22 IDENT vs 6ba25e9; oncheck 13 of 13; autocheck 6 of 6. Runtime + host only (gen ebc8c31a).

## Battle name tab: no fill poking out of its ends (owner 12-08 night)
- The docked band's member name tab (command mode 0x394034, target mode target_tab) was forced to 100x24. At 24 units the button frame's
  rounded ends shrink but its fill keeps the inset of the game's taller pill, so the fill stuck out of both ends at most window sizes (owner:
  2576x1449; here 2400x1800 4:3). TAB_H (ctrlui_hooks.c) = 32: the fill stays inside at 1280x720, 2576x1449, 3200x1800 (16:9) and 2400x1800
  (4:3), command and target modes; the L / R arrows follow the tab's centre (BAND_Y - 11 - TAB_H / 2). Tab y = BAND_Y - 3 - TAB_H.
- Checks: controller_ui=off 22 of 22 IDENT vs b86fb20+; oncheck 12 of 13 IDENT + battle (intended: the tab; baseline updated); autocheck 6 of 6.
  Runtime only (gen ebc8c31a).

## Graphics A step 2: Scale2x / Scale3x upscaler (2026-12-08, worker; uncommitted)
- New setting `upscale = off | scale2x | scale3x` (settings.ini, case-insensitive, default **off**; F1 menu row "Upscale", English like the other rows;
  headless test hook `--upscale N:MODE` (0/1/2, repeatable, frame N), like `--cui`). Changing it applies at once: `gl1_set_upscale` re-uploads every
  candidate texture from its kept RGBA source (`Tex::src`). `upscale=off` is byte-identical to before (checks below).
- Code: `src/gfx/upscale.cpp/.h` (our own implementation of the public Scale2x / Scale3x rules; whole-RGBA-word compares, edges clamped; own hash;
  own content scan; LRU cache). gl1.cpp: `Tex` has a logical size (`w`,`h`: what the game and the GL state see, trace log) and a GPU size
  (`gw`,`gh` = k times); the sharp-bilinear `tex_size` uniform uses the GPU size; UVs unchanged. Build files: CMake globs `src/gfx/*.cpp`
  (desktop, Windows build.bat via CMake, Android) so no list needed editing; `make cov` not run (same glob).
- **Host flag known before upload**: all host images go through `gl1_overlay_rgba`, which now sets `g_host_upload` around its `gl1_tex_image_2d`
  (the flag on the Tex used to be set after the upload, which is why the survey saw host 0 for the 1280x36 prompt bar, 63x36 / 96x41 glyphs).
  Host images are never candidates. The "cloud icon" 64x64 bfcd1eb5 is NOT host-made: it is the game's own opaque cloud-sync icon (it is drawn
  with host 0 in every run); the rule excludes it by its 0.5% clear share.
- **Eligibility rule** (candidate cheap checks first, content scan once per source hash, verdict cached by hash): base format GL_RGBA, not host,
  2 <= width <= 256, height <= 512, w*h <= 131072, **and** 2..4096 distinct colours, semi-alpha (0 < a < 255) share <= 30%, fully clear (a = 0)
  share >= 10%. No explicit hash list was needed: the 512x512 map tile sheets (398b54b0, 3d9717e8, 51c902e0, f0e08003) and the world parchment
  4df5c043 fail the width limit; clouds 512x256 and gradient 512x128 too; panels 256x512 (74ec4a0a, cc0c6851) and the 512x512 logo have > 4096
  colours; soft shadows 32x16 / 32x32 are ~50% semi; font atlases are GL_ALPHA. **Known gap for graphics B**: a tile sheet of width <= 256 with
  clear pixels would pass (none seen in ~130 unique textures); then add its hash to an exclude list.
- Harmless extras that pass: soft glow / cloud effect sheets (256x128 89b3e22f-like, 3308 colours): upscaled, no visible change, small cost.
- Cache: key (hash of w, h, pixels; k), LRU, capped at 64 MiB of pixels (`kCacheBytes`). A Tex also remembers the hash it holds and skips the GPU
  write when the same source is uploaded again, so the game's hundreds of identical re-uploads cost one hash (about 0.1 ms for 512 KB).
- **Logging** (`FFD_UPSCALE_LOG=1`, stderr, any platform): per actual upscale run `upscale: WxH -> W2xH2 mode M hash H ms T.TTT` (M = 2 or 3; scaler
  only, steady_clock); `upscale stats: runs N cache_hits N cache_bytes N gpu_texels_extra N` every 600 frames and at exit (gpu_texels_extra =
  GPU texels beyond the logical sizes); `frame: N ms T` for each frame whose end-to-end time (between two gl1 end-of-frame calls) is over 25 ms.
- **Survey widened** (TEMP getenv dump, removed): 24 routes at 1280x720: battles `--battle 1700:ID` for ID 2 10 30 60 100 150 200 250 300 400 500
  600, maps 100 200 400 600 800 1000 1012 1500 and scenario-7 map 350, a spell menu, world map, jobs menu: 130 unique textures (76 from the survey, 54
  new matching the same classes: more character sheets 256x512 / 256x64, monsters 128x128 / 128x256 (12-30 colours), 32x32 / 32x64 small sprites,
  effect sheets 128x128 (246 colours, semi 10%), 256x128, six more 512x512 / 512x128 map or backdrop sheets and 21 more 1024x512 alpha font
  atlases, plus 4 more host overlays). All verdicts match the rule; the in-game verdict and the table's rule agree for all 130.
- Verdicts for the 76 survey textures (survey-uniq.txt hash; rule applied to the survey stats, cross-checked with the in-game verdict; 33 yes, 43 no):

| size | survey hash | colours | clear % | semi % | eligible | why not |
|---|---|---|---|---|---|---|
| 1024x128 | 411aa60a | 1749 | 0 | 0 | no | too big (>256 wide, >512 high or >131072 px) or 1x1 |
| 1024x128 | ed2c0365 | 1774 | 0 | 0 | no | too big (>256 wide, >512 high or >131072 px) or 1x1 |
| 1024x512 (alpha) | e7484f7a | 1 | 100 | 0 | no | alpha-only font atlas (not RGBA) |
| 1024x512 (alpha) | 7b1391a4 | 256 | 99 | 0 | no | alpha-only font atlas (not RGBA) |
| 1024x512 (alpha) | 3624baa6 | 256 | 99 | 0 | no | alpha-only font atlas (not RGBA) |
| 1024x512 (alpha) | c6cec10b | 256 | 99 | 0 | no | alpha-only font atlas (not RGBA) |
| 1024x512 (alpha) | 9e72a9df | 256 | 99 | 0 | no | alpha-only font atlas (not RGBA) |
| 1024x512 (alpha) | b5b82dcb | 256 | 98 | 0 | no | alpha-only font atlas (not RGBA) |
| 1024x512 (alpha) | a60437f3 | 256 | 98 | 0 | no | alpha-only font atlas (not RGBA) |
| 1024x512 (alpha) | 61625e3b | 256 | 98 | 0 | no | alpha-only font atlas (not RGBA) |
| 1024x512 (alpha) | 52d12f6d | 256 | 98 | 0 | no | alpha-only font atlas (not RGBA) |
| 1024x512 (alpha) | 1c7b0172 | 256 | 98 | 1 | no | alpha-only font atlas (not RGBA) |
| 1024x512 (alpha) | 9f734d0b | 256 | 98 | 1 | no | alpha-only font atlas (not RGBA) |
| 1024x512 | def15163 | 1547 | 53 | 0 | no | too big (>256 wide, >512 high or >131072 px) or 1x1 |
| 1024x512 | c02a8e59 | 328 | 53 | 0 | no | too big (>256 wide, >512 high or >131072 px) or 1x1 |
| 1024x512 | ae7103c8 | 4097+ | 50 | 0 | no | too big (>256 wide, >512 high or >131072 px) or 1x1 |
| 1280x36 | cde2d721 | 376 | 0 | 92 | no | too big (>256 wide, >512 high or >131072 px) or 1x1 |
| 1280x36 host | bffdbe6d | 314 | 0 | 94 | no | host overlay |
| 1280x36 host | c5758b30 | 394 | 0 | 93 | no | host overlay |
| 1280x36 host | cde2d721 | 376 | 0 | 92 | no | host overlay |
| 1280x36 host | d9075ff9 | 526 | 0 | 87 | no | host overlay |
| 128x128 | 6db0b44a | 24 | 79 | 0 | yes |  |
| 1x1 | 7a0b824e | 1 | 0 | 0 | no | too big (>256 wide, >512 high or >131072 px) or 1x1 |
| 256x1024 | a0aa9c2f | 256 | 81 | 18 | no | too big (>256 wide, >512 high or >131072 px) or 1x1 |
| 256x128 | c5a85e56 | 3308 | 83 | 16 | yes |  |
| 256x256 | 19d9416d | 1 | 100 | 0 | no | single colour |
| 256x256 | 353bb1e7 | 15 | 81 | 0 | yes |  |
| 256x256 | dae4e38b | 256 | 53 | 7 | yes |  |
| 256x256 | e4af4939 | 3889 | 52 | 3 | yes |  |
| 256x256 | 55c00c15 | 4 | 86 | 0 | yes |  |
| 256x32 | 0f522506 | 254 | 73 | 23 | yes |  |
| 256x512 | 74ec4a0a | 4097+ | 22 | 0 | no | >4096 colours (painted) |
| 256x512 | cc0c6851 | 4097+ | 22 | 0 | no | >4096 colours (painted) |
| 256x512 | a70209b8 | 28 | 90 | 0 | yes |  |
| 256x512 | a916097a | 31 | 83 | 0 | yes |  |
| 256x512 | 93e678b3 | 47 | 83 | 0 | yes |  |
| 256x512 | c0d0b21b | 43 | 83 | 0 | yes |  |
| 256x512 | 02abfd36 | 34 | 82 | 0 | yes |  |
| 256x512 | d2fca2c3 | 35 | 82 | 0 | yes |  |
| 256x512 | 595439b3 | 38 | 81 | 0 | yes |  |
| 256x512 | 8b185b55 | 30 | 95 | 0 | yes |  |
| 256x512 | 1912bb9c | 33 | 94 | 0 | yes |  |
| 256x512 | 1d59edd7 | 31 | 94 | 0 | yes |  |
| 256x512 | fd653d7f | 32 | 94 | 0 | yes |  |
| 256x512 | 02b5fe4b | 31 | 94 | 0 | yes |  |
| 256x512 | 2e192b79 | 31 | 93 | 0 | yes |  |
| 256x512 | 6c2875ae | 33 | 93 | 0 | yes |  |
| 256x512 | 9b10e89f | 37 | 93 | 0 | yes |  |
| 256x512 | 39a76d74 | 38 | 93 | 0 | yes |  |
| 256x512 | e968e88d | 38 | 93 | 0 | yes |  |
| 256x64 | 6c646d51 | 45 | 76 | 0 | yes |  |
| 256x64 | 27b343c7 | 29 | 75 | 0 | yes |  |
| 256x64 | dd4aa823 | 43 | 74 | 0 | yes |  |
| 256x64 | 836e99d3 | 35 | 74 | 0 | yes |  |
| 256x64 | 77adce7e | 31 | 74 | 0 | yes |  |
| 256x64 | fbd5a0a3 | 38 | 73 | 0 | yes |  |
| 293x40 host | 0f4bd469 | 407 | 0 | 73 | no | host overlay |
| 32x16 | a93e6746 | 88 | 30 | 50 | no | >30% semi-alpha |
| 32x32 | 19af3178 | 100 | 32 | 48 | no | >30% semi-alpha |
| 512x128 | 3a02ec28 | 99 | 41 | 0 | no | too big (>256 wide, >512 high or >131072 px) or 1x1 |
| 512x256 | 6592b2f2 | 256 | 84 | 15 | no | too big (>256 wide, >512 high or >131072 px) or 1x1 |
| 512x512 | 51c902e0 | 256 | 53 | 0 | no | too big (>256 wide, >512 high or >131072 px) or 1x1 |
| 512x512 | 3d9717e8 | 256 | 52 | 0 | no | too big (>256 wide, >512 high or >131072 px) or 1x1 |
| 512x512 | 398b54b0 | 256 | 22 | 0 | no | too big (>256 wide, >512 high or >131072 px) or 1x1 |
| 512x512 | f0e08003 | 256 | 2 | 0 | no | too big (>256 wide, >512 high or >131072 px) or 1x1 |
| 512x512 | 4df5c043 | 256 | 0 | 0 | no | too big (>256 wide, >512 high or >131072 px) or 1x1 |
| 512x512 | dd616d7e | 4097+ | 83 | 2 | no | too big (>256 wide, >512 high or >131072 px) or 1x1 |
| 63x36 | 9d910bd9 | 71 | 0 | 68 | no | >30% semi-alpha |
| 63x36 host | 9d910bd9 | 71 | 0 | 68 | no | host overlay |
| 64x128 | 70ec756a | 248 | 87 | 11 | yes |  |
| 64x64 | 6e237f8f | 1 | 100 | 0 | no | single colour |
| 64x64 | 5e5c6139 | 16 | 52 | 0 | yes |  |
| 64x64 | 19871bbb | 14 | 34 | 0 | yes |  |
| 64x64 | bfcd1eb5 | 58 | 0 | 0 | no | <10% clear (opaque picture) |
| 96x41 | 84a6e5f2 | 92 | 0 | 57 | no | >30% semi-alpha |
| 96x41 host | 84a6e5f2 | 92 | 0 | 57 | no | host overlay |

- New textures found by the widened survey (dump hash, not the survey hash; the 1024x512 alpha atlases 21x all "no, alpha-only" omitted; 40 rows):

| size | dump hash | colours | clear % | semi % | eligible |
|---|---|---|---|---|---|
| 1024x512 | c0f7e54b | 256 | 89 | 6 | no |
| 1280x36 host | 7c2b1422 | 299 | 0 | 94 | no |
| 128x128 | f91b1e3c | 20 | 60 | 0 | yes |
| 128x128 | 47370b7a | 12 | 72 | 0 | yes |
| 128x128 | b1d0e7ef | 16 | 51 | 0 | yes |
| 128x128 | 7f17332e | 21 | 51 | 0 | yes |
| 128x128 | 0c608009 | 23 | 79 | 0 | yes |
| 128x128 | 36793e78 | 20 | 60 | 0 | yes |
| 128x128 | 41534a72 | 246 | 87 | 9 | yes |
| 128x256 | af624c6b | 16 | 74 | 0 | yes |
| 128x256 | 25584ded | 254 | 83 | 15 | yes |
| 128x32 | 434df31c | 30 | 81 | 0 | yes |
| 128x32 | 57011be8 | 13 | 85 | 0 | yes |
| 256x128 | dc4828e6 | 18 | 83 | 0 | yes |
| 256x128 | 1acf3e27 | 16 | 37 | 0 | yes |
| 256x128 | ed30c0bb | 34 | 68 | 0 | yes |
| 256x128 | 6f910a10 | 10 | 75 | 0 | yes |
| 256x128 | 101a357f | 256 | 87 | 10 | yes |
| 256x512 | 97e79a79 | 19 | 80 | 0 | yes |
| 256x512 | 152d9d29 | 37 | 81 | 0 | yes |
| 256x512 | 4638c8fc | 39 | 90 | 0 | yes |
| 256x512 | 7b905df8 | 33 | 90 | 0 | yes |
| 256x512 | d5f9255f | 44 | 80 | 0 | yes |
| 318x46 host | 11e7f129 | 3 | 85 | 14 | no |
| 32x32 | b9351944 | 10 | 71 | 0 | yes |
| 32x64 | 7b99397b | 17 | 33 | 0 | yes |
| 374x85 host | 2b179570 | 3 | 91 | 8 | no |
| 45x36 host | b32c8585 | 67 | 0 | 57 | no |
| 512x128 | 1914650a | 18 | 88 | 0 | no |
| 512x512 | 18349668 | 256 | 15 | 0 | no |
| 512x512 | a05f8ec8 | 256 | 14 | 0 | no |
| 512x512 | 8838c9ef | 255 | 60 | 0 | no |
| 512x512 | 5a3b4efd | 256 | 14 | 0 | no |
| 512x512 | e7d28598 | 256 | 9 | 0 | no |
| 512x512 | e1685e69 | 256 | 33 | 0 | no |
| 512x512 | a17632df | 256 | 22 | 0 | no |
| 512x512 | 2ddeec57 | 256 | 25 | 0 | no |
| 512x512 | 2b02479e | 64 | 73 | 0 | no |
| 64x32 | a0a33edf | 12 | 0 | 0 | no |
| 64x64 | bf7933e0 | 16 | 47 | 0 | yes |

- **Checks** (Mac M4, headless, muted): oncheck 13 of 13 IDENT and autocheck 6 of 6 with the default (off); title / field / battle (town500
  `--battle 1700:1`) / main menu / item page at 1280x720 with the new binary and `upscale=off` byte-identical to the pre-change binary (cmp). On:
  `upscale=scale2x` and `scale3x` at 1280x720, 2560x1440, 3840x2160 for the same five scenes: all differ from off, in sprite areas only by
  design (4K crop of a battle goblin: stair-steps rounded at 2x and 3x, outline and colours kept). Runtime switch (`--upscale`): off -> scale2x
  -> off ends byte-identical to an off run; off -> scale2x -> scale3x identical to a static scale3x run; off -> scale2x identical to static
  scale2x (field town500, shot at 1400).
- **Cost** (Mac M4, FFD_UPSCALE_LOG=1, 1280x720; field = town500 1500 frames, battle = town500 `--battle 1700:1` 2000 frames):

| scene | mode | upscale runs / cache hits | total scaler ms | cache MB | extra GPU texels | frames over 25 ms |
|---|---|---|---|---|---|---|
| field | scale2x | 19 / 4 | 3.4 | 30.2 | 5.5 M | 0 (only the screenshot frame, 74 ms; off 76) |
| field | scale3x | 19 / 4 | 5.6 | 65.6 | 14.7 M | 0 |
| battle | scale2x | 22 / 6 | 4.1 | 34.7 | 1.7 M | 0 |
| battle | scale3x | 22 / 6 | 6.8 | 66.7 | 4.5 M | 0 |

  Single runs are 0.05 to 0.6 ms (a 256x512 sheet at 3x is the largest). Wall time of the whole battle scene (2000 frames): off 1.24 s, scale2x 1.24 to
  1.27 s, scale3x 1.26 s: not measurable on the Mac. No first-battle hitch from the scaler here; the RP5 / Windows numbers come from the same env var.
  At scale3x one scene already fills the 64 MiB cache (65.6 to 66.7 MB), so it evicts over a long session: the cost is then one more scaler
  run (about 0.2 ms), not a stall.
- Not done: a live replay of the last frame (settings overlay open) after a mode change keeps the old `tex_size` uniform for that one frame
  (only the sharp filter reads it). Device (RP5) cost not measured (no device use allowed).

## Graphics A step 3: xBR prototype (2026-12-08, worker; uncommitted)
- New mode `upscale = xbr4x` (settings tag, F1 row value "xBR 4x", `--upscale N:3`; 0 off, 1 scale2x, 2 scale3x, 3 xbr4x). Same eligibility, cache
  (key now `hash*8+k`) and re-upload path as Scale2x/3x; log line names the mode (`mode xbr4x`). `upscale stats` gained `evictions`.
- **Source + licence**: `src/gfx/xbr.cpp` is a CPU port of Hyllian's xBR-lv2 (libretro/slang-shaders `edge-smoothing/xbr/shaders/xbr-lv2-standalone.slang`),
  header licence line: "Permission is hereby granted, free of charge, to any person obtaining a copy of this software ..." = MIT, Copyright (C) 2011-2022
  Hyllian. Credited with the full text in `THIRD-PARTY.txt` (new, repo root). Also checked, not used: Super-xBR passes (MIT, Copyright (c) 2015 Hyllian;
  float-blending, 3 passes) and ScaleFX pass 0 (MIT, Copyright (c) 2016 Sp00kyFox; 4+ passes, not ported: too big for the step).
- Port choices: the shader's XBR_BLENDING = 0 (hard edges) branch, CORNER_C. Every output pixel is one of the source pixels, so there are no blended
  colours and no fringe from the RGB of clear pixels (sprites keep binary alpha; Scale2x has the same property). Distances are integer, premultiplied RGB
  with luma weights (67/173/15 of 255) plus 256 per alpha step; threshold 0.32; "equal" = whole RGBA word with all clear pixels equal. Per-pixel decisions are
  computed once per source pixel (lanes with irlv0 false are skipped), flat pixels take a fast path. xbr4x = xBR 2x applied to its own 2x result.
- **Cost** (M4, quiet machine, FFD_UPSCALE_LOG=1, town500, per scene = sum over the eligible textures the scene uploads): battle `--battle 1700:1` 23 runs
  93 ms (avg 4.0, max 7.6 ms per texture), field 19 runs 72 ms (avg 3.8, max 6.9). Scale2x: 3.7 / 3.2 ms, Scale3x: 6.5 / 5.8 ms. RP5 estimate 3-4x
  slower, 0.25-0.35 s per scene load (runs on the load; not per frame). First version with float maths was 200 / 130 ms.
- **Memory**: cache_bytes at the end of a scene: Scale2x 35 / 30 MB, Scale3x 67 / 66 MB (cap 64 MB, 7 / 1 evictions), xbr4x 60 / 67 MB with 15 / 11 evictions
  (battle / field). Evictions only matter when a hash is uploaded again after eviction (a runs count above the number of distinct textures); none seen in these
  scenes, but a settings switch or scene change would redo scaler runs. Proposal: cap 192 MB when xbr4x is on (or lower the cap use by dropping the
  CPU cache for 4x: the GPU copy is the one that is kept). GPU memory: `gpu_texels_extra` 8.4 M (battle) / 27.6 M (field) texels for xbr4x = 33 / 110 MB extra on
  the GPU (Scale2x 1.7 / 5.5 M): heavy on the RP5, 4x needs a decision if it ships.
- **Checks**: oncheck 13/13 IDENT, autocheck 6/6; 3840x2160 battle (town500 `--battle 1700:1`, shot 1950) and field (shot 1400) with upscale=off and
  scale2x: byte-identical (cmp) to the pre-step binary (`build/ffd-headless-pre-gfxA3`). Sheets (off | scale2x | scale3x | xbr4x, 4K crops):
  `build/gfxA/ba/sheet-xbr-goblin-sharp.png`, `sheet-xbr-goblin-original.png` (filter=original), `sheet-xbr-hero-sharp.png`. Looked at: no halo or
  dark/green fringe against the grass, the knife blade and eyes stay intact, xBR rounds outlines more than Scale3x (4x vs 3x) and flattens some dither/shading
  detail inside the sprite (hair, tunic).

## Graphics A step 3b: load-hitch queue + cache caps (2026-12-08, worker; uncommitted)
- **Queue design**: on a cache miss with k > 1 `upload_pixels` uploads the plain copy at once (the exact off path) and queues the GL texture name
  (`Tex::pend_k` / `pend_hash`; one entry per name, a re-upload of the same source while queued is skipped, new content updates pend_hash; erased names
  and stale hashes are skipped when popped). Cache hits still upload the scaled copy at once. `gl1_gpu_end_frame` first runs `run_upscale_queue`: FIFO,
  deterministic budget `kFrameBudgetUnits` = 1,500,000 per frame in source pixels x cost (2x 1, 3x 2, xbr4x 25), at least one item per frame, an item that
  does not fit the rest of the budget waits for the next frame (no wall clock, headless runs repeat). `gl1_set_upscale` cancels the queue and clears `pend_k`,
  then redoes every candidate through the same path (off = plain upload at once, so off is byte-identical in every frame, also right after a switch).
- **Calibration** (M4, FFD_UPSCALE_LOG run times): 1.8 / 3.7 / 49 ns per source pixel for 2x / 3x / xbr4x (ratio 1 : 2 : 27 -> costs 1 / 2 / 25), so 1.5 M units
  is about 3 ms in every mode (2x 1.7 M px, 3x 0.8 M px, xbr4x 60 k px per frame). Largest single item (256x512 xbr4x) is ~7 ms.
- **Cache caps** (upscale.h): 64 MB (2x), 128 MB (3x), 192 MB (xbr4x); `upscale::set_mode(k)` applies the cap and evicts down (off keeps the last cap).
- **Log**: `upscale stats` gained `src_bytes N` (sum of kept RGBA sources) and `queue N` (pending); `upscale queue: frame F done N left 0 frames K` once per
  drain (N items scaled since the queue went non-empty, K frames it took). New `FFD_FRAME_LOG_MS` (default 25) = threshold of the `frame:` lines.
- **Frames to settle** (town500, 1280x720): field load after resume (13 items) scale2x 3 frames, scale3x 3-6, xbr4x 12-13; battle entry (4 items) 1 / 1-2 / 3-4;
  small loads 1-2. Plain sprites show meanwhile.
- **Frame times** (>25 ms lines, M4, serial runs; shot frames excluded): pre-3b binary xbr4x field load frame 1123 = 63.6 ms, battle entry frame 1771 = 27.1 ms, boot
  frame 15 = 26 ms; scale2x/3x showed nothing over 25 ms on the M4 (the PC saw 27 / 42-44 ms). After 3b: no frame over 25 ms in any mode. With the threshold at
  7 ms (3b binary): off: field load 8.0 / 7.7 ms, battle 8.3 / 8.0 / 7.7; scale2x field 15.0 (load frame: hashes, content scans, source copies), battle 14.2 / 8.7;
  scale3x 13.2 / 14.2 / 9.5; xbr4x worst 14.1 (field) / 15.4 (battle entry), others 8-9 ms spread over the settle frames.
- **src_bytes**: field 8.4 MB, battle 3.3 MB, title 2.1 MB, long route peak 10.3 MB: well under 20 MB, no alternative needed.
- **Long route** (town500, maps 100 200 400 600 800 1000 500 and battles 1 30 10 60, 6200 frames, 1280x720): scale3x runs 39, hits 46, cache 112.6 MB (cap 128), evictions 0;
  xbr4x runs 39, hits 46, cache 200.1 MB (191 MiB, cap 192 MiB), evictions 0. 17 drains, each 1-3 frames (xbr4x field load 13). Under the old 64 MB cap both
  would have evicted and re-scaled on every return to a map.
- **Checks**: oncheck 13/13 IDENT, autocheck 6/6. Shots cmp-identical to the pre-3b binary: off (title, field 1400, battle 1950) at 1280x720 and 3840x2160; scale2x /
  scale3x / xbr4x field 1400 and battle 1950 at both sizes, 3 runs each (pre, 3b, 3b again) all identical. Live switch: off -> xbr4x 1300 -> off 1350 and off -> xbr4x 1300 ->
  off 1303 (queue cancelled) == plain off; off -> scale3x 1200 shot 1400 == static scale3x (queue drained at 1203); static scale3x -> off 1200 -> scale3x 1210 == static.

### Graphics A: RP5 cost run (2026-12-08, worker M, mac f978d45 + cov APK 19:38)
cov app only (tools/mac/devtools/rp5cost.py: town500 resume, field shot 1400, `--battle 1700:1`; long route = maps 100..500 + battles 1/30/10/60,
6232 frames), `FFD_UPSCALE_LOG=1 FFD_FRAME_LOG_MS=20`, fixed clock (frame time = work per frame, no pacing). 0 crashes, 0 evictions, device slept.
- Scaler total per field+battle run: scale2x 16 ms (max 1.1 per texture), scale3x 30 ms (2.3), xbr4x 383 ms (**30 ms per 256x512 sheet**). Long route
  xbr4x 522 ms, 33 runs / 37 hits. Cache 35 / 78 / 139 MB (field+battle), long route 3x 105 MB, xbr4x 186 MB (cap 192).
- Peak PSS (dumpsys, 2 s polls): off 153 MB, 2x 183, 3x 217, xbr4x 265; long route 3x 272, xbr4x 351. RP5 has 8 GB: fine.
- Frame times at the loads (ms; off = the game's own load cost): field load f1123 off 39 / 2x 66 / 3x 62 / xbr4x 49 then 12 more frames of 21-56;
  battle entry f1771 off 30 / 2x 33 / 3x 39 / xbr4x 63; boot f15 off 38 / xbr4x 65. The 3b budget (calibrated on the M4, ~3 ms) is ~3-4x that
  on the RP5, and one xbr4x sheet (30 ms) exceeds a frame by itself ("at least one item per frame"). Fix: step 3c (scaler on a worker thread).

## Graphics A step 3c: scaler thread (2026-12-08, worker; uncommitted)
Why: the 3b per-frame budget was calibrated on the M4; on the RP5 one xbr4x 256x512 sheet is ~30 ms and "one item per frame" made 30+ ms frames (field load f1123: off 39 ms, scale2x 66, scale3x 62, xbr4x 49 then 12 frames of 21-56 ms; battle f1771: off 30, xbr4x 63).
- **Files**: `src/gfx/upscale.cpp/.h` (pure `scan_eligible`, `verdict_get/set`, `cache_insert`, worker API `worker_post / worker_set_generation / worker_collect / worker_outstanding / worker_shutdown`; the old `get`, `sprite_eligible` and the cost/budget constants are gone), `src/gfx/gl1.cpp` (`upload_pixels`, `collect_upscales` replaces `run_upscale_queue`, `gl1_set_upscale`, `gl1_gpu_shutdown`).
- **Thread design**: one `std::thread`, started lazily on the first post, joined in `gl1_gpu_shutdown`; priority lowered (macOS QoS utility, Windows BELOW_NORMAL, Linux/Android `setpriority` +10 on the tid). A job = source hash, shared copy of the RGBA, w, h, k, generation; the worker runs the content scan AND the scale and returns {hash, k, gen, eligible, pixels, ms} through a mutex-protected done list. It never touches `g_tex`, the verdict cache, the LRU cache, the GPU or wgpu: those stay render-thread-only (no extra locks).
- **Render thread**: upload hashes the source; verdict "not eligible" = plain; cache hit = scaled at once; otherwise plain upload, `Tex::pend_k/pend_hash`, and one job per (hash, k) (`g_up_inflight`: hash*8+k -> waiting texture names; a second texture with the same pixels just joins). Frame end (`collect_upscales`): per result, drop it if its generation is old or `!G.ready`; else store verdict + cache entry and upload to every waiting texture that still exists, is still pending and has the same hash/mode. `gl1_set_upscale` bumps the generation (`worker_set_generation` also drops jobs that have not started), clears inflight and pend; off uploads plain at once as before.
- **Determinism rule**: with `g_fixed_clock` (FFD_FIXED_CLOCK / --fixed-clock: scene.sh, refdiff, tests) frame end WAITS for all posted jobs and then applies them, so every scaled texture appears at the end of the frame that loaded it and runs repeat; with a real clock it never waits. (The fixed-clock path therefore exercises the thread but not cancellation; the real-clock run below does.)
- **Surface loss (Android)**: `G.ready` stays true across `gl1_gpu_surface_lost/_new` and textures stay, so pending results just apply. Results arriving while `!G.ready` (before init / after shutdown) are dropped; shutdown clears inflight and joins.
- **Log**: `upscale:` per run (when the result is collected), `upscale stats: ... inflight N`, `upscale queue: frame F done N left 0 frames K`.
- **Checks (M4)**: oncheck 13/13 IDENT, autocheck 6/6. upscale=off title / field 1400 / battle 1950 at 1280x720 and 3840x2160 cmp-identical to the pre-3c binary (`build/ffd-headless-pre-gfxA3c`); scale2x / scale3x / xbr4x field 1400 and battle 1950 at both sizes cmp-identical to the pre-3c binary's shots, 2 runs of the new binary identical. Live switch: off -> 3 at 1300 -> 0 at 1303 and -> 0 at 1350 == plain off; off -> 2 at 1200 == static scale3x (and repeats). ThreadSanitizer (`build/obj-tsan`, `-fsanitize=thread`, RelWithDebInfo, ffd-headless target only; note it writes build/ffd-headless, so move it away at once): xbr4x field, xbr4x battle and a live-switch scene (3 -> 1 -> 2) 0 warnings; shots equal the normal build.
- **Real clock** (the window binary `build/ffd`, `FFD_HIDDEN_WINDOW=1 FFD_NO_VSYNC=1`, paced 60 Hz so a normal frame is 17-18 ms; headless without the fixed clock does not run the game, pre-3c binary too (1 draw per frame, segfault at ~f1690)). town500 resume + `--battle 1700:1`, 1280x720: frames over 40 ms, off: 1124 40.6, 1772 44.5; xbr4x: 16 49.4 (title, off 36), 1124 49.8, 1772 42.2. No other frame over 40 ms in xbr4x; xbr4x queues settled in 8 frames (field, 15 items) and 5 frames (battle, 4) while the frame times stayed at the 18 ms pace. What is left in the load frame is on the render thread: hash + source copy (+ the plain upload).
- **Left**: RP5 not run (no device by instruction): the render-thread load-frame cost (hashing, RGBA copies for jobs) is untested there; the worker competes with the game thread for cores, so a 2-core budget on the RP5 may need a check. Android build not compiled here (`setpriority` / `syscall(SYS_gettid)` path is Linux-only code).

### Graphics A 3c + upload cap: RP5 pass (2026-12-08, worker M)
Both APKs rebuilt and reinstalled (`refdiff.py setup-ref` + `setup-cov`; the ref flavour links again since 7648706). Refdiff on 7b70a4f: title, story,
world, battle, yn505, div902, menus, shop IDENTICAL; wmview differed once at f1600 (list row 0 vs 1 lit, hand 6 px off) and was IDENTICAL on the
rerun (input-timing flake, watch it). On the upload cap commit: battle + world IDENTICAL.
Real-clock cost runs (dev.NOFIX: vsync 60, two runs per mode, ms; the game's own frames around a load are 40-80 ms on the RP5):
- 3c without cap: field load f1123 off 72, scale2x 100, scale3x 106, xbr4x 76 (2x / 3x finished within the frame, so all 15 scaled sheets,
  32-72 MB, went to the GPU in the load frame).
- With the 8 MB/frame upload cap: field load off 86 / 75, scale2x 89 / 88, scale3x 90 / 93, xbr4x 81 / 83; battle entry off 55-75, scale2x
  71-78, scale3x 38-67, xbr4x 59-68 (noise range). Settling: scale2x 4 frames, scale3x 13, xbr4x 17 (plain sprites meanwhile). No crash.

## Graphics B step 1: map tile seams (2026-12-08, worker; host only, src/gfx/gl1.cpp + imports_gl.c + gl1.h)
- **Detection** (both must hold): (a) the bound texture was tagged at upload: `imp_glCompressedTexImage2D` walks the guest frame-pointer chain (x30, then [x29+8], up to 8 frames) and tests the return addresses against FieldClass::LoadChipImage 0x3bb5e0 (+392) -> `gl1_mark_next_upload_map` -> `Tex::map_sheet`; (b) GL_TRIANGLES, 512x512 RGBA, CLAMP_TO_EDGE both, count % 6 == 0, every UV in texels within 1e-3 of 0.5 or 31.5 mod 32. `FFD_MAPSEAM_LOG=1` logs tags, classified draws, and (once per texture) any draw matching only one of the two: none seen. Recomp only tested; the walk uses IMG(0) like the other hooks (ref: native frames, same chain, untested).
- Classified on town500 (tex 23 + 24: the two sheets, 1542 + 66 vertices), 350, 902, 100 (extra sheet tex 41). No sprite, UI or minimap draw. The world-map viewer shot (wmview) is IDENT, so it does not use this path.
- **Fix**: only when pixels per 640x384 canvas unit > 1.001 (native 640x384 render: ppu 1.000, untouched). Per quad (6 vertices) the UVs go back to the full cell range (0.5 -> 0, 31.5 -> 32 texels); a new per-vertex attribute `Vtx::mc` (u0 v0 u1 v1, zero for all other draws; flat, `either` sampling because compat mode rejects `first`) lets the fragment shader clamp the sample to the quad's own texel centres (`mc +- 0.5 / textureDimensions`, so upscaled sheets work too), before the sharp-bilinear step. Other draws: same output (shader branch not taken).
- **Result**: native (post=sharp, 720p and 4K) and title / battle / main menu at 1280x720 and 3840x2160: cmp-identical to the pre-B1 binary. oncheck: field and yn DIFF (map tiles, whole frame: content moves up to 1/32 tile because 32 texels now fill 32 units; 785k px, 104k > 8 levels), 11 of 13 IDENT incl. wmview. autocheck 6 of 6.
- **Does NOT remove the grid**: at 4K, filter=original, the faint tile-border lines on the town500 dirt / grass and the cave (map 902) are still there after the fix; filter=nearest and sharp show no line. The remaining line is the tonal step between a tile's edge texels and its neighbour's edge texels (art), which LINEAR renders as a smooth line and the original 32/31 UV already did. Fixing it needs the optional stage 2 of GFX-B43 Q3 (give border texels the screen neighbour's colour) or using sharp-bilinear for map layers: owner's call. Sheets: build/gfxB/sheet-seam-4k.png, sheet-seam-1080.png, sheet-seam-map2.png (cave 902).

### Graphics B step 1b: map layers at 1:1 (2026-12-08, worker + M; src/gfx/gl1.cpp only)
- **Design**: a magnified 2D-view map draw is split in `map_canvas()` (called from `record()`) into a *layer draw* (`DrawCmd.lw > 0`, `ltex`) and a composite quad. Layer draw: the draw's own vertices (full-cell UVs, no clamp) rendered at one canvas unit per pixel (times `k`) with NEAREST into its own RGBA8 target (`0xF0000000 + n`, extent = the whole scissor box in integer canvas units, so a merged layer always fits; the composite quad covers only the map's rectangle and `mc` clamps it to that rectangle's edge texels; model coordinates are recovered by undoing viewport remap + matrix, a constant sub-unit scroll offset is kept), blend off, cleared transparent, output premultiplied (shader flag 16). All layer draws render in their own passes before the main pass (`run_draws(..., layer_pass)`). Composite: one quad at the draw's place in the list sampling the layer target (original: LINEAR, sharp: sharp-bilinear flag 8 with tex_size = layer size, nearest: NEAREST), blend ONE / ONE_MINUS_SRC_ALPHA (= the game's SRC_ALPHA / 1-SRC_ALPHA, premultiplied).
- **Gate (2D view)**: classification and the ppu > 1.001 gate from step 1, plus: sheet mag filter LINEAR (the game sets NEAREST in 3D view), orthographic projection (matrix w row 0 0 0 1), mvp = scale + translate only, blend SRC_ALPHA / 1-SRC_ALPHA, no fog / depth, MODULATE, every vertex on the integer unit grid (within 0.02). Anything else (3D view = world map, encounter zoom) keeps the step 1 path (UV full cell + `Vtx::mc` clamp, still needed for that). `FFD_NO_MAPLAYER=1` turns the layer path off. **k plugs in at `map_canvas`: `k = max(1, Tex::up_k)` of the sheet (layer size = units * k, positions in units, the layer draw samples the upscaled sheet 1:1); the B2 map upscaler only has to set up_k.**
- **Known leftover**: the layers are filtered independently, so where an upper layer ends exactly on a tile border and the lower layer differs there, a thin (about half a layer texel) faint line of the lower layer shows (rock tops on town500). Hard alpha for those border texels was tried and reverted (blocky silhouettes). The merge (below) removes it where a layer directly follows another; the rest stays (owner accepted, 12-08). Flattening does NOT fix it: see "Tried and rejected".
- Sheets: build/gfxB/sheet-b1b-4k.png, sheet-b1b-1080.png, sheet-b1b-cave.png.
- **Merge (M, review)**: a map draw that directly follows a layer (no other draw between), with the same scroll offset, scissor and k, and inside that layer's rectangle, is drawn into the SAME layer target (premultiplied over, `g_ll`); the layer pre-pass runs all draws of one target in one pass. This removes the line where it applies (town500: tex 24 merges into tex 23's target; the pond / bush lines are gone). The lines on the rock pile and in the tree canopies stay, so those upper layers are separate draws that a merge cannot reach (most likely drawn after the sprites). Checks with the merge: ident 8/8, oncheck 11/13 (field + yn), autocheck 6/6. A/B sheet: build/gfxB/sheet-b1b-ab.png (pre-B1 / worker / merge). STOPPED under the two-tries rule: the remaining lines need the flatten approach (third try) or an owner decision.
- **Tried and rejected (12-08, M; code removed, do not retry)**:
  1. *Flatten* (colour from the running map image up to layer i, alpha from layer i alone): the lines stay. The line is one texel wide at a tile border between tiles of DIFFERENT layers (town500 x 1136, y 985..995: nearest = rock / rock, linear = green rises to 109). There each layer's filtered coverage is 0.5, and two "over" composites give 1 - 0.5 * 0.5 = 0.75, so 25 % of what lies below shows through. Taking the colour from earlier layers cannot fix it, because the coverage is missing.
  2. *Final image* (colour from the FINAL map image of the scroll / scissor group, alpha from the layer): the lines go, but it FAILS the sprite gate. An upper layer drawn AFTER a sprite (tree canopy) gets, on its soft edge (coverage a), a*(a*upper + (1-a)*lower) + (1-a)*sprite instead of a*upper + (1-a)*sprite: the lower layer (grass) leaks over the sprite with weight a(1-a), up to 0.25. Measured: town500 hero under the right-hand canopy (FFD_HOOKS=pad, `--goto 1380:33:31 --goto 1430:42:31 --goto 1600:42:33`, shot 1780, 1080p): 569 px in the hero's box differ, max 40/255 (crop build/gfxB/gate/tree_box9.png). Any colour taken from an image that holds the layers under a sprite has this flaw. A hybrid (a group ends at the first sprite) would be sprite-safe but keeps the lines at canopies / roofs; the owner picked B1b + merge instead (12-08).
  3. Side finding: on inn506, cave 902 via `--map 1200:902:5:5:0` and ev2503 every layer started a new group (different scroll / scissor per layer, not chased further), so a group-based fix would not reach them anyway.
- **Result (B1b + merge, the committed state)**: the 11 gate scenes (`tools/enhance/bgate.sh`: town500 still + L/R/U walks + hero under the canopy x2, armorer503, div902, ev500, ev2503, inn506, cave via --map) are pixel-identical (no channel > 10) to the sprite-correct layer-colour reference. Grid score (`tools/mac/devtools/gridm.swift`: column / row gradient folded by the 32-unit cell period, ratio at the main build's border phase; ~1.5 = no grid), main -> new: town500 4K cols 5.94 -> 1.49, rows 9.02 -> 1.76; 1080 3.30 -> 1.43, 4.61 -> 1.82; cave 902 4K 8.24 -> 1.65, 6.67 -> 1.35; 1080 4.27 -> 1.63, 3.68 -> 1.40. ident 8/8 (native 720p / 4K, title, menu, battle at 720p + 4K), oncheck 11/13 (field + yn, the map shots: intended), autocheck 6/6. Owner sheet build/gfxB/sheet-b1b-final-owner.png (main | new: town 4K, town 1080, cave 4K).
- **RP5 pass (12-08, M; both APKs rebuilt + setup-ref / setup-cov)**: the first run on b80296f had title IDENTICAL and every field route DIFFERENT (story, world, battle, yn505, div902, menus, shop, wmview: whole map area). Cause: in the ref flavour `ffd_ref_dispatch` left `ctx.x[29] = 0`, so `in_load_chip_image` could not walk the native call stack, nothing was tagged and the ref app kept the old map path (grid visible in the ref shots, gone in cov). Fix: the dispatcher passes the native caller's fp (saved by `ffd_ref_entry` at frame + 224). Rerun with both APKs fresh: 9/9 IDENTICAL (title 17, story 79, world 99, battle 193, yn505 23, div902 19, menus 31, shop 26, wmview 13); on-smoke ok; device asleep. (The first run's evidence was deleted before this note: cause confirmed by the div902 rerun.)
- **RP5 real-clock cost (12-08, M; cov app, dev.NOFIX = vsync 60; `tools/mac/devtools/rp5costB.py`)**: town500 resume + walk, `--map` 902 / 506 / 100 with walks; layer path on vs `FFD_NO_MAPLAYER=1`, two runs each. Frames over 20 ms after f1300: on 71 / 74 (sum 2989 / 3340 ms), off 81 / 77 (3590 / 3444 ms); the two load spikes f1582 on 333 / 313 vs off 317 / 324 ms, f2932 on 202 / 185 vs off 193 / 189 ms. Peak PSS on 179-197 MB vs off 182-189 MB, graphics 58-66 MB both. No measurable cost at 1x (k = 1); no crash. Note: the `frame:` log only runs with `FFD_UPSCALE_LOG=1`.


## wmview f1600 flake (2026-12-08, M): not reproduced in 26 runs
- **Seen once**: RP5 pass on 3c (7b70a4f + 7648706, both APKs fresh), `diff wmview` differed at f1600 only: world-map viewer list row lit (row 0 vs
  row 1), 10 frames after the scripted tap at f1590 (1440,262 on the RP5). The rerun was IDENTICAL; that evidence was deleted before this study.
- **Runs on 25cd775 (both APKs current, no host change since 8eb786e)**: `det cov wmview` x3, `det ref wmview` x3 (each 2 runs), `diff wmview` x7
  = 13 comparisons, 26 app runs, 13 shots each: all IDENTICAL (exact). One diff had `FFD_STALL=1588:400,1590:400,1591:300,1594:400,1596:300,1599:400`
  on the cov side only (2.2 s of sleeps around the tap, logged as applied): IDENTICAL, so under the fixed clock the route does not depend on
  wall-clock timing. Four diffs had FFD_LOG_PAD=1 on both sides: 0 real gamepad events.
- **Ruled out**: game threads (TIMING.md B12: none; touch is the only other entry point, called between renders); clocks (every game clock read
  goes through imp_clock_gettime / time under the fixed clock; ff offset 0); the immersive resize 1920x972 -> 1080 (lands right after init(),
  before the script, in every run); the scaler thread (lazy, not started with upscale off).
- **Left as the likely class**: real input on the device during that run (a touch, a built-in pad button or stick on the RP5), or an app
  lifecycle event. Real touches are always logged (`touch(...)` without `script:`); since this study refdiff runs set FFD_LOG_PAD=1 on both
  flavours, so gamepad buttons/stick show in each run's saved logcat.txt. Next time: keep that run's evidence and grep its logcat for
  `gamepad: button|stick`, non-script `touch(`, `surface lost|new`, `stall:`.

## Graphics B2: map sheets in the upscaler (2026-12-08, worker M; src/gfx/upscale.cpp/.h + gl1.cpp)
- **Design**: a field map tile sheet (`Tex::map_sheet`, 512x512, tagged at the compressed upload) is eligible whenever `upscale != off`, with no content scan (the A rule rejected it on width). It is scaled in **cell mode**: every 32x32 cell alone through the same scaler (scale2x / scale3x / xbr4x), so its edges clamp to its own edge pixels and no colour crosses a cell border (neighbours in the sheet are not neighbours on the map). Result: sheet w*k x h*k, k = 2 / 3 / 4, cell grid k*32. `map_canvas` already used `k = Tex::up_k`, so the layer target becomes k x canvas and is sampled 1:1 (`FFD_MAPSEAM_LOG=1` prints `maplayer: k 4 layer tex 23 ...`; before the upload completes k = 1 and the plain sheet shows).
- **Code**: `Job::cell` (worker skips `scan_eligible`, runs the per-cell loop), `Done::cell`, `upscale::cell_candidate`, `kCellMix`. Key: hash of the pixels xor `kCellMix` (verdict / LRU / inflight keys never meet the whole-image scale of the same pixels; the verdict is not consulted). `map_sheet` is now set BEFORE `upload()` in `gl1_compressed_tex_image_2d` (it was set after, so the upscaler could not see it) and cleared by a plain `glTexImage2D` into a reused name. `Tex::src` is kept for map sheets (1 MB each) so a live switch redoes them. Log: `upscale: 512x512 -> 2048x2048 mode xbr4x cell32 hash ... ms ...`. Debug: `FFD_NO_MAPCELL=1` scales the sheet whole instead (seam comparison only).
- **Upload cap**: the real-clock loop always uploads the first item of a frame, so one 16 MB xbr4x sheet (> 8 MB cap) goes alone and later items wait (read from the code, unchanged; the real-clock window run was not done in this task). Fixed clock waits for the worker, so results are deterministic.
- **Step-1 fallback** (world map 3D view, NEAREST): the clamp rect `mc` is normalised UV and the half texel uses `textureDimensions` (GPU size), so it works with a k-times sheet. Checked: worldmap-mac 1080 xbr4x vs off: sheet crop clean, no seams (build/gfxB2/lay/wm_ab.png), 10671 px differ > 40 (art sharper).
- **Checks (M4)**: off-identity: 8/8 ident scenes (nat 720 / 4K, title, menu, battle at 720p + 4K) + town500 / cave at 4K + 1080 x default / sharp filter all cmp-identical to `build/ffd-headless-b2base` (HEAD 6ea1099); the 12 gate scenes (bgate list + tree2) base vs new, off: all identical; oncheck 13/13 IDENT (no --update), autocheck 6/6. Determinism: scale2x / scale3x / xbr4x x town500 + cave x 4K + 1080 x default + sharp, two runs each: 24 of 24 shots cmp-identical.
- **Scale times (M4, cell mode, per 512x512 sheet; the worker also scales sprites)**: scale2x 0.8-1.3 ms (-> 1024^2, 4 MB), scale3x 2.2-2.7 ms (1536^2, 9 MB), xbr4x 33-50 ms (2048^2, 16 MB). town500 has 2 sheets, the cave one more. (RP5 untested: xbr4x 16 MB sheets x 3 are the thing to watch there.)
- **Grid score** (`gridm`, at the pre-B1 border phases, ratio ~1.5 = no grid; pre-B1 4K town 5.94 / 9.02, 1080 3.30 / 4.61, cave 8.24 / 6.67, 1080 4.27 / 3.95). default filter, cols / rows: town 4K off 1.49 / 1.76, scale2x 2.75 / 3.53, scale3x 9.78 / 11.50, xbr4x 9.52 / 11.08; town 1080 off 1.43 / 1.82, 2x 2.51 / 3.20, 3x 3.84 / 5.27, 4x 4.32 / 5.91; cave 4K off 1.65 / 1.35, 2x 3.09 / 2.71, 3x 8.40 / 6.63, 4x 8.84 / 7.18; cave 1080 off 1.63 / 3.72, 2x 2.94 / 4.83, 3x 4.87 / 7.00, 4x 4.79 / 9.13. **The score rises with k and does not mean a seam**: it divides the gradient at the cell border by the median gradient, and with k times the layer resolution the (real) tonal step between neighbouring tiles' art is spread over 1/k unit instead of 1 unit, and interior gradients get flatter. Sharp filter at 4K is degenerate (off median 0 -> 1e10; scale2x 14.8 / 19.2). Discriminating check instead: the same shots with the sheet scaled whole (`FFD_NO_MAPCELL=1`) differ from cell mode only at the cell borders: 4K default, > 8 levels, town 2x 17984 px, 3x 24313, 4x 84303; cave 3368 / 4140 / 35870, with all (4x: all but 24 / 2) differing px inside 25 px bands around the borders (26% of the area). Whole-scale scores are not higher than cell mode (town 2x 2.58 / 3.38 vs 2.75 / 3.53), i.e. no bleed seam to remove from the score; cell mode avoids wrong-neighbour colours at the border pixels.
- Shots: build/gfxB2/ (`town|cave_<mode>_<size>_<default|sharp>_a|b`, `_w` = whole-sheet scale, `pre` = pre-B1, `lay/` log + worldmap run). Mode off sets the same shot for the owner's sheet.
- **RP5 pass + cost (B2 + B1c; 12-08/09, M; HEAD cd5116d, both APKs rebuilt + setup-ref / setup-cov, gen-cov b3632d97)**: defaults refdiff 9/9 routes IDENTICAL (title 17, story 79, world 99, battle 193, yn505 23, div902 19, menus 31, shop 26, wmview 13); controller_ui=on smoke: ctrlui active. Smoke with upscale on (cov app, real clock, town500 resume + walk + `--map 902`): scale2x, scale3x and xbr4x each log 3 `upscale: 512x512 -> kx mode ... cell32` lines (2 town sheets + the cave sheet; 1024 / 1536 / 2048 squares), no crash, no GL / WebGPU error lines (only the startup "WebGPU ready"). Real-clock cost (`FFD_FRAME_LOG_MS=0` logs every frame; town load = max frame f900-1300, cave load = max f1600-1700, steady = f1300-1590 town and f1800-2100 cave p50 / p95; ms; two runs where two numbers are given; PSS peak of dumpsys, 2 s polls):

| mode | town load | cave load | steady p50 / p95 | PSS peak | cache bytes / evictions |
|---|---|---|---|---|---|
| off | 110 / 95 | 56 / 56 | 16.5-16.6 / 18.9-19.4 (cave 19.4-20.8) | 171 MB | - |
| scale2x | 99 | 59 | 16.6 / 19.1 (cave 19.3) | 217 MB | 49 MB / 0 |
| scale3x | 166 / 96 | 67 / 61 | 16.6 / 19.1 (cave 20.0-21.0) | 285 / 275 MB | 121 MB / 0 |
| xbr4x | 113 / 112 | 52 / 58 | 16.5-16.6 / 18.7-18.8 (cave 20.4-20.9) | 358 MB | 187 MB / 6 at the end |

The load frames are the game's own map-load spikes (40-110 ms on the RP5 with the layer off); upscale on does not move them beyond the run-to-run noise (off itself 95-110), the single scale3x 166 was not repeated. Steady frames are 60 fps vsync in every mode (p50 16.5, p95 under 21). Worker time per map sheet on the RP5 (cell mode): scale2x 4-11 ms, scale3x 7-20 ms, xbr4x 98-143 ms (3 sheets; the 256x512 sprite sheets alongside 17-38 ms each), so an xbr4x map sheet reaches the GPU a few frames after the field load, on the render thread's next upload slot: the queue drained 23 frames after the town load and 12 after the cave load in the xbr4x run (plain sheet shows meanwhile). The 16 MB xbr4x sheet (> 8 MB cap) goes alone as the first item of its frame; the largest town load frame in the xbr4x runs is 112-113 ms against 95-110 ms with upscale off, so a separate cost for that frame cannot be told from the load spike itself. xbr4x peak PSS 358 MB of 8 GB: fine; cache 187 MB reached its cap after the cave (6 evictions). Cost runs deleted (numbers above only).

- **xBRZ cells: wrap padding (12-12, W; ORCH found it in the showcase still)**: xBRZ (Art upscaler xBRZ 3x / 4x, added after B2) blends,
  so the clamped (repeated) cell edge showed as a faint seam along every 32x32 cell edge and a dark dot at every cell corner (Scale2x /
  Scale3x / xBR 4x only copy pixels: no artefact). Fix in `run_job`'s cell loop, xBRZ only: each cell is padded by 4 px with ITSELF
  wrapped around (terrain cells tile with themselves), the 40x40 block is scaled, the centre kept. Mirror padding was tried and still
  left faint seams (rocks, dirt); the whole-sheet scale (`FFD_NO_MAPCELL=1`) is clean on the town but blends sheet neighbours that are
  not map neighbours. Checked at 1080p, 2x crops: town500 path, a cave (map 902), an interior (armorer503), the world map, xBRZ 3x and
  4x: no grid, no dots, no wrong-colour borders. Cost: 512x512 sheet 24 ms -> 32-38 ms (PC, worker thread, once per sheet).

## Graphics B step 1c: layer border lines (2026-12-08, worker M; root cause found; attempt 2 FIXES it, see the last bullet; detector committed)
- **Symptom**: default (linear) filter, field map: ~1 px light / tan lines on cell borders inside the cave 902 black areas (also 1080; absent with filter=sharp and pre-B1). 4K column at x 2260: the line rows 1887..1892 read 31 / 47 / 55 / 55 / 47 / 31 against 24 in the dark (sharp: all 24); row 1880 x 1646..1652 ramps 83 -> 143 over 6 px (sharp: hard step 82 -> 143 at 1650).
- **Which draw**: `FFD_MAPSEAM_LOG` + a TEMP gate showed 2 layer targets per frame on cave 902: layer 0 = tex 23 with tex 24 merged (floor, tan, and the dark cells), layer 1 = tex 23 again (rock rims + dark cells over layer 0), not mergeable (a draw sits between). Hiding the composite of layer 1 leaves the tan floor and the dark cells of layer 0 with the line still in the dark rows below each border; hiding layer 0 leaves black below. So the line is in **layer 0, in its dark cell just below a border to a tan floor cell**: the bilinear sample of the layer target reads the tan edge texels of the cell above (a 1-unit ramp centred on the border, 25-100 % tan). Layer 1's dark cells (opaque, hard edge at the border) cover the upper half of the ramp, only the lower half (rows 1890-1892 at 4K, 2-3 px) stays visible = the line. Pre-B1 each cell sampled its own texels only (hard step), sharp is near-nearest: no ramp. This is the same mechanism as "Known leftover" (below), here with an opaque upper layer, not a coverage-0.5 edge.
- **Proof**: a TEMP shader that samples a cell's own texels (clamped to the cell, `mc`-style) wherever the cell-own and the bilinear colour differ by more than a threshold: threshold 0 removes every line (linecheck 0 / 0 at 1080 / 4K); 0.04 -> 1 / 10; 0.1 -> 220 / 705; 0.2 -> 760 / 2191 (base 1404 / 5482). But the grid score (gridm) rises with the same switch: town 4K cols / rows 1.49 / 1.76 -> 2.84 / 4.33 at thr 0.2, 5.09 / 7.03 at 0.04; cave 4K 1.65 / 1.35 -> 2.44 / 1.97 (0.2). The terrain's real tonal steps between neighbouring cells are as large as the art edges, so a step-size rule cannot separate "grid seam to smooth" from "art edge to keep hard".
- **A second, partial cause** (kept out): a layer edge next to an EMPTY cell had coverage 0.5. A cell mask in the lower half of the layer target (cells drawn solid white; composite = nearest mask texel for the hard edge, layer / filtered mask for the colour) fixed that (horizontal line at x 1650 gone; linecheck 1404 / 5482 -> 760 / 2191, the rest being the cross-cell colour bleed above) but doubles the layer targets and is not enough alone. Experiment patch (both pieces, not validated against bgate / oncheck): build/gfxB2/b1c-mask-cellhard-experiment.patch (gitignored).
- **Fix options, owner's call**: (a) accept (the lines are 1-3 px at cell borders in black cave areas); (b) hidden-aware smoothing: disable the cross-cell bleed of layer n towards cells that a LATER layer draws opaquely (needs the later layers' opaque cell masks at composite time; sprites between layers are not covered); (c) hard cell borders with the grid score as the cost (above).
- **Detector** (committed): `tools/enhance/linecheck.sh` (+ `linecheck.py`): cave 902 default vs sharp at 1920x1080 and 3840x2160; counts pixels inside the flat black (sharp 21..27 on all channels, eroded 4 / 8 px) that the default shot lights up by > 12 levels. b2base (and HEAD 58fd410): FAIL, 1404 (1080) and 5482 (4K). Passes only with the threshold-0 experiment. Referenced from the bgate.sh header.
- **Attempt 2 (fix, src/gfx/gl1.cpp `map_canvas`: erase draws)**: a lower layer target must not hold colour that a LATER layer covers opaquely. Decided at RECORD time, with this frame's data only (no state across frames, so nothing to flicker on scroll or a map change): when a map draw is recorded (new target or merged into the last), erase draws are appended to the draw list for every EARLIER layer target of the frame with the same k, scissor and sub-unit offset (`g_lt`; the target's own tx / ty / TW / TH are used, they differ by a unit when the offsets differ by 1e-5). They run in the earlier target's pass after its own draws (`d.lw > 0`: never in the main pass), so no draw moves: the composite quads, sprites between them and all blends keep their place. The layer target is now 2x as tall: the upper half is the layer (as before), the lower half (starts cleared to 0) holds e = how much of each texel a later layer covers. An erase draw is the later layer's quads again, same texture, alpha test GEQUAL 0.99 (texel-exact opaque; no per-cell bitset needed, partial rim cells erase their opaque texels only): upper half blend (ZERO, 1-SRC_ALPHA) clears the colour, lower half (ONE, ONE) adds a to rgb. Shader flag 64 / 128 outputs that. The composite (flag 32) divides the filtered layer by the filtered weight 1 - e (normalised convolution, clamp 0.01): a pixel next to a covered texel takes its colour from the uncovered texels only, so the tan side of a border no longer ramps into the dark cell. Cell borders between two uncovered cells stay linear (the B1b seam fix), and an edge next to an EMPTY cell keeps the base behaviour (coverage ramp): the experiment's hard cell mask is NOT used, it raised gridm (town 4K 1.49 -> 2.10 / 2.31, with the mask alone 3.09) because the layer-over-below edges became steps.
- **Attempt 2 results** (M4, HEAD 01382a4 + change): linecheck (cave 902, default vs sharp): 1080 bad 0 (base 1404), 4K bad 0 (base 5482) PASS. gridm off, default filter: town 4K 1.48 / 1.68 (base 1.49 / 1.76), 1080 1.38 / 1.67 (1.43 / 1.82); cave 4K 1.56 / 1.34 (1.65 / 1.35), 1080 1.54 / 3.73 (1.63 / 3.72). ident 8/8 (native 720 / 4K, title, menu, battle at 720p + 4K: cmp-identical to b2base), oncheck 11 of 13 (field + yn differ; against b2base shots at 720p: field 23583 px, yn 3681 px differ, all on cell border lines and on the contours where an upper layer (tree canopy) overlays a lower one, max 47 levels; looked at a tree crop: the faint rectangle line of the base is gone, nothing else moved; NOT --update'd), autocheck 6/6. bgate scenes (A = b2base, no drawbox log exists any more, so the verdict is the band / residual split only; every changed pixel lies on cell-border bands or layer contours, the hero region shows none): tree differing 12444 residual 1644 max 40; tree2 11948 / 1569 / 40; still 9110 / 837 / 49; R 9587 / 723 / 48; L 7538 / 836 / 49; U 5327 / 334 / 36; inn506 5159 / 32 / 20; armorer503 2774 / 131 / 25; div902 1510 / 11 / 13; ev500 9110 / 837 / 49; ev2503 4317 / 114 / 18; cave 2701 / 281 / 32. Upscale (cave 902 4K, linecheck erode 8; "base" = same binary with the erase draws disabled, equal to the committed code): scale2x bad 2763 -> 0, xbr4x 2325 -> 0; gridm scale2x 3.09 / 2.71 -> 2.94 / 2.42, xbr4x 8.84 / 7.18 -> 8.76 / 7.17 (rises with k as in B2, not a seam); determinism (two runs, default and sharp): scale2x, xbr4x IDENT. Cost (M4 headless, cave 4K, 1800 frames: 4.72 s with the fix, 4.73 s with the erase disabled, 4.47 s with the layer path off): no measurable erase cost; +2x target height (4K k 1: +2 MB; k 4 target 2728 x 3072 must stay <= max texture, else the step-1 fallback as before).
- **Sprite-box gate (12-09, M; ORCH condition before the merge)**: new permanent debug options in gl1_gpu_end_frame: `FFD_DRAWBOX=1` logs one
  `drawbox IDX map M tex T ... box x0 y0 x1 y1` line per main-target draw of the screenshot frame (bgate.sh now takes it from whichever side has it),
  `FFD_DRAWSKIP=i[,j]` leaves those draws out of the screenshot frame. A = build/ffd-headless-b2base (B1b+merge, the sprite-correct state), B = B1c.
  bgate box check (any differing px in the box rect, off the >=40 px line bands): tree box 9 (hero) 6 off-band, tree2 box 12 15, cave boxes 6/7/8
  2/9/9, ev2503 box 8 (hero) 100, inn box 9 0 -> "FAIL" on 4 scenes, but the crops show background only: short removed line segments (below the
  40 px band rule) and canopy contours over grass. Sprite footprint check (tools/mac/devtools/bfoot.py: footprint = B vs B with FFD_DRAWSKIP of that
  draw, count REF vs B differences inside it): tree 9: 0 of 999; tree2 10: 0 of 11022, 12: 0 of 6364; cave 6/7/8: 0 of 7146 / 1903 / 7644;
  inn 9: 0 of 7772; ev2503 8: 6 of 5127, all on row 495 = a removed line row (82 differing px in that row inside the box), where the hero's soft
  outline lies over the old dark line (REF 39-68 -> B 51-99, without the hero ~125-133). So no visible sprite pixel changes except through the
  line removal. oncheck baseline updated after the RP5 pass (ORCH OK); oncheck 13/13 with the options off.

## Graphics C: ultrawide battle sides (prototype, 2026-12-09, worker M)
TEMPORARY env option `FFD_BATTLE_SIDES` (unset = `mirror` = today's look, cmp-identical to the base binary at 16:9 / 21:9 / 32:9 battle shots). Code: the `DrawBtlBg` hook (case 0x386d64) in `src/runtime/enhance.c`, applied only to the extended side copies of the battle background; no gen change, no settings entry.
- `mirror`: today (original + one mirrored copy per side). `dim`: copies at 50% brightness. `blurdim`: copies drawn at 25 jittered offsets (radius 0/7/14/21 units, alpha 1/(n+1) = their average) at 40% brightness, the original drawn last over the spill. `stretch`: the original picture stretched to the whole canvas (no copies; fighters / UI unchanged). `bars`: nothing beside the picture (black).
- Note: the 32:9 mode is `widescreen=fit` at 3840x1080 (`32:9` is not a valid value and falls back to 21:9 width).
- Shots: scene `town500 --battle 1700:1`, shot at 1950, controller_ui=on, `build/gfxC/shots/`. Sheets: `build/gfxC/sheets/ultrawide_21x9.png` (2560x1080), `build/gfxC/sheets/ultrawide_32x9.png` (3840x1080), variants stacked. Only one background (the grass field).
- Checks: unset env == `build/ffd-headless-cbase` at 16:9 / 21:9 / 32:9; `mirror` == base; oncheck 13/13, autocheck 6/6. Dim / blur also darken the translucent battle windows (they show the background through).
- **Decision (owner, 12-09 via ORCH): 1 mirror** = today's behaviour, no setting. The FFD_BATTLE_SIDES prototype code (51b702a) is REMOVED
  (enhance.c restored to 6248062, byte-identical). Sheets kept: build/gfxC/sheets/ultrawide_21x9.png, ultrawide_32x9.png. Findings from them:
  at 32:9 the goblins stand in the extended side area (the widescreen enemy shift puts them there), so a dim/blur/bar side would have put
  enemies on a different-looking ground; dim/blurdim also darkened the translucent battle windows over the sides; stretch distorts the bg.
- **widescreen=32:9** is not a value: allowed off, 16:9, 21:9, fit (settings.c k_ws_tags, ini header). An unknown value silently became the
  default (off), not 21:9 as first reported. Now settings.c tag_index logs `settings: unknown value "..." ..., default "..." used`
  (all tag settings; log only). For 32:9 use widescreen=fit at a 32:9 window. oncheck 13/13, autocheck 6/6.

## Issue #6 (2): the field Magic target pick with a pad (2026-12-13 evening, worker M)
- The pad's Up / Down in Magic > a spell > the member list moved the game's own cursor (MenuClass+0x30; A casts on that member) but the row hand
  (+0xb8, the touch selection) stayed on the first member and the list (a JobsMenuItemListControl, +0x54 scroll) never scrolled: with 5+
  members the lower ones were picked blind. Old gap (v0.1.2 and 12-12 builds the same), both engines. The Item use-on-member list was already
  padui's (ItemFunc is C_FB, issue #5).
- ctrlui_hooks.c 0x3ae7fc (controller look): in the Magic target pick (mode 4, +0x40 == 2, widget +0xc18, not All) the hand is drawn on the row
  that is the list's row +0x30 (by pointer), and on each cursor move the list scrolls it into view (tgt_show). 1.1.3: the same +0x30;
  CUI_MENU_C18 was 0xb74 on 1.1.3 and read 0 (the widget is at 0xb7c), so W9 (frameless rows, All mark) never applied there either: fixed.
- Checked: Mac 1.2.0 + 1.1.3, 8-member save (scratch i5/party8.bin): Down x7 (scrolls 0 -> -150), Up x7, a cast lands on the marked member
  (1.1.3: Dusk 60 -> 119); RP5 1.2.0 at 2400x1080 with the built-in pad and the on-screen stick. Battle target picks are padui's own
  (SelectTargetExec is C_FB): not affected.

## #11 controller look part 2, step 1 (worker M, 2026-12-13): style A windows, window_color, no capsule / slabs, classic battle layout

Owner picks (docs/orch/ui11/PROPOSAL.md): style A + colour set by the player, classic battle layout, no prompt line in battle.
All of it is controller look only (`ctrlui_active()`; `g_cui_on` gates the generated calls, so controller_ui=off is unchanged).
- **P1 window colour:** GameClass::DrawWindow 0x3e1998 fills with two vertical gradient FillRects (0x3e1a8c top -> mid, 0x3e1ac0 mid -> bottom).
  Their colours come from `window_color` (settings.ini `window_color=R,G,B`, 0..31 each, default 7,10,25): top 100 %, mid 55 %, bottom 30 %.
  Alpha >= 0x40 becomes 0xff, so the battle band (alpha 0xa0) is solid; a fade's first frames keep theirs. DrawMenuBG 0x3ea110's two halves
  (0x3ea19c / 0x3ea1c4) take the colour at 14 % (edge) -> 26 % (centre). The frame (DrawWindowFrame style 0x14, a white bevel) is unchanged.
- **P3 hand only:** DrawBorderWindow 0x3e9ce4, at its mode test 0x3e9d60, gets mode 0 (frame only, no highlight / pulsing fill). The battle
  list's host bar (list_sel_bar) is off. The party rows (0x3880c4) and the target-mode rows (0x387898) draw no row frame.
- **P4:** the battle name capsule (0x394034) and its L / R arrows (0x3940c4) are parked at x -2000 (btl_hidden_pill keeps them out of pad
  moves); target select adds no tab.
- **P5 classic band:** band_rects gives two windows (enemy 120 / 512 of the width, party to the right edge). The command / target list
  docks over the party window's left part (cmd_w(): 96..130 units), and the party contents are translated right of it (party_shift()).
- 1.1.3 sites from B59 (decomp docs/decomp/V113-UI11-B59.md): 0xc2cbc, 0xc2cde, 0xc8cfa, 0xc8d1a (c0..c3 = args 5..8 = [sp+4..+0x10]),
  0xc8970 (mode = r0).
- Checks: smoke-mac 1.2.0 + 1.1.3 pass, autocheck 6/6 IDENT. oncheck's baseline moves on purpose (every window is recoloured).
- Open: the Settings window has no window-colour row yet. With no command list on screen, the party window keeps a gap on its left.
  The target-mode columns sit a little right of the command-mode ones.
- Settings window, Display tab (12-13 late; moved from Controls, ORCH): "Window colour: red / green / blue" rows + "Reset window colour" (A: 7,10,25); all hidden with controller_ui=off. Rows (0..31, bars in the component's colour, live, saved as
  window_color; hidden where the controller look is hidden). Checked with a scripted F1 run (build/ffd --key f1, tab RB x4).
- Battle skill / item list (12-13 late): at JobsMenuListControl::Draw 0x3f4980 a battle list that is not docked, with pitch 40..44 (the
  StartBattleMenuSkill list, 212 / 5 = 42), gets half the pitch (+0xd4, +0xdc), which fits twice the rows (30 spells in 3 columns),
  and its own scroll arrows (+0xb0 = 1). The lists halved this way are remembered: in the touch look (auto) they get the pitch back.
  JobsMenuScrollBar::Draw (0x4187e4, 1.1.3 0xed30c, B59) is not drawn in a battle. Checked on 1.2.0 (jobs-all battle: Magic list,
  scrolling 12 rows down, the hand and arrows follow). 1.1.3: the classic band and pad moves were seen; the list itself was not driven
  (scripted key timing). Smoke 1.2.0 + 1.1.3 pass, autocheck 6/6.
- Owner 12-13 ("put the magic battle menus within the bottom part, like the older games"): the battle skill / item list moves into the
  bottom band (bl_to_band at JobsMenuListControl::Draw 0x3f4980: y = BAND_YI, h 109, pitch 21 = 5 rows, the game's own x / width /
  columns, no inner frame, own scroll arrows; the fields as built are kept per list and come back in the touch look). Its window
  (BattleMenuDraw 0x388740's DrawWindow(0, 56, 640, 216) at 0x38886c; 1.1.3 0x8e1b8 skill / 0x8e228 item) goes into the band with it, and
  DrawSkillInfoWindow (name + MP, description) is drawn translated to the top of the picture (push at its call 0x385580, pop at 0x385584;
  1.1.3 0x7fd5a / 0x7fd5e; B59). 1.2.0 checked on screen (Magic list, scrolled to the end, Item list, target pick after it); 1.1.3 smoke
  passes but the list was not opened in a scripted run (A on the command did not open it in story battle 156). Smoke both, autocheck 6/6.
- Owner 12-13 night (FF6 Pixel Remaster battle LAYOUT, FFD's own art), step 1: the band sits BAND_LIFT 20 units off the bottom (the
  battlefield does not move: g_field_shift follows bar_up only); [command CMD_W 112][enemy: the rest][party PARTY_W 380] (band_rects,
  band_left); the command list docks at the band's left (empty slot while waiting); the target list docks over the enemy window
  (dock_target); the docked list window / arrows use the list's own width; enemy count right-aligned; the party contents at pl + 12 in
  both modes. Skill / item list: band-wide from band_left; DrawSkillInfoWindow translated to sit directly above the band, its description
  window cut to one line (HELP_H 30: h at 0x387ec0, skill-name line off at 0x387ef8, description y at 0x387f30; 1.1.3 0x81f02 / 0x81f3a /
  0x81f66, B59 7c330b8). Step 2 open: action-name banner sized to its text, right-hand info window (actor / command / MP).
- FF6PR layout, target select (owner asked about the "random X button"): the game's all pill (ids -2 / -4) and side pill (-5 / -3) at y 233
  are not drawn in the controller look (btl_hidden_pill; hit rects kept, so X / Left / Right still tap them) and the X / d-pad badges are
  gone; promptbar.c draws one hint line above the target window instead (padui_target_hint: "X All" / "X Single" with the hand on the
  last "All" row, "<> Enemies" / "Allies"; position = ctrlui_target_hint_pos). Touch look unchanged.
- FF6PR step 2: the action-name banner (TopMessageDraw 0x387360 / 1.1.3 0x814b4) is sized to its text at its DrawWindow (0x3873b0 /
  0x814f0): text width (BattleClass+0x7c6d / 0x721d) + 22 for an icon (+0x7d74 / 0x7324), + 64, at least 160, centred, y 4. The MP cost
  column (owner yes): mp_column fills each skill row's count (row +0x14 / +0x10, the game draws it right-aligned in the row colour, so grey
  rows get a grey cost) with the base cost (GetMgcData = table [gc+0x343c0 / 0x31ff8] + id * 0x58 / 0x50; type +0x18 / +0x10 = 1 or 2,
  base +0x19 / +0x11) while the list is in the band, and -1 in the touch look; only when BattleClass+0x6e18 == 2 (skills). 3 columns fit.
  B60 (decomp e296085, b8da0c0). autocheck item tap-vs-off DIFFs since the main merge (W's b337030), reported to ORCH.
- FF6PR step 2, target select: a small info window above the party window's right end (target_info at 0x38555c, after the enemy window):
  the acting member's name (BTLACT +8) and "MP cur/max" (+0x38 / +0x34; 1.1.3 +0x34 / +0x30), DrawWindow + drawString nested calls.
- Owner 12-13 night ("add back in MP next to HP", picked labelled MP cur/max): party rows read name  HP cur/max  MP cur/max  gauge. The
  column DrawStrings move (pr_col: normal 0x38827c / 0x3882b4 / 0x3882e8 / 0x388330, target mode 0x387a64 / 0x387a9c / 0x387ad0 / 0x387b18;
  x = name + PR_*), "HP" / "MP" labels, the MP "/" and the MP max (member +0x1dc) are drawn with drawString; the gauge moves GAUGE_DX.
  1.1.3 sites pending (B).
- Owner 12-14 "Drop it" (the prompt bar's black band): in the controller look the hints are one small line at the bottom right straight over
  the picture (promptbar.c: clear canvas, outlined labels, ws_hint_h = 4 % of the height), above the window's bottom inset (g_ws_hint_inset,
  set per frame by main_sdl.c from the SDL safe area; [CORRECTED v0.1.5: the Android 5 % minimum for a "Game Assistant strip" is gone,
  the strip was our own window, BACKLOG #13]). Menu pages are centred in the
  full window again (ws_menu_off_px): moved up only as far as the hint line needs room below the page (none on desktop). Battle unchanged.
- Owner 12-14 ("push the characters further back", FF6PR): the party stands k units right in the controller look (B61: x = code literals,
  home 400 / 412 + slot * 12, step 376 / 400 + slot * 12). k puts the top member's sprite at 69.3 % of the picture width (W measured FF6PR:
  1330 of 1920) = 64 at 16:9, 55 at 4:3; FFD_PARTY_K overrides. Latched when a home x is written (g_party_k). Hooks: home 0x39b700 / 0x399f8c;
  step after the literal add where nothing joins (0x39a138, 0x391e08, 0x3a7904, 0x3a7b10, 0x390b64), ON the add where a join brings the
  stored home (0x3a3c24 / 2c, 0x3a591c / 24, 0x3a60a0 / a8, 0x3a5448, 0x3a4fcc w10) - B61's 0x3a3c30 / 0x3a4fd0 / 0x3a544c / 0x3a5928 /
  0x3a60ac are joins (double shift seen). 1.1.3: 0x91b3c, 0x89f0e, 0x97628 (B). OPEN: auto look flip mid-battle does not move the party
  (autocheck battle key-vs-on DIFF: the scripted battle starts before any input).
- Party shift on an auto look flip mid-battle (B c64e3c5): party_flip (each BattleDraw) moves the noted party BTLACTs by the difference
  while no object moves: home int +0x63c (1.1.3 +0x5ec), object (+0x648 / +0x5f8) home / current / move start / target x floats. autocheck 6/6.
- Owner 12-14 "yes to the classic item page buttons": Item page in the controller look = A Use, X Discard, no LB / RB modes (k_zone_buttons
  mode 3 keeps only Start = Organize). X runs item_discard_step: tap Discard (0x95), the game's OK on the focused item (its "Really discard"
  Yes / No follows), then tap Use (0x93) once the dialog is gone. Hint line "A Use  X Discard  B Back  = Organize". Touch look unchanged.
- Owner 12-14: battle command window labels at full size ("Black Magic"): CMD_W 124 (party min 396), docked battle list labels (command
  window, target list) left-aligned after the hand at cell left + 38 (textfit.c / textfit113.c, ctrlui_docked_cell by cell width), the
  text-fit room = to the cell's right - 10. Turn marker: new default turn_marker=auto (2): above the head in the controller look, side in
  the touch look (enhance.c tm_above / enhance113.c); Settings cycles Auto -> Side -> Above head.
- Owner 12-14 (turn marker "the way it is over Aigis, for everyone"): the tip sits 5 units above the acting sprite's real head top
  (ctrlui_actor_head_top, B: frame 0 of the object's current anim, its parts' rects in the paletted sheet, first opaque row; the sprite box
  sits 20 units above the anim point), fixed offset as fallback. Both engines (1.1.3 offsets from B; looked at on 1.2.0 only).
- Owner 12-14 (v0.1.4, from #6): touch gamepad default layout follows the screen shape (TouchLayout.defaultCentre; only while the
  layout has not been moved in the editor, new `placed` flag; old saves at the old default positions count as not moved). Wider than
  16:9: every control in the side strips outside the game's 16:9 box (left: L, Run, stick, menu; right: R, FF, A/B/X/Y, Start; shrunk
  to the strip, stick >= 75 %, others >= 75-80 %). 16:9: stick and diamond in the middle band (stick centre 40 %, diamond 19-56 %), menu
  and Start at the top between Run and FF. The first drag in the editor freezes the shown positions (TouchLayout.freeze). RP5-checked
  at 16:9 and emulated 19.5:9 / 20:9 / 21:9 (wm size): dialogue + name tag, target select (Allies pill), battle lists, field Item page.
  Not done: passing short taps on a control to a game target under it (ORCH (3), optional). 16:9 full-screen menus are still under the
  stick / diamond (no room; Auto hides the pad when a controller is used).
- Owner 12-14 (W find, 20:9): the controller look's battle skill / item list window (0x38886c) and DrawSkillInfoWindow's two windows
  (0x385580..0x385584) drew their fill past the frame to the screen edges (FillRect edge rule). Now g_band_nobleed around them
  (list: cleared at 0x3f4f8c after its rows, g_bl_nobleed), both engines. Checked 20:9: band, target list + info, banner-free, field
  menus (main, Item, Equipment) had no bleed.
- Owner 12-14 (5-member party, ORCH): target select's info window (acting member, MP) moved from above the party window's right end (it
  covered the lowest battler with 5 members) into the band's command slot, which target select leaves empty: name / "MP" / cur/max
  (ctrlui_hooks.c target_info, both engines). The battle bottom message box keeps its frame on the 16:9 box but its fill no longer bleeds
  to the screen edges in the controller look (g_bmsg_nofill around BottomMsgDraw: 1.2.0 0x38540c..0x385418, 1.1.3 0x7fcc4..0x7fcd0).
  Test fixture build/fixtures/party5 (local, not in git): `saveedit.py set build/fixtures/_party5/save.bin -o build/fixtures/party5/save.bin
  --level 0=60 --level 1=60 --level 2=60 --level 4=60 --level 5=60 --hp 1=90 --hp 2=1200 --hp 0=2500` (party Aigis, Dusk, Alba, Sol, Nacht),
  then `copy-slot ... 15 0`. Checked 16:9 / 4:3 / 20:9 both engines: 5 rows fit, turn markers, target over allies, 5th sprite clear of the band.
- Owner 12-14 (frame only; W: victory windows bleed at true 20:9): in battle, in the controller look, EVERY window's fill stops at its
  frame (the frame still reaches the 16:9 box): 1.2.0 enhance.c 0x3e1998 (DrawWindow) widens then calls the body with g_band_nobleed;
  1.1.3 btl_window_fill (FillRect called from DrawWindow 0xc2c10, lr 0xc2cc0 / 0xc2ce2) skips the edge rule. Full-screen fills keep it.
  Checked true 2400x1080 both engines: band, lists, help, target info, banner, message box, victory Gil/EXP + NEXT/EXP/AP, Received an
  item, game over (back to the title).
- v0.1.5 (owner 12-14, found in v0.1.4): on screens TALLER than 16:9 (16:10, 4:3-shaped windows; dy > 0) the battle skill / item list's
  window sat dy below its rows (rows above an empty window running off the bottom). The window's DrawWindow (0x38886c) runs inside
  BattleDraw's dy translate (order B) but was given BAND_YI (= BAND_Y + dy): now BAND_Y. Rows (lists, untranslated) keep BAND_YI. Checked
  2048x1536 / 1920x1200 / 2576x1449 / 1920x1080 / 4:3 (1.2.0, 3-spell + Item lists) and 2048x1536 / 2576x1449 (1.1.3).
- v0.1.5 BACKLOG #15 (owner 12-14 "touch UI with a controller, you can't move up or down"; ORCH option A): controller_ui=off ran no
  controller-UI hook (g_cui_on 0), so on touch-only pages (member pick, Config, Row) the pad moved the game's cursor or padui's outline
  but no hand. Now a pad / key press in off sets ctrlui_off_pad (ctrlui.c): 1.2.0 g_cui_on = mode != off || off_pad, 1.1.3
  cui113_poll installs / enables the hooks the same way; a touch / click clears it (touch-only off stays the original path).
  ctrlui_active() stays 0 (touch-look paths); padui pad_nav() lets the hand hooks run (list hand 0x3f4f8c and MainDraw hand 0x3d8c70
  moved before the ctrlui_active gate; rt_ctrlui off branch: member-pick row hand 0x3ae7fc follows +0x38, name column hand hidden).
  autocheck: offpad (hand moves) + offtouch (no hooks without pad input). Config: the game's own row hand still stays on its row.
- v0.1.5 BACKLOG #14 (ORCH option a): Android overlay hides A/B/X/Y in touch-look battles (padui_touch_battle -> TOUCH_INFO_FACEHIDE ->
  NativeTouch.isFaceHidden -> TouchPad.setFaceHidden); RP5 before/after shots sent to the owner. docs/TOUCH-CONTROLS.md.
- v0.1.5 BACKLOG #13 (RP5 bottom black strip, rows 1026-1079): NOT the Game Assistant (its identical layer is transparent over the
  original Square Enix app). Our window lacked FLAG_DRAWS_SYSTEM_BAR_BACKGROUNDS, so the DecorView painted a black legacy navigation-bar
  background over the 54 px bottom inset (bar hidden or not); it only showed because the touch overlay view makes our window draw over
  SDL's surface (experiment: no overlay -> no black). FfdActivity.onCreate now sets the flag + transparent bar colours, as the original
  app has it. RP5-verified in both looks. The 12-13 "Game Assistant" conclusion was wrong. Follow-up for ORCH: the Android 5 % minimum
  bottom inset (main_sdl.c hint_bottom_inset, wsaxis.h) was based on it: removed (ORCH 12-14), only the SDL safe area counts now.
- v0.1.5 (ORCH 12-14): the Android navigation bar sometimes came up at a launch and stayed (gesture handle over the picture, ~1 in 9 RP5
  runs). FfdActivity re-asserts immersive (hide systemBars, BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE) in onResume and on focus gain; SDL's
  handling stays. RP5: 10 launches (cold, HOME + relaunch, HOME + cold) nav layer 0 each; notification shade, Files app + Back: 0; a bottom
  swipe shows the bar, gone 5 s later. The Game Assistant panel return was not scripted (system overlay): manual check.
- v0.1.5 owner finding 6 (Windows, scaling=pixel, 3818x2032): the battle target hand sat below each battler (and moved with window size /
  fullscreen). With pixel scaling the canvas has dx and dy at once; DrawTargetCursor's hand then landed dy low (enemies and allies). ctrlui_hooks.c
  case 0x397850 lifts it by dy when dx > 0. Plain tall windows (dx 0) and fit scaling were right. Checked: 1.2.0 Sol / Diana / Glaive + enemies
  at 3818x2032 pixel vs 1920x1080 fit, 5 members, 1.1.3 allies pixel vs fit.
- v0.1.5 owner 12-14 (battle Item list, controller look): (a) owner: "centred on its own row, the hand next to it": the full-width
  "Equipment" header label stays centred and the hand on that row moves to 38 units before the label's start (ctrlui_head_note /
  ctrlui_head_hand_dx; 1.2.0 CTRLUI_PRE 0x3f4db0 note + 0x3f5018 DrawMoveCursor x, band lists only; 1.1.3 textfit113 hk_head 0xd04b0 note,
  hk_headhand at DrawMoveCursor 0xd0706 (r1 x, r6 list), gated on the list; 0xd067e is SetScissor, not the hand); (b) DrawSkillInfoWindow's two help windows have the band list's width (translate x
  band_left() at 0x385580, w 624+2dx at 0x387c00 / 0x387ec0; 1.1.3 0x81c1c / 0x81f02); not a double offset: they kept the game's 640;
  (c) items (BattleClass+0x6e18 != 2): the "MP cur" pair goes (0x387c7c / 0x387cb8; 1.1.3 0x81ca2 / 0x81cd8), spells keep it.
  Checked both engines at 16:9 2576x1449, 1.2.0 at 2048x1536 + 3818x2032 pixel; spell lists unchanged.
- v0.1.5 owner finding 7: battle Item > Equipment (the equipment change, BattleClass+0x6e18 == 5) has the same list pitch (42) as the skill (2)
  / item (3) lists, so bl_to_band docked it: its rows and hand sat under the game's own window. The band dock (0x3f4980) and the list window
  (0x38886c) now apply to states 2 and 3 only; a docked list reaching state 5 is restored. Both engines: equip, pick, Remove, back.
- v0.1.5 owner finding 9: the battle action-name banner's name sat high: the window is drawn 4 units off the top (y 4) but its icon and name
  stayed centred on the game's 0..32 window. Now the window draws at y 0 inside a translate by 4 pushed at its DrawWindow (0x3873b0, gfx =
  arg 1) and popped after the name's DrawString (0x3874a0; 1.1.3 0x815ac). Long names (w > 640) keep the game's banner, unchanged.
  Checked 2576x1449, 3818x2032 pixel, 2048x1536; 1.1.3 Fire.
- v0.1.5 owner finding 10 (battle equipment change, controller look; owner OK on the mock; both engines, 1.1.3 0x9f5fa / 0x9f656, hand index by call order): R-Hand /
  L-Hand label panels off (0x3ae044), the other hand's tab dim (SetColor 0x3ae098; current = EquipList+0xb0), list inner frame off (+0xac 0
  in states 4/5); LB / RB glyphs beside the tab window (promptbar.c, padui_equip_glyphs), LB / RB tap the OTHER tab (padui equip_change; the
  battle L/R queue handler steps aside in states 4/5). Offsets CUI_BATTLE_EQLIST (0x6e68 / 0x6424), CUI_EQLIST_HAND (0xb0 / 0x98) from B.
  Also (B's lead): after an equip from a scrolled list, padui's focus cell 0 went out of view (the game restores the scroll a tick later):
  a focused cell out of view for 4 idle ticks is re-picked (default_focus).
- v0.1.5 B69 (2): the chapter prompt between scenarios (MoveConnectCertify, "Next chapter / Save") loses its JobsMenuListControl row frames
  in the controller look (0x3f4c08 / 0x3f4d6c gate: padui_rowless_list). Shot: --map 1400:9:1:1:0:0 (B70). 1.2.0 checked; 1.1.3 shares the
  code path (not reached headless). B69 (1) world-map viewer: first mock rejected by the owner (12-14); redo as style-A windows (patch of
  mock 1 in M's scratchpad wmv-mock1.patch, not committed).
- v0.1.5 B69 (1) world-map viewer, controller look (owner OK on mock 2, 12-14), both engines: the right panel = two style-A windows from
  the map's right edge to the screen edge (DrawWorldMap's DrawWindow 0x40fc78 / 1.1.3 0xe66cc, run from enhance113 hk_wm_panel: one hook
  per pc): a tab window (y 0..44) with the Town / Dungeon tabs frameless, the other tab's label grey (JobsMenuButton +0x74 / 1.1.3 +0x68),
  LB / RB glyphs at its ends (padui_equip_glyphs); the list window (44..320) with the place list laid out inside it every frame
  (wm_layout in MenuWidget::Draw: one column, names left after the game's hand, 8 rows), row frames + inner frame + the drag bar off, the
  small down arrow (+0xb0) below the rows (0x3f5118, float y). The enhance gap strip is not drawn in this look. Hints paired (fa5ff0c).
  Real names: scenario 11's world map (`--map 1350:1:180:72:0:11 --field-mode 1700:0x30007`; 1.1.3 `--mode`). Found: on 1.1.3 the
  headless LB / RB tab tap does not switch lists, with or without this change (pre-existing, reported to ORCH).
- v0.1.5 (owner 12-14): the target-select hint's D-pad shows the arm to press now: targeting enemies "Allies" with Right lit, targeting
  allies "Enemies" with Left lit (mirrored in a back attack; padui_target_side_dir from the side pill -5 / -3). New glyphs OVG_DPAD_L / _R
  (one arm lit; keyboard: an arrow keycap). No side pill (a one-side target) = no side hint, as before. Host + padui: both engines.
- v0.1.5 (owner 12-14, "replace Change with Row"): command-ability 4's name pointer (record +0, GameClass+0x343e8 stride 0x30 / 1.1.3
  +0x32010 stride 0x28; B) is pointed at the game's own system_message 457 each tick (padui_tick, every look; reloads re-patched), only where
  the game's word means "change": en Change -> Row, es Cambiar -> Fila, ja チェンジ -> 整列, ko 체인지 -> 정렬; fr "Position" and zh 换列 / 換列
  already say row and stay. Also changes the name where the Status / Magic pages read the record. No battle help line for commands (B).
- v0.1.5 owner finding 15 (battle results, controller look; owner OK on the mock, moved left at their request), both engines:
  BattleScaduleWinDraw 0x3888a8 / 1.1.3 0x82750 (B): the two windows as one group at the band's left margin (band_left(), clear of the
  party sprites at 16:9, 4:3, 21:9, 32:9 and 3818x2032 pixel), each sized to its rows (top: 2 or 3 rows by the AP won +0x7e0c / 0x73b4,
  h 20(k-1)+32; table: rows = the last row drawn, h 20n+32), 8 apart, no edge bleed; labels / names at x + 16 (the game's x | 16 breaks
  for a negative x); "NEXT" (480) right before "EXP" (478) so the header reads "NEXT EXP" over the to-next column; the band's empty enemy
  window is hidden while BattleClass+0x6dfc == 3 (results up; the game draws no command menu then). 1.1.3: k_pre rows with B's stack-slot
  maps; the Gil label's y is read before the row-y site (66 -> 56 in the case). Shot: FFD_CANVAS=pixel@1600 scene.sh ... 3818x2032 party5
  --battle 1700:2 --btl-win 2200:1 --shot 3000 (1.1.3: world-strong, --battle 3600:2, Y = AUTO at 4800, shot 6200).
- v0.1.5 B74 (12-14): on 1.1.3 LB / RB in the world-map viewer never switched Town / Dungeon (taps too, whenever any widescreen / pixel /
  zoom hook ran): enhance113.c hk_wm_places re-called CreateWorldMapPlaceList(this, tab) with 1 argument, so the tab was dropped and Town
  was rebuilt. 2 arguments now (B found it reading our source; M had logged the result reaching ExecWorldMap). Checked: RB -> Dungeon, LB -> Town.
- v0.1.5 owner finding 12 (the chapter prompt between scenarios, controller look), both engines: DrawConnectCertify 0x3b5dd4 / 1.1.3
  0xa495c. The choice list ("Next chapter / Save", 48 pitch in a 100-high window) gets pitch 32 (+0xd4, text +0xdc 16) and its window
  sized to the rows (n * 32 + 4, equal margins, measured ±1 unit), its foot 4 above the message window; the message (DrawStringR at 111, 304,
  top-left) is centred in its window (320, 338, left + vcentre anchor with W's padui_centre_text). Grey box edges at the far left of the
  owner's shot: not reproduced on the Mac (16:9, 4:3, 3818x2032 pixel); asked for the shot.
- v0.1.5 B69 leftovers (from W's queue, 12-14), controller look, both engines: the save / load slots lose their DrawEdge frame (DrawSaveSlot
  0x3eec60 / 1.1.3 0xcbfb2, y w2) and the drag bar (DrawWidget's DrawScrollBar 0x4062a8, ctrlui_w.c: the save list branch) for the small
  up / down arrows (scroll w2, content w3, view w4); DrawJob's grid cell frames off (0x40ad74 / 0xe28aa); the config slider's track frame off
  (JobsMenuHolizontalBar 0x418bd8 / 0xed742); the field Item / Magic target pick: the member list's own window off (JobsMenuItemListControl
  0x3f61b0 / 1.1.3 0xd1616 + 0xd15da, gated on the pick widget MenuClass+0xc18) and walk W9's unlit row frames now on 1.1.3 too (0x9fd46).
  Checks: the Item page list has no DrawItem boxes in the controller look already (0x40ca10 hook made no visible change: dropped). Left as is:
  the config page's row / column lines (not DrawEdge; not in the brief), the main menu / Job member rows' frames, the lit target row frame.
- v0.1.5 owner finding 19 (12-14), the Job page's choice box (Change jobs / Max JLV up), controller look, both engines: layout records 0x43 /
  0x45 / 0x46 patched while the Job page (menu mode 1) is up (cmdlay_jobpop, pristine copy restored otherwise): the box on the grid window's
  top (160) and right edge (640), 2 rows of 32 with 4 above / below, width per language (176; fr 232), labels left-anchored 40 into the box
  (record anchor byte +15 = 0x11), the hand 34 before them (DrawCursor 0x40b794 / 1.1.3 0xe2da2). Record format (DrawLayoutData 0x3e8c40):
  +3 text id, +5 x, +7 y, +11 w, +13 h (BE16), +15 anchor. Also (ORCH): the field target pick's X hint reads "Single" while All is on
  (MenuClass+0x2b4, both engines), "All" otherwise, as in battle.
- v0.1.5 owner finding 20 (12-14), member lists in the controller look (main menu, Job, Row, Item / Magic pick), both engines: no member
  band frames (JobsMenuMemberInfoItem row DrawBorderWindow 0x3ae8b4 off in every list; 1.1.3 already skips 0x9fd46), no list inner window
  (0x3f61b0 when the widget is MenuClass+0xc10 or +0xc18, padui_pick_widget), no portrait boxes (DrawMemberInfo DrawWindowFrame 0x3ef724 /
  0x3ef754, 1.1.3 0xcc70a / 0xcc742, y off screen). Empty slots draw nothing. The back row still reads: the game shifts the sprite right.
- v0.1.5 owner finding 21 (12-14, option A): with Pixel-perfect on, the Window size / Resolution row says what the game picture becomes
  when the whole-number scale rounds it: "1920 x 1080 → 1280 x 768 (adjusted for pixel perfect)" (640k x 384k, k = floor(min(W/640,
  H/384)) of the drawable size, back in the row's units on HiDPI); no note at an exact fit; "(too small for pixel perfect)" when k < 2.
  A long value steps its font down (to 0.6x at most) to stay between < and >. host/settings_ui.c, all platforms.
  12-17 (v0.6.1): the size after the arrow comes from the window's real pixel density (settings_host_t.pixel_density), not from the saved width:
  a window fitted to a smaller display, maximised or resized with the menu open showed a wrong picture size (M, Mac: drawn 3x, row "-> 1280 x 768").
- v0.6.1 (12-17) battle target hand: BattleDraw's window block is drawn dy lower (order B), DrawTargetCursor inside it, the battlefield is not. The
  hand is taken back by exactly what is pushed (rt_ui_pushed) in both looks and every window shape: ctrlui_hooks.c target_hand. With controller_ui=off
  those hooks used to run only with a pad in use; now also while the picture has a margin above and below (ctrlui.c ctrlui_off_shift).
- v0.6.1 Item page, touch look: the layout records 0x93 / 0x95 (Use / Discard) go dy lower like Organize / Back (cmdlay.c cmdlay_itempills).
- v0.1.5 B75 shared edges (12-14, controller look, both engines): (2) the Yes / No / DIVERGE / inn / Moogle list's right edge = the
  message window's (StartMessageSelect x = right - (w + 4); 1.2.0 enhance.c 0x3c4abc, 1.1.3 0xae27c), (3) the money window starts at
  the message window's left (DrawMoneyWindow 0x3ca9f8 / 0x3caa40, 1.1.3 0xb2422 / 0xb2456), (4) battle name tab: not drawn in the
  controller look since #11 P4, nothing to do, (5) the spoils list window spans its header (BattleResultDraw 0x385678 -> 0, 640;
  1.1.3 0x7fe64). Checked 4:3 / 16:9 / 3440x1440 on 1.2.0; 1.1.3 by smoke (no 1.1.3 inn / drop fixture).
- v0.2.0 owner finding 22b (12-14), the Magic page's type list in the controller look, both engines: "[hand] White Magic [E]". The names
  move 16 left (DrawMagic label DrawString 0x40d8a4 / 1.1.3 0xe4770, via textfit113's hk_magic), the equipped E (DrawIcon id 0x92,
  0x40d950 / 0xe4750) follows its name at 0.75 scale through a push / translate / scale / pop (0x40d954 / 0xe4754; cui_gfx_scale =
  MtxGraphics3D::Scale 0x3717c4 / 1.1.3 0x72710). B76 sites. en / fr checked.
- v0.2.0 owner 22b follow-up + 22a (Magic page, 12-14): the type list's hand 4 right (DrawCursor 0x40d9ac / 1.1.3 0xe47c0), names at
  E_SLOT 12 so the hand sits inside the frame; the spell grid (hand 0x40d36c, circles 0x40d2b0 / 0xe42f8, names 0x40d334 / 0xe4350)
  4 right; both lists' rows 4 lower (first row ~8 below the frame top, B72).
- v0.2.0 owner finding 22a (12-14): ONE list top inset, 16 units from a list window's top edge to its first row's text box (= the side
  inset; B72 M4), controller look, both engines: Magic grid + type list (MG_DY 6), Item / Equipment candidates / Ability right list /
  shop buy + sell (B78: the first-row y from the layout record, + 4: 1.2.0 0x40c4c4 0x40e3bc 0x40b9bc 0x4087cc 0x409270; 1.1.3 0xe36c6
  r0, 0xe4faa [sp+0x7c], 0xe2f38 [sp+0x84], 0xe08b4 [sp+0x5c], 0xe121e [sp+0x74]). Ink gap 9.5 units everywhere (the font's cap sits
  6.5 below its box). Battle lists unchanged (docked, fill their windows).
- v0.2.0 owner finding 24 (12-14), inn / shop talk / DIVERGE / Moogle, controller look, both engines: the Yes / No list at the classic
  pitch 32 (StartMessageSelect's widget after it is filled, 0x3c4bf4 / 1.1.3 0xae398 r1: pitch, text dy 20, h = 32 n + 8, bottom kept),
  the Gil window sized to its text + 16 each side (min 80), the text right-aligned 16 in (DrawMoneyWindow), the field message's first
  line 6 higher = the list top inset (DrawMessageText 0x3c54bc w21 / 0xaeb4c r4). Also fixed: the 1.1.3 B75 Yes / No x hook compared
  the address, not the offset (never ran).
- v0.2.0 owner finding 23 (12-14, approved), the spoils after a battle, controller look, both engines: one block at the menus' left edge
  (x 0, no edge bleed), y 40 like the results: header 32 high, the list sharing its edge, sized to its rows (pitch 32, LIST_TOP 16,
  icon + name 16 in, count right-aligned 16 in). Rows per column from the party window's top (4 at 16:9, 5 at 3818 pixel, 6 at 4:3);
  past that a second column (200 wide each, block 400, clear of the sprites); past two columns a small down arrow and A shows the rest
  (IsBtlWait 0x3848b0 / 1.1.3 0x7f402: ticks = 8 keeps waiting once), the next A closes. Sites B80 (1.1.3 0x7fe0e 0x7fe42 0x7fe64
  0x7ff14 0x7ff3e 0x7ff58). Real 1.1.3 drop shot taken (B77 pokes).
- v0.2.0 #16 (owner 12-14): controller-look menu pages sit evenly between the window top and the hint text (wsaxis.h ws_menu_off_px;
  16:9 17 / 17 units, 3818 pixel 28 / 28; was 25 / 10), both engines (shared header); touch / hit mapping follows the same offset.
  The battle results move to the menus' left edge (RES_X 0, no edge bleed), lined up with the spoils block. B72 §9 M1 values updated.
- v0.2.0 #16 (M, U17 world-map viewer): wider than 16:9 (B 2400x1080, D 3818x2032) the controller look's Town / Dungeon tab window bled a
  frameless blue band out to the screen edge: enhance.c turns the edge bleed off only for the game's own panel call (lr 0x40fc7c), and the
  tab window is a nested DrawWindow from the 0x40fc78 hook. The hook now sets g_band_nobleed around it. 1.1.3 was already right (hk_wm_panel
  sets it before cui113_pre_at). Measured: tab right = list right at A..E on 1.2.0, and 1.1.3 B equals 1.2.0 B.
- tools/enhance/uimeasure.py (#16 measuring aid, Pillow + numpy): finds the classic windows in a shot (frame line next to window blue; a
  canvas edge counts as a line), reports their edges, margins, text rows (top, baseline, left inset, centring) and the hand, in units for a
  B72 §9 shape. Two windows with a shared edge measure gap 0 to ~1 unit (each draws its line inside its own rect). Hand detection is a
  guess (first wide segment): read text-row lefts with that in mind.
- v0.2.0 #16 (M, F2 inn / shop Gil window, finding 24 follow-up): measured ink 16 units from the left edge but 20 from the right at all five
  shapes: the string width ends with the last glyph's advance (~4 units past the ink). MONEY_SLACK 4 comes off the width and the right
  anchor (enhance.c 0x3ca9f8 / 0x3caa40, enhance113.c hk_money_win): both sides 16 now (text centred within 0.8 units at A..E), 1.1.3 A the same.
- v0.2.0 #16 (owner option 3, 12-14): the evened menu pages (058d449) cut the sub-page title window's top frame at 16:9 and wider (title
  at y -20 landed ~3.3 units above the screen). padui_title_y(): the title (padui.c TT_Y and the member pick's cmdlay.c PK_TY) moves down
  so its top is >= 4 units on screen; the page stays. Member pick capped at y -15 (its panel starts at 15): at A / B it shares the panel's
  edge. Measured both engines: title top A / B 4.6 (member pick 1.8), C 4.3, D 7.4, E unchanged; gap to the page ~7 at A / B (14 elsewhere).
- v0.2.0 #16 (M, B6 action banner): the contents sat 1.4..3.9 units left of the banner's centre (Potion, Counter; Goblin Punch 3.9): the
  game centres by its own width measure, wider than the drawn glyphs. New sites 0x387450 (DrawIcon; 1.1.3 0x8156c, soft-float x r3) and
  0x38749c (DrawString; 1.1.3 0x815a8): the name is drawn left-anchored at the wanted centre with padui_centre_text (drawn-width
  centring), the icon placed so icon + 2 + drawn name are centred on 320 (counted from the icon's drawn edge, 2 units in); the drawn width
  is read back at 0x3874a0. Measured: Potion -0.1..+0.18 at A..E, Goblin Punch 0.0, Counter +0.7; 1.1.3 A same as 1.2.0 (before the edge tweak).
- v0.2.0 #16 (M, F1 name tag): the speaker name sat 0.7..2.3 units left of its tag's centre (game width measure). Controller look: drawn
  left-anchored at the same centre with padui_centre_text (1.2.0 enhance.c 0x3c5398 + new 0x3c539c; 1.1.3 enhance113.c 0xaea30 / 0xaea34
  observe). Measured +0.3..+0.7 at A..E; 1.1.3 E +0.5 (same as 1.2.0).
- v0.2.0 #16 (owner via ORCH 12-14): the battle skill / item help window shares its edge with the list (translate at 0x385580 lost its -2;
  was ~2 units above). §9 B3 / B4 get M2 = 0. Measured 1.2.0 A..E: help bottom to list top = the double-line reading of a shared edge
  (0.4..1.1), same as name tab to help. Shared code (ctrlui_hooks.c) for 1.1.3; not shot there.
- v0.2.0 #16 (owner 12-14, "match the menus"): controller look, field message text 16 units in from the box (was 42: x 122 in the 80..560
  box). Left lines -26, right-aligned +26, centred unchanged; wrap width unchanged, so the same line breaks in every language (checked en
  2- / 3-line with and without a name tag, ja, es: every line moved exactly 26, same count and baselines). Name tag left = box left still
  (B75); next-page arrow and hint pills unchanged. 1.2.0 enhance.c 0x3c5590 / 0x3c563c (typed line); 1.1.3 enhance113.c 0xaec32 /
  0xaeca6 (new hook). Measured 15.6..16.4 at A and E, both engines, mid-typing too.
- v0.2.0 #16 (owner via ORCH 12-14): the battle skill / item list rows start from the band window's own left at every shape (bl_to_band:
  item x = game x + band_left, was + band_left + dx = the 4:3 position): label 34.7..36.2 from the frame at A..E and 3818 pixel (was 57..80
  at 16:9 and wider). The centred "Equipment" header moves dx right with it (0x3f4db0; 1.1.3 textfit113 hk_head) so it keeps its place
  relative to the window (it sits ~18 left of the window centre at every shape, as before at 4:3). Touch follows the item x. 1.1.3 A = 1.2.0 A.
- v0.2.0 #16 (M, B5): the battle equipment change's LB / RB pills ignored the battle's vertical offset (BAND_YI's cui_ws_dy): at 1920x1200
  RB sat on the header's top edge, at 4:3 above the window. padui_equip_glyphs adds it: RB centred in the header at A, C, E. Shared code
  (padui.c). Open (owner pick asked): LB is cut at the screen's left at C / E (it lives in the 16:9 margin), rows at the 4:3 x at 16:9.
- v0.2.0 #16 (owner 12-14, B5 battle equipment change): the LB / RB pills sit inside the slot header at both ends, 8 units in from the
  window's ends (padui_equip_glyphs, window -dx .. 640 + dx), "R-Hand" moves right to clear LB (EQ_HDR_IN 22), and the header and the
  candidate list start with their windows at every shape (item x - dx, written each frame from the game's own x; hit tests read it).
  Site: 1.2.0 BattleMenuDraw's inlined equip-change draw 0x3887fc (DrawBattleMenuEquipChange 0x39684c is not what the game calls),
  1.1.3 DrawBattleMenuEquipChange 0x8e2ba (this = [sp+0x18]). Offsets CUI_BATTLE_6E70 (0x6e70 / 0x6428), CUI_EQMENU_W (0x190 / 0x104).
  Checked 1.2.0 A..E, 1.1.3 A and E (1.1.3 starts on Dusk: empty hands, same layout).
- v0.2.0 #16 hand rule (owner 12-14, spacing A: text 32 in, hand 22 before it; ink: label 33.5 from the frame, hand-left -> label-left
  27.7), battle lists: band lists' rows 2 left (BL_HAND_IN), the equip change's candidate labels 4 left and its hand 4 right (EQ_LIST_IN,
  ctrlui_hand_dx at DrawMoveCursor 0x3f5018 / 1.1.3 textfit113 hk_headhand; the list noted at 0x3f4980 in battle states 4 / 5).
  Measured A..E: B3 34.0..34.2 / 27.8..28.1, B4 32.7..33.2 / 29.0..29.2 (potion icon ink), B5 32.7..33.3 / 26.6..27.3.
- v0.2.0 #16 (owner 12-14, B5 swap): the battle equipment change's header shows [LB] L-Hand <item> on the left half and [RB] R-Hand <item>
  on the right, each group (pill + 8 + label + 10 + icon + 22 + name) centred in its half of the header window (-dx .. 640 + dx) by drawn
  widths (labels drawn with padui_centre_text, names = game width x the labels' drawn / game ratio, last frame's). Sites 1.2.0
  JobsMenuEquipList::Draw 0x3ae0d8 / 0x3ae0dc (label), 0x3ae1a8 / 0x3ae288 (icons), 0x3ae1ec / 0x3ae2f0 (names); 1.1.3 0x9f6b4 / 0x9f6b8,
  0x9f79e and 0x9f7f6 (one loop: rows by r6 0x58 / 0x59). Controller look only. LB = L-Hand, RB = R-Hand (padui taps that hand's half);
  touch: TouchUp's hand index (0x3ade50 / 1.1.3 0x9f458) is the tapped half (left = L-Hand), so a tap selects the tab it lands on. Slot
  order, cursor and equipping unchanged (hand 0 = right internally). Tested both engines at 16:9: LB, RB, a tap on each half; autocheck 8/8.
- v0.2.0 #16 hand rule, docked battle lists (command window B1 / B6, target list B2): rows DOCK_IN 6 left of the window (list x - 6, its
  window drawn at local 6), hand DOCK_HAND 5 nearer the label (ctrlui_hand_dx). Measured A..E: label 33.7..34.6, hand -> label 26.6..29.2
  (was 39.8..40.6 / 31.6..34.0). Shared code; 1.1.3 checked with the batch.
- v0.2.0 #16 hand rule, U17 world-map viewer list: place list WM_IN 15 left (and 30 wider, so its centre / scroll arrow stay), hand
  WM_HAND 8 back right (ctrlui_hand_dx). Measured A..E: label 33.4..33.8, hand -> label 27.4..27.8 (was 48.7 / 35.9).
- v0.2.0 #16 hand rule, U13 Job choice box (cmdlay_jobpop): label slot JP_TX 40 -> 33 and the box 7 narrower (en 169, fr 225; the hand
  follows the label). Measured C / E (and B, D): label 33.6..33.8, hand -> label 27.4..27.8; A by eye (the tool loses the box over the grid).
- v0.2.0 #16 hand rule, U7 Magic page: spell grid circles / names MG_DX 4 -> 0, its hand MG_DX_HAND 1; type list names E_SLOT 12 -> 22,
  hand E_HAND 4 -> 0 (the E follows the name). Measured grid A..E: label 33.8..34.0, hand -> label 27.8..28.1 (was 37.7 / 28.8); type
  list A / E: 33.4 / 27.0..27.2 (was 43.4 / 33.1).
- v0.2.0 #16 hand rule, main menu command window (W's U1, done by M): CMD_PAD_L 49 -> 34 (CMD_X 409; the window 15 narrower, the party
  list 15 wider), hand x - 26 (1.1.3 - 28; was - 22), Time / Gil values 15 right to keep their room. Measured 1.2.0 A / C / E: label
  33.8..34.1, hand -> label 27.7..28.4 (was 48.7 / 23.8); 1.1.3 A 33.8 / 27.7. A tap on a command row still opens it. F4 (chapter choice)
  left at 35.0..35.2 / 27.8..28.3: rows and frame come from one widget, 1.5 units over target.
- v0.2.0 #16 hand rule, F4 chapter prompt (owner via ORCH 12-15): the choice list's own frame off (+0xac 0), its rows CC_IN 2 left, the
  window drawn at local CC_IN from JobsMenuListControl::Draw entry 0x3f4980 (as the docked battle lists), so the frame stays at 571 - w.
  1.1.3 hand +1 (ctrlui_hand_dx). Measured 1.2.0 A..E 33.0..33.2 / 27.8..28.2, 1.1.3 A 33.1 / 28.1 (was 35.2 / 28.1); a tap on Save
  selects it on both engines; autocheck 8/8.
- v0.2.0 #16 hand rule, member-portrait lists (owner 12-15, mock approved): hand-left -> portrait-left 27.7. JobsMenuMemberInfoItem::Draw
  look 0 (DrawMemberInfo: main menu party + member pick U2, Row U3): portrait record 0x16 MI_PORTRAIT 9 right (DrawLayoutData 0x3ef774 /
  1.1.3 0xcc760, only between the item's DrawMemberInfo call 0x3ae904 / 0x9fd92 and its return), hand unchanged. Looks 1 / 2 (Sub / Sub2:
  Magic / Item target pick U8): the row hand (DrawCursor tail call, x set at 0x3ae9bc; hooked 0x3ae9c0 / 1.1.3 0x9fe6a, look read at the
  +0xb8 test 0x3ae9a8 / 0x9fe30) MI_HAND 7 right (1.1.3 5). Measured A: 1.2.0 U2 / U3 / U8 27.7; 1.1.3 U8 27.7, U2 27.0. Pad: Status pick
  Down + A opens Dusk. Autocheck 8/8.
- v0.3.0 review nits (M, 12-15): N7 gl1_grey_capture takes only an untextured draw (B5 / U3 / U7 / U13 shots pixel-identical); N8
  row_command_name remembers the pointer it wrote and follows the string table if it moves (the language itself only changes at a
  restart); N9 TouchPad.setFaceHidden releases only A/B/X/Y (RP5: d-pad held on the field into a touch-look battle stays held until
  released). N6 (report): RP5 cold start, edgefill tables ready 1767 ms into their thread (~2.4 s after process start), title menu
  ~10.8 s later.
- v0.3.0 issue #9 (TiredTeddybear; cause B94, docs/decomp/ISSUE9-BACKATTACK-PARTY-B94.md): in a back attack the controller look's party
  shift (party_k, owner 12-14) moved the party LEFT (the actor pass is mirrored, x = 490 - x), off screen. party_k() is 0 in a back attack
  (BattleClass+0x7de8 bit 2, 1.1.3 +0x7390), as the enemies' en_shift_for; party_flip follows. --force-back, party5, both engines at
  1920x1080, 2560x1080, 2048x1536, 1600x900: every member on screen; front battles pixel-identical to before. Autocheck 8/8.
- v0.3.0 owner playtest 12-15 (U8 / U5, controller look): the field target pick (MenuClass+0xc18, Magic and Item) without the left All
  column (item id 1 off screen; X All in the hint bar still works) and its members stacked at the row pitch with no empty-slot gap,
  centred vertically in the 250-high list view and horizontally in the window (list x TP_LX 77). Layout only (ctrlui_hooks.c tp_layout,
  from MenuWidget::Draw 0x4138e4 / 1.1.3 0xe93ae): every row keeps its slot index; CalcTouchIndex hit-tests each row's own rect, so touch
  follows; empty rows out of view. Checked: middle and end gaps, pad Down skips to the next member and A casts on it (1.2.0 + 1.1.3),
  touch on a moved row hits its member, X All heals all; A..E; restored in the touch look. Fixtures build/fixtures/gapmid, gapend.
- v0.3.0 owner 2nd look (12-15) on the target picks: members stay in their own slot rows (an empty slot leaves its row empty, as the main
  menu); only the All column removed and the group centred (list x TP_LX 77). The game's cursor skips empty slots: checked gapmid / gapend
  on 1.2.0 and 1.1.3 (Up from the first wraps to the last member, Down wraps to the first, A casts on it, a tap on an empty row does
  nothing, a tap on a member's row hits it, X All heals all). Replaces the stacked layout of 0f96afb.
- TEST FFD_GPU_WAIT=1 (gl1.cpp, 12-15): wait for each frame's GPU work after Submit, so the window host's FFD_SLOW "gpu" phase holds the
  GPU execution time (Metal / Vulkan run asynchronously otherwise). Used for the owner's "towns not smooth with xbrz4x" report: at 3840x2160
  zoom 1.5 the 4x map tile sheets (2048x2048 per sheet, full-screen layers) cost ~3-5 ms GPU still and double the walking p95 (20-24 ms vs
  ~11 with tiles unscaled); no per-frame re-upscale / upload, same draw count. Fix options with ORCH (M-HANDOFF-1215a).
- v0.3.0 (12-15) owner "towns not 60 fps smooth with xbrz4x" (RTX 5080, 4K): the map-layer render targets (gl1 step 1b) were RE-CREATED
  several times per frame while walking: the scissor box's extent flips by a canvas unit with the sub-unit scroll offset (4608x5184 vs
  4608x5192 at xbrz4x zoom 1.5), and the one shared layer depth buffer flipped between the two layers' sizes (town500: 325 target + 428
  depth re-creations in 200 walking frames; each a ~95 MB allocation + zero fill). Fix: layer size rounded up to 16 canvas units, one depth
  buffer per size in use (dropped after 120 unused frames). Pixel-identical (town shots walking, zoom 1.5 / off, autocheck 8/8). Mac 4K
  GPU (FFD_GPU_WAIT): walking p95 20-24 -> 14-15 ms; still ~3-4 ms above upscale off on this Mac = shading the layers at 4x (inherent).
- v0.5.0 (12-15) Android game icon (owner; never shipped: from the player's own files). The import keeps split_config.xhdpi.apk for the icon
  only (android_stage: picker; installed_stage: the one-button import links it when the installed game has it); import_icon checks the
  SHA-256 (B, gameicon.h). gameicon_apply on Android: FfdActivity.setGameIcon = setTaskDescription (recents / task switcher). After an import
  that wrote the icon, a one-time offer (marker <data>/.shortcut-offered) "Add a home-screen shortcut" -> FfdActivity.pinGameShortcut
  (ShortcutManager.requestPinShortcut, 72 -> 192 nearest, intent = FfdActivity MAIN/LAUNCHER so it survives app updates); also
  F1 > Game > Home-screen shortcut... (Android, icon present). RP5 (cov app, one-button import from the installed Play game): icon extracted
  (hash ok), offer shown once, recents icon set. The RP5's launcher (com.radikal.gamelauncher) has no pinned shortcuts: the row says so;
  the pinned shortcut itself is untested on a launcher that supports it (stock / Pixel / Nova).
- v0.5.0 (12-15, M) smoothness sources (B98; W owns the timing): src/runtime/interp_more.c (both engines; 1.1.3 links its own copy:
  src/v113/CMakeLists.txt, else it calls the 1.2.0 copy whose render counter never moves). Generic per-step snapshot + blend with
  per-value snap thresholds and guard values (a changed guard snaps its group); reads interp_core_alpha(); restored from
  interp_core_render_end. Sources: battle sprites (13 MtxObjCtrl drawn x/y 1.2.0 +0xb8/+0xbc, 1.1.3 +0x98/+0x9c; guards flip and
  hit-shake offset; snap > 64 px) at BattleSceneDraw (0x384fd8 / 0x7f8e8); fades at 16x (counter*16 + fraction over duration*16, the
  game's own integer formula) at FieldClass::DrawFade (0x3c5f60 / 0xaf4dc, plain fades only) and BattleClass::ScreenEffectDraw
  (0x387204 / 0x8133c); field chara height z +0x14 and y offset +0x38, world-map tilt +0xfa00 / zoom +0xfa14 (1.1.3 +0xd6b4 / +0xd6c8,
  view +0xaf0 / +0xa5c) at SceneDraw. Checked: battle entry slide moves every 60 Hz frame on both engines (sheets
  build/sheets/smooth-battle-slide*.png), field fade counter blended, smoothing off writes nothing (0 interp+ lines), autocheck 8/8.
  Not yet exercised: height z (jump / stairs), world-map tilt / zoom, battle ScreenEffect flashes. Not done yet: damage numbers /
  effect anchors, menu list scroll / page slide, battle intro zoom, particles.
- v0.5.0 (12-15, M) smoothness: the battle intro (1.2.0): generator INTERP_PRE (instruction hooks, `if (g_interp_on) rt_interp_pre`)
  at DrawBtlBg 0x386dcc (s0 = 10 - ctr: the bg zoom) / 0x386e18 (w8 = ctr*128/10: the bg alpha) and BattleSceneDraw 0x385054 (w1 = the
  white overlay alpha), all from the counter +0x6df0 blended at its first use in a render (interp_more_note / _value: the entry hook of
  BattleSceneDraw runs after the inner draw when enhance.c wraps it). Checked: three consecutive frames all differ with smoothing on,
  pairs with it off (build/sheets/smooth-battle-intro.png); autocheck 8/8. 1.1.3: needs a VFP register write from a g32 hook (to do).
  1.1.3 (same day): soft-float, so g32 call hooks set r0 right after the runtime calls: DrawBtlBg 0x80eaa (r0 = i2f(10 - ctr)),
  0x80ee8 (ctr*128/10), BattleSceneDraw 0x7f950 ((10 - ctr)*255/10); state +0x63c4, counter +0x63cc (read from the ELF literals).
  Checked like 1.2.0 (build/sheets/smooth-battle-intro-113.png).
- v0.5.0 (12-15, M) owner bug: walk-ins cut at the old screen edge (0-1700 snow village, zoom 1.5). FieldClass::DrawChara's split draw
  (a chara half in deep snow / grass: top solid, feet see-through) calls SetScissor(gfx, 0, y, 640, h) = the original screen; on a wide
  view it now spans the wide frame (order B: the view's height): 1.2.0 ENHANCE_PRE 0x3c068c / 0x3c06f0 (enhance.c rt_enhance_pre),
  1.1.3 call hooks 0xab672 / 0xab6d8 (enhance113.c hk_chara_scissor; bl SetScissor through the veneer 0x10450c). Found with
  FFD_DRAWBOX=1 (sc 60 .. 1860 at 1920). entrance.h untouched. Sheet build/sheets/walkin-edge-cut.png; autocheck 10/10.
- v0.5.0 N1 (12-15, M, Fable review 12-15b): the deep-snow / grass split draw at TALL views (16:10, 4:3, tall pixel-perfect): the
  see-through feet half (y = split line, h = 384 - split) still ended at y 384, so feet in the bottom strip were cut. Both halves now get
  h += dy; only the solid top (y 0) moves up by dy. 1.2.0 enhance.c rt_enhance_pre, 1.1.3 enhance113.c hk_chara_scissor. FFD_DRAWBOX on
  0-1700 (zoom 1.5), both engines identical: 4:3 1440x1080 sc 0 655 1440 423 / 0 0 1440 657; 16:10 1728x1080 sc 0 706 1728 372 /
  0 3 1728 706; 16:9 unchanged (0 720 1920 360 / 0 1 1920 722). Smoke both engines PASS (= f3d48ed refs).
- v0.5.1 N5 (12-15, M, Fable 1215b): Android, a 1.1.3 player never got the one-time home-screen shortcut offer: gameicon.c is linked into
  both libmain and libffd113, and import.c (libmain) set only libmain's flag, so the 1.1.3 host's gameicon_apply never saw the import
  (F1 > Import game files inside 1.1.3). The import now also leaves <data folder>/.shortcut-pending; whichever library applies the icon
  next offers once and removes it. RP5 (cov): F1 import of the 1.2.0 splits inside 1.1.3 -> pending written -> the 1.1.3 host offers ->
  .shortcut-offered, pending gone; relaunch: no offer. Desktop unchanged.
- B107 (12-16, M; docs/decomp/B107-AIRSHIP-ROUTE.md): airship take-off / landing / landing-try dip at high refresh. The world map's
  tilt (+0xfa00, 1.1.3 +0xd6b4), zoom (+0xfa14 / +0xd6c8) and the look chara's height z are ints blended and written back rounded, so
  the 3D camera still stepped once per logic step above 60 Hz. interp_more_blend now keeps each IM_I32 value's unrounded blend for the
  render (interp_more_exact; interp_more_cam logs "cam" lines with FFD_INTERP_LOG), and Set3DMode takes it at its three int-to-float
  conversions: 1.2.0 INTERP_PRE 0x3b57d4 / 0x3b580c / 0x3b5814 (after the scvtf of zoom s0, tilt s1, z s11), 1.1.3 call hooks after
  __aeabi_i2f at 0xa43ac / 0xa441a / 0xa4434 (field at [sp, #0x24]). Memory and the logic are unchanged. Fog: Set3DFog reads the tilt only
  for the fog colour's alpha, which GL fog (and gl1) ignore: nothing to do. Mac: smoothing OFF byte-identical to v0.5.1 over take-off,
  landing and dip (both engines, fixed clock); ON changes only the in-between renders; real clock 120 / 240 Hz (1.2.0 headless) and a
  144 Hz window (both): the drawn tilt / z change every render (before: once per step). Left: the airship sprite's own z still goes
  through int draw arguments (DrawChara), so a z step of an odd size shows a 0.5-unit wobble of the sprite on the half render; zoom does
  not change on this route (hook not exercised). Smokes 0.00% off / on, both engines.

## Issues #12 / #13: classic menu place name, Yes / No after the save-scene confirm (2026-12-16, worker W, v0.5.2)

- #12 (TiredTeddybear, 0.5.1 PC): the classic main menu's place name ("Northern Cave 1F") ran past the Time / Gil window. Cause: the
  controller look sizes the command window (and the Time / Gil window under it, records 0x2b..0x31) to its widest label (~133 units in
  English), but the place-name fit (textfit.c 0x40a5d8, 1.1.3 textfit113.c 0xe1f46) took its room from record 0x24's own width (168 - 4 =
  164, the touch layout): the fit never applied. Now: cmdlay_place_room gives the real room (window right edge less the name's left margin,
  20) and the name is drawn left-aligned at its record x (the game centres names wider than 168 on the record). And the window is at least
  CMD_MIN_W 184 wide (room 144): with 93, 266 of the 353 English names (most in every language) needed the fit. Measured with the game's
  font over system_message section 10 (1.2.0; 1.1.3 has the same or shorter names) + the Spanish pack: below the 75% uniform scale (then
  narrower only) are 3 en / 14 ja / 35 fr / 1 zh / 0 ko / 35 es-pack names; widest: en 221, fr 217, ja 211, zh 200, ko 192, es 290
  (scale 144 / width). The party rows' middle column gaps shrink ~58 -> ~32 (the reporter's suggestion). TEST FFD_FIT_TEST_PLACE now also
  sets the menu's place name. Shots: D:\ffd-win-build\i1213 (i12-*.png).
- #13 (same reporter): after Yes on a load / quick-save resume, the touch Yes / No pills showed during "Load complete." and its fade.
  SaveSceneExec opens the complete dialog with StartDialog and requests mode 0x1e (0x14 / 0x15 on errors); UpdateSaveSceneMode rebuilds
  the widget table for 0x1e and 0x14 with Yes / No (0x142 / 0x143), but the controller look's save Yes / No rule (padui save_yn_up) was
  mode 10 only, so the pills came back at the game's rects (480..632), and in the first frame of 0x1e also the frameless labels stacked
  there. Now padui_pill_hidden hides 0x142 / 0x143 in modes 0x14 / 0x1e (controller look only; the touch look keeps the game's pills), and
  save_yn_up includes them so the message keeps its classic place; the Left / Right = Up / Down pad mapping stays mode 10 only. Saving to
  an empty or used slot returns straight to the menu ("Save complete." closes, no 0x1e frames drawn): no flash before or after. Frame-
  stepped (every frame across the switch) on both engines: before 1.2.0 f1086..1110 / 1.1.3 f3106..3130 pills, after none.

## v0.8.0 in short (2026-12-22, worker W)

- **Art sets, the kept zip, the rebuild, the recolouring (issue #22):** PIXEL-MODE-ENGINE.md, "v0.8.0". Accepted files: CUSTOM-ASSETS-PLAN.md. Pages: FIRST-RUN.md.
- **Pages in the player's font:** a pixel font has whole sizes only, so a text a hair too wide drops by a third. `v2_value_fit` tries every wording at the full size first; an art
  set's name may lose a last word "pack". Texts are measured with the menu's own scale (`v2_fit` sets the view before anything is measured), or lines run past the edge
  on a screen with an inset. Touch labels that don't fit get two lines and "...", never their neighbour's cell.

### The pixel art download

One button fetches one known file. The rules are in `src/host/packdl.c`; a system's part (`net_win.c` WinHTTP, `net_curl.c` the system's libcurl, `net_mac.m`, `net_android.c`
with `NetFetch.java`) makes one request per call and decides nothing.
- **When:** only after "Get the pixel art (51 MB, from Google Drive)". The network library is loaded at the press. Never at a start, never in the background, never in a scripted run of a release. The button
  ignores presses in the first 0.3 s, so a double tap doesn't press it.
- **What is sent:** a plain request with the name `FFDimensions`. No version, system, language, cookies or player id. Google sees the internet address, as with any download.
- **Where from:** two host names, https only, at most five redirects, each checked by the same rule. Certificates are checked by the system; no build has an exception.
- **What is taken:** exactly one size and one SHA-256, built into the program. The file stays in memory until it is whole and right; those same bytes are unpacked and kept.
- **Broken connections:** three tries within one press, resumed with Range and If-Range (Google sends no ETag, the date does it).
- **"Open in my browser"** opens a page; the zip chosen afterwards is compared with the same values. Any other file gets a page "Is this the right file?" first.
- One request at a time: a new download waits for a cancelled one to end. On Linux SIGPIPE is blocked on the download's thread.

### The address file

`release/pack-source.txt` (five lines: drive, page, size, sha256, list) is the only place with an address. Empty on work branches; filled for a release.
- `tools/pack/pack-source.cmake` is its only reader. Empty and without test hooks: the program has no network code, and on Android no internet permission.
- `tools/pack/set-source.cmd` (Windows, double-click) fills it: it downloads both copies, compares them with the zip and writes only when all is right.
- Every program says `pack-download: off` or `pack-download: on <size> <sha256>`; `tools/pack/check-marker.sh` compares that in every package. The release notes' last line says it
  too, and `@PACK_PAGE@` in the notes becomes the browser page.
- A new zip gets a new address and a new release: an older version takes only its own file.
- The public copy needs `release/` and `tools/pack/` (`tools/make-public.sh`): without them it doesn't configure.

### Checks for it

- `tools/ci/host-checks.sh`: the rules with a made-up transport, curl's numbers, the address file's wrong forms. `tools/ci/dl-server.py` + `dl-real.c`: the real transports against
  a server on this machine. `tools/smoke/netwatch.c` (Linux): every connection and network library of a run, from its system calls; `tools/smoke/pack-import.sh`: the pack through
  the Windows and the Linux package.
- ThreadSanitizer (`tools/memcheck`): if its symbolizer crashes on the program, the run ends with exit code 141 and no report. Use `TSAN_OPTIONS=symbolize=0` and `addr2line`.

## A jump at a battle's first turn (2026-12-23, both versions)

- **Seen:** the party stood beside its place for about five shown frames when the first command menu came up, once per battle. In the controller look, with Settings opened once
  in the run or no saved pictures yet, where the window layouts differ (Pixel-perfect with a margin, for example 1920x1080; wide windows). With smoothing off: four frames.
- **Cause:** `savedpics.c` draws hidden frames in the other battle window layouts for the Settings Preview. `party_flip` (ctrlui_hooks.c) took the other layout's place of the
  party over into the battle itself; the next logic step drew it there, the one after moved it back. Motion smoothing only spread it over more frames.
- **Also:** with a command list open, every such frame built the list again: rows grey and closed for five frames.
- **Fix:** `ctrlui_hidden_layout(1 / 0)` around the hidden frame: the party moves for that picture only (its drawn x too, so the Preview shows the right place) and every value is put
  back at once. The hidden layouts wait while a battle list is open (`ctrlui_battle_list_open`).
- **Rule:** a hidden frame changes nothing a later frame shows. Test: the same run with and without `FFD_NO_SAVEDPICS=1`, fixed clock: every shown frame equal.

## Shops: the hand on Buy / Sell first (2026-12-23, worker W, both versions, controller look)
- The game opens a shop on the buy list, and Back in either list closes it. Now a choice stands in front: hand on Buy, Left / Right to Sell, A into the list, B back to the choice, B there leaves.
- It is a flag of ours (`g_shop` in padui.c: `shop_sync`, `shop_keys`), not a state of the game. The shop states (MenuClass +0x40: 0 buy, 6 sell) stay as they are; a tab is switched by a tap on its zone, as LB / RB do. State 1 is not free: `ShopFunc` closes the shop there.
- While the choice is up, the list gets no keys and no hand; the game's own tab hand (0x407d88, hidden until now) is drawn before the word.
- In a list the other word is a little darker (0xb4b4b4). A Sell without anything to sell is the game's own grey.
- The hand stays in the list after "bought" / "sold", Details and Equipment. After the last thing is sold it goes to Buy. A new visit starts on Buy.
- A click is seen by what it changes (tab, row) or by the held zone (+0xbb0; 1.1.3 +0xb1c). The released zone (+0xba8) is of no use here: `ResetWidget` clears it in the same tick.
- The touch look has none of this. Test: `tools/smoke/shop-choice.sh`.

## The "Saving" page of a run's options (W, 12-24)
- Page of its own after Rules: `FOP_SAVING` (fjoptions.c), `FT_SAVING` (settings_folly.inc). Fields: `FJ_SAVE_FIELDS` (fourjob.h). Unlocked 12-24 (`FJ_LIMITS_BUILT`, fourjob.c).
- Saves and Quick Save are number rows (`fo_number`): Normal, None / Off, 1 to 99. `fo_step` with d +-1 is a press and goes round; +-2 is a held direction (stops at Normal and 99); +-5 goes
  to the next 5, 10, 15. `g_fp_rep` says which repeat it is: after ten, in fives.
- An option's arrow held with the mouse or a finger repeats now (`fp_arrow`), as in the settings menu.
- The two grey reasons and `fj_normal` must say the same: fourjob-test checks every mix.
- A run's own page has half a line for each option: "Save at chapter end" and "Last map" there, the long words ran into each other in a pixel font.
- Test: `tools/smoke/saving-page.sh`.
- What is left: `sl_left_text` (the run's page, "Leave the rift?") and `sl_menu_label` (the game's main menu, layout records 0x3b Quick Save and 0x3c Save, in textfit.c / textfit113.c at
  DrawLayoutData's string call). English: "Save (3 left)", "Quick Save (1 load)"; in another language the number alone. "Restore a save backup" is grey in a run that locks it.

## The i-mode hand with even pixels (issue #25, W, 12-24)
- The i-mode styles' UI sheet (custom/styles/thin|thick/sysimg0_0.png) has the 16 x 16 i-mode hand at 1.5x in the game's cell: pixels one and two texels wide, the tip a spike.
- `pixpack_even_hand` reads the hand back from the cell and makes a second sheet at 2x with the hand at 3x. `record()` (gl1.cpp) uses it only for a draw of exactly the hand's cell
  (161, 113 .. 191, 143). The whole sheet at 2x would soften frames and icons below 2x (seen in the thick style at 1280x720).
- A cell without this 1-2-1-2 pattern (the game's own hand, another artist's) stays. Nothing to import again.

## The battle's equipment change (issue #24, W, owner 12-24)
- **Place (controller look):** as the item list. The game's two windows (0x3887d4 header, 0x3887f8 list; 1.1.3 0x8e296 / 0x8e2b6) go into the band, the list by `bl_to_band`. The header
  (both hands) stands where the item list has the hero's name, the text line (DrawSkillInfoWindow) directly above the list. Before, the list covered that text.
- **Text line:** name + description of what the hand cursor is on; on the hands or "Remove" the item in the chosen hand. The game takes the menu holder's current widget, which a
  pad doesn't move: `equip_info_pick` sets it for the one draw.
- **Pad (`equip_keys`):** Up from the first row goes to the hands, Left / Right picks one, Down goes back; LB / RB and X do nothing here. A marks, a second A does it, by the tap a
  finger would do: use the magic of the item in hand (on a hand without magic A goes to its list), equip a weapon, "Remove". The sign (promptbar.c, `padui_equip_use`) stands beside
  what is marked: the button with "Use" (message 121) or "Equip" (453), the button alone at "Remove" and where a long name leaves no room. B or moving takes the mark away. A row
  that can't be chosen (its first byte 0, also the empty cell) = the "not possible" sound. The touch look: the same ways, no marks, one A.
- Magic = ITEM_DATA flags, bit 2: 18 weapons, none of them two-handed.
- The state stays 4 / 5 while the target is chosen: the touch context is SelectTargetExec then.
- The game itself uses the item in hand when a touch ends anywhere on the screen while the header is its current widget (BattleMenuEquipChange 0x39560c). Left as it is.

## The word "Recomp" on the title (M, owner 12-24)
- **What:** the game draws its logo from the player's files; the port adds only the word "Recomp" in Lantern Pixel (the owner's own font, white with a dark outline),
  between the logo's two figures and below the line under the title. The letters are a table in `src/gfx/titleword.h`; no picture of the game is in the repo. No setting.
- **How:** the logo is one textured quad (512 x 512 sheet, `MtxEfcCtrl::Draw` in TitleSceneDraw). `gl1.cpp record()` adds one quad after it (`title_word`): the place from the
  logo quad's corners, the fade from their colour, blend and scissor as the logo's. So it follows the fade, the slide when the touch look's menu opens, and the larger faint
  copy the game draws for a few frames while the logo appears. No hook: `padui_scene() == 1` (the title scene), so it is also there with controller_ui=off and touch only.
- **Where there is room only** (`titleword_room`, at upload): the word's box in the sheet is fully clear and the line under the title lies right above it. The Japanese logo
  has its second title there: no word. en, fr, es, zh-Hans, zh-Hant and ko share the English logo. A player's own logo of another shape gets no word, not a covered one.
- **Sizes:** HD Redrawn: one font pixel = 3 sheet pixels, outline 2, at box (112,173)-(227,207) of the sheet: one sheet pixel right and down of the measured place, which
  touched the flame's soft edge. Drawn on whole window pixels, rounded down (`titleword_size`), so it never grows into the figures. Pixel Mode (the pack's logo, 2 sheet
  pixels to one of its art): one font pixel = one art pixel at (132,172), with that art's filter.
- **Tests:** `tools/win/titleword-test.c`. On the Mac against a build without the word: 0 art pixels covered in 16:9, 4:3, 16:10, 21:9, a tall window, 480 x 320 to 4K,
  Pixel-perfect scaling, xBRZ, nearest; the Japanese title, the opening up to the name entry and every frame without a logo are the same picture.

## Cave holes: eight black cells in the rock (M, owner 12-24 "Fill")
- **What:** tiles 46 and 111 of the cave sheets (sets 7 and 32) are empty. The maps use them on the layer above the ground as "nothing here", always over the rock 34
  (46) or over the ground 18 / 1 (111): 22 cells on 16 maps. In eight cells of five maps one of them is the lowest thing in its cell, so nothing was drawn: a black square
  in the rock above a cave's entrance or in a cliff. 0:3001 (5,32); 2:1402 (22,0); 4:2020 (12,11) and (12,14); 5:2000 (5,1); 6:2008 (28,4), (7,35), (29,38).
- **Fix:** such a cell gets the tile that lies under it everywhere else: 46 -> 34, 111 -> 1. Per cell of the map in memory (`src/runtime/tilehole.h`), in the layer the
  tile lies in and only where it is the lowest thing drawn; never in the sheet, or the 22 other cells would lose the ground under them. So it is the same in HD and in
  every pixel art, and nothing else on any map changes. Map files, events and walking are not touched.
- **How:** no hook. Before each step of the game the host looks at the field's map (`holes_apply`: 1.2.0 `src/host/game.c`, 1.1.3 `src/v113/proto_game.c`): only on a map
  with one of the two sheets, it reads the layers as FieldClass::GetUpdateChipIDOfPosition does and writes the few cells. A map is loaded anew at every entry, so this
  runs again then; a second look changes nothing. Log: `tilefill: map 6:2008, 3 cave holes filled`. TEST `FFD_NO_TILE_FILL=1`: as the original.
- **Not filled, on purpose:** set 5 tile 44 stays black: the canal's openings in 0:600 and the gateway of the castle in 11:2401 (12,12) are dark doorways.
- **Tests:** `tools/win/tilehole-test.c`. On the Mac, before / after at every one of the eight cells in 1.2.0 HD, 1.2.0 Pixel Mode and 1.1.3: only the cell changes (61 x 61
  pixels at 1280 x 720), also with Field zoom 1.5 and at 21:9 Pixel-perfect; at the 22 cells of the other maps the pictures are the same.
