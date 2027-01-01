/* Window options shared by the window hosts, see winopts.h (moved out of main_sdl.c so 1.1.3's main_win.c uses the same code). */
#include "../runtime/artkeep.h"
#include "winopts.h"
#include "hidewin.h"
#include "reopen.h"
#include "winfit.h"
#include "remap.h"
#include "settings.h"
#include "../gfx/gl1.h"
#include "../runtime/runtime.h"
#include "../runtime/testhooks.h"
#include "../runtime/ff.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static SDL_Window *g_win;
static void fp_before_present(void);
static int g_last_fs = WM_BORDERLESS;

#ifdef __APPLE__
/* full screen at the start (M 12-26): right after another full-screen program closed (this game before it, say), macOS is still leaving that one's space
 * and sometimes drops the wish without a word: the game stayed a window. So look half a second later, and ask the window itself, twice at most */
int mac_fullscreen_ask(void *nswindow);  /* shareout_mac.m */
static uint64_t g_fs_look;          /* when to look (SDL ticks); 0 = no more */
static int g_fs_start, g_fs_left;   /* the start wants full screen; tries left */
static void fs_poll(void) {
    if (!g_fs_look || SDL_GetTicks() < g_fs_look) return;
    const int full = (SDL_GetWindowFlags(g_win) & SDL_WINDOW_FULLSCREEN) != 0;
    g_fs_look = 0;
    if (full && g_fs_left < 2) rt_log("settings: full screen is there now\n");
    if (full || g_settings.window_mode == WM_WINDOWED || g_fs_left-- <= 0) return;
    if (!mac_fullscreen_ask(SDL_GetPointerProperty(SDL_GetWindowProperties(g_win), SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, NULL))) return;
    rt_log("settings: full screen has not come, asked again\n");
    g_fs_look = SDL_GetTicks() + 1500;
}
#endif

void winopts_init(SDL_Window *win) {
    g_win = win;
#ifdef __APPLE__
    g_fs_start = g_settings.window_mode != WM_WINDOWED && !hidewin_on();
#endif
    gl1_set_before_present(fp_before_present);  /* v0.5.0 even presents (below) */
    if (g_settings.window_mode != WM_WINDOWED) g_last_fs = g_settings.window_mode;
    reopen_window(win);  /* opened again by itself: where it was, before it is shown and before fullscreen takes its display */
}

/* the first run's window, now the game's (0.9.3.1): it is in the player's mode and size already; only what differs is done (an exclusive mode, --size) */
void winopts_taken(int w, int h) {
    int cw = 0, ch = 0;
    const int full = (SDL_GetWindowFlags(g_win) & SDL_WINDOW_FULLSCREEN) != 0;
    SDL_GetWindowSize(g_win, &cw, &ch);
    if (g_settings.window_mode == WM_EXCLUSIVE || full != (g_settings.window_mode != WM_WINDOWED)) winopts_apply_window();
    else if (!full && (cw != w || ch != h) && !(SDL_GetWindowFlags(g_win) & SDL_WINDOW_MAXIMIZED)) { SDL_SetWindowSize(g_win, w, h); SDL_SyncWindow(g_win); winopts_fit_window("size"); }
    rt_log("first run: its window goes on as the game's (%dx%d%s)\n", cw, ch, full ? ", full screen" : "");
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
#ifdef __APPLE__
    g_fs_look = g_fs_start ? SDL_GetTicks() + 500 : 0;  /* (any later call is the player's: no more looking) */
    g_fs_left = 2;
    g_fs_start = 0;
#endif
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
#ifdef __APPLE__
    fs_poll();
#endif
#if FFD_TEST_HOOKS
    reopen_frame(g_win);
#endif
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

/* The controller UI picks button glyphs by the pad that was last used (ctrlui.c), and what its back buttons are called (remap.c); both window hosts. Unknown and Android's built-in pad = Xbox. */
static int g_no_stick2;
int winopts_pad_stick2(void) { return !g_no_stick2; }
void winopts_pad_used(SDL_JoystickID id) {
    SDL_Gamepad *gp = SDL_GetGamepadFromID(id);
    g_no_stick2 = (gp && !SDL_GamepadHasAxis(gp, SDL_GAMEPAD_AXIS_RIGHTY)) || test_getenv("FFD_TEST_NO_STICK2") != NULL;
    int style = CTRLUI_XBOX;
    switch (gp ? SDL_GetGamepadType(gp) : SDL_GAMEPAD_TYPE_UNKNOWN) {
    case SDL_GAMEPAD_TYPE_PS3: case SDL_GAMEPAD_TYPE_PS4: case SDL_GAMEPAD_TYPE_PS5: style = CTRLUI_PLAYSTATION; break;
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: style = CTRLUI_NINTENDO; break;
    default: break;
    }
    ctrlui_set_pad_type(style);
    if (gp) remap_pad_used(SDL_GetGamepadVendor(gp), SDL_GetGamepadProduct(gp));
}

static int g_scripted;
void winopts_set_scripted(int on) { g_scripted = on; }
int winopts_scripted(void) { return g_scripted; }

/* every frame, both hosts (M 12-22: 1.1.3's never did it): the window's insets in drawing pixels, from the SDL safe area only. The bottom one
 * (owner 12-14): the hint line and the menu page stay above it (wsaxis.h; v0.1.5: no Android minimum any more; the RP5's 54 px black strip it
 * worked around was our own window, BACKLOG #13, now gone). The larger side one (B FULLWIDTH-FIT, W 12-20; a notch / rounded corner): Full
 * width stops short of it (wsaxis.h ws_win_dx). TEST: FFD_TEST_SAFE_INSET=l,t,r,b (window pixels), as the settings menu's */
extern int g_ws_hint_inset, g_ws_side_inset;  /* runtime/ctrlui.c, one copy per engine */
static bool SDLCALL low_memory(void *u, SDL_Event *e) { (void)u; if (e->type == SDL_EVENT_LOW_MEMORY) artkeep_forget(); return true; }  /* Android; also while the game stands still in the background */
void winopts_safe_insets(int win_w, int win_h) {
    static int told;
    if (!told) { told = 1; SDL_AddEventWatch(low_memory, NULL); }
    int l = 0, t = 0, r = 0, b = 0, n = 0;
    SDL_Window **ws = SDL_GetWindows(&n);
    if (ws && n > 0) {
        SDL_Rect sa;
        int ww = 0, wh = 0;
        SDL_GetWindowSize(ws[0], &ww, &wh);
        if (ww > 0 && wh > 0 && SDL_GetWindowSafeArea(ws[0], &sa)) {
            if (sa.h > 0) b = (int)((float)(wh - sa.y - sa.h) * (float)win_h / (float)wh);
            if (sa.w > 0) { l = (int)((float)sa.x * (float)win_w / (float)ww); r = (int)((float)(ww - sa.x - sa.w) * (float)win_w / (float)ww); }
        }
    }
    SDL_free(ws);
    const char *e = test_getenv("FFD_TEST_SAFE_INSET");
    if (e && *e && sscanf(e, "%d,%d,%d,%d", &l, &t, &r, &b) != 4) l = r = b = 0;
    if (r > l) l = r;
    g_ws_side_inset = l > 0 ? l : 0;
    g_ws_hint_inset = b > 0 ? b : 0;
}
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
    int cur = -1;
    for (int k = 0; k < 4; k++) if (on[k]) cur = k;
    const int now = padstate_dpad(v, cur, onv, off);
    if (now == cur) return;
    if (cur >= 0) button(PB_UP + cur, on[cur] = 0, user);
    if (now >= 0) button(PB_UP + now, on[now] = 1, user);
}

