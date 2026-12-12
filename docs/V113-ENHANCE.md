# 1.1.3 non-widescreen, non-controller enhancements: inventory and port plan (Worker M, 2026-12-09, no code yet)

Scope: every 1.2.0 enhancement that is neither widescreen (done: `src/v113/enhance113.c`, `docs/V113-WIDESCREEN.md`) nor controller UI
(OUT: `padui.c`, `ctrlui.c`, `ctrlui_hooks.c`, `promptbar.c`, `controls_page.c`, keyboard / gamepad walking and the HOST_OVERRIDES / HOST_OBSERVE
entries 0x419010, 0x4199bc, 0x4134a4 that feed them; the "Controller look" and "Button icons" settings rows go with them). Already in 1.1.3: saves
(`saves113.c`), test shortcuts (`script113.c`), hooks (`cpu.cpp`, `hooks113.c`). Sources swept: `tools/recomp/ffdrecomp.py` lists, `src/runtime/enhance.c`,
`src/host/settings*.c`, `src/host/main_sdl.c`, `game.c`, `src/gfx/gl1.cpp` / `upscale.cpp` / `xbr.cpp`, `docs/NOTES.md` (Image options, Fast-forward,
Graphics A / A3c / B1 / B1b / B1c / B2 / C), `docs/GRAPHICS-A.md`, `docs/decomp/GFX-B43.md`, `V113-*.md`, `v113-hookmap.tsv`.

## 0. Findings that shape the plan

1. **The ffdrecomp.py lists contain no non-widescreen, non-ctrlui enhancement hook** except `DrawBtlBg` (graphics C; the 1.1.3 version is already in P2:
   the DrawImageEx call-site hook 0x80fcc). `DEBUG_HOOKS` (MoveEventScript, LoadMap, SetMapChange, SetMenuNameInput, CalcDir, MoveCharaControl) are
   debug logging only (`FFD_HOOKS`), `HOST_REPLACE` loadSaveFile is done (saves113.c). All the rest of the 1.2.0 enhancement work is host-side
   (gl1 + settings + clock), so most items are HOST-ONLY.
2. **The only guest hook any of them needs is Graphics B's map-sheet tag** (1.1.3 `FieldClass::LoadChipImage` 0xa81c8 / Thumb 0xa81c9, 0x14c bytes;
   from `nm -D` of the 1.1.3 `libjniproxy.so`, not yet in the TSV; its sibling symbols: `LoadMapInfo` 0xa7d28, `DrawMapChips` 0xaa4d8 (0x68c),
   `MtxTexture::LoadTextureFromICPBuffer` 0x7b188, `LoadTextureFromICPFile` 0x7b384, `MtxGraphics3D::DrawPrimitive` 0x73018).
3. **The 1.1.3 hosts (`main_win.c`, `main_proto.c`) have no settings, no F1 menu, no fast-forward, no image options, no upscaler call.** Their only
   options are `--size`, `--mute`, `--frames`, `--shot`, and env `FFD_NO_VSYNC`, `FFD113_WIDESCREEN`, `FFD_LANG`, `FFD113_FIXED_CLOCK`. Window host pacing = vsync
   (`gl1_set_vsync`) or a 60 fps timer; no frame-pacing enhancement exists in 1.2.0 either (the game logic is a 30 Hz tick inside 60 fps renders; no
   interpolation / 60 fps mode was ever built), so "frame pacing" = just the `vsync` setting (host-only).
4. **gl1 / upscale are linked and shared already** (`gl1_set_image_options`, `gl1_set_upscale`, the layer path `map_canvas` and the scaler thread live
   in `src/gfx/`, no 1.2.0 guest reads). Only three gaps: (a) the map tag (shims_gl.c passes 0, see item G-B), (b) `g_fixed_clock` is a stub that is
   always 0 in `proto_game.c:10`, so the upscaler worker would not be deterministic under `FFD113_FIXED_CLOCK`; fix = set it from `g32_fixed` in
   `proto_boot`, (c) widescreen hooks in 1.1.3 are installed once from the env at start (`enhance113_install`), so a settings-menu change of the
   widescreen value needs either "always install, no-op when off" or a re-install (`InvalidateCacheRange`); everything else gl1 is runtime-switchable.
5. 1.2.0 `settings_apply_enhancements()` is not reusable as is (calls `ctrlui_configure`, `rt_widescreen_set`, `rt_ff_set_speed`, which are 1.2.0
   runtime symbols). Plan: a `settings113_apply()` next to it that maps the same keys to gl1 / enhance113 / ff113.

## 1. Inventory

Status legend: HOST-ONLY = no guest change, wire it; NEEDS HOOKS = n hooks (1.1.3 vaddr, confidence from the TSV / `nm`); N/A.

