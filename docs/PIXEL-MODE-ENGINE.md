# Pixel mode: the engine side (design, W, 2026-12-16)

Owner request (via ORCH 12-16): a "Pixel mode" that draws the **original 2010 i-mode FF Legends art** instead of 1.2.0's art.
Design only, no code. The art facts come from B104 (`D:\ffd-win-build\scratch-b\ffl2010\FINDINGS.md`, `docs/decomp/B104-FFL2010.md`
on decomp when it lands) and the pilot in `docs/decomp/B102-PIXEL-PILOT.md`; the asset-to-asset map is B105 (in progress). B's answers
to the open questions (12-16, data in `D:\ffd-win-build\scratch-b\ffl2010\cov`: `framemap.csv`, `framefeet.csv`, `maps.csv`) are folded in below.
**V** = read in our code or the decomp notes, **I** = inferred, not checked at runtime.

## Summary

- **One upload hook covers all three asset kinds.** Map chips, field characters and monsters all load through
  `MtxTexture::LoadTextureFromICPFile(tex, name, fileManager)` (1.2.0 `0x37eb1c`; callers `FieldClass::LoadChipImage`,
  `GameClass::LoadCharaImage`, `PaletteCtrlClass::ReadResourceImageForICP` <- `BattleClass::ReadEnemyImage`) (V, call graph).
  Tag the next GL upload with that file name (the same pattern as today's map-sheet tag, `gl1_mark_next_upload_map`), and gl1
  swaps in the pack image when Pixel mode is on.
- **Half-size art needs no UV or rect changes** if the pack image is laid out like the 1.2.0 sheet at half size. The game's UVs are
  pixel rect / texture size (RENDER.md, V), and gl1 already keeps a texture's logical size apart from its GPU size (`Tex.w/h` vs
  `gw/gh`, the upscaler's k). A half-size image becomes "k = 1/2". Chips are exact 2x in 1.2.0, so they need no remap. Characters
  need a **re-layout at import** (2010 16x24 frames into 1.2.0's 50-px cell grid at half size), not an engine remap. Monsters: only
  55 of the 115 shared images are exact 2x (B, correcting B104); the other 60 need a **per-image size override** after load (S).
- **The pixel look** needs the field drawn on a 2-unit grid: snap positions in Pixel mode (S-M) first; a half-resolution field
  render target (L) only if the snap is not enough. Best with Picture size Pixel-perfect or the sharp filter; field zoom and the 3D
  view cannot keep a clean 2010 grid.
- **Loading:** an import step like 1.2.0's: the player picks their Keitai World download (.jar + .sp), we decode and convert it into
  `<data dir>/pixel2010/` (PNG per 1.2.0 file name + an index). Per-asset fallback: an automatic half-size version of the 1.2.0 art.
- **Size:** about 2-3 weeks of W time for chips + characters + monsters on both engines, mostly the import/converter. The biggest
  risks are coverage (chapters 2 and 6+ are missing, so mixed art is unavoidable) and character placement.

## 1. Texture substitution

### What exists (V)

- Every game texture ends in `gl1_tex_image_2d` / `gl1_compressed_tex_image_2d` (`src/gfx/gl1.cpp`; 1.2.0 via `imports_gl.c`, 1.1.3 via
  `src/v113/shims_gl.c`), then `upload(Tex&, name, w, h, fmt, rgba)`. ICP images arrive as `GL_PALETTE8_RGBA8_OES` (512x512 map sheets,
  power-of-two character and monster textures; the content sits at the origin, the rest is clear).
- `Tex` keeps `w, h` (logical: what the game and the GL state see) and `gw, gh` (the GPU texture: `w*k`, `h*k` for the upscaler). The
  shader samples with normalised UVs and reads texel counts from the GPU texture (`textureDimensions`, `tex_size = gw/gh` for
  sharp-bilinear, the map-cell clamp uses `0.5 / textureDimensions`). So **a GPU texture of any size works with the game's UVs**.
- Map sheets are recognised at upload by a flag set around `FieldClass::LoadChipImage` (1.2.0 `in_load_chip_image` in
  `imports_gl.c`; 1.1.3 hook `hk_loadchip` at `0xa81c9` in `hooks113.c`).

### What to add

1. **Name tag.** A hook at `LoadTextureFromICPFile` entry (1.2.0 `0x37eb1c`: x0 the texture, x1 the name, null-checked at `0x37eb4c`, V;
   1.1.3 `0x7b384` Thumb (`0x7b385` in dynsym): r0 the texture, r1 the name, r2 the file manager, B from `nm -D`)
   copies the name (e.g. `fldchr13_0.dat`, `mc13_2.dat`, `mon0_3.dat`) to `gl1_set_next_upload_name()`. The name is the file that
   was actually opened: the loaders try `_<palette>` and fall back to `_0`, so the tag follows that. The upload consumes the tag.
   1.1.3 uses the existing nested-call pattern (`hk_loadchip`). (A hash-keyed lookup, using the 1.2.0 pixels as the key, would need
   no hook, but the import would then have to decode every 1.2.0 ICP exactly as uploaded, and 1.1.3's sheets differ in places.
   The name is simpler and debuggable.)
2. **Pack lookup in `upload()`**, Pixel mode on: `pixel2010/<name>.png` (stb_image, already linked). If the image is `w/2 x h/2` of
   the texture (the pack stores the whole power-of-two texture, padding included, so no content/texture-size mismatch), write it as
   the GPU texture (`gw = w/2`). `write_gpu`'s `k` is an int today: add a "GPU size given" path (or a k of 1/2 as a rational).
   Logical `w, h` stay the game's.
3. **New `Tex` flag `pack`:** skip the upscaler for it (no 4x of 2010 art), and **force NEAREST at draw time**. The game re-sets
   LINEAR on 2D map sheets every frame (`DrawMapChips`, GFX-B43 Q4), and `fldchr` / `mon` ICPs have the pixel-art flag clear, so a
   `glTexParameteri` override at load is not enough. `sampler_for(t)` and the sharp-bilinear flag check the `pack` flag instead.
4. **The map-layer paths** (Graphics B: the 1:1 map-layer draw at line ~464 "one canvas unit = k pixels" and the layer composite,
   flags bit 5) assume an integer upscale factor k >= 1. With a pack sheet they must fall back to the normal per-quad draw (I: check
   when coding; the cell clamp itself works at any size).
5. **Monster size override** (the 60 non-2x monsters, e.g. mon9 2010 72x48 vs 1.2.0 132x88, mon95 96x104 vs 176x197, mon160 128x128
   vs 248x256): the static-picture draw is `DrawImageEx(-w/2, -h/2, w, h)` with w, h = the texture's content size `+0x38/+0x3c`
   (BATTLE-POS-B37, V), centred on the monster's position. A hook right after `LoadTextureFromICPFile` returns writes the pack's size
   (2x the 2010 image) to `+0x38/+0x3c` and its power-of-two texture size to `+0x40/+0x44` (V: `LoadTextureFromICPBuffer` stores both
   pairs at `0x37ea48` / `0x37ea4c`; I: that `+0x40/+0x44` is the size the UVs divide by, check when coding). The GPU texture is the
   pack image at half that size. The centre stays, so a larger 2010 monster grows around the same point (formation overlap: check
   the big ones). Multi-part monsters (B37 `btlanm_sp` parts: rects from animation data) are not covered by this: keep their 1.2.0 /
   automatic art until their part rects are mapped.
6. Off = today's path untouched (no tag lookup, no flag).

### Where rects or anchors would need a hook (and why we avoid it)

| asset | 2010 vs 1.2.0 (B104) | engine change |
|---|---|---|
| map chips `mc<id>_<pal>` | same 16x16 chip grid, 16 px vs 32 px | none: the 2010 sheet is the half-size 1.2.0 sheet |
| monsters `mon<id>_<k>` | 55 of 115 exact 2x; 60 near 2x (redrawn or re-cropped) | none for the 55; the size override (item 5) for the rest |
| field characters `fldchr<id>_<pal>` | 16x24 frames; 1.2.0 cells 50x50 (content 250x300 = 5x6; job sheets 500x350 = 10x7) | **none if the import re-lays the frames** into 1.2.0's grid at half size (25x25 cells, each 2010 frame bottom-centred on the 1.2.0 frame's foot row / 2). Without that, every chara draw needs a rect + anchor remap: `MtxAnmData::Draw` / `DrawUVData` (field charas) and `MtxAnmCtrl::Draw` (battle party poses), per sheet and frame: M-L and in both engines. Not recommended |
| frame map (B, checked by eye on labelled keys) | party / main 5x6 (80x144, 21 sheets): same (row, col), except 2010 frame 27 = 1.2.0 cell 26 (2010 frame 26 is empty). NPC 3x3 (17 sheets), 4x3 (11), 5x3 (13): 2010 (r, c) = 1.2.0 cell r*5+c; 1.2.0 uses no other cell there. Job 7x2 (112x48, 17 sheets): the same linear index 0-13 in the 1.2.0 10-column grid. About 7 one-off sheets (72x72, 144x112, 120x40, 96x32, 32x72, 64x24, 32x32): no rule, a per-sheet table | the import's frame table |
| feet (B, `framefeet.csv`) | every 2010 frame stands on its bottom row (y 23); the 1.2.0 cell foot is y 47 (295/511 party, 219/238 job frames) or 49 (most NPC frames) | bottom-align each frame: half-size row 23 (foot 47) or 24 (foot 49, a 2-unit shift at 2x); horizontally on the 1.2.0 frame's own centre column |

Odd sizes (B, measured on every file): at half size an odd edge lands on half a texel. `fldchr`, `mc`, `feimg` and `btlbg` have none.
Monsters: 5 odd (mon95_0 176x197, mon143_0 205x256, mon146_0 277x266, mon152_0 192x243, mon162_0 192x243); only mon95 has 2010 art,
and the size override replaces its size with an even one (192x208); 143/146/152/162 are finale bosses without 2010 art (automatic
half size: round the content up to even). Effects (phase 2): 83 `efcimg` files in sets 2 and 3 are odd (e.g. 2_0 79x42, 3_29 258x35,
3_84 542x373; full list in B105): they need the same even rounding or stay at 1.2.0 art. Not measured yet: multi-part monster part
rects and `efcimg` animation rects.

## 2. The pixel look (mixels)

Today positions are whole virtual units (V): walk steps are 32/N per frame with tile centres at `&~31|16`; motion smoothing writes
rounded integers into the game's x/y and layer scroll (`interp_core_scene_draw`). With half-size art one texel is 2 virtual units,
so any odd position (smoothing, odd walk speeds, screen shake `+0x34`, centring offsets) shifts a sprite half a texel against the map.

| option | what | size | notes |
|---|---|---|---|
| A. Snap to the texel grid | In Pixel mode, round the quad origin of draws with a pack texture to the 2-unit grid of the virtual canvas in gl1 (2D draws only, after the game's matrices; the field-zoom factor included). Optionally the same rounding in `interp_core_scene_draw` (even x / y / scroll) so the camera and the player agree | S-M | Generic (chips, charas, monsters, both engines, no game hooks). With smoothing, motion moves in 2-unit steps at 60/120 Hz: still smooth, 2010-like. 3D view: skipped (perspective) |
| B. Half-resolution field target | Draw the field (up to `DrawMainProcess`'s UI) into a (320 + dx) x 192 target, then scale it 2x nearest into the canvas; UI stays full resolution | L | Exact 2010 grid for everything including effects, the 3D view and sub-unit motion. gl1 already has render targets (supersampling, the layer composite, the final pass), but splitting field and UI needs a draw marker per scene (field, battle, world map) |

Start with A. B only if A still shows mixels in practice.

Interactions:

- **Picture size:** Pixel-perfect (integer screen pixels per virtual unit) keeps every texel the same size. Fit (e.g. 2.8125 at
  1080p) makes texels 5 or 6 pixels wide unless the filter is Sharp (sharp-bilinear) or Post-process is Sharp. Pixel mode should
  recommend (not force) Pixel-perfect or the sharp filter.
- **Widescreen:** dx must be even for option B; for A it changes nothing.
- **Field zoom** (more world through a larger view, FIELD-ZOOM.md): 1.25 / 1.5 make a texel 1.6 / 1.33 screen units, never even. It
  works, but the 2010 look is gone: grey it out in Pixel mode, or let it be with a note.
- **3D view** (map header bool `+0xdc31`, perspective tilt): 2010 had no 3D view. With nearest the half-size tiles shimmer
  toward the horizon. Choices: allow it (honest, a bit shimmery), or a sub-option to keep the flat view (a write of the map flag;
  B28 knows the event).
- **Motion smoothing:** works with A (2-unit steps); its snap rule (jumps > 32) unchanged.
- **Upscale / filters / CRT:** pack textures skip the upscaler; CRT and the final sharp pass apply as now.
- **Text and UI:** full resolution (see 4).

## 3. Loading (we cannot ship 2010 art)

Like the 1.2.0 import (`src/host/import.c`: zip reader, raw deflate via stb, SHA-256 checks, `import_gen`), a second import:

1. The player picks their **Keitai World download**: the `.jar` (code + small images) and the `.sp` (64-byte header + the 800,000-byte
   DoJa scratchpad holding the chapter data). Several chapters = several pairs (B104: Ch1 1.0.0, Ch3/4/5 1.3.0, the Gladiator 1.7.0);
   the import takes a folder and finds them all.
2. **Check:** the jar's SHA-256 against known versions (B has three); the `.sp` by structure (the directory at 16804, counts in
   range, every entry inside the file). Unknown jar: refuse with a short message (no guessing at other ports).
3. **Decode** (C port of B's `fflpack.py` / `ffldir.py`): the directory, the per-file zips (deflate: the reader we have), `.dat`
   packs (be32 offset table), `ic` images (palette + 8x8 tiles at 4/8 bpp + tile map with flips), GIF (Ch1 monsters) and BMP (jar),
   48-byte palette swaps. stb_image is built PNG-only today (`STBI_ONLY_PNG` in `src/runtime/jni.c`): add GIF and BMP there (V).
4. **Convert** into 1.2.0's names and layouts at half size (B105 gives the map: chipset id = `mc<id>`, chpk index = `fldchr<id>`,
   ene index = `mon<id>`, swap index <-> 1.2.0 `_<k>`):
   - chips: the 256x256 sheet as is (= half of 512); 1.2.0-only chip cells come from the automatic half-size 1.2.0 sheet (cell merge);
   - characters: re-laid into the half-size 1.2.0 grid by the frame table and foot rows (section 1), padded to the half-size texture;
   - monsters: as is, padded; the index records the image size for the 60 non-2x ones (the size override);
   - palettes: 2010 swap k (the k-th 48-byte entry after the image; k 0 = its own palette) = 1.2.0 `_<k>` (B: checked visually on
     the toad and mini sheets with 13+ swaps, numerically on monsters 0/1/4/5 and 20 chipsets). Exceptions: `mc0` / `mc1` k 2 were
     re-graded and `mc1` repainted at every k in 1.2.0 (use the automatic version, or the 2010 swap if the owner prefers 2010 colours);
     2010's `40_1` / `41_1` have no 1.2.0 file (unused).
   Output: `<data dir>/pixel2010/<name>.png` (8-bit indexed with tRNS or RGBA) + `index.txt` (format version, source jar hashes,
   chapters, per-asset source: 2010 / merged / auto). The pack never leaves the player's machine; nothing of it in our repos.
5. **Fallback per asset** (Pixel mode on, no pack file for a name): draw an **automatic half-size version** of the 1.2.0 texture,
   made at upload (B102's `edge` reduction ported to C: mode of each 2x2 block, keeping 1-px dark lines; about 100 lines) and cached
   like the upscaler's results. So chapters 2 and 6+ (missing from every dump so far) and 1.2.0-only sheets keep one pixel density,
   even if they look "downscaled" next to real 2010 art. A setting "Missing art: Half-size / Original" if the owner wants a choice.
6. Re-import = rebuild the folder (the same replace-file care as `import.c`); `import_gen` style version line for converter fixes.

Platforms: all in the host (C, SDL3 file dialog as today), so Windows, Linux, Mac and Android (SAF picker + copy, as the 1.2.0 import)
share it. The converter runs once, seconds of work.

## 4. Settings and UI

- *(The plan of 12-15; since v0.7.5 all of this is on the page Settings > Pixel Mode, see "v0.8.0" at the end.)*
- **"Pixel mode: Off / On"** in the Picture page (`settings_ui.c` row list `{"Picture", {R_FILTER, R_SS, R_POST, R_UPSCALE, R_MOTION}}`),
  next to Upscale. Greyed with the help text "Import FF Legends (2010) art first" until `pixel2010/index.txt` exists; the import entry
  sits with the game-files import (F1 / first-run screen) as "Import 2010 art". Settings file key `pixel_mode=off|on`; RecompLauncher
  `recomplauncher.json` gets the same option (group Display) once it exists.
- While on: Upscale shows "Off (pixel mode)" (not applied to pack art); Field zoom noted or greyed (section 2).
- **Leave the UI as is**: the controller look's windows, the host font (Noto Sans, full resolution) and the HUD. A 2010 window frame
  (`img_etc` / `sysimg`) and a bitmap font are possible later, but they touch the whole UI work of #11 / #16 and every language's text
  fit; not part of this.
- Battle backgrounds (`bg`), effects (`btlefc` / `efcimg`), field effects (`feimg`) and the world map's chipset are phase 2 (same
  name-tag path; B to map them), so phase 1 = chips, field characters, monsters.

## 5. Size and risks

| piece | size | engines |
|---|---|---|
| name tag hook + gl1 pack upload (half-size GPU texture, `pack` flag, nearest, upscaler skip, map-layer fallback) | M (3-4 days) | 1.2.0 AOT hook (generator list) + 1.1.3 g32 hook; gl1 shared |
| automatic half-size fallback (C port of `edge`, cache) | S-M | shared |
| monster size override (after-load hook, `+0x38..+0x44`) | S | 1.2.0 + 1.1.3 hooks (1.1.3 field offsets from B) |
| grid snap (option A) | S-M | shared gl1 (+ interp_core) |
| half-resolution field target (option B) | L | shared gl1 + per-scene markers in both engines |
| 2010 import: picker, checks, decoder (dir, zip, packs, `ic`, GIF, BMP, swaps) | M | host only |
| converter: id map, character re-layout, chip-cell merge, palettes | M-L (depends on B105) | host only |
| settings, UI, launcher JSON, docs | S | host |
| tests: per-asset shots both engines, smokes with the option off (must stay 0.00 %) | M | both |

Phase 1 (chips + characters + monsters, option A, import, fallback): **about 2-3 weeks**. Option B adds about a week.

Risks:

1. **Coverage:** no dump has chapters 2 and 6+, about 30 chipsets, about 50 character sheets and 48 monsters exist only in 1.2.0
   (B104). Mixed art (2010 next to auto half-size) is certain; how it looks decides whether the feature is worth it.
2. **Characters:** 2010 Sol is a chibi filling 16x24, 1.2.0's Sol is taller and slimmer. The frame map and foot rows are known (B);
   the shadow (`feimg`) size and the horizontal centre per frame still need a look per sheet, and about 7 one-off sheets need a table.
3. **Maps were re-laid** (0-500 is 12 columns wider in 1.2.0): 1.2.0's maps stay; only the chips change. New props drawn with
   1.2.0-only chip cells fall back to auto half-size inside a 2010 sheet.
4. **Palette swaps:** swap k = `_<k>` (B), but 1.2.0 has more: `_k` files beyond 2010's swaps (image present) number 155 `mon`,
   25 `fldchr`, 37 `mc`; files with no 2010 image at all: 101 `mon`, 73 `fldchr`, 57 `mc`. Those use the automatic version (or the
   2010 base palette, owner pick); the counts are the measure of how mixed the result is.
5. **1.1.3:** the same file names (V for the loaders, DATAFILES), but its sheets are older in places: the name tag keeps it right;
   the hook address needs B's 1.1.3 map. The JIT path (`shims_gl.c`) reaches the same gl1 code.
6. **Legal / distribution:** the import only reads the player's own download; nothing of the 2010 game goes into our package,
   repos or releases (same rule as B102). The jar hashes in our code identify versions, not content.
7. **Snap side effects:** rounding quad origins can open 1-unit gaps between tiles that the game places at odd offsets (tiles are 32
   apart, so even; I: check the far backgrounds and layer animations, and keep the snap per draw, not per vertex).

## Implementation (W41, phase 1, 2026-12-16)

What was built differs from the plan above in one point: following B105, the import writes every image at the **1.2.0 texture size**
with the 2010 pixels at 2x nearest (no half-size GPU textures), so the engine needs no UV or size changes except the monster override.

**Import** (`src/host/pix2010.c`; `ffd --pixel-import FOLDER`, the last first-run page, or Settings > Pixel Mode > Import pixel art; desktop pages: `bluepage.c`):
- Reads the player's Keitai World folder (every `*.sp`; the version from the jar's SHA-256, else the `.jam` AppVer), the 1.2.0 main.obb
  (sizes, colours, maps). Players import their downloads alone (owner 12-16): no search for an extra pack and no question about one. For our own
  tests `--pixel-import FOLDER PACK_ASSETS [STANDINS]` still layers a Jorsal1-format pack and our stand-ins in.
- Android (W, 12-16): the same row opens the system folder picker (`FfdActivity.pixTree*`, no permission needed). What the importer reads
  (`.sp` / `.jar` / `.jam`) is copied to `<data dir>/pix-src`, imported on the same thread and deleted. A dialog at the end names the covered maps
  and Pixel mode goes on, as on the desktop (A or touch closes it).
- Writes `<data dir>/pixel2010/<1.2.0 name>.png` + `manifest.txt` (B106 rules: version rule and chapter order, swap over base palette,
  one-off frame table, mon81 re-pack, fldchr23 stand-in; map sheets: see below).
- Priority per file / chip: our dump (2010 swap) > Jorsal1's pack > derived palette (rule d: nn; hsv for characters) > half-size fallback.
- Manifest lines: `file <name> <source> <chapter> [2010 N] [borrow N] [jorsal1 N] [derived N] [twin N] [filled N <method>] [picture WxH canvas WxH exact|placed|override|repacked]`
  (source: 2010, derived, borrow, jorsal1, auto; a map sheet's is its most common one); `chips mcX_k <hex mask of the chips with 2010 art>`; `map <scenario> <id> <covered> <drawn>`;
  `credit Jorsal1 (Reddit u/Jorsal1) ...` when their pack was used. Checked against B's expected outputs (scratch-b\ffl2010\expected).
- **Fill step** (pluggable, for B's smart fill): `fill_t {name, begin, chip, end}` in pix2010.c; today `half` (B102 edge, 2x). It fills a map
  sheet's 1.2.0-only chips; they are not counted as covered.
- **Fill "tone"** (B117 "method A", owner 12-16; scratch-b\b117\SPEC-FILL-A.md): the gaps of the desert sheets mc39_0, mc50_1, mc50_2 and
  mc72_0 only. `half`, then more contrast, few tones per tile, lone pixels cleaned up, and the colours moved as the sheet's finished tiles
  moved. These DO count as covered (ORCH): 1,545 maps at 95 % or more with the dump only (PT4: 1,119 complete).
- **Which art a map cell draws** (B109 - B127, frozen as PT4: scratch-b\b127\FROZEN-PT4, specs in spec\; `pix2010_decide.h`, made by `wscratch/gendecide.py`, indices only):
  real 2010 (own chip or borrowed) > Jorsal1 digits 1-7 (not in `k_jor_refused`; an animated tile only if all its frames have one) > our
  derived art (nn, recolour `lch`, a look-alike's chip recoloured by `mm`) > the fill step. B scored every cell offline against the 1.2.0
  art (the trust gate), so there is no scoring here (`k_lawn`, last: the grass around objects comes from the lawn tile, a tree tip from the crown; which pixels are grass is computed from the player's own 1.2.0 tiles, no mask is stored); the table replaces the B106 borrow table and the fixed overlay mask. Checked: all
  1,590 maps' coverage and all 14,576 drawn cells against B's reference (colours within 4 levels, nearest-colour ties in nn).
- **INP sheets**: 34 1.2.0 character files (22 ids: 9, 10, 85, 90, 92-94, 99, 100, 102, ...) are `INP` (a plain PNG), not `ICP`. Same loader in
  the game, but the upload is glTexImage2D: both engines take the pack there too.
- **Swap palettes** have 7 to 27 colours, not always 16. `k_blit` (`pix2010_blits.h`, B111) puts fldchr 90 / 93 / 94 / 99, the harp 212, the
  spear 214 and the fairy mon80 together from the 2010 pieces, in 2010's own colours. The harp's notes: the stand-in pack's hand-drawn
  `fldchr212_0.overlay.png`, else 1.2.0's. The stand-in pack holds no 2010 pixels (an old pack's 212 / 214 are ignored). The fan (185) comes from bip.dat group 2,
  entry 83.

**Rule C (owner 12-16, the default):** a map whose drawn cell-layers are at least 95 % covered (2010 + borrow + derived + Jorsal1 digits
1-7) draws its tiles and field characters from the pack (its gaps from the fill step); otherwise the whole map, characters included, draws
the 1.2.0 art. Monsters and battles always use the pack. A character without a 2010 sheet on a 2010 map uses Jorsal1's stand-in when their pack
is installed, else its 1.2.0 sprite, never a half-size one (owner 12-16; manifest `keep fldchrX_k 1.2.0`, `jorsal1-standin`,
`jorsal1-recreation`). Test-only switches: FFD_PIX_RULE=A|B|C, FFD_PIX_THRESH, FFD_PIXPACK_LOG=1.

**Engine** (`src/runtime/pixpack.c`, gl1): the upload is tagged by LoadTextureFromICPFile's file name (1.2.0 entry hook 0x37eb1c + a
guest-stack check; 1.1.3 nested hook 0x7b384); the pack image is uploaded beside the game's own (`gl1_tex_pack_alt`) and `record()` picks per
draw (`pixpack_use`): nearest, never upscaled. The map's rule is set at FieldClass::SceneDraw (1.2.0 enhance hook 0x3b0328, 1.1.3
interp113's SceneDraw observer). Motion smoothing moves in 2-unit steps. Monster size override after the texture load (+0x38 / +0x3c;
1.2.0 pre-hook 0x37eb98). Settings: `pixel_mode=off|on`, Settings > Pixel Mode; field zoom stays 1x while it is on; the host passes the pack
folder as FFD_PIXEL_DIR (set before either engine starts; after an in-game import the 1.1.3 engine sees it at its next start).

**Tested (W, 12-16):** Windows + Linux smokes with pixel mode off identical to before (both engines, smoothing off / on); pixel mode on
screen in 1.2.0 (Linux, Windows) and 1.1.3 (Windows): fields under rules A / B / C (`D:\ffd-win-build\pixtest\rules-*.png`), a battle
with 2010 monsters and party, Fit / Pixel-perfect / Sharp filter (`battle-scaling.png`, `battle-crop.png`).
**Not yet:** Mac and Android (M), the Android import screen (SAF), the character sub-option shot, phase 2 (battle backgrounds, effects, UI).

## v0.7.0 additions (W, 12-18 / 12-19)

- **One import** for the i-mode downloads, custom art and fonts: Settings > Pixel Mode > "Import pixel art..." and the
  desktop first start; `src/host/pixassets.c`. Details, accepted formats and tests: [CUSTOM-ASSETS-PLAN.md](CUSTOM-ASSETS-PLAN.md).
- **Custom art** over the i-mode pack (`custom/art`), per-map **variants** (LoadChipImage hint: 1.2.0 0x3bb5e0 via +0xdab0 + 16 slot,
  1.1.3 hk_loadchip via +0xbdc8 + 16 slot) and **menu styles** (Original 1.2.0 / i-mode thin / i-mode thick, latched when sysimg0_0
  loads: 8 gradient bands in DrawWindow's two FillRects; the thick frame from a 32x32 tile; list rows trimmed 6 units clear of it).
- **Casino / slot game Coins box** (effect 7:45): drawn inside SetScissor on the original 640 x 384 screen (it starts off-screen on
  the device; the wide-view shift showed that part). 1.2.0 0x370fa8 / 0x3710cc, 1.1.3 0x71ec5 / 0x72071.
- **Slot game** (map 9901): no x wrap in the wide map pass; both margins repeat the right edge's plain gold columns (mapedge.h).
- **Map-layer composite** (gl1.cpp, not pixel-mode specific): where filtering across a map cell's edge changes the alpha, the game's
  per-cell sample is used (hard edge, as the tile path); fixed half-dark rows / columns at carpet, counter and slot-machine edges.

## v0.8.0 (W, 12-22)

**Several art sets.** A set is one maker's pictures. One import can bring several.
- On disk: `custom/` is the first set (id `complete`), every further one is `custom.sets/<id>/` with the same folders inside plus `Set.txt`. `custom.sets/mixed/` holds only
  a list, `Mixed.txt`: which set a picture comes from; everything else comes from its default set. No picture is stored twice. Code: `src/host/artsets.c`.
- Lookup (`pixpack_take`): the chosen set (for Mixed the set the list names), then the i-mode conversion, then the game's own picture. Never another set without being asked.
- `groups.txt` per set (`custom_groups`): each picture against the conversion: x never shown (an old copy of it, or a picture of something else, `k_wrong_art`), m the same
  pixels, c only other colours, t a map sheet with some chips of its own, s another shape, b fills a blank. With i-mode colours a picture of group c in the first set gives way
  to the conversion; every other set always shows its own. The first line names the rules (`GROUPS_RULE`); a file made by older rules is made again.
- **A map is one kind throughout.** A map that draws a tile sheet of the chosen set is pixel art, its people too, whatever rule C says about the conversion (`map_of_set`,
  `pixpack_scene`; the two sheets come from the field: 1.2.0 +0xdab0 / +0xdab4 + 16 slot, 1.1.3 +0xbdc8 / +0xbdcc). Rule C decides for the rest.
- **Map sheets show whole**, with both Colours. "The same outline" means nothing for a sheet of full squares, and one chip from here and one from there makes patches. The real
  2010 chips are the same pixels in both, so they keep their colours. Map variants come first.
- With HD Redrawn colours a sheet of group t uses its recoloured copy.
- **Exceptions** (`k_sheet_fix`, by SHA-256, so a corrected sheet shows as drawn; written after the group in `groups.txt`): a few chips from the conversion (`sheet_chips`: the tall
  cactus on mc50_1 / mc50_2, a wall and a pillar on mc23_1; since 12-27 also 65 chips on 22 sheets that were washed out, half missing or another thing than the game's own:
  door tops, winch, cannon, wall pieces) or, in Mixed, from Jorsall1's sheet (olive rock on mc61_3), and "own" = no recoloured copy, because it lost the drawing (mc32_2, mc49_2, mc42_0).
- A set's picture also beats a conversion with guessed colours (manifest source `derived`).
- A picture that can't be read or has the wrong size gives way to the next one in the order.
- Settings > Pixel Mode > **Art pack** (owner 12-24): Mixed, each other pack, Original i-mode; it sets every kind. Saved as `pixel_source_<kind>=set:<id>|imode|original|pixel`.
- **Customize...** opens "How should your game look?" (`lookpage.c`, `settings_look.inc`: All pixel art; Pixel heroes, HD world; All HD). Its "Customize..." opens the list "Customize Pixel Mode"
  (`custpage.c` draws it, `settings_cust.inc` fills it in): a row for each kind the art has pictures of, with HD, Mixed, each pack that has some, Original i-mode, and a picture of the player's own
  game (`lookpic.h`). Both stand on the window of `menukit.h`, in the menu's style, colour and font. B goes back the same way. The row stays with Pixel mode off.
- When the kinds differ, Art pack says "Custom", or "Pixel heroes" while exactly that look is set (`look_now`).
  Neither is a choice there: a step goes to a pack and gives it to every kind.
- **Mixed** is called "Pixel Mix" for players. Its list may name any set as its default (0.9.1: `jorsall1`); what that set lacks comes from the first set, then the conversion, then 1.2.0.
- **The FFLegends pack** (`complete`, with that name) is not offered beside its Mixed, only a source of it; a setting that names it shows Pixel Mix. Alone it is "Pixel art".
- **Remove pixel art...** is the one way in for removing: with one thing to remove its question, else a window with "Remove an art pack" and "Remove the kept download".

**The kept files and the rebuild** (`src/host/packkeep.c`). After an import with i-mode downloads the game keeps the zip (`pack/pack.zip`, size and SHA-256 in `pack.txt`; of a
folder only the download files; nothing over 200 MB). When a later version has a better converter (`PIX2010_CONVERTER`), the i-mode part is made again from it at a start,
on one low-priority thread, while the old pictures stay in use. Two tries at most (`tried.txt`), then the "Pixel art update" page. An import, a download and the rebuild
share one lock.

**Threads.** The import from the pages runs on its own thread (`artflow.c`), the rebuild too. They may not touch the window or its events: `ui_pump` returns at once off the
main thread, and the check of the game files (`import_check_files`) hashes with a buffer of its own, one at a time, without progress or abort. `datadir_imported` reads
config.txt itself instead of the main thread's list.

**Colours = HD Redrawn colours** (`colours_core`, copies in `c120/`). Each i-mode colour gets the colour the 1.2.0 picture shows most often under its pixels, when hue or
chroma differ clearly. On characters and monsters `colours_small` then takes back what was only a matter of place (issue #22: a grey face under a white hood):
- A colour the 1.2.0 picture also has (at least 35 % of its share) stays i-mode when fewer than 65 % of the samples agree on the new one.
- A colour under 3 % of the picture changes only together with a larger one of its family, or when its own samples agree clearly (75 %).
- Monsters stand the same way in both games: 55 % is enough there.
- `k_c22`: four pictures set by hand after a look at every changed one. Map sheets are not touched by any of this.
- A change to these rules changes the copies in `c120/` only. For the conversion it needs a new converter number after a release, so that players get it. For the art sets
  raise `PIX2010_COLOURS`: `c120/made.txt` holds the number ("rule 2"), and older copies are made again in the background (`custom_recolour`, `pk_recolour`; 10 s on a PC).

**More pictures and colours from the downloads:** women's sheets for every job that has them (`k_female`; White Mage, Black Mage and Summoner
have one for everyone), empty palette slots keep their number, and colour sets a chapter
lacks come from another download with byte for byte the same picture.
