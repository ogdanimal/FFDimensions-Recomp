/* 1.1.3 prototype window host (SDL3 + Dawn): the game in a resizable window, mouse = touch, sound through SDL.
 * Usage: ffd113-win <libjniproxy.so 1.1.3> <main.113...obb> <res/raw dir> [--size WxH] [--frames N] [--shot N:file.png (up to 256)] [--mute]
 *                    [--key N:name:len]
 * Keys / gamepad: winopts.c mapping -> pad113.c (walking, A = confirm, B / Esc = back); Shift+Esc or closing the window quits. Paced by vsync (settings.ini vsync=0 or FFD_NO_VSYNC=1: a 60 fps
 * timer instead). Logs render() time every 2 seconds. FFD_HIDDEN_WINDOW=1 keeps the window hidden (tests), --mute keeps the sound off.
 * Settings: settings.ini (settings113.c) and the F1 menu are the 1.2.0 modules (src/host/settings_ui.c, overlay.c, winopts.c); this file
 * is the 1.1.3 side: pause = no render() (+ proto_suspend), window / vsync / volume / pause_unfocused / language from settings.ini.
 * Test keys (--key N:name:len, frame N of the loop): f1, f11, tab (fast-forward), up down left right a b (menu buttons), click-X-Y. */
#include "proto_game.h"
#include "floattest113.h"
#include "../gfx/gl1.h"
#include "../host/savedpics.h"
#include "../host/prelude.h"
#include "../host/menusound.h"
int rt_msg_shown(void);  /* enhance113.c */
#include "../host/settings.h"
#include "../host/settings_ui.h"
#include "../host/datadir.h"
#include "../runtime/overlay.h"  /* ov_expect, ov_digest: Dimensional Shuffle */
#include "../runtime/gamerules.h"
#include "../host/gameicon.h"
#include "../host/mouseidle.h"
#include "../host/gpu_surface.h"
#include "../host/hostfatal.h"
#include "proto_script.h"
#include "../host/longpress.h"
#include "../host/touchscreen.h"
#include "../host/touchq.h"
#include "../host/winopts.h"
#include "../host/bigcores.h"
#include "../host/promptbar.h"
#include "../host/textbox.h"
#include "../host/namepage.h"
#include "../host/controls_page.h"
#include "../runtime/runtime.h"  /* KEYS_*, PB_* */
#include "../runtime/testhooks.h"
#include "../runtime/saves.h"  /* saves_idle */
#include "../host/reopen.h"
#include "../host/rifts_title.h"
#include "../runtime/jobwork.h"
#include "../host/update.h"
#include "../host/updpages.h"
#include "../host/runresult.h"
#include "../host/runmark.h"
#include "../runtime/placebtn.h"
#include "../host/mapbtn.h"
#include "../host/beastnote.h"
#include "../runtime/rewards.h"  /* run_hold (owner 12-12) */
#include "../runtime/artkeep.h"
#include "../host/packdl.h"  /* dl_args */
#include "../host/remap.h"  /* buttons / keys (owner 12-12) */

#include <SDL3/SDL.h>
#include "../host/hidewin.h"
#include <SDL3/SDL_metal.h>
#include <webgpu/webgpu.h>

#include <stdio.h>
#include <stdlib.h>

/* B ANDROID-SETTINGS step 4 (W 12-20): FFD_MENU_TIME=1 logs the settings menu's frame time (the draw, the canvas upload, the frame's
 * submit) every 120 menu frames: average and slowest, in ms (SDL_Log: logcat on Android). Plain getenv: M's builds (test hooks on) read it from args.txt */
static void menu_time(uint64_t t0) {
    static int on = -1, n;
    static double sum, mx;
    if (on < 0) on = getenv("FFD_MENU_TIME") && (*getenv("FFD_MENU_TIME") == '1' || *getenv("FFD_MENU_TIME") == '2');  /* 2: also each touch redraw */
    if (!on) return;
    double ms = (double)(SDL_GetTicksNS() - t0) / 1e6;
    sum += ms;
    if (ms > mx) mx = ms;
    if (++n == 120) { SDL_Log("menu frame: avg %.2f ms, max %.2f ms (%d frames)", sum / n, mx, n); n = 0; sum = mx = 0; }
}
/* F12 (Fable review 5.8 / 6.2): into <data folder>/screenshots/ with the date and time in the name (a frame number alone repeats every
 * run); a run without a data folder (tests, dev) keeps the current folder */
static const char *shot_path(const char *prefix, int frame) {
    static char p[1400];
    const char *root = datadir_root();
    SDL_Time now;
    SDL_DateTime dt = {0};
    if (SDL_GetCurrentTime(&now)) SDL_TimeToDateTime(now, &dt, true);
    if (root && root[0]) {
        char d[1200];
        snprintf(d, sizeof d, "%s/screenshots", root);
        SDL_CreateDirectory(d);
        snprintf(p, sizeof p, "%s/%s-%04d%02d%02d-%02d%02d%02d-%05d.png", d, prefix, dt.year, dt.month, dt.day, dt.hour, dt.minute, dt.second, frame);
    } else snprintf(p, sizeof p, "%s-shot-%05d.png", prefix, frame);
    return p;
}

static SDL_AudioStream *g_audio;

static void SDLCALL audio_cb(void *ud, SDL_AudioStream *s, int additional, int total) {
    (void)ud; (void)total;
    static int16_t buf[2 * 4096];
    int frames = additional / 4;
    while (frames > 0) {
        int n = frames > 4096 ? 4096 : frames;
        audio32_mix(buf, n);
        SDL_PutAudioStreamData(s, buf, n * 4);
        frames -= n;
    }
}

static int SDLCALL test_fatal_thread(void *u) { (void)u; g32_fatal("test: FATAL on a thread (FFD_TEST_CRASH_KIND)"); }
static void apply_volume(void) { if (g_audio) SDL_SetAudioStreamGain(g_audio, g_settings.volume / 100.0f); prelude_volume(); }
static float cur_volume(void) { return g_settings.volume / 100.0f; }
static int g_running = 1;
static float g_stick_x, g_stick_y;
static int g_stick_dir[4];  /* F1 menu: the stick as d-pad buttons */
static int g_stick_moved;
/* a page of ours has closed: a stick still held there is no new push for the game. Asked before the stick's next movement counts, and once a frame */
static void stick_after_page(void) {
    static int was;
    const int on = settings_ui_active();
    if (was && !on) padui_stick_held(g_stick_x, g_stick_y);
    was = on;
}
static void menu_stick_button(int pb, int down, void *user) { (void)user; settings_ui_button(pb, down, SDL_GetTicks()); }
static void host_quit(void) { g_running = 0; }
/* Android: the app goes to the background (gpu_surface.c drops the surface; the event pump then blocks until it comes back): pause now,
 * the main loop resumes as after a focus loss */
static int paused;
#define JIT_USER_CAP 150000  /* blocks in jit-warm.blocks (17 bytes each: 2.5 MB at most); the route alone records ~23,000 */
static void lifecycle_background(void) {
    g32_jit_user_save();  /* Android may end the process in the background */
    settings_ui_flush();
    saves_last(3000);  /* ... and the last map's own save is on the drive */
    if (paused) return;
    paused = 1;
    rt_ff_hold(0);
    run_hold(RUN_KEY | RUN_TRIGGER | RUN_SCRIPT, 0);
    pad113_release_all();
    proto_suspend();
    if (g_audio) SDL_PauseAudioStreamDevice(g_audio);
}
static void choose_version(int v) { datadir_set_last((ffd_ver_t)v); }  /* F1 Game version row: next start (src/host/datadir.c) */
/* F1 Import game files: the all-in-one launcher hands over src/host/import.c's import_more() through ffd113_set_import (exported by the
 * engine next to ffd113_main; launcher.c calls it before ffd113_main). Standalone ffd113-win: never set, no row. 1.1.3 (playing) is skipped. */