| # | Name | What it does | 1.2.0 parts | 1.1.3 status | Risk / notes |
|---|---|---|---|---|---|
| S1 | Settings file (`settings.c`, `settings.h`) | `settings.ini`: `language`, `window_mode/width/height`, `vsync`, `volume`, `pause_unfocused`, `filter`, `supersample`, `post`, `widescreen`, `fast_forward_speed`, `controller_ui`, `button_glyphs`, `upscale`; loaded at start, saved by the F1 menu, `FFD_SETTINGS` override | `settings.c` (no SDL dependency, shared with headless), `settings_apply_enhancements` | **HOST-ONLY.** Link `settings.c` into `ffd113-win` / `-proto`; load in `main`; add `settings113_apply()` (gl1_set_image_options, gl1_set_upscale, widescreen setter, ff speed). Ignore `controller_ui` / `button_glyphs` keys (parsed, unused). Data folder: `FFD113_DATA` (saves113.c). Android: no CLI, read from the files dir like 1.2.0 (`args.txt` pattern) | `settings.c` pulls `rt_log` / `ctrlui_configure` via headers: stub or `#ifdef FFD_V113`. `window_*`, `volume`, `vsync`, `pause_unfocused`, `language` apply in the host, not gl1 |
| S2 | F1 settings menu (`settings_ui.c`, `overlay.c`, `font.c`) | Modal in-game menu over the paused game (`gl1_replay_last_frame`), rows: Language, Window mode, Size, VSync, Volume, Pause when unfocused, Scaling filter, Supersampling, Post-process, Widescreen, Fast-forward speed, Controller look, Button icons, Upscale, Back, Quit; keyboard + gamepad + mouse | `settings_ui.c`, `overlay.c` (gl1_overlay_*), `main_sdl.c:360-380,680`, `settings_host_t` | **HOST-ONLY**, after S1. Menu code is SDL + gl1 only (includes `runtime.h` for `rt_log`, `gl1.h`). Mouse = the game's touch: route the menu before `proto_touch`. Needs 1.1.3 font: `font.c` is the host's own (FFD_FONTS), already loaded by `proto_boot`. Drop the two controller rows | Pause = stop calling `proto_render` and `gl1_replay_last_frame` (the Escape-quit and suspend/resume in `main_win.c` already do the same). Language row: 1.1.3 reads `getLanguage` at start only (`jni32.c:101`), same restart note. Language codes: 1.1.3 has language.dat for more locales (B44 49), but which codes its fonts/messages cover is UNVERIFIED (no tests) |
| S3 | Window modes, size, vsync, volume, pause_unfocused, F11 / Alt+Enter fullscreen, F12 screenshot, Shift+Esc quit | Host options | `main_sdl.c` (`apply_window`, `apply_vsync`, `apply_volume`, `host_sizes`, F11, F12) | **HOST-ONLY.** `main_win.c` is a prototype loop (Esc quits, fixed 1280x720 default). Port: move the 1.2.0 `apply_*` helpers into a shared `host_common.c`, or copy into main_win.c. `pause_unfocused` exists in a basic form (FOCUS_LOST -> `proto_suspend`) | macOS: no exclusive fullscreen (settings.c clamps). Volume: scale in `audio_cb` before `SDL_PutAudioStreamData`. Esc quits today; 1.2.0 uses Shift+Esc (Esc is the pad B key) so change when input lands |
| F1 | Fast-forward (Tab / right trigger, 2x-4x) | Clock offset grows (k-1)x real time while held; > 2x runs `render()` (k+1)/2 times per host frame, draws only the last (`gl1_discard_frame`); host audio ducks to silence in 20 ms; play time scaled back so it stays real | `enhance.c:43-100` (`rt_ff_*`), `game.c:96-114`, `imports_libc.c:414` (`rt_ff_offset_ns` added to every clock), `audio_duck`, `main_sdl.c:407` (`ff_input`, Tab + trigger) | **HOST-ONLY.** (1) add `g32_ff_offset_ns` to `clock_gettime` in `shims_libc.c:210` (both fixed and real branch; for the fixed branch the reference clock is `g32_clock_frame` ns); `time()` stays real; (2) in `proto_render` loop call render `(k+1)/2` times, `gl1_discard_frame()` on all but last, `enhance113_frame_begin()` before each; (3) play time scaled back around each render: 1.1.3 offset **0x191b8** (V, V113-OFFSETS.md: int64 ms; 1.2.0 0x1a130 is rd32, use the low word), read at begin/end; (4) audio duck in `audio_cb` / `audio32_mix` (host mixer, `shims_sl.c:224`); (5) Tab / trigger -> `ff_hold(on)`. Speed from S1 `fast_forward_speed` | **Determinism**: lockstep guest threads (`g32_frame_sync`, one clock frame per render) must advance once per host frame, not per extra render; offset-only speed-up at k=2 is safe, k>2 needs the extra renders. Vorbis RunThread's `usleep` is frame-quantised under the fixed clock: check music does not stall at 4x. Battle ATB / messages run off the same clock (TIMING.md), expected the same |
| G-A | Graphics A: sprite upscaler `upscale = off \| scale2x \| scale3x \| xbr4x` | Sprite / monster / icon textures upscaled on a worker thread at upload (cell mode for map sheets under B2), LRU cache 128 / 192 MiB, per-frame upload cap on the real clock, load-hitch queue, off = byte-identical | `src/gfx/gl1.cpp` (`upload()`, `g_upscale`, `gl1_set_upscale`, worker queue), `upscale.cpp`, `xbr.cpp`; `settings.c` row; `NOTES.md` "Graphics A step 2 / 3 / 3b / 3c" | **HOST-ONLY.** Call `gl1_set_upscale(g_settings.upscale)` at start and on the menu change (live switch re-uploads at once, tested in 1.2.0). No guest read in the module. 1.1.3 textures reach gl1 through the same `glTexImage2D` / `glCompressedTexImage2D` shims (`shims_gl.c`) so eligibility (size / content scan, exclusion of fonts / backgrounds) should carry over; 1.1.3 art may differ (earlier sprite sheets: UNVERIFIED, tune the exclusion list only if a sheet is wrongly (not) scaled) | **Prerequisite**: `g_fixed_clock = g32_fixed` (`proto_game.c:10` today a constant 0), else scaler results arrive asynchronously and shots are non-deterministic. RP5 cost known from 1.2.0 (xbr4x PSS +110 MB; worst per-sheet 30-140 ms off-thread); 1.1.3 on Android runs the JIT in the same process: measure memory, the xbr4x cache cap may need 128 MiB there. Map sheets only benefit once G-B tags them (until then they are "unknown" textures: B2 cell mode is skipped) |
| G-B | Graphics B: map-sheet tag + layer path / seam fix (`map_tiles`, `map_canvas`, merge, erase draws) | Tags the two 512x512 map sheets at upload; at output scale > 1.001 the map quads are redrawn per layer at 1:1 into a layer target and composited (removes the tile grid at 1080p / 4K, `FFD_NO_MAPLAYER=1` off); step-1 UV clamp fallback for 3D-view maps; upscaler cell mode for sheets; no setting, always on | `imports_gl.c:40-57` (`in_load_chip_image`: walks the guest fp chain, return in LoadChipImage 0x3bb5e0..+392 -> `gl1_mark_next_upload_map(1)`), `gl1.cpp:358-640` (`map_tiles`: tag AND every UV on 0.5 / 31.5 mod 32), `map_canvas`, `upscale::cell_candidate`; docs `GFX-B43.md`, `NOTES.md` B1 / B1b / B1c / B2 | **NEEDS HOOKS: 1.** `FieldClass::LoadChipImage(int,int,int)` **0xa81c8** (Thumb 0xa81c9), confidence **D** (symbol from the 1.1.3 `.so`, 0x14c bytes, same name / shape as 1.2.0 0x3bb5e0 392 bytes; not in the TSV: add it, `fn_entry`). Shape **N** (nested call with `in_chip` guard: set `g_in_chip = 1`, `g32_call` the body, clear; or an O hook at entry plus an O/C hook on the return). The shim `FN(glCompressedTexImage2D)` (`shims_gl.c:25`) then passes `gl1_mark_next_upload_map(g_in_chip)` instead of the 0 TODO. The 1.2.0 frame-walk cannot be ported (Thumb-1 code has no fp chain). Everything else in B is gl1-only | **Not yet verified in 1.1.3**: that `DrawMapChips` 0xaa4d8 keeps the half-texel UV inset (0.5 / 31.5), the NEAREST-in-3D rule and the 6-vertex batch (the `map_tiles` second gate), that the sheet is 512x512 PALETTE8 via `LoadTextureFromICPBuffer` 0x7b188 and that 1.1.3 `mc*.dat` are identical (B44 says field chip data is the same; check). Use `FFD_MAPSEAM_LOG=1` (logs tag + classified draws + draws that match only one gate: this is the verification). Expect output change on field maps at ppu > 1 (map content moves up to 1/32 tile, same as 1.2.0 B1). Native 640x384 render must stay identical. The earlier 1.1.3 map-300 21:9 shots (1680x720) show black columns **30\|30** vs 1.2.0 **29\|29**: V113-WIDESCREEN "Off-centre narrow map" attributes that 1 px to the map-layer path; it is the acceptance test |
| G-C | Graphics C: ultrawide battle sides = mirrored copies | `DrawBtlBg` draws the background mirrored beside the picture; owner chose mirror, no setting (the dim / blur / stretch / bars prototype was removed) | `enhance.c` DrawBtlBg 0x386d64 | **DONE in P2** (call-site hook 0x80fcc, DrawImageEx; `enhance113.c:278,633`). Nothing to port | Part of the widescreen port, listed for completeness |
| I1 | Image filter `filter = original \| sharp \| nearest` | Texture sampling of the game's art (sharp-bilinear shader, `Tex::host` overlays untouched; font atlas and 3D-view pixel art stay NEAREST) | `gl1.cpp` (`gl1_set_image_options`) | **HOST-ONLY.** Call from `settings113_apply`. Shared shader, 1.1.3 draws the same GL calls | Off = original, byte-identical. Interacts with G-B (the map layer path forces NEAREST layer targets and `mc` clamp; sharp filter is the "no grid" reference) |
| I2 | Supersample `supersample = 1 \| 2` | 2x render target averaged down; game scissors scale | `gl1.cpp` | **HOST-ONLY**, same call as I1 | Capped at 8192; GPU memory; ignored when `post=sharp` |
| I3 | Post `post = off \| crt \| sharp` | CRT-lite scanlines + mask; sharp pixels = 640x384 native then sharp upscale | `gl1.cpp` | **HOST-ONLY**, same call | `post=sharp` is what makes the native 640x384 4:3 reference shots; interacts with widescreen (the 1.2.0 sharp mode ignores the wide canvas: check 1.1.3 `enhance113_frame_begin` uses `gl1_set_canvas` the same way) |
| H1 | Host overlays: textbox name entry (`textbox.c`, `jni_edit_open`) | The game's `createEditText` opens a host text box (SDL text input, on-screen keyboard), `FFD_NAME` skips it; Enter OK / Esc Cancel | `jni.c:127-142`, `textbox.c`, `main_sdl.c:687-694` | **HOST-ONLY (JNI side).** `jni32.c:104` stubs `createEditText`; 1.1.3's name entry may use a different Java method / the game's own on-screen keyboard (UNVERIFIED: B44 / `V113-PROTO` do not say). Check which name-entry path 1.1.3 uses before porting; the keyboard-driven part belongs to the controller UI step | Low value for a prototype; touch name entry works already (mouse = touch) |
| A1 | Audio duck on fast-forward, host mixer thread, `--volume`, `--mute` | 1.2.0: SDL audio thread pulls the mixer (`imports_sl.c`); duck on FF | `audio.h`, `imports_sl.c`, `enhance.c` | **HOST-ONLY**: duck in `audio_cb` (main_win) and `audio32_mix` (proto) | Part of F1; volume part of S3 |
| D1 | Debug hooks (`FFD_HOOKS`) | Log MoveEventScript / LoadMap / SetMapChange / ... | `hooks.c`, DEBUG_HOOKS | **N/A for users.** `hooks113.c` already has the probe set (`FFD113_HOOKS`); add LoadMap / SetMapChange equivalents only if a route test needs them (not scoped here) | none |
| X1 | Frame pacing / 60 fps / interpolation | none exists in 1.2.0 beyond `vsync` + a 60 Hz fallback timer | `main_sdl.c:874` | **N/A** (nothing to port). The `vsync` setting is S1 / S3; 1.1.3 hosts already have the vsync / timer pacing | The 1.1.3 game renders 60 fps with a 30 Hz tick (V113-OFFSETS: frame counter +0.5 per frame), same as 1.2.0 |
| C0 | Controller UI, keyboard / gamepad walking (`padui.c`, `ctrlui*.c`, `promptbar.c`, `controls_page.c`, hooks 0x419010 / 0x4199bc / 0x4134a4, `controller_ui` + `button_glyphs` settings) | | | **OUT OF SCOPE** (later step) | Keyboard walking is what makes 1.1.3 playable without a mouse, so schedule it right after this port |

