# Building FFDimensions-Recomp

You need your own copy of the game: the recompiler reads the game's library to generate C code, and that code (`build/gen`) and the
game files (`orig/`) are never committed. The steps below were written for the project's own machines; `<build root>` and similar placeholders stand for folders you
choose (the scripts take them as arguments).

## Target build

| File | SHA-256 |
|---|---|
| 1.2.0 `libjniproxy.so` (engine, from `split_config.arm64_v8a.apk`) | `d344f67e…cdd5f9` |
| 1.2.0 `main.obb` (data, from `split_asset_pack.apk`) | `04646b37…2b3` |
| 1.1.3 `ffd-1.1.3.apk` | `f6c5f42e…78fd4` |
| 1.1.3 `main.113.com.square_enix.android_googleplay.ffl_gp.obb` | `94faf900…a2e29` |

Full hashes for all five 1.2.0 Play splits and for 1.1.3 are in [config/](config). The 1.2.0 splits are signed with Square Enix's
2011 certificate (SHA-256 `85:75:D9:7A:79:6E:08:F9:FE:88:87:C3:D8:3A:B7:8C:52:75:BA:4A:69:14:94:ED:47:F5:66:AB:DA:C5:E4:95`).

## Setup

1. Install FFD from Google Play on an arm64 Android device, then pull the splits:
   ```bash
   adb shell pm path com.square_enix.android_googleplay.ffl_gp
   adb pull <each path> apks/
   ```
2. Verify and extract into `orig/`:
   ```bash
   tools/extract.sh apks/
   ```
