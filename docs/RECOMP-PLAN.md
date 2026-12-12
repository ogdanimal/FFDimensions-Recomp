# Recompilation plan

Targets: Windows x64, Linux x64 (AppImage), macOS arm64, Android arm64. One recompiled code base on all
four, like the earlier recomps. The player supplies their own 1.2.0 APK.

This document is the result of the runtime survey (2026-12-07) of `libjniproxy.so` 1.2.0 and the Java
side in `base.apk`. Numbers come from `llvm-objdump`, `readelf`, Ghidra 12.2 and jadx 1.5.7.

## Verdict

A static ARM64 → C recompiler is a good fit. The code is ordinary compiled C++ with almost no hard
cases: no system calls, no hand-written assembly paths, no barriers, six atomic instructions, C++
exceptions used in one game function, and a small host surface (139 imports plus ~40 Java callbacks).
Function boundaries come for free from `.eh_frame`, and 93% of functions already have names.

## Survey results

### Code
| | |
|---|---|
| `.text` | 978 KB, 250,492 instructions |
| Functions | 3,590 real (Ghidra) / 3,829 `.eh_frame` FDEs; 3,333 named |
| Direct calls (`bl`) | 14,772 |
| Indirect calls (`blr`) | 559: C++ virtual calls, function pointers, JNIEnv calls |
| Indirect jumps (`br`) | 334, of which 229 in game code: `switch` jump tables (e.g. `BattleClass::BattleScriptExec` 10, script interpreters in FieldClass) |
| Scalar FP | 6,786 instructions |
| NEON (vector arrangements) | 2,865 instructions. Mostly `movi`, `sshll`, `fmul`, `dup`, `fmla`, `scvtf`, `fadd`: matrix/vector math and libvorbis. 93 distinct FP/vector mnemonics in all. |
| Atomics | 6 (libc++ guards / emutls) |
| `svc`, `dmb`/`dsb`/`isb` | 0 |
| PAC / BTI | `paciasp` 301, `autiasp` 346, `bti` 643: treat as no-ops |
| `mrs TPIDR_EL0` | 427: Android stack-protector canary at TLS + 0x28. Provide a per-thread fake TLS block. |

### Linking
- Relocations: 4,340 `RELATIVE`, 637 `ABS64`, 122 `GLOB_DAT`, 1,902 `JUMP_SLOT`.
- Exported functions call each other through the PLT (default visibility), so most of the 1,902 jump
  slots point back into the library. The recompiler resolves PLT stubs to direct C calls at generation
  time; only the 139 real imports go to host shims.
- C++: 39 exported vtables, 93 typeinfo objects. libc++, libc++abi, libunwind, libogg, libvorbis and
  emutls (`thread_local` via pthread keys) are linked in statically.

### C++ exceptions
Only one game function throws: `loadSaveFile(char const*)` (3 `__cxa_allocate_exception`, 1
`__cxa_throw`). Catches: the JNI `render` entry point and `MtxFileReader::~MtxFileReader`. Everything
else is libc++ internals (`operator new` failure, `__cxa_call_unexpected`).
Plan: replace `loadSaveFile` and the catch sites with hand-written host C++, so the recompiled code
never unwinds.

### Threads
`MtxThread` wraps `pthread_create`; the sound update thread (`SoundCtrlClass::StartUpdateThread`) and
HTTP connections use it. Each host thread gets its own register context and fake TLS block.

### Imports (139)
- OpenGL ES 1.x fixed function: matrix stack, client vertex/colour/normal/texcoord arrays,
  `glTexEnvi/fv`, `glAlphaFunc`, `glFogf/fv`, blending, depth, scissor, compressed textures, and
  framebuffer objects.
- OpenSL ES: engine, buffer queue player, volume.
- libc / libm / pthread / stdio (`fopen`, `fread`, `fseek`, …), `__system_property_get` (only inside
  emutls), `__errno`, liblog.
- Varargs (`vfprintf`, `vsnprintf_chk`, `vasprintf`, …): the AArch64 `va_list` struct has to be
  converted to the host's in the shims.

