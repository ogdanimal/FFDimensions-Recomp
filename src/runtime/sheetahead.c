/* A map's picture sheets unpacked ahead on threads (B 12-27, docs/decomp/MAP-LOAD.md on the decomp branch; the stops at a map change).
 *
 * A map's data names its sheets: tiles, the far background, the background layer, the people. The game loads them one after the other: each a PNG of its own
 * (jni.c / jni32.c load_texture) and in Pixel Mode one of ours for the same sheet (pixpack_take). Right before it starts, the names are read out of the map's data
 * here, and one or two threads unpack both pictures of each sheet into the store (artkeep.c). For the game nothing changes: everything is there in the same
 * step, in the same order. When it comes to a sheet
 * - that is unpacked: it finds it in the store,
 * - that is being unpacked: it waits for it,
 * - that nobody has begun: it does it itself, as ever; so it is never slower than its own work.
 * The threads only read files and unpack. Which picture is shown and all work on it stay on the game's thread. They touch neither the game's memory nor the settings:
 * the paths of our pictures are worked out before (pixpack_paths). People who are not there at this point of the story are unpacked too (a map has two to eight
 * sheets of them, at most 31), because asking the game who appears would run its code out of turn. */
#include "win32.h"
#ifndef _WIN32
#include <pthread.h>
#include <unistd.h>
#else
#include <windows.h>
#endif
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "sheetahead.h"
#include "artkeep.h"
#include "edgeload.h"
#include "obbfile.h"
#include "overlay.h"
#include "pixpack.h"
#include "testhooks.h"
#include "../third_party/stb/stb_image.h"

void rt_log(const char *fmt, ...);  /* each engine defines it */

enum { JOBS = 48, THREADS = 3, OBB_KEY = 0x14 };
enum { WAITS, GAMES, OURS, DONE, GONE };  /* nobody has begun; the game's picture, then ours is being unpacked; both are there; the game does it itself */
typedef struct {
    char name[32];                          /* as the game asks for it */
    int64_t at; size_t size;                /* in the archive */
    char (*paths)[PIXPACK_PATH]; int np;    /* our pictures for it, the first that is there counts */
    int state, t, w, h;                     /* t: which path; -1 = none */
    const uint8_t *px; void *held;
} job_t;
static job_t g_job[JOBS];
static int g_n, g_next, g_busy, g_frames;
static size_t g_room, g_most;               /* unpacked for this map; more than g_most: the rest is left to the game */
static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_work = PTHREAD_COND_INITIALIZER, g_done = PTHREAD_COND_INITIALIZER;
static _Atomic(void *) g_obb;
static char g_obb_path[1024];
static int g_log, g_slow, g_threads = -1;

void sheetahead_open(const char *obb) {
    if (atomic_load(&g_obb) || !obb || strlen(obb) >= sizeof g_obb_path) return;
    void *h = ffobb_list(obb);
    if (!h) return;
    strcpy(g_obb_path, obb);
    atomic_store(&g_obb, h);
}

