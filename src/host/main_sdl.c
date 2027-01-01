/* Window host (M3): SDL3 window, WebGPU (Dawn) rendering, mouse as touch.
 * Usage: ffd <libjniproxy.so> <main.obb> <res/raw dir> [options]
 *   --size WxH      initial window size in pixels (default 1280x720)
 *   --frames N      quit after N frames
 *   --volume V      output gain 0..1 (default 1)
 *   --mute          no audio device (the game's sound queues still drain on the wall clock)
 *   --run-unfocused keep running when the window loses focus (default: pause game and sound, like Android)
 *   --lang L        game language for this run: ja, en, fr, zh-Hans, zh-Hant, ko or a getLanguage code (not saved)
 * Settings (settings.c, docs/NOTES.md "Settings"): settings.ini in the data folder (app mode), else ffd-data/ of the run
 *   folder; FFD_SETTINGS=<file> overrides. F1 / gamepad Back opens the settings menu (settings_ui.c; the game pauses),
 *   F11 / Alt+Enter toggles fullscreen. --size and --volume override the file for one run.
 * Fast-forward: hold Tab or the gamepad's right trigger (speed 2x..4x from the settings; enhance.c).
 * Keys and gamepad (padui.c, docs/NOTES.md "Gamepad UI"): arrows / WASD / d-pad / left stick walk on the field and
 *   move the game's menu cursor (or the focus frame on touch-only screens); Enter / Z / pad A = confirm;
 *   Escape / X / pad B = cancel (on the field: main menu); pad Start = cancel / menu; C / pad X = secondary key;
 *   Q / pad L1, E / pad R1 = previous / next member. Shift+Escape quits; F12 = screenshot (<data folder>/screenshots/).
 *   FFD_VIRTUAL_PAD=1 attaches an SDL virtual gamepad that script keys pad-up/down/left/right, pad-a, pad-b, pad-x,
 *   pad-y, pad-l1, pad-r1, pad-start, pad-stick2-up/down (the right one), stick-up/down/left/right (full tilt), stick-*-slight (0.3) drive (test: real
 *   gamepad event path).
 * Name entry: the game's createEditText opens a text box (textbox.c) fed by SDL text input and its on-screen
 * keyboard (gamepad / arrows through padui); Enter = OK,
 *   Escape = Cancel, a click outside = Cancel (as Android's dialog). FFD_NAME skips it.
 *   --shot/--tap/--drag/--wav  test script (game.h)
 * Env: FFD_GPU=vulkan|gles|gl (backend), FFD_GPU_CPU=1 (software adapter), FFD_NO_VSYNC=1.
 * Audio: the SDL3 device's own thread pulls the mixer (imports_sl.c, locked against the game thread), as Android's
 * mixer runs beside the game: a slow frame no longer starves the device, because the game keeps seconds of music
 * queued. FFD_AUDIO_PUSH=1 = the old way (the game thread tops the stream up to AUDIO_AHEAD_MS after each frame;
 * a frame over that long is a gap). --fixed-clock pulls 800 frames per render() and opens no device. */
#include "gameicon.h"
#include "../runtime/win32.h"  /* Windows: setenv and the other POSIX pieces (nothing elsewhere); before runtime.h */
#include "../runtime/runtime.h"
#include "../runtime/saves.h"  /* saves_idle */
#include "../runtime/placebtn.h"
#include "../runtime/rewards.h"  /* rewards_helper (F1 cheat rows) */
#include "remap.h"  /* buttons / keys (owner 12-12) */
#include "../gfx/gl1.h"
#include "../runtime/audio.h"
#include "../runtime/oggkeep.h"
#include "../runtime/artkeep.h"
#include "titlemusic.h"
#include "reopen.h"
#include "rifts_title.h"
#include "../runtime/jobwork.h"
#include "update.h"
#include "updpages.h"
#include "runresult.h"
#include "runmark.h"
#include "mapbtn.h"
#include "beastnote.h"
#include "savedpics.h"
#include "prelude.h"
#include "menusound.h"
int rt_msg_shown(void);  /* enhance.c */
#include "game.h"
#include "textbox.h"
#include "namepage.h"
#include "promptbar.h"
#include "controls_page.h"
#include "import.h"
#include "firstrun.h"  /* fr_look */
#include "lookpage.h"  /* look_set: the first run's look page */
#include "runfile.h"
#include "pix2010.h"
#include "custom_assets.h"
#include "hostfatal.h"
#include "winlog.h"
#include "pixassets.h"
#include "datadir.h"
#include "../runtime/overlay.h"  /* ov_expect, ov_digest: Dimensional Shuffle */
#include "launcher.h"
#include "mouseidle.h"
#include "gpu_surface.h"
#include "longpress.h"
#include "touchscreen.h"
#include "touchq.h"
#include "settings.h"
#include "settings_ui.h"
#include "packdl.h"  /* dl_args */
#include "winopts.h"
#include "bigcores.h"

#include <SDL3/SDL.h>
#include "hidewin.h"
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

#ifdef __ANDROID__
#include <SDL3/SDL_main.h>  /* main -> SDL_main, called by SDLActivity (libmain.so) */
#include <pthread.h>
#endif
#include <webgpu/webgpu.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "testhooks.h"  /* test_getenv: compiled out of release builds (Fable 6.3) */

/* Mouse -> touch: the shared queue (touchq.c) holds each up until 60 ms after its down (the game's 30 Hz tick) */
#define queue_touch touchq_push

static SDL_Window *g_win;
static int test_deep(volatile int n) { volatile char pad[4096]; pad[n & 4095] = (char)n; return test_deep(n + 1) + pad[(n * 7) & 4095]; }  /* TEST: a stack overflow (FFD_TEST_CRASH_KIND=stack) */
static int SDLCALL test_fatal_thread(void *u) { (void)u; rt_fatal("test: FATAL on a thread (FFD_TEST_CRASH_KIND)"); }

/* ---- keyboard and gamepad -> padui.c (PB_* buttons; directions also walk, keys.c) */
#define button_of_scancode winopts_button_of_scancode  /* winopts.c, shared with the 1.1.3 window host */
#define stick2_of_scancode winopts_stick2_of_scancode  /* winopts.c, shared with the 1.1.3 window host (I J K L = right stick, step 6h) */
#define button_of_pad winopts_button_of_pad  /* winopts.c, shared with the 1.1.3 window host */
static float g_stick_x, g_stick_y;
static void menu_stick_button(int pb, int down, void *user) { (void)user; settings_ui_button(pb, down, SDL_GetTicks()); }
static int g_stick_dir[4];  /* settings menu: the stick as d-pad buttons (PB_UP..PB_RIGHT held) */
static int g_stick_moved;
/* a page of ours has closed: a stick still held there is no new push for the game. Asked before the stick's next movement counts, and once a frame */
static void stick_after_page(void) {
    static int was;
    const int on = settings_ui_active();
    if (was && !on) padui_stick_held(g_stick_x, g_stick_y);
    was = on;
}

/* FFD_VIRTUAL_PAD=1: an SDL virtual gamepad (no pad needs to be plugged in), driven by script keys */
static SDL_Joystick *g_vpad;

static void vpad_attach(void) {
    /* test windows are hidden (no keyboard focus): SDL then drops joystick motion away from the axis's rest value, and the rest value is the
     * first one it saw, for a script stick the full deflection itself, so a stick-X release (back to 0) never arrived and padui kept the
     * direction held, auto-repeating to the end of the run (12-10). Background events on for the virtual pad only. */
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    SDL_VirtualJoystickDesc d;
    SDL_INIT_INTERFACE(&d);
    d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    d.naxes = SDL_GAMEPAD_AXIS_COUNT;
    d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    d.name = "FFD virtual pad";
    unsigned v = 0, pr = 0;  /* TEST FFD_TEST_VPAD=28de:1304: which gamepad it says it is (its touch sensors: remap_pad_touch) */
    if (test_getenv("FFD_TEST_VPAD") && sscanf(test_getenv("FFD_TEST_VPAD"), "%x:%x", &v, &pr) == 2) { d.vendor_id = (Uint16)v; d.product_id = (Uint16)pr; }
    SDL_JoystickID id = SDL_AttachVirtualJoystick(&d);
    if (!id || !(g_vpad = SDL_OpenJoystick(id))) { rt_log("virtual pad: %s\n", SDL_GetError()); return; }
    rt_log("virtual pad attached (joystick %u, gamepad %d)\n", (unsigned)id, SDL_IsGamepad(id));
}

static int vpad_key(const char *name, int down) {
    static const struct { const char *name; int button, axis; float value; } map[] = {
        {"pad-up", SDL_GAMEPAD_BUTTON_DPAD_UP, -1, 0}, {"pad-down", SDL_GAMEPAD_BUTTON_DPAD_DOWN, -1, 0},
        {"pad-left", SDL_GAMEPAD_BUTTON_DPAD_LEFT, -1, 0}, {"pad-right", SDL_GAMEPAD_BUTTON_DPAD_RIGHT, -1, 0},
        {"pad-a", SDL_GAMEPAD_BUTTON_SOUTH, -1, 0}, {"pad-b", SDL_GAMEPAD_BUTTON_EAST, -1, 0},
        {"pad-x", SDL_GAMEPAD_BUTTON_WEST, -1, 0}, {"pad-y", SDL_GAMEPAD_BUTTON_NORTH, -1, 0},
        {"pad-l1", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, -1, 0}, {"pad-r1", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, -1, 0},
        {"pad-start", SDL_GAMEPAD_BUTTON_START, -1, 0}, {"pad-back", SDL_GAMEPAD_BUTTON_BACK, -1, 0},
        {"stick-up", -1, SDL_GAMEPAD_AXIS_LEFTY, -1}, {"stick-down", -1, SDL_GAMEPAD_AXIS_LEFTY, 1},
        {"stick-left", -1, SDL_GAMEPAD_AXIS_LEFTX, -1}, {"stick-right", -1, SDL_GAMEPAD_AXIS_LEFTX, 1},
        {"stick-up-slight", -1, SDL_GAMEPAD_AXIS_LEFTY, -0.3f}, {"stick-down-slight", -1, SDL_GAMEPAD_AXIS_LEFTY, 0.3f},
        {"stick-left-slight", -1, SDL_GAMEPAD_AXIS_LEFTX, -0.3f}, {"stick-right-slight", -1, SDL_GAMEPAD_AXIS_LEFTX, 0.3f},
        {"pad-stick2-up", -1, SDL_GAMEPAD_AXIS_RIGHTY, -1}, {"pad-stick2-down", -1, SDL_GAMEPAD_AXIS_RIGHTY, 1},
    };
    for (size_t i = 0; i < sizeof map / sizeof map[0]; i++) {
        if (strcmp(name, map[i].name)) continue;
        if (down < 0) return 1;
        if (!g_vpad) rt_fatal("script key %s needs FFD_VIRTUAL_PAD=1", name);
        if (map[i].button >= 0) SDL_SetJoystickVirtualButton(g_vpad, map[i].button, down != 0);
        /* 32766, not 32767: SDL_SendJoystickAxis takes an axis whose FIRST value is +-32767 for a trigger resting at full travel and
         * re-bases on the next small value instead of reporting it (see vpad_attach for the other half) */
        else SDL_SetJoystickVirtualAxis(g_vpad, map[i].axis, down ? (Sint16)(map[i].value * 32766) : 0);
        return 1;
    }
    return 0;
}

static void edit_open(const char *def, int max_len) {
    textbox_open(def, max_len);
    namepage_text_input(g_win);
}

