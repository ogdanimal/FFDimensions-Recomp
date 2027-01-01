/* See menusound.h. */
#include "menusound.h"
#include "settings.h"
#include "../runtime/edgeload.h"  /* ffobb_*: the user's main.obb */
#include "../runtime/runtime.h"
#include "../runtime/testhooks.h"
#define STB_VORBIS_HEADER_ONLY
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#include "../third_party/stb/stb_vorbis.c"

#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static menusound_host_t H;
static int g_off = 1;
static struct { short *pcm; int bytes, ch, rate, tried; } g_snd[MS_IDS];
static SDL_AudioStream *g_s;
static int g_s_id;  /* the sound the stream's format is of */

static int load(int id) {
    if (g_snd[id].tried) return g_snd[id].pcm != NULL;
    g_snd[id].tried = 1;
    char name[16];
    snprintf(name, sizeof name, "snd2_%d.dat", id);
    size_t len = 0;
    void *h = ffobb_open(H.obb);
    uint8_t *d = h ? ffobb_read(h, name, &len) : NULL;
    if (h) ffobb_close(h);
    const size_t off = d && len > 16 && !memcmp(d, "mtxs", 4) ? 16 : 0;
    const int n = d ? stb_vorbis_decode_memory(d + off, (int)(len - off), &g_snd[id].ch, &g_snd[id].rate, &g_snd[id].pcm) : 0;
    free(d);
    if (n <= 0) { rt_log("menu sound: cannot read %s\n", name); g_snd[id].pcm = NULL; return 0; }
    g_snd[id].bytes = n * g_snd[id].ch * 2;
    return 1;
}
static float gain(void) {  /* the game's curve for a level of its Config (100 full, 0 silent; B, OpenSL millibels) */
    const float v = H.se_level ? (float)H.se_level() / 100 : 1, m = H.volume ? H.volume() : 1;
    if (v <= 0 || m <= 0) return 0;
    return v >= 1 ? m : m * powf(10, -1000 * logf(2) / logf(1 / (1 - v)) / 2000);
}
void menusound_init(const menusound_host_t *h, int mute) {
    H = *h;
    g_off = mute || !h->obb || !h->obb[0];
}
static Uint64 g_hold;
void menusound_hold(int ms) { g_hold = SDL_GetTicks() + (Uint64)ms; }
void menusound(int id) {
    static int log = -1;
    if (log < 0) log = test_getenv("FFD_LOG_MENU") != NULL;
    if (!g_settings.menu_sounds || id < MS_MOVE || id >= MS_IDS || SDL_GetTicks() < g_hold) return;
    if (log) rt_log("sound: %d\n", id);
    const float g = g_off ? 0 : gain();
    if (g <= 0 || !load(id)) return;
    if (!g_s) {  /* the device stays open: a stream opened for every step would come late */
        const SDL_AudioSpec spec = {SDL_AUDIO_S16, g_snd[id].ch, g_snd[id].rate};
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO) || !(g_s = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL))) {
            rt_log("menu sound: no playback device (%s)\n", SDL_GetError());
            g_off = 1;
            return;
        }
        g_s_id = id;
        SDL_ResumeAudioStreamDevice(g_s);
    }
    SDL_ClearAudioStream(g_s);
    if (g_s_id != id) {
        const SDL_AudioSpec spec = {SDL_AUDIO_S16, g_snd[id].ch, g_snd[id].rate};
        SDL_SetAudioStreamFormat(g_s, &spec, NULL);
        g_s_id = id;
    }
    SDL_SetAudioStreamGain(g_s, g);
    SDL_PutAudioStreamData(g_s, g_snd[id].pcm, g_snd[id].bytes);
    SDL_FlushAudioStream(g_s);
}
