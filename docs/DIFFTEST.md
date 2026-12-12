# Differential test of the instruction translations

Purpose: check each per-instruction translation made by `tools/recomp/ffdrecomp.py` against a reference CPU.
For every instruction form the generator emits, random registers, flags and memory go through Unicorn (arm64,
`ARM64_MAX` CPU model, the reference) and through the generated C for that one instruction. All state is compared.

## Run

    .venv/bin/python -I tools/difftest/difftest.py [--vectors N] [--per-form K] [--only RE] [--seed S] [--jobs J]

Defaults: 32 vectors per test, 6 encodings per form. Last full run: `--per-form 10 --vectors 64` (about 70 s on an
M4). Output is in `build/difftest/` (ignored): `report.md`, the generated `tests_*.c`, `harness`, `image.bin`,
`inputs.bin`, `outputs.bin`. The generated C is compiled with `clang -std=gnu11 -O2 -g -ffp-contract=off -w`.
`-w` matters: Apple clang 21 prints about 1600 harmless `-Wself-assign` warnings for `mov xN, xN`.

## Design

- `harness.c` (a native program) maps the flattened `libjniproxy.so` PT_LOAD segments at `IMGBASE`
  0x200000000000 (so `g_img` = `IMGBASE`, and `adr`/`adrp`/literal loads match Unicorn, which runs the
  instruction at `IMGBASE + addr`) and a 4096-byte scratch buffer at `BUF` 0x300000000000, filled from
  splitmix64(memseed). It runs one test function `t_N(ctx_t *, fl_t *)` per input record and writes the outputs.
- Form key = mnemonic + operands with register numbers and immediates abstracted (about 910 forms). Per form up
  to K encodings are kept, preferring distinct immediate signatures (fbits, shifts, lane indexes), then distinct
  register-aliasing patterns.
- Inputs (seeded): random NZCV; GPRs from uniform 64-bit, special values (0, -1, INT_MIN/MAX, 0x80000000, ...),
  small signed ints and copies/neighbours of the previous register; vector registers from random bits, f32 lanes
  or f64 lanes drawn from a special pool (+-0, +-inf, quiet/signalling/negative NaNs with payloads, 2^31, 2^63 and
  neighbours, denormals, max finite, 65504, 1/3 ...), or small ints.
- Memory forms: base register = BUF + 0x800 - disp (so the access lands mid-buffer, sp too); index register 0..7
  (sxtw: small signed low word, uxtw/sxtw: random upper 32 bits); a post-index register gets 0..64.
- Compared: x0..x30, sp, NZCV, all 16 bytes of v0..v31, and every changed buffer byte. Not compared: FPSR.
- Difference classes: "NaN payload/sign only" = FP mnemonic, and every differing 32- or 64-bit lane is NaN on both
  sides. Everything else is a "real" mismatch. A Unicorn error is reported per test, not as a mismatch. A harness
  crash (status 1) is reported per test.
- Fixed-point converts (`fcvtzs/fcvtzu/scvtf/ucvtf ... #fbits`) run first, with every fbits value found in the
  binary and at least 128 vectors each. Only 3 such instructions exist in the binary (`fcvtzs w,s,#3`,
  `fcvtzs w,s,#0xc`, `fcvtzu x,s,#2`), so the test also adds synthetic encodings (fbits 1..64 samples, scalar
  w/x from s/d and vector 2s/4s/2d), placed at `0x500000` in the image. They are labelled `[synthetic]`.
- Skipped: b, b.cond, bl, blr, br, ret, cbz/cbnz, tbz/tbnz, nop/bti/pac*/aut*/xpac*, dmb/dsb/isb, prfm/prfum,
  mrs/msr, udf/brk/hlt, and any translation containing goto/return/call_indirect/f_/imp_. Conditions are still
  tested through csel/cset/ccmp. The report lists the skipped mnemonics with site counts.
- Expected, not bugs: `stxr/stlxr` status and memory (Unicorn fails a store-exclusive without a prior `ldxr`; ours
  always succeeds; these tests are not compared) and FPSR cumulative flags.

## Limits

