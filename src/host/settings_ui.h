/* Host settings menu (window host): opened with F1 or the gamepad's Back/View button, drawn over the paused game with
 * gl1_overlay_rgba; keyboard, gamepad and mouse. SDL-free: main_sdl.c feeds it buttons (PB_*), clicks and the
 * platform callbacks below. docs/NOTES.md "Settings". */
#pragma once
#include "overlay.h"
#include <stddef.h>
#include <stdint.h>
#include "../runtime/fourjob.h"  /* folly_state_t */
/* owner 12-20 (A): the window rows' saved pictures (savedpics.c win_frames, settings_winprev.inc) */
int settings_win_canon(int battle, int combo, int dw, int dh);  /* the first combination that looks the same as combo here */
void settings_win_values(int battle, int combo);                 /* the engines' values for combo (-1: the settings' own) */
void settings_win_key(char *out, size_t n);
void settings_talk_key(char *out, size_t n);  /* added to it for a dialog picture (settings_winprev.inc) */
void settings_ui_from_pad(void);  /* the pad opens the menu now: in the controller look (before settings_ui_open) */
void settings_ui_menu_button(uint64_t ms);  /* Select / F1 while the menu is open: closes it; on the Remap page one level back */
void settings_ui_back(uint64_t ms);  /* Android Back / the menu handle: one level up (the menu's B), then close */                      /* look, Picture size, Widescreen */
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
    int (*run_file)(int write, const char *name, unsigned char *b, size_t *n, char *msg, size_t mn);  /* a run as a file: the picker and the bytes (import.c run_file_io) */
    int (*display_rates)(int out[], int max);  /* v0.5.0 Frame rate row: the rates this display can run (Hz); NULL = no row */
    float (*display_hz)(void);        /* the display's current refresh (Hz), 0 unknown */
    int (*rate_every)(int rate);      /* how many refreshes one picture stays when that rate runs even here; 0 = uneven or unknown (winopts_rate_every) */
    float (*held_hz)(void);           /* the rate the screen stays at although another was asked for (winopts_held_hz); 0 = none */
    float (*pixel_density)(void);     /* the window's drawable pixels per window unit (2 on a Retina display), 0 unknown */
    int (*game_helper)(int kind);     /* owner 12-12 cheats (HELPER_*): 1 done, 0 not now (only on the field, nothing else running), -1 failed */
    int (*title_state)(void);         /* back to the title screen: TITLE_* of runtime/rewards.h; NULL = not offered */
    void (*title_go)(void);           /* asked for: done before the next step of the game, if it still can */
    void (*lang_live)(int code);      /* W 12-20: the language live (applied at the next quiet moment on the field); NULL = restart */
    int (*lang_now)(void);            /* the language in the game now; -2 = a change waits for a quiet moment */
    int (*folly_state)(folly_state_t *st);  /* 1 = filled */
} settings_host_t;
enum { HELPER_REFILL, HELPER_ADD_GIL };
enum {
    SHF_NO_CONTROLLER = 1,  /* no controller UI: hide the Controller look and Button icons rows (1.1.3) */
    SHF_WS_RESTART = 2,     /* widescreen hooks are installed at start: a change applies after a restart (1.1.3) */
};

void settings_ui_init(const settings_host_t *host, int boot_language);
void settings_ui_open(void);
int settings_ui_map_new(void);  /* 1, once: R opened the map page (the host then notes how the stick is held: winopts_stick_held) */
void settings_ui_newver(void);  /* right after settings_ui_open, on the title: the update's question or its page (updpages.h); closing it closes the menu */
void settings_ui_jobs(int hero);  /* right after settings_ui_open: "Job points", asked for on the game's Job page; leaving it closes the menu */
void settings_ui_rifts(void);  /* right after settings_ui_open: the pages of Dimensional Rifts; closing the first one closes the menu (rifts_title.h) */
void settings_ui_resume(int have, int quick_left);  /* the same way: "Where you were", "Quick Save (2 loads left)", "Back" (saves.h saves_resume_hook) */
const char *settings_ui_run_mode(const fj_settings_t *s);  /* "Dimensional Job Fiesta", ... */
/* "How should your game look?" (settings_look.inc), also while the menu is closed. FIRST import: Back and a look go on to the game. SETTINGS (the row "Customize..."
 * on the Pixel Mode page): both go back to that page. LIST: back from "Customize Pixel Mode", the hand on "Customize..."; where the page was opened from stays */
