# FFDimensions-Recomp

A native port of **Final Fantasy Dimensions** for **Windows, Linux, macOS and Android**.

- Plays both Android versions: **1.2.0** (current) and **1.1.3** (older)
- One save and every feature in both

<a href="https://recomplauncher.com/game/ffdimensions-recomp"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

## Bring your own copy

**No game files are included.**
- [Buy Final Fantasy Dimensions on Google Play](https://play.google.com/store/apps/details?id=com.square_enix.android_googleplay.ffl_gp), **currently on sales for $5.99!** (US, as of 2025-12-20)
- It's a great game, worth far more than its price; this project only enhances the experience
- Buying it supports the people who made it, and tells Square Enix that players want more retro pixel-art Final Fantasy like FFD

This is an unofficial fan project, not affiliated with or endorsed by Square Enix or Matrix Software.

## Download

Get your platform's package from [Releases](../../releases). Each one has a README.txt with its steps.

| Platform | Needs |
|---|---|
| Windows x64 | Windows 10 (1903+) or 11, Direct3D 12 |
| Linux x86_64 | glibc 2.34+ (Ubuntu 22.04, Debian 12) |
| macOS | Apple silicon, macOS 13+ |
| Android | arm64, Android 10+, Vulkan 1.1 |

## Getting your game files

**Which files:**
- **1.2.0:** `base.apk`, `split_config.arm64_v8a.apk` and `split_asset_pack.apk`. A single APK won't work
- **1.1.3** (optional): the game APK and its `.obb`

**Getting them off your Android device:**
- **Same Android device as the game:** tap **Import from the installed game** (1.2.0). Nothing to copy
- **APK backup app:** one that saves split APKs (all the parts)
- **adb:** `adb shell pm path com.square_enix.android_googleplay.ffl_gp`, then `adb pull` each path

**Importing:**
- **Desktop:** put the files in one folder and choose it
- **Android:** select all the files
- **1.2.0 from a backup app:** its one **.apks** file is enough

## Features

Settings: **F1** · gamepad **Back / View** · Android **Back** or a two-finger hold.

#### Classic Final Fantasy menus
- Console-style menus with a gamepad or keyboard, instead of the touch UI
- One cursor, button prompts, no touch buttons
- Menu colour sliders
- **Controller look:** Auto *(default)*, On or Off

#### Pixel mode
- **Where it started:** Final Fantasy Dimensions began in 2010 as **Final Fantasy Legends: Warriors of Light and Darkness**, a Japanese i-mode phone game
- **The original look:** 16-bit pixel art, in the style of the Super Nintendo Final Fantasy games; the 2012 smartphone release redrew everything in a smoother, higher-resolution style
- **What Pixel Mode does:** brings the original look back, across the whole game
- **The whole world in 16-bit:** towns, dungeons, the world map, characters and monsters, drawn sharp at whole-pixel sizes
- **16-bit battle backgrounds:** the originals, extended at the sides and bottom to fill a wide screen, and lined up with your party
- **Menus and battles to match:** the classic windows, icons, status symbols and damage digits
  - **Menu style:** Original, i-mode thin or i-mode thick (Settings > Pixel Mode)
- **A pixel font:**
  - Replaces the smooth smartphone lettering to match the art
  - Switches on by itself when you import the pack
  - Settings > Pixel Mode > **Font** switches between Game and Custom
  - Any letter the font lacks falls back to the game's own
- **What survived:**
  - Only some i-mode chapter downloads were found and preserved: Chapters 1, 3, 4 and 5 and the Gladiators' Hall
  - Shared art still covers most maps, characters, monsters and battle backgrounds
  - The missing pieces were filled in with Astra 6.3, piece by piece, in the same 16-bit style, so the whole game matches
- **Switch any time:** Settings > Pixel Mode > **Pixel mode** On / Off; your import stays
- **Two art sets:** the FFLegends pack by ogdanimal and [Jorsall1's](https://github.com/Jorsall1/Final-Fantasy-Dimensions-Pixel-Remaster) pixel art. **Mixed** shows the best of both
- **Add the art in the game,** at the first start or in Settings > Pixel Mode > **Add pixel art**. It's optional:
  - **Download and import for me:** 40 MB from Google Drive, and the game does the rest. It goes online only when you press this
  - **Open in your browser:** download the zip yourself from [MediaFire](https://www.mediafire.com/file/6pzhlsr5zbfnpfl/FFLegends_assets-Complete_2026_12_22.zip/file), then choose **Import pixel art**
  - **Your own files:** a folder or .zip with your Final Fantasy Legends downloads, art or font
- **What's in the download:** fan art, a font and the original i-mode game files. It is hosted outside this project, and works best with v0.8.0 and up

#### Picture
- **Widescreen** at any window shape, without border art *(default)*
- **Pixel-perfect** scaling
- **Maps continue past their edges** in wide views
- **Field zoom-out:** 1.25x or 1.5x
- **Frame rate:** up to 240 or your display's rate, with motion smoothing *(default 60)*
- **Upscalers** (Scale2x, Scale3x, xBR, xBRZ), pixel filters, CRT-lite

#### Gameplay
- **EXP / Gil / AP rates:** off to 4x
- **Encounter rate:** down to off (story battles always happen)
- **Battle speed:** up to 4x
- **Fast-forward:** hold or toggle
- **Difficulty:** Easy, Normal, Hard
- **Level cap:** 99 *(default)*, 150 or 255
- **Invincible mode** and cheats

#### Sound
- **Music after battles:** Continue *(default)* or Restart

#### Language
- **English, Japanese, French, Simplified Chinese, Traditional Chinese and Korean:** the game's own languages
- **Spanish:** fan translation by joseas (pictures with text in them stay in English)
- **Auto** *(default)* follows your system language; change it in Settings > Game > Language

#### Controls
- A gamepad plays the whole game; several can be connected
- Rebind every button and key
- **Android:** on-screen gamepad, with a layout editor

#### Saves
- One save for both versions
- Export and import from Settings > Saves & Data
- An automatic backup at every start (the last 10)
- **Android:** export before uninstalling, since uninstalling deletes the save

## Default controls

| Action | Keyboard | Gamepad |
|---|---|---|
| Move | Arrows / WASD | D-pad / left stick |
| Confirm | Enter / Z | A |
| Cancel | Esc / X | B |
| Menu | V / Backspace | Y / Start |
| Secondary | C | X |
| Previous / next character | Q / E | LB / RB |
| Run (hold) | Shift | Left trigger |
| Fast-forward | Tab | Right trigger |
| Settings | F1 | Back / View |
| Fullscreen | F11 / Alt+Enter (macOS: Cmd+Ctrl+F) | |
| Screenshot | F12 | |
| Quit | Shift+Esc twice | |
| **Battle:** Auto | V | Y |
| **Battle:** Pause | Backspace | Start |
| **Battle:** Escape (hold) | Q + E | LB + RB |

## Building

See [BUILDING.md](BUILDING.md). A build needs your own game files.

## Reporting a problem

[Open an issue](https://github.com/ogdanimal/FFDimensions-Recomp/issues) with:
- your platform
- the game version (1.2.0 or 1.1.3)
- what happened
- the log:
  - Windows and macOS: Settings > Saves & Data > **Show log folder**. Send `last-crash.txt` if it's there, and `last-run.txt`
  - Android: Settings > Saves & Data > **Save log file**
  - Linux: start the game from a terminal with `./ffd 2>&1 | tee ffd-log.txt` and send `ffd-log.txt`

## Licence

- **GPL-3.0** ([COPYING](COPYING)), for this project's own code only
- Third-party components: [THIRD-PARTY.txt](THIRD-PARTY.txt)

## Thanks

**Pixel mode** is only possible thanks to the people preserving Japanese feature-phone games:
- NaoyaShinota, GoodTofuFriday and Yuuku, who dumped the Final Fantasy Legends downloads
- RockmanCosmo, Kahvibreak and Keitai World

**Also thanks to:**
- [Jorsall1](https://github.com/Jorsall1/Final-Fantasy-Dimensions-Pixel-Remaster), for the new art set and for permission to use it; their pixel remaster also shaped pixel mode
- joseas, for the Spanish translation ([#3](https://github.com/ogdanimal/FFDimensions-Recomp/issues/3))
- [@epic-ship-it](https://github.com/epic-ship-it), for the on-screen controls ([#25](https://github.com/ogdanimal/Goemon64Recomp-Android/pull/25))
- FFD-Vita (Rinnegatamante) and the FFD Switch port, which showed the way

**More:** [FFDimensions-Decomp](https://github.com/ogdanimal/FFDimensions-Decomp), notes on the game's code and data.