static void no_button(int pb, int down, void *user) { (void)pb; (void)down; (void)user; }
void winopts_stick_held(float x, float y, int on[4]) { memset(on, 0, 4 * sizeof *on); winopts_stick_as_dpad(x, y, on, no_button, NULL); }

int winopts_button_of_name(const char *name) {  /* script key names (up down left right a/confirm b x l r start y), as game.c's --key */
    static const char *names[PB_COUNT] = {"up", "down", "left", "right", "a", "b", "x", "l", "r", "start", "y"};
    if (!strcmp(name, "confirm")) return PB_A;
    for (int i = 0; i < PB_COUNT; i++) if (!strcmp(name, names[i])) return i;
    return -1;
}

#ifdef _WIN32
#include <windows.h>
static double proc_cpu_s(void) {  /* TEST stats: this process's CPU time (user + kernel), seconds */
    FILETIME c, e, k, u;
    if (!GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) return 0;
    return ((double)(((uint64_t)k.dwHighDateTime << 32) | k.dwLowDateTime) + (double)(((uint64_t)u.dwHighDateTime << 32) | u.dwLowDateTime)) / 1e7;
}
#else
#include <sys/resource.h>
static double proc_cpu_s(void) {
    struct rusage r;
    if (getrusage(RUSAGE_SELF, &r)) return 0;
    return (double)r.ru_utime.tv_sec + r.ru_utime.tv_usec / 1e6 + (double)r.ru_stime.tv_sec + r.ru_stime.tv_usec / 1e6;
}
#endif
/* ------------------------------------------------------------------ v0.5.0 frame rate
 * The game's logic runs 30 steps per second on its own clock (ff.c quantises it); the host only chooses how often it presents. With
 * vsync in the Fifo mode at the chosen rate = the display's, the present itself paces (no sleep); otherwise (a lower rate, Mailbox
 * low latency, vsync off) a deadline limiter sleeps to 1 / rate (SDL_DelayPrecise; a deadline, so the rate holds on average and a
 * late frame does not shift the next ones; more than 100 ms behind (a stall): start again, no catch-up). A rate that does not
 * divide the display's refresh lands on alternating vblank counts (the settings hint says so). Android: the activity asks the display
 * for the chosen rate (WindowManager preferredRefreshRate), the RP5 can run 120. */
#include <stdarg.h>
#include <stdio.h>
#ifdef _WIN32
#include <windows.h>
#endif
/* TEST FFD_PACE_FILE=path: the pace lines kept in memory and written there at exit, so a run can be measured without any log
 * writes during play (a write to a redirected stderr file blocks ~15.6 ms on Windows: the hitch it would measure) */
