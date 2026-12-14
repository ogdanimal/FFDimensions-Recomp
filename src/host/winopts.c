/* Window options shared by the window hosts, see winopts.h (moved out of main_sdl.c so 1.1.3's main_win.c uses the same code). */
#include "winopts.h"
#include "winfit.h"
#include "remap.h"
#include "settings.h"
#include "../gfx/gl1.h"
#include "../runtime/runtime.h"

#include <stdlib.h>
#include <string.h>

static SDL_Window *g_win;
static int g_last_fs = WM_BORDERLESS;

void winopts_init(SDL_Window *win) {
    g_win = win;
    if (g_settings.window_mode != WM_WINDOWED) g_last_fs = g_settings.window_mode;
}

void winopts_apply_window(void) {
    const settings_t *st = &g_settings;
    if (st->window_mode == WM_WINDOWED) {
        SDL_SetWindowFullscreen(g_win, false);
        if (SDL_GetWindowFlags(g_win) & SDL_WINDOW_MAXIMIZED) SDL_RestoreWindow(g_win);
        SDL_SetWindowSize(g_win, st->width, st->height);
    } else {
        const SDL_DisplayMode *mode = NULL;
        SDL_DisplayMode m;
        if (st->window_mode == WM_EXCLUSIVE) {  /* the display mode closest to the chosen size, else the desktop's */
            SDL_DisplayID d = SDL_GetDisplayForWindow(g_win);
            const SDL_DisplayMode *desk = SDL_GetDesktopDisplayMode(d);
            if (SDL_GetClosestFullscreenDisplayMode(d, st->width, st->height, 0.0f, true, &m)) mode = &m;
            else mode = desk;
            if (!mode) rt_log("settings: no display mode (%s), borderless instead\n", SDL_GetError());
            /* W 12-13: the desktop's own size needs no mode change. Asking for it anyway made SDL call ChangeDisplaySettingsEx with the
             * current settings, which a display whose current mode is not in its enumerated list refuses (4K 240 Hz: DISP_CHANGE_BADMODE),
             * and the window stayed windowed at the full display size. Same picture without the risk: the desktop mode (no change). */
            if (mode && desk && mode->w == desk->w && mode->h == desk->h) {
                rt_log("settings: exclusive at the desktop size %dx%d: no display mode change (fullscreen on the desktop mode)\n", desk->w, desk->h);
                mode = NULL;
            }
        }
        if (!SDL_SetWindowFullscreenMode(g_win, mode)) rt_log("settings: SetWindowFullscreenMode: %s\n", SDL_GetError());
        if (!SDL_SetWindowFullscreen(g_win, true)) {
            rt_log("settings: SetWindowFullscreen: %s\n", SDL_GetError());
            if (mode) {  /* the display mode could not be set: a real borderless fullscreen instead of the window it left behind */
                rt_log("settings: display mode %dx%d @ %.2f Hz could not be set: borderless fullscreen instead\n", mode->w, mode->h, mode->refresh_rate);
                SDL_SetWindowFullscreenMode(g_win, NULL);
                if (!SDL_SetWindowFullscreen(g_win, true)) rt_log("settings: borderless fullscreen failed too: %s\n", SDL_GetError());
            }
        }
    }
    SDL_SyncWindow(g_win);
    if (st->window_mode == WM_WINDOWED) winopts_fit_window("size");
    int w = 0, h = 0;
    SDL_GetWindowSize(g_win, &w, &h);
    rt_log("settings: window mode %d, size %dx%d (asked %dx%d)\n", st->window_mode, w, h, st->width, st->height);
}

/* windowed: the whole window (borders and title bar included) inside the display's usable area (winfit.h; W 12-13: a saved 3840x2160 on a
 * 4K desktop had its title bar above the screen and its bottom under the taskbar). At start-up, after a size change, and when the window
 * moves to another display or its scale changes (the borders change size with the DPI). Not fullscreen, maximised or minimised windows. */
