/* The update's last step on Linux (update_linux.c). Beside the program's folder GAME stand, only while an update is under way:
 *     GAME.update      the new version, unpacked; after the swap the old one: the way back
 *     GAME.update.txt  the note: from which version to which, how far it is, how often the new one was started without a sign of life
 * Both folders are swapped in one step of the file system, so GAME is a whole version at every moment. Then a small guard (this program, started from the
 * old folder) waits at a pipe whose other end the new version holds: "L" = it lives, the guard ends; "C" = closed properly, "X" = crashed. When the pipe
 * closes without L or C, the guard swaps back and becomes the old version again. No time limit, and it never ends the new one.
 * The player's own files in GAME (all that its files.txt does not name) are carried along after every swap, never over something */
#pragma once
#include "update.h"
void update_linux_word(char c);   /* "L", "C"; "X" from the crash handler: only write(). Nothing without a guard */
