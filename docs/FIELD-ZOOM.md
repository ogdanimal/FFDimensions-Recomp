# Field zoom-out: design note (W, 2026-12-12)

Owner request (via ORCH 12-12): a setting **Field zoom: Off (default) / 1.25x / 1.5x** that shows more of the map around the player on
the field only, both engines, all platforms. The HUD stays full size. The idea comes from another recomp's "World zoom out"; that code
is PolyForm Noncommercial, so this is our own design and code, and nothing of theirs is copied.

## What changes, and what stays

| zoomed (z) | unchanged |
|---|---|
| field maps: towns, dungeons, rooms, the 2D world map; the 3D world-map view and the airship if the prototype shows they hold up | battles (and their transition), menus, the world-map pane (menu map), title, card game, save screen |
| | field HUD: Menu pill, minimap, timer, Gil window, Disembark / Embark and Map pills, slide pad, controller hint bar |
| | event message and choice windows, name entry |

## How it works (both engines, one rule)

The field already gets "more world" in Widescreen and Pixel through one hook on `FieldClass::DrawMapField`:
- 1.1.3: `hk_mapfield`, enhance113.c:121, at 0xa9ffd.
- 1.2.0: enhance.c case 0x3beb1c, with SceneDraw 0x3b0328.

That hook writes the field's **view size** (`FieldClass +0xc` width, `+0x10` height) as the canvas size. Around the draw it widens the GL
viewport by the same factor (`set_wide` / `gl1_set_wide_y`). The game derives these from +0xc / +0x10 itself:
- the ortho projection, and the 3D aspect / frustum;
- camera centring;
- culling and the visible tile range.

Zoom-out reuses exactly this:
- **View size = z x the current view** (W x z, H x z), written to +0xc / +0x10.
- **Viewport = unchanged** (the real canvas, `set_wide(W / 640)`): the pass covers z times more map units in the same pixels, so the
  field is drawn 1/z smaller around the player.
- **The HUD is not touched.** Everything in the HUD list is drawn outside that pass, in the canvas: the hook-anchored HUD items (timer,
  Gil, minimap, pills) and the message / choice windows. It stays full size by construction, and its touch rects stay where they are
  drawn. Touch is mapped window -> canvas box in the host (`ws_touch_to_fit`) and needs no change.
- **Scene switch:** the zoom exists only while `DrawMapField` runs. A battle, a menu or the title never sees it, and the field gets it
  back on its next frame. So field <-> battle needs nothing new for the canvas. The one part to watch is the encounter transition. It is
  drawn through `DrawMapField` with its third argument (the encounter zoom), so it starts from the zoomed-out field and zooms into a
  full-size battle. Option for the owner: drop z to 1 for the transition frames (a small jump at its start) or keep it (a longer zoom).
- **Gate:** today the hook returns early without a widescreen or Pixel margin. With zoom on it runs anyway (4:3 window, Widescreen Off).

Places that need care:
- **Tile batch cap** (`hk_prim_init`, `FIELD_PRIM_CAP` 0x3330; 1.2.0 re-init enhance.c:628): it covers about (W/32+3) x (H/32+3) tiles.
  At z 1.5 on a 21:9 window that is about 75 x 21 tiles, so the cap is raised by z^2 (checked in the prototype by a log of the batch fill).
- **Far background** (`hk_far`) and the tile range read W / H live, so they follow.
- **Map-sheet layer path** (gl1.cpp ~420-440, 2D view): it assumes whole canvas units per pixel. At z 1.25 / 1.5 one map unit is
  k / z pixels, so the prototype checks for seams. If they show, the layer path is skipped while zoomed (the step 1 path is seam-free).
- **+0xc is not restored after the draw** (today too): the field logic of the next frame (camera clamp at the map edges, MoveScript
  centring) sees the zoomed size. That is what we want: the camera clamps to the larger view. The prototype checks a map edge.
