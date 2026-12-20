/* The Java start-up sequence and per-frame calls for the 1.1.3 prototype hosts (main_proto.c headless, main_win.c window). */
#ifdef __ANDROID__
#include <android/log.h>
#endif
#include "../runtime/battle_speed.h"
#include "proto_game.h"
#include "../runtime/ff.h"
#include "../gfx/gl1.h"
#include "../runtime/wsaxis.h"
#include "../runtime/interp_core.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include "../runtime/edgeload.h"

int g_fixed_clock;  /* gl1.cpp reads it (deterministic runs of the 1.2.0 host); set from g32_fixed in proto_boot */

/* font.c logs through rt_log (src/runtime) */
void rt_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
#ifdef __ANDROID__
    va_list ap2;  /* inside the app stderr goes nowhere: logcat too, tag ffd113 */
    va_copy(ap2, ap);
    __android_log_vprint(ANDROID_LOG_INFO, "ffd113", fmt, ap2);
    va_end(ap2);
#endif
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

#define JAVA(n) "Java_com_square_1enix_android_1googleplay_ffl_1gp_MainActivity_" n
static g32 *g_c;
g32 *proto_ctx(void) { return g_c; }
uint32_t proto_call(gaddr fn, int n, const uint32_t *args) { return (uint32_t)g32_call(g_c, fn, n, args); }
static gaddr g_env, g_act, s_size, s_init, s_render, s_touch, s_pause, s_snd_resume;

static gaddr sym(const char *n) {
    gaddr a = g32_image_symbol(n);
    if (!a) g32_fatal("symbol %s not found", n);
    return a;
}
double proto_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
}
static uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

int proto_boot(const char *lib, const char *obb, const char *raw, int w, int h) {
    g32_trace = getenv("FFD113_TRACE") != NULL;
    g32_fixed = getenv("FFD113_FIXED_CLOCK") != NULL;
    g_fixed_clock = g32_fixed;  /* gl1: the upscaler's worker results are collected deterministically */
    if (g_mem_init() != 0) return 1;
    /* the OBB path splits into the storage dir (getStoragePath) and the pack name (getPackFileName) */
    char obb_dir[1024], files[1100];
    snprintf(obb_dir, sizeof obb_dir, "%s", obb);
    char *slash = strrchr(obb_dir, '/');
#ifdef _WIN32
    char *bs = strrchr(obb_dir, '\\');  /* Windows paths: D:\dir\main.113...obb */
    if (bs && (!slash || bs > slash)) slash = bs;
#endif
    const char *obb_name = slash ? obb + (slash - obb_dir) + 1 : obb;
    if (slash) slash[1] = 0; else snprintf(obb_dir, sizeof obb_dir, "./");
    const char *data = getenv("FFD113_DATA") ? getenv("FFD113_DATA") : "build/v113-data";
    mkdir(data, 0755);
    settings113_init();
    snprintf(files, sizeof files, "%s/files", data);
    mkdir(files, 0755);
    { char err[1400]; if (saves_check_dir(files, err, sizeof err) != 0)  /* the shared rule (saves.c); same wording as 1.2.0 game.c */
          rt_error_exit("Final Fantasy Dimensions", "%s\n\nThe game keeps its saves there. Check that the folder exists and that you "
                        "can write to it, then start the game again.", err); }
    g_c = g32_thread_new(8u << 20);
    jni32_init(files, obb_dir, obb_name, raw);
    edge_start(obb);  /* the wide-view edge tables, built in the background (runtime/edgeload.h) */
    double t0 = proto_now_ms();
    if (g32_image_load(lib) != 0) return 1;
    hooks113_install();
    chip113_install();
    enhance113_install();
    interp113_install();
    saves113_install();
    pad113_install();
    cui113_install();  /* controller UI hooks, only with controller_ui != off */
    g32_image_run_init(g_c);
    g32_log("load + init_array: %.1f ms\n", proto_now_ms() - t0);
    g_env = jni32_env();
    g_act = jni32_activity();
    s_size = sym(JAVA("sizeChange"));
    s_init = sym(JAVA("init"));
    s_render = sym(JAVA("render"));
    s_touch = sym(JAVA("touch"));
    s_pause = sym(JAVA("pause"));
    /* SoundCtrlClass::Resume (B 12-19, SETTINGS-B.md "1.1.3 resume": 1.1.3 vaddr 0xee8d0, Thumb), not the Java resume native: that one
     * also runs GameClass::Resume, which makes run() re-create every texture under new names from the game's own pixels (the Pixel mode
     * art dropped back to 1.2.0's after the first F1 close, and the old textures were never freed). 1.2.0's host does the same (game.c) */
    s_snd_resume = g32_image_symbol("_ZN14SoundCtrlClass6ResumeEv");
    if (s_snd_resume != IMG32(0xee8d1)) g32_log("SoundCtrlClass::Resume: symbol %#x, expected %#x\n", (unsigned)s_snd_resume, (unsigned)IMG32(0xee8d1));
    if (!s_snd_resume) s_snd_resume = IMG32(0xee8d1);
    proto_size(w, h);
    t0 = proto_now_ms();
    uint32_t a[2] = {g_env, g_act};
    uint64_t r = g32_call(g_c, s_init, 2, a);
    g32_log("init() = %llu (%.1f ms)\n", (unsigned long long)r, proto_now_ms() - t0);
    return 0;
}