## The Java side (what the host has to replace)

The game is an iOS port: `loadFile` looks for `<lang>.lproj/<name>` and then `files/<name>`.

**Native entry points (Java → native), all on `MainActivity`:** `init`, `render`, `pause`, `resume`,
`quit`, `glrelease`, `sizeChange(w, h)`, `touch(action, id, x, y)`, `resetTouch`, `encode(byte[], int)`.

**Java callbacks the native code calls (40):**

| Group | Methods | Host replacement |
|---|---|---|
| Files, paths | `getDataPathBytes`, `getStoragePathBytes`, `getPackFileName`, `loadAsset(offset, size)`, `loadRawResourceBuffer` | User data folder (saves: `save.bin`, `ffl.bin`); `loadAsset` returns raw byte ranges of `main.obb` (this is how the game reads the pack); the 3 `res/raw` files (person, r_chocobo, moogle) |
| Text | `drawFont`, `getFontHeight` | Java draws each string with the Android system font (antialiased `Paint`). Needs FreeType or stb_truetype plus the bundled fonts (Noto Sans, Noto Sans CJK JP / SC / TC / KR). |
| Images | `loadTexture(byte[])` | PNG decode to non-premultiplied ARGB ints (stb_image). Must be exact: the game reads each ICP image's first pixel as a channel-order marker. |
| Strings | `.msd` decoding (`decodeString`) | Probably unused: 1.2.0 has no `.msd` files and its `msg*.dat` text is already UTF-8. If the game does ask for one, port it: SJIS (Japanese) / Windows-1252 → UTF-8. |
| Text entry | `createEditText`, `isEditTextExec`, `getEditText` | SDL text input; on-screen keyboard on Android |
| System | `getLanguage`, `getTotalMemory`, `getFreeMemory`, `getKeyEvent`, `assignBackButton`, `CreateUUID`, `GetVersionCode`, `GetBinaryCode` | Simple stubs / settings |
| Resource download / OBB check | `IsResourceDL*`, `GetResourceDLCount`, `GetFileCheck*`, `IsFileCheckExec`, `GetFileCode` | Report "already present". `GetFileCode` is the `main.obb` XOR key (0x14, the byte sum of `RES_KEY` "8162547865"); with 0 the game falls back to loose files. |
| Network | `http2data`, `http2data_c`, `isConnecting`, `isConnectSuccess`, `getConnectResultBuffer`, `startCloud`, `isCloudActive`, `setupLevelTbl`, `webTo` | Off: no cloud save, ads or store pages. |
| Sound | `playSound`, `stopSound` | Already empty in Java: all audio is native (OpenSL + Vorbis) |

## Data

`main.obb` is an `FFDL` archive: 80 packs, 2,533 files, XOR 0x14, no compression. The format, file
types and languages are in [DATA-FORMAT.md](DATA-FORMAT.md); `tools/obb-extract.py` extracts it.

## Recompiler design

1. **Input:** the ELF, function starts and ends from `.eh_frame` (checked against Ghidra), symbol names
   from `.dynsym`.
2. **Memory model:** load the segments with `mmap` at any base and apply the relocations. Every target is
   64-bit little-endian, so guest pointers are host pointers: loads and stores are plain
   `*(T*)(x[n] + off)`, with no base offset and no byte swapping. The game's heap is the host `malloc`.
3. **Context:** `x0`–`x30`, `sp`, NZCV, `v0`–`v31` (128-bit), FPCR/FPSR. One per thread. Flags are
   computed lazily; the C compiler removes unused ones.
4. **Control flow:** one C function per guest function. `bl` → direct call. `b` to another function →
   tail call. `ret` → return. `br` → jump tables resolved at generation time into `switch`. `blr` →
   lookup of the target address in a table covering `.text`, with a hard error on misses.
5. **NEON/FP:** a header of per-instruction helpers (plain C, vectorised by the compiler; SIMDe where
   it helps). Rounding modes follow FPCR only where the game sets them.
