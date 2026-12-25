# FFD 1.1.3 under dynarmic: prototype (Worker M, 2026-12-09)

Owner decision (via ORCH, 12-09): 1.1.3 full port as one all-in-one launcher; first step = run the 32-bit 1.1.3 library under dynarmic.
Inputs: docs/decomp/V113-B44.md (feasibility), V113-HOOKMAP-B45.md + v113-hookmap.tsv (hook/offset map).

## Result

The original 1.1.3 `libjniproxy.so` (ARMv5TE Thumb-1, soft-float) runs on the Mac (M4) through dynarmic's A32 JIT:
boot, the white start screen, the title logo ("TOUCH TO START"), a tap to the title menu (New Game / Help), two taps on New Game
to the prologue text. Headless shots and the window host (SDL3 + Dawn/Metal) both work. The game opens its own OBB with `fopen`,
creates `save.bin` / `ffl.bin`, starts its vorbis decoder thread (`RunThread`, own JIT instance) and creates the OpenSL engine.
1.1.3 draws no border art beside the 4:3 box (1.2.0 does).

## Build and run (macOS; nothing here touches the 1.2.0 build)

```
tools/v113/fetch-dynarmic.sh          # Vita3K/dynarmic e6fc9c5d8e + Boost 1.86 headers -> build/third_party (sha256, mirror fallback)
cmake -S src/v113 -B build/v113 -G Ninja -DCMAKE_BUILD_TYPE=Release && ninja -C build/v113
D=<your game files>/ffd-1.1.3           # your copy: apk/lib/armeabi/libjniproxy.so, apk/res/raw/, the OBB
OBB=$D/com.square_enix.android_googleplay.ffl_gp/main.113.com.square_enix.android_googleplay.ffl_gp.obb
FFD_FONTS=build/deps/fonts FFD113_DATA=build/v113-run/data build/v113/ffd113-proto $D/apk/lib/armeabi/libjniproxy.so $OBB $D/apk/res/raw \
    2100 --tap 1300:640:360 --shot 2099:title-menu.png
FFD_FONTS=build/deps/fonts build/v113/ffd113-win $D/apk/lib/armeabi/libjniproxy.so $OBB $D/apk/res/raw   # Esc quits
```
Headless is paced at 60 fps (the game times itself with `clock_gettime`; `FFD_NO_PACE=1` runs free and the logo then needs far more frames).
`FFD113_TRACE=1` logs every import call; `FFD113_STEP=N` single-steps the first N guest instructions (PC/regs log); `FFD113_NO_INLINE_SVC=1`
runs every shim outside `Jit::Run`.

## Design (src/v113)

| File | What |
|---|---|
| `mem.c` | One 4 GiB reservation = the guest address space; [0, 64 KiB) inaccessible (null guard). Guest heap (size classes + page-rounded large blocks), host data area, thread stacks. |
| `cpu.cpp` | dynarmic A32 (`ArchVersion::v5TE`, fastmem at the reservation, no cycle counting), one `Jit` per host thread. Imports are ARM `svc #i; bx lr` stubs at 0x0f000000; stub 0 ends a `g32_call`. Leaf shims run inside the SVC callback; shims that call back into the guest (`qsort`) halt the JIT and run outside `Run`, with the guest state saved around nested calls. |
| `loader.c` | ELF32 REL loader at 0x10000000 (so 1.1.3 vaddr V = guest 0x10000000 + V): RELATIVE, ABS32, GLOB_DAT, JUMP_SLOT; `init_array`. |
| `shims_libc.c` | libc/libm (soft-float doubles in r0:r1), stdio (guest `FILE*` = guest block mapped to a host `FILE*`; `__sF` = stdin/out/err), pthread (guest thread = host thread + JIT; mutexes by address; keys), C++ runtime (`__cxa_guard_*`, `new/delete` on the guest heap), printf formatter for 32-bit varargs, in-place guest `qsort`. Data imports: `__sF`, `__stack_chk_guard`, `_toupper_tab_`. |
| `shims_gl.c` | GLES 1.x to `src/gfx/gl1.cpp` (unchanged), every argument a 32-bit slot (floats in core registers), pointers through the base. |
| `shims_sl.c` | OpenSL as `imports_sl.c` (same mixer), interface tables and object blocks in guest memory, `SL_IID_*` guest variables. |
| `jni32.c` | `JNIEnv` = guest word -> table of 240 stub slots; Java objects are small handles, array storage in guest memory; the Java side as `jni.c` with `getStoragePath`/`getPackFileName` = OBB folder / name, `GetVersionCode` 1.1.3, no `loadAsset`. |
| `proto_game.c`, `main_proto.c`, `main_win.c` | start-up sequence (`init_array`, `sizeChange`, `init`; no `JNI_OnLoad` in 1.1.3), render, touch(env, act, action, id, float x, float y; x/y on the stack, action 0 down / 1 move / 2 up); headless and window hosts. |

**Why not the low 4 GB:** macOS arm64 SIGKILLs any binary linked with a small `__PAGEZERO` (tested: `-pagezero_size 0x4000` -> exit 137),
so guest addresses cannot be host addresses on the Mac. dynarmic's fastmem (host = base + guest address) covers it at no measurable cost;
the same layout works on Android/Linux/Windows, so one design for all hosts.

**Bugs met:** (1) the return stub's code was never written (zeros run as ARM no-ops into stub 1); (2) macOS `qsort` passes the comparator
pointers to its own temporaries outside guest memory, which libvorbis' `sort32a` dereferenced: replaced by an in-place guest qsort.

## Shims that needed 32-bit variants

All of them: `imports_libc.c` (new file, plus the varargs formatter), `imports_gl.c` (argument slots; the float args move from s-registers to
core slots), `imports_sl.c` (guest vtables), `jni.c` (guest table, handles, guest arrays). Reused unchanged: `gl1.cpp`, `upscale.cpp`, `xbr.cpp`,
`font.c`, stb_image. The 1.2.0 files are untouched; for the launcher the Java side (`java_call`) and the SL mixer should become shared code
instead of copies.

