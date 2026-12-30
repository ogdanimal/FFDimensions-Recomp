/* Update from inside the game: the states (update.h). One job at a time on a thread of its own: a look, or an update; everything it may ask for and believe is
 * in update_job.c. The page asks once a frame and never waits. The 1.1.3 library has its own copy of this file, with the pages in it; the program's own copy has
 * the start and the end of the process. Between the two only the process environment speaks: FFD_UPDATE_BACK (start -> pages), FFD_UPDATE_NOW (pages -> end) */
#include "../runtime/win32.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#include "../runtime/runtime.h"
#include "../runtime/testhooks.h"
#include "datadir.h"
#include "packdl.h"
#include "packsrc.h"
#include "reopen.h"
#include "settings.h"
#include "update.h"
#include "update_fake.h"
#include "update_job.h"
#include "update_ver.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if FFD_FROM_TAG && !FFD_NET
#error "a release without network code could never update itself again: release/pack-source.txt is empty (packsrc.h, FFD_NET)"
#endif

#ifdef _WIN32  /* (the library has its own C runtime, whose getenv works on a copy) */
static int env(const char *k, char *o, size_t n) { const DWORD r = GetEnvironmentVariableA(k, o, (DWORD)n); if (!r || r >= n) { o[0] = 0; return 0; } return 1; }
static void env_set(const char *k, const char *v) { SetEnvironmentVariableA(k, v); }
static int env_is(const char *k) { return GetEnvironmentVariableA(k, NULL, 0) > 1; }  /* set, however long */
#else
static int env(const char *k, char *o, size_t n) { const char *e = getenv(k); snprintf(o, n, "%s", e ? e : ""); return o[0] != 0; }
static void env_set(const char *k, const char *v) { if (v) setenv(k, v, 1); else unsetenv(k); }
static int env_is(const char *k) { const char *e = getenv(k); return e && *e; }
#endif

/* what the next start has to say, in the data folder: "0.9.7 WHY NEED". A file, because the environment does not come through every system's "open again" */
static SDL_AtomicInt g_need;  /* KB that are missing (a system says it on the job's thread) */
void update_need(int64_t bytes) { SDL_SetAtomicInt(&g_need, bytes <= 0 ? 0 : bytes > (int64_t)2000000000 * 1024 ? 2000000000 : (int)((bytes + 1023) / 1024)); }
static char g_left_names[400];
void update_left(const char *names) { snprintf(g_left_names, sizeof g_left_names, "%s", names); }
static const char *told_path(char o[1300]) { snprintf(o, 1300, "%s/update-told", datadir_root()); return o; }
static void tell(const char *version, update_why_t why) {
    char p[1300];
    FILE *f = datadir_root()[0] ? fopen(told_path(p), "wb") : NULL;
    if (!f) return;
    fprintf(f, "%s %d %d\n", version, (int)why, SDL_GetAtomicInt(&g_need));
    if (fclose(f)) remove(p);
}