static char *g_pf_buf; static size_t g_pf_len, g_pf_cap; static const char *g_pf_path;
static void pf_flush(void) { FILE *f = g_pf_path ? fopen(g_pf_path, "w") : NULL; if (f) { fwrite(g_pf_buf, 1, g_pf_len, f); fclose(f); } }
static void pace_out(const char *fmt, ...) {
    static int init;
    if (!init) { init = 1; g_pf_path = test_getenv("FFD_PACE_FILE"); if (g_pf_path && *g_pf_path) { g_pf_cap = 1 << 20; g_pf_buf = malloc(g_pf_cap); atexit(pf_flush); } else g_pf_path = NULL; }
    va_list ap; va_start(ap, fmt);
    if (g_pf_buf) { int k = vsnprintf(g_pf_buf + g_pf_len, g_pf_cap - g_pf_len, fmt, ap); if (k > 0 && g_pf_len + (size_t)k < g_pf_cap) g_pf_len += (size_t)k; }
    else { char line[600]; vsnprintf(line, sizeof line, fmt, ap); rt_log("%s", line); }
    va_end(ap);
}
static uint64_t g_fp_next, g_fp_wake;  /* g_fp_wake: the limiter's last wake-up (0 = none) */
static int g_fp_stats, g_fp_wn, g_fp_hold;  /* g_fp_hold: the limiter paces (not the Fifo present at the display's rate) */
static double g_fp_period_ms = 16.667;
/* Even presents (ORCH 12-15, Mailbox 60 = the owner's setup): the limiter wakes on time (sd ~0.1 ms) but a frame that runs a logic
 * step takes longer from the wake to its Present than one that only blends, so the presents (what the display shows) were uneven by
 * that difference. gl1 calls this right before each Present: it holds the present until wake + budget, budget = the longest work of
 * the last 60 frames + 0.25 ms (at most 40 % of the frame), so every frame presents at the same offset after its deadline. A frame
 * heavier than the budget presents at once. Cost: up to (budget - this frame's work) of latency, typically 1-2 ms. TEST
 * FFD_PRESENT_HOLD_OFF=1: off (A/B). */
static float g_fp_work[60];
static int g_fp_wi;
static float fp_test_hz(uint64_t ms) {  /* TEST FFD_TEST_DISPLAY_HZ=120 (or 120/60@30: 60 from second 30 on): a made-up screen, for pacing checks */
    static float a = -1, b; static int at;
    if (a < 0) { const char *e = test_getenv("FFD_TEST_DISPLAY_HZ"); a = b = 0; if (e && sscanf(e, "%f/%f@%d", &a, &b, &at) < 3) b = 0; }
    return b > 1 && ms >= (uint64_t)at * 1000 ? b : a;
}
/* The screen's clock: the time of one refresh (SDL's clock, ns) and the time between two; 0 = not known. Windows: a thread waits for real
 * refreshes of the window's own screen, ten times a second. (DwmGetCompositionTimingInfo only estimates them while nothing waits: its times were
 * random in half of the test runs.) A variable refresh rate gives no steady times: not known. Elsewhere: not known yet */