static const char *g_fit_pending;  /* a fit held back while a mouse button is down (winopts_fit_poll) */
int winopts_fit_window(const char *why) {
    /* ORCH review 12-13: DISPLAY_CHANGED / DISPLAY_SCALE_CHANGED can arrive while the user drags the window to another display (macOS / X11
     * deliver them during the drag; Windows after its move loop): never resize or move a window under the cursor, fit after the release */
    int moving = why && (!strcmp(why, "display") || !strcmp(why, "scale"));  /* start-up / size: no drag can be going on */
    if (g_win && moving && (SDL_GetGlobalMouseState(NULL, NULL) & (SDL_BUTTON_LMASK | SDL_BUTTON_RMASK))) {
        if (!g_fit_pending) rt_log("window fit (%s): held until the mouse button is released\n", why);
        g_fit_pending = why;
        return 0;
    }
    g_fit_pending = NULL;
    static int no_fit = -1;  /* FFD_NO_WINFIT=1: test tools that need an exact --size larger than the desktop (4K shots on a 1440p Mac) */
    if (no_fit < 0 && (no_fit = getenv("FFD_NO_WINFIT") && atoi(getenv("FFD_NO_WINFIT")) != 0)) rt_log("window fit: off (FFD_NO_WINFIT)\n");
    if (no_fit) return 0;
    if (!g_win || g_settings.window_mode != WM_WINDOWED ||
        (SDL_GetWindowFlags(g_win) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED)))
        return 0;
    SDL_DisplayID d = SDL_GetDisplayForWindow(g_win);
    SDL_Rect u;
    if (!d || !SDL_GetDisplayUsableBounds(d, &u) || u.w <= 0 || u.h <= 0) return 0;
    int t = 0, l = 0, b = 0, r = 0;
    if (!SDL_GetWindowBordersSize(g_win, &t, &l, &b, &r)) t = l = b = r = 0;  /* Wayland / no window manager: none known */
    winfit_rect c = {0, 0, 0, 0}, u2 = {u.x, u.y, u.w, u.h};
    SDL_GetWindowPosition(g_win, &c.x, &c.y);
    SDL_GetWindowSize(g_win, &c.w, &c.h);
    winfit_rect o = c, us[16];
    int nd = 0, title_ok = 0;
    SDL_DisplayID *ds = SDL_GetDisplays(&nd);
    int k = 0;
    for (int i = 0; ds && i < nd && k < 16; i++) {
        SDL_Rect ub;
        if (ds[i] != d && SDL_GetDisplayUsableBounds(ds[i], &ub)) us[k++] = (winfit_rect){ub.x, ub.y, ub.w, ub.h};  /* the OTHER displays */
    }
    SDL_free(ds);
    title_ok = winfit_title_reachable(us, k, l, t, r, c);  /* Fable N6: stacked displays (own display: the rule as before) */
    if (!winfit(u2, l, t, r, b, title_ok, &c)) return 0;
    if (c.w != o.w || c.h != o.h) SDL_SetWindowSize(g_win, c.w, c.h);
    SDL_SetWindowPosition(g_win, c.x, c.y);
    SDL_SyncWindow(g_win);
    int fx = 0, fy = 0, fw = 0, fh = 0;
    SDL_GetWindowPosition(g_win, &fx, &fy);
    SDL_GetWindowSize(g_win, &fw, &fh);
    /* the target first: X11 applies the position of a hidden window only when it is shown ("now" is what SDL reports at this point) */
    rt_log("window fit (%s): %dx%d at %d,%d -> %dx%d at %d,%d (usable %dx%d at %d,%d, borders l %d t %d r %d b %d; now %dx%d at %d,%d)\n", why,
           o.w, o.h, o.x, o.y, c.w, c.h, c.x, c.y, u.w, u.h, u.x, u.y, l, t, r, b, fw, fh, fx, fy);
    return 1;
}

void winopts_apply_vsync(void) { if (!getenv("FFD_NO_VSYNC")) gl1_set_vsync(g_settings.vsync); }

static int cmp_size(const void *a, const void *b) {
    const int *x = a, *y = b;
    return x[0] != y[0] ? x[0] - y[0] : x[1] - y[1];
}

