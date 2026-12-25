/* See runresult.h. */
#include "runresult.h"
#include "settings_ui.h"  /* settings_ui_run_mode */
#include "shareout.h"
#include "../runtime/fjoptions.h"
#include "../runtime/jobart.h"
#include "../runtime/pixpack.h"
#include "../runtime/rewards.h"  /* battle_ended_note */
#include "../runtime/runtime.h"
#include "testhooks.h"
#include "../third_party/stb/stb_image_write.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef FFD_APP_VERSION  /* CMakeLists: the release's number */
#define FFD_APP_VERSION "dev"
#endif

static int (*g_state)(folly_state_t *);

const char *run_result_chapter(int s) {  /* the game's own chapters, as its save list has them; the two sides play theirs one after the other */
    return s <= 0 ? "Prologue" : s == 1 ? "Chapter 1" : s <= 5 ? "Chapter 2" : s <= 9 ? "Chapter 3" : s == 10 ? "Chapter 4" : s == 15 ? "Gladiators' Hall" : "Final part";
}
static void job_name(int job, char *o, size_t n) {
    static const char *const en[RC_JOBS + 1] = {"", "Jobless", "Warrior", "Monk", "Thief", "White Mage", "Black Mage", "Summoner", "Red Mage", "Dragoon", "Ranger", "Bard", "Dark Knight",
                                                "Memorist", "Dancer", "Paladin", "Ninja", "Seer", "Magus"};
    static folly_state_t st;
    const char *own = job >= 0 && job < 20 && g_state && g_state(&st) ? st.jobname[job] : "";
    snprintf(o, n, "%s", own[0] ? own : job > 0 && job <= RC_JOBS ? en[job] : "?");
}
static void tile(runpic_t *p, const char *label, const char *value) {
    if (p->nt >= RUNPIC_TILES) return;
    snprintf(p->tile[p->nt].label, sizeof p->tile[0].label, "%s", label);
    snprintf(p->tile[p->nt++].value, sizeof p->tile[0].value, "%s", value);
}
static void hero(runpic_t *p, int id, int job, int level) {
    p->who[p->n].hero = id; p->who[p->n].job = job; p->who[p->n].level = level;
    job_name(job, p->who[p->n++].name, sizeof p->who[0].name);
}
const char *run_result_fill(const datadir_run_t *r, runpic_t *p) {
    run_now_t now;
    const run_count_t *k = &r->count;
    const int done = k->day[0] != 0, live = datadir_run_info() && !strcmp(datadir_run(), r->id) && anyjob_run_now(&now);
    char v[24], jobs[480], sh[480], saves[240];  /* (the longest there are: about 240, 300 and 160) */
    memset(p, 0, sizeof *p);
    if (r->state != DATADIR_RUN_OK) return "This run cannot be read.";
    if (!done && !live) return datadir_run_info() && !strcmp(datadir_run(), r->id) ? "Load a save, then open this page again." : "Continue the run first, then open this page in the game.";
    p->done = done;
    snprintf(p->mode, sizeof p->mode, "%s", settings_ui_run_mode(&r->set));
    snprintf(p->state, sizeof p->state, "%s", done ? "Finished!" : run_result_chapter(now.scenario));
    if (done) { for (int i = 0; i < RC_HEROES; i++) if (k->job[i]) hero(p, i, k->job[i], k->level[i]); }
    else for (int i = 0; i < now.nfight; i++) hero(p, now.fight[i], now.job[now.fight[i]], now.level[now.fight[i]]);
    rc_time(done ? k->play : now.play, v, sizeof v);
    tile(p, "Play time", v);
    rc_number(k->won, k->since[0] != 0, v, sizeof v);
    tile(p, "Battles won", v);
    rc_number(k->over, k->since[0] != 0, v, sizeof v);
    tile(p, "Game Overs", v);
    if (done) { rc_day(k->day, v, sizeof v); tile(p, "Finished on", v); }
    const int used = sl_used_text(&r->set, &r->used, done ? -1 : now.scenario, v, sizeof v);
    if (used) tile(p, used == 2 ? "Saves used this chapter" : "Saves used", v);
    fo_shuffle_text(&r->set, sh, sizeof sh);
    fo_text(&r->set, jobs, sizeof jobs);
    fo_save_text(&r->set, saves, sizeof saves);
    snprintf(p->rules, sizeof p->rules, "%s%s%s%s%s", jobs, jobs[0] && saves[0] ? ", " : "", saves, !sh[0] ? "" : jobs[0] || saves[0] ? ", Shuffle: " : "Shuffle: ", sh);
    if (!p->rules[0]) snprintf(p->rules, sizeof p->rules, "All options are standard");
    p->rules[0] = (char)(p->rules[0] >= 'a' && p->rules[0] <= 'z' ? p->rules[0] - 32 : p->rules[0]);
    snprintf(p->code, sizeof p->code, "%s", r->code);
    fj_check(&r->set, p->check);
    snprintf(p->made, sizeof p->made, "FFDimensions-Recomp %s", FFD_APP_VERSION);
    return NULL;
}
static uint8_t *sheet(int s, int who) {  /* JOBART_SHEET square (runpic.h) */
    int w = 0, h = 0;
    uint8_t *px = pixpack_sheet(s, who, JOBART_SHEET, JOBART_SHEET);
    if (px) return px;
    px = jobart_sheet(s, who, &w, &h);
    if (px && (w != JOBART_SHEET || h != JOBART_SHEET)) { free(px); px = NULL; }
    return px;
}

