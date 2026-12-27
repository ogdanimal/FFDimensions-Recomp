/* macOS: the game's window in front again after a system file dialog. SDL (3.x, SDL_cocoadialog.m ReactivateAfterDialog) makes the Dock active and then
 * our program, but no window of ours: with the pointer moved over the dialog the keyboard went nowhere until a click (M, 12-26). dialog_back(): right
 * after the dialog is done. Elsewhere nothing. */
#pragma once
#include <SDL3/SDL.h>
#include "hidewin.h"
static inline void dialog_back(void) {
#ifdef __APPLE__
    int n = 0;
    SDL_Window **w = SDL_GetWindows(&n);
    for (int i = 0; w && i < n; i++) if (!(SDL_GetWindowFlags(w[i]) & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED))) { SDL_RaiseWindow(w[i]); break; }
    SDL_free(w);
#endif
}
