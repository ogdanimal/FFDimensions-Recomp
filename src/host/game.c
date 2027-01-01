#include "game.h"
#ifdef __linux__
#include <pthread.h>  /* plant_race */
#endif
#include "../runtime/wsaxis.h"
#include "../gfx/gl1.h"

#include "../runtime/win32.h"
#include "../runtime/edgeload.h"
#include "../runtime/sheetahead.h"
#include "../runtime/tilefill.h"
#include "../runtime/tilehole.h"
#include "../runtime/runtime.h"
#include "touchq.h"
#include "../runtime/ff.h"
#include "../runtime/placebtn.h"
#include "../runtime/rewards.h"  /* run_hold (script key "run") */
#include "../runtime/saves.h"  /* saves_resume_go */
#include "../runtime/battle_speed.h"
#include "../gfx/gl1.h"
#include "../runtime/fixedrand.h"
#include "overlay.h"
#include "../runtime/testhooks.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#ifndef _WIN32
#include <sys/stat.h>
#endif

#define JAVA(n) "Java_com_square_1enix_android_1googleplay_ffl_1gp_MainActivity_" n

static ctx_t *g_ctx;
static void padui_tap(int action, float x, float y);
static uint64_t g_env, g_act;
static uint64_t g_sym_size, g_sym_init, g_sym_render, g_sym_touch, g_sym_reset_touch;

static uint64_t sym(const char *n) {
    uint64_t a = image_symbol(n);
    if (!a) rt_fatal("symbol %s not found", n);
    return a;
}

static char g_data_dir[1024] = "ffd-data";  /* saves; the app uses a per-user folder (import.c) */
void game_set_data_dir(const char *dir) { snprintf(g_data_dir, sizeof g_data_dir, "%s", dir); }
const char *game_data_dir(void) { return g_data_dir; }

static char g_save_src[1024];
static int g_ngcdump, g_gcdump_f[8];          /* --gcdump (1.1.3 offset probe) */
static const char *g_gcdump_path[8];  /* --save: copied over <data dir>/files/save.bin before the game starts */

static void copy_save(const char *files) {
    char dst[1200];
    snprintf(dst, sizeof dst, "%s/save.bin", files);
    FILE *in = fopen(g_save_src, "rb");
    if (!in) rt_fatal("--save: cannot read %s", g_save_src);
    FILE *out = fopen(dst, "wb");
    if (!out) rt_fatal("--save: cannot write %s", dst);
    char buf[65536];
    size_t n, total = 0;
    while ((n = fread(buf, 1, sizeof buf, in)) > 0) { fwrite(buf, 1, n, out); total += n; }
    fclose(in);
    fclose(out);
    if (total != 260000) rt_log("--save: %s is %zu bytes, not 260000: the game will wipe it\n", g_save_src, total);
    rt_log("--save: %s from %s\n", dst, g_save_src);
}

int game_load(const char *lib, const char *obb, const char *raw_dir) {
    char files[1100], storage[1100];
    snprintf(files, sizeof files, "%s/files", g_data_dir);
    snprintf(storage, sizeof storage, "%s/storage", g_data_dir);
    mkdir(g_data_dir, 0755);
    mkdir(files, 0755);
    mkdir(storage, 0755);
    char err[1500];
    if (saves_check_dir(files, err, sizeof err) != 0)
        rt_error_exit("Final Fantasy Dimensions", "%s\n\nThe game keeps its saves there. Check that the folder exists and that you "
                      "can write to it, then start the game again.", err);
    if (g_save_src[0]) copy_save(files);
    jni_set_paths(files, storage, raw_dir);
    jni_set_obb(obb);
    edge_first = sheetahead_open;
    edge_start(obb);  /* the wide-view edge tables, built in the background (edgeload.h) */
    if (image_load(lib) != 0) return 1;
    jni_init();
    g_ctx = ctx_new();
    ctx_set_current(g_ctx);
    image_run_init_array(g_ctx);
    rt_log("init_array done\n");
    g_env = jni_env();
    g_act = jni_activity();
    g_sym_size = sym(JAVA("sizeChange"));
    g_sym_init = sym(JAVA("init"));
    g_sym_render = sym(JAVA("render"));
    g_sym_touch = sym(JAVA("touch"));
    g_sym_reset_touch = sym(JAVA("resetTouch"));  /* MtxTouchPanel::Clear: a press ended with no release (touchq_cancel) */
    g_hook_log = getenv("FFD_HOOKS") != NULL;
    g_hook_on = g_hook_on || g_hook_log;  /* a script with tags turned it on already */
    rt_interp_init();  /* motion smoothing (src/runtime/interp.c) */
    padui_touch = padui_tap;
    return 0;
}

void game_size(int w, int h) {
    padui_surface(w, h);
    uint64_t a[4] = {g_env, g_act, (uint64_t)(uint32_t)w, (uint64_t)(uint32_t)h};
    guest_call(g_ctx, g_sym_size, 4, a);
}

static void rand_fixed_setup(void);
static void title_apply(void);
static void resume_apply(void);
#ifdef __linux__
static volatile int g_plant;
static void *plant_race(void *u) { (void)u; for (int i = 0; i < 100000; i++) g_plant = g_plant + 1; return NULL; }
#endif
uint64_t game_init(void) {
    rand_fixed_setup();
    if (test_getenv("FFD_TEST_PLANT_UAF")) {  /* memory checks (docs/MEMORY-CHECKS.md): an ASan build must report this read */
        volatile char *volatile q = malloc(48);  /* (the pointer volatile too: clang -O2 drops a malloc / free pair whose address it can follow, and the read with it) */
        memset((char *)q, 7, 48);
        free((void *)q);
        volatile char v = q[5];
        (void)v;
    }
#ifdef __linux__  /* (memcheck.sh is Linux only) */
    if (test_getenv("FFD_TEST_PLANT_RACE")) {  /* the same for ThreadSanitizer: two threads write one int without a lock */
        pthread_t t;
        if (!pthread_create(&t, NULL, plant_race, NULL)) { plant_race(NULL); pthread_join(t, NULL); }
    }
#endif
    uint64_t a[2] = {g_env, g_act};
    return guest_call(g_ctx, g_sym_init, 2, a);
}

static uint64_t font_reset(void);  /* (below) */
static void lang_apply(void);
static void holes_apply(void);
void game_render(void) {
    uint64_t a[2] = {g_env, g_act};
    if (g_fixed_clock) rt_fixed_clock_set_frame((uint64_t)g_hook_frame);
    /* fast-forward past 2x: the game runs at most one logic step per render() (TIMING.md), so call it more often and
     * show only the last picture. Battle speed first: it sets the clock rate (and so k) for this frame */
    rt_battle_speed_frame();
    title_apply();
    resume_apply();
    holes_apply();
    lang_apply();
    font_reset();
    int k = rt_ff_factor();
    /* v0.5.0: with the quantised clock, as many renders as steps are owed (any display rate); else (k + 1) / 2 for a 60 Hz host frame */
    int renders = rt_clock_active() ? (k > 1 ? rt_clock_steps_owed() : 1) : (k + 1) / 2;
    for (int extra = renders - 1; extra > 0; extra--) {
        rt_enhance_frame_begin();
        rt_ff_render_begin();
        padui_frame();
        guest_call(g_ctx, g_sym_render, 2, a);
        rt_interp_render_end();
        rt_ff_render_end();
        gl1_discard_frame();
    }
    rt_enhance_frame_begin();
    rt_ff_render_begin();
    padui_frame();
    guest_call(g_ctx, g_sym_render, 2, a);
    rt_interp_render_end();  /* motion smoothing: the real positions back before anything else reads them */
    rt_ff_render_end();
    padui_draw();
    g_hook_frame++;
    void jni_frame(void), jni_stats_log(int frame);
    jni_frame();  /* JNI local references older than a second are freed (review 3.1) */
    static int stats = -1;
    if (stats < 0) stats = getenv("FFD_JNI_STATS") && *getenv("FFD_JNI_STATS") == '1';
    if (stats && g_hook_frame % 3600 == 0) jni_stats_log((int)g_hook_frame);
}

/* Window focus lost / regained: pause and resume the game's sound like Android's onPause does
 * (GameClass::Suspend -> SoundCtrlClass::Suspend). The host also stops calling render while paused;
 * the game has no catch-up (TIMING.md), so that pauses the game. We call the sound functions directly
 * rather than the pause()/resume() natives: resume() assumes the GL context was lost and re-creates
 * every texture. */
