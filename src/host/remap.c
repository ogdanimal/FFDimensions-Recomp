/* Button / key remapping (remap.h; owner 12-12, docs/FEATURES-0.1-M.md 2). */
#include "remap.h"
#include "overlay.h"
#include "../runtime/runtime.h"  /* PB_* */

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* strcasecmp without <strings.h> (absent on Windows) or SDL (ffd-headless links no SDL) */
static int rm_casecmp(const char *a, const char *b) {
    for (; *a && tolower((unsigned char)*a) == tolower((unsigned char)*b); a++, b++) {}
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

#define DEF_PAD {SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, \
    SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, \
    SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_BACK, RM_PAD_RT, RM_PAD_LT}
#define DEF_KEY {  /* today's pairs (winopts.c before 12-12) */ \
    {SDL_SCANCODE_UP, SDL_SCANCODE_W}, {SDL_SCANCODE_DOWN, SDL_SCANCODE_S}, {SDL_SCANCODE_LEFT, SDL_SCANCODE_A}, \
    {SDL_SCANCODE_RIGHT, SDL_SCANCODE_D}, {SDL_SCANCODE_RETURN, SDL_SCANCODE_Z}, {SDL_SCANCODE_ESCAPE, SDL_SCANCODE_X}, \
    {SDL_SCANCODE_C, 0}, {SDL_SCANCODE_Q, 0}, {SDL_SCANCODE_E, 0}, {SDL_SCANCODE_BACKSPACE, 0}, {SDL_SCANCODE_V, 0}, \
    {SDL_SCANCODE_F1, 0}, {SDL_SCANCODE_TAB, 0}, {SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT}}
/* the live tables start at the defaults: headless runs without a settings file never call remap_defaults */
int remap_pad[RM_COUNT] = DEF_PAD;
int remap_key[RM_COUNT][2] = DEF_KEY;
int remap_deadzone_pct = 25;
static const int k_def_pad[RM_COUNT] = DEF_PAD;
static const int k_def_key[RM_COUNT][2] = DEF_KEY;
_Static_assert(RM_UP == PB_UP && RM_A == PB_A && RM_Y == PB_Y && RM_START == PB_START && RM_MENU == PB_COUNT, "RM_* follow PB_*");
static const char *const k_id[RM_COUNT] = {"up", "down", "left", "right", "a", "b", "x", "l", "r", "start", "y", "menu", "ff", "run"};
static const char *const k_label[RM_COUNT] = {"Up", "Down", "Left", "Right", "A (OK)", "B (Back)", "X", "L", "R (Map)", "Start (Pause)",
                                              "Y", "Menu (F1)", "Fast-forward (hold)", "Sprint (hold)"};

void remap_defaults(void) {  /* buttons and keys; the dead zone is its own row (remap_deadzone_pct is reset by settings_load only) */
    memcpy(remap_pad, k_def_pad, sizeof remap_pad);
    memcpy(remap_key, k_def_key, sizeof remap_key);
}

int remap_action_of_key(int sc) {
    if (sc <= 0) return -1;
    for (int a = 0; a < RM_COUNT; a++)
        if (remap_key[a][0] == sc || remap_key[a][1] == sc) return a;
    if (sc == SDL_SCANCODE_AC_BACK) return RM_MENU;  /* fixed: the Android Back button opens / closes the settings (v0.1.2, issue #4) */
    if (sc == SDL_SCANCODE_KP_ENTER) return RM_A;
    if (sc == SDL_SCANCODE_F1) return RM_MENU;    /* F1 opens the menu unless the player gave it to another action (remap_keep_menu) */
    return -1;
}

int remap_default_action_of_pad(int b) {
    if (b < 0) return -1;
    for (int a = 0; a < RM_COUNT; a++)
        if (k_def_pad[a] == b) return a;
    if (b == SDL_GAMEPAD_BUTTON_BACK) return RM_MENU;
    return -1;
}

int remap_action_of_pad(int b) {
    if (b < 0) return -1;
    for (int a = 0; a < RM_COUNT; a++)
        if (remap_pad[a] == b) return a;
    if (b == SDL_GAMEPAD_BUTTON_BACK) return RM_MENU;  /* as F1 */
    return -1;
}

/* 0.9.3.1: the settings can always be opened, by the keyboard and by the gamepad, each on its own. If nothing in the player's table leads to them any
 * more, F1 / Back does it again and is taken from the action that had it; as long as something does, the player's choice stays untouched.
 * Asked of what a press does, not of the table: a key that Menu shares with an earlier action never reaches Menu, and F11 / F12 (full screen,
 * screenshot) are taken by the hosts before the table. The Android Back key is not counted: it is no key of a keyboard. */
