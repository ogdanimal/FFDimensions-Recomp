#pragma once
#include "g32.h"

int proto_boot(const char *lib, const char *obb, const char *raw, int w, int h);  /* load, init_array, sizeChange, init */
void proto_size(int w, int h);
void proto_render(void);
int proto_redraw(void);
int proto_scene(void);
int proto_bgm(void);
int proto_se_level(void);  /* the game's Config: sound effects, 0..100 */
int proto_chiptune(void);
void proto_sound_update(void);        /* GameClass scene: 3 field, 4 battle */
int proto_battle_state(void);  /* on the field with nothing open */
void proto_lang_set_boot(int code);
int proto_title_state(void);       /* rewards.h TITLE_* */
void proto_title_request(void);    /* back to the title screen (src/host/game.c) */
void proto_lang_request(int code);  /* live: at the next quiet moment on the field */
int proto_lang_now(void);           /* -2 = a change waits for a quiet moment */  /* the game's draw half only (settings menu); 0 = not available yet */
void proto_frame_end(void);  /* after each render(): advance the clock; under the fixed clock the guest threads run here */
void proto_touch(int action, float x, float y);  /* 0 down, 1 move, 2 up (surface pixels) */
int proto_touch_look(void);  /* what the game knows of finger 0: touchq.h TOUCHQ_NEW | TOUCHQ_HELD */
void proto_touch_reset(void);  /* the game's resetTouch (no release) */
void proto_touch_padui(int action, float x, float y);  /* padui's taps (already in the box the UI is drawn in) */
double proto_now_ms(void);
uint32_t proto_call(gaddr fn, int n, const uint32_t *args);  /* a guest call on the render thread (between frames) */
int script113_option(const char *opt, const char *val);    /* script113.c: --map / --battle / --flag / --var / --mode (TEST) */
void script113_frame(int f);                               /* run the script events of frame f (before its render) */
void proto_suspend(void);                                  /* SoundCtrlClass::Suspend / Resume (window focus) */
void proto_suspend_sound(void);                            /* the sound alone: the settings menu */
void proto_resume(void);
void audio32_mix(int16_t *out, int frames);       /* shims_sl.c */
void fourjob113_install(void);     /* fourjob113.c: the Job list of a Dimensional Job Fiesta run (fj_lock_set before proto_boot) */
void interp113_install(void);      /* interp113.c: motion smoothing hooks (src/runtime/interp_core.c) */
void enhance113_install(void);      /* enhance113.c: FFD113_WIDESCREEN hooks (none when off) */
void enhance113_frame_begin(void);  /* before each render() */
void enhance113_set_aspect(float a);  /* settings.ini widescreen (0 off, -1 fit, else ratio); before enhance113_install */
void jni32_set_language(int lang);    /* jni32.c: getLanguage value (0 ja, 1 en, 2 fr, 6 zh-Hans, 7 zh-Hant, 8 ko), before proto_boot */
void cui113_install(void);            /* cui_eng113.c: padui observe hook (only with controller_ui != off) */
void cui113_tick(void);               /* getKeyEvent stub: padui_tick */
void cui113_frame(void);              /* main_win.c, before proto_render: padui_frame */
int cui113_on(void);
void cui113_surface(int w, int h);    /* padui_surface when controller_ui is on */
void pad113_install(void);            /* pad113.c: CalcDir / CalcSubDir walking hooks */
void pad113_button(int src, int pb, int down);  /* KEYS_KEYBOARD / KEYS_GAMEPAD / KEYS_SCRIPT, PB_* */
void pad113_stick(float x, float y);  /* left stick, -1..1, y down */
void pad113_release_all(void);        /* focus lost, pad removed */
void settings113_init(void);          /* settings113.c: load settings.ini (FFD_SETTINGS, else $FFD113_DATA/settings.ini) and apply it */
/* src/runtime/ff.c: fast-forward (shared with 1.2.0, engine side in settings113.c) */
void rt_ff_set_speed(int k);        /* 2..4 (settings.c) */
void rt_ff_set_mode(int toggle);      /* owner 12-13: 0 hold (default), 1 toggle (ff.c) */
void rt_turnmark_preview(int v);    /* the settings' Preview pictures (savedpics.c): 0 side, 1 above for the next frames, -1 the setting again */
void rt_turnmark_set(int above);     /* owner 12-13 (BACKLOG #10): the battle turn marker above the head (enhance.c / enhance113.c) */
void rt_ff_press(int on);            /* a fast-forward input went down / up: holds, or flips in toggle mode */
int rt_ff_active(void);              /* fast-forward is on now */
void rt_ff_hold(int on);            /* the fast-forward key is held / released */
int rt_ff_factor(void);
int64_t rt_ff_offset_ns(void);      /* added to every clock the game reads */
void rt_ff_render_begin(void);      /* around each render(): play time stays real time */
void rt_ff_render_end(void);
void audio_duck(int on);            /* shims_sl.c: fade the mixed output out (on) / back in */
void rt_log(const char *fmt, ...);
g32 *proto_ctx(void);  /* the render-thread guest context (cmdlay: label measuring between frames) */