/* ---- the outermost main ---- */
static int g_left;  /* this start leaves the update alone */
static int launched(void) { return env_is("RECOMPLAUNCHER") || env_is("RECOMPLAUNCHER_DATA"); }
int update_boot(int argc, char **argv) {
    char back[24];
    int rc = update_sys_start(argc, argv);
    if (rc >= 0) return rc;
    if (argc > 1 && !strcmp(argv[1], "--update-check")) return argc > 2 && !strcmp(argv[2], update_ver_own()) && update_sys_check() ? UPDATE_CHECK_GOOD : 1;
    env_set("FFD_UPDATE_BACK", NULL); env_set("FFD_UPDATE_NOW", NULL);
    /* a launcher's start, or its setup step: it brings the versions itself and reads our stdout. Whatever we left half done waits for the next direct start */
    if ((argc > 1 && !strcmp(argv[1], "--rl-import")) || launched()) { g_left = 1; return -1; }
    rc = update_sys_boot(back);
    if (rc < 0 && update_ver_ok(back)) env_set("FFD_UPDATE_BACK", back);
    return rc;
}
int update_main_end(int rc) {
    char v[24];
    if (env("FFD_UPDATE_NOW", v, sizeof v)) {
        env_set("FFD_UPDATE_NOW", NULL);
        env_set("FFD_REOPEN_ASK", NULL);  /* (from reopen_request: the swap opens the game, not reopen_now) */
        const int r = update_sys_swap();
        if (r >= 0) { env_set("FFD_REOPEN_ASK", NULL); return r; }  /* (macOS goes through reopen_now itself; when that comes back it has said so) */
        rt_log("update: version %s did not come in\n", v);
        tell(v, r <= UPDATE_STAYS(0) ? (update_why_t)(UPDATE_STAYS(0) - r) : UPDATE_NOT_SWAPPED);
        env_set("FFD_REOPEN_ASK", "1");  /* the player waits for the game: this one opens again (reopen.h) */
    } else if (!g_left && (!rc || datadir_refused())) update_closing();  /* (a second window, a drive that is not there: this version may be fine) */
    return rc;
}
void update_closing(void) { update_sys_closing(); }
void update_alive(void) {
    static const int pause[] = {0, 1, 2, 4, 8, 16};  /* seconds after the one before: the note may not have been written the first time (a full disk, a virus scanner). After a success the call does nothing */
    static int said;
    static uint64_t last;
    if (said == (int)(sizeof pause / sizeof *pause) || (said && SDL_GetTicks() - last < (uint64_t)pause[said] * 1000) || launched()) return;  /* (not from g_left: the 1.1.3 library has its own copy) */
    said++; last = SDL_GetTicks();
    update_sys_lives();
}

/* ---- the states ---- */
#if FFD_NET
enum { LOOK, LOAD, KEPT };  /* KEPT: the version found at an earlier start, from the data folder */
typedef struct {
    int kind, pressed;           /* pressed: the player asked for it, so a failure is said */
    atom_int stop, phase;
    SDL_AtomicInt line;          /* it holds the line: only then the request under way is ours to end (noted, then stop is looked at; the other side the other way round) */
    atom_i64 done;
    atom_i64 size;       /* LOAD: of what is loaded, once it is known */
    int other;                   /* LOAD: the look before it gave something else: f is a look's answer now */
    update_found_t f;            /* LOOK, KEPT: the answer; LOAD: what to load */
    update_why_t why;
    SDL_AtomicInt over, left;    /* left: whoever comes second frees it, so a cancel never waits */
} job_t;
static job_t *g_j;
static update_found_t g_f;       /* the version found */
static SDL_AtomicInt g_running;  /* threads still ending */
static update_info_t g = {.state = UPDATE_OFF, .why = UPDATE_OWN_BUILD, .notes = "", .left = ""};
static int g_later;

