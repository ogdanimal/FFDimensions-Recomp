/* Button / key remapping (remap.h; owner 12-12, docs/FEATURES-0.1-M.md 2). */
#include "remap.h"
#include "overlay.h"
#include "../runtime/runtime.h"  /* PB_* */

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdint.h>

/* strcasecmp without <strings.h> (absent on Windows) or SDL (ffd-headless links no SDL) */
static int rm_casecmp(const char *a, const char *b) {
    for (; *a && tolower((unsigned char)*a) == tolower((unsigned char)*b); a++, b++) {}
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

#define DEF_PAD {SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, \
    SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, \
    SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_BACK, RM_PAD_RT, RM_PAD_LT, \
    SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_STICK, /* walking: X, B, L, R3 */ \
    SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER}  /* battle: X, Y, L (and R) */
#define DEF_PAD2 {[0 ... RM_COUNT - 1] = -1, [RM_ALL] = SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER}
#define DEF_KEY {  /* today's pairs (winopts.c before 12-12) */ \
    {SDL_SCANCODE_UP, SDL_SCANCODE_W}, {SDL_SCANCODE_DOWN, SDL_SCANCODE_S}, {SDL_SCANCODE_LEFT, SDL_SCANCODE_A}, \
    {SDL_SCANCODE_RIGHT, SDL_SCANCODE_D}, {SDL_SCANCODE_RETURN, SDL_SCANCODE_Z}, {SDL_SCANCODE_ESCAPE, SDL_SCANCODE_X}, \
    {SDL_SCANCODE_C, 0}, {SDL_SCANCODE_Q, 0}, {SDL_SCANCODE_E, 0}, {SDL_SCANCODE_BACKSPACE, 0}, {SDL_SCANCODE_V, 0}, \
    {SDL_SCANCODE_F1, 0}, {SDL_SCANCODE_TAB, 0}, {SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT}, \
    {SDL_SCANCODE_C, 0}, {0, 0}, {SDL_SCANCODE_Q, 0}, {SDL_SCANCODE_R, 0}, /* (no sprint on Esc / X: they open the game's menu) */ \
    {SDL_SCANCODE_C, 0}, {SDL_SCANCODE_V, 0}, {SDL_SCANCODE_Q, SDL_SCANCODE_E}}
/* the live tables start at the defaults: headless runs without a settings file never call remap_defaults */
int remap_pad[RM_COUNT] = DEF_PAD;
int remap_pad2[RM_COUNT] = DEF_PAD2;
int remap_key[RM_COUNT][2] = DEF_KEY;
int remap_deadzone_pct = 25;
static const int k_def_pad[RM_COUNT] = DEF_PAD, k_def_pad2[RM_COUNT] = DEF_PAD2;
static const int k_def_key[RM_COUNT][2] = DEF_KEY;
_Static_assert(RM_UP == PB_UP && RM_A == PB_A && RM_Y == PB_Y && RM_START == PB_START && RM_MENU == PB_COUNT, "RM_* follow PB_*");
static const char *const k_id[RM_COUNT] = {"up", "down", "left", "right", "a", "b", "x", "l", "r", "start", "y", "menu", "ff", "run",
                                           "map", "sprint", "mini_map", "random_battles", "auto", "next", "all"};
static const char *const k_label[RM_COUNT] = {"Up", "Down", "Left", "Right", "A (OK)", "B (Back)", "X", "L", "R (Map)", "Start (Pause)",
                                              "Y", "Menu (F1)", "Fast-forward (hold)", "Sprint (hold)",
                                              "Walking: map", "Walking: sprint (hold)", "Walking: mini map", "Walking: random battles",
                                              "Battle: Auto", "Battle: next hero", "Battle: one / all"};

static uint8_t g_seen_pad[RM_COUNT], g_seen_key[RM_COUNT], g_seen_news;  /* the file had a line for it */
int remap_news;

