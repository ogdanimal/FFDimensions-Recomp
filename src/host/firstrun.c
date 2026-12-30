/* First-run screens, see firstrun.h: the window and its input; the pages are bluepage.c. Drawn in software into the window's surface: no GPU
 * device exists yet. */
#ifndef __ANDROID__
#include "firstrun.h"
#include "custpage.h"
#include "datadir.h"
#include "lookpage.h"
#include "lookpic.h"
#include "menukit.h"
#include "mouseidle.h"
#include "overlay.h"
#include "winopts.h"
#include "../runtime/font.h"
#include "../runtime/runtime.h"
#include "../runtime/saves.h"  /* rt_no_dialogs */

#include <SDL3/SDL.h>
#include "hidewin.h"
#include "update.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static SDL_Window *g_w;
static ov_canvas g_cv, g_back;  /* the frame; the progress page without its bar */
static float K = 1, OX, OY;     /* page -> window pixels */
static const uint32_t C_TOP = 0xff1a0c09u, C_BOTTOM = 0xff2c1611u;
static int g_pad_look, g_pad_style, g_focus, g_hover_btn = -1;
static int g_back_ok, g_last_pct = -1;
static int g_left;              /* the pages are over: the window waits for the game's first picture */
static int g_full, g_full_set;  /* full screen; the player changed it here */
static int g_stepped;           /* fr_step_back: 1 full screen comes back with fr_step_back(0), 2 when the window is used again */
static int g_st_w, g_st_h, g_st_full = -1;  /* fr_window_state after the window is gone or given away */
static int g_st_pw, g_st_ph;    /* the size before the latest changes (size_note) */
static uint64_t g_st_at;

int fr_active(void) { return g_w != NULL && !g_left; }
void *fr_window(void) { return g_w; }

static void frame_begin(void) {
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(g_w, &w, &h);
    ov_begin(&g_cv, w, h, 0xff000000u);
    K = fminf((float)w / 1920, (float)h / 1080);
    OX = ((float)w - 1920 * K) / 2; OY = ((float)h - 1080 * K) / 2;
    for (int y = 0; y < g_cv.h; y++) {
        uint32_t o = 0xff000000u;
        for (int i = 0; i < 24; i += 8) { int u = C_TOP >> i & 255, v = C_BOTTOM >> i & 255; o |= (uint32_t)(u + (v - u) * y / g_cv.h) << i; }
        ov_fill(&g_cv, 0, y, g_cv.w, 1, o);
    }
    bp_view(&g_cv, K, OX, OY);
}
static void present(void) {
    SDL_Surface *s = SDL_GetWindowSurface(g_w), *c = s ? SDL_CreateSurfaceFrom(g_cv.w, g_cv.h, SDL_PIXELFORMAT_RGBA32, g_cv.px, g_cv.w * 4) : NULL;
    if (!c) return;
    SDL_SetSurfaceBlendMode(c, SDL_BLENDMODE_NONE);
    SDL_BlitSurface(c, NULL, s, NULL);
    SDL_DestroySurface(c);
    if (SDL_UpdateWindowSurface(g_w)) update_alive();  /* (a new version whose player has no data folder, or no game yet: it lives, now that a page is on the screen) */
}

static int key_style(void) { return g_pad_look ? g_pad_style : CTRLUI_KEYBOARD; }
static void draw_keys(const int *btn, const char *const *label, int n) {  /* the key line of every page here: full screen first */
    int b[4] = {OVG_FULL};
    const char *l[4] = {g_full ? "Window" : "Full screen"};
    for (int i = 0; i < n && i < 3; i++) { b[i + 1] = btn[i]; l[i + 1] = label[i]; }
    bp_keys(&g_cv, K, key_style(), b, l, (n < 3 ? n : 3) + 1);
}
static void draw_box(const fr_page_t *p) {
    static const int btn[2] = {OVG_A, OVG_B};
    const char *const label[2] = {"Select", p->esc};
    frame_begin();
    bp_way_style = key_style();
    bp_draw(p, 0, g_focus);
    draw_keys(btn, label, p->esc ? 2 : 1);
    present();
}

/* ---- full screen (0.9.3.1, owner 12-27): F11, Alt+Enter or the pad's Y on every page; the game starts the same way ---- */
static void full_apply(int on) {
    SDL_SetWindowFullscreenMode(g_w, NULL);  /* the desktop's own mode: nothing on the display changes */
    if (!SDL_SetWindowFullscreen(g_w, on != 0)) rt_log("first run: full screen %d: %s\n", on, SDL_GetError());
    SDL_SyncWindow(g_w);
    g_back_ok = 0;
}
/* the window's size as the player has it, for the way back from full screen. The system's own full screen (the Mac's Cmd+Ctrl+F and green button, a window
 * manager) can send the large size before the window says that it is full screen: a size younger than a second is taken back then (size_back) */