- **Card game** (scenario 7, map 0x15e): its touch maths assumes the view at unit scale (`hk_card_*`), so it keeps z = 1.

## Pixel and Widescreen

- **Widescreen Off:** the zoom works inside the 4:3 box: more map in the same box, HUD unchanged.
- **Pixel (whole-number scale k):** proposal: the zoom applies **on top** (view = canvas x z). With z 1.25 / 1.5 the field is no
  longer at a whole-number scale (k / z pixels per unit): the HUD stays pixel-perfect, the map does not. Alternative: **Pixel alone**
  (the zoom row is disabled while Pixel is on, "Pixel shows more of the map already"). Owner question 1.
- **Fit:** z applies to the fit canvas; the map is drawn at (window scale / z), slightly softer with the bilinear filter, sharp with
  Original. The upscalers (Scale2x .. xBRZ) help here.

## Risks (to be checked in the prototype shots)

- **Cutscenes staged just off-screen:** actors waiting outside the old view (vertically too) become visible early. The prototype shows
  one cutscene. Fallback (owner question 2): zoom back to 1x while an event runs. That reframes the scene when the event starts, so it
  is not the default.
- **Small rooms / inns:** more black around the map (as Pixel already shows). Expected and accepted for Pixel.
- **NPC / object culling at the old view edge:** the game culls by +0xc / +0x10, so it should follow. To check: NPCs walking in at
  the new edge.
- **Scroll clamps at map edges:** follow the view size (see +0xc above). To check: the world map's wrap and a town's edge.
- **3D world map / airship:** a wider frustum from the same fields. Check the horizon, the fog and the ground tile range. If it breaks,
  the 3D view keeps z = 1 (map-header +0xdc31 / `FieldClass +0xaf0`).

## Setting

- `field_zoom = off | 1.25 | 1.5` in settings.ini, both engines, live (the next field frame).
- F1 row "Field zoom" in the **Display** tab, after "Picture size". It is a view-size choice like the two rows above it, and M's new rows
  go elsewhere. I'll send ORCH the settings_ui.c / settings.c lines.
- Android: the same row. On a phone 1.25x may already be a lot. Owner question 3: offer 1.5x on Android too?

## Owner decisions (12-12, after the prototype sheets)

1. Pixel: the zoom applies **on top**.
2. Cutscenes: **keep the zoom**; check a few cutscenes for actors waiting just off-screen and report anything wrong.
3. Android: **both** 1.25x and 1.5x.
4. Encounter transition: **as is** (it zooms in from the zoomed-out field).

Full build: the setting + F1 row in Display after Picture size; tile cap x z^2 (batch fill logged); map-sheet seams at 1.25 / 1.5
(skip the layer path if needed); card game at 1x; 3D world map / airship (1x if it breaks). Gate routes identical with the zoom Off.

## Owner questions (answered above)

1. With Pixel: zoom on top (map no longer pixel-perfect) or Pixel alone (zoom row disabled)?
2. Cutscenes: keep the zoom (more visible), or back to 1x during events?
3. Android: both steps, or 1.25x only?
4. Encounter transition: drop to 1x for it, or keep the zoom?

## Prototype plan

Hook change only (both engines), at 1920x1080 Fit, z = 1.25 / 1.5. Shots:
- a town, a small room / inn, a dungeon;
- the 2D world map, and the 3D world map / airship;
- one cutscene;
- field -> battle -> field.

Each shot is paired with z = 1, plus a HUD crop to show it stays full size. ORCH shows them to the owner before the full build (setting,
F1 row, tile cap, tests).

## Build (W, 12-12)

- Setting `field_zoom = off | 1.25 | 1.5` (settings.ini, env `FFD_FIELD_ZOOM` for tests), F1 row "Field zoom" in Display after Picture
  size; live. `gl1_set_field_zoom` / `gl1_field_zoom` (gl1.cpp, next to the pixel flag) is read by both engines' DrawMapField hook.
  The zoom turns the hooks on with Widescreen Off too (1.2.0 `g_enh_on`; 1.1.3 `ws_reconfigure` as for Pixel: aspect 0).