Unrelated host extras that are not enhancements (data import `import.c`, app packaging, `--lang`) are not listed: they are the 1.1.3 launcher's job.

### Hook count

Total NEW 1.1.3 guest hooks for everything above: **1** (G-B: `LoadChipImage` 0xa81c8). All other rows are host-only. (The widescreen
port already owns its ~25 hooks; the controller UI will own its own list.)

## 2. Port order, reasons and gates

Each step is its own change; `src/` edits belong to the coder who takes it. "4:3 identity" = `FFD113_WIDESCREEN` unset / widescreen off, all options
off, fixed clock: shots byte-identical to the current `main` of `ffd113-proto` at the same frames (title, field 1400-ish, menu, battle) at 1280x720 and
3840x2160.

1. **Plumbing, no behaviour: S1 + `settings113_apply` + `g_fixed_clock = g32_fixed`.** Gate: 4:3 identity (every option at its default changes nothing);
   a bad value logs the "unknown value" line (existing behaviour).
2. **I1 / I2 / I3 (image filter, supersample, post).** Pure gl1 calls, trivially reversible, the 1.2.0 baseline shots exist
   (`build/gen13/opt/...`), so the diff is easy. Gate: each option on vs the 1.2.0 shot of the same scene (title, field town500-equivalent, menu, battle,
   world map) at 720p and 4K: the same scene on 1.1.3 differs only in the game's own art differences, so compare 1.1.3-on vs 1.1.3-off for "same effect"
   (sharp = crisp, crt = scanlines, ss2 = smoother) and 1.1.3-off vs the previous 1.1.3 shots for identity. `post=sharp` + widescreen on: check the canvas.
