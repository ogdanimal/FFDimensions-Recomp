# Reference flavour: the original library as the oracle

The "ref" Android flavour runs the ORIGINAL `libjniproxy.so` (1.2.0, arm64) natively on the Retroid Pocket 5 (same CPU
as the game was built for), inside the same app as the recompiled build. Everything outside the game library is the same
code in both flavours: fake JNIEnv (`jni.c`), OpenSL shim (`imports_sl.c`), GL shims -> gl1 tracker -> Dawn
(`imports_gl.c`, `src/gfx/gl1.cpp`), libc shims (`imports_libc.c`), `game.c`, `main_sdl.c`. So a frame that differs is a
bug in the generated C (a translation bug), not in the renderer. This is the "Testing" plan in RECOMP-PLAN.md, done with
frames instead of GL logs.

| flavour | app id | game code | build |
|---|---|---|---|
| recomp | `com.ffdimensions.recomp` | generated C (`build/gen`) | `./gradlew assembleRecompDebug` |
| ref | `com.ffdimensions.recomp.ref` | the original `.so`, mapped by our loader, run natively | `./gradlew assembleRefDebug` |

The original library is never in an APK: it lives in the app's own files dir
(`files/game/lib/arm64-v8a/libjniproxy.so`, the layout of PLATFORM-ANDROID.md); `refdiff.py setup` pushes it there.

## How the ref flavour works

- `CMakeLists.txt`: `-DFFD_REF=ON` (Gradle passes it for the `ref` flavour): no generated C is linked, `src/runtime/ref_native.S`
  is added, `FFD_REF` is defined. Android arm64 only.
- Loader (`image_load`, `runtime.c`): the same loader as the recomp build (PT_LOAD copy, relocations, imports resolved
  by `import_resolve` to thunk addresses); at the end the image is `mprotect`ed RWX (and the instruction cache cleared).
  No relocation type, TLS or IFUNC beyond the existing ones is needed.
- Thunk region: instead of a PROT_NONE reservation, each slot (32 bytes) is a real stub:
  `mov w16,#idx; ldr x17,<lit>; br x17; nop; .quad ffd_ref_entry`. Every data pointer the game gets from us (the JNIEnv
  function table, OpenSL interface tables, GL entry points, the GOT of every libc import) is such a slot.
- `ffd_ref_entry` (asm): saves x0-x7, x8, q0-q7, the caller's sp (stack arguments and the variadic area; guest pointers
  are host pointers) and lr into a frame on the native stack, calls `ffd_ref_dispatch`, which builds a fresh `ctx_t`
  on the stack, makes it the thread's current ctx, runs the unchanged `imp_*` shim, restores the previous current ctx,
  and returns x0, x1, q0-q3. Being stack based, it is re-entrant (qsort comparator -> native -> import ...) and
  thread safe. It never touches x18 or tpidr_el0: the original code reads the real bionic TLS (stack canary).
- Host -> native (`call_indirect`/`guest_call`): one native-call path, `ffd_ref_call` (asm): x0-x7, x8, q0-q7 from the
  ctx, `blr`, x0/x1/q0-q3 back into the ctx. JNI entry points, `.init_array`, `pthread_once` callbacks, guest threads
  and qsort comparators all go through it (no caller needs stack arguments). `fp_env_guest()` (FPCR = 0) runs first.
- What does not exist in ref: the generator's debug hooks (`map<id>` tags, `FFD_HOOKS`), `rt_pad_override` (keys on the
  field) and `rt_observe` (pad focus in menus). Scripts for diff runs use touch and plain frame numbers only.

## Determinism (opt-in)

The game paces its logic on `clock_gettime`, so frame numbers drift on the wall clock. `--fixed-clock` (or
`FFD_FIXED_CLOCK=1`) makes a run deterministic; **it is off by default and nothing changes without it**:
- `clock_gettime` / `time()` as the game sees them advance exactly 1/60 s per `render()` call (`imports_libc.c`,
  `game_render`); realtime clocks start at 1.7e9 s, the rest at 1000 s.
