/* The title theme under the first-run screens, see titlemusic.h. Ogg Vorbis through stb_vorbis (vorbis_impl.c); the file's 16-byte "mtxs" header
 * holds the loop points (docs/decomp/AUDIO.md). The device's thread decodes as it plays, so the import's work on the main thread does not matter. */
#ifndef __ANDROID__
#include "titlemusic.h"
#include "datadir.h"
#include "../runtime/audio.h"
#include "../runtime/edgeload.h"  /* ffobb_*: the user's main.obb */
#include "../runtime/runtime.h"
#define STB_VORBIS_HEADER_ONLY
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#include "../third_party/stb/stb_vorbis.c"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TITLE_TRACK "snd0_1.dat"
static int g_mute = 1;
static float g_vol = -1;
static SDL_AudioStream *g_s;
static stb_vorbis *g_v;
static uint8_t *g_data;
static int g_ch, g_rate, g_pos, g_from, g_to;  /* position and loop, in frames */
static float g_gain, g_step;                   /* device thread: the ramp */
static SDL_AtomicInt g_out, g_done, g_loops;   /* fade out asked; silent for good; loops played (log) */

static void SDLCALL cb(void *ud, SDL_AudioStream *s, int additional, int total) {
    (void)ud; (void)total;
    static int16_t buf[2 * 2048];
    for (int left = additional / (2 * g_ch); left > 0;) {
        int n = left > 2048 ? 2048 : left;
        if (n > g_to - g_pos) n = g_to - g_pos;
        int got = n > 0 && !SDL_GetAtomicInt(&g_done) ? stb_vorbis_get_samples_short_interleaved(g_v, g_ch, buf, n * g_ch) : 0;
        if (SDL_GetAtomicInt(&g_done)) { got = left > 2048 ? 2048 : left; memset(buf, 0, (size_t)got * 2 * (size_t)g_ch); }
        else if (got <= 0) {  /* the loop's end (or the file's) */
            if (g_pos <= g_from || !stb_vorbis_seek(g_v, (unsigned)g_from)) { SDL_SetAtomicInt(&g_done, 1); continue; }
            g_pos = g_from;
            SDL_AddAtomicInt(&g_loops, 1);
            continue;
        } else g_pos += got;
        float game = 1, want;
        int st = audio_title_state(&game);
        want = SDL_GetAtomicInt(&g_out) || st >= 2 ? 0 : st == 1 ? game : 1;
        float step = SDL_GetAtomicInt(&g_out) || st == 3 ? g_step : st ? 1.0f / (.03f * (float)g_rate) : g_step;
        for (int i = 0; i < got; i++) {
            g_gain = g_gain < want ? (g_gain + step > want ? want : g_gain + step) : (g_gain - step < want ? want : g_gain - step);
            for (int c = 0; c < g_ch; c++) buf[i * g_ch + c] = (int16_t)((float)buf[i * g_ch + c] * g_gain);
        }
        if (g_gain <= 0 && (SDL_GetAtomicInt(&g_out) || st >= 2)) SDL_SetAtomicInt(&g_done, 1);
        SDL_PutAudioStreamData(s, buf, got * 2 * g_ch);
        left -= got;
    }
}

static float settings_volume(void) {  /* settings.ini is read after the import: a kept one (a new import) may hold a volume */
    FILE *f = fopen(datadir_settings_path(), "r");
    char l[256];
    int v = 100;
    while (f && fgets(l, sizeof l, f)) if (sscanf(l, " volume = %d", &v) == 1 || sscanf(l, " volume=%d", &v) == 1) break;
    if (f) fclose(f);
    return (float)(v < 0 ? 0 : v > 100 ? 100 : v) / 100;
}

static void drop(void) {
    if (g_s) SDL_DestroyAudioStream(g_s);
    audio_title_watch(NULL, 0, 0, 0);
    if (g_v) stb_vorbis_close(g_v);
    free(g_data);
    g_s = NULL; g_v = NULL; g_data = NULL;
}

void titlemusic_allow(int mute, float volume) { g_mute = mute; g_vol = volume; }