3. **G-A upscaler (`upscale`).** Host-only, high user value, gl1-contained; do it before G-B only if the map sheets are not required for the gate
   (cell mode needs the tag; sprites do not). Gate: off byte-identical (step 1 gate); scale2x / scale3x / xbr4x on a field, a battle and a menu: 2 runs
   each cmp-identical (determinism, needs `g_fixed_clock`); live switch off -> xbr4x -> off == plain off; log `upscale: ...` lines show sprite sheets
   scaled and the font atlas and backgrounds excluded; RP5 memory check later.
4. **G-B hook (the only guest hook) + map layer path.** Gate: with the tag on, `FFD_MAPSEAM_LOG=1` shows 2 tagged sheets per field map and classified draws,
   no "matches only one gate" lines; native 640x384 render (post=sharp) cmp-identical to the 4:3 baseline; 1080p / 4K field now shows the 1.2.0 layer path
   (compare gridm score ~1.5 against the 1.2.0 town500 shot, `tools/mac/devtools/gridm.swift`; `FFD_NO_MAPLAYER=1` == old output); upscale on + map
   (B2 cell mode) 2 runs identical; **map 300 at 21:9, 1680x720: left / right black columns 29|29 as in 1.2.0** (was 30|30; median over several shots,
   not one frame: the map's own scroll sway shows 34|26 on single frames); 4:3 and widescreen with the layer path: the field edge rule and the minimap
   unaffected; 3D-view maps (the world map / any map with `+0xaf0` mode 1) keep the step-1 fallback.
5. **F1 fast-forward (clock + extra renders + play time + duck).** After 1-4 because it touches the main loop and the clock (the most intrusive host
   change). Gate: 4:3 identity with FF never held (offset 0, `g_ff_used` false: the old clock path); town walk 179 / 90 / 46 frames at 1x / 2x / 4x
   (1.2.0 numbers, same route) within a frame or two; battle start to first command menu 237 / 119 / 59; play time 0x191b8 over 300 frames held at 4x =
   +5000 ms; music returns after release; no guest-thread stall (vorbis RunThread) at 4x.
6. **S2 F1 menu + S3 window options (F11, F12, volume, pause).** Last of the non-guest items: it is the user-facing surface for 1-5 and wants the
   rows to exist first. Gate: menu open pauses (frame hash stable), every row changes the setting live (filter / ss / post / upscale / ff / widescreen),
   settings.ini round-trips, Esc / Back closes and saves, 4:3 identity with the menu never opened.
7. (Needs a decision) **widescreen live switch**: install the widescreen hooks always and gate on `g_aspect`, so the F1 row works without a restart.
   Gate: toggling off restores 4:3 identity within one frame.
8. **H1 name entry text box**, only if 1.1.3's name entry turns out to use the Java edit dialog; else skip until the controller UI step.

Order rationale: steps 1-2 are zero-risk and prove the settings plumbing; 3 and 4 are the visible graphics work and 4 is the only hook; 5 is the
most intrusive host change; 6 depends on all rows existing; 7-8 are optional.

## 3. Open points for the coder

- Add `LoadChipImage` (and `DrawMapChips`) to `v113-hookmap.tsv`; verify with a disassembly of 0xaa4d8 that the UV inset constants are +0.5 / -0.5 (the 1.2.0
  evidence is in GFX-B43 Q3: `fmov #0.5` at 0x3bf218 / 0x3bf6d8).
- Decide settings location for the 1.1.3 hosts (`FFD113_DATA` next to the saves, plus `FFD_SETTINGS`), and how the Android 1.1.3 app passes it.
- `g32_error_hook`, `proto_suspend` / `proto_resume` already exist for pause; reuse them for the F1 menu.
- `enhance113_set_widescreen(float)` setter needed for S1 (today only `FFD113_WIDESCREEN` at install).

## Status steps 1-3 (Worker M, 2026-12-09): settings, image options, upscaler WIRED

**Architecture (orchestrator rule: one launcher, shared host modules, no copies).** `src/host/settings.c` and `src/gfx/*` are linked into the
1.1.3 `v113core` unchanged (`src/v113/CMakeLists.txt`). `settings.c` reaches into the runtime through three symbols only
(`rt_widescreen_set`, `rt_ff_set_speed`, `ctrlui_configure`, plus `rt_log` already provided by `proto_game.c`). The 1.1.3 engine implements them in
`src/v113/settings113.c` (this is the whole engine interface for now; 1.2.0 implements the same symbols in `src/runtime`):
- `rt_widescreen_set(aspect)` -> `enhance113_set_aspect()` (a pending value read by `enhance113_install`; `FFD113_WIDESCREEN` env still overrides).
  Live switching needs the "install always, gate on aspect" change of port step 7: not done.
- `rt_ff_set_speed`, `ctrlui_configure`: no-ops; `settings113_init()` logs "not in 1.1.3 yet" for `fast_forward_speed != 2` and for controller keys.
When F1 menu / fast-forward land, extend this table (play-time scale, clock offset, pause, GameClass reads) the same way: engine_* functions with a
1.2.0 and a 1.1.3 body; do not fork `settings_ui.c` / `overlay.c`. Shared files were NOT changed (no src/host, src/gfx, src/runtime edits needed so far).

**Wiring.** `proto_boot` (proto_game.c) calls `settings113_init()` first: path = `FFD_SETTINGS`, else `$FFD113_DATA/settings.ini` (default
`build/v113-data/settings.ini`); `settings_load` + `settings_apply_enhancements` -> `gl1_set_image_options(filter, supersample, post)`,
`gl1_set_upscale(upscale)`. `g_fixed_clock = g32_fixed` is set in `proto_boot` (was a constant 0), so the upscaler worker is collected
deterministically under `FFD113_FIXED_CLOCK`. Both hosts (`ffd113-proto`, `ffd113-win`) go through proto_boot, so both read the file. Not applied
yet: window_*, vsync, volume, pause_unfocused, language (host features, step 6).

**Gates** (scripts and ini files in `build/v113-probe/enh/`; `opt.sh NAME SIZE TAG` runs both engines, `cmp.py` compares numerically, sips + python):
1. Plumbing / 4:3 identity: full route (`route-bin.sh`, FFD_NO_PACE=1) -> `build/v113-probe/enh/g1/*.png` byte-identical (cmp) to `build/v113-probe/ws/base`
   for story, worldmap, battle, b18000, end. PASS.
2. Image options at the town field (`field.sh`, `--map 11000:500:33:31:0`, shot f11250) vs 1.2.0 (`route120.sh`, `--map 10400:...`, shot f10650), 640x384:
   off 1.1.3 == 1.2.0 IDENTICAL; filter=sharp IDENTICAL; filter=nearest IDENTICAL; post=crt IDENTICAL; post=sharp IDENTICAL (equals off at native size);
   supersample=2 NOT identical (mean abs 2.8/channel, 0.9% pixels > 60): 1.2.0 changes more between off and ss2 (3.4) than 1.1.3 (1.2) because its map
   layer path (G-B, needs the LoadChipImage tag, step 4) turns on at output scale 2. Expected until step 4.
   At 1280x720 (`-L` runs) full-frame compare is dominated by non-option differences (1.1.3 touch pad overlay, 1.2.0 area-name banner and side border art), so
   compare the on-vs-off delta per engine on the crop 220,130,640,720: sharp 2.07 vs 2.05, nearest 4.44 vs 4.31, crt 12.38 vs 12.11, ss2 0.36 vs 0.39 (113 vs 120).
   off == before: 113 on-vs-off IDENTICAL for the unchanged run; the 4:3 route gate above covers "all defaults changes nothing".
3. Upscaler (640x384, same scene): off identical to before; scale2x / scale3x / xbr4x: 2 runs each IDENTICAL (determinism under the fixed clock; shots
   `build/v113-probe/ws/enh-up_*` and `...-2`). `FFD_UPSCALE_LOG=1`: the same three sprite sheets (hash 7615805a, 8cd8f711, ae40e48f, 256x256 / 256x512)
   are scaled in both engines with identical hashes. Pixels differ from 1.2.0 by 2.3-3.1 mean (0.5-1% > 60) because 1.2.0 also affects the map sheets
   (cell mode, needs the G-B tag, step 4); the 1.1.3 shot is almost equal to its own off at this size (sprites are small at 1x). 
   4K (3840x2160, `enh-4k-*`): no crash; off max RSS 509 MB, xbr4x 648 MB (+139 MB), cache_bytes 117.7 MB (16 runs, 0 evictions), within caps.
Not verified: Android / RP5 memory, upscale on battle and menu scenes, live switch (needs the F1 menu), 4K image-option shots.

## Status step 4 (graphics B, Worker M, 2026-12-09): LoadChipImage tag WIRED

**Code.** `src/v113/hooks113.c`: `chip113_install()` (called from `proto_boot` after `hooks113_install`, always on; `FFD_NO_CHIPHOOK=1` skips it for A/B runs) puts a
call hook on `FieldClass::LoadChipImage` 0xa81c8 (Thumb 0xa81c9): `g_in_chip = 1`, `g32_call(pc|1, 4 args)`, `g_in_chip = 0`, return r0 (the `in_chip` guard
lets the nested call continue into the game body). `src/v113/shims_gl.c`: `glCompressedTexImage2D` passes `gl1_mark_next_upload_map(g_in_chip)` (the 0 TODO is
gone). `g32.h` declares both. `docs/decomp/v113-hookmap.tsv`: LoadChipImage 0xa81c8 and DrawMapChips 0xaa4d8 added (D). **No shared file (src/gfx, src/host) changed**;
the 1.2.0 gates were not re-run for that reason. Hook cost: 52 hits over the 21000-frame route (map loads only).

**Gates** (everything under `build/v113-probe/gb/`, shots in `build/v113-probe/ws/gb-*` and `build/v113-probe/enh/gb-120-*`):
1. PASS. Town 500 (640x384, `FFD_MAPSEAM_LOG=1`): `map sheet tagged: tex 12 / 13 512x512`, `map draw classified` for both (n 1464 / 66), no "tag/pattern only"
   line. This verifies the UNVERIFIED point: `DrawMapChips` keeps the 0.5/31.5 UV inset and the 6-vertex batches. World map (map 1): both sheets tagged, classified with NEAREST (3D view).
2. PASS. Native 640x384 town field: byte-identical to `ws/enh-off` (before the hook) and to `FFD_NO_CHIPHOOK=1`; world map (map 1) identical to no-hook too.
3. PASS (rows). 4K 3840x2160 town 500, `gridm IMG 32 119 89` (built from tools/mac/devtools/gridm.swift to `build/v113-probe/gb/bin/gridm`): rows 10.15 (no tag, grid visible, crop `gb/c-nohook.png`) -> 1.92 with the
   layer path (`gb/c-layer.png`, no grid); 1.2.0 same map 2.16. Cave 902: rows 6.08 -> 1.58 (1.2.0 1.93). The cols score is content-dominated and unchanged (7.4 -> 7.3; 1.2.0 4.04 at a
   different player position / scroll, 15.0 in the cave): the two engines do not show the same frame for `--map`, so cols are not comparable, the grid is gone by eye.
4. NUANCE. `FFD_NO_MAPLAYER=1` is NOT equal to the old (untagged) output: the tag also turns on the step-1 path (UV clamp / seam inset) at ppu > 1, as in 1.2.0
   (cave 902 4K: mean abs 0.62, 0.05% px > 60; town: 3.4, 1.5%). `FFD_NO_CHIPHOOK=1` is the old output. Native size equal in both.
5. PARTIAL. Map 300 21:9 1680x720, 5 shots: tagged 33|26, 33|26, 26|33, 33|26, 29|29; untagged 34|26, 34|26, 26|34, 34|26, 30|30. Every frame is 1 px narrower in black (sum 59 vs 60; the
   un-swayed frame is exactly 29|29 like 1.2.0 instead of 30|30). The sway frames sum 59, not 58: not checked against 1.2.0 on the same sway phase.
6. PASS. `opt.sh NAME 640x384 gb` (`gb/opt-*.txt`): supersample=2, scale2x, xbr4x at the town field: 1.1.3 vs 1.2.0 **IDENTICAL** (before: ss2 2.8, upscale 2.3-3.1): the missing map tag was the whole cause.
7. 4:3 identity: at the default 1280x720 route window (ppu 1.875) story and battle stay byte-equal to `ws/base`, but worldmap / b18000 / end differ (3.6 mean, 4% px > 60) because the map layer now runs
   (expected, same as 1.2.0; `FFD_NO_MAPLAYER=1` still differs, the step-1 path). The route taps are window-pixel coordinates, so `--size 640x384` stays on the title: no native route possible; native
   identity is covered by gates 2 (town field and world map at 640x384). `route-bin` baseline for the new output: `build/v113-probe/gb/route`.

## Gate baseline rule (from step 4, ORCH 12-09)
- The 1.1.3 "4:3 identity" gate compares route.sh shots at 1280x720 (`route-bin.sh`, widescreen unset, defaults) against
  `build/v113-probe/ws/base`. Since step 4 that baseline is made from **b6bb1b5**: graphics B (seam fix / layer path) is always on when
  the map is magnified, as in 1.2.0, so worldmap / b18000 / end changed (story and battle did not). The pre-graphics-B baseline is kept as
  `ws/base-pre-gb`. Later steps gate against the new `ws/base`.
- Graphics B's own identity check is the NATIVE 640x384 render (field + world map byte-identical with and without the tag;
  `FFD_NO_CHIPHOOK=1` = the old path).