/* pause: the app's own pause native (MainActivity.pause: GameClass::Suspend -> SoundCtrlClass::Suspend, which stops the sound update thread;
 * in a battle in state 2 also the battle's own PAUSE, state 5, as on Android); the window host calls it while the game is not rendered
 * (focus lost, F1 menu). resume: SoundCtrlClass::Resume alone (this = GameClass + 0xa0), which starts the update thread again and resumes
 * the sources; the native's touch panel clear is left out (the host drops its own queued touches). */
void proto_suspend(void) {
    if (g32_fixed) { g32_log("suspend skipped (fixed clock: the sound thread only runs at frame sync)\n"); return; }
    uint32_t a[2] = {g_env, g_act};
    g32_call(g_c, s_pause, 2, a);
    g32_log("suspend (sound paused)\n");
}
static gaddr game_class(void) { gaddr app = gld32(IMG32(0x28c808)); return app ? gld32(app) : 0; }  /* *(*g_myApplet) */
void proto_resume(void) {
    if (g32_fixed) return;
    gaddr gc = game_class();
    if (!gc) return;
    uint32_t a[1] = {gc + 0xa0};
    g32_call(g_c, s_snd_resume, 1, a);
    g32_log("resume (sound resumed)\n");
}

void proto_size(int w, int h) {
    cui113_surface(w, h);  /* padui's canvas size for its touch conversion */
    uint32_t a[4] = {g_env, g_act, (uint32_t)w, (uint32_t)h};
    g32_call(g_c, s_size, 4, a);
}

void proto_render(void) {
    uint32_t a[2] = {g_env, g_act};
    static int stats = -1, nrender;
    if (stats < 0) stats = getenv("FFD_JNI_STATS") && *getenv("FFD_JNI_STATS") == '1';
    void jni32_frame(void), jni32_stats_log(int frame);
    jni32_frame();  /* JNI local references older than a second are freed (review 3.1) */
    if (stats && ++nrender % 3600 == 0) jni32_stats_log(nrender);
    /* fast-forward past 2x: the game runs at most one logic step per render(), so call it more often and show only the last picture.
     * Battle speed first: it sets the clock rate (and so rt_ff_factor) for this frame */
    rt_battle_speed_frame();
    int k = rt_ff_factor(), renders = rt_clock_active() ? (k > 1 ? rt_clock_steps_owed() : 1) : (k + 1) / 2;  /* v0.5.0: steps owed (game.c) */
    for (int extra = renders - 1; extra > 0; extra--) {
        enhance113_frame_begin();
        rt_ff_render_begin();
        interp_core_render_begin();
        g32_call(g_c, s_render, 2, a);
        interp_core_render_end();
        rt_ff_render_end();
        gl1_discard_frame();
    }
    enhance113_frame_begin();
    rt_ff_render_begin();
    interp_core_render_begin();  /* motion smoothing (interp113.c): a new render() */
    g32_call(g_c, s_render, 2, a);
    interp_core_render_end();  /* the real positions back before anything else reads them */
    rt_ff_render_end();
}

/* after the frame: the fixed clock's next frame (lockstep guest threads run here) */
void proto_frame_end(void) {
    if (g32_fixed) g32_frame_sync();
    else g32_clock_frame++;
}

/* touch(env, act, int action, int id, float x, float y): soft-float, x and y on the stack. action 0 down, 1 move, 2 up */
int rt_bui_large(void);  /* enhance113.c */
float rt_bui_large_f(void);
static int g_padui_tapping;
void proto_touch_padui(int action, float x, float y) { g_padui_tapping = 1; proto_touch(action, x, y); g_padui_tapping = 0; }
void proto_touch(int action, float x, float y) {
    static int fit_touch;  /* F1 Large: a touch that starts on the fit-box battle UI goes to the game as it is (1.2.0 game.c) */
    if (action == 0 || g_padui_tapping) fit_touch = g_padui_tapping ? rt_bui_large() : gl1_fitbox_hit(x, y);
    { int dw, dh; gl1_window_size(&dw, &dh);
      if (!fit_touch) ws_touch_to_fit(dw, dh, &x, &y);  /* scaling=pixel: the pixel box -> the game's fit box (1.2.0 game.c) */
      else ws_large_to_fit(dw, dh, rt_bui_large_f(), &x, &y); }
    uint32_t a[6] = {g_env, g_act, (uint32_t)action, 0, fbits(x), fbits(y)};
    g32_call(g_c, s_touch, 6, a);
}
