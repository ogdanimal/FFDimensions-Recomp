/* The update's states (src/host/update.c) from the first question to the end of the game, in a made-up world: GitHub, the clock, the system's part (unpack, try,
 * swap), the settings file and SDL's threads are stand-ins. A job can be held at every point it passes, so a press, a Cancel or the end of the game meets
 * exactly that moment. What the game does between two starts (all its variables gone, files and settings stay) is start() here. Run by update-core-test.sh */
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int64_t g_day = 20000;  /* the clock: days since 1970 */
static time_t fake_time(time_t *t) { (void)t; return (time_t)(g_day * 86400 + 5); }
#include "host/update_ver.h"
#define update_ver_own real_own
#define update_ver_release real_release
#include "host/update_ver.c"
#undef update_ver_own
#undef update_ver_release
static const char *g_own = "0.9.6"; static int g_release = 1;
const char *update_ver_own(void) { return g_own; }
int update_ver_release(void) { return g_release; }
#define time(t) fake_time(t)
#include "host/update.c"
#undef time
#include "runtime/sha256.h"
#include "third_party/monocypher/monocypher-ed25519.h"

static atom_int n, bad; static const char *g_case = ""; static char g_where[200];
static int is_(int ok, const char *what, int line) { n++; if (!ok) { bad++; printf("FAILED: %s%s%s: %s (line %d)\n", g_case, g_where[0] ? ", " : "", g_where, what, line); } return ok; }
#define is(ok, what) is_(!!(ok), what, __LINE__)
static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t g_c = PTHREAD_COND_INITIALIZER;
#define LOCKED(x) do { pthread_mutex_lock(&g_m); x; pthread_mutex_unlock(&g_m); } while (0)
static void nap(int us) { struct timespec t = {0, us * 1000L}; nanosleep(&t, NULL); }

/* ---- the points: a job's thread passes at("name"); the case may hold it there ---- */
static char g_trail[4000]; static const char *g_hold; static int g_held;
static void at(const char *p) {
    pthread_mutex_lock(&g_m);
    if (strlen(g_trail) + strlen(p) + 2 < sizeof g_trail) { strcat(g_trail, p); strcat(g_trail, " "); }
    if (g_hold && !strcmp(g_hold, p)) { g_held = 1; pthread_cond_broadcast(&g_c); while (g_hold && !strcmp(g_hold, p)) pthread_cond_wait(&g_c, &g_m); g_held = 0; pthread_cond_broadcast(&g_c); }
    pthread_mutex_unlock(&g_m);
}
static void hold(const char *p) { LOCKED(g_hold = p); }
static int held(void) { int h; LOCKED(h = g_held); return h; }
static void go(void) { pthread_mutex_lock(&g_m); g_hold = NULL; pthread_cond_broadcast(&g_c); while (g_held) pthread_cond_wait(&g_c, &g_m); pthread_mutex_unlock(&g_m); }

/* ---- SDL ---- */
struct SDL_Thread { pthread_t t; int (*f)(void *); void *u; };
static SDL_Thread g_t[4000]; static int g_nt, g_joined, g_no_thread, g_delays;
static __thread int t_job; static __thread void *t_u;
static void *run(void *u) { SDL_Thread *t = u; t_job = 1; t_u = t->u; t->f(t->u); return NULL; }
int SDL_GetAtomicInt(SDL_AtomicInt *a) { return __atomic_load_n(&a->value, __ATOMIC_SEQ_CST); }
static int is_over(const SDL_AtomicInt *a) { return a == &((job_t *)t_u)->over; }  /* only the step that decides who clears up is a point, not the note about the line */
int SDL_SetAtomicInt(SDL_AtomicInt *a, int v) { const int p = t_job && is_over(a); if (p) at("over"); const int o = __atomic_exchange_n(&a->value, v, __ATOMIC_SEQ_CST); if (p) at("after"); return o; }
int SDL_AddAtomicInt(SDL_AtomicInt *a, int v) { return __atomic_fetch_add(&a->value, v, __ATOMIC_SEQ_CST); }
SDL_Thread *SDL_CreateThread(int (*f)(void *), const char *name, void *u) { (void)name; if (g_no_thread) return NULL; SDL_Thread *t = &g_t[g_nt++]; t->f = f; t->u = u; return pthread_create(&t->t, NULL, run, t) ? NULL : t; }
void SDL_DetachThread(SDL_Thread *t) { (void)t; }
void SDL_Delay(unsigned ms) { (void)ms; g_delays++; nap(300); }
static void join(void) { while (g_joined < g_nt) pthread_join(g_t[g_joined++].t, NULL); if (g_nt > 3900) g_nt = g_joined = 0; }

/* ---- the rest of the game ---- */
settings_t g_settings; static settings_t g_file; static int g_saves, g_save_fails;  /* g_file: settings.ini */
int settings_save(void) { g_saves++; if (g_save_fails) return -1; g_file = g_settings; return 0; }
static char g_root[1000]; const char *datadir_root(void) { return g_root; }
static int g_refused; int datadir_refused(void) { return g_refused; }
static int g_scripted; int dl_scripted(void) { return g_scripted; }
static int g_reopens; void reopen_request(void) { g_reopens++; setenv("FFD_REOPEN_ASK", "1", 1); }
int update_fake(void) { return 0; } void update_fake_get(update_info_t *o) { (void)o; } void update_fake_do(int w) { (void)w; }
static char g_log[20000]; void rt_log(const char *f, ...) { va_list a; va_start(a, f); LOCKED(const size_t k = strlen(g_log); if (k < sizeof g_log - 300) vsnprintf(g_log + k, 300, f, a)); va_end(a); }
static int g_line, g_foreign;  /* the line for one request at a time, as in packdl_job.c; foreign: somebody else's download has it */
int dl_line_take(const atom_int *stop) { at("line"); for (;;) { int got; LOCKED(got = !g_line; if (got) g_line = 1); if (got) return 1; if (*stop) return 0; nap(200); } }
void dl_line_free(void) { at("free"); LOCKED(g_line = 0); }