int remap_keep_menu(void) {
    int did = 0, *m = remap_key[RM_MENU], ok = remap_action_of_key(SDL_SCANCODE_F1) == RM_MENU;
    for (int s = 0; s < 2; s++)
        ok |= m[s] != SDL_SCANCODE_F11 && m[s] != SDL_SCANCODE_F12 && m[s] != SDL_SCANCODE_AC_BACK && remap_action_of_key(m[s]) == RM_MENU;
    if (!ok) {
        for (int a = 0; a < RM_COUNT; a++)
            for (int s = 0; s < 2; s++) if (remap_key[a][s] == SDL_SCANCODE_F1) remap_key[a][s] = 0;
        m[0] = SDL_SCANCODE_F1; m[1] = 0;
        did |= RM_KEPT_KEY;
    }
    if (remap_action_of_pad(SDL_GAMEPAD_BUTTON_BACK) != RM_MENU && remap_action_of_pad(remap_pad[RM_MENU]) != RM_MENU) {
        for (int a = 0; a < RM_COUNT; a++) if (remap_pad[a] == SDL_GAMEPAD_BUTTON_BACK) remap_pad[a] = -1;
        remap_pad[RM_MENU] = SDL_GAMEPAD_BUTTON_BACK;
        did |= RM_KEPT_PAD;
    }
    return did;
}

int remap_bind_pad(int a, int b) {
    if (a < 0 || a >= RM_COUNT) return 0;
    for (int o = 0; o < RM_COUNT; o++)
        if (o != a && remap_pad[o] == b) remap_pad[o] = remap_pad[a];  /* swap: no action is left without a button */
    remap_pad[a] = b;
    return remap_keep_menu();
}

int remap_bind_key(int a, int slot, int sc) {
    if (a < 0 || a >= RM_COUNT || slot < 0 || slot > 1) return 0;
    for (int o = 0; o < RM_COUNT; o++)
        for (int s = 0; s < 2; s++)
            if ((o != a || s != slot) && remap_key[o][s] == sc && sc) remap_key[o][s] = remap_key[a][slot];
    remap_key[a][slot] = sc;
    return remap_keep_menu();
}

const char *remap_action_id(int a) { return a >= 0 && a < RM_COUNT ? k_id[a] : ""; }
const char *remap_action_label(int a) { return a >= 0 && a < RM_COUNT ? k_label[a] : ""; }

static const struct { int b; const char *n; } k_pad_names[] = {
    {SDL_GAMEPAD_BUTTON_SOUTH, "south"}, {SDL_GAMEPAD_BUTTON_EAST, "east"}, {SDL_GAMEPAD_BUTTON_WEST, "west"},
    {SDL_GAMEPAD_BUTTON_NORTH, "north"}, {SDL_GAMEPAD_BUTTON_BACK, "back"}, {SDL_GAMEPAD_BUTTON_START, "start"},
    {SDL_GAMEPAD_BUTTON_LEFT_STICK, "lstick"}, {SDL_GAMEPAD_BUTTON_RIGHT_STICK, "rstick"}, {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, "lb"},
    {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, "rb"}, {SDL_GAMEPAD_BUTTON_DPAD_UP, "dpup"}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN, "dpdown"},
    {SDL_GAMEPAD_BUTTON_DPAD_LEFT, "dpleft"}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, "dpright"}, {SDL_GAMEPAD_BUTTON_MISC1, "misc1"},
    {SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1, "paddle1"}, {SDL_GAMEPAD_BUTTON_LEFT_PADDLE1, "paddle2"}, {SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2, "paddle3"},
    {SDL_GAMEPAD_BUTTON_LEFT_PADDLE2, "paddle4"}, {SDL_GAMEPAD_BUTTON_TOUCHPAD, "touchpad"}, {RM_PAD_LT, "lt"}, {RM_PAD_RT, "rt"}};
#define NPAD (int)(sizeof k_pad_names / sizeof k_pad_names[0])

const char *remap_pad_name(int b) {
    for (int i = 0; i < NPAD; i++) if (k_pad_names[i].b == b) return k_pad_names[i].n;
    return "";
}

/* SDL's key names come from the window host (remap_set_key_names): ffdcore (settings.c) also links into ffd-headless, which has no SDL library.
 * Without them the key_* lines are kept as the defaults and written as "none" is avoided (settings_save is not reached there). */
