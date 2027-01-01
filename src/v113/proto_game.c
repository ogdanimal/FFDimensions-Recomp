/* The Java start-up sequence and per-frame calls for the 1.1.3 prototype hosts (main_proto.c headless, main_win.c window). */
#ifdef __ANDROID__
#include <android/log.h>
#endif
#include "../runtime/battle_speed.h"
#include "../runtime/testhooks.h"
#include "proto_game.h"
#include "../host/touchq.h"
#include "floattest113.h"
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
#include "../runtime/sheetahead.h"
#include "../runtime/tilefill.h"
#include "../runtime/tilehole.h"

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
static gaddr g_env, g_act, s_size, s_init, s_render, s_touch, s_reset_touch, s_pause, s_snd_resume, s_snd_suspend;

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
    if (test_getenv("FFD_TEST_PLANT_GUEST_UAF")) {  /* memory checks (docs/MEMORY-CHECKS.md): with the poisoned guest heap this read must be reported */
        volatile gaddr q = g_malloc(48);
        memset(G2H(q), 7, 48);
        g_free(q);
        volatile uint8_t v = *(volatile uint8_t *)G2H(q + 5);
        (void)v;
    }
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
    edge_first = sheetahead_open;
    edge_start(obb);  /* the wide-view edge tables, built in the background (runtime/edgeload.h) */
    double t0 = proto_now_ms();
    if (g32_image_load(lib) != 0) return 1;
    hooks113_install();
    chip113_install();
    enhance113_install();
    fourjob113_install();  /* Dimensional Job Fiesta: does nothing without a run */
    interp113_install();
    saves113_install();
    pad113_install();
    cui113_install();  /* controller UI hooks, only with controller_ui != off */
    floatcount113_install();
    g32_image_run_init(g_c);
    if (test_getenv("FFD113_FLOAT_TEST")) { const int rc = floattest113_run(g_c); fflush(NULL); _Exit(rc); }  /* TEST: only the test, no game */
    g32_log("load + init_array: %.1f ms\n", proto_now_ms() - t0);
    g_env = jni32_env();
    g_act = jni32_activity();
    s_size = sym(JAVA("sizeChange"));
    s_init = sym(JAVA("init"));
    s_render = sym(JAVA("render"));
    s_touch = sym(JAVA("touch"));
    s_reset_touch = sym(JAVA("resetTouch"));  /* the same JNI export as 1.2.0 (V113-B44.md): touchq_cancel */
    s_pause = sym(JAVA("pause"));
    /* SoundCtrlClass::Resume (B 12-19, SETTINGS-B.md "1.1.3 resume": 1.1.3 vaddr 0xee8d0, Thumb), not the Java resume native: that one
     * also runs GameClass::Resume, which makes run() re-create every texture under new names from the game's own pixels (the Pixel mode
     * art dropped back to 1.2.0's after the first F1 close, and the old textures were never freed). 1.2.0's host does the same (game.c) */
    s_snd_resume = g32_image_symbol("_ZN14SoundCtrlClass6ResumeEv");
    if (s_snd_resume != IMG32(0xee8d1)) g32_log("SoundCtrlClass::Resume: symbol %#x, expected %#x\n", (unsigned)s_snd_resume, (unsigned)IMG32(0xee8d1));
    if (!s_snd_resume) s_snd_resume = IMG32(0xee8d1);
    s_snd_suspend = g32_image_symbol("_ZN14SoundCtrlClass7SuspendEv");
    if (s_snd_suspend != IMG32(0xee82d)) g32_log("SoundCtrlClass::Suspend: symbol %#x, expected %#x\n", (unsigned)s_snd_suspend, (unsigned)IMG32(0xee82d));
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
static gaddr game_class(void);
/* the settings menu: the sound alone, as 1.2.0 does (game_suspend). The app's pause native would also put a battle into its own PAUSE: its window stood there
 * after the menu closed, and one more press was needed (M 12-23) */
