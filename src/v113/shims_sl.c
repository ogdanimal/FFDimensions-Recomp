/* OpenSL ES for the 32-bit library: the same model and mixer as src/runtime/imports_sl.c (docs/decomp/AUDIO.md), with
 * the interface tables in guest memory (4-byte slots of stub addresses). An object handle is a guest address of one of
 * five words in the object's guest block, each holding a vtable address; word 5 is the host object index. */
#include "g32.h"

#include <math.h>
#ifndef _WIN32
#include <pthread.h>
#endif
#include <stdio.h>
#include <stdlib.h>

#define AUDIO_RATE 48000
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
#define LOCK() pthread_mutex_lock(&g_lock)
#define UNLOCK() pthread_mutex_unlock(&g_lock)

enum { SL_RESULT_SUCCESS = 0, SL_RESULT_PARAMETER_INVALID = 2, SL_RESULT_BUFFER_INSUFFICIENT = 7, SL_RESULT_FEATURE_UNSUPPORTED = 12 };
enum { SL_PLAYSTATE_STOPPED = 1, SL_PLAYSTATE_PAUSED = 2, SL_PLAYSTATE_PLAYING = 3 };
enum { IT_OBJ, IT_ENGINE, IT_PLAY, IT_VOLUME, IT_BQ, IT_N };
#define QMAX 16

static gaddr g_iid[5], g_iid_var[5];  /* interface id blocks; SL_IID_x variables holding them */
static const char *iid_names[5] = {"SL_IID_ENGINE", "SL_IID_PLAY", "SL_IID_VOLUME", "SL_IID_BUFFERQUEUE", "SL_IID_ANDROIDSIMPLEBUFFERQUEUE"};
static gaddr g_vt[IT_N];

gaddr g32_sl_data(const char *n) {
    for (int i = 0; i < 5; i++)
        if (!strcmp(n, iid_names[i])) {
            if (!g_iid_var[i]) {
                g_iid[i] = g_data_alloc(16, 4);
                gst32(g_iid[i], (uint32_t)i + 1);
                g_iid_var[i] = g_data_alloc(4, 4);
                gst32(g_iid_var[i], g_iid[i]);
            }
            return g_iid_var[i];
        }
    return 0;
}

typedef struct { int16_t *pcm; uint32_t frames; } sl_buf;
typedef struct sl_obj {
    gaddr g;  /* guest block: 5 self words + index */
    int kind, id;
    uint32_t play_state;
    int channels, rate, qcap;
    sl_buf q[QMAX];
    int qhead, qcount;
    uint32_t played;
    double pos;
    int16_t prev[2];
    int16_t level_mb;
    int mute;
    float gain;
    int ramp, ramp_len; /* issue #15: output frames of a fade-in still to go, of ramp_len */
    struct sl_obj *next;
} sl_obj;

#define NOBJ 4096
static sl_obj *g_objs[NOBJ];
static sl_obj *g_players;
static int g_next_id, g_log = -1;
#define ALOG(...) do { if (g_log) g32_log(__VA_ARGS__); } while (0)

/* Fable 3.9: a call on a player the game already destroyed (its interface block still carries our vtable, its slot is gone) is a no-op
 * on g_dead (logged once per handle) instead of g32_fatal; GetInterface / Enqueue / Destroy return early on it. Not seen in play (a 1.1.3
 * battle run: 25 players made, 22 destroyed, no late call); the guest block is still freed at once (heap layout, route hashes unchanged),
 * so a block already reused by then is still "unknown" (fatal). */
static sl_obj g_dead = {.kind = -1};
static sl_obj *obj_of(gaddr h) {
    gaddr vt = gld32(h);
    for (int k = 0; k < IT_N; k++)
        if (vt == g_vt[k]) {
            uint32_t idx = gld32(h - 4u * k + 4u * IT_N);
            if (idx < NOBJ && g_objs[idx]) return g_objs[idx];
            static gaddr last;
            if (h != last) { last = h; g32_log("[sl] call on destroyed object %#x: ignored\n", h); }
            return &g_dead;
        }
    g32_fatal("[sl] unknown object handle %#x", h);
}
static sl_obj *new_obj(int kind) {
    sl_obj *o = calloc(1, sizeof *o);
    o->kind = kind;
    o->id = g_next_id++;
    int idx = 0;
    LOCK();
    while (idx < NOBJ && g_objs[idx]) idx++;
    if (idx == NOBJ) g32_fatal("[sl] too many objects");
    g_objs[idx] = o;
    UNLOCK();
    o->g = g_malloc(4 * (IT_N + 1));
    for (int k = 0; k < IT_N; k++) gst32(o->g + 4 * k, g_vt[k]);
    gst32(o->g + 4 * IT_N, (uint32_t)idx);
    o->play_state = SL_PLAYSTATE_STOPPED;
    o->gain = 1.0f;
    return o;
}
static void q_pop(sl_obj *o) {
    sl_buf *b = &o->q[o->qhead];
    o->prev[0] = b->pcm[(size_t)(b->frames - 1) * o->channels];
    o->prev[1] = b->pcm[(size_t)(b->frames - 1) * o->channels + o->channels - 1];
    free(b->pcm);
    b->pcm = NULL;
    o->qhead = (o->qhead + 1) % QMAX;
    o->qcount--;
    o->played++;
}
static void q_clear(sl_obj *o) { while (o->qcount) q_pop(o); o->pos = 0; o->prev[0] = o->prev[1] = 0; }
static void update_gain(sl_obj *o) { o->gain = o->mute ? 0.0f : powf(10.0f, o->level_mb / 2000.0f); }

