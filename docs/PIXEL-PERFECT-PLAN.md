# Pixel-perfect scaling: design note (worker M, 2026-12-11, for the owner via ORCH; no code yet)

Owner's pick: **show more of the game, no black borders.** The game picture is drawn at a whole-number scale k, and the canvas
(the area of game units the game draws) becomes window / k in both axes. Setting `scaling = fit | pixel` (default fit), both engines,
in the F1 menu next to Widescreen. With `pixel`, the widescreen setting has no effect (the window decides the canvas).

## 0. Owner answers (12-11, relayed by ORCH)
- P1: below k = 2 (any window under 1280 x 768) pixel falls back to fit; the F1 row notes that it needs a larger window.
- P2: no new cap for wide windows.
- P3: decided from shots: build the test-only FFD_CANVAS prototype, shoot at 1080p in both engines (field, small room / inn, big town,
  battle, main menu, shop, world map pane, 3D world map, title, card game) with today's fit at 1080p as the comparison column.
- Order: item 6 (RP5 real touch) first, then the prototype + sheet.

## 1. The scale and canvas rule

k = floor(min(W / 640, H / 384)) (the largest whole scale at which the full original 640 x 384 picture still fits), canvas = (W / k, H / k),
dx = (canvas_w - 640) / 2, dy = (canvas_h - 384) / 2: the same dx / dy that order A (wide) and order B (tall) already use, now both at once
and both larger.

| Window | k | Canvas (game units) | dx | dy | Area vs 640x384 |
|---|---|---|---|---|---|
| 1920x1080 (1080p, RP5) | 2 | 960 x 540 | 160 | 78 | 2.11x |
| 2560x1440 (1440p) | 3 | 853 x 480 | 107 | 48 | 1.67x |
| 3840x2160 (4K) | 5 | 768 x 432 | 64 | 24 | 1.35x |
| 2560x1080 (21:9) | 2 | 1280 x 540 | 320 | 78 | 2.81x |
| 3440x1440 (21:9) | 3 | 1147 x 480 | 253 | 48 | 2.24x |
| 1440x960 (3:2) | 2 | 720 x 480 | 40 | 48 | 1.41x |
| 1280x960 (4:3) | 2 | 640 x 480 | 0 | 48 | 1.25x |
| 1280x800 (16:10) | 2 | 640 x 400 | 0 | 8 | 1.04x |
| 1366x768 | 2 | 683 x 384 | 22 | 0 | 1.07x |
| **1280x720** | **1** | **1280 x 720** | 320 | 168 | **3.75x** |
| **1024x768** | **1** | **1024 x 768** | 192 | 192 | **3.20x** |

The rule never gives a canvas smaller than 640 x 384, so the "512 x 384" case of k = floor(H / 384) cannot happen: 1024x768 is k = 1 because
2 x 640 > 1024.

**Owner question P1: what at k = 1 (any window below 1280 x 768)?** The picture would be at 1x, with 3-4x the original area, tiny
text, and a battle spread over a huge field. Options:
- (a) **recommended:** pixel needs k >= 2; below that the game uses `fit` (as today) and the F1 row says "needs a window of at least
  1280 x 768". Only small desktop windows are affected; phones / RP5 / 1080p+ monitors all get k >= 2.
- (b) k = 1 anyway (shows the most, looks tiny).
- (c) cap the canvas (e.g. at most 2x the original area) and fill the rest with the edge fills. Not "no borders".

**Owner question P2: cap for very wide windows?** At 21:9 / 32:9 the canvas is already very wide today with `fit`; pixel keeps that,
so no new cap is proposed.

## 2. Per screen: what fills the bigger canvas

The edge rules are those of orders A and B: things anchored to an edge move to the new edge (left -dx, right +dx, bottom +dy);
everything else stays at the centre in the original 640 x 384 box. The background fills (menu BG, mirrored battle bg, flat edge colour)
already reach any canvas.

