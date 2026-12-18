/* OpenSL ES shims and the software mixer behind them (docs/decomp/AUDIO.md).
 * The game creates one engine, one output mix, and a new audio player (PCM buffer queue + play +
 * volume) for every sound it plays. It decodes Ogg Vorbis itself and enqueues 16-bit PCM from its
 * logic tick; its queue callback is empty. Enqueue copies the PCM, and the host pulls mixed output with
 * audio_mix(), which consumes the queues (GetState's count goes down as buffers finish). The window host
 * pulls from its audio device's thread (as Android's mixer runs beside the game), so g_lock guards every
 * player against the game thread's calls. FFD_AUDIO_LOG=1 logs player calls;
 * FFD_AUDIO_DUMP=dir writes each player's enqueued PCM to dir/player<id>-<rate>-<ch>.raw (s16le). */
#include "win32.h"  /* pthread mutex on Windows; before runtime.h */
#include "imports.h"
#include "audio.h"
#include "bgmresume.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#ifndef _WIN32
#include <pthread.h>
#endif

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
#define LOCK() pthread_mutex_lock(&g_lock)
#define UNLOCK() pthread_mutex_unlock(&g_lock)

/* interface IDs: the guest reads SL_IID_x (a pointer variable) and passes the pointer around */
static const uint8_t iid_engine[16] = {1}, iid_play[16] = {2}, iid_volume[16] = {3}, iid_bq[16] = {4},
                     iid_abq[16] = {5};
static const void *SL_IID_ENGINE_v = iid_engine, *SL_IID_PLAY_v = iid_play, *SL_IID_VOLUME_v = iid_volume,
                  *SL_IID_BUFFERQUEUE_v = iid_bq, *SL_IID_ANDROIDSIMPLEBUFFERQUEUE_v = iid_abq;

uint64_t sl_data_symbol(const char *n) {
    if (!strcmp(n, "SL_IID_ENGINE")) return (uint64_t)&SL_IID_ENGINE_v;
    if (!strcmp(n, "SL_IID_PLAY")) return (uint64_t)&SL_IID_PLAY_v;
    if (!strcmp(n, "SL_IID_VOLUME")) return (uint64_t)&SL_IID_VOLUME_v;
    if (!strcmp(n, "SL_IID_BUFFERQUEUE")) return (uint64_t)&SL_IID_BUFFERQUEUE_v;
    if (!strcmp(n, "SL_IID_ANDROIDSIMPLEBUFFERQUEUE")) return (uint64_t)&SL_IID_ANDROIDSIMPLEBUFFERQUEUE_v;
    return 0;
}

enum { SL_RESULT_SUCCESS = 0, SL_RESULT_PARAMETER_INVALID = 2, SL_RESULT_BUFFER_INSUFFICIENT = 7,
       SL_RESULT_FEATURE_UNSUPPORTED = 12 };
enum { SL_PLAYSTATE_STOPPED = 1, SL_PLAYSTATE_PAUSED = 2, SL_PLAYSTATE_PLAYING = 3 };
#define QMAX 16 /* the game asks for 6; a little slack costs nothing */

typedef struct { int16_t *pcm; uint32_t frames; } sl_buf;

/* An SL object handle is a pointer to a pointer to a table of function pointers.
 * Every object here carries all the interfaces the game asks for. */
typedef struct sl_obj {
    uint64_t self_obj, self_engine, self_play, self_volume, self_bq; /* each points at a vtable */
    int kind;                                                        /* 0 engine, 1 output mix, 2 player */
    int id;
    /* player */
    uint32_t play_state;
    int channels, rate, qcap;
    sl_buf q[QMAX];
    int qhead, qcount;
    uint32_t played;  /* buffers finished (GetState index) */
    double pos;       /* read position in source frames inside q[qhead] */
    int16_t prev[2];  /* last frame of the previous buffer (for the interpolator) */
    int16_t level_mb; /* SetVolumeLevel */
    int mute;
    float gain;
    int ramp, ramp_len; /* issue #15: output frames of a fade-in still to go, of ramp_len */
    int heard, silent; /* audio_title_watch: its first buffer was compared; the host plays this track */
    struct sl_obj *next;
} sl_obj;