static const char *(*g_sc_name)(int);
static int (*g_sc_from)(const char *);
void remap_set_key_names(const char *(*name)(int), int (*from)(const char *)) { g_sc_name = name; g_sc_from = from; }
const char *remap_key_name(int sc) { const char *n = sc > 0 && g_sc_name ? g_sc_name(sc) : ""; return n ? n : ""; }

int remap_parse(const char *k, const char *v) {
    int pad = !strncmp(k, "pad_", 4), key = !strncmp(k, "key_", 4);
    if (!strcmp(k, "stick_deadzone")) {
        int p = atoi(v);
        remap_deadzone_pct = p < 10 ? 10 : p > 50 ? 50 : p / 5 * 5;
        return 1;
    }
    if (!pad && !key) return 0;
    int a = -1;
    for (int i = 0; i < RM_COUNT; i++) if (!strcmp(k + 4, k_id[i])) a = i;
    if (a < 0) return 0;
    if (pad) {
        if (!*v || !rm_casecmp(v, "none")) { remap_pad[a] = -1; return 1; }
        for (int i = 0; i < NPAD; i++) if (!rm_casecmp(v, k_pad_names[i].n)) { remap_pad[a] = k_pad_names[i].b; return 1; }
        return 1;  /* unknown name: the default stays */
    }
    if (!g_sc_from) return 1;  /* no key names here (ffd-headless): the defaults stay */
    char buf[96];
    snprintf(buf, sizeof buf, "%s", v);
    int sc[2] = {0, 0}, n = 0;
    for (char *t = strtok(buf, ","); t && n < 2; t = strtok(NULL, ",")) {
        while (*t == ' ') t++;
        if (!*t || !rm_casecmp(t, "none")) { n++; continue; }
        int s = g_sc_from(t);
        if (s > 0) sc[n] = s;
        n++;
    }
    if (n) { remap_key[a][0] = sc[0]; remap_key[a][1] = sc[1]; }
    return 1;
}

void remap_write(void *file) {
    FILE *f = file;
    if (!g_sc_name) return;  /* ffd-headless: no key names, nothing written (the file keeps no controls lines) */
    fprintf(f, "# controls (F1 > Controls > Remap buttons): pad_<action>=<button> (south east west north lb rb lt rt start back lstick rstick\n"
               "# dpup dpdown dpleft dpright paddle1..4 misc1 touchpad, or none), key_<action>=<key>[,<key>] (SDL key names, e.g. Return, Left Shift).\n"
               "# F1 and the gamepad's Back button open the settings (menu). You can choose others; one always stays. The left stick always walks.\n");
    for (int a = 0; a < RM_COUNT; a++) {
        const char *p = remap_pad_name(remap_pad[a]);
        fprintf(f, "pad_%s=%s\n", k_id[a], *p ? p : "none");
        const char *k0 = remap_key_name(remap_key[a][0]), *k1 = remap_key_name(remap_key[a][1]);
        fprintf(f, "key_%s=%s%s%s\n", k_id[a], *k0 ? k0 : "none", *k1 ? "," : "", k1);
    }
    fprintf(f, "# stick_deadzone: percent of the stick's travel ignored, 10..50 (default 25)\nstick_deadzone=%d\n", remap_deadzone_pct);
}

/* ---- glyphs */
static int ovg_action(int ovg) {
    switch (ovg) {
    case OVG_A: return RM_A;
    case OVG_B: return RM_B;
    case OVG_X: return RM_X;
    case OVG_Y: return RM_Y;
    case OVG_L: return RM_L;
    case OVG_R: return RM_R;
    case OVG_ZL: return RM_RUN;
    case OVG_ZR: return RM_FF;
    case OVG_START: return RM_START;
    case OVG_SELECT: return RM_MENU;
    default: return -1;
    }
}

int remap_glyph_pad(int ovg) {
    int a = ovg_action(ovg), g = a < 0 ? -1 : remap_pad_ovg(remap_pad[a]);
    return g < 0 ? ovg : g;  /* paddles and others: the default glyph */
}

