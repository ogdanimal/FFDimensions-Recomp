# On-screen (touch) controls (Android, v0.1.2)

Written by [@epic-ship-it](https://github.com/epic-ship-it) for
[Goemon64Recomp-Android](https://github.com/ogdanimal/Goemon64Recomp-Android) in
[#25](https://github.com/ogdanimal/Goemon64Recomp-Android/pull/25) (commit 4292944), and ported here from Hybrid Heaven:
Recompiled (`android/app/src/main/java/com/hybridheaven/recomp/touch/`, the most recent version). Reused with the author's
approval (owner, 12-13); GPL-3.0, listed in THIRD-PARTY.txt. The design notes of the original (`docs/touch-controls.md` there)
apply; this file covers what is different in FFD.

## Pieces

| Piece | What |
|---|---|
| `android/.../recomp/touch/` | The overlay (Java): `TouchOverlayView` draws and hit-tests, `TouchPad` turns pointers into a pad state, `TouchLayout` places the controls (normalised, saved in SharedPreferences `touch_controls`), `TouchOverlayController` attaches it and polls the settings, `NativeTouch` is the JNI seam. |
| `FfdActivity` | Attaches the overlay over SDL's surface in `onCreate`; `onResume` / `onPause`, focus loss releases every button; `dispatchKeyEvent` / `dispatchGenericMotionEvent` tell it a gamepad was used (Auto mode). |
| `src/host/touch_android.c` (libmain) | The JNI: each change of the pad state becomes **SDL gamepad events** (`SDL_PushEvent`, thread-safe) with their own joystick id. Mode, size and "F1 open" come from the engine that is running. |
| `src/v113/main_win.c` `ffd113_touch_info` | The same answers from libffd113 while 1.1.3 plays; `launcher.c` hands it to touch_android.c (`touch_set_info`) around `ffd113_main`. |
| Settings (`settings.ini`) | `touch_controls=off|auto|on` (default auto), `touch_size=70|85|100|115|130|150` (default 100), `touch_movement=stick|dpad` (default stick, v0.3.0), `touch_battle=auto|all` (default auto), `touch_menus=auto|all` (default auto, 0.9.2); F1 > Controls rows "Touch controls" / "Touch controls size" / "Touch movement" / "Buttons in battle" (Android only). |

## What is different from the N64 version

- **Controls.** The stick (left stick axes), Run and FF beside L and R (owner 12-13: the left / right trigger axes at full while
  held, so the remap applies; FF is drawn lit while fast-forward is on, polled like the mode: `nativeIsFastForward`, which also covers
  Settings > Controls > Fast-forward mode = Toggle), an A / B / X / Y diamond (Xbox positions: Y top, B right, A bottom, X left; Y is the
  diamond's anchor, the other three follow it), L, R (the world map), Start, and the menu handle (Back = F1). The N64 C cluster
  and Z are gone. The drawn buttons mean what they say: their events carry their own joystick id (`TOUCH_PAD_ID`, remap.h
  `REMAP_TOUCH_PAD_ID`) and go through the default button table, not the gamepad remap (Fable N14, 12-13: a Nintendo-style remap
  of a real pad made the drawn A act as B). Run and FF are trigger axes: the same default table (left = run, right = fast-forward).
- **Events, not a merged state.** The N64 recomps merge a virtual pad into their input poll. FFD's two window hosts read SDL
  gamepad *events*, so the overlay sends events: both engines take them like a real pad, with nothing added to their loops, and a
  tap shorter than a frame is still a press (down and up are both queued). Hiding or pausing sends the up events.
- **The game is a touch game.** The original overlay owns every gesture while it is shown. Here a gesture that *starts* away from
  every control goes to the game (`TouchOverlayView.handlePlayTouch`), so menus, battle commands and the map stay touchable.
  The cost: a finger resting on the picture keeps that gesture's later fingers away from the pad. The other way round works
  (Fable S6, 12-13): while a finger holds a control (FF in Hold, the stick), a later finger that lands on no control is the game's;
  the overlay replays it to SDL's surface as a one-pointer stream of its own (one such finger at a time).
- **Settings.** Mode and size are game settings (F1 > Controls), polled by the overlay every 120 ms as the original polls its
  mode. The overlay's own sheet (hold the menu handle) keeps opacity, vibration and Edit layout. The stick response is fixed at
  the original's default (FFD's stick dead zone setting still applies).
- **F1.** While F1 is open the pad hides and lets every touch through (F1 is touch-driven); the handle opens F1 by sending Back.

- **Touch-look battles (v0.1.5, BACKLOG #14; owner 12-24 "Buttons in battle").** In a battle in the touch look the game's own right-hand
  column (commands, then the target list) sits where A/B/X/Y are at 16:9, and its Back / name button where FF and R are: "Back" could
  hardly be tapped. `touch_battle=auto`: the overlay leaves out (not drawn, not hit; a held one is released) A/B/X/Y, Sprint, START and R
  there, and the stick while an item, magic / ability or equipment list is open under it. FF goes from its normal place to START's
  (`TouchLayout.battleFf`; a held FF moves when it is let go). The stick, L, FF and the menu button stay.
  - In Controller look Auto the stick and L switch to the controller look, where every button comes back; FF does not switch. With such
    a list open only L is left for that, and it closes the list.
  - What the left out ones do in a touch-look battle: START = Back in a list, R and Sprint nothing. By tap: Back, the arrow at the lower
    right (Auto, Pause, Escape), the member's name (next character), the arrows and the bar beside a list.
  - **The game's own buttons win**: a finger that lands on Back / the name or on the target list's small buttons goes to the game, also when a
    control lies there (an own layout, or the stick at 150 %). `padui_game_button_at` has their real places (`TOUCH_INFO_GAMEBTN`).
    The same on the name entry page in the touch look: "Reset to default", "Accept" and the name line, where the stick and Y lie; with its
    text box open the letters and buttons of the box (`textbox_key_at`).
  - **A button that does nothing on the page lets the tap through** (`padui_idle_button`): X in the main menu and its member list in the
    controller look, where it lies on "Equipment" and "Status".
  - An own layout stays as it is. An FF that is still at its normal place (moving any control stores all places) counts as not moved.
  - Wider than 16:9 the controls are beside the picture: the same ones are left out, FF stays.
  - `touch_battle=all`: every battle has the controller look, also with Controller look Off (`ctrlui_battle_all`, from the first to the last
    tick of the battle scene), so every button stays and none lies on a command. Turned off inside a battle it lasts until the battle ends.
  - Native: `padui_touch_battle()` 0 nothing, 1 the title (only A/B/X/Y), 2 a battle, 3 a battle with a list open, via TOUCH_INFO_FACEHIDE /
    `NativeTouch.battle()`, polled with the menu flag. The layout editor always shows every control. `FFD_TEST_TOUCH_ROWS=1` shows the
    Android rows in a desktop build and lets `touch_battle=all` work there.

- **Menus (0.9.2, owner 12-25 "Buttons in menus").** On a menu page A / B / X / Y lay on the menu's words (4:3 and 16:9: Y on
  "Magic / Skills", X on "Equipment" and "Status", on the Item page on the list). `touch_menus=auto|all` (default auto), F1 > Controls >
  "Buttons in menus", under "Buttons in battle".
  - **Controller look:** the four stand as a row X Y A B in the strip under the page, at the right (the page draws in virtual y 0..336;
    336..384 is the touch look's button row, empty in this look). A and B always have the two right places. Auto: X and Y only when the
    page's prompt line names them (`padui_prompts` + `padui_prompt_item_rule`, the one source: main menu A B, Item page X A B; between two
    pages the last line's buttons are held for 12 ticks so nothing flashes; a page without a line gets the four). All: the four on every page.
    The strip is as high as a button at 4:3; at 16:9 it is lower, so the row is smaller there (about 83 %, `TouchLayout.menuRow`); under
    60 % the row is not used. No press area reaches above the page's bottom edge (`Geometry.minY`). A button that moves or goes while a
    finger is on it is let go (`TouchPad.resolve`). The prompt line ends left of the row (`nativeSetMenuRowLeft` -> SDL global property
    `ffd.touch_row_left` -> `ctrlui_host_row`, both engines; `promptbar_draw`), and a line too long for the room is drawn smaller, down to 70 %.
  - **Touch look:** Auto leaves the four out while a menu page is up, as in a touch-look battle: its strip holds the game's own buttons across
    the whole width (Use, Discard, Organize, Back), and every row is tapped. All: the diamond stays where it is, as before 0.9.2.
  - Not on the name entry page (as before: the game's own buttons win there) and not while F1 is open (the pad hides). A diamond the player
    moved in the layout editor stays as it is. With a real gamepad in use (Touch controls Auto) there is no pad and the line is at its place.
  - Native: `padui_menu_row()` (set each tick by `menu_row_step`): low 15 bits = the page's bottom edge in 1/16383 of the surface's height
    + 1 (a row), bits 16..19 = A, B, X, Y, `PADUI_ROW_HIDE` = left out; TOUCH_INFO_MENUROW / `NativeTouch.menuRow()`, polled with the menu
    flag. Log: "padui: buttons in menus: ...". TEST `FFD_TEST_TOUCH_ROW=0.63` moves the prompt line in a desktop build.

- **The Map button (0.9.4, owner 12-28).** One "Map" in the touch look, in towns, dungeons and on the world map (`src/host/mapbtn.c`): it opens the map page, or on
  the world map the game's own map. The game's own button in the middle of the world map is never drawn in the touch look (`ctrlui_own_map`); ours taps it
  (`padui_tap_game_map`). The controller look has no Map button.
  - With the pad up it is one of the pad's buttons (`TouchControl.MAP`), with their look, size, opacity, vibration and pressed state. It is there while the game has a map
    to show, sends no pad button, and calls the game instead.
  - Its usual place is right under R, as large as R (`TouchLayout.mapPlace`). The diamond makes room for it where it can (`fitted`); at a large size it gets smaller, down to
    60 %. Where something else stands under R (screens wider than 16:9: FF), it takes the nearest free place, never the middle of the screen.
  - Without the pad the game draws it: blue, the size and look of the game's Menu button, right under that one. The mini map keeps clear of it (`mapbtn_cover`).
  - The layout editor moves and sizes it. It is kept as `MAP=x,y,size,1,moved`; an older version skips that entry. Moved, it stays there with the pad up or not, and
    Reset brings it back. Moving a button of the pad does not pin it, nor the other way round.
  - Overlay -> game: SDL global properties `ffd.map_set_0..5` and `ffd.map_tap`; game -> overlay: `ffd.map_here`. TEST on a desktop:
    `FFD_TEST_MAP_BUTTON="moved x y size editor pad"` (pad over 1: it comes up at that frame).
  - The first touch after a controller was used brings the pad up, and it is the game's, not the pad's. When it is on the game's own Map button, that button still
    takes it: it stays there unseen until the finger is up, and for 0.4 s in case the press comes after the pad (0.9.7.5; before, that first tap did nothing or
    talked to whoever stood in front).
- **The editor's bar** is at the bottom (0.9.4): at the top it lay on Sprint, the menu handle, START and FF. Its arrow takes it to the other side, and it is gone while
  something is dragged.

- **D-pad (v0.3.0, issue #7, asbel12).** F1 > Controls > Touch movement = D-pad draws a d-pad in the stick's place (same position,
  edit layout and size): a cross in the buttons' style (dark body, light outline, an arrow per arm, the held arms lit). It sends
  real SDL d-pad buttons (`SDL_GAMEPAD_BUTTON_DPAD_*` = 11..14, `TouchControl.Sdl.BUTTON_DPAD_*`, static-asserted in
  touch_android.c) on `TOUCH_PAD_ID`, no axes, so menus and battles get d-pad presses with no analog drift. Eight ways: past a
  dead centre (0.28 of the radius) a direction counts when the thumb's offset along it is over sin(22.5 deg) of its distance, so
  sliding between two arms presses both (a diagonal); the thumb may run past the rim. `TouchPad.setDpad` (a finger on it is dropped
  on a switch), polled with the size (`TOUCH_INFO_DPAD` / `nativeIsDpad`; 1.1.3: `ffd113_touch_info(5)`). Default Stick: nothing
  changes for existing players.

- **Large sizes (12-22).** `TouchLayout.fitted()` moves and, only where that is not enough, shrinks the default places so that no two controls
  overlap at any size and shape of screen; 100 % and every size that already fits stay as they are (16:9 at 150 %: the shoulder row about
  138 %, the face buttons about 139 %). A layout the player edited is taken as it is.
- **The field's own Menu and Save buttons (12-22).** They lie under FF / R in the touch look. They are not drawn while the pad is shown (its
  START opens the same menu): `nativeSetActive` -> SDL global property `ffd.touch_pad` -> `ctrlui_host_pad` (both engines).

- **Auto.** As in the original: hidden at start when a gamepad is attached (built-in pads count), shown at the first touch, hidden
  again when the pad is used; FFD adds a device listener, so a pad connected later hides it too. The touch that brings the pad back
  is the game's (Fable N15, 12-13): the player aimed at the picture, so that gesture goes to the game and the pad only shows.

## Checked: S6 / N14 / N15 (RP5, cov app, 12-13 night)

- N14: `pad_a=east`, `pad_b=south` in settings.ini, the overlay's B in the main menu: `gamepad: button 1` -> padui B, the menu closed.
- S6: in battle, finger 1 on FF (fast-forward on, FF lit), finger 2 on "White Magic" (raw two-finger events on the touch panel):
  the game got the tap (`touch(0, 0, 1650, 867)`) and opened White Magic; FF went off on release.
- N15: Auto, the pad hidden by the built-in pad; a tap where the overlay's A would be reached the game (it hit the menu row there)
  and the pad showed. Always (the pad never hides) is unchanged: a press on a control after using the built-in pad still presses it.

## Checked (RP5, cov app, 12-13)

Triggers + Toggle (12-13 pm): Auto hidden at start on the RP5 (built-in pad), a touch shows it; Run = left trigger down / up;
Toggle: FF tap = fast-forward on and FF lit, tap again = off; 1.1.3: hidden at start, FF held = fast-forward on, lit, off at release.
Mac: Toggle with Tab / right trigger / F1 off, both engines; Hold unchanged.


1.2.0: Auto hides it when the built-in pad is in use and brings it back at a touch; A / B / the stick work in the main menu and the
item list; the handle opens F1 and the pad hides; F1 > Controls rows change Always / size 130 % live; a tap away from the controls
reaches the game; a real pad press in Always leaves it shown. 1.1.3: the pad shows, the handle opens 1.1.3's F1 and the pad hides.

## Checked: d-pad (RP5, cov app, 12-15)

Real touches on the panel (tools/mac/devtools/rp5touch.py). 1.2.0: Touch movement = D-pad shows the d-pad in the stick's place; held
right walks right, a finger slid to up-right walks diagonally (padui `up+right on field`); main menu: one press = one row; battle: one
press moves the command hand one row; F1 > Controls > Touch movement switched live both ways (Stick -> D-pad -> walk left -> Stick);
150 % scales it; Stick (default) unchanged. 1.1.3 (androidroute): the d-pad shows and walks on the world map.