#define FN(n) static void n(g32 *c)
FN(sl_ok) { g32_ret(c, SL_RESULT_SUCCESS); }
FN(sl_get_state) { gst32(R(1), 2); g32_ret(c, SL_RESULT_SUCCESS); }
FN(sl_get_interface) {
    sl_obj *o = obj_of(R(0));
    if (o->kind < 0) { g32_ret(c, SL_RESULT_FEATURE_UNSUPPORTED); return; }
    gaddr iid = R(1);
    int k = iid == g_iid[0] ? IT_ENGINE : iid == g_iid[1] ? IT_PLAY : iid == g_iid[2] ? IT_VOLUME : (iid == g_iid[3] || iid == g_iid[4]) ? IT_BQ : -1;
    if (k < 0) { g32_ret(c, SL_RESULT_FEATURE_UNSUPPORTED); return; }
    gst32(R(2), o->g + 4u * k);
    g32_ret(c, SL_RESULT_SUCCESS);
}
FN(sl_destroy) {
    sl_obj *o = obj_of(R(0));
    if (o->kind != 2) return;  /* also g_dead (-1): a second Destroy */
    ALOG("[sl] destroy player %d frame %llu\n", o->id, (unsigned long long)g32_clock_frame);
    LOCK();
    for (sl_obj **pp = &g_players; *pp; pp = &(*pp)->next) if (*pp == o) { *pp = o->next; break; }
    q_clear(o);
    g_objs[gld32(o->g + 4 * IT_N)] = NULL;
    UNLOCK();
    g_free(o->g);
    free(o);
}
FN(sl_create_output_mix) { gst32(R(1), new_obj(1)->g); g32_ret(c, SL_RESULT_SUCCESS); }
FN(sl_create_audio_player) {  /* (engine, &player, SLDataSource *src, sink, n, ids, required) */
    gaddr src = R(2), loc = gld32(src), fmt = gld32(src + 4);
    uint32_t nbufs = gld32(loc + 4), fmt_type = gld32(fmt), ch = gld32(fmt + 4), rate = gld32(fmt + 8), bits = gld32(fmt + 12);
    if (rate > 1000000) rate /= 1000;
    if (fmt_type != 2 || bits != 16 || ch < 1 || ch > 2 || rate < 1000) {
        g32_log("[sl] CreateAudioPlayer: unsupported format %u, %u ch, %u Hz, %u bits\n", fmt_type, ch, rate, bits);
        g32_ret(c, SL_RESULT_PARAMETER_INVALID);
        return;
    }
    sl_obj *o = new_obj(2);
    o->channels = (int)ch;
    o->rate = (int)rate;
    o->qcap = nbufs >= 1 && nbufs <= QMAX ? (int)nbufs : QMAX;
    LOCK();
    o->next = g_players;
    g_players = o;
    UNLOCK();
    gst32(R(1), o->g);
    ALOG("[sl] player %d: %d buffers, %u ch, %u Hz\n", o->id, o->qcap, ch, rate);
    g32_ret(c, SL_RESULT_SUCCESS);
}
FN(sl_set_play_state) {
    sl_obj *o = obj_of(R(0));
    LOCK();
    if (R(1) == SL_PLAYSTATE_STOPPED) o->pos = 0;
    o->play_state = R(1);
    UNLOCK();
    g32_ret(c, SL_RESULT_SUCCESS);
}
FN(sl_get_play_state) { gst32(R(1), obj_of(R(0))->play_state); g32_ret(c, SL_RESULT_SUCCESS); }
FN(sl_bq_enqueue) {
    sl_obj *o = obj_of(R(0));
    if (o->kind < 0) { g32_ret(c, SL_RESULT_SUCCESS); return; }  /* destroyed: the buffer is dropped */
    uint32_t size = R(2);
    LOCK();
    int full = o->qcount >= o->qcap;
    UNLOCK();
    if (full) { g32_ret(c, SL_RESULT_BUFFER_INSUFFICIENT); return; }
    uint32_t frames = size / (2u * (uint32_t)o->channels);
    if (!R(1) || !frames) { g32_ret(c, SL_RESULT_PARAMETER_INVALID); return; }
    int16_t *pcm = malloc((size_t)frames * o->channels * 2);
    memcpy(pcm, G2H(R(1)), (size_t)frames * o->channels * 2);
    LOCK();
    o->q[(o->qhead + o->qcount) % QMAX] = (sl_buf){pcm, frames};
    o->qcount++;
    UNLOCK();
    ALOG("[sl] enqueue player %d frame %llu: %u frames\n", o->id, (unsigned long long)g32_clock_frame, frames);
    g32_ret(c, SL_RESULT_SUCCESS);
}
FN(sl_bq_clear) { sl_obj *o = obj_of(R(0)); LOCK(); q_clear(o); UNLOCK(); g32_ret(c, SL_RESULT_SUCCESS); }
FN(sl_bq_get_state) {
    sl_obj *o = obj_of(R(0));
    LOCK();
    uint32_t n = (uint32_t)o->qcount, played = o->played;
    UNLOCK();
    gst32(R(1), n);
    gst32(R(1) + 4, played);
    g32_ret(c, SL_RESULT_SUCCESS);
}
FN(sl_set_volume_level) { sl_obj *o = obj_of(R(0)); LOCK(); o->level_mb = (int16_t)R(1); update_gain(o); UNLOCK(); g32_ret(c, 0); }
FN(sl_get_volume_level) { gst16(R(1), (uint16_t)obj_of(R(0))->level_mb); g32_ret(c, 0); }
FN(sl_get_max_volume) { gst16(R(1), 0); g32_ret(c, 0); }
FN(sl_set_mute) { sl_obj *o = obj_of(R(0)); LOCK(); o->mute = R(1) != 0; update_gain(o); UNLOCK(); g32_ret(c, 0); }
FN(sl_get_mute) { gst32(R(1), (uint32_t)obj_of(R(0))->mute); g32_ret(c, 0); }

