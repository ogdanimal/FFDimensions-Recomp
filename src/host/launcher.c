/* See launcher.h. */
#include "launcher.h"
#include "engine113.h"
#if defined(_WIN32) && defined(FFD_WITH_V113)
#define WIN32_LEAN_AND_MEAN
#include <windows.h> /* LoadLibrary (engine_load); before runtime.h and its short macros */
#endif
#include "../runtime/win32.h"  /* Windows: setenv (nothing elsewhere); before runtime.h */
#include "../runtime/runtime.h"  /* rt_log: logcat on Android */
#include "../runtime/testhooks.h"
#ifdef FFD_WITH_V113
#include "import.h"
#include <SDL3/SDL.h>
#include "hidewin.h"
#include "pix2010.h"
#include "custom_assets.h"
#ifdef __ANDROID__
#include "gpu_surface.h"
#include "touch_android.h"
#endif
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(FFD_WITH_V113) && defined(__APPLE__)
/* macOS: the engine object is linked into this executable (src/v113 target ffd113engine) */
int ffd113_main(int argc, char **argv);        /* src/v113/main_win.c */
int ffd113_proto_main(int argc, char **argv);  /* src/v113/main_proto.c */
void ffd113_set_import(void (*fn)(int running));  /* src/v113/main_win.c: the F1 Import row's handler */
void ffd113_set_saveio(int (*imp)(char *, size_t), int (*exp)(char *, size_t));  /* v0.1.2 (#4) Import / Export save rows */
static int (*p_main)(int, char **) = ffd113_main;
static int (*p_proto_main)(int, char **) = ffd113_proto_main;
static void (*p_set_import)(void (*)(int)) = ffd113_set_import;
static void (*p_set_saveio)(int (*)(char *, size_t), int (*)(char *, size_t)) = ffd113_set_saveio;
void ffd113_set_runio(int (*io)(int, const char *, unsigned char *, size_t *, char *, size_t));
static void (*p_set_runio)(int (*)(int, const char *, unsigned char *, size_t *, char *, size_t)) = ffd113_set_runio;
static void (*p_set_opening)(void *, void (*)(void));  /* (the Mac: its game makes its own window) */
static int engine_load(void) { return 0; }
#elif defined(FFD_WITH_V113)
/* Android: libffd113.so next to libmain.so in the APK (src/v113 target ffd113, built by the app's CMake), found by its name.
 * Linux: libffd113.so next to the executable, Windows: ffd113.dll in the version's folder with SDL3.dll (src/v113 target ffd113). Loaded on first use; it exports only
 * ffd113_main, ffd113_set_import and (desktop) ffd113_proto_main. */