static void (*g_import_more)(int running);
void ffd113_set_import(void (*fn)(int running)) { g_import_more = fn; }
static SDL_Window *g_icon_win;  /* the window that gets the game's icon again after an F1 import (owner 12-15) */
static void import_files(void) { if (g_import_more) g_import_more(FFD_V113); gameicon_apply(g_icon_win, FFD_V113); }
/* v0.1.2 (#4): F1 Import save / Export save, the launcher's src/host/import.c functions (same save, same checks as 1.2.0) */
static int (*g_save_import)(char *, size_t), (*g_save_export)(char *, size_t);
void ffd113_set_saveio(int (*imp)(char *, size_t), int (*exp)(char *, size_t)) { g_save_import = imp; g_save_export = exp; }
static int (*g_run_file)(int, const char *, unsigned char *, size_t *, char *, size_t);
void ffd113_set_runio(int (*io)(int, const char *, unsigned char *, size_t *, char *, size_t)) { g_run_file = io; }
/* 0.9.3.1: the first run's window is still on the screen (launcher.h launcher_opening): taken over as this one's, or closed by shown() at the first picture */
static struct { SDL_Window *win; void (*shown)(void); } g_opening;
void ffd113_set_opening(void *win, void (*shown)(void)) { g_opening.win = win; g_opening.shown = shown; }
/* v0.1.2: the Android on-screen gamepad (src/host/touch_android.c in libmain) asks the engine that is running: this one's settings
 * (Settings > Controls > Touch controls / size) and whether its F1 menu (or the naming page) is open. what: 0 mode (0 off, 1 auto, 2 on), 1 size %, 2 menu. */
int padui_touch_battle(void);
int padui_game_button_at(float x, float y);
int padui_idle_button(int pb);
int ffd113_touch_info(int what) {
    if (what >= 1 << 29) return padui_idle_button(remap_default_action_of_pad(what - (1 << 29)));
    if (what >= 1 << 28) {  /* touch_android.h TOUCH_INFO_GAMEBTN, as touch_info_local */
        const float x = (float)(what >> 14 & 0x3fff) / 16383.0f, y = (float)(what & 0x3fff) / 16383.0f;
        const int box = textbox_key_at(x, y);
        return box >= 0 ? box : padui_game_button_at(x, y) || mapbtn_at(x, y);
    }
    return what == 0 ? g_settings.touch_controls : what == 1 ? g_settings.touch_size : what == 2 ? settings_ui_active() || textbox_paged() : what == 3 ? rt_ff_active() : what == 4 ? padui_touch_battle() : what == 5 ? g_settings.touch_dpad : what == 6 ? padui_menu_row() : -1;  /* 4: #14; 5: issue #7 d-pad */
}
#ifdef __ANDROID__
int ffd113_window_gone(int ms) { return gpu_surface_window_gone(ms); }  /* launcher.c: Java's surfaceDestroyed while 1.1.3 draws */
#endif
static int remove_version(int v) { return v != FFD_V113 ? datadir_remove_game((ffd_ver_t)v) : -1; }  /* F1 Remove: never the playing version */

/* test script (--key N:name:len): the 1.2.0 window host's script keys that apply here */
typedef struct { int frame; char name[32]; int down; } key_ev_t;
static key_ev_t g_keys[1024];
static int g_nkeys;

/* step 6h (c3): I J K L = right stick up / left / down / right (world-map viewer pan), script names stick2-up/down/left/right */
#define stick2_of_scancode winopts_stick2_of_scancode  /* winopts.c, shared with 1.2.0 main_sdl.c */
static int stick2_of_name(const char *n) {
    static const char *nm[4] = {"stick2-up", "stick2-down", "stick2-left", "stick2-right"};
    for (int i = 0; i < 4; i++) if (!strcmp(n, nm[i])) return i;
    return -1;
}
static float g_rstick_x, g_rstick_y;

/* name entry: the game's createEditText (jni32.c) opens the shared host text box, fed by SDL text input; pad buttons reach it through padui
 * (padui_modal), whatever controller_ui is (item A: padui runs always, as on 1.2.0) */
static SDL_Window *g_win;
static double g_warm_ms;  /* JIT warm-up budget per frame (0 = off: no list) */
static void edit_open(const char *def, int max_len) { textbox_open(def, max_len); namepage_text_input(g_win); }

/* FFD113_SLOW hitch log: the counters at the start of a frame (relaxed reads; other threads add to some of them) */
typedef struct { uint64_t xlat, svc, rd, clr, alloc, slowmem; uint32_t tex; double tex_ms; } slow_snap_t;
static void slow_snap(slow_snap_t *s) {
    s->xlat = __atomic_load_n(&g32_xlat_insns, __ATOMIC_RELAXED);
    s->svc = g32_svc_count;
    s->rd = __atomic_load_n(&g32_read_bytes, __ATOMIC_RELAXED);
    s->clr = g32_clr_bytes;
    s->alloc = g32_alloc_bytes;
    s->slowmem = __atomic_load_n(&g32_slowmem, __ATOMIC_RELAXED);
    s->tex = g32_tex_n;
    s->tex_ms = g32_tex_ms;
}

int rewards113_helper(int kind);  /* rewards113.c: the F1 cheat rows */

/* one gamepad button or trigger (remap.h RM_PAD_*) through the remap (owner 12-12): game buttons, the menu, fast-forward, run */
static const char *rm_sc_name(int sc) { return SDL_GetScancodeName((SDL_Scancode)sc); }
static int rm_sc_from(const char *n) { SDL_Scancode s = SDL_GetScancodeFromName(n); return s == SDL_SCANCODE_UNKNOWN ? 0 : (int)s; }
static void menu_open(void) {  /* 5 (M 12-23): the stick starts from the middle, as in main_sdl.c: held when the menu closed, its next push did nothing */
    pad113_release_all(); winopts_note_size(); memset(g_stick_dir, 0, sizeof g_stick_dir); settings_ui_open();
}
static int rifts_open(int pb, int down) {  /* the title screen's button (rifts_title.h); 1 = taken */
    if (upmark_button(pb, down)) { menu_open(); settings_ui_newver(); return 1; }  /* the update's mark (updpages.h) */
    if (!rifts_title_button(pb, down)) return 0;
    menu_open(); settings_ui_rifts();
    return 1;
}
static int g_touch_src;  /* Fable N14: the event came from the Android on-screen pad: its drawn buttons use the default table */
static void pad_input(int b, int pressed) {
    if (pressed && !g_touch_src && settings_ui_capture_pad(b)) return;
    int a = g_touch_src ? remap_default_action_of_pad(b) : remap_action_of_pad(b);
    if (a == RM_MENU && pressed && g_touch_src) padui_pointer();  /* M's recheck 2: the handle is a touch (as a tap on the game), so F1 opens in the touch layout (item 5 b) */
    if (a == RM_MENU) {
        if (pressed && g_touch_src && settings_ui_active()) settings_ui_back(SDL_GetTicks());  /* the overlay's handle: one level (owner 12-20) */
        else if (pressed) { if (settings_ui_active()) settings_ui_menu_button(SDL_GetTicks()); else { if (!g_touch_src) settings_ui_from_pad(); menu_open(); } }
        return;
    }
    if (pressed && settings_ui_active() && remap_place_of_pad(b, 0, g_touch_src) == RM_MAP && settings_ui_map_close()) return;  /* as main_sdl.c */
    if ((!pressed || !settings_ui_active()) && placebtn_pad(b, pressed, g_touch_src)) return;
    if (a == RM_FF) { if (!settings_ui_active() || !pressed) rt_ff_press(pressed); return; }
    if (a == RM_RUN) { run_hold(RUN_TRIGGER, pressed); return; }
    if (a < 0) return;
    if (settings_ui_active()) settings_ui_button(a, pressed, SDL_GetTicks());
    else if (!rifts_open(a, pressed)) pad113_button(KEYS_GAMEPAD, a, pressed);
}
static Uint32 SDLCALL restore_timer113(void *ud, SDL_TimerID id, Uint32 iv) {  /* TEST minimize-MS */
    (void)id; (void)iv;
    SDL_Event e = {0};
    e.type = SDL_EVENT_WINDOW_RESTORED;
    e.window.windowID = (SDL_WindowID)(uintptr_t)ud;  /* (a window event without its window is dropped) */
    SDL_PushEvent(&e);
    return 0;
}
/* 12-13 (v0.1.2 RP5 check): the first-run import's dialogs drain the event queue (import.c's picker / progress loops), so the
 * SDL_EVENT_GAMEPAD_ADDED of a pad present at start was lost and the pad stayed unopened (no stick / hat) until the next start. Once the
 * main loop starts, every connected gamepad not open yet is opened (ADDED skips one already open). */