static int today(void) { const time_t t = time(NULL); return t > 0 ? (int)(t / 86400) : 0; }
static void drop(job_t *j) { if (SDL_AddAtomicInt(&j->left, 1) == 1) { free(j->f.keep); free(j); } }
/* ---- the version that was found, in the data folder: the mark comes at every start until the player has answered, and still only one look a day goes online */
static const char *kept_path(char o[1300], const char *end) { snprintf(o, 1300, "%s/update-found%s", datadir_root(), end); return o; }
static void kept_away(void) { char p[1300]; if (datadir_root()[0]) remove(kept_path(p, "")); }
static void kept_write(const update_found_t *f) {
    char p[1300], t[1300];
    if (!datadir_root()[0]) return;
    FILE *o = fopen(kept_path(t, ".tmp"), "wb");
    int ok = o && fwrite(f->keep, 1, f->keep_n, o) == f->keep_n;
    if (o && fclose(o)) ok = 0;
#ifdef _WIN32
    if (!ok || win32_replace(t, kept_path(p, ""))) remove(t);
#else
    if (!ok || rename(t, kept_path(p, ""))) remove(t);
#endif
}
static void kept_read(update_found_t *f) {
    char p[1300];
    uint8_t *b = NULL;
    FILE *i = datadir_root()[0] ? fopen(kept_path(p, ""), "rb") : NULL;
    const size_t n = i && (b = malloc(UPDATE_KEEP_MOST + 1)) ? fread(b, 1, UPDATE_KEEP_MOST + 1, i) : 0;
    if (i) fclose(i);
    if (n) update_job_kept(b, n, update_ver_own(), f);
    free(b);
}
static void load_job(job_t *j) {
    if (j->f.kept) {  /* found at an earlier start: a release that was taken back since then is never loaded from memory */
        char v[24];
        memcpy(v, j->f.r.version, sizeof v);
        update_job_look(net_fetch, update_ver_own(), &j->stop, &j->f);
        if (j->f.state != UPDATE_FOUND || !j->f.can || strcmp(v, j->f.r.version)) { j->other = 1; return; }
        j->size = j->f.r.size;
    }
    j->why = update_job_load(net_fetch, &j->f, &j->stop, &j->phase, &j->done);
}
static int SDLCALL job_main(void *u) {
    job_t *j = u;
    if (j->kind == KEPT) { kept_read(&j->f); SDL_SetAtomicInt(&j->over, 1); }
    else if (dl_line_take(&j->stop)) {
        SDL_SetAtomicInt(&j->line, 1);
        if (j->kind == LOOK) update_job_look(net_fetch, update_ver_own(), &j->stop, &j->f); else load_job(j);
        SDL_SetAtomicInt(&j->line, 0);
        /* one step decides who clears up: cancelled in the last moment (2) = this thread, still with the line, because the next job may unpack as soon as it is free */
        if (SDL_SetAtomicInt(&j->over, 1) == 2 && j->kind == LOAD && !j->other && j->why == UPDATE_FINE) update_sys_drop();
        dl_line_free();
    } else SDL_SetAtomicInt(&j->over, 1);
    drop(j);
    SDL_AddAtomicInt(&g_running, -1);
    return 0;
}
static void job_stop(void) {
    job_t *const j = g_j;
    char t[24];
    g_j = NULL;
    if (g.state == UPDATE_READY && !env("FFD_UPDATE_NOW", t, sizeof t)) update_sys_drop();  /* it lies there, and something else was pressed */
    if (!j) return;
    j->stop = 1;
    if (!SDL_SetAtomicInt(&j->over, 2)) { if (SDL_GetAtomicInt(&j->line)) net_cancel(); }
    else if (j->kind == LOAD && !j->other && j->why == UPDATE_FINE) update_sys_drop();  /* it was ready, and nobody wants it now */
    drop(j);
}
static int64_t missing(update_why_t w) { return w == UPDATE_NO_ROOM || w == UPDATE_SAVES ? (int64_t)SDL_GetAtomicInt(&g_need) * 1024 : 0; }
static void fail(update_why_t w) { g.state = UPDATE_FAILED; g.why = w; g.need = missing(w); }
static int job_start(int kind, int pressed) {
    job_stop();
    job_t *const j = calloc(1, sizeof *j);
    if (!j) return 0;
    j->kind = kind; j->pressed = pressed; j->why = UPDATE_BROKEN_OFF;
    update_need(0);
    if (kind == LOAD) j->f = g_f;  /* (its keep is written and gone) */
    SDL_AddAtomicInt(&g_running, 1);
    SDL_Thread *const t = SDL_CreateThread(job_main, "update", j);
    if (!t) { SDL_AddAtomicInt(&g_running, -1); free(j); return 0; }
    SDL_DetachThread(t);
    g_j = j;
    return 1;
}
static void show_found(void) {
    g.state = UPDATE_FOUND; g.can = g_f.can; g.why = g_f.why; g.left = g.why == UPDATE_LEFTOVERS ? g_left_names : ""; g.need = missing(g.why); g.done = 0; g.size = g_f.r.size; g.notes = g_f.notes;
    snprintf(g.version, sizeof g.version, "%s", g_f.r.version);
    g.quiet = g_later || g.why == UPDATE_UNSIGNED || g.why == UPDATE_NOT_OURS || !strcmp(g_settings.update_skip, g.version) || !strcmp(g_settings.update_failed, g.version);
}
static void rest(void) { g.state = g.yes ? UPDATE_IDLE : UPDATE_OFF; g.why = UPDATE_FINE; }
static void poll(void) {
    job_t *const j = g_j;
    if (!j) return;
    if (j->kind == LOAD && !SDL_GetAtomicInt(&j->over)) {
        const int64_t d = j->done;
        g.state = j->phase ? UPDATE_CHECKING : UPDATE_LOADING;
        g.done = d;
        if (j->size) g.size = j->size;
        return;
    }
    if (!SDL_GetAtomicInt(&j->over)) return;
    if (j->kind == KEPT) {
        if (j->f.state == UPDATE_FOUND) { g_f = j->f; show_found(); } else { rest(); kept_away(); }
    } else if (j->kind == LOOK || j->other) {
        const int day = today();
        if (j->f.asked && g_settings.update_last != day) { g_settings.update_last = day; settings_save(); }
        if (j->f.state == UPDATE_FOUND || j->f.state == UPDATE_NEWEST) { if (g.yes && j->f.keep) kept_write(&j->f); else kept_away(); }
        free(j->f.keep); j->f.keep = NULL;
        if (j->f.state == UPDATE_FOUND) { g_f = j->f; g_later = 0; show_found(); }
        else if (j->f.state == UPDATE_NEWEST) g.state = UPDATE_NEWEST;
        else if (j->f.state == UPDATE_FAILED && j->pressed) fail(j->f.why);
        else {  /* the day's own look without an answer: what is known already stays */
            rest();
            g_j = NULL; drop(j);
            if (g.yes) job_start(KEPT, 0);
            return;
        }
    } else if (j->why == UPDATE_FINE) { g.state = UPDATE_READY; g.done = g.size; g_j = NULL; drop(j); return; }
    else fail(j->why);
    g_j = NULL;
    drop(j);
}
static int told(char version[24], int *why, int *need) {  /* once */
    char p[1300];
    FILE *f = datadir_root()[0] ? fopen(told_path(p), "rb") : NULL;
    if (!f) return 0;
    const int n = fscanf(f, "%23s %d %d", version, why, need);
    fclose(f);
    remove(p);
    return n == 3 && update_ver_newer(version, update_ver_own()) && *why > UPDATE_FINE && *why <= UPDATE_NOT_SWAPPED && *need >= 0;
}
void update_begin(void) {
    char back[24];
    if (launched()) { g.why = UPDATE_LAUNCHER; return; }  /* it updates by itself */
    if (!update_ver_release() && !update_job_test_server()) return;  /* an own build */
    g.yes = g_settings.update_look == 1;
    rest();
    if (!strcmp(g_settings.update_failed, update_ver_own())) { g_settings.update_failed[0] = 0; settings_save(); }  /* it runs, after all */
    int why = 0, need = 0;
    if (told(back, &why, &need)) {  /* the last step was refused: nothing has failed that another try could not do, so it may be offered again */
        snprintf(g.version, sizeof g.version, "%s", back);
        g.state = UPDATE_WENT_BACK; g.why = (update_why_t)why; g.need = (int64_t)need * 1024;
        snprintf(g_settings.update_failed, sizeof g_settings.update_failed, "%s", why == UPDATE_REFUSED ? back : ""); settings_save();  /* (REFUSED: it was in, and could not be started) */
        return;
    }
    if (env("FFD_UPDATE_BACK", back, sizeof back)) {
        env_set("FFD_UPDATE_BACK", NULL);
        snprintf(g.version, sizeof g.version, "%s", back);
        g.state = UPDATE_WENT_BACK;
        if (!strcmp(back, update_ver_own())) { g.why = UPDATE_NO_WAY_BACK; return; }  /* it never came up before, and the way back was refused: this version is still here */
#ifdef __ANDROID__  /* nothing has failed: Android's installer asked, and the answer was no. The next look offers it again */
        g.why = UPDATE_NOT_INSTALLED; back[0] = 0;
#endif
        snprintf(g_settings.update_failed, sizeof g_settings.update_failed, "%s", back); settings_save();
        return;
    }
    if (dl_scripted() && !update_job_test_server()) return;  /* a run with scripted keys never asks and never looks */
    if (!g_settings.update_look) { g.state = UPDATE_ASK; return; }
    if (!g.yes) kept_away();
    else if (g_settings.update_last == today()) job_start(KEPT, 0);
    else if (job_start(LOOK, 0)) g.state = UPDATE_LOOKING;
}
void update_get(update_info_t *out) {
#if FFD_TEST_HOOKS
    if (update_fake()) { update_fake_get(out); return; }
#endif
    poll();
    *out = g;
}
static int never(void) { return g.state == UPDATE_OFF && g.why != UPDATE_FINE; }
void update_look(void) {
#if FFD_TEST_HOOKS
    if (update_fake()) { update_fake_do(FAKE_LOOK); return; }
#endif
    if (never() || (dl_scripted() && !update_job_test_server())) return;
    if (job_start(LOOK, 1)) g.state = UPDATE_LOOKING; else fail(UPDATE_DISK);
}
void update_answer(int yes) {
#if FFD_TEST_HOOKS
    if (update_fake()) { update_fake_do(yes ? FAKE_YES : FAKE_NO); return; }
#endif
    if (never()) return;
    g_settings.update_look = yes ? 1 : 2; g.yes = yes != 0;
    settings_save();
    if (yes) { if (dl_scripted() && !update_job_test_server()) rest(); else if (job_start(LOOK, 0)) g.state = UPDATE_LOOKING; else rest(); }
    else { job_stop(); rest(); kept_away(); }
}
void update_start(void) {
#if FFD_TEST_HOOKS
    if (update_fake()) { update_fake_do(FAKE_START); return; }
#endif
    if (g.state != UPDATE_FOUND || !g.can) return;
    if (job_start(LOAD, 1)) { g.state = UPDATE_LOADING; g.done = 0; } else fail(UPDATE_DISK);
}
void update_cancel(void) {
#if FFD_TEST_HOOKS
    if (update_fake()) { update_fake_do(FAKE_CANCEL); return; }
#endif
    if (g.state != UPDATE_LOADING && g.state != UPDATE_CHECKING) return;
    job_stop();
    show_found();
}
void update_later(void) {
#if FFD_TEST_HOOKS
    if (update_fake()) { update_fake_do(FAKE_QUIET); return; }
#endif
    g_later = 1; g.quiet = 1;
    kept_away();  /* until the next day's look */
}
void update_skip(void) {
#if FFD_TEST_HOOKS
    if (update_fake()) { update_fake_do(FAKE_QUIET); return; }
#endif
    if (g.state != UPDATE_FOUND) return;
    snprintf(g_settings.update_skip, sizeof g_settings.update_skip, "%s", g.version); settings_save();
    g.quiet = 1;
    kept_away();
}
int update_finish(void) {
#if FFD_TEST_HOOKS
    if (update_fake()) { update_fake_do(FAKE_FINISH); return 1; }
#endif
    if (g.state != UPDATE_READY) return 0;
    snprintf(g_settings.update_failed, sizeof g_settings.update_failed, "%s", g.version);  /* until it has run: whatever happens now, it is not offered again by itself */
    if (settings_save()) rt_log("update: the settings could not be written\n");
    rt_log("update: the game closes, version %s comes in\n", g.version);
    env_set("FFD_UPDATE_NOW", g.version);
    reopen_request();  /* the window's place, macOS leaves its full screen, the host's quit; update_main_end does the rest */
    return 1;
}
void update_end(void) {
    char t[24];
    if (env("FFD_UPDATE_NOW", t, sizeof t)) return;  /* (the version that is ready must stay) */
    job_stop();
    for (int i = 0; i < 50 && SDL_GetAtomicInt(&g_running) > 0; i++) SDL_Delay(20);  /* a second at most; what it leaves unfinished the next start takes away */
}
const char *update_page(void) {
    static char p[120];
    return update_job_page(g.state == UPDATE_OFF ? NULL : g.version, p, sizeof p);
}
#else  /* no network code in this build */
void update_begin(void) {}
void update_get(update_info_t *out) { memset(out, 0, sizeof *out); out->state = UPDATE_OFF; out->why = UPDATE_OWN_BUILD; out->notes = out->left = ""; }
void update_look(void) {}
void update_answer(int yes) { (void)yes; }
void update_start(void) {}
void update_cancel(void) {}
void update_later(void) {}
void update_skip(void) {}
int update_finish(void) { return 0; }
void update_end(void) {}
const char *update_page(void) { static char p[120]; return update_job_page(NULL, p, sizeof p); }
#endif