void remap_defaults(void) {  /* buttons and keys; the dead zone is its own row (remap_deadzone_pct is reset by settings_load only) */
    memcpy(remap_pad, k_def_pad, sizeof remap_pad);
    memcpy(remap_key, k_def_key, sizeof remap_key);
    memcpy(remap_pad2, k_def_pad2, sizeof remap_pad2);
    memset(g_seen_pad, 0, sizeof g_seen_pad); memset(g_seen_key, 0, sizeof g_seen_key); g_seen_news = 0;
}

int remap_action_of_key(int sc) {
    if (sc <= 0) return -1;
    for (int a = 0; a < RM_BASE; a++)
        if (remap_key[a][0] == sc || remap_key[a][1] == sc) return a;
    if (sc == SDL_SCANCODE_AC_BACK) return RM_MENU;  /* fixed: the Android Back button opens / closes the settings (v0.1.2, issue #4) */
    if (sc == SDL_SCANCODE_KP_ENTER) return RM_A;
    if (sc == SDL_SCANCODE_F1) return RM_MENU;    /* F1 opens the menu unless the player gave it to another action (remap_keep_menu) */
    return -1;
}

int remap_default_action_of_pad(int b) {
    if (b < 0) return -1;
    for (int a = 0; a < RM_BASE; a++)
        if (k_def_pad[a] == b) return a;
    if (b == SDL_GAMEPAD_BUTTON_BACK) return RM_MENU;
    return -1;
}

int remap_action_of_pad(int b) {
    if (b < 0) return -1;
    for (int a = 0; a < RM_BASE; a++)
        if (remap_pad[a] == b || remap_pad2[a] == b) return a;
    if (b == SDL_GAMEPAD_BUTTON_BACK) return RM_MENU;  /* as F1 */
    return -1;
}

/* ---- the actions of one place (remap.h): layer 0 = the game's buttons, 1 = walking, 2 = battle */
static int layer(int a) { return a < RM_BASE ? 0 : a < RM_FIGHT ? 1 : 2; }
int remap_place_of_pad(int b, int fight, int defaults) {
    for (int a = RM_BASE; b >= 0 && a < RM_COUNT; a++) if (layer(a) == 1 + (fight != 0) && (defaults ? k_def_pad[a] == b || k_def_pad2[a] == b : remap_pad[a] == b || remap_pad2[a] == b)) return a;
    return -1;
}
int remap_place_of_key(int sc, int fight) {
    for (int a = RM_BASE; sc > 0 && a < RM_COUNT; a++) if (layer(a) == 1 + (fight != 0) && (remap_key[a][0] == sc || remap_key[a][1] == sc)) return a;
    return -1;
}
static int needed(int a, int g) { return (g >= RM_UP && g <= RM_A) || g == RM_MENU || (layer(a) == 2 && g == RM_B); }
/* A file without a line for one of them (from before 12-28). Owner: "if someone has their own mapped buttons we do not clear them".
 * Battle: untouched X and Y = the new defaults (X Auto, Y the next hero, L and R one / all). Whoever changed one of the two keeps it as it was: Auto on their Y, one / all on
 * their X, the next hero on their L and R.
 * Walking: on the game button it shares by default (X, B, L: whoever moved X finds the map on that button), and only where nothing else is. Random battles only
 * where the right stick's button is free, a key only where it still has its old job. Else it has none, and the Remap page shows that */
