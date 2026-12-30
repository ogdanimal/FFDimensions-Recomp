/* The two functions of the 1.1.3 engine (libffd113.so, ffd113.dll) that the launcher can't do without. launcher.c loads them by these names, and a new version's own
 * check before an update (update_linux.c, update_win.c) asks for the same two: a package that passes the check can also be started */
#pragma once
#define ENGINE113_MAIN "ffd113_main"
#define ENGINE113_SET_IMPORT "ffd113_set_import"