## Status step 5 (fast-forward, Worker M, 2026-12-09): F1 fast-forward WIRED (engine side + headless knob; window host Tab only)

**Architecture.** No shared file changed (src/host, src/gfx, src/runtime untouched, so the 1.2.0 gates were not re-run): `settings.c` already only calls
`rt_ff_set_speed`; the 1.1.3 engine now implements the same `rt_ff_*` names as 1.2.0's `enhance.c` in **`src/v113/ff113.c`** (declared in `proto_game.h`):
`rt_ff_set_speed`, `rt_ff_hold(on)`, `rt_ff_factor`, `rt_ff_offset_ns`, `rt_ff_render_begin/end`, plus `audio_duck(on)` (shims_sl.c). The no-op
`rt_ff_set_speed` in `settings113.c` and its "not in 1.1.3 yet" log are gone. A future shared F1 menu / host input calls only these names.
Engine interface (what a shared FF needs from an engine): reference clock (`ff_ref_ns`: host `CLOCK_MONOTONIC`, or `g32_clock_frame` / 60 under
`FFD113_FIXED_CLOCK`), play time read/write (1.1.3 GameClass+0x191b8, int64 ms, two words), audio duck, `gl1_discard_frame`.
- Clock: `shims_libc.c` `clock_gettime` adds `rt_ff_offset_ns()` after the fixed/real branch (0 until FF was ever held: old path untouched). `time()` stays real.
- Renders: `proto_render` (proto_game.c) calls render (k+1)/2 times per host frame with `enhance113_frame_begin` + play-time begin/end around each and
  `gl1_discard_frame()` on all but the last. `proto_frame_end` (clock frame, lockstep guest threads) still runs once per host frame.
