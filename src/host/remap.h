/* Button / key remapping (owner 12-12, docs/FEATURES-0.1-M.md 2). Shared by both window hosts (main_sdl.c, v113/main_win.c),
 * the F1 menu (settings_ui.c, the "Remap buttons" page) and the glyphs (overlay.c).
 * Actions RM_UP..RM_Y are the game's PB_* buttons (same numbers); RM_MENU (the F1 menu), RM_FF (fast-forward hold) and RM_RUN (run hold)
 * are host actions. Each action has one gamepad button and up to two keyboard keys. F1 and the gamepad's Back / Select
 * button open the menu unless the player gives them another job; something always opens it (remap_keep_menu). Fixed: the Android back key opens it, keypad Enter is A, the left stick walks. */
#pragma once

enum { RM_UP, RM_DOWN, RM_LEFT, RM_RIGHT, RM_A, RM_B, RM_X, RM_L, RM_R, RM_START, RM_Y, RM_MENU, RM_FF, RM_RUN, RM_BASE,
       /* actions of one place only (owner 12-28; runtime/placebtn.c), two layers over the ones above: a button can have a job in each. X is "Map" while walking,
        * "Auto" in a battle and X everywhere else */
       RM_MAP = RM_BASE, RM_SPRINT, RM_MINIMAP, RM_RANDOM,  /* walking */
       RM_FIGHT, RM_AUTO = RM_FIGHT, RM_NEXT, RM_ALL,        /* battle: Auto, the next ready hero, one / all targets; RM_ALL also where the menu's magic page asks for the target */
       RM_COUNT };
/* gamepad "buttons": SDL_GAMEPAD_BUTTON_* (0..SDL_GAMEPAD_BUTTON_COUNT-1) plus the two triggers */
enum { RM_PAD_LT = 100, RM_PAD_RT = 101 };

extern int remap_pad[RM_COUNT];     /* -1 = none */
extern int remap_pad2[RM_COUNT];    /* a second button for the same action (owner 12-28: the back buttons), -1 = none */
extern int remap_key[RM_COUNT][2];  /* SDL_Scancode, 0 = none */

void remap_defaults(void);
int remap_action_of_key(int scancode);  /* RM_* bound to the key (fixed aliases included), -1 none */
/* Fable N14 (12-13): the Android on-screen pad's events carry this joystick id (touch_android.c); its drawn buttons mean what they say,
 * so they go through the default table, never the player's gamepad remap */
#define REMAP_TOUCH_PAD_ID 0x7ffff00du
int remap_default_action_of_pad(int button);  /* as remap_action_of_pad with the default table */
int remap_action_of_pad(int button);    /* RM_* bound to the pad button / RM_PAD_LT / RM_PAD_RT, -1 none (never one of a place) */
int remap_place_of_pad(int button, int fight, int defaults);  /* the walking (fight 0) or battle (1) action on it, -1 none; defaults: the default table (the on-screen pad) */
int remap_place_of_key(int scancode, int fight);
extern int remap_news;                  /* 1: this player's settings are from before the actions of one place, and the page "New default buttons" was not shown yet (settings.ini new_buttons) */
void remap_loaded(void);                /* after the last remap_parse: a file without a line for one of these actions gets it, and no button of the player's loses its job */
/* binds: the action's pad button (a clash swaps: the other action gets this one's old button) / key slot (a clash swaps too) */
int remap_bind_pad(int action, int slot, int button);  /* slot 0, 1; slot 1 with the button that is in it already: empty again */
int remap_bind_key(int action, int slot, int scancode);
/* after a bind (they do it themselves) and after the last remap_parse: if no key / no gamepad button opens the settings, F1 / Back does again.
 * All three return what was put back: RM_KEPT_*, 0 = nothing */
enum { RM_KEPT_KEY = 1, RM_KEPT_PAD = 2, RM_REFUSED = 4 /* an action of a place on a button that is needed there (directions, A, Menu; battle: B): nothing was changed */ };
int remap_keep_menu(void);

/* settings.ini: pad_<action>=<button name>[,<button name>], key_<action>=<key>[,<key>] (SDL key names); names are the action ids below */
const char *remap_action_id(int action);    /* "up", "a", "menu", "ff", "run", ... */
const char *remap_action_label(int action); /* "A (OK)", "Fast-forward (hold)", ... for the remap page */
int remap_parse(const char *k, const char *v);  /* 1 = a pad_* / key_* line, taken */
void remap_write(void *file);                   /* FILE*: the [controls] lines */
const char *remap_pad_name(int button);     /* "south", "lb", "lt", ... ("" none) */
const char *remap_key_name(int scancode);   /* SDL's name ("Return", "Left Shift"; "" none) */
void remap_set_key_names(const char *(*name)(int scancode), int (*from)(const char *name));  /* the window host, before settings_load */

/* glyphs (overlay.c): OVG_* of the physical pad button that plays a game-button glyph OVG_A..OVG_ZR / START / SELECT, and the keyboard
 * key name for it (NULL = keep the default label) */
int remap_glyph_pad(int ovg);
const char *remap_pad_label(int button, int style);  /* what the player calls it: "View", "Share", "-"; style CTRLUI_* */
/* 1 = no button but a touch sensor on a stick or a grip: SDL gives those of Valve's pads (Steam Deck, the Steam Controller of 2025) and of HORI's for Steam as buttons that
 * are down as long as a thumb or a hand lies on them (owner, 0.9.7: "Look for updates?" took no press) */
int remap_pad_touch(int vendor, int product, int button);
int remap_pad_page(int vendor, int product, int button);  /* 1 = a press of it does something on a page of ours: a button with a job, no sensor */
int remap_pad_touch_used(int button);                /* remap_pad_touch for the gamepad in use */
void remap_pad_used(int vendor, int product);        /* the gamepad in use: what its back buttons are called */
const char *remap_pad_short(int button);             /* for the prompt lines, where a button has no sign of its own: "R4", "P1", "Back 1" */
const char *remap_menu_key(void);                   /* what opens the settings now: "F1" (Mac: "fn + F1"), another key, "" */
const char *remap_menu_pad(int style);              /* .. "View", another button, "" */
int remap_pad_ovg(int button);  /* OVG_* drawing a physical pad button, -1 none (paddles, guide, ...) */
const char *remap_glyph_key(int ovg);
const char *remap_dir_key(int dir);  /* PB_UP .. PB_RIGHT on the keyboard: NULL = its arrow key does it, else the name of the key the player gave it */

/* stick dead zone, percent 10..50 (default 25): walking and the stick as a d-pad in menus */
extern int remap_deadzone_pct;