/* mixer (as imports_sl.c) */
static inline const int16_t *frame_at(const sl_obj *o, uint32_t i) {
    for (int k = 0; k < o->qcount; k++) {
        const sl_buf *b = &o->q[(o->qhead + k) % QMAX];
        if (i < b->frames) return b->pcm + (size_t)i * o->channels;
        i -= b->frames;
    }
    return NULL;
}
/* issue #15 (runtime/bgmresume.c, bgm113.c). handle = what the game's source holds for its player (a guest address, maybe stale or 0): looked
 * up among the live players, never trusted */
static sl_obj *player_of(gaddr h) {
    if (!h) return NULL;
    gaddr vt = gld32(h);
    for (int k = 0; k < IT_N; k++)
        if (vt == g_vt[k]) {
            uint32_t idx = gld32(h - 4u * k + 4u * IT_N);
            sl_obj *o = idx < NOBJ ? g_objs[idx] : NULL;
            for (sl_obj *p = g_players; p; p = p->next) if (p == o) return o;
            return NULL;
        }
    return NULL;
}
int audio_player_backlog(uint64_t handle) {
    LOCK();
    sl_obj *o = player_of((gaddr)handle);
    int n = -1;
    if (o) {
        double q = -o->pos;
        for (int i = 0; i < o->qcount; i++) q += o->q[(o->qhead + i) % QMAX].frames;
        n = q > 0 ? (int)q : 0;
    }
    UNLOCK();
    return n;
}
void audio_player_fade_in(uint64_t handle) {
    LOCK();
    sl_obj *o = player_of((gaddr)handle);
    if (o) o->ramp = o->ramp_len = AUDIO_RATE * 2 / 5;
    UNLOCK();
}
static void mix_player(sl_obj *o, float *acc, int frames) {
    const double step = (double)o->rate / AUDIO_RATE;
    const float g = o->gain / 32768.0f;
    const int rc = o->channels - 1;
    for (int n = 0; n < frames && o->qcount; n++) {
        uint32_t i = (uint32_t)o->pos;
        float t = (float)(o->pos - i);
        const int16_t *s1 = frame_at(o, i), *s2 = frame_at(o, i + 1), *s3, *s0;
        s0 = i ? frame_at(o, i - 1) : o->prev;
        if (!s2) s2 = s1;
        s3 = frame_at(o, i + 2);
        if (!s3) s3 = s2;
        float v[2];
        for (int ch = 0; ch < 2; ch++) {
            int k = ch ? rc : 0, k0 = i ? k : ch;
            float p0 = s0[k0], p1 = s1[k], p2 = s2[k], p3 = s3[k];
            v[ch] = p1 + 0.5f * t * (p2 - p0 + t * (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3 + t * (3.0f * (p1 - p2) + p3 - p0)));
        }
        float gr = g;
        if (o->ramp > 0) { gr = g * (float)(o->ramp_len - o->ramp) / (float)o->ramp_len; o->ramp--; }  /* issue #15: a resumed song's fade-in */
        acc[2 * n] += gr * v[0];
        acc[2 * n + 1] += gr * v[1];
        o->pos += step;
        while (o->qcount && o->pos >= o->q[o->qhead].frames) {
            o->pos -= o->q[o->qhead].frames;
            q_pop(o);
            if (o->qcount == 0) o->pos = 0;
        }
    }
}
static volatile int g_duck;
void audio_duck(int on) { g_duck = on != 0; }