#define AUDIO_AHEAD_MS 100
static SDL_AudioStream *g_audio;
static int g_audio_fed, g_audio_underruns; /* push mode: stream found empty after the first feed (a gap was heard) */
static int g_audio_push;                   /* FFD_AUDIO_PUSH=1 */
static uint64_t g_audio_last_ns;           /* push mode: when the stream was last topped up to AUDIO_AHEAD_MS */
static double g_audio_gap_ms;              /* push mode: estimated silence the device played */

static uint64_t g_cb_n, g_cb_last_ns, g_cb_max_ns, g_cb_frames, g_cb_over30;  /* pull mode: how steadily the device thread calls us */

static void SDLCALL audio_cb(void *ud, SDL_AudioStream *s, int additional, int total) {
    (void)ud; (void)total;
    int frames = additional / 4;
    uint64_t now = SDL_GetTicksNS();
    if (g_cb_last_ns) {
        uint64_t d = now - g_cb_last_ns;
        if (d > g_cb_max_ns) g_cb_max_ns = d;
        if (d > 30000000) g_cb_over30++;
    }
    g_cb_last_ns = now;
    g_cb_n++;
    g_cb_frames += frames > 0 ? (uint64_t)frames : 0;
    if (frames > 0) SDL_PutAudioStreamData(s, game_audio_pull(frames), frames * 4);
}

static void open_audio(float volume) {
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) { rt_log("audio: SDL_INIT_AUDIO failed (%s), running silent\n", SDL_GetError()); return; }
    SDL_AudioSpec spec = {SDL_AUDIO_S16, 2, AUDIO_RATE};
    const char *push = getenv("FFD_AUDIO_PUSH");
    g_audio_push = push && *push && strcmp(push, "0");
    g_audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, g_audio_push ? NULL : audio_cb, NULL);
    if (!g_audio) { rt_log("audio: no playback device (%s), running silent\n", SDL_GetError()); return; }
    SDL_SetAudioStreamGain(g_audio, volume);
    SDL_ResumeAudioStreamDevice(g_audio);
    rt_log("audio: SDL driver %s, %d Hz stereo s16, gain %.2f, %s\n", SDL_GetCurrentAudioDriver(), AUDIO_RATE, volume,
           g_audio_push ? "pushed after each frame" : "pulled by the device");
    SDL_AudioSpec dev;
    int dev_frames = 0;
    if (SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(g_audio), &dev, &dev_frames))
        rt_log("audio: device %d Hz, %d frames per period (%.1f ms)\n", dev.freq, dev_frames, dev.freq ? dev_frames * 1000.0 / dev.freq : 0.0);
}

static void feed_audio(void) {
    if (g_fixed_clock) { game_audio_pull(AUDIO_RATE / 60); return; }  /* exactly 800 frames per render(), no device */
    if (!g_audio) { game_audio_by_clock(); return; }
    if (!g_audio_push) return;  /* the device's thread pulls (audio_cb) */
    int queued = SDL_GetAudioStreamQueued(g_audio) / 4;
    uint64_t now = SDL_GetTicksNS();
    if (queued == 0 && g_audio_fed) {
        g_audio_underruns++;
        double gap = (double)(now - g_audio_last_ns) / 1e6 - AUDIO_AHEAD_MS;
        if (gap > 0) { g_audio_gap_ms += gap; rt_log("audio: gap of about %.0f ms (frame %d)\n", gap, g_hook_frame); }
    }
    g_audio_fed = 1;
    g_audio_last_ns = now;
    int want = AUDIO_RATE * AUDIO_AHEAD_MS / 1000 - queued;
    if (want <= 0) return;
    SDL_PutAudioStreamData(g_audio, game_audio_pull(want), want * 4);
}

/* FFD_STALL=frame:ms[,frame:ms...]: a debug knob that sleeps after that frame's render(), a stand-in for a slow frame */
static void stall_test(int f) {
    static int n = -1, at[16], ms[16];
    if (n < 0) {
        n = 0;
        const char *e = test_getenv("FFD_STALL");
        while (e && *e && n < 16 && sscanf(e, "%d:%d", &at[n], &ms[n]) == 2) {
            n++;
            e = strchr(e, ',');
            if (e) e++;
        }
    }
    for (int i = 0; i < n; i++)
        if (at[i] == f) { rt_log("stall: %d ms after frame %d\n", ms[i], f); SDL_DelayNS((uint64_t)ms[i] * 1000000); }
}

static void deliver_touch(int action, float x, float y) {
    if (action != 1 || getenv("FFD_LOG_TOUCH")) rt_log("touch(%d, 0, %.0f, %.0f)\n", action, x, y);
    game_touch(action, 0, x, y);
}
static void flush_touches(void) { touchq_flush(SDL_GetTicks(), deliver_touch); }

/* ---- settings (settings.c, settings_ui.c) */
static int g_running = 1;
static float g_cli_volume = -1;


static void apply_volume(void) {
    g_cli_volume = -1;  /* a menu change replaces --volume */
    if (g_audio) SDL_SetAudioStreamGain(g_audio, g_settings.volume / 100.0f);
    titlemusic_volume(g_settings.volume / 100.0f);
    prelude_volume();
}
static float cur_volume(void) { return g_cli_volume >= 0 ? g_cli_volume : g_settings.volume / 100.0f; }

static void host_quit(void) { g_running = 0; }

static int g_ff_src;  /* the fast-forward inputs held now (FF_KEY / FF_TRIGGER, below) */
/* B ANDROID-SETTINGS step 4 (W 12-20): FFD_MENU_TIME=1 (or 2: also each touch-layout redraw) logs the settings menu's frame time (the draw, the canvas upload, the frame's
 * submit) every 120 menu frames: average and slowest, in ms (SDL_Log: logcat on Android). Plain getenv: M's builds (test hooks on) read it from args.txt */
static void menu_time(uint64_t t0) {
    static int on = -1, n;
    static double sum, mx;
    if (on < 0) on = getenv("FFD_MENU_TIME") && *getenv("FFD_MENU_TIME") >= '1' && *getenv("FFD_MENU_TIME") <= '3';  /* 2: also each touch redraw; 3: the parts */
    if (!on) return;
    double ms = (double)(SDL_GetTicksNS() - t0) / 1e6;
    sum += ms;
    if (ms > mx) mx = ms;
    if (++n == 120) { SDL_Log("menu frame: avg %.2f ms, max %.2f ms (%d frames)", sum / n, mx, n); n = 0; sum = mx = 0; }
}
static void menu_time_parts(const uint64_t *t) {
    static int on = -1, n;
    static double s[5], mx[5];
    if (on < 0) on = getenv("FFD_MENU_TIME") && *getenv("FFD_MENU_TIME") == '3';
    if (!on) return;
    for (int i = 0; i < 5; i++) { double v = (double)(t[i + 1] - t[i]) / 1e6; s[i] += v; if (v > mx[i]) mx[i] = v; }
    if (++n == 120) {
        SDL_Log("menu parts (avg / max ms): audio %.2f / %.2f, update %.2f / %.2f, replay %.2f / %.2f, draw %.2f / %.2f, end frame %.2f / %.2f",
                s[0] / n, mx[0], s[1] / n, mx[1], s[2] / n, mx[2], s[3] / n, mx[3], s[4] / n, mx[4]);
        n = 0; memset(s, 0, sizeof s); memset(mx, 0, sizeof mx);
    }
}
static void settings_toggle(void) {
    if (settings_ui_active()) { settings_ui_menu_button(SDL_GetTicks()); return; }
    if (textbox_active()) return;  /* the name entry box is modal */
    winopts_note_size();
    memset(g_stick_dir, 0, sizeof g_stick_dir);
    g_ff_src = 0;
    rt_ff_hold(0);  /* owner 12-13: F1 ends fast-forward (a toggled one too) */
    settings_ui_open();
}
static int rifts_open(int pb, int down) {  /* the title screen's button (rifts_title.h); 1 = taken */
    if (upmark_button(pb, down)) { settings_toggle(); settings_ui_newver(); return 1; }  /* the update's mark (updpages.h) */
    if (!rifts_title_button(pb, down)) return 0;
    settings_toggle();
    settings_ui_rifts();
    return 1;
}

