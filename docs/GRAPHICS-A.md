# Graphics A: pixel-art upscaling (proposal, worker M, 2026-12-08 night)

Owner pick from the UI rework page: "pixel-art upscaler per texture; a setting to choose the filter or keep the original pixels". This is the
proposal; the owner picks the option(s) before any code. Sheet: build/controller-ui/owner/rework/gfxA-upscaler.png (sent as a file).

## What the game draws today
- Every game texture reaches the GPU through one place: `upload(Tex&, w, h, base_fmt, rgba)` in src/gfx/gl1.cpp (glTexImage2D and the
  PALETTE8 compressed path both end there). Level 0 only, no glTexSubImage2D: textures are static after upload.
- Sampling: settings `filter` = original (the game's own GL filters, mostly linear: soft), sharp (sharp-bilinear shader: crisp pixels at any
  scale), nearest; `supersample` 2; `post` crt / sharp. Fonts are drawn at output resolution already (sharp at 4K).
- The game uses normalized texture coordinates, so a texture uploaded k times larger is sampled the same way (no UV changes).

## Options (mockups at 4x on the sheet)
1. **Original** (today's default): the game's linear filtering. Soft.
2. **Sharp / Nearest** (exist): square pixels, no change needed.
3. **Scale2x / Scale3x (EPX family)**: rounds diagonal edges, keeps the exact palette, no blur. Simple, public algorithm (own implementation).
   Mockup = Scale2x applied twice (4x).
4. **xBR / ScaleFX family** (Hyllian xBR, ScaleFX): smoother curves than Scale2x, still crisp; the popular "HD pixel art" look. MIT-licensed
   shader sources exist; a CPU port at upload or a native-resolution shader pass. Mockup to follow with the prototype if picked.
   (xBRZ is GPLv3: only usable if the project's licence allows; needs the owner's call.)
Each upscaler combines with the existing filters (an upscaled texture sampled with sharp-bilinear stays crisp; with "original" it is softer).

## Proposed implementation (for 3 or 4)
- Setting `upscale = off | scale2x | scale3x | xbr4x` (names final after the pick), F1 menu row, applies on the next texture upload (a
  restart or scene change re-uploads; or re-upload the cache at once).
- In `upload()`: run the upscaler on the CPU for eligible textures, upload k times the size; keep a cache keyed by the source pixels' hash
  so re-uploads are free. Exclusions: render targets / framebuffer copies, host overlays, the font atlas, and large painted images (battle
  backgrounds, title art: not pixel art, they would only get blotchy) - by size and content checks, tuned on the real texture list.
- Tile sheets (field maps): an upscaler blends across neighbouring tiles in the sheet, so tile edges would not match (worse seams). Run it
  per tile cell (the map's tile size) with edge clamping, or exclude tile sheets in the first version. This ties in with Graphics B (field
  tile seams at 4K), which also changes how the map layer is drawn.
- Memory: 2x = 4 times the texels, 4x = 16 times; the game's textures are small (sprite sheets ~256-1024 px), so even 4x stays well inside
  desktop and RP5 limits, but the cache size must be measured on the RP5.
- Size: Scale2x / Scale3x at upload **M**; xBR / ScaleFX **M-L** (port + tuning); tile-aware handling adds **S-M**. No decomp questions
  (the upload path is ours). Off = pixel-identical to today (checked by the usual off-identity run).

## Questions for the owner
1. Which look: 3 (Scale2x / 3x), 4 (xBR / ScaleFX), or both as choices?
2. Default off (keep the original look) or on?
3. Sprites only first (battle monsters, characters, UI icons), maps later with B?
