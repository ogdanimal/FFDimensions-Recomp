# Windows (x64)

Status 2026-12-07 (worker A): the Windows x64 build reaches the same point as Linux. Boot logos → title → menu →
New Game → opening story with sound, and from the save fixture the world map with walking (script keys, and the
SDL virtual gamepad's d-pad and stick in the window). Both hosts work: `ffd.exe` (SDL3 win32 window, Dawn D3D12,
WASAPI audio) and `ffd-headless.exe` (offscreen D3D12). App mode with the first-run APK import (`src/host/import.c`)
works too. Tested on Windows 11 with an RTX 5080, LLVM 20.1.8 clang and the VS 18 Build Tools.

Status 2026-12-10 (worker W, current main): built with `tools/win/build.sh <build root>`. The 12-08 Graphics B change had left
`bindGroupLayoutCount = 3` for a 2-entry array in `gl1_gpu_init` (out-of-bounds read in every build; on Windows a crash in Dawn right after
"max texture size"); fixed in 110be22. Then green: headless title/menu/story script with sound, the world-map walk from the save fixture
((66, 84) -> up (66, 80) -> left (62, 80)), app mode (hidden window): first-run import into `v120/`, the move of an old root `game/` +
`ffd-data/` into `v120/` (save.bin byte-identical, `config.txt` replaced in place), F1 Remove of a 1.1.3 install (read-only file and a
junction inside: the link removed, its target kept; the `import=ffd-1.1.3` line dropped, saves kept). F1 Import waits for the 1.1.3 engine
on Windows (the row needs `FFD_WITH_V113`).

SDL3.dll (12-10, ORCH decision in W-HANDOFF-1210): `ffd.exe` imports `SDL3.dll` (no VC runtime imports, static CRT inside);
`ffd-headless.exe` does not use SDL. Rechecked after the switch: window host world-map walk from the fixture (virtual pad `pad-up`, then
`stick-right` to the shore), app mode with a hidden window: first-run import into `v120/` (libjniproxy.so and main.obb equal to `orig/`),
title, menu, story. The older static install in `deps\sdl3` is unused (CMake pins `SDL3_DIR` to `deps\sdl3-dll`).

Build and debug switches (12-10): `build.sh` runs the generator under `nice -n 10 make -j4`, Ninja with `FFD_JOBS` jobs (default 4) and the
Windows build at BelowNormal priority. `FFD_DEBUGINFO=1 tools/win/build.sh ...` adds `-g` (PDBs next to the exes). `FFD_WIN_CRASHLOG=1`
(run time, `win32.c`) logs a fatal exception with module+offset frames to stderr; symbolize ours with
`llvm-symbolizer.exe --obj=ffd-headless.exe --relative-address 0x...` from the LLVM bin folder. `run.ps1` sets `SetErrorMode(0x8003)` so
nothing it starts can show a missing-DLL or crash dialog. Never start a Windows debugger from WSL (the LLVM `lldb.exe` needs
python310.dll and shows a system dialog without it).

## Toolchain

| Piece | What | Where on the dev PC |
|---|---|---|
| Compiler | LLVM release `clang+llvm-20.1.8-x86_64-pc-windows-msvc` (clang/clang++ GNU driver, target `x86_64-pc-windows-msvc`, `lld-link`) | `C:\dev\clang+llvm-20.1.8-x86_64-pc-windows-msvc` (`LLVM_ROOT`) |
| Libraries, CMake, Ninja | Visual Studio Build Tools 18 ("Desktop development with C++"): UCRT/MSVC libraries + Windows SDK via `vcvars64.bat -vcvars_ver=14.50`, bundled CMake 4.2 and Ninja. **MSVC toolset pinned to 14.50** (`FFD_MSVC_VER`): the 14.52 STL refuses clang 20 (`STL1000`, wants Clang 22), so 14.50 is installed side by side and `build.bat` stops (exit 3, lists what is installed) when it is missing; it never falls back | `C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools` (`VSDIR`) |
| WebGPU | Dawn `dawn-windows-amd64.tar.gz` from encounter/dawn, same release as Linux/macOS (`tools/fetch-deps.sh` `DAWN_VERSION`): `webgpu_dawn.dll` + import library, `dxcompiler.dll`, `dxil.dll` | `<root>\deps\dawn` |
| SDL3 | same tag as Linux (`SDL_REF`), built by `build.bat` as `SDL3.dll` with the same compiler and static CRT (since 12-10: one SDL per process, shared by `ffd.exe` and the 1.1.3 engine `ffd113.dll`, as libSDL3.so on Android) | `<root>\deps\sdl3-dll` |