#ifdef _WIN32
typedef struct { HDC dc; UINT adapter; LUID luid; UINT source; } fp_open_t;  /* D3DKMT_OPENADAPTERFROMHDC (d3dkmthk.h) */
typedef struct { UINT adapter, device, source; } fp_wait_t;                  /* D3DKMT_WAITFORVERTICALBLANKEVENT */
typedef struct { UINT adapter; } fp_close_t;                                 /* D3DKMT_CLOSEADAPTER */
static SDL_SpinLock g_vb_lock;
static double g_vb_at, g_vb_every;    /* the last refresh seen and the period, ns; every = 0: not known */
static SDL_AtomicInt g_vb_want;       /* the ms (SDL_GetTicks) the clock was last asked for */
static int vb_test(void) {  /* TEST FFD_TEST_CLOCK=KIND:FROM:TO,... (seconds): 1 = the wait returns an error, 2 = it does not come back, 3 = the screen is gone; 0:0:0 = none */
    const char *t = test_getenv("FFD_TEST_CLOCK");
    const int now = (int)(SDL_GetTicks() / 1000);
    for (int kind, from, to, n; t && sscanf(t, "%d:%d:%d%n", &kind, &from, &to, &n) == 3; t += n + (t[n] == ',')) if (now >= from && now < to) return kind;
    return 0;
}
static LONG WINAPI vb_test_wait(const fp_wait_t *w) {  /* TEST: FFD_TEST_CLOCK with FFD_TEST_DISPLAY_HZ: the thread waits for the made-up screen */
    (void)w;
    const double t = 1e9 / fp_test_hz(SDL_GetTicks()), now = (double)SDL_GetTicksNS();
    SDL_DelayPrecise((uint64_t)((__builtin_floor(now / t) + 1) * t - now));
    return 0;
}
static int SDLCALL vb_thread(void *hwnd) {
    HMODULE m = LoadLibraryExA("gdi32.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    LONG (WINAPI *open_)(fp_open_t *) = m ? (LONG (WINAPI *)(fp_open_t *))(void *)GetProcAddress(m, "D3DKMTOpenAdapterFromHdc") : NULL;
    LONG (WINAPI *wait_)(const fp_wait_t *) = m ? (LONG (WINAPI *)(const fp_wait_t *))(void *)GetProcAddress(m, "D3DKMTWaitForVerticalBlankEvent") : NULL;
    LONG (WINAPI *close_)(const fp_close_t *) = m ? (LONG (WINAPI *)(const fp_close_t *))(void *)GetProcAddress(m, "D3DKMTCloseAdapter") : NULL;
    if (!open_ || !wait_ || !close_) return 0;
    if (fp_test_hz(0) > 1) wait_ = vb_test_wait;
    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_HIGH);
    HMONITOR mon = NULL; fp_wait_t w = {0}; int good = 0; double at = 0, every = 0;
    for (;;) {
        if ((Uint32)SDL_GetTicks() - (Uint32)SDL_GetAtomicInt(&g_vb_want) > 1000) { good = 0; SDL_Delay(100); continue; }  /* nobody asks: the screen's interrupt may rest */
        HMONITOR now = MonitorFromWindow((HWND)hwnd, MONITOR_DEFAULTTONEAREST);
        const int bad = vb_test();  /* TEST */
        while (vb_test() == 2) SDL_Delay(50);
        if (now != mon || !w.adapter || bad == 3) {
            if (w.adapter) { fp_close_t c = {w.adapter}; close_(&c); w.adapter = 0; }
            mon = now; good = 0;
            MONITORINFOEXA mi; memset(&mi, 0, sizeof mi); mi.cbSize = sizeof mi;
            fp_open_t o; memset(&o, 0, sizeof o);
            if (GetMonitorInfoA(mon, (MONITORINFO *)&mi)) o.dc = CreateDCA(NULL, mi.szDevice, NULL, NULL);
            if (o.dc && bad != 3 && open_(&o) == 0) { w.adapter = o.adapter; w.source = o.source; }
            if (o.dc) DeleteDC(o.dc);
        }
        int ok = w.adapter && bad != 1 && wait_(&w) == 0;
        double t = (double)SDL_GetTicksNS();
        if (ok && good) {  /* does it fall where the clock says? */
            double n = __builtin_floor((t - at) / every + 0.5), off = t - at - n * every;
            if (n >= 1 && off > -0.2 * every && off < 0.2 * every) { at = t - 0.7 * off; every += 0.2 * off / n; if (good < 100) good++; }
            else good = 0;
        }
        if (ok && !good) {  /* a new clock: the mean of ten refreshes */
            for (int i = 0; ok && i < 10; i++) ok = wait_(&w) == 0;
            at = (double)SDL_GetTicksNS(); every = (at - t) / 10;
            good = ok && every > 1e6;
        }
        if (!ok) { good = 0; if (w.adapter) { fp_close_t c = {w.adapter}; close_(&c); w.adapter = 0; } }
        SDL_LockSpinlock(&g_vb_lock);
        g_vb_at = at; g_vb_every = good >= 5 ? every : 0;
        SDL_UnlockSpinlock(&g_vb_lock);
        SDL_Delay(ok ? 100 : 500);
    }
}
#endif
static int fp_refresh(double *at, double *every) {
    const double test = fp_test_hz(SDL_GetTicks());  /* TEST: a made-up screen has a made-up steady clock (every platform) */
    if (test > 1 && !test_getenv("FFD_TEST_CLOCK")) { *every = 1e9 / test; *at = __builtin_floor((double)SDL_GetTicksNS() / *every) * *every; return 1; }
#ifdef _WIN32
    static int started;
    SDL_SetAtomicInt(&g_vb_want, (int)(Uint32)SDL_GetTicks());
    if (!started && g_win) {
        started = 1;
        void *hwnd = SDL_GetPointerProperty(SDL_GetWindowProperties(g_win), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
        SDL_Thread *t = hwnd ? SDL_CreateThread(vb_thread, "screen clock", hwnd) : NULL;
        if (t) SDL_DetachThread(t);
    }
    SDL_LockSpinlock(&g_vb_lock);
    *at = g_vb_at; *every = g_vb_every;
    SDL_UnlockSpinlock(&g_vb_lock);
    return *every > 0 && (double)SDL_GetTicksNS() - *at < 1e9;  /* (a wait that never returns: the screen is off) */
#else
    (void)at; (void)every;
    return 0;
#endif
}
static double g_fp_in, g_fp_due;  /* TEST stats: when the limiter was reached, and when it was to wake, ns */
static void fp_note_present(void) {  /* TEST FFD_PACE_STATS=4 (with FFD_PACE_FILE): each frame's start and its present; the time since the
                                      * screen's last refresh and its period where they are known (Windows), ms */
    if (g_fp_stats < 4) return;
    double at = 0, every = 0;
    const double now = (double)SDL_GetTicksNS();
    static int noclock = -1;
    if (noclock < 0) noclock = test_getenv("FFD_TEST_NO_CLOCK") != NULL;  /* TEST: judge by our own times alone (no thread that waits for the screen) */
    const int known = !noclock && fp_refresh(&at, &every);  /* (at may lie up to 0.2 s back) */
    pace_out("p %.3f %.3f %.4f %.4f %.3f %.3f\n", (double)g_fp_wake / 1e6, now / 1e6, known ? (now - at) / 1e6 : 0, every / 1e6, g_fp_in / 1e6, g_fp_due / 1e6);
}
/* Even frames, locked to the screen (issue 30). A timer of our own drifts against the screen's clock, and while the presents fall close to a
 * refresh, some make it and some do not: pictures stay one refresh too long or too short. So each present aims at a third of the way
 * from one refresh to the next, `every` refreshes after the one before: a timer wakes late rather than early, and the GPU needs its time too. The frame starts as late as its work
 * allows (fp_budget), so the input is young, and a frame may take nearly all of its refreshes. One that comes too late
 * is shown late, and the next aims from there: nothing is caught up */
static double g_fp_aim;               /* the next present's time (ns), 0 = not locked */
static double g_fp_vb, g_fp_vt;       /* the screen's clock: a refresh, the period (ns) */
#define FP_PLACE 0.35
static double fp_slot(double t) {   /* the place for a present in the refresh that t falls in */
    return g_fp_vb + (__builtin_floor((t - g_fp_vb) / g_fp_vt) + FP_PLACE) * g_fp_vt;
}
static int fp_locked(float disp) {    /* the screen's clock is known, steady and this window's: looked at every 100 ms */
    static uint64_t at, bad, since, calm = 3000; static float hz; static int ok, off = -1;
    const uint64_t now = SDL_GetTicks();
    if (at && now - at < 100) return ok;
    if (off < 0) off = test_getenv("FFD_TEST_NO_LOCK") != NULL;  /* TEST: the timer alone */
    const int was = ok, gone = (SDL_GetWindowFlags(g_win) & SDL_WINDOW_MINIMIZED) != 0;
    /* a pause, a minimized window, a screen with another rate: not a loss, the lock is back as soon as the clock is known */
    if (!at || now - at > 1000 || gone || disp != hz) ok = 0, bad = 0;
    at = now ? now : 1; hz = disp;
    const int held = ok;
    ok = !off && !gone && disp > 1 && fp_refresh(&g_fp_vb, &g_fp_vt) && g_fp_vt > 0.98e9 / disp && g_fp_vt < 1.02e9 / disp;
    if (!ok) {
        if (held) { bad = at; calm = calm < 60000 ? calm * 2 : calm; }  /* a variable refresh rate is steady for a while now and then: each loss doubles the wait */
        else if (bad) bad = at;
    }
    else if (bad && at - bad < calm) ok = 0;
    if (ok && !was) since = at;
    if (ok && at - since > 60000) calm = 3000;  /* a minute without a loss */
    if (ok != was && g_fp_stats) pace_out("lock %d at %.1f s\n", ok, (double)now / 1e3);
    return ok;
}
static double fp_budget(double cap) {  /* the work to plan for, ms: the second longest of the last 60 frames less what a late present may take
                                        * without missing its refresh (a third of one), but no less than half of the frames need */
    double v[60];
    for (int i = 0; i < 60; i++) { int j = i; for (; j > 0 && v[j - 1] > g_fp_work[i]; j--) v[j] = v[j - 1]; v[j] = g_fp_work[i]; }
    double b = v[58] - 0.3 * g_fp_vt / 1e6;
    if (b < v[30]) b = v[30];
    b += 0.25;
    return b < cap ? b : cap;
}
static void fp_before_present(void) {
    {   /* TEST FFD_TEST_SLOW_FRAME=N:MS: every Nth frame takes MS longer, between its input and its present */
        static int n = -1, ms; static unsigned c;
        if (n < 0) { const char *e = test_getenv("FFD_TEST_SLOW_FRAME"); if (!e || sscanf(e, "%d:%d", &n, &ms) != 2) n = 0; }
        if (n > 0 && ++c % (unsigned)n == 0) SDL_Delay((Uint32)ms);
    }
    static int off = -1;
    if (off < 0) off = test_getenv("FFD_PRESENT_HOLD_OFF") != NULL;
    if (!g_fp_hold || !g_fp_wake || off) { fp_note_present(); return; }
    if (g_fp_aim) {
        double now = (double)SDL_GetTicksNS();
        const double work = (now - (double)g_fp_wake) / 1e6;
        if (work <= g_fp_period_ms) g_fp_work[g_fp_wi++ % 60] = (float)work;  /* (not a load frame's) */
        if (now < g_fp_aim) SDL_DelayPrecise((uint64_t)(g_fp_aim - now));
        else if (now > g_fp_aim + g_fp_vt * (1 - FP_PLACE)) g_fp_aim = fp_slot(now);  /* too late: the refresh it makes */
        fp_note_present();
        return;
    }
    double work = (double)(SDL_GetTicksNS() - g_fp_wake) / 1e6, b = 0;
    for (int i = 0; i < 60; i++) if (g_fp_work[i] > b) b = g_fp_work[i];
    if (work <= g_fp_period_ms * 0.4) g_fp_work[g_fp_wi++ % 60] = (float)work;  /* a load frame (longer than the cap) does not raise the budget */
    b += 0.25;
    if (b > g_fp_period_ms * 0.4) b = g_fp_period_ms * 0.4;
    if (work < b) SDL_DelayPrecise((uint64_t)((b - work) * 1e6));
    fp_note_present();
}
static double g_fp_w1, g_fp_w2;
static int g_fp_fifo_floor;  /* Fable S3: the Fifo present did not block, the limiter paces */
static int g_fp_asked = -1;
#ifdef __ANDROID__
#include <jni.h>
static jobject fp_activity(JNIEnv **env) { *env = (JNIEnv *)SDL_GetAndroidJNIEnv(); return *env ? (jobject)SDL_GetAndroidActivity() : NULL; }
static float fp_android_float(const char *name) {  /* FfdActivity float name() */
    JNIEnv *env; jobject act = fp_activity(&env);
    if (!act) return 0;
    jclass c = (*env)->GetObjectClass(env, act);
    jmethodID m = c ? (*env)->GetMethodID(env, c, name, "()F") : NULL;
    float v = m ? (*env)->CallFloatMethod(env, act, m) : 0;
    if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); v = 0; }
    if (c) (*env)->DeleteLocalRef(env, c);
    (*env)->DeleteLocalRef(env, act);
    return v;
}
static int fp_modes(const float **out);  /* (below) */
static float fp_mode_for(int rate);
static float g_fp_mode;        /* the mode asked for with the chosen rate */
static uint64_t g_fp_mode_at;  /* when (ms) */
static int fp_android_rates(float out[], int max) {  /* FfdActivity float[] refreshRates(), as they are (59.94) */
    JNIEnv *env; jobject act = fp_activity(&env);
    if (!act) return 0;
    int n = 0;
    jclass c = (*env)->GetObjectClass(env, act);
    jmethodID m = c ? (*env)->GetMethodID(env, c, "refreshRates", "()[F") : NULL;
    jfloatArray a = m ? (jfloatArray)(*env)->CallObjectMethod(env, act, m) : NULL;
    if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); a = NULL; }
    if (a) {
        jsize len = (*env)->GetArrayLength(env, a);
        jfloat *v = (*env)->GetFloatArrayElements(env, a, NULL);
        for (jsize i = 0; v && i < len && n < max; i++) out[n++] = v[i];
        if (v) (*env)->ReleaseFloatArrayElements(env, a, v, JNI_ABORT);
        (*env)->DeleteLocalRef(env, a);
    }
    if (c) (*env)->DeleteLocalRef(env, c);
    (*env)->DeleteLocalRef(env, act);
    return n;
}
static void fp_android_ask(float hz) {  /* FfdActivity void askRefreshRate(float): 0 = the system's choice */
    JNIEnv *env; jobject act = fp_activity(&env);
    if (!act) return;
    jclass c = (*env)->GetObjectClass(env, act);
    jmethodID m = c ? (*env)->GetMethodID(env, c, "askRefreshRate", "(F)V") : NULL;
    if (m) (*env)->CallVoidMethod(env, act, m, (jfloat)hz);
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (c) (*env)->DeleteLocalRef(env, c);
    (*env)->DeleteLocalRef(env, act);
}
#endif
float winopts_pixel_density(void) { return g_win ? SDL_GetWindowPixelDensity(g_win) : 0; }
static float fp_test_hz(uint64_t ms);
float winopts_display_hz(void) {
    static float hz; static uint64_t at;
    uint64_t now = SDL_GetTicks();
    if (at && now - at < 1000) return hz;  /* read once a second (a window moved to another display, an Android mode change) */
    at = now ? now : 1;
    if (fp_test_hz(now) > 1) { hz = fp_test_hz(now); return hz; }
#ifdef __ANDROID__
    hz = fp_android_float("currentRefreshRate");
#else
    const SDL_DisplayMode *m = SDL_GetCurrentDisplayMode(g_win ? SDL_GetDisplayForWindow(g_win) : SDL_GetPrimaryDisplay());
    hz = m && m->refresh_rate > 1 ? m->refresh_rate : 0;
#endif
    return hz;
}
#ifdef __ANDROID__
static int fp_modes(const float **out) {  /* the display's modes, read once a second (each reading allocates in Java) */
    static float cr[32]; static int cn, casked = -2; static uint64_t cat;
    uint64_t now = SDL_GetTicks();
    if (!cat || now - cat >= 1000 || casked != g_fp_asked) { cn = fp_android_rates(cr, 32); cat = now ? now : 1; casked = g_fp_asked; }
    *out = cr;
    return cn;
}
#endif
/* the refreshes a picture stays when `rate` runs on a display of hz, 0 = uneven. A list shows whole numbers (75 Hz / 2 = 38): those count too */
static int fp_every(int rate, float hz) {
    if (hz <= 1 || rate < 0) return 0;
    if (!rate || rate >= hz * 0.99f) return !rate || rate <= hz * 1.01f || rate <= (int)(hz + 0.5f) ? 1 : 0;
    const int k = (int)(hz / rate + 0.5f);
    const float real = hz / k;
    return k <= 8 && ((rate > real * 0.99f && rate < real * 1.01f) || rate == (int)(real + 0.5f)) ? k : 0;
}
#ifdef __ANDROID__
/* the mode for a rate (ORCH 12-26, M's find: 40 on a 60 / 120 Hz screen was asked for 60 Hz and ran uneven): the lowest mode it divides evenly,
 * else the highest; Display rate: the highest */