- No audio device; exactly 800 frames (48000/60) are mixed per frame (`main_sdl.c feed_audio`).
- No frame pacing (`FFD_NO_VSYNC=1` also set by the runner; a 6500 frame route takes about 40 s).
- `rand()` is the runtime's own BSD `random()` seeded with 1 or by the game's `srand(time)`, so it follows the virtual
  clock. The game's `pthread_create` threads are not a source of races in the routes below (identical frames twice).

## Android script file

An Android app has no command line. In builds with the test hooks (not in a release) `main_sdl.c` reads `<files dir>/args.txt` if it exists: one argument per line,
`ENV NAME=VALUE` lines set an environment variable (e.g. `FFD_GL_TRACE=<frame>`), `${FILES}` is the app's files dir.
`--done-file F` writes F when the run ends (the runner polls it). `--shot N:path.png` is the game's own screenshot path
(the frame drawn by `render()` call N, written by `gl1_gpu_end_frame`), not `adb screencap`.

## Running it

From the repo root on the Mac (`source ~/Android/env.sh`, RP5 connected; since 12-09 it is cabled to the Mac and refdiff picks the device's USB serial when `adb devices` lists it, else its Wi-Fi address (both set in tools/refdiff/refdiff.py); `ADB_SERIAL` overrides):

```sh
cd android && ./gradlew assembleRecompDebug assembleRefDebug && cd ..
tools/refdiff/refdiff.py setup                  # install both, push the original files into the ref app (once)
tools/refdiff/refdiff.py det ref battle         # determinism: two runs of one flavour must match
tools/refdiff/refdiff.py det recomp battle
tools/refdiff/refdiff.py diff battle            # the comparison; exit status 0 = identical
tools/refdiff/refdiff.py diff story --env-ref=FFD_LANG=0   # negative control: must report a first differing frame
```
Routes (`refdiff.py list`; coordinates are RP5 pixels, the game's 640x384 is letterboxed into 1800x1080, so desktop
1280x720 taps x 1.5): `title` (logos and title, 900 frames), `story` (title, menu, New Game, opening story paged with
taps, 4000), `world` (the Resume fixture `build/fixtures/worldmap-mac/save.bin`, then touch drags on the field until a
random encounter, 5000), `battle` (world, then Attack + target taps through the battle, 6500). Each run starts from a
wiped `files/ffd-data`. The runner wakes the device first and force-stops both apps and sleeps the screen after.

Output (`build/refdiff-evidence/<route>-<kind>-<time>/`, gitignored): `recomp/` and `ref/` (or `run1/` `run2/`) with every
`fNNNNN.png`, `args.txt`, `logcat.txt`; the report lists the first differing frame with pixel count, max channel delta
and bounding box (`tools/refdiff/pngdiff.c`, built to `build/pngdiff`), plus `diff-fNNNNN.png` (|A-B| x 8).

## Bisecting a mismatch

1. First differing frame N: `ENV FFD_GL_TRACE=N` in both flavours (add the line via `--env-ref=` / `--env-recomp=` or edit the
   route); diff the two logcat traces for the first differing draw, texture or vertex.
   `ENV FFD_DUMP_TEX=<dir>` dumps uploaded textures.
2. The draw's vertices/uniform came from guest memory: find the guest function that wrote them (the ref build is
   native, so a debugger/`simpleperf` is not needed: bisect on the frame before with more shots).
3. Report it; the generator (`tools/recomp/`) is owner worker A's.

## Results

12-07, RP5 (Adreno 650, Vulkan), 1920x1080, `--fixed-clock`, all from the same debug APKs:

| route | frames | frames compared | determinism (2 runs) | recomp vs ref |
|---|---|---|---|---|
| title | 900 | 17 (every 50) | recomp, ref identical | identical |
| story | 4000 | 79 | - | identical |
| world | 5000 | 99 | - | identical |
| battle | 6500 | 193 (every 50, every 10 around the encounter) | recomp, ref identical (193/193) | identical (193/193) |
| long | 11903 | 119 (world-map fixture, four walk + battle cycles: Goblins, Hornets, a KO; added 12-07) | - | identical (119/119) |

