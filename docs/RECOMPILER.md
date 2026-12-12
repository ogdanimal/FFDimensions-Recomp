# Recompiler and runtime

Status (2026-12-07, M3 in progress): every function of `libjniproxy.so` 1.2.0 is translated to C, compiles,
and runs on Linux in a window (SDL3 + WebGPU/Dawn) or headless. The boot logos, the title screen with real
text, the title menu and New Game (two taps, mouse as touch) up to the opening story text all work and
match the RP5 reference. Audio plays (title BGM, menu sounds, story BGM; window through SDL3, headless to a
WAV). Not yet: name entry (`getEditText`), keys/back button.

## Generator: `tools/recomp/ffdrecomp.py`

Python + Capstone 5 + pyelftools. Runs in ~5 s; output in `build/gen/` (not committed: it's derived
from the game binary).

- **Functions:** starts from `.eh_frame` (3,829 exact ranges), plus Ghidra's starts and exported symbols.
  Any direct branch from one function into the middle of another adds a new start there (iterated to a
  fixed point); a function that runs off its end tail-calls the next one. Result: 3,833 functions.
- **One C function per guest function:** `void f_<offset>(ctx_t *c)`. Intra-function branches are
  `goto`; branches to other functions are tail calls; `bl` is a direct C call; `ret` is `return`.
- **Indirect jumps (`br`):** Ghidra's resolved jump tables (`analysis/jumptables.txt`, from
  `tools/ghidra/ExportJumpTables.java`) become `switch` statements on the target offset. Ghidra misses
  some compiler tables of the form `adr base; add r, base, idx, lsl #2; br r` (7 in game code,
  docs/decomp/INDIRECT.md); for those, every instruction from `base` to the function end becomes a case.
  Any other `br` with no table is an indirect tail call.
- **Indirect calls (`blr`) and function pointers:** `call_indirect()` looks the target up in the sorted
  function table, the PLT table, or the host-thunk region.
- **PLT:** each stub is resolved at generation time: to a direct call when the symbol is defined in the
  library (1,900 of them: exported functions call each other through the PLT), else to `imp_<name>(c)`.
- **Registers:** `x0`–`x30`, `sp`, `v0`–`v31` (128-bit union) live in `ctx_t`. NZCV are locals of each
  function (dead across calls under AAPCS64), so the C compiler removes most flag computation.
- **Memory:** guest pointers are host pointers (every target is 64-bit little-endian). Loads and stores
  are `memcpy`-based helpers that compile to plain moves. Image addresses are `IMG(offset)` = `g_img + offset`.