static Uint32 SDLCALL restore_timer(void *ud, SDL_TimerID id, Uint32 iv) {  /* TEST minimize-MS */
    (void)id; (void)iv;
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_WINDOW_RESTORED;
    e.window.windowID = (SDL_WindowID)(uintptr_t)ud;  /* (a window event without its window is dropped) */
    SDL_PushEvent(&e);
    return 0;
}
/* script keys: f1 (settings menu), f11 (fullscreen), f12 (screenshot), click-X-Y (mouse); while the menu is open the PB names drive it */
static int host_key(const char *name, int down) {
    if (!strcmp(name, "f12")) {  /* a real F12 key event through SDL's queue (tests the screenshot path) */
        if (down > 0) { SDL_Event e = {0}; e.type = SDL_EVENT_KEY_DOWN; e.key.key = SDLK_F12; e.key.down = true; SDL_PushEvent(&e); }
        return 1;
    }
    if (!strcmp(name, "f1") || !strcmp(name, "f11")) {
        if (down > 0) { if (name[1] == '1' && name[2] == 0) settings_toggle(); else winopts_toggle_fullscreen(); }
        return 1;
    }
    if (down >= 0 && settings_ui_active()) {
        static const char *names[PB_COUNT] = {"up", "down", "left", "right", "a", "b", "x", "l", "r", "start", "y"};
        for (int i = 0; i < PB_COUNT; i++)
            if (!strcmp(name, names[i]) || (i == PB_A && !strcmp(name, "confirm"))) {
                settings_ui_button(i, down, SDL_GetTicks());
                return 1;
            }
    }
    int sc;  /* sc-N / pad-N: a key (SDL scancode N) / gamepad button N (100 = left trigger, 101 = right) through SDL's queue (remap tests) */
    int shift = !strncmp(name, "scs-", 4);  /* scs-N: the same with Shift held (the Shift+Esc quit test) */
    if (sscanf(name + shift, "sc-%d", &sc) == 1 || (shift && sscanf(name, "scs-%d", &sc) == 1)) {
        if (down < 0) return 1;
        SDL_Event e = {0};
        e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP; e.key.scancode = (SDL_Scancode)sc; e.key.key = SDL_GetKeyFromScancode((SDL_Scancode)sc, 0, false); e.key.down = down != 0;
        if (shift) e.key.mod = SDL_KMOD_LSHIFT;
        SDL_PushEvent(&e);
        return 1;
    }
    if (!strncmp(name, "text-", 5)) { if (down > 0) namepage_test_type(name + 5); return 1; }
    if (sscanf(name, "vpad-%d", &sc) == 1 && sc >= 0 && sc < SDL_GAMEPAD_BUTTON_COUNT) {  /* TEST vpad-N: button N of the virtual pad is really down (pad-N only sends the event) */
        if (down < 0) return 1;
        if (!g_vpad) rt_fatal("script key %s needs FFD_VIRTUAL_PAD=1", name);
        SDL_SetJoystickVirtualButton(g_vpad, sc, down != 0);
        return 1;
    }
    if (sscanf(name, "pad-%d", &sc) == 1) {
        if (down < 0) return 1;
        if (sc >= 100) { SDL_Event e = {0}; e.type = SDL_EVENT_GAMEPAD_AXIS_MOTION; e.gaxis.axis = sc == 100 ? SDL_GAMEPAD_AXIS_LEFT_TRIGGER : SDL_GAMEPAD_AXIS_RIGHT_TRIGGER; e.gaxis.value = down ? 32767 : 0; SDL_PushEvent(&e); return 1; }
        SDL_Event e = {0};
        e.type = down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP; e.gbutton.button = (Uint8)sc; e.gbutton.down = down != 0;
        SDL_PushEvent(&e);
        return 1;
    }
    int ms;  /* TEST minimize-MS: the window minimised as SDL reports it, restored MS ms later from a timer (the frames stop counting while
              * minimised, so a frame-numbered restore would never come) */
    if (!strcmp(name, "quit")) {  /* TEST quit: the window's close button (SDL_EVENT_QUIT) at this frame: memory checks of the shutdown at any moment */
        if (down > 0) { SDL_Event e; SDL_zero(e); e.type = SDL_EVENT_QUIT; SDL_PushEvent(&e); }
        return 1;
    }
    if (sscanf(name, "minimize-%d", &ms) == 1) {
        if (down > 0) { SDL_Event e; SDL_zero(e); e.type = SDL_EVENT_WINDOW_MINIMIZED; e.window.windowID = SDL_GetWindowID(g_win); SDL_PushEvent(&e); SDL_AddTimer((Uint32)ms, restore_timer, (void *)(uintptr_t)SDL_GetWindowID(g_win)); }
        return 1;
    }
    if (!strcmp(name, "unfocus") || !strcmp(name, "focus")) {  /* TEST: another window is used, ours again (as SDL reports it) */
        if (down > 0) { SDL_Event e; SDL_zero(e); e.type = *name == 'u' ? SDL_EVENT_WINDOW_FOCUS_LOST : SDL_EVENT_WINDOW_FOCUS_GAINED; e.window.windowID = SDL_GetWindowID(g_win); SDL_PushEvent(&e); }
        return 1;
    }
    if (sscanf(name, "axis-%d-%d", &ms, &sc) == 2) {  /* TEST axis-X-Y: the left stick at X, Y percent (-100..100), back to the middle at the end */
        if (down < 0) return 1;
        for (int a = 0; a < 2; a++) {
            SDL_Event e; SDL_zero(e);
            e.type = SDL_EVENT_GAMEPAD_AXIS_MOTION; e.gaxis.axis = a ? SDL_GAMEPAD_AXIS_LEFTY : SDL_GAMEPAD_AXIS_LEFTX; e.gaxis.value = (Sint16)(down ? (a ? sc : ms) * 327 : 0);
            SDL_PushEvent(&e);
        }
        return 1;
    }
    int cx, cy;  /* click-X-Y: a left click at window pixel (X, Y) through SDL's own event queue (tests the mouse path) */
    if (sscanf(name, "size-%dx%d", &cx, &cy) == 2) {  /* size-WxH: a window resize mid-run (Fable 2.4 tests; the 1.1.3 host has the twin) */
        if (down > 0) SDL_SetWindowSize(g_win, cx, cy);
        return 1;
    }
    int dx1, dy1;  /* drag-X0-Y0-X1-Y1 (TEST, W 12-20 touch settings swipe): pressed at the first point, released at the second */
    if (sscanf(name, "drag-%d-%d-%d-%d", &cx, &cy, &dx1, &dy1) == 4) {
        if (down < 0) return 1;
        float d = SDL_GetWindowPixelDensity(g_win);
        int px = down ? cx : dx1, py = down ? cy : dy1;
        SDL_Event e;
        SDL_zero(e);
        e.type = SDL_EVENT_MOUSE_MOTION; e.motion.windowID = SDL_GetWindowID(g_win); e.motion.x = px / d; e.motion.y = py / d;
        SDL_PushEvent(&e);
        SDL_zero(e);
        e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP; e.button.windowID = SDL_GetWindowID(g_win);
        e.button.button = SDL_BUTTON_LEFT; e.button.down = down != 0; e.button.x = px / d; e.button.y = py / d;
        SDL_PushEvent(&e);
        return 1;
    }
    if (sscanf(name, "finger-%d-%d-%d", &dx1, &cx, &cy) == 3) {  /* finger-ID-X-Y (TEST): a finger on a device SDL does not know as a screen (a trackpad), down as long as the key */
        if (down < 0) return 1;
        SDL_Event e;
        SDL_zero(e);
        e.type = down ? SDL_EVENT_FINGER_DOWN : SDL_EVENT_FINGER_UP; e.tfinger.windowID = SDL_GetWindowID(g_win); e.tfinger.touchID = 7777; e.tfinger.fingerID = (SDL_FingerID)dx1;
        int w = 1, h = 1;
        SDL_GetWindowSizeInPixels(g_win, &w, &h);
        e.tfinger.x = (float)cx / (float)w; e.tfinger.y = (float)cy / (float)h;
        SDL_PushEvent(&e);
        return 1;
    }
    if (sscanf(name, "wheel-%d-%d-%d", &cx, &cy, &dx1) == 3) {  /* wheel-X-Y-N: the mouse wheel over that point, N hundredths of a notch, up; N < 0 down */
        if (down <= 0) return 1;
        const float d = SDL_GetWindowPixelDensity(g_win);
        SDL_Event e;
        SDL_zero(e);
        e.type = SDL_EVENT_MOUSE_WHEEL; e.wheel.windowID = SDL_GetWindowID(g_win);
        e.wheel.y = (float)dx1 / 100; e.wheel.mouse_x = (float)cx / d; e.wheel.mouse_y = (float)cy / d;
        SDL_PushEvent(&e);
        return 1;
    }
    if (sscanf(name, "move-%d-%d", &cx, &cy) == 2) {  /* move-X-Y (TEST, mouseidle.h): only a motion event at window pixel (X, Y), no button */
        if (down > 0) { SDL_Event e; SDL_zero(e); e.type = SDL_EVENT_MOUSE_MOTION; e.motion.windowID = SDL_GetWindowID(g_win);
            e.motion.x = cx / SDL_GetWindowPixelDensity(g_win); e.motion.y = cy / SDL_GetWindowPixelDensity(g_win); SDL_PushEvent(&e); }
        return 1;
    }
    if (sscanf(name, "click-%d-%d", &cx, &cy) == 2) {
        if (down < 0) return 1;
        float d = SDL_GetWindowPixelDensity(g_win);
        SDL_Event e;
        SDL_zero(e);
        e.type = SDL_EVENT_MOUSE_MOTION;
        e.motion.windowID = SDL_GetWindowID(g_win);
        e.motion.x = cx / d;
        e.motion.y = cy / d;
        if (down) SDL_PushEvent(&e);
        SDL_zero(e);
        e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        e.button.windowID = SDL_GetWindowID(g_win);
        e.button.button = SDL_BUTTON_LEFT;
        e.button.down = down != 0;
        e.button.x = cx / d;
        e.button.y = cy / d;
        SDL_PushEvent(&e);
        return 1;
    }
    if (down > 0 && !settings_ui_active() && !strcmp(name, "y") && rifts_open(PB_Y, 1)) return 1;
    if (down > 0 && !settings_ui_active() && !strcmp(name, "x") && rifts_open(PB_X, 1)) return 1;
    return vpad_key(name, down);
}

/* fast-forward hold: Tab, the gamepad's right trigger, script key "ff" (game.c); speed from settings (2x..4x) */
enum { FF_KEY = 1, FF_TRIGGER = 2 };
static void ff_input(int src, int on) {
    int was = g_ff_src != 0;
    g_ff_src = on ? g_ff_src | src : g_ff_src & ~src;
    if ((g_ff_src != 0) != was) rt_ff_press(g_ff_src != 0);  /* hold mode: as before; toggle mode: a press flips it (ff.c) */
}

/* one gamepad button (SDL_GAMEPAD_BUTTON_* or a trigger, remap.h RM_PAD_*) through the remap (owner 12-12): game buttons, the menu,
 * fast-forward and run; while the remap page waits, the press is its answer */
static const char *rm_sc_name(int sc) { return SDL_GetScancodeName((SDL_Scancode)sc); }
static int rm_sc_from(const char *n) { SDL_Scancode s = SDL_GetScancodeFromName(n); return s == SDL_SCANCODE_UNKNOWN ? 0 : (int)s; }
static int g_touch_src;  /* Fable N14: the event came from the Android on-screen pad: its drawn buttons use the default table */
static void pad_input(int b, int pressed) {
    if (pressed && !g_touch_src && settings_ui_capture_pad(b)) return;
    int a = g_touch_src ? remap_default_action_of_pad(b) : remap_action_of_pad(b);
    if (a == RM_MENU && pressed && g_touch_src) padui_pointer();  /* M's recheck 2: the handle is a touch (as a tap on the game), so F1 opens in the touch layout (item 5 b) */
    if (a == RM_MENU) { if (pressed) { if (g_touch_src && settings_ui_active()) settings_ui_back(SDL_GetTicks()); else { if (!g_touch_src && !settings_ui_active()) settings_ui_from_pad(); settings_toggle(); } } return; }  /* the overlay's handle: one level (owner 12-20) */
    if (pressed && settings_ui_active() && remap_place_of_pad(b, 0, g_touch_src) == RM_MAP && settings_ui_map_close()) return;  /* the button that opened the map page closes it */
    if ((!pressed || !settings_ui_active()) && placebtn_pad(b, pressed, g_touch_src)) return;  /* walking, battle: a job of its own there (runtime/placebtn.h) */
    if (a == RM_FF) { if (!settings_ui_active() || !pressed) ff_input(FF_TRIGGER, pressed); return; }
    if (a == RM_RUN) { run_hold(RUN_TRIGGER, pressed); return; }
    if (a < 0) return;
    if (settings_ui_active()) settings_ui_button(a, pressed, SDL_GetTicks());
    else if (!rifts_open(a, pressed)) padui_button(KEYS_GAMEPAD, a, pressed);  /* name entry box too (padui_modal) */
}

/* pause / resume as one step (focus loss, minimise, Android background): guest sound, keys, SDL audio */
static void choose_version(int v) { datadir_set_last((ffd_ver_t)v); }  /* F1 Game version row: next start (D1) */
static void import_files(void) { import_more(FFD_V120); gameicon_apply(g_win, FFD_V120); }  /* a first icon from this import (owner 12-15) */
static int remove_version(int v) { return v != FFD_V120 ? datadir_remove_game((ffd_ver_t)v) : -1; }  /* F1 Remove: never the playing version */
static int g_paused, g_rendered;  /* g_rendered: the game drew a frame; before that its sound object does not exist yet and
                                  * game_suspend() crashed (seen once: focus lost while the import window closed, 12-10) */
static void pause_game(void) {
    if (g_paused || !g_rendered) return;
    g_paused = 1;
    g_ff_src = 0;
    rt_ff_hold(0);
    run_hold(RUN_KEY | RUN_TRIGGER | RUN_SCRIPT, 0);
    game_suspend();
    padui_release_all();
    if (g_audio) SDL_PauseAudioStreamDevice(g_audio);
    titlemusic_pause(1);
}
static void lifecycle_background(void) { settings_ui_flush(); pause_game(); saves_last(3000); oggkeep_forget(); }  /* Android: the app goes to the background; the system may end it there */
static void resume_game(void) {
    if (!g_paused) return;
    g_paused = 0;
    if (g_audio) { SDL_ClearAudioStream(g_audio); g_audio_fed = 0; SDL_ResumeAudioStreamDevice(g_audio); }
    titlemusic_pause(0);
    game_resume();
    touchq_clear();  /* drop clicks that arrived while paused */
}

