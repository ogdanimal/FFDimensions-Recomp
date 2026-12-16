# Android (arm64-v8a)

The same recompiled game as on the desktop, in an SDL3 `SDLActivity` app: SDL3 window/audio/input, Dawn (WebGPU) on Vulkan.
App id `com.ffdimensions.recomp`, name "FFD (recomp)", minSdk 29 (Dawn needs Vulkan 1.1), targetSdk 35, landscape.
The APK holds only our code, SDL3 and the Noto fonts: no game files. Status (12-07): runs on the Retroid Pocket 5 (Adreno 650,
Vulkan via Dawn): title, menus and story at 60 fps; immersive full screen, background/foreground lifecycle, built-in
controller and the in-app import of the five Google Play files are done and device-tested (sections below).

## Toolchain (user level, nothing system-wide)

Everything lives under `~/Android`; `source ~/Android/env.sh` sets `ANDROID_HOME`, `ANDROID_NDK_HOME`, `JAVA_HOME` and `PATH`.

| part | version | source |
| --- | --- | --- |
| JDK | Temurin 21.0.13.1+2 (macOS aarch64) in `~/Android/jdk-21` | Adoptium |
| command-line tools | 14742923 (`commandlinetools-mac-14742923_latest.zip`) | dl.google.com |
| SDK | `platforms;android-35`, `build-tools;35.0.1`, `cmake;3.31.5` (the root CMakeLists needs 3.24+) | sdkmanager |
| NDK | `ndk;27.2.12479018` (r27c LTS) | sdkmanager |
| platform-tools | adb | already in `~/Android/platform-tools` |
| Gradle | 8.12 via `android/gradlew` (AGP 8.7.3), downloaded into `~/.gradle` | wrapper |

```sh
cd ~/Android && yes | cmdline-tools/latest/bin/sdkmanager --licenses
cmdline-tools/latest/bin/sdkmanager "platforms;android-35" "build-tools;35.0.1" "cmake;3.31.5" "ndk;27.2.12479018"
```
(`sdkmanager` needs `JAVA_HOME` from env.sh.)

## Build

```sh
make -j10                       # once: produces build/gen (the generated C; Android reuses it, it never runs the generator)
tools/fetch-deps.sh android     # build/deps-android: Dawn android-aarch64, SDL3 release-3.4.10 source, fonts (assets/fonts)
source ~/Android/env.sh
cd android && ./gradlew assembleRecompDebug
# -> android/app/build/outputs/apk/recomp/debug/app-recomp-debug.apk (debug-signed, about 43 MB; first build ~1 min)
# (there is a second flavour, "ref", that runs the ORIGINAL library natively for diffing: assembleRefDebug, docs/REFERENCE.md)
```

How it fits together:
- `android/app/build.gradle` points CMake at the repo's **root** `CMakeLists.txt` (ANDROID branch) with `-DFFD_DEPS_DIR=build/deps-android -DFFD_GEN_DIR=build/gen`.
  `FFD_GENERATE` is forced OFF, so build/gen must exist (`make` first). The cov flavour reads build/gen-cov (`make cov` first).
  Every local Android build checks that the generated C is not older than the generator inputs (tools/recomp/ffdrecomp.py,
  analysis/functions.tsv, analysis/jumptables.txt; `tools/check-gen-fresh.cmake`) and stops with "run `make` / `make cov`" if it is
  (12-13: a cov APK built after a hook-list change lacked the new hooks). Skipped on CI (it decrypts build/gen) and with FFD_SKIP_GEN_CHECK=1.
- The ANDROID branch builds SDL3 from source as `libSDL3.so` (add_subdirectory), the `ffdcore` static lib, and `libmain.so` = `src/host/main_sdl.c` + ffdcore + Dawn.
  SDLActivity loads `SDL3` then `main` and calls `SDL_main`.
- SDL's Java classes (`SDLActivity` etc.) are compiled from `build/deps-android/sdl-src/android-project/...`, not copied into git.

## RP5 test device: wake and unlock (standard step, owner 12-10)