- Play time scaled back by k per render with a remainder carry (like 1.2.0). Audio: 20 ms duck ramp in `audio32_mix`, exactly 1 and skipped until used.
- Input: `main_win.c` Tab down/up -> `rt_ff_hold` (speed = settings.ini `fast_forward_speed`), released on focus loss. No gamepad trigger (main_win has no pad
  input yet). Headless: `ffd113-proto --ff FROM:TO[:K]` holds FF over frames FROM..TO at speed K (default 2; applied after settings.ini).
- Test probes: `FFD113_HOOKS=pos` logs `[pos] frame N player (x, y)` (hook on MoveCharaControl 0xa5ab9, r1 = chara, ints +12/+16) and the first
  BattleMenuMain (0x8bf91) per battle; `FFD_AUDIO_LOG=1` now also logs each queue enqueue with the clock frame.

**Gates** (scripts/logs in `build/v113-probe/ff/`, `walk.sh`; fixed clock, 1280x720):
1. Field walk, town 500 (33,33) up to (33,15), pad held from frame 11100: arrival at 11280 / 11190 / 11145 = **180 / 90 / 45** frames from the hold at
   1x / 2x / 4x (1.2.0: 179 / 90 / 46). PASS.
2. Battle (`--battle 11100:1`) to first BattleMenuMain: **264 / 132 / 66** (exactly 1 : 2 : 4). The 1.2.0 numbers 237 / 119 / 59 are the same ratios;
   the 1x offset is the 1.1.3 battle intro length. PASS on ratio (absolute not comparable).
