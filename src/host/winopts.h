/* Window options shared by the window hosts (1.2.0 main_sdl.c, 1.1.3 src/v113/main_win.c): window mode / size / vsync / the
 * settings menu's size list, F11 fullscreen toggle, keyboard -> menu buttons. SDL only; engine-free. */
#pragma once
#include <SDL3/SDL.h>

void winopts_init(SDL_Window *win);        /* after settings_load: remembers the window and the last fullscreen mode */
void winopts_apply_window(void);           /* g_settings.window_mode / width / height changed */
void winopts_taken(int w, int h);  /* after winopts_init with the first run's window (firstrun.h fr_take), in place of winopts_apply_window */
int winopts_fit_window(const char *why);   /* windowed: shrink / move the window inside the usable area (winfit.h); 1 = moved */
void winopts_fit_poll(void);               /* every frame: runs a fit held back while a mouse button was down (a drag) */
void winopts_apply_vsync(void);            /* FFD_NO_VSYNC=1 wins */
/* v0.5.0 frame rate (Settings > Display > Frame rate): the host presents at the chosen rate; the logic stays 30 per second and motion
 * smoothing fills the frames between */
float winopts_pixel_density(void);         /* the window's drawable pixels per window unit; 0 = unknown */
float winopts_display_hz(void);            /* the window's display refresh (Android: the current mode), 0 = unknown */
int winopts_display_rates(int out[], int max);  /* the rates this display can run (Android: its modes; desktop: the current one), Hz */
float winopts_frame_hz(void);              /* the rate the host aims at: the setting, the display's for "Display rate" / above it */
/* a rate that runs even on this display: the refreshes each picture stays (120 Hz: 120 -> 1, 60 -> 2, 40 -> 3, 30 -> 4), 0 = it cannot run even, or
 * the display's rate is unknown. rate 0 = Display rate: 1. By the display's real rate (119.88 Hz: 60 -> 2), within 1 %, up to 8 refreshes.
 * Android: for the mode the system is asked for with that rate; when the system refuses it, by the mode there is */
int winopts_rate_every(int rate);
float winopts_held_hz(void);               /* Android: the rate the screen stays at although the app asked for another mode; 0 = it was not refused */
void winopts_frame_wait(void);             /* after each presented frame: the limiter (nothing when the Fifo present already paces) */
void winopts_frame_reset(void);            /* after a pause: start a new deadline (no catch-up) */
int winopts_sizes(int out[][2], int max);  /* settings_host_t.sizes */
void winopts_note_size(void);              /* remember a size the user dragged the window to (windowed, not maximised) */
void winopts_toggle_fullscreen(void);      /* F11 / Alt+Enter: window <-> last fullscreen mode, saved */
int winopts_button_of_scancode(SDL_Scancode sc);  /* PB_* of a keyboard key (arrows / WASD, Enter / Z = A, Esc / X = B, ...), -1 none */
void winopts_system_fullscreen(int entered);  /* macOS SDL_EVENT_WINDOW_ENTER / LEAVE_FULLSCREEN: follow a change made by the system */
int winopts_button_of_name(const char *name);  /* PB_* of a script key name, -1 none */
int winopts_stick2_of_scancode(int sdl_scancode);  /* I J K L = right stick up / left / down / right as PB_UP..PB_RIGHT (world-map viewer pan), -1 none */
void winopts_pad_stick(unsigned which, int axis_y, float v, float *x, float *y);  /* per-pad left stick; *x, *y = the one pushed furthest */
int winopts_pad_trigger(unsigned which, int t, int value);  /* per-pad trigger as a button: the any-pad state when it changed, else -1 */
int winopts_pad_release(unsigned which);
/* Scripted test runs (--frames N, FFD_VIRTUAL_PAD, FFD_HIDDEN_WINDOW) open only virtual pads: the owner plays other games with a real controller
 * on the test machine, and a test run must not react to it (ORCH 12-13). A normal start opens every pad, as before. */
void winopts_safe_insets(int win_w, int win_h);  /* every frame before the render: g_ws_hint_inset, g_ws_side_inset (drawing pixels) */
void winopts_set_scripted(int on);
int winopts_scripted(void);  /* 1 = such a run; it also has a clipboard of its own (settings_folly.inc fp_clip_*) */
int winopts_pad_stick2(void);  /* 0 = the pad in use has no right stick */
int winopts_pad_allowed(SDL_JoystickID id);  /* 0 = leave this pad closed (a real pad in a scripted run; logged once per pad) */  /* a removed pad: its slot freed; returns the triggers (1 left, 2 right) it released */
int winopts_quit_chord(uint64_t ms, int repeat);  /* Shift+Esc: 1 = the second press within 2 s (quit) */
void winopts_pad_used(SDL_JoystickID id);  /* a button or stick of it was used */
int winopts_button_of_pad(int sdl_gamepad_button);  /* PB_* of an SDL_GAMEPAD_BUTTON_*, -1 none (d-pad, A/B/X/Y, shoulders, Start) */
/* a stick as four d-pad buttons with hysteresis (0.6 on / 0.35 off); on[4] = the caller's held state (up down left right) */
void winopts_stick_as_dpad(float x, float y, int on[4], void (*button)(int pb, int down, void *user), void *user);
void winopts_stick_held(float x, float y, int on[4]);  /* a page opened while the stick is pushed (the party walks): that push counts as made, only the next one moves something */