/* ---- GitHub: one release g_v, or none ---- */
#define DL "https://github.com/ogdanimal/FFDimensions-Recomp/releases/download/"
static const char *g_v = "0.9.7"; static int g_server;  /* what the server says: 0 all is well, 1 no internet, 2 busy, 3 no release, 4 no signature */
static int g_asked, g_lists, g_packs, g_requests, g_cancels, g_wrong_cancels; static uint8_t g_pack[5000];
static void b64(const uint8_t *d, size_t len, char *o) {
    static const char a[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (size_t i = 0; i < len; i += 3) { const uint32_t v = (uint32_t)d[i] << 16 | (i + 1 < len ? (uint32_t)d[i + 1] << 8 : 0) | (i + 2 < len ? d[i + 2] : 0); *o++ = a[v >> 18]; *o++ = a[v >> 12 & 63]; *o++ = i + 1 < len ? a[v >> 6 & 63] : '='; *o++ = i + 2 < len ? a[v & 63] : '='; }
    *o = 0;
}
static void sign(const char *text, char *file, size_t room, char key[60]) {  /* a key that is no secret */
    uint8_t seed[32], sk[64], pk[32], k[42], s[74], h[64], over[80], all[64]; char a[120], b[100];
    memset(seed, 7, 32); crypto_ed25519_key_pair(sk, pk, seed); memcpy(k, "Ed12345678", 10); memcpy(k + 10, pk, 32); if (key) b64(k, 42, key);
    memcpy(s, "ED12345678", 10); crypto_blake2b(h, 64, (const uint8_t *)text, strlen(text)); crypto_ed25519_sign(s + 10, sk, h, 64);
    memcpy(over, s + 10, 64); memcpy(over + 64, "x", 1); crypto_ed25519_sign(all, sk, over, 65); b64(s, 74, a); b64(all, 64, b);
    snprintf(file, room, "untrusted comment: x\n%s\ntrusted comment: x\n%s\n", a, b);
}
static void sha(const void *d, size_t len, char hex[65]) { sha256_t s; sha256_init(&s); sha256_update(&s, d, len); sha256_hex(&s, hex); }
static const char k_notes[] = "- Battles start faster.\n";
const char k_update_package[] = "FFDimensions-linux-x64-v%s.tar.gz";
void net_cancel(void) { LOCKED(g_cancels++; if (!g_line || g_foreign) g_wrong_cancels++); }  /* wrong: our job hasn't the line, so it could be somebody else's request. With the line and between two requests it does nothing */
int net_fetch(const char *url, int64_t from, const char *ifr, const atom_int *stop, const net_sink_t *k) {
    char body[6000], sums[1000], h[65], hn[65], name[100]; const void *b = body; size_t len;
    const char *f = strrchr(url, '/') + 1, *what = !strncmp(f, "releases?", 9) ? "list" : !strcmp(f, "SHA256SUMS") ? "sums" : !strcmp(f, "NOTES.txt") ? "notes" : strstr(f, ".minisig") ? "sig" : "pack";
    (void)from; (void)ifr;
    LOCKED(g_asked++; g_requests++; if (!strcmp(what, "list")) g_lists++; if (!strcmp(what, "pack")) g_packs++);
    is(g_line == 1, "a request without the line");
    at(what);  /* the request waits for its answer */
    int rc = NET_OK; net_head_t hd = {.status = g_server == 2 ? 503 : 200};
    sha(g_pack, sizeof g_pack, h); sha(k_notes, strlen(k_notes), hn); snprintf(name, sizeof name, k_update_package, g_v); snprintf(sums, sizeof sums, "%s  %s\n%s  NOTES.txt\n", h, name, hn);
    if (!strcmp(what, "list")) {
        if (g_server == 3) strcpy(body, "[]");
        else snprintf(body, sizeof body, "[{\"tag_name\":\"v%s\",\"draft\":false,\"assets\":[{\"name\":\"%s\",\"size\":%d},{\"name\":\"SHA256SUMS\",\"size\":1}%s,{\"name\":\"NOTES.txt\",\"size\":1}]}]", g_v, name, (int)sizeof g_pack, g_server == 4 ? "" : ",{\"name\":\"SHA256SUMS.minisig\",\"size\":1}");
    } else if (!strcmp(what, "sums")) strcpy(body, sums);
    else if (!strcmp(what, "sig")) sign(sums, body, sizeof body, NULL);
    else if (!strcmp(what, "notes")) strcpy(body, k_notes);
    if (!strcmp(what, "pack")) { b = g_pack; len = sizeof g_pack; } else len = strlen(body);
    hd.length = (int64_t)len;
    if (*stop) rc = NET_STOPPED;
    else if (g_server == 1) rc = NET_OFFLINE;
    else if (k->head(k->u, &hd)) rc = NET_STOPPED;
    else if (hd.status == 200 && (k->data(k->u, b, len / 2) || (!strcmp(what, "pack") ? at("half") : (void)0, *stop) || k->data(k->u, (const uint8_t *)b + len / 2, len - len / 2))) rc = NET_STOPPED;
    LOCKED(g_requests--);
    return rc;
}

/* ---- the system's part. g_new: the unpacked version that lies beside the old one ---- */
static char g_new[24]; static int g_can, g_unpack, g_try, g_swap, g_swaps, g_closings, g_lives, g_unpacking; static char g_back[24];
update_why_t update_sys_can(int64_t s) { (void)s; at("can"); return (update_why_t)g_can; }
update_why_t update_sys_unpack(const uint8_t *f, size_t len, const char *v, const atom_int *stop, atom_i64 *done) {
    is(len == sizeof g_pack && !memcmp(f, g_pack, len), "the package as it was sent");
    LOCKED(is(!g_unpacking, "two unpack at once"); g_unpacking = 1; g_new[0] = 0);
    at("unpack");
    update_why_t r = (update_why_t)g_unpack;
    if (r == UPDATE_FINE && *stop) r = UPDATE_BROKEN_OFF;
    if (r == UPDATE_FINE) LOCKED(snprintf(g_new, sizeof g_new, "%s", v));
    LOCKED(g_unpacking = 0);
    *done = (int64_t)len;
    at("unpacked");
    return r;
}
update_why_t update_sys_try(const atom_int *stop) { at("try"); const update_why_t r = *stop ? UPDATE_BROKEN_OFF : (update_why_t)g_try; at("tried"); return r; }
void update_sys_drop(void) { LOCKED(is(!g_unpacking, "taken away while it is being unpacked"); g_new[0] = 0); }
int update_sys_swap(void) { g_swaps++; is(g_new[0], "there is something to swap"); return g_swap; }
int update_sys_start(int c, char **v) { (void)c; (void)v; return -1; }
static int g_boots, g_guard = -1; int update_sys_boot(char b[24]) { g_boots++; snprintf(b, 24, "%s", g_back); return g_guard; }
static uint64_t g_ticks = 5000; unsigned long SDL_GetTicks(void) { return g_ticks; }
void update_sys_lives(void) { g_lives++; } void update_sys_closing(void) { g_closings++; }
static int g_check; int update_sys_check(void) { return g_check; }

/* ---- one start of the game ---- */
static update_info_t I;
static update_state_t get(void) { update_get(&I); return I.state; }
static int kept(void) { char p[1200]; snprintf(p, sizeof p, "%s/update-found", g_root); return access(p, F_OK) == 0; }
static void start(void) {  /* the program is new, what lies on the disk is not */
    join(); is(!SDL_GetAtomicInt(&g_running), "all threads are counted"); is(!g_line || g_foreign, "the line is free"); is(!g_requests, "no request is left");
    g_j = NULL; memset(&g_f, 0, sizeof g_f); g_later = 0; g = (update_info_t){.state = UPDATE_OFF, .why = UPDATE_OWN_BUILD, .notes = "", .left = ""};
    g_settings = g_file; g_trail[0] = g_log[0] = 0; g_asked = g_lists = g_packs = g_cancels = 0; g_swaps = g_closings = g_reopens = 0; g_delays = 0; g_new[0] = 0;  /* (update_sys_boot has cleared up) */
    update_begin();
}
static void settle(void) {  /* until no job is under way: the page asks once a frame */
    for (int i = 0; i < 20000; i++) { get(); if (!g_j && !SDL_GetAtomicInt(&g_running)) return; nap(100); }
    is(0, "it comes to rest");
}
static int until(const char *p) {  /* the job is held at p */
    for (int i = 0; i < 20000; i++) { get(); if (held()) return 1; if (!g_j && !SDL_GetAtomicInt(&g_running)) break; nap(100); }
    char t[60]; snprintf(t, sizeof t, "it comes to \"%s\"", p); is(0, t); return 0;
}
static void until_unseen(const char *p) { for (int i = 0; i < 20000 && !held(); i++) nap(100); (void)p; is(held(), "it comes there"); }  /* the same, but the page hasn't asked since */
static void frames(void) { for (int i = 0; i < 20; i++) { get(); nap(50); } }
static void quit(void) { update_end(); join(); is(!SDL_GetAtomicInt(&g_running) && !g_line, "nothing runs on"); }
static void fresh(int look) {  /* a player who has never been asked (0), said yes (1) or no (2) */
    go(); join(); if (g_foreign) { g_foreign = 0; g_line = 0; }
    memset(&g_file, 0, sizeof g_file); g_file.update_look = look; g_settings = g_file; g_day = 20000; g_own = "0.9.6"; g_v = "0.9.7"; g_release = 1; g_server = 0;
    g_can = g_unpack = g_try = 0; g_swap = 0; g_save_fails = g_refused = g_scripted = g_no_thread = 0; g_back[0] = 0; g_wrong_cancels = 0; g_lives = 0; g_j = NULL;
    static const char *const e[] = {"RECOMPLAUNCHER", "RECOMPLAUNCHER_DATA", "FFD_UPDATE_BACK", "FFD_UPDATE_NOW", "FFD_REOPEN_ASK", "FFD_UPDATE_TEST_URL"};
    for (size_t i = 0; i < sizeof e / sizeof *e; i++) unsetenv(e[i]);
    char p[1200]; snprintf(p, sizeof p, "%s/update-found", g_root); chmod(g_root, 0755); remove(p); snprintf(p, sizeof p, "%s/update-told", g_root); remove(p); g_where[0] = 0;
}
static void found(const char *what) { settle(); is(I.state == UPDATE_FOUND && I.can && !strcmp(I.version, g_v) && !strcmp(I.notes, k_notes) && I.size == sizeof g_pack, what); }
#define RUN(name) static void name(void)

/* ---- the cases ---- */
RUN(question) {
    fresh(0); start(); frames(); is(I.state == UPDATE_ASK && !I.yes, "it asks"); quit(); start(); is(get() == UPDATE_ASK, "and again at the next start"); is(!g_asked, "nothing has gone online"); is(!g_nt || g_joined == g_nt, "no thread");
    update_answer(1); is(get() == UPDATE_LOOKING || I.state == UPDATE_FOUND, "Yes looks at once"); found("and finds"); is(!I.quiet && I.yes && g_lists == 1, "one look, a mark"); is(g_file.update_look == 1 && g_file.update_last == 20000, "both are kept"); quit();
}
RUN(no) {
    fresh(0); start(); update_answer(0); is(get() == UPDATE_OFF && I.why == UPDATE_FINE && !I.yes && g_file.update_look == 2, "No"); quit();
    for (int i = 0; i < 3; i++) { start(); frames(); is(I.state == UPDATE_OFF && !g_asked, "no request, today or later"); quit(); g_day++; }
}
RUN(no_and_look_now) {
    fresh(2); start(); update_look(); found("Look now looks this one time"); is(!I.yes && !kept(), "nothing stays"); quit(); start(); frames(); is(I.state == UPDATE_OFF && !g_asked, "the next start is quiet"); quit();
}
RUN(once_a_day) {
    fresh(1); start(); found("the day's look"); is(g_lists == 1 && kept(), "one look"); quit();
    for (int i = 0; i < 3; i++) { start(); found("the mark comes again"); is(!g_asked && !I.quiet, "without a request"); quit(); }
    g_day++; start(); found("the next day"); is(g_lists == 1, "one look"); quit(); g_day += 400; start(); found("much later"); is(g_lists == 1, "one look"); quit();
}
RUN(clock_goes_back) {
    fresh(1); start(); settle(); quit(); g_day--; start(); found("the clock went back"); is(g_lists == 1, "one look for that day"); quit();
    for (int i = 0; i < 3; i++) { start(); found("again"); is(!g_asked, "and no more"); quit(); }
    g_day++; start(); settle(); is(g_lists == 1, "forward again: one"); quit(); start(); settle(); is(!g_asked, "and no more"); quit();
    g_day = 0; start(); settle(); is(g_lists == 0 || g_lists == 1, "a clock that stands at 1970"); quit(); start(); settle(); is(g_lists == 0, "doesn't look at every start"); quit();
}
RUN(midnight_during_the_look) {
    fresh(1); hold("list"); start(); until("list"); g_day++; go(); found("the answer comes after midnight"); quit(); start(); settle(); is(!g_asked, "no second look on that day"); quit();
}
RUN(no_answer) {
    static const int s[] = {1, 2, 3, 4}; static const update_state_t pressed[] = {UPDATE_FAILED, UPDATE_FAILED, UPDATE_NEWEST, UPDATE_FOUND};
    for (int i = 0; i < 4; i++) {
        fresh(1); g_server = s[i]; snprintf(g_where, sizeof g_where, "server %d", s[i]); start(); settle();
        is(I.state == (i < 2 ? UPDATE_IDLE : pressed[i]), "the day's own look says nothing of a failure"); is(i != 3 || !I.can, "without a signature only the page"); is(!kept(), "nothing is kept");
        update_look(); settle(); is(I.state == pressed[i] && (i || I.why == UPDATE_OFFLINE) && (i != 1 || I.why == UPDATE_BUSY), "a pressed one says it"); quit();
        start(); settle(); is(i == 0 || i == 3 ? 1 : !g_asked, "the day's look is used up when the server has answered"); quit();
    }
}
RUN(known_version_stays_offline) {
    fresh(1); start(); settle(); quit(); g_day++; g_server = 1; start(); found("no internet the next day: the known version stays"); is(kept(), "kept"); quit();
    g_server = 2; start(); found("busy: the known version stays"); quit(); g_server = 3; g_day++; start(); settle(); is(I.state == UPDATE_NEWEST && !kept(), "taken back: it goes"); quit(); start(); settle(); is(I.state == UPDATE_IDLE, "and stays away"); quit();
}
RUN(later) {
    fresh(1); start(); found("found"); update_later(); is(get() == UPDATE_FOUND && I.quiet, "no mark, still in the settings"); quit(); start(); settle(); is(I.state == UPDATE_IDLE && !g_asked, "nor at the next start of that day"); quit();
    g_day++; start(); found("the next day"); is(!I.quiet, "the mark is back"); update_later(); update_look(); found("Look now after Later"); is(!I.quiet, "the mark is back, too"); quit();
}
RUN(skip) {
    fresh(1); start(); found("found"); update_skip(); is(get() == UPDATE_FOUND && I.quiet && !strcmp(g_file.update_skip, "0.9.7"), "skipped"); quit(); start(); settle(); is(I.state == UPDATE_IDLE && !g_asked, "quiet"); quit();
    g_day++; start(); found("the next day"); is(I.quiet, "no mark"); quit(); start(); found("kept"); is(I.quiet, "still no mark"); quit(); g_day++; g_v = "0.9.8"; start(); found("a newer one"); is(!I.quiet, "has its mark"); quit();
}
RUN(off_later_on) {
    fresh(1); start(); found("found"); update_answer(0); is(get() == UPDATE_OFF && !kept(), "Off: all is gone"); quit(); start(); frames(); is(I.state == UPDATE_OFF && !g_asked, "quiet"); update_answer(1); found("On again looks at once"); quit();
}
RUN(off_while_it_looks) {
    static const char *const p[] = {"line", "list", "sums", "sig", "notes", "can", "free", "over", "after"};
    for (size_t i = 0; i < sizeof p / sizeof *p; i++) {
        fresh(1); snprintf(g_where, sizeof g_where, "held at %s", p[i]); hold(p[i]); start(); if (!until(p[i])) { go(); quit(); continue; }
        update_answer(0); is(get() == UPDATE_OFF, "Off at once"); go(); join(); frames(); is(I.state == UPDATE_OFF && !kept() && g_file.update_look == 2, "nothing comes after it"); is(!g_wrong_cancels, "nobody else's request is ended"); quit();
        start(); frames(); is(!g_asked && I.state == UPDATE_OFF, "the next start is quiet"); quit();
    }
}
/* everything from the press on Update on; `again`: the found version comes from an earlier start, so a look goes before it */
static const char *const k_load[] = {"line", "can", "pack", "half", "unpack", "unpacked", "try", "tried", "free", "over", "after"}, *const k_look[] = {"line", "list", "sums", "sig", "notes", "can"};
static void ready_for_update(int again) { fresh(1); start(); found("found"); if (again) { quit(); start(); found("kept"); } g_trail[0] = 0; }
static void cancel_at(const char *p, int again, int unseen) {
    ready_for_update(again); snprintf(g_where, sizeof g_where, "%s, held at %s%s", again ? "kept version" : "fresh version", p, unseen ? ", not seen yet" : "");
    hold(p); update_start(); if (unseen) until_unseen(p); else if (!until(p)) { go(); quit(); return; }
    const int was = unseen ? UPDATE_CHECKING : get(), ready = was == UPDATE_READY; is(was == UPDATE_LOADING || was == UPDATE_CHECKING || (ready && (!strcmp(p, "after") || !strcmp(p, "free"))), "loading or checking");
    update_cancel(); if (!ready) is(get() == UPDATE_FOUND && I.can && !I.quiet, "back to the version at once"); go(); join(); frames();
    if (ready) { quit(); is(!g_new[0], "ready, and the player quits: taken away"); return; }
    is(I.state == UPDATE_FOUND, "and it stays there"); is(!g_new[0], "nothing is left beside the game"); is(!g_wrong_cancels, "nobody else's request is ended"); is(g_file.update_failed[0] == 0, "no failure");
    update_start(); settle(); is(I.state == UPDATE_READY && !strcmp(g_new, "0.9.7"), "a second press works"); quit(); is(!g_new[0], "taken away at the end");
}
RUN(cancel) { for (size_t i = 0; i < sizeof k_load / sizeof *k_load; i++) for (int u = 0; u < 2; u++) cancel_at(k_load[i], 0, u); for (size_t i = 0; i < sizeof k_look / sizeof *k_look; i++) for (int u = 0; u < 2; u++) cancel_at(k_look[i], 1, u); }
RUN(cancel_and_press_again_at_once) {  /* the first job hasn't ended yet when the second begins */
    for (size_t i = 0; i < sizeof k_load / sizeof *k_load; i++) {
        ready_for_update(0); snprintf(g_where, sizeof g_where, "held at %s", k_load[i]); hold(k_load[i]); update_start(); if (!until(k_load[i]) || I.state == UPDATE_READY) { go(); quit(); continue; }
        update_cancel(); LOCKED(g_hold = ""); update_start(); { const int st = get(); is(st == UPDATE_LOADING || st == UPDATE_CHECKING || st == UPDATE_READY, "it goes again"); }  /* (nothing holds the second one: on a busy machine it may be there already) */ go(); settle(); is(I.state == UPDATE_READY && !strcmp(g_new, "0.9.7"), "the second one gets there"); quit();
    }
}
RUN(update_while_it_looks) {
    fresh(1); hold("list"); start(); until("list"); update_start(); is(get() == UPDATE_LOOKING, "no version yet: nothing happens"); update_cancel(); is(get() == UPDATE_LOOKING, "nor does Cancel"); update_skip(); is(!g_file.update_skip[0], "nor Skip"); is(!update_finish(), "nor the end");
    go(); found("the look goes on"); is(!g_packs && g_lists == 1, "one look, no package"); quit();
    fresh(1); start(); found("found"); hold("list"); update_look(); until("list"); update_start(); is(get() == UPDATE_LOOKING, "Look now, then Update"); go(); found("found again"); is(!g_packs, "no package"); quit();
}
RUN(look_while_it_loads) {
    for (size_t i = 0; i < sizeof k_load / sizeof *k_load; i++) {
        ready_for_update(0); snprintf(g_where, sizeof g_where, "held at %s", k_load[i]); hold(k_load[i]); update_start(); if (!until(k_load[i]) || I.state == UPDATE_READY) { go(); quit(); continue; }
        update_look(); go(); settle(); is(I.state == UPDATE_FOUND, "Look now in the middle"); is(!g_new[0], "the load is gone"); quit();
        ready_for_update(0); hold(k_load[i]); update_start(); until_unseen(k_load[i]); update_answer(0); is(get() == UPDATE_OFF, "Off in the middle"); go(); join(); frames(); is(I.state == UPDATE_OFF && !g_new[0], "the load is gone, too"); quit();
    }
    ready_for_update(0); snprintf(g_where, sizeof g_where, "ready"); update_start(); settle(); is(I.state == UPDATE_READY, "ready"); update_look(); settle(); quit(); is(!g_new[0], "Look now when all is ready: taken away at the end");
    ready_for_update(0); update_start(); settle(); update_answer(0); quit(); is(!g_new[0], "Off when all is ready: taken away at the end");
}
RUN(failures) {
    static const struct { int *what, why; } f[] = {{&g_can, UPDATE_NO_ROOM}, {&g_can, UPDATE_SECOND_GAME}, {&g_unpack, UPDATE_DISK}, {&g_unpack, UPDATE_SECOND_GAME}, {&g_try, UPDATE_REFUSED}, {&g_server, 1}, {&g_server, 2}};
    for (size_t i = 0; i < sizeof f / sizeof *f; i++) {
        ready_for_update(0); snprintf(g_where, sizeof g_where, "failure %d", (int)i); *f[i].what = f[i].why; update_start(); settle(); const int why = i == 5 ? UPDATE_OFFLINE : i == 6 ? UPDATE_BUSY : f[i].why;
        is(I.state == UPDATE_FAILED && (int)I.why == why, "it says why"); is(!g_new[0] && !g_file.update_failed[0], "nothing is left, no mark against the version"); *f[i].what = 0; update_look(); found("another try"); update_start(); settle(); is(I.state == UPDATE_READY, "works"); quit();
    }
}
RUN(second_game) {
    fresh(1); g_can = UPDATE_SECOND_GAME; start(); settle(); is(I.state == UPDATE_FOUND && !I.can && I.why == UPDATE_SECOND_GAME, "found, but it can't be done now"); update_start(); is(get() == UPDATE_FOUND && !g_packs, "Update does nothing"); quit();
    g_can = 0; start(); found("the next start asks the system again"); quit();
}
RUN(all_the_way) {
    ready_for_update(0); update_start(); is(I.state != UPDATE_READY && !update_finish(), "not before it is ready"); settle(); is(I.state == UPDATE_READY && I.done == I.size, "ready");
    is(update_finish() == 1 && g_reopens == 1, "the game closes"); is(!strcmp(g_file.update_failed, "0.9.7"), "noted until it has run"); update_end(); join(); is(!strcmp(g_new, "0.9.7"), "the new version stays there"); is(update_main_end(0) == 0 && g_swaps == 1 && !g_closings, "one swap");
    is(!getenv("FFD_UPDATE_NOW") && !getenv("FFD_REOPEN_ASK"), "nothing is left in the environment"); g_own = "0.9.7"; start(); settle(); is(I.state == UPDATE_IDLE && !g_file.update_failed[0], "the new version runs: no mark, the note is gone"); is(!g_asked && !kept(), "no request; what was kept has gone"); quit();
    ready_for_update(0); update_start(); settle(); g_swap = -1; update_finish(); update_end(); join(); is(update_main_end(0) == 0 && getenv("FFD_REOPEN_ASK"), "it didn't come in: this version opens again"); g_swap = 7; setenv("FFD_UPDATE_NOW", "0.9.7", 1); is(update_main_end(0) == 7, "the guard's own code"); g_new[0] = 0;
    unsetenv("FFD_REOPEN_ASK"); start(); frames(); is(I.state == UPDATE_WENT_BACK && I.why == UPDATE_NOT_SWAPPED && !strcmp(I.version, "0.9.7") && !g_asked && !g_file.update_failed[0], "the next start says that the last step was refused"); quit(); start(); settle(); is(I.state != UPDATE_WENT_BACK, "once"); quit();
    ready_for_update(0); update_start(); settle(); g_swap = UPDATE_STAYS(UPDATE_SAVES); update_need(5000000); update_finish(); update_end(); join(); update_main_end(0); start(); frames(); is(I.state == UPDATE_WENT_BACK && I.why == UPDATE_SAVES && I.need >= 5000000 && I.need < 5002000, "a better reason, with the room that is missing"); quit(); g_new[0] = 0;
    ready_for_update(0); update_start(); settle(); g_swap = UPDATE_STAYS(UPDATE_REFUSED); update_finish(); update_end(); join(); update_main_end(0); start(); frames(); is(I.state == UPDATE_WENT_BACK && I.why == UPDATE_REFUSED && !strcmp(g_file.update_failed, "0.9.7"), "it was in and could not be started: failed, not offered again"); quit(); g_new[0] = 0;
    fresh(1); setenv("FFD_UPDATE_BACK", "0.9.6", 1); start(); frames(); is(I.state == UPDATE_WENT_BACK && I.why == UPDATE_NO_WAY_BACK && !strcmp(I.version, "0.9.6") && !g_file.update_failed[0], "this very version, and no way back"); quit();
    fresh(1); g_can = UPDATE_LEFTOVERS; update_left("game.update, game.update.txt"); start(); settle(); is(I.state == UPDATE_FOUND && !I.can && I.why == UPDATE_LEFTOVERS && !strcmp(I.left, "game.update, game.update.txt"), "with its names"); quit(); g_can = 0;
    ready_for_update(1); update_start(); settle(); is(I.state == UPDATE_READY && g_lists == 1 && g_packs == 1, "a kept version: one look, one package"); quit(); is(!g_new[0], "and the player quits instead");
}
RUN(went_back) {
    fresh(1); start(); settle(); quit(); strcpy(g_file.update_failed, "0.9.7"); strcpy(g_back, "0.9.7"); is(update_boot(1, (char *[]){"ffd", NULL}) == -1, "the game goes on"); g_day++; start(); frames(); is(I.state == UPDATE_WENT_BACK && !strcmp(I.version, "0.9.7") && !g_asked, "it says so, without a look"); quit(); g_back[0] = 0;
    start(); found("the next start"); is(I.quiet, "no mark for that version"); quit(); g_day++; g_v = "0.9.8"; start(); found("a newer one"); is(!I.quiet, "has its mark"); quit();
}
RUN(taken_back_meanwhile) {
    ready_for_update(1); g_server = 3; update_start(); settle(); is(I.state == UPDATE_NEWEST && !g_packs && !kept(), "the release is gone: no package"); quit();
    ready_for_update(1); g_v = "0.9.8"; update_start(); settle(); is(I.state == UPDATE_FOUND && !strcmp(I.version, "0.9.8") && !g_packs, "another one: shown first"); update_start(); settle(); is(I.state == UPDATE_READY && !strcmp(g_new, "0.9.8"), "then it comes"); quit();
    ready_for_update(1); g_server = 1; update_start(); settle(); is(I.state == UPDATE_FAILED && I.why == UPDATE_OFFLINE && !g_packs && kept(), "no internet: said, and the version stays known"); quit(); start(); found("at the next start"); quit();
}
RUN(quits_in_the_middle) {
    static const char *const p[] = {"line", "list", "sums", "sig", "notes", "can", "free", "over", "after"};
    for (size_t i = 0; i < sizeof p / sizeof *p; i++) { fresh(1); snprintf(g_where, sizeof g_where, "looking, held at %s", p[i]); hold(p[i]); start(); if (until(p[i])) { update_end(); is(g_delays <= 50, "it waits a second at most"); go(); join(); is(!g_wrong_cancels, "nobody else's request is ended"); } else go(); start(); found("the next start"); quit(); }
    for (size_t i = 0; i < sizeof k_load / sizeof *k_load; i++) {
        ready_for_update(0); snprintf(g_where, sizeof g_where, "loading, held at %s", k_load[i]); g_delays = 0; hold(k_load[i]); update_start(); if (!until(k_load[i])) { go(); quit(); continue; }
        update_end(); is(g_delays <= 50, "it waits a second at most"); go(); join(); is(!g_wrong_cancels, "nobody else's request is ended"); is(!g_new[0], "nothing is left beside the game"); is(update_main_end(0) == 0 && !g_swaps && g_closings == 1, "no swap, a proper end"); start(); found("the next start"); quit();
        ready_for_update(0); hold(k_load[i]); update_start(); until_unseen(k_load[i]); update_end(); go(); join(); is(!g_new[0], "nothing is left, not seen yet"); is(update_main_end(0) == 0 && !g_swaps, "no swap");
    }
    fresh(0); start(); quit(); is(update_main_end(0) == 0 && g_closings == 1, "at the question"); is(update_main_end(1) == 1 && g_closings == 1, "an end with a failure is no proper one"); g_refused = 1; is(update_main_end(1) == 1 && g_closings == 2, "but the second game's is");
}
RUN(somebody_else_loads) {  /* the pixel art download has the line */
    fresh(1); g_line = g_foreign = 1; start(); frames(); is(I.state == UPDATE_LOOKING && !g_asked, "it waits"); update_answer(0); join(); is(get() == UPDATE_OFF && !g_cancels && g_line, "Off ends no request of others"); g_line = g_foreign = 0; quit();
    ready_for_update(0); g_line = g_foreign = 1; update_start(); frames(); is(I.state == UPDATE_LOADING && !g_packs, "it waits"); update_cancel(); join(); is(get() == UPDATE_FOUND && !g_cancels && g_line, "nor does Cancel"); g_line = g_foreign = 0; quit();
}
RUN(kept_file) {
    char p[1200]; snprintf(p, sizeof p, "%s/update-found", g_root);
    fresh(1); start(); settle(); quit(); FILE *f = fopen(p, "r+b"); if (f) { fseek(f, 90, SEEK_SET); fputc('#', f); fclose(f); } start(); settle(); is(I.state == UPDATE_IDLE && !kept() && !g_asked, "damaged: no mark, and it goes"); quit();
    fresh(1); f = fopen(p, "wb"); if (f) { for (int i = 0; i < 90000; i++) fputc('x', f); fclose(f); } g_file.update_last = 20000; start(); settle(); is(I.state == UPDATE_IDLE && !kept(), "far too large: the same"); quit();
    fresh(1); hold("over"); start(); until("over"); go(); settle(); quit(); hold("over"); start(); until("over"); update_answer(0); go(); join(); frames(); is(I.state == UPDATE_OFF && !kept(), "Off while it is being read"); quit();
    fresh(1); if (getuid()) { chmod(g_root, 0555); start(); found("a folder that can't be written"); is(!kept(), "nothing kept, nothing broken"); quit(); chmod(g_root, 0755); }
    fresh(1); g_save_fails = 1; start(); found("settings that can't be written"); update_skip(); update_later(); update_start(); settle(); is(I.state == UPDATE_READY && update_finish(), "it goes on"); update_end(); join(); unsetenv("FFD_UPDATE_NOW"); g_new[0] = 0;
}
RUN(never_looks) {
    fresh(1); setenv("RECOMPLAUNCHER", "1", 1); start(); update_look(); update_answer(1); update_start(); frames(); is(I.state == UPDATE_OFF && I.why == UPDATE_LAUNCHER && !g_asked, "started by RecompLauncher"); quit();
    fresh(1); g_release = 0; start(); update_look(); update_answer(1); frames(); is(I.state == UPDATE_OFF && I.why == UPDATE_OWN_BUILD && !g_asked, "an own build"); quit();
    fresh(0); g_scripted = 1; start(); frames(); is(I.state != UPDATE_ASK && !g_asked, "scripted keys: no question"); update_answer(1); update_look(); frames(); is(!g_asked, "no look"); quit();
    fresh(1); g_no_thread = 1; start(); frames(); is(I.state == UPDATE_IDLE, "no thread to be had: quiet"); update_look(); is(get() == UPDATE_FAILED, "or said"); quit();
}
RUN(a_launchers_start_touches_nothing) {  /* RecompLauncher: "Never update yourself when RECOMPLAUNCHER=1", its game and its setup step. A note that lies there is not its business: neither guard nor way back */
    static const char *const var[] = {"RECOMPLAUNCHER", "RECOMPLAUNCHER_DATA"};
    char *game[] = {"ffd", NULL}, *import[] = {"ffd", "--rl-import", "--game=x", NULL}, *check[] = {"ffd", "--update-check", "0.9.6", NULL};
    for (int i = 0; i < 2; i++) {
        fresh(1); snprintf(g_where, sizeof g_where, "%s", var[i]); setenv(var[i], "1", 1); strcpy(g_back, "0.9.7"); g_guard = 5; g_boots = 0;
        is(update_boot(1, game) == -1 && update_boot(3, import) == -1 && !g_boots, "the note isn't looked at"); is(!getenv("FFD_UPDATE_BACK"), "nothing is said of it"); g_check = 1; is(update_boot(3, check) == UPDATE_CHECK_GOOD, "our own check still answers");
    }
    fresh(1); g_boots = 0; is(update_boot(3, import) == -1 && !g_boots, "the setup step without the variable: the same"); is(update_boot(1, game) == 5 && g_boots == 1, "a direct start looks"); g_guard = -1; g_check = 0;
}
RUN(the_new_ones_own_check) {
    fresh(1); char *a[] = {"ffd", "--update-check", "0.9.6", NULL}; g_check = 1; is(update_boot(3, a) == UPDATE_CHECK_GOOD, "good"); g_check = 0; is(update_boot(3, a) == 1, "a file is missing"); g_check = 1; a[2] = "0.9.7"; is(update_boot(3, a) == 1, "another number"); is(update_boot(2, a) == 1, "no number");
    is(g_lives == 0, "not said"); update_alive(); update_alive(); is(g_lives == 1, "it lives, said once");
    g_ticks += 999; update_alive(); is(g_lives == 1, "not at once again"); g_ticks += 1; update_alive(); update_alive(); is(g_lives == 2, "asked again after a second: the note may not have been written");
    for (int i = 0; i < 400; i++) { g_ticks += 1000; update_alive(); } is(g_lives == 6, "six times in all, then the next start");
}

int main(int argc, char **argv) {
    static const struct { const char *name; void (*f)(void); } c[] = {
#define C(x) {#x, x}
        C(question), C(no), C(no_and_look_now), C(once_a_day), C(clock_goes_back), C(midnight_during_the_look), C(no_answer), C(known_version_stays_offline), C(later), C(skip), C(off_later_on), C(off_while_it_looks), C(cancel),
        C(cancel_and_press_again_at_once), C(update_while_it_looks), C(look_while_it_loads), C(failures), C(second_game), C(all_the_way), C(went_back), C(taken_back_meanwhile), C(quits_in_the_middle), C(somebody_else_loads), C(kept_file), C(never_looks), C(a_launchers_start_touches_nothing), C(the_new_ones_own_check)};
    char key[60], t[200];
    snprintf(g_root, sizeof g_root, "%s", argc > 1 ? argv[1] : "."); for (size_t i = 0; i < sizeof g_pack; i++) g_pack[i] = (uint8_t)(i * 7 + 1);
    sign("x", t, 0, key); setenv("FFD_UPDATE_TEST_KEY", key, 1); alarm(100);
    int k = 0; for (size_t i = 0; i < sizeof c / sizeof *c; i++) if (argc < 3 || !strcmp(argv[2], c[i].name)) { g_case = c[i].name; const int b = bad; c[i].f(); fresh(1); printf("%s %s\n", bad == b ? "right" : "WRONG", c[i].name); fflush(stdout); k++; }
    printf("%d cases, %d checks, %d wrong\n", k, n, bad);
    return bad || !k;
}
