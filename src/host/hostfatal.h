/* What the player reads when the game cannot start or has to stop (Fable B3 / D3): both window hosts, both engines. The text always goes to
 * the log first (stderr, drained to last-run.txt on Windows); FFD_NO_DIALOGS keeps the box away (tests). */
#pragma once
#include <SDL3/SDL.h>
void host_errors_init(void);                /* first thing in a window host: rt_error_hook + rt_fatal_hook (src/runtime/saves.h) */
void host_errors_window(SDL_Window *win);   /* the game window: the parent of the boxes */
/* the start failed: text = one plain sentence or two for the player, detail = the technical reason ("" = none). Returns 1 (the exit code) */
int host_start_failed(const char *text, const char *detail);
/* the main loop, once a frame: a FATAL on another thread is shown here (a box belongs to the main thread), then the process ends */
void host_fatal_poll(void);
#ifdef __APPLE__
#define HOST_NO_GPU "No usable graphics driver was found. The game needs a Mac with Metal."
#elif defined(_WIN32)
#define HOST_NO_GPU "No usable graphics driver was found. The game needs Direct3D 12: update the graphics driver, then start the game again."
#else
#define HOST_NO_GPU "No usable graphics driver was found. The game needs Vulkan: update the graphics driver, then start the game again."
#endif
#define HOST_NO_DISPLAY "The game could not open a window on this system."
#define HOST_BAD_FILES "The game's files could not be loaded. They may be damaged or incomplete: import them again."