static void size_note(void) {
    int w = 0, h = 0;
    if (g_full || g_stepped || SDL_GetWindowFlags(g_w) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED) || !SDL_GetWindowSize(g_w, &w, &h) || (w == g_st_w && h == g_st_h)) return;
    if (SDL_GetTicks() - g_st_at > 1000) { g_st_pw = g_st_w; g_st_ph = g_st_h; }
    g_st_w = w; g_st_h = h; g_st_at = SDL_GetTicks();
}
static void size_back(void) { if (g_st_pw && SDL_GetTicks() - g_st_at <= 1000) { g_st_w = g_st_pw; g_st_h = g_st_ph; } }
static int full_by_system(void) {  /* the window is full screen or a window again, and it was not our key */
    const int now = (SDL_GetWindowFlags(g_w) & SDL_WINDOW_FULLSCREEN) != 0;
    if (g_stepped || now == g_full) return 0;
    if (now) size_back();
    g_full = now; g_full_set = 1; g_back_ok = 0;
    rt_log("first run: %s, by the system (window %dx%d)\n", now ? "full screen" : "window", g_st_w, g_st_h);
    return 1;
}
static void full_toggle(void) {
    if (!g_full && !(SDL_GetWindowFlags(g_w) & SDL_WINDOW_MAXIMIZED)) SDL_GetWindowSize(g_w, &g_st_w, &g_st_h);  /* the window to come back to, in the game too */
    g_full = !g_full;
    g_full_set = 1;
    g_stepped = 0;
    full_apply(g_full);
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(g_w, &w, &h);
    rt_log("first run: %s (%dx%d pixels)\n", g_full ? "full screen" : "window", w, h);
}
void fr_step_back(int on) {
#ifdef __linux__
    if (!g_w || !g_full) return;
    if (on && !g_stepped) { full_apply(0); rt_log("first run: out of full screen for another window\n"); }
    if (on) g_stepped = on;
    else if (g_stepped) { g_stepped = 0; full_apply(1); rt_log("first run: full screen again\n"); }
#else
    (void)on;  /* Windows: file windows belong to this one and the browser comes in front of it; the Mac opens them in its own way */
#endif
}
/* the window as settings.ini has it from an earlier start (a new import); the settings themselves are read after the setup */
static void kept_window(int *w, int *h) {
    FILE *f = fopen(datadir_settings_path(), "r");
    char l[256], v[32];
    while (f && fgets(l, sizeof l, f)) {
        int n;
        if (sscanf(l, " window_mode = %31[a-z]", v) == 1) g_full = strcmp(v, "windowed") != 0;
        else if (sscanf(l, " window_width = %d", &n) == 1) *w = n;
        else if (sscanf(l, " window_height = %d", &n) == 1) *h = n;
    }
    if (f) fclose(f);
}
int fr_window_state(int *full, int *w, int *h) {
    if (g_w && !g_full && !(SDL_GetWindowFlags(g_w) & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED))) SDL_GetWindowSize(g_w, &g_st_w, &g_st_h);
    if (g_w) g_st_full = g_full;
    *full = g_full_set ? g_st_full : -1;
    *w = g_st_w; *h = g_st_h;
    return g_st_full >= 0;
}

/* ---- window ---- */
int fr_open(void) {
    if (g_w) return 0;
    if (rt_no_dialogs() && !getenv("FFD_FR_SCRIPT")) return -1;  /* W 12-20: a scripted first run (hidden window, tests) also under FFD_NO_DIALOGS (tools/win/run.ps1) */
    SDL_Rect u = {0, 0, 1280, 720};
    SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &u);
    /* the largest of the game's own window sizes with some desktop around it (0.9.3.1; until then 1280 x 720 on every display); less only if that
     * does not fit. An earlier start's window comes back as it was */
    static const int big[][2] = {{1600, 900}, {1920, 1080}, {2560, 1440}, {3200, 1800}};
    int w = 1280, h = 720;
    for (size_t i = 0; i < sizeof big / sizeof big[0]; i++) if ((float)big[i][0] <= (float)u.w * .8f && (float)big[i][1] <= (float)u.h * .8f) { w = big[i][0]; h = big[i][1]; }
    g_left = g_full = g_full_set = g_stepped = 0;
    kept_window(&w, &h);
    if (w < 640) w = 640;
    if (h < 360) h = 360;
    const float s = fminf(1, fminf((float)u.w * .9f / (float)w, (float)u.h * .85f / (float)h));
    w = (int)((float)w * s); h = (int)((float)h * s);
    const char *sz = getenv("FFD_FR_SIZE");  /* tests: WxH */
    if (sz) sscanf(sz, "%dx%d", &w, &h);