"Identical" = byte-for-byte equal pixels of the game's own PNG shots (max channel delta 0, 0 differing pixels). The battle
route reaches a random encounter (Nutkin), plays the battle (damage numbers, command menus, victory screen) and returns to
the field. Negative control: `diff story --env-ref=FFD_LANG=0` reports frame 50 (Japanese logos) as the first difference
(414017 pixels, delta 255), so the harness does notice differences. Coverage is what the routes touch: title, the opening
story text, the world map walk, one battle; extend `ROUTES` in `tools/refdiff/refdiff.py` for more.

Dev notes: logcat shows `image ... 0 unresolved` for ref; the ref APK holds no generated code (39 MB vs 43 MB for the
recomp APK; sizes of the current debug build differ). The game creates no threads in these routes (no `[thread]` lines).

### Scene routes (12-07, same APKs plus `--battle`, `FFD_PADUI_NOFRAME`)
| route | frames compared | recomp vs ref |
|---|---|---|
| shop (Armorer: buy, details, equipment, sell) | 26 | identical |
| sundries | 17 | identical |
| inn (YES_NO, No then Yes, the night) | 29 | identical |
| wmview (world map place viewer) | 13 | identical |
| magic (4 Goblins, Red/White/Black Magic, Item, Defend, Change) | 38 | identical |
| boss (formation 151, LV 60 party) | 70 | identical |
| menus (taps only: Item + Potion on a member, Magic, Equipment) | 31 | identical (the earlier keyed version differed in the hand cursor on the Item target list: padui focus tracking, a harness artefact, not generated code) |

Keyed routes first differed because of the host's padui focus frame (only the recomp flavour has `rt_observe`): inn f01250, 2250 px around the Yes/No list; `FFD_PADUI_NOFRAME=1` removed it.
**World map viewer rows:** blank in the ref flavour too (`build/refdiff-evidence/wmview-diff-1207-154727/ref/f01480.png` vs `recomp/f01480.png`, identical): game data/state, not our bug.

### Round 2 scene routes (12-07, same APKs; fixtures from `tools/coverage/mkfixtures.py`, docs/SAVEEDIT.md)
Both flavours run each route from the same fixture; frames = the game's own PNGs, compared byte for byte.

| route | what it plays | frames compared | recomp vs ref |
|---|---|---|---|
| mshop | map 2304 magic shop: buy Slow, again ("Already learned"), Silence, leave | 18 | identical |
| mshop2 | event 3, Poison pre-learned, buy Sleep / Toad | 21 | identical |
| jobs | Job (Change jobs, Max JLV up, Thief), Ability, Equipment (Optimize, Remove all), Item menus, all jobs unlocked | 22 | identical |
| ether | battle: Ether, Dry Ether, Aspir (MP damage), the Item equipment tab (BattleMenuEquipChange), 10 commands | 58 | identical (determinism: recomp 58/58, ref 58/58) |
| jobbattle | LV 60 Warrior / White Mage / Black Mage win formation 2, victory screens (AP) | 39 | identical |
| ev902 ev1009 ev2010 ev2503 ev500 | event-heavy scenario-0 maps: confirm every 60 frames + touch-drag walks in four directions | 25 each | identical (5 x 25) |