Our modules (`ffd.exe`, `ffd113.dll`, `SDL3.dll`) link the CRT statically (`/MT`, `CMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded`).
Dawn is a DLL with a C API (we only use the header-only `webgpu_cpp.h` wrapper), so its CRT is separate from ours. **But the
prebuilt `webgpu_dawn.dll` and `dxcompiler.dll` import the VC++ 2015-2022 runtime** (`MSVCP140.dll`, `VCRUNTIME140.dll`,
`VCRUNTIME140_1.dll`; Dawn also `MSVCP140_ATOMIC_WAIT.dll`; found in the RC1 check 12-10 with `objdump -p`). The package does not
ship them, so a PC without the "Microsoft Visual C++ Redistributable" (x64) could not load Dawn. **Decision (a), 12-10:** `tools/win/package.sh`
ships the four DLLs app-local next to `ffd.exe`, copied from the Build Tools' newest `VC\Redist\MSVC\<ver>\x64\Microsoft.VC*.CRT` (never
System32). It checks that every runtime function the two Dawn DLLs import is exported by the copies, and that the runtime is at least the
toolset the Dawn DLLs were linked with (their PE linker version; Microsoft's rule for the redistributable); otherwise it stops.
`FFD_VCRT_ALLOW_OLDER=1` builds a test zip named `...-oldvcrt` anyway. 12-10: the Build Tools here have 14.50.35719, Dawn v20260807 was
linked with 14.51, so release zips wait for a Build Tools update (all 135 imported functions are present in 14.50). Checked with the
test zip unpacked on D: (`run.ps1 -ModulesAtSec 15 -ModuleFilter 'msvcp*,vcruntime*'` writes the loaded modules with their paths):
both engines load all four DLLs from the package folder, not System32's newer copies (the application folder is searched first;
these are not KnownDLLs). Not tested on a PC without the Redistributable (this one has it).
`_Float16` conversions and `__int128` arithmetic in the generated C come from clang's `clang_rt.builtins-x86_64.lib`
(CMake asks clang for its path).

## Build (from WSL)