- Single instructions only: flag liveness across instructions and branch conditions are not covered.
- The reference is Unicorn (QEMU softfloat). Results depend on the host for our side: this was run on arm64, where
  the C compiles to the same FP instructions. On x86 NaN propagation (which operand's payload wins) would differ,
  so rerun on Linux x86.
- FPCR is 0 (no FZ/DN). Rounding-mode and FPSR behaviour are not tested.
- Coverage is random sampling: K encodings per form and 32..64 vectors per encoding.

## Results (2026-12-07, seed 1, 64 vectors, K=10, generator as of commit cc8dd50 base)

250494 instruction sites decoded; 910 non-control forms (57389 unique encodings); 3063 tests (2911 real
encodings + 152 synthetic); 205952 vectors; no harness crashes, no Unicorn errors.

| area | forms | tests | real mismatch forms | NaN-only forms |
|---|---|---|---|---|
| 0 fixed-point converts | 22 | 155 | 12 (all synthetic vector) | 0 |
| 1 flags/conditionals | 182 | 381 | 0 | 0 |
| 2 wide mul/div | 19 | 63 | 0 | 0 |
| 3 float<->int conversions | 35 | 54 | 0 | 0 |
| 4 fused/unfused FP | 49 | 133 | 0 | 2 |
| 5 FP compare/select | 32 | 53 | 0 | 0 |
| 6 bitfield/byte order | 36 | 168 | 0 | 0 |
| 7 NEON integer | 127 | 233 | 0 | 0 |
| 8 NEON struct ld/st | 27 | 36 | 0 | 0 |
| 9 exclusives/atomics | 8 | 9 | 0 (`stlxr` not compared) | 0 |
| 10 everything else | 393 | 1778 | 0 | 0 |

Mismatches:

| form | finding | class | fix |
|---|---|---|---|
| `fcvtzs/fcvtzu w/x, s, #fbits` (in binary, 3 sites) | found on the first run: fbits ignored | bug, FIXED by worker A (rerun: 0 mismatches over 128 vectors each) | |
| `fcvtzs/fcvtzu/scvtf/ucvtf v.2s/.4s/.2d, #fbits` | fbits ignored (result is a plain convert) | bug, not in the binary (latent) | `vfcvt_int` / `vcvt_fp`: scale by 2^fbits (multiply before the convert, or divide after scvtf/ucvtf) |
| `scvtf/ucvtf s/d, w/x, #fbits` | raises Unimpl (loud) | not in the binary | `int_to_fp`: divide by 2^fbits |
| `fmla v.2s/.4s` | with several NaN operands the result payload differs from hardware and Unicorn | NaN payload only | order of NaN operands in `fmaf(n, m, acc)` emitter; harmless unless NaN payloads matter |
| `fnmul s` | with a quiet and a signalling NaN operand, payload differs (`-(a*b)` is reassociated by the compiler) | NaN payload only | emit `-(a) * b` only if payloads matter; ignore |

Native check (this host is arm64): hardware agrees with Unicorn on both NaN cases, so these are generator-side
differences, not Unicorn quirks.

## Whole-function mode

Purpose: the single-instruction test cannot see cross-instruction problems (flag liveness, branches, loops, jump
tables, call/return glue). This mode runs whole guest functions in Unicorn and through the generated C
(`build/gen`, linked from `build/obj`) with the same random registers, stack and memory, and compares after return.
Files: `funcdiff.py` (driver), `funcharness.c` (C side), `funcreport.py` + `stepharness.c` (bisect, report),
`memfill.h` / `libfill.c` (the same deterministic memory fill on both sides, used from Python through ctypes).

### Run

    PATH=$PWD/.venv/bin:$PATH .venv/bin/python -I tools/difftest/funcdiff.py [--func REGEX|ADDR] [--hot-only]
        [--valid N] [--hot-valid N] [--tries-per-valid K] [--seed S] [--jobs J] [--no-bisect]

Needs `make` to have produced `build/gen` and `build/obj` (they are only read). Defaults: 16 valid vectors per
function, 64 for the hot list, up to 24 tries per wanted valid vector. A full run takes about 2 minutes on an M4.
Output is in `build/difftest/func/` (`report.md`, `funcharness`, `inputs.bin`, ...). Re-run after every regeneration:
the harness is relinked each time. `--override build/difftest/mut/funcs_NNN.c` links a modified copy of one
generated file (test of the test); `FUNCDIFF_OPT=-O0` sets the optimisation level of that override.

### Design

- Image: PT_LOAD segments flattened at `IMGBASE` 0x200000000000 with the `R_AARCH64_RELATIVE` relocations applied;
  GLOB_DAT/JUMP_SLOT/ABS64 of defined symbols point into the image, of imports to a trap page
  (`TRAP` 0x400000000000, 16 bytes per import). Same bytes on both sides. `.bss` is refilled for every vector with
  pointers/ints/floats (like BUF), so global singleton pointers are not null.
- Memory: BUF 1 MB at 0x300000000000 (pointer words point into its first 64 KB; 3, 6 or 10 of 16 words are pointers,
  2/16 small ints, 2/16 small float pairs), stack 256 KB (sp 4 KB below the top, top 8 KB random), TLS 4 KB with the
  canary at +0x28 (`TPIDR_EL0` in Unicorn, `ctx.tpidr` in C), the same on both sides.
- Unicorn: x30 = sentinel 0x500000000000 (unmapped), run until pc == sentinel, at most 3 M instructions per run.
  NZCV starts at 0 (the generated C starts every function with all flags 0). Any fault, timeout or non-allowlisted
  import makes the vector "Unicorn-invalid": it is skipped and not run in C. Valid vectors are then run in C:
  a signal, a stub abort, an unresolved jump table, a bad `call_indirect` target or a 2 s timeout is a mismatch.
- C: `funcharness` links `funcs_*.o` + `functable.o` + a generated `stubs.c` (`imp_<name>` for every import in
  `imports.txt`; a stub that is not allowlisted siglongjmps out). `call_indirect` is real (binary search over
  `g_functable`, then the PLT table, then the trap page).
- Import allowlist, implemented for real on both sides: `memcpy memmove memset memchr strlen strcmp strncmp
  __memcpy_chk __memmove_chk __strlen_chk sinf cosf tanf atan2f powf expf logf sin exp log ldexp ldexpf`.
  Float maths on the Unicorn side calls the same host libm through ctypes. Deterministic fakes (the same on both sides):
  `rand` (LCG, reset to seed 1 per vector), `srand`, `time` (1700000000), `clock_gettime` (that + clock id, 123456789 ns),
  `gmtime` (fixed `struct tm` in TLS+0x100, `gmtoff` and `zone` zero). `__stack_chk_fail` is not allowed but does not
  disqualify a function (the canary is equal on both sides, so it is never reached).
- Function selection: leaf = no `bl`/`blr`, `br` only through a jump table inside the function, no tail call or
  fall-through out of the function, no import. Near-leaf = same, but calls (including tail calls) only go to leaf or
  near-leaf functions (least fixed point, so no recursion) and to allowlisted imports. One-instruction `b` thunks are
  skipped. The hot list is matched by name (Ghidra name and mangled dynsym name) against: Sin/Cos/Tan/Atan, `*ToDeg`,
  GetRand/Rand, Matrix/Vector/Quat/Colo(u)r, `BattleClass::Calc*/Check*/Is*Hit`, Set/GetGameData, ICP/PNG, vorbis,
  mdct, oggpack, drft, `_vp_`, `_ve_`, bitrev, smallft, Lerp, Cross, Dot. Hot functions come first and get 64 valid
  vectors.
- Argument profiles: vector 0 all zero, vector 1 all BUF pointers; then 60% follow the Ghidra signature (pointer, int,
  float, double) and the rest is a generic mix of BUF pointers, small ints, random 64-bit values and the special
  float pools of the single-instruction mode in v0..v7. Callee-saved registers and the others are random.
  A function is retried (up to 24 x the target) until it has enough Unicorn-valid vectors; the valid rate is reported.

### What is compared

Real mismatch classes: x0, x1, x19..x30 (x30 must be the sentinel), sp, v0..v3, the low half of v8..v15
(callee-saved), changed bytes of BUF, of the live stack (at or above the final sp) and of the writable image
segments, and any C crash/abort on a Unicorn-valid vector. Informational only: the other x registers (x16/x17
differ by design: Unicorn runs the PLT stubs, C calls directly), v4..v7, v16..v31, the high half of v8..v15,
dead stack below sp. NZCV is not compared: the generated C keeps flags in a function-local variable, so the end state
is not observable. A real class that differs only in NaN payload/sign (registers or memory, at any alignment) is
reported as "NaN only".

### Bisect

For the first failing vector of each failing function Unicorn is re-run with a code hook that records pc and all
registers before every instruction, a write hook (the written bytes are read back after the step) and the emulated
imports as extra steps (up to 250000 steps; longer traces are skipped). `stepharness` then replays the trace: for each
executed instruction it reloads the registers and NZCV from Unicorn's pre-state, runs that instruction's single
translation (`Gen.translate`, compiled once per distinct pc) and compares registers, flags and memory (memory is
kept equal to a reference copy that Unicorn's writes are applied to) with Unicorn's next state. Branches are
rewritten so that the translation stores its target in `x31`, which is checked against the next pc. The first step
that disagrees is the culprit (address, text, Unicorn vs translation). If every step agrees, the report says
"every single step agrees: control-flow/liveness issue". Steps whose only difference is NaN payload/sign are counted,
not reported.

### Limits

- Only leaf and near-leaf functions run; everything with other imports (malloc, files, GL, threads) or `blr` is out.
- The valid rate depends on the random memory: functions that walk two or more levels of structure pointers, read
  state set up by the game, or call through random function pointers get few or no valid vectors (listed in the report).
- Flags at entry are always 0 and not compared at exit.
- Unicorn has no model of caller-saved clobbering by imports, and PAC is run as the generator treats it (no-op pair).
- Real libm results are compared bit for bit on this host (arm64 macOS); on another host they would differ from the
  C side only if the two used different libms, which cannot happen here because both call the same one.
- The C is the project's `-O2` build. The compiler may reorder the operands of commutative float operations, so NaN
  payload/sign can differ from hardware (see results). This is not seen by the single-instruction mode.

### Whole-function results (2026-12-07, seed 1, generator as of main 03a7f72, 109 s)

3833 functions: 1256 leaf, 515 near-leaf (including the functions that only call the fake `rand/time/gmtime` and
`__stack_chk_fail`), 151 one-branch thunks skipped. Tested 1738 (1256 leaf, 482 near-leaf), including all 292 hot-list
leaf/near-leaf functions (GetRand and SetGameData now run, thanks to the fake rand/time/gmtime).
Functions with at least 1 / 4 / 8 / 16 valid vectors: 1686 / 1669 / 1651 / 1613; hot list 281 / 280 / 275 / 265 of 292.
39365 valid vectors were run in both (196622 Unicorn tries, 20% valid). 52 functions got no valid vector (they walk
two or more pointer levels, read game state, or hit a `brk`/`ldaxr` on random data; listed in `report.md`).
Before the `.bss` refill 161 functions had none.

| function | finding | class | fix |
|---|---|---|---|
| real mismatches | none: no register, memory, branch or crash difference on any valid vector | | |
| `FUN_00451390` (0x351390, float butterfly), `FUN_00453dd4` (0x353dd4), `Bezier` (0x368308) | result differs only in NaN sign/payload (register and memory), 1-3 of 16 vectors; the bisect finds no differing single step; recompiling the function's file at `-O0` removes all three | NaN only, caused by the `-O2` C compiler reordering the operands of commutative float operations across instructions (a NaN operand picks the sign/payload) | none needed unless NaN payloads matter (they are not used by the game logic seen so far); otherwise build the float functions at `-O0`/`-O1` or force the operand order in the emitter |

Test of the test: a mutated copy of `funcs_000.c` (changed branch condition and shift in `oggpack_look1`) was reported
as a real mismatch with 1 of 64 vectors differing; a mutated `Gen.translate` (`lsr` mask) was named by the bisect as the
culprit instruction. Without such a mutation the bisect answers "every single step agrees".


## gformat (printf for guest variadic arguments), round 5

`tools/difftest/fmttest.sh` compiles `src/runtime/imports_libc.c` with `fmttest_host.c` and runs the vectors in `fmtvec.h` through `gformat` with
a synthetic AAPCS64 `va_list` (named arguments use 2..6 registers, so every vector crosses the register-save-area / stack switch at a different
place; 32-bit integers carry garbage in the upper half like real registers). The expected text is `fmtvec.expected`, recorded from bionic's
`snprintf` on the RP5 (`fmttest.sh record`: NDK build of `fmttest_dev.c`, run once over adb shell, nothing installed). Add a vector to `fmtvec.h`
and re-record when a format feature is added. See docs/COVERAGE.md round 4 "Chapter prompt crash" for the bug that started it.