typedef struct { uint8_t *b; size_t n, cap; int bad; } mem_t;
static void png_more(void *u, void *d, int n) {
    mem_t *m = u;
    if (m->bad || n <= 0) return;
    if (m->n + (size_t)n > m->cap) {
        const size_t cap = (m->n + (size_t)n) * 2;
        uint8_t *b = realloc(m->b, cap);
        if (!b) { m->bad = 1; return; }
        m->b = b; m->cap = cap;
    }
    memcpy(m->b + m->n, d, (size_t)n);
    m->n += (size_t)n;
}
const char *run_result_picture(const datadir_run_t *r, run_picture_t *o) {
    runpic_t p;
    const char *no = run_result_fill(r, &p);
    run_result_free(o);
    if (no) return no;
    runpic_draw(&o->c, &p, sheet);
    if (!o->c.px) return "The picture could not be made.";
    const size_t all = (size_t)o->c.w * (size_t)o->c.h;
    uint8_t *rgb = malloc(all * 3);  /* no see-through part: smaller, and every program shows it right */
    mem_t m = {0};
    for (size_t i = 0; rgb && i < all; i++) memcpy(rgb + 3 * i, o->c.px + 4 * i, 3);
    const int ok = rgb && stbi_write_png_to_func(png_more, &m, o->c.w, o->c.h, 3, rgb, o->c.w * 3) && !m.bad;
    free(rgb);
    if (!ok) { free(m.b); return "The picture could not be made."; }
    o->png = m.b; o->n = m.n;
    return NULL;
}
/* FFD-run-6BCN-20261224-083000.png: the code's first four and the run's own number (when it began), so a run has ONE picture file, written over each time
 * (M's review 12-24: with the time of day in the name every "Open folder" and every "Share" left one more). Without a number: the time */