## Speed (M4, 1280x720)

| Scene | render() per frame | imports per frame |
|---|---|---|
| title logo (headless) | 0.6 ms avg | ~440 |
| title (window host, vsync off timer) | 0.9 ms avg, 1.4 ms max | |
| prologue text | 3.4 to 5.3 ms | ~1,830 |
| first frame (JIT compile) | 12.6 ms; worst later frame ~65 ms (one-off compile/load spikes) | |

The window host holds 60 fps. Running leaf shims inline instead of halting changed nothing (identical shot, same times), so
the cost is the JIT code itself plus dispatcher lookups on indirect branches (`sample`: `AddressSpace::GetOrEmit` is the top non-JIT
frame; the arm64 backend has no fast-dispatch yet, `FastDispatchHint` is a TODO in this dynarmic). The RP5 will be slower; measure
field/battle before deciding on tuning (block-linking/RSB options, a return-stack cache in the backend, or our own fast dispatch).

### Field and battle route (12-09, `tools/v113/route.sh`, deterministic)

Route: title -> New Game -> story fields/cutscenes (2 name entries, a scripted battle) -> movement tutorial -> world-map walk -> first
random battle (Nutkin, won ~f17400) -> world map, 21000 frames, fixed clock + lockstep threads, unpaced (CPU-bound). render() only;
the vorbis thread is timed apart (it runs between frames under lockstep).

| Segment | M4 median / p99 | RP5 median / p99 (default sched) | RP5 big cores 4-6 (`taskset 70`) | imports/frame |
|---|---|---|---|---|
| prologue text | 0.73 / 0.83 ms | 2.33 / 4.96 ms | 2.29 / 2.88 ms | ~1,800 |
| story fields | 0.9 / 1.1 ms | 2.4-2.9 / 2.9-5.9 ms | 2.8 / 3.2 ms | ~2,800 |
| world map walk | 1.0 / 1.15 ms | 3.0 / 4.0-5.5 ms | 3.0-3.3 / 4.0-4.4 ms | 3,160-3,365 |
| battle | 0.4-0.84 / 0.94-1.03 ms | 1.8-2.9 / 9.6-17.8 ms (first battle frames, JIT) | 1.3-2.6 / 3.6-3.8 ms | 2,100-2,500 |
| whole route | 0.74 / 1.11 ms | 2.44 / 6.50 ms | 2.31 / 3.71 ms | 1,831 (p99 3,365) |

Maxima are one-off JIT compiles at scene starts (M4 25 ms at the first logo frame; RP5 37-101 ms). The RP5 is ~3x the M4 and uses
under a fifth of the 16.7 ms frame on the main thread (no GPU work in this headless count; the window/app adds gl1's encoding as in 1.2.0).
RP5 runs: command-line build in /data/local/tmp (no app), screen off (dozing), files removed after. `taskset 80` (cpu7) is refused for shell.
The vorbis thread decodes ~2 s of audio per burst: M4 ~88 ms, RP5 ~250 ms (p99), max ~400 ms; it runs beside the game thread on a real
device. Its cost is libgcc soft-float in guest code (`floor` alone 88,200 calls per burst): host versions of the `__aeabi_*` helpers via hooks
are the first tuning step if ever needed. Earlier paced numbers (3.4-5.3 ms prologue on the M4) were CPU power state (sleeping between frames).

Android command-line build: `cmake -S src/v113 -B build/v113-android -G Ninja -DCMAKE_BUILD_TYPE=Release
-DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-30`
(`source ~/Android/env.sh`), then push `ffd113-proto`, the .so, OBB, `res/raw` and `NotoSans-Regular.ttf` (FFD_FONTS) to `/data/local/tmp/ffd113`.

**Known issue: JIT compile hitches.** The first time a scene's code runs, dynarmic compiles it: one-off frames of 37-101 ms on the RP5
(25 ms on the M4) at scene starts (first battle frames, logo, map changes). They will show as hitches on the device. Candidate fixes
(ORCH 12-09, no work yet): pre-compile hot blocks during loads (walk the function list from the hook map / a recorded block list and
`Jit::Run`-free translation), a persistent per-version code cache, or hooking the soft-float helpers (fewer, shorter blocks).

### Offset probe: first results (12-09)

Tools: `--gcdump N:file` in both headless hosts (0x80000 bytes of GameClass = `**g_myApplet`; 1.2.0 0x465268, 1.1.3 0x28c808; GameClass
at guest 0x20003018 in 1.1.3) and `tools/v113/gcmatch.py V120.bin V113.bin` (scalar match within +-0x40 of B45's guess, pointer
check = a guest address at the guess). Run 1.2.0 headless from inside a scratch folder (it writes ./ffd-data).
- Title menu, frame 2099, fixed clock, same taps: both versions at the same screen. 87 GameClass-level TSV rows: 2 CONFIRM (0x17540 -> 0x16640
  value 1043, a running counter; 0x17634 -> 0x16710 value 3), 3 PTR-OK (0x169e8 -> 0x15da0, gfx 0x172f8 -> 0x164dc, 0x4de00 -> 0x488a4),
  75 AMBIG (0/1 values at the title), 4 NOFIND (0x88c-0x8a8: floats 1.0 / 8448 not within the window: other struct or moved further).
- **Mode word verified at runtime** (1.1.3 only): GameClass+0x166dc = 1 title, 3 world map (f14000), 4 battle (f16649) -> B45's 0x175f8 -> 0x166dc is V.
- 1.2.0 does not follow the 1.1.3 route past the title with the same taps (it stays on the prologue text): a 1.2.0 field/battle state
  needs its own route (or its fixtures + a 1.1.3 state reached the same way) before field/battle dumps can be compared.

## Plan: hook port (1.1.3 addresses from v113-hookmap.tsv)

- **Mechanism:** a hook table keyed by guest address. `UserCallbacks::PreCodeReadHook(is_thumb, pc, ir)` runs before every instruction
  is translated: if `pc` is hooked and is not the block's first instruction, return false (the block ends before it and links to `pc`);
  if it is the first, emit `ir.CallSupervisor(HOOK | index)` and continue. So every hook runs at a block start, where the guest registers in
  the JIT state are exact. The callback gets the registers (as a shim does) and returns one of: continue, or "skip/return" (set PC/LR,
  `HaltExecution`, re-dispatch from the new PC, the same halt path the reentrant shims use). Changing the table = `InvalidateCacheRange` for
  that address.
- **Correction (12-09, from the dynarmic source):** `HaltExecution` is only checked at block terminals, so a hook that changes PC
  inside a block that goes on to the original instructions would run the rest of the block first. Three hook shapes instead:
  - *observe* (HOST_OBSERVE, logging, value reads; also the hot draw hooks such as `DrawImageEx` / `GetStringWidth`): the block is
    `CallSupervisor(HOOK|i)` followed by the original instructions. The host must not change PC. No halt, so it is cheap. Leaf hooks run
    inline in `CallSVC` like the leaf shims.
  - *replace* (HOST_REPLACE, e.g. `loadSaveFile`): `PreCodeReadHook` emits `CallSupervisor(HOOK|i)`, sets the terminal
    `ReturnToDispatch` and returns false, so the block holds only the hook. The host sets r0 and PC = LR (with the Thumb bit from LR bit 0).
  - *decide* (ENHANCE/CTRLUI hooks that sometimes skip the function, and the mid-function patches): same one-call block. To return, the
    host sets PC = LR. To continue, it leaves PC = the hooked address and sets a per-thread "step once" flag. The run loop then calls
    `jit->Step()` once (single-step blocks carry `SingleStepping()` in `ir.current_location`; `PreCodeReadHook` does not hook them) and
    then `Run()` again. One halt and one step per call: fine for per-frame hooks, too slow for per-draw ones (use *observe* there).
  Function addresses in the TSV are Thumb (odd): hook pc = address & ~1.
- This maps the 1.2.0 generator's hook kinds one to one: function-entry hooks (HOST_OVERRIDES, HOST_REPLACE, ENHANCE_HOOKS,
  CTRLUI_HOOKS, DEBUG_HOOKS) at the function's 1.1.3 entry; pre-instruction hooks (ENHANCE_PRE, CTRLUI_PRE) at the mapped mid-function
  address; HOST_OBSERVE at entry with "continue". No generator run, no rebuild per hook: the table is data.