#define g_background gpu_surface_background()  /* Android lifecycle (gpu_surface.c) */

/* 12-13 (v0.1.2 RP5 check): the first-run import's dialogs drain the event queue (import.c's picker / progress loops), so the
 * SDL_EVENT_GAMEPAD_ADDED of a pad present at start was lost and the pad stayed unopened (no stick / hat) until the next start. Once the
 * main loop starts, every connected gamepad not open yet is opened (ADDED skips one already open). */
static void pads_open_all(void) {
    int n = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&n);
    for (int i = 0; ids && i < n; i++) {
        if (SDL_GetGamepadFromID(ids[i]) || !winopts_pad_allowed(ids[i])) continue;
        SDL_Gamepad *gp = SDL_OpenGamepad(ids[i]);
        rt_log("gamepad: %s %s (present at start)\n", gp ? "opened" : "cannot open", gp ? SDL_GetGamepadName(gp) : SDL_GetError());
    }
    SDL_free(ids);
}

#ifdef __ANDROID__
#if FFD_TEST_HOOKS  /* not in a release (12-29): it would replace the whole command line and set any environment variable. check-release-apk.sh looks for the name */
/* Android has no command line: <files dir>/args.txt (one argument per line; `ENV NAME=VALUE` lines set an environment
 * variable; `${FILES}` = the app's files dir) is read if it exists. Used by the reference diff runs (tools/refdiff). */
static char **load_args_file(int *argc) {
    const char *files = SDL_GetAndroidInternalStoragePath();
    if (!files) return NULL;
    char path[1200];
    snprintf(path, sizeof path, "%s/args.txt", files);
    FILE *f = fopen(path, "r");
    if (!f) return NULL;
    int cap = 1024, n = 0;
    char **av = calloc((size_t)cap, sizeof *av);
    av[n++] = "ffd";
    char line[1500];
    while (fgets(line, sizeof line, f)) {
        if (n + 2 >= cap) { cap *= 2; av = realloc(av, (size_t)cap * sizeof *av); }
        line[strcspn(line, "\r\n")] = 0;
        if (!line[0]) continue;
        char out[2000];
        size_t o = 0;
        for (const char *p = line; *p && o < sizeof out - 1;) {
            if (!strncmp(p, "${FILES}", 8)) { o += (size_t)snprintf(out + o, sizeof out - o, "%s", files); p += 8; }
            else out[o++] = *p++;
        }
        out[o < sizeof out ? o : sizeof out - 1] = 0;
        if (!strncmp(out, "ENV ", 4)) {
            char *eq = strchr(out + 4, '=');
            if (eq) { *eq = 0; setenv(out + 4, eq + 1, 1); rt_log("args.txt: env %s=%s\n", out + 4, eq + 1); }
            continue;
        }
        av[n++] = strdup(out);
    }
    fclose(f);
    *argc = n;
    return av;
}
#endif
/* Debug-only 1.1.3 JIT spike (ORCH 12-10; docs/LAUNCHER.md section 6), reached only with `ENV FFD_V113_SPIKE=1` in args.txt: is executable
 * memory for dynarmic available in the app's own SELinux domain? Probes an anonymous RWX mapping, then dlopens libffd113spike.so (the 1.1.3
 * headless host built as a shared library, packaged in the cov APK only when build/v113-spike-libs exists) and runs it in this process on
 * the 1.1.3 files in <files>/v113 (pushed by the test, removed after). Log: <files>/v113spike.txt; done.txt at the end.
 * Compiled only into the cov test app (FFD_COVERAGE): release APKs carry none of it. */