static int free_for(int key, int v, int g, int a) {  /* v does g's job (-1: none) and no other action of a's place is on it */
    const int f = layer(a) == 2;
    return (key ? v > 0 : v >= 0) && (key ? remap_action_of_key(v) : remap_action_of_pad(v)) == g && (key ? remap_place_of_key(v, f) : remap_place_of_pad(v, f, 0)) < 0;
}
void remap_loaded(void) {
    static const struct { int g[2], own[2]; } from[RM_COUNT - RM_BASE] = {  /* the game buttons it shares: by default; for whoever changed X or Y (battle) */
        {{RM_X, RM_COUNT}}, {{RM_B, RM_COUNT}}, {{RM_L, RM_COUNT}}, {{-1, RM_COUNT}},
        {{RM_X, RM_COUNT}, {RM_Y, RM_COUNT}}, {{RM_Y, RM_COUNT}, {RM_L, RM_R}}, {{RM_L, RM_R}, {RM_X, RM_COUNT}}};
    if (!g_seen_news) {  /* a file our menu wrote (a launcher's new one has no line for a button), and none of the new lines in it: from before 0.9.4 */
        int old = 0, new = 0;
        for (int a = 0; a < RM_COUNT; a++) *(a < RM_BASE ? &old : &new) |= g_seen_pad[a] | g_seen_key[a];
        remap_news = old && !new;
    }
    const int own_pad = remap_pad[RM_X] != k_def_pad[RM_X] || remap_pad[RM_Y] != k_def_pad[RM_Y];
    const int own_key = memcmp(remap_key[RM_X], k_def_key[RM_X], sizeof k_def_key[0]) || memcmp(remap_key[RM_Y], k_def_key[RM_Y], sizeof k_def_key[0]);
    for (int a = RM_BASE; a < RM_COUNT; a++) {
        if (!g_seen_pad[a]) remap_pad[a] = remap_pad2[a] = -1;
        if (!g_seen_key[a]) remap_key[a][0] = remap_key[a][1] = 0;
    }
    for (int a = RM_BASE; a < RM_COUNT; a++) {
        const int f = layer(a) == 2;
        int np = 0, nk = 0;
        for (int i = 0; i < 2; i++) {
            int g = f && own_pad ? from[a - RM_BASE].own[i] : from[a - RM_BASE].g[i];
            if (!g_seen_pad[a] && g != RM_COUNT) {
                const int b = g < 0 ? k_def_pad[a] : remap_pad[g];
                if (np < 2 && free_for(0, b, g, a)) *(np++ ? &remap_pad2[a] : &remap_pad[a]) = b;
            }
            g = f && own_key ? from[a - RM_BASE].own[i] : from[a - RM_BASE].g[i];
            for (int s = 0; s < 2 && !g_seen_key[a] && g != RM_COUNT; s++) {
                /* own: that button's keys; else only the default ones, where they still do their old job (never Esc and X for the sprint: they open the game's menu) */
                const int k = f && own_key ? remap_key[g][s] : k_def_key[a][s];
                if (nk < 2 && free_for(1, k, g, a)) remap_key[a][nk++] = k;
            }
        }
    }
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
    if (remap_action_of_pad(SDL_GAMEPAD_BUTTON_BACK) != RM_MENU && remap_action_of_pad(remap_pad[RM_MENU]) != RM_MENU && remap_action_of_pad(remap_pad2[RM_MENU]) != RM_MENU) {
        for (int a = 0; a < RM_COUNT; a++) { if (remap_pad[a] == SDL_GAMEPAD_BUTTON_BACK) remap_pad[a] = -1; if (remap_pad2[a] == SDL_GAMEPAD_BUTTON_BACK) remap_pad2[a] = -1; }
        remap_pad[RM_MENU] = SDL_GAMEPAD_BUTTON_BACK;
        did |= RM_KEPT_PAD;
    }
    return did;
}

/* The two buttons change places: no action is left without one. A game button takes the actions of a place along that share it; an action of a place moves alone:
 * what its button does elsewhere stays */
static int moves(int o, int a) { return a < RM_BASE || layer(o) == layer(a); }
static int *cell(int key, int a, int s) { return key ? &remap_key[a][s] : s ? &remap_pad2[a] : &remap_pad[a]; }
static int bind(int key, int a, int slot, int v) {
    if (a < 0 || a >= RM_COUNT || slot < 0 || slot > 1) return 0;
    const int none = key ? 0 : -1, old = *cell(key, a, slot);
    if (a >= RM_BASE && needed(a, key ? remap_action_of_key(v) : remap_action_of_pad(v))) return RM_REFUSED;
    if (old == v) { if (!key && slot) *cell(key, a, slot) = none; return remap_keep_menu(); }
    for (int o = 0; o < RM_COUNT; o++)
        for (int s = 0; s < 2 && moves(o, a); s++) {
            int *c = cell(key, o, s);
            if (o == a && s == slot) continue;
            if (*c == v && v != none) *c = old;
            else if (o >= RM_BASE && a < RM_BASE && old != none && *c == old) *c = v;
        }
    *cell(key, a, slot) = v;
    return remap_keep_menu();
}
int remap_bind_pad(int a, int slot, int b) { return bind(0, a, slot, b); }
int remap_bind_key(int a, int slot, int sc) { return bind(1, a, slot, sc); }