void proto_suspend_sound(void) {
    if (g32_fixed) { g32_log("suspend skipped (fixed clock: the sound thread only runs at frame sync)\n"); return; }
    const gaddr gc = game_class();
    if (!gc || !s_snd_suspend) { proto_suspend(); return; }
    uint32_t a[1] = {gc + 0xa0};
    g32_call(g_c, s_snd_suspend, 1, a);
    g32_log("suspend (sound paused, a battle stays as it is)\n");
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

static gaddr font_reset(void);  /* (below) */
static void lang_apply(void);
static void title_apply(void);
static void holes_apply(void);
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
    title_apply();
    holes_apply();
    limit113_tick(g_c);
    lang_apply();
    font_reset();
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

/* W 12-20 (B, SETTINGS-B.md "draw-only"): MainScene::Paint alone while the settings menu holds the game (no App::run: no timers, ATB,
 * typing or input); the draw hooks read the live settings, so the picture re-lays out. B's caveat: a battle paused through the Java pause
 * native (proto_suspend) may show its pause state. 0 = no Paint seen yet */
extern gaddr g113_paint_scene, g113_paint_gfx;
#include "../runtime/font.h"
#include "../runtime/rewards.h"  /* field113_sync_event */
extern int g_hook_frame;
static gaddr s_font_init, s_font_sync;  /* MtxFont::InitGlyphData / Sync(bool), by symbol (B: 0x70430 Thumb) */
static gaddr font_reset(void) {  /* B 12-20: MtxFont::InitGlyphData on App+4's font empties the glyph cache */
    if (!font_reset_want) return 0;
    font_reset_want = 0;
    if (!s_font_init) { s_font_init = g32_image_symbol("_ZN7MtxFont13InitGlyphDataEv"); s_font_sync = g32_image_symbol("_ZN7MtxFont4SyncEb"); }
    if (s_font_init && s_font_init != IMG32(0x70431)) g32_log("MtxFont::InitGlyphData: symbol %#x, expected %#x\n", (unsigned)s_font_init, (unsigned)IMG32(0x70431));
    gaddr app = gld32(IMG32(0x28c808)), font = app ? gld32(app + 4) : 0;
    if (font && s_font_init) { uint32_t a[1] = {font}; g32_call(g_c, s_font_init, 1, a); }
    g32_log("[font] glyph cache emptied (font %s)\n", font && s_font_init ? "ok" : "not found");
    return font && s_font_sync ? font : 0;
}
/* W 12-20 (B SETTINGS-B.md section 4, 1.2.0 game.c lang_apply): the language live at a quiet moment on the field (1.1.3 offsets) */
static int g_lang_want = -1, g_lang_now = -1;
void proto_lang_set_boot(int code) { g_lang_now = code; }
void proto_lang_request(int code) { g_lang_want = code == g_lang_now ? -1 : code; }
int proto_lang_now(void) { return g_lang_want >= 0 ? -2 : g_lang_now; }
static int lang_quiet(gaddr gc) {
    gaddr f = gc + 0x32c08u;
    if (gld32(gc + 0x166dc) != 3 || gld8(gc + 0x3204c) || gld8(gc + 0x48938) || gld8(gc + 0x48544) || gld8(gc + 0x48a58)) return 0;
    if ((int)gld32(f + 0xc350) > 0 || (int)gld32(f + 0xc354) > 0 || gld32(f + 0x308) != 0) return 0;  /* +0x308 = the message state (+0x340 is the list) */
    return field113_sync_event(f) == 0;  /* rewards.h: also "no" while a battle starts or has just ended (the field's event lists are gone) */
}
/* "Return to title": src/host/game.c game_title_state, with the offsets of 1.1.3 */
static int g_title_want;
int proto_title_state(void) {
    const gaddr gc = game_class(), f = gc + 0x32c08u;
    const int scene = gc ? (int)gld32(gc + 0x166dc) : -1;
    if (scene != 3 && scene != 4) return TITLE_NO_GAME;
    if (scene == 4) return TITLE_BATTLE;
    if (gld8(gc + 0x166f4) || gld32(gc + 0x166e4) != 3 || gld8(gc + 0x166e8)) return TITLE_BUSY;
    if (gld8(gc + 0x3204c)) return gld32(f + 0xb74) == 0x30000 && !gld8(gc + 0x48938) && !gld8(gc + 0x48544) && !gld8(gc + 0x48a58) ? TITLE_CAN : TITLE_BUSY;
    return lang_quiet(gc) ? TITLE_CAN : TITLE_BUSY;
}
void proto_title_request(void) { g_title_want = 1; }
static void title_apply(void) {
    if (!g_title_want) return;
    g_title_want = 0;
    const gaddr gc = game_class();
    if (proto_title_state() != TITLE_CAN) { g32_log("title: not now\n"); return; }
    uint32_t bgm[3] = {gc + 0xa0, 0, 0}, wipe[4] = {gc, 1, 0, 0};
    g32_call(g_c, IMG32(0xeef19), 3, bgm);   /* SoundCtrlClass::ReserveBGM(0, false) */
    g32_call(g_c, IMG32(0xbf4cd), 4, wipe);  /* GameClass::SetWipe(1, 0, 0) */
    g32_log("title: back to the title screen\n");
}
/* cave holes (runtime/tilehole.h; 1.2.0: host/game.c holes_apply). FieldClass (GameClass + 0x32c08): the sheets +0xbdc8 / +0xbdd8, the map's size +0xbf08 /
 * +0xbf0c, its layers +0xbf28, their records +0xbf2c (0x1c bytes each: byte 0 = it is there, +0x10 its cells) */
static void holes_apply(void) {
    const gaddr gc = game_class(), f = gc + 0x32c08u;
    if (!gc || gld32(gc + 0x166dc) != 3 || !tilefill_on()) return;
    const int set[2] = {(int)gld32(f + 0xbdc8), (int)gld32(f + 0xbdd8)}, w = (int)gld32(f + 0xbf08), h = (int)gld32(f + 0xbf0c), n = (int)gld32(f + 0xbf28);
    const gaddr rec = gld32(f + 0xbf2c);
    uint8_t *cells[16];
    if ((!tilehole_set(set[0]) && !tilehole_set(set[1])) || !rec || w < 1 || h < 1 || w > 1024 || h > 1024 || n < 1 || n > 16) return;
    for (int i = 0; i < n; i++) { const gaddr at = gld8(rec + 0x1cu * (gaddr)i) ? gld32(rec + 0x1cu * (gaddr)i + 0x10) : 0; cells[i] = at ? (uint8_t *)G2H(at) : NULL; }
    const int k = tilehole_map(w, h, n, cells, set);
    if (k) g32_log("tilefill: map %d:%d, %d cave hole%s filled\n", (int)gld32(gc + 0x190c0), (int)gld32(f + 0xbf00), k, k == 1 ? "" : "s");
}
int proto_bgm(void) { gaddr app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0; return gc ? (int)gld32(gc + 0xa0 + 0x54) : -1; }  /* B: SoundCtrlClass = GameClass+0xa0 */
int proto_se_level(void) { gaddr app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0; return gc ? (int)gld32(gc + 0xa0 + 0x48) : 100; }  /* as 1.2.0: SetVolume writes BGM +0x44, SE +0x48, +0x4c */
int proto_chiptune(void) { gaddr app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0; return gc && gld32(gc + 0x191cc) == 1; }
void proto_sound_update(void) {  /* SoundCtrlClass::Update, by symbol (B: 0xeede8) */
    static gaddr fn;
    gaddr app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0;
    if (!fn) fn = g32_image_symbol("_ZN14SoundCtrlClass6UpdateEv");
    if (gc && fn) { uint32_t a[1] = {gc + 0xa0}; g32_call(g_c, fn, 1, a); }
}
int proto_scene(void) { gaddr app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0; return gc ? (int)gld32(gc + 0x166dc) : -1; }  /* 3 field, 4 battle */
int proto_battle_state(void) {  /* B 12-20: 2 waiting for a command, 1 no message, 0 (1.1.3 offsets) */
    gaddr app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0, b = gc + 0x40518u;
    if (!gc || gld32(gc + 0x166dc) != 4) return 0;
    if (gld8(b + 0x721c) || gld8(b + 0x7328)) return 0;
    return gld32(b + 0x63c4) == 2 && gld32(b + 0x63d8) == 2 && gld8(b + 0x63e8) && gld8(b + 0x63e9) && !gld8(b + 0x7200) && gld32(b + 0x739c) == 0 ? 2 : 1;
}
void langpack_set(int on);  /* src/runtime/langpack.c */
static void quiet_test(void) {  /* tests, FFD_TEST_QUIET: as 1.2.0 (src/host/game.c) */
    static const char *t; static int init, last = -9; static long n, none, bad, had;
    if (!init) { init = 1; t = test_getenv("FFD_TEST_QUIET"); }
    gaddr app = t ? gld32(IMG32(0x28c808)) : 0, gc = app ? gld32(app) : 0, f = gc + 0x32c08u;
    if (!gc || gld32(gc + 0x166dc) != 3 || !gld32(f + 0xd2cc)) return;
    int r = field113_sync_event(f), old = *t == 'o';
    if (r != last) g32_log("quiet test: frame %d mode %#x: %d\n", g_hook_frame, gld32(f + 0xb74), r);
    last = r; n++; none += r < 0; had += r >= 0;
    if (r >= 0 || (old && had)) { uint32_t a = f; bad += ((int)g32_call(g_c, IMG32(0xb5fa9), 1, &a) != 0) != (r == 1); }
    if (n % 500 == 0 || bad) g32_log("quiet test: %ld field frames, %ld without lists, %ld wrong\n", n, none, bad);
}
static void lang_apply(void) {
    quiet_test();
    const char *at = test_getenv("FFD_TEST_LANG_AT");  /* tests: as 1.2.0 (src/host/game.c) */
    int tf, tc, tn = 1;
    if (at && sscanf(at, "%d:%d:%d", &tf, &tc, &tn) >= 2 && g_hook_frame >= tf && g_hook_frame < tf + tn && (g_hook_frame - tf) % 8 == 0)
        proto_lang_request(((g_hook_frame - tf) / 8) % 2 ? 1 : tc);
    if (g_lang_want < 0) return;
    gaddr app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0;
    if (!gc || !lang_quiet(gc)) return;
    int code = g_lang_want, eng = code == 5 ? 1 : code, idx = eng == 6 ? 3 : eng == 7 ? 4 : eng == 8 ? 5 : eng;
    g_lang_want = -1;
    jni32_set_language(eng);
    font_language = eng;  /* (1.2.0 jni_set_language sets both) */
    font_forget();
    langpack_set(code == 5);
    uint32_t a2[2] = {gc, (uint32_t)idx}, g1[1] = {gc}, p1[1] = {app};
    g32_call(g_c, IMG32(0xba7a1), 2, a2);  /* SetJigenLanguageType */
    g32_call(g_c, IMG32(0xbf135), 1, g1);  /* LoadMessageData */
    g32_call(g_c, IMG32(0x9e8dd), 1, p1);  /* App::resetMemoryListType */
    g32_call(g_c, IMG32(0xbf9a5), 1, g1);  /* SettingMessageData */
    g32_call(g_c, IMG32(0xc2081), 1, g1);  /* ReadStoryMessageData */
    font_reset_want = 1;
    g32_log("language: now %d (engine %d, index %d), reloaded at a quiet moment\n", code, eng, idx);
    g_lang_now = code;
}
int proto_redraw(void) {
    lang_apply();
    gaddr font = font_reset();
    if (!g113_paint_scene || !g113_paint_gfx) return 0;
    uint32_t a[2] = {g113_paint_scene, g113_paint_gfx};
    int sm = g_interp_smooth;
    g_interp_smooth = 0;
    if (font) {  /* the emptied cache: a first draw queues the letters, MtxFont::Sync(true) draws them, then the frame */
        enhance113_frame_begin();
        g32_call(g_c, IMG32(0xd1f05), 2, a);
        gl1_discard_frame();
        uint32_t s[2] = {font, 1};
        g32_call(g_c, s_font_sync, 2, s);
    }
    enhance113_frame_begin();
    g32_call(g_c, IMG32(0xd1f05), 2, a);
    g_interp_smooth = sm;
    return 1;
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
int proto_touch_look(void) {
    const gaddr t = (gaddr)g32_call(g_c, IMG32(0x7c340) | 1u, 0, NULL);  /* GetTouchInfo, as 1.2.0 (game.c game_touch_look): the same places */
    return t < 0x1000 ? 0 : (gld8(t + 0x54) ? TOUCHQ_NEW : 0) | (gld8(t + 6) ? TOUCHQ_HELD : 0);
}
void proto_touch_reset(void) {  /* and the field's MenuWidget lets go of the item the finger was on, as in 1.2.0 (src/host/game.c game_touch_reset; MenuWidget::Update 0xe90ec) */
    uint32_t a[2] = {g_env, g_act};
    g32_call(g_c, s_reset_touch, 2, a);
    const gaddr gc = game_class();
    uint32_t w = gc && gld32(gc + 0x166dc) == 3 ? gld32(gc + 0x32c08u + 0xd878) : 0;
    if (w) g32_call(g_c, IMG32(0xe937b), 1, &w);
}
void proto_touch(int action, float x, float y) {
    static int fit_touch;  /* F1 Large: a touch that starts on the fit-box battle UI goes to the game as it is (1.2.0 game.c) */
    if (action == 0 || g_padui_tapping) fit_touch = g_padui_tapping ? rt_bui_large() : gl1_fitbox_hit(x, y);
    { int dw, dh; gl1_window_size(&dw, &dh);
      if (!fit_touch) ws_touch_to_fit(dw, dh, &x, &y);  /* scaling=pixel: the pixel box -> the game's fit box (1.2.0 game.c) */
      else ws_large_to_fit(dw, dh, rt_bui_large_f(), &x, &y); }
    uint32_t a[6] = {g_env, g_act, (uint32_t)action, 0, fbits(x), fbits(y)};
    g32_call(g_c, s_touch, 6, a);
}
