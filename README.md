# FFDimensions-Recomp

A native port of **Final Fantasy Dimensions** for **Windows, Linux, macOS and Android**.

- Plays both Android versions: **1.2.0** (current) and **1.1.3** (older)
- One save and every feature in both

![The title screen with the classic menu and Dimensional Rifts](docs/images/rifts-title.jpg)

<a href="https://recomplauncher.com/game/ffdimensions-recomp"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

## Bring your own copy

**No game files are included.**
- [Buy Final Fantasy Dimensions on Google Play](https://play.google.com/store/apps/details?id=com.square_enix.android_googleplay.ffl_gp), **currently on sale for $5.99!** (US, as of 2026-12-24)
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
- **1.2.0**, one of these:
  - **One .apks file** from a backup app. It has all the parts inside
  - **The three parts:** `base.apk`, `split_config.arm64_v8a.apk` and `split_asset_pack.apk`
- **1.1.3** (optional): the game APK and its `.obb`

`base.apk` alone isn't enough, because the game's data is in the other parts.

**Getting them off your Android device:**
- **Same Android device as the game:** tap **Import from the installed game** (1.2.0). The app finds your installed game and sets everything up by itself
- **Backup app:** export the game as an **.apks** file, for example with SAI
- **adb:** `adb shell pm path com.square_enix.android_googleplay.ffl_gp`, then `adb pull` each path

**Importing:**
- **Desktop:** choose the .apks file, or the folder with your files
- **Android:** choose the .apks file, or select all the files at once

## Features

Settings: **F1** · gamepad **Back / View** · Android **Back** or a two-finger hold.

#### Pixel mode
- **Where it started:** Final Fantasy Dimensions began in 2010 as **Final Fantasy Legends: Warriors of Light and Darkness**, a Japanese i-mode phone game
- **The original look:** 16-bit pixel art, in the style of the Super Nintendo Final Fantasy games; the 2012 smartphone release redrew everything in a smoother, higher-resolution style
- **What Pixel Mode does:** brings the original look back, across the whole game
- **The whole world in 16-bit:** towns, dungeons, the world map, characters and monsters, drawn sharp at whole-pixel sizes
- **16-bit battle backgrounds:** the originals, extended at the sides and bottom to fill a wide screen, and lined up with your party
- **Menus and battles to match:** the classic windows, icons, status symbols and damage digits
  - **Menu style:** HD Redrawn, i-mode thin or i-mode thick (Settings > Pixel Mode)
  - Switches to i-mode thin by itself when you add the pixel art for the first time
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
- **Get the pixel art:** Settings > Pixel Mode > **Add pixel art.** The game can download it and set it up for you (optional, hosted outside this project), or you import your own files
- **Two art sets:** the FFLegends pack by ogdanimal, and one by [Jorsall1](https://github.com/Jorsall1/Final-Fantasy-Dimensions-Pixel-Remaster). Use a mix of both, or pick one in Settings > Pixel Mode > **Art**

#### Classic Final Fantasy menus
- Console-style menus with a gamepad or keyboard, instead of the touch UI
- One cursor, button prompts, no touch buttons
- Menu colour sliders
- **Controller look:** Auto *(default)*, On or Off

#### Dimensional Rifts
New ways to play, right from the title menu. Every run has its own saves, so your normal game is never touched.
- **Dimensional Job Fiesta:** make your own rules for jobs. Pick them yourself or leave it to luck
- **Dimensional Shuffle:** a randomizer. Chests, shops, spells, monsters, bosses and more change places
- **Job Fiesta and Shuffle:** both at once
- **Run codes:** send your code to a friend, and they get exactly the same run
- **Export and import:** take a run to another device
- **More:** [all modes and options](docs/DIMENSIONAL-RIFTS.md)

#### Picture
- **Widescreen** at any window shape, without border art *(default)*
- **Pixel-perfect** scaling
- **Maps continue past their edges** in wide views
- **Field zoom-out:** 1.25x or 1.5x
- **Frame rate:** up to 240 or your display's rate, with motion smoothing *(default 60)*
- **Upscalers** (Scale2x, Scale3x, xBR, xBRZ), pixel filters, CRT-lite

#### Gameplay
- **EXP / Gil / AP rates:** off to 4x
- **Encounter rate:** Off, or 0.5x to 4x (story battles always happen)
- **Battle speed:** up to 4x
- **Fast-forward:** hold or toggle
- **Always run:** walk twice as fast in towns, dungeons and on the world map without holding a button *(default Off)*
- **Difficulty:** Easy, Normal, Hard
- **Enemies follow your level:** enemies get stronger or weaker with your party *(default Off)*
- **Level cap:** 99 *(default)*, 150 or 255
- **Invincible mode** and cheats

#### Sound
- **Music after battles:** Continue *(default)* or Restart
- **Menu sounds:** On *(default)* or Off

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
- **Data folder:** move your saves, settings and game files to another place, in Settings > Saves & Data
- **Android:** export before uninstalling, since uninstalling deletes the save and your Dimensional Rifts runs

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
- for a Dimensional Rifts run: its code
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
- [Jorsall1](https://github.com/Jorsall1/Final-Fantasy-Dimensions-Pixel-Remaster), for the second art set, for the idea of giving any job to any hero and the sprites that go with it, and for permission to use them; their pixel remaster also shaped pixel mode
- joseas, for the Spanish translation ([#3](https://github.com/ogdanimal/FFDimensions-Recomp/issues/3))
- [@epic-ship-it](https://github.com/epic-ship-it), for the on-screen controls ([#25](https://github.com/ogdanimal/Goemon64Recomp-Android/pull/25))
- FFD-Vita (Rinnegatamante) and the FFD Switch port, which showed the way

**More:** [FFDimensions-Decomp](https://github.com/ogdanimal/FFDimensions-Decomp), notes on the game's code and data.
