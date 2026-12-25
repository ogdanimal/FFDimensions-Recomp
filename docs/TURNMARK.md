# Battle turn marker above the head (BACKLOG #10, v0.1.2)

Owner: "move the turn arrow to above their heads and a little smaller like in the older final fantasies". Groundwork
docs/decomp/TURNMARK-B55.md (B55). Worker M, 12-13.

Setting: Display > **Turn marker**: Side (the original, default) / Above head; settings.ini `turn_marker=side|above`. Both engines.

How: the marker is sysanm block 1 anim 1, drawn only by `GameClass::DrawBtlIconAnime` at the acting member's sprite centre (its part is
offset (-26, +12) and rotated 270, so it points right). The art points down, so around the call: PushMatrix; Translate(x, y - 24 - gap);
Scale(s, s); RotateRad(z, pi/2); Translate(12, 0); the original at (0, 0) without flip; PopMatrix. gap 4, s 0.75 (owner-confirmed 12-13: "75 for over the head"; default stays Side).
- 1.2.0: entry hook `0x3f3a04` (ENHANCE_HOOKS; enhance.c), anim 1 only; `rt_turnmark_set` turns the enhancement hooks on with widescreen off.
- 1.1.3: `g32_hook_call` at the call `0x8183a` (args on the stack: x, y, flip) and `0x8183e` (PopMatrix), in `DrawMenuActCursor`.
- Test overrides (test builds): `FFD_TURNMARK_SCALE`, `FFD_TURNMARK_GAP`.

Checked (Mac, 1920x1080): both engines draw it at the same place; job-battle party (Warrior / White Mage / Black Mage) with R switching
the active member; Side = pixel-identical to before (standard smoke, both engines). The party stands close together, so above the lower
members the marker touches the member above (owner's sheet: turnmarker-compare.png, sent 12-13).

12-23 (M, a find of the owner's): the marker stood 12 units left of the head and 16 too high with Battle windows > Position: Lower, and 15 / 20 with
"Above head" in the touch look. The controller look draws the battlefield higher (`band_up`: 20, Lower 4, touch look 0) through a translate at the same
function (`0x3f3a04` / `0xcf104`), which runs inside the marker's scaled and turned frame: s * up to the right instead of up. The offsets above had been
measured with 20. `ctrlui_battlefield_up` now gives the missing part for the others (TM_UP); with 20 nothing changes (pictures identical).

12-24 (M): the marker stands 2 units in front of the sprite's centre; after a back attack the party is turned round, but the 2 stayed on the same
side: 4 units too far out (11 px at Fit 1080p, 8 px at Pixel-perfect 2x). `ws_tm_dx(flip)` mirrors it, both engines; measured: exact mirror of the normal battle.