- **PAC/BTI** are no-ops; `mrs TPIDR_EL0` reads the context's fake TLS block (stack-guard canary at +0x28).
- **Fixed-point conversions:** `fcvtzs/fcvtzu Wd, Sn, #fbits` scale by 2^fbits before converting (exact for a
  power of two). 24 sites, among them the engine's `Sin`/`Cos` (`0x364950`/`0x364a00`, 1/8-degree table
  index): before 12-07 the scale was dropped, which broke every rotated or round shape (the title's copyright
  pill, the copyright sign). The vector forms and `scvtf/ucvtf #fbits` (divide by 2^fbits after the convert) are
  handled the same way since gen 4 (none occur in this binary; found by worker M's Unicorn difftest).
- **FNMADD** is `fma(-a, b, -c)` (operands negated, not the sum: an exact-zero result keeps ARM's sign; difftest,
  e.g. `0x4020b0`). NaN sign/payload propagation is the host's (x86 default NaN is negative); not emulated.
- **No self-assignments:** a pre-indexed load/store pair already leaves its address in `a_`, so the generator no
  longer writes `a_ = a_;` (1,609 Apple-clang `-Wself-assign` warnings).
- **Debug hooks:** functions in the generator's `DEBUG_HOOKS` set start with `if (g_hook_on) rt_hook(c, off)`;
  `src/runtime/hooks.c` decodes their arguments. `FFD_HOOKS=1` logs field event lines (event, id, boot type,
  line, opcode, operand bytes; each line twice per map load), map changes and name entry; `FFD_HOOKS=all`
  logs every executed line; `FFD_HOOKS=pad` (or `all`) also logs the field slide pad state (`JobsMenuSlidePad::CalcDir`
  entry: pressed, shown, tracking, finger and centre in 640x384 units) whenever it changes, and the player's tile
  position and facing (`FieldClass::MoveCharaControl` entry) whenever it changes.
- **Host overrides:** functions in `HOST_OVERRIDES` start with `if (g_pad_keys && rt_pad_override(c, off)) return;`
  (after the debug hook). Nothing has run at that point, so returning with `x0` set is a plain guest return. Used
  for `JobsMenuSlidePad::CalcDir`/`CalcSubDir`: keyboard and gamepad walking (`src/runtime/keys.c`, NOTES.md
  "Keyboard and gamepad walking"). `g_pad_keys` is 0 unless a direction is held, so touch-only runs are unchanged.
- **Coverage:** 0 unimplemented instructions. Anything new emits `UNIMPL(addr)`, which stops with the
  guest address. The report is `build/gen/report.txt`.

## Runtime: `src/runtime/`

| File | |
|---|---|
| `ffd_rt.h` | Everything generated code needs: `ctx_t`, flag helpers and conditions, loads/stores, FP helpers with AArch64 semantics (saturating conversions, NaN-propagating min/max, FCMP flags) |
| `runtime.c` | ELF loader (maps PT_LOAD segments, applies RELATIVE/ABS64/GLOB_DAT/JUMP_SLOT relocations), `.init_array`, `call_indirect`, host thunks, guest contexts (8 MB guest stack + TLS block per thread), `image_symbol` |
| `imports.c` | Resolves undefined symbols to host thunks (functions) or host data (`__sF`, `SL_IID_*`) |
| `imports_libc.c` | libc/libm/stdio/pthread shims, guest varargs (`gargs_*`: variadic registers or an AArch64 `va_list`), a printf that pulls arguments from the guest, `qsort` with a guest comparator, guest threads |
| `imports_gl.c` | GLES1 shims: unpack guest arguments and call the state tracker (`src/gfx/gl1.cpp`); the call log stays. `FFD_DUMP_TEX=<dir>` dumps RGBA/RGB uploads |
| `font.c` | `drawFont`/`getFontHeight`: Noto Sans, then the Noto Sans CJK subset for the language, with Roboto's vertical metrics (docs/decomp/TEXT.md) |
| `imports_sl.c` | OpenSL ES objects/interfaces as host thunk tables, and the mixer behind them (see Audio below) |
| `jni.c` | Fake `JNIEnv` (all 240 slots are thunks; unimplemented ones stop with a message) and the Java side: paths, `loadAsset` (raw `main.obb` ranges), `GetFileCode` (XOR key 0x14 = byte sum of `RES_KEY`), `loadTexture` (stb_image PNG decode to ARGB, exact: the game reads each ICP image's first pixel as a channel-order marker), raw resources, stubs for network/cloud/store |

Renderer: `src/gfx/gl1.cpp`. A GLES 1 state tracker. Each draw is converted on the CPU: client arrays are
fetched, the vertices are transformed to clip space, the GL viewport is remapped into the whole target (and
added to the scissor), z goes from [-w, w] to [0, w], and strips and fans are unrolled to lists. Each frame
then goes to WebGPU: one ubershader (texture env MODULATE/BLEND/REPLACE/DECAL/ADD, alpha test, fog), a
pipeline per blend/depth/topology, an offscreen RGBA8 frame blitted to the window, and PNG screenshots.
`FFD_GL_TRACE=<frame>` or `<first>-<last>` (inclusive) logs every draw of those frames: texture, texture env mode and
env colour (`envc`, the BLEND constant), blend, depth, scissor and the transformed vertices.

Audio (`imports_sl.c`, `audio.h`; docs/decomp/AUDIO.md): the game decodes Ogg Vorbis itself and enqueues
16-bit PCM into a new OpenSL buffer-queue player per sound, from its logic tick; its queue callback is empty
and it creates no threads. So there is no audio thread: `Enqueue` copies the PCM (up to the player's 6
buffers, then `SL_RESULT_BUFFER_INSUFFICIENT`), and the host calls `audio_mix()` on the game thread between
frames. Mixing consumes the queues, so `GetState` (`count`, `index` = buffers finished) goes down and the
game refills its 1-second stream chunks or stops a finished sound. Playing players are resampled to 48 kHz
stereo with a 4-point cubic (Catmull-Rom), scaled by `10^(mB/2000)` (`SetVolumeLevel`, `SetMute`) and summed
with clipping. Stopping rewinds to the start of the current buffer (OpenSL 1.0.1); `Destroy` frees the
player. `FFD_AUDIO_LOG=1` logs player calls; `FFD_AUDIO_DUMP=<dir>` appends each player's enqueued PCM to
`<dir>/player<id>-<rate>-<ch>.raw`. Checked 12-07: the game's own Vorbis decode of the title BGM
(`snd0_1.dat`) equals ffmpeg's within 1 LSB for the first 12 s; the mixed 48 kHz output lines up with
ffmpeg's resample of the same file at gain 1.0, correlation 1.000, 50–74 dB SNR per 1 s window, no gaps,
and a 150 s run wraps at the loop end without a seam.

Hosts (`src/host/`): `game.c` (Java start-up order, `touch(action, id, x, y)`, test script
`--shot/--tap/--drag/--autotap/--back/--key/--save/--wav` whose times can be `tag+N` (N frames after a debug-hook tag:
`map<id>`, `op<hh>`, `name`; needed because logic is wall-clock paced and story events drift by hundreds of
frames between runs), focus suspend/resume (`SoundCtrlClass::Suspend`/`Resume`, `0x419f3c`/`0x419f7c`),
the back key, `game_audio_pull` (mix + WAV), `game_audio_by_clock` (mix as much as wall-clock
time says: the headless host, and the window host with `--mute` or no audio device)), `main_sdl.c` (window, mouse as touch, up held 60 ms past the down so a click never
falls inside one 30 Hz logic tick; an SDL3 audio stream whose device thread pulls the mixer (`imports_sl.c` locks
its players against the game thread), as Android's mixer runs beside the game; `FFD_AUDIO_PUSH=1` = the old
push after each frame), `main_headless.c`. The `Makefile` builds both (~12 s with the generator);
`tools/fetch-deps.sh` gets Dawn, SDL3 and the fonts. `-ffp-contract=off` keeps guest fmul+fadd unfused.

## Known gaps

(Refreshed 12-07 gen 12. Done and no longer gaps: keyboard / gamepad walking and the gamepad UI (docs/NOTES.md),
the per-instruction differential test (docs/DIFFTEST.md: 910 forms; findings and fixes there), the reference diff
on the RP5 (docs/REFERENCE.md: all routes identical to the original library), audio gaps after slow frames.)

- **C++ exceptions:** not supported (`dl_iterate_phdr` returns nothing, so unwinding finds no frames). The only
  throw a player can reach, `loadSaveFile`'s (0x38123c), has a host override (generator `HOST_REPLACE`,
  `src/runtime/saves.c`) that shows the game's own "Error Code N" dialog and exits, as the original's catch in
  `render` + Java's ErrorDialog do. Any other throw (`operator new` failure) still ends the process.
- **Saves:** writes are crash-safe and damaged slots are hidden (docs/NOTES.md "Saves"); a slot whose checksum
  passes is trusted, so an edited save with impossible values crashes like the original does.
- **Name entry text box:** no cursor movement or IME composition preview (`src/host/textbox.c`).
- **Window focus under WSLg:** synthetic X input (xdotool) gives no FOCUS_GAINED, so a click in the window
  also resumes after a focus loss.
- **Untested hardware:** a physical gamepad and real keys on Windows (scripted keys and the SDL virtual gamepad
  only).
- **`rand()`** is the runtime's own copy of bionic's generator (BSD `random()`, the same as glibc's) on every
  host: the same sequence for a seed everywhere.
- **Host FP environment:** on arm64 hosts `guest_call` and thread start put FPCR back to 0 (Android's value) if
  host code changed it. x86-64 keeps the default MXCSR. Rounding modes and FPSR aren't covered by the difftest.
- **Windows:** see docs/PLATFORM-WINDOWS.md (src/runtime/win32.c, CMake build, LLP64 notes).