3. Play time over 300 frames held at 4x (`--gcdump`, 0x191b8): 146100 -> 151091 = **+4991 ms** (1x control +5000; 1.2.0 +5004). 9 ms (0.2%) short: PASS, not exact.
4. FF never held: route (route-bin.sh, BIN=build/v113-hook/ffd113-proto) story / worldmap / battle / b18000 / end all cmp-equal to `ws/base`. PASS.
5. Vorbis RunThread at 4x: the music queue enqueue schedule (FFD_AUDIO_LOG) over the whole 11450-frame run is identical at 1x and 4x (228 enqueues,
   first 150 lines cmp-equal, 6 in the held 300 frames both); the thread keeps its once-per-host-frame wake. PASS.
6. Shared files: none changed, so no 1.2.0 FF/oncheck/autocheck re-run. Real (unfixed) clock: 4x hold over 400 title frames runs clean, no crash (offset path only; no
   timing measurement without pacing).
Not verified: Tab in the window host (no interactive run), RP5 (no key / trigger input path there yet: the Android host must call `rt_ff_hold`), real-clock walk
speed, WAV silence while held (duck is the same code as 1.2.0), save-and-reload with play time after FF.

## RP5 speed run with the options on (12-09, CLI build of 037715f in /data/local/tmp, removed after)
route.sh, 21000 frames, fixed clock, unpaced, 1280x720 headless; options file `widescreen=16:9`, `upscale=xbr4x`, `filter=sharp`
(graphics B active, the map is magnified):

| | render median | p99 | avg | max |
|---|---|---|---|---|
| defaults (no settings file) | 2.37 ms | 5.48 ms | 2.39 ms | 236 ms |
| widescreen 16:9 + xbr4x + sharp | 2.49 ms | 6.00 ms | 2.52 ms | 184 ms |

