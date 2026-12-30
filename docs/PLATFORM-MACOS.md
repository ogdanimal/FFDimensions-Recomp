# macOS (Apple Silicon)

One app (`build/ffd`, SDL3 Cocoa + Dawn Metal + CoreAudio) plays both game versions; `build/ffd-headless` renders without a window. Released since v0.1.0 as
`FFDimensions-macos-arm64`. Worked on and tested on an M4 with macOS 26.3 and Command Line Tools only (Apple clang, no Xcode, no Homebrew). Sections with a date
tell what was measured then.

## Setup

```bash
tools/extract.sh <your game files>/ffd-1.2.0     # the Play splits; uses shasum -a 256 when sha256sum is missing
python3 -m venv .venv
.venv/bin/pip install capstone==5.0.9 pyelftools==0.32 cmake
PATH=$PWD/.venv/bin:$PATH make -j10              # first run: tools/fetch-deps.sh (Dawn darwin-arm64, SDL3 from source, fonts)
```

- **Python:** the system `python3` is 3.9.6. `tools/recomp/requirements.txt` pins pyelftools 0.33, which
  needs Python 3.10 or newer, so on 3.9 install 0.32 as above (requirements.txt is unchanged). The output is
  **byte-identical** to Linux (Python 3.14 + pyelftools 0.33) at main 232513a:
  `cat build/gen/*.c | shasum -a 256` = `a7d0d787…af902486` on both. A newer Python (uv, 3.12+) also works.
- **cmake:** `pip install cmake` in the venv; `fetch-deps.sh` needs it on PATH only to build SDL3.
- **Dawn:** `dawn-darwin-arm64.tar.gz` from encounter/dawn v20260807.225922 (same release as Linux).

## Run

Window (mouse = touch, Shift+Esc twice quits; keep sound quiet on shared speakers):
```bash
mkdir -p build/run && cd build/run && ../ffd ../../orig/lib/arm64-v8a/libjniproxy.so ../../orig/assets/main.obb ../../orig/raw --volume 0.2
```
Headless title → story test (about 33 s, wall-clock paced):
```bash
R=~/Projects/FFDimensions-Recomp; mkdir -p $R/build/m4run && cd $R/build/m4run && $R/build/ffd-headless $R/orig/lib/arm64-v8a/libjniproxy.so $R/orig/assets/main.obb $R/orig/raw 1500 run.log --shot 599:title.png --tap 700:640:400 --shot 760:menu.png --tap 820:1010:396 --tap 880:1010:396 --shot 1499:story.png --wav title.wav
```
The window host takes the same `--shot/--tap/--wav` script plus `--frames N`. macOS has no xdotool. Real mouse
clicks need a person, or a tool with Accessibility permission to post CGEvents.

## What changed for macOS

| Where | Change |
|---|---|
| `CMakeLists.txt` (was `Makefile`) | On Apple, link Dawn with Metal/QuartzCore/IOSurface/IOKit/Foundation/CoreFoundation/CoreGraphics, and SDL3 with Cocoa/AudioToolbox/CoreAudio/CoreVideo/CoreHaptics/GameController/ForceFeedback/Carbon/AVFoundation/CoreMedia/UniformTypeIdentifiers + `-liconv` (`FFD_SDL_SYSLIBS`, placed between SDL and Dawn on the link line); `app`/`dist` custom targets run `tools/package-macos.sh`. The `Makefile` only wraps `cmake -S . -B build/obj` + `cmake --build` (12-07) |
| `tools/fetch-deps.sh` | `Darwin-arm64` → `dawn-darwin-arm64`; `getconf _NPROCESSORS_ONLN` instead of `nproc` |
| `tools/extract.sh` | `sha256sum` falls back to `shasum -a 256` |
| `src/runtime/elf_compat.h` (new) | `<elf.h>` when the host has one, else the ELF64 types and constants the loader uses |
| `src/runtime/font.c` | Executable path from `_NSGetExecutablePath` (there is no `/proc/self/exe`); without this, all text is blank |
| `src/runtime/imports_libc.c` | `clock_gettime`: the guest passes Linux clock ids; macOS numbers them differently (`CLOCK_MONOTONIC` is 6, not 1), so they are mapped |
| `src/host/main_sdl.c` | App mode (no positional args) calls `import_prepare()` (`import.c`) for the paths; Cocoa: `SDL_WINDOW_METAL`, `SDL_Metal_CreateView` + `SDL_Metal_GetLayer` → `WGPUSurfaceSourceMetalLayer` (plain C, no Objective-C); the view is destroyed after the GPU at exit |

## App bundle and first run