Total new: 10 routes, 283 frames, all identical, no frame differs, nothing to bisect. Negative control on the new harness: `diff mshop --env-ref=FFD_LANG=0` reports f01250 (33,061 px, delta 213).
**Harness artefact found (not a recomp bug):** the first `ev*` routes used direction KEYS on the field; they differed from frame 1 (recomp: the player turned and walked, the Menu button hid;
ref: standing) because `rt_pad_override` (the field's key path) exists only in the recomp flavour. The routes now use touch drags, which both flavours handle identically. The test option
`--map` (game.c) is only used to make fixtures on the desktop; the ref flavour is never given it. Evidence: `build/refdiff-evidence/<route>-diff-*/`.

## Device safety (fixed 12-07 evening)

Until 12-07 `wake()` always sent KEYCODE_WAKEUP plus a blind swipe up (960,800 -> 960,200), once per route, and a run counted
even if our app never came to the front. The RP5 had Settings (the search screen) open behind its swipe lock screen. After each
route force-stopped our app, Settings was in front again, and when the next route's wake found no lock screen (the keyguard
does not engage immediately after a sleep), the swipe landed on Settings itself. Over a 22-route loop the owner saw the device
cycling through the Settings pairing search. Now:
- `device_state()` reads `dumpsys power` (mWakefulness) and `dumpsys window` (isKeyguardShowing, mCurrentFocus); read only.
- `wake()` sends KEYCODE_WAKEUP only when the device is not Awake, and opens the lock screen by pressing A twice (owner 12-10; no PIN, no touch input)
  only when it is showing. Still off or locked afterwards: `ABORT`, nothing else sent.
- After `am start`, `wait_focus()` waits up to 15 s for mCurrentFocus to be our app; otherwise the route stops with
  `ABORT <flavour> <route>: ... did not come to the front (focus: ...)` and exit code 1. Loops over routes must stop on it
  (`... || break`).
- There is no other adb input: all game taps come from args.txt inside our app. Never automate Settings or the
  wireless-debugging pairing screens.
- Second finding (18:19, confirmed by a screenshot): even without any touch input the owner saw the loop. Settings search, with
  the query "pair" and the keyboard up, sat under our apps; every force-stop of our app brought it back to the front,
  replaying the query, and the next `am start` covered it again. So refdiff now sends KEYCODE_HOME (`input keyevent 3`) right
  before each `am start`: the launcher is what sits under our app.
Tested: `run ref title` with the device dozing, locked, and Settings search behind the lock: woke, dismissed the lock, ran
(17 shots), slept again.

**Standing rule (orchestrator, 12-08), for every run and brief:**
- Tests on the RP5 use ONLY the test ids `com.ffdimensions.recomp.cov` / `.ref` / `.perf` (12-11 rename; before: an older development id).
- The owner's play copies (an older development install, and the release `com.ffdimensions.recomp` once installed): never install over them, write, push into or delete anything in their
  files/. A test that truly needs it is asked for first (through the orchestrator).
- No wildcard deletes anywhere on the device, and no recursive deletes outside our own named test paths (the cov/ref apps'
  `files/ffd-data`, `files/shots`, `files/game` and the staging dir `/data/local/tmp/ffdref`). Our own test files are removed by
  explicit name only.
