# All-in-one launcher: design (12-10), built since v0.1.0

*What still holds: one program plays both versions, the data folder's layout (section 3) and the shared save (section 4). Since then added: `custom/`, `custom.sets/<id>/`,
`pixel2010/` and `pack/` in the data folder (PIXEL-MODE-ENGINE.md, "v0.8.0"); one .apks file in the import (FIRST-RUN.md); the check of the game files at the start, once per
file state (`import_check_files`), which any thread may ask for. The rest is the plan of its day.*

Worker M, 2026-12-10, for the owner via ORCH. Goal: one desktop build and one Android APK that play **either** game version the user owns,
1.2.0 (the recompiled engine, generated C) or 1.1.3 (the original 32-bit ARM engine under the dynarmic JIT, `src/v113`), from the user's own
imported files. The two engines are already at feature and look parity in controller mode (docs/V113-CTRLUI.md). The owner decisions are
collected at the end (section 10), each with options and a recommendation.

## 1. What exists today

| | 1.2.0 | 1.1.3 |
|---|---|---|
| Engine | recompiled arm64 C in the binary (`build/ffd`, 17 MB macOS) | the original `armeabi` (ARMv5TE, 32-bit) `libjniproxy.so` (2.7 MB) run by dynarmic A32 in `ffd113-win` (16.5 MB macOS) |
| User's files | 5 Google Play splits (`base.apk`, `split_asset_pack.apk`, `split_config.arm64_v8a.apk`, `split_config.en.apk`, `split_config.xhdpi.apk`), pinned SHA-256 in `config/ffd-1.2.0.sha256` | one APK `FINAL-FANTASY-DIMENSIONS-v1-1-3.apk` + the OBB `main.113.com.square_enix.android_googleplay.ffl_gp.obb` (199 MB, shipped by Play as a cache download; the owner's copy came as a zip) |
| Import | `src/host/import.c`: folder or file picker, SHA-256 match (not names), extracts `libjniproxy.so`, `main.obb`, `res/raw` into the data folder, writes `config.txt` = `import=ffd-1.2.0` | none: test paths on the command line (`~/discs/android/ffd-1.1.3`) |
| Data folder | `FFD_DATA_DIR`, else `SDL_GetPrefPath` (macOS `~/Library/Application Support/...`); `game/lib/arm64-v8a`, `game/assets/main.obb`, `game/raw`, saves in `ffd-data/` | `FFD113_DATA` (default `build/v113-data`), saves in `files/` |
| Settings | `settings.ini` (`src/host/settings.c`) | the same file format, same module linked unchanged (`settings113.c` applies it) |
| Saves | `save.bin` (+ `.bak`, crash-safe writes, `src/runtime/saves.c`) | `save.bin`, the same format (docs/decomp/V113-OFFSETS.md); `saves113.c` ports the saves.c error path / crash-safe writes into a guest call hook |
| Android | APK (`android/`, Gradle, `arm64-v8a` only, minSdk 29, 62 MB debug), Dawn Vulkan | command-line runs only (`ffd113-proto` in `/data/local/tmp`, 62 MB unstripped); no app |

## 2. Version detection from the imported files

Match by content, never by file name (content URIs on Android carry no reliable names; import.c already does this for 1.2.0).

1. Hash every picked file (SHA-256, streaming; the 199 MB OBB takes ~1 s on the Mac, a few seconds on the RP5).
2. Look each hash up in one pinned table per version: `config/ffd-1.2.0.sha256` (exists) and a new `config/ffd-1.1.3.sha256` (the APK and the OBB as
   Play shipped them; also the extracted `lib/armeabi/libjniproxy.so` and `res/raw/*`, so an already unpacked copy is accepted).
3. A complete set for a version = that version is importable. Both complete = both are imported (section 10, D2). A partial set names the missing file
   in plain words ("the 1.1.3 OBB is missing: main.113....obb, about 199 MB").
