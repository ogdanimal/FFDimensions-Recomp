# Pixel assets import (i-mode downloads, custom art, fonts): as built, v0.8.0

W, 12-18 design note; updated 12-19 to what shipped in v0.7.0 and 12-22 to v0.8.0. Code: `src/host/artflow.c` (the pages, one flow for every place), `src/host/pixassets.c` (the one import),
`src/host/custom_assets.c` (art + fonts), `src/host/pix2010.c` (i-mode conversion), `src/host/pixpack.c` (lookup in game).

## What the player sees

- Settings > Pixel Mode > "Import pixel art..." (in a build without a download address the row still reads "Import Final Fantasy Legends Pixel Assets
  (i-mode)..."). The same pages come up at the first start and as "Pixel art update".
- With an address: "Download the pixel art" (see NOTES.md, "The pixel art download"), or "Import pixel art".
- It takes, from one pick, any or all of:
  - the Final Fantasy Legends (i-mode) downloads (`.sp` / `.jar` / `.jam`, the `Chapter_*` folders);
  - art: an art folder with `Inventory.csv`, or PNGs named like the game's textures;
  - fonts: `.ttf` / `.otf`.
- The pick:
  - Windows / Linux: a `.zip`, or any file inside the folder (a file deep inside a chapter walks up to the downloads folder);
  - Mac: a folder or a `.zip` (native picker, `mac_pick.m`);
  - Android: Folder or Zip (system picker); FfdActivity copies the wanted files (the i-mode files and PNG / CSV / TTF / OTF) into
    the data folder first.
- One progress bar, one summary page: i-mode maps covered, pictures per kind, map variants, menu styles, the font, and the skipped
  names (kept originals, held, unknown names, wrong sizes, damaged, "Listed but not in the folder").
- After success: Pixel mode on (i-mode part), Custom assets on (art part), Font: Custom (a font was found).
- Rows of their own: Art pack, Customize..., Font, Menu style, "Remove pixel art..." (an art pack or the kept download, Yes / No). There is no "Custom assets" switch any more.
- First start (desktop): the "Your game is ready" page offers the same import (button "Add Final Fantasy Legends Pixel Assets
  (i-mode)"), same pick, progress and summary, then "Start game".
- First start (Android, 12-22): the same page over the title right after the game's files were imported, once per data folder
  (`.pixel-offered`), not when pixel art is there already. Then Folder / Zip, the picker, a progress page and the summary page
  (`settings_ui.c`, the Android pages; the "Pixel art update" page uses them too). Test: `ENV FFD_FIRST_IMPORT=1` in args.txt.
- Nothing found: "No pixel assets were found there: ..." and nothing changes. Cancel at the picker: back, nothing changes.

## What the import accepts (art)

**1. An art folder (like the owner's handoff sets)**
- Recognised by `Inventory.csv`. Each row's `texture` path is used; `Masters/` is never read.
- Skipped, the game's own art kept: `Keep-originals.csv` names; rows with selection `Hold`; anything under `Review/`.
- `texture_sha256` checked when present: a mismatch counts as damaged.
- A listed file that is not in the folder counts as missing ("Listed but not in the folder"), not damaged (12-19): partial sets import
  what is there.
- `Variants/*/Map-assignments.csv`: per-map variants (`custom/variants/<scenario>_<map>_<slot>_<sheet>.png`).
- `Menu-styles/<thin|thick>/`: the i-mode menu styles (`custom/styles/`).

**2. Any other folder or zip of PNGs**
- Every PNG named like a game texture, in any subfolder. Sizes: the texture's own, half of it (drawn at 2x nearest), or the picture's
  own size inside a power-of-two texture. Plain-PNG OBB sheets with no ICP header are handled.

**3. Fonts**: `.ttf` / `.otf` anywhere in the pick; one used at a time (named in the summary). A damaged font can't stop the game: the file and every
letter are checked before use, and a font that ended the game at its first text is left out at the next start (`custom/font-try.txt`).

**4. Several art sets in one zip** (v0.8.0): `Pixel-art/Set.txt` names the first one; every further set is a zip of its own in `Sets/`, and `Sets/Mixed.txt` is the list for
the mix. Also possible: importing such an inner zip alone. The same id again replaces that set only.
- `Set.txt`: `id=` (small letters, digits, hyphen), `name=` (keep it to 18 characters), `maker=`, `version=`, `order=`; `hidden=1` = only for the mix.
- `Mixed.txt`: `id=mixed`, `name=Mixed`, `default=<id>`, then `<picture>=<id>` lines.

## Where it is stored

- `<data>/pixel2010/` (i-mode pack), `<data>/custom/` (`art/`, `fonts/`, `variants/`, `styles/`, `import.txt` with every count and
  name). Further sets: `<data>/custom.sets/<id>/`,
  the same folders. The kept zip: `<data>/pack/`. A new import replaces only the sets it brings. A `.zip` is unpacked once into `<data>/custom.pixel-unzip` and removed after.

## How the game uses it

- Lookup: the chosen art set → i-mode pack → the game's own picture; only with Pixel mode on (PIXEL-MODE-ENGINE.md, "v0.8.0").
- Font: glyph by glyph, custom first, then Noto; the game's metrics kept; pixel fonts at whole multiples of their design size.
- Menu style (Settings > Pixel Mode: HD Redrawn / i-mode thin / i-mode thick; needs the import; changes live).

## Tests (12-19, desktop)

- The owner's zip in one go: i-mode 1,545 of 1,590 maps, 1,745 pictures, Lantern 226, variants 2, styles 2, kept 12.
- i-mode only, art only, neither, cancel at the picker, re-import, F1 in a running game (FFD_TEST_F1_PIXIMP), scripted first start.
- Partial sets: Inventory + 100 pictures (100 added, 1,645 listed but missing, 0 damaged); 5 loose PNGs; one i-mode chapter (942 maps).
- CLI: `ffd --pixel-assets-import PATH` (the summary on stdout), `ffd --custom-import PATH`.
- Android: run on a device since v0.7.0.
- 12-22: the pack of v0.8.0 on Windows and Linux gives the same files; `tools/smoke/pack-import.sh`.