const char *remap_action_id(int a) { return a >= 0 && a < RM_COUNT ? k_id[a] : ""; }
const char *remap_action_label(int a) { return a >= 0 && a < RM_COUNT ? k_label[a] : ""; }

static const struct { int b; const char *n; } k_pad_names[] = {
    {SDL_GAMEPAD_BUTTON_SOUTH, "south"}, {SDL_GAMEPAD_BUTTON_EAST, "east"}, {SDL_GAMEPAD_BUTTON_WEST, "west"},
    {SDL_GAMEPAD_BUTTON_NORTH, "north"}, {SDL_GAMEPAD_BUTTON_BACK, "back"}, {SDL_GAMEPAD_BUTTON_START, "start"},
    {SDL_GAMEPAD_BUTTON_LEFT_STICK, "lstick"}, {SDL_GAMEPAD_BUTTON_RIGHT_STICK, "rstick"}, {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, "lb"},
    {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, "rb"}, {SDL_GAMEPAD_BUTTON_DPAD_UP, "dpup"}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN, "dpdown"},
    {SDL_GAMEPAD_BUTTON_DPAD_LEFT, "dpleft"}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, "dpright"}, {SDL_GAMEPAD_BUTTON_MISC1, "misc1"},
    {SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1, "paddle1"}, {SDL_GAMEPAD_BUTTON_LEFT_PADDLE1, "paddle2"}, {SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2, "paddle3"},
    {SDL_GAMEPAD_BUTTON_LEFT_PADDLE2, "paddle4"}, {SDL_GAMEPAD_BUTTON_TOUCHPAD, "touchpad"},
    {SDL_GAMEPAD_BUTTON_MISC2, "misc2"}, {SDL_GAMEPAD_BUTTON_MISC3, "misc3"}, {SDL_GAMEPAD_BUTTON_MISC4, "misc4"}, {SDL_GAMEPAD_BUTTON_MISC5, "misc5"},
    {SDL_GAMEPAD_BUTTON_MISC6, "misc6"}, {RM_PAD_LT, "lt"}, {RM_PAD_RT, "rt"}};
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
    if (!strcmp(k, "new_buttons")) { g_seen_news = 1; remap_news = !strcmp(v, "due"); return 1; }
    if (!pad && !key) return 0;
    int a = -1;
    for (int i = 0; i < RM_COUNT; i++) if (!strcmp(k + 4, k_id[i])) a = i;
    if (a < 0) return 0;
    (pad ? g_seen_pad : g_seen_key)[a] = 1;
    if (pad) {
        char buf[64];
        snprintf(buf, sizeof buf, "%s", v);
        char *two = strchr(buf, ',');
        if (two) *two++ = 0;
        for (int slot = 0; slot < 2; slot++) {
            const char *t = slot ? two : buf;
            while (t && *t == ' ') t++;
            if (slot && !t) { *cell(0, a, 1) = -1; break; }  /* (one button in the line: the second one is taken away) */
            if (!*t || !rm_casecmp(t, "none")) { *cell(0, a, slot) = -1; continue; }
            for (int i = 0; i < NPAD; i++) if (!rm_casecmp(t, k_pad_names[i].n)) *cell(0, a, slot) = k_pad_names[i].b;  /* (unknown name: the default stays) */
        }
        return 1;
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
    fprintf(f, "# controls (F1 > Controls > Remap buttons): pad_<action>=<button>[,<button>] (south east west north lb rb lt rt start back lstick rstick\n"
               "# dpup dpdown dpleft dpright paddle1..4 (back buttons) misc1..6 touchpad, or none), key_<action>=<key>[,<key>] (SDL key names, e.g. Return, Left Shift).\n"
               "# F1 and the gamepad's Back button open the settings (menu). You can choose others; one always stays. The left stick always walks.\n"
               "# map, sprint, mini_map, random_battles count only while walking, auto, next (hero) and all (one / all targets) only in a battle: their button can have another job elsewhere.\n");
    for (int a = 0; a < RM_COUNT; a++) {
        const char *p = remap_pad_name(remap_pad[a]);
        const char *p2 = remap_pad_name(remap_pad2[a]);
        fprintf(f, "pad_%s=%s%s%s\n", k_id[a], *p ? p : "none", *p2 ? "," : "", p2);
        const char *k0 = remap_key_name(remap_key[a][0]), *k1 = remap_key_name(remap_key[a][1]);
        fprintf(f, "key_%s=%s%s%s\n", k_id[a], *k0 ? k0 : "none", *k1 ? "," : "", k1);
    }
    fprintf(f, "# stick_deadzone: percent of the stick's travel ignored, 10..50 (default 25)\nstick_deadzone=%d\n", remap_deadzone_pct);
    fprintf(f, "# new_buttons: the page about the new default buttons of 0.9.4, once after an update: due, seen\nnew_buttons=%s\n", remap_news ? "due" : "seen");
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
    case OVG_P_MAP: return RM_MAP;
    case OVG_P_SPRINT: return RM_SPRINT;
    case OVG_P_MINIMAP: return RM_MINIMAP;
    case OVG_P_RANDOM: return RM_RANDOM;
    case OVG_P_AUTO: return RM_AUTO;
    case OVG_P_NEXT: return RM_NEXT;
    case OVG_P_ALL: return RM_ALL;
    default: return -1;
    }
}

