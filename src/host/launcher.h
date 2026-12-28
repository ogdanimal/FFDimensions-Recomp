/* All-in-one launcher (docs/LAUNCHER.md sections 6 + 12): which game engine this process runs. Builds with FFD_WITH_V113 (macOS for now)
 * link the 1.1.3 engine object (src/v113/CMakeLists.txt target ffd113engine); elsewhere every call here returns -1 (= run 1.2.0). */
#pragma once
#include "datadir.h"

/* Command-line forms, checked first in main(): `ffd --v113 <lib> <obb> <raw> ...` (the 1.1.3 window host, ffd113-win's arguments),
 * `ffd --v113-headless ...` (ffd113-proto's), or the executable started under the name ffd113-win / ffd113-proto (a symlink).
 * Returns the engine's exit code, or -1 = not a 1.1.3 command line. */
int launcher_cli(int argc, char **argv);

/* D1: the version an app-mode start (no game paths on the command line) plays. FFD_GAME_VERSION=1.2.0|1.1.3 forces one (tests); else the
 * only ready version; both ready = last_version in config.txt (default D4, datadir.c); none = 1.2.0 (its import runs). */
ffd_ver_t launcher_choose(void);

/* App mode: when launcher_choose() picks 1.1.3, run its window host with the data folder's v113/ paths (saves v113/files, the shared
 * settings.ini) and the given options passed through; returns its exit code. -1 = play 1.2.0 in this process. When the engine cannot be loaded the
 * player is asked: quit (1), or 1.2.0 (-1; in a run its normal game, datadir_run_aside). */
int launcher_app(int argc, char **argv);
/* 0.9.3.1, before launcher_app: the first run's window is still on the screen. win: 1.1.3 takes it as its own; NULL: it makes
 * one and calls shown() when that one has its first picture */
void launcher_opening(void *win, void (*shown)(void));
