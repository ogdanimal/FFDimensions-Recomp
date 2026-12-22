/* See gpu_surface.h. */
#include "gpu_surface.h"
#include "../gfx/gl1.h"
#include "../runtime/runtime.h"
#include "../runtime/testhooks.h"

#include <stdio.h>
#include <string.h>
#include <webgpu/webgpu.h>
#ifdef __APPLE__
#include <SDL3/SDL_metal.h>
static SDL_MetalView g_mview;
#endif

#ifdef __ANDROID__
/* Lifecycle. SDL does not queue the background/foreground events: they are only delivered to an event watcher, called
 * on the thread that pumps events (ours) right inside SDL_PollEvent / SDL_WaitEventTimeout. After WILL_ENTER_BACKGROUND
 * the pump blocks until the activity resumes, so the surface must be dropped here. g_background pauses the game loop. */
static volatile int g_background;
static WGPUSurfaceSourceAndroidNativeWindow g_anw;
static SDL_Window *g_win;
static void (*g_on_bg)(void), (*g_on_fg)(void);

static bool lifecycle_watch(void *ud, SDL_Event *ev) {
    (void)ud;
    if (ev->type == SDL_EVENT_WILL_ENTER_BACKGROUND) {
        rt_log("lifecycle: will enter background\n");
        g_background = 1;
        gl1_gpu_surface_lost();
        if (g_on_bg) g_on_bg();  /* the pump blocks right after this until the activity resumes */
    } else if (ev->type == SDL_EVENT_DID_ENTER_FOREGROUND) {
        rt_log("lifecycle: did enter foreground\n");
        gl1_gpu_window_use(gl1_gpu_window_serial());  /* before the pointer: a window destroyed from here on is not used (gl1.h) */
        g_anw.window = SDL_GetPointerProperty(SDL_GetWindowProperties(g_win), SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER, NULL);
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(g_win, &w, &h);
        if (!g_anw.window || gl1_gpu_surface_new(&g_anw, w, h) != 0) rt_log("lifecycle: no surface after foreground\n");
        g_background = 0;
        if (g_on_fg) g_on_fg();
    }
    return true;
}
int gpu_surface_background(void) { return g_background; }

/* Java's surfaceDestroyed (FfdActivity), on the UI thread, before the window goes (gl1.h gl1_gpu_window_gone). libmain.so and libffd113.so
 * each have this module: the engine that draws hands libmain its own (launcher.c) */
static int (*_Atomic g_gone)(int ms);
void gpu_surface_set_gone(int (*fn)(int ms)) { g_gone = fn; }
int gpu_surface_window_gone(int ms) {
    int (*fn)(int) = g_gone, ok = gl1_gpu_window_gone(ms);
    if (fn) ok &= fn(ms);
    if (!ok) rt_log("lifecycle: a frame still used the window after %d ms\n", ms);
    return ok;
}
#else
int gpu_surface_background(void) { return 0; }
#endif

int gpu_surface_init(SDL_Window *win, void (*on_background)(void), void (*on_foreground)(void)) {
    (void)on_background; (void)on_foreground;
    SDL_PropertiesID props = SDL_GetWindowProperties(win);
    (void)props;
    const char *drv = SDL_GetCurrentVideoDriver();
    WGPUSurfaceSourceXlibWindow xlib = {0};
    WGPUSurfaceSourceWaylandSurface wl = {0};
    const void *sdesc = NULL;
#ifdef __APPLE__
    /* Cocoa: Dawn's Metal backend draws into the CAMetalLayer of an SDL Metal view */
    WGPUSurfaceSourceMetalLayer mtl = {0};
    if (drv && !strcmp(drv, "cocoa")) {
        g_mview = SDL_Metal_CreateView(win);
        mtl.chain.sType = WGPUSType_SurfaceSourceMetalLayer;
        mtl.layer = g_mview ? SDL_Metal_GetLayer(g_mview) : NULL;
        if (!mtl.layer) { fprintf(stderr, "SDL_Metal_CreateView: %s\n", SDL_GetError()); return 1; }
        sdesc = &mtl;
    } else
#endif
#ifdef __ANDROID__
    /* Android: Dawn's Vulkan backend presents to the ANativeWindow behind the SDL window */
    WGPUSurfaceSourceAndroidNativeWindow anw = {0};
    if (drv && !strcmp(drv, "android")) {
        anw.chain.sType = WGPUSType_SurfaceSourceAndroidNativeWindow;
        gl1_gpu_window_use(gl1_gpu_window_serial());  /* before the pointer (gl1.h) */
        anw.window = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER, NULL);
        if (!anw.window) { rt_log("no ANativeWindow: %s\n", SDL_GetError()); return 1; }
        sdesc = &anw;
        g_anw = anw;
        g_win = win;
        g_on_bg = on_background;
        g_on_fg = on_foreground;
        SDL_AddEventWatch(lifecycle_watch, NULL);
    } else
#endif
#ifdef _WIN32
    /* Win32: Dawn's D3D12 backend presents to the window's HWND */
    WGPUSurfaceSourceWindowsHWND hwnd = {0};
    if (drv && !strcmp(drv, "windows")) {
        hwnd.chain.sType = WGPUSType_SurfaceSourceWindowsHWND;
        hwnd.hwnd = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
        hwnd.hinstance = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WIN32_INSTANCE_POINTER, NULL);
        if (!hwnd.hwnd) { fprintf(stderr, "no HWND: %s\n", SDL_GetError()); return 1; }
        sdesc = &hwnd;
    } else
#endif
    if (drv && !strcmp(drv, "x11")) {
        xlib.chain.sType = WGPUSType_SurfaceSourceXlibWindow;
        xlib.display = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, NULL);
        xlib.window = (uint64_t)SDL_GetNumberProperty(props, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
        sdesc = &xlib;
    } else if (drv && !strcmp(drv, "wayland")) {
        wl.chain.sType = WGPUSType_SurfaceSourceWaylandSurface;
        wl.display = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, NULL);
        wl.surface = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, NULL);
        sdesc = &wl;
    } else {
        fprintf(stderr, "unsupported SDL video driver %s\n", drv ? drv : "(none)");
        return 1;
    }
    int pw, ph;
    SDL_GetWindowSizeInPixels(win, &pw, &ph);
    rt_log("SDL video driver %s, window %dx%d pixels\n", drv, pw, ph);
    if (test_getenv("FFD_TEST_NO_GPU") || gl1_gpu_init(sdesc, pw, ph) != 0) { fprintf(stderr, "no WebGPU device\n"); return 1; }
    return 0;
}

void gpu_surface_shutdown(void) {
#ifdef __APPLE__
    if (g_mview) SDL_Metal_DestroyView(g_mview);
    g_mview = NULL;
#endif
}