void audio32_mix(int16_t *out, int frames) {
    static float *acc;
    static int acc_n;
    if (frames > acc_n) { acc = realloc(acc, (size_t)frames * 2 * sizeof *acc); acc_n = frames; }
    memset(acc, 0, (size_t)frames * 2 * sizeof *acc);
    LOCK();
    for (sl_obj *o = g_players; o; o = o->next) if (o->play_state == SL_PLAYSTATE_PLAYING) mix_player(o, acc, frames);
    UNLOCK();
    static float duck = 1;  /* audio_duck: ramps over 20 ms; untouched (exactly 1) unless it was ever used */
    float want = g_duck ? 0.0f : 1.0f;
    if (duck != want || want != 1.0f)
        for (int i = 0; i < frames; i++) {
            duck += duck < want ? 1.0f / 960 : duck > want ? -1.0f / 960 : 0;
            if (fabsf(duck - want) < 1.0f / 960) duck = want;
            acc[2 * i] *= duck;
            acc[2 * i + 1] *= duck;
        }
    for (int i = 0; i < 2 * frames; i++) {
        float v = acc[i] * 32767.0f;
        out[i] = (int16_t)(v > 32767.0f ? 32767 : v < -32768.0f ? -32768 : lrintf(v));
    }
}

static void sl_tables(void) {
    if (g_vt[0]) return;
    if (g_log < 0) g_log = getenv("FFD_AUDIO_LOG") != NULL;
    static const int nslots[IT_N] = {10, 15, 12, 9, 4};
    gaddr ok = g32_stub(sl_ok, "sl_ok");
    for (int k = 0; k < IT_N; k++) {
        g_vt[k] = g_data_alloc(4u * nslots[k], 4);
        for (int i = 0; i < nslots[k]; i++) gst32(g_vt[k] + 4 * i, ok);
    }
#define SET(k, i, f) gst32(g_vt[k] + 4 * (i), g32_stub(f, #f))
    SET(IT_OBJ, 2, sl_get_state);
    SET(IT_OBJ, 3, sl_get_interface);
    SET(IT_OBJ, 6, sl_destroy);
    SET(IT_ENGINE, 2, sl_create_audio_player);
    SET(IT_ENGINE, 7, sl_create_output_mix);
    SET(IT_PLAY, 0, sl_set_play_state);
    SET(IT_PLAY, 1, sl_get_play_state);
    SET(IT_VOLUME, 0, sl_set_volume_level);
    SET(IT_VOLUME, 1, sl_get_volume_level);
    SET(IT_VOLUME, 2, sl_get_max_volume);
    SET(IT_VOLUME, 3, sl_set_mute);
    SET(IT_VOLUME, 4, sl_get_mute);
    SET(IT_BQ, 0, sl_bq_enqueue);
    SET(IT_BQ, 1, sl_bq_clear);
    SET(IT_BQ, 2, sl_bq_get_state);
}
static void s_slCreateEngine(g32 *c) {
    sl_tables();
    gst32(R(0), new_obj(0)->g);
    g32_log("[sl] slCreateEngine\n");
    g32_ret(c, SL_RESULT_SUCCESS);
}
const g32_import g32_imports_sl[] = {{"slCreateEngine", s_slCreateEngine}, {NULL, NULL}};