/* W 12-20 (B: SETTINGS-B.md, "draw-only"): the game's draw half alone, MainScene::Paint(scene, gfx), while the settings menu holds the game:
 * no App::run, so no timers, ATB, animation, typing or input; the field / battle draw hooks read the live widescreen, zoom and window
 * settings, so the frame re-lays out. Smoothing is off for it (no blend with nothing to blend towards). 0 = no Paint seen yet */
extern uint64_t g_paint_scene, g_paint_gfx;
#include "../runtime/interp_core.h"
#include "../runtime/font.h"
static uint64_t font_reset(void) {  /* B 12-20: MtxFont::InitGlyphData(App+8's font) empties the glyph cache; the next text uses the new font */
    if (!font_reset_want) return 0;
    font_reset_want = 0;
    uint64_t app = 0, font = 0;
    memcpy(&app, (void *)(uintptr_t)IMG(0x465268), 8);
    if (app) memcpy(&font, (void *)(uintptr_t)(app + 8), 8);
    if (font) guest_call(g_ctx, IMG(0x36eef8), 1, &font);
    rt_log("[font] glyph cache emptied (font %s)\n", font ? "ok" : "not found");
    return font;
}
/* W 12-20 (B SETTINGS-B.md section 4): the language changes live at a quiet moment on the field (nothing open, no message, no blocking
 * event); a request made elsewhere waits for the next one. The reload in the game's own order: the host's answer to getLanguage, the
 * fallback fonts and the Spanish pack, SetJigenLanguageType, LoadMessageData + App::resetMemoryListType, SettingMessageData,
 * ReadStoryMessageData, then the glyph cache (font_reset). Texts already copied (open menus' widgets, names) stay until rebuilt */
static int g_lang_want = -1, g_lang_now = -1;  /* settings codes (0 ja, 1 en, 2 fr, 5 es, 6 zh-Hans, 7 zh-Hant, 8 ko) */
void game_lang_set_boot(int code) { g_lang_now = code; }
void game_lang_request(int code) { g_lang_want = code == g_lang_now ? -1 : code; }
int game_lang_now(void) { return g_lang_want >= 0 ? -2 : g_lang_now; }  /* -2 = waiting for a quiet moment */
static uint64_t rd64g(uint64_t a) { uint64_t v; memcpy(&v, (void *)(uintptr_t)a, 8); return v; }
static int32_t rd32g(uint64_t a) { int32_t v; memcpy(&v, (void *)(uintptr_t)a, 4); return v; }
static uint8_t rd8g(uint64_t a) { return *(const uint8_t *)(uintptr_t)a; }
static int lang_quiet(uint64_t gc) {  /* B's table: rewards.c field_idle + no message + no blocking event */
    uint64_t f = gc + 0x350d0;
    if (rd32g(gc + 0x175f8) != 3 || rd8g(gc + 0x34460) || rd8g(gc + 0x4def0) || rd8g(gc + 0x4d968) || rd8g(gc + 0x4e0c8)) return 0;
    if (rd32g(f + 0xe468) > 0 || rd32g(f + 0xe46c) > 0 || rd32g(f + 0x340) != 0) return 0;
    return field_sync_event(f) == 0;  /* rewards.h: also "no" while a battle starts or has just ended (the field's event lists are gone) */
}
static uint64_t game_gc(void) { uint64_t app = rd64g(IMG(0x465268)); return app ? rd64g(app) : 0; }
/* "Return to title" (the owner, 12-23). The game's own Config row stops the music and starts a fade to the first scene; the change of scene then ends the
 * menu, the save screen and the map (GameClass::EndScene). So it is offered where the game itself can be left: the player can walk, or their own menu is
 * open. A dialog would stay on top of the title (MainFunc runs it before any scene), and a battle is never left like that */
static int g_title_want;
int game_title_state(void) {
    const uint64_t gc = game_gc(), f = gc + 0x350d0;
    const int scene = gc ? rd32g(gc + 0x175f8) : -1;
    if (scene != 3 && scene != 4) return TITLE_NO_GAME;
    if (scene == 4) return TITLE_BATTLE;
    if (rd8g(gc + 0x17618) || rd32g(gc + 0x17600) != 3 || rd8g(gc + 0x17604)) return TITLE_BUSY;  /* a fade, or a scene is about to change */
    if (rd8g(gc + 0x34460))  /* a menu: only the one the player opened (0x30000), not a shop, the name entry or the help of a scene */
        return rd32g(f + 0xc18) == 0x30000 && !rd8g(gc + 0x4def0) && !rd8g(gc + 0x4d968) && !rd8g(gc + 0x4e0c8) ? TITLE_CAN : TITLE_BUSY;
    return lang_quiet(gc) ? TITLE_CAN : TITLE_BUSY;
}
void game_title_request(void) { g_title_want = 1; }
static void title_apply(void) {
    if (!g_title_want) return;
    g_title_want = 0;
    const uint64_t gc = game_gc();
    if (game_title_state() != TITLE_CAN) { rt_log("title: not now\n"); return; }
    uint64_t bgm[3] = {gc + 0xb0, 0, 0}, wipe[4] = {gc, 1, 0, 0};
    guest_call(g_ctx, IMG(0x41a8c0), 3, bgm);   /* SoundCtrlClass::ReserveBGM(0, false) */
    guest_call(g_ctx, IMG(0x3dd0d0), 4, wipe);  /* GameClass::SetWipe(1, 0, 0) */
    rt_log("title: back to the title screen\n");
}
/* limited saving: the answer to "Where you were / Quick Save" is there (saves_resume_pick): slot 16 is read again, then the title's Resume page opens. 1.1.3: limit113_tick */
static void resume_apply(void) {
    const uint64_t gc = saves_resume_go() ? game_gc() : 0;
    if (!gc) return;
    uint64_t slot[2] = {gc, 15}, page[2] = {gc, 3};
    guest_call(g_ctx, IMG(0x3f1db0), 2, slot);  /* GameClass::LoadSaveSlotInfo(15) */
    guest_call(g_ctx, IMG(0x3e1680), 2, page);  /* GameClass::StartSaveScene(3) */
}
/* cave holes (runtime/tilehole.h): the map in memory, before each step of the game, so a map that was just loaded has them from its first full frame on.
 * FieldClass (GameClass + 0x350d0): the sheets of slot 0 and 1 +0xdab0 / +0xdac0, the map's size +0xdc18 / +0xdc1c, its layers +0xdc38, their records
 * +0xdc40 (0x28 bytes each: byte 0 = it is there, +0x10 its cells), as FieldClass::GetUpdateChipIDOfPosition 0x3be308 reads them. 1.1.3: proto_game.c */