#ifdef __linux__
    SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");  /* plain pictures: an OpenGL window could not become the game's Vulkan window */
#endif
    SDL_Window *win = SDL_CreateWindow("Final Fantasy Dimensions (recomp)", w, h, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | (getenv("FFD_HIDDEN_WINDOW") ? SDL_WINDOW_HIDDEN : 0));
    if (!win || !SDL_GetWindowSurface(win)) {
        rt_log("first run: no window (%s), the system's message boxes instead\n", SDL_GetError());
        if (win) SDL_DestroyWindow(win);
        return -1;
    }
    SDL_SetWindowMinimumSize(win, 640, 360);
    g_w = win;
    rt_log("first run: window %dx%d%s\n", w, h, g_full ? ", full screen as before" : "");
    g_st_w = g_st_h = 0; g_st_at = 0;
    if (g_full) full_apply(1); else size_note();
    g_st_pw = g_st_w; g_st_ph = g_st_h; g_st_at = 0;
    g_back_ok = 0;
    g_last_pct = -1;
    int n = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&n);
    for (int i = 0; ids && i < n; i++) if (!SDL_GetGamepadFromID(ids[i]) && winopts_pad_allowed(ids[i])) SDL_OpenGamepad(ids[i]);
    SDL_free(ids);
    return 0;
}
void fr_leave(void) {  /* the pages' own things go, the window stays */
    if (!g_w || g_left) return;
    int n = 0, full, w, h;
    if (g_stepped) fr_step_back(0);
    fr_window_state(&full, &w, &h);
    g_left = 1;
    SDL_JoystickID *ids = SDL_GetGamepads(&n);  /* the game opens the pads again itself (main_sdl.c pads_open_all) */
    for (int i = 0; ids && i < n; i++) { SDL_Gamepad *gp = SDL_GetGamepadFromID(ids[i]); if (gp) SDL_CloseGamepad(gp); }
    SDL_free(ids);
    mouse_idle_end();
    free(g_cv.px); free(g_back.px);
    memset(&g_cv, 0, sizeof g_cv); memset(&g_back, 0, sizeof g_back);
    font_forget();  /* the fallback fonts' order follows the game language, which is not known yet */
    SDL_FlushEvents(SDL_EVENT_KEY_DOWN, SDL_EVENT_MOUSE_REMOVED);
    SDL_FlushEvents(SDL_EVENT_GAMEPAD_AXIS_MOTION, SDL_EVENT_GAMEPAD_BUTTON_UP);
#ifdef __APPLE__
    if (!g_full) fr_close();  /* the game's window is a Metal one there: it makes its own. (Full screen: main_sdl.c closes it, fr_full_end) */
#endif
}
#ifdef __APPLE__
void fr_full_end(void) {  /* macOS drops a wish for full screen while it still leaves another window's: wait until it has */
    if (!g_w || !(SDL_GetWindowFlags(g_w) & SDL_WINDOW_FULLSCREEN)) return;
    SDL_SetWindowFullscreen(g_w, false);
    SDL_SyncWindow(g_w);
}
#endif
void fr_close(void) {
    fr_leave();
    if (!g_w) return;
    SDL_DestroyWindow(g_w);
    g_w = NULL;
}
void *fr_take(void) {
    SDL_Window *w = g_left ? g_w : NULL;
    if (!w) return NULL;
#ifdef __linux__
    /* Wayland: SDL drew the pages through OpenGL and its surface stays on the window. The game makes a window of its own there, which is seen only
     * with its first picture; this one is closed then */
    if (strcmp(SDL_GetCurrentVideoDriver(), "x11")) return NULL;
#endif
    g_w = NULL;
    SDL_DestroyWindowSurface(w);  /* (what it shows stays on the screen until the game draws) */
    SDL_SetWindowMinimumSize(w, 0, 0);
    return w;
}

