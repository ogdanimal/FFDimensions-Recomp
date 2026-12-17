# FFDimensions-Recomp

<a href="https://recomplauncher.com/game/ffdimensions-recomp"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

A native port of **Final Fantasy Dimensions** (the Android release) for **Windows, Linux, macOS and Android**. One app plays both
Android versions of the game:

- **1.2.0** (the current version): its 64-bit ARM code is translated ahead of time into native code.
- **1.1.3** (the older 32-bit version): now runs as a 64-bit program, through a built-in recompiler (dynarmic).

**Both versions share one save and every feature below.**

## You need your own copy of the game

No game files are included. **[Buy Final Fantasy Dimensions on Google Play](https://play.google.com/store/apps/details?id=com.square_enix.android_googleplay.ffl_gp)**:

- **About $12** (US $11.99 at the time of writing; prices vary by country)
- It's a great game, worth far more than its price; this project only enhances the experience
- Buying it supports the people who made it, and tells Square Enix that players want more retro pixel-art Final Fantasy like FFD
- On first start, the app checks your files and imports them

This is an unofficial fan project. It is not affiliated with or endorsed by Square Enix or Matrix Software. Final Fantasy Dimensions,
its code, art, text and music belong to Square Enix; names and trademarks belong to their owners.

## Download

Get the package for your platform from the [Releases](../../releases) page. Each package has a README.txt with the steps for that
platform: which game files it needs, where your data and saves live, and the controls.

| Platform | Needs |
|---|---|
| Windows x64 | Windows 10 version 1903 or later, or Windows 11; Direct3D 12 |
| Linux x86_64 | glibc 2.34 or newer (Ubuntu 22.04, Debian 12 or newer) |
| macOS (Apple silicon) | macOS 13 or newer |
| Android (arm64) | Android 10 or newer; Vulkan 1.1 |

## Installing

1. **Download** the package for your platform (above).
2. **Get your game files** from your own copy of the game (below).
3. **Start the app and import them.** The app checks every file against the known release hashes in [config/](config) before using it.

### Which files

Google Play doesn't install the game as one APK: it splits it into several files, and the app needs all of them. **A single APK
won't work.**

| Version | Files |
|---|---|
| **1.2.0** (the current Google Play version) | `base.apk`, `split_config.arm64_v8a.apk` and `split_asset_pack.apk` |
| **1.1.3** (older, optional) | the game APK and its `.obb` data file |

You can bring one version or both. 1.1.3 is no longer on Google Play, so it always comes from your own files.

### Getting the files

**Playing 1.2.0 on the same Android device as the Google Play game?** Nothing to copy. On the first start, tap **Import from the
installed game**. The installed game is only read, never changed.

**Everywhere else,** copy the files off the Android device where you installed the game from Google Play. Pick one way:

- **An APK backup app on the device** (no computer setup): use one that saves split APKs (all the parts, not only `base.apk`), then
  copy the files to your computer.
- **adb on a computer:** install Google's [Platform-Tools](https://developer.android.com/tools/releases/platform-tools), a small zip
  with `adb` in it (you don't need the full Android SDK). On the device, turn on USB debugging (Settings > Developer options; if that
  menu is missing, tap "Build number" in About phone seven times first), connect it by USB, then run:
  ```bash
  adb shell pm path com.square_enix.android_googleplay.ffl_gp
  ```
  It prints one line per file, like `package:/data/app/.../base.apk`. Copy the three you need, using each path without `package:`:
  ```bash
  adb pull /data/app/.../base.apk
  ```

**Already have the files on your computer and want to play on Android?** Copy them to the device (USB file transfer, or a cloud
drive), then select them in the app.

### Importing

1. Put the files in one folder.
2. Start the app:
   - **Desktop:** choose that folder.
   - **Android:** select all the files.

## Features

Everything is in the settings menu:

- **Desktop:** F1
- **Gamepad:** the Back / View / Select button
- **Android:** the Back button, or a two-finger hold

Everything is off or at the original value unless marked *(default)*.

### Classic Final Fantasy menus

With a gamepad or keyboard, the game looks and plays like a console Final Fantasy (SNES / pixel-remaster style) instead of the mobile UI:

- Every screen in the classic style: menus, battle, shops, save slots, the job grid, the world map viewer and dialogs
- One cursor (the hand), button prompts on every screen, and no touch buttons
- One measured layout: windows, lists and the cursor sit evenly at every screen shape
- Menu colour: red / green / blue sliders, like the older Final Fantasy games
- **Controller look** setting: Auto *(default: a pad or key press switches to the classic menus, a touch or click back to the touch
  look)*, On or Off

### Language

- The game's own languages, plus **Spanish** (Español, translation by **joseas**, [#3](https://github.com/ogdanimal/FFDimensions-Recomp/issues/3)):
  settings > Game > Language (picked automatically on a Spanish system). Text inside pictures stays in English

### Picture

- Widescreen without border art, at any window shape *(default)*
- Battle messages and field dialogue use the wide box: the text runs the full width of the message box instead of the 4:3 line breaks
- Pixel-perfect scaling
- **Field zoom-out** (1.25x / 1.5x): more of the map around you, with menus and text at full size
- **Maps continue past their edges** in wide and zoomed-out views, drawn from the game's own tiles, instead of ending in black
- **Scene entrances and exits:** characters who walk in or out past the original view slide or fade, instead of standing in plain sight
- **Frame rate:** 60 *(default)*, 90, 120, 144, 165, 240 or your display's rate, with even pacing
- Motion smoothing: smooth walking, scrolling, battle, screen fades and the airship's world map *(default)*; the game itself steps at 30 fps
- Art upscalers: Scale2x, Scale3x, xBR, xBRZ
- Pixel filters, CRT-lite and sharp-pixels post-processing
- Low latency display mode *(default on desktop)*

### Pixel mode

- Draws map tiles, characters and monsters with the pixel art of **Final Fantasy Legends**, the i-mode original
- Uses your own Final Fantasy Legends downloads, which are not included: add them after the first import on desktop, or at any
  time in settings > Game. They need the files of version 1.2.0 and then work in both versions
- Up to 1,545 of 1,590 maps can use it, depending on your downloads; the others keep the usual art

Pixel mode is only possible thanks to the people preserving Japanese feature-phone games: NaoyaShinota, GoodTofuFriday and Yuuku,
who dumped the Final Fantasy Legends downloads, and RockmanCosmo, Kahvibreak and Keitai World. Thanks to Jorsal1 (Reddit) for
sharing their Final Fantasy Dimensions pixel remaster work, which shaped pixel mode.

### Controls

- A gamepad plays the whole game
- Rebind every button and key, and set the stick dead zone
- Several gamepads can be connected at once: whichever one you pick up plays, and the button prompts match it
- Hold to run: twice the walking speed
- Fast-forward mode: Hold *(default)*, or Toggle (each press of Tab, the right trigger or the touch FF button turns it on or off;
  opening the settings turns it off)
- On-screen controls (Android): see below

#### Default controls

Every button and key can be changed in the settings > Controls > Remap buttons.

| Action | Keyboard | Gamepad (Xbox names) |
|---|---|---|
| Move, menu cursor | Arrows / WASD | D-pad / left stick |
| Confirm | Enter / Z | A |
| Cancel, back | Esc / X | B |
| Open the menu (field) | V or Backspace | Y or Start |
| Secondary action | C | X |
| Previous / next character | Q / E | LB / RB |
| Run (hold) | Shift | Left trigger |
| Fast-forward (hold or toggle) | Tab | Right trigger |
| Settings | F1 | Back / View |
| Fullscreen | F11 or Alt+Enter (macOS: Alt+Enter, Cmd+Ctrl+F) | |
| Screenshot | F12 | |
| Quit | Shift+Esc twice | |
| **In battle:** Auto on / off | V | Y |
| **In battle:** Pause | Backspace | Start |
| **In battle:** Escape (hold) | Q + E | LB + RB |

On Android, the Back button or a two-finger hold opens the settings; with the touch look, tap the game's own buttons. Bosses and story
battles can't be escaped, as in the original. On screens the game made for touch only, a light frame shows what Confirm will press.

### On-screen controls

<a id="on-screen-controls"></a>

*Android only. The on-screen controls were written by [@epic-ship-it](https://github.com/epic-ship-it) as a contribution ([#25](https://github.com/ogdanimal/Goemon64Recomp-Android/pull/25)) to ogdanimal's [Goemon64Recomp-Android](https://github.com/ogdanimal/Goemon64Recomp-Android) port, and ported here.*

A gamepad drawn over the game: a stick under the left thumb, A / B / X / Y under the right, L and R in the top corners with **Run**
and **FF** (fast-forward) beside them, and Start and a menu button (three lines) at the bottom. Run and FF act while held, like a
gamepad's triggers; FF lights up while fast-forward is on. It acts like a real gamepad, so your button remapping applies to it. The game's own
touch controls keep working: a touch that starts away from the on-screen buttons goes to the game.

- **Settings > Controls > Touch movement:** Stick *(default)* or D-pad (with diagonals).
- **Settings > Controls > Touch controls:** Auto *(default)* hides it while a gamepad is connected or in use (handhelds with built-in
  controls start without it) and brings it back at the next touch; Always; Off. **Touch controls size:** 70 % to 150 %.
- Tap the menu button for the settings; hold it for opacity, vibration and **Edit layout** (drag the buttons where your thumbs want them).

### Gameplay

- EXP / Gil / AP rates: Off (no rewards from battles) to 4x
- Encounter rate: down to off (story battles and bosses always happen)
- Battle speed: up to 4x
- Turn marker: Auto *(default: above the head in the controller look, beside the character in the touch look)*, Side (as in the original) or Above head
- Fast-forward: hold Tab or the right trigger
- Difficulty: Easy / Normal / Hard
- Level cap: 99 *(default)* / 150 / 255. Past 99, levels and stats keep growing, max HP goes up to 32,767 and MP up to 9,999
- Invincible mode
- Cheats: refill HP / MP, add Gil

Some battles are meant to be lost, and the story continues after them. Invincible mode and the difficulty setting stay out of those battles, so the story plays out as written.

### Saves and data

- One save for both versions
- Export save / Import save from the menu ([below](#moving-or-keeping-your-save-export-save--import-save))
- An automatic backup at every start (the last 10 are kept), restored from the menu
- Data folder: move all the app's data (game files, saves, settings) to another folder from the menu
- The game's own icon, taken from your game files when you import them (window and taskbar on desktop; recent apps on Android, with
  an optional home-screen shortcut)

## Moving or keeping your save (Export save / Import save)

**Uninstalling the Android app deletes its data, your save included**, so export it first. On every platform:

- **Export save:** settings (F1; on Android the Back button or a two-finger hold) > **Game** > **Export save...**, then choose
  where to write it (on Android the system file screen: Downloads, a cloud drive, an SD card). You get a copy of `save.bin`.
- **Import save:** settings > **Game** > **Import save...**, then pick a `save.bin`, or a `.zip` with a `save.bin` inside (only that file
  is read). It is checked, then it becomes your save at the next start; the save you had is kept as a backup.

No computer is needed. The older way still works: a `save.bin` placed in the data folder's `import/` folder is imported at the next start.

## Building from source

See [BUILDING.md](BUILDING.md). A build needs your own game files: the recompiler reads the game's library to generate the C code,
which is never part of this repository.

## Reporting a problem

[Open an issue](https://github.com/ogdanimal/FFDimensions-Recomp/issues) with your platform, the game version (1.2.0 or 1.1.3), what happened, and the log (the package README says where it is).

## Licence

GPL-3.0, see [COPYING](COPYING). The licence covers this project's own code only. Third-party components and their licences are listed
in [THIRD-PARTY.txt](THIRD-PARTY.txt).

## Credits

- **joseas** — the Spanish translation ([#3](https://github.com/ogdanimal/FFDimensions-Recomp/issues/3))
- [@epic-ship-it](https://github.com/epic-ship-it) — the [on-screen touch controls](#on-screen-controls), contributed to ogdanimal's Goemon64Recomp-Android port ([#25](https://github.com/ogdanimal/Goemon64Recomp-Android/pull/25))

Pixel mode is only possible thanks to the people preserving Japanese feature-phone games: NaoyaShinota, GoodTofuFriday and Yuuku,
who dumped the Final Fantasy Legends downloads, and RockmanCosmo, Kahvibreak and Keitai World. Thanks to Jorsal1 (Reddit) for
sharing their Final Fantasy Dimensions pixel remaster work, which shaped pixel mode.

## Related

- [FFDimensions-Decomp](https://github.com/ogdanimal/FFDimensions-Decomp): notes on the game's code and data formats, written while
  making this port.
- Prior ports of this game that showed the way: FFD-Vita (Rinnegatamante; runs the 1.1.3 library through a so-loader) and the FFD Switch
  port (the same approach on a later arm64 build).
