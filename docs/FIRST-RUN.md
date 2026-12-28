# First-run screens (desktop since v0.6.0; the pixel art pages also on Android since v0.8.0)

The owner's request of 12-16: in place of the system's message boxes, the app's own window in the look of a classic blue game window, with short texts and
the title music from the player's files. Windows, Linux and macOS share it. Android keeps its own dialogs for the game's files and shows the pixel art pages over the title.

- `src/host/bluepage.c`: the pages (window, hand, buttons, key line, progress bar), drawn in software into a host canvas. No art files.
- `src/host/firstrun.c`: the window and its input (mouse, keyboard, gamepad; the key line shows what was used last). No GPU device exists yet, so it
  draws into the window's surface. If the window cannot open, import.c falls back to the message boxes.
- Full screen (0.9.3.1): F11, Alt+Enter (the Mac: Alt+Enter, its own Cmd+Ctrl+F or the green button) or the pad's Y on every page; the key line says so. The game goes on the same way and settings.ini keeps it
  (main_sdl.c `setup_window_kept`), the window's size too. The window opens in the largest of the game's sizes that leaves some desktop around it, or as
  settings.ini has it from an earlier start. On Linux it leaves full screen while a file window or the browser is there (`fr_step_back`).
- Into the game: the window stays (`fr_leave`) and becomes the game's own (`fr_take`; 1.1.3 gets it through `launcher_opening`), so its last page stands until
  the game's first picture. Wayland: a new window, the old one closes at that picture. The Mac: a new window, as before.
- `src/host/import.c` `first_run()`: Welcome, (what is missing), Importing, then `first_run_ready`: Your game is ready and the pixel art pages.
- `src/host/artflow.c`: the pixel art pages as one flow, for the first start and for the settings (settings_ui.c draws them over the game's picture). The import runs on a
  thread of its own; only the main thread draws pages and reads events. Closing the window cancels a running download; an import finishes first. The download's pages are there only when the build has an address (`packsrc.c`); `FFD_TEST_PACK="<page> <size> <sha256> <sha256 of Pack.txt>"` shows them in a
  build with test hooks, `FFD_TEST_NO_BROWSER=1` opens no browser.
- `src/host/titlemusic.c`: the title theme, `snd0_1.dat` of the main.obb that the import has just unpacked and verified, decoded by stb_vorbis with the
  file's own loop points. It starts when the OBB is in place, fades in over 1.5 s and follows the volume setting; `--mute` and scripted clocks keep
  it silent. When the game starts the same track, `audio_title_watch` (runtime/imports_sl.c) recognises it by its first second, mixes that player
  silently and reports its volume; our stream follows it until the game stops it. With 1.1.3 as the only version it fades out before that engine starts.

## One .apks file (issue #11)

"Choose .apks file" next to "Choose folder"; an .apks file directly in a chosen folder counts too, and F1 > Saves & Data > Import game files asks which.
`src/host/import_apks.inc`: the export of a backup app is a zip with the game's split APKs in it.

- The parts are unpacked to `<data folder>/import-apks-tmp`, each known by its SHA-256 only, then imported from there like a folder. The folder is
  removed afterwards. It needs about 420 MB free for a moment.
- Limits: 32 APKs, 400 MiB a part, 1 GiB in all. No name from the file becomes a path. A part's name only says which one is wrong or damaged.
- 1.1.3 works if one file holds its APK and its .obb.
- Android (M 12-22): the picker takes it like the separate files; it is known by what is in it, not by its name (`android_apks` in import.c). A file
  of the device is read where it is; one that can only be read from start to end (a cloud app) is copied first. Compressed parts are unpacked in
  pieces with the system's zlib: about 150 MB of memory for the whole app, 220 MB of free space for the parts while it runs. TEST:
  FFD_TEST_APKS_PIPE=1 = the copy path.
- Test: `tools/smoke/apks-import.sh`, archives made up from your own files.

## Tests

Scripted, with real SDL events, in a hidden window (`FFD_HIDDEN_WINDOW=1`); also in release builds:

- `FFD_FR_SCRIPT="shot:a.bmp;key:Return;pad:south;click:900,750;size:800x600;wait:500;close"`: the steps; each page takes the next ones (click in the
  units of a 1920x1080 page). With it set, no system dialog ever opens. The last step must be a `key:Return` for "Start game": without it the last page waits for ever.
- `FFD_PICK_FOLDER="dir1||dir2"`: the answers of the folder picker, separated by `|`; an empty one = cancelled.
- `FFD_FR_PROGRESS_SHOT=file.bmp`, `FFD_FR_QUIT_AT=60` (Esc at 60 %), `FFD_FR_SIZE=WxH`.
- `FFD_FR_QUIT_EVENT=1`: the window's close button instead of Esc; `=2`: on the download's page. `FFD_FR_CANCEL_AT=30`: Cancel at 30 %.
- A release build refuses "Get the pixel art" in every scripted run. In a build with test hooks two presses right after each other work in a script; `FFD_TEST_DOUBLE=1` turns the
  guard against a double tap on there as well.
- Sound without a speaker: `SDL_AUDIO_DRIVER=disk SDL_AUDIO_DISK_OUTPUT_FILE=out.raw`.