6. **Overrides:** function-level replacements by name: `loadSaveFile` and exception sites, `operator
   new/delete` → host, `__cxa_demangle` and other libc++ internals the game doesn't need, file I/O
   entry points, and later fixes and mods.
7. **Build:** clang/LLVM on all four platforms, with PGO like Skies.

If step 1 of the prototype shows the C route is too slow to build or debug, the fallback is lifting
to LLVM IR with Remill, which already supports AArch64.

## Host runtime

- **SDL3** for window, input, audio output and text input on all four platforms.
- **GLES1 → Dawn/WebGPU.** A small state tracker for the fixed-function calls above, drawing through
  Dawn (Vulkan on Linux and Android, D3D12 on Windows, Metal on macOS). It's the same stack as the Skies
  Aurora renderer, so its build and CI setup carries over. One ubershader covers the texture
  environment modes, alpha test and fog the game uses.
- **OpenSL ES shim** onto an SDL3 audio stream (buffer queue, volume).
- **JNI shim:** a fake `JNIEnv` whose function table routes the 40 callbacks above to host code.
- **Import from APK:** a launcher where the player picks their APK. It checks the SHA-256 against
  `config/`, then extracts `libjniproxy.so` and `main.obb`, like the Skies disc import.

## Testing

The RP5 (Android arm64) can run the original library under a so-loader, the way the Vita and Switch
ports do. Record per frame: the GL call stream and a hash of the game state (the main class objects).
Run the recompiled build with the same input and diff the two. Every translation bug shows up as the
first frame where they disagree.

## Milestones

Implementation details and status: [RECOMPILER.md](RECOMPILER.md).

| | Goal | Done when |
|---|---|---|
| M0 | Survey (this document) | ✔ |
| M1 | `main.obb` extractor | ✔ All 2,533 files extracted; 2,137 PNGs CRC-valid; 261 sound files decode. Still to do: `INP` images, map and text record layouts. |
| M2 | Recompiler prototype | ✔ 3,833 functions (all 250,492 instructions) generate C that compiles in 5 s; `init()` and 600 paced frames run headless on Linux, logging GL calls; the logos and title logo upload as textures. See [RECOMPILER.md](RECOMPILER.md). |
| M3 | Title screen on Linux | ✔ 12-07: renders through Dawn with real text and touch (title, menu, New Game to the opening story, window + headless), with audio (OpenSL shim + mixer, SDL3 stream, `--wav`). Copyright bar shading still differs. |
| M4 | All four platforms | Windows, macOS, Android builds boot; RP5 diff harness running. 12-07: **macOS arm64** (worker M, [PLATFORM-MACOS.md](PLATFORM-MACOS.md): app bundle + first-run import) and **Windows x64** ([PLATFORM-WINDOWS.md](PLATFORM-WINDOWS.md): clang + MSVC libraries, D3D12, CMake) reach the opening story with sound and walk on the world map; Android and the RP5 diff harness still to do. CMake (`CMakeLists.txt`) builds Windows; Linux/macOS still use `make`. |
| M5 | Playable | Controller input, saves, widescreen, settings, CI + packaging |

## Open questions for the owner

1. ~~Chiptune BGM~~ Resolved: not a purchase in 1.2.0. `GameClass::IsPaymentItemEnable` always returns
   1, so every formerly paid item counts as owned, and the Java store methods the native code would
   call (`buyContent`, `requestContentID`, …) no longer exist. The 46 chiptune tracks
   (`sndc<n>_<m>.dat`, next to the normal `snd<n>_<m>.dat`) are in `main.obb`, and
   `SoundCtrlClass::Play` picks them when the option is on. The recomp needs no special handling.
2. ~~Font~~ Decided (owner, 2026-12-07): **Noto Sans**, the Android default, bundled under the SIL Open
   Font License. Noto Sans for English and French, and Noto Sans CJK JP / SC / TC / KR for Japanese,
   Simplified and Traditional Chinese and Korean: the six languages in the text (see DATA-FORMAT.md). The `drawFont` replacement renders with the same metrics Android's
   `Paint` uses: height = ceil(-ascent + descent), baseline at `y - ascent`, antialiased.