int remap_glyph_pad(int ovg) {
    const int a = ovg_action(ovg), b = a < 0 ? -1 : remap_pad[a] >= 0 ? remap_pad[a] : remap_pad2[a], g = remap_pad_ovg(b);
    if (b < 0) return a >= RM_BASE ? -1 : ovg;  /* (on no button: an action of a place has no sign) */
    return g < 0 ? OVG_PAD0 + b : g;  /* paddles and others: the default glyph */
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
    const int sc = a < 0 ? 0 : remap_key[a][0] ? remap_key[a][0] : remap_key[a][1];  /* ("none, Q": the second key does it) */
    if (!sc) return NULL;
    static const struct { int sc; const char *n; } shortn[] = {
        {SDL_SCANCODE_RETURN, "Enter"}, {SDL_SCANCODE_ESCAPE, "Esc"}, {SDL_SCANCODE_BACKSPACE, "Bksp"}, {SDL_SCANCODE_LSHIFT, "Shift"},
        {SDL_SCANCODE_RSHIFT, "Shift"}, {SDL_SCANCODE_LCTRL, "Ctrl"}, {SDL_SCANCODE_RCTRL, "Ctrl"}, {SDL_SCANCODE_LALT, "Alt"},
        {SDL_SCANCODE_RALT, "Alt"}, {SDL_SCANCODE_SPACE, "Space"}, {SDL_SCANCODE_TAB, "Tab"}};
    for (size_t i = 0; i < sizeof shortn / sizeof shortn[0]; i++) if (shortn[i].sc == sc) return shortn[i].n;
    return remap_key_name(sc);
}

/* a direction's key on the keyboard: NULL = its arrow key, else the name of the key the player gave it (both of its keys may be the arrow) */
const char *remap_dir_key(int dir) {
    static const int arrow[4] = {SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT};
    if (dir < RM_UP || dir > RM_RIGHT) return NULL;
    const int *k = remap_key[dir], sc = k[0] ? k[0] : k[1];
    return !sc || k[0] == arrow[dir] || k[1] == arrow[dir] ? NULL : remap_key_name(sc);
}