/* ---- input ---- */
enum { IN_NONE, IN_PREV, IN_NEXT, IN_OK, IN_ESC, IN_CLOSE, IN_PAINT };
static void pad_note(SDL_JoystickID id) {
    SDL_Gamepad *gp = SDL_GetGamepadFromID(id);
    g_pad_look = 1;
    switch (gp ? SDL_GetGamepadType(gp) : SDL_GAMEPAD_TYPE_UNKNOWN) {
    case SDL_GAMEPAD_TYPE_PS3: case SDL_GAMEPAD_TYPE_PS4: case SDL_GAMEPAD_TYPE_PS5: g_pad_style = CTRLUI_PLAYSTATION; break;
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: g_pad_style = CTRLUI_NINTENDO; break;
    default: g_pad_style = CTRLUI_XBOX; break;
    }
}
static int (*g_at)(float x, float y);  /* a page that is not a bp_page_t: what is at a page point (fr_look, fr_cust) */
static int g_in_vert, g_in_mouse;      /* the last IN_PREV / IN_NEXT came from up / down; the last IN_OK from the pointer */
static int at_button(float wx, float wy, int nb) {  /* window coordinates (points) */
    int w = 1, h = 1;
    SDL_GetWindowSize(g_w, &w, &h);
    if (g_at) return K > 0 ? g_at((wx * g_cv.w / w - OX) / K, (wy * g_cv.h / h - OY) / K) : -1;
    return nb ? bp_at(wx * g_cv.w / w, wy * g_cv.h / h) : -1;
}
static int input(const SDL_Event *ev, int nb) {
    static int stick, press = -1;
    g_in_mouse = 0;
    switch (ev->type) {
    case SDL_EVENT_QUIT: case SDL_EVENT_WINDOW_CLOSE_REQUESTED: return IN_CLOSE;
    case SDL_EVENT_WINDOW_RESIZED: size_note(); return IN_NONE;
    case SDL_EVENT_WINDOW_EXPOSED: case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: case SDL_EVENT_WINDOW_RESTORED: g_back_ok = 0; return IN_PAINT;
    case SDL_EVENT_WINDOW_ENTER_FULLSCREEN: case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:  /* also by the system: the Mac's green button, Cmd+Ctrl+F, a window manager */
        return full_by_system() ? IN_PAINT : IN_NONE;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        if (g_stepped == 2) { fr_step_back(0); return IN_PAINT; }  /* back from the browser */
        return IN_NONE;
    case SDL_EVENT_KEY_DOWN:
        if (ev->key.repeat) return IN_NONE;
        g_pad_look = 0;
        if (ev->key.scancode == SDL_SCANCODE_F11 || (ev->key.mod & SDL_KMOD_ALT && (ev->key.scancode == SDL_SCANCODE_RETURN || ev->key.scancode == SDL_SCANCODE_KP_ENTER))) {
            full_toggle();
            return IN_PAINT;
        }
        switch (ev->key.scancode) {
        case SDL_SCANCODE_LEFT: case SDL_SCANCODE_UP: case SDL_SCANCODE_A: case SDL_SCANCODE_W:
            g_in_vert = ev->key.scancode == SDL_SCANCODE_UP || ev->key.scancode == SDL_SCANCODE_W;
            return IN_PREV;
        case SDL_SCANCODE_RIGHT: case SDL_SCANCODE_DOWN: case SDL_SCANCODE_D: case SDL_SCANCODE_S: case SDL_SCANCODE_TAB:
            g_in_vert = ev->key.scancode == SDL_SCANCODE_DOWN || ev->key.scancode == SDL_SCANCODE_S;
            return IN_NEXT;
        case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: case SDL_SCANCODE_SPACE: case SDL_SCANCODE_Z: return IN_OK;
        case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_X: return IN_ESC;
        default: return IN_PAINT;
        }
    case SDL_EVENT_GAMEPAD_ADDED:
        if (!SDL_GetGamepadFromID(ev->gdevice.which) && winopts_pad_allowed(ev->gdevice.which)) SDL_OpenGamepad(ev->gdevice.which);
        return IN_NONE;
    case SDL_EVENT_GAMEPAD_REMOVED: { SDL_Gamepad *gp = SDL_GetGamepadFromID(ev->gdevice.which); if (gp) SDL_CloseGamepad(gp); g_pad_look = 0; stick = 0; return IN_PAINT; }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        pad_note(ev->gbutton.which);
        switch (ev->gbutton.button) {
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: case SDL_GAMEPAD_BUTTON_DPAD_UP: g_in_vert = ev->gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_UP; return IN_PREV;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: case SDL_GAMEPAD_BUTTON_DPAD_DOWN: g_in_vert = ev->gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_DOWN; return IN_NEXT;
        case SDL_GAMEPAD_BUTTON_SOUTH: case SDL_GAMEPAD_BUTTON_START: return IN_OK;
        case SDL_GAMEPAD_BUTTON_EAST: return IN_ESC;
        case SDL_GAMEPAD_BUTTON_NORTH: full_toggle(); return IN_PAINT;
        default: return IN_PAINT;
        }
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        if (ev->gaxis.axis != SDL_GAMEPAD_AXIS_LEFTX && ev->gaxis.axis != SDL_GAMEPAD_AXIS_LEFTY) return IN_NONE;
        int bit = 1 << ev->gaxis.axis, v = ev->gaxis.value;
        g_in_vert = ev->gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY;
        if (abs(v) < 11500) stick &= ~bit;
        if (abs(v) < 19700 || stick & bit) return IN_NONE;
        stick |= bit;
        pad_note(ev->gaxis.which);
        return v < 0 ? IN_PREV : IN_NEXT;
    }
    case SDL_EVENT_MOUSE_MOTION: {
        if (g_at) return IN_NONE;  /* the look page: the hand chooses a look, so it does not follow the pointer */
        int b = at_button(ev->motion.x, ev->motion.y, nb);
        if (b == g_hover_btn) return IN_NONE;
        g_hover_btn = b;
        if (b < 0 || b == g_focus) return IN_NONE;
        g_focus = b;
        return IN_PAINT;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (ev->button.button != SDL_BUTTON_LEFT) return IN_NONE;
        g_pad_look = 0;
        press = at_button(ev->button.x, ev->button.y, nb);
        if (press >= 0) g_focus = press;
        return IN_PAINT;
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        if (ev->button.button != SDL_BUTTON_LEFT) return IN_NONE;
        int b = at_button(ev->button.x, ev->button.y, nb), same = b >= 0 && b == press;
        press = -1;
        g_in_mouse = same;
        return same ? IN_OK : IN_NONE;
    }
    default: return IN_NONE;
    }
}