int remap_pad_ovg(int b) {
    switch (b) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return OVG_A;
    case SDL_GAMEPAD_BUTTON_EAST: return OVG_B;
    case SDL_GAMEPAD_BUTTON_WEST: return OVG_X;
    case SDL_GAMEPAD_BUTTON_NORTH: return OVG_Y;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return OVG_L;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return OVG_R;
    case RM_PAD_LT: return OVG_ZL;
    case RM_PAD_RT: return OVG_ZR;
    case SDL_GAMEPAD_BUTTON_START: return OVG_START;
    case SDL_GAMEPAD_BUTTON_BACK: return OVG_SELECT;
    case SDL_GAMEPAD_BUTTON_DPAD_UP: case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return OVG_DPAD_UD;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return OVG_DPAD_LR;
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: return OVG_STICK_L;
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return OVG_STICK_R;
    default: return -1;
    }
}

const char *remap_glyph_key(int ovg) {
    int a = ovg_action(ovg);
    if (a < 0 || !remap_key[a][0]) return NULL;
    static const struct { int sc; const char *n; } shortn[] = {
        {SDL_SCANCODE_RETURN, "Enter"}, {SDL_SCANCODE_ESCAPE, "Esc"}, {SDL_SCANCODE_BACKSPACE, "Bksp"}, {SDL_SCANCODE_LSHIFT, "Shift"},
        {SDL_SCANCODE_RSHIFT, "Shift"}, {SDL_SCANCODE_LCTRL, "Ctrl"}, {SDL_SCANCODE_RCTRL, "Ctrl"}, {SDL_SCANCODE_LALT, "Alt"},
        {SDL_SCANCODE_RALT, "Alt"}, {SDL_SCANCODE_SPACE, "Space"}, {SDL_SCANCODE_TAB, "Tab"}};
    for (size_t i = 0; i < sizeof shortn / sizeof shortn[0]; i++) if (shortn[i].sc == remap_key[a][0]) return shortn[i].n;
    return remap_key_name(remap_key[a][0]);
}

/* ---- names for the player ---- */
const char *remap_pad_label(int b, int style) {
    static const char *const face[3][4] = {{"A", "B", "X", "Y"}, {"Cross", "Circle", "Square", "Triangle"}, {"B", "A", "Y", "X"}};  /* south, east, west, north */
    static const char *const more[3][6] = {{"LB", "RB", "LT", "RT", "Menu", "View"}, {"L1", "R1", "L2", "R2", "Options", "Share"}, {"L", "R", "ZL", "ZR", "+", "-"}};
    const int st = style == CTRLUI_PLAYSTATION ? 1 : style == CTRLUI_NINTENDO ? 2 : 0;
    switch (b) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return face[st][0];
    case SDL_GAMEPAD_BUTTON_EAST: return face[st][1];
    case SDL_GAMEPAD_BUTTON_WEST: return face[st][2];
    case SDL_GAMEPAD_BUTTON_NORTH: return face[st][3];
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return more[st][0];
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return more[st][1];
    case RM_PAD_LT: return more[st][2];
    case RM_PAD_RT: return more[st][3];
    case SDL_GAMEPAD_BUTTON_START: return more[st][4];
    case SDL_GAMEPAD_BUTTON_BACK: return more[st][5];
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: return "Left stick";
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return "Right stick";
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return "D-pad up";
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return "D-pad down";
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return "D-pad left";
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return "D-pad right";
    case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1: return "Paddle 1";
    case SDL_GAMEPAD_BUTTON_LEFT_PADDLE1: return "Paddle 2";
    case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2: return "Paddle 3";
    case SDL_GAMEPAD_BUTTON_LEFT_PADDLE2: return "Paddle 4";
    case SDL_GAMEPAD_BUTTON_TOUCHPAD: return "Touchpad";
    case SDL_GAMEPAD_BUTTON_MISC1: return "Extra button";
    default: return remap_pad_name(b);
    }
}
/* the key or button that opens the settings as the player has set them up: F1 and Back / Select do, unless a change in the Remap page gave them another job
 * (Menu put on Y: Y's job goes to Back, both change places) */
const char *remap_menu_key(void) {
    if (remap_action_of_key(SDL_SCANCODE_F1) == RM_MENU) {
#ifdef __APPLE__
        return "fn + F1";  /* (a Mac's own keyboard: F1 alone is the brightness) */
#else
        return "F1";
#endif
    }
    for (int i = 0; i < 2; i++) if (remap_key[RM_MENU][i]) return remap_key_name(remap_key[RM_MENU][i]);
    return "";
}
const char *remap_menu_pad(int style) {
    const int b = remap_action_of_pad(SDL_GAMEPAD_BUTTON_BACK) == RM_MENU ? SDL_GAMEPAD_BUTTON_BACK : remap_pad[RM_MENU];
    return b < 0 ? "" : remap_pad_label(b, style);
}