Enforced in `tools/refdiff/refdiff.py`: `owner_guard()` refuses `run_as`, `run_flavour` and `setup`'s install for the owner's app
unless `FFD_OWNER_APP_OK=1` is set for an approved run; every device `rm` (via `run_as` or `adb shell`) must name literal paths under the known test paths (`RM_OK_APP`: the cov/ref apps' `files/ffd-data`, `files/shots`, `files/out`, `files/game` and named test files; `RM_OK_SHELL`: `/data/local/tmp/ffdref`), else the tool stops (`check_rm`); any `run-as` of the owner's app through `adb()` is refused too; `diff` uses the cov flavour by
default (`--owner-app` = the old recomp side, guarded); `tools/enhance/dev.py` and `tools/refdiff/devtest.py` run the cov app.
(Why: on 12-08 a worker restoring the owner's files/ tried `rm -rf files/*` in the recomp app; a safety check blocked it.)

### Round 3 routes (12-07, evening: other scenarios, normal magic, event opcodes)
The recompiled side is the **cov flavour** (`refdiff.py diff ROUTE --cov`, today the default; same generated code plus counters; the installed recomp app has no `--map` scenario / `--flag` options and stays untouched). New host options (game.c): `--map N:id:x:y:dir:scenario`
(var5[3] = scenario, `SetMapChangeLoad` through guest_call) and `--flag` / `--var` (`SetFlag` / `SetVariable`); both are guest_call paths, so the ref flavour runs them natively. Fixtures: docs/SAVEEDIT.md.

| routes | what | frames | recomp vs ref |
|---|---|---|---|
| yn505 yn508 yn2501 | YES_NO NPCs (No, again, Yes) | 31 + 31 + 23 | identical |
| div902 div2517 div2612 | DIVERGE list (taps) -> SHOP (keys) | 19 each | identical |
| crystal2011 | JOB_CONTROL + MAGIC (flag1[114] = 1) | 24 | identical |
| rnd2002 rnd2004 | GOTO_RANDOM, scenario 5 | 10 each | identical |
| dbg | common event 265 via `--flag`: HP/MP, PARTY_EDIT, WORLD_MAP | 21 | identical |
| nmagic | Chocobo + Vacuum Wave in battle (normal magic attack) | 36 | identical |
| enemy120 enemy123 | scenario 6 formations 120 / 123 (`--map` scenario 6 + `--battle`) | 28 each | identical |
| s2m1201 s3m1401 s4m1201 s6m1301 | SAVE prompt maps of scenarios 2/3/4/6, the save list, the chapter opening | 19 each | identical |
| s1m10 s2m302 s3m1402 s5m1002 s5m2004 s6m1125 s6m1302 s7m806 s8m201 s9m902 s10m102 s11m2401 s12m205 s14m1401 s15m201 s15m804 | first minute of a map of each scenario | 16-19 each | identical |
| sb4f60 sb5f200 sb6f100 sb7f20 sb8f30 sb9f40 sb11f50 sb12f30 | battle of one formation of that scenario after the switch | 28 each | identical |
| s4m2 s6m625 s10f176 | maps / formation that crash the tour | - | **both flavours crash** (original library: SEGV at 0x400 / 0x10 / 0x0 in the same functions as the recompiled build) |

All frames the game's own PNGs, byte for byte; no frame differs. Two harness artefacts found and fixed in the routes (not translation bugs): **a key on an open choice list** (YES_NO, DIVERGE, "Save your progress?", "Next chapter / Save") is answered by the host's
padui in the recomp flavour only (`rt_observe`), so those routes answer lists by taps and press `a` only on the field and on message pages (first versions of yn2501, div*, s2m1201 ... differed from the frame after the list opened; `s15m201w`, which presses `a` every 60 frames,
still shows it at f02700). Also: the tap position of a DIVERGE list depends on the map (902: y 228, 2517 / 2612: y 137).

### Round 4 routes (12-07, night: later chapters)
Same flavours (cov vs ref), fixture `normalmagic99`; routes built from `PLAY` in refdiff.py (town NPCs and battle events of scenarios 1-12 and 15, walked with touch drags): `play1 play2 play3 play4 play5 play6 play7 play8 play9 play10 play11 play12 play15`
(98 / 98 / 98 / 74 / 74 / 122 / 74 / 74 / 122 / 98 / 122 / 98 / 50 frames) and `s12m2500`, `s15m2500` (the chapter prompt NPC, 33 frames each): **1,288 frames, all identical**. the desktop crash on that NPC (key-driven run; a game out-of-bounds read passed to `%s` in a log formatter, fixed in `gformat` in round 5, COVERAGE.md round 4) never happened on either device flavour.

## Tests by hand on the Mac and the RP5 (12-22)

What the routes above don't reach: imports, the first start, the download. Everything here uses made-up files or the player's own; a test build (hooks on) may only load
from `127.0.0.1`. Put loops into bash scripts (zsh does not split `$VAR`), and start them with `</dev/null` (a `grep` whose file name is empty waits for ever).

### The first start on the Mac, through its pages

A command-line import (`--pixel-assets-import`, `FFD_IMPORT_DIR`) does **not** test the first start: no pages, no import thread. The crash of 12-22 showed only here.

```sh
D=$(mktemp -d)      # an empty data folder each time: the second start is already another case
env FFD_DATA_DIR=$D FFD_HIDDEN_WINDOW=1 FFD_NO_DIALOGS=1 "FFD_PICK_FOLDER=<game files>|<pack.zip>" \
  "FFD_FR_SCRIPT=key:return;wait:500;key:down;key:return;wait:500;key:return;wait:500;key:return" build/ffd --mute --frames 400 > run.log 2>&1; echo "rc=$?"
grep -E "first run: |pixel art: |pixel art import" run.log     # the pages in their order, then the import's result
```

- `FFD_PICK_FOLDER` answers the pickers in turn. Each page takes the next steps up to its button; the last `key:return` is "Start game". One step too few and the last page
  waits for ever, so put a time limit around the run. With `FFD_TEST_PACK` the pages have other buttons: follow the page names in the log.
- Pass = rc 0, "Pixel art is ready", and `custom/`, `pixel2010/` there (32 s on an M4 with the final pack). Then once by hand in a visible window, with the real picker.
- Quitting in between: `FFD_FR_QUIT_AT=20` with `FFD_FR_QUIT_EVENT=1` (the window's close button while the game files are imported) or `=2` (during the download); SIGTERM; and the
  quit request of Cmd+Q, sent with `NSRunningApplication.terminate()` from a small program. Nothing may be imported after a quit during the download.

### The download, on the Mac and on the RP5

- `FFD_TEST_PACK="<page> <size> <sha256> <sha256 of Pack.txt> <address>"` shows the pages in a test build and gives the download its address on `127.0.0.1`.
  `FFD_TEST_NO_BROWSER=1` opens no browser.
- Server: `tools/ci/dl-server.py FILE PORTFILE [CERT KEY]`; its head lists the cases (407 and an empty answer are not in it: add them for a run by hand). `tools/ci/dl-real.c` runs one request without the game.
- RP5: `adb reverse tcp:PORT tcp:PORT` makes the Mac's server reachable as the device's own 127.0.0.1; the variables go into the cov app's `args.txt` as `ENV` lines. The certificate case
  needs a second port. "No network" = remove the `adb reverse` for one run.
- Cases, in both versions, through the pages: good file; cut once (goes on by Range); 401; 407; 404; web page or empty answer; no network; bad certificate; a server that stalls (30 s).
- Beyond the server's answers, all of these found a fault once or guard one: Cancel and at once again, four times in a row; the app swiped away in front and after HOME;
  HOME and back after 25 s; a double tap on the page before (`adb shell "input tap X Y & sleep 0.13; input tap X Y; wait"`); Back.
- Look at the server's log as well: which headers were sent, and when the client went away.

### An import gives the same files everywhere

Digests of the finished pictures, to compare the Mac, the RP5 and the PC. In the data folder (on the RP5 with `run-as`, `sha256sum` in place of `shasum -a 256`):

```sh
for d in pixel2010/c120 custom/c120 custom.sets/*/c120; do
  echo "$d $(find $d -name '*.png' | wc -l) $(find $d -name '*.png' | LC_ALL=C sort | tr '\n' '\0' | xargs -0 shasum -a 256 | shasum -a 256 | cut -c1-16)"
done
```

`LC_ALL=C` matters (macOS sorts differently), and so does the count: a missing folder also gives a digest. `groups.txt` holds the same lines in another order on each system: sort it first.

### Damaged fonts

`tools/fontcheck/run.sh [COUNT] [FONT...]`: the game's font code (font.c, stb_truetype) with AddressSanitizer and UBSan. It draws every character of ten small made-up fonts (nine with one fault each),
of the bundled Noto fonts or the FONTs given, and of COUNT (300) damaged copies of each. Ends with `fontcheck: PASS` or `FAIL`. macOS or Linux with clang; needs `build/deps/fonts`. With 20
copies about 7 s on an M4. Run it after any change to font.c or stb_truetype.h (which has patches of ours). A font of the player's: give its path, the file stays where it is.
In the game a start guard backs this up: `custom/font-try.txt` is there while a player's font is tried; found at a start, the game's own font is used.