#ifdef FFD_COVERAGE
#include <dlfcn.h>
#include <errno.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
static int v113_spike(void) {
    const char *files = SDL_GetAndroidInternalStoragePath();
    char p[1200], lib[1200], obb[1200], raw[1200], data[1200], fonts[1200];
    snprintf(p, sizeof p, "%s/v113spike.txt", files);
    if (!freopen(p, "w", stdout)) return 1;
    dup2(fileno(stdout), 2);
    setvbuf(stdout, NULL, _IOLBF, 0);
    void *m = mmap(NULL, 1 << 20, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    printf("spike: anonymous RWX mmap: %s\n", m == MAP_FAILED ? strerror(errno) : "ok");
    if (m != MAP_FAILED) {
        static const uint32_t ret_insns[] = {0x52800540u /* mov w0, #42 */, 0xd65f03c0u /* ret */};
        memcpy(m, ret_insns, sizeof ret_insns);
        __builtin___clear_cache((char *)m, (char *)m + sizeof ret_insns);
        printf("spike: code written to RWX memory returns %d\n", ((int (*)(void))m)());
        munmap(m, 1 << 20);
    }
    void *h = dlopen("libffd113spike.so", RTLD_NOW | RTLD_LOCAL);
    printf("spike: dlopen libffd113spike.so: %s\n", h ? "ok" : dlerror());
    int rc = 1;
    if (h) {
        int (*fn)(int, char **) = (int (*)(int, char **))dlsym(h, "ffd113_main");
        snprintf(lib, sizeof lib, "%s/v113/libjniproxy.so", files);
        snprintf(obb, sizeof obb, "%s/v113/main.113.com.square_enix.android_googleplay.ffl_gp.obb", files);
        snprintf(raw, sizeof raw, "%s/v113/raw", files);
        snprintf(data, sizeof data, "%s/v113/data", files);
        snprintf(fonts, sizeof fonts, "%s/v113/fonts", files);
        mkdir(data, 0755);
        setenv("FFD113_DATA", data, 1);
        setenv("FFD_FONTS", fonts, 1);
        setenv("FFD113_FIXED_CLOCK", "1", 1);
        setenv("FFD113_SLOW", "20", 0);
        char frames[16];
        snprintf(frames, sizeof frames, "%s", getenv("FFD_V113_FRAMES") ? getenv("FFD_V113_FRAMES") : "600");
        char *av[] = {"ffd113", lib, obb, raw, frames, "--stats", "100", NULL};
        printf("spike: ffd113_main %s\n", fn ? "found" : "missing");
        fflush(stdout);
        if (fn) rc = fn(7, av);
        printf("spike: ffd113_main returned %d\n", rc);
    }
    fflush(stdout);
    snprintf(p, sizeof p, "%s/done.txt", files);
    FILE *d = fopen(p, "w");
    if (d) { fprintf(d, "spike %d\n", rc); fclose(d); }
    _exit(rc);
}
#endif /* FFD_COVERAGE */
static int ffd_run(int argc, char **argv) {  /* see main() at the end */
#if FFD_TEST_HOOKS
    char **from_file = load_args_file(&argc);
    if (from_file) argv = from_file;
#endif
    dl_args(argc, argv);  /* the only call on Android (app_main() is for the others) */
    winlog_start();  /* the log file (poslog.c); after args.txt: its ENV FFD_NO_LOGFILE counts */
#ifdef FFD_COVERAGE
    if (test_getenv("FFD_V113_SPIKE")) return v113_spike();  /* debug-only spike (docs/LAUNCHER.md section 6): off unless args.txt sets it */
#endif
#else
static int app_main(int argc, char **argv);
/* ---- the first run's own "How should your game look?" (import.h import_look_page; firstrun.c fr_look) ---- */
static void first_art_switches(int added) {  /* what a first pixel art import switches on (added: import_pixel_added) */
    g_settings.pixel_mode = 1;
    if (added & 2) g_settings.custom_assets = 1;  /* owner 12-19: the one import's art part */
    if (added & 4) g_settings.font_custom = 1;    /* ... and its font */
    if (added >> 4 && !g_settings.menu_style) g_settings.menu_style = added >> 4;  /* ... and its i-mode menus (owner 12-23) */
    unsigned moved, fresh = import_own_kinds(&moved);
    settings_own_import(&g_settings, fresh, moved);
    custom_own_shown();
}
/* the imports without a window: the switch to the own pictures as the menu's import makes it, in the data folder's settings */
static void own_switch(const custom_report_t *r) {
    if (!r->own_new && !r->own_moved) return;
    remap_set_key_names(rm_sc_name, rm_sc_from);
    custom_env();
    settings_load(datadir_settings_path());
    if (settings_own_import(&g_settings, r->own_new, r->own_moved)) settings_save();
    custom_own_shown();
}
#ifndef __ANDROID__
/* 0.9.3.1: the setup window's full screen and size are the game's too, from now on. After the pages wrote what they had to */
static void setup_window_kept(void) {
    int full, ww, wh;
    if (!fr_window_state(&full, &ww, &wh)) return;  /* no pages were shown */
    remap_set_key_names(rm_sc_name, rm_sc_from);
    settings_load(datadir_settings_path());
    const int mode = g_settings.window_mode, ow = g_settings.width, oh = g_settings.height;
    if (full == 0) g_settings.window_mode = WM_WINDOWED;
    else if (full == 1 && mode == WM_WINDOWED) g_settings.window_mode = WM_BORDERLESS;
    if (ww >= 320 && wh >= 180) { g_settings.width = ww; g_settings.height = wh; }
    if (mode != g_settings.window_mode || ow != g_settings.width || oh != g_settings.height) settings_save();
}
#endif
static int g_first_look;  /* that page wrote the settings: the look the player chose, or their own mix */
static int first_look(int added) {
#ifndef __ANDROID__
    static int loaded;
    static settings_t was;
    if (!loaded) {  /* once: Back and forward again keeps what was chosen so far */
        loaded = 1;
        remap_set_key_names(rm_sc_name, rm_sc_from);
        settings_load(datadir_settings_path());
        first_art_switches(added);
        was = g_settings;
    }
    const int r = fr_look();
    if (r == 0) { settings_save(); g_first_look = 1; }  /* nothing is written before "Start game" */
    if (r == -1) g_settings = was;  /* the app was closed on the page: the choice is dropped (a first start has no file yet that a load could bring back) */
    return r;
#else
    (void)added;
    return 0;
#endif
}

int main(int argc, char **argv) {
    datadir_env_clean();
    int rc = update_boot(argc, argv);  /* an update that is under way (update.h): before anything else of ours */
    if (rc >= 0) return rc;
    rc = reopen_begin(argc, argv);  /* "Open the rift" (reopen.h); Windows: this start may be the keeper */
    return rc >= 0 ? rc : reopen_now(update_main_end(app_main(argc, argv)));
}
static int app_main(int argc, char **argv) {
    dl_args(argc, argv);
    winlog_start();  /* owner 12-21 (#21): Windows: every line of this run also goes to <data folder>\logs\last-run.txt (winlog.c) */
#ifdef __ANDROID__
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");  /* v0.1.2 (#4): Back is a key for us (remap: the settings), not "leave the app";
                                                           * first, so the 1.1.3 host (launcher_app below, same SDL) has it too */
#endif
    {   /* all-in-one launcher (launcher.c): `--v113 ...` / `--v113-headless ...` / started as ffd113-win or ffd113-proto = the 1.1.3 engine */
        int rc = launcher_cli(argc, argv);
        if (rc >= 0) return rc;
    }
#endif
#ifndef __ANDROID__
    /* RecompLauncher's prepare step (docs/orch/RECOMPLAUNCHER-PLAN.md): `ffd --rl-import --game=GAME_DIR [--v113=V113_DIR]` (or the two
     * folders as plain arguments) imports the player's files into the data folder (FFD_DATA_DIR = the launcher's {data}) with no window and
     * exits; any other start is unchanged */
    if (argc >= 2 && !strcmp(argv[1], "--rl-import")) {
        const char *rl_dir[2] = {NULL, NULL};
        for (int i = 2, n = 0; i < argc; i++) {
            if (!strncmp(argv[i], "--game=", 7)) rl_dir[0] = argv[i] + 7;
            else if (!strncmp(argv[i], "--v113=", 7)) rl_dir[1] = argv[i] + 7;
            else if (n < 2) rl_dir[n++] = argv[i];
        }
        return import_rl(rl_dir[0], rl_dir[1]);
    }
#if FFD_TEST_HOOKS
    if (argc >= 3 && !strcmp(argv[1], "--import-judge")) return import_judge(argc - 2, argv + 2);  /* tests only (tools/smoke/import-repack.sh) */
    if (argc >= 3 && !strcmp(argv[1], "--folly-run")) {  /* tests only (tools/smoke/folly-runs.sh): list | new CODE | active ID or - | delete ID | world CODE | .. */
        if (datadir_open() != 0) return 1;
        const char *a = argc > 3 ? argv[3] : "";
        char id[128] = "";
        int r = 0;
        if (!strcmp(argv[2], "new")) { r = datadir_run_create(a, id, sizeof id); printf("new %d %s\n", r, id); }
        else if (!strcmp(argv[2], "active")) { r = datadir_run_set_active(strcmp(a, "-") ? a : NULL); printf("active %d\n", r); }
        else if (!strcmp(argv[2], "delete")) { r = datadir_run_delete(a); printf("delete %d\n", r); }
        else if (!strcmp(argv[2], "world")) {  /* world CODE: the shuffle's digest, as the first start of such a run notes it */
            fj_settings_t s;
            ffd_paths_t p;
            const char *why = "not a code";
            datadir_paths(FFD_V120, &p);
            r = fj_decode(a, &s) ? -1 : ov_start(p.obb, &s, 0, &why);
            printf("world %d %016llx%s%s\n", r, (unsigned long long)ov_digest(), r ? " " : "", r ? why : "");
        }
        else if (!strcmp(argv[2], "two")) {  /* two FILE: FILE = what another window on the run being played has written to its run.txt meanwhile. Then, here: a save used in chapter 1 and a battle won */
            const datadir_run_t *run = datadir_run_info();
            char p[1400], t[2048];
            FILE *f = run ? fopen(a, "rb") : NULL;
            const size_t n = f ? fread(t, 1, sizeof t, f) : 0;
            if (f) fclose(f);
            snprintf(p, sizeof p, "%s/runs/%s/run.txt", datadir_root(), run ? run->id : "");
            f = n ? fopen(p, "wb") : NULL;
            r = f && fwrite(t, 1, n, f) == n ? 0 : -1;
            if (f) fclose(f);
            if (!r) {
                sl_state_t st = run->used;
                st.saves[1]++;
                r = datadir_run_used(&st);
                datadir_run_battle(BATTLE_WON, 0, 0);
                datadir_run_wait();
            }
            printf("two %d\n", r);
        }
        else if (!strcmp(argv[2], "restore")) { datadir_backup_t b[1]; r = datadir_backup_list(b, 1) == 1 ? datadir_backup_restore(*a ? a : b[0].name) : -1; printf("restore %d\n", r); }
        else if (!strcmp(argv[2], "stage")) { char m[200]; unsigned char *z = calloc(1, 260000); r = z ? datadir_save_stage(z, 260000, m, sizeof m) : -1; free(z); printf("stage %d %s\n", r, m); }
        else if ((!strcmp(argv[2], "export") || !strcmp(argv[2], "import") || !strcmp(argv[2], "import2")) && argc > 4) {  /* export ID FILE | import - FILE (import2: a second one too) */
            static unsigned char b[RUNFILE_MAX];
            char m[300] = "";
            size_t k = sizeof b;
            int saved = 0;
            setenv("FFD_SAVE_PICK", argv[4], 1);
            if (argv[2][0] == 'e') { r = datadir_run_pack(a, b, &k, &saved, m, sizeof m); if (!r) r = run_file_io(1, "x.ffdrun", b, &k, m, sizeof m); }
            else { r = run_file_io(0, NULL, b, &k, m, sizeof m); if (!r) r = datadir_run_unpack(b, k, argv[2][6] != 0, m, sizeof m); }
            printf("%.6s %d %s\n", argv[2], r, m);
        }
        static datadir_run_t l[64];
        int n = datadir_run_list(l, 64);
        datadir_run_pending(id, sizeof id);
        printf("playing '%s' next '%s' save %s\n", datadir_run(), id, datadir_save_path());
        for (int i = 0; i < n; i++) printf("run %s state %d code %s created %s\n", l[i].id, l[i].state, l[i].code, l[i].created);
        return r ? 3 : 0;
    }
#endif
    /* Pixel mode (docs/PIXEL-MODE-ENGINE.md): `ffd --pixel-import FOLDER` converts the player's FF Legends (2010) downloads into the data
     * folder's pixel2010/ (pix2010.c) with no window and exits; the game files must be imported first (either version's) */
    if (argc >= 3 && !strcmp(argv[1], "--pixel-btlbg")) {  /* tests only: the i-mode battle backgrounds alone into a folder (pix2010.c) */
        int n = pix2010_btlbg(argv[2]);
        printf("btlbg: %d\n", n);
        return n > 0 ? 0 : 1;
    }
    if (argc >= 2 && !strcmp(argv[1], "--custom-groups")) {  /* tests: custom/groups.txt again (custom_assets.c custom_groups), no window */
        if (datadir_open() != 0) return 1;
        custom_groups(1);
        return 0;
    }
    if (argc >= 3 && !strcmp(argv[1], "--custom-import")) {  /* `ffd --custom-import FOLDER|ZIP`: the F1 "Import custom assets" with no window */
        custom_report_t r;
        int rc = custom_import(argv[2], &r);
        if (rc) { printf("custom: %s\n", r.error); return 1; }
        own_switch(&r);
        printf("pictures %d:", r.total);
        for (int k = 0; k < CUSTOM_KINDS; k++) printf(" %s %d", custom_kind_name(k), r.n[k]);
        printf("\nfont %s (%d characters), fonts found %d\nkept %d: %s\nheld %d: %s\nunknown %d: %s\nsize %d: %s\ndamaged %d: %s\nmissing %d: %s\n", r.font, r.font_chars,
               r.nfonts, r.nkept, r.kept, r.nheld, r.held, r.nunknown, r.unknown, r.nsize, r.size, r.ndamaged, r.damaged, r.nmissing, r.missing);
        return 0;
    }
    if (argc >= 3 && !strcmp(argv[1], "--pixel-assets-import")) {  /* owner 12-19: the one F1 "Import pixel assets" with no window (pixassets.h) */
        static pa_report_t r;
        int rc = pa_import(argv[2], &r);
        if (r.custom_rc == 0) own_switch(&r.cu);
        bp_page_t pg;
        pa_page(&pg, rc ? PAP_FAILED : PAP_DONE, "Done", &r, 0);
        printf("pixel assets: rc %d, i-mode %s (rc %d), art %s (rc %d)\n%s\n", rc, r.imode ? "found" : "none", r.imode_rc, r.custom ? "found" : "none", r.custom_rc, pg.title);
        for (int i = 0; i < pg.n; i++) {  /* (bp_words has one buffer) */
            printf("  %s%s", bp_words(pg.line[i].left), pg.line[i].kind == BP_FACT ? ": " : "");
            printf("%s\n", pg.line[i].right ? bp_words(pg.line[i].right) : "");
        }
        if (pg.foot) printf("  %s\n", pg.foot);
        return rc ? 1 : 0;
    }
    if (argc >= 3 && !strcmp(argv[1], "--pixel-import")) {
        static char msg[8192];
        if (argc >= 4) pix2010_set_pack(argv[3]);  /* `--pixel-import FOLDER [PACK_ASSETS [STANDINS]]`: a Jorsal1-format pack fills the gaps */
        if (argc >= 5) pix2010_set_standins(argv[4]);  /* our own stand-ins ("ffd-standin") after it */
        int rc = pix2010_import(argv[2], msg, sizeof msg);
        fputs(msg, stdout);
        return rc;
    }
#endif
    game_key_host = host_key;
    const char *pos[3] = {0};
    int npos = 0, w = 0, h = 0, frames = -1, mute = 0, run_unfocused = 0, cli_lang = -1;
    const char *done_file = NULL, *unknown_opt = NULL;
    if (getenv("FFD_FIXED_CLOCK")) { g_fixed_clock = 1; mute = 1; }
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-' && argv[i][1] == '-') {
            const char *val = i + 1 < argc ? argv[i + 1] : NULL;
            if (!strcmp(argv[i], "--size") && val) { sscanf(val, "%dx%d", &w, &h); i++; continue; }
            if (!strcmp(argv[i], "--frames") && val) { frames = atoi(val); i++; continue; }
            if (!strcmp(argv[i], "--volume") && val) { g_cli_volume = (float)atof(val); i++; continue; }
            if (!strcmp(argv[i], "--lang") && val) {
                for (int k = 0; k < LANG_COUNT; k++)
                    if (!SDL_strcasecmp(val, k_lang_tags[k])) cli_lang = k_lang_codes[k];
                if (cli_lang < 0 && val[0] >= '0' && val[0] <= '9') cli_lang = atoi(val);
                if (cli_lang < 0) { fprintf(stderr, "--lang: ja, en, fr, zh-Hans, zh-Hant, ko or a number\n"); return 2; }
                i++;
                continue;
            }
            if (!strcmp(argv[i], "--mute")) { mute = 1; continue; }
            if (!strcmp(argv[i], "--run-unfocused")) { run_unfocused = 1; continue; }
            if (!strcmp(argv[i], "--fixed-clock")) { g_fixed_clock = 1; mute = 1; continue; }
            if (!strcmp(argv[i], "--done-file") && val) { done_file = val; i++; continue; }
            if (game_script_option(argv[i], val)) { i++; continue; }
#ifdef FFD_WITH_V113
            /* maybe a 1.1.3 host option (launcher_app passes every option on): decided after the loop; its value is skipped here */
            if (!unknown_opt) unknown_opt = argv[i];
            if (val && strncmp(val, "--", 2)) i++;
            continue;
#endif
            fprintf(stderr, "unknown option %s\n", argv[i]);
            return 2;
        }
        if (npos < 3) pos[npos++] = argv[i];
    }
    if (npos != 0 && npos < 3) {
        fprintf(stderr, "usage: %s <libjniproxy.so> <main.obb> <res/raw dir> [--size WxH] [--frames N] [--volume V] [--mute] [--run-unfocused] "
                        "[--shot N:file.png] [--tap N:x:y] [--drag N:x0:y0:x1:y1:len[:hold]] [--wav out.wav]\n", argv[0]);
        return 2;
    }
    if (npos == 0) {  /* app mode: the version to play (D1, launcher.c); 1.1.3 runs its own host here and returns */
        int rc = -1;
#if FFD_TEST_HOOKS
        if (!test_getenv("FFD_TEST_FR_LOOK"))  /* TEST: the first run's look page alone (import.c): also in a folder where 1.1.3 would play at once */
#endif
        rc = launcher_app(argc, argv);
        if (rc >= 0) return rc;
    }
    if (unknown_opt) { fprintf(stderr, "unknown option %s\n", unknown_opt); return 2; }
    g_trace_imports = getenv("FFD_TRACE_IMPORTS") != NULL;

#ifdef _WIN32
    SDL_SetHint(SDL_HINT_WINDOWS_INTRESOURCE_ICON, "1");  /* window/taskbar icon = ffd.exe's icon resource 1 (tools/win/ffd.rc.in) */
    SDL_SetHint(SDL_HINT_WINDOWS_INTRESOURCE_ICON_SMALL, "1");
#endif
    host_errors_init();  /* the boxes for the player: save errors, FATALs, a failed start */
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) return host_start_failed(HOST_NO_DISPLAY, SDL_GetError());
    hidewin_started();
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) rt_log("gamepad: SDL_INIT_GAMEPAD failed (%s)\n", SDL_GetError());
    else if (getenv("FFD_VIRTUAL_PAD")) vpad_attach();
    winopts_set_scripted(frames > 0 || getenv("FFD_VIRTUAL_PAD") || getenv("FFD_HIDDEN_WINDOW"));  /* test runs ignore real pads */
    char app_paths[3][1200];  /* app mode (no positional arguments): per-user data folder, first-run import (import.c) */
    if (npos == 0) {
        titlemusic_allow(mute, g_cli_volume);  /* the title theme under the first-run screens, from the files just imported */
#ifndef __ANDROID__  /* (the first run's look page is the desktop's) */
        import_look_page(first_look);
#endif
        int ir = import_prepare(app_paths[0], app_paths[1], app_paths[2], sizeof app_paths[0]);
#ifndef __ANDROID__
        if (import_pixel_added()) {  /* the first run also added the 2010 pixel art: Pixel mode on, for both versions */
            if (!g_first_look) {  /* (its own look page did not write them: the app was closed there, or the page could not come) */
                remap_set_key_names(rm_sc_name, rm_sc_from);
                settings_load(datadir_settings_path());
                first_art_switches(import_pixel_added());
                settings_save();
                setenv("FFD_FIRST_ART", "1", 1);  /* "How should your game look?" over the title, of either version (settings_look.inc) */
            }
            custom_env();  /* the folders the import just made (FFD_CUSTOM_DIR / FFD_FONT_FILE) */
        }
        if (ir == 0 || ir == 3) setup_window_kept();
#ifdef __APPLE__
        if (ir == 3) fr_full_end();  /* 1.1.3 asks for full screen at once (1.2.0 loads first) */
        fr_close();
#endif
#endif
        if (ir == 3) {  /* 1.1.3 imported and chosen: its own host from a clean SDL state (launcher.c) */
            titlemusic_stop(600);  /* that engine has its own sound */
#ifndef __ANDROID__
            void *const fw = fr_take();  /* (one SDL for both engines, on every system) */
            if (fw || fr_window()) {  /* the setup window goes on as that game's, or (Wayland) stays until its first picture */
                SDL_QuitSubSystem(SDL_INIT_GAMEPAD | SDL_INIT_AUDIO);
                launcher_opening(fw, fw ? NULL : fr_close);
            } else
#endif
            SDL_Quit();
            setenv("FFD_GAME_VERSION", "1.1.3", 1);
            int rc = launcher_app(argc, argv);
            if (rc >= 0) return rc;
#ifndef __ANDROID__
            fr_close();
#endif
            SDL_Quit();
            datadir_set_last(FFD_V120);  /* its engine cannot be loaded and the player chose 1.2.0: a new start plays it (SDL has ended here) */
            if (!reopen_possible()) return 1;
            reopen_request();
            return 0;
        }
        if (ir != 0) return 1;
        datadir_set_last(FFD_V120);  /* D1: the last played version starts next time */
        for (int i = 0; i < 3; i++) pos[i] = app_paths[i];
    }
    {   /* settings.ini: app mode = the data folder's root (datadir.c, shared by both game versions), else ./ffd-data */
        char sp[1300];
        const char *env = getenv("FFD_SETTINGS");
        if (env && *env) snprintf(sp, sizeof sp, "%s", env);
        else if (npos == 0) snprintf(sp, sizeof sp, "%s", datadir_settings_path());
        else snprintf(sp, sizeof sp, "%s/settings.ini", game_data_dir());
        remap_set_key_names(rm_sc_name, rm_sc_from);  /* SDL key names for the remap lines (remap.c) */
        if (npos == 0) pix2010_recover();
        if (npos == 0) pix2010_topup();  /* the i-mode battle backgrounds for a pack imported before them (owner 12-18) */
        if (npos == 0 && pix2010_ready()) setenv("FFD_PIXEL_DIR", pix2010_dir(), 0);  /* W41 Pixel mode: the imported pack (pixpack.c) */
        if (npos == 0) custom_env();  /* owner 12-18: the custom art / font folders (custom_assets.h) */
        settings_load(sp);
        if (g_settings_migrated) settings_save();  /* settings_version 2 written once (settings.c) */
    }
    if (w > 0 && h > 0) { g_settings.width = w; g_settings.height = h; }  /* --size: this run */
    else { w = g_settings.width; h = g_settings.height; }
    float volume = g_cli_volume >= 0 ? g_cli_volume : g_settings.volume / 100.0f;
    int boot_lang = cli_lang >= 0 ? cli_lang : settings_language();
    jni_set_language(settings_engine_language(boot_lang));  /* before game_load: FFD_LANG still wins there */
    langpack_set(boot_lang == LANG_ES);  /* Spanish: English in the engine, the pack's text (langpack.c) */
    if (getenv("FFD_LANG")) boot_lang = atoi(getenv("FFD_LANG"));
    settings_apply_enhancements();  /* image options, widescreen, fast-forward speed */
    settings_host_t sh = {winopts_apply_window, winopts_apply_vsync, apply_volume, host_quit, winopts_sizes, 0};
    if (npos == 0) {  /* app mode: the launcher rows of the F1 menu (Game version needs both versions; Import game files) */
        sh.running_version = FFD_V120;
        sh.choose_version = choose_version;
        sh.version_count = datadir_count_ready;
        sh.remove_version = remove_version;
        sh.save_import = import_save_file;  /* v0.1.2 (#4) */
        sh.save_export = export_save_file;
        sh.run_file = run_file_io;
#ifdef FFD_WITH_V113
        sh.import_files = import_files;
#endif
    }
    sh.display_rates = winopts_display_rates;  /* v0.5.0 Frame rate row */
    sh.display_hz = winopts_display_hz;
    sh.rate_every = winopts_rate_every;
    sh.held_hz = winopts_held_hz;
    sh.pixel_density = winopts_pixel_density;
    sh.folly_state = rt_fourjob_state;  /* the Run page of Dimensional Job Fiesta */
    sh.title_state = game_title_state; sh.title_go = game_title_request;
    sh.game_helper = rewards_helper;  /* owner 12-12: Refill HP / MP and Add Gil (rewards.c), in app and test mode */
    if (cli_lang < 0 && !getenv("FFD_LANG")) { sh.lang_live = game_lang_request; sh.lang_now = game_lang_now; game_lang_set_boot(boot_lang); }  /* W 12-20 */
    settings_ui_init(&sh, boot_lang);
    if (npos == 0) update_begin();
    run_result_init(sh.folly_state);
