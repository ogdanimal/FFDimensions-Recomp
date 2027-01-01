FF Dimensions (recomp) for macOS (Apple Silicon, macOS 13 or newer)

This is a native port of Final Fantasy Dimensions for Android. It plays
version 1.2.0 (its ARM64 code statically recompiled) and the older version
1.1.3 (its 32-bit ARM code run through a built-in recompiler). Both are in
the one app. It contains NO game files: you need your own copy of the game.

What you need (either version, or both)
  Version 1.2.0 from Google Play, three of its APK splits:
    base.apk
    split_config.arm64_v8a.apk
    split_asset_pack.apk
  (split_config.en.apk and split_config.xhdpi.apk are not needed; they are
  ignored if they are in the folder.)
  Pull them from your own Android device (for example with adb:
  "adb shell pm path com.square_enix.android_googleplay.ffl_gp" lists them,
  "adb pull <path>" copies each one).
  Or one .apks file: the export that a backup app (SAI, for example) makes of
  the game installed on your device. It must hold the parts of version 1.2.0
  named above.
  Version 1.1.3: the game APK and its data file
    main.113.com.square_enix.android_googleplay.ffl_gp.obb
  (Google Play keeps the data file in
  Android/obb/com.square_enix.android_googleplay.ffl_gp/).
  Put all the files in one folder. The 1.1.3 data file may be anywhere inside
  that folder (a subfolder is fine). Files of both versions can share it,
  or each version can have its own folder inside the one you choose.