/* ---- the threads */
static size_t unpack_game(const job_t *j, int *tw, int *th) {  /* into the store, under the bytes that load_texture will get; -> bytes unpacked. tw, th: the texture's size */
    uint8_t *b = malloc(j->size ? j->size : 1);
    FILE *f = b ? obbfile_open(g_obb_path) : NULL;
    int ok = f && fseek(f, (long)j->at, SEEK_SET) == 0 && fread(b, 1, j->size, f) == j->size;
    if (f) obbfile_close(f);
    ok = ok && ov_apply_quiet(j->at, b, j->size) == 0;  /* a run with Dimensional Shuffle. What does not fit: the game's own reading says so */
    size_t room = 0;
    *tw = *th = 0;
    if (ok && j->size > 32) {
        for (size_t i = 0; i < j->size; i++) b[i] ^= OBB_KEY;
        const size_t head = !memcmp(b, "ICP", 3) ? 12 : !memcmp(b, "INP", 3) ? 4 : 0;
        artkeep_key k;
        int w = 0, h = 0, n = 0;
        void *held = NULL;
        if (head && stbi_info_from_memory(b + head, (int)(j->size - head), &w, &h, &n) && w <= 4096 && h <= 4096) {
            if (head == 12) { *tw = b[8] | b[9] << 8; *th = b[10] | b[11] << 8; }
            else for (*tw = *th = 1; *tw < w || *th < h;) { if (*tw < w) *tw *= 2; if (*th < h) *th *= 2; }
            artkeep_key_bytes(&k, b + head, j->size - head);
            if (artkeep_png(&k, b + head, j->size - head, &w, &h, &held)) room = (size_t)w * (size_t)h * 4;
            artkeep_give_back(held);
        }
    }
    free(b);
    return room;
}
static size_t unpack_ours(job_t *j, int tw, int th) {  /* as pixpack_take looks for it. Anything odd on the way: t stays -1, and pixpack_take does it (and says what it is) */
    for (int i = 0; i < j->np; i++) {
        artkeep_key k;
        if (!artkeep_key_file(&k, j->paths[i])) continue;
        int w = 0, h = 0, n = 0;
        void *held = NULL;
        const uint8_t *px = artkeep_take(&k, &w, &h, &held);
        if (!px) {
            const unsigned round = artkeep_round();
            FILE *f = fopen(j->paths[i], "rb");
            uint8_t *b = f && k.size && k.size < (64u << 20) ? malloc((size_t)k.size) : NULL;
            const int ok = b && fread(b, 1, (size_t)k.size, f) == k.size && fgetc(f) == EOF && stbi_info_from_memory(b, (int)k.size, &w, &h, &n) && w <= tw && h <= th;
            if (f) fclose(f);
            if (ok && round == artkeep_round()) px = artkeep_png(&k, b, (size_t)k.size, &w, &h, &held);
            free(b);
        }
        if (!px) return 0;
        j->px = px; j->held = held; j->w = w; j->h = h; j->t = i;
        return (size_t)w * (size_t)h * 4;
    }
    return 0;
}
static void *worker(void *u) {
    (void)u;  /* (no anycore() here: on Android these threads stay on the larger cores, as the game's own, which waits for them) */
    pthread_mutex_lock(&g_m);
    for (;;) {
        while (g_next < g_n && (g_job[g_next].state != WAITS || g_room > g_most)) { g_job[g_next].state = g_job[g_next].state == WAITS ? GONE : g_job[g_next].state; g_next++; }
        if (g_next >= g_n) { pthread_cond_wait(&g_work, &g_m); continue; }
        job_t *j = &g_job[g_next++];  /* (the list is not touched while one of us is busy: clear) */
        j->state = GAMES;
        g_busy++;
        pthread_mutex_unlock(&g_m);
        if (g_slow > 0) usleep((unsigned)g_slow * 1000u);
        int tw, th;
        size_t room = unpack_game(j, &tw, &th);
        pthread_mutex_lock(&g_m);
        j->state = OURS;
        pthread_cond_broadcast(&g_done);
        pthread_mutex_unlock(&g_m);
        if (j->np && tw && th) room += unpack_ours(j, tw, th);
        pthread_mutex_lock(&g_m);
        j->state = DONE;
        g_room += room;
        g_busy--;
        pthread_cond_broadcast(&g_done);
    }
    return NULL;
}
static int threads_wanted(void) {  /* beside the game's own: 2 from four cores on, 1 from two. A third brought nothing more on Windows, the Mac and Android (12-27) */
    const char *e = test_getenv("FFD_TEST_SHEETAHEAD");  /* TEST: that many, 0 = off */
    if (e && *e) return atoi(e) < 0 ? 0 : atoi(e) > THREADS ? THREADS : atoi(e);
#ifdef _WIN32
    SYSTEM_INFO s;
    GetSystemInfo(&s);
    const long n = (long)s.dwNumberOfProcessors;
#else
    const long n = sysconf(_SC_NPROCESSORS_ONLN);
#endif
    return n >= 4 ? 2 : n >= 2 ? 1 : 0;
}

