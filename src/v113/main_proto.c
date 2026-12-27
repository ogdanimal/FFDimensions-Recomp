/* 1.1.3 prototype host (headless): load the 32-bit library under dynarmic, run the Java start-up sequence, render frames.
 * Usage: ffd113-proto <libjniproxy.so 1.1.3> <main.113...obb> <res/raw dir> [frames] [--size WxH] [--shot N:file.png]...
 *        [--tap N:x:y]  (touch down at frame N, up at N+2)  [--tapevery FROM:TO:STEP:x:y]  [--shotevery STEP:prefix]
 *        [--hold FROM:TO:x:y[:dx:dy]] (finger down FROM at x,y, held at x+dx,y+dy until TO)  [--stats SEG]  (frame-time median / p99 and imports per frame for every SEG frames, then overall)
 * FFD113_TRACE=1 logs every import call; FFD_NO_PACE=1 runs as fast as it goes (default: 60 frames per second, as the
 * game times itself with clock_gettime). The audio queues are drained at 800 frames per render (48 kHz / 60). */
#include "proto_game.h"
#include "proto_script.h"
#include "../gfx/gl1.h"
#include "../runtime/saves.h"  /* saves_idle */

#include <stdio.h>
#include <stdlib.h>
#ifndef _WIN32
#include <unistd.h>
#endif

static int cmpf(const void *a, const void *b) { float x = *(const float *)a, y = *(const float *)b; return x < y ? -1 : x > y; }
static int cmpu(const void *a, const void *b) { uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b; return x < y ? -1 : x > y; }
static void stats_print(const char *what, int a, int b, const float *ft, const uint32_t *im) {
    int n = b - a;
    if (n <= 0) return;
    float *t = malloc(sizeof *t * n);
    uint32_t *m = malloc(sizeof *m * n);
    memcpy(t, ft + a, sizeof *t * n);
    memcpy(m, im + a, sizeof *m * n);
    qsort(t, n, sizeof *t, cmpf);
    qsort(m, n, sizeof *m, cmpu);
    g32_log("[stats] %s frames %5d-%5d: median %.2f ms, p99 %.2f ms, max %.2f ms; imports median %u, p99 %u, gl draws at end %d\n",
            what, a, b - 1, t[n / 2], t[(int)(n * 0.99)], t[n - 1], m[n / 2], m[(int)(n * 0.99)], gl1_last_frame_draws());
    free(t);
    free(m);
}