First run
  1. Drag FFDimensions.app to Applications (or run it from here).
  2. The app is ad-hoc signed and not notarized, so macOS blocks the first
     launch ("Apple could not verify ..."; click Done). Then either:
     - macOS 15 and later: open System Settings > Privacy & Security, scroll
       down to Security and click "Open Anyway" next to FFDimensions, then
       "Open Anyway" again and enter an administrator password; or
     - in Terminal: xattr -dr com.apple.quarantine /Applications/FFDimensions.app
       (use the app's own path if it is not in Applications), then open it
       as usual.
     On macOS 14 and earlier you can instead right-click (or Control-click)
     the app, choose Open, then Open again.
  3. The first window asks for your game files: "Choose folder", then pick
     the folder with your files, or "Choose .apks file". Every complete
     version in it is checked (SHA-256) and unpacked once (a few seconds). A
     wrong or incomplete set is refused, and the window lists what is missing.
  With both versions imported you are not asked anything: the version played
  last starts (1.2.0 the first time); change it in the settings (F1, Game
  version). Later launches go straight to its title screen.

Where things live
  ~/Library/Application Support/FFDimensions/
    v120/game/       version 1.2.0's files, unpacked from your APKs
    v113/game/       version 1.1.3's files
    saves/           your save (and its backups), shared by both versions
    runs/            your Dimensional Rifts runs, each with its own save
    v113/jit-warm.blocks  a list of code the 1.1.3 engine has already met
                     (it translates it ahead next time; safe to delete)
    settings.ini     the settings (shared by both versions)
    config.txt       which versions are imported, which was played last
  (Older builds kept game/ and ffd-data/ directly in that folder; the first
  start of this build moves them into v120/.)
  One save is shared by both versions: either one reads and writes the same
  save file; which version you play is a setting (F1, Game version). Older
  builds kept one save per version: the first start of this build moves it
  into saves/ (if both had one, the newer is used and the other is kept
  next to it as save.bin.from-1.1.3 or save.bin.from-1.2.0).
  Save backups: every start keeps a copy of the save in saves/backups/
  (the last 10, named by date and time). To go back to one: F1, Saves & Data,
  "Restore a backup": pick one with Left / Right, press A and choose Yes;
  it becomes the save at the next start (the save it replaces is kept as
  saves/files/save.bin.before-import). By hand: copy a backup to
  import/save.bin in the data folder and start the game.
  Reset: quit the game and delete that folder (copy saves/ and runs/ first
  to keep your save and your runs). The next launch asks for your files again.

Updates
  The game can look on GitHub for a new version of this port, if you allow it.
  It asks you before it gets one. The rows are in the settings: Game, Updates.
  During an update there is a hidden folder beside the app
  (.FFDimensions.app.update). It goes away once the new version runs.
  Your saves, runs and settings are in another place (see above) and stay.

Reporting a problem
  F1, Saves & Data, "Show log folder" opens the folder with the logs:
    last-run.txt      this run (or the last one)
    previous-run.txt  the run before it
    last-crash.txt    the last run that crashed, if any
  Send the one that shows the problem, and say what you were doing. After
  a crash, start the game once and send last-crash.txt. If the game does
  not start at all, the folder is
  ~/Library/Application Support/FFDimensions/logs (Finder, Go, Go to
  Folder). The logs hold no save data; your home folder is written as ~.

Settings
  The settings have eight categories, in a list at the side: Game (version,
  language, Dimensional Rifts, difficulty, level cap, encounter rate, battle
  speed, EXP / Gil / AP / drop / steal rates, Invincible, cheats), Saves & Data (save
  backups, import or export a save, import or remove game files, data
  folder), Display (window, frame rate, VSync, widescreen, picture size,
  field zoom), Graphics (filters, supersampling, art upscaler, motion
  smoothing), Pixel Mode (the Final Fantasy Legends pixel art, menu style,
  font), Interface (controller look, button icons, menu colour, battle and
  dialog windows), Controls (remap buttons, stick dead zone, fast-forward)
  and Sound (volume, music after battles, menu sounds, pausing in the
  background). The mouse wheel moves through the rows. Q / E,
  a gamepad's LB / RB or a click on a category switch categories; Back and
  Quit the game are under the list. The Data folder row moves all saves,
  settings and game files to a folder you pick (copied, checked, then
  removed from the old place).
  F1 (or a gamepad's Back / View button) opens the settings over the paused
  game: language, window or fullscreen, window size, VSync, master volume,
  pausing in the background. Alt+Enter or Cmd+Ctrl+F switches between window
  and fullscreen at any time (the green window button works too; F11 belongs
  to macOS). The menu also has: Game
  version (which version starts next time), Import game files (add the other
  version), Remove the other
  version's game files (never the save). The
  language defaults to your system's (Japanese, English, French, Spanish (translation by joseas), Chinese
  simplified or traditional, Korean; else English) and changes at
  once. Music and sound effect volumes are in the game's own Config menu.
  Saved in settings.ini (above).

Dimensional Rifts (in the title menu)
  New ways to play. Every run has its own saves; your normal game is never
  touched.
    Dimensional Job Fiesta   make your own rules for jobs
    Dimensional Shuffle      chests, shops, spells, monsters, bosses and more
                             change places
    Job Fiesta and Shuffle   both at once
  Start     pick a mode, then "Start this run" and "Open the rift". The game
            closes for a moment and opens again in your run.
  Leave     F1, Game, "Dimensional Rifts...", "Leave the rift". Save first:
            anything since your last save is lost. The run is kept.
  Go on     Dimensional Rifts, "Continue a run".
  Updates   you can go on with your runs after every update.
  Codes     every run has a code. "Copy code", send it to a friend, and they
            get the same run with "Paste a code" or "Type a code". They need
            the same version of this program or a newer one.
  Options   "Run options". X on the gamepad, C on the keyboard or the small
            "i" explains each one with an example.
  The run's code stands small in the corner while you play. Off: F1, Game,
            "Show the run's code".
  Take a run to another device: "Export this run" writes a file
            (FFD-run-...ffdrun). There: "Continue a run", "Import a run".

Picture and play options (F1; saved in settings.ini)
  Widescreen        Fit window (default): the game fills the window at any
                    shape, wide or tall (21:9, 16:9, 16:10, 3:2, 4:3); no
                    border art. 16:9 / 21:9 fix the shape; Off = the
                    original picture with black bars.
  Motion smoothing  On (default): walking and scrolling on the field are
                    drawn at 60 frames per second (the game moves at 30).
                    Off = the original movement.
  Controller look   Auto (default): button prompts and no touch buttons
                    once you press a key or gamepad button, the touch look
                    again after a click. On / Off keep one look. A gamepad
                    plays the whole game in either look, in both versions.
  Button icons      Auto (the last device used), Xbox, PlayStation,
                    Nintendo, Keyboard.
  Art upscaler      Off (default), Scale2x, Scale3x, xBR 4x: smooths the
                    pixel art (characters, monsters, icons, map tiles and
                    the title logo).
  Pixel mode        Off (default) / On: draws map tiles, characters and
                    monsters with the pixel art of Final Fantasy Legends, the
                    i-mode original, and with fan art. Add it in F1, Pixel
                    Mode, "Import pixel art" (or at the first start): from your
                    own files (a folder or .zip with the i-mode downloads,
                    art or fonts), or, where the page offers it, as a
                    download of about 45 MB. The download is optional,
                    downloaded securely from Google Drive, and holds fan
                    art and the original i-mode game files. It starts only
                    when you press that button, and the game sends nothing
                    about you or your game. Needs version 1.2.0's files;
                    works in both versions. Maps the art does not cover keep
                    the usual art.
                    The first import also switches the menus to the i-mode
                    look (F1, Pixel Mode, "Menu style" changes it back).
                    Art pack: three kinds of pixel art.
                    - Pixel Mix (default): mostly Jorsall1's art, with battle
                      backgrounds, magic, chapter titles, numbers and icons
                      by ogdanimal
                    - Jorsall1: all of their art
                    - Original i-mode: only the art of the 2010 phone game
                    Customize: mix these three and HD yourself, for each kind
                    of picture. An example shows you every choice.
                    Pixel mode is only possible thanks to the people
                    preserving Japanese feature-phone games: NaoyaShinota,
                    GoodTofuFriday and Yuuku, who dumped the Final Fantasy
                    Legends downloads, and RockmanCosmo, Kahvibreak and
                    Keitai World; to Spindaboy, for the i-mode asset dump
                    Jorsall1's set was made from; and to Jorsall1, whose Final
                    Fantasy Dimensions pixel remaster also shaped pixel mode.
  Picture size      Fit (default) or Pixel-perfect: the game drawn at a
                    whole-number scale, showing more of the world around
                    the edges. Needs a window of at least 1280x768
                    (smaller windows use Fit).
  Pixel filter      Original (the game's), Sharp, Nearest.
  Supersampling, Post-process (CRT-lite scanlines, Sharp pixels): more
                    picture options.
  EXP / Gil / AP rate  Off, or 0.5x to 16x (default 1x = the original): the EXP,
                    Gil and AP each battle gives. Battle rewards only; a change
                    applies from the next battle.
  Drop / Steal rate 1x to 4x, in steps of 0.25x (default 1x = the original): how often
                    enemies drop an item, and how often Steal and Mug get one.
                    Still one item from each enemy.
  Save anywhere     Off (default, the original) or On: save without a save point
                    and resume from the same spot. Not in battles or talks, not
                    on a chocobo, a ship or the airship, and not in a Rift.
  Encounter rate    Off, or 0.5x to 4x (default 1x): how often random battles
                    happen. Story battles and bosses always happen.
  Battle speed      1x (default) to 4x, in steps of 0.5x: battles run faster all
                    the time; the field is unchanged.
  Invincible        Off (default) / On: the party takes no HP damage (not in
                    battles where losing continues the story).
  Difficulty        Easy (enemies 0.75x HP, half the damage to the party) /
                    Normal (default, the original) / Hard (1.5x HP, 1.5x
                    damage); from the next battle, not in battles where
                    losing continues the story.
  Enemies follow your level  Off (default) / On: enemies get stronger when your
                    party is above their level, and weaker when it is below.
                    Works together with Difficulty.
  Refill HP / MP    cheats (F1, Game, Cheats): full HP and MP for
  Add 10,000 Gil    the party (KO'd members are not revived) / +10,000 Gil
                    up to 9,999,999. Only on the field, not in a battle,
                    event or menu.
  Sprint            hold Shift, or B or the left trigger on a gamepad, to walk
                    twice as fast on the field and the world map (not on the chocobo
                    or the airship); "Always sprint" (Game) does it without
                    holding anything.
  Remap buttons     F1 > Controls > Remap buttons...: pick an action, the
                    column (gamepad 1, gamepad 2, key 1, key 2) and press A,
                    then the new button or key (5 s; F1 or the gamepad's Back
                    cancels). A button already in use swaps with it.
                    "Reset to defaults" restores them. F1 and the gamepad's
                    Back button open the settings. You can choose others; one
                    always stays.
                    Rows named "Walking" or "Battle" count only there: X is
                    the map while you walk and Auto in a battle.
                    Buttons you changed yourself stay as they are.
                    "Gamepad 2" is one more button for the same action. Use it
                    for the back buttons of your controller, for example.
                    LB / RB (Q / E) show the other page.
                    Two gamepads can both play.
  Stick dead zone   F1 > Controls: 10 to 50 % (default 25 %).
  Fast-forward      hold Tab or the gamepad's right trigger; speed 2x, 3x
                    or 4x (sound muted meanwhile).

Controls
  Mouse / trackpad = touch (click, or hold and drag to walk on the field)
  Keyboard      arrows / WASD     move, menu cursor
                Return / Z        confirm (A)
                Esc / X           cancel, back; on the field: open the menu (B)
                C                 the map (walking), Auto (battle), secondary
                                  action in menus (X)
                V                 next hero (battle)
                R                 random battles off / on (walking)
                Q / E             previous / next character (L / R); walking:
                                  mini map off / on, the map; battle: one /
                                  all targets
                F1                settings
                Alt+Enter, Cmd+Ctrl+F or the green window button: fullscreen
                (F11 belongs to macOS: Show Desktop)
                F12               screenshot into the data folder (screenshots/)
                Shift+Esc         quit (press twice within 2 seconds)
  Gamepad       d-pad / left stick move, A confirm, B cancel, Y menu (Y or B
                closes it again), X secondary, L1 / R1 previous / next character
                (shops: Buy / Sell; Item and Save lists: one screen up /
                down), Start = menu / cancel
                (shops: Equipment; Item menu: Organize), Back = settings.
  Walking       X or RB = the map (X gets off the airship), hold B = sprint,
                LB = mini map off / on, press the right stick = random
                battles off / on.
  Battle        X (keyboard C) = Auto on / off, Y (V) = next hero,
                LB or RB (Q or E) = one / all targets; in the item and
                magic lists one screen up / down,
                Start (Backspace) = pause,
                hold L + R (keyboard Q + E) = escape (not from bosses or
                story battles). Sprint: hold Shift / B.
                Fast-forward: Tab / the right trigger (hold, or toggle in
                the settings).
  On screens the game made for touch only (battle commands, title, dialogs,
  config ...) a light frame shows what A will press; move it with the d-pad.
  Name entry: a page of letters opens. With a gamepad A types, B or X deletes,
  LB / RB show more letters and Start accepts. On a keyboard just type: Tab
  shows more letters, Enter accepts.
  The game pauses while its window is in the background (a setting).

Credits and licences: see THIRD-PARTY.txt. Final Fantasy Dimensions is (c)
Square Enix; this project is not affiliated with Square Enix.
