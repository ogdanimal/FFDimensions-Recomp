# FFDimensions-Recomp

A native port of **Final Fantasy Dimensions** (the Android release) for **Windows, Linux, macOS and Android**. One app plays both
Android versions of the game:

- **1.2.0** (the current version): its 64-bit ARM code is translated ahead of time into native code.
- **1.1.3** (the older 32-bit version): now runs as a 64-bit program, through a built-in recompiler (dynarmic).

**Both versions share one save and every feature below.**

**No game files are included.** You need your own copy of the game from Google Play; the app checks your files and imports them on
first start.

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
- **Android:** a two-finger hold

Everything is off or at the original value unless marked *(default)*.

### Picture

- Widescreen without border art, at any window shape *(default)*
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

### Gameplay

- EXP / Gil / JP rates: 0.5x to 4x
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
- An automatic backup at every start (the last 10 are kept), restored from the menu
- Data folder: move all the app's data (game files, saves, settings) to another folder from the menu

## Android: before you uninstall

**Uninstalling the app deletes its data, your save included.** By default the data is in the app's private storage, which a computer
can't read, so move it first. You need a computer and a USB cable, and the game must have saved at least once.

### Copy your save out

1. Open the settings (two-finger hold, or the gamepad's Back button) > **Game** > **Data folder**.
2. Select **Shared (Android/data)**. The app moves its data there and asks you to close it.
3. Start the app again, then close it.
4. Connect the device to the computer by USB (file transfer).
5. Copy the folder `Android/data/com.ffdimensions.recomp/files/saves` to the computer.

### Bring it back after reinstalling

1. Start the app once, then close it.
2. Create the folder `Android/data/com.ffdimensions.recomp/files/import/`.
3. Put your `save.bin` (from the copied `saves` folder) into it.
4. Start the app: it imports the save.

## Building from source

See [BUILDING.md](BUILDING.md). A build needs your own game files: the recompiler reads the game's library to generate the C code,
which is never part of this repository.

## Reporting a problem

[Open an issue](https://github.com/ogdanimal/FFDimensions-Recomp/issues) with your platform, the game version (1.2.0 or 1.1.3), what happened, and the log (the package README says where it is).

## Licence

GPL-3.0, see [COPYING](COPYING). The licence covers this project's own code only. Third-party components and their licences are listed
in [THIRD-PARTY.txt](THIRD-PARTY.txt).

## Related

- [FFDimensions-Decomp](https://github.com/ogdanimal/FFDimensions-Decomp): notes on the game's code and data formats, written while
  making this port.
- Prior ports of this game that showed the way: FFD-Vita (Rinnegatamante; runs the 1.1.3 library through a so-loader) and the FFD Switch
  port (the same approach on a later arm64 build).