/* every frame: a fit held back by a mouse button runs once the button is up */
void winopts_fit_poll(void) {
    if (g_fit_pending && !(SDL_GetGlobalMouseState(NULL, NULL) & (SDL_BUTTON_LMASK | SDL_BUTTON_RMASK))) winopts_fit_window(g_fit_pending);
}

/* the size row's choices: the display's fullscreen modes (exclusive), else common 16:9 window sizes that fit */
int winopts_sizes(int out[][2], int max) {
    int n = 0;
    SDL_DisplayID d = SDL_GetDisplayForWindow(g_win);
    if (g_settings.window_mode == WM_EXCLUSIVE) {
        int cnt = 0;
        SDL_DisplayMode **modes = SDL_GetFullscreenDisplayModes(d, &cnt);
        for (int i = 0; modes && i < cnt && n < max; i++) {
            int dup = 0;
            for (int k = 0; k < n; k++) dup |= out[k][0] == modes[i]->w && out[k][1] == modes[i]->h;
            if (!dup) { out[n][0] = modes[i]->w; out[n][1] = modes[i]->h; n++; }
        }
        SDL_free(modes);
    }
    if (n == 0) {
        static const int presets[][2] = {{960, 540}, {1280, 720}, {1600, 900}, {1920, 1080}, {2560, 1440}, {3200, 1800}, {3840, 2160}};
        SDL_Rect r = {0, 0, 1 << 20, 1 << 20};
        if (!SDL_GetDisplayUsableBounds(d, &r)) r.w = r.h = 1 << 20;
        int bt = 0, bl = 0, bb = 0, br = 0;  /* a size fits with its borders (winopts_fit_window would shrink it otherwise) */
        if (SDL_GetWindowBordersSize(g_win, &bt, &bl, &bb, &br)) { r.w -= bl + br; r.h -= bt + bb; }
        for (size_t i = 0; i < sizeof presets / sizeof presets[0] && n < max; i++)
            if (n == 0 || (presets[i][0] <= r.w && presets[i][1] <= r.h)) { out[n][0] = presets[i][0]; out[n][1] = presets[i][1]; n++; }
    }
    qsort(out, (size_t)n, sizeof out[0], cmp_size);
    return n;
}

void winopts_note_size(void) {
    if (g_settings.window_mode != WM_WINDOWED || (SDL_GetWindowFlags(g_win) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED |
                                                                              SDL_WINDOW_MINIMIZED)))
        return;
    int w = 0, h = 0;
    if (SDL_GetWindowSize(g_win, &w, &h) && w > 0 && h > 0) { g_settings.width = w; g_settings.height = h; }
}

void winopts_toggle_fullscreen(void) {
    winopts_note_size();
    if (g_settings.window_mode == WM_WINDOWED) g_settings.window_mode = g_last_fs;
    else { g_last_fs = g_settings.window_mode; g_settings.window_mode = WM_WINDOWED; }
    winopts_apply_window();
    settings_save();
}

/* macOS: the green window button / Ctrl+Cmd+F enter or leave Cocoa fullscreen behind our back: follow it, so F11 and the menu's
 * Display row start from the real state (the flag is checked because the events arrive late) */
void winopts_system_fullscreen(int entered) {
    int fs = (SDL_GetWindowFlags(g_win) & SDL_WINDOW_FULLSCREEN) != 0;
    if (entered && g_settings.window_mode == WM_WINDOWED && fs) {
        winopts_note_size();
        g_settings.window_mode = WM_BORDERLESS;  /* what the system did: Cocoa's fullscreen Space = SDL's desktop fullscreen */
        rt_log("settings: window entered fullscreen on its own (green button)\n");
        settings_save();  /* v0.1.2 (backlog #3): remembered for the next start, like F11 / Alt+Enter */
    } else if (!entered && g_settings.window_mode != WM_WINDOWED && !fs) {
        g_last_fs = g_settings.window_mode;
        g_settings.window_mode = WM_WINDOWED;
        rt_log("settings: window left fullscreen on its own\n");
        settings_save();
    }
}

