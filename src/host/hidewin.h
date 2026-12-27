/* FFD_HIDDEN_WINDOW=1 (tests): nothing of the program comes onto the screen (hidewin.c). Owner 12-26: a test's window came to the front and took the
 * keyboard. Every file that makes, shows, raises, minimises or maximises a window, or asks the system for a box, a dialog or a browser, includes this
 * after SDL's header: the calls below go through hidewin.c (tools/ci/hidewin-check.sh looks for calls that don't). Without the variable each is SDL's own */
#pragma once
#include <SDL3/SDL.h>

int hidewin_on(void);
int hidewin_kept(const char *what);  /* 1 = hidden: the caller leaves it out (noted once in the log); for the calls that are not SDL's */
void hidewin_started(void);          /* after SDL_Init. macOS: a hidden run has no Dock icon and is never the app in front */
SDL_Window *hw_create(const char *title, int w, int h, SDL_WindowFlags flags);
bool hw_show(SDL_Window *w);
bool hw_raise(SDL_Window *w);
bool hw_restore(SDL_Window *w);
bool hw_minimize(SDL_Window *w);
bool hw_maximize(SDL_Window *w);
bool hw_fullscreen(SDL_Window *w, bool on);
bool hw_box(SDL_MessageBoxFlags flags, const char *title, const char *msg, SDL_Window *w);
bool hw_ask(const SDL_MessageBoxData *d, int *id);
bool hw_url(const char *url);
void hw_open_file(SDL_DialogFileCallback cb, void *u, SDL_Window *w, const SDL_DialogFileFilter *f, int n, const char *at, bool many);
void hw_save_file(SDL_DialogFileCallback cb, void *u, SDL_Window *w, const SDL_DialogFileFilter *f, int n, const char *at);
void hw_open_folder(SDL_DialogFileCallback cb, void *u, SDL_Window *w, const char *at, bool many);

#ifndef HIDEWIN_OWN
#define SDL_CreateWindow hw_create
#define SDL_ShowWindow hw_show
#define SDL_RaiseWindow hw_raise
#define SDL_RestoreWindow hw_restore
#define SDL_MinimizeWindow hw_minimize
#define SDL_MaximizeWindow hw_maximize
#define SDL_SetWindowFullscreen hw_fullscreen
#define SDL_ShowSimpleMessageBox hw_box
#define SDL_ShowMessageBox hw_ask
#define SDL_OpenURL hw_url
#define SDL_ShowOpenFileDialog hw_open_file
#define SDL_ShowSaveFileDialog hw_save_file
#define SDL_ShowOpenFolderDialog hw_open_folder
#endif
