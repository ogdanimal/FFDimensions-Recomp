/* First-run screens (owner 12-16, v0.6.0): the desktop app's own window with the pages of bluepage.h, in place of the system's message boxes while
 * the player's game files are imported. Mouse, keyboard and gamepad. Used by import.c; not on Android (its own screens). */
#pragma once
#include "bluepage.h"
typedef bp_page_t fr_page_t;

int fr_open(void);               /* 0 = the window is up (also when it already was); -1: use the system's message boxes */
void fr_close(void);
int fr_active(void);
/* "How should your game look?" with its three pictures and "Customize..." (lookpage.h, custpage.h): the look is set in g_settings, nothing is
 * written. 0 = "Start game", -1 = the window was closed, -2 = Back */
int fr_look(void);
int fr_box(const fr_page_t *p);  /* shows the page until a button is chosen: its index; -1 = the window was closed */
int fr_progress(const char *title, const char *phase, const char *note, int pct, const char *stop);  /* stop: "Quit" (Esc, B: 1), another word = a button with it
                                  * (2), NULL = only the window's close button: 1 */
void fr_idle(void);              /* while the system's folder picker is open: keeps the window painted, takes no input */
void *fr_window(void);           /* SDL_Window *, the folder picker's parent */