static uint64_t vt_obj[10], vt_engine[15], vt_play[12], vt_volume[9], vt_bq[4];
static sl_obj *g_players;
static int g_next_id, g_log = -1;

#define ALOG(...) do { if (g_log) rt_log(__VA_ARGS__); } while (0)

static sl_obj *obj_of(uint64_t handle) {
    /* every handle points at one of the self_* fields; walk back to the struct */
    uint64_t vt = LD64(handle);
    if (vt == (uint64_t)vt_obj) return (sl_obj *)(handle - offsetof(sl_obj, self_obj));
    if (vt == (uint64_t)vt_engine) return (sl_obj *)(handle - offsetof(sl_obj, self_engine));
    if (vt == (uint64_t)vt_play) return (sl_obj *)(handle - offsetof(sl_obj, self_play));
    if (vt == (uint64_t)vt_volume) return (sl_obj *)(handle - offsetof(sl_obj, self_volume));
    if (vt == (uint64_t)vt_bq) return (sl_obj *)(handle - offsetof(sl_obj, self_bq));
    rt_fatal("[sl] unknown object handle %#llx", (unsigned long long)handle);
}

static sl_obj *new_obj(int kind) {
    sl_obj *o = calloc(1, sizeof *o);
    o->kind = kind;
    o->id = g_next_id++;
    o->self_obj = (uint64_t)vt_obj;
    o->self_engine = (uint64_t)vt_engine;
    o->self_play = (uint64_t)vt_play;
    o->self_volume = (uint64_t)vt_volume;
    o->self_bq = (uint64_t)vt_bq;
    o->play_state = SL_PLAYSTATE_STOPPED;
    o->gain = 1.0f;
    return o;
}

static void q_pop(sl_obj *o) {
    sl_buf *b = &o->q[o->qhead];
    o->prev[0] = b->pcm[(size_t)(b->frames - 1) * o->channels];
    o->prev[1] = b->pcm[(size_t)(b->frames - 1) * o->channels + o->channels - 1];
    free(o->q[o->qhead].pcm);
    o->q[o->qhead].pcm = NULL;
    o->qhead = (o->qhead + 1) % QMAX;
    o->qcount--;
    o->played++;
}

static void q_clear(sl_obj *o) {
    while (o->qcount) q_pop(o);
    o->pos = 0;
    o->prev[0] = o->prev[1] = 0;
}

/* ---- audio_title_watch (audio.h) ---- */
static int16_t *g_tw;
static int g_tw_n, g_tw_ch, g_tw_rate, g_tw_state;
static sl_obj *g_tw_o;
void audio_title_watch(const int16_t *pcm, int frames, int ch, int rate) {
    int16_t *c = pcm ? malloc((size_t)frames * (size_t)ch * 2) : NULL;
    if (c) memcpy(c, pcm, (size_t)frames * (size_t)ch * 2);
    LOCK();
    free(g_tw);
    g_tw = c; g_tw_n = frames; g_tw_ch = ch; g_tw_rate = rate; g_tw_state = 0; g_tw_o = NULL;
    UNLOCK();
}
int audio_title_state(float *gain) {
    LOCK();
    int s = g_tw_state;
    if (gain) *gain = g_tw_o ? g_tw_o->gain : 1.0f;
    UNLOCK();
    return s;
}
/* a player's first buffer (locked): the same track? The two decoders differ by rounding only */
static void title_hear(sl_obj *o, const int16_t *pcm, uint32_t frames) {
    if (!g_tw || o->heard) return;
    o->heard = 1;
    if ((int)frames != o->rate || g_tw_state == 1) return; /* only streams come in 1-second chunks */
    double diff = 0, sum = 0;
    int n = (int)frames < g_tw_n ? (int)frames : g_tw_n;
    if (o->channels == g_tw_ch && o->rate == g_tw_rate)
        for (int i = 0; i < n * g_tw_ch; i++) { diff += abs(pcm[i] - g_tw[i]); sum += abs(g_tw[i]); }
    if (sum > 0 && diff * 20 < sum) { o->silent = 1; g_tw_o = o; g_tw_state = 1; }
    else g_tw_state = 3;
}
static void title_gone(sl_obj *o) { if (o == g_tw_o) { g_tw_o = NULL; g_tw_state = 2; } }