/* ---- scripted input (tests, as the game's --key / --shot): FFD_FR_SCRIPT="shot:a.bmp;key:return;pad:south;click:640,400;size:800x600;close;wait:500",
 * real SDL events; each page takes the next steps until it returns. shot: = the page as shown, FFD_FR_PROGRESS_SHOT = the progress page at 30 % */
static int script_step(void) {
    static const char *s;
    static int init;
    static uint64_t until;
    if (!init) { init = 1; s = getenv("FFD_FR_SCRIPT"); }
    if (!s || !*s) return 0;
    if (until) { if (SDL_GetTicks() < until) return 0; until = 0; }
    char t[600];
    size_t n = strcspn(s, ";");
    snprintf(t, sizeof t, "%.*s", (int)(n < sizeof t ? n : sizeof t - 1), s);
    s += n + (s[n] == ';');
    rt_log("first run: script %s\n", t);
    SDL_Event e;
    SDL_zero(e);
    if (!strncmp(t, "shot:", 5)) {
        SDL_Surface *c = SDL_CreateSurfaceFrom(g_cv.w, g_cv.h, SDL_PIXELFORMAT_RGBA32, g_cv.px, g_cv.w * 4);
        if (!c || !SDL_SaveBMP(c, t + 5)) rt_log("first run: shot: %s\n", SDL_GetError());
        SDL_DestroySurface(c);
    } else if (!strncmp(t, "key:", 4)) {
        e.type = SDL_EVENT_KEY_DOWN; e.key.windowID = SDL_GetWindowID(g_w); e.key.scancode = SDL_GetScancodeFromName(t + 4); e.key.down = true;
        SDL_PushEvent(&e);
    } else if (!strncmp(t, "pad:", 4)) {
        e.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN; e.gbutton.button = (Uint8)(!strcmp(t + 4, "south") ? SDL_GAMEPAD_BUTTON_SOUTH : SDL_GetGamepadButtonFromString(t + 4)); e.gbutton.down = true;
        SDL_PushEvent(&e);
    } else if (!strncmp(t, "click:", 6)) {  /* page units */
        float x = 0, y = 0;
        int w = 1, h = 1;
        sscanf(t + 6, "%f,%f", &x, &y);
        SDL_GetWindowSize(g_w, &w, &h);
        e.type = SDL_EVENT_MOUSE_MOTION; e.motion.windowID = SDL_GetWindowID(g_w); e.motion.x = (OX + x * K) * w / g_cv.w; e.motion.y = (OY + y * K) * h / g_cv.h;
        SDL_PushEvent(&e);
        float mx = e.motion.x, my = e.motion.y;
        for (int k = 0; k < 2; k++) {
            SDL_zero(e);
            e.type = k ? SDL_EVENT_MOUSE_BUTTON_UP : SDL_EVENT_MOUSE_BUTTON_DOWN; e.button.windowID = SDL_GetWindowID(g_w); e.button.button = SDL_BUTTON_LEFT; e.button.x = mx; e.button.y = my;
            SDL_PushEvent(&e);
        }
    } else if (!strncmp(t, "size:", 5)) {
        int w, h;
        if (sscanf(t + 5, "%dx%d", &w, &h) == 2) { SDL_SetWindowSize(g_w, w, h); SDL_SyncWindow(g_w); }
    } else if (!strncmp(t, "wait:", 5)) until = SDL_GetTicks() + (uint64_t)atoi(t + 5);
    else if (!strcmp(t, "close")) { e.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED; e.window.windowID = SDL_GetWindowID(g_w); SDL_PushEvent(&e); }
    return 1;
}

