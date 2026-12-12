/* First-run import of the user's own game files (app mode: no positional arguments).
 * Finds or builds the per-user data folder (FFD_DATA_DIR, else SDL_GetPrefPath), and if it holds no
 * verified game files yet, asks for the folder with the five Google Play splits of FFD 1.2.0, verifies
 * them against the pinned SHA-256 list (config/ffd-1.2.0*.sha256) and extracts the engine library, main.obb
 * and res/raw there. FFD_IMPORT_DIR=<folder> skips the folder dialog (tests).
 * Call after SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS). Returns 0 and fills the paths for game_load(),
 * or nonzero when the user quit. Also calls game_set_data_dir() so saves live in the data folder. */
#pragma once
#include <stddef.h>

/* Builds with the 1.1.3 engine (FFD_WITH_V113) import every complete version in the folder (D2a) and return 3 when the user is to play 1.1.3
 * (it was the only version imported, or chosen in the one-time question after the second version arrived, D1b): main then hands over to
 * launcher_app(). */
int import_prepare(char *lib, char *obb, char *raw, size_t n);

/* F1 "Import game files..." (FFD_WITH_V113 builds): folder picker, then the import of every version in it except `running` (a ffd_ver_t). */
void import_more(int running);