static void update_gain(sl_obj *o) { o->gain = o->mute ? 0.0f : powf(10.0f, o->level_mb / 2000.0f); }

/* ------------------------------------------------------------------ object */
static void sl_ok(ctx_t *c) { RET(SL_RESULT_SUCCESS); }
static void sl_realize(ctx_t *c) { RET(SL_RESULT_SUCCESS); }
static void sl_get_state(ctx_t *c) { ST32(A(1), 2 /* SL_OBJECT_STATE_REALIZED */); RET(SL_RESULT_SUCCESS); }
static void sl_get_interface(ctx_t *c) {
    sl_obj *o = obj_of(A(0));
    const void *iid = P(1);
    uint64_t itf;
    if (iid == iid_engine) itf = (uint64_t)&o->self_engine;
    else if (iid == iid_play) itf = (uint64_t)&o->self_play;
    else if (iid == iid_volume) itf = (uint64_t)&o->self_volume;
    else if (iid == iid_bq || iid == iid_abq) itf = (uint64_t)&o->self_bq;
    else { RET(SL_RESULT_FEATURE_UNSUPPORTED); return; }
    ST64(A(2), itf);
    RET(SL_RESULT_SUCCESS);
}
static void sl_destroy(ctx_t *c) {
    sl_obj *o = obj_of(A(0));
    if (o->kind != 2) return; /* engine and output mix live for the whole run */
    LOCK();
    ALOG("[sl] player %d destroy (%d buffers left)\n", o->id, o->qcount);
    for (sl_obj **pp = &g_players; *pp; pp = &(*pp)->next)
        if (*pp == o) { *pp = o->next; break; }
    title_gone(o);
    q_clear(o);
    free(o);
    UNLOCK();
}

