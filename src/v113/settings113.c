/* 1.1.3 hosts: settings.ini (the 1.2.0 format, src/host/settings.c linked as is) applied to gl1 and enhance113.
 * Path: FFD_SETTINGS, else $FFD113_DATA/settings.ini (default build/v113-data). The runtime hooks settings.c calls are defined here:
 * widescreen -> enhance113 (FFD113_WIDESCREEN still overrides), fast-forward speed -> src/runtime/ff.c (shared with 1.2.0), the rest is not in 1.1.3 yet (logged).
 * Also the 1.1.3 engine side of the fast-forward interface (src/runtime/ff.h). */
#include "proto_game.h"
#include "../host/settings.h"
#include "../runtime/ff.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

void rt_widescreen_set(float aspect) { enhance113_set_aspect(aspect); }
/* ctrlui_configure: src/runtime/ctrlui.c (linked since step a2b-1) */

void settings113_init(void) {
    static int done;  /* the window host calls it before the window exists; proto_boot calls it again */
    if (done) return;
    done = 1;
    char sp[1300];
    const char *env = getenv("FFD_SETTINGS"), *data = getenv("FFD113_DATA");
    if (env && *env) snprintf(sp, sizeof sp, "%s", env);
    else snprintf(sp, sizeof sp, "%s/settings.ini", data ? data : "build/v113-data");
    settings_load(sp);
    settings_apply_enhancements();
    g32_log("settings: controller_ui %d (0 off, 1 auto, 2 on)\n", g_settings.controller_ui);
}

/* ---- fast-forward engine interface (src/runtime/ff.h) ---- */
#define PLAYTIME_OFF 0x191b8u  /* GameClass play time: int64 ms (low word, high word at +4); V113-OFFSETS.md */
static gaddr game_class(void) {
    gaddr app = gld32(IMG32(0x28c808));
    return app ? gld32(app) : 0;
}
int64_t ff_eng_ref_ns(void) {
    if (g32_fixed) return (int64_t)rt_test_fixed_ref_ns(g32_clock_frame);  /* TEST FFD_TEST_FIXED_HZ */
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000000ll + ts.tv_nsec;
}
int64_t ff_eng_game_clock_ns(void) {  /* what the clock_gettime shim (id 0) reads before quantising */
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (int64_t)ts.tv_sec * 1000000000ll + ts.tv_nsec + rt_ff_offset_ns();
}
int ff_eng_playtime(int64_t *ms) {
    gaddr gc = game_class();
    if (!gc) return 0;
    *ms = (int64_t)(((uint64_t)gld32(gc + PLAYTIME_OFF + 4) << 32) | gld32(gc + PLAYTIME_OFF));
    return 1;
}
void ff_eng_set_playtime(int64_t v) {
    gaddr gc = game_class();
    if (!gc) return;
    gst32(gc + PLAYTIME_OFF, (uint32_t)v);
    gst32(gc + PLAYTIME_OFF + 4, (uint32_t)((uint64_t)v >> 32));
}