| Screen | Fills the bigger canvas | Stays centred | Map edges / gaps | Touch |
|---|---|---|---|---|
| Field (towns, dungeons, 2D maps) | **more map around the player**: the field view is widened in x (order A) and y (order B rows) at once; tile batches grow to (W/32 + 3) x (H/32 + 3) | the player (camera centring unchanged); event message windows in the box | a map smaller than the canvas: today at 32:9 the area beyond the map edge is the map's own edge/void tiles. **P3:** keep that, or fill beyond the map with black / the map-edge colour? (To check per map with the prototype: small rooms, e.g. inns, are narrower than 960.) | field taps: touch y twin (order B) + x (order A) both apply; card game hit test has both (d81f255) |
| Field HUD (timer, minimap, Gil, Menu pill) | - | - | - | right / top-anchored items go to the canvas corners (+dx, top unchanged) |
| 3D view maps (world map in 3D, airship) | more sky / ground and sides: the perspective follows the view size (+0xc / +0x10), so a bigger view is a wider frustum, not a stretch | the player | the horizon / far plane may show its end at 2.1x area: to check by eye | as field |
| World map pane (menu) | flat edge colour 0x182038 around the box (12-08 / 12-11 rules) | the 384 x 384 map square and the place list | - | moved Back / tabs follow |
| Battle | mirrored / zoom-to-cover background (12-11) to both edges; enemies stay centred, party at the right as today; command band flush with the bottom edge (+dy, order B) and its panes at the edges (owner fix 5 proportions) | the fighters (B37/B38 shift k = dx + 40 still applies) | - | rects moved with dy / dx (d81f255) |
| Menus (main, Job, Item, Status, Config, save, help) | menu BG to the edges; edge items to the edges (dx), bottom pills to the bottom edge (+dy, 12-11) | the menu box content | - | widget table follows (hit rects move with the draws) |
| Shops | as menus | the shop box | - | as menus |
| Dialogs / message windows | dark scrim / background to the edges | the message window | - | YES/NO in the box |
| Title | title bg fill; the PRESS (A) prompt and the icon at their anchors | logo + menu | - | icon tap follows dx |
| Card game | table background extended (order A rule) | the card table | - | card hit test both axes |
| FMV / event stills | letterboxed by nature: the still is drawn at k x its size, the rest flat black (as today) | the still | black | - |

## 3. What changes in code (plan, after the owner's answers)

1. `wsaxis.h`: a third mode next to fit / fixed aspects: canvas = window / k (both axes). dx and dy come from it; every hook already reads
   dx / dy, so most screens follow without new hooks.
2. gl1: projection = canvas in game units, viewport = canvas x k in pixels, centred (the remainder of W - k x canvas_w is < k pixels
   and is split; nearest filtering at integer scale, the upscaler unchanged).
3. Field: the view size already follows dx and dy separately (order A + B rows); check the tile batch cap (0x3330 re-init) at 1280 x 540.
4. Settings: `scaling=fit|pixel`, F1 row (English only, as the other rows), both engines through settings.c.
5. Checks: wsmatrix-style matrices at the window sizes of the table, both engines, touch + ctrl; margins.py (no black edges except
   FMV); RP5 at 1920 x 1080.

## 4. Mockups

None of today's modes widens both axes at once (fit is wide OR tall), so real mockups need step 1 as a test-only env switch
(e.g. `FFD_CANVAS=960x540`). That prototype is about half a day and gives true 1080p shots of field, battle, menu and a small map
(answers P3). I'd build it only after ORCH / the owner say so.

## 5. Prototype shots (12-11): FFD_CANVAS=pixel, 1920x1080, both engines

Test-only switch: `FFD_CANVAS=pixel` (or `pixel@N` = from frame N) in wsaxis.h `ws_pixel_k` / `ws_axes` (canvas = window / k in both axes)
and gl1 (box forced to 640k x 384k; the game's scissors, set in its own fit box, mapped into the k box). No touch mapping, no settings row.
Shots: `bash tools/mac/devtools/ppsheet.sh` -> build/pp/<engine>-<scene>-<fit|pixel>.png and the owner sheets build/pp/sheet-120.png,
sheet-113.png (left fit, right pixel; menus opened by keys, so they show the controller look). Both engines look the same.

What the shots show (for P3 and the build):
- **Field / 3D world map / battle / card game:** work as designed: about 2x the area at a whole 2x, the player centred, the battle band
  flush with the bottom edge and the background to all edges.
- **Small rooms (inn) and short maps (castle town):** the map is smaller than the 960 x 540 canvas: black around it (the game's own
  outside-the-map colour). This is P3: keep black, or fill with the map-edge colour / a dim frame.
- **Menus, shop:** the content box stays 640 x 384 at 2x in the middle of a 960 x 540 canvas (menu background to the edges); only the
  edge items move (command list to the right edge, prompt bar at the bottom). With more room the box looks small: a real build should
  probably keep menus at the fit scale (non-integer) or spread the panes (owner's call, P4).
- **Top edge:** order B moved only bottom items; with dy = 78 the field Menu pill, the battle's top-right pill and the title copyright
  float 78 units below the top edge. A real build needs top anchors too (y <= 8 -> -dy), as the x pass has left anchors.
- **Text:** at 2x instead of 2.81x; readable at 1080p, smaller.
- **Touch:** not mapped in the prototype (the host maps through the fit box); a real build routes padui, ctrlui_hooks, longpress, the
  touch path and gl1 through one box-scale function.

