# FFDimensions-Recomp

A native port of **Final Fantasy Dimensions** for **Windows, Linux, macOS and Android**.

- Plays both Android versions: **1.2.0** (current) and **1.1.3** (older)
- One save and every feature in both

**Looking for a community dedicated to Final Fantasy Dimensions?** [Join this Discord](https://discord.gg/BebkTvR83W) and talk with other fans about several FFD projects!

![The title screen with the classic menu and Dimensional Rifts](docs/images/rifts-title.jpg)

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

<a href="https://recomplauncher.com/game/ffdimensions-recomp"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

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
- **More info:** press **X** (C on the keyboard) or the small **i** on any setting for a short explanation
- **Return to title:** go back to the title screen without closing the game

#### Pixel mode
Final Fantasy Dimensions began in 2010 as **Final Fantasy Legends: Warriors of Light and Darkness**, a Japanese i-mode phone game with 16-bit pixel art. The 2012 smartphone version redrew it all. Pixel mode brings the original look back.
- **The whole game in 16-bit:** towns, dungeons, the world map, characters, monsters and battle backgrounds, sharp and in widescreen
- **Menus and font to match:** classic windows, icons and damage numbers, and a pixel font. They switch on by themselves the first time you import the art
- **Choose your look:** all pixel art, pixel heroes in an HD world, or all HD
- **Three kinds of pixel art:**
  - **Pixel Mix** *(default)*: mostly [Jorsall1](https://github.com/Jorsall1/Final-Fantasy-Dimensions-Pixel-Remaster)'s art, with battle backgrounds, magic, chapter titles, numbers and icons by ogdanimal
  - **Jorsall1:** all of their art
  - **Original i-mode:** only the art of the 2010 phone game
- **Customize:** mix these three and HD yourself, for each kind of picture. An example shows you every choice
- **Filling the gaps:** only part of the phone game was preserved (Chapters 1, 3, 4 and 5 and the Gladiators' Hall). Both packs fill in the rest in the same style. ogdanimal's new art was made with Astra 6.3
- **Get the pixel art:** Settings > Pixel Mode > **Import pixel art.** The game can securely download it from Google Drive and set it up for you (optional), or you import your own files
- **Pixel-perfect display:** every pixel has the same size, for a sharp and even picture *(default Off)*
- **Switch any time** between pixel art and HD. Your art stays

#### Classic Final Fantasy menus
- Console-style menus with a gamepad or keyboard, instead of the touch UI
- **See the difference:** [every menu page in pictures](docs/MENUS.md): original, pixel and portraits
- One cursor, button prompts, no touch buttons
- **Naming your heroes:** letters, numbers and accents, each on their own page
- **Ailments in battle:** big signs beside the name show who is poisoned, blinded and more
- **Equipment in battle:** change it as easily as you use an item. Weapons with magic can be used right there
- **New portraits by PowerPanda** for menus and dialogs. They come with the pixel art:
  - Menus: pixel art or HD art, or keep the sprites
  - Dialogs: small, medium or large
- **Talks your way:** letter by letter or all at once, with a portrait as big as you like
- Menu colour sliders
- **Controller look:** Auto *(default)*, On or Off

#### Maps
- **A map for every town and dungeon:** press **X** while you walk, or tap **Map** on a touch screen
- **It shows** you, the exits and the chests, and counts what you have found
- **No spoilers:** a floor you haven't been to is just "???"

#### Bestiary
- **Every monster you meet gets a page:** its numbers, what it is weak to, what it drops, and where to find it
- **No spoilers:** a monster you haven't met is just "???"
- **One for all your saves.** Each Dimensional Rift has its own

#### Job points
- **Change your mind:** take back a job point and use it for another job
- **Your rules:** more or fewer points from the story, extra points, or a level every job can reach for free
- **It's up to you:** nothing changes until you change it in Settings > Game > **Job points**

#### Dimensional Rifts
New ways to play, right from the title menu. Every run has its own saves, so your normal game is never touched.
- **Dimensional Job Fiesta:** make your own rules for jobs. Pick them yourself or leave it to luck
- **Dimensional Shuffle:** a randomizer. Chests, shops, spells, monsters, bosses and more change places
- **Job Fiesta and Shuffle:** both at once
- **Run codes:** send your code to a friend, and they get exactly the same run
- **Your results:** see your jobs, play time, battles and more, and share them as a picture. **Completed runs** keeps every run you finish
- **Limited saves:** decide how often you can save, or play with no saves at all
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
- **EXP / Gil / AP rates:** Off, or 0.5x to 16x *(default 1x)*
- **Drop / Steal rates:** how often monsters drop an item and how often Steal and Mug get one, 1x to 4x, still one item each *(default 1x)*
- **Encounter rate:** Off, or 0.5x to 4x (story battles always happen)
- **Save anywhere:** save without a save point and resume from the same spot; not in battles or talks, on a chocobo, a ship or the airship, or in a Rift *(default Off)*
- **Battle speed:** up to 4x
- **Fast-forward:** hold or toggle
- **Always sprint:** move twice as fast in towns, dungeons and on the world map without holding a button *(default Off)*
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
- Rebind every button and key. Each action can have a second button, good for back buttons
- **Android:** on-screen gamepad, with a layout editor. In battle and in menus, choose between only the buttons you need and all of them

#### Updates
- **The game can update itself** (from 0.9.6 on). It asks once if it may look for new versions
- **You decide:** update now, later, or skip a version. It never updates without asking you
- **Safe:** the file comes from this page on GitHub, and the game checks our signature before it uses it
- **Open source:** you can check the code yourself. Here's [the download](https://github.com/ogdanimal/FFDimensions-Recomp/blob/main/src/host/update_job.c), [the signature check](https://github.com/ogdanimal/FFDimensions-Recomp/blob/main/src/host/update_sig.c), and how the new version gets in place on [Windows](https://github.com/ogdanimal/FFDimensions-Recomp/blob/main/src/host/update_win.c), [Linux](https://github.com/ogdanimal/FFDimensions-Recomp/blob/main/src/host/update_linux.c), [macOS](https://github.com/ogdanimal/FFDimensions-Recomp/blob/main/src/host/update_mac.c) and [Android](https://github.com/ogdanimal/FFDimensions-Recomp/blob/main/src/host/update_android.c)
- **If a new version doesn't start,** your old one comes back by itself (Windows, Linux and macOS)
- **Change your mind:** Settings > Game > **Updates**
- **RecompLauncher:** if you start the game from there, the launcher takes care of updates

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
| Long lists: one screen up / down | Q / E | LB / RB |
| Fast-forward | Tab | Right trigger |
| Settings | F1 | Back / View |
| Fullscreen | F11 / Alt+Enter (macOS: Cmd+Ctrl+F) | |
| Screenshot | F12 | |
| Quit | Shift+Esc twice | |
| **Walking:** Map | C / E | X / RB |
| **Walking:** Sprint (hold) | Shift | B / Left trigger |
| **Walking:** Mini map off / on | Q | LB |
| **Walking:** Random battles off / on | R | Press the right stick |
| **Battle:** Auto | C | X |
| **Battle:** Next hero | V | Y |
| **Battle:** One / all targets | Q / E | LB / RB |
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
- Spindaboy, for the i-mode asset dump Jorsall1's set was made from

**Also thanks to:**
- [Jorsall1](https://github.com/Jorsall1/Final-Fantasy-Dimensions-Pixel-Remaster), for most of the pixel art, for the idea of giving any job to any hero and the sprites that go with it, and for permission to use them; their pixel remaster also shaped pixel mode
- PowerPanda, for the portraits in the menus and dialog windows
- joseas, for the Spanish translation ([#3](https://github.com/ogdanimal/FFDimensions-Recomp/issues/3))
- [@TiredTeddybear](https://github.com/TiredTeddybear), for careful bug reports ([#24](https://github.com/ogdanimal/FFDimensions-Recomp/issues/24), [#25](https://github.com/ogdanimal/FFDimensions-Recomp/issues/25))
- [@epic-ship-it](https://github.com/epic-ship-it), for the on-screen controls ([#25](https://github.com/ogdanimal/Goemon64Recomp-Android/pull/25))
- FFD-Vita (Rinnegatamante) and the FFD Switch port, which showed the way

**More:** [FFDimensions-Decomp](https://github.com/ogdanimal/FFDimensions-Decomp), notes on the game's code and data.