void titlemusic_start(const char *obb) {
    if (g_mute || g_s) return;
    size_t len = 0;
    void *h = ffobb_open(obb);
    g_data = ffobb_read(h, TITLE_TRACK, &len);
    ffobb_close(h);
    if (!g_data) { rt_log("title music: no %s\n", TITLE_TRACK); return; }
    size_t off = len > 16 && !memcmp(g_data, "mtxs", 4) ? 16 : 0;
    int e = 0;
    g_v = stb_vorbis_open_memory(g_data + off, (int)(len - off), &e, NULL);
    if (!g_v) { rt_log("title music: cannot decode (%d)\n", e); drop(); return; }
    stb_vorbis_info in = stb_vorbis_get_info(g_v);
    g_ch = in.channels > 1 ? 2 : 1;
    g_rate = (int)in.sample_rate;
    g_from = 0;
    g_to = (int)stb_vorbis_stream_length_in_samples(g_v);
    if (off) {
        int32_t l[2];
        memcpy(l, g_data + 8, 8);
        if (l[0] >= 0 && l[1] > l[0] && l[1] <= g_to) { g_from = l[0]; g_to = l[1]; }
    }
    /* the first second: how the mixer knows the game's own start of this track */
    int16_t *head = malloc((size_t)g_rate * 2 * (size_t)g_ch);
    int n = head ? stb_vorbis_get_samples_short_interleaved(g_v, g_ch, head, g_rate * g_ch) : 0;
    if (n < g_rate || !stb_vorbis_seek_start(g_v)) { free(head); rt_log("title music: too short\n"); drop(); return; }
    SDL_AudioSpec spec = {SDL_AUDIO_S16, g_ch, g_rate};
    g_pos = 0; g_gain = 0;
    g_step = 1.0f / (1.5f * (float)g_rate);
    SDL_SetAtomicInt(&g_out, 0); SDL_SetAtomicInt(&g_done, 0); SDL_SetAtomicInt(&g_loops, 0);
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO) || !(g_s = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, cb, NULL))) {
        rt_log("title music: no playback device (%s)\n", SDL_GetError());
        free(head); drop();
        return;
    }
    audio_title_watch(head, n, g_ch, g_rate);
    free(head);
    float v = g_vol >= 0 ? g_vol : settings_volume();
    SDL_SetAudioStreamGain(g_s, v);
    SDL_ResumeAudioStreamDevice(g_s);
    rt_log("title music: playing (%d Hz, loop %d..%d, volume %.2f)\n", g_rate, g_from, g_to, v);
}

void titlemusic_volume(float v) { g_vol = v; if (g_s) SDL_SetAudioStreamGain(g_s, v); }
void titlemusic_pause(int on) { if (g_s) { if (on) SDL_PauseAudioStreamDevice(g_s); else SDL_ResumeAudioStreamDevice(g_s); } }
void titlemusic_poll(void) {
    static int last;
    if (!g_s) return;
    int st = audio_title_state(NULL);
    if (st != last) rt_log("title music: %s\n", st == 1 ? "the game plays the same track now, following it" : st == 2 ? "the game stopped it" : st == 3 ? "the game plays other music, fading out" : "waiting for the game");
    last = st;
    if (SDL_GetAtomicInt(&g_done)) { rt_log("title music: ended after %d loops\n", SDL_GetAtomicInt(&g_loops)); drop(); }
}
void titlemusic_stop(int fade_ms) {
    if (!g_s) return;
    if (fade_ms > 0) {
        SDL_LockAudioStream(g_s);
        g_step = 1000.0f / ((float)fade_ms * (float)g_rate);
        SDL_UnlockAudioStream(g_s);
        SDL_SetAtomicInt(&g_out, 1);
        for (int t = 0; t < fade_ms + 500 && !SDL_GetAtomicInt(&g_done); t += 10) SDL_Delay(10);
        SDL_Delay(60);  /* what the device still holds */
    }
    rt_log("title music: stopped\n");
    drop();
}
#endif
