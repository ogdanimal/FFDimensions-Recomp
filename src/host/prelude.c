/* The Prelude under the settings menu (owner 12-19, B SETTINGS-B.md section 1), see prelude.h. Its own player (the decode-and-loop part of
 * titlemusic.c, without the title's watch on the game's player): Ogg Vorbis through stb_vorbis (vorbis_impl.c) from the playing version's
 * main.obb (snd0_1.dat, or the chiptune sndc0_1.dat when the game's chiptune setting is on), nothing shipped. */
#include "prelude.h"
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

enum { FADE_IN_MS = 500, FADE_OUT_MS = 300, GAME_OUT_MS = 250, GAME_IN_MS = 400 };
static prelude_host_t H;
static int g_off = 1;  /* muted / no device: the menu works as before */

/* ---- the player (device thread: cb) */
static SDL_AudioStream *g_s;
static stb_vorbis *g_v;
static uint8_t *g_data;
static char g_track[16];
static int g_ch, g_rate, g_pos, g_from, g_to;
static float g_gain, g_step, g_want;              /* device thread: the ramp to g_want */
static SDL_AtomicInt g_silent;                    /* faded out: free the stream (prelude_menu_frame) */

static void SDLCALL cb(void *ud, SDL_AudioStream *s, int additional, int total) {
    (void)ud; (void)total;
    static int16_t buf[2 * 2048];
    for (int left = additional / (2 * g_ch); left > 0;) {
        int n = left > 2048 ? 2048 : left;
        if (n > g_to - g_pos) n = g_to - g_pos;
        int got = n > 0 ? stb_vorbis_get_samples_short_interleaved(g_v, g_ch, buf, n * g_ch) : 0;
        if (got <= 0) {  /* the loop's end */
            if (!stb_vorbis_seek(g_v, (unsigned)g_from)) { got = left > 2048 ? 2048 : left; memset(buf, 0, (size_t)got * 2 * (size_t)g_ch); }
            else { g_pos = g_from; continue; }
        } else g_pos += got;
        for (int i = 0; i < got; i++) {
            g_gain = g_gain < g_want ? (g_gain + g_step > g_want ? g_want : g_gain + g_step) : (g_gain - g_step < g_want ? g_want : g_gain - g_step);
            for (int c = 0; c < g_ch; c++) buf[i * g_ch + c] = (int16_t)((float)buf[i * g_ch + c] * g_gain);
        }
        if (g_gain <= 0 && g_want <= 0) SDL_SetAtomicInt(&g_silent, 1);
        SDL_PutAudioStreamData(s, buf, got * 2 * g_ch);
        left -= got;
    }
}

static void close_stream(void) {
    if (g_s) SDL_DestroyAudioStream(g_s);
    g_s = NULL;
}

static int load(const char *track) {  /* the file stays loaded for the next opening */
    if (g_v && !strcmp(g_track, track)) return stb_vorbis_seek_start(g_v);
    if (g_v) stb_vorbis_close(g_v);
    free(g_data);
    g_v = NULL; g_data = NULL; g_track[0] = 0;
    size_t len = 0;
    void *h = ffobb_open(H.obb);
    g_data = h ? ffobb_read(h, track, &len) : NULL;
    if (h) ffobb_close(h);
    if (!g_data) { rt_log("prelude: no %s\n", track); return 0; }
    size_t off = len > 16 && !memcmp(g_data, "mtxs", 4) ? 16 : 0;
    int e = 0;
    g_v = stb_vorbis_open_memory(g_data + off, (int)(len - off), &e, NULL);
    if (!g_v) { rt_log("prelude: cannot decode %s (%d)\n", track, e); free(g_data); g_data = NULL; return 0; }
    stb_vorbis_info in = stb_vorbis_get_info(g_v);
    g_ch = in.channels > 1 ? 2 : 1;
    g_rate = (int)in.sample_rate;
    g_from = 0;
    g_to = (int)stb_vorbis_stream_length_in_samples(g_v);
    if (off) {  /* the loop points in the mtxs header (AUDIO.md) */
        int32_t l[2];
        memcpy(l, g_data + 8, 8);
        if (l[0] >= 0 && l[1] > l[0] && l[1] <= g_to) { g_from = l[0]; g_to = l[1]; }
    }
    snprintf(g_track, sizeof g_track, "%s", track);
    return 1;
}