static void holes_apply(void) {
    const uint64_t gc = game_gc(), f = gc + 0x350d0;
    if (!gc || rd32g(gc + 0x175f8) != 3 || !tilefill_on()) return;
    const int set[2] = {rd32g(f + 0xdab0), rd32g(f + 0xdac0)}, w = rd32g(f + 0xdc18), h = rd32g(f + 0xdc1c), n = rd32g(f + 0xdc38);
    const uint64_t rec = rd64g(f + 0xdc40);
    uint8_t *cells[16];
    if ((!tilehole_set(set[0]) && !tilehole_set(set[1])) || !rec || w < 1 || h < 1 || w > 1024 || h > 1024 || n < 1 || n > 16) return;
    for (int i = 0; i < n; i++) cells[i] = rd8g(rec + 0x28u * (uint64_t)i) ? (uint8_t *)(uintptr_t)rd64g(rec + 0x28u * (uint64_t)i + 0x10) : NULL;
    const int k = tilehole_map(w, h, n, cells, set);
    if (k) rt_log("tilefill: map %d:%d, %d cave hole%s filled\n", rd32g(gc + 0x19fe0), rd32g(f + 0xdc10), k, k == 1 ? "" : "s");
}
int game_bgm(void) { uint64_t gc = game_gc(); return gc ? rd32g(gc + 0xb0 + 0x54) : -1; }  /* B: SoundCtrlClass (GameClass+0xb0) +0x54 = the BGM id */
int game_se_level(void) { uint64_t gc = game_gc(); return gc ? rd32g(gc + 0xb0 + 0x48) : 100; }  /* B 12-23: SoundCtrlClass +0x48 (BGM +0x44) */
int game_chiptune(void) { uint64_t gc = game_gc(); return gc && rd32g(gc + 0x1a144) == 1; }
void game_sound_update(void) { uint64_t gc = game_gc(); if (gc) { uint64_t a = gc + 0xb0; guest_call(g_ctx, IMG(0x41a190), 1, &a); } }  /* SoundCtrlClass::Update */
int game_scene(void) { uint64_t app = rd64g(IMG(0x465268)), gc = app ? rd64g(app) : 0; return gc ? rd32g(gc + 0x175f8) : -1; }  /* 3 field, 4 battle */
int game_battle_state(void) {  /* B 12-20 (SETTINGS-B.md "Battle messages and a clean moment"): 2 waiting for a command, 1 no message, 0 */
    uint64_t app = rd64g(IMG(0x465268)), gc = app ? rd64g(app) : 0, b = gc + 0x44d80;
    if (!gc || rd32g(gc + 0x175f8) != 4) return 0;
    if (rd8g(b + 0x7c6c) || rd8g(b + 0x7d78)) return 0;
    return rd32g(b + 0x6de8) == 2 && rd32g(b + 0x6dfc) == 2 && rd8g(b + 0x6e0c) && rd8g(b + 0x6e0d) && !rd8g(b + 0x7c4c) && rd32g(b + 0x7df4) == 0 ? 2 : 1;
}
void rt_enhance_recompute(void);
static void quiet_test(void) {  /* tests, FFD_TEST_QUIET: 1 = on every field frame field_sync_event against the game's own function (asked only while the
                                 * lists are there); "old" = the game's function always once a map was there, as before 12-22 (crashes on the first field frame after a battle) */
    static const char *t; static int init, last = -9; static long n, none, bad, had;
    if (!init) { init = 1; t = test_getenv("FFD_TEST_QUIET"); }
    uint64_t gc = t ? game_gc() : 0, f = gc + 0x350d0;
    if (!gc || rd32g(gc + 0x175f8) != 3 || !rd32g(f + 0xf3f8)) return;  /* (no common events yet: the first load) */
    int r = field_sync_event(f), old = *t == 'o';
    if (r != last) fprintf(stderr, "quiet test: frame %d mode %#x: %d\n", g_hook_frame, rd32g(f + 0xc18), r);
    last = r; n++; none += r < 0; had += r >= 0;
    if (r >= 0 || (old && had)) { uint64_t a = f; bad += ((int)guest_call(g_ctx, IMG(0x3d051c), 1, &a) != 0) != (r == 1); }
    if (n % 500 == 0 || bad) fprintf(stderr, "quiet test: %ld field frames, %ld without lists, %ld wrong\n", n, none, bad);
}
static void lang_apply(void) {
    quiet_test();
    const char *at = test_getenv("FFD_TEST_LANG_AT");  /* tests: "FRAME:CODE:COUNT": from FRAME on, every 8th frame for COUNT frames, ask for CODE and then
                                                          * for English in turn (as the settings row does): a reload wherever the game is "quiet" */
    int tf, tc, tn = 1;
    if (at && sscanf(at, "%d:%d:%d", &tf, &tc, &tn) >= 2 && g_hook_frame >= tf && g_hook_frame < tf + tn && (g_hook_frame - tf) % 8 == 0)
        game_lang_request(((g_hook_frame - tf) / 8) % 2 ? 1 : tc);
    if (g_lang_want < 0) return;
    uint64_t app = rd64g(IMG(0x465268)), gc = app ? rd64g(app) : 0;
    if (!gc || !lang_quiet(gc)) return;
    int code = g_lang_want, eng = code == 5 ? 1 : code;  /* Spanish = English in the engine + the pack */
    int idx = eng == 6 ? 3 : eng == 7 ? 4 : eng == 8 ? 5 : eng;
    g_lang_want = -1;
    jni_set_language(eng);
    font_forget();
    langpack_set(code == 5);
    rt_enhance_recompute();
    uint64_t a2[2] = {gc, (uint64_t)idx};
    guest_call(g_ctx, IMG(0x3d67c4), 2, a2);                /* SetJigenLanguageType */
    guest_call(g_ctx, IMG(0x3dcc58), 1, &gc);               /* LoadMessageData */
    guest_call(g_ctx, IMG(0x376630), 1, &app);              /* App::resetMemoryListType (LoadMessageData leaves list 3 pushed) */
    guest_call(g_ctx, IMG(0x3dd5bc), 1, &gc);               /* SettingMessageData */
    guest_call(g_ctx, IMG(0x3e07d4), 1, &gc);               /* ReadStoryMessageData */
    font_reset_want = 1;
    rt_log("language: now %d (engine %d, index %d), reloaded at a quiet moment\n", code, eng, idx);
    g_lang_now = code;
}
int game_redraw(void) {
    lang_apply();
    uint64_t font = font_reset();
    if (!g_paint_scene || !g_paint_gfx) return 0;
    uint64_t a[2] = {g_paint_scene, g_paint_gfx};
    int sm = g_interp_smooth;
    g_interp_smooth = 0;
    if (font) {  /* the emptied cache: a first draw queues the letters, MtxFont::Sync(true) (0x36fa58, TEXT.md) draws them, then the frame */
        rt_enhance_frame_begin();
        guest_call(g_ctx, IMG(0x3f69bc), 2, a);
        gl1_discard_frame();
        uint64_t s[2] = {font, 1};
        guest_call(g_ctx, IMG(0x36fa58), 2, s);
    }
    rt_enhance_frame_begin();
    guest_call(g_ctx, IMG(0x3f69bc), 2, a);
    g_interp_smooth = sm;
    return 1;
}

void game_suspend(void) { guest_call(g_ctx, IMG(0x419f3c), 0, NULL); rt_log("suspend (sound paused)\n"); }
void game_resume(void) { guest_call(g_ctx, IMG(0x419f7c), 0, NULL); rt_log("resume (sound resumed)\n"); }

void game_back(void) { jni_press_back(); }

static int g_padui_tapping;
static void padui_tap(int action, float x, float y) { g_padui_tapping = 1; game_touch(action, 0, x, y); g_padui_tapping = 0; }

int rt_bui_large(void);  /* enhance.c */
float rt_bui_large_f(void);
int game_touch_look(void) {
    const uint64_t t = guest_call(g_ctx, IMG(0x37ff24), 0, NULL);  /* GetTouchInfo: the panel, + 0x3c in the view (none yet: a very small number) */
    if (t < 0x1000) return 0;
    const uint8_t *const p = (const uint8_t *)(uintptr_t)t;
    return (p[0x54] ? TOUCHQ_NEW : 0) | (p[6] ? TOUCHQ_HELD : 0);
}
/* resetTouch clears the panel only. The field's MenuWidget (FieldClass +0xfbd8: the slide pad, the Menu button) keeps the item the finger was on until a release, and with one it
 * takes no new press (MenuWidget::Update 0x4134a4): the first slide after the two-finger hold did not walk (M 12-31). So its ResetActiveItem too, as the game does it itself when
 * the field begins (ModeInit): it lets the item go, with no release, so no A key */
void game_touch_reset(void) {
    uint64_t a[2] = {g_env, g_act};
    guest_call(g_ctx, g_sym_reset_touch, 2, a);
    const uint64_t gc = game_gc();
    uint64_t w = gc && *(const int *)(uintptr_t)(gc + 0x175f8) == 3 ? *(const uint64_t *)(uintptr_t)(gc + 0x350d0 + 0xfbd8) : 0;  /* scene 3 = the field */
    if (w) guest_call(g_ctx, IMG(0x413884), 1, &w);
}
void game_touch(int action, int id, float x, float y) {
    uint64_t a[4] = {g_env, g_act, (uint64_t)(uint32_t)action, (uint64_t)(uint32_t)id};
    g_ctx->v[0].d[0] = g_ctx->v[0].d[1] = 0;
    g_ctx->v[1].d[0] = g_ctx->v[1].d[1] = 0;
    /* F1 "Battle window size: Large" (owner 12-18): a touch that starts on the battle UI drawn in the fit box (gl1_fitbox_hit; padui's own
     * taps are mapped through that box already) goes to the game as it is, for the whole touch */
    static int fit_touch;
    if (action == 0 || g_padui_tapping) fit_touch = g_padui_tapping ? rt_bui_large() : gl1_fitbox_hit(x, y);
    { int dw, dh; gl1_window_size(&dw, &dh);
      if (!fit_touch) ws_touch_to_fit(dw, dh, &x, &y);  /* scaling=pixel: the pixel box -> the game's fit box */
      else ws_large_to_fit(dw, dh, rt_bui_large_f(), &x, &y); }  /* Large's margin: its box -> the fit box */
    g_ctx->v[0].f[0] = x;
    g_ctx->v[1].f[0] = rt_battle_tap_y(y);  /* controller UI: the battlefield is drawn higher (owner 12-08) */
    guest_call(g_ctx, g_sym_touch, 4, a);
}