- View size: `ws_zoom_view` (wsaxis.h) = z x the canvas size, rounded up to an even number of units. An odd width (684 x 1.25 = 855) put
  the map grid half a unit off and showed as seams between tile rows; even widths are seam-free at 1.25 and 1.5.
- Tile batches: `ws_field_prim_cap` = 6 x (w / 32 + 3) x (h / 32 + 3) vertices of the zoomed view (never below the widescreen cap
  0x3330), re-inited live in both hooks while zoomed (1.1.3: FieldClass+0xbea4, 0x44 each, cap +0x30, fill +0x10, `MtxPrimitive::Init`
  0x76f25 with r0-r3 put back; 1.2.0: +0xdbb0, 0x60 each, cap +0x48, fill +0x14). Log: `field zoom Z: tile batch fill N / CAP vertices`
  at each new peak (FULL = tiles dropped). Zoom off = the old path exactly.
- Card game (scenario 7, map 350): 1x.
- Far background (DrawFar: the sky in the 3D view, backdrops on 2D maps) at unit scale about the view's top-left (the game places it at
  -W/2, -H/2), inside the existing DrawFar hooks: zoomed, the airship's sky ended a few units above the 3D ground's fog and a band of clear
  colour (black) showed between them; now the sky rows are pixel-identical to zoom Off (airship 1920x1080, both engines). The 3D world map
  and the airship keep the zoom.
- Screen-coordinate event effects (the opening logo / "Prologue" card, op 0x25 EFFECT with screen-position kinds) are drawn at unit scale:
  the 13 effect slots (FieldClass+0x64, 0x30 each; flags +8: 0x1000 / 0x2000 = end 0 / 1 in screen coordinates, 0x4|0x10 << end = on a
  character) mark a slot whose ends are in screen coordinates and on no character; its two MtxObjCtrl (BTLACT +0x648 / +0x5f8) and its
  MtxEfcCtrl (FieldClass+0x2d8 + 8 x slot / +0x2d4 + 4 x slot) are drawn inside PushMatrix + Scale(zoomed / unzoomed view) + PopMatrix
  (hooks MtxObjCtrl::Draw 1.2.0 0x376a58 / 1.1.3 0x767a8 and MtxEfcCtrl::Draw 0x36cd44 / 0x6f20e; 1.2.0 gen changes for the two new
  hook points). Not in the 3D view. Effects on characters or map tiles shrink with the map. Checked: the 1.1.3 "Prologue" card and the
  1.2.0 opening logo at 1.5x are pixel-identical to zoom Off (without the fix: smaller; TEST switch FFD_NO_SCRFX). No route or fixture has
  a character-anchored field effect, so that case is checked by the slot log only (`FFD_ENH_LOG` / `FFD113_ENH_LOG`: "effect slot N flags").

## RP5 / device test list (for M)

1. Zoom Off: the gate routes are unchanged (route113 hashes, route120 dumps) and F1 shows "Field zoom: Off".
2. F1 > Display > Field zoom 1.25x and 1.5x, live, in a town, a dungeon and on the world map: more map around the player, Menu pill /
   minimap / Gil / timer / slide pad / hint bar full size and tappable where drawn; no seams between tile rows (look at trees and rocks).
3. Walk to a map edge (town edge, world-map coast): the camera stops at the edge as before (black beyond a small map is expected).
4. A random battle from the zoomed field: the encounter transition zooms in from the zoomed field; the battle is full size; back on the
   field the zoom returns.
5. An event with dialogue (message and choice windows full size, actors on screen); a New Game at 1.5x: the opening logo and the
   "Prologue" card at full size; any spell / emote effect on a character in an event shrinks with the map and stays on the character.
6. Airship / 3D world map at 1.5x: horizon and ground look whole.
7. Log: no `tile batch fill ... FULL` line.
8. Android 1.25x and 1.5x both offered.