`make app` (runs `make`, then `tools/package-macos.sh`) builds `build/FFDimensions.app`: `Contents/MacOS/ffd` (the
window host), `Info.plist` (id `com.ffdimensions.recomp`, version from `android/app/build.gradle`, high-DPI, minimum system version = the
binary's deployment target), `Resources/fonts` (the Noto fonts; `font.c` looks in `../Resources/fonts` first)
and a generated placeholder icon (`tools/mkicon.c`: "FFD" on a blue square, no game art). It is ad-hoc signed
(`codesign -s -`), so it starts by double-click or `open build/FFDimensions.app`. The bundle holds no game files.

**App mode** is `ffd` with no positional arguments (what the bundle does). The data lives in
`~/Library/Application Support/FFDimensions/` (`SDL_GetPrefPath`), or in `$FFD_DATA_DIR` if set:
`config.txt` (import marker), `v120/game/` (the extracted `lib/arm64-v8a/libjniproxy.so`, `assets/main.obb`, `raw/`) and
`v120/ffd-data/` (saves); layout and the move of older installs (which had `game/` and `ffd-data/` at the top): docs/LAUNCHER.md section 3. The CLI form `ffd <lib> <obb> <raw dir>` is unchanged and still keeps saves in `./ffd-data`.
Options such as `--volume 0.2` work in both: `open build/FFDimensions.app --args --volume 0.2`.

**First run:** the app's own window (docs/FIRST-RUN.md; `firstrun.c`, `import.c`): Welcome, choose a folder or one .apks file, the import, "Your game is ready", then the
pixel art pages. If the window can't open, message boxes ask instead. Needed: `base.apk`, `split_config.arm64_v8a.apk` and `split_asset_pack.apk` of version 1.2.0,
and / or the APK and .obb of 1.1.3. Every file is checked against `config/*.sha256` (compiled in, hashes only), unpacked, checked again, then `config.txt` is written.
Later launches go straight to the game.

Env vars: `FFD_DATA_DIR=<dir>` (data folder, for tests), `FFD_IMPORT_DIR=<dir>` (skip the folder dialog and import from
that folder without any page; on an error it prints the message and quits). Neither it nor `--pixel-assets-import` goes through the first-run pages: see "The main thread" below. With `open`, pass them as `open --env FFD_DATA_DIR=...`.
**Reset:** quit the game and delete the data folder (this also deletes the saves).

Limits: ad-hoc signed and not notarized, so on another Mac Gatekeeper blocks the first launch ("Apple could not verify").
macOS 15 and later: System Settings > Privacy & Security > "Open Anyway" (then "Open Anyway" again and an administrator
password), or `xattr -dr com.apple.quarantine FFDimensions.app`. Right-click > Open only works on macOS 14 and earlier: on
macOS 15+ (checked on 26.3, 12-21) that dialog has no Open button.

**Oldest macOS: 13.0.** `CMakeLists.txt` sets `CMAKE_OSX_DEPLOYMENT_TARGET` 13.0 before `project()`, so every compile and
link gets `-mmacosx-version-min=13.0`, and `tools/fetch-deps.sh` builds SDL3 with `CMAKE_OSX_DEPLOYMENT_TARGET=13.0`. It records the target in
`build/deps/sdl3/deployment-target` and rebuilds SDL3 when the target changes. Dawn's prebuilt objects target
12.0 (`otool -l` LC_BUILD_VERSION minos on the objects in `libwebgpu_dawn.a`), so they don't raise the floor.
`tools/package-macos.sh` copies the binary's minos into `LSMinimumSystemVersion`. Checked 12-07: `build/ffd`,
`build/ffd-headless` and libSDL3.a report minos 13.0, and the link gives no newer-object warnings. Only run on
macOS 26.3 so far; nobody has tried an older Mac.

## Distribution package

`make dist` (`tools/package-macos.sh dist`) builds the app, then writes `build/dist/FFDimensions-macos-arm64-<git describe>.zip`
(`ditto -c -k --norsrc --noextattr --keepParent`: no `._*` AppleDouble entries; the signature still verifies after
`ditto -x` and after a plain `unzip`, checked 12-07) and a `.dmg` (`hdiutil create -srcfolder ... -format UDZO`,
no UI needed). Both hold one folder with `FFDimensions.app`, `README.txt` (`tools/mac/README-dist.txt`: what to bring, the first run, the Gatekeeper steps, where the
data lives), `THIRD-PARTY.txt` and `recomplauncher.json`. The script stops when the test hooks are on, when the program's download marker is not what `release/pack-source.txt`
says (`tools/pack/check-marker.sh`), on a build-machine path, or on any file it does not know. First sizes (12-07): about 25 MB zip, 26 MB dmg;
contents are the binary, the Noto fonts, the icon and Info.plist: no `.so`, `.obb`, `.apk`, `raw` or `save.bin` (checked
with `unzip -l`). Dry run from the unzipped package (12-07): `codesign --verify --deep` valid; `spctl --assess` rejects it
(ad-hoc, not notarized, as expected); with `FFD_DATA_DIR` + `FFD_IMPORT_DIR` the first launch imported in a few seconds, the
extracted `libjniproxy.so` and `main.obb` matched `config/ffd-1.2.0-extracted.sha256`, the title drew; a second launch
without `FFD_IMPORT_DIR` went straight in; `open --env ... --args ...` also worked. Careful: without `FFD_DATA_DIR` a test
run uses (and creates) the real `~/Library/Application Support/FFDimensions` and, with no import, waits on the folder
dialog.

## Save-fixture route on macOS

README "Starting tests from a save" works unchanged with `build/ffd-headless` (offscreen Metal): the route is A's
New Game > name entry > tutorial battle > map 301 > world map command from the A handoff, then copy
`<data dir>/ffd-data/files/save.bin` (here `build/route-mac/ffd-data/files/save.bin`) to
`build/fixtures/worldmap-mac/save.bin` (ignored; game data) and start with `--save` plus the Resume taps. Run on the M4
(12-07, headless, `FFD_HOOKS=1`): the full route from a clean data dir (A's command, 11600 frames) took 262 s wall;
`HELP` on map 301 at frame 9141, world map (66, 84) after it. Nothing in the route needs a key the Mac lacks (taps and
autotaps only). The fixture `save.bin` is 260000 bytes. A fresh run with `--save` and the README's Resume taps hit
`SetMapChange(2, 1, 0, 66, 84 ...)` at frame 1087 (about 27 s at the headless's ~39 fps; Linux says about 19 s) and the
world-map frame at 1500 matches the full-route one (same pixels as far as seen). Evidence in `build/route-evidence/`
(`route-worldmap.png`, `resume-worldmap.png`, `name.png`, `help.png`; ignored).

## The main thread (12-22)

**macOS ends an app that reads window events on any other thread** (an abort inside AppKit, no message of ours). Windows and Linux let it pass, so shared code that works there
can still end the Mac app.
- Found 12-22: the first pixel art import at the first start ended the app. The import runs on its own thread; right after a first import that thread was the first to
  check the game files, and import.c's `ui_pump()` read the events there. Now `ui_pump()` returns when it is not on the main thread (`SDL_IsMainThread()`).
- Rule: `SDL_PumpEvents`, `SDL_PollEvent`, windows and dialogs only on the main thread. A thread reports its progress in variables; the main thread draws it.
- It had not shown because my import tests went through the command line (`--pixel-assets-import`, `FFD_IMPORT_DIR`): no pages, no second thread.
  **Test an import through the first-run pages too** (docs/REFERENCE.md, "Tests by hand on the Mac and the RP5").

## The pixel art download (12-22)

- `src/host/net_mac.m` (NSURLSession): one request per call; all rules are in the shared packdl.c. What it sends and refuses: docs/orch/DOWNLOAD.md sections 8 and 13.
- One copy for both engines: the 1.1.3 engine object leaves `net_sys_fetch` undefined and binds to this one, as with `mac_pick.m`.
- Its answers come on a queue of the system's, while the caller waits on the download's thread and looks at `*stop` ten times a second. After a stop it still waits for the
  system's "completed", because the answers use the caller's memory. So `net_cancel()` is empty here, and two requests share nothing.
- In a package without an address the program holds no network code (`FFD_NET` 0; `check-marker.sh` looks for `NSURLSession` in the finished file).
- Quitting: the window's close button, Cmd+Q's quit request and SIGTERM end a running download at once, nothing is imported. Quitting during an import lets the import
  finish first (19 s with the final pack), then the app ends.

## Logs

`<data folder>/logs/`: `last-run.txt`, `previous-run.txt`, `last-crash.txt` (`src/host/poslog.c`, 12-22). Settings > Saves & Data > "Show log folder". The home folder is written as `~`.
`FFD_NO_LOGFILE=1` turns it off. Memory checks with Guard Malloc: docs/MEMORY-CHECKS.md.

## Settings menu (12-07, Worker M on A's gen 9 menu)

(Since v0.7.5 the menu has nine categories, the same on every system: docs/SETTINGS-BUILD.md. What follows about windows and full screen still holds.)

`settings.ini` is in the data folder next to `config.txt` (`~/Library/Application Support/FFDimensions/`, or `$FFD_DATA_DIR`); CLI runs use
`ffd-data/settings.ini` or `FFD_SETTINGS=<file>`. F1 / gamepad Back opens the menu over the paused game. Checked on the M4 (macOS 26.3, 2560x1440 display,
pixel density 1) with real CGEvent keys and clicks (`tools/mac/macctl.swift`, below):
- **Window modes.** Windowed: `SDL_SetWindowSize`. Fullscreen (`SDL_SetWindowFullscreen` with no display mode) is Cocoa fullscreen: the window gets its own Space,
  the menu bar and Dock hide, the Metal surface follows (`window pixel size 2560x1440`), going back restores the window at the same place and size
  (1280x720). The game keeps drawing correctly through the Space animation (about 1 s, during which the main thread is busy). The green window button and
  Ctrl+Cmd+F do the same thing behind our back; they used to leave `window_mode` at "windowed", so F11 needed two presses. Now `SDL_EVENT_WINDOW_ENTER_FULLSCREEN` /
  `LEAVE_FULLSCREEN` update the mode (only if the window's real flag agrees), so F11 / the menu start from the true state (logs `window entered fullscreen on its own`).
- **Exclusive fullscreen does not exist on macOS** in a useful form: asking for a display mode (the closest to 1280x720) gave the same 2560x1440 panel mode at 2x density,
  and the window still used a Space, so it looked like borderless; a real mode switch would only lower the resolution. So on macOS the Display row has two values,
  "Window" and "Fullscreen", the size row is the window size, and `window_mode=exclusive` in an old settings.ini is read as `borderless`. (Other platforms unchanged.)
- **Menu over a paused game.** With the menu open the game is paused as usual. Cmd+Tab away and back (real Cmd+Tab with Cmd held, fullscreen Space and windowed): the
  menu is intact, no key stays stuck, and with the menu closed `pause_unfocused` gives `suspend (sound paused)` on leaving and `resume (sound resumed)` on return.
  Unrelated host fix found here: a Space switch can hold back the key-up event for a second, so a held Right on the Display row auto-repeated and flipped
  fullscreen back; the menu now clears its repeat state after a window-mode / size change and ignores repeats that are more than 250 ms late (`settings_ui.c`).
- **Bundle.** `make dist` -> `FFDimensions.app`: the bundle's `ffd` with `FFD_DATA_DIR` writes `settings.ini` next to `config.txt` (checked: `window_mode=borderless` after
  choosing Fullscreen).
- **Test helper.** `swiftc -O tools/mac/macctl.swift -o build/macctl` (not shipped). `macctl key CODE [cmd+ctrl+alt+shift]`, `keydown/keyup CODE`, `click X Y`, `window PID`,
  `frontmost`, `activate PID` (macOS often refuses `activate`; click the window or Cmd+Tab instead: `keydown 55; key 48 cmd; keyup 55`). Key codes: F1 122, F11 103, Esc 53,
  arrows 123..126, Return 36. It needs Accessibility for the calling process; screencapture needs an unlocked screen (it was unlocked here). A synthetic Cmd+Tab
  without holding Cmd leaves the switcher open: press Esc (53). A fullscreen window is in its own Space, so `macctl window` (on-screen windows only) lists nothing for it
  while another Space is shown.
- Evidence `build/macos-evidence/settings/` (ignored): `1-menu-windowed.png`, `3-menu-fullscreen.png`, `5-back-fullscreen-menu.png`, `8-green-button-fullscreen.png`, ...
- Not checked: other Macs / a second display, a display that is not at density 1 (retina), Stage Manager.

## Gotchas

- **`-ffp-contract=off` must stay.** Apple clang contracts `a*b+c` into `fmadd` by default, and this host
  really has FMA. With the flag, the generated objects' `fmadd/fmsub` come only from the guest's own fused
  instructions (993 `fma()` calls in `build/gen` → 1008 instructions after inlining).
- **`__thread`** works as-is (Mach-O TLV). The guest's TLS is the fake `tpidr` block, not host TLS.
- **errno numbers differ** between bionic/Linux and Darwin above 34 (for example `EAGAIN` is 11 vs 35).
  `__errno` hands the guest the host's errno, which is harmless so far because the game doesn't branch on it.
  Map it if that changes.
- **`struct tm`** (`gmtime`) has the same LP64 layout on bionic and Darwin (with `tm_gmtoff`/`tm_zone`).
- Mac checks of the Linux docs' commands: `make -j10` builds both hosts in about 15 s after deps.

## Evidence (12-07, in `build/`, ignored)

- `build/m4run/{title,menu,story}.png` + `title.wav` (headless, 33 s, 48 kHz stereo; silent 0-5 s, BGM
  from 5 s at about -23 dBFS RMS, as on Linux)
- `build/m4win/{title,menu,story}.png` + `win.wav` (window, Metal on Apple M4, CoreAudio, `--volume 0.2`,
  0 underruns). The window's `menu.png` is byte-identical to the headless one.