static int (*p_main)(int, char **);
static int (*p_proto_main)(int, char **);
static void (*p_set_import)(void (*)(int));
static void (*p_set_saveio)(int (*)(char *, size_t), int (*)(char *, size_t));  /* optional: an older module lacks it (rows hidden) */
static void (*p_set_runio)(int (*)(int, const char *, unsigned char *, size_t *, char *, size_t));  /* the same */
static void (*p_set_opening)(void *, void (*)(void));  /* the same (0.9.3.1) */
#ifdef __ANDROID__
static int (*p_touch_info)(int), (*p_window_gone)(int);
#endif
#ifdef _WIN32
static int engine_load(void) {
    if (p_main) return 0;
    char path[1200];
    /* beside the SDL3.dll we run with: the version's own folder (tools/win/ffd.exe.manifest), never an older engine beside ffd.exe */
    DWORD n = GetModuleFileNameA(GetModuleHandleA("SDL3.dll"), path, sizeof path - 16);
    char *slash = n ? strrchr(path, '\\') : NULL;
    if (!slash) return -1;
    strcpy(slash + 1, "ffd113.dll");
    DWORD mode = 0;  /* a damaged file: Windows would first show a box of its own ("Bad Image") and wait; ours says what to do (engine_dialog) */
    SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &mode);
    HMODULE h = LoadLibraryExA(path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    const DWORD err = GetLastError();
    SetThreadErrorMode(mode, NULL);
    if (!h) { rt_log("launcher: cannot load %s (error %lu)\n", path, (unsigned long)err); return -1; }
    p_main = (int (*)(int, char **))(void *)GetProcAddress(h, ENGINE113_MAIN);
    p_proto_main = (int (*)(int, char **))(void *)GetProcAddress(h, "ffd113_proto_main");
    p_set_import = (void (*)(void (*)(int)))(void *)GetProcAddress(h, ENGINE113_SET_IMPORT);
    p_set_saveio = (void (*)(int (*)(char *, size_t), int (*)(char *, size_t)))(void *)GetProcAddress(h, "ffd113_set_saveio");
    p_set_runio = (void (*)(int (*)(int, const char *, unsigned char *, size_t *, char *, size_t)))(void *)GetProcAddress(h, "ffd113_set_runio");
    p_set_opening = (void (*)(void *, void (*)(void)))(void *)GetProcAddress(h, "ffd113_set_opening");
    if (!p_main || !p_set_import) { rt_log("launcher: %s lacks its entries\n", path); p_main = NULL; return -1; }
    return 0;
}
#else
#include <dlfcn.h>
#ifndef __ANDROID__
#include <unistd.h>
#endif
static int engine_load(void) {
    if (p_main) return 0;
#ifdef __ANDROID__
    const char *path = "libffd113.so";
#else
    char path[1200];
    ssize_t n = readlink("/proc/self/exe", path, sizeof path - 16);
    char *slash = n > 0 ? (path[n] = 0, strrchr(path, '/')) : NULL;
    if (!slash) return -1;
    strcpy(slash + 1, "libffd113.so");
#endif
    void *h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!h) { rt_log("launcher: cannot load %s: %s\n", path, dlerror()); return -1; }
    p_main = (int (*)(int, char **))dlsym(h, ENGINE113_MAIN);
    p_proto_main = (int (*)(int, char **))dlsym(h, "ffd113_proto_main");
    p_set_import = (void (*)(void (*)(int)))dlsym(h, ENGINE113_SET_IMPORT);
    p_set_saveio = (void (*)(int (*)(char *, size_t), int (*)(char *, size_t)))dlsym(h, "ffd113_set_saveio");
    p_set_runio = (void (*)(int (*)(int, const char *, unsigned char *, size_t *, char *, size_t)))dlsym(h, "ffd113_set_runio");
    p_set_opening = (void (*)(void *, void (*)(void)))dlsym(h, "ffd113_set_opening");
#ifdef __ANDROID__
    p_touch_info = (int (*)(int))dlsym(h, "ffd113_touch_info");  /* optional, like ffd113_set_saveio */
    p_window_gone = (int (*)(int))dlsym(h, "ffd113_window_gone");
#endif
    if (!p_main || !p_set_import) { rt_log("launcher: %s lacks its entries\n", path); p_main = NULL; return -1; }
    return 0;
}
#endif
#endif

#if defined(FFD_WITH_V113) && !defined(__ANDROID__)
/* desktop command-line forms: argv[0] named ffd113-win / ffd113-proto (a link to ffd), or --v113 / --v113-headless first */
int launcher_cli(int argc, char **argv) {
    const char *base = argv[0];
    for (const char *c = argv[0]; *c; c++) if (*c == '/' || *c == '\\') base = c + 1;
    char name[64];
    snprintf(name, sizeof name, "%s", base);
    char *dot = strrchr(name, '.');
    if (dot && !strcmp(dot, ".exe")) *dot = 0;
    int headless = -1;
    if (!strcmp(name, "ffd113-win")) headless = 0;
    else if (!strcmp(name, "ffd113-proto")) headless = 1;
    else if (argc > 1 && (!strcmp(argv[1], "--v113") || !strcmp(argv[1], "--v113-headless"))) {
        headless = argv[1][6] == '-';
        argv[1] = argv[0];
        argc--, argv++;
    }
    if (headless < 0) return -1;
    if (engine_load() != 0 || (headless && !p_proto_main)) { fprintf(stderr, "launcher: the 1.1.3 engine is not available\n"); return 1; }
    return headless ? p_proto_main(argc, argv) : p_main(argc, argv);
}
#else
int launcher_cli(int argc, char **argv) { (void)argc; (void)argv; return -1; }
#endif