enum { LOOK_FROM_IMPORT, LOOK_FROM_SETTINGS, LOOK_FROM_LIST };
void settings_ui_look(int from);
void settings_ui_customize(void);  /* "Customize Pixel Mode"; its Back: settings_ui_look(LOOK_FROM_LIST) */
int settings_ui_save_file(const char *name, unsigned char *b, size_t *n, char *msg, size_t mn);  /* TEST: the picker of "Save as...", -1 without one */
void settings_ui_close(void);  /* saves the file */
int settings_ui_map_close(void);  /* 1 = the map page was up and is closed (settings_map.inc) */
void settings_ui_flush(void);  /* the app goes to the background: a choice that is not in the file yet is written */
int settings_ui_active(void);
int settings_ui_map(void);     /* what is open is the map page */
int settings_ui_opened(void);  /* how often the menu was opened in this run (savedpics: the Preview pictures are taken anew after that) */
int settings_ui_new_menu(void);  /* the new settings menu is on (its Preview uses the saved pictures) */
int settings_ui_peek(void);
int settings_ui_take_redraw(void);  /* the new menu: a value that changes the game picture changed (once; the host draws the game anew) */   /* the new menu: Y held = "hold to see the game" (no dim, no menu) */
void settings_ui_finger(int action, uint64_t id, float x, float y, int known);  /* each finger: 0 down, 1 move, 2 up (two of them on the map page); known: touchscreen.h */
void settings_ui_poll(void);   /* once per frame, also while it is closed */
void settings_ui_button(int pb, int down, uint64_t ms);  /* PB_* from a pad; directions auto-repeat */
void settings_ui_key(int pb, int down, uint64_t ms);     /* the same from the keyboard: the pages then show its keys */
int settings_ui_type_key(int key, int mod, int repeat);  /* SDL key-down, offered before the menu's own keys: 1 = taken by the menu's text box (a run code) */
void settings_ui_update(uint64_t ms);                    /* once per frame: repeats */
void settings_ui_pointer(float x, float y, int click);  /* window pixels; click = left button released */
void settings_ui_pointer_press(float x, float y, int down);  /* left button / finger down or up (before settings_ui_pointer) */
void settings_ui_stick2(float y);                        /* the right stick, up and down */
void settings_ui_stick2_key(int dir, int down);          /* its keys: PB_UP .. */
void settings_ui_wheel(float x, float y, float dy, uint64_t ms);  /* the mouse wheel / a trackpad at (x, y), dy as SDL's (> 0 up) */
void settings_ui_pointer_reset(void);                    /* the window changed size: next pointer event only notes */
void settings_ui_draw(int win_w, int win_h);
/* the "Remap buttons" page waits for a press (owner 12-12): the hosts offer it every pad button / key-down first; 1 = taken */
int settings_ui_capture_pad(int sdl_button_or_trigger);
int settings_ui_capture_key(int sdl_scancode);
/* the parts of the touch look for a page of our own (jobpage.c; settings_touch.inc): the backdrop over the whole canvas (x, y, w, h: a window that will lie on it), a window, a row (its label's cell and its
 * value's), a raised button on the window's colour (a tile), a button in a row, a pill, the small "i". state: 1 chosen (sunken), 2 held, 4 the Back arrow */
enum { TP_PAGE, TP_WINDOW, TP_ROW, TP_TILE, TP_BUTTON, TP_PILL, TP_INFO };
void settings_ui_touch(ov_canvas *c, float k, float ox, float oy, int part, float x, float y, float w, float h, int state);
const char *settings_ui_cat(int i);  /* the categories shown, by their number from 0; NULL = no more */
int settings_ui_cat_now(void);       /* the one that is open, as such a number */
void settings_ui_cat_go(int i);      /* opens it; -1 = "Quit the game" and its question */
void settings_ui_window(ov_canvas *c, float k, float ox, float oy, float x, float y, float w, float h);  /* a window in the player's menu style and colour (namepage.c) */
int settings_ui_window_solid(float k, float ox, float oy, float x, float y, float w, float h, dirty_box_t *o);  /* the pixels it covers for certain; 0 = none */
int settings_ui_window_key(void);                        /* another number = those windows look different */