static int g_paused_prelude;  /* the stream's device paused (window in the background, prelude_menu_frame) */
static void play(void) {
    const char *track = H.chiptune && H.chiptune() ? "sndc0_1.dat" : "snd0_1.dat";
    close_stream();
    if (!load(track)) return;
    SDL_AudioSpec spec = {SDL_AUDIO_S16, g_ch, g_rate};
    g_pos = 0; g_gain = 0; g_want = 1;
    g_step = 1000.0f / ((float)FADE_IN_MS * (float)g_rate);
    SDL_SetAtomicInt(&g_silent, 0);
    if (!(g_s = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, cb, NULL))) { rt_log("prelude: no playback device (%s)\n", SDL_GetError()); return; }
    SDL_SetAudioStreamGain(g_s, H.volume());
    SDL_ResumeAudioStreamDevice(g_s);
    g_paused_prelude = 0;  /* Fable 12-20: a new stream starts playing (an old pause no longer applies) */
    rt_log("prelude: playing %s (%d Hz, loop %d..%d)\n", track, g_rate, g_from, g_to);
}

static void fade_out(void) {
    if (!g_s) return;
    SDL_LockAudioStream(g_s);
    g_want = 0;
    g_step = 1000.0f / ((float)FADE_OUT_MS * (float)g_rate);
    SDL_UnlockAudioStream(g_s);
}

/* ---- the menu's music */
static int g_menu, g_own;  /* what is open (prelude_menu_frame); g_own: the game's music plays on under it */
static uint64_t g_t0;            /* ms: the game's fade out (menu open) / in (menu closed) started */
static float g_game = 1;         /* the game's own gain, times the volume */
static int g_game_ramp;          /* -1 fading out, 1 fading in */

static void game_gain(float x) {
    g_game = x < 0 ? 0 : x > 1 ? 1 : x;
    if (H.game && *H.game) SDL_SetAudioStreamGain(*H.game, g_game * H.volume());
}

void prelude_init(const prelude_host_t *h, int mute) {
    H = *h;
    g_off = mute || !h->obb || !h->obb[0] || getenv("FFD_NO_PRELUDE") != NULL;
}

void prelude_volume(void) {
    if (g_off) return;
    if (g_s) SDL_SetAudioStreamGain(g_s, H.volume());
    game_gain(g_game);
}

int prelude_menu_frame(int menu, int want_pause) {
    if (g_off) return menu;
    uint64_t now = SDL_GetTicks();
    if (menu != g_menu) {
        const int title = menu == 1 && H.bgm && H.bgm() == 1;  /* at the title the game's own Prelude plays on (owner 12-19: no restart) */
        const int own = title || menu == PRELUDE_MAP, was = g_menu && !g_own, is = menu && !own;  /* the Prelude's time */
        if (is && !was) {
            if (H.volume() > 0) { play(); g_t0 = now; g_game_ramp = -1; }
            else g_game_ramp = 0;
        }
        if (was && !is) { fade_out(); g_t0 = now; g_game_ramp = 1; }
        if (menu) rt_log("prelude: %s opened%s\n", menu == PRELUDE_MAP ? "map" : "menu", title ? " at the title: the game's Prelude plays on" : own ? ": the place's music plays on" : "");
        g_menu = menu; g_own = own;
    }
    if (g_s && SDL_GetAtomicInt(&g_silent)) close_stream();
    if (g_s && menu && want_pause != g_paused_prelude) {  /* focus lost / minimised with the menu open */
        if (want_pause) SDL_PauseAudioStreamDevice(g_s);
        else SDL_ResumeAudioStreamDevice(g_s);
        g_paused_prelude = want_pause;
        rt_log("prelude: %s (window in the background)\n", want_pause ? "paused" : "resumed");
    }
    if (g_game_ramp) {
        float t = (float)(now - g_t0) / (g_game_ramp < 0 ? GAME_OUT_MS : GAME_IN_MS);
        if (t >= 1) { game_gain(g_game_ramp < 0 ? 0 : 1); g_game_ramp = 0; }
        else game_gain(g_game_ramp < 0 ? 1 - t : t);
    }
    if (!menu) return 0;
    if (g_own) {
        if (!want_pause && H.sound_update) H.sound_update();  /* refills the game's stream chunks (no logic ticks run) */
        return want_pause;
    }
    return want_pause || g_game_ramp >= 0;  /* the game pauses once its music has faded */
}

int prelude_playing(void) { return g_s != NULL && !SDL_GetAtomicInt(&g_silent); }