3. Nothing else: `analysis/functions.tsv` and `analysis/jumptables.txt` (the library's function list and jump tables, from a
   Ghidra analysis) are part of this repository, so Ghidra is not needed. The data-file tools (`tools/obb-extract.py` and the
   `tools/datafiles` readers) are in [FFDimensions-Decomp](https://github.com/ogdanimal/FFDimensions-Decomp).

## Build (all platforms)

One build system, `CMakeLists.txt`. On Linux and macOS `make` is a thin wrapper: it runs `tools/fetch-deps.sh` once,
configures CMake into `build/obj`, and builds. The executables land in `build/ffd` and `build/ffd-headless`.
`make -j10`, `make app` / `make dist` (macOS), `make clean` and `CMAKE_GENERATOR=Ninja make` work. Without make:
`cmake -S . -B build/obj && cmake --build build/obj -j`. The recompiler runs inside the build (outputs `build/gen`;
one `funcs_NNN.c` count only known after a run, so it is run at configure time if missing, then globbed). Windows:
`tools/win/build.bat` (below). macOS specifics: [docs/PLATFORM-MACOS.md](docs/PLATFORM-MACOS.md); Linux release package:
[docs/PLATFORM-LINUX.md](docs/PLATFORM-LINUX.md); Android (Gradle project in `android/`, release checks and signing):
[docs/PLATFORM-ANDROID.md](docs/PLATFORM-ANDROID.md); Windows: [docs/PLATFORM-WINDOWS.md](docs/PLATFORM-WINDOWS.md). How the recompiler
and runtime work: [docs/RECOMPILER.md](docs/RECOMPILER.md).

## Build and run (Linux)

Needs clang, make, cmake, curl, Python 3.10 or newer with venv (the pinned pyelftools needs 3.10; macOS ships 3.9, so use a newer one, e.g. from Homebrew), and the setup steps above (`analysis/functions.tsv` and
`analysis/jumptables.txt` are committed, so Ghidra is only needed to regenerate them). The first `make`
runs `tools/fetch-deps.sh`, which puts Dawn (WebGPU, prebuilt), SDL3 (built static) and the Noto fonts into
`build/deps`. The 1.1.3 engine (`libffd113.so`) also needs `tools/v113/fetch-dynarmic.sh` once (dynarmic and Boost headers, pinned
by hash); without it `make` builds 1.2.0 only. `make -j8` works on a fresh checkout (one fetch; a failed configure, for example without `orig/` or
`.venv`, leaves no `build/obj/CMakeCache.txt` behind, so the next `make` configures again). A second checkout (`git
worktree`) needs its own `.venv` or a symlink to one, and the game files: `orig/README.md` is tracked, so link
`orig/lib`, `orig/assets`, `orig/obb` and `orig/raw` one by one (a symlink of `orig` itself lands inside it).

```bash
python3 -m venv .venv && .venv/bin/pip install -r tools/recomp/requirements.txt
```
```bash
make -j
```
Window (`build/ffd`; mouse = touch, Shift+Esc quits, F12 = screenshot; keyboard or gamepad play the whole game:
arrow keys / WASD / d-pad / left stick walk on the field (a slight tilt turns on the spot) and move the game's own
menu cursor, Enter / Z / gamepad A = confirm, Esc / X / gamepad B = cancel (on the field: main menu), Start = menu,
C / gamepad X = the second softkey, Q / E / L1 / R1 = previous / next member (battle: next character); screens the
game only drives by touch (title menu, dialogs, battle commands and targets, config, formation, name entry) get a
light focus frame over their buttons that A taps (docs/NOTES.md "Gamepad UI"); losing focus pauses the game and its
sound like Android's `onPause`, unless `--run-unfocused`):
```bash
mkdir -p build/run && cd build/run && ../ffd ../../orig/lib/arm64-v8a/libjniproxy.so ../../orig/assets/main.obb ../../orig/raw
```
Headless (`build/ffd-headless`; renders offscreen only when a `--shot` is given):
```bash
mkdir -p build/run && cd build/run && ../ffd-headless ../../orig/lib/arm64-v8a/libjniproxy.so ../../orig/assets/main.obb ../../orig/raw 1000 gl.log --shot 599:title.png --tap 700:640:400 --shot 999:menu.png
```

Both hosts take the test script `--shot N:file.png`, `--tap N:x:y`, `--drag N:x0:y0:x1:y1:len[:hold]` (hold =
frames to stay at the end before the up, default 4; walking on the field is a drag from where the finger goes down),
`--autotap N0:period:x:y:N1` (a tap every `period` frames, pages story text), `--back N` (frame
numbers, surface pixels), `--key N:name:len` (hold `up`/`down`/`left`/`right`/`a` (= `confirm`)/`b`/`x`/`l`/`r`/`start`, or
`back` = the Android back key, for `len` frames; the window host with `FFD_VIRTUAL_PAD=1` also takes `pad-up`..,
`pad-a`, `pad-b`, `pad-x`, `pad-y`, `pad-l1`, `pad-r1`, `pad-start`, `stick-<dir>`, `stick-<dir>-slight` through an
SDL virtual gamepad), `--keys-until TAG` (stop older key events once TAG fires, e.g. a walk at `scene4`), `--goto N:x:y` (walk to a field
tile with the script d-pad; tag `goto` on arrival, `goto#2` for the second one), `--field-mode N:mode` and
`--battle N:formation` (start a battle with that formation id), `--name-entry N:member` (test shortcuts: field mode 0x30007 = world map viewer; the name entry screen), `--save save.bin` (start from a copy of this save file, see below), `--wav out.wav` (the mixed audio, 48 kHz stereo) and `--size WxH`; `ffd` also takes
`--frames N`, `--volume V` (0..1) and `--mute` (no audio device). The window plays sound through SDL3; headless
mixes on the wall clock so the game's sound queues drain as on a device.
Environment: `FFD_GPU=vulkan|gles|gl` picks the WebGPU backend, `FFD_GPU_CPU=1` uses Vulkan and accepts a
CPU adapter (llvmpipe: deterministic, for screenshots under WSL); `FFD_LANG=0|1|2|6|7|8` (ja, en, fr, zh-Hans,
zh-Hant, ko); `FFD_GL_TRACE=<frame>` or `<first>-<last>` logs every draw of those frames (a `trace frame N` line
starts each; per draw: texture, env mode and env colour, blend, depth, scissor, vertices); `FFD_DUMP_TEX=<dir>` writes uploaded
RGBA/RGB textures as `.pam`; `FFD_NO_PACE=1` (headless) skips the 60 fps wait; `FFD_TRACE_IMPORTS=1` logs
every call into host code; `FFD_AUDIO_LOG=1` logs OpenSL player calls, `FFD_AUDIO_DUMP=<dir>` writes each
player's PCM; `FFD_HIDDEN_WINDOW=1` (window host) makes no visible window, for test runs (add `--mute` or
`SDL_AUDIO_DRIVER=dummy`); `FFD_STALL=<frame>:<ms>[,...]` sleeps after those frames (audio tests; `FFD_AUDIO_PUSH=1` =
the old per-frame audio push, which logs its gaps); save test knobs `FFD_DIRECT_SAVES`, `FFD_SAVE_KILL_BEFORE_RENAME`,
`FFD_SKIP_SAVE_CHECK`, `FFD_NO_ERROR_BOX` (docs/NOTES.md "Saves"); `FFD_HOOKS=1|all|pad` logs field event script lines, map loads and name entry, `pad` also the field slide pad
(docs/RECOMPILER.md); name entry: the window opens a text box when you tap the name (or move the gamepad frame onto
it and press A): type, or use its on-screen keyboard (d-pad, A types, X deletes, L/R page, Start = OK, B = Cancel);
Enter = OK, Esc = Cancel; `FFD_NAME=<name>` skips the box and is the result (headless takes the default or
`FFD_NAME`, or opens the box with `FFD_TEXTBOX=1` for script keys). A window started with `--run-unfocused` needs
`SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS=1` for gamepad input (SDL drops it while unfocused). Under WSLg, `SDL_VIDEO_DRIVER=x11` lets `xdotool` click the window.

Starting tests from a save: every map entry writes the game's suspend save (slot 15 of `ffd-data/files/save.bin`),
so after one run reaches the world map, keep a copy of that `save.bin` **outside git** (e.g.
`build/fixtures/worldmap-66-84/save.bin`; it is game data) and start later runs with `--save` plus the title's Resume
taps (1280x720; the world map loads about 19 s in instead of 3 min):
```bash
--save <fixture>/save.bin --tap 700:640:400 --tap 820:1015:398 --tap 880:1015:398 --tap 1000:1096:347 --tap 1080:640:360
```
(Resume needs two taps; then Yes; then a tap closes "Load complete". Script tags such as `map1+N` follow from there.)
Other fixtures used for the gamepad UI (12-07, same Resume taps): `build/fixtures/town500-33-33` (first town, map 500,
inn and shops) and `build/fixtures/town500-potions` (same town at (18, 24) with 10 Potions, 0 Gil).

Settings (window host, all platforms; docs/NOTES.md "Settings"): **F1** or the gamepad's **Back / View** button opens
a settings menu over the paused game (language, window / borderless / exclusive fullscreen, window size or
resolution, VSync, master volume, pause in background; keyboard, gamepad or mouse); **F11** / **Alt+Enter** toggle
fullscreen. They live in `settings.ini` in the data folder (app mode), else `ffd-data/settings.ini` of the run
folder (`FFD_SETTINGS=<file>` overrides). The language defaults to the system's (ja, en, fr, zh-Hans, zh-Hant, ko,
else English) and applies at the next start; `--lang ja|en|fr|zh-Hans|zh-Hant|ko` sets it for one run (and
`FFD_LANG` still wins over both). Script keys `f1`, `f11` and `click-X-Y` (a left click through SDL's event queue)
drive it in tests.

Enhancements (gen 13, docs/NOTES.md "Image options", "Fast-forward", "Widescreen"; all off by default = the original
look, except widescreen (Fit window), motion smoothing (on) and the controller look (Auto)): scaling filter (Original / Sharp = sharp-bilinear / Nearest), 2x supersampling, post-process (Off /
CRT-lite / Sharp pixels = the game drawn at 640x384 and scaled up sharp-bilinear), widescreen (Fit window = the default since
12-10, 16:9 / 21:9, Off = the original 5:3 picture with plain black bars; the border art of 1.2.0 is never drawn) and the
fast-forward speed (2x / 3x / 4x). **Hold Tab** or
the gamepad's **right trigger** to fast-forward (sound muted meanwhile). The same keys in `settings.ini`:
`filter`, `supersample`, `post`, `widescreen`, `fast_forward_speed`, `controller_ui` (off / auto / on), `button_glyphs`, `upscale` (off / scale2x / scale3x / xbr4x), `motion_smoothing` (on by default: the field drawn at 60 fps between the game's 30 Hz steps, one step of display lag; off = the original; `FFD_MOTION_SMOOTH=0|1` pins it); `ffd-headless` reads them from `FFD_SETTINGS`
(tests; never written), and the script key `ff` holds fast-forward.

Linux release: `tools/linux/package.sh` → `build/dist/FFDimensions-linux-x64-<git describe>.tar.gz` (ffd, fonts,
README.txt, THIRD-PARTY.txt, a .desktop file + icon; no game files; runs on glibc 2.34+), see `docs/PLATFORM-LINUX.md`.

On macOS, `make app` builds `build/FFDimensions.app`, which imports your own game files on first run (see
`docs/PLATFORM-MACOS.md`).

## Build and run (Windows x64)

Needs the LLVM 20 release for Windows (`clang+llvm-20.1.8-x86_64-pc-windows-msvc`) and the Visual Studio 2026 (18)
Build Tools with "Desktop development with C++". From WSL, `tools/win/build.sh` generates the C, copies everything to
`<build root>` and builds `ffd.exe` / `ffd-headless.exe` there with CMake + Ninja (Dawn D3D12, SDL3 static, static
CRT). `ffd.exe` with no arguments imports your game files on first run, as on macOS. `tools/win/package.sh` makes the
release zip (`<build root>\dist\FFDimensions-windows-x64-<git describe>.zip`: ffd.exe with icon, DLLs, fonts,
README.txt; no game files). Details and the Windows gotchas:
`docs/PLATFORM-WINDOWS.md`.

## Layout

- `config/`: pinned hashes
- `tools/`: extract, build and package scripts; `tools/recomp/` is the ARM64 → C recompiler; `tools/win/` the Windows build scripts
- `CMakeLists.txt`: the CMake build for Windows, macOS and Linux (`Makefile` = thin wrapper on Linux/macOS)
- `src/runtime/`: loader, relocations, host thunks, libc/pthread/GL/OpenSL shims, fake JNI; `win32.c` = the POSIX
  pieces on Windows
- `src/gfx/`: GLES 1 state tracker on WebGPU (Dawn)
- `src/host/`: hosts (`main_sdl.c` window, `main_headless.c`), the shared start-up/test script (`game.c`), the
  window's name-entry text box (`textbox.c`), the launcher (`launcher.c`, `datadir.c`, `import.c`)
- `src/v113/`: the 1.1.3 engine (dynarmic CPU, imports, hooks, its hosts); built as `ffd113engine.o` (macOS),
  `libffd113.so` (Linux, Android) or `ffd113.dll` (Windows) and loaded by the launcher
- `src/third_party/`: stb_image (PNG decoding for Java's `loadTexture`), stb_image_write (screenshots), stb_truetype (text), stb_vorbis (the title music under the first-run screens)
- `analysis/`: the library's function list and jump tables (Ghidra exports the recompiler reads)
- `docs/NOTES.md`: findings about the binary
- `docs/RECOMP-PLAN.md`: runtime survey and the recompiler / runtime design
- `docs/DATA-FORMAT.md`: the `main.obb` archive and the files in it
- `docs/RECOMPILER.md`: how the recompiler and runtime work, and current status
- `orig/`: your extracted game files (ignored)