/* ---- the game's thread */
static void leave_rest(void) { for (; g_next < g_n; g_next++) if (g_job[g_next].state == WAITS) g_job[g_next].state = GONE; }  /* (g_m held) */
static void clear(void) {  /* (g_m held) nothing waits, nobody is busy, everything is given back */
    leave_rest();
    while (g_busy) pthread_cond_wait(&g_done, &g_m);
    for (int i = 0; i < g_n; i++) { artkeep_give_back(g_job[i].held); free(g_job[i].paths); }
    memset(g_job, 0, sizeof g_job);
    g_n = g_next = 0;
}
static void add(const char *kind, int a, int b, int slot, int scenario, int map) {
    void *obb = atomic_load(&g_obb);
    job_t *j = &g_job[g_n];
    if (g_n >= JOBS) return;
    snprintf(j->name, sizeof j->name, "%s%d_%d.dat", kind, a, b);
    if (ffobb_find(obb, j->name, &j->at, &j->size) != 0) {  /* as the game: another palette that has no file of its own */
        snprintf(j->name, sizeof j->name, "%s%d_0.dat", kind, a);
        if (ffobb_find(obb, j->name, &j->at, &j->size) != 0) return;
    }
    for (int i = 0; i < g_n; i++) if (!strcmp(g_job[i].name, j->name)) return;
    if ((j->paths = malloc(PIXPACK_TRIES * sizeof *j->paths))) j->np = pixpack_paths(j->name, scenario, map, slot, j->paths);
    j->t = -1;
    j->state = WAITS;
    g_n++;
}
static double g_t0;  /* (only with the log) */
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6; }
static int be16(const uint8_t *p) { return (int16_t)(p[0] << 8 | p[1]); }
void sheetahead_map(int scenario, int map, const uint8_t *info) {
    if (g_threads < 0) {
        g_log = test_getenv("FFD_SHEETAHEAD_LOG") != NULL;
        const char *slow = test_getenv("FFD_TEST_SHEETAHEAD_SLOW_MS");  /* TEST: every sheet takes that much longer */
        g_slow = slow ? atoi(slow) : 0;
        g_threads = 0;
        for (int i = threads_wanted(); i > 0; i--) { pthread_t t; if (pthread_create(&t, NULL, worker, NULL) == 0) g_threads++; }
        g_most = artkeep_limit() / 2;
        rt_log("sheetahead: %d threads unpack a map's sheets\n", g_threads);
    }
    if (g_log) g_t0 = now_ms();
    if (!g_threads || !g_most || !atomic_load(&g_obb) || !info) return;
    /* the map's block (docs/decomp/DATAFILES.md 2c): its header and layers, then the events */
    const uint8_t *p = info - 4;
    const size_t head = (size_t)p[0] << 24 | (size_t)p[1] << 16 | (size_t)p[2] << 8 | p[3];
    if (head < 40 || head > (4u << 20)) return;
    const uint8_t *const events = info + head;
    p = info + 4;
    const int w = be16(p), h = be16(p + 2);
    p += 4 + 2 + 4 + 7;
    const int layers = *p++;
    const uint8_t *l = p;
    p += 7 * layers;
    if (w < 0 || h < 0) return;
    for (int i = 0; i < layers; i++, l += 7) if (l[0]) p += (size_t)w * (size_t)h * (size_t)(2 + (l[1] != 0) + (l[2] != 0));
    if (p + 20 > events) return;
    p += 6;
    pthread_mutex_lock(&g_m);
    clear();
    for (int i = 0; i < 2; i++, p += 2) if ((int8_t)p[0] >= 0) add("mc", p[0], p[1], i, scenario, map);
    for (int i = 0; i < 2; i++, p += 3) if (p[0]) add("feimg", p[1], p[2], -1, scenario, map);
    p = events;
    for (int n = *p++; n > 0; n--) {
        if (p[7] == 0 && be16(p + 0x2b) >= 0) add("fldchr", be16(p + 0x2b), p[0x2d], -1, scenario, map);
        int lines = p[0x3f] << 8 | p[0x40];
        for (p += 0x41; lines > 0; lines--) p += 1 + p[0];
    }
    g_room = 0;
    g_frames = 0;
    if (g_log) rt_log("sheetahead: map %d-%d: %d sheets\n", scenario, map, g_n);
    pthread_cond_broadcast(&g_work);
    pthread_mutex_unlock(&g_m);
}
static job_t *job_of(const char *name) {  /* (g_m held) with or without .dat */
    const size_t n = strcspn(name, ".");
    for (int i = 0; i < g_n; i++) if (strcspn(g_job[i].name, ".") == n && !strncmp(g_job[i].name, name, n)) return &g_job[i];
    return NULL;
}
void sheetahead_want(const char *name) {
    if (!g_n || !name) return;  /* (g_n: written by the game's thread alone) */
    pthread_mutex_lock(&g_m);
    job_t *j = job_of(name);
    const char *how = !j ? "not on the list" : j->state == WAITS ? "not begun" : j->state == GAMES ? "waited for" : j->state == GONE ? "left out" : "ready";
    if (j && j->state == WAITS) j->state = GONE;
    while (j && j->state == GAMES) pthread_cond_wait(&g_done, &g_m);
    pthread_mutex_unlock(&g_m);
    if (g_log) rt_log("sheetahead: %s: %s\n", name, how);
}
int sheetahead_ours(const char *name, const char *paths, size_t stride, int n, int *t, const uint8_t **px, int *w, int *h, void **held) {
    if (!g_n) return 0;
    int ok = 0;
    pthread_mutex_lock(&g_m);
    job_t *j = job_of(name);
    while (j && (j->state == GAMES || j->state == OURS)) pthread_cond_wait(&g_done, &g_m);
    if (j && j->state == DONE && j->held && j->np == n) {
        ok = 1;
        for (int i = 0; i < n && ok; i++) ok = !strcmp(j->paths[i], paths + (size_t)i * stride);
        if (ok) { *t = j->t; *px = j->px; *w = j->w; *h = j->h; *held = j->held; j->held = NULL; }
    }
    pthread_mutex_unlock(&g_m);
    return ok;
}
void sheetahead_frame(void) {
    if (g_log && g_t0 != 0) { rt_log("sheetahead: %.1f ms from the start of the map's data to the end of the picture\n", now_ms() - g_t0); g_t0 = 0; }
    if (!g_n || ++g_frames <= 2) return;
    pthread_mutex_lock(&g_m);
    leave_rest();
    if (!g_busy) clear();  /* (else in one of the next pictures: nobody waits here) */
    pthread_mutex_unlock(&g_m);
}
void sheetahead_stop(void) {
    if (!g_n) return;
    pthread_mutex_lock(&g_m);
    const int busy = g_busy, left = g_n - g_next;
    clear();
    pthread_mutex_unlock(&g_m);
    if (g_log) rt_log("sheetahead: stopped: %d were being unpacked, %d not begun\n", busy, left);
}
