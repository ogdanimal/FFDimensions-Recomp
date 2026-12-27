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
/* datadir_ready also looks at the files from now on (Fable D2 / F5): the engine library is the pinned one, the archive is whole. A truncated or
 * swapped file ran hundreds of hooks on the wrong code; now that version counts as not imported and the import page comes up */
void import_check_install(void);
int import_prepare(char *lib, char *obb, char *raw, size_t n);
#ifdef __ANDROID__  /* its first run has no pixel-asset page (the Java dialogs); F1 > Game turns the mode on itself */
static inline int import_pixel_added(void) { return 0; }
static inline unsigned import_own_kinds(unsigned *moved) { *moved = 0; return 0; }
static inline void import_look_page(int (*page)(int added)) { (void)page; }
#else
int import_pixel_added(void);
unsigned import_own_kinds(unsigned *moved);  /* ... and the player's own pictures it had (settings_own_import) */
/* the first run's look page, the host's: called after a pixel art import that added pictures, before the game starts (added: import_pixel_added).
 * It returns 0 = start the game (it has written the settings), -1 = the window was closed, -2 = Back */
void import_look_page(int (*page)(int added));  /* the first run also imported the 2010 pixel art: Pixel mode is to be on */
#endif

/* RecompLauncher prepare step (`ffd --rl-import --game=GAME_DIR [--v113=V113_DIR]`, or the folders as plain arguments,
 * docs/orch/RECOMPLAUNCHER-PLAN.md): imports every complete version in each folder into the data folder with no window and no dialog; stdout
 * gets "progress <0..1> <text>" lines, then exit 0, or a "wrong-input game|v113 <reason>" line and exit 1 (2 = the data folder could not be
 * opened). GAME_DIR must hold version 1.2.0 (a 1.1.3 in it is imported too). A version that is already imported and ready is not imported
 * again, so a folder may be left out then ("progress 1 Already set up" when nothing was imported), unless an older importer generation made
 * that import (config.txt import_gen=, import.c IMPORT_GEN) and its folder is given: then it is imported again once (v0.5.0: the icon). */
int import_rl(const char *game_dir, const char *v113_dir);
int import_judge(int n, char **path);  /* test builds only: `ffd --import-judge FILE...`, the contents check on many files in one start (import.c) */

/* F1 "Import game files..." (FFD_WITH_V113 builds): folder picker, then the import of every version in it except `running` (a ffd_ver_t). */
void import_more(int running);

/* F1 "Import save..." / "Export save..." (v0.1.2, #4): a file picker / save dialog; 0 done, -1 not (msg says why, or what was done) */
int import_save_file(char *msg, size_t mn);
int export_save_file(char *msg, size_t mn);
int run_file_io(int write, const char *name, unsigned char *b, size_t *n, char *msg, size_t mn);  /* one run of Dimensional Rifts as a file (import.c) */