- Host hook code reads guest values through `gld32` at 4-byte pointer offsets (a `g32` variant of the `rd64` helpers). Each hook file gets
  a 1.1.3 offset table (struct fields from the TSV) next to its 1.2.0 one, behind one accessor layer so the hook logic is shared.
- Order: the call-driven enhancements first (upscaler and filters are host-side already, widescreen and fast-forward via a few entry hooks),
  then saves (`loadSaveFile` HOST_REPLACE), then padui / controller UI (most points and offsets; needs the 57 `?` points resolved first).

### Hook mechanism P1 (12-09): observe hooks work
`g32_hook_observe(addr, fn, user, name)` (src/v113/cpu.cpp, `PreCodeReadHook` + `CallSupervisor(0x80000000 | index)` at a block start, run
inline in `CallSVC`; single-step blocks are not hooked; `FFD113_NO_HOOKS=1` ignores the table). Probes in src/v113/hooks113.c, off unless
`FFD113_HOOKS=probe` (SetMapChange / SetMapChangeLoad / InitAppearEnemy logged, Rand counted) and/or `hot` (DrawImageEx, GetStringWidth counted).
- **Gate:** route.sh shots (story, worldmap, battle, b18000, end) byte-identical with hooks off / probe / probe+hot.
- **Bases (runtime, from `this`):** FieldClass = GameClass+0x32c08 (1.2.0 +0x350d0); BattleClass = GameClass+0x40518 (1.2.0 +0x44d80).
  So the map id 0x3f2ec = FieldClass+0xc6e4 (1.2.0 FieldClass+0xdc10). SetMapChange map args on the route: 101, 100, 101, 200, 1, 300, 1, 300,
  300, 301, 1 (13 calls), InitAppearEnemy 2 (tutorial f8256, first random battle f16174), Rand 1787 calls, SetMapChangeLoad 0.
- **Cost (M4, unpaced, 21000 frames):** render median 0.74 ms off, 0.75 probe, 0.78 probe+hot (DrawImageEx 777,866 + GetStringWidth 38,101
  calls = ~39 hooked calls a frame): about 1 us per observe-hook call, mostly the register copy; p99 1.11 -> 1.20 ms.