#ifdef __ANDROID__
    const int fit_first = 0;
#else  /* windowed: created hidden, shown once it fits the usable area (no flash at the old place) */
    const int fit_first = g_settings.window_mode == WM_WINDOWED;
#endif
#ifdef __ANDROID__
    SDL_Window *const setup = NULL;
#else
    SDL_Window *const setup = fr_take();  /* the first run's window goes on as the game's (0.9.3.1) */
#endif
    SDL_Window *win = setup ? setup : SDL_CreateWindow("Final Fantasy Dimensions (recomp)", w, h, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY
#ifdef __APPLE__
                                       | SDL_WINDOW_METAL
#endif
#ifdef __ANDROID__
                                       | SDL_WINDOW_FULLSCREEN  /* immersive: no status/navigation bars, the surface is the whole display */
#endif
                                       | (getenv("FFD_HIDDEN_WINDOW") || fit_first ? SDL_WINDOW_HIDDEN : 0)  /* test runs: no window on screen */
                                       );
    if (!win) return host_start_failed(HOST_NO_DISPLAY, SDL_GetError());
    g_win = win;
    host_errors_window(win);
    gameicon_apply(win, FFD_V120);  /* the game's own icon from the player's files, if imported (gameicon.h, owner 12-15) */
    winopts_init(win);
    reopen_host(win, host_quit);
    SDL_StopTextInput(win);  /* only while the name entry box is open */
    if (setup) winopts_taken(w, h);
    else if (g_settings.window_mode != WM_WINDOWED) winopts_apply_window();
    else winopts_fit_window("start");  /* a saved size larger than the usable area (winfit.h) */
    if (fit_first && !setup && !getenv("FFD_HIDDEN_WINDOW")) {
        SDL_ShowWindow(win);
        SDL_SyncWindow(win);
        winopts_fit_window("shown");  /* macOS reads no borders on a hidden window (M 12-13): fit again with the title bar counted */
    }
    int pw, ph;
    SDL_GetWindowSizeInPixels(win, &pw, &ph);

    winopts_apply_vsync();
    if (gpu_surface_init(win, lifecycle_background, resume_game) != 0) return host_start_failed(HOST_NO_GPU, "");  /* gpu_surface.c: the window's surface + Android lifecycle */
    SDL_GetWindowSizeInPixels(win, &pw, &ph);

    if (!mute) open_audio(volume);
    { prelude_host_t ph_ = {pos[1], &g_audio, cur_volume, game_bgm, game_chiptune, game_sound_update}; prelude_init(&ph_, mute);
      menusound_host_t ms_ = {pos[1], cur_volume, game_se_level}; menusound_init(&ms_, mute); }  /* the settings menu's music */
    rt_cov_init();
    if (game_load(pos[0], pos[1], pos[2]) != 0) return host_start_failed(HOST_BAD_FILES, "");
    jni_edit_open = edit_open;
    namepage_init();
    game_size(pw, ph);
    uint64_t r = game_init();
    datadir_run_shuffled(ov_digest());
    touchq_set_look(game_touch_look);
    touchq_set_reset(game_touch_reset);  /* the two-finger hold / a resume end the game's press with no release (touchq.h) */
    rt_log("init() = %llu\n", (unsigned long long)r);

    int last = game_script_last_frame();
    double slow_ms = getenv("FFD_SLOW") ? atof(getenv("FFD_SLOW")) : 0;  /* FFD_SLOW=ms: the hitch log below */
    int down = 0, box_down = 0, mark = 0, focused = 1, minimized = 0;
    for (int f = 0; g_running && (frames < 0 || f < frames); f++) {
        {   /* TEST (owner 12-21, the log file): FFD_TEST_CRASH_FRAME=N crashes at frame N, for the crash report in logs\last-run.txt */
            static int crash_at = -2;
            if (crash_at == -2) { const char *e = test_getenv("FFD_TEST_CRASH_FRAME"); crash_at = e && *e ? atoi(e) : -1; }
            host_fatal_poll();
#ifdef __ANDROID__
            bigcores_tick();
#endif
            if (f == crash_at) { const char *k = test_getenv("FFD_TEST_CRASH_KIND"); if (k && !strcmp(k, "fatal-thread")) { SDL_CreateThread(test_fatal_thread, "fatal", NULL); crash_at = -1; } else if (k && !strcmp(k, "stack")) test_deep(1); else if (k && !strcmp(k, "fatal")) rt_fatal("test: FATAL at frame %d (FFD_TEST_CRASH_KIND)", f); }
            if (f == crash_at) { rt_log("test: crashing at frame %d (FFD_TEST_CRASH_FRAME)\n", f); { volatile int *volatile z = (volatile int *)(uintptr_t)8; *z = 1; } }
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
                if (ev.key.key == SDLK_ESCAPE && (ev.key.mod & SDL_KMOD_SHIFT) && !ev.key.repeat &&
                    winopts_quit_chord(SDL_GetTicks(), 0)) {  /* Shift+Esc twice within 2 s quits, not during a data-folder move (Fable R.5) */
                    if (datadir_moving()) SDL_Log("datadir: move in progress: Shift+Esc waits until it is done");
                    else g_running = 0;
                }
                else if (ev.key.key == SDLK_ESCAPE && (ev.key.mod & SDL_KMOD_SHIFT) && !ev.key.repeat && (rt_log("Shift+Esc: press again within 2 s to quit\n"), 0)) {}
                else if (ev.key.key == SDLK_F12 && !ev.key.repeat) {  /* screenshot of the next frame (shot_path) */
                    const char *shot = shot_path("ffd", f);
                    gl1_gpu_screenshot(shot);
                    rt_log("F12: %s\n", shot);
                }
                else if ((ev.key.key == SDLK_F11 || ((ev.key.key == SDLK_RETURN || ev.key.key == SDLK_KP_ENTER) &&
                                                     (ev.key.mod & SDL_KMOD_ALT))) && !ev.key.repeat)
                    winopts_toggle_fullscreen();
                else if (settings_ui_type_key((int)ev.key.key, ev.key.mod, ev.key.repeat)) {}  /* a run code is being typed in the menu */
                else if (!ev.key.repeat && settings_ui_capture_key((int)ev.key.scancode)) {}  /* the remap page is waiting for a key */
                else if (remap_action_of_key((int)ev.key.scancode) == RM_MENU && !ev.key.repeat) {  /* F1 (+ any bound key); Android Back: one level (owner 12-20) */
                    if (ev.key.scancode == SDL_SCANCODE_AC_BACK && settings_ui_active()) settings_ui_back(SDL_GetTicks());
                    else settings_toggle();
                }
                else if (!ev.key.repeat && settings_ui_active() && remap_place_of_key((int)ev.key.scancode, 0) == RM_MAP && settings_ui_map_close()) {}  /* as pad_input */
                else if (!ev.key.repeat && !settings_ui_active() && !textbox_active() && placebtn_key((int)ev.key.scancode, 1)) {}
                else if (remap_action_of_key((int)ev.key.scancode) == RM_FF && !ev.key.repeat && !settings_ui_active() && !textbox_active())
                    ff_input(FF_KEY, 1);
                else if (remap_action_of_key((int)ev.key.scancode) == RM_RUN && !settings_ui_active() && !textbox_active())
                    run_hold(RUN_KEY, 1);  /* hold to run (owner 12-12) */
                else if (settings_ui_active()) {  /* the menu is modal */
                    if (button_of_scancode(ev.key.scancode) >= 0 && !ev.key.repeat)
                        settings_ui_key(button_of_scancode(ev.key.scancode), 1, SDL_GetTicks());
                    else if (stick2_of_scancode(ev.key.scancode) >= 0 && !ev.key.repeat) settings_ui_stick2_key(stick2_of_scancode(ev.key.scancode), 1);
                }
                else if (textbox_active()) {  /* the box is modal: keys go to it, not to the game */
                    namepage_typed();
                    if (ev.key.key == SDLK_BACKSPACE) textbox_key(TEXTBOX_BACKSPACE);
                    else if ((ev.key.key == SDLK_RETURN || ev.key.key == SDLK_KP_ENTER) && !ev.key.repeat) textbox_key(TEXTBOX_ENTER);
                    else if (ev.key.key == SDLK_ESCAPE && !ev.key.repeat) textbox_key(TEXTBOX_CANCEL);
                    else if (ev.key.key == SDLK_TAB && !ev.key.repeat) textbox_key(TEXTBOX_PAGE);
                    else if ((ev.key.key == SDLK_UP || ev.key.key == SDLK_DOWN || ev.key.key == SDLK_LEFT || ev.key.key == SDLK_RIGHT) &&
                             !ev.key.repeat)  /* arrows: the on-screen keyboard's cursor */
                        padui_button(KEYS_KEYBOARD, button_of_scancode(ev.key.scancode), 1);
                    if (!textbox_active()) SDL_StopTextInput(win);
                }
                else if (stick2_of_scancode(ev.key.scancode) >= 0) padui_stick2_key(stick2_of_scancode(ev.key.scancode), 1);
                else if (button_of_scancode(ev.key.scancode) >= 0 && !ev.key.repeat && !rifts_open(button_of_scancode(ev.key.scancode), 1))
                    padui_button(KEYS_KEYBOARD, button_of_scancode(ev.key.scancode), 1);
                break;
            case SDL_EVENT_KEY_UP:
                placebtn_key((int)ev.key.scancode, 0);
                if (remap_action_of_key((int)ev.key.scancode) == RM_FF) ff_input(FF_KEY, 0);
                if (remap_action_of_key((int)ev.key.scancode) == RM_RUN) run_hold(RUN_KEY, 0);
                if (stick2_of_scancode(ev.key.scancode) >= 0) { padui_stick2_key(stick2_of_scancode(ev.key.scancode), 0); settings_ui_stick2_key(stick2_of_scancode(ev.key.scancode), 0); }
                if (button_of_scancode(ev.key.scancode) >= 0) {
                    padui_button(KEYS_KEYBOARD, button_of_scancode(ev.key.scancode), 0);
                    settings_ui_key(button_of_scancode(ev.key.scancode), 0, SDL_GetTicks());
                }
                break;
            case SDL_EVENT_GAMEPAD_ADDED: {
                if (SDL_GetGamepadFromID(ev.gdevice.which) || !winopts_pad_allowed(ev.gdevice.which)) break;  /* already opened by pads_open_all;
                                                                                    * a real pad in a scripted test run stays closed */
                SDL_Gamepad *gp = SDL_OpenGamepad(ev.gdevice.which);
                rt_log("gamepad: %s %s\n", gp ? "opened" : "cannot open", gp ? SDL_GetGamepadName(gp) : SDL_GetError());
                break;
            }
            case SDL_EVENT_GAMEPAD_REMOVED: {
                SDL_Gamepad *gp = SDL_GetGamepadFromID(ev.gdevice.which);
                if (gp) SDL_CloseGamepad(gp);
                for (int b = 0; b < PB_COUNT; b++) padui_button(KEYS_GAMEPAD, b, 0);
                int rel = winopts_pad_release((unsigned)ev.gdevice.which);  /* its slot is freed (Fable N17); a trigger only it held is let go (N18) */
                for (int t = 0; t < 2; t++) if (rel & (1 << t)) pad_input(t ? RM_PAD_RT : RM_PAD_LT, 0);
                padui_stick(g_stick_x = 0, g_stick_y = 0);
                rt_log("gamepad: removed\n");
                break;
            }
            case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
            case SDL_EVENT_GAMEPAD_BUTTON_UP: {
                int pressed = ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN, b = ev.gbutton.button;
                if (getenv("FFD_LOG_PAD")) rt_log("gamepad: button %d %s\n", b, pressed ? "down" : "up");
                if (pressed) winopts_pad_used(ev.gbutton.which);
                g_touch_src = ev.gbutton.which == (SDL_JoystickID)REMAP_TOUCH_PAD_ID;
                pad_input(b, pressed);
                g_touch_src = 0;
                break;
            }
            case SDL_EVENT_GAMEPAD_AXIS_MOTION:
                if (ev.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || ev.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
                    /* the triggers act as buttons (defaults: left = run, right = fast-forward; remap.c), on at 0.6, off below 0.3 */
                    int t = ev.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, on = winopts_pad_trigger((unsigned)ev.gaxis.which, t, ev.gaxis.value);  /* per pad (Fable N18) */
                    if (on >= 0) {
                        if (getenv("FFD_LOG_PAD")) rt_log("gamepad: %s trigger %s\n", t ? "right" : "left", on ? "down" : "up");
                        if (on) winopts_pad_used(ev.gaxis.which);
                        g_touch_src = ev.gaxis.which == (SDL_JoystickID)REMAP_TOUCH_PAD_ID;
                        pad_input(t ? RM_PAD_RT : RM_PAD_LT, on);
                        g_touch_src = 0;
                    }
                    break;
                }
                if (ev.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHTX || ev.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHTY) {  /* step 6h: world-map pan */
                    static float rx, ry;
                    *(ev.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHTX ? &rx : &ry) = ev.gaxis.value / 32767.0f;
                    if (settings_ui_active()) settings_ui_stick2(ry); else padui_stick2(rx < -1 ? -1 : rx, ry < -1 ? -1 : ry);
                    break;
                }
                stick_after_page();
                if (ev.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX || ev.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY)  /* per pad (two pads, owner 12-12) */
                    winopts_pad_stick((unsigned)ev.gaxis.which, ev.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY, ev.gaxis.value / 32767.0f, &g_stick_x, &g_stick_y);
                else break;
                if (getenv("FFD_LOG_PAD")) rt_log("gamepad: stick (%.2f, %.2f)\n", g_stick_x, g_stick_y);
                if (settings_ui_active()) { g_stick_moved = 1; break; }  /* the stick as a d-pad, with hysteresis (after the events) */
                winopts_pad_used(ev.gaxis.which);
                padui_stick(g_stick_x < -1 ? -1 : g_stick_x, g_stick_y < -1 ? -1 : g_stick_y);
                break;
#ifdef __APPLE__
            /* the green window button and Ctrl+Cmd+F enter / leave Cocoa fullscreen behind our back: follow it, so F11 and
             * the menu's Display row start from the real state (the flag is checked because the events arrive late) */
            case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
                winopts_system_fullscreen(1);
                break;
            case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
                winopts_system_fullscreen(0);
                break;
#endif
            case SDL_EVENT_WINDOW_DISPLAY_CHANGED:  /* another display, or its scale changed (the borders follow the DPI): fit again */
            case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
                winopts_fit_window(ev.type == SDL_EVENT_WINDOW_DISPLAY_CHANGED ? "display" : "scale");
                break;
            case SDL_EVENT_WINDOW_FOCUS_LOST: focused = 0; settings_ui_flush(); break;
            case SDL_EVENT_WINDOW_FOCUS_GAINED: focused = 1; break;
            case SDL_EVENT_WINDOW_MINIMIZED: minimized = 1; settings_ui_flush(); break;
            case SDL_EVENT_WINDOW_RESTORED: case SDL_EVENT_WINDOW_MAXIMIZED: minimized = 0; break;
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                pw = ev.window.data1;
                ph = ev.window.data2;
                rt_log("window pixel size %dx%d\n", pw, ph);
                gl1_gpu_resize(pw, ph);
                game_size(pw, ph);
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
                x = x < 0 ? 0 : x > pw ? (float)pw : x;
                y = y < 0 ? 0 : y > ph ? (float)ph : y;
                /* a click means the window has the user again, even if no FOCUS_GAINED came (WSLg with
                 * synthetic X input sends none); that click only resumes, it is not a tap */
                /* touch way into the menu (longpress.c: hold on the frame around the picture; Android, or FFD_LONGPRESS=1) */
                if (longpress_event(ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? 0 : ev.type == SDL_EVENT_MOUSE_BUTTON_UP ? 2 : 1, x, y, pw, ph,
                                    settings_ui_active() || textbox_active(), SDL_GetTicks()))
                    break;
                if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && !focused) focused = 1;
                else if (settings_ui_active()) {  /* modal: hover selects, a left click (on release) acts */
                    if ((ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN || ev.type == SDL_EVENT_MOUSE_BUTTON_UP) && ev.button.button == SDL_BUTTON_LEFT)
                        settings_ui_pointer_press(x, y, ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN);  /* hold on the preview: larger */
                    settings_ui_pointer(x, y, ev.type == SDL_EVENT_MOUSE_BUTTON_UP && ev.button.button == SDL_BUTTON_LEFT);
                    if (down) { down = 0; queue_touch(2, x, y); }
                }
                else if (textbox_active()) {  /* modal: clicks go to the box (a press that began before it opened does not) */
                    if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev.button.button == SDL_BUTTON_LEFT) box_down = 1;
                    if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP && ev.button.button == SDL_BUTTON_LEFT && box_down) { box_down = 0; textbox_click(x, y); }
                    if (!textbox_active()) SDL_StopTextInput(win);
                    if (down) { down = 0; queue_touch(2, x, y); }  /* never leave the game a finger down */
                }
                else if (!down && (ev.type == SDL_EVENT_MOUSE_MOTION || ev.button.button == SDL_BUTTON_LEFT) && (mark = upmark_pointer(ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? 0 : ev.type == SDL_EVENT_MOUSE_BUTTON_UP ? 2 : 1, x, y)) != 0) { if (mark == 2) { settings_toggle(); settings_ui_newver(); } }  /* the update's mark on the title */
                else if (!down && (ev.type == SDL_EVENT_MOUSE_MOTION || ev.button.button == SDL_BUTTON_LEFT) && mapbtn_pointer(ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? 0 : ev.type == SDL_EVENT_MOUSE_BUTTON_UP ? 2 : 1, x, y)) {}  /* our Map button: not the game's */
                else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev.button.button == SDL_BUTTON_LEFT) { down = 1; padui_pointer(); queue_touch(0, x, y); }
                else if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP && ev.button.button == SDL_BUTTON_LEFT && down) { down = 0; queue_touch(2, x, y); }
                else if (ev.type == SDL_EVENT_MOUSE_MOTION && down) queue_touch(1, x, y);
                break;
            }
            default: break;
            }
        }
        winopts_fit_poll();  /* a display / scale fit held back during a drag */
        if (g_stick_moved && settings_ui_active()) winopts_stick_as_dpad(g_stick_x, g_stick_y, g_stick_dir, menu_stick_button, NULL);  /* both axes of a push are known now */
        g_stick_moved = 0;
        stick_after_page();
        {
            float lx, ly;
            if (longpress_poll(SDL_GetTicks(), settings_ui_active() || textbox_active(), &lx, &ly) && down) {  /* the game's touch: cancelled (longpress.h) */
                down = 0; touchq_cancel();
            }
            if (longpress_open_due(SDL_GetTicks(), settings_ui_active() || textbox_active())) settings_toggle();
            static int cancel_ms = -2;  /* TEST FFD_TEST_CANCEL_MS=N: a mouse press held N ms is cancelled as the two-finger hold does it */
            static uint64_t down_at;
            if (cancel_ms == -2) { const char *e = test_getenv("FFD_TEST_CANCEL_MS"); cancel_ms = e ? atoi(e) : -1; }
            if (!down) down_at = 0;
            else if (!down_at) down_at = SDL_GetTicks();
            else if (cancel_ms >= 0 && SDL_GetTicks() - down_at >= (uint64_t)cancel_ms) { down = 0; down_at = 0; touchq_cancel(); rt_log("test: press cancelled\n"); }
        }
        int want_pause = minimized || g_background || (!focused && !run_unfocused && g_settings.pause_unfocused);
        settings_ui_poll();
        if (settings_ui_map_new()) winopts_stick_held(g_stick_x, g_stick_y, g_stick_dir);
        int menu = settings_ui_active();
        int pre = prelude_menu_frame(settings_ui_map() ? PRELUDE_MAP : menu, want_pause);  /* always called (B review 12-20: after want_pause it never heard of a minimised window, the Prelude played on) */
        if (want_pause || pre) pause_game();  /* the menu: once the game's music has faded (not at the title) */
        else if (g_paused) { resume_game(); down = 0; winopts_frame_reset(); }
        if (g_paused && !menu) {  /* Android stops rendering while paused; the game has no catch-up, so this pauses it */
            SDL_WaitEventTimeout(NULL, 100);
            f--;
            continue;
        }
        if (menu) {  /* settings menu over the last game frame; render() is not called, so the game stays paused */
            if (want_pause) { SDL_WaitEventTimeout(NULL, 100); f--; continue; }
            const uint64_t mt0 = SDL_GetTicksNS();
            uint64_t mtp[6];  /* FFD_MENU_TIME=3: the parts (audio, update, replay, draw, end frame) */
            mtp[0] = mt0;
            if (!g_paused) feed_audio();  /* the game's music fading out, or the title's Prelude playing on (prelude.c) */
            mtp[1] = SDL_GetTicksNS();
            settings_ui_update(SDL_GetTicks());
            game_script_before(f);  /* script keys / shots still run (tests); frames count on */
            mtp[2] = SDL_GetTicksNS();
            if (!(settings_ui_take_redraw() && game_redraw())) gl1_replay_last_frame();  /* a picture / window value changed: the game draws once */
            mtp[3] = SDL_GetTicksNS();
            if (!settings_ui_peek()) {  /* Y held in the new menu: the game alone (filters, picture) */
                gl1_overlay_fill(0, 0, pw, ph, 0, 0, 0, 0.45f);
                settings_ui_draw(pw, ph);
            }
            game_script_after();
            mtp[4] = SDL_GetTicksNS();
            gl1_gpu_end_frame();
            mtp[5] = SDL_GetTicksNS();
            menu_time_parts(mtp);
            menu_time(mt0);
            savedpics_menu_frame();  /* the battle art rows' Preview: the last battle drawn again (a hidden frame) */
            if (last >= 0 && frames < 0 && f > last + 2) break;
            if (g_fixed_clock) continue;
            winopts_frame_wait();  /* v0.5.0 frame rate (winopts.c) */
            continue;
        }
        if (!textbox_active() && SDL_TextInputActive(win)) SDL_StopTextInput(win);  /* closed by the gamepad keyboard */
        flush_touches();
        game_script_before(f);
        winopts_safe_insets(pw, ph);  /* the hint line / menu page above the bottom inset, Full width short of a notch */
        uint64_t t0 = SDL_GetTicksNS();
        game_render();
        g_rendered = 1;
        stall_test(f);
        textbox_draw(pw, ph, (uint32_t)f);
        promptbar_draw(pw, ph);
        controls_page_draw(pw, ph);
        run_result_frame();
        rifts_title_draw(pw, ph);
        if (rifts_on_title() || settings_ui_active() || f > 600) update_alive();
        upmark_draw(pw, ph);
        runmark_draw(pw, ph);
        mapbtn_draw(pw, ph);
        beastnote_draw(pw, ph);
        { const int who = jobwork_asked(); if (who >= 0 && !settings_ui_active() && !textbox_active()) { settings_toggle(); settings_ui_jobs(who); } }  /* the Job page's button */
        if (rifts_title_chosen()) { settings_toggle(); settings_ui_rifts(); }  /* the title menu's row */
        { int have, left; if (rifts_title_resume(&have, &left)) { settings_toggle(); settings_ui_resume(have, left); } }  /* limited saving: which save */
        game_script_after();
        uint64_t t1 = SDL_GetTicksNS();
        gl1_gpu_end_frame();
        gl_frame_end();
        savedpics_after_frame(game_scene(), game_battle_state, rt_msg_shown(), game_redraw);  /* the settings Preview's saved pictures */
        uint64_t t2 = SDL_GetTicksNS();
        feed_audio();
        titlemusic_poll();
        if (slow_ms > 0 && (t2 - t0) / 1e6 > slow_ms)  /* FFD_SLOW=ms: per-frame hitch log (the 1.1.3 window host's FFD113_SLOW, same phases) */
            rt_log("slow: frame %d %.1f ms = render %.1f + gpu %.1f\n", f, (t2 - t0) / 1e6, (t1 - t0) / 1e6, (t2 - t1) / 1e6);
        if (f < 3 || f % 300 == 0) rt_log("frame %d (%d draws)\n", f, gl1_last_frame_draws());
