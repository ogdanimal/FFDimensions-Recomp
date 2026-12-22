/* The window's WebGPU surface for both window hosts (1.2.0 main_sdl.c, 1.1.3 src/v113/main_win.c): Metal layer (macOS), ANativeWindow
 * (Android, with the background / foreground lifecycle), HWND (Windows), Xlib / Wayland (Linux). Moved from main_sdl.c 12-10 (launcher item 4
 * Android: the 1.1.3 host needs the same code). */
#pragma once
#include <SDL3/SDL.h>

/* Creates the surface source for `win` and calls gl1_gpu_init. Android: also installs the lifecycle watcher, which drops the surface and
 * calls on_background() when the app goes to the background and makes a new surface and calls on_foreground() when it comes back.
 * 0 ok, else a message on stderr. */
int gpu_surface_init(SDL_Window *win, void (*on_background)(void), void (*on_foreground)(void));
int gpu_surface_background(void);  /* Android: 1 between the two lifecycle events (the game loop pauses), else 0 */
void gpu_surface_shutdown(void);   /* macOS: destroys the Metal view (after gl1 is done with it) */
#ifdef __ANDROID__
/* The native window is about to go (UI thread): waits for the frame that uses it, at most ms; 1 = done. set_gone: the 1.1.3 module's own */
int gpu_surface_window_gone(int ms);
void gpu_surface_set_gone(int (*fn)(int ms));
#endif
