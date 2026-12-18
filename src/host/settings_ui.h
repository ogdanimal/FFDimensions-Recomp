/* Host settings menu (window host): opened with F1 or the gamepad's Back/View button, drawn over the paused game with
 * gl1_overlay_rgba; keyboard, gamepad and mouse. SDL-free: main_sdl.c feeds it buttons (PB_*), clicks and the
 * platform callbacks below. docs/NOTES.md "Settings". */
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct {
    void (*apply_window)(void);  /* g_settings.window_mode / width / height changed */
    void (*apply_vsync)(void);
    void (*apply_volume)(void);
    void (*quit)(void);
    /* sizes the size row offers in the current window mode (window sizes that fit the display, or the display's
     * fullscreen modes); returns the count */
    int (*sizes)(int out[][2], int max);
    /* what the engine behind the host lacks (0 = everything, the 1.2.0 host): rows are hidden / noted accordingly */
    unsigned features;
    /* all-in-one launcher (docs/LAUNCHER.md D1): with choose_version set, a "Game version" row offers the versions of datadir.h (both imported);
     * running_version = the one playing now; a change calls choose_version (the host stores it as last_version) and takes effect at the next start */
    int running_version;
    void (*choose_version)(int v);
    int (*version_count)(void);       /* versions ready to play: the Game version row needs 2 */
    void (*import_files)(void);       /* "Import game files...": add a version (folder picker + import, the game paused) */
    int (*remove_version)(int v);     /* 0 = removed; -1 = not (the row says so, import= kept: Fable 1.8) */
    /* "Remove <other version> game files" (pressed twice; never the playing version, never saves) */
    int (*save_import)(char *msg, size_t mn);  /* v0.1.2 (#4) "Import save...": picker, checks, staged for the next start (import.c) */
    int (*save_export)(char *msg, size_t mn);  /* "Export save...": a save dialog, the current save.bin written there */
    int (*display_rates)(int out[], int max);  /* v0.5.0 Frame rate row: the rates this display can run (Hz); NULL = no row */
    float (*display_hz)(void);        /* the display's current refresh (Hz), 0 unknown */
    float (*pixel_density)(void);     /* the window's drawable pixels per window unit (2 on a Retina display), 0 unknown */
    int (*game_helper)(int kind);     /* owner 12-12 cheats (HELPER_*): 1 done, 0 not now (only on the field, nothing else running), -1 failed */
} settings_host_t;
enum { HELPER_REFILL, HELPER_ADD_GIL };
enum {
    SHF_NO_CONTROLLER = 1,  /* no controller UI: hide the Controller look and Button icons rows (1.1.3) */
    SHF_WS_RESTART = 2,     /* widescreen hooks are installed at start: a change applies after a restart (1.1.3) */
};

void settings_ui_init(const settings_host_t *host, int boot_language);
void settings_ui_open(void);
void settings_ui_close(void);  /* saves the file */
int settings_ui_active(void);
void settings_ui_poll(void);   /* once per frame, also while it is closed */
void settings_ui_button(int pb, int down, uint64_t ms);  /* PB_* from a pad; directions auto-repeat */
void settings_ui_key(int pb, int down, uint64_t ms);     /* the same from the keyboard: the pages then show its keys */
void settings_ui_update(uint64_t ms);                    /* once per frame: repeats */
void settings_ui_pointer(float x, float y, int click);  /* window pixels; click = left button released */
void settings_ui_pointer_reset(void);                    /* the window changed size: next pointer event only notes */
void settings_ui_draw(int win_w, int win_h);
/* the "Remap buttons" page waits for a press (owner 12-12): the hosts offer it every pad button / key-down first; 1 = taken */
int settings_ui_capture_pad(int sdl_button_or_trigger);
int settings_ui_capture_key(int sdl_scancode);