int fr_box(const fr_page_t *p) {
    g_focus = p->focus;
    g_hover_btn = -1;
    rt_log("first run: page \"%s\"\n", p->title);
    draw_box(p);
    for (;;) {
        SDL_Event ev;
        mouse_idle_tick(g_w);
        int had = SDL_WaitEventTimeout(&ev, 50), in = had ? input(&ev, p->nbtn) : IN_NONE;
        if (!had) { script_step(); continue; }
        switch (in) {
        case IN_PREV: case IN_NEXT: if (p->nbtn > 1) g_focus = (g_focus + (in == IN_PREV ? p->nbtn - 1 : 1)) % p->nbtn; draw_box(p); break;
        case IN_OK: rt_log("first run: \"%s\"\n", p->btn[g_focus]); return g_focus;
        case IN_ESC: if (p->esc) { rt_log("first run: \"%s\" (Esc / B)\n", p->btn[p->nbtn - 1]); return p->nbtn - 1; } break;
        case IN_CLOSE: rt_log("first run: window closed\n"); return -1;
        case IN_PAINT: draw_box(p); break;
        default: break;
        }
    }
}

/* ---- "How should your game look?" and "Customize Pixel Mode" as pages of the first run: the menu's own pages (lookpage.c, custpage.c) on this
 * window's canvas. Only g_settings changes; the caller writes the file when the game starts ---- */