### P2 (12-09): test shortcuts as guest calls, focus pause
src/v113/script113.c: `--map N:id[:x:y:dir]` (the player lands at the map's entrance, not at x,y: docs/SAVEEDIT.md), `--battle N:formation`, `--flag` / `--var N:type:index:value`, `--mode N:mode` in ffd113-proto,
the same guest calls as src/host/game.c with FieldClass = GameClass+0x32c08, BattleClass = GameClass+0x40518 (SetMapChange 0xa0cd1,
SetNextMode 0xa1ee7, SetFlag 0xb3609, SetVariable 0xb3841, InitDropData 0x92729, InitAppearEnemy 0x7de2d, LoadFormation 0x9d4e9). Not ported:
the scenario switch (needs var5[3], FieldClass+0xe464 in 1.2.0, not located in 1.1.3) and the battle-win option. ffd113-win: focus lost ->
SoundCtrlClass::Suspend (0xee82d) and no render; focus gained -> Resume (0xee8d1).
- Gate: plain route.sh shots byte-identical to the pre-P1 binary. `--map 11000:902:5:5:0` -> cave 902 (shot; saved map id 0x3eb08 = 902,
  0x3f2ec still 300: that one is not the live map). `--battle 11000:1` (field) and `--battle 13000:1` (world map) -> mode 4, two Goblins (shots).
  Battle mode value 0x40000 is the same as 1.2.0. `--flag` / `--var` run without error (effect not checked).
- The game itself never calls SetNextMode(0x40000) for its battles (ScriptEncount / the world-map encounter path); the probe hook logs
  SetNextMode with map ids (101, 100, ... 300) on the story route and LoadMap separately.
- RNG: 1.1.3 imports `lrand48`, 1.2.0 `rand()` (BSD random), so the sequences differ by design. Call counts (FFD_HOOKS / FFD113_HOOKS=probe log)
  at every story LoadMap are equal (0, 2, 5, 7, 9, 12, 16, 19); tutorial battle 176 calls in 1.2.0 vs 175 in 1.1.3; then +6 / +6 to the first
  fields. The world-map walks differ between the routes, so later counts are not comparable. GameClass::Rand: 1787 calls on the 1.1.3 route.
  **Fixed-Rand test switch (12-10):** FFD_RAND_FIXED=1 (1.2.0) / FFD113_RAND_FIXED=1 (1.1.3) make every GameClass::Rand(n) return the
  shared sequence in src/runtime/fixedrand.h (Rand(n<=1) = 0 without advancing: 1.2.0 calls Rand(1) twice as often); FFD_RAND_LOG=1 logs
  each call (1.1.3 with lr). Off by default (shots byte-identical). Result: s6 map 1101 + battle 120 split at f3250 in normal runs (turn order,
  enemy action); with the switch all 24 Rand calls match (n and value) and the battle matches (same actor, Thundaga, Body Slam, same HP),
  1.2.0 two frames later. So the split is lrand48 vs BSD rand(), by design.
  `lrand48` is the POSIX 48-bit LCG (a = 0x5DEECE66D, c = 0xB, 48-bit state; default state 0x1234ABCD330E before any `srand48`).
  macOS libc, glibc and bionic (BSD `_rand48` code) all implement it, so the shim's host `lrand48` gives the original's numbers on every
  platform. **VERIFIED 12-09:** unseeded 851401618, 1804928587, 758783491 and after `srand48(1)` 89400484, 976015093 on macOS (M4)
  and on the RP5 bionic as arm64 and as 32-bit ARM CLI binaries (/data/local/tmp, deleted after).
- Focus pause (ffd113-win): UNTESTED. Before any launcher build it needs one real check: the owner clicks away from the window once.

### P3 (12-09): call hooks (replace / decide), loadSaveFile + save files, scenario switch
- `g32_hook_call(addr, fn, user, name)` (cpu.cpp): the hooked block is `BranchWritePC(pc); CallSupervisor(0x80000000|i)` with terminal
  `ReturnToDispatch`; `CallSVC` halts; g32_call's loop runs fn outside `Jit::Run` (it may change c->r and call into the guest). fn returns
  `G32_HOOK_RETURN` (PC = LR, Thumb bit from LR; replace) or `G32_HOOK_CONTINUE` (one `Jit::Step()` of the original first instruction, which
  single-step blocks never hook, then Run on; decide). Test hooks: `FFD113_HOOKS=decide` (Rand + GetStringWidth always continue),
  `decidehot` (+ DrawImageEx), `saveprobe` (loadSaveFile arguments).
- Gate: route.sh shots byte-identical with decide / decidehot (~817k halts + steps on the route). Cost on M4: render avg 0.70 -> 0.71 ms;
  whole run 53.8/54.1 s off vs 54.0/54.1 s decidehot: <= ~0.25 us per call, within run-to-run noise.
- `loadSaveFile` (0x7cf4c) in 1.1.3: r0 = hidden pointer to the {buffer, size} result (AAPCS), r1 = name. src/v113/saves113.c replaces it
  with the 1.2.0 rules: read check (Error Code 1 / 0x65 + log + `g32_error_hook` dialog in ffd113-win, `_exit(1)`), the game's own body
  via a nested guest call, then damaged-slot hiding and the `.bak` before the title's wipe. Also ported (a copy of src/runtime/saves.c,
  same rules and test knobs, the 1.2.0 build untouched): crash-safe writes in the fopen/fclose shims (`.tmp` + fsync + rename, `.bak` when a
  non-empty file is rewritten) and the save-folder check before boot.
- Save gate (1.1.3 vs 1.2.0, the late-save game.bin):
  - good: Load Game File1 -> field map 2004 (0x3eb08), mode 3; route shots identical with the save hooks always on.
  - slot 0 checksum broken: "[save] save.bin slot 0 is damaged (checksum): hidden from the game", the title has only New Game, the taps
    start the prologue; 1.2.0 the same (log line and screen).
  - truncated (100,000 bytes): the boot rewrites it, "[save] ... is rewritten; the old file is kept as ... save.bin.bak"; 1.2.0 the same.
    Before the write port 1.1.3 overwrote it without a backup.
  - unreadable (mode 000): "ERROR: Final Fantasy Dimensions: save.bin can't be read and written", exit 1; 1.2.0 the same. Before the port
    1.1.3 looped at boot for ever (makeSaveFile rb/wb failing), white screen.
- Scenario switch: `--map N:id:x:y:dir:scenario` writes var5[3] (GameClass+0x3ef54) and calls SetMapChangeLoad (0xa1e63).
  `--map 11000:350:10:10:0:7` -> map 350 in scenario 7 = the card game bet screen, the same screen as 1.2.0 `--map 10400:350:10:10:0:7`
  (shots build/v113-probe/p3sc); after it 0x3eb08 = 350, 0x3ef54 = 7, 0x190c0 = 7.