4. Inside an APK, the library is checked again after extraction (`config/*-extracted.sha256`); 1.1.3's lib is `lib/armeabi/libjniproxy.so`
   (32-bit), 1.2.0's `lib/arm64-v8a/libjniproxy.so`. A mismatched lib = refuse with the expected hash (the current 1.2.0 message).
   **0.9.2 (issue 26): a 1.2.0 file whose own hash is not in the table is judged by what the import uses of it** (`config/ffd-1.2.0-contents.txt`:
   the library, `main.obb`, and `base.apk`'s eight `res/raw` files): each is in the zip's list once, with the pinned size and CRC-32, and its
   unpacked bytes have the pinned SHA-256. Google Play makes several packings of `base.apk` and of the code split from one release, so their own
   hashes differ from phone to phone. A `base.apk` with other code or another manifest but our raw files passes: nothing else of it is used; the
   library and `main.obb` decide the version. Tests: `tools/smoke/import-repack.sh`.
5. The OBB zip the owner has (`01329-...-cache1.zip`) is a third-party repackaging: accept it only if the OBB inside matches the pinned hash
   (zip reader exists in import.c).

**Done 12-10 (work item 1, recognition only):** `config/ffd-1.1.3.sha256` (the game APK + the OBB) and `config/ffd-1.1.3-extracted.sha256`
(`lib/armeabi/libjniproxy.so`) are tracked like the 1.2.0 lists; `tools/mkhashes.sh` emits `IMPORT_V113` / `IMPORT_V113_EXTRACTED`. import.c looks for
1.1.3 only when the 1.2.0 set is incomplete (folder: files over 1 MB hashed, plus `lib/armeabi/libjniproxy.so`; Android picker: each picked file's
hash), and then says which 1.1.3 files it found or misses and that this build plays 1.2.0 only. Nothing is extracted for 1.1.3 until D1-D8.
Desktop tests (FFD_IMPORT_DIR): APK + OBB -> both "found"; APK only -> OBB "missing"; an unknown file -> the old "Missing: base.apk ..." message;
the 1.2.0 splits -> imported as before (`import=ffd-1.2.0`, files extracted, game starts).

Unknown builds (another 1.1.x, a region build) are refused with "not a supported version" and the hash, never "best effort" (the engine
offsets are per binary: `src/runtime/cui_eng.h` has one column per version).

## 3. Data folder layout

One per-user root (today's 1.2.0 root), one subfolder per version, shared files at the top:

```
<root>/                      SDL_GetPrefPath (desktop) / app files dir (Android)
  config.txt                 import=ffd-1.2.0 / import=ffd-1.1.3 lines (one per imported version), last_version=...
  settings.ini               shared (section 5)
  v120/game/lib/arm64-v8a/libjniproxy.so, v120/game/assets/main.obb, v120/game/raw/
  v113/game/lib/armeabi/libjniproxy.so, v113/game/assets/main.113....obb, v113/game/raw/
  saves/files/save.bin       (+ .bak) ONE save shared by both engines (owner decision 12-10)
  v113/jit-warm.blocks       optional (section 9)
```

**Owner decision 12-10 (replaces D3a): one shared save folder `<root>/saves`.** Both engines read and write `<root>/saves/files/save.bin`
(`datadir_paths().saves` is that folder for both: `game_set_data_dir` for 1.2.0, `FFD113_DATA` for 1.1.3; the engines add `files/`). The JIT warm
list stays in `v113/` (`FFD113_JITDIR`). Migration at the first start of the build with this layout (`datadir_migrate_saves`, run from
`datadir_open`, only while `saves/files/save.bin` does not exist): the old per-version saves are `v120/ffd-data/files` (or the root's
`ffd-data/files`) and `v113/files`. Only one has a `save.bin`: it is moved in (one `rename` per file: `save.bin`, `save.bin.bak`, `ffl.bin`). Both
have one: the newer by mtime becomes `save.bin`, the other is kept next to it as `save.bin.from-1.1.3` or `save.bin.from-1.2.0` (never deleted;
the other one is moved first, so a crash in between leaves the newer one alone for the next start). None: nothing. A failed rename leaves the old
file in place and `datadir_paths` keeps pointing that version at its old folder (fallback reader). One log line: `datadir: saves: moved <v>'s
save.bin into <root>/saves/files` or `datadir: saves: both versions had a save.bin; the newer (<v>) is now <path>, <w>'s kept as
save.bin.from-<w>`. The old `copy_saves=` queue is gone; stray lines in config.txt are ignored.

Migration: an existing 1.2.0 install has `game/` and `ffd-data/` at the root; the first start of the new build moves them under `v120/` (rename, same
volume) and rewrites `config.txt`. Nothing is copied twice; a failed move leaves the old layout working (the code reads both until the move succeeds).

**Done 12-10 (work item 2):** `src/host/datadir.c` / `datadir.h` own the root, the per-version paths (`datadir_paths`), `config.txt`
(`import=` line per version, `last_version=`; written via `.tmp` + rename; `import=ffd-1.2.0` stays the first line for older builds) and the move.
The move renames `game/` and `ffd-data/` separately into `v120/`; each path is resolved on its own (`v120/X` if it exists, else the old `X`), so a
move interrupted between the two renames, or one that fails (tested with a read-only `v120/`), still plays from the right folders and the next
start finishes it. A folder whose new place already exists is never merged or overwritten (logged, `v120/` wins). `config.txt` needs no rewrite
(its old content is valid). `settings.ini` stays at the root (`datadir_settings_path`). Android: the same since 12-10 (item 7a: the device tools resolve
either layout, `refdiff.app_path`, `v120/` first; `ENV FFD_DATADIR_MIGRATE=0` in args.txt turns the move off for a test, and then a new import
lands at the root).
Windows (W, 12-10): `cfg_write` and `copy_file` replace through `win32_replace` (MoveFileExA REPLACE_EXISTING | WRITE_THROUGH, ANSI paths like
the fopen that wrote the .tmp; saves.c does the same); `datadir_remove_game` deletes with `win32_rmtree` (links/junctions removed as links, never
entered; read-only files deleted), behind the same guard.
Desktop tests (build/ffd, FFD_DATA_DIR, hidden window): fresh import -> `v120/`; old install -> moved, save.bin byte-identical, settings read;
`game/` moved but `ffd-data/` not, move off -> game from `v120/`, saves from the root; same with the move on -> finished; read-only `v120/` ->
"cannot move", old saves folder used, game runs; `v113/` + `import=ffd-1.1.3` present -> both reported ready, `last_version=1.1.3` read; a
1.2.0 re-import keeps the 1.1.3 line. The start log line `datadir: <root>; 1.2.0 ready (game ..., saves ...); 1.1.3 ...; last ...` shows the result.

## 4. Saves: one shared file (owner decision 12-10)

**12-10 owner decision:** both engines use ONE save, `<root>/saves/files/save.bin` with its `.bak`/`.tmp` (section 3 has the move of old per-version
saves). No sync rule is needed: the round trips below prove both engines read and write the same format. Same crash-safe write rules for both
(`src/runtime/saves.c`, D8a style). The text below is the analysis that led there; the "Copy saves" action it describes was never kept.


The two versions use the same `save.bin` layout (slots, checksums, system byte). Options for the owner are in D3. The design keeps one file per
version by default and adds an explicit **"Copy saves from 1.2.0 / 1.1.3"** action (the destination's `save.bin` kept first as `save.bin.before-copy`; not `.bak`, which is saves.c's wipe guard; a second copy
overwrites the earlier `.before-copy`, so only the save from just before the latest copy is kept), because:
- a save written by one version and loaded by the other has not been tested slot by slot yet (items, job levels, story flags beyond the route);
- the two versions differ in content (1.2.0 has later fixes); a flag that exists in only one version could misbehave in the other.
A shared single slot list becomes possible once a round-trip test passes (done 12-10, below) (save in A, load in B, save in B, load in A, byte-compare the game state
dumps; tool: `--gcdump` + `tools/v113/gcmatch.py`).

**Round-trip test (12-10, ORCH item 3): passed.** Harness `tools/v113/saveroundtrip.sh 120|113 IN OUT` (Resume of the suspend slot by the title
taps, `--gcdump` after the load, `--map` re-entry of the same map so the game rewrites slot 15, `--gcdump` again). Input: the late save
(scenario 5, map 2004) edited with saveedit in slots 15 and 0 (slot 0 with other gil, which proves the Resume reads slot 15): all 18 jobs, LV
40-60, job levels / caps / AP / JP, magic and ability sets, global magic, 135 item kinds, gil 8,765,432, flags of types 1-4 and variables of
types 1/3/4 in the scenario's group. Legs: 1.2.0 -> 1.1.3 -> 1.2.0 and 1.1.3 -> 1.2.0 -> 1.1.3, plus same-engine controls. Saves and dumps
stay in the scratchpad (game data). Every byte of the written suspend slot that differs, and why:
- normal slot image (0..0x3b5b), same engine before vs after the trip through the other one: only **+0x6 play time** (counts on) and **+0x3b5b
  checksum** (follows). Items, gil, levels, jobs, AP, magic, abilities, flags, variables: identical in both directions.
- **+0x3ae0..0x3ae5 save time** (gmtime, SAVES.md): 1.2.0 writes it, 1.1.3 has no such code (B44: its `SetGameData` calls no `time`/`gmtime`) and
  writes zeros. Real content difference; harmless (1.2.0 writes a real time again at its next save). A 1.2.0 save list shows the zero date
  for a slot last written by 1.1.3 (not checked on screen).
- **+0x187e** (member 1, passive slot 3): cleared by **both** engines from the edited input (the edit made her a White Mage; the game drops the
  passive). Game rule, not a version difference.
- resume tail (0x3b5c..0x5a9b, NPC records): the same engine run twice writes it byte-identical; across engines 38 bytes always differ, at the
  same offsets whatever the input: NPC records 1-6, fields +0x08/09 and +0x1f..0x21 (values 1-4) and their 0x20-byte blocks, plus the tail
  checksum. Cause: 1.2.0's code calls `rand()` (BSD random in src/runtime/imports_libc.c, as bionic), 1.1.3's calls `lrand48()` (shims_libc.c):
  each version picks its own random NPC states on map entry. Real content difference; Resume restores whatever the last writer stored.
- GameClass dumps (`gcmulti.py`, 4 cross-engine pairs: after load, after re-entry, after each trip): 4 STRONG + 68 OK rows, no MOVE, no
  CONFLICT; the 6 rows without a match are render floats (value 1.0, offset-map guesses) and the play time (each engine needs a different
  number of frames to load). Same-engine dumps differ by 1.2.0 host pointers (ASLR) and live NPC state only.
Verdict: Copy saves (D3a) loses nothing a save holds. Option (b), one shared save.bin, is now possible as far as the format goes; it would
still need the timestamp rule (keep 1.2.0's when 1.1.3 writes zeros?) and the owner's decision.
- **Late place (12-10, M, ORCH item 2):** input fixture normalmagic99 (LV 99, all magic). Each leg re-enters scenario 15 map 2500 (the
  ending area, `saveroundtrip.sh ... 2500:10:10:0:15`). Legs: 1.2.0 -> 1.1.3 -> 1.2.0, 1.1.3 -> 1.2.0 -> 1.1.3, and a 1.2.0 -> 1.2.0
  control. Every leg loads, reaches map 2500 and writes slot 15. Same engine before vs after the trip: only +0x6 play time, +0x3b5b
  checksum and +0x5a9c tail checksum, exactly as in the control. Between the engines: +0x3ae0..5 save time (above) and **+0x3bb0** =
  resume part +0x54, in record 0 = the player. 1.2.0 writes 0x02 there and 1.1.3 writes 0x0a, every time. The value does not survive a
  trip (each engine rewrites its own at the re-entry), and both engines load the other's value. Which ResumeSaveInfos field this is has
  not been decoded (open, low risk); it did not show up in the map-2004 trip.

**saves113.c folds back** into `src/runtime/saves.c`: the file I/O rules (crash-safe `.tmp` + rename, `.bak` on a whole rewrite, the wipe guard
`save.bin.bak`, the slot checksum check, the start-up folder check) become one engine-neutral module with two thin entry points: the 1.2.0 runtime
calls it from its recompiled `loadSaveFile`, 1.1.3 from its call hook. Engine specifics (guest return-struct layout, the C++ throw path) stay in the
per-version glue; the shared rules are then tested once.

## 5. Settings: one file, per-version keys only where needed

`settings.ini` is already the same format for both (settings.c linked unchanged in 1.1.3). Share it: window, vsync, volume, language, filter,
upscale, widescreen, controller UI, glyphs and key mappings mean the same thing in both. Per-version keys get a prefix only if a setting exists in one
version alone (none today). The F1 menu rows `controller_ui` / `button_glyphs` that ffd113-win still hides (`SHF_NO_CONTROLLER`) show again once
`settings113.c ctrlui_configure` is the shared ctrlui.c (the last a-step, V113-CTRLUI.md).

## 6. Two engines in one build

**Desktop (macOS arm64, Linux x86_64 / arm64):** one executable linking both engines. 1.2.0 = the generated C (`libffdcore`), 1.1.3 = `libv113core`
(loader, dynarmic, shims). They share `src/runtime` (padui, ctrlui, cmdlay, keys, promptbar, gl1, font, settings) already, so the extra size is
dynarmic + the 1.1.3 glue (~2-3 MB stripped; measure). The version is chosen at start, before any game code runs; only one engine runs per process
(two engines in one process would collide on the gl1 / audio / settings singletons; the cost of keeping them apart is not worth it).
Symbols: both define `jni_edit_*`, `textbox_active` users, `rt_*` hooks; the link needs the 1.1.3 side built with prefixed names or the shared
modules compiled once with a runtime engine switch instead of `#ifdef FFD_V113` (the bigger refactor: `cui_eng.h` would become a table chosen at
start). Recommendation: start with two static engine libraries + a thin `main` that `exec`s the chosen engine's entry in the same binary; move the
`FFD_V113` ifdefs to a runtime switch file by file.

**Done 12-10 (work item 4, macOS):** no prefixing and no runtime switch were needed. The src/v113 project builds `build/v113-hook/ffd113engine.o`
(target `ffd113engine`): `clang++ -r` of both 1.1.3 hosts (`engine_win.c` / `engine_proto.c` = main_win.c / main_proto.c with `main` renamed to
`ffd113_main` / `ffd113_proto_main`), v113host, v113core, dynarmic, mcl and fmt, with only those two symbols exported; ld turns every other symbol
local, so the shared runtime modules compiled with `FFD_V113` sit next to the 1.2.0 copies without a clash. SDL, Dawn, libc and libc++ stay
undefined and bind to the executable's single copies. The v113 project now compiles C with `-fno-common` (tentative globals would otherwise stay
global and silently merge with 1.2.0's). `make` builds the engine first (`v113engine`, only on macOS with dynarmic fetched); the root
CMakeLists links it into `ffd` (option `FFD_WITH_V113`, default ON there, OFF for cov / Android / Linux / Windows). `build/ffd` 17 -> 21 MB.
Start (`src/host/launcher.c`, D1 + D7): `ffd --v113 <args of ffd113-win>`, `ffd --v113-headless <args of ffd113-proto>`, or the binary started
under the name `ffd113-win` / `ffd113-proto` (symlink) runs the 1.1.3 host; app mode (no game paths) asks `launcher_choose()` and, for 1.1.3,
runs its window host with `v113/` paths, `FFD113_DATA=<root>/v113`, `FFD_SETTINGS=<root>/settings.ini`, and writes `last_version`; a 1.2.0
app-mode start writes `last_version=1.2.0`. Gates on the one binary (symlinks build/one/ffd113-proto, ffd113-win -> ../ffd): 1.1.3 route 5/5
IDENT vs build/v113-probe/ws/base, walk 789476 px, quitgate fixed-term + real-close exit 0; 1.2.0 oncheck 13/13 + autocheck 6/6 with
`BIN=build/ffd` and with ffd-headless; app mode with `last_version=1.1.3` plays 1.1.3 (shared settings.ini read, saves in `v113/files`), also
from `FFDimensions.app` (ad-hoc signed; a notarised hardened-runtime build still needs the allow-jit entitlement, section 9).
Also: the Android `v113_spike` block in main_sdl.c is compiled only with `FFD_COVERAGE` (cov app); release APKs carry none of it.

**Android (one APK, `arm64-v8a` only):** the 1.1.3 engine is a 32-bit ARM library but we never load it with the system linker: our loader maps it
into the guest address space and dynarmic translates it to arm64. So no `armeabi-v7a` ABI split, no 32-bit runtime, and devices without 32-bit
support (newer arm64-only phones) still run 1.1.3. JNI glue: the guest's JNI calls already go to `jni32.c` (host functions, no Java), so the APK's
Java side only needs the same activity hooks as 1.2.0 (text box, back button, files). To check on Android: executable memory for the JIT
(anonymous RWX / dual mapping; dynarmic's code cache 128 MiB reserve) under the app's SELinux domain on Android 10-15, and the RP5 run inside the app
(today only the shell-domain CLI ran). Size: APK +3-4 MB for dynarmic and the 1.1.3 glue; the game files stay outside the APK (imported).

### 6b. Android: 1.1.3 inside the app (12-10, worker M, work item 4 Android)

- **Shape:** `libffd113.so` next to `libmain.so` in every flavour's APK (src/v113 target `ffd113`, added by the root CMakeLists with
  `FFD_V113_IN_APP`; `FFD_NO_V113=ON` builds without it): the 1.1.3 window host (main_win.c as `ffd113_main`) + the shared host modules
  + v113core + dynarmic + its own static Dawn, linked against the app's `libSDL3.so` (one SDL in the process); exports only `ffd113_main` and
  `ffd113_set_import` (engine.map). `launcher.c` dlopens it when 1.1.3 is played (desktop links the engine object instead, section 6). A
  `-r` object as on the Mac was not used on Android: ELF COMDAT groups of the C++ modules compiled into both (gl1.cpp ...) would be merged across
  the two copies by name even with their symbols localised. Cost: a second static Dawn in the APK; debug APK 64 -> 84 MB (libffd113.so 20 MB
  unstripped).
- **Shared, not copied:** `src/host/gpu_surface.c` (the WebGPU surface for every platform + Android's background / foreground handling) moved
  out of main_sdl.c, used by both hosts; `src/v113/proto_script.c` (`--tap --tapevery --hold --gcdump --script-size`) moved out of main_proto.c,
  used by both 1.1.3 hosts, so the app's window host runs route.sh's script. main_sdl.c (FFD_WITH_V113 builds) defers "unknown option" until
  the launcher has decided, so 1.1.3 options in args.txt reach the 1.1.3 host. Android Back = B (winopts, shared); the 1.1.3 F1 menu opens with
  Select or a long press (below).
- **Touch (12-10 later, ORCH queue 1; 12-10 night: two fingers held 0.7 s anywhere, the frame hold only where bars remain):** `src/host/longpress.c` (hold 0.7 s on the frame around the 640x384 picture opens F1; that touch is
  swallowed afterwards) and `src/host/touchq.c` (an up is held until 60 ms after its down: the game samples touches in a 30 Hz tick) moved out of
  main_sdl.c and are used by both window hosts. Before this the 1.1.3 host passed pointer events straight to the game, so a real Android tap
  (down + up inside one frame) was lost. Long press: Android, or `FFD_LONGPRESS=1` on desktop (tests). Tests: Mac, both engines: hold on the
  left bar opens the menu, a short bar tap does not, a tap in the picture reaches the game; RP5 cov app, 1.1.3, real input (`input tap`,
  `input swipe` 1.2 s, Back): tap on the title -> New Game / Help, hold -> F1, Back closes it (screen back to the same game frame). The
  long-press touch itself also reaches the game as a touch on the bar (as in 1.2.0; the title accepts a touch anywhere).
- **Import on Android:** the picker step keeps a picked 1.1.3 APK / OBB (matched by SHA-256) in the staging folder under its real name; a
  complete 1.1.3 set is accepted with or without the 1.2.0 splits, then `import_from` imports every complete version (D2a). Welcome text
  names both versions' files.
- **Device tests (RP5, cov app):** `tools/v113/androidroute.py OUTDIR`: route.sh's script in app mode (launcher -> dlopen -> 1.1.3 host),
  fixed clock, 21000 frames in 560 s, GameClass dumps at the route's 5 shot frames. A Mac run of the same script in the window host at the
  device's 1920x1080 (`--script-size 1280x720`) gives byte-identical dumps except the first word (a guest heap pointer, 0x200010f0 vs
  0x20001170: a host allocation of different size, e.g. the files path); on the Mac, the window host and ffd113-proto give fully identical
  dumps at all 5 frames, and the proto route stays 5/5 IDENT vs ws/base. avc lines in the app domain during the run: only property reads by a
  Java thread (getattr / open / map on /dev/__properties__ ab_update_gki_prop, adaptive_haptics_prop, traced_perf_enabled_prop,
  vehicle_hal_prop), no execmem / execute / execmod. Import + F1 (FFD_IMPORT_DIR stands in for the system picker, which needs taps in system
  UI): 1.2.0 playing -> F1 Import of a folder with the 1.1.3 APK + OBB (OBB in a subfolder) -> files/v113/game complete, config line;
  F1 Game version -> 1.1.3; next start plays 1.1.3 (saves in v113/files); both F1 menus show Game version / Import / Copy saves / Remove.
- **Without FFD_COVERAGE (ref app, `androidroute.py OUTDIR --ref`):** the same route, 561 s; dumps byte-identical to the cov app's at all 5
  frames (and the same one-pointer difference vs the Mac); the app domain's avc lines are again only /dev/__properties__ reads.
- **SELinux enforcing (open):** the RP5 is a `user` build (ro.debuggable=0, no su), permissive, so enforcing cannot be switched on there.
  Proven: no denial logged for the app domain in permissive mode during the JIT (the kernel logs what enforcing would deny). Not proven: a
  stock phone with an enforcing, complete vendor policy. Needs such a phone (owner's call).

### 6c. Linux x86_64: libffd113.so next to ffd (12-10, worker W, step 2)
- `make` on Linux builds `build/v113-hook/libffd113.so` (src/v113 target `ffd113`: both 1.1.3 hosts, v113core, dynarmic with its x64
  back end) and then `build/ffd`, which copies it next to itself. `launcher.c` dlopens `<dir of /proc/self/exe>/libffd113.so` on first use
  (app mode with 1.1.3 chosen, `--v113` / `--v113-headless`, argv0 `ffd113-win` / `ffd113-proto`). Without dynarmic fetched, `ffd` is 1.2.0 only.
- Exports: `ffd113_main`, `ffd113_proto_main`, `ffd113_set_import` (`src/v113/engine-desktop.map`, `--exclude-libs,ALL`). SDL and Dawn stay
  undefined in the library and bind to ffd's single static copies: the library's POST_BUILD step lists its undefined `SDL_*` / `wgpu*`
  symbols into `ffd113-imports.ld` (EXTERN, so ffd links them in from the static archives) and `ffd113-imports.dyn` (`--dynamic-list`, so ffd
  exports them). One SDL, one Dawn in the process (no second static Dawn as on Android).
- The library has the same glibc 2.34 floor as ffd (glibc_compat.c + the same `--wrap` list, static libstdc++). `tools/linux/package.sh`
  ships it, checks its glibc floor too, and appends `tools/v113/THIRD-PARTY-v113.txt` + `THIRD-PARTY-v113-x86_64.txt` (xbyak, Zydis, Zycore).
- Checked (WSL, x86_64): the route's 5 GameClass hashes equal the Mac reference (docs/V113-PROTO.md) from the standalone
  `build/v113/ffd113-proto`, from `build/one/ffd113-proto` (link to ffd) and from the window host `build/one/ffd113-win` (hidden, 1280x720);
  shots of the two headless runs byte-identical; app mode with `last_version=1.1.3` hands over and writes `v113/jit-warm.blocks`.

### 6d. Windows x64: ffd113.dll next to ffd.exe (12-10, worker W, step 3)
- `tools/win/build.sh` copies `build/third_party` (dynarmic, Boost) next to the sources; `build.bat` then passes `FFD_WITH_V113=ON` and the root
  CMakeLists adds `src/v113` (its WIN32 block): `ffd113.dll` = both 1.1.3 hosts + v113host + v113core + dynarmic (x64 back end, the same
  LLVM 20 clang and static CRT as ffd.exe), built straight into the output folder. Exports only `ffd113_main`, `ffd113_proto_main`,
  `ffd113_set_import` (`src/v113/engine-win.def`). `launcher.c` loads `ffd113.dll` from the folder of the SDL3.dll it runs with (`ffd-<version>\`) with LoadLibrary (app mode with 1.1.3 chosen,
  `--v113`, argv0 `ffd113-win.exe` / `ffd113-proto.exe`, copies of ffd.exe).
- One SDL and one Dawn per process: both modules link `SDL3.dll` and `webgpu_dawn.dll` (ffd.exe moved to SDL3.dll for this, 12-10).
- **CRT boundary (rule).** Each module has its own static CRT: its own heap, stdio buffers, errno, locale and a copy of the environment
  taken when the module loads. So across the ffd.exe / ffd113.dll boundary only plain values pass: `ffd113_main(argc, argv)` (argv is
  ffd.exe's, read only in the DLL, freed by ffd.exe), `ffd113_set_import(fn)` and the callback `import_more(int)` (returns nothing; it
  runs wholly in ffd.exe: its files, errno and allocations stay there). Never pass a `FILE *`, a pointer one side allocated for the other
  to free, an errno value or locale state. SDL and Dawn objects are fine across it (one SDL3.dll, one webgpu_dawn.dll). Environment:
  everything the engine reads (`FFD113_DATA`, `FFD_LAUNCHER`, `FFD_SETTINGS`, `FFD_GAME_VERSION`, test switches) is set BEFORE
  `engine_load()` (launcher_app); `setenv` on Windows (win32.c) also sets the process environment (SetEnvironmentVariableA), which the
  DLL's CRT copies at load. 12-10: the first hand-over loaded the DLL first, the engine saw no `FFD113_DATA`, fell back to its relative
  default and showed a save-folder message box.
- No static objects that release Dawn or SDL resources in the engine: a DLL's static destructors run at DLL detach during ExitProcess, after
  the GPU driver has gone (12-10: two `static wgpu::` objects in gl1.cpp crashed the exit; now members of `Gpu`, released by gl1_gpu_shutdown).
- Guest memory (src/v113/mem.c): 4 GiB reserved; the allocators commit what they hand out (the kernel never faults on a buffer it writes:
  fread into a reserved page fails with ERROR_NOACCESS), a vectored handler commits other first touches above the null guard; null-guard
  faults go on to dynarmic's own SEH handler (fastmem).
- Checked (12-10): the route's 5 GameClass hashes equal the Mac reference from `ffd113-proto.exe` and from the window host `ffd113-win.exe`
  (hidden, 1280x720); exit 0; `v113/jit-warm.blocks` saved, loaded and re-saved (written in binary mode: the format is `\n` lines).

### 6a. Android JIT memory spike: result (12-10, worker M)

Run inside the existing cov test app (`com.ffdimensions.recomp.cov`, targetSdk 35, its own `untrusted_app` domain), not the shell: a debug-only branch in
main_sdl.c (`ENV FFD_V113_SPIKE=1` in files/args.txt; off = no change, rp5gate 9/9) and `libffd113spike.so` (the 1.1.3 headless host as a shared
library exporting only `ffd113_main`, packaged into the cov APK only when build/v113-spike-libs exists). Driver: `tools/v113/androidspike.py`
(builds + installs that cov APK, copies the 1.1.3 files into files/v113, runs, pulls the log, removes files/v113, the log and args.txt).
- Anonymous `mmap(PROT_READ | PROT_WRITE | PROT_EXEC)`: ok; arm64 code written there runs (returns 42).
- `dlopen("libffd113spike.so")` from the APK's lib dir: ok (an app may not map executable code from its writable files dir at targetSdk 29+, so the
  engine must be packaged in the APK, as it will be).
- dynarmic (oaknut code cache, anonymous RWX; Linux has no MAP_JIT), the 4 GiB guest reservation, the loader and the 1.1.3 lib from files/v113:
  600 frames ran, exit 0. Render avg 1.56 ms; JIT spikes 35.8 / 65.2 / 126.5 ms at frames 0 / 14 / 48 (no warm-up list), 216.7 ms at frame 284 (the title
  load, not JIT); 54k guest instructions translated.
- SELinux: the RP5 runs **permissive** (`permissive=1` on every avc line), so success alone proves nothing for enforcing phones. But permissive mode still
  logs each policy denial, and the run logged **none** for the app's domain (15 avc lines in the window, all from system components): the policy
  itself allows execmem for the app. Remaining risk: a stock enforcing phone; check once on one. If it ever fails: dual-mapped W^X (memfd_create +
  two mappings, RW for the emitter, RX for execution; oaknut would need a dual-view code block), or ashmem on old Android. Not needed on the RP5.

## 7. First-run import UX

1. Welcome screen (today's 1.2.0 text): "This app plays Final Fantasy Dimensions from your own copy. Choose the files you got from Google Play."
2. One picker for any files of either version (multi-select on Android, a folder or files on desktop). The app hashes them and shows what it found:
   "Version 1.2.0: complete. Version 1.1.3: the OBB is missing." with a button to add more files.
3. Extract + verify with a progress bar; nothing is written to the final place until every file of that version checks out.
4. No version question (owner decision 12-10). Both complete: the app plays `last_version` if set, else 1.2.0; only one: that one. The version is
   an F1 setting ("Game version", restart needed). The welcome text says one save is shared by both versions and the version is a setting.
5. Re-import / remove a version from the F1 menu (done 12-10: Import game files, Remove <v> game files); removing never deletes saves.

**Done 12-10 (work item 5, desktop builds with the 1.1.3 engine):**
- Welcome text names both versions' files. One folder pick; `import_from` (src/host/import.c) imports every complete version in it (D2a):
  1.2.0 as before; 1.1.3 = the game APK + the OBB found by SHA-256 in the folder or one subfolder level (Play keeps the OBB in its package folder),
  `lib/armeabi/libjniproxy.so` extracted and checked against `ffd-1.1.3-extracted.sha256`, `res/raw` extracted, the OBB copied with its hash
  checked on the fly (`.tmp` + rename) into `v113/game`. A partial 1.1.3 set names the missing file. Builds without the engine keep the
  "plays 1.2.0 only" message.
- After the import: 1.1.3 only -> it starts (import_prepare returns 3, main_sdl.c hands over to `launcher_app` after `SDL_Quit`); both ready ->
  no question since 12-10 (the D1b box is gone): `last_version` if set, else 1.2.0.
- F1 menu (settings_ui.c, both hosts through `settings_host_t`): **Game version** (top row, both imported; next start; note "Restart the game to
  play version X"), (the **Copy saves** row of the first build is gone since 12-10: one shared save), **Import game
  files...** (1.2.0 host in app mode: folder picker, imports the versions in it except the one playing; afterwards the two rows above appear).
  Menus with more rows share the old panel height (rows 33 -> 31/29 px); with the 1.2.0-only row set every F1 pixel is as before.
- The 1.1.3 window host started by the launcher (`FFD_LAUNCHER=1`) titles its window "Final Fantasy Dimensions 1.1.3 (recomp)" and gets the
  Game version + Copy saves rows (datadir.c is linked into v113host, the same source) and, since 12-10 later, the Import row too: main_win.c
  calls `import_more()`, which the engine object leaves undefined so it binds to src/host/import.c in ffd (as SDL's symbols do); standalone
  ffd113-win links `src/v113/launcher_stub.c` (a no-op, never in the engine object). Test: an install with only 1.1.3, F1 Import on a folder
  with both versions -> 1.1.3 skipped (playing), 1.2.0 imported, Game version + Copy saves rows shown.
- Tests (FFD_DATA_DIR + FFD_IMPORT_DIR, hidden window; FFD_IMPORT_DIR also drives Import game files and never shows a dialog): 1.1.3 folder ->
  imported, plays 1.1.3; folder with both -> both imported (OBB + lib hashes = the pinned ones), plays 1.2.0, or 1.1.3 with
  FFD_GAME_VERSION=1.1.3; APK without OBB -> "missing: the data file"; 1.2.0 only -> as before; F1 Import on a 1.2.0 install -> 1.1.3 added,
  rows shown; Game version row from either engine writes last_version; Copy saves from the 1.1.3 menu -> applied at the next 1.1.3 start only
  (a 1.2.0 start in between leaves it), save byte-identical to the 1.2.0 one and kept through the game's start-up check. Gates on the one
  binary: oncheck 13/13, autocheck 6/6, 1.1.3 route 5/5, walk 789476, quitgate fixed-term + real-close.
- **Remove <other version> game files** (12-10 later, ORCH item 4; F1 row `R_REMOVE`, both hosts, press twice): never the playing version,
  never saves. `datadir_remove_game` drops the version's `import=` line first, then deletes its game folder (`v1xx/game`, or 1.2.0's old root
  `game/`; a guard refuses any path that is not a folder named `game` inside the data root). Re-import = Import game files (a non-playing
  version is re-imported over its existing copy: every file goes through `.tmp` + rename). Tests (1.1.3 playing, both imported): Remove 1.2.0
  -> v120/game gone, config without its line, v120/ffd-data/save.bin byte-identical, the menu drops to the one-version rows; Import from F1 ->
  1.2.0 back (pinned hashes), plays; Import again over the copy -> files rewritten, hashes pinned, no `.tmp` left.
- Open: Android (item 7 device tools, then item 4 Android).

## 8. Third-party notices

Add to each platform's THIRD-PARTY.txt (tools/mac/THIRD-PARTY.txt and the Linux / Android equivalents), only when the 1.1.3 engine is in the build:
- dynarmic (Vita3K fork, pinned commit e6fc9c5d) - 0BSD
- mcl, oaknut, robin-map, fmt - MIT; zydis, zycore - MIT (x86_64 builds only: the disassembler/encoder for the x64 backend); xbyak - BSD-3-Clause
  (x86_64 backend only); biscuit - MIT (RISC-V backend: not built)
- Boost (headers only, 1.86) - BSL-1.0
Full licence texts go in the notice file as today's entries do (the 0BSD and MIT texts are short). No GPL code is involved (checked: catch and unicorn
are test-only and never built).

**Done 12-10 (ORCH queue 3):** `tools/v113/THIRD-PARTY-v113.txt` = the list above for arm64 builds (dynarmic, mcl, oaknut, robin-map, {fmt},
Boost headers) with the full licence texts copied verbatim from the pinned sources in build/third_party (0BSD, MIT x4, BSL-1.0). Appended to the
platform's THIRD-PARTY.txt only when the build has the engine: macOS `tools/package-macos.sh` and Linux `tools/linux/package.sh` check `nm build/ffd`
for `ffd113_main` (Linux has no engine build yet: nothing changes there); Android: the Gradle task `mergeNotice` writes
build/generated/notice/THIRD-PARTY.txt (tools/android/notice + the engine file when dynarmic is fetched, the CMake condition) into the APK assets.
Checked: FFDimensions.app and the cov APK carry it. x86_64 entries (zydis, zycore, xbyak) wait for an x86_64 engine build; Windows is on hold.

## 9. Per-platform packaging

| Platform | Package | Notes |
|---|---|---|
| macOS (arm64) | `FFDimensions.app` (today), both engines in the one executable | notarisation, see below |
| Linux (x86_64, arm64) | AppImage / tarball as docs/PLATFORM-LINUX.md | x86_64 uses dynarmic's x64 backend (xbyak, zydis): needs its own test run (only arm64 was measured) |
| Android | one APK, `arm64-v8a` | section 6; the JIT warm-up list (below) ships per version |
| Windows | ON HOLD (ORCH) | x64 backend + W^X handling when resumed |

**Packages built 12-10 (worker M, ORCH queue item 4; nothing installed or published):** macOS `make dist` (or `cmake --build build/obj
--target dist`): FFDimensions.app 43 MB (Contents/MacOS/ffd 21.1 MB with both engines, ad-hoc signed), zip 26.3 MB, dmg 27.2 MB; README.txt =
tools/mac/README-dist.txt (both versions, the Windows README's layout); the zip is checked for game files (same rules as tools/win/package.sh).
Checked: the packaged binary imports both versions from one folder (FFD_IMPORT_DIR, FFD_NO_DIALOGS) and plays 1.1.3 and 1.2.0 to their titles;
THIRD-PARTY.txt has the 1.1.3 entries. Android `assembleRecompRelease` (owner id, unsigned, NOT installed): 54.2 MB (debug cov APK 84.4 MB);
libffd113.so 12.4 MB stripped (no .debug, no .symtab; exports ffd113_main + ffd113_set_import), libmain.so 19.4 MB, libSDL3.so 2.2 MB, all
stored uncompressed; assets/THIRD-PARTY.txt with the 1.1.3 entries; no game files. About 7.1 MB of libffd113.so was a second Dawn + Tint
(libmain.so has 8.4 MB of its own). **Since fbf75d1 libffd113.so links libmain.so's Dawn** (DT_NEEDED libmain.so; 72 wgpu* imports from
libmain's 277 exported ones; the Linux shape): libffd113.so 12.4 -> 2.4 MB, release APK 54.2 -> 44.2 MB.

**Signing (owner decision 12-10): only Android is signed.** macOS stays ad-hoc signed and not notarised (the README's right-click > Open);
without the hardened runtime the JIT needs no entitlement (dynarmic's oaknut CodeBlock maps its cache with MAP_JIT and toggles
`pthread_jit_write_protect_np`, which works without hardened runtime), so `allow-jit` is not a to-do. Windows ships unsigned (its README covers
SmartScreen). Android: `android/app/build.gradle` signs the release build only when FFD_KEYSTORE, FFD_KEYSTORE_PASSWORD, FFD_KEY_ALIAS and
FFD_KEY_PASSWORD are set (environment or ~/.gradle/gradle.properties); without them `assembleRecompRelease` builds
app-recomp-release-unsigned.apk (both checked 12-10, the signed one with a throwaway key: apksigner v2 verifies). Creating the real key is the
owner's step before the first Android release (docs/PLATFORM-ANDROID.md "Release signing").

**D5b hardening (12-10, ORCH queue item 2):** jit-warm.blocks format version 1 = a header line `ffd113-jit-warm 1 <SHA-256 of the 1.1.3
libjniproxy.so>` (computed from the loaded file, `g32_image_sha256`, shared SHA-256 in `src/runtime/sha256.c`, moved out of import.c), then
one location descriptor per line (16 lowercase hex digits + LF). `cpu.cpp` accepts a file only whole: header for this library, every line well
formed (a truncated last line fails), every entry's PC inside the library's executable PT_LOAD segments (`g32_image_exec`); otherwise one log
line ("ignored and deleted (<reason>)"), the file is deleted and the session starts empty (the list is rewritten at the next save). Only blocks
inside the library's code are recorded. `datadir_drop_jit_list` deletes `v113/jit-warm.blocks` (+ `.tmp`) when 1.1.3 is removed
(`datadir_remove_game`) or (re-)imported (`import113`). Tested on the Mac window host: fresh (header + 9603 blocks), reload, and garbage /
truncated / wrong-hash / empty / old headerless / out-of-range / uppercase files (each: reason logged, deleted, rc 0, new list saved); app-mode
import over a planted list + .tmp (both deleted); remove of 1.1.3 (list + game gone, saves kept). Developer lists (FFD113_JITWARM, D5c) keep the
headerless format.

JIT warm-up (docs/V113-PROTO.md "JIT warm-up"): a list of guest block addresses per 1.1.3 binary removes the 40-60 ms compile hitches on the RP5.
It is derived from the game binary (addresses only), so it is generated, not committed (D5).

**D5b done 12-10 (per-user warm list, ORCH queue 2):** `src/v113/cpu.cpp` `g32_jit_user_open` / `g32_jit_user_save`: at start the 1.1.3 window host
loads `<v113 data>/jit-warm.blocks` (FFD113_DATA: `v113/` of the data folder) into the warm-ahead list and marks its blocks as known; blocks
translated later are collected in memory (cap 150,000 blocks, about 2.5 MB; the route records ~23,000) and the old + new list is written
`.tmp` + fsync + rename at every pause (focus loss, F1, Android background) and at exit. On by default when the launcher started the host
(`FFD_LAUNCHER`); `FFD113_JITUSER=1` turns it on for standalone tests; an explicit `FFD113_JITWARM=list` (D5c, owner builds: a list generated with
tools/v113/jitwarm.sh, kept in build/, never in git or packages) replaces it. The engine's logs now also go to logcat on Android (tag ffd113).
Mac: three sessions 12,764 -> 12,795 -> 12,832 blocks (each loads, warms, appends only new ones; no `.tmp` left). RP5 (cov app, route script,
`androidroute.py --keep` then `--reuse`): session 1 saved 22,873 blocks, session 2 loaded them (and saved 22,951). Worst render time per 2-second
window of the window host (`[win]` lines), windows 3 to 265 (the first two are boot + the title load): worst frame 921 ms -> 202 ms; windows with a
frame over 40 ms 42 -> 11; mean of the window maxima 45.9 -> 24.7 ms. One pair of runs (device timings vary; **Debug cov APK with dynarmic at -O0: see docs/V113-PROTO.md "Hitch causes"**); session 2 still has 5 windows of
120-165 ms where session 1 had none (not JIT: nothing new is translated there; loads / GPU), left open.

## 10. Owner decisions

**D1. How the version is chosen when both are imported.** REPLACED by the owner decision 12-10: no version question anywhere (desktop and Android).
Import whatever is complete; both present = play `last_version` if set, else 1.2.0; one = that one. "Game version" stays an F1 setting (restart to
apply); "Import game files..." and "Remove <other> game files" stay (Remove never touches the save).

**D2. Import both versions or one.**
- (a) Import every complete version found. (b) Ask which one to keep. **Recommendation: (a)**: disk cost is ~210 MB per version, and the user picked the files.

**D3. Saves across versions.** REPLACED by the owner decision 12-10: ONE save folder `<root>/saves` shared by both engines (section 3), moved in from the
old per-version folders at the first start (newer by mtime wins, the other kept as `save.bin.from-<version>`). No copy action.

**Import files (12-10):** 1.2.0 needs only `base.apk`, `split_config.arm64_v8a.apk` and `split_asset_pack.apk` (each SHA-256 matched);
`split_config.en.apk` and `split_config.xhdpi.apk` are accepted and ignored. Put all files in one folder: on desktop the 1.1.3 OBB may be anywhere
inside it; on Android it must sit next to the APK (the system picker multi-selects within one folder only). Android welcome text is short and
the message box scrolls (`FfdActivity`, below).

**D4. Which version is the default for a new user with both.**
- (a) 1.2.0 (newer content, the main port, RP5-tested). (b) 1.1.3. **Recommendation: (a).**

**D5. How the JIT warm-up list ships.**
- (a) Generated at build time from the route (needs the game files on the build machine) and bundled. (b) Recorded per user while playing, saved in
  `v113/jit-warm.blocks`, merged each session (the first play of a scene still hitches once). (c) Both: (b) seeded by (a) where the build machine has
  the files. **Recommendation: (b)** for release builds: nothing derived from the game binary is distributed, and after one play the hitches are gone;
  (c) for the owner's own builds.

**D6. Settings sharing.** (a) One `settings.ini` for both (section 5). (b) One per version. **Recommendation: (a).**

**D7. Desktop binary shape.** (a) One executable with both engines. (b) Two executables in one package with a small launcher.
**Recommendation: (a)** in the long run (one place for settings, input, the F1 menu); (b) is the quick path if the symbol clash work (section 6) has to
wait, and the user sees no difference.

**D8. Old installs.** (a) Move the existing 1.2.0 data into `v120/` at the first start (section 3). (b) Leave 1.2.0 at the root, put only 1.1.3 in a
subfolder. **Recommendation: (a)**: one layout for every version, with the fallback reader for a failed move.

## 11. Work items (once the decisions are in)

1. `config/ffd-1.1.3.sha256` (+ extracted) and the detection table in import.c (section 2).
2. Data folder layout + migration (section 3).
3. saves113.c folded into saves.c (section 4).
4. One build with both engines: desktop (section 6), then Android (JIT memory check first).
5. First-run UX (section 7), F1 "Game version" row.
6. Notices (section 8), packaging per platform (section 9), the warm-up list per D5.
7. RP5 gates for both engines inside the app.

## 12. Where each decision lives (working defaults, ORCH 12-10)

The owner was busy; ORCH set the section 10 recommendations as working defaults. Each one sits behind one small seam so it can change alone.

| D | Working default | Code |
|---|---|---|
| D1 | 12-10 owner: no question; `last_version` else 1.2.0 | `launcher_choose` (`src/host/launcher.c`) on `datadir_last` / `datadir_set_last` (`src/host/datadir.c`); F1 row Game version (`settings_ui.c`) |
| D2 | (a) import every complete version | `import_from` / `import113` (`src/host/import.c`); `g_skip` keeps the playing version out of F1 Import |
| D3 | 12-10 owner: one shared save folder `<root>/saves` | `datadir_paths` (`saves`), `datadir_migrate_saves` (`src/host/datadir.c`) |
| D4 | (a) 1.2.0 | `DEFAULT_VERSION` in `src/host/datadir.c` |
| D5 | (b) per-user warm list `v113/jit-warm.blocks`; (c) only for owner builds | `g32_jit_user_open` / `g32_jit_user_save` (`src/v113/cpu.cpp`), called by `src/v113/main_win.c` (`JIT_USER_CAP`); (c) = `FFD113_JITWARM` |
| D6 | (a) one `settings.ini` | `datadir_settings_path` (`src/host/datadir.c`), used by `src/host/main_sdl.c` |
| D7 | (a) one executable | `ffd113engine` (src/v113/CMakeLists.txt), `FFD_WITH_V113` (CMakeLists.txt), `launcher_cli` / `launcher_app` (`src/host/launcher.c`) |
| D8 | (a) move old 1.2.0 data into `v120/` + fallback reader | `datadir_migrate`, `pick120`, `DATADIR_MIGRATE_DEFAULT` (`src/host/datadir.c`) |

## 13. Android message box (12-10)

SDL3's Android message box (`SDLActivity.messageboxCreateAndShow`) has no ScrollView: on a 1920x1080 landscape device the old long welcome text
pushed the buttons off screen, so a touch-only player could not continue. Fix: `android/app/src/main/java/com/ffdimensions/recomp/FfdActivity.java`
extends `SDLActivity` (the manifest names it; SDL's Java files stay untouched) and overrides `messageboxCreateAndShow` with the same buttons, ids,
flags, ENTER/ESCAPE keys and result signalling (`messageboxSelection` + the dismiss listener), but the text sits in a ScrollView capped at 45% of the
display height, so the button row is always visible; any exception falls back to `super`. Libraries (`SDL3`, `main`) are unchanged. The adb tools
launch `com.ffdimensions.recomp/com.ffdimensions.recomp.FfdActivity` now.