static int pictures(void (*draw)(void)) {  /* one turn while pictures are being made: 1 = one is ready and the page was drawn again */
    uint64_t sig = 0;
    bp_sig = &sig;  /* asks for the pictures again without drawing (lookpic_step works only on what is still asked for) */
    draw();
    bp_sig = NULL;
    return lookpic_step();
}
static custpage_t g_cust;
static int g_cust_row;
static void cust_inside(void) { custpage_draw(&g_cust); }
static int draw_cust(void) {
    static const int btn[2] = {OVG_DPAD_LR, OVG_B};
    static const char *const label[2] = {"Change", "Back"};
    custpage_fill(&g_cust, g_cust_row);
    frame_begin();
    mk_canvas(&g_cv, K, OX, OY, MK_WIN_X, MK_WIN_Y, MK_WIN_W, MK_WIN_H);
    cust_inside();
    mk_canvas_back();
    draw_keys(btn, label, 2);
    present();
    return mk_waits();
}
static int cust_at(float x, float y) {  /* custpage_at's row * 4 + part, CUST_BACK, -1 */
    float px, py;
    const float wx = OX + x * K, wy = OY + y * K;
    if (mk_back_at(wx, wy)) return CUST_BACK;
    return mk_point(wx, wy, &px, &py) ? custpage_at(&g_cust, px, py) : -1;
}
static int fr_cust(void) {  /* 0 = Back, -1 = the window was closed */
    int rc = 0, waits;
    g_cust_row = 0;
    if (!custpage_fill(&g_cust, 0)) return 0;
    g_at = cust_at;
    rt_log("first run: page \"Customize Pixel Mode\"\n");
    waits = draw_cust();
    for (;;) {
        SDL_Event ev;
        int had;
        mouse_idle_tick(g_w);
        if (waits) { if (pictures(cust_inside)) waits = draw_cust(); had = SDL_PollEvent(&ev); }
        else { had = SDL_WaitEventTimeout(&ev, 50); if (!had) { script_step(); continue; } }
        const int in = had ? input(&ev, 1) : IN_NONE, n = g_cust.n;
        if (in == IN_NONE) continue;
        if (in == IN_CLOSE) { rc = -1; rt_log("first run: window closed\n"); break; }
        if (in == IN_ESC) break;
        if ((in == IN_PREV || in == IN_NEXT) && g_in_vert) g_cust_row = (g_cust_row + (in == IN_PREV ? n - 1 : 1)) % n;
        else if (in == IN_PREV || in == IN_NEXT) custpage_step(g_cust_row, in == IN_PREV ? -1 : 1);
        else if (in == IN_OK && !g_in_mouse) custpage_step(g_cust_row, 1);
        else if (in == IN_OK) {  /* the pointer: Back, a row, or a row's arrow */
            if (g_focus == CUST_BACK) break;
            if (g_focus >= 0 && g_focus / 4 < n) { g_cust_row = g_focus / 4; if (g_focus % 4) custpage_step(g_cust_row, g_focus % 4 == CUST_LEFT ? -1 : 1); }
        }
        waits = draw_cust();
    }
    if (rc == 0) rt_log("first run: \"Back\" (Customize)\n");
    g_at = lookpage_first_at;
    return rc;
}
static lookfirst_t g_lookp;
static void look_inside(void) { lookpage_first_draw(&g_lookp); }
static int draw_look(void) {
    static const int btn[2] = {OVG_A, OVG_B};
    static const char *const label[2] = {"Select", "Back"};
    g_lookp.focus = g_focus; g_lookp.chosen = look_now(&g_settings); g_lookp.pack = look_pack(&g_settings);
    frame_begin();
    bp_way_style = key_style();
    mk_canvas(&g_cv, K, OX, OY, MK_WIN_X, MK_WIN_Y, MK_WIN_W, MK_WIN_H);
    look_inside();
    draw_keys(btn, label, 2);
    present();
    return mk_waits();
}
int fr_look(void) {
    int rc = -1, waits;
    custpage_fill(&g_cust, 0);  /* (the kinds that have pictures are known from here on: look_now) */
    g_focus = look_now(&g_settings);  /* the first visit: "All pixel art" is chosen already, the import has set it */
    if (g_focus == LOOK_CUSTOM) g_focus = LOOK1_START;
    g_hover_btn = -1;
    g_at = lookpage_first_at;
    rt_log("first run: page \"How should your game look?\"\n");
    waits = draw_look();
    for (;;) {
        SDL_Event ev;
        int had, in;
        mouse_idle_tick(g_w);
        if (waits) { if (pictures(look_inside)) waits = draw_look(); had = SDL_PollEvent(&ev); }
        else { had = SDL_WaitEventTimeout(&ev, 50); if (!had) { script_step(); continue; } }
        in = had ? input(&ev, LOOK1_N) : IN_NONE;
        if (in == IN_NONE) continue;
        const int chosen = look_now(&g_settings);
        if (in == IN_CLOSE) { rt_log("first run: window closed\n"); break; }
        if (in == IN_ESC || (in == IN_OK && g_focus == LOOK1_BACK)) { rc = -2; rt_log("first run: \"Back\"\n"); break; }
        if ((in == IN_PREV || in == IN_NEXT) && g_in_vert) {  /* up / down: between the cards and the buttons */
            if (in == IN_NEXT && g_focus <= LOOK_HD) g_focus = LOOK1_START;
            else if (in == IN_PREV && g_focus > LOOK_HD) g_focus = chosen <= LOOK_HD ? chosen : LOOK_PIXEL;
        } else if (in == IN_PREV || in == IN_NEXT) {  /* left / right: along the row */
            const int lo = g_focus <= LOOK_HD ? LOOK_PIXEL : LOOK1_CUSTOM, hi = g_focus <= LOOK_HD ? LOOK_HD : LOOK1_BACK, to = g_focus + (in == IN_PREV ? -1 : 1);
            if (to >= lo && to <= hi) g_focus = to;
        } else if (in == IN_OK && g_focus <= LOOK_HD) {  /* a press on a card chooses that look; then "Start game" */
            look_set(&g_settings, g_focus);
            rt_log("first run: look %d chosen\n", g_focus);
            g_focus = LOOK1_START;
        } else if (in == IN_OK && g_focus == LOOK1_CUSTOM) {
            if (fr_cust() < 0) break;
            g_focus = LOOK1_START;
        } else if (in == IN_OK && g_focus == LOOK1_START) { rc = 0; rt_log("first run: look %d, \"Start game\"\n", chosen); break; }
        waits = draw_look();
    }
    g_at = NULL;
    lookpic_free();
    return rc;
}