+0.12 ms median (+5%). The headless count is the guest render() call; the upscaler runs on its own thread and the GPU work is not in it
(as for 1.2.0's headless numbers). Max = one-off JIT compiles (known issue).

## Status step 6 + FF fold-back (Worker M, 2026-12-09): F1 menu + window options in ffd113-win, one shared fast-forward

**FF fold-back.** `src/v113/ff113.c` is gone. The `rt_ff_*` logic (speed, hold, clock offset, play-time scale-back with remainder carry,
audio duck call, log line) is one plain-C file **`src/runtime/ff.c`** used by both engines; the API stays declared in `runtime.h` (1.2.0) and
`proto_game.h` (1.1.3). Engine interface = **`src/runtime/ff.h`**, three functions each engine defines:
`ff_eng_ref_ns()` (reference clock: fixed-clock frame time or CLOCK_MONOTONIC), `ff_eng_playtime(int64*)` / `ff_eng_set_playtime(int64)`
(GameClass play time: 1.2.0 `+0x1a130` int32 in `enhance.c`, 1.1.3 `+0x191b8` int64 in `settings113.c`; returns 0 = no game yet).
`audio_duck` and `rt_log` are the same symbols in both engines. The per-frame render loop (k+1)/2 renders + `gl1_discard_frame` stays in
`game.c` / `proto_game.c` (6 lines each, engine call sequences). Builds: 1.2.0 and Android take `src/runtime/*.c` by GLOB (no list edit);
`src/v113/CMakeLists.txt` lists `${SRC}/runtime/ff.c`. `saves113.c` NOT folded (not trivial: its own atomic-write copy of saves.c).

**Step 6, shared host modules** (no copies). New **`src/host/winopts.c/.h`** (moved verbatim out of `main_sdl.c`): `winopts_apply_window`,
`winopts_apply_vsync`, `winopts_sizes`, `winopts_note_size`, `winopts_toggle_fullscreen` (F11 / Alt+Enter), `winopts_system_fullscreen` (macOS green
button), `winopts_button_of_scancode` (keyboard -> PB_*), `winopts_button_of_name`. `settings_ui.c`, `overlay.c`, `settings_os.c`, `settings.c`
are linked unchanged apart from one addition: `settings_host_t.features` (`settings_ui.h`; 0 = the 1.2.0 host, nothing hidden):
`SHF_NO_CONTROLLER` hides the Controller look and Button icons rows (the same mechanism as the Android row hiding), `SHF_WS_RESTART` shows "Restart the
game to apply the widescreen change." when the widescreen value differs from the one at start (the 1.1.3 hooks are installed at start; step 7 not
done). 1.1.3 links them as the static lib `v113host` (CMake, ffd113-win only; headless / Android CLI do not need them).
Engine side in `src/v113`: `main_win.c` (window host rewritten around the shared modules), `proto_game.c` (**`proto_suspend` / `proto_resume` now call the
app's own `MainActivity.pause` / `resume` JNI exports**; the old `SoundCtrlClass::Suspend` call had no `this` and crashed in `EndUpdateThread`,
so focus-loss pause never worked; under `FFD113_FIXED_CLOCK` they are skipped: the sound thread only runs at frame sync, the call would hang),
`jni32.c` (`jni32_set_language`), `settings113.c` (init once; early call from the window host).
What the window host does now: settings.ini (FFD_SETTINGS, else `$FFD113_DATA/settings.ini`) read before the window: size / mode / vsync, volume
(SDL stream gain), `pause_unfocused` (focus loss pauses only when set), language (`settings_language()`: auto = system language, FFD_LANG wins; applies
at start; which codes 1.1.3's text covers is still UNVERIFIED), F1 menu (modal, mouse + keyboard; Esc closes it, Esc with the menu closed still quits,
Shift+Esc always), F11 / Alt+Enter, F12 screenshot, the 60 fps timer also when vsync is off. While the menu is open `proto_render` is not called
(game clock frame unchanged, logged), `proto_suspend` + SDL audio paused, the last frame is replayed under the overlay. Rows live: Display, Size,
VSync, Volume, Pause, Filter, Supersampling, Post, Fast-forward speed, Upscale; Language and Widescreen need a restart (noted in the menu).
Test knob (mirrors 1.2.0's script keys): `ffd113-win --key N:name:len` with f1, f11, tab, up/down/left/right/a/b (menu), click-X-Y; `--shot` up to 8.

**Gates** (scripts in `build/v113-probe/s6/`: `ff120.sh`, `ff113.sh`, `menu120.sh`, `menu113.sh`, `live113.sh`):
1. 1.2.0 FF unchanged: headless fixed clock, town 500 `--map` (33,33) walk up, `--key up` + `--key ff` at f10500, FF speed 2 / 4 via settings. Arrival at (33,15)
   176 / 88 / 44 frames at 1x / 2x / 4x before AND after (this route starts the hold 1-3 frames earlier than the 179 / 90 / 46 measurement; same
   1 : 2 : 4); play time over the 300 held frames +5008 / +5004 ms (x2 / x4), identical; battle start -> BattleMenuMain at the 30-frame log resolution
   10740 / 10620 / 10560 (240 / 120 / 60), identical. Note: the 11:31 binary differed from a HEAD build in unrelated draw counts, so the before numbers come from a
   control build of HEAD (git version of `enhance.c`), after = ff.c build.
2. 1.2.0 `oncheck.sh` 13 of 13 IDENT, `autocheck.sh` 6 of 6 pass (after winopts / settings_ui changes). 1.2.0 F1 menu shots (title, 3 menu states:
   open, Size row + Language row changed, deeper rows) byte-identical before / after (the 11:32 `ffd-cov` vs the new `ffd`), settings.ini identical.
   `make` and `make cov` build; the Android clang syntax check of winopts.c, settings_ui.c, ff.c, enhance.c, main_sdl.c passes (no Android build run).
3. 1.1.3 FF unchanged (`ff113.sh`): walk 180 / 90 / 45, battle 264 / 132 / 66, play time 146108 -> 151108 = +5000 over 300 frames at 4x; identical numbers
   before (pre-fold binary) and after.
4. 1.1.3 4:3 identity with the menu never opened (`route-bin.sh`, ffd113-proto): story / worldmap / battle / b18000 / end cmp-equal to `ws/base`.
5. 1.1.3 menu (ffd113-win hidden): F1 opens (shot checked by eye: controller rows hidden); game paused: clock frame 1500 at open and at close (fixed clock;
   real clock run: suspend + resume log, no hang); live == startup (cmp-equal shots) for filter+post and for supersample+upscale+ff speed set in the menu vs the
   same values in settings.ini; settings.ini round trip: values changed in the menu (vsync 0, volume 90, pause 0, widescreen 16:9, ff 4) are written on close,
   re-read at the next start (`widescreen: 1778:1000` installed, `fast-forward on (x4)` with Tab), file rewritten identical; window size row resizes the window live; mouse:
   a click on a row's > arrow changes it, a click outside the panel closes.
Not verified: fullscreen / borderless switching in ffd113-win (hidden window), gamepad (no pad input in ffd113-win), a real vsync-on run, Windows / Linux, Android
(ffd113-proto CLI has no menu).

## Not yet ported / open (12-09)
- Step 7 (optional): widescreen live switch (install the hooks always, gate on the aspect); today the menu row says restart. Step 8 (optional): name-entry text box.
- Fold-back debt: `src/v113/saves113.c` (copy of saves.c plain-C part) should become one shared file when the launcher is integrated. FF is done.
- FF: no Android input path calls `rt_ff_hold` yet; audio duck not captured; Tab in ffd113-win not tried interactively (the `tab` script key and the log were).
- Controller UI port (ctrlui step): keyboard / gamepad walking, the two hidden menu rows, Esc as B (then Esc must stop quitting), and the side-switch port.