## Plan: runtime confirmation of struct offsets

Guest memory is now readable at any frame, so B45's `I`/`I?` offsets can be checked by running both versions to the same state:
1. A probe build option dumps chosen guest structs at chosen frames (`GameClass` from its global, `MenuClass`, the widget tables, `FieldClass`)
   in 1.1.3, and the same objects in a 1.2.0 headless run from the same save and script.
2. Match per field: a 1.2.0 field used by the host has a value (scalar, or pointer -> pointed-to scalar); look for the same value in the
   1.1.3 struct near B45's predicted offset (1.2.0 offset minus 4 for each preceding pointer). Several states (title, field, menu, battle)
   remove coincidences. Unique matches confirm; others go back to B with the candidates.
3. The same probe checks the save slot layout (B44 claim 3): dump `save.bin` after the same actions in both versions and diff.

## Cross-platform state check (12-10, worker M): reference GameClass hashes

The guest state must not depend on the host CPU, OS or GPU: the same route with the fixed clock gives the same GameClass bytes on every
platform. Reference = macOS arm64 (M4), main 6de5263 (engine code as of 590dd20).

**Command** (repo root; your game files in <your game files>/ffd-1.1.3; BIN = the platform's 1.1.3 headless host, default build/v113/ffd113-proto):

    FFD_NO_PACE=1 BIN=build/one/ffd113-proto bash tools/v113/route.sh OUT \
      --gcdump 9000:OUT/gc9000.bin --gcdump 14000:OUT/gc14000.bin --gcdump 16649:OUT/gc16649.bin \
      --gcdump 18000:OUT/gc18000.bin --gcdump 20999:OUT/gc20999.bin
    python3 tools/v113/gchash.py OUT/gc*.bin

- Clock: `FFD113_FIXED_CLOCK=1` (set by route.sh); `FFD_NO_PACE=1` only changes speed, not the state. 21000 frames, route.sh's input script.
- Size: the headless host's default 1280x720, script coordinates 1280x720. **The size is part of the state**: the guest stores the screen
  size and the layout built from it (a 1920x1080 window run of the same route differs in 3.9-4.1 k bytes per dump). Compare at
  1280x720. (12-10 correction: the first count, 16-31 k, came from a run whose input script was not passed.)
- Dumps: 0x80000 bytes (524288) from GameClass (guest 0x20003018), frames 9000 (story), 14000 (world map), 16649 (battle start),
  18000 (battle), 20999 (end).
- **Mask:** bytes 0-3 of each dump (the first 32-bit word, a guest heap pointer; 0x20001170 on the Mac) are set to zero before hashing; all
  other bytes are hashed as they are. `tools/v113/gchash.py` does exactly this and prints the unmasked word as well. If only the hashes differ
  and word 0 differs too, the guest heap is laid out differently (allocator / mmap hint): report it, but the hash check is the gate.

| frame | SHA-256 (first word masked), 1280x720: since the JNI lifetime fix (review 3.1, 7d2b55e) |
|---|---|
| 9000  | `7b632accaf57773df1310f934df8ec77d4b870f1f2e191b6e1979b8c6ccce2e2` |
| 14000 | `fe40586980b0c49612e37fe17fee62c4034d2c93e20eda766d5fc01b888cf831` |
| 16649 | `e2f59584d4e80a93501053f8addb060f0c139dfe0ab9fbcb7a0e066f4427fa03` |
| 18000 | `d7e1ae8e4de93c8c877320b73fcba0feb18086c256c7e9ce4498edf6342bfe9e` |
| 20999 | `e6d865224006e4d487a936f574321cbfee1c85016dd621f42767ba26f76329db` |

The JNI fix frees JNI arrays in the guest heap, so later guest allocations sit at other addresses: these hashes changed, only by guest
pointers (every other word of the 5 dumps equals the old run; the 5 route shots are pixel-identical). Linux x86_64 and Windows x64
gave the first new values (W 12-11), but the Mac did not: the host paths handed to the game (getDataPathBytes, getStoragePath*,
getPackFileName) were guest arrays of the path's length, so once freed, a path in another heap size class (the Mac's /Users/... folders)
moved later allocations; a longer data folder on Linux gave the Mac hashes exactly. Since the fix (path arrays are a fixed 1024-byte block,
jni32.c jpath) the hashes above are the same for any data / game folder length (W 12-11: Linux with 40- and 180-char data folders and an
80-char game folder, Windows x64; the 5 shots equal the old ones); macOS to be confirmed by M. Between 7d2b55e and the path fix: 9000
`df20cd0f3441895f...`, 14000 `a83aff9067c0bca8...`, 16649 `6025d1ff7df09f78...`, 18000 `fbabf3de186c8c19...`, 20999 `7adc0965c9559f5f...`
(Linux / Windows with short folders; the Mac then gave `a3ba4fa7...`, `a8f457cc...`, `59fd48f7...`, `0644998c...`, `eb112e28...`). Before 7d2b55e: 9000 `8819ceb7c90ae7fd...`, 14000 `36cb2885b91cc15b...`, 16649 `e6296b7f806d9105...`, 18000 `a81f170f395401b4...`, 20999 `e9295c0e514932d3...`.

Both Mac 1.1.3 hosts give these hashes, in every command form of the one binary (`ffd113-proto` / `ffd113-win` links, `ffd --v113-headless`,
`ffd --v113`): the headless host (above) and the window host (hidden window, `--mute
--size 1280x720 --script-size 1280x720 --frames 21000`, the same input script as tools/v113/androidroute.py ROUTE, FFD_SETTINGS and
FFD113_DATA in a scratch folder). The two hosts' dumps are byte-identical, word 0 included. For a window-host check at another size, run the
Mac window host at that size too and compare against it (androidroute.py does that for the device size).