/* ------------------------------------------------------------------ audio */
#include "../runtime/audio.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static FILE *g_wav;
static uint64_t g_wav_frames;

static void wav_header(FILE *f, uint64_t frames) {
    uint32_t data = (uint32_t)(frames * 4), rate = AUDIO_RATE, byte_rate = AUDIO_RATE * 4;
    uint32_t riff = 36 + data, fmt_len = 16;
    uint16_t pcm = 1, ch = 2, align = 4, bits = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
    fwrite(&fmt_len, 4, 1, f); fwrite(&pcm, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&rate, 4, 1, f);
    fwrite(&byte_rate, 4, 1, f); fwrite(&align, 2, 1, f); fwrite(&bits, 2, 1, f);
    fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f);
}

const int16_t *game_audio_pull(int frames) {
    static int16_t *buf;
    static int cap;
    if (frames > cap) { buf = realloc(buf, (size_t)frames * 4); cap = frames; }
    audio_mix(buf, frames);
    if (g_wav) { fwrite(buf, 4, (size_t)frames, g_wav); g_wav_frames += (uint64_t)frames; }
    return buf;
}

void game_audio_by_clock(void) {
    static uint64_t t0, done;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    uint64_t ns = (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
    if (!t0) t0 = ns;
    uint64_t want = (ns - t0) * AUDIO_RATE / 1000000000ull;
    while (done < want) {
        int n = want - done > 4800 ? 4800 : (int)(want - done);
        game_audio_pull(n);
        done += (uint64_t)n;
    }
}

void game_audio_close(void) {
    if (!g_wav) return;
    fseek(g_wav, 0, SEEK_SET);
    wav_header(g_wav, g_wav_frames);
    fclose(g_wav);
    g_wav = NULL;
    rt_log("wav: %llu frames (%.2f s)\n", (unsigned long long)g_wav_frames, (double)g_wav_frames / AUDIO_RATE);
}

/* ------------------------------------------------------------------ keys */
#include <string.h>

int (*game_key_host)(const char *name, int down);

/* script key names -> PB_* buttons (padui.c); "confirm" = A. "back" stays the Android back key (game_back). */
static int key_button_of(const char *name) {
    static const char *names[PB_COUNT] = {"up", "down", "left", "right", "a", "b", "x", "l", "r", "start", "y"};
    if (!strcmp(name, "confirm")) return PB_A;
    for (int i = 0; i < PB_COUNT; i++) if (!strcmp(name, names[i])) return i;
    return -1;
}

/* step 6h: "stick2-up" etc. = the right stick held fully (world-map viewer pan) */
static int stick2_dir(const char *name) {
    static const char *names[4] = {"stick2-up", "stick2-down", "stick2-left", "stick2-right"};
    for (int i = 0; i < 4; i++) if (!strcmp(name, names[i])) return i;
    return -1;
}

int game_key_known(const char *name) {
    if (!strncmp(name, "gp-", 3) && key_button_of(name + 3) >= 0) return 1;  /* "gp-b": the button as a gamepad press (not a script / keyboard one) */
    return stick2_dir(name) >= 0 || key_button_of(name) >= 0 || !strcmp(name, "back") || !strcmp(name, "ff") || !strcmp(name, "run") || (game_key_host && game_key_host(name, -1));
}

void game_key(const char *name, int down) {
    if (game_key_host && game_key_host(name, down)) return;
    if (stick2_dir(name) >= 0) { padui_stick2_key(stick2_dir(name), down); return; }
    if (!strncmp(name, "gp-", 3) && key_button_of(name + 3) >= 0) { padui_button(KEYS_GAMEPAD, key_button_of(name + 3), down); return; }
    int b = key_button_of(name);
    if (b >= 0) { placebtn_script(b, down); padui_button(KEYS_SCRIPT, b, down); }
    else if (!strcmp(name, "ff")) rt_ff_hold(down);  /* fast-forward held (Tab / right trigger in the window host) */
    else if (!strcmp(name, "run")) run_hold(RUN_SCRIPT, down > 0);  /* hold to run (Shift / left trigger in the window host) */
    else if (!strcmp(name, "back") && down) game_back();
}

/* ------------------------------------------------------------------ test script */
#include "../gfx/gl1.h"

enum { EV_SHOT, EV_TOUCH, EV_BACK, EV_KEY, EV_GOTO, EV_FIELD_MODE, EV_NAME_ENTRY, EV_BATTLE, EV_MAP, EV_FLAG, EV_RESIZE, EV_FPOKE, EV_BTLWIN, EV_BPOKE };
/* Script times are frame numbers, or `tag+N` = N frames after a debug-hook tag first fired (src/runtime/hooks.c:
 * map<id> when map <id> loads, op<hh> when an event line with opcode hh runs, name when name entry opens).
 * Tags follow the game rather than the clock: logic is wall-clock paced, so frame numbers drift between runs. */
typedef struct { int frame, kind, action, tag; float x, y; char path[256]; } script_ev_t;  /* EV_KEY: path = key name, action = down */
static script_ev_t g_ev[16384];
static struct { char name[32]; int fired; } g_tags[64];  /* fired = frame + 1, 0 = not yet */
static int g_ntags, g_cur_tag = -1;
typedef struct { int n0, period, n1, start_tag, stop_tag, down; float x, y; } autotap_t;
static autotap_t g_auto[8];
static int g_nauto;

/* A tag fires the first time; `name#k` fires the k-th time `name` is marked (scene3#2 = back on the field after
 * the first battle). */
static struct { char name[32]; int n; } g_marks[64];
static int g_nmarks;

static void tag_fired(const char *t) {
    int k = 0;
    while (k < g_nmarks && strcmp(g_marks[k].name, t)) k++;
    if (k == g_nmarks && g_nmarks < 64) snprintf(g_marks[g_nmarks++].name, sizeof g_marks[0].name, "%s", t);
    int count = k < 64 ? ++g_marks[k].n : 1;
    size_t tl = strlen(t);
    for (int i = 0; i < g_ntags; i++) {
        const char *n = g_tags[i].name;
        int want = 1;
        if (strncmp(n, t, tl) || (n[tl] && n[tl] != '#')) continue;
        if (n[tl] == '#') want = atoi(n + tl + 1);
        if (!g_tags[i].fired && count == want) {
            g_tags[i].fired = g_hook_frame + 1;
            rt_log("script: tag %s at frame %d\n", n, g_hook_frame);
        }
    }
}

/* "tag+N:rest" -> current tag set, returns "N:rest"; a plain number leaves no tag */
static const char *parse_tag(const char *val) {
    g_cur_tag = -1;
    if (!val || !((val[0] >= 'a' && val[0] <= 'z') || (val[0] >= 'A' && val[0] <= 'Z'))) return val;
    const char *plus = strchr(val, '+');
    if (!plus || plus - val >= 32) rt_fatal("script time %s: use N or tag+N", val);
    char name[32];
    snprintf(name, sizeof name, "%.*s", (int)(plus - val), val);
    for (int i = 0; i < g_ntags; i++) if (!strcmp(g_tags[i].name, name)) g_cur_tag = i;
    if (g_cur_tag < 0) {
        if (g_ntags == 64) rt_fatal("too many script tags");
        snprintf(g_tags[g_ntags].name, sizeof g_tags[0].name, "%s", name);
        g_cur_tag = g_ntags++;
    }
    g_hook_mark = tag_fired;
    g_hook_on = 1;
    return plus + 1;
}
static int g_nev, g_last, g_keys_until = -1;

static void add_ev(script_ev_t e) {
    e.tag = g_cur_tag;
    if (g_nev < (int)(sizeof g_ev / sizeof g_ev[0])) g_ev[g_nev++] = e;
    if (e.tag < 0 && e.frame > g_last) g_last = e.frame;
}

/* --force-rand FRAME:MAXSEQ (test only, TRIGGERS.md B21.9 item 2): from host frame FRAME, force the three consecutive GameClass::Rand calls (0x3ec754; n is read from the
 * stack of the rand() wrapper it calls) that make enemy 294 / 297 pick magic 450 and then the normal magic attack: Rand(101) in 61..100, then Rand(40) in 31..39, then
 * Rand(101) in 0..20. Stops after MAXSEQ complete sequences. Recompiled flavour only (the ref flavour's shim has no guest registers). Off by default. */
extern int (*g_rand_force)(ctx_t *c, uint32_t *out);
static int g_fr_from = -1, g_fr_max, g_fr_done, g_fr_state;
static int g_fb_from = -1, g_fb_done;  /* --force-back */
/* FFD_RAND_FIXED=1 (test only, src/runtime/fixedrand.h): every GameClass::Rand(n) returns the shared fixed sequence (1.1.3: FFD113_RAND_FIXED). */
static int g_rand_fixed;
static uint32_t g_rand_fixed_state = 1, g_rand_fixed_calls;
static int force_rand(ctx_t *c, uint32_t *out);
static void rand_fixed_setup(void) {
    if (!rt_rand_fixed_on("FFD_RAND_FIXED")) return;
    g_rand_fixed = 1;
    g_rand_force = force_rand;
    rt_log("rand-fixed: on (GameClass::Rand = fixed LCG)\n");
}
static int force_rand(ctx_t *c, uint32_t *out) {
    if (g_rand_fixed) {  /* n from the rand() wrapper's frame, as below; a rand() not called from GameClass::Rand keeps the BSD value */
        uint32_t n = 0;
        for (int off = 0; off < 0x100 && !n; off += 8)
            if (*(uint64_t *)(uintptr_t)(c->sp + off) == IMG(0x3ec76c)) n = *(uint32_t *)(uintptr_t)(c->sp + off + 8);
        if (!n) return 0;
        *out = rt_rand_fixed_next(&g_rand_fixed_state, (int32_t)n);
        if (getenv("FFD_RAND_LOG")) rt_log("rand-fixed %u: Rand(%u) -> %u frame %d\n", ++g_rand_fixed_calls, n, *out, g_hook_frame);
        return 1;
    }
    if (g_fb_from >= 0 && g_hook_frame >= g_fb_from && g_fb_done < 2) {  /* --force-back: the two Rand(256) of the battle start roll (BattleClass 0x499d0c) -> 255 = back attack */
        uint32_t n = 0;
        for (int off = 0; off < 0x100 && !n; off += 8)
            if (*(uint64_t *)(uintptr_t)(c->sp + off) == IMG(0x3ec76c)) n = *(uint32_t *)(uintptr_t)(c->sp + off + 8);
        if (n != 256) return 0;
        *out = 255;
        g_fb_done++;
        rt_log("force-back: Rand(256) -> 255 (%d of 2) at frame %d\n", g_fb_done, g_hook_frame);
        return 1;
    }
    if (g_fr_from < 0 || g_hook_frame < g_fr_from || g_fr_done >= g_fr_max) return 0;
    /* GameClass::Rand(this, n) calls a wrapper (f_380768, 0x40-byte frame) that calls rand(): find Rand's return address (0x3ec76c) in the
     * wrapper's frame; the wrapper saved Rand's w19 (= n) in the next slot. */
    uint32_t n = 0;
    for (int off = 0; off < 0x100 && !n; off += 8)
        if (*(uint64_t *)(uintptr_t)(c->sp + off) == IMG(0x3ec76c)) n = *(uint32_t *)(uintptr_t)(c->sp + off + 8);
    if (!n) return 0;
    static const struct { uint32_t n, lo, hi; } step[3] = {{101, 61, 100}, {40, 31, 39}, {101, 0, 20}};
    static int last_f;
    if (g_fr_state && g_hook_frame - last_f > (g_fr_state == 2 ? 600 : 2)) g_fr_state = 0;  /* steps 0 and 1 come within one battle tick (other Rand calls, e.g. Rand(9), between); script 450 runs when the cast starts */
    if (n != step[g_fr_state].n) return 0;
    last_f = g_hook_frame;
    *out = step[g_fr_state].lo + (uint32_t)(g_fr_done * 3 + g_fr_state) % (step[g_fr_state].hi - step[g_fr_state].lo + 1);
    rt_log("force-rand: Rand(%u) -> %u (step %d, sequence %d) at frame %d\n", n, *out, g_fr_state, g_fr_done, g_hook_frame);
    if (++g_fr_state == 3) { g_fr_state = 0; g_fr_done++; }
    return 1;
}

static int g_glyph_sheet;   /* --glyph-sheet N:file.png: draw the controller glyph sheet as a host overlay and shoot it at frame N */
static int g_overlay_test;  /* --overlay-test N: draw N host overlay images every frame (default 0 = off) */

int game_script_option(const char *opt, const char *val) {
    if (!val) return 0;
    script_ev_t e = {0};
    if (!strcmp(opt, "--overlay-test")) {
        g_overlay_test = atoi(val);
        return 1;
    }
    if (!strcmp(opt, "--glyph-sheet")) {
        if (sscanf(val, "%d:%255s", &e.frame, e.path) != 2) rt_fatal("--glyph-sheet N:file.png");
        e.kind = EV_SHOT;
        add_ev(e);
        g_glyph_sheet = 1;
        return 1;
    }
    if (!strcmp(opt, "--pad-style")) {  /* xbox|playstation|nintendo|keyboard: the pad type scripted keys look like (controller UI glyphs, auto) */
        static const char *const n[4] = {"xbox", "playstation", "nintendo", "keyboard"};
        int i = 0;
        while (i < 4 && strcmp(val, n[i])) i++;
        if (i == 4) rt_fatal("--pad-style xbox|playstation|nintendo|keyboard");
        ctrlui_set_pad_type(i);
        return 1;
    }
    if (!strcmp(opt, "--save")) {
        snprintf(g_save_src, sizeof g_save_src, "%s", val);
        return 1;
    }
    if (!strcmp(opt, "--keys-until")) {  /* TAG: once it fires, key events timed from frames or earlier tags are dropped */
        char tmp[40];
        snprintf(tmp, sizeof tmp, "%s+0", val);
        parse_tag(tmp);
        g_keys_until = g_cur_tag;
        return 1;
    }
    if (strcmp(opt, "--wav")) val = parse_tag(val);
    if (!strcmp(opt, "--wav")) {
        if (!(g_wav = fopen(val, "wb"))) rt_fatal("--wav: cannot write %s", val);
        wav_header(g_wav, 0);
        return 1;
    }
    if (!strcmp(opt, "--resize")) {  /* N:WxH = TEST: change the surface size at frame N (headless; what the window host does on a resize) */
        int w = 0, h = 0;
        if (sscanf(val, "%d:%dx%d", &e.frame, &w, &h) != 3 || w < 16 || h < 16) rt_fatal("--resize N:WxH");
        e.kind = EV_RESIZE;
        e.x = (float)w;
        e.y = (float)h;
        add_ev(e);
        return 1;
    }
    if (!strcmp(opt, "--shot")) {
        if (sscanf(val, "%d:%255s", &e.frame, e.path) != 2) rt_fatal("--shot N:file.png");
        e.kind = EV_SHOT;
        add_ev(e);
        return 1;
    }
    if (!strcmp(opt, "--tap")) {
        if (sscanf(val, "%d:%f:%f", &e.frame, &e.x, &e.y) != 3) rt_fatal("--tap N:x:y");
        e.kind = EV_TOUCH;
        e.action = 0;
        add_ev(e);
        e.frame += 4;
        e.action = 2;
        add_ev(e);
        return 1;
    }
    if (!strcmp(opt, "--back")) {
        e.frame = atoi(val);
        e.kind = EV_BACK;
        add_ev(e);
        return 1;
    }
    if (!strcmp(opt, "--key")) {  /* N:name:len = hold key `name` for len frames */
        int len = 0;
        if (sscanf(val, "%d:%63[^:]:%d", &e.frame, e.path, &len) != 3 || len < 1) rt_fatal("--key N:name:len (len >= 1)");
        if (!game_key_known(e.path)) rt_fatal("--key: unknown key %s (up, down, left, right, a/confirm, b, x, l, r, start, back%s)", e.path,
                                              game_key_host ? ", or the host's pad-* names" : "");
        e.kind = EV_KEY;
        e.action = 1;
        add_ev(e);
        e.frame += len;
        e.action = 0;
        add_ev(e);
        return 1;
    }
    if (!strcmp(opt, "--goto")) {  /* N:x:y = walk to field tile (x, y) with the script's d-pad (needs the player hook) */
        if (sscanf(val, "%d:%f:%f", &e.frame, &e.x, &e.y) != 3) rt_fatal("--goto N:x:y");
        e.kind = EV_GOTO;
        add_ev(e);
        return 1;
    }
    if (!strcmp(opt, "--field-mode")) {  /* N:mode = FieldClass::SetNextMode(mode), a TEST shortcut (STATE.md: 0x30007 world
                                            map viewer, 0x30000 menu, 0x30005 save) */
        if (sscanf(val, "%d:%i", &e.frame, &e.action) != 2) rt_fatal("--field-mode N:mode");
        e.kind = EV_FIELD_MODE;
        add_ev(e);
        return 1;
    }
    if (!strcmp(opt, "--name-entry")) {  /* N:member = the event's NAME_INPUT: SetMenuNameInput(60, 20, member, 0) and field
                                            mode 0x30003, a TEST shortcut to the name entry screen */
        e.x = 60; e.y = 20;  /* (or N:member:description:default, text numbers of the loaded scenario) */
        if (sscanf(val, "%d:%i:%f:%f", &e.frame, &e.action, &e.x, &e.y) < 2) rt_fatal("--name-entry N:member[:text:default]");
        e.kind = EV_NAME_ENTRY;
        add_ev(e);
        return 1;
    }
    if (!strcmp(opt, "--battle")) {  /* N:formation = TEST shortcut: start a battle with this formation id from the field (STATE.md "Battle (from the field)";
                                        the same four calls ScriptEncount makes, so it works in the ref flavour too) */
        if (sscanf(val, "%d:%i", &e.frame, &e.action) != 2) rt_fatal("--battle N:formation");
        e.kind = EV_BATTLE;
        add_ev(e);
        return 1;
    }
    if (!strcmp(opt, "--map")) {  /* N:id:x:y:dir = TEST shortcut (fixtures only): FieldClass::SetMapChange(map id, x, y, dir) from the field.
                                      The player lands at the map's entrance, not at x,y (docs/SAVEEDIT.md has the way to an exact cell) */
        int v[5] = {0, 0, 0, 0, -1};
        if (sscanf(val, "%d:%i:%i:%i:%i:%i", &e.frame, &v[0], &v[1], &v[2], &v[3], &v[4]) < 2) rt_fatal("--map N:id[:x:y:dir[:scenario]]");
        e.kind = EV_MAP;
        e.action = v[0];
        e.x = (float)v[1]; e.y = (float)v[2]; e.path[0] = (char)v[3];
        e.path[1] = (char)(v[4] + 1);  /* scenario + 1; 0 = none (B21.4 B: var5[3] = N, then SetMapChangeLoad) */
        add_ev(e);
        return 1;
    }
    if (!strcmp(opt, "--fpoke")) {  /* N:offset:size:value = TEST: write 1/4 bytes into the FieldClass object (timer / money window / minimap flags for the widescreen checks) */
        int v[3] = {0, 1, 0};
        if (sscanf(val, "%d:%i:%i:%i", &e.frame, &v[0], &v[1], &v[2]) != 4) rt_fatal("--fpoke N:offset:size:value");
        e.kind = EV_FPOKE;
        e.x = (float)v[0]; e.y = (float)v[1]; e.action = v[2];
        add_ev(e);
        return 1;
    }
    if (!strcmp(opt, "--bpoke")) {  /* N:offset:size:value = TEST (Fable 2.2): write 1/2/4 bytes into the BattleClass object (GameClass+0x44d80), in a battle */
        int v[3] = {0, 4, 0};
        if (sscanf(val, "%d:%i:%i:%i", &e.frame, &v[0], &v[1], &v[2]) != 4) rt_fatal("--bpoke N:offset:size:value");
        e.kind = EV_BPOKE;
        e.x = (float)v[0]; e.y = (float)v[1]; e.action = v[2];
        add_ev(e);
        return 1;
    }
    if (!strcmp(opt, "--bpeek")) {  /* N:offset = TEST (12-12): log the 32-bit word at BattleClass+offset, in a battle (an EV_BPOKE with size 0) */
        int off = 0;
        if (sscanf(val, "%d:%i", &e.frame, &off) != 2) rt_fatal("--bpeek N:offset");
        e.kind = EV_BPOKE;
        e.x = (float)off; e.y = 0; e.action = 0;
        add_ev(e);
        return 1;
    }
    if (!strcmp(opt, "--btl-win")) {  /* N (or tag+N) = TEST: B32 Q46's scripted win, status +0xb4 |= 0x40 (K.O.) on every enemy battler slot (BattleClass+0x1a8 + i*0x840, +0x14 != 0) */
        e.kind = EV_BTLWIN;
        e.frame = atoi(val);
        e.action = strchr(val, ':') ? atoi(strchr(val, ':') + 1) : 0;  /* FRAME:1 = the natural variant (HP 1 + Auto), the one that reaches the result screens */
        add_ev(e);
        return 1;
    }
    if (!strcmp(opt, "--flag") || !strcmp(opt, "--var")) {  /* N:type:index:value = TEST shortcut: FieldClass::SetFlag (one bit) / SetVariable(type, index, value) from
                                                              the field (flag0[3] = 1 starts common event 265, the debug menu; guest_call only, so the ref flavour has it too) */
        int v[3] = {0, 0, 0};
        if (sscanf(val, "%d:%i:%i:%i", &e.frame, &v[0], &v[1], &v[2]) != 4) rt_fatal("--flag/--var N:type:index:value");
        e.kind = EV_FLAG;
        e.x = (float)v[0]; e.y = (float)v[1]; e.action = v[2]; e.path[0] = (char)(opt[2] == 'v');
        add_ev(e);
        return 1;
    }
    if (!strcmp(opt, "--force-back")) {  /* FRAME (test only): the next battle start from FRAME is a back attack (see force_rand) */
        g_fb_from = atoi(val);
        g_rand_force = force_rand;
        return 1;
    }
    if (!strcmp(opt, "--force-rand")) {  /* FRAME:MAXSEQ, see force_rand above */
        if (sscanf(val, "%d:%d", &g_fr_from, &g_fr_max) != 2) rt_fatal("--force-rand FRAME:MAXSEQ");
        g_rand_force = force_rand;
        return 1;
    }
    if (!strcmp(opt, "--gcdump")) {  /* N:file = TEST (1.1.3 offset probe, docs/V113-PROTO.md): write 0x80000 bytes of GameClass after render N */
        static char paths[8][512];
        if (g_ngcdump == 8 || sscanf(val, "%d:%511s", &g_gcdump_f[g_ngcdump], paths[g_ngcdump]) != 2) rt_fatal("--gcdump N:file (up to 8)");
        g_gcdump_path[g_ngcdump] = paths[g_ngcdump];
        g_ngcdump++;
        return 1;
    }
    if (!strcmp(opt, "--autotap")) {  /* a held tap every `period` frames from n0 to n1 (paging text) */
        int n0, period, n1 = 0, start_tag = g_cur_tag;
        char end[32] = "";
        if (sscanf(val, "%d:%d:%f:%f:%31s", &n0, &period, &e.x, &e.y, end) != 5 || period < 8)
            rt_fatal("--autotap N0:period:x:y:END (period >= 8; END = frame, or a tag to stop at)");
        int stop_tag = -1;
        if ((end[0] >= 'a' && end[0] <= 'z') || (end[0] >= 'A' && end[0] <= 'Z')) {
            char tmp[40];
            snprintf(tmp, sizeof tmp, "%s+0", end);
            parse_tag(tmp);
            stop_tag = g_cur_tag;
            n1 = 1 << 30;
        } else n1 = atoi(end);
        if (g_nauto == 8) rt_fatal("too many --autotap");
        g_auto[g_nauto++] = (autotap_t){n0, period, n1, start_tag, stop_tag, 0, e.x, e.y};
        return 1;
    }
    if (!strcmp(opt, "--drag")) {
        float x0, y0, x1, y1;
        int len, hold = 4;  /* optional 7th field: frames to keep the finger at (x1, y1) before the up */
        int n = sscanf(val, "%d:%f:%f:%f:%f:%d:%d", &e.frame, &x0, &y0, &x1, &y1, &len, &hold);
        if (n < 6 || len < 1 || hold < 1) rt_fatal("--drag N:x0:y0:x1:y1:len[:hold]");
        e.kind = EV_TOUCH;
        int f0 = e.frame;
        for (int i = 0; i <= len; i++) {
            e.frame = f0 + i;
            e.action = i == 0 ? 0 : 1;
            e.x = x0 + (x1 - x0) * i / len;
            e.y = y0 + (y1 - y0) * i / len;
            add_ev(e);
        }
        e.frame = f0 + len + hold;
        e.action = 2;
        add_ev(e);
        return 1;
    }
    return 0;
}

/* --goto: hold one direction at a time toward the target tile (x first, then y; the other axis when a step makes
 * no progress for 45 field frames); paused outside the field (battles). Tags goto, goto#2, ... fire on arrival, and
 * also when it gives up (both axes blocked). */
static struct { int on, x, y, dir, axis, still, switched, lx, ly, loads; } g_goto = {.dir = -1};
static const char *k_dir_name[4] = {"up", "down", "left", "right"};

static void goto_hold(int dir) {
    if (dir == g_goto.dir) return;
    if (g_goto.dir >= 0) game_key(k_dir_name[g_goto.dir], 0);
    if (dir >= 0) game_key(k_dir_name[dir], 1);
    g_goto.dir = dir;
}

static void goto_end(const char *what, int f) {
    goto_hold(-1);
    g_goto.on = 0;
    rt_log("script: goto (%d, %d) %s at (%d, %d), frame %d\n", g_goto.x, g_goto.y, what, g_player_pos[1], g_player_pos[2], f);
    if (g_hook_mark) g_hook_mark("goto");
}

static void goto_step(int f) {
    if (!g_goto.on) return;
    if (padui_scene() != 3 || g_player_pos[1] < 0) { goto_hold(-1); g_goto.still = 0; return; }
    int x = g_player_pos[1], y = g_player_pos[2];
    if (g_map_loads != g_goto.loads) { goto_end("ended by a map change", f); return; }
    if (x == g_goto.x && y == g_goto.y) { goto_end("reached", f); return; }
    if (x != g_goto.lx || y != g_goto.ly) { g_goto.still = 0; g_goto.switched = 0; g_goto.lx = x; g_goto.ly = y; }
    else if (++g_goto.still >= 45) {
        int other = !g_goto.axis;
        if (g_goto.switched || (other == 0 && x == g_goto.x) || (other == 1 && y == g_goto.y)) { goto_end("blocked", f); return; }
        g_goto.axis = other;
        g_goto.still = 0;
        g_goto.switched = 1;
    }
    if (g_goto.axis == 0 && x == g_goto.x) g_goto.axis = 1;
    if (g_goto.axis == 1 && y == g_goto.y) g_goto.axis = 0;
    int dir = g_goto.axis == 0 ? (g_goto.x < x ? 2 : 3) : (g_goto.y < y ? 0 : 1);
    goto_hold(dir);
}

void game_script_before(int f) {
    goto_step(f);
    for (int i = 0; i < g_nauto; i++) {
        autotap_t *a = &g_auto[i];
        int base = 0;
        if (a->start_tag >= 0) {
            if (!g_tags[a->start_tag].fired) continue;
            base = g_tags[a->start_tag].fired - 1;
        }
        int k = f - base - a->n0;
        if (k < 0 || f - base > a->n1 + 4) continue;
        int stopped = a->stop_tag >= 0 && g_tags[a->stop_tag].fired;
        if (k % a->period == 0 && !stopped && f - base <= a->n1) { padui_pointer(); game_touch(0, 0, a->x, a->y); a->down = 1; }
        else if (k % a->period == 4 && a->down) { game_touch(2, 0, a->x, a->y); a->down = 0; }  /* finish a tap even after a stop */
        /* (only its own taps: a stray up every period released other scripted holds, e.g. the field pad) */
    }
    for (int i = 0; i < g_nev; i++) {
        script_ev_t *e = &g_ev[i];
        int at = e->frame;
        if (e->tag >= 0) {
            int fired = g_tags[e->tag].fired;
            if (!fired) continue;
            at = fired - 1 + (e->frame > 0 ? e->frame : 1);
        }
        if (at != f) continue;
        if (e->kind == EV_GOTO) {
            g_goto.on = 1;
            g_goto.x = (int)e->x;
            g_goto.y = (int)e->y;
            g_goto.axis = 0;
            g_goto.still = g_goto.switched = 0;
            g_goto.lx = g_goto.ly = -1;
            g_goto.loads = g_map_loads;
            rt_log("script: goto (%d, %d) from (%d, %d) at frame %d\n", g_goto.x, g_goto.y, g_player_pos[1], g_player_pos[2], f);
        } else if (e->kind == EV_FIELD_MODE || e->kind == EV_NAME_ENTRY) {
            uint64_t app = *(uint64_t *)(uintptr_t)IMG(0x465268), gc = app ? *(uint64_t *)(uintptr_t)app : 0;
            if (!gc) continue;
            int mode = e->kind == EV_NAME_ENTRY ? 0x30003 : e->action;
            if (e->kind == EV_NAME_ENTRY) {  /* FieldClass::SetMenuNameInput(title text, default text, member, flag) */
                uint64_t n[5] = {gc + 0x350d0, (uint64_t)e->x, (uint64_t)e->y, (uint64_t)(uint32_t)e->action, 0};
                guest_call(g_ctx, IMG(0x3be0d0), 5, n);
            }
            uint64_t a[2] = {gc + 0x350d0, (uint64_t)(uint32_t)mode};
            rt_log("script: FieldClass::SetNextMode(%#x) at frame %d\n", mode, f);
            guest_call(g_ctx, IMG(0x3b1a84), 2, a);
        } else if (e->kind == EV_BATTLE) {
            /* only while the field runs (scene 3, mode word 0x2....): in a battle or while the map loads after one, the forced start skipped the load
             * and the field was drawn without its map (B 12-22: the memory checks' DrawChara reports; the game never does that) */
            { uint64_t gb = game_gc(); int md = gb && rd32g(gb + 0x175f8) == 3 ? (int)((uint32_t)rd32g(gb + 0x350d0 + 0xc18) >> 16) : -1;
              if (md != 2) { rt_log("script: battle %d at frame %d ignored (field mode %d)\n", e->action, f, md); continue; } }
            uint64_t app = *(uint64_t *)(uintptr_t)IMG(0x465268), gc = app ? *(uint64_t *)(uintptr_t)app : 0;
            if (!gc) continue;
            uint64_t b[2] = {gc + 0x44d80, 0};
            guest_call(g_ctx, IMG(0x39c920), 1, b);  /* BattleClass::InitDropData */
            guest_call(g_ctx, IMG(0x382418), 1, b);  /* BattleClass::InitAppearEnemy */
            b[1] = (uint64_t)(uint32_t)e->action;
            guest_call(g_ctx, IMG(0x3aba3c), 2, b);  /* BattleClass::LoadFormation(formation) */
            uint64_t a[2] = {gc + 0x350d0, 0x40000};
            rt_log("script: battle formation %d (FieldClass::SetNextMode(0x40000)) at frame %d\n", e->action, f);
            guest_call(g_ctx, IMG(0x3b1a84), 2, a);
        } else if (e->kind == EV_MAP) {
            uint64_t app = *(uint64_t *)(uintptr_t)IMG(0x465268), gc = app ? *(uint64_t *)(uintptr_t)app : 0;
            if (!gc) continue;
            if (e->path[1]) {  /* scenario switch (TRIGGERS.md B21.4 B): var5[3] = N (FieldClass+0xe464), then SetMapChangeLoad (type 1) */
                *(uint32_t *)(uintptr_t)(gc + 0x43534) = (uint32_t)(e->path[1] - 1);
                uint64_t l[6] = {gc + 0x350d0, (uint64_t)(uint32_t)e->action, (uint64_t)(uint32_t)-1, (uint64_t)(uint32_t)(int)e->x,
                                 (uint64_t)(uint32_t)(int)e->y, (uint64_t)(uint32_t)(int)e->path[0]};
                rt_log("script: scenario %d, SetMapChangeLoad(map %d, %d, %d, dir %d) at frame %d\n", e->path[1] - 1, e->action, (int)e->x, (int)e->y, (int)e->path[0], f);
                guest_call(g_ctx, IMG(0x3b19d0), 6, l);
                continue;
            }
            /* SetMapChange(field, 0, mapId, -1, x, y, dir, false, false): the 9th argument is on the guest stack */
            uint64_t a[8] = {gc + 0x350d0, 0, (uint64_t)(uint32_t)e->action, (uint64_t)(uint32_t)-1, (uint64_t)(uint32_t)(int)e->x,
                             (uint64_t)(uint32_t)(int)e->y, (uint64_t)(uint32_t)(int)e->path[0], 0};
            g_ctx->sp -= 16;
            *(uint64_t *)(uintptr_t)g_ctx->sp = 0;
            rt_log("script: SetMapChange(map %d, %d, %d, dir %d) at frame %d\n", e->action, (int)e->x, (int)e->y, (int)e->path[0], f);
            guest_call(g_ctx, IMG(0x3afde4), 8, a);
            g_ctx->sp += 16;
        } else if (e->kind == EV_FLAG) {
            uint64_t app = *(uint64_t *)(uintptr_t)IMG(0x465268), gc = app ? *(uint64_t *)(uintptr_t)app : 0;
            if (!gc) continue;
            uint64_t a[4] = {gc + 0x350d0, (uint64_t)(uint32_t)(int)e->x, (uint64_t)(uint32_t)(int)e->y, (uint64_t)(uint32_t)e->action};
            rt_log("script: %s[%d][%d] = %d at frame %d\n", e->path[0] ? "var" : "flag", (int)e->x, (int)e->y, e->action, f);
            guest_call(g_ctx, IMG(e->path[0] ? 0x3cc524 : 0x3cc284), 4, a);  /* SetVariable / SetFlag (a bit) */
        } else if (e->kind == EV_BTLWIN) {
            uint64_t app = *(uint64_t *)(uintptr_t)IMG(0x465268), gc = app ? *(uint64_t *)(uintptr_t)app : 0;
            if (!gc || *(int32_t *)(uintptr_t)(gc + 0x175f8) != 4) continue;
            int n = 0;
            for (int i = 0; i < 13; i++) {
                uint64_t a = gc + 0x44d80 + 0x1a8 + (uint64_t)i * 0x840;
                if (*(uint8_t *)(uintptr_t)a && *(int32_t *)(uintptr_t)(a + 0x14) != 0) {
                    if (e->action) *(int32_t *)(uintptr_t)(a + 0x30) = 1;  /* natural: HP 1, the party attacks (Auto below) */
                    else *(uint16_t *)(uintptr_t)(a + 0xb4) |= 0x40;
                    n++;
                }
            }
            if (e->action) {  /* child[1]+0x12 = AUTO (BattleClass+0x6e40 -> +0xb0 array, entry 1) */
                uint64_t dr = *(uint64_t *)(uintptr_t)(gc + 0x44d80 + 0x6e40), arr = dr ? *(uint64_t *)(uintptr_t)(dr + 0xb0) : 0, ch = arr ? *(uint64_t *)(uintptr_t)(arr + 8) : 0;
                if (ch) *(uint8_t *)(uintptr_t)(ch + 0x12) = 1;
            }
            rt_log("script: btl-win%s, %d enemy slots at frame %d\n", e->action ? " (HP 1 + Auto)" : " (status K.O.)", n, f);
        } else if (e->kind == EV_BPOKE) {
            uint64_t app = *(uint64_t *)(uintptr_t)IMG(0x465268), gc = app ? *(uint64_t *)(uintptr_t)app : 0;
            if (!gc || *(int32_t *)(uintptr_t)(gc + 0x175f8) != 4) { rt_log("script: bpoke at frame %d: not in a battle\n", f); continue; }
            uint64_t a = gc + 0x44d80 + (uint64_t)(int)e->x;
            if ((int)e->y == 0) { rt_log("script: battle+%#x = %#x at frame %d\n", (int)e->x, *(uint32_t *)(uintptr_t)a, f); continue; }  /* --bpeek */
            if ((int)e->y == 1) *(uint8_t *)(uintptr_t)a = (uint8_t)e->action;
            else if ((int)e->y == 2) *(uint16_t *)(uintptr_t)a = (uint16_t)e->action;
            else *(int32_t *)(uintptr_t)a = e->action;
            rt_log("script: battle+%#x (%d) = %#x at frame %d\n", (int)e->x, (int)e->y, (unsigned)e->action, f);
        } else if (e->kind == EV_FPOKE) {
            uint64_t app = *(uint64_t *)(uintptr_t)IMG(0x465268), gc = app ? *(uint64_t *)(uintptr_t)app : 0;
            if (!gc) continue;
            uint64_t a = gc + 0x350d0 + (uint64_t)(int)e->x;
            if ((int)e->x == 0x7fffffff) a = *(uint64_t *)(uintptr_t)IMG(0x45cb58);  /* g_FiledMiniMapPosition */
            if ((int)e->y == 1) *(uint8_t *)(uintptr_t)a = (uint8_t)e->action; else *(int32_t *)(uintptr_t)a = e->action;
            rt_log("script: field+%#x (%d) = %d at frame %d\n", (int)e->x, (int)e->y, e->action, f);
        } else if (e->kind == EV_RESIZE) {
            gl1_gpu_resize((int)e->x, (int)e->y);
            game_size((int)e->x, (int)e->y);
        } else if (e->kind == EV_SHOT) gl1_gpu_screenshot(e->path);
        else if (e->kind == EV_BACK) game_back();
        else if (e->kind == EV_KEY) {
            if (g_keys_until >= 0 && g_tags[g_keys_until].fired &&
                (e->tag < 0 || g_tags[e->tag].fired < g_tags[g_keys_until].fired)) {
                static int released;
                if (!released) {  /* lift whatever the older key events still hold */
                    released = 1;
                    for (int b = 0; b < PB_COUNT; b++) padui_button(KEYS_SCRIPT, b, 0);
                    rt_log("script: --keys-until %s fired, older key events dropped, frame %d\n", g_tags[g_keys_until].name, f);
                }
                continue;
            }
            rt_log("script: key %s %s at frame %d\n", e->path, e->action ? "down" : "up", f);
            game_key(e->path, e->action);
        }
        else {
            rt_log("script: touch(%d, 0, %.0f, %.0f) at frame %d\n", e->action, e->x, e->y, f);
            padui_pointer();
            game_touch(e->action, 0, e->x, e->y);
        }
    }
}

/* After render() (and after the host's own overlays): --overlay-test N draws N 40x40 test images in a row at y 20, image k
 * at x 20 + 60k, colour (40k+30 mod 256, 255-30k, 128+k) with a 1 px white frame, to check several overlay images per frame */
void game_script_after(void) {
    for (int k = 0; k < g_ngcdump; k++)
        if (g_gcdump_f[k] == g_hook_frame - 1) {  /* gc = *(*g_myApplet) (0x465268) */
            uint64_t app = *(uint64_t *)(uintptr_t)IMG(0x465268), gc = app ? *(uint64_t *)(uintptr_t)app : 0;
            FILE *f = gc ? fopen(g_gcdump_path[k], "wb") : NULL;
            if (f) { fwrite((const void *)(uintptr_t)gc, 1, 0x80000, f); fclose(f); }
            rt_log("--gcdump frame %d: GameClass %#llx -> %s\n", g_gcdump_f[k], (unsigned long long)(gc ? gc - IMG(0) : 0), f ? g_gcdump_path[k] : "FAILED");
        }
    if (g_glyph_sheet) {  /* every button in every style at h = 24 and 40, one row per style and size, on mid grey (1280x720) */
        static ov_canvas cv;
        ov_begin(&cv, 1280, 720, 0xff808080u);
        for (int row = 0; row < 8; row++) {
            int style = row / 2, h = row % 2 ? 40 : 24, x = 16, y = 16 + row * 86 - (row % 2 ? 0 : 0);
            for (int b = 0; b < OVG_COUNT; b++) x += ov_glyph(&cv, x, y + (row % 2 ? 0 : 6), h, style, b) + (row % 2 ? 14 : 10);
        }
        gl1_overlay_rgba(cv.px, cv.w, cv.h, 0, 0);
    }
    enum { SZ = 40 };
    static uint8_t img[SZ * SZ * 4];
    for (int k = 0; k < g_overlay_test; k++) {
        for (int j = 0; j < SZ; j++)
            for (int i = 0; i < SZ; i++) {
                uint8_t *p = img + (j * SZ + i) * 4;
                int edge = i == 0 || j == 0 || i == SZ - 1 || j == SZ - 1;
                p[0] = edge ? 255 : (uint8_t)(40 * k + 30); p[1] = edge ? 255 : (uint8_t)(255 - 30 * k); p[2] = edge ? 255 : (uint8_t)(128 + k); p[3] = 255;
            }
        gl1_overlay_rgba(img, SZ, SZ, 20 + 60 * k, 20);
    }
}

int game_script_last_frame(void) {
    int last = g_last;
    for (int i = 0; i < g_nauto; i++) if (g_auto[i].start_tag < 0 && g_auto[i].stop_tag < 0 && g_auto[i].n1 + 4 > last) last = g_auto[i].n1 + 4;
    return (g_nev || g_nauto) && !g_ntags ? last : -1;  /* tagged: run until --frames */
}  /* tagged: run until --frames */