#ifdef FFD_WITH_V113
#ifdef _WIN32
#define ENGINE_FILE "ffd113.dll"
#else
#define ENGINE_FILE "libffd113.so"
#endif
/* 12-23: 1.1.3 was chosen and its engine cannot be loaded. It used to play 1.2.0 with only a line in the log; now the player is asked. A run keeps its save
 * to itself: "Play 1.2.0" then is the normal game. 0 = play 1.2.0, 1 = quit */
static int engine_dialog(void) {
    const int can = datadir_ready(FFD_V120), run = datadir_run()[0] != 0;
#ifdef __ANDROID__
    const char *fix = "Installing FFDimensions again usually helps.";
#else
    const char *fix = "Unpacking the FFDimensions download again usually helps.";
#endif
    char text[600];
    snprintf(text, sizeof text, "Version 1.1.3 could not be started.\n\nIts file " ENGINE_FILE " is missing or damaged.\n%s\nYour saves are not affected.%s", fix,  /* (short lines: the box on Linux does not wrap) */
             !run ? "" : can ? "\n\nYour run is kept. You find it under Continue a run.\n\"Play 1.2.0\" plays your normal game." : "\n\nYour run is kept.");
    rt_log("launcher: version 1.1.3 could not be started%s\n", can ? "" : " and 1.2.0 is not imported");
    const char *t = test_getenv("FFD_TEST_VERSION_DIALOG");  /* TEST: the button, 0 or 1 */
    if (t) { fprintf(stderr, "dialog (test, button %s): %s\n", t, text); return !can || atoi(t) != 0; }
    if (rt_no_dialogs()) { fprintf(stderr, "dialog (FFD_NO_DIALOGS): version 1.1.3 could not be started -> quit\n"); return 1; }  /* a test must not go on with the other version */
    const SDL_MessageBoxButtonData two[2] = {{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 1, "Quit"}, {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 0, "Play 1.2.0"}};
    const SDL_MessageBoxButtonData one = {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Quit"};
    SDL_MessageBoxData d = {SDL_MESSAGEBOX_WARNING, NULL, "Final Fantasy Dimensions", text, can ? 2 : 1, can ? two : &one, NULL};
    int id = 1;
    if (!SDL_ShowMessageBox(&d, &id)) return !can || run;  /* nobody could be asked: never the other version on a run */
    return id != 0;
}
#endif

ffd_ver_t launcher_choose(void) {
    const char *f = getenv("FFD_GAME_VERSION");
    if (f && *f)
        for (int v = 0; v < FFD_NVER; v++) if (!strcmp(f, datadir_version_name((ffd_ver_t)v))) return (ffd_ver_t)v;
    int r120 = datadir_ready(FFD_V120), r113 = datadir_ready(FFD_V113);
    if (r120 && r113) return datadir_last();
    return r113 ? FFD_V113 : FFD_V120;
}

static struct { void *win; void (*shown)(void); } g_opening;
void launcher_opening(void *win, void (*shown)(void)) { g_opening.win = win; g_opening.shown = shown; }
int launcher_app(int argc, char **argv) {
#ifdef FFD_WITH_V113
    if (datadir_open() != 0) return -1;
    import_check_install();
    const ffd_ver_t v = launcher_choose();
    const char *want = getenv("FFD_GAME_VERSION");
    /* a test (FFD_NO_DIALOGS) that names a version gets that one or an error, never the other: a folder with 1.2.0 only once passed as 1.1.3.
     * FFD_IMPORT_DIR: 1.2.0 is about to be imported */
    if (want && *want && rt_no_dialogs() && !datadir_ready(v)) {
        const ffd_ver_t o = v == FFD_V113 ? FFD_V120 : FFD_V113;
        const char *dir = getenv("FFD_IMPORT_DIR");
        if (datadir_ready(o) && !(v == FFD_V120 && dir && *dir)) {
            fprintf(stderr, "launcher: FFD_GAME_VERSION asks for %s, but only %s is imported in %s -> quit\n", datadir_version_name(v), datadir_version_name(o), datadir_root());
            return 1;
        }
    }
    if (v != FFD_V113) return -1;
    ffd_paths_t p;
    datadir_paths(FFD_V113, &p);
    if (!datadir_ready(FFD_V113)) {
        rt_log("launcher: version 1.1.3 was chosen but is not imported in %s\n", datadir_root());
        return -1;
    }
    /* Everything the engine reads from the environment is set BEFORE engine_load: on Windows ffd113.dll has its own static CRT, whose
     * getenv() works on a copy of the process environment taken when the DLL loads (docs/LAUNCHER.md section 6, "CRT boundary"). */
    int had_data = getenv("FFD113_DATA") != NULL, had_launcher = getenv("FFD_LAUNCHER") != NULL, had_settings = getenv("FFD_SETTINGS") != NULL;
    setenv("FFD113_DATA", p.saves, 1);  /* the one shared saves folder (12-10) */
    setenv("FFD113_JITDIR", p.dir, 1);  /* the JIT warm list stays in v113/ */
    setenv("FFD_LAUNCHER", "1", 1);  /* the window host then offers the F1 Game version row */
    pix2010_recover();
    pix2010_topup();  /* the i-mode battle backgrounds for a pack imported before them (owner 12-18) */
    if (pix2010_ready()) setenv("FFD_PIXEL_DIR", pix2010_dir(), 0);  /* W41 Pixel mode: the imported pack (pixpack.c) */
    custom_env();  /* owner 12-18: the custom art / font folders, before engine_load (the DLL's CRT copies the environment) */
    setenv("FFD_SETTINGS", datadir_settings_path(), 0);  /* D6a: the one settings.ini (FFD_SETTINGS from the caller still wins) */
    if (!had_settings) setenv("FFD_SETTINGS_LAUNCHER", "1", 1);  /* Fable 1.3: ours, not the caller's: a data folder move may redirect it */
    setenv("FFD_LOG_GAME", "1.1.3", 1);  /* the crash report's game line (win32.c) */
    if (engine_load() != 0) {  /* the engine is missing or damaged: quit, or 1.2.0 with the environment it had */
        if (!had_data) unsetenv("FFD113_DATA");
        unsetenv("FFD113_JITDIR");
        if (!had_launcher) unsetenv("FFD_LAUNCHER");
        if (!had_settings) { unsetenv("FFD_SETTINGS"); unsetenv("FFD_SETTINGS_LAUNCHER"); }
        unsetenv("FFD_LOG_GAME");
        datadir_run_started();  /* (its note goes while the run is still known: this start did not fail because of the run) */
        if (engine_dialog()) return 1;
        datadir_run_aside();
        return -1;
    }
    datadir_set_last(FFD_V113);
    rt_log("launcher: playing 1.1.3 from %s\n", p.dir);
    char **av = calloc((size_t)argc + 4, sizeof *av);
    if (!av) return 1;
    int n = 0;
    av[n++] = argv[0];
    av[n++] = p.lib;
    av[n++] = p.obb;
    av[n++] = p.raw;
    for (int i = 1; i < argc; i++) av[n++] = argv[i];  /* --frames, --mute, --size, --shot ...: the window host reads what it knows */
    p_set_import(import_more);
#ifdef __ANDROID__
    gpu_surface_set_gone(p_window_gone);  /* gpu_surface.c: its frames, not this module's, use the window */
    touch_set_info(p_touch_info);  /* the on-screen gamepad (touch_android.c) asks 1.1.3's settings and F1 while it plays */
#endif
    if (p_set_saveio) p_set_saveio(import_save_file, export_save_file);
    if (p_set_runio) p_set_runio(run_file_io);
    if (p_set_opening && (g_opening.win || g_opening.shown)) p_set_opening(g_opening.win, g_opening.shown);
    int rc = p_main(n, av);
#ifdef __ANDROID__
    touch_set_info(NULL);
    gpu_surface_set_gone(NULL);
#endif
    free(av);
    return rc;
#else
    (void)argc; (void)argv;
    return -1;
#endif
}
