# Memory checks (use-after-free, overruns, races, shutdown)

One command, run before each release. It builds the game with clang's sanitizers, plays scripted and seeded random routes in both versions
and ends with `PASS` or `FAIL`. Linux only (clang, Xvfb, `LD_PRELOAD`); nothing here ships.

```bash
MC_DATA=<data folder> MC_SAVE=<save.bin> tools/memcheck/memcheck.sh [--quick] [--no-build] [--jobs N]
```

- `MC_DATA`: a data folder with `config.txt`, `v120/` and `v113/` (both versions imported). It is read only: each run links `v120`, `v113`, `custom`,
  `pixel2010` and copies `saves`; settings come from a file of their own (motion smoothing on, controller look on or auto, pixel mode on).
- `MC_SAVE`: a 1.2.0 `save.bin` in the field (a fixture: "Resume" on the title loads it; for 1.1.3 the same file is used and the game starts where it can).
- `MC_FIXTURES` (optional): a folder of `<name>/save.bin`: each one is also played for 7,000 frames (shops, jobs, yes / no, a town).
- `MC_OUT`: where the runs go (default `build/memcheck-runs`; use a disk, a few GB, not a RAM `/tmp`).
- Every run is hidden (Xvfb on a private display, `FFD_HIDDEN_WINDOW=1`), muted, `FFD_NO_DIALOGS=1`, and has its own `FFD_DATA_DIR`. It never
  touches a real data folder.

## What it does