/* ------------------------------------------------------------------ engine */
static void sl_create_output_mix(ctx_t *c) {
    ST64(A(1), (uint64_t)&new_obj(1)->self_obj);
    rt_log("[sl] CreateOutputMix\n");
    RET(SL_RESULT_SUCCESS);
}
/* CreateAudioPlayer(engine, &player, SLDataSource *src, SLDataSink *sink, n, ids, required) */
static void sl_create_audio_player(ctx_t *c) {
    uint64_t src = A(2);
    uint64_t loc = LD64(src), fmt = LD64(src + 8);
    uint32_t loc_type = (uint32_t)LD32(loc), nbufs = (uint32_t)LD32(loc + 4);
    uint32_t fmt_type = (uint32_t)LD32(fmt), ch = (uint32_t)LD32(fmt + 4), rate = (uint32_t)LD32(fmt + 8);
    uint32_t bits = (uint32_t)LD32(fmt + 12);
    if (rate > 1000000) rate /= 1000; /* SLDataFormat_PCM.samplesPerSec is in milliHz */
    if (fmt_type != 2 /* SL_DATAFORMAT_PCM */ || bits != 16 || ch < 1 || ch > 2 || rate < 1000) {
        rt_log("[sl] CreateAudioPlayer: unsupported format type %u, %u ch, %u Hz, %u bits\n", fmt_type, ch, rate, bits);
        RET(SL_RESULT_PARAMETER_INVALID);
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
    ST64(A(1), (uint64_t)&o->self_obj);
    ALOG("[sl] player %d: locator %#x, %d buffers, %u ch, %u Hz\n", o->id, loc_type, o->qcap, ch, rate);
    RET(SL_RESULT_SUCCESS);
}

/* ------------------------------------------------------------------ play */
static void sl_set_play_state(ctx_t *c) {
    sl_obj *o = obj_of(A(0));
    uint32_t s = (uint32_t)A(1);
    LOCK();
    if (s != o->play_state) ALOG("[sl] player %d state %u -> %u (%d queued)\n", o->id, o->play_state, s, o->qcount);
    /* OpenSL 1.0.1: stopping returns the play cursor to the start of the current buffer */
    if (s == SL_PLAYSTATE_STOPPED) o->pos = 0;
    if (s == SL_PLAYSTATE_STOPPED && o->play_state == SL_PLAYSTATE_PLAYING) title_gone(o);
    o->play_state = s;
    UNLOCK();
    RET(SL_RESULT_SUCCESS);
}
static void sl_get_play_state(ctx_t *c) { ST32(A(1), obj_of(A(0))->play_state); RET(SL_RESULT_SUCCESS); }

/* ------------------------------------------------------------------ buffer queue */
static void sl_bq_enqueue(ctx_t *c) {
    sl_obj *o = obj_of(A(0));
    uint32_t size = (uint32_t)A(2);
    LOCK();
    int full = o->qcount >= o->qcap;
    UNLOCK();
    if (full) { RET(SL_RESULT_BUFFER_INSUFFICIENT); return; }  /* only the audio thread empties the queue */
    uint32_t frames = size / (2u * (uint32_t)o->channels);
    if (!A(1) || !frames) { RET(SL_RESULT_PARAMETER_INVALID); return; }
    int16_t *pcm = malloc((size_t)frames * o->channels * 2);
    memcpy(pcm, P(1), (size_t)frames * o->channels * 2); /* the guest may reuse its buffer at once */
    const char *dump = getenv("FFD_AUDIO_DUMP");
    if (dump) {
        char path[512];
        snprintf(path, sizeof path, "%s/player%d-%d-%d.raw", dump, o->id, o->rate, o->channels);
        FILE *f = fopen(path, "ab");
        if (f) { fwrite(pcm, 2, (size_t)frames * o->channels, f); fclose(f); }
    }
    LOCK();
    title_hear(o, pcm, frames);
    o->q[(o->qhead + o->qcount) % QMAX] = (sl_buf){pcm, frames};
    o->qcount++;
    UNLOCK();
    ALOG("[sl] player %d enqueue %u frames (%.2f s), %d queued\n", o->id, frames, (double)frames / o->rate, o->qcount);
    RET(SL_RESULT_SUCCESS);
}
static void sl_bq_clear(ctx_t *c) { sl_obj *o = obj_of(A(0)); LOCK(); q_clear(o); UNLOCK(); RET(SL_RESULT_SUCCESS); }
/* SLAndroidSimpleBufferQueueState / SLBufferQueueState: { count, index } */
static void sl_bq_get_state(ctx_t *c) {
    sl_obj *o = obj_of(A(0));
    LOCK();
    uint32_t n = (uint32_t)o->qcount, played = o->played;
    UNLOCK();
    ST32(A(1), n);
    ST32(A(1) + 4, played);
    RET(SL_RESULT_SUCCESS);
}
/* the game's callback is empty (AUDIO.md), so it is never called */
static void sl_bq_register(ctx_t *c) { RET(SL_RESULT_SUCCESS); }

/* ------------------------------------------------------------------ volume */
static void sl_set_volume_level(ctx_t *c) {
    sl_obj *o = obj_of(A(0));
    LOCK();
    o->level_mb = (int16_t)A(1);
    update_gain(o);
    UNLOCK();
    RET(SL_RESULT_SUCCESS);
}
static void sl_get_volume_level(ctx_t *c) { ST16(A(1), (uint16_t)obj_of(A(0))->level_mb); RET(SL_RESULT_SUCCESS); }
static void sl_get_max_volume(ctx_t *c) { ST16(A(1), 0); RET(SL_RESULT_SUCCESS); }
static void sl_set_mute(ctx_t *c) {
    sl_obj *o = obj_of(A(0));
    LOCK();
    o->mute = (uint32_t)A(1) != 0;
    update_gain(o);
    UNLOCK();
    RET(SL_RESULT_SUCCESS);
}
static void sl_get_mute(ctx_t *c) { ST32(A(1), (uint32_t)obj_of(A(0))->mute); RET(SL_RESULT_SUCCESS); }

/* ------------------------------------------------------------------ mixer */
static inline const int16_t *frame_at(const sl_obj *o, uint32_t i) {
    /* frame i counted from the start of the head buffer, walking into later buffers */
    for (int k = 0; k < o->qcount; k++) {
        const sl_buf *b = &o->q[(o->qhead + k) % QMAX];
        if (i < b->frames) return b->pcm + (size_t)i * o->channels;
        i -= b->frames;
    }
    return NULL;
}

/* 4-point cubic Hermite (Catmull-Rom) resampling from the source rate to AUDIO_RATE. Missing
 * neighbours (queue start or end) repeat the nearest frame. */
static void mix_player(sl_obj *o, float *acc, int frames) {
    const double step = (double)o->rate / AUDIO_RATE;
    const float g = o->silent ? 0.0f : o->gain / 32768.0f;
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
            int k = ch ? rc : 0, k0 = i ? k : ch; /* prev[] holds L, R */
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
            if (o->qcount == 0) {
                o->pos = 0;
                ALOG("[sl] player %d queue empty (%u buffers played)\n", o->id, o->played);
            }
        }
    }
}