int fr_progress(const char *title, const char *phase, const char *note, int pct, const char *stop) {
    const int can_quit = stop && !strcmp(stop, "Quit"), button = stop && !can_quit;
    int cancel = 0;
    static float y;
    static char last_phase[200], last_title[200];  /* (the words, not their address: a caller counts up in one buffer) */
    static int last_style;
    int quit = 0;
    SDL_Event ev;
    mouse_idle_tick(g_w);
    while (SDL_PollEvent(&ev)) { int in = input(&ev, button); if (in == IN_CLOSE || (in == IN_ESC && can_quit)) quit = 1; else if (button && (in == IN_ESC || in == IN_OK)) cancel = 1; }
    if (quit) rt_log("first run: quit while importing\n");
    if (cancel && !quit) { g_back_ok = 0; return 2; }
    int same = g_back_ok && !strcmp(phase, last_phase) && !strcmp(title, last_title) && key_style() == last_style;
    if (same && pct == g_last_pct) return quit;
    if (!same) {  /* everything but the bar is drawn once per phase */
        static const int B = OVG_B;
        frame_begin();
        y = button ? bp_progress_cancel(title, phase, note, stop) : bp_progress(title, phase, note);
        draw_keys(&B, &stop, stop ? 1 : 0);
        ov_begin(&g_back, g_cv.w, g_cv.h, 0);
        memcpy(g_back.px, g_cv.px, (size_t)g_cv.w * g_cv.h * 4);
        g_back_ok = 1;
    } else memcpy(g_cv.px, g_back.px, (size_t)g_cv.w * g_cv.h * 4);
    bp_bar(y, pct);
    present();
    static int shot;
    const char *ps = getenv("FFD_FR_PROGRESS_SHOT");
    if (ps && shot != (can_quit ? 1 : 2) && pct >= 30) {
        SDL_Surface *c = SDL_CreateSurfaceFrom(g_cv.w, g_cv.h, SDL_PIXELFORMAT_RGBA32, g_cv.px, g_cv.w * 4);
        char two[600];
        snprintf(two, sizeof two, "%s%s", ps, can_quit ? "" : ".2.bmp");
        shot = can_quit ? 1 : 2;
        if (c) { SDL_SaveBMP(c, two); SDL_DestroySurface(c); }
    }
    const char *qp = getenv("FFD_FR_QUIT_AT"), *qe = getenv("FFD_FR_QUIT_EVENT");  /* tests: Esc at this percentage; FFD_FR_QUIT_EVENT=2: on the download's page */
    if (qp && (qe && *qe == '2' ? button : can_quit) && pct >= atoi(qp)) {
        SDL_Event e; SDL_zero(e);
        if (qe) e.type = SDL_EVENT_QUIT;  /* tests: the window's close button instead (memory checks of the import) */
        else { e.type = SDL_EVENT_KEY_DOWN; e.key.scancode = SDL_SCANCODE_ESCAPE; e.key.down = true; }
        SDL_PushEvent(&e);
    }
    qp = getenv("FFD_FR_CANCEL_AT");  /* tests: a click on the page's button at this percentage */
    if (qp && button && pct >= atoi(qp)) { SDL_Event e; SDL_zero(e); e.type = SDL_EVENT_KEY_DOWN; e.key.scancode = SDL_SCANCODE_RETURN; e.key.down = true; SDL_PushEvent(&e); }
    g_last_pct = pct;
    snprintf(last_phase, sizeof last_phase, "%s", phase); snprintf(last_title, sizeof last_title, "%s", title); last_style = key_style();
    return quit;
}

void fr_idle(void) {
    SDL_Event ev;
    int paint = 0;
    SDL_PumpEvents();
    while (SDL_PeepEvents(&ev, 1, SDL_GETEVENT, SDL_EVENT_WINDOW_FIRST, SDL_EVENT_WINDOW_LAST) > 0) { paint |= ev.type == SDL_EVENT_WINDOW_EXPOSED; if (ev.type == SDL_EVENT_WINDOW_RESIZED) size_note(); }
    full_by_system();  /* (its events are gone with the others) */
    if (paint && g_cv.px) {
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(g_w, &w, &h);
        if (w == g_cv.w && h == g_cv.h) present();
    }
    SDL_FlushEvents(SDL_EVENT_KEY_DOWN, SDL_EVENT_MOUSE_REMOVED);
    SDL_FlushEvents(SDL_EVENT_GAMEPAD_AXIS_MOTION, SDL_EVENT_GAMEPAD_BUTTON_UP);
}
#endif
