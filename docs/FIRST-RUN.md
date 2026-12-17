# First-run screens (v0.6.0, desktop)

The owner's request of 12-16: in place of the system's message boxes, the app's own window in the look of a classic blue game window, with short texts and
the title music from the player's files. Windows, Linux and macOS share it; Android keeps its own dialogs.

- `src/host/bluepage.c`: the pages (window, hand, buttons, key line, progress bar), drawn in software into a host canvas. No art files.
- `src/host/firstrun.c`: the window and its input (mouse, keyboard, gamepad; the key line shows what was used last). No GPU device exists yet, so it
  draws into the window's surface. If the window cannot open, import.c falls back to the message boxes.
- `src/host/import.c` `first_run()`: Welcome, (what is missing), Importing, Your game is ready, and from there the pixel assets (`first_run_pixel`;
  page texts in `pix2010_page`, shared with F1 > Game, where settings_ui.c draws them over the game's picture).
- `src/host/titlemusic.c`: the title theme, `snd0_1.dat` of the main.obb that the import has just unpacked and verified, decoded by stb_vorbis with the
  file's own loop points. It starts when the OBB is in place, fades in over 1.5 s and follows the volume setting; `--mute` and scripted clocks keep
  it silent. When the game starts the same track, `audio_title_watch` (runtime/imports_sl.c) recognises it by its first second, mixes that player
  silently and reports its volume; our stream follows it until the game stops it. With 1.1.3 as the only version it fades out before that engine starts.

## Tests

Scripted, with real SDL events, in a hidden window (`FFD_HIDDEN_WINDOW=1`); also in release builds:

- `FFD_FR_SCRIPT="shot:a.bmp;key:Return;pad:south;click:900,750;size:800x600;wait:500;close"`: the steps; each page takes the next ones (click in the
  units of a 1920x1080 page). With it set, no system dialog ever opens.
- `FFD_PICK_FOLDER="dir1||dir2"`: the answers of the folder picker, separated by `|`; an empty one = cancelled.
- `FFD_FR_PROGRESS_SHOT=file.bmp`, `FFD_FR_QUIT_AT=60` (Esc at 60 %), `FFD_FR_SIZE=WxH`.
- Sound without a speaker: `SDL_AUDIO_DRIVER=disk SDL_AUDIO_DISK_OUTPUT_FILE=out.raw`.