static void pads_open_all(void) {
    int n = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&n);
    for (int i = 0; ids && i < n; i++) {
        if (SDL_GetGamepadFromID(ids[i]) || !winopts_pad_allowed(ids[i])) continue;
        SDL_Gamepad *gp = SDL_OpenGamepad(ids[i]);
        g32_log("gamepad: %s %s (present at start)\n", gp ? "opened" : "cannot open", gp ? SDL_GetGamepadName(gp) : SDL_GetError());
    }
    SDL_free(ids);
}

int main(int argc, char **argv) {
    dl_args(argc, argv);
    const char *pos[3] = {0};
    enum { MAX_SHOTS = 256 };  /* test shots (12-12: was 8, and a 9th --shot was dropped without a word) */
    static int shot_f[MAX_SHOTS];
    static const char *shot[MAX_SHOTS];
    int npos = 0, w = 0, h = 0, max_frames = -1, mute = 0, nshot = 0;
    for (int i = 1; i < argc; i++) {
        const char *val = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(argv[i], "--size") && val) { sscanf(val, "%dx%d", &w, &h); i++; }
        else if (!strcmp(argv[i], "--frames") && val) { max_frames = atoi(val); i++; }
        else if (!strcmp(argv[i], "--shot") && val) {
            if (nshot < MAX_SHOTS) { shot_f[nshot] = atoi(val); shot[nshot++] = strchr(val, ':') ? strchr(val, ':') + 1 : "shot.png"; }
            else g32_log("--shot %s dropped: at most %d shots\n", val, MAX_SHOTS);
            i++;
        }
        else if (!strcmp(argv[i], "--key") && val) {
            key_ev_t e = {0};
            int len = 0;
            if (sscanf(val, "%d:%31[^:]:%d", &e.frame, e.name, &len) != 3 || len < 1 || g_nkeys + 2 > 1024) { fprintf(stderr, "--key N:name:len\n"); return 2; }
            e.down = 1; g_keys[g_nkeys++] = e;
            e.frame += len; e.down = 0; g_keys[g_nkeys++] = e;
            i++;
        }
        else if (!strcmp(argv[i], "--mute")) mute = 1;
        else if (val && script113_option(argv[i], val)) i++;  /* TEST: --map / --battle / --flag / --var / --mode (script113.c) */
        else if (val && proto_script_option(argv[i], val)) i++;  /* TEST: --tap --tapevery --hold --gcdump --script-size (proto_script.c) */
        else if (npos < 3) pos[npos++] = argv[i];
    }
    if (npos < 3) { fprintf(stderr, "usage: %s <libjniproxy.so> <main.113.obb> <res/raw dir> [--size WxH] [--frames N] [--shot N:file.png] [--mute] [--key N:name:len]\n", argv[0]); return 2; }
    remap_set_key_names(rm_sc_name, rm_sc_from);  /* SDL key names for the remap lines (remap.c) */
    settings113_init();  /* settings.ini before the window: size, mode, vsync, volume, language */
    if (g_settings_migrated) settings_save();  /* settings_version 2 written once (src/host/settings.c); not the headless proto */
    if (w > 0 && h > 0) { g_settings.width = w; g_settings.height = h; }  /* --size: this run */
    else { w = g_settings.width; h = g_settings.height; }
    int boot_lang = settings_language();  /* FFD_LANG still wins in jni32_init */
    jni32_set_language(settings_engine_language(boot_lang));
    langpack_set(boot_lang == LANG_ES);  /* Spanish: English in the engine, the pack's text (src/runtime/langpack.c) */
    if (getenv("FFD_LANG")) boot_lang = atoi(getenv("FFD_LANG"));
    settings_host_t sh = {winopts_apply_window, winopts_apply_vsync, apply_volume, host_quit, winopts_sizes,
                          SHF_WS_RESTART};
    if (getenv("FFD_LAUNCHER") && datadir_open() == 0) {  /* started by the all-in-one launcher: Game version row (both imported) */
        const datadir_run_t *run = datadir_run_info();
        datadir_run_starting();
        if (fj_lock_set(run ? &run->set : NULL) < 0) { SDL_Log("Dimensional Job Fiesta: the run cannot be drawn"); return 1; }
        fj_lock_final_set(run && run->final, datadir_run_reached_final);
        sl_start(run ? &run->set : NULL, run ? &run->used : NULL, datadir_run_used);  /* limited saving */
        if (run) { fj_lock_five_set(run->five); ov_expect(run->shuffle); }
        if (run) game_rules_apply();  /* settings113_init has applied the player's own rules before the run was known */
        sh.running_version = FFD_V113;
        sh.choose_version = choose_version;
        sh.version_count = datadir_count_ready;
        sh.import_files = g_import_more ? import_files : NULL;
        sh.remove_version = remove_version;
        sh.save_import = g_save_import;
        sh.save_export = g_save_export;
        sh.run_file = g_run_file;
    }
    sh.display_rates = winopts_display_rates;  /* v0.5.0 Frame rate row */
    sh.display_hz = winopts_display_hz;
    sh.rate_every = winopts_rate_every;
    sh.held_hz = winopts_held_hz;
    sh.pixel_density = winopts_pixel_density;
    sh.folly_state = fourjob113_state;
    sh.title_state = proto_title_state; sh.title_go = proto_title_request;
    sh.game_helper = rewards113_helper;  /* owner 12-12: Refill HP / MP and Add Gil (rewards113.c) */
    if (!getenv("FFD_LANG")) { sh.lang_live = proto_lang_request; sh.lang_now = proto_lang_now; proto_lang_set_boot(boot_lang); }  /* W 12-20 */
    settings_ui_init(&sh, boot_lang);
    update_begin();
    run_result_init(sh.folly_state);
    winopts_set_scripted(max_frames > 0 || getenv("FFD_VIRTUAL_PAD") || getenv("FFD_HIDDEN_WINDOW"));  /* test runs ignore real pads (winopts.h) */
    if (getenv("FFD_HANGDOG")) g32_hangdog_start();  /* 12-21: stall dumps (plain getenv: M sets it in args.txt) */
    host_errors_init();  /* the boxes for the player: save errors, FATALs, a failed start */
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) return host_start_failed(HOST_NO_DISPLAY, SDL_GetError());
    hidewin_started();
    SDL_WindowFlags fl = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
#ifdef __APPLE__
    fl |= SDL_WINDOW_METAL;
#endif
#ifdef __ANDROID__
    fl |= SDL_WINDOW_FULLSCREEN;  /* immersive, as the 1.2.0 host */
#endif
#ifdef __ANDROID__
    const int fit_first = 0;
#else  /* windowed: created hidden, shown once it fits the usable area (as the 1.2.0 host) */
    const int fit_first = g_settings.window_mode == WM_WINDOWED;