Linux x86_64 (12-10, worker W; dynarmic's x64 back end, WSL): all 5 hashes equal, from `build/v113/ffd113-proto`, the one-binary
`build/one/ffd113-proto` and the window host `build/one/ffd113-win` (hidden, `--size 1280x720 --script-size 1280x720`). Word 0 is
0x20001110 (headless) / 0x20001130 (window) here vs 0x20001170 on the Mac: heap layout only, masked. Game files from another folder:
`FFD113_GAME=<dir with apk/lib, apk/res/raw, com.square_enix.android_googleplay.ffl_gp/main.113...obb> tools/v113/route.sh ...`.

## Open / next

- Not yet exercised: field, battle, menus, name entry (text box), audio by ear (queues drain; the window host feeds SDL), saves across versions.
- `gl1_mark_next_upload_map` (Graphics B map sheets) needs the 1.1.3 `LoadChipImage` caller check (a hook, see above); off for now.
- RP5/Android: dynarmic's arm64 backend + fastmem is what Vita3K ships on Android; needs the CMake target in the Gradle build and a speed run.
- Licences for any package that ships it (ORCH 12-09): THIRD-PARTY must list dynarmic (0BSD), mcl, oaknut, robin-map, fmt, zydis, zycore
  (MIT) and the Boost headers (BSL-1.0). xbyak/biscuit (x64/riscv backends) only if those backends are linked (Windows x64 would link xbyak, BSD-3).
- Fallback sources: `<a local mirror folder>/` holds the pinned dynarmic tarball and Boost tarball (SHA256SUMS there).

### JIT warm-up (12-10, worker M): the compile hitches fixed on the RP5

Measure (`FFD113_SLOW=ms` on ffd113-proto: frames whose render time is over ms, with the guest instructions the JIT translated in them; `jit:` total at the end;
the counter is one relaxed add in `PreCodeReadHook`, cpu.cpp). Translation costs ~2 us per guest instruction on the M4 and ~7.5 us on the RP5 (12,269
instructions -> 92.7 ms). The route translates 131k instructions in all.

Fix: a recorded block list translated ahead. `FFD113_JITREC=file` writes every translated block's location descriptor (first-translation order);
`FFD113_JITWARM=file` (+ `FFD113_JITWARM_MS`, default 4) makes the host call `g32_jit_warm(ms)` once per frame after render: for each listed block it sets
PC / CPSR (T, E) / FPSCR on the main thread's JIT, requests a halt (UserDefined2) and calls Run(): dynarmic's arm64 run_code prelude emits the block
(GetOrEmit) and returns at its halt check before running it, so no guest instruction runs (route shots 5/5 identical with warm-up on). Skipped: blocks in an IT
block and the import stub area (translating a stub block that way recursed forever in the IR). List: `tools/v113/jitwarm.sh` (route, 22,902 blocks), kept in build/.

RP5 (CLI in /data/local/tmp/ffd113, route 21000 frames, fixed clock, unpaced, default scheduling; frames over 20 ms):

| frame | before | warm-up 4 ms |
|---|---|---|
| 0 / 14 / 48 (start, logo) | 40.2 / 54.1 / 92.7 | 40.1 / 22.9 / under 20 |
| 284 (title load) | 142.8 (6,439 insns) | 179.6 (15 insns: not the JIT, a load) |
| 1340, 2334-2338 (story start) | 27.0, 20.2 / 52.7 / 57.5 | under 20 |
| 3664 / 4018 / 4906 | 30.5 / 46.3 / 21.6 | under 20 |
| 8328 / 8360 / 8790 | 40.1 / 22.9 / 23.7 | under 20 |
| 12704 / 12706 / 12738 | 20.9 (0 insns) / 51.6 / - | - / 22.8 (0 insns) / 25.1 |
| 16246 / 16832 / 16924 (first battle) | 20.4 / 31.4 / 36.7 (0 insns) | - / - / 25.1 (0 insns) |
| worst after frame 300 | 57.5 | 25.1 |

No warm slice went over 20 ms. Left: frame 284 (title load, 140-180 ms, not JIT) and 20-25 ms frames that translate nothing (imports: loads).
Open (owner / ORCH): how the list ships (a generated list per version in the app vs recording per user into the data dir and merging), and
coverage beyond the route (a longer recorded play; blocks never listed still compile on first use, as now).

### saves113.c folded into src/runtime/saves.c (12-10, worker M; LAUNCHER.md work item 3)

`src/runtime/saves.c` is now the one plain-C save module for both engines (`saves.h`): crash-safe writes (`saves_fopen` / `saves_fclose`, the open-file
table now locked with an atomic flag for 1.1.3's guest threads), `saves_check_dir`, `saves_load_check` (the game's Error Code 1 / 0x65 before its
body) and `saves_after_load` (wipe backup `save.bin.bak`, damaged slots hidden). Thin entry points: 1.2.0 `rt_host_replace` in `src/runtime/saves_rt.c`
(HOST_REPLACE of 0x38123c), 1.1.3 the loadSaveFile call hook in `src/v113/hooks113.c` (0x7cf4c). `g32_error_hook` is gone: 1.1.3 hosts set the shared
`rt_error_hook`. saves113.c deleted.
- Cases (save-filled, boot logs; build/v113-probe/sv/cases.sh), both engines the same: good (no save line, exit 0); slot 0 checksum broken -> "slot 0 is
  damaged (checksum): hidden from the game"; truncated 100,000 bytes -> "is rewritten; the old file is kept as ... save.bin.bak" (+ .bak on disk);
  unreadable (000) -> "ERROR: ... save.bin can't be read and written", exit 1.
- 1.1.3 by keys (ffd113-win, controller UI): save list -> File3 (empty) -> A -> "Save complete." (slot statuses 3,3,0 -> 3,3,3, slot checksum valid, no
  .tmp left); a new run: title Load Game -> File3 -> Yes -> "Load complete.".
- Gates: oncheck 13/13, autocheck 6/6; 1.1.3 off route 5/5 identical, wd 789476; quitgate both exit 0; RP5 gate 9/9 IDENTICAL + cui-on 5/5 IDENT (APKs 01:48:00 after the 01:47:55 commit).

### Hitch causes on the RP5 (12-10, worker M; ORCH queue item 3)

Tools: `FFD113_SLOW=ms` in the window host (per slow frame: cui / render / overlay / warm / frame_end / gpu ms; JIT-translated instructions,
imports, fread KB, texture uploads + ms, memclr, alloc, `slowmem` = memory accesses that took dynarmic's callback path);
`FFD113_STUBTIME=1` adds the frame's imports by host time; `FFD113_TRACE_FRAME=N` (headless) logs every import of frame N. Device runs:
`tools/v113/androidroute.py OUT --env FFD113_SLOW=40 [--env FFD113_STUBTIME=1]` (cov app, fixed clock, route script).
- The 5 non-JIT windows of D5b session 2 (f2442, f6040, f7190, f12706, f16924; 120-170 ms) are game-thread guest code: 0 instructions
  translated, imports 1-2 ms in total on the device (the save write's fopen / fwrite / fclose with its two fsyncs < 0.5 ms), texture uploads
  < 1 ms, `slowmem` 0 (fastmem works on Android; no code-cache eviction). f6040 / f7190 build two 256x256 RGBA textures
  (`MtxTexture::CreateTexture` + `SetImage2D`, lrand48, 296 row clears), 4-9 ms on the M4.
- **Cause: the Debug-type APKs (cov, ref: every RP5 1.1.3 measurement so far) build dynarmic, mcl and fmt without -O (= -O0)**; our own
  targets have -O2 and release APKs use RelWithDebInfo. Same route, same device, only dynarmic + mcl + fmt at -O2 (experiment; committed
  as aa9ca2d): render average 19.3 -> 8.9 ms, mean of the 2 s maxima 55.1 -> 26.2 ms, the whole run 591 -> 400 s; f6040 / f7190 / f16924
  below 40 ms, f12706 491 -> 71 ms, f2442 296 -> 152 ms (both translate new code: a fresh session without a warm list); the worker-thread
  jobs that follow scene changes (~93k imports, 205 MB allocated, 1-3 MB read; frame_end under the fixed clock) 2.1 s -> 0.25-0.29 s.
  GameClass hashes unchanged (= the Mac window host at 1920x1080).
- **Which earlier RP5 numbers were -O0:** every run in the cov / ref app (androidroute.py, refdiff 1.1.3 runs): the D5b sessions in
  docs/LAUNCHER.md (worst 921 -> 202 ms, the 5 windows of 120-165 ms, window maxima 45.9 -> 24.7 ms), the 12-10 hitch sessions above before the
  -O2 experiment. Not affected (Release builds): the command-line runs from build/v113-android (the Speed table, "JIT warm-up", the frame-284
  title load). Fixed in aa9ca2d (dynarmic, mcl, fmt always -O2).
- **Re-measured with -O2 (aa9ca2d / fbf75d1, cov app, D5b shape: session 1 fresh, session 2 with the warm list, then a real-clock run;
  frames >= 40 ms in render or gpu after the title load, the 5 screenshot frames excluded):** render average 8.7-8.8 ms (was 19.3), maxima
  of the 2 s windows 23.1 ms in session 2 (was 24.7 with the list on -O0). Session 1: 19 frames, session 2: 11, real clock: 11.
  - The 5 D5b windows: f6040 / f7190 / f12706 gone (left: their scene-load frame one or two earlier, 51-63 ms); **f16924 92.5 ms** (two
    MtxTexture textures + the save write; was 152) and **f2442 147 ms** (16k imports: 10.9k memcpy, 3.8k ceilf, 10 JNI calls; 75k imports
    and 137 ms in the real-clock run) remain.
  - Scene loads 46-92 ms (322-599 KB read, 3-11 texture uploads, 1-3 MB allocated): f8328, f9378, f12704, f16246, f16922.
  - GPU-side frames 40-82 ms with little guest work (f1340, f3660, f4518, f8262): first use of a pipeline / texture format in Dawn, not JIT.
  - **Real clock: frame_end 0 in every slow frame**: the ~0.28 s worker-thread jobs after scene changes run beside the game thread and
    never stall it (they only showed under the fixed clock, where the host waits for them). Screenshot frames (gpu 150-330 ms) are the
    test script's own.
  - Session 2's dumps differ from the reference by design: --reuse keeps session 1's save files, so the boot takes another path.

### 1.2.0 parity bar: the once-a-second render spike = the game's 1-second BGM refill (12-10, worker M)

`tools/refdiff/hitch120.py` (1.2.0 route: New Game -> name -> tutorial battle -> town 301 -> world map, 11600 frames, real clock) on the RP5,
`--app cov` (counters), `--app perf` (new flavour: recomp code without counters, own id `.perf`), `--app ref` (the original code natively):

| app | normal render | spike render (once a second, 1.000 s apart in wall time) |
|---|---|---|
| ref (original, native) | 0.5 ms | **18 ms** (median; p90 19) |
| perf (recomp) | - | **39-40 ms** (p90 41.5) |
| cov (recomp + counters) | - | 44 ms (max 49) |

- Same pattern on the Mac (window host, real clock): ~12 ms every 60 frames, render phase only. Not the counters (perf has it), not the host.
- Cause (per-frame function-count deltas from the cov build, Mac): the spike frame differs from a normal logic frame only by one
  `MtxSoundManager::UpdateSource` refill: `MtxOggFileReader::Read` (0x375e6c) decodes one **1-second chunk** of the BGM stream with 44-110
  `ov_read` calls (~124k guest calls vs ~6.5k in a normal logic frame). docs/decomp/AUDIO.md: streams are fed in 1-second chunks from the logic
  tick on the main thread; the original does the same (its 18 ms spike = one missed vsync a second). The recomp's libvorbis is ~2.2x the
  native time on the RP5, so the spike costs two missed vsyncs. Logic runs at 30 Hz (every other render call), `UpdateSource` every tick.
- `MtxOggFileReader::Read(buf, byte offset, frames)`: clamps frames to the loop end, `ov_pcm_seek(vf = this+0x38, pos = this+0x20)`, then
  `ov_read(vf, buf, n, 0, 2, 1, NULL)` until the frames are read, then pos += frames. ov_read's output does not depend on how the reads are
  sliced, so a chunk can be decoded ahead in small slices across ticks with byte-identical PCM.
- **Fix (ORCH OK 12-10): src/runtime/oggahead.c, BGM decode-ahead.** Generator HOST_REPLACE hooks: Read 0x375e6c, SoundCtrlClass::Update
  0x41a190 (one step per logic tick; the ctx is saved and restored around it), and the reader's ~/Initialize/Release/Open x2/Close (drop the
  reader's buffer). After each Read the next chunk is planned (the largest request seen, from the reader's position). One tick does the
  `ov_pcm_seek` alone (~1 ms on the M4), then each tick decodes 1/20 of the chunk with `ov_read(vf, dst, len, 0, 2, 1, NULL)`. A Read is
  served when it starts at the part's position with the same clamp; if the part is not finished, the rest is decoded in place with the same loop.
  A chunk that reaches the loop end comes as two Reads in one tick (up to the loop end, then the loop start): it is planned as two parts,
  the second from the wrap target seen at the last wrap. Anything else runs the game's own Read: the first Read of a sound (at Play, as
  in the original), the first wrap of a stream, a replay seek. Off switch: `FFD_NO_OGG_AHEAD=1`. `FFD_AUDIO_LOG=1` logs every Read
  (hit / game) and seek.
- vf state rule (ORCH condition 2), from a scan of every `bl` to `ov_*` in the image: the game's only users of the OggVorbis_File are
  Open(MtxBinaryReader*) (`ov_open_callbacks`, `ov_info`, `ov_pcm_total`), Read (`ov_pcm_seek` at entry, then `ov_read`), and Close and
  the destructor (`ov_clear`). There are no `ov_*_tell`, time, comment or raw calls, the vtable holds no `ov_*` function, and the only
  other `ov_*` branches are libvorbisfile's own tail calls. The binary reader the callbacks read from belongs to the reader. Every Read
  that decodes seeks first, so the decoder position the ahead leaves behind is never seen. Side effect: libvorbis's guest heap
  allocations happen at other ticks (different heap addresses, same audio and game state; refdiff unchanged).
- Byte-identical (fixed clock, FFD_AUDIO_DUMP = every player's enqueued PCM, before vs after binaries): New Game route (title,
  opening, name, tutorial battle; 75 hits / 6 game Reads), town inn506 (69/4), battle job-battle (27 players, BGM switch + SEs; 83/13,
  all 13 first Reads of a sound), title 12000 frames (loop wraps; 198/3), 4x fast-forward (62/8), and F1 opened mid-track in the window host (14/2).
- Mac, real clock, the hitch route: the 12-13 ms spike every 60 frames is gone; logic ticks are 2.3-3 ms.
- RP5, `hitch120.py --app perf` (11600 frames, real clock), before -> after: render > 20 ms 126 frames (the 1 Hz spike, 39-40 ms) -> 1
  (f7680, 39.6 ms, a one-off: a sound's first Read / a scene change); 1 Hz pattern 83 gaps -> 0; every other frame render <= 5.6 ms.
  Gates on 79ea97d: oncheck 13/13, autocheck 6/6, rp5gate refdiff 9/9 IDENTICAL + cui-on 5/5.
- 1.1.3 has the same Read (MtxOggFileReader::Read -> ov_pcm_seek + ov_read, libvorbis in the guest), but the decode runs on the game's
  own vorbis thread ("Field and battle route" above), not the game thread, so there is no 1 Hz pattern (Mac title: render max 1.2 ms).

### Title-load pause (frame 284) found: the first boot's save-file initialisation (12-10, worker M; 2 tries)

RP5, route start, JIT warm-up on (so no translation in the frame): frame 284 = 150-180 ms with 15 instructions translated.
- Try 1, page faults on fresh guest heap (the frame clears ~6 MB / allocates ~10 MB on the Mac; the RP5 has 4 KB pages): a 64 MiB heap prefault at start
  changed it 174.7 -> 167.3 ms. Not it (probe removed). GPU work is not in these numbers either: the headless host encodes only on --shot frames.
- Try 2, time per host import (`FFD113_STUBTIME=1` + `FFD113_HEAVY=N`: the [stubs] line of a heavy frame then sorts by time): **fclose x20 = 87.6 ms,
  fopen x20 = 12.0 ms**. With a fresh data folder the title creates save.bin and initialises it with 18 in-place slot patches (`rb+`), each through the
  crash-safe path (copy of the 260 KB file, fsync, rename, directory fsync: ~4.5 ms each on the RP5's flash). Second boot (files exist): only reads,
  frame 284 = 32.4 ms on the RP5.
- Same in 1.2.0: the rule is the shared src/runtime/saves.c and 1.2.0's first boot makes the same writes, so per the brief it is noted and left. If it is
  ever wanted: the first-boot rewrite could skip the per-patch copy + fsync while the file was created in this run (one fsync at the end).
- Kept for later hunts: `FFD113_SLOW` now also prints the bytes the guest cleared / allocated in a slow frame (shims_libc.c counters).
