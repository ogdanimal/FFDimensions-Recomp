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

### The game files you need

| Version | Files |
|---|---|
| 1.2.0 | three of its Google Play APK splits: `base.apk`, `split_config.arm64_v8a.apk` and `split_asset_pack.apk` |
| 1.1.3 | the game APK and its `.obb` data file |

You can bring one version or both.

**Playing on the same Android device as the Google Play game?** Nothing to copy: on the first start the app finds the installed game
and offers **Import from the installed game**. One tap; the files are checked and unpacked, and the installed game is only read, never
changed. (1.1.3 is not part of the current Google Play release, so it always comes from your own files, below.)

**Getting the 1.2.0 files from your device.** Buy and install Final Fantasy Dimensions from Google Play on an Android phone or tablet. Google Play installs it in several parts (APK splits); copy the three listed above off the device, either way:

- **With a computer:** install Google's [Android SDK Platform-Tools](https://developer.android.com/tools/releases/platform-tools) (it includes `adb`), turn on USB debugging on the device (Settings > Developer options; if that menu is missing, tap "Build number" in About phone seven times first), connect it by USB, then run:
  ```bash
  adb shell pm path com.square_enix.android_googleplay.ffl_gp
  ```
  It prints one line per split, like `package:/data/app/.../base.apk`. Copy the three you need, using each path without the `package:` prefix:
  ```bash
  adb pull /data/app/.../base.apk
  ```
- **On the device:** an APK backup app that can save split APKs (all the parts, not only `base.apk`).

**To import them:**

1. Put the files in one folder.
2. Start the app:
   - **Desktop:** choose that folder.
   - **Android:** select all the files.

Every file is checked against the known release hashes in [config/](config) before it is used.

## Features

Everything is in the settings menu:

- **Desktop:** F1
- **Gamepad:** the Back / View / Select button
- **Android:** the Back button, or a two-finger hold

Everything is off or at the original value unless marked *(default)*.

### Language

- The game's own languages, plus **Spanish** (Español, translation by **joseas**, [#3](https://github.com/ogdanimal/FFDimensions-Recomp/issues/3)):
  settings > Game > Language (picked automatically on a Spanish system). Text inside pictures stays in English

### Picture

- Widescreen without border art, at any window shape *(default)*
- Battle messages and field dialogue use the wide box: the text runs the full width of the message box instead of the 4:3 line breaks
- Turn marker: Side (as in the original) or Above head (a smaller arrow over the active member, as in the older Final Fantasy games)
- Pixel-perfect scaling
- **Field zoom-out** (1.25x / 1.5x): more of the map around you, with menus and text at full size
- Motion smoothing: 60 fps walking and scrolling *(default)*
- Art upscalers: Scale2x, Scale3x, xBR, xBRZ
- Pixel filters, CRT-lite and sharp-pixels post-processing
- Low latency display mode *(default on desktop)*

### Controls

- Controller look: button prompts and no touch buttons *(Auto by default)*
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

- **Settings > Controls > Touch controls:** Auto *(default)* hides it while a gamepad is connected or in use (handhelds with built-in
  controls start without it) and brings it back at the next touch; Always; Off. **Touch controls size:** 70 % to 150 %.
- Tap the menu button for the settings; hold it for opacity, vibration and **Edit layout** (drag the buttons where your thumbs want them).

### Gameplay

- EXP / Gil / AP rates: 0.5x to 4x
- Encounter rate: down to off (story battles and bosses always happen)
- Battle speed: up to 4x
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

## Related

- [FFDimensions-Decomp](https://github.com/ogdanimal/FFDimensions-Decomp): notes on the game's code and data formats, written while
  making this port.
- Prior ports of this game that showed the way: FFD-Vita (Rinnegatamante; runs the 1.1.3 library through a so-loader) and the FFD Switch
  port (the same approach on a later arm64 build).
