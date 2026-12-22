/* See launcher.h. */
#include "launcher.h"
#if defined(_WIN32) && defined(FFD_WITH_V113)
#define WIN32_LEAN_AND_MEAN
#include <windows.h> /* LoadLibrary (engine_load); before runtime.h and its short macros */
#endif
#include "../runtime/win32.h"  /* Windows: setenv (nothing elsewhere); before runtime.h */
#include "../runtime/runtime.h"  /* rt_log: logcat on Android */
#ifdef FFD_WITH_V113
#include "import.h"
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
static int engine_load(void) { return 0; }
#elif defined(FFD_WITH_V113)
/* Android: libffd113.so next to libmain.so in the APK (src/v113 target ffd113, built by the app's CMake), found by its name.
 * Linux: libffd113.so, Windows: ffd113.dll, next to the executable (src/v113 target ffd113). Loaded on first use; it exports only
 * ffd113_main, ffd113_set_import and (desktop) ffd113_proto_main. */
static int (*p_main)(int, char **);
static int (*p_proto_main)(int, char **);
static void (*p_set_import)(void (*)(int));
static void (*p_set_saveio)(int (*)(char *, size_t), int (*)(char *, size_t));  /* optional: an older module lacks it (rows hidden) */
#ifdef __ANDROID__
static int (*p_touch_info)(int), (*p_window_gone)(int);
#endif
#ifdef _WIN32
static int engine_load(void) {
    if (p_main) return 0;
    char path[1200];
    DWORD n = GetModuleFileNameA(NULL, path, sizeof path - 16);
    char *slash = n ? strrchr(path, '\\') : NULL;
    if (!slash) return -1;
    strcpy(slash + 1, "ffd113.dll");
    HMODULE h = LoadLibraryExA(path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!h) { rt_log("launcher: cannot load %s (error %lu)\n", path, (unsigned long)GetLastError()); return -1; }
    p_main = (int (*)(int, char **))(void *)GetProcAddress(h, "ffd113_main");
    p_proto_main = (int (*)(int, char **))(void *)GetProcAddress(h, "ffd113_proto_main");
    p_set_import = (void (*)(void (*)(int)))(void *)GetProcAddress(h, "ffd113_set_import");
    p_set_saveio = (void (*)(int (*)(char *, size_t), int (*)(char *, size_t)))(void *)GetProcAddress(h, "ffd113_set_saveio");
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
    p_main = (int (*)(int, char **))dlsym(h, "ffd113_main");
    p_proto_main = (int (*)(int, char **))dlsym(h, "ffd113_proto_main");
    p_set_import = (void (*)(void (*)(int)))dlsym(h, "ffd113_set_import");
    p_set_saveio = (void (*)(int (*)(char *, size_t), int (*)(char *, size_t)))dlsym(h, "ffd113_set_saveio");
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

ffd_ver_t launcher_choose(void) {
    const char *f = getenv("FFD_GAME_VERSION");
    if (f && *f)
        for (int v = 0; v < FFD_NVER; v++) if (!strcmp(f, datadir_version_name((ffd_ver_t)v))) return (ffd_ver_t)v;
    int r120 = datadir_ready(FFD_V120), r113 = datadir_ready(FFD_V113);
    if (r120 && r113) return datadir_last();
    return r113 ? FFD_V113 : FFD_V120;
}

int launcher_app(int argc, char **argv) {
#ifdef FFD_WITH_V113
    if (datadir_open() != 0) return -1;
    import_check_install();
    if (launcher_choose() != FFD_V113) return -1;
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
    if (engine_load() != 0) {  /* plays 1.2.0 instead (Android: the engine library is missing), with the environment it had */
        if (!had_data) unsetenv("FFD113_DATA");
        unsetenv("FFD113_JITDIR");
        if (!had_launcher) unsetenv("FFD_LAUNCHER");
        if (!had_settings) { unsetenv("FFD_SETTINGS"); unsetenv("FFD_SETTINGS_LAUNCHER"); }
        unsetenv("FFD_LOG_GAME");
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
