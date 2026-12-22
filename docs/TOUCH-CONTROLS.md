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
| Settings (`settings.ini`) | `touch_controls=off|auto|on` (default auto), `touch_size=70|85|100|115|130|150` (default 100), `touch_movement=stick|dpad` (default stick, v0.3.0); F1 > Controls rows "Touch controls" / "Touch controls size" / "Touch movement" (Android only). |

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

- **Touch-look battles (v0.1.5, BACKLOG #14).** In a battle in the touch look the game's own right-hand column (commands, then the
  target list) sits where A/B/X/Y are at 16:9, so the overlay hides A/B/X/Y there (not drawn, not hit; a held one is released). The
  stick, shoulders, menu, FF and Back stay, so a stick / shoulder press still flips auto to the controller look, where they come back.
  Native flag: padui_touch_battle() (scene 4 and not ctrlui_active, set each tick on the game thread) via TOUCH_INFO_FACEHIDE /
  NativeTouch.isFaceHidden(), polled with the menu flag. The layout editor always shows them.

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