#endif
    const int taken = g_opening.win != NULL;
    if (getenv("FFD_HIDDEN_WINDOW") || fit_first) fl |= SDL_WINDOW_HIDDEN;
    SDL_Window *win = taken ? g_opening.win : SDL_CreateWindow(getenv("FFD_LAUNCHER") ? "Final Fantasy Dimensions 1.1.3 (recomp)" : "Final Fantasy Dimensions 1.1.3 (dynarmic prototype)", w, h, fl);
    if (taken) SDL_SetWindowTitle(win, "Final Fantasy Dimensions 1.1.3 (recomp)");
    if (!win) return host_start_failed(HOST_NO_DISPLAY, SDL_GetError());
    host_errors_window(win);
    g_icon_win = win;
    gameicon_apply(win, FFD_V113);  /* the game's own icon from the player's files, if imported (src/host/gameicon.h, owner 12-15) */
    winopts_init(win);
    reopen_host(win, host_quit);
    if (taken) winopts_taken(w, h);
    else if (g_settings.window_mode != WM_WINDOWED) winopts_apply_window();
    else winopts_fit_window("start");  /* a saved size larger than the usable area (src/host/winfit.h) */
    if (fit_first && !taken && !getenv("FFD_HIDDEN_WINDOW")) {
        SDL_ShowWindow(win);
        SDL_SyncWindow(win);
        winopts_fit_window("shown");  /* macOS reads no borders on a hidden window (M 12-13): fit again with the title bar counted */
    }
    if (gpu_surface_init(win, lifecycle_background, NULL) != 0) return host_start_failed(HOST_NO_GPU, "");  /* src/host/gpu_surface.c, shared with the 1.2.0 host */
    int pw, ph;
    SDL_GetWindowSizeInPixels(win, &pw, &ph);
    winopts_apply_vsync();  /* FFD_NO_VSYNC=1 wins */
    if (proto_boot(pos[0], pos[1], pos[2], pw, ph) != 0) return host_start_failed(HOST_BAD_FILES, "");
    if (getenv("FFD_LAUNCHER")) datadir_run_shuffled(ov_digest());
    touchq_set_look(proto_touch_look);
    touchq_set_reset(proto_touch_reset);  /* the two-finger hold / a resume end the game's press with no release (touchq.h) */
    if (!mute && SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        SDL_AudioSpec spec = {SDL_AUDIO_S16, 2, 48000};
        g_audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, audio_cb, NULL);
        if (g_audio) { apply_volume(); SDL_ResumeAudioStreamDevice(g_audio); }
        else g32_log("audio: %s (running silent)\n", SDL_GetError());
    }
    { prelude_host_t ph_ = {pos[1], &g_audio, cur_volume, proto_bgm, proto_chiptune, NULL};  /* no Update call: the guest sound thread refills by itself on the real clock (calling it from here crashed in the decoder, W 12-20) */ prelude_init(&ph_, mute || !g_audio);
      menusound_host_t ms_ = {pos[1], cur_volume, proto_se_level}; menusound_init(&ms_, mute || !g_audio); }  /* the settings menu's music */
    /* pause = no render() and the game's own sound suspend (1.2.0: pause_game); focus loss only when pause_unfocused */
    int focused = 1, minimized = 0, down = 0, box_down = 0, mark = 0, frame = 0, nstat = 0;
    g_win = win;
    jni_edit_open = edit_open;
    namepage_init();
    if (getenv("FFD113_JITWARM") && g32_jit_warm_load(getenv("FFD113_JITWARM"))) g_warm_ms = getenv("FFD113_JITWARM_MS") ? atof(getenv("FFD113_JITWARM_MS")) : 4.0;
    else if (getenv("FFD_LAUNCHER") || getenv("FFD113_JITUSER")) {  /* D5b: the per-user list in the data folder (launcher starts; FFD113_JITUSER=1 tests) */
        char jp[1100];
        snprintf(jp, sizeof jp, "%s/jit-warm.blocks", getenv("FFD113_JITDIR") ? getenv("FFD113_JITDIR") : getenv("FFD113_DATA") ? getenv("FFD113_DATA") : "build/v113-data");
        g32_jit_user_open(jp, JIT_USER_CAP);
        g_warm_ms = getenv("FFD113_JITWARM_MS") ? atof(getenv("FFD113_JITWARM_MS")) : 4.0;
    }
    double stat_t = proto_now_ms(), stat_sum = 0, stat_max = 0;
    double slow_ms = getenv("FFD113_SLOW") ? atof(getenv("FFD113_SLOW")) : 0;
    int stub_ms = slow_ms > 0 && getenv("FFD113_STUBTIME");  /* cpu.cpp times every import while FFD113_STUBTIME is set */
    while (g_running) {
        host_fatal_poll();
#ifdef __ANDROID__
        bigcores_tick();
#endif
        for (int k = 0; k < g_nkeys; k++) {  /* script keys of this frame */
            if (g_keys[k].frame != frame) continue;
            const char *n = g_keys[k].name;
            int d = g_keys[k].down, cx, cy, dx1, dy1, pb = winopts_button_of_name(n);
            if (!strcmp(n, "f1")) { if (d) { if (settings_ui_active()) settings_ui_menu_button(SDL_GetTicks()); else menu_open(); } }
            else if (!strcmp(n, "f11")) { if (d) winopts_toggle_fullscreen(); }
            else if (sscanf(n, "minimize-%d", &cx) == 1) {  /* TEST: minimised, restored cx ms later from a timer (frames stop while minimised) */
                if (d) { rt_log("script: key %s down at frame %d\n", n, frame); SDL_Event e = {0}; e.type = SDL_EVENT_WINDOW_MINIMIZED; e.window.windowID = SDL_GetWindowID(win); SDL_PushEvent(&e); SDL_AddTimer((Uint32)cx, restore_timer113, (void *)(uintptr_t)SDL_GetWindowID(win)); }
            }
            else if (!strcmp(n, "unfocus") || !strcmp(n, "focus")) {  /* TEST: another window is used, ours again (as SDL reports it) */
                if (d) { rt_log("script: key %s down at frame %d\n", n, frame); SDL_Event e = {0}; e.type = *n == 'u' ? SDL_EVENT_WINDOW_FOCUS_LOST : SDL_EVENT_WINDOW_FOCUS_GAINED; e.window.windowID = SDL_GetWindowID(win); SDL_PushEvent(&e); }
            }
            else if (!strcmp(n, "quit")) { if (d) { SDL_Event e = {0}; e.type = SDL_EVENT_QUIT; SDL_PushEvent(&e); } }  /* TEST: the window's close button (memory checks) */
            else if (!strcmp(n, "f12")) {  /* a real F12 key event through SDL's queue (tests the screenshot path) */
                if (d) { SDL_Event e = {0}; e.type = SDL_EVENT_KEY_DOWN; e.key.key = SDLK_F12; e.key.down = true; SDL_PushEvent(&e); }
            }
            else if (!strcmp(n, "tab") || !strcmp(n, "ff")) { if (!settings_ui_active()) rt_ff_hold(d); }  /* ff: the launcher's script name (game.c) */
            else if (!strcmp(n, "run")) run_hold(RUN_SCRIPT, d > 0);  /* hold to run (game.c's script name) */
            else if (stick2_of_name(n) >= 0) { if (settings_ui_active()) settings_ui_stick2_key(stick2_of_name(n), d); else padui_stick2_key(stick2_of_name(n), d); }
            else if (pb >= 0) { if (settings_ui_active()) settings_ui_button(pb, d, SDL_GetTicks()); else if (!rifts_open(pb, d)) { placebtn_script(pb, d); pad113_button(KEYS_SCRIPT, pb, d); } }
            else if (sscanf(n, "size-%dx%d", &cx, &cy) == 2) { if (d) SDL_SetWindowSize(g_win, cx, cy); }  /* a window resize mid-run (2.4 tests) */
            else if (sscanf(n, "move-%d-%d", &cx, &cy) == 2) {  /* (TEST, mouseidle.h) only a motion event at window pixel (X, Y), no button */
                if (d > 0) { SDL_Event e; SDL_zero(e); e.type = SDL_EVENT_MOUSE_MOTION; e.motion.windowID = SDL_GetWindowID(win);
                    e.motion.x = cx / SDL_GetWindowPixelDensity(win); e.motion.y = cy / SDL_GetWindowPixelDensity(win); SDL_PushEvent(&e); }
            }
            else if (sscanf(n, "click-%d-%d", &cx, &cy) == 2) {  /* a left click at window pixel (X, Y) through SDL's event queue */
                float dn = SDL_GetWindowPixelDensity(win);
                SDL_Event e;
                SDL_zero(e);
                e.type = SDL_EVENT_MOUSE_MOTION;
                e.motion.windowID = SDL_GetWindowID(win);
                e.motion.x = cx / dn; e.motion.y = cy / dn;
                if (d) SDL_PushEvent(&e);
                SDL_zero(e);
                e.type = d ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
                e.button.windowID = SDL_GetWindowID(win);
                e.button.button = SDL_BUTTON_LEFT;
                e.button.down = d != 0;
                e.button.x = cx / dn; e.button.y = cy / dn;
                SDL_PushEvent(&e);
            } else if (sscanf(n, "finger-%d-%d-%d", &dx1, &cx, &cy) == 3) {  /* TEST: a finger on a trackpad (main_sdl.c) */
                SDL_Event e; SDL_zero(e);
                e.type = d ? SDL_EVENT_FINGER_DOWN : SDL_EVENT_FINGER_UP; e.tfinger.windowID = SDL_GetWindowID(win); e.tfinger.touchID = 7777; e.tfinger.fingerID = (SDL_FingerID)dx1;
                e.tfinger.x = (float)cx / (float)pw; e.tfinger.y = (float)cy / (float)ph;
                SDL_PushEvent(&e);
            } else if (sscanf(n, "wheel-%d-%d-%d", &cx, &cy, &dx1) == 3) {  /* the mouse wheel over (X, Y), N hundredths of a notch (main_sdl.c) */
                const float dn = SDL_GetWindowPixelDensity(win);
                SDL_Event e; SDL_zero(e);
                e.type = SDL_EVENT_MOUSE_WHEEL; e.wheel.windowID = SDL_GetWindowID(win); e.wheel.y = (float)dx1 / 100; e.wheel.mouse_x = (float)cx / dn; e.wheel.mouse_y = (float)cy / dn;
                if (d > 0) SDL_PushEvent(&e);
            } else if (sscanf(n, "axis-%d-%d", &cx, &cy) == 2) {  /* the left stick at X, Y percent (main_sdl.c) */
                for (int a = 0; a < 2; a++) {
                    SDL_Event e; SDL_zero(e);
                    e.type = SDL_EVENT_GAMEPAD_AXIS_MOTION; e.gaxis.axis = a ? SDL_GAMEPAD_AXIS_LEFTY : SDL_GAMEPAD_AXIS_LEFTX; e.gaxis.value = (Sint16)(d ? (a ? cy : cx) * 327 : 0);
                    SDL_PushEvent(&e);
                }
            } else if (sscanf(n, "drag-%d-%d-%d-%d", &cx, &cy, &dx1, &dy1) == 4) {  /* pressed at the first point, released at the second (main_sdl.c) */
                const float dn = SDL_GetWindowPixelDensity(win);
                SDL_Event e; SDL_zero(e);
                e.type = SDL_EVENT_MOUSE_MOTION; e.motion.windowID = SDL_GetWindowID(win); e.motion.x = (float)(d ? cx : dx1) / dn; e.motion.y = (float)(d ? cy : dy1) / dn;
                SDL_PushEvent(&e);
                SDL_zero(e);
                e.type = d ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP; e.button.windowID = SDL_GetWindowID(win);
                e.button.button = SDL_BUTTON_LEFT; e.button.down = d != 0; e.button.x = (float)(d ? cx : dx1) / dn; e.button.y = (float)(d ? cy : dy1) / dn;
                SDL_PushEvent(&e);
            } else if (sscanf(n, "sc-%d", &cx) == 1) {  /* sc-N: a key (SDL scancode N) through SDL's queue, as 1.2.0 main_sdl.c (issue #2 Enter test) */
                SDL_Event e = {0};
                e.type = d ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP; e.key.scancode = (SDL_Scancode)cx;
                e.key.key = SDL_GetKeyFromScancode((SDL_Scancode)cx, 0, false); e.key.down = d != 0;
                SDL_PushEvent(&e);
            } else if (!strncmp(n, "text-", 5)) { if (d) namepage_test_type(n + 5);
            } else if (sscanf(n, "pad-%d", &cx) == 1) {  /* pad-N: gamepad button N through SDL's queue (the pad path: remap + KEYS_GAMEPAD) */
                SDL_Event e = {0};
                e.type = d ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP; e.gbutton.button = (Uint8)cx; e.gbutton.down = d != 0;
                SDL_PushEvent(&e);
            } else g32_log("--key: unknown key %s\n", n);
        }
        SDL_Event ev;
        { static int pads_done; if (!pads_done) { pads_done = 1; pads_open_all(); } }
        mouse_idle_tick(g_win);  /* the pointer goes away after 5 s without a movement (mouseidle.h) */
        while (SDL_PollEvent(&ev)) {
            /* Fable R1 (12-13): window events of other windows (the import progress window, message boxes) are not the game's: a
             * minimised progress window must not leave the game paused */
            if (ev.type >= SDL_EVENT_WINDOW_FIRST && ev.type <= SDL_EVENT_WINDOW_LAST && ev.window.windowID != SDL_GetWindowID(g_win)) continue;
            switch (ev.type) {
            case SDL_EVENT_QUIT:  /* Fable 1.2: a window close while the data folder is being moved waits for the move (asked again after) */
                if (datadir_moving()) { SDL_Log("datadir: move in progress: the window stays open until it is done"); break; }
                g_running = 0;
                break;
            case SDL_EVENT_TEXT_INPUT:
                namepage_typed();
                textbox_input(ev.text.text);
                break;
            case SDL_EVENT_KEY_DOWN:
                if (ev.key.key == SDLK_ESCAPE && (ev.key.mod & SDL_KMOD_SHIFT) && !ev.key.repeat && winopts_quit_chord(SDL_GetTicks(), 0)) {  /* twice within 2 s (ORCH 12-12) */  /* Shift+Esc quits (not during a data-folder move, as window close; Fable R.5); Esc = B (closes the F1 menu, back in the game) */
                    if (datadir_moving()) SDL_Log("datadir: move in progress: Shift+Esc waits until it is done");
                    else g_running = 0;
                }
                else if (ev.key.key == SDLK_ESCAPE && (ev.key.mod & SDL_KMOD_SHIFT) && !ev.key.repeat && (g32_log("Shift+Esc: press again within 2 s to quit\n"), 0)) {}
                else if (ev.key.key == SDLK_F12 && !ev.key.repeat) {  /* screenshot of the next frame (shot_path) */
                    const char *path = shot_path("ffd113", frame);
                    gl1_gpu_screenshot(path);
                    g32_log("F12: %s\n", path);
                }
                else if ((ev.key.key == SDLK_F11 || ((ev.key.key == SDLK_RETURN || ev.key.key == SDLK_KP_ENTER) && (ev.key.mod & SDL_KMOD_ALT))) &&
                         !ev.key.repeat)
                    winopts_toggle_fullscreen();
                else if (settings_ui_type_key((int)ev.key.key, ev.key.mod, ev.key.repeat)) {}  /* a run code is being typed in the menu */
                else if (!ev.key.repeat && settings_ui_capture_key((int)ev.key.scancode)) {}  /* the remap page is waiting for a key */
                else if (remap_action_of_key((int)ev.key.scancode) == RM_MENU && !ev.key.repeat) {  /* F1 (+ any key bound to Menu) */
                    if (ev.key.scancode == SDL_SCANCODE_AC_BACK && settings_ui_active()) settings_ui_back(SDL_GetTicks());  /* Android Back: one level (owner 12-20) */
                    else if (settings_ui_active()) settings_ui_menu_button(SDL_GetTicks());
                    else menu_open();
                }
                else if (!ev.key.repeat && settings_ui_active() && remap_place_of_key((int)ev.key.scancode, 0) == RM_MAP && settings_ui_map_close()) {}  /* as main_sdl.c */
                else if (!ev.key.repeat && !settings_ui_active() && !textbox_active() && placebtn_key((int)ev.key.scancode, 1)) {}
                else if (settings_ui_active()) {  /* the menu is modal */
                    if (winopts_button_of_scancode(ev.key.scancode) >= 0 && !ev.key.repeat)
                        settings_ui_key(winopts_button_of_scancode(ev.key.scancode), 1, SDL_GetTicks());
                    else if (winopts_stick2_of_scancode(ev.key.scancode) >= 0 && !ev.key.repeat) settings_ui_stick2_key(winopts_stick2_of_scancode(ev.key.scancode), 1);
                }
                else if (textbox_active()) {  /* the name entry box is modal: keys go to it, not to the game (1.2.0 main_sdl.c) */
                    namepage_typed();
                    if (ev.key.key == SDLK_BACKSPACE) textbox_key(TEXTBOX_BACKSPACE);
                    else if ((ev.key.key == SDLK_RETURN || ev.key.key == SDLK_KP_ENTER) && !ev.key.repeat) textbox_key(TEXTBOX_ENTER);
                    else if (ev.key.key == SDLK_ESCAPE && !ev.key.repeat) textbox_key(TEXTBOX_CANCEL);
                    else if (ev.key.key == SDLK_TAB && !ev.key.repeat) textbox_key(TEXTBOX_PAGE);
                    else if ((ev.key.key == SDLK_UP || ev.key.key == SDLK_DOWN || ev.key.key == SDLK_LEFT || ev.key.key == SDLK_RIGHT) && !ev.key.repeat &&
                             winopts_button_of_scancode(ev.key.scancode) >= 0)  /* arrows: the on-screen keyboard's cursor */
                        pad113_button(KEYS_KEYBOARD, winopts_button_of_scancode(ev.key.scancode), 1);
                    if (!textbox_active()) SDL_StopTextInput(win);
                }
                else if (stick2_of_scancode(ev.key.scancode) >= 0) padui_stick2_key(stick2_of_scancode(ev.key.scancode), 1);
                else if (remap_action_of_key((int)ev.key.scancode) == RM_FF && !ev.key.repeat) rt_ff_press(1);  /* fast-forward (remap.c) */
                else if (remap_action_of_key((int)ev.key.scancode) == RM_RUN) run_hold(RUN_KEY, 1);  /* hold to run (owner 12-12) */
                else if (winopts_button_of_scancode(ev.key.scancode) >= 0 && !ev.key.repeat && !rifts_open(winopts_button_of_scancode(ev.key.scancode), 1))  /* the game: keys.c walking + A / B pulses */
                    pad113_button(KEYS_KEYBOARD, winopts_button_of_scancode(ev.key.scancode), 1);
                break;
            case SDL_EVENT_KEY_UP:
                placebtn_key((int)ev.key.scancode, 0);
                if (remap_action_of_key((int)ev.key.scancode) == RM_FF) rt_ff_press(0);
                if (remap_action_of_key((int)ev.key.scancode) == RM_RUN) run_hold(RUN_KEY, 0);
                if (stick2_of_scancode(ev.key.scancode) >= 0) { padui_stick2_key(stick2_of_scancode(ev.key.scancode), 0); settings_ui_stick2_key(stick2_of_scancode(ev.key.scancode), 0); }
                if (winopts_button_of_scancode(ev.key.scancode) >= 0) {
                    pad113_button(KEYS_KEYBOARD, winopts_button_of_scancode(ev.key.scancode), 0);
                    settings_ui_key(winopts_button_of_scancode(ev.key.scancode), 0, SDL_GetTicks());
                }
                break;
            case SDL_EVENT_GAMEPAD_ADDED: {
                if (SDL_GetGamepadFromID(ev.gdevice.which) || !winopts_pad_allowed(ev.gdevice.which)) break;  /* already opened by pads_open_all;
                                                                                    * a real pad in a scripted test run stays closed */
                SDL_Gamepad *gp = SDL_OpenGamepad(ev.gdevice.which);
                g32_log("gamepad: %s %s\n", gp ? "opened" : "cannot open", gp ? SDL_GetGamepadName(gp) : SDL_GetError());
                break;
            }
            case SDL_EVENT_GAMEPAD_REMOVED: {
                SDL_Gamepad *gp = SDL_GetGamepadFromID(ev.gdevice.which);
                if (gp) SDL_CloseGamepad(gp);
                pad113_release_all();
                int rel = winopts_pad_release((unsigned)ev.gdevice.which);  /* its slot is freed (Fable N17); a trigger only it held is let go (N18) */
                for (int t = 0; t < 2; t++) if (rel & (1 << t)) pad_input(t ? RM_PAD_RT : RM_PAD_LT, 0);
                g_stick_x = g_stick_y = 0;
                g32_log("gamepad: removed\n");
                break;
            }
            case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
            case SDL_EVENT_GAMEPAD_BUTTON_UP: {
                if (getenv("FFD_LOG_PAD")) g32_log("gamepad: button %d %s\n", ev.gbutton.button, ev.gbutton.down ? "down" : "up");
                if (ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) winopts_pad_used(ev.gbutton.which);
                g_touch_src = ev.gbutton.which == (SDL_JoystickID)REMAP_TOUCH_PAD_ID;
                pad_input(ev.gbutton.button, ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN);
                g_touch_src = 0;
                break;
            }
            case SDL_EVENT_GAMEPAD_AXIS_MOTION:
                if (ev.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || ev.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {  /* triggers as buttons */
                    int t = ev.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, on = winopts_pad_trigger((unsigned)ev.gaxis.which, t, ev.gaxis.value);  /* per pad (Fable N18) */
                    if (on >= 0) { g_touch_src = ev.gaxis.which == (SDL_JoystickID)REMAP_TOUCH_PAD_ID; pad_input(t ? RM_PAD_RT : RM_PAD_LT, on); g_touch_src = 0; }
                    break;
                }
                else if (ev.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX || ev.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY) {  /* per pad (owner 12-12) */
                    stick_after_page();
                    winopts_pad_stick((unsigned)ev.gaxis.which, ev.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY, ev.gaxis.value / 32767.0f, &g_stick_x, &g_stick_y);
                }
                else if (ev.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHTX || ev.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHTY) {  /* right stick: world-map viewer pan (step 6h) */
                    if (ev.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHTX) g_rstick_x = ev.gaxis.value / 32767.0f; else g_rstick_y = ev.gaxis.value / 32767.0f;
                    if (settings_ui_active()) settings_ui_stick2(g_rstick_y); else padui_stick2(g_rstick_x < -1 ? -1 : g_rstick_x, g_rstick_y < -1 ? -1 : g_rstick_y);
                    break;
                }
                else break;
                if (settings_ui_active()) g_stick_moved = 1;  /* (as a d-pad, after the events) */
                else pad113_stick(g_stick_x < -1 ? -1 : g_stick_x, g_stick_y < -1 ? -1 : g_stick_y);
                break;
#ifdef __APPLE__
            case SDL_EVENT_WINDOW_ENTER_FULLSCREEN: winopts_system_fullscreen(1); break;
            case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN: winopts_system_fullscreen(0); break;
#endif
            case SDL_EVENT_WINDOW_DISPLAY_CHANGED:  /* another display, or its scale changed: fit again (winopts.c) */
            case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
                winopts_fit_window(ev.type == SDL_EVENT_WINDOW_DISPLAY_CHANGED ? "display" : "scale");
                break;
            case SDL_EVENT_WINDOW_FOCUS_LOST: focused = 0; pad113_release_all(); settings_ui_flush(); break;
            case SDL_EVENT_WINDOW_FOCUS_GAINED: focused = 1; break;
            case SDL_EVENT_WINDOW_MINIMIZED: minimized = 1; settings_ui_flush(); break;
            case SDL_EVENT_WINDOW_RESTORED: case SDL_EVENT_WINDOW_MAXIMIZED: minimized = 0; break;
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                SDL_GetWindowSizeInPixels(win, &pw, &ph);
                gl1_gpu_resize(pw, ph);
                proto_size(pw, ph);
                settings_ui_pointer_reset();
                break;
            case SDL_EVENT_FINGER_DOWN:  /* two-finger hold into the menu (longpress.c); the game's touch is SDL's mouse event */
            case SDL_EVENT_FINGER_UP:
            case SDL_EVENT_FINGER_CANCELED:
            case SDL_EVENT_FINGER_MOTION: {
                const int known = touch_known(&ev.tfinger), what = ev.type == SDL_EVENT_FINGER_DOWN ? 0 : ev.type == SDL_EVENT_FINGER_MOTION ? 1 : 2;
                if (!known) break;  /* a trackpad */
                longpress_finger(what, (uint64_t)ev.tfinger.fingerID, ev.tfinger.x * pw, ev.tfinger.y * ph, settings_ui_active() || textbox_active(), SDL_GetTicks());
                settings_ui_finger(what, (uint64_t)ev.tfinger.fingerID, ev.tfinger.x * pw, ev.tfinger.y * ph, known);
                break;
            }
            case SDL_EVENT_MOUSE_WHEEL:  /* the settings menu's rows (settings_ui.c); the game knows no wheel */
                if (settings_ui_active()) { const float d = SDL_GetWindowPixelDensity(win); settings_ui_wheel(ev.wheel.mouse_x * d, ev.wheel.mouse_y * d, ev.wheel.y, SDL_GetTicks()); }
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_UP:
            case SDL_EVENT_MOUSE_MOTION: {
                float d = SDL_GetWindowPixelDensity(win);
                float x = (ev.type == SDL_EVENT_MOUSE_MOTION ? ev.motion.x : ev.button.x) * d;
                float y = (ev.type == SDL_EVENT_MOUSE_MOTION ? ev.motion.y : ev.button.y) * d;
                /* touch way into the menu (src/host/longpress.c, shared with 1.2.0: hold on the frame around the picture; Android, or FFD_LONGPRESS=1) */
                if (longpress_event(ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? 0 : ev.type == SDL_EVENT_MOUSE_BUTTON_UP ? 2 : 1, x, y, pw, ph,
                                    settings_ui_active() || textbox_active(), SDL_GetTicks()))
                    break;
                if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && !focused) focused = 1;  /* a click means the window has the user again */
                else if (settings_ui_active()) {  /* modal: hover selects, a left click (on release) acts */
                    if ((ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN || ev.type == SDL_EVENT_MOUSE_BUTTON_UP) && ev.button.button == SDL_BUTTON_LEFT)
                        settings_ui_pointer_press(x, y, ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN);  /* hold on the preview: larger */
                    settings_ui_pointer(x, y, ev.type == SDL_EVENT_MOUSE_BUTTON_UP && ev.button.button == SDL_BUTTON_LEFT);
                    if (down) { down = 0; touchq_push(2, x, y); }  /* never leave the game a finger down */
                }
                else if (textbox_active()) {  /* modal: clicks go to the box (a press that began before it opened does not) */
                    if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev.button.button == SDL_BUTTON_LEFT) box_down = 1;
                    if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP && ev.button.button == SDL_BUTTON_LEFT && box_down) { box_down = 0; textbox_click(x, y); }
                    if (!textbox_active()) SDL_StopTextInput(win);
                    if (down) { down = 0; touchq_push(2, x, y); }  /* never leave the game a finger down */
                }
                else if (!down && (ev.type == SDL_EVENT_MOUSE_MOTION || ev.button.button == SDL_BUTTON_LEFT) && (mark = upmark_pointer(ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? 0 : ev.type == SDL_EVENT_MOUSE_BUTTON_UP ? 2 : 1, x, y)) != 0) { if (mark == 2) { menu_open(); settings_ui_newver(); } }  /* the update's mark on the title */
                else if (!down && (ev.type == SDL_EVENT_MOUSE_MOTION || ev.button.button == SDL_BUTTON_LEFT) && mapbtn_pointer(ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? 0 : ev.type == SDL_EVENT_MOUSE_BUTTON_UP ? 2 : 1, x, y)) {}  /* our Map button: not the game's */
                else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev.button.button == SDL_BUTTON_LEFT) { down = 1; padui_pointer(); touchq_push(0, x, y); }
                else if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP && ev.button.button == SDL_BUTTON_LEFT && down) { down = 0; touchq_push(2, x, y); }
                else if (ev.type == SDL_EVENT_MOUSE_MOTION && down) touchq_push(1, x, y);
                break;
            }
            default: break;
            }
        }
        if (g_stick_moved && settings_ui_active()) winopts_stick_as_dpad(g_stick_x, g_stick_y, g_stick_dir, menu_stick_button, NULL);  /* both axes of a push are known now */
        g_stick_moved = 0;
        stick_after_page();
        {
            float lx, ly;
            if (longpress_poll(SDL_GetTicks(), settings_ui_active() || textbox_active(), &lx, &ly) && down) {  /* the game's touch: cancelled (longpress.h) */
                down = 0; touchq_cancel();
            }
            if (longpress_open_due(SDL_GetTicks(), settings_ui_active() || textbox_active())) {
                menu_open();
            }
            static int cancel_ms = -2;  /* TEST FFD_TEST_CANCEL_MS=N: a mouse press held N ms is cancelled as the two-finger hold does it (as main_sdl.c) */
            static uint64_t down_at;
            if (cancel_ms == -2) { const char *e = test_getenv("FFD_TEST_CANCEL_MS"); cancel_ms = e ? atoi(e) : -1; }
            if (!down) down_at = 0;
            else if (!down_at) down_at = SDL_GetTicks();
            else if (cancel_ms >= 0 && SDL_GetTicks() - down_at >= (uint64_t)cancel_ms) { down = 0; down_at = 0; touchq_cancel(); g32_log("test: press cancelled\n"); }
        }
        winopts_fit_poll();  /* a display / scale fit held back during a drag (winopts.c) */
        settings_ui_poll();
        if (settings_ui_map_new()) winopts_stick_held(g_stick_x, g_stick_y, g_stick_dir);
        int menu = settings_ui_active();
        int want_pause = minimized || gpu_surface_background() || (!focused && g_settings.pause_unfocused);
        int pre = prelude_menu_frame(settings_ui_map() ? PRELUDE_MAP : menu, want_pause);  /* always called (B review 12-20: the Prelude played on while minimised) */
        if (want_pause || pre) {  /* the menu: once the game's music has faded (not at the title) */
            if (!paused) {
                paused = 1;
                rt_ff_hold(0);
                run_hold(RUN_KEY | RUN_TRIGGER | RUN_SCRIPT, 0);
                g32_jit_user_save();  /* a pause (focus, F1, background) is a quiet moment to keep what was translated */
                if (want_pause) proto_suspend(); else proto_suspend_sound();
                if (g_audio) SDL_PauseAudioStreamDevice(g_audio);
                if (menu) g32_log("settings: game paused at clock frame %llu\n", (unsigned long long)g32_clock_frame);
            }
        } else if (paused) {
            paused = 0;
            if (g_audio) { SDL_ClearAudioStream(g_audio); SDL_ResumeAudioStreamDevice(g_audio); }
            proto_resume();
            touchq_clear();  /* drop clicks that arrived while paused */
            down = 0;
            winopts_frame_reset();
            g32_log("settings: game resumed at clock frame %llu\n", (unsigned long long)g32_clock_frame);
        }
        if (paused && !menu) { SDL_WaitEventTimeout(NULL, 100); continue; }  /* focus lost / minimised: no render, no frame counting */
        if (menu) {  /* settings menu over the last game frame; render() is not called, so the game (frame counter, clock) stays still */
            if (want_pause) { SDL_WaitEventTimeout(NULL, 100); continue; }
            const uint64_t mt0 = SDL_GetTicksNS();
            settings_ui_update(SDL_GetTicks());
            if (!(settings_ui_take_redraw() && proto_redraw())) gl1_replay_last_frame();  /* a picture / window value changed: the game draws once */
            if (!settings_ui_peek()) {  /* Y held in the new menu: the game alone (filters, picture) */
                gl1_overlay_fill(0, 0, pw, ph, 0, 0, 0, 0.45f);
                settings_ui_draw(pw, ph);
            }
            for (int k = 0; k < nshot; k++) if (frame == shot_f[k]) gl1_gpu_screenshot(shot[k]);
            gl1_gpu_end_frame();
            menu_time(mt0);
            savedpics_menu_frame();  /* the battle art rows' Preview: the last battle drawn again (a hidden frame) */
            winopts_frame_wait();  /* v0.5.0 frame rate (winopts.c) */
            if (++frame == max_frames) g_running = 0;
            g32_hangdog_frame(frame);
            continue;
        }
        if (!textbox_active() && SDL_TextInputActive(win)) SDL_StopTextInput(win);  /* closed by the gamepad keyboard */
        touchq_flush(SDL_GetTicks(), proto_touch);  /* pointer touches (src/host/touchq.c: an up 60 ms after its down at the earliest) */
        proto_script_input(frame, pw, ph);
        script113_frame(frame);
        winopts_safe_insets(pw, ph);  /* as main_sdl.c */
        double fs = proto_now_ms();
        slow_snap_t s0;
        if (slow_ms > 0) slow_snap(&s0);
        cui113_frame();  /* padui_frame: after the logic tick observed its widgets, before the next render */
        double t_cui = proto_now_ms();
        proto_render();
        padui_draw();  /* the focus outline (touch look / no game hand), as 1.2.0's game.c after render() */
        double t_ren = proto_now_ms();
        textbox_draw(pw, ph, (uint32_t)frame);  /* the name entry box (shared host/textbox.c), under the hint bar as on 1.2.0 */
        promptbar_draw(pw, ph);  /* the controller hint bar (1.2.0 module; no-op unless ctrlui_active()) */
        controls_page_draw(pw, ph);  /* Help: the host "Controls" row and its page (shared host/controls_page.c; no-op unless ctrlui_active()) */
        run_result_frame();
        rifts_title_draw(pw, ph);
        if (rifts_on_title() || settings_ui_active() || frame > 600) update_alive();
        upmark_draw(pw, ph);
        runmark_draw(pw, ph);
        mapbtn_draw(pw, ph);
        beastnote_draw(pw, ph);
        { const int who = jobwork_asked(); if (who >= 0 && !settings_ui_active() && !textbox_active()) { menu_open(); settings_ui_jobs(who); } }  /* the Job page's button */
        if (rifts_title_chosen()) { menu_open(); settings_ui_rifts(); }  /* the title menu's row */
        { int have, left; if (rifts_title_resume(&have, &left)) { menu_open(); settings_ui_resume(have, left); } }  /* limited saving: which save */
        double t_ovl = proto_now_ms(), ft = t_ovl - fs;
        int wn = g_warm_ms > 0 ? g32_jit_warm(g_warm_ms) : 0;  /* JIT warm-up slice (FFD113_JITWARM list; cpu.cpp): translate ahead what later scenes run */
        double t_warm = proto_now_ms();
        proto_frame_end();
        double t_fend = proto_now_ms();
        proto_script_after(frame);
        stat_sum += ft;
        if (ft > stat_max) stat_max = ft;
        nstat++;
        for (int k = 0; k < nshot; k++) if (frame == shot_f[k]) gl1_gpu_screenshot(shot[k]);
        gl1_gpu_end_frame();
        if (g_opening.shown) {  /* (Wayland) the first picture is in this window: the first run's goes */
            g_opening.shown();
            g_opening.shown = NULL;
            g32_log("first run: its window is closed, frame %d\n", frame);
        }
        savedpics_after_frame(proto_scene(), proto_battle_state, rt_msg_shown(), proto_redraw);  /* the settings Preview's saved pictures */
        if (slow_ms > 0 && proto_now_ms() - fs > slow_ms) {  /* FFD113_SLOW=ms: per-frame hitch log (the 1.1.3 headless host's, split by phase) */
            slow_snap_t s1;
            slow_snap(&s1);
            g32_log("slow: frame %d %.1f ms = cui %.1f + render %.1f + overlay %.1f + warm %.1f (%d blocks) + frame_end %.1f + gpu %.1f; "
                    "xlat %llu insns, imports %llu, read %llu KB, tex %u (%.1f ms), memclr %llu KB, alloc %llu KB, slowmem %llu\n",
                    frame, proto_now_ms() - fs, t_cui - fs, t_ren - t_cui, t_ovl - t_ren, t_warm - t_ovl, wn, t_fend - t_warm, proto_now_ms() - t_fend,
                    (unsigned long long)(s1.xlat - s0.xlat), (unsigned long long)(s1.svc - s0.svc), (unsigned long long)(s1.rd - s0.rd) >> 10,
                    s1.tex - s0.tex, s1.tex_ms - s0.tex_ms, (unsigned long long)(s1.clr - s0.clr) >> 10, (unsigned long long)(s1.alloc - s0.alloc) >> 10,
                    (unsigned long long)(s1.slowmem - s0.slowmem));
            if (stub_ms) { char tag[32]; snprintf(tag, sizeof tag, "slow frame %d", frame); g32_stub_report(tag, 0); }  /* + FFD113_STUBTIME: the frame's imports by host time */
        }
        if (stub_ms) g32_stub_report(NULL, 2);  /* per-frame import counters (FFD113_STUBTIME only: the reset clears 1.5 MB) */
        if (getenv("FFD_NO_PACE")) (void)0;  /* TEST: as fast as it goes (fixed clock runs) */
        else winopts_frame_wait();  /* v0.5.0 frame rate: the chosen rate (default 60), nothing when the Fifo present paces at it (winopts.c) */
        double now = proto_now_ms();
        if (now - stat_t >= 2000) {
            g32_log("[win] %.1f fps, render avg %.2f ms max %.2f ms (%dx%d)\n", nstat * 1000.0 / (now - stat_t), stat_sum / nstat, stat_max, pw, ph);
            stat_t = now; stat_sum = stat_max = 0; nstat = 0;
        }
        if (++frame == max_frames) g_running = 0;
        if (!g_running) floatcount113_report();  /* TEST */
        g32_hangdog_frame(frame);
        {   /* TEST (owner 12-21, the log file): FFD_TEST_CRASH_FRAME=N crashes at frame N, for the crash report in logs\last-run.txt */
            static int crash_at = -2;
            if (crash_at == -2) { const char *e = test_getenv("FFD_TEST_CRASH_FRAME"); crash_at = e && *e ? atoi(e) : -1; }
            if (frame == crash_at) { const char *k = test_getenv("FFD_TEST_CRASH_KIND"); if (k && !strcmp(k, "fatal-thread")) { SDL_CreateThread(test_fatal_thread, "fatal", NULL); crash_at = -1; } else if (k && !strcmp(k, "fatal")) g32_fatal("test: FATAL at frame %d (FFD_TEST_CRASH_KIND)", frame); }
            if (frame == crash_at) { g32_log("test: crashing at frame %d (FFD_TEST_CRASH_FRAME)\n", frame); { volatile int *volatile z = (volatile int *)(uintptr_t)8; *z = 1; } }
        }
    }
    saves_last(0);  /* the last map's own save is on the drive before the program ends or opens again: here, the program's copy of saves.c knows nothing of it */
    if (settings_ui_active()) settings_ui_close();
    datadir_run_started();  /* an orderly end, also before the title */
    {   /* keep a window size the user dragged to */
        int ow = g_settings.width, oh = g_settings.height;
        winopts_note_size();
        if (ow != g_settings.width || oh != g_settings.height) settings_save();
    }
    datadir_run_wait();
    proto_suspend();  /* the game's sound thread rests while the process ends (Fable F3) */
    if (g_audio) { SDL_DestroyAudioStream(g_audio); g_audio = NULL; }  /* (its callback has returned after this) */
    g32_jit_user_save();
    gl1_gpu_shutdown();
    gpu_surface_shutdown();
    mouse_idle_end();
    update_end();
    SDL_Quit();
    artkeep_forget();  /* after an update on Windows this process sleeps on beside the new version, as its guard: it needs none of this */
    return 0;
}