int winopts_button_of_scancode(SDL_Scancode sc) {  /* owner 12-12: the remap (remap.c; defaults = arrows / WASD, Enter / Z = A, Esc / X = B,
                                                    * C = X, V = Y, Q = L, E = R, Backspace = Start; Tab and Shift are fast-forward / run) */
    int a = remap_action_of_key((int)sc);
    return a >= 0 && a < PB_COUNT ? a : -1;
}

int winopts_stick2_of_scancode(int sc) {  /* step 6h: shared by both window hosts */
    switch (sc) {
    case SDL_SCANCODE_I: return PB_UP;
    case SDL_SCANCODE_K: return PB_DOWN;
    case SDL_SCANCODE_J: return PB_LEFT;
    case SDL_SCANCODE_L: return PB_RIGHT;
    default: return -1;
    }
}
int winopts_button_of_pad(int b) {  /* the remap (remap.c; defaults: d-pad, south = A, east = B, west = X, north = Y, shoulders L / R, Start) */
    int a = remap_action_of_pad(b);
    return a >= 0 && a < PB_COUNT ? a : -1;
}

static int g_scripted;
void winopts_set_scripted(int on) { g_scripted = on; }
int winopts_pad_allowed(SDL_JoystickID id) {
    if (!g_scripted || SDL_IsJoystickVirtual(id)) return 1;
#ifdef __ANDROID__
    return 1;  /* 12-14 (ORCH): a scripted run on a handheld (the RP5 test device) keeps its built-in pad, so the test sees the gamepad path
                * players use (glyphs, mapping, stick, triggers), not Android key events; the desktop rule (no stray real pads) stays */
#endif
    static SDL_JoystickID told[8];
    for (int i = 0; i < 8; i++) if (told[i] == id) return 0;
    for (int i = 0; i < 8; i++) if (!told[i]) { told[i] = id; break; }
    rt_log("gamepad: %s left closed (scripted test run: only virtual pads)\n", SDL_GetGamepadNameForID(id) ? SDL_GetGamepadNameForID(id) : "a pad");
    return 0;
}

/* the per-pad stick and trigger state (padstate.h; unit test tools/win/padstate-test.c) */
#include "padstate.h"
void winopts_pad_stick(unsigned which, int axis_y, float v, float *x, float *y) { padstate_stick(which, axis_y, v, x, y); }
int winopts_pad_trigger(unsigned which, int t, int value) { return padstate_trigger(which, t, value); }
int winopts_pad_release(unsigned which) { return padstate_release(which); }

/* Shift+Esc quits only when pressed twice within 2 s (ORCH 12-12: Shift is the run key, Esc is B, so one Shift+Esc while running must
 * not quit). The chord stays Shift+Esc whatever the remap says. Key repeats do not count. 1 = quit now; 0 = first press (armed: the key
 * then acts as a plain Esc). */
int winopts_quit_chord(uint64_t ms, int repeat) {
    static uint64_t armed;
    if (repeat) return 0;
    if (armed && ms - armed <= 2000) { armed = 0; return 1; }
    armed = ms ? ms : 1;
    return 0;
}

void winopts_stick_as_dpad(float x, float y, int on[4], void (*button)(int pb, int down, void *user), void *user) {
    float v[4] = {-y, y, -x, x}, dz = keys_deadzone();  /* the dead zone row: off below dz + 0.1, on above max(0.6, dz + 0.25) (25 %: 0.35 / 0.6) */
    float off = dz + 0.1f, onv = dz + 0.25f > 0.6f ? dz + 0.25f : 0.6f;
    for (int k = 0; k < 4; k++) {
        int n = on[k] ? v[k] > off : v[k] > onv;
        if (n != on[k]) button(PB_UP + k, on[k] = n, user);
    }
}

int winopts_button_of_name(const char *name) {  /* script key names (up down left right a/confirm b x l r start y), as game.c's --key */
    static const char *names[PB_COUNT] = {"up", "down", "left", "right", "a", "b", "x", "l", "r", "start", "y"};
    if (!strcmp(name, "confirm")) return PB_A;
    for (int i = 0; i < PB_COUNT; i++) if (!strcmp(name, names[i])) return i;
    return -1;
}
