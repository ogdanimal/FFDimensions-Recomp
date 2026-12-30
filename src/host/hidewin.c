/* The guard of hidden test runs (hidewin.h). With FFD_HIDDEN_WINDOW=1:
 *   a window is made hidden, whoever asks for it; showing, raising, restoring, minimising, maximising and full screen do nothing and say "done"
 *   a message box is written to stderr, a question is "could not be asked", a file dialog is "cancelled", no browser and no Explorer opens
 *   Windows: the window is a tool window that is never activated (no button in the taskbar), and its own window procedure takes "show" out of every
 *   change of place, also one from outside the program (ShowWindow by a test script: 12-26), and lets no real key in */
#define HIDEWIN_OWN
#include "hidewin.h"
#include "net_gate.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void rt_log(const char *fmt, ...);

int hidewin_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = getenv("FFD_HIDDEN_WINDOW"); on = e && *e && strcmp(e, "0"); }
    return on;
}
int hidewin_kept(const char *what) {
    static const char *said[24];
    if (!hidewin_on()) return 0;
    for (int i = 0; i < 24; i++) {
        if (!said[i]) { said[i] = what; rt_log("hidden window: %s left out\n", what); break; }
        if (!strcmp(said[i], what)) break;
    }
    return 1;
}

#ifdef __APPLE__
#include <objc/message.h>
void hidewin_started(void) {
    if (!hidewin_on()) return;
    const id app = ((id (*)(Class, SEL))objc_msgSend)(objc_getClass("NSApplication"), sel_registerName("sharedApplication"));
    if (app) ((BOOL (*)(id, SEL, long))objc_msgSend)(app, sel_registerName("setActivationPolicy:"), 2);  /* NSApplicationActivationPolicyProhibited */
}
#else
void hidewin_started(void) {}
#endif

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#define HW_PROP L"ffd.hidewin"
static LRESULT CALLBACK hw_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    WNDPROC sdl = (WNDPROC)GetPropW(h, HW_PROP);
    if (!sdl) return DefWindowProcW(h, m, w, l);
    if (m == WM_WINDOWPOSCHANGING) {
        WINDOWPOS *p = (WINDOWPOS *)l;
        if (p->flags & SWP_SHOWWINDOW) hidewin_kept("a request to show the window (WM_WINDOWPOSCHANGING)");
        p->flags = (p->flags & ~(UINT)SWP_SHOWWINDOW) | SWP_NOACTIVATE;
    } else if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATEANDEAT;
    else if (m == WM_SYSCOMMAND && (w & 0xfff0) != SC_CLOSE) return 0;
    else if ((m >= WM_KEYFIRST && m <= WM_KEYLAST) || m == WM_INPUT) { hidewin_kept("a real key"); return DefWindowProcW(h, m, w, l); }
    else if (m == WM_NCDESTROY) { SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)sdl); RemovePropW(h, HW_PROP); }
    return CallWindowProcW(sdl, h, m, w, l);
}
static void lock(SDL_Window *win) {
    HWND h = (HWND)SDL_GetPointerProperty(SDL_GetWindowProperties(win), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
    if (!h || GetPropW(h, HW_PROP)) return;  /* (SDL's dummy display has no window) */
    if (!SetPropW(h, HW_PROP, (HANDLE)GetWindowLongPtrW(h, GWLP_WNDPROC))) return;
    SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)hw_proc);
}
#endif

SDL_Window *hw_create(const char *title, int w, int h, SDL_WindowFlags flags) {
    if (!hidewin_on()) return SDL_CreateWindow(title, w, h, flags);
    flags &= ~(SDL_WindowFlags)(SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED | SDL_WINDOW_ALWAYS_ON_TOP);
    flags |= SDL_WINDOW_HIDDEN;
#ifdef _WIN32
    flags |= SDL_WINDOW_UTILITY | SDL_WINDOW_NOT_FOCUSABLE;
#endif
    SDL_Window *win = SDL_CreateWindow(title, w, h, flags);
#ifdef _WIN32
    if (win) lock(win);
#endif
    return win;
}
bool hw_show(SDL_Window *w) { return hidewin_kept("SDL_ShowWindow") || SDL_ShowWindow(w); }
bool hw_raise(SDL_Window *w) { return hidewin_kept("SDL_RaiseWindow") || SDL_RaiseWindow(w); }
bool hw_restore(SDL_Window *w) { return hidewin_kept("SDL_RestoreWindow") || SDL_RestoreWindow(w); }
bool hw_minimize(SDL_Window *w) { return hidewin_kept("SDL_MinimizeWindow") || SDL_MinimizeWindow(w); }
bool hw_maximize(SDL_Window *w) { return hidewin_kept("SDL_MaximizeWindow") || SDL_MaximizeWindow(w); }
bool hw_fullscreen(SDL_Window *w, bool on) { return (on && hidewin_kept("full screen")) || SDL_SetWindowFullscreen(w, on); }
bool hw_box(SDL_MessageBoxFlags flags, const char *title, const char *msg, SDL_Window *w) {
    if (!hidewin_on()) return SDL_ShowSimpleMessageBox(flags, title, msg, w);
    fprintf(stderr, "hidden window: a message box left out: %s: %s\n", title ? title : "", msg ? msg : "");
    return true;
}
bool hw_ask(const SDL_MessageBoxData *d, int *id) {
    if (!hidewin_on()) return SDL_ShowMessageBox(d, id);
    fprintf(stderr, "hidden window: a question left out: %s: %s\n", d->title ? d->title : "", d->message ? d->message : "");
    return SDL_SetError("hidden window (FFD_HIDDEN_WINDOW)");
}
bool hw_url(const char *url) {
    if (net_gate_keeps_browser(net_gate(), url)) return SDL_SetError("no internet (%s)", net_gate_name(net_gate()));
    return hidewin_kept("opening a browser or a folder") ? SDL_SetError("hidden window (FFD_HIDDEN_WINDOW)") : SDL_OpenURL(url);
}
static int cancelled(SDL_DialogFileCallback cb, void *u) {
    static const char *const none[1] = {NULL};
    if (!hidewin_kept("a file dialog")) return 0;
    cb(u, none, -1);
    return 1;
}
void hw_open_file(SDL_DialogFileCallback cb, void *u, SDL_Window *w, const SDL_DialogFileFilter *f, int n, const char *at, bool many) {
    if (!cancelled(cb, u)) SDL_ShowOpenFileDialog(cb, u, w, f, n, at, many);
}
void hw_save_file(SDL_DialogFileCallback cb, void *u, SDL_Window *w, const SDL_DialogFileFilter *f, int n, const char *at) {
    if (!cancelled(cb, u)) SDL_ShowSaveFileDialog(cb, u, w, f, n, at);
}
void hw_open_folder(SDL_DialogFileCallback cb, void *u, SDL_Window *w, const char *at, bool many) {
    if (!cancelled(cb, u)) SDL_ShowOpenFolderDialog(cb, u, w, at, many);
}