#ifndef __ANDROID__
        if (f == 0) fr_close();  /* (Wayland: the first run's window, behind the game's until now) */
#endif
        if (last >= 0 && frames < 0 && f > last + 2) break;  /* scripted run: stop after the last event */
        /* vsync paces us when it works; this keeps 60 Hz when it doesn't (e.g. some WSLg setups) */
        if (g_fixed_clock) continue;  /* deterministic run: no pacing, the clock is virtual */
        winopts_frame_wait();  /* v0.5.0 frame rate: the chosen rate (default 60), nothing when the Fifo present paces at it (winopts.c) */
    }
    saves_last(0);  /* the last map's own save is on the drive before the program ends or opens again */
    if (settings_ui_active()) settings_ui_close();
    {   /* keep a window size the user dragged to */
        int ow = g_settings.width, oh = g_settings.height;
        winopts_note_size();
        if (ow != g_settings.width || oh != g_settings.height) settings_save();
    }
    titlemusic_stop(0);
    datadir_run_started();  /* an orderly end, also before the title */
    if (g_audio) SDL_PauseAudioStreamDevice(g_audio);  /* the device thread stops pulling before the wav closes */
    datadir_run_wait();
    game_audio_close();
    rt_cov_dump();
    if (done_file) { FILE *df = fopen(done_file, "w"); if (df) { fprintf(df, "done after %d frames\n", g_hook_frame); fclose(df); } }
    if (g_audio) {
        if (g_audio_push) rt_log("audio: %d underruns, about %.0f ms of gaps\n", g_audio_underruns, g_audio_gap_ms);
        else rt_log("audio: device pulled %llu times, %.2f s of sound, longest interval %.1f ms, %llu intervals over 30 ms\n",
                    (unsigned long long)g_cb_n, (double)g_cb_frames / AUDIO_RATE, g_cb_max_ns / 1e6, (unsigned long long)g_cb_over30);
        SDL_DestroyAudioStream(g_audio);
    }
    gl1_gpu_shutdown();
#ifdef __APPLE__
    gpu_surface_shutdown();
#endif
    mouse_idle_end();
    update_end();
    SDL_DestroyWindow(win);
    SDL_Quit();
    artkeep_forget(); oggkeep_forget();  /* after an update on Windows this process sleeps on beside the new version, as its guard: it needs none of this */
    return 0;
}

#ifdef __ANDROID__
/* SDLActivity runs SDL_main on a Java thread (about 1 MB of stack); the generated code nests one host call per guest
 * call and needs the stack Linux gives the main thread, so the real main runs on a thread with a big one. */
static void *ffd_thread(void *arg) {
    void **a = arg;
    *(int *)a[2] = ffd_run(*(int *)a[0], (char **)a[1]);
    return NULL;
}

int main(int argc, char **argv) {
    datadir_env_clean();
    int rc = update_boot(argc, argv);
    if (rc >= 0) return rc;
    rc = 1;
    void *a[3] = {&argc, argv, &rc};
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 64u << 20);
    pthread_t t;
    if (pthread_create(&t, &at, ffd_thread, a) != 0) return ffd_run(argc, argv);
    pthread_join(t, NULL);
    return reopen_now(update_main_end(rc));  /* here: SDL's Java thread */
}
#endif
