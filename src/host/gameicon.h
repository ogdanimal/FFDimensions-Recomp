/* The game's own window icon (owner 12-15): ic_launcher.png from the player's own APK (never shipped with this project: Square Enix art).
 * The import (import.c) extracts it into <version>/game/ic_launcher.png, checked against its SHA-256: 1.2.0 from split_config.xhdpi.apk
 * when that split is in the import folder (res/drawable-xhdpi-v4/ic_launcher.png, 72 x 72), 1.1.3 from its APK (the same path).
 * gameicon_apply sets it on a window (SDL_SetWindowIcon: Windows taskbar / Alt+Tab, Linux, and on macOS the Dock icon, which SDL's
 * Cocoa backend sets from the window icon); no icon file in the data folder = the window keeps its default icon. */
#pragma once
#include <SDL3/SDL.h>

#define GAMEICON_FILE "ic_launcher.png"
#define GAMEICON_ENTRY "res/drawable-xhdpi-v4/ic_launcher.png"
#define GAMEICON_SHA_120 "541ce2cd83127d2657bc888cfa776ee5751deb0629bcdb732af6d2cf6d2fbfdc"  /* split_config.xhdpi.apk of 1.2.0 */
#define GAMEICON_SHA_113 "4d052af6455f09600c6b2b022893495e8954852d505dccfacd2bf8481454b8aa"  /* the 1.1.3 APK */

/* ver: the ffd_ver_t being played; its icon, else the other version's (they show the same picture). 1 = set, 0 = none found.
 * Android (owner 12-15; no runtime launcher icon there): the recents / task-switcher icon (FfdActivity.setGameIcon: setTaskDescription), and
 * after an import that brought the icon, a one-time offer of a home-screen shortcut with it (marker file <data folder>/.shortcut-offered). */
int gameicon_apply(SDL_Window *win, int ver);
/* the icon file of ver (else the other version's) into out; 0 = none */
int gameicon_path(int ver, char *out, size_t n);
/* import.c: this run's import wrote the icon (Android: gameicon_apply then offers the shortcut once) */
void gameicon_imported(void);
/* Android: ask the launcher to pin a home-screen shortcut with the game's icon (the user confirms in the system dialog). 1 = asked */
int gameicon_shortcut(int ver);