static float fp_mode_for(int rate) {
    const float *m; const int n = fp_modes(&m);
    float lo = 0, hi = 0;
    for (int i = 0; i < n; i++) {
        if (m[i] > hi) hi = m[i];
        if (rate > 0 && fp_every(rate, m[i]) && (!lo || m[i] < lo)) lo = m[i];
    }
    return lo ? lo : hi;
}
#endif
#ifdef __ANDROID__
/* the system may refuse a mode (battery saver, the player's own display setting): known 2 s after the asking, and kept for every rate that needs that mode
 * until the screen has it after all (M 12-26, the Nova held to 60 Hz: the help line offered 40, which runs uneven there) */
static float g_fp_refused;
static int fp_same(float a, float b) { return a > b * 0.99f && a < b * 1.01f; }
static float fp_refused(void) {
    const float now = winopts_display_hz();
    if (now <= 1) return 0;
    if (g_fp_refused > 1 && fp_same(now, g_fp_refused)) g_fp_refused = 0;
    if (g_fp_asked >= 0 && g_fp_mode > 1 && !fp_same(now, g_fp_mode) && SDL_GetTicks() - g_fp_mode_at > 2000) g_fp_refused = g_fp_mode;
    return g_fp_refused;
}
#endif
float winopts_held_hz(void) {
#ifdef __ANDROID__
    return fp_refused() > 1 ? winopts_display_hz() : 0;
#else
    return 0;
#endif
}
int winopts_rate_every(int rate) {
#ifdef __ANDROID__
    const float now = winopts_display_hz(), want = fp_mode_for(rate), no = fp_refused();
    return fp_every(rate, want > 1 && !(no > 1 && fp_same(want, no)) ? want : now);
#else
    return rate ? fp_every(rate, winopts_display_hz()) : 1;
#endif
}
int winopts_display_rates(int out[], int max) {
#ifdef __ANDROID__
    /* Fable S4 12-15: winopts_frame_hz asks for this every frame; the JNI refreshRates() reads the display modes and allocates, so keep
     * the list and read it again once a second (a mode change, another display) or when the asked rate changed */
    const float *cr; const int cn = fp_modes(&cr);
    int n = 0;
    for (; n < cn && n < max; n++) out[n] = (int)(cr[n] + 0.5f);
    if (n > 0) return n;
#endif
    float d = winopts_display_hz();
    if (max < 1) return 0;
    out[0] = d > 1 ? (int)(d + 0.5f) : 60;
    return 1;
}
static int fp_max_rate(void) {
    int r[32], n = winopts_display_rates(r, 32), mx = 0;
    for (int i = 0; i < n; i++) if (r[i] > mx) mx = r[i];
    return mx ? mx : 60;
}
float winopts_frame_hz(void) {
    float disp = winopts_display_hz();
    int fr = g_settings.frame_rate;
    if (fr <= 0) return disp > 1 ? disp : 60.0f;
    int mx = fp_max_rate();
    if (fr > mx + 1) fr = mx;  /* a saved rate this display cannot run */
    return (float)fr;
}
void winopts_frame_reset(void) { g_fp_next = 0; g_fp_wake = 0; g_fp_aim = 0; }
void winopts_frame_wait(void) {
    {   /* TEST FFD_TEST_RATES=30@20,0@25: the Frame rate setting changes at those seconds, as from the menu */
        static const char *t; static int got;
        if (!got) { got = 1; t = test_getenv("FFD_TEST_RATES"); }
        int r, at, n;
        if (t && sscanf(t, "%d@%d%n", &r, &at, &n) == 2 && SDL_GetTicks() >= (uint64_t)at * 1000) { g_settings.frame_rate = r; t += n; t = *t == ',' ? t + 1 : NULL; }
    }
#ifdef __ANDROID__
    if (g_fp_asked != g_settings.frame_rate) {  /* ask the display for the chosen rate (60 = the system's choice) */
        g_fp_asked = g_settings.frame_rate;
        g_fp_mode = fp_mode_for(g_settings.frame_rate); g_fp_mode_at = SDL_GetTicks();
        fp_android_ask(g_fp_mode);
        rt_log("frame rate: %d (display asked for %.2f Hz)\n", g_settings.frame_rate, g_fp_mode);
    }
#else
    if (g_fp_asked != g_settings.frame_rate) { g_fp_asked = g_settings.frame_rate; rt_log("frame rate: %d, display %.2f Hz\n", g_settings.frame_rate, winopts_display_hz()); }
#endif
    float hz = winopts_frame_hz(), disp = winopts_display_hz();
    /* even frames (issue 30): a rate that divides the display's (each picture for 1 to 8 refreshes) is locked to the screen's clock where that is
     * known and steady; the display's own rate too with Low latency (Mailbox: two presents in one refresh lose a picture), Fifo paces that one itself.
     * A rate that does not fit, vsync off, a variable refresh rate: the timer, as before */
    static int noeven = -1;
    if (noeven < 0) noeven = test_getenv("FFD_TEST_NO_EVEN") != NULL;  /* TEST: as before 0.9.2.2 */
    const int vs = g_settings.vsync && !getenv("FFD_NO_VSYNC");
    int fifo = vs && gl1_present_paced();
    const int every = vs && !noeven && (hz < disp - 0.5f || !fifo) ? fp_every((int)(hz + 0.5f), disp) : 0;
    const int locked = every && g_win && fp_locked(disp);
    uint64_t now = SDL_GetTicksNS();
    {   /* the log says what paces, once for each choice (a lock at once, else after 5 s), and once when the lock comes later; not at every change */
        static uint64_t since; static int key = -1, said;  /* said: 1 = the line, 2 = the lock is in it, or in the one that came later */
        const int k = g_settings.frame_rate * 8 + (vs ? 4 : 0) + (fifo ? 2 : 0) + (g_settings.low_latency ? 1 : 0);
        if (k != key) { key = k; said = 0; since = now; }
        if (said == 1 && locked) {
            said = 2;
            rt_log("frame rate: %d: locked to the screen now, after %.0f s\n", g_settings.frame_rate, (double)(now - since) / 1e9);
        }
        if (!said && (locked || now - since > 5000000000u)) {
            said = locked ? 2 : 1;
            rt_log("frame rate: %d on a %.2f Hz display: paced by %s (vsync %s, low latency %s)\n", g_settings.frame_rate, disp,
                   locked ? "our timer, locked to the screen" : fifo && disp > 1 && hz >= disp - 0.5f && !g_fp_fifo_floor ? "the display" : "our timer",
                   vs ? "on" : "off", g_settings.low_latency ? "on" : "off");
        }
    }
    {   /* TEST FFD_PACE_STATS=1: frame-to-frame times (after the present), every 1200 frames: mean, sd, and the share within 10 % of
         * the target (the visible evenness of a rate on the real display); "wake" = the same for the limiter's wake-ups (the deadline's own
         * evenness), "work" = wake -> the present's return (the frame's work: logic step + render + present). =2: also one "hitch" line per
         * frame longer than 1.5 targets (time, frame, logic steps so far, work), to see whether hitches repeat in steps or in wall time */
        static int on = -1, n, even; static uint64_t last, t0, frames; static double s1, s2, mx, c0, k1, k2, kmx;
        if (on < 0) { const char *e = test_getenv("FFD_PACE_STATS"); on = e && *e ? atoi(e) : 0; }
        if (on) {
            frames++;
            if (on >= 3 && frames % 90 == 45) pace_out("pace probe: a log line at frame %llu\n", (unsigned long long)frames);  /* =3: does a log write hitch? */
            double t = 1000.0 / (hz > 1 ? hz : 60), work = g_fp_wake ? (double)(now - g_fp_wake) / 1e6 : 0;
            if (g_fp_wake) { k1 += work; k2 += work * work; if (work > kmx) kmx = work; }
            if (last) {
                double d = (double)(now - last) / 1e6;
                s1 += d; s2 += d * d; n++; if (d > mx) mx = d; if (d > t * 0.9 && d < t * 1.1) even++;
                if (on >= 2 && d > 1.5 * t) pace_out("hitch: %.3f s, frame %llu, %.1f ms (work %.1f ms), steps %d\n", (double)now / 1e9, (unsigned long long)frames, d, work, rt_clock_steps_total());
                if (n >= 1200) {
                    double m = s1 / n, v = s2 / n - m * m, c = proc_cpu_s(), wall = (double)(now - t0) / 1e9;
                    double wm = g_fp_wn ? g_fp_w1 / g_fp_wn : 0, wv = g_fp_wn ? g_fp_w2 / g_fp_wn - wm * wm : 0, km = k1 / n, kv = k2 / n - km * km;
                    pace_out("frames: %d at %.1f fps target %.1f (display %.2f, %s), ms mean %.3f sd %.3f max %.1f, within 10%%: %.1f%%, cpu %.0f%% of a core; "
                           "wake sd %.3f (%d); work mean %.2f sd %.2f max %.1f\n", n, 1000.0 / m, hz, disp,
                           fifo ? "fifo" : g_settings.vsync ? "mailbox / not paced" : "vsync off", m, v > 0 ? __builtin_sqrt(v) : 0.0, mx, 100.0 * even / n,
                           t0 && wall > 0 ? 100.0 * (c - c0) / wall : 0.0, wv > 0 ? __builtin_sqrt(wv) : 0.0, g_fp_wn, km, kv > 0 ? __builtin_sqrt(kv) : 0.0, kmx);
                    n = even = g_fp_wn = 0; s1 = s2 = mx = g_fp_w1 = g_fp_w2 = k1 = k2 = kmx = 0; t0 = now; c0 = c;
                }
            }
            else { t0 = now; c0 = proc_cpu_s(); }
            last = now;
        }
        g_fp_stats = on;
    }
    if (fifo && disp > 1 && hz >= disp - 0.5f) {  /* the Fifo present paces at the display's rate ... */
        /* ... when it blocks. Fable S3 12-15: where it does not (WSLg, software Vulkan, an occluded window with Pause in background off)
         * the loop ran unthrottled (a core and the GPU pegged): frame-to-frame under half the display period for 30 frames in a row ->
         * the deadline limiter until the present mode / rate / display changes. FFD_FIFO_FLOOR_OFF=1 = old (TEST) */
        static uint64_t last; static int fast, nofloor = -1; static float key = -1;
        if (nofloor < 0) nofloor = test_getenv("FFD_FIFO_FLOOR_OFF") != NULL;
        float k = disp * 1000 + hz;
        if (k != key) { key = k; fast = 0; g_fp_fifo_floor = 0; last = 0; }
        if (!g_fp_fifo_floor) {
            if (last && (double)(now - last) < 0.5e9 / disp) fast++; else fast = 0;
            last = now;
            if (fast >= 30 && !nofloor) { g_fp_fifo_floor = 1; rt_log("frame rate: the Fifo present does not block (%.2f Hz display): limiter on\n", disp); }
        }
        if (!g_fp_fifo_floor) { g_fp_next = now; g_fp_hold = 0; g_fp_aim = 0; g_fp_wake = now; return; }
    }
    else g_fp_fifo_floor = 0;
    uint64_t period = locked ? (uint64_t)(every * g_fp_vt) : (uint64_t)(1e9 / (hz > 1 ? hz : 60));
    g_fp_hold = 1; g_fp_period_ms = (double)period / 1e6;
    if (locked) {  /* the next present: `every` refreshes after the last one; now or later */
        double aim = fp_slot(g_fp_aim ? g_fp_aim + every * g_fp_vt : (double)now + g_fp_vt);
        if (aim < (double)now) aim = fp_slot((double)now);
        g_fp_aim = aim;
        g_fp_next = (uint64_t)(aim - 1e6 * fp_budget(g_fp_period_ms));  /* the start */
    }
    else {
        g_fp_aim = 0;
        if (!g_fp_next) g_fp_next = now;
        g_fp_next += period;
    }
    g_fp_in = (double)now; g_fp_due = (double)g_fp_next;
    if (g_fp_next > now) SDL_DelayPrecise(g_fp_next - now);
    else if (!locked && now - g_fp_next > 100000000) g_fp_next = now;
    uint64_t w = SDL_GetTicksNS();
    if (g_fp_stats && g_fp_wake) { double d = (double)(w - g_fp_wake) / 1e6; g_fp_w1 += d; g_fp_w2 += d * d; g_fp_wn++; }  /* TEST stats: wake-ups */
    g_fp_wake = w;
}
