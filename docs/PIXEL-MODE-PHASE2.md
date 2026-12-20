# Pixel mode, phase 2 (W, from 2026-12-18)

Owner rule: in Pixel mode everything that has an i-mode version uses it. Pixel mode off looks exactly as today.
Research: worker B, origin/decomp `docs/decomp/B-PHASE2-BG-UI.md` (formats, coverage, B128 mockups).
Words for players: "Final Fantasy Legends Pixel Assets (i-mode)".

## Step 1: battle backgrounds

### Source

- The game's own data (1.2.0 and 1.1.3, the same files): `bg.dat` (pictures and palettes) and `bganm.dat` (how the pieces make a picture).
- No i-mode files are needed. 45 of the 47 pictures 1.2.0 has; `10_1` and `11_2` have no i-mode colours (step 2: recolour palette 0).
- Nothing goes into git or the packages: the pictures are made on the player's machine from the player's game files.

### Placement: one rule for every background

- B128 measured that 1.2.0's enemy places are the i-mode ones at 2x: x = 2 x i-mode + 12, y = 2 x i-mode - 72.
- So the picture is drawn with the same mapping. Every background then stands where the i-mode game had it, relative to the monsters
  and the party.
- This replaces the per-background crop of the B128 mockups (judged by eye). With it the meadow's tree line ran through the top party
  member's feet; with the mapping the feet stand on the grass.
- Exceptions only after looking at every background in a battle (contact sheet).

### Filling any window shape

- Exactly 2x, nearest: one i-mode pixel = 2 x 2 units, also with Pixel-perfect and with the intro zoom (the zoom scales the whole picture).
- Sideways: rooms repeat, landscapes mirror, the void is one colour (B's table).
- Above (only windows taller than 4:3): the top row repeats.
- Below: the picture's last 40 rows (its darker bottom edge) sit at the canvas bottom; between the picture and that edge, plain floor
  (the most common 16 x 16 cell of the rows above, B's rule). The joint is on a cell boundary, so no tile is cut there.

### How it is built

- Picture file: `btlbg<N>_<k>.png`, 1024 x 512, 1x art, in the pixel folder; it replaces the game's texture of that name at load
  (the existing Pixel mode swap). Layout in `src/runtime/wsaxis.h` (`PIXBG_*`).
- Draw: the DrawBtlBg hooks (1.2.0 `enhance.c` 0x386d64, 1.1.3 `enhance113.c` `hk_btlbg`) draw 2 or 3 quads from `pixbg_quads`
  when the texture's pack version is in use (`gl1_tex_pack_active`). Otherwise nothing changes.
- The pictures are made by the host from the game data, when the i-mode art is imported, and once for players who imported before.
  The prototype is Python (`scratch-w/p2/genbg.py`, on B's decoder); the C version goes into `src/host/pix2010.c` after the owner's look check.

### Battle windows lower (owner)

- In Pixel mode the battle window block moves down a little (there is room below it).
- The same route as the taller-window push (order B), so the lists, the hand, taps and the pad zones follow.

## Later steps (not started)

2. Icons, damage digits, status signs from the player's i-mode `.jar`.
3. Window frame, colours and hand.
4. Bug: party portraits in the main menu look smoothed in Pixel mode.
5. Menu layouts the i-mode way: mockups first.