1. **Build** (about 10 min the first time): `build/san/ffd` + `libffd113.so` (ASan + UBSan, our code and the generated C; the generated code is
   built without UBSan, its shifts and unaligned words are the guest CPU's), `build/plain/ffd` (no sanitizer, for guard malloc),
   `build/tsan/ffd` (ThreadSanitizer, 1.2.0).
2. **Self-checks.** A tool that reports nothing proves nothing, so each one must report a planted read first (`FFD_TEST_PLANT_UAF`,
   `FFD_TEST_PLANT_GUEST_UAF`): ASan in 1.2.0, the poisoned guest heap in 1.1.3, guard malloc. If one stays silent the result is `FAIL`.
3. **Routes** (`tools/memcheck/monkey.py`; the same mode, seed, frames and version make the same options, the line is in `run-*/route.txt`):
   - `script`: every main menu page opened (A, B), every settings category entered and left, taps switching the touch look while a page is open, battles
     (attack, B, the menu in a battle).
   - `capture`: Settings opened once, then battles: the hidden frames and asynchronous picture copies of `savedpics.c`.
   - `random`: seeded pad / tap routes: main menu, settings, forced battles (with a scripted victory), window resizes, many A / B / direction presses.
     Odd seeds use the controller look, even seeds `controller_ui=auto` with taps.
   - `title`: the main menu's Config page, Return to title, then the title's own load, four times (same save loaded again and again).
   - `ini`: damaged `settings.ini` files (`fuzz-settings.py`: huge, negative, empty, non-number values) for 1,500 frames each.
   - `quit`: the window's close event at chosen frames (settings open, a battle starting, a picture copy pending, mid-battle), both versions.
   - `lang`: a live language change asked for again and again while encounters start (`FFD_TEST_LANG_AT`).
   - `guard`: the `capture` route on the plain build under guard malloc (below).
   - `tsan`: one random route under ThreadSanitizer.
4. **Summary** (`sum.py`, `tsan-sum.py`): reports are grouped by kind and top frames. A report listed in `tools/memcheck/known.txt` is `KNOWN`
   (the game's own over-reads, benign wraps); anything else, a crash, a `FATAL` or a non-zero exit is a failure.

Measured 12-22 on a PC loaded by other jobs (3 runs at a time): `--quick` (15 runs, 4 builds already done) 23 min, PASS. Full (about 40 runs, TSan) was not timed end to end: estimate 2 h.

## The three views

| Tool | Sees | Blind spot |
|---|---|---|
| ASan + UBSan (1.2.0) | every access in our code and in the generated C; guest memory is the host heap, so the game's own bad reads show too | code that is not built with it: Dawn, SDL, the C library's own users |
| Poisoned guest heap (1.1.3, `src/v113/mem.c`, `FFD_GUEST_ASAN`) | host code (shims, hooks, tables) that reads or writes a freed guest block; freed blocks stay poisoned in a quarantine (16,384 blocks or 192 MiB) before the allocator reuses them | accesses of the JIT-ed guest code itself (fastmem) |
| Guard malloc (`guardmalloc.c`, `LD_PRELOAD`) | any code, also the prebuilt Dawn and SDL: every block has its own pages and an inaccessible guard page; a freed block becomes inaccessible for good. A fault prints the stack (`addr2line -e ffd -f -C`, offsets) | slow (about 5x), 1.2.0 only; the guest's own blocks are the C library's (`gm_real_malloc`) or the game's over-reads would stop every run |

Proofs that each can report (12-22): a planted read in each; guard malloc on the build before 788fbba (`gl1_capture_async`'s MapAsync callback freed the
buffer Dawn still held) faults in `dawn::native::BufferBase::MapAsyncEvent::Complete` on the first opening of Settings, the fixed build
runs the same route clean; the 1.1.3 poisoned heap, run with `FFD_TEST_NO_FREED=1` (the 0.7.6 state: no table drops what the guest frees), reports
`cmdlay.c pl_sync` reading a freed list, and the normal build is clean on the same route.

## macOS: Guard Malloc (by hand, both versions)

The system's own library; the normal build, no recompile. It sees our code, SDL, Dawn and Metal's host side, and the host side of 1.1.3 too
(the guest's memory is one block there, so the game's own reads inside it are not checked).

```
cd OUT && env DYLD_INSERT_LIBRARIES=/usr/lib/libgmalloc.dylib FFD_DATA_DIR=DATA FFD_GAME_VERSION=1.1.3 FFD_SETTINGS=OUT/t.ini \
  FFD_HIDDEN_WINDOW=1 FFD_NO_DIALOGS=1 FFD_NO_PACE=1 FFD_NO_VSYNC=1 FFD_VIRTUAL_PAD=1 \
  REPO/build/ffd --size 1280x720 --mute --run-unfocused --save SAVE --key ... --frames N > log 2>&1
```

- `DYLD_*` must reach `ffd` directly: macOS drops it when a system program (`perl`, `bash`, `/usr/bin/time`) starts it. `env VAR=... ffd` works.
- Check that it is on: the log has `GuardMalloc[ffd-...]` lines. No such lines = the run proves nothing.
- A fault is a plain SIGSEGV / SIGBUS: the log's `[crash] at` lines name the functions; `lldb -b -o run -o bt` for the rest.
- Several times slower. The routes used on 12-22: Settings opened, every
  category and a few rows, full screen on and off, Settings inside a battle, battles with escape, quit while a picture copy is pending.
- `--key` lists: 1.1.3 refuses very long ones (about 20,000 frames of route is fine).
- Proof (12-22): the build before 788fbba faults in the capture callback at the first opening of Settings, the fixed build runs the same
  route clean. `FFD_TEST_PLANT_UAF` is NOT a proof here: clang removes that read in the normal build.

## Android: GWP-ASan (by hand, a debuggable build)

Samples about one allocation in ten with these settings (Android 13; the package name without a prefix), so run long routes:

```
adb shell setprop libc.debug.gwp_asan.sample_rate.PACKAGE 10
adb shell setprop libc.debug.gwp_asan.max_allocs.PACKAGE 16000
adb shell setprop libc.debug.gwp_asan.process_sampling.PACKAGE 1
```

- Check that it is on: `run-as PACKAGE cat /proc/PID/maps` shows `GWP-ASan` lines.
- The report (allocated by / deallocated by) is in logcat's crash buffer. A signal handler of our own hides it: the coverage build's must be off.
- Clear the three properties afterwards (set them to an empty string).

## Not covered

- Windows builds; macOS and Android only by hand (the two sections above): run them too before a release.
- Dawn / SDL / Mesa internals other than through guard malloc; TSan sees only instrumented code (the Vulkan driver's own races are `KNOWN`).
- The guest code's own memory errors in 1.1.3 (the JIT runs it; only host code reading guest memory is checked).
- 1.1.3 under guard malloc, TSan for 1.1.3, quit during a pixel-art import or a data-folder move (the import thread is not stopped by a window
  close: see "Listed" in the 12-22 report), Android's JNI paths.
- The test shortcuts `--name-entry` and `--field-mode 0x30005` (save screen) are not in the random routes: used while a battle runs they build states the game never has (seed 107 crashed in the game's own code and read a freed layer block). Name entry and the save screen are reached by the pad (the main menu's Save page) and by fixtures only.
- Game over, flee and back attack are reached only by the random routes' forced battles (`--force-back` is not in the default set).
- Routes are random: a clean run says "nothing in these seeds". More seeds: edit the seed lists at the top of `memcheck.sh`.
- Real GPUs: the runs use Mesa's llvmpipe (software Vulkan).

## When it reports something

1. Find the run folder (`MC_OUT/run-*`), the line in `route.txt` repeats it (`route.sh OUT EXE VERSION MODE SEED FRAMES on`).
2. Decide whose it is: generated C frames (`f_xxxxxx`) are the game's; a frame in `src/` is ours. The game's own over-reads go into `known.txt`
   with a reason (FieldClass::DrawChara, `f_3bfed0`, is the first).
3. Fix ours in its own commit with a route that fails before and passes after (a test hook, like `FFD_TEST_LANG_AT`).

## Files

`tools/memcheck/`: `memcheck.sh` (the whole run), `route.sh` (one run), `monkey.py` (routes), `sum.py`, `tsan-sum.py` (verdicts), `known.txt`,
`guardmalloc.c` (it also works with the 1.2.0 guest blocks given to glibc), `fuzz-settings.py` (damaged settings files for `MC_INI`), `ubsan.supp` (empty).