int main(int argc, char **argv) {
    if (getenv("FFD113_JITREC")) g32_jit_rec_open(getenv("FFD113_JITREC"));  /* JIT warm-up list recording (cpu.cpp) */
    const char *pos[4] = {0};
    int npos = 0, w = 1280, h = 720, nshot = 0;
    int shot_f[16];
    const char *shot_file[16];
    int shot_step = 0, seg = 600;
    const char *shot_prefix = NULL;
    int ff_a = -1, ff_b = -1, ff_k = 0;  /* --ff FROM:TO[:K] (TEST): fast-forward held for frames FROM..TO at speed K (default 2) */
    for (int i = 1; i < argc; i++) {
        const char *val = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(argv[i], "--size") && val) { sscanf(val, "%dx%d", &w, &h); i++; }
        else if (!strcmp(argv[i], "--shot") && val && nshot < 16) {
            shot_f[nshot] = atoi(val);
            shot_file[nshot] = strchr(val, ':') ? strchr(val, ':') + 1 : "shot.png";
            nshot++;
            i++;
        } else if (proto_script_option(argv[i], val)) {  /* --tap --tapevery --hold --gcdump --script-size (proto_script.c) */
            i++;
        } else if (!strcmp(argv[i], "--shotevery") && val) {
            shot_step = atoi(val);
            shot_prefix = strchr(val, ':') ? strchr(val, ':') + 1 : "shot";
            i++;
        } else if (!strcmp(argv[i], "--ff") && val) {
            int kk = 2;
            if (sscanf(val, "%d:%d:%d", &ff_a, &ff_b, &kk) >= 2) ff_k = kk;
            i++;
        } else if (!strcmp(argv[i], "--stats") && val) { seg = atoi(val); i++; }
        else if (val && script113_option(argv[i], val)) i++;
        else if (npos < 4) pos[npos++] = argv[i];
    }
    if (npos < 3) {
        fprintf(stderr, "usage: %s <libjniproxy.so> <main.113.obb> <res/raw dir> [frames] [--size WxH] [--shot N:file.png] [--tap N:x:y]\n", argv[0]);
        return 2;
    }
    int frames = npos > 3 ? atoi(pos[3]) : 120;
    if ((nshot || shot_step) ? gl1_gpu_init(NULL, w, h) != 0 : (gl1_gpu_resize(w, h), 0)) { fprintf(stderr, "no WebGPU device\n"); return 1; }
    if (proto_boot(pos[0], pos[1], pos[2], w, h) != 0) return 1;
    if (ff_k) rt_ff_set_speed(ff_k);  /* after settings.ini */
    int16_t pcm[1600];
    int pace = getenv("FFD_NO_PACE") == NULL;
    double total = 0, worst = 0, t_start = proto_now_ms();
    double slow_ms = getenv("FFD113_SLOW") ? atof(getenv("FFD113_SLOW")) : 0;
    int trace_f = getenv("FFD113_TRACE_FRAME") ? atoi(getenv("FFD113_TRACE_FRAME")) : -1;
    double warm_ms = getenv("FFD113_JITWARM_MS") ? atof(getenv("FFD113_JITWARM_MS")) : 4.0;
    if (getenv("FFD113_JITWARM")) g32_jit_warm_load(getenv("FFD113_JITWARM"));
    float *ftimes = calloc((size_t)frames + 1, sizeof *ftimes);
    uint32_t *fimps = calloc((size_t)frames + 1, sizeof *fimps);
    float *ttimes = calloc((size_t)frames + 1, sizeof *ttimes);  /* lockstep thread time per frame (fixed clock) */
    uint32_t *timps = calloc((size_t)frames + 1, sizeof *timps);
    for (int f = 0; f < frames; f++) {
        proto_script_input(f, w, h);
        script113_frame(f);
        if (f == ff_a) rt_ff_hold(1);
        if (f == ff_b + 1) rt_ff_hold(0);
        if (trace_f >= 0) g32_trace = f == trace_f;  /* TEST: FFD113_TRACE_FRAME=N logs every import call of frame N (render + frame end) */
        double fs = proto_now_ms();
        uint64_t svc0 = g32_svc_count, xl0 = __atomic_load_n(&g32_xlat_insns, __ATOMIC_RELAXED), cl0 = g32_clr_bytes, al0 = g32_alloc_bytes;
        proto_render();
        double ft = proto_now_ms() - fs;
        if (slow_ms > 0 && ft > slow_ms)  /* FFD113_SLOW=ms: hitch log (frame, render ms, guest instructions the JIT translated in it) */
            g32_log("slow: frame %d %.1f ms, xlat %llu insns, imports %llu, memclr %llu KB, alloc %llu KB\n", f, ft, (unsigned long long)(__atomic_load_n(&g32_xlat_insns, __ATOMIC_RELAXED) - xl0), (unsigned long long)(g32_svc_count - svc0), (unsigned long long)(g32_clr_bytes - cl0) >> 10, (unsigned long long)(g32_alloc_bytes - al0) >> 10);
        uint64_t svc1 = g32_svc_count;
        if (warm_ms > 0) { double w0 = proto_now_ms(); int wn = g32_jit_warm(warm_ms); if (wn && slow_ms > 0 && proto_now_ms() - w0 > slow_ms) g32_log("slow: warm frame %d %.1f ms (%d blocks)\n", f, proto_now_ms() - w0, wn); }  /* JIT warm-up slice (after render, outside the frame's render time) */
        double ts = proto_now_ms();
        proto_frame_end();  /* fixed clock: the guest threads' work of this frame (timed apart) */
        ttimes[f] = (float)(proto_now_ms() - ts);
        timps[f] = (uint32_t)(g32_svc_count - svc1);
        total += ft;
        if (f >= 10 && ft > worst) worst = ft;
        ftimes[f] = (float)ft;
        fimps[f] = (uint32_t)(svc1 - svc0);
        if (getenv("FFD113_HEAVY") && fimps[f] > (uint32_t)atoi(getenv("FFD113_HEAVY"))) {
            char tag[64];
            snprintf(tag, sizeof tag, "frame %d (%.1f ms, %u imports)", f, ft, fimps[f]);
            g32_stub_report(tag, 0);
        }
        g32_stub_report(NULL, 2);
        proto_script_after(f);
        for (int k = 0; k < nshot; k++)  /* taken at this frame's end */
            if (shot_f[k] == f && gl1_gpu_screenshot(shot_file[k]) != 0) g32_log("shot %s FAILED\n", shot_file[k]);
        if (shot_step > 0 && f % shot_step == shot_step - 1) {
            char p[1024];
            snprintf(p, sizeof p, "%s%05d.png", shot_prefix, f);
            gl1_gpu_screenshot(p);
        }
        gl1_gpu_end_frame();
        audio32_mix(pcm, 800);
        if (pace) {
            double wait = t_start + (f + 1) * (1000.0 / 60.0) - proto_now_ms();
            if (wait > 0) usleep((useconds_t)(wait * 1000));
        }
        if (f < 3 || f % 60 == 0)
            g32_log("frame %d: render %.2f ms, %llu imports, %d draws\n", f, ft, (unsigned long long)(g32_svc_count - svc0), gl1_last_frame_draws());
    }
    for (int a = 0; a < frames; a += seg) {
        int b = a + seg < frames ? a + seg : frames;
        stats_print("render", a, b, ftimes, fimps);
        if (g32_fixed) stats_print("threads", a, b, ttimes, timps);
    }
    stats_print("render", 0, frames, ftimes, fimps);
    if (g32_fixed) stats_print("threads", 0, frames, ttimes, timps);
    g32_log("jit: %llu guest instructions translated in all\n", (unsigned long long)g32_xlat_insns);
    g32_log("ran %d frames: render avg %.2f ms, worst (after frame 10) %.2f ms\n", frames, frames ? total / frames : 0, worst);
    g32_hook_report();
    saves_idle(0);
    gl1_gpu_shutdown();
    return 0;
}