/* ---- names for the player ---- */
/* the back buttons, SDL's paddle1..4 (right upper, left upper, right lower, left lower; SDL_gamepad.h, SDL_hidapi_steamdeck.c), as each controller calls them: the long
 * name, the short one for the prompt lines */
_Static_assert(SDL_GAMEPAD_BUTTON_LEFT_PADDLE2 == SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1 + 3, "paddle1..4 follow each other");
static const char *const k_back[4][2][4] = {
    {{"Back button 1", "Back button 2", "Back button 3", "Back button 4"}, {"Back 1", "Back 2", "Back 3", "Back 4"}},
    {{"R4", "L4", "R5", "L5"}, {"R4", "L4", "R5", "L5"}},                                              /* Steam Deck */
    {{"Right back", "Left back", "Right Fn", "Left Fn"}, {"Back R", "Back L", "Fn R", "Fn L"}},        /* DualSense Edge */
    {{"P1", "P3", "P2", "P4"}, {"P1", "P3", "P2", "P4"}},                                              /* Xbox Elite */
};
static int g_back, g_used_v, g_used_p;
int remap_pad_touch(int v, int p, int b) {  /* SDL_gamepad.c, SDL_CreateMappingForHIDAPIGamepad: misc3 / misc4 the sticks, misc5 / misc6 the grips (the misc3 of other pads is a real button) */
    if (b < SDL_GAMEPAD_BUTTON_MISC3 || b > SDL_GAMEPAD_BUTTON_MISC6) return 0;
    return v == 0x28de || (v == 0x0f0d && (p == 0x01ab || p == 0x0196) && b <= SDL_GAMEPAD_BUTTON_MISC4);
}
int remap_pad_page(int v, int p, int b) { return remap_action_of_pad(b) >= 0 && !remap_pad_touch(v, p, b); }
int remap_pad_touch_used(int b) { return remap_pad_touch(g_used_v, g_used_p, b); }
void remap_pad_used(int v, int p) {
    g_used_v = v; g_used_p = p;
    g_back = v == 0x28de && p == 0x1205 ? 1 : v == 0x054c && p == 0x0df2 ? 2 : v == 0x045e && (p == 0x02e3 || p == 0x0b00 || p == 0x0b05 || p == 0x0b22) ? 3 : 0;
}
const char *remap_pad_short(int b) {
    static const char *const more[5] = {"Extra 2", "Extra 3", "Extra 4", "Extra 5", "Extra 6"};
    if (b >= SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1 && b <= SDL_GAMEPAD_BUTTON_LEFT_PADDLE2) return k_back[g_back][1][b - SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1];
    if (b >= SDL_GAMEPAD_BUTTON_MISC2 && b <= SDL_GAMEPAD_BUTTON_MISC6) return more[b - SDL_GAMEPAD_BUTTON_MISC2];
    return b == SDL_GAMEPAD_BUTTON_MISC1 ? "Extra" : b == SDL_GAMEPAD_BUTTON_TOUCHPAD ? "Touchpad" : "";
}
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
    case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1: case SDL_GAMEPAD_BUTTON_LEFT_PADDLE1: case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2: case SDL_GAMEPAD_BUTTON_LEFT_PADDLE2:
        return k_back[g_back][0][b - SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1];
    case SDL_GAMEPAD_BUTTON_MISC2: return "Extra button 2";
    case SDL_GAMEPAD_BUTTON_MISC3: return "Extra button 3";
    case SDL_GAMEPAD_BUTTON_MISC4: return "Extra button 4";
    case SDL_GAMEPAD_BUTTON_MISC5: return "Extra button 5";
    case SDL_GAMEPAD_BUTTON_MISC6: return "Extra button 6";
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
    const int b = remap_action_of_pad(SDL_GAMEPAD_BUTTON_BACK) == RM_MENU ? SDL_GAMEPAD_BUTTON_BACK : remap_pad[RM_MENU] >= 0 ? remap_pad[RM_MENU] : remap_pad2[RM_MENU];
    return b < 0 ? "" : remap_pad_label(b, style);
}
