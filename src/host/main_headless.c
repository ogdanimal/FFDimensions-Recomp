/* Headless host: load the library, run the Java start-up sequence, render N frames with no window.
 * Usage: ffd-headless <libjniproxy.so> <main.obb> <res/raw dir> [frames] [gl.log] [options]
 * Options: --size WxH (default 1280x720), plus the test script (--shot, --tap, --drag, --wav; see game.h).
 * FFD_TEXTBOX=1 opens the window host's name entry box (on-screen keyboard) instead of taking the default name.
 * Audio is mixed on the wall clock (game_audio_by_clock), so the game's sound queues drain at the real
 * rate; --wav out.wav keeps it.
 * With a --shot the frames are rendered offscreen through Dawn (FFD_GPU / FFD_GPU_CPU pick the
 * adapter); otherwise GL calls only update the state tracker. */
#include "../runtime/win32.h"
#include "../runtime/runtime.h"
#include "../runtime/saves.h"  /* saves_idle */
#include "../runtime/testhooks.h"
#include <time.h>
#include "../gfx/gl1.h"
#include "game.h"
#include "textbox.h"
#include "promptbar.h"
#include "controls_page.h"
#include "settings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <unistd.h>
#endif

int main(int argc, char **argv) {
    const char *pos[5] = {0};
    int npos = 0, w = 1280, h = 720, want_gpu = 0, cui_f = -1, cui_mode = 0, up_f[8], up_m[8], up_n = 0;
    if (getenv("FFD_FIXED_CLOCK")) g_fixed_clock = 1;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-' && argv[i][1] == '-') {
            const char *val = i + 1 < argc ? argv[i + 1] : NULL;
            if (!strcmp(argv[i], "--size") && val) { sscanf(val, "%dx%d", &w, &h); i++; continue; }
            if (!strcmp(argv[i], "--fixed-clock")) { g_fixed_clock = 1; continue; }  /* as main_sdl.c: deterministic runs */
            /* --cui N:MODE: at frame N set controller_ui (0 off, 1 auto, 2 on) the way the F1 menu row does (live-switch tests) */
            if (!strcmp(argv[i], "--cui") && val) { sscanf(val, "%d:%d", &cui_f, &cui_mode); i++; continue; }
            /* --upscale N:MODE (repeatable, up to 8): at frame N set the sprite upscaler (0 off, 1 scale2x, 2 scale3x, 3 xbr4x) the way the F1 menu row does */
            if (!strcmp(argv[i], "--upscale") && val) { if (up_n < 8 && sscanf(val, "%d:%d", &up_f[up_n], &up_m[up_n]) == 2) up_n++; i++; continue; }
            if (game_script_option(argv[i], val)) {
                if (!strcmp(argv[i], "--shot") || !strcmp(argv[i], "--glyph-sheet")) want_gpu = 1;
                i++;
                continue;
            }
            fprintf(stderr, "unknown option %s\n", argv[i]);
            return 2;
        }
        if (npos < 5) pos[npos++] = argv[i];
    }
    if (npos < 3) {
        fprintf(stderr, "usage: %s <libjniproxy.so> <main.obb> <res/raw dir> [frames] [gl.log] [--size WxH] "
                        "[--shot N:file.png] [--tap N:x:y] [--drag N:x0:y0:x1:y1:len[:hold]] [--wav out.wav]\n", argv[0]);
        return 2;
    }
    int frames = npos > 3 ? atoi(pos[3]) : 60;
    if (npos > 4) gl_log_open(pos[4]);
    g_trace_imports = getenv("FFD_TRACE_IMPORTS") != NULL;
    if (want_gpu && gl1_gpu_init(NULL, w, h) != 0) { fprintf(stderr, "no WebGPU device\n"); return 1; }
    if (!want_gpu) gl1_gpu_resize(w, h);
    if (getenv("FFD_SETTINGS") && *getenv("FFD_SETTINGS")) {  /* enhancement options for tests (read only, never saved) */
        settings_load(getenv("FFD_SETTINGS"));
        /* language=: like the window host, but no system-locale lookup here (no SDL); auto (-1) keeps the default. FFD_LANG still wins. */
        if (g_settings.language >= 0) jni_set_language(settings_engine_language(g_settings.language));
        langpack_set(g_settings.language == LANG_ES);
        settings_apply_enhancements();  /* after langpack_set: a pack turns the enhancement hooks on (the text fit, textfit.c) */
    }
    rt_cov_init();
    if (game_load(pos[0], pos[1], pos[2]) != 0) return 1;
    if (getenv("FFD_TEXTBOX")) jni_edit_open = textbox_open;  /* name entry box + on-screen keyboard, driven by script keys */
    game_size(w, h);
    uint64_t r = game_init();
    rt_log("init() = %llu\n", (unsigned long long)r);
    for (int f = 0; f < frames; f++) {
        game_script_before(f);
        if (f == cui_f) { g_settings.controller_ui = cui_mode; settings_apply_enhancements(); rt_log("--cui: controller_ui %d at frame %d\n", cui_mode, f); }
        for (int u = 0; u < up_n; u++)
            if (f == up_f[u]) { g_settings.upscale = up_m[u]; settings_apply_enhancements(); rt_log("--upscale: upscale %d at frame %d\n", up_m[u], f); }
        game_render();
        textbox_draw(w, h, (uint32_t)f);
        promptbar_draw(w, h);
        controls_page_draw(w, h);
        game_script_after();
        gl1_gpu_end_frame();
        gl_frame_end();
        if (g_fixed_clock) game_audio_pull(800);  /* 48000/60 frames per render(), no pacing */
        else game_audio_by_clock();
        {   /* TEST FFD_TEST_HZ=N (v0.5.0 pacing checks without a display): renders on an absolute N Hz deadline, like a display's vblank */
            static double hz = -1; static struct timespec dl;
            if (hz < 0) { const char *e = test_getenv("FFD_TEST_HZ"); hz = e ? atof(e) : 0; }
#ifndef _WIN32
            if (hz > 0 && !g_fixed_clock) {
                if (!dl.tv_sec) clock_gettime(CLOCK_MONOTONIC, &dl);
                long step = (long)(1e9 / hz);
                dl.tv_nsec += step;
                while (dl.tv_nsec >= 1000000000L) { dl.tv_nsec -= 1000000000L; dl.tv_sec++; }
#ifdef __APPLE__
                {   /* macOS has no clock_nanosleep: sleep the time left to the absolute deadline */
                    struct timespec now, left;
                    clock_gettime(CLOCK_MONOTONIC, &now);
                    long long ns = (long long)(dl.tv_sec - now.tv_sec) * 1000000000LL + (dl.tv_nsec - now.tv_nsec);
                    if (ns > 0) { left.tv_sec = (time_t)(ns / 1000000000LL); left.tv_nsec = (long)(ns % 1000000000LL); nanosleep(&left, NULL); }
                }
#else
                clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &dl, NULL);
#endif
            } else
#endif
            if (!g_fixed_clock && !getenv("FFD_NO_PACE")) usleep(16667);
        }
        if (f < 3 || f % 30 == 0) rt_log("frame %d done (%d draws)\n", f, gl1_last_frame_draws());
    }
    saves_last(0);
    rt_log("ran %d frames\n", frames);
    game_audio_close();
    rt_cov_dump();
    gl1_gpu_shutdown();
    return 0;
}