void run_result_name(const datadir_run_t *r, char *o, size_t n) {
    char g[8] = "code";
    SDL_Time now;
    SDL_DateTime t = {0};
    const char *c = strchr(r->code, '-');
    const size_t idn = strlen(r->id);
    if (c && strlen(c + 1) >= 4 && strspn(c + 1, "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ") >= 4) snprintf(g, sizeof g, "%.4s", c + 1);
    if (idn && idn <= 40 && strspn(r->id, "0123456789-") == idn) { snprintf(o, n, "FFD-run-%s-%s.png", g, r->id); return; }
    if (SDL_GetCurrentTime(&now)) SDL_TimeToDateTime(now, &t, true);
    snprintf(o, n, "FFD-run-%s-%04d%02d%02d-%02d%02d%02d.png", g, t.year, t.month, t.day, t.hour, t.minute, t.second);
}
static int picture_write(const datadir_run_t *r, const run_picture_t *o, const char *dir, char *path, size_t n) {
    char name[80];
    run_result_name(r, name, sizeof name);
    SDL_CreateDirectory(dir);
    snprintf(path, n, "%s/%s", dir, name);
    SDL_IOStream *io = SDL_IOFromFile(path, "wb");
    int ok = io && SDL_WriteIO(io, o->png, o->n) == o->n;
    if (io && !SDL_CloseIO(io)) ok = 0;
    if (!ok) { rt_log("picture: not written (%s)\n", SDL_GetError()); if (io) SDL_RemovePath(path); path[0] = 0; return -1; }
    rt_log("picture: the run's picture, %zu bytes\n", o->n);
    return 0;
}
int run_result_store(const datadir_run_t *r, run_picture_t *o) {
    char d[1200];
    if (!o->png) return -1;
    if (o->path[0]) return 0;  /* it is there already */
    snprintf(d, sizeof d, "%s/screenshots", datadir_root());
    return picture_write(r, o, d, o->path, sizeof o->path);
}
int run_result_share_file(const datadir_run_t *r, const run_picture_t *o, char *path, size_t n) {
    char d[1200] = "";
    path[0] = 0;
    if (!o->png) return -1;
#ifdef __ANDROID__  /* the app's cache, which Android may clear: "Share" leaves nothing in screenshots (SharedPicture.java takes its own copy from here) */
    const char *cache = SDL_GetAndroidCachePath();
    if (cache && *cache) snprintf(d, sizeof d, "%s/share", cache);
#endif
    if (!d[0]) snprintf(d, sizeof d, "%s/screenshots", datadir_root());
    return picture_write(r, o, d, path, n);
}
void run_result_free(run_picture_t *o) { free(o->c.px); free(o->png); memset(o, 0, sizeof *o); }

static int g_ending = -1, g_ask;
int run_result_ask(int take) { const int a = g_ask; if (take) g_ask = 0; return a; }
void run_result_init(int (*st)(folly_state_t *)) {
    g_state = st;
    if (datadir_run_info()) battle_ended_note = datadir_run_battle;
}
#if FFD_TEST_HOOKS
static void test_picture(void) {  /* TEST FFD_TEST_RUNPIC=<frame>:<letters>, ..: s store, c copy, f its folder, h share, a save as (1.2.0). The frame counts from the first one */
    static int n;
    const char *e = getenv("FFD_TEST_RUNPIC");
    n++;
    for (; e && *e; e = strchr(e, ',') ? strchr(e, ',') + 1 : "") {
        char how[8] = "";
        int at = 0;
        if (sscanf(e, "%d:%7[a-z]", &at, how) != 2 || at != n) continue;
        static run_picture_t o;
        const datadir_run_t *r = datadir_run_info();
        const uint64_t t0 = SDL_GetTicksNS();
        const char *no = r ? run_result_picture(r, &o) : "no run";
        rt_log("TEST picture: %s, %.1f ms, %zu bytes\n", no ? no : "ok", (double)(SDL_GetTicksNS() - t0) / 1e6, o.n);
        if (no) continue;
        if (strchr(how, 's') || strchr(how, 'f') || strchr(how, 'h')) rt_log("TEST picture: store %d\n", run_result_store(r, &o));
        if (strchr(how, 'c')) rt_log("TEST picture: copy %d\n", so_copy_picture(o.png, o.n, o.c.px, o.c.w, o.c.h));
        if (strchr(how, 'f')) rt_log("TEST picture: folder %d\n", so_show_file(o.path));
        if (strchr(how, 'h')) rt_log("TEST picture: share %d\n", so_share_picture(o.path));
        if (strchr(how, 'a')) {
            char msg[200] = "";
            size_t k = o.n;
            const int e = settings_ui_save_file("FFD-run-test.png", o.png, &k, msg, sizeof msg);  /* as the button (1.1.3 on Windows is a library without import.c) */
            rt_log("TEST picture: save as %d %s\n", e, msg);
        }
    }
}
#endif
void run_result_frame(void) {
    const datadir_run_t *r = datadir_run_info();
    run_now_t now;
#if FFD_TEST_HOOKS
    test_picture();
    static int asked;
    if (!asked++ && r && getenv("FFD_TEST_RUN_ASK")) g_ask = 1;  /* TEST: as if the story had just ended */
#endif
    if (!r || r->count.day[0]) return;
    if (rc_ending(&g_ending, anyjob_run_now(&now) ? now.ended : -1)) { datadir_run_finished(now.play, now.job, now.level); g_ask = 1; }
}