The RP5's lock screen has no PIN. The owner's method: **press the A button twice**. Do not use `wm dismiss-keyguard` (refused by the
sessions' permission checks) and never swipe blind. Keep it awake for the whole session with `svc power stayon true`. The RP5 reports
AC power (`mPlugType=1`) on its charger, so `stayon usb` does nothing.

```sh
adb -s $ADB_SERIAL shell svc power stayon true                      # once per session; check: mStayOn=true
adb -s $ADB_SERIAL shell input keyevent KEYCODE_WAKEUP              # only if mWakefulness is not Awake
adb -s $ADB_SERIAL shell input keyevent KEYCODE_BUTTON_A            # only if isKeyguardShowing=true: A twice, 1 s apart
adb -s $ADB_SERIAL shell input keyevent KEYCODE_BUTTON_A
adb -s $ADB_SERIAL shell 'dumpsys power | grep -E "mWakefulness=|mStayOn="; dumpsys window | grep -E "isKeyguardShowing|mCurrentFocus"'
# expect: mWakefulness=Awake, mStayOn=true, isKeyguardShowing=false, focus = the launcher; anything else: stop and ask
```
- While stayon is on, end each test with force-stop + `input keyevent KEYCODE_HOME`, not KEYCODE_SLEEP (the device tools:
  `FFD_RP5_NOSLEEP=1`). `refdiff.wake()` uses the same A-twice step.
- When the RP5 work is finished (ORCH says so): `svc power stayon false`, then `input keyevent KEYCODE_SLEEP`. Check `mWakefulness=Dozing`.
- Check that our app is in front before any input. Stop tap loops while the soft keyboard is up (`dumpsys input_method` mInputShown=true):
  a centre tap hits the Gboard Translate key.

## Game files for testing

The app looks for the already-extracted files in its own files dir, the same layout as `orig/`:
`files/game/lib/arm64-v8a/libjniproxy.so`, `files/game/assets/main.obb`, `files/game/raw/*`. Saves go to `files/ffd-data`.
(Launcher layout, docs/LAUNCHER.md section 3: `src/host/datadir.c` reads `files/v120/game` and `files/v120/ffd-data` first and falls back to the
root folders above, so pushed files keep working; since 12-10 the app also moves root `game/` + `ffd-data/` into `v120/` at its first start
(`ENV FFD_DATADIR_MIGRATE=0` in args.txt turns that off for a test). The device tools (refdiff `app_path`, devtest, enhance/dev.py) read
either layout, `v120/` first.)
With them present the app starts the game directly (no import dialog; without them it offers the in-app import, below). Push them from the repo root (the debug APK is debuggable, so `run-as` works):

```sh
adb install -r android/app/build/outputs/apk/recomp/debug/app-recomp-debug.apk
adb shell mkdir -p /data/local/tmp/ffdgame
adb push orig/lib orig/assets orig/raw /data/local/tmp/ffdgame/
adb shell run-as com.ffdimensions.recomp sh -c 'mkdir -p files && rm -rf files/game && cp -r /data/local/tmp/ffdgame files/game'
adb shell rm -rf /data/local/tmp/ffdgame
adb shell am start -n com.ffdimensions.recomp/com.ffdimensions.recomp.FfdActivity
adb logcat -s ffd SDL SDL/APP DEBUG AndroidRuntime      # rt_log and rt_fatal go to logcat, tag "ffd"
```
Reinstalling with `install -r` keeps `files/`; `adb uninstall` deletes it (and the saves).

## Android-specific code (all behind `#ifdef __ANDROID__`)

- `main_sdl.c`: SDL_main.h; Dawn surface from `SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER` (`WGPUSurfaceSourceAndroidNativeWindow`);
  the real main runs on a pthread with a 64 MB stack (SDLActivity's thread has about 1 MB, the generated code nests deeply).
- `import.c`: `import_prepare` uses `SDL_GetAndroidInternalStoragePath()` and the layout above. With `files/game` missing it
  runs the in-app import (below).
- `font.c`: fonts are read from APK assets (`assets/fonts`) with `SDL_LoadFile`.
- `main_sdl.c`: `<files dir>/args.txt` (one argument per line, `ENV NAME=VALUE` lines, `${FILES}`) replaces the command line when it exists (scripts for tools/refdiff).
- `runtime.c`: `rt_log` / `rt_fatal` also write to logcat. `gl1.cpp`'s `log_msg` does too (tag `ffd`).
- Root `CMakeLists.txt`: ANDROID branch, no `-g`, PIC, 16 KB page alignment, no `ffd` / `ffd-headless` executables.

### Immersive full screen (done)

The window is created with `SDL_WINDOW_FULLSCREEN`, which makes SDLActivity hide the status and navigation bars (Android 13 tested:
a swipe from the edge shows them for a moment, the gesture handle overlay is drawn by the system). The window is first created at 1920x972
and a `SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED` right after gives the real 1920x1080 (`window pixel size 1920x1080` in logcat);
`game_size()` and Dawn follow that event. The game letterboxes itself (640x384 into 1800x1080, 60 px frame each side). Touch coordinates
are the display pixels: a `input swipe 960 540 960 540 150` logs `touch(0, 0, 961, 541)`, New Game (1517, 730) hits its button.
Evidence: `build/android-evidence/r2/t1-*.png`.
Test: `adb shell am start -n com.ffdimensions.recomp/com.ffdimensions.recomp.FfdActivity`, `adb exec-out screencap -p > shot.png`.

### Lifecycle (done)

SDL on Android does **not** queue `SDL_EVENT_WILL_ENTER_BACKGROUND` / `DID_ENTER_FOREGROUND`: they reach only an event watcher, called on the
thread that pumps events, i.e. ours. `main_sdl.c` registers `lifecycle_watch` (SDL_AddEventWatch):
- `WILL_ENTER_BACKGROUND`: `gl1_gpu_surface_lost()` (unconfigure + release Dawn's surface, device and textures stay), `pause_game()`
  (guest `game_suspend`, keys released, SDL audio stream paused; logcat `suspend (sound paused)`). SDL then blocks the pump until the activity resumes.
- `DID_ENTER_FOREGROUND`: new `ANativeWindow` from the window properties, `gl1_gpu_surface_new()` (new Dawn surface, configure, resize the targets if the
  size changed), `resume_game()` (`resume (sound resumed)`).
- Focus loss alone (recents, notification shade) pauses through the existing focus/minimise path; the surface survives there.
- `gl1.cpp`, end of frame: on `Outdated`/`Lost` surface texture status Android no longer reconfigures the swapchain (Java's `surfaceDestroyed`
  runs before the watcher can drop the surface; `CreateSwapChain` on the dead window gave `VK_ERROR_SURFACE_LOST` and **lost the Dawn device**, black
  screen forever). It stops presenting until `gl1_gpu_surface_new` / a resize.
Tested on the RP5, story text before and after each: Home then reopen, screen off then on (three times), recents then back; no crash,
picture returns, text continues where it stopped, audio paused while backgrounded. Evidence `t2-*.png`.
Test: start a new game to the story, then `input keyevent 3` (Home) and `am start` again; `input keyevent 223` / `224` plus a swipe up; `input keyevent 187`.
`adb logcat -s ffd` shows `lifecycle: will enter background`, `suspend`, `lifecycle: did enter foreground`, `new surface 1920x1080`, `resume`.

### Vulkan confirmation (done)

`gl1_gpu_init` logs the adapter through logcat (tag `ffd`). On the RP5:
`adapter: Adreno (TM) 650 (Qualcomm Technologies Inc. Adreno Vulkan Driver: Driver Build: c095b0f6a5, I88dcacb6b9, 1695822396` / `Date: 09/27/23` /
`Compiler Version: E031.42.24.00` / `Driver Branch: ` / ` 512.746.0), backend 6` (the driver description has newlines, so it is five logcat lines;
backend 6 = `wgpu::BackendType::Vulkan`). Saved in `build/android-evidence/r2/t3-vulkan-lines.txt`.

### Built-in controller (tested)

The RP5's pad shows up as the SDL gamepad "Retroid Pocket Controller"; the desktop mapping works unchanged. Tested by writing the pad's
evdev events (`sendevent /dev/input/event8 ...`: BTN_SOUTH 304, BTN_EAST 305, DPAD 544-547, ABS_X/ABS_Y), because `adb shell input keyevent`
arrives as a keyboard key, not from the pad (SDL only treats events from a known joystick device as gamepad input).
- D-pad up/down/left/right: walks on the field (`keys: walk right (CalcDir 8 ...)`), screenshots `t4-dpad-*.png`. Left stick: right, left, up walk.
- B (BTN_EAST): back (`[java] back key`, "Quicksave" screen returned to the title). 
- A: wired to the field confirm (`keys_confirm`); not seen in the field in this run (a random encounter interrupted); in menus it does nothing
  (menus stay touch-only until worker A's gamepad menus land).
- The Android back key arrives as `SDLK_AC_BACK`; `main_sdl.c` now treats it like Escape (game back).
Fixture route used: `build/fixtures/worldmap-mac/save.bin` pushed into the app's own `files/ffd-data/files/save.bin` (original backed up inside the app
and restored afterwards), then the README Resume taps scaled x1.5 to 1920x1080: `960,600` (title), `1522,597` twice (Resume), `1644,520` (Yes), `960,540` (close).

### In-app import (done, with a different picker than first planned)

SDL3 3.4 has **no folder picker on Android** (`SDL_ShowOpenFolderDialog` is unsupported there: SDL's Android dialog code only does
`ACTION_OPEN_DOCUMENT` / `ACTION_CREATE_DOCUMENT`). So with `files/game` missing the app shows a message, then `SDL_ShowOpenFileDialog` with
multi-select (the system DocumentsUI, Storage Access Framework). The user picks the five Google Play files at once (tap and hold one, tap the
others). `SDL_IOFromFile` reads the returned `content://` URIs; each file is copied into `files/import-tmp/` and **matched by SHA-256, not by
name** (a content URI does not have to carry the file name), stored under its real split name, and then the normal `import_from()` (hash check,
unzip, extraction hashes) runs on that folder; the temp copies are deleted afterwards (they need about 220 MB free). Wrong or missing files give a
message listing what is missing and the picker opens again. Progress: the same small progress window as on the desktop.
Tested on the RP5 with the real splits pushed to `/sdcard/Download/ffd-splits-test/`: Downloads is MediaStore-backed and showed that folder as empty
(adb-pushed files are not indexed); the root "Retroid Pocket 5" > Download > ffd-splits-test lists them. After the import
`files/game/lib/arm64-v8a/libjniproxy.so` and `files/game/assets/main.obb` match `config/ffd-1.2.0-extracted.sha256`, `res/raw` is identical to the pushed set, the
title comes up. Not tested: the wrong-file / missing-file error dialogs, cancelling the picker (code paths written, not run).
A real folder tree picker would need our own `SDLActivity` subclass with `ACTION_OPEN_DOCUMENT_TREE` and a JNI hook; not worth it for five files.

## Reference flavour and diffing against the original library

`./gradlew assembleRefDebug` builds the same app (id `com.ffdimensions.recomp.ref`) with the original `libjniproxy.so` running natively instead of the generated C;
`tools/refdiff/refdiff.py` runs both on the RP5 and compares frames. See [REFERENCE.md](REFERENCE.md).

## Release signing (Gradle wiring done 12-10; the key is not created yet: the owner's step before the first release)

- Keystore (run once, never commit it):
  `keytool -genkeypair -v -keystore <keys folder>/ffdrecomp-release.jks -alias ffdrecomp -keyalg RSA -keysize 4096 -validity 10000`
  (it prompts for the passwords and a distinguished name). Keep it **outside the repo** (`<keys folder>/`, mode 600) plus an offline backup: losing it
  means no updates over the installed app for sideload users and, for Play, only recovery through Play App Signing's upload-key reset.
- Gradle: a `signingConfigs.release` in `android/app/build.gradle` reading `FFD_KEYSTORE`, `FFD_KEYSTORE_PASSWORD`, `FFD_KEY_ALIAS`, `FFD_KEY_PASSWORD`
  from environment variables, falling back to the same names in `~/.gradle/gradle.properties` (never in the repo); `buildTypes.release.signingConfig`
  set only when the variables exist, so a plain `assembleRelease` without keys still builds an unsigned APK.
  Build: `cd android && ./gradlew assembleRelease` (or `bundleRelease` for an AAB).
- Verify: `apksigner verify --verbose --print-certs app/build/outputs/apk/release/app-release.apk` (build-tools 35.0.1 is on the PATH after
  `source ~/Android/env.sh`); check the SHA-256 certificate digest is the one you recorded.
- versionCode: an integer that only ever grows, one per published build; derive it from the version, `major*10000 + minor*100 + patch`
  (0.1.0 -> 100), and set `versionName` to the same `major.minor.patch`. Today: `versionCode 1`, `versionName "0.1"` in `app/build.gradle` and the manifest.
- **Release gate (owner 12-11): `tools/android/check-release-apk.sh APK [EXPECTED_CERT_SHA256 | --any-cert]`** before anything is published. The signer must be the owner's release key by default (its public SHA-256 is in the script; `--any-cert` only for test keys). It exits 1 with one
  `FAIL:` line per problem: testOnly set or debuggable true; applicationId not exactly `com.ffdimensions.recomp` (no .cov / .ref / .perf); versionCode /
  versionName missing or not the expected ones (default `defaultConfig`, override `FFD_EXPECT_VERSION_CODE` / `_NAME`); not signed v2/v3, or the signer
  certificate SHA-256 is not the given one; `libffd113spike.so`, a coverage build (cov / gen-cov markers), a game file (by name and by the
  `config/*.sha256` import hashes) or a build-machine path in the .so strings (`/Users/`, `/home/<user>/`, `C:\`, temp dirs; the prebuilt Dawn's CI paths
  `/home/runner/work/dawn` are allowed and printed as a note). The .so search zeroes the ELF symbol hash tables (`.hash` / `.gnu.hash`, by name and type from the section headers) first:
  binary hash words that read `c:\K` failed the v0.5.0 RC (12-15); the drive-letter pattern is unchanged. Otherwise it prints `PASS` with id, version, schemes, cert, lib count and size.
  12-11 results: RC1 APK (9b855e1, sha256 3c7ba9ee...) and a fresh `assembleRecompRelease` from main 3d8ac22 (acff6bf8...): only `not signed` (no key yet).
- **testOnly guard (12-11, AGP 8.7.3, checked):** `android.injected.testOnly=false` in `android/gradle.properties` is read by AGP (the same line with
  `true` makes a testOnly APK), but a command-line `-Pandroid.injected.testOnly=true` (what an IDE run passes) overrides it. `-Pandroid.injected.build.abi`
  alone does not set testOnly here. So `app/build.gradle` refuses every release task when `android.injected.testOnly` is `true` or the release build type
  is debuggable ("release build refused: ..."). Debug builds are unchanged. Build releases from the command line only.
- **App id (owner 12-11, "match Skies"):** `com.ffdimensions.recomp` (test flavours `.cov` / `.ref` / `.perf`). Builds before 12-11 used
  an older development id.
- **Moving from a development build:** a debug-signed install under the older development id installs BESIDE the release (different id
  and key), not under it: copy its save out while it is still debuggable, install the release, put the save into the new app's
  `files/import/` folder and start it, then uninstall the old app.
- Sideload (GitHub release APK): `apk` signed with the release key, v2/v3 scheme (AGP default); users install over the previous version only if the key is the same.
  Debug-signed builds are only for adb.
- Play: needs an AAB, Play App Signing (Google holds the app-signing key, we keep an upload key), target API at the current requirement, a privacy
  policy URL, and content rating. Open question before any Play listing: the app is useless without the user's own copy of Square Enix's game
  files and is a recompilation of its code; assume Play review will not accept it, so plan for sideload / GitHub releases.

## CI build (GitHub Actions, M 12-12; .github/workflows/validate.yml)

Three jobs, as the owner's Skies recomp, so Gradle (and the plugins and dependencies it downloads) never sees the generated C or a secret:
- `android-module` (environment `ci`): decrypts the codegen and builds the native libraries with the NDK, CMake and Ninja only:
  `tools/android/build-module.sh OUT` -> `OUT/arm64-v8a/{libmain,libSDL3,libffd113}.so`, the same CMake options as the Gradle release
  build (RelWithDebInfo, android-29, static libc++, test hooks OFF). Works locally too (needs build/gen, `tools/fetch-deps.sh android`,
  dynarmic; finds the NDK / CMake versions build.gradle pins under ~/Android or $ANDROID_HOME).
- `android` (no environment, no secrets): Gradle wrapper validated, then `./gradlew assembleRecompRelease -PffdPrebuiltLibs=build/android-libs`
  (a relative folder is from the repo root): CMake does not run, the prebuilt libraries are packaged, the release guards and the
  native path check run as usual. `check-release-apk.sh --any-cert` on a copy signed with a throwaway key made in the job; the unsigned
  APK is the artifact.
- `android-sign` (release runs only, environment `release`, the owner approves): RELEASE_* secrets -> `tools/android/sign-release-apk.sh`,
  which takes `FFD_KEYSTORE_PASSWORD` / `FFD_KEY_PASSWORD` from the environment when set (no prompt, nothing in a process's arguments) and
  runs `check-release-apk.sh` in full against the release certificate. The keystore is deleted whatever happens; the package is
  `pkg-android-<sha>` (`FFDimensions-android-arm64-<version>.apk`).

Gradle wrapper and dependencies (Fable CI review C.3 / C.4, M 12-12): `android/gradle/wrapper/` is Gradle 8.12's own wrapper (regenerated
with `./gradlew wrapper --gradle-version 8.12 --distribution-type bin --gradle-distribution-sha256-sum <the published sha256>`; the jar
passes `gradle/actions/wrapper-validation`, the distribution zip is checked against `distributionSha256Sum`). Every dependency Gradle
resolves is checked against `android/gradle/verification-metadata.xml` (SHA-256). After changing a plugin or dependency version, regenerate
it from real builds (a `--dry-run` resolves nothing) with an EMPTY Gradle home, as CI has (`GRADLE_USER_HOME=$(mktemp -d)`: a warm
cache skips files a fresh resolve fetches, e.g. junit-bom's `.module`, CI run 4): `./gradlew --write-verification-metadata sha256 assembleRecompRelease
-PffdPrebuiltLibs=build/android-libs`, then the same with `assembleCovDebug assembleRefDebug assembleRecompDebug`; review the new entries,
and add the other platforms' artifacts of platform-specific ones (aapt2 `-linux` / `-windows` / `-osx` jars) by hand from Google's Maven.

## Settings menu (12-07, Worker M on A's gen 9 menu)

**12-11: tabs.** The menu is split into tabs Game / Gameplay (EXP / Gil / AP rate (JP rate before v0.1.2), encounter rate, battle speed, invincible, 12-11 late) / Display / Picture / Controls / Sound (L / R, LB / RB or a tap on a tab; Back and Quit on
every tab; it opens on Game, then on the last tab of the session). On Android, Game = Language, Data folder (pick-list: Internal / Shared
(Android/data) / SD card when present), Import game files; Display = Widescreen and Picture size only (the window rows and VSync stay hidden).
Renamed rows: Picture size (was Scaling), Pixel filter (was Scaling filter), Art upscaler (was Upscale), Window mode (desktop, was Display).

`settings.ini` lives in the app's files dir (`/data/data/com.ffdimensions.recomp/files/settings.ini`, next to `config.txt`, `game/`, `ffd-data/`;
read it with `adb shell run-as com.ffdimensions.recomp cat files/settings.ini`). It is written when the menu closes. The menu is the same
code as on the desktop with these Android differences (`#ifdef __ANDROID__` in `settings_ui.c` and `main_sdl.c`):
- **Rows:** Language, Master volume, Pause in background, Back to the game, Quit the game. Hidden: Display and Window size (the window is always the
  immersive full screen), and VSync (the compositor always vsyncs, and "off" would ask Vulkan for the Immediate present mode, which many Android GPUs
  lack; the host's own 60 Hz pacing stays). The keys stay in the file, harmless. "Quit the game" ends the activity (tested: the app closes).
- **Low latency (Display, 12-12):** shown on Android too, **off by default** here (owner 12-12: on the RP5 the Mailbox present mode paced
  worse, 42-70 frames over 20 ms per 300 against 8-17 with Fifo, and 1.1.3 ran at 58.6 fps). A player can turn it on where the surface offers
  Mailbox (the RP5 does); "Not available" where it does not. A settings.ini without `low_latency` gets the platform default (desktop on).
- **Open with the pad:** Select/Back on the RP5 (`BTN_SELECT` 314) arrives as SDL gamepad button 4 = `SDL_GAMEPAD_BUTTON_BACK`, which opens the menu (checked with
  `ENV FFD_LOG_PAD=1` in `args.txt`: 314 -> button 4, 315 Start -> 6, 316 Mode -> 5, 304/305/306/307 -> 0/1/2/3). In the menu: D-pad / left stick
  select and change, A chooses, B or Select closes. The Android back key stays the game's Back.
- **Open by touch (12-10):** hold two fingers on the screen for 0.7 s (neither moving more than 48 px; `src/host/longpress.c`, both engines). With
  the default widescreen=fit the picture fills a 5:3-or-wider screen, so there is no frame left; where bars remain (widescreen Off, or a screen
  narrower than 5:3) one finger held 0.7 s on the black bar still works. Older text: press and hold (0.7 s, finger moved less than 48 px) on the black frame around the game's 640x384 picture (the 60 px strip each side on
  1920x1080; the top / bottom bars on a taller display). The game has no touch targets there, so it cannot collide with game touches; a short tap
  there does nothing. The rest of that touch is swallowed so it does not click the menu. In the menu: tap `<` / `>` or the value, tap a row's
  action, or tap outside the panel (or "Back to the game") to close.
- **Language Auto:** `SDL_GetPreferredLocales` returns the Android locale list (logcat `settings: system locale en_US -> language 1`); the first one the game has
  wins. The menu shows "Auto (English)" and, after a change, "Restart the game to play in ..." (the game reads the language once at boot).
  Not tested with another system language (no device settings changes); the code path is the one A checked on Linux with `LANG=...`.
- Evidence `build/android-evidence/settings/` (ignored): `2-menu-pad-select.png`, `3-volume80.png`, `4-touch-lang-restartnote.png`, `5-touch-volume.png`,
  `8-final-touch-open.png`, `9-final-pad.png`. Run on the RP5 12-07: pad open, volume 100 -> 80 (file `volume=80`), language cycled by pad and by tap, restart
  note shown, close by B, by Select and by tap outside; long press at x=30 and x=1890 opened it, a 200 ms tap at x=30 did not.
- Test tip: the first pad event right after the app starts can be missed until SDL has opened the pad ("gamepad: opened ..."), wait about 10 s.

## Gen 12 on the RP5 (12-07 night: device-pulled audio, saves, refdiff)

Build: main e0104a5 merged into mac; generated C differs from the pre-gen-12 tree only in `funcs_007.c` (f_38123c). Gen hash on the Mac with
`find build/gen -type f | LC_ALL=C sort | xargs shasum -a 1 | shasum -a 1`: `57dbf32d...`, the same as A's. Without `LC_ALL=C`, macOS sort orders the files differently and gives `8b99be98...`, which is not a different gen.
Tests: `tools/refdiff/devtest.py` (audio, save); evidence `build/devtest-evidence/` (ignored). Media volume stays 0; every run used `--volume 0` and
measured the mixer / logs, not the speaker.

**Audio.** Android uses main_sdl.c, so the SDL stream is pulled by the device thread (logcat: `audio: SDL driver AAudio, ... pulled by the device`, 960 frames
= 20.0 ms per period). 5200-frame real-time run from the world-map fixture (Resume, a battle at frame 3300), `--wav` capture of what the mixer produced,
`FFD_STALL` after frames 1700 (150 ms), 2000 (300), 2300 (1000), 3100 (300), 3400 (150), 3800 (1000), 4500 (300):

| mode | stalls | device callbacks | longest callback interval | silent runs > 5 ms in the music |
|---|---|---|---|---|
| pulled (default) | none | 4370 in 87.40 s | 75.0 ms (1 over 30 ms, at start) | 13 (song changes / battle) |
| pulled | 7 stalls, 3.9 s | 4523 in 90.46 s | 79.8 ms (1 over 30 ms) | 14 (the same song-change pattern; none within 1 s of a stall in the field) |
| pushed (`FFD_AUDIO_PUSH=1`) | 7 stalls | - | - | 14; the old path logs `gap of about 60 / 210 / 947 / 213 / 55 / 914 / 218 ms`: 8 underruns, 2617 ms of gaps |

So a stalled game thread no longer starves the device on Android: 4523 pulls of 20 ms for 90.46 s of wall time, none late by more than the one start-up interval.
(The silent runs in the wav are the game's own song gaps; the unstalled run has the same ones at the same places.) Background / foreground twice (HOME, 4 s,
`am start`): `suspend` / `resume` logged each time, the device thread stops pulling for the background time (longest interval 4290 ms = the pause), the wav
has no new silent run, no crash. Not measured: what the speaker really plays (SDL gives no underrun count in pull mode); the interval counter (new line at exit,
`audio: device pulled N times, ..., longest interval`) is the evidence.

**Saves** (recomp app, `files/ffd-data/files/`):
- Resume the fixture + a map change (the game writes its suspend slot with `rb+`): `save.bin` 260000 bytes, new sha1, no `.tmp` left, same size.
- `FFD_SAVE_KILL_BEFORE_RENAME=1`: the run exits at the first write (ffl.bin at boot), leaving `ffl.bin.tmp`; save.bin untouched (sha1 = fixture); the next start
  recreates ffl.bin, no `.tmp` remains, and Resume then plays the world map (screenshot).
- Damaged save.bin (pushed before the start, title -> Resume taps): truncated to 100000 bytes -> rewritten to 260000, `save.bin.bak` = the 100000 old bytes;
  random 260000 bytes -> `save.bin.bak` = the garbage, save.bin rewritten; zero-length -> rewritten, no `.bak` (nothing to keep); suspend-slot checksum wrong ->
  `[save] save.bin suspend slot 15 is damaged (checksum): hidden from the game`, title shows only New Game and Help, no crash. A bad non-empty slot 0 (status 0 in
  this fixture) is simply not a slot. None crashed or hung; the title screens are in the evidence folders.
- save.bin `chmod 000` before the start (`run-as`): the host's folder check shows a message box "save.bin can't be read and written: <path> (Permission denied)
  ... start the game again." with an OK button, no game started. `chmod 000` while the title runs, then Resume: the game's own box "Error / Error Code 1 /
  <path> could not be opened." with OK (screencaps `screen-dialog.png`). Both are SDL message boxes over the Android activity; the render loop logs
  `WebGPU error 2: [Surface] is not configured` while it is shown (also at every start of a run, a surface-reconfigure message that predates gen 12).
- Not checked on the device: the real Save menu (slot write); the 30-in-10 s retry stop (needs a full disk).

**Refdiff** (recomp vs ref, fixed clock, game's own PNGs): title 17, story 79, world 99, battle 193, yn505 23, jobs 22, s2m1201 19, sb5f200 28, div902 19, ether 58 =
557 frames, all byte-identical.

## Limits and next steps

- Touch arrives as SDL mouse events (SDL's default touch-to-mouse); multi-touch is not used.
- Menus with the built-in controller (worker A's gamepad menus) and A = confirm outside the field: untested here.
- Vulkan/Dawn backend selection is the default (`FFD_GPU` env cannot be set from the launcher); GPU compatibility across devices is unknown (only Adreno 650 seen).
- Only the debug APK has been built; release signing is a plan (above).
- Launcher icon: `tools/mkicon.c` placeholder ("FFD" on blue, no game art) at 48/72/96/144/192 px in `res/mipmap-*/ic_launcher.png`:
  `clang -O2 -o build/icon/mkicon tools/mkicon.c -lm; build/icon/mkicon build/deps/fonts/NotoSans-Regular.ttf build/icon/icon1024.png`, then `sips -z <px> <px> ...` per density.