/* issue #15 (bgmresume.c). handle = what the game's source holds for its player; it may be stale or 0, so it is looked up, never trusted */
static sl_obj *player_of(uint64_t handle) {
    for (sl_obj *o = g_players; o; o = o->next)
        if (handle == (uint64_t)&o->self_obj || handle == (uint64_t)&o->self_play || handle == (uint64_t)&o->self_bq || handle == (uint64_t)&o->self_volume) return o;
    return NULL;
}
int audio_player_backlog(uint64_t handle) {
    LOCK();
    sl_obj *o = player_of(handle);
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
    sl_obj *o = player_of(handle);
    if (o) o->ramp = o->ramp_len = AUDIO_RATE * 2 / 5;
    UNLOCK();
}

static volatile int g_duck;
void audio_duck(int on) { g_duck = on != 0; }

void audio_mix(int16_t *out, int frames) {
    if (g_log < 0) g_log = getenv("FFD_AUDIO_LOG") != NULL;
    static float *acc;
    static int acc_n;
    if (frames > acc_n) { acc = realloc(acc, (size_t)frames * 2 * sizeof *acc); acc_n = frames; }
    memset(acc, 0, (size_t)frames * 2 * sizeof *acc);
    LOCK();
    for (sl_obj *o = g_players; o; o = o->next)
        if (o->play_state == SL_PLAYSTATE_PLAYING) mix_player(o, acc, frames);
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

void audio_stats(int *players, int *buffers) {
    int p = 0, b = 0;
    LOCK();
    for (sl_obj *o = g_players; o; o = o->next) { p++; b += o->qcount; }
    UNLOCK();
    *players = p;
    *buffers = b;
}

static void sl_tables(void) {
    static int done;
    if (done) return;
    done = 1;
    if (g_log < 0) g_log = getenv("FFD_AUDIO_LOG") != NULL;
    uint64_t ok = THUNK(sl_ok);
    for (int i = 0; i < 10; i++) vt_obj[i] = ok;
    for (int i = 0; i < 15; i++) vt_engine[i] = ok;
    for (int i = 0; i < 12; i++) vt_play[i] = ok;
    for (int i = 0; i < 9; i++) vt_volume[i] = ok;
    vt_obj[0] = THUNK(sl_realize);
    vt_obj[2] = THUNK(sl_get_state);
    vt_obj[3] = THUNK(sl_get_interface);
    vt_obj[6] = THUNK(sl_destroy);
    vt_engine[2] = THUNK(sl_create_audio_player);
    vt_engine[7] = THUNK(sl_create_output_mix);
    vt_play[0] = THUNK(sl_set_play_state);
    vt_play[1] = THUNK(sl_get_play_state);
    vt_volume[0] = THUNK(sl_set_volume_level);
    vt_volume[1] = THUNK(sl_get_volume_level);
    vt_volume[2] = THUNK(sl_get_max_volume);
    vt_volume[3] = THUNK(sl_set_mute);
    vt_volume[4] = THUNK(sl_get_mute);
    vt_bq[0] = THUNK(sl_bq_enqueue);
    vt_bq[1] = THUNK(sl_bq_clear);
    vt_bq[2] = THUNK(sl_bq_get_state);
    vt_bq[3] = THUNK(sl_bq_register);
}

void imp_slCreateEngine(ctx_t *c) {
    sl_tables();
    ST64(A(0), (uint64_t)&new_obj(0)->self_obj);
    rt_log("[sl] slCreateEngine\n");
    RET(SL_RESULT_SUCCESS);
}

const import_def_t imports_sl[] = {{"slCreateEngine", imp_slCreateEngine}, {NULL, NULL}};