```bash
tools/win/build.sh            # default root <build root>; never put build output on C:
```
It runs the generator here (`make build/gen/funcs.h build/gen/import_hashes.h`), then copies to the Windows root:
`src/` (sources, `CMakeLists.txt`, `tools/`, and `build/gen`), `deps/` (fonts from `build/deps/fonts`; Dawn and the SDL3
source are downloaded once), `game/` (`libjniproxy.so`, `main.obb`, `raw/` from `orig/`, for CLI test runs), and
calls `tools\win\build.bat <root>\src <root>\deps <root>\out` through `cmd.exe /c`. First build about 90 s (SDL3
included), then incremental. Output: `<root>\out\ffd.exe`, `ffd-headless.exe`, `SDL3.dll` and the three Dawn DLLs, `deps\fonts\`.

The generated C is the same bytes on both sides (12-07: `cat build/gen/*.c | sha256sum` = `207791af…1505d7` in WSL
and on D:). `build.bat` also works from any cmd window with the same three arguments.

`ffd.exe` is linked as a GUI program (`/SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup`): no console window opens when it is
started from Explorer. Its log still goes to stderr when the parent redirects it (run.ps1 does); started from an
interactive cmd it prints nothing. `ffd-headless.exe` is a console program.

## Run

From WSL, never through `cmd start`, `explorer.exe` or anything shell-execute (they open windows/dialogs on the
desktop): `tools/win/run.ps1` starts the program with `Start-Process -NoNewWindow`, redirects stderr to
`<WorkDir>\run.log`, prints the PID and stops it by PID after `-TimeoutSec`.

```bash
G='<build root>\game'
powershell.exe -NoProfile -ExecutionPolicy Bypass -File '<build root>\src\tools\win\run.ps1' \
  -Exe '<build root>\out\ffd-headless.exe' -WorkDir '<build root>\run\h2' -TimeoutSec 150 \
  -ArgLine "$G\\libjniproxy.so $G\\main.obb $G\\raw 1500 --shot 599:title.png --tap 700:640:400 --shot 760:menu.png --tap 820:1010:396 --tap 880:1010:396 --shot 1499:story.png --wav title.wav"
```
The game's arguments go in one `-ArgLine` string (PowerShell would take `--shot` as one of its own parameters);
environment variables go in `-SetEnv 'FFD_HOOKS=pad;FFD_VIRTUAL_PAD=1'`. The window host takes the same script with
`--frames N`; add `--volume 0.2` (shared speakers) and `--run-unfocused` (a window started from WSL may not get focus,
and an unfocused window pauses like Android's `onPause`).

**App mode** (`ffd.exe` with no positional arguments): the data folder is `SDL_GetPrefPath` =
`%APPDATA%\FFDimensions\` (game files under `game\`, saves under `ffd-data\`). On first run it asks for the folder
with the five Play splits and imports them (import.c). **For tests keep it off C:**: `FFD_DATA_DIR=<build root>\appdata`
and `FFD_IMPORT_DIR=<build root>\apks` (no dialogs):
```bash
powershell.exe -NoProfile -ExecutionPolicy Bypass -File '<build root>\src\tools\win\run.ps1' -Exe '<build root>\out\ffd.exe' \
  -WorkDir '<build root>\run\app1' -TimeoutSec 180 -SetEnv 'FFD_DATA_DIR=<build root>\appdata;FFD_IMPORT_DIR=<build root>\apks' \
  -ArgLine "--volume 0.2 --run-unfocused --frames 1500 --shot 599:title.png"
```

## Release package

```bash
tools/win/package.sh          # builds first; -> <build root>\dist\FFDimensions-windows-x64-<git describe>.zip
```
Since 12-29 everything `ffd.exe` needs lies in a folder per version beside it, `ffd-<version>\` (its DLLs, `ffd113.dll`, `deps\fonts\`): a private
assembly, named in `ffd.exe`'s manifest (`tools/win/ffd.exe.manifest`, `version-folder.manifest`). DLLs lying beside `ffd.exe` are never taken, so an
update, or a newer zip unpacked over the old folder, always starts one whole version. Without that folder Windows refuses the start (error 14001).

The zip holds one folder `FFDimensions-windows-x64-<version>\` with `ffd.exe`, `ffd113.dll` (the 1.1.3 engine), `SDL3.dll`,
`webgpu_dawn.dll`, `dxcompiler.dll`, `dxil.dll`, `deps\fonts\` (Noto), `README.txt` (both versions: the five Play 1.2.0 splits, the
1.1.3 APK + OBB, first-run import, the `%APPDATA%\FFDimensions\` layout `v120\` / `v113\`, the F1 version rows, reset, controls) and
`THIRD-PARTY.txt` (with the 1.1.3 engine's notices, tools/v113/THIRD-PARTY-v113*.txt, appended); the texts are
`tools/win/README-dist.txt` and `THIRD-PARTY.txt` (CRLF in the zip). Without a built `ffd113.dll` the script stops (the README
describes both versions) unless `FFD_PKG_NO_V113=1`. The script lists the zip and fails if anything else is in it (no `.so`,
`.obb`, `.apk`, game data, `raw/`, saves): it never holds game files.

Checked 12-10 (step 4, `tools/win/package.sh <build root>`, 13 files, 38 MB): the zip unpacked on D: and run from there in app mode
(hidden window, fresh `FFD_DATA_DIR`): import of a folder with both versions, 1.2.0 title, then `FFD_GAME_VERSION=1.1.3`: the launcher
loads ffd113.dll from the package folder, 1.1.3 title; exit 0 both.

Settings (F1 / gamepad Back, F11 / Alt+Enter; docs/NOTES.md "Settings") are saved in `%APPDATA%\FFDimensions\settings.ini`.

`ffd.exe`'s manifest adds `<activeCodePage>UTF-8</activeCodePage>` (`tools/win/ffd.exe.manifest`, a CMake source merged by lld-link
into the manifest it embeds; keep trustInfo out of that file, a second trustInfo merged into one Windows refuses to start). The C runtime
(fopen, getenv, argv) and the `*A` calls then take UTF-8 like SDL, process-wide (ffd113.dll too): data folders such as `D:\ffd test é`
work (12-11; before it, a non-ASCII path from the picker or `FFD_DATA_DIR` failed). Needs Windows 10 1903+.

`ffd.exe` carries an icon and a version resource: `tools/win/build.sh` builds the placeholder icon from
`tools/mkicon.c` (blue rounded square with "FFD", no game art) and turns it into `build/win/ffd.ico` (ImageMagick,
16..256 px), writes `build/win/version.txt` (`git describe --tags --always --dirty`), and copies both next to
`build/gen` on D:; CMake configures `tools/win/ffd.rc.in` with them (rc.exe from the Build Tools). The SDL window and
taskbar use that icon (`SDL_HINT_WINDOWS_INTRESOURCE_ICON`). A package made from uncommitted changes is named
`...-dirty`.

Checked 12-07 (worker A gen 8): the zip unzipped to a fresh `<build root>\dist\verify-<version>\`, `ffd.exe` run from
there in app mode (`FFD_DATA_DIR` = a new folder there, `FFD_IMPORT_DIR=<build root>\apks`): import of the five
splits, title (fonts from the package's `deps\fonts`), menu; `run\title.png`, `menu.png`, `run.log` in that folder.

Checked 12-07 (worker A gen 9, settings): `FFDimensions-windows-x64-feb359c.zip` unzipped to
`<build root>\dist\verify-feb359c\`, app mode with a fresh `FFD_DATA_DIR`: import, title, system locale read as
`en_US` → English, F1 menu (script key), Language → 日本語 with the restart note, `settings.ini` saved next to
`config.txt`; a second run started in Japanese (`run\`, `run2\` there; copies in `build/settings/win/`).

Checked 12-07 (worker A gen 10, after M's shared settings changes for Android/macOS): `FFDimensions-windows-x64-b05afac.zip`
unzipped to `<build root>\dist\verify-b05afac\`, the same app-mode run (import, title, F1 menu with all six rows, Language →
日本語, a second run in Japanese; copies in `build/gen10/winzip/`); the dev build's headless title/menu and the window's F1 menu
walked row by row by script keys (`build/gen10/win1/`); headless shop Sell with pad keys from the `sundries507` fixture and
`FFD_GL_TRACE=600-601` (`build/gen10/sell/win/`).

Checked 12-07 (worker A gen 11, story choices by pad + the focus reset fix): `tools/win/build.sh` green; headless DIVERGE
at the map 902 Moogle (pad keys: down x3 to Leave, B ignored, A = Leave; again, down, A = Armor shop, B out) and the
window's YES_NO at the map 505 inn through the SDL virtual gamepad (down, B ignored, A = No; reopened: the frame is back
on Yes and one A rests) on fixtures copied to `<build root>\fixtures` (`build/gen11/win/`). New zip
**`FFDimensions-windows-x64-c756c7d.zip`**, unzipped to `<build root>\dist\verify-c756c7d\`, app mode with a fresh
`FFD_DATA_DIR`: import, title, menu (`build/gen11/winzip/`).

Checked 12-07 (worker A gen 12, save safety + device-pulled audio): `tools/win/build.sh` green; headless on D:
(`build/gen12/out/win-*`): world-map fixture Resume (the map-entry save replaced through `MoveFileEx`, checksums ok),
suspend checksum broken (Resume hidden, Load works), random slots with status 3 (all hidden, no crash), truncated
save.bin (wiped as the original does, `save.bin.bak` kept), `FFD_SAVE_KILL_BEFORE_RENAME` (save.bin unchanged; the next
start removes the .tmp and resumes), save.bin a folder / read-only (`attrib +R`) / a folder without write rights
(`icacls /deny (WD,AD)`): each stops with its message. A hidden window (`FFD_HIDDEN_WINDOW=1`, dummy audio) with
300 / 1000 ms stalls: no gap in the `--wav`. New zip **`FFDimensions-windows-x64-822ffc9.zip`**, unzipped to
`<build root>\dist\verify-822ffc9\`, app mode with a fresh `FFD_DATA_DIR` and a hidden window: import, title, menu
(`build/gen12/winzip/`). Not checked on Windows: the message box itself (it would take focus on the owner's desktop;
checked under WSLg) and the "Error Code N" path (checked on Linux).

Test windows (owner 12-07): start Windows test runs with `-SetEnv "FFD_HIDDEN_WINDOW=1"` (no window; `--mute` or the
dummy audio driver) and `FFD_NO_DIALOGS=1` (since 12-10 always set by run.ps1; the older `FFD_NO_ERROR_BOX=1` still works); `run.ps1 -WindowStyle Minimized|Hidden`
exists for other programs (the game's own SDL window ignores it, and a minimised game window pauses).

## What changed for Windows

| Where | Change |
|---|---|
| `src/runtime/win32.{h,c}` (new) | The POSIX pieces the runtime uses, on Win32: a pthread subset (recursive mutexes on SRW locks with an owner + count, condition variables that release every recursion level, rwlocks that remember the writer so unlock knows which SRW release to call, TLS keys, threads via `_beginthreadex` with a 16 MB stack), `clock_gettime` taking **Linux clock ids** (REALTIME from `GetSystemTimePreciseAsFileTime`, the rest from `QueryPerformanceCounter`), `usleep` on a high-resolution waitable timer, `mkdir`, `S_ISREG`, `fseeko`/`ftello`, `realpath` (`_fullpath`), the executable path, `VirtualAlloc`. Include it before `runtime.h` (the runtime's one-letter argument macros must not be defined while system headers are parsed). Compiles to nothing elsewhere |
| `src/runtime/runtime.c` | Image and thunk region from `VirtualAlloc` instead of `mmap` (reserve-only `PAGE_NOACCESS` for the thunks, as `PROT_NONE`) |
| `src/runtime/imports_libc.c` | Guest `fopen` always binary (`b` added: bionic has no text mode, MSVC would translate CR LF); `fseek`/`ftell`/`fgetpos` 64-bit (`_fseeki64`); `gmtime` copies into a 56-byte bionic `struct tm` (MSVC's has the nine ints only, no `tm_gmtoff`/`tm_zone`); `posix_memalign` above 16 bytes stops with a message (the guest frees with `free`); **`rand`/`srand` are the runtime's own BSD `random()` on every host** (below) |
| `src/runtime/font.c` | Executable path from `GetModuleFileNameA` (backslashes turned into `/`) |
| `src/host/main_sdl.c` | SDL `windows` driver → `WGPUSurfaceSourceWindowsHWND` (HWND + HINSTANCE from the window properties) |
| `src/host/game.c`, `main_headless.c`, `import.c` | `win32.h` instead of `sys/stat.h`/`unistd.h` |
| `CMakeLists.txt` (new) | The Windows build (static library `ffdcore` = generated C + runtime + gl1 + game.c; `ffd`, `ffd-headless`); `-ffp-contract=off` as in the Makefile; `/STACK:16777216` |
| `tools/win/` (new) | `build.sh` (WSL driver), `build.bat` (vcvars64 + clang + CMake/Ninja), `run.ps1` (launcher) |

## Gotchas

- **LLP64: `long` is 32 bits.** The runtime keeps guest values in `uint64_t`/`int64_t`; the generated C never uses
  `long` (checked: only fixed-width types). The remaining host `long`s are stdio offsets of files under 2 GB
  (`main.obb` is 209 MB): `font.c`, `jni.c`, `runtime.c` `ftell`. Use `int64_t` + `_fseeki64` for anything new.
- **Stack size.** Each guest call is a nested host C call; Windows' default 1 MB main-thread stack is far below
  Linux's 8 MB. Both executables link with a 16 MB stack and guest threads get 16 MB too.
- **`rand()`**: MSVCRT's has 15 bits (RAND_MAX 32767), so large `GameClass::Rand(n)` values would never happen
  (docs/decomp/RNG.md). The runtime now has bionic's generator (BSD `random()` TYPE_3, `srandom` with the
  16807 LCG and 310 discards). It is also glibc's generator: verified equal to glibc `rand()` for 9 seeds (0, 1,
  2^31-1, 2^31, 2^32-1, ...) x 100,000 numbers, so Linux behaviour is unchanged, and macOS now gets the same sequence
  as Android for a seed.
- **Sleeping**: `Sleep(16)` rounds up to the 15.6 ms timer tick (about 31 ms); headless pacing would run at half
  speed. `usleep` uses `CREATE_WAITABLE_TIMER_HIGH_RESOLUTION` (Windows 10 1803+; falls back to a normal timer).
- **errno** numbers: UCRT matches Linux below 35 (as on macOS, `__errno` hands the guest the host's errno; the game
  doesn't branch on it).
- **Paths**: forward slashes work everywhere in the Win32 file APIs; `SDL_GetPrefPath` returns backslashes and a
  trailing `\`, so app-mode paths are mixed (`...\FFDimensions\/game/...`), which Windows accepts.
- **`rename` does not replace an existing file on Windows** (POSIX does). import.c renames `x.tmp` to `x`; a first
  import is fine, but a re-import over an earlier one leaves the old files (they were hash-checked before) and the
  `.tmp` files. Worth a `remove(dest)` first or `MoveFileEx(MOVEFILE_REPLACE_EXISTING)` (import.c is worker M's).
  `win32_replace` (win32.c) is the shared helper; saves.c and datadir.c use MoveFileExA REPLACE_EXISTING.
- **PowerShell `Start-Process -PassThru`**: `ExitCode` stays empty unless the handle is read right after start
  (`$null = $p.Handle`).
- **Screenshots vs Linux**: title and menu differ by at most 2 per channel from llvmpipe (GPU rasterisation);
  a window run's title is pixel-identical to the headless one and to the app-mode one.
- Under `cmd.exe` from WSL the working directory must be a Windows path (`cd /mnt/d/...` first), or cmd warns about
  UNC paths and starts in `C:\Windows`.

## Evidence (12-07, `build/m4win/`, ignored)

- `headless/{title,menu,story}.png`, `title.wav` (1500 frames in 30 s; 48 kHz stereo; silent 0-5 s, then the
  title BGM, mean -25.3 dB over the whole file, peak -7.4 dB, as Linux), `run.log` (adapter: RTX 5080, D3D12)
- `window/{title,menu,story}.png`, `win.wav` (SDL `windows` driver, WASAPI, gain 0.2, 1500 frames in 26 s at
  vsync, 1 underrun at start)
- `app/` app mode: first-run import from the five splits (`FFD_IMPORT_DIR`) into `FFD_DATA_DIR` on D:, extracted
  `libjniproxy.so` and `main.obb` equal to `orig/`, then title and story
- `keys/` headless from the save fixture: world map at (66, 84), `--key up` x30 → (66, 80), `left` x30 → (62, 80)
  (`[hook] player` lines in `run.log`, `c.png`)
- `wkeys/` window, `FFD_VIRTUAL_PAD=1`: `pad-up` → (66, 80), `stick-right` → (70, 80); 0 underruns

- `run/padui1/` (12-07 gen 7, gamepad UI): headless from the fixture, script keys `b` (menu), `down`, `right` (main
  menu grid: Item → Equipment → Status), `a` (member select), `b`, `b` → field, same as Linux; `run/padui2/` a
  random battle won with `a` presses only (command list and target list through the focus frame); `run/padui3/`
  resume with keys only (title focus frame, save-scene Yes/No frame), config focus frame and slider

- `run/gen8-name/` (12-07 gen 8): headless name entry with the on-screen keyboard (`FFD_TEXTBOX=1`, town fixture
  on `<build root>\fixtures`): focus frame to the name, A opens the box, keys type "Mm", Start = OK, the game shows it.

Not verified on Windows: a physical gamepad, real keyboard events (the script keys go through the same
padui/`keys_dir` path; arrow keys in the window weren't pressed because driving the desktop's keyboard from WSL would
type into whatever has focus), typing into the name-entry text box (SDL text input / IME), long play sessions,
the first-run dialogs as a player sees them (tests use `FFD_IMPORT_DIR`), SmartScreen on an unsigned download.
