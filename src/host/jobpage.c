/* See jobpage.h. Drawn with menukit.h: in parts, only what changed. */
#include "jobpage.h"
#include "menukit.h"
#include "settings.h"
#include "settings_ui.h"
#include "../runtime/gamerules.h"
#include "../runtime/jobwork.h"
#include "../runtime/jobgifts.h"  /* JG_ABILITY */
#include "../runtime/runtime.h"  /* PB_* */
#include <SDL3/SDL_timer.h>
#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "../runtime/mapnow.h"

enum { LX = 92, LY = 72, LW = 1268, LH = 773, HY = 863, HH = 132, SX = 1402, SW = 428, TH = 98, SY = 202, SH = 740,  /* the list, the help, the title, the right side */
       ROW_Y = 207, ROW_H = 50, ROWS = 12, BAR_X = 456, STEP = 19, WX = 320, WW = 1280, WROW = 52, LEVEL_X = 880 };
#define HEAD_C (mk_soft() == MK_WHITE ? MK_WHITE : 0xffffc882u)  /* the settings' group names (settings_menu.inc V2_GROUP); white on a bright menu colour, as newspage.c */
#define DIM_C 0xffc49e96u
#define YELLOW 0xff5ad6ffu
#define FREE_C 0xffffbe78u
#define PAID_C 0xff54ceffu

enum { S_TAKE, S_FREE, S_UNDO, S_DONE, S_CANCEL, S_N };               /* the right side */
enum { W_NONE, W_DROP, W_FREE, W_LEAVE, W_EXTRA, W_SKILLS, W_DRAW };                    /* a window over the page */
enum { SET_STYLE, SET_STORY, SET_FREE, SET_EXTRA, SET_RAISE, SET_BACK, SET_DROP, SET_NOW, SET_N };  /* the settings' rows */
static const int k_side_y[S_N] = {343, 401, 459, 539, 597};
static struct {
    int open, extra, nhero, h;       /* h: which hero, his place in id */
    int set, info;                   /* the hand on a row of the settings + 1, 0 = another page; "More info" is open */
    uint8_t id[8];
    jp_edit e[8];
    uint32_t jobs[8];
    int list[JP_JOBS], n, sel, top;
    int side;                        /* the hand on the right side, -1 = on the jobs */
    int win, at;                     /* the window and its row */
    int who, num, amount;            /* its values: a hero or nhero = everyone; free levels; extra points */
    int why;                         /* the last step wasn't possible: JP_* */
    int num2;                        /* .. whose points it was */
    int touched;                     /* the touch look: a job was tapped */
    int first;                       /* the list of abilities: its line at the top */
    folly_state_t st;
    unsigned count;
} J;

static jp_edit *ed(void) { return &J.e[J.h]; }
static const char *hero(int i) { return i >= J.nhero ? "Everyone" : J.st.hero[J.id[i]][0] ? J.st.hero[J.id[i]] : "Hero"; }
static const char *job_name(int j) { return J.st.jobname[j][0] ? J.st.jobname[j] : "Job"; }
static int changed(void) { int c = 0; for (int i = 0; i < J.nhero; i++) c += jp_changed(&J.e[i]) != 0; return c; }
static void list_make(void) {  /* a hero who has no job to raise yet: only "Cancel" is of use */
    const int had = J.n;
    J.n = 0;
    for (int j = JP_FIRST; j <= JP_LAST; j++) if (J.jobs[J.h] >> j & 1) J.list[J.n++] = j;
    if (J.sel >= J.n) J.sel = J.n ? J.n - 1 : 0;
    if (!J.n) J.side = S_CANCEL; else if (!had) J.side = -1;
}
static void to_row(int r) {
    if (!J.n) return;
    J.sel = (r + J.n) % J.n;
    if (J.sel < J.top) J.top = J.sel;
    if (J.sel >= J.top + ROWS) J.top = J.sel - ROWS + 1;
}
static const char *why_not(int extra) {
    uint8_t id[8];
    if (!(extra ? game_rules()->job_extra : game_rules()->job_move)) return "Not allowed in your run.";
    return (mapnow_quiet() || jobwork_page() >= 0) && jobwork_heroes(id) ? NULL : "You can only do this while you're walking around.";
}
static int g_touch;  /* the settings' touch look */
static int (*g_names)(folly_state_t *);
static void (*g_apply)(void);
static struct { int is, story, free, costs_nothing, all, forget; } g_own;  /* the player's own mix, kept while the page is open: Style brings it back */
static int g_menu = -1;  /* opened on the game's Job page, for this hero; -1 = from the settings */
static int g_back;  /* the settings' row the page was opened from: leaving goes back there */
/* ---- the settings */
static int g_playing;  /* opened while a save is played: what counts for new games only stands still (the owner, 12-31), the styles leave it alone too */
static int style_now(void) {  /* 0 .. 2, 3 = own mix */
    const settings_t *g = &g_settings;
    if (g->job_forget || (g->job_free != JP_FREE && !g_playing)) return 3;
    if (g->job_costs_nothing) return g->job_take_all && g->job_story == JP_STORY_STANDARD ? 2 : 3;
    return g->job_story == JP_STORY_STANDARD && !g->job_take_all ? 0 : g->job_story == JP_STORY_2X && g->job_take_all ? 1 : 3;
}
static void own_keep(void) {
    const settings_t *g = &g_settings;
    if (style_now() == 3) { g_own.is = 1; g_own.story = g->job_story; g_own.free = g->job_free; g_own.costs_nothing = g->job_costs_nothing; g_own.all = g->job_take_all; g_own.forget = g->job_forget; }
}
static void style_set(int i) {
    settings_t *g = &g_settings;
    if (!g_playing) g->job_free = i == 3 ? g_own.free : JP_FREE;
    if (i == 3) { g->job_story = g_own.story; g->job_costs_nothing = g_own.costs_nothing; g->job_take_all = g_own.all; g->job_forget = g_own.forget; return; }
    g->job_forget = 0;
    g->job_story = i == 1 ? JP_STORY_2X : JP_STORY_STANDARD; g->job_take_all = i > 0; g->job_costs_nothing = i == 2;
}
void jobpage_settings(int (*names)(folly_state_t *), void (*apply)(void)) {
    memset(&J, 0, sizeof J);
    g_names = names; g_apply = apply;
    J.open = J.set = 1;
    memset(&g_own, 0, sizeof g_own);
    folly_state_t st;
    g_playing = names && names(&st) && st.in_game;
    own_keep();
    g_menu = -1;
}
static void back_to_settings(void) { const unsigned c = J.count; memset(&J, 0, sizeof J); J.open = 1; J.set = g_back + 1; J.count = c + 1; }
static int heroes_open(int extra) {
    const game_rules_t *r = game_rules();
    static folly_state_t st;
    const unsigned c = J.count;
    if (why_not(extra) || !g_names || !g_names(&st)) return 0;
    g_back = J.set - 1;
    memset(&J, 0, sizeof J);
    J.st = st; J.count = c + 1;
    J.nhero = jobwork_heroes(J.id);
    for (int i = 0; i < J.nhero; i++) {
        jp_hero h;
        jobwork_read(J.id[i], &h, &J.jobs[i]);
        jp_open(&J.e[i], &h, J.jobs[i], jobwork_tops(), r->job_all, r->job_costs);
    }
    for (int i = 0; i < J.nhero; i++) if (J.id[i] == g_menu) J.h = J.who = i;
    J.amount = 10; J.extra = extra; J.win = extra ? W_EXTRA : W_NONE;
    list_make();
    return J.open = 1;
}
/* the owner, 12-31: straight to the hero's points; where they can't be moved (a run forbids it) the settings stay, their hand on the row that says why */
void jobpage_from_menu(int hero) { g_menu = hero; J.set = SET_NOW + 1; heroes_open(0); }
void jobpage_close(void) { J.open = 0; }
unsigned jobpage_state(void) { return J.open ? J.count + 1 : 0; }

/* ---- Done */
typedef struct { int hero, job, from, to; } drop_t;
static int drops(drop_t *o, int max) {
    int n = 0;
    for (int i = 0; i < J.nhero; i++)
        for (int j = JP_FIRST; j <= JP_LAST; j++) {
            if (J.e[i].now.level[j] >= J.e[i].was.level[j]) continue;
            if (n < max) o[n] = (drop_t){i, j, J.e[i].was.level[j], J.e[i].now.level[j]};
            n++;
        }
    return n;
}
static void carry_out(void) {
    for (int i = 0; i < J.nhero; i++) if (jp_changed(&J.e[i])) jobwork_apply(J.id[i], &J.e[i], game_rules()->job_forget);
}
static void gone_make(void);
static int win_rows(void);
static int done(void) {
    if (!changed()) return 0;
    if (drops(NULL, 0)) { gone_make(); J.win = W_DROP; J.at = win_rows() - 1; return 0; }  /* (the hand on "Go back") */
    carry_out();
    return 1;
}
static int leave(void) {
    if (!changed()) return 1;
    J.win = W_LEAVE; J.at = 1;
    return 0;
}

/* ---- the windows: their rows */
typedef struct { int hero; jw_skill k; } gone_t;
static gone_t g_gone[8 * 160];  /* what "Forget abilities" takes, by hero */
static int g_ngone;
static void gone_make(void) {
    static jw_skill k[160];
    g_ngone = 0;
    if (!game_rules()->job_forget) return;
    for (int i = 0; i < J.nhero; i++) {
        const int n = jobwork_lost(J.id[i], &J.e[i], k, 160);
        for (int q = 0; q < n && q < 160; q++) g_gone[g_ngone++] = (gone_t){i, k[q]};
    }
}
enum { NAMED = 6 };  /* one job: so many names stand in the window itself */
static int listed(void) { return g_ngone > 0 && (drops(NULL, 0) > 1 || g_ngone > NAMED); }  /* the row "Show the abilities..." */
static int win_rows(void) { return J.win == W_FREE || J.win == W_EXTRA ? 4 : J.win == W_DROP && listed() ? 3 : J.win == W_SKILLS ? 1 : 2; }
static int set_free(int n) {  /* for all of them, or for none */
    jp_edit e[8];
    memcpy(e, J.e, sizeof e);
    for (int i = 0; i < J.nhero; i++) if (J.who == J.nhero || J.who == i) { const int r = jp_set_free(&e[i], n); if (r != JP_OK) { J.why = r; J.num2 = i; return 0; } }
    memcpy(J.e, e, sizeof e);
    return 1;
}
static const int k_amounts[] = {1, 5, 10, 25, 50, 100, 255};
static void amount_step(int d) {
    int i = 0, n = (int)(sizeof k_amounts / sizeof *k_amounts);
    while (i < n - 1 && k_amounts[i] < J.amount) i++;
    J.amount = k_amounts[(i + d + n) % n];
}
enum { SHOWN = 11 };
typedef struct { int head, a, b; } srow_t;  /* a hero's name, or two of his abilities (b -1 = none) */
static int skill_rows(srow_t *o, int max) {
    int n = 0;
    for (int q = 0; q < g_ngone;) {
        const int h = g_gone[q].hero;
        if (n < max) o[n] = (srow_t){1, h, -1};
        n++;
        while (q < g_ngone && g_gone[q].hero == h) {
            const int two = q + 1 < g_ngone && g_gone[q + 1].hero == h;
            if (n < max) o[n] = (srow_t){0, q, two ? q + 1 : -1};
            n++; q += 1 + two;
        }
    }
    return n;
}
static void draw(void);
static int free_now(void) {  /* the free levels of the hero (or of all) in "Change free levels"; 99 = they aren't the same */
    int was = -1;
    for (int i = 0; i < J.nhero; i++) if (J.who == i || J.who == J.nhero) { const int f = jp_free(&J.e[i].now); was = was < 0 || was == f ? f : 99; }
    return was;
}
static int win_press(int pb) {
    const int n = win_rows(), d = pb == PB_LEFT ? -1 : 1;
    if (J.win == W_SKILLS) {
        const int most = skill_rows(NULL, 0) - SHOWN, step = pb == PB_UP ? -1 : pb == PB_DOWN ? 1 : pb == PB_L || pb == PB_LEFT ? 1 - SHOWN : pb == PB_R || pb == PB_RIGHT ? SHOWN - 1 : 0;
        if (step) { J.first += step; if (J.first > most) J.first = most; if (J.first < 0) J.first = 0; return 0; }
        if (pb == PB_B) pb = PB_A;
    }
    switch (pb) {
    case PB_UP: J.at = (J.at + n - 1) % n; return 0;
    case PB_DOWN: J.at = (J.at + 1) % n; return 0;
    case PB_LEFT: case PB_RIGHT:
        if (J.win != W_FREE && J.win != W_EXTRA) return 0;
        if (J.at == 0) J.who = (J.who + d + J.nhero + 1) % (J.nhero + 1);
        else if (J.at == 1 && J.win == W_EXTRA) amount_step(d);
        else if (J.at == 1) J.num = (J.num + d + JP_TOP + 1) % (JP_TOP + 1);
        return 0;
    case PB_B: { const int alone = J.win == W_EXTRA; J.win = W_NONE; return alone; }
    case PB_A: case PB_START: break;
    default: return 0;
    }
    switch (J.win) {
    case W_DROP:
        if (win_rows() == 3 && J.at == 1) { J.win = W_SKILLS; J.at = J.first = 0; return 0; }
        J.win = W_NONE;
        if (J.at == 0) { carry_out(); return 1; }
        return 0;
    case W_LEAVE: J.win = W_NONE; return J.at == 0;
    case W_FREE:
        if (J.at == 3 || (J.at == 2 && free_now() != J.num && set_free(J.num))) J.win = W_NONE;  /* (not possible: it stays and says why) */
        return 0;
    case W_SKILLS: J.win = W_DROP; J.at = win_rows() - 2; return 0;
    case W_DRAW:
        J.win = W_NONE;
        if (J.at == 0) { draw(); if (g_apply) g_apply(); }
        return 0;
    case W_EXTRA:  /* at once: it takes nothing from anyone but the points themselves */
        if (J.at < 2) return 0;
        for (int i = 0; i < J.nhero; i++) if (J.who == J.nhero || J.who == i) {
            jp_extra(&J.e[i], J.at == 2 ? J.amount : -J.amount);
            jobwork_apply(J.id[i], &J.e[i], 0);
        }
        return 0;
    }
    return 0;
}
/* ---- the page */
static int side_on(int s) { return s == S_TAKE ? J.n > 0 : s == S_FREE ? J.n > 0 && !game_rules_locked() : s == S_UNDO ? jp_changed(ed()) : s == S_DONE ? changed() > 0 : 1; }
static void full(void) { if (ed()->costs && ed()->now.points == JP_MOST) J.why = JP_FULL; }  /* (what didn't fit stays in the jobs: say why) */
static int side_do(int s) {
    if (!side_on(s)) return 0;
    switch (s) {
    case S_TAKE: jp_take_all(ed()); full(); return 0;
    case S_FREE: J.win = W_FREE; J.at = 1; J.who = J.h; J.num = jp_free(&ed()->now); return 0;
    case S_UNDO: jp_undo(ed()); return 0;
    case S_DONE: return done();
    }
    return leave();
}
static int press(int pb) {
    J.why = JP_OK;
    if (J.win) return win_press(pb);
    if (pb == PB_L || pb == PB_R) {
        J.h = (J.h + (pb == PB_L ? J.nhero - 1 : 1)) % J.nhero;
        list_make(); to_row(J.sel);
        return 0;
    }
    if (pb == PB_X) { if (J.n && J.side < 0) { jp_take_job(ed(), J.list[J.sel]); full(); } return 0; }
    if (g_touch && J.side < 0 && (pb == PB_UP || pb == PB_DOWN || pb == PB_LEFT || pb == PB_RIGHT)) J.touched = 1;  /* (its button at the right gets the job's name) */
    if (J.side >= 0) switch (pb) {
        case PB_UP: J.side = (J.side + S_N - 1) % S_N; return 0;
        case PB_DOWN: J.side = (J.side + 1) % S_N; return 0;
        case PB_LEFT: if (J.n) J.side = -1; return 0;  /* to the jobs, at the left */
        case PB_B: return leave();
        case PB_A: case PB_START: return side_do(J.side);
        default: return 0;
    }
    switch (pb) {
    case PB_UP: to_row(J.sel - 1); return 0;
    case PB_DOWN: to_row(J.sel + 1); return 0;
    case PB_RIGHT: if (J.n) J.why = jp_right(ed(), J.list[J.sel]); return 0;
    case PB_LEFT: if (J.n) J.why = jp_left(ed(), J.list[J.sel]); return 0;
    case PB_A: case PB_START: J.side = changed() ? S_DONE : S_TAKE; return 0;  /* (nothing changed: Done is grey) */
    /* owner 12-31: B goes to the menu at the right first, a second B leaves (the touch look has no hand there) */
    case PB_B: if (g_touch) return leave(); J.side = changed() ? S_DONE : S_CANCEL; return 0;
    }
    return 0;
}
static void draw(void) {
    const unsigned was = g_settings.job_story_seed;
    do g_settings.job_story_seed = (unsigned)((SDL_GetTicksNS() + was) * 0x9e3779b97f4a7c15ull >> 33) | 1; while (g_settings.job_story_seed == was);
}
static int in_run(int row) { return game_rules_locked() && row != SET_EXTRA && row != SET_NOW; }  /* the run's own rules: the row shows them, nothing changes them */
static int still(int row) { return in_run(row) || (row == SET_FREE && g_playing); }  /* grey: nothing changes it now */
static int drawn(void) { return !game_rules_locked() && (g_settings.job_story >= JP_STORY_SHUFFLED); }
static void set_change(int row, int d) {
    if (still(row)) return;
    settings_t *g = &g_settings;
    const int n = g_own.is ? 4 : 3;
    switch (row) {
    case SET_STYLE: style_set((style_now() + d + n) % n); break;
    case SET_STORY:
        g->job_story = (g->job_story + d + JP_STORY_COUNT) % JP_STORY_COUNT;
        /* drawn once and kept: a look at another value and back must not deal a game that is being played anew */
        if (g->job_story >= JP_STORY_SHUFFLED && !g->job_story_seed) draw();
        break;
    case SET_FREE: g->job_free = (g->job_free + d + JP_TOP + 1) % (JP_TOP + 1); break;
    case SET_RAISE: g->job_costs_nothing = !g->job_costs_nothing; break;
    case SET_BACK: g->job_take_all = !g->job_take_all; break;
    case SET_DROP: g->job_forget = !g->job_forget; break;
    default: return;
    }
    own_keep();
    J.count++;
    if (g_apply) g_apply();
}
static const int k_tset[SET_N] = {SET_STYLE, SET_STORY, SET_FREE, SET_EXTRA, SET_NOW, SET_RAISE, SET_BACK, SET_DROP};  /* the touch look's order */
static int tset_of(int row) { for (int i = 0; i < SET_N; i++) if (k_tset[i] == row) return i; return 0; }
static void set_step(int d, int round) {
    const int at = (g_touch ? tset_of(J.set - 1) : J.set - 1) + d;
    if (!round && (at < 0 || at >= SET_N)) return;
    const int to = (at + SET_N) % SET_N;
    J.set = (g_touch ? k_tset[to] : to) + 1; J.count++;
}
static int set_press(int pb) {
    const int row = J.set - 1;
    if (J.info) { J.info = 0; J.count++; return 0; }
    if (J.win) { win_press(pb); J.count++; return 0; }
    switch (pb) {
    case PB_UP: case PB_DOWN: set_step(pb == PB_UP ? -1 : 1, 1); return 0;
    case PB_LEFT: case PB_RIGHT: set_change(row, pb == PB_LEFT ? -1 : 1); return 0;
    case PB_A: case PB_START:
        if (row == SET_NOW || row == SET_EXTRA) heroes_open(row == SET_EXTRA);
        else if (row == SET_STORY && drawn()) { J.win = W_DRAW; J.at = 1; J.count++; }
        else set_change(row, 1);
        return 0;
    case PB_X: J.info = 1; J.count++; return 0;
    case PB_B: return 1;
    }
    return 0;
}
int jobpage_press(int pb) {
    if (!J.open) return 1;
    if (J.set) return set_press(pb);
    const jp_edit e = *ed();
    const int was[] = {J.h, J.sel, J.side, J.win, J.at, J.who, J.num, J.amount, J.first}, r = press(pb), is[] = {J.h, J.sel, J.side, J.win, J.at, J.who, J.num, J.amount, J.first};
    if (memcmp(was, is, sizeof was) || memcmp(&e, ed(), sizeof e)) J.count++;
    if (r && g_menu >= 0 && !J.extra) return 1;  /* back to the game's Job page */
    if (r) back_to_settings();
    return 0;
}
void jobpage_wheel(int d) {
    if (J.win == W_SKILLS) { jobpage_press(d < 0 ? PB_UP : PB_DOWN); return; }
    if (J.set) { if (!J.info && !J.win) set_step(d, 0); return; }
    if (!J.win && J.side < 0 && J.sel + d >= 0 && J.sel + d < J.n) { to_row(J.sel + d); J.count++; }
}

/* ---- drawing */
static void vc(float x, float mid, const char *s, float z, uint32_t c, int ax) { bp_text_vc(x, mid - 25, 50, s, z, c, ax); }
static void edge(float x, float y, float w, float h, float t, uint32_t c, float a) {
    bp_rect(x, y, w, t, 0, c, c, a); bp_rect(x, y + h - t, w, t, 0, c, c, a);
    bp_rect(x, y + t, t, h - 2 * t, 0, c, c, a); bp_rect(x + w - t, y + t, t, h - 2 * t, 0, c, c, a);
}
/* the 20 steps of a job: full = its level, only the edge = it can go there; the free ones blue, those from points gold. The others: the window's own colour, a little lighter */
static int g_bar_top = JP_TOP;  /* a Rift's top level of the job: the bar ends there */
void jobpage_bar(float x, float mid, float w, float h, int level, int reach, int free_levels) {
    const float in = w - w * .2f, y = mid - h / 2;
    for (int i = 0; i < JP_TOP && (i < g_bar_top || i < reach); i++) {
        const uint32_t c = i < free_levels ? FREE_C : PAID_C;
        const float a = x + w * (float)i;
        if (i < level && i < reach) bp_rect(a, y, in, h, 0, c, c, 1);
        else if (i < reach) { bp_rect(a, y, in, h, 0, c, c, .22f); edge(a, y, in, h, 1.5f, c, 1); }
        else { bp_rect(a, y, in, h, 0, MK_WHITE, MK_WHITE, .05f); edge(a, y, in, h, 1, MK_WHITE, .27f); }
    }
}
static struct { float x, y, w, h; } g_help = {LX + 48, HY, LW - 100, HH};
/* the help: two lines, or three smaller ones. A line of its own begins at \n; from \v to the end of its line: left out where that makes three */
static float lines(const char *s, float y, float z, float step, int draw) {
    char l[500];
    snprintf(l, sizeof l, "%s", s);
    for (char *p = l, *n; p; p = n) { n = strchr(p, '\n'); if (n) *n++ = 0; y = bp_para(g_help.x, y, g_help.w, p, z, step, MK_WHITE, draw); }
    return y;
}
static void help_draw(const char *s) {
    char t[500];
    float z = 29, step = 42;
    snprintf(t, sizeof t, "%s", s);
    char *const extra = strchr(t, '\v');
    if (extra) {
        *extra = ' ';
        if (lines(t, 0, 26, 37, 0) > 2 * 37 + 1) { const char *const on = strchr(extra, '\n'); memmove(extra, on ? on : "", on ? strlen(on) + 1 : 1); }
    }
    s = t;
    if (lines(s, 0, z, step, 0) > 2 * step + 1) { z = 26; step = 37; }
    while (z > 16 && lines(s, 0, z, step, 0) > 3 * step + 1) z -= 1;
    lines(s, g_help.y + g_help.h / 2 - lines(s, 0, z, step, 0) / 2 + step * .5f + z * .36f, z, step, 1);
}
static const char *help(void) {
    static char t[500];
    const jp_edit *e = ed();
    const int all = game_rules()->job_all, forget = game_rules()->job_forget;
    switch (J.why) {
    case JP_NO_POINTS: return "You have no points left. You can take some back from another job.";
    case JP_AT_TOP: return "This job can't go any higher.";
    case JP_AT_BOTTOM: return e->costs ? "These levels are free. There is no point to take back." : "This job can't go any lower.";
    case JP_REACHED: return game_rules_locked() ? "The job already reached this level." : "The job already reached this level. You can change this rule: \"Getting points back\".";
    case JP_FULL: return "A hero can't hold more than 255 points.";
    }
    if (J.side >= 0) switch (J.side) {
        case S_TAKE: if (!e->costs) return all ? "Bring every job down to its free levels. Your points stay the same." : "Bring every job down to the level it has now. Your points stay the same.";
            return all ? "Take back every point. Jobs that already reached those levels will drop." : "Take back every point for levels your jobs haven't reached yet. No job loses a level.";
        case S_FREE: return game_rules_locked() ? "Set by your run." : "How high every job can go before it needs job points. The original game uses 3.";
        case S_UNDO: return "Forget the changes you made to this hero.";
        case S_DONE: return "Keep your changes, for all heroes.";
        default: return "Leave without changing anything.";
    }
    if (!J.n) return "";
    const int j = J.list[J.sel], open = jp_open_points(&e->now, j);
    const char *const how = g_touch ? "Tap the arrows to give or take back a point." : "Press Right to add a point and Left to take one back.";
    if (jp_drops(e, j)) {
        const int less = jobwork_slots_lost(J.id[J.h], e);
        const char *h = hero(J.h);
        snprintf(t, sizeof t, "%s drops to level %d. %s\n%s loses some HP and stats%s.\vPoints and fighting bring the levels back.", job_name(j), e->now.level[j],
                 forget ? "Some abilities are lost." : "No ability is lost.", h, less == 1 ? ", and one ability slot" : less > 1 ? ", and ability slots" : "");
        return t;
    }
    if (!e->costs) return "Raising a job level is free right now. Pick any level from 0 to 20. Your points stay the same.";
    if (jp_changed(e)) return "Yellow numbers are the ones you changed. Pick Done to keep your changes.";
    if (open) snprintf(t, sizeof t, "%s\nThis job has %d point%s for levels not reached yet.\vYou lose nothing if you take %s back.", how, open, open == 1 ? "" : "s", open == 1 ? "it" : "them");
    else snprintf(t, sizeof t, "%s", how);
    return t;
}
static void none_draw(float x, float y, float w) {  /* where the jobs would be */
    char t[80];
    snprintf(t, sizeof t, "%.30s has no jobs to change yet.", hero(J.h));
    vc(x, y - 26, t, mk_fit(t, 32, 18, w), MK_WHITE, 1);
    vc(x, y + 26, "The story gives you jobs later.", mk_fit("The story gives you jobs later.", 32, 18, w), HEAD_C, 1);
}
static void row_draw(int i, int r) {
    const jp_edit *e = ed();
    const int j = J.list[i], lv = e->now.level[j], hi = e->now.reach[j], on = i == J.sel && J.side < 0 && !J.win;
    const float mid = ROW_Y + ROW_H * (float)r + 25;
    char t[40];
    if (i == J.sel) { if (J.side < 0) mk_bar(LX + 38, mid - 21, LW - 78, 42); mk_hand(210, mid, !on); }
    vc(210, mid, job_name(j), mk_fit(job_name(j), 32, 20, BAR_X - 220), MK_WHITE, 0);
    g_bar_top = e->top[j];
    jobpage_bar(BAR_X, mid, STEP, 18, lv, hi, jp_free(&e->now));
    g_bar_top = JP_TOP;
    snprintf(t, sizeof t, "%d", lv);
    vc(LEVEL_X, mid, t, 32, lv != e->was.level[j] ? YELLOW : MK_WHITE, 1);
    snprintf(t, sizeof t, "%d", hi);
    vc(1050, mid, t, 32, hi != e->was.reach[j] ? YELLOW : MK_WHITE, 1);
    mk_arrow(990, mid, 22, -1, on ? MK_WHITE : DIM_C);
    mk_arrow(1110, mid, 22, 1, on ? MK_WHITE : DIM_C);
    if (hi > lv && bp_text_width("17 not reached", 25) <= 180) {  /* (a font too wide for it: on no row, the open steps say it) */
        snprintf(t, sizeof t, "%d not reached", hi - lv);
        vc(LX + LW - 50, mid, t, 25, on ? mk_soft() : DIM_C, 2);
    }
}
/* a pixel font has few sizes: one step smaller is half as big */
static const char *short_of(const char *s, const char *brief, float room) { return brief && bp_text_width(s, mk_fit(s, 30, 24, room)) > room ? brief : s; }
static void page_draw(void) {
    char t[80];
    mk_window(LX, LY, LW, LH);
    mk_window(SX, LY, SW, TH);
    mk_window(SX, SY, SW, SH);
    mk_window(LX, HY, LW, HH);
    vc(LX + LW / 2.f, 122, hero(J.h), mk_fit(hero(J.h), 46, 24, LW - 200), MK_WHITE, 1);
    bp_rule(LX + 48, 164, LW - 96);
    if (!J.n) none_draw(LX + LW / 2.f, (164 + LY + LH) / 2.f, LW - 100);
    else { vc(210, 187, "Job", 25, HEAD_C, 0); vc(LEVEL_X, 187, "Level", 25, HEAD_C, 1); vc(1050, 187, "Can reach", 25, HEAD_C, 1); }
    for (int r = 0; r < ROWS && J.top + r < J.n; r++) row_draw(J.top + r, r);
    if (J.n > ROWS) {  /* there are more: a bar as the news page has */
        const float x = LX + LW - 34, h = ROWS * ROW_H - 10, part = h * ROWS / (float)J.n;
        bp_rect(x, ROW_Y + 5, 8, h, 4, 0xff201008u, 0xff201008u, .38f);
        bp_rect(x, ROW_Y + 5 + (h - part) * (float)J.top / (float)(J.n - ROWS), 8, part, 4, 0xffe0d0c8u, 0xffe0d0c8u, 1);
    }
    bp_text_box(SX, LY, SW, TH, "Job points", mk_fit("Job points", 50, 28, SW - 60), MK_WHITE);
    snprintf(t, sizeof t, "%d", ed()->now.points);
    const char *const pts = short_of("Points to spend", "Points", 275);
    vc(SX + 48, 262, pts, mk_fit(pts, 30, 18, 275), MK_WHITE, 0);
    vc(SX + SW - 30, 262, t, 30, ed()->now.points != ed()->was.points ? YELLOW : MK_WHITE, 2);
    bp_rule(SX + 38, 299, SW - 76);
    bp_rule(SX + 38, 496, SW - 76);
    static const char *const word[S_N][2] = {{"Take back all job points", "Take back all"}, {"Change free levels...", "Free levels..."}, {"Undo"}, {"Done"}, {"Cancel"}};
    for (int i = 0; i < S_N; i++) {
        if (J.side == i) { mk_bar(SX + 34, (float)k_side_y[i] - 24, SW - 60, 48); mk_hand(SX + 48, (float)k_side_y[i], J.win != 0); }
        const char *const w = i == S_TAKE && !ed()->costs ? "Lower all jobs" : short_of(word[i][0], word[i][1], SW - 70);
        vc(SX + 48, (float)k_side_y[i], w, mk_fit(w, 30, 16, SW - 70), side_on(i) ? MK_WHITE : DIM_C, 0);
    }
    if (!ed()->costs) bp_para(SX + 48, 680, SW - 78, "Raising a job level is free", 26, 38, HEAD_C, 1);
    if (!J.win) help_draw(help());
}

/* ---- a window: its lines are made first, so its height fits them */
enum { L_ROW, L_VALUE, L_TEXT, L_TWO };  /* a row to choose, one with a value, a text, two names beside each other */
typedef struct { int kind, row, off; char a[200], b[100]; } line_t;
static line_t g_line[20];
static int g_nline;
static struct { float y, h, z; } g_win;
static struct { int on, x, y, first; } g_down;  /* a finger or the mouse's button */
static float g_row_y[4], g_row_h = WROW;
enum { TROW = 92 };  /* a row to choose in the touch look: a button for a finger */
static line_t *line(int kind, int row) { line_t *l = &g_line[g_nline < 19 ? g_nline++ : 19]; memset(l, 0, sizeof *l); l->kind = kind; l->row = row; return l; }
#define ROW_(r, ...) snprintf(line(L_ROW, r)->a, 200, __VA_ARGS__)
static void text(const char *s) {  /* on as many lines as it needs */
    char l[300];
    snprintf(l, sizeof l, "%s", s);
    for (char *p = l; *p;) {
        char *cut = NULL;
        for (char *q = p;; q++) {
            if (*q && *q != ' ') continue;
            const char was = *q;
            *q = 0;
            const int fits = bp_text_width(p, 29) <= WW - 130;
            *q = was;
            if (fits || !cut) cut = q;
            if (!fits || !was) break;
        }
        char *next = *cut ? cut + 1 : cut;
        *cut = 0;
        snprintf(line(L_TEXT, -1)->a, 200, "%s", p);
        p = next;
    }
}
static void text_f(const char *f, ...) { char t[300]; va_list v; va_start(v, f); vsnprintf(t, sizeof t, f, v); va_end(v); text(t); }
#define TEXT_ text_f
static void value(int row, const char *name, const char *v) { line_t *l = line(L_VALUE, row); snprintf(l->a, sizeof l->a, "%s", name); snprintf(l->b, sizeof l->b, "%s", v); }
static const char *skill(int q) { const char *const n = jobwork_name(g_gone[q].k.kind, g_gone[q].k.id); return *n ? n : "An ability"; }
static const char *win_lines(void) {
    char t[100];
    g_nline = 0;
    switch (J.win) {
    case W_DROP: {
        enum { MOST = 10 };  /* five lines of two; more are counted: "Go back" always has its place */
        drop_t d[MOST];
        const int n = drops(d, MOST), show = n > MOST ? MOST - 1 : n, two = n > 5;
        int many = 0, first = -1;
        for (int i = 0; i < J.nhero; i++) {
            int any = 0;
            for (int j = JP_FIRST; j <= JP_LAST; j++) any |= jp_drops(&J.e[i], j);
            if (any) { many++; if (first < 0) first = i; }
        }
        if (n == 1) {  /* one job: all of it by name */
            const int less = jobwork_slots_lost(J.id[first], &J.e[first]);
            const char *const job = job_name(d[0].job), *const h = hero(first);
            if (!g_ngone && !less) TEXT_("%s drops from level %d to %d.", job, d[0].from, d[0].to);
            else TEXT_("%s drops from level %d to %d, so %s loses:", job, d[0].from, d[0].to, h);
            if (!listed()) for (int q = 0; q < g_ngone; q++) {
                if (q % 2 && g_ngone > 3) snprintf(g_line[g_nline - 1].b, 100, "%.90s", skill(q));
                else snprintf(line(g_ngone > 3 ? L_TWO : L_TEXT, -2)->a, 200, "%.90s", skill(q));
            } else snprintf(line(L_TEXT, -2)->a, 200, "%d abilities", g_ngone);
            if (less) snprintf(line(L_TEXT, -2)->a, 200, less == 1 ? "One ability slot, while %s has this job" : "Ability slots, while %s has this job", h);
            if (jobwork_undresses(J.id[first], &J.e[first], game_rules()->job_forget)) TEXT_("%s takes off all equipment. It goes into the bag.", h);
            if (g_ngone) TEXT_("%s can learn %s again. Everything from shops and the story stays.", h, g_ngone == 1 ? "it" : "them");
            else TEXT_("%s keeps every ability. Points and fighting bring the levels back.", h);
        } else {
            TEXT_(many > 1 ? "These jobs lose levels:" : "These jobs of %s lose levels:", hero(first));
            for (int i = 0; i < show + (n > MOST); i++) {
                char *o;
                if (two && i % 2) o = g_line[g_nline - 1].b; else o = line(two ? L_TWO : L_TEXT, -2)->a;
                if (i == show) { snprintf(o, 100, "and %d more", n - show); break; }
                for (int brief = 0; brief < 2; brief++) {
                    snprintf(o, 100, "%.30s%s%.30s: %s%d to %d", many > 1 ? hero(d[i].hero) : "", many > 1 ? ", " : "", job_name(d[i].job), brief ? "" : "level ", d[i].from, d[i].to);
                    if (!two || bp_text_width(o, 30) <= 530) break;
                }
            }
            int bare = 0, who = 0;
            for (int i = 0; i < J.nhero; i++) if (jp_changed(&J.e[i]) && jobwork_undresses(J.id[i], &J.e[i], game_rules()->job_forget)) { bare++; who = i; }
            if (bare == 1) TEXT_("%s takes off all equipment. It goes into the bag.", hero(who));
            else if (bare) TEXT_("%d heroes take off all equipment. It goes into the bag.", bare);
            if (g_ngone) TEXT_("%s %d abilit%s from those levels, and can learn %s again.", many > 1 ? "Your heroes forget" : "The hero forgets", g_ngone, g_ngone == 1 ? "y" : "ies", g_ngone == 1 ? "it" : "them");
            else TEXT_("%s Points and fighting bring the levels back.", many > 1 ? "Your heroes keep every ability." : "The hero keeps every ability.");
        }
        ROW_(0, "Yes, change %s", n == 1 ? "it" : "them");
        if (listed()) ROW_(1, "Show the abilities...");
        ROW_(win_rows() - 1, "Go back");
        return n == 1 ? "A job will drop" : "Some jobs will drop";
    }
    case W_SKILLS: {
        static srow_t o[8 * 81 + 8];
        const int n = skill_rows(o, (int)(sizeof o / sizeof *o));
        for (int i = J.first; i < n && i < J.first + SHOWN; i++) {
            if (o[i].head) { snprintf(line(L_TEXT, -1)->a, 200, "%s", hero(o[i].a)); continue; }
            line_t *const l = line(L_TWO, -2);
            snprintf(l->a, sizeof l->a, "%.90s", skill(o[i].a));
            if (o[i].b >= 0) snprintf(l->b, sizeof l->b, "%.90s", skill(o[i].b));
        }
        ROW_(0, "Go back");
        static char title[60];
        if (J.first >= n) return "";
        int many = 0;
        for (int i = 0; i < n; i++) many += o[i].head;
        if (many > 1 && n <= SHOWN) return "Your heroes will forget";  /* all of it is seen at once */
        snprintf(title, sizeof title, "%.40s will forget", hero(o[J.first].head ? o[J.first].a : g_gone[o[J.first].a].hero));  /* whose the line at the top is */
        return title;
    }
    case W_DRAW:
        TEXT_("The gifts you already got stay. The ones still to come will change, in every save. Your total may end up higher or lower.");
        ROW_(0, "Yes, draw again"); ROW_(1, "Go back");
        return "Draw new gifts?";
    case W_LEAVE:
        TEXT_("You changed some jobs. Your changes will be lost.");
        ROW_(0, "Yes, leave"); ROW_(1, "Go back");
        return "Leave this page?";
    case W_FREE: {
        value(0, "For", hero(J.who));
        snprintf(t, sizeof t, "%d", J.num);
        value(1, "Free levels", t);
        const int was = free_now();
        if (was == J.num) TEXT_("Every job can reach level %d for free now.", was);
        else if (was < 99) TEXT_("Every job will be able to reach level %d for free. Before, it was %d.", J.num, was);
        else TEXT_("Every job will be able to reach level %d for free.", J.num);
        TEXT_("Points you already spent still count on top.");
        if (J.why == JP_FULL) TEXT_("That would give %s more than 255 points, so nothing was changed.", hero(J.num2));
        else if (ed()->costs) TEXT_("If a job would go past 20, you get the extra points back.");
        else TEXT_("No job goes past 20. Your points stay the same.");
        ROW_(2, "Set them"); g_line[g_nline - 1].off = was == J.num;
        ROW_(3, "Go back");
        return "Change free levels";
    }
    default: {
        value(0, "For", hero(J.who));
        snprintf(t, sizeof t, "%d", J.amount);
        value(1, "Points", t);
        ROW_(2, "Add %d", J.amount); ROW_(3, "Take away %d", J.amount);
        char p[300];
        int k = snprintf(p, sizeof p, "Points to spend: ");
        for (int i = 0, c = 0; i < J.nhero && k < 260; i++) if (J.who == J.nhero || J.who == i) k += snprintf(p + k, sizeof p - (size_t)k, "%s%.20s %d", c++ ? ", " : "", hero(i), J.e[i].now.points);
        text(p);
        return "Extra job points";
    }
    }
}
static struct { const char *title; float row; } g_wl;
static void win_measure(void) {  /* its lines and its place; then win_draw, as often as it takes */
    g_wl.title = win_lines();
    int choose = 0;
    for (int i = 0; i < g_nline; i++) choose += g_line[i].row >= 0;
    const float row = fminf(WROW, (g_touch ? 900 - TROW * (float)choose : 850) / (float)(g_touch ? g_nline > choose ? g_nline - choose : 1 : g_nline));  /* all of it always has its place on the screen */
    g_row_h = g_touch ? TROW : row;
    g_win.h = 150 + row * (float)(g_nline - choose) + g_row_h * (float)choose;
    g_win.y = ((g_touch ? 1080 : 1026) - g_win.h) / 2;
    g_wl.row = row;
}
static void win_draw(void) {
    const char *const title = g_wl.title;
    const float row = g_wl.row;
    const int all = J.win == W_SKILLS ? skill_rows(NULL, 0) : 0;
    mk_window(WX, g_win.y, WW, g_win.h);
    vc(960, g_win.y + 54, title, mk_fit(title, 44, 26, WW - 120), MK_WHITE, 1);
    bp_rule(WX + 52, g_win.y + 96, WW - 104);
    if (all > SHOWN) {
        const float x = WX + WW - 40, y = g_win.y + 118, h = row * SHOWN - 8, part = h * SHOWN / (float)all;
        bp_rect(x, y, 8, h, 4, 0xff201008u, 0xff201008u, .38f);
        bp_rect(x, y + (h - part) * (float)J.first / (float)(all - SHOWN), 8, part, 4, 0xffe0d0c8u, 0xffe0d0c8u, 1);
    }
    float top = g_win.y + 140 - row / 2;
    for (int i = 0; i < g_nline; i++) {
        const line_t *l = &g_line[i];
        const float high = l->row >= 0 ? g_row_h : row, mid = top + high / 2;
        const int on = l->row >= 0 && l->row == J.at;
        top += high;
        if (l->row >= 0) g_row_y[l->row] = mid;
        if (g_touch && l->row >= 0) {
            const int held = g_down.on && fabsf((float)g_down.y - mid) < high / 2;
            if (l->kind == L_ROW) {
                mk_touch(TP_BUTTON, WX + 60, mid - 40, WW - 120, 80, held ? 3 : 0);
                bp_text_box(WX + 60, mid - 40, WW - 120, 80, l->a, 32, l->off ? DIM_C : MK_WHITE);
                if (on) mk_hand(960 - bp_text_width(l->a, 32) / 2, mid, 0);
            } else {
                vc(WX + 122, mid, l->a, 32, MK_WHITE, 0);
                if (on) mk_hand(WX + 122, mid, 0);
                vc(1170, mid, l->b, mk_fit(l->b, 32, 18, 230), MK_WHITE, 1);
                for (int d = -1; d < 2; d += 2) { mk_touch(TP_BUTTON, 1170 + 185 * (float)d - 48, mid - 40, 96, 80, held && (g_down.x > 1170) == (d > 0) ? 3 : 0); mk_arrow(1170 + 185 * (float)d, mid, 36, d, MK_WHITE); }
            }
            continue;
        }
        if (on) { mk_bar(WX + 42, mid - 23, WW - 84, 46); mk_hand(WX + 122, mid, 0); }
        if (l->kind == L_TEXT) vc(l->row == -2 ? WX + 122 : WX + 76, mid, l->a, mk_fit(l->a, l->row == -2 ? 32 : 29, 15, WW - (l->row == -2 ? 170 : 130)), l->row == -2 ? MK_WHITE : HEAD_C, 0);
        else if (l->kind == L_TWO) {
            vc(WX + 122, mid, l->a, mk_fit(l->a, 30, 15, 530), MK_WHITE, 0);
            vc(WX + 680, mid, l->b, mk_fit(l->b, 30, 15, 530), MK_WHITE, 0);
        } else {
            vc(WX + 122, mid, l->a, 32, l->off ? DIM_C : MK_WHITE, 0);
            if (l->kind == L_VALUE) {
                vc(1170, mid, l->b, mk_fit(l->b, 32, 18, 260), MK_WHITE, 1);
                mk_arrow(1020, mid, 22, -1, on ? MK_WHITE : DIM_C); mk_arrow(1320, mid, 22, 1, on ? MK_WHITE : DIM_C);
            }
        }
    }
}
/* ---- the settings' page */
static const float k_set_y[SET_N] = {200, 314, 368, 422, 536, 590, 644, 714};
static const char *set_name(int r) {
    static const char *const n[SET_N] = {"Style", "Points from the story", "Free levels", "Extra points...", "Raising a job level", "Getting points back", "When a job drops a level", "Change job points now..."};
    return n[r];
}
static const char *set_value(int r) {
    static const char *const style[] = {"Standard", "Easy going", "No limits", "Custom"};
    static const char *const story[JP_STORY_COUNT] = {"Standard", "None", "Half", "2x", "3x", "4x", "6x", "8x", "12x", "16x", "Shuffled", "Random"};
    static char t[8];
    const settings_t *g = &g_settings;
    if (in_run(r)) switch (r) {
    case SET_STYLE: return "Your run";
    case SET_STORY: return story[game_rules()->job_story];
    case SET_FREE: return "3";
    case SET_RAISE: return "Uses a point";
    case SET_BACK: return "Not reached yet";
    default: return "Keep abilities";
    }
    switch (r) {
    case SET_STYLE: return style[style_now()];
    case SET_STORY: return story[g->job_story];
    case SET_FREE: snprintf(t, sizeof t, "%d", g->job_free); return t;
    case SET_RAISE: return g->job_costs_nothing ? "Is free" : "Uses a point";
    case SET_BACK: return g->job_take_all ? "All" : "Not reached yet";
    case SET_DROP: return g->job_forget ? "Forget abilities" : "Keep abilities";
    }
    return NULL;
}
static const char *set_help(int r) {
    static char t[300];
    const settings_t *g = &g_settings;
    const char *a = "", *b = "";
    if (in_run(r)) return "Set by your run.";
    if ((r == SET_NOW || r == SET_EXTRA) && why_not(r == SET_EXTRA)) return why_not(r == SET_EXTRA);
    switch (r) {
    case SET_STYLE: {
        static const char *const s[] = {"Job points work like in the original game.", "The story gives you twice as many points, and you can take back any point you spent.",
                                        "No job level needs job points. Pick how high each job can go, up to 20.", "You changed some rows yourself."};
        a = "Pick a style, and it sets all the rows below for you."; b = s[style_now()];
        break;
    }
    case SET_STORY:
        a = "Pick how many job points the story gives your heroes.";
        switch (g->job_story) {
        case JP_STORY_STANDARD: b = "The normal amount."; break;
        case JP_STORY_NONE: b = "You get no job points from the story or from Mog Coins."; break;
        case JP_STORY_HALF: b = "You get half as many points."; break;
        case JP_STORY_SHUFFLED: b = "You get the same total, but each gift is bigger or smaller."; break;
        case JP_STORY_RANDOM: b = "Each gift is a surprise: from 1 point to twice as much."; break;
        default: snprintf(t, sizeof t, "%s\nYou get %d times as many points.", a, atoi(set_value(SET_STORY))); return t;
        }
        break;
    case SET_FREE:
        if (g_playing) return "Set this on the title screen before you start a new game.\nIn this game, use Change job points now.";
        a = "Choose the level where jobs start to need job points.\vIn the original game, that's after level 3."; b = "It counts for the next new game you start."; break;
    case SET_EXTRA: return "Give your heroes more job points, or take some away.";
    case SET_RAISE: return g->job_costs_nothing ? "You can raise or lower any job. Your points stay the same." : "Every step higher uses up one job point.";
    case SET_BACK:
        a = "Choose which job points you can get back after you've spent them.";
        b = g->job_take_all ? "Every point. A job drops one level for each point you take from a level it already reached." : "Only points for levels the job hasn't reached yet. No job loses a level."; break;
    case SET_DROP: return g->job_forget ? "The hero forgets what the job taught them at those levels. They can learn it again." : "The hero keeps everything the job taught them.";
    case SET_NOW: return "Pick a hero and move their job points around.";
    }
    snprintf(t, sizeof t, "%s\n%s", a, b);
    return t;
}
static const char k_about[] = "A job point doesn't level up a job by itself. It lets the job go one level higher. You still gain the levels by fighting.";
static const char k_info[] =
    "A job point lets a job go one level higher. You still gain the levels by fighting.\n"
    "\xe2\x80\xa2 Points from the story: this counts for the gifts you haven't got yet, in every save\n"
    "\xe2\x80\xa2 Shuffled and Random: the game draws the gifts once and keeps them, for all your saves\n"
    "\xe2\x80\xa2 Free levels: this is for new games, so you set it on the title screen. A Rifts run always uses 3. A save you load never changes by itself\n"
    "\xe2\x80\xa2 Mastering all jobs: the game still wants every job at level 20 for that\n"
    "\xe2\x80\xa2 Dimensional Rifts: a run has its own rules for job points\n";
static bp_info_t g_info;  /* over_at */
static void info_draw(void) {
    mk_window(420, g_info.y, 1080, g_info.h);
    bp_info_text(&g_info, "Job points", NULL, k_info);
}
static void settings_draw(void) {
    const int row = J.set - 1, fr = game_rules()->job_free, lv = fr > 12 ? fr : 12, hi = lv + fr > JP_TOP ? JP_TOP : lv + fr;
    char t[40];
    mk_window(LX, LY, LW, LH); mk_window(SX, LY, SW, TH); mk_window(SX, SY, SW, SH); mk_window(LX, HY, LW, HH);
    vc(LX + LW / 2.f, 122, "Settings", 46, MK_WHITE, 1);
    bp_rule(LX + 48, 164, LW - 96);
    vc(160, 257, "Getting points", 25, HEAD_C, 0); vc(160, 479, "Using points", 25, HEAD_C, 0);
    for (int i = 0; i < SET_N; i++) {
        const float mid = k_set_y[i];
        const char *v = set_value(i);
        const int off = v ? still(i) : why_not(i == SET_EXTRA) != NULL;
        if (i == row) { mk_bar(LX + 38, mid - 22, LW - 78, 44); mk_hand(210, mid, J.info); }
        vc(210, mid, set_name(i), mk_fit(set_name(i), 32, 20, 600), off ? DIM_C : MK_WHITE, 0);
        if (!v) continue;
        vc(1036, mid, v, mk_fit(v, 32, 18, 330), off ? DIM_C : MK_WHITE, 1);
        if (off) continue;
        mk_arrow(846, mid, 22, -1, i == row ? MK_WHITE : DIM_C); mk_arrow(1226, mid, 22, 1, i == row ? MK_WHITE : DIM_C);
    }
    bp_text_box(SX, LY, SW, TH, "Job points", mk_fit("Job points", 50, 28, SW - 60), MK_WHITE);
    const float x = SX + 34, room = SW - 60;
    static const char *const ex[][2] = {{"Example: Warrior"}, {"Free levels"}, {"Levels from job points", "From job points"}, {"Can reach, not there yet", "Not there yet"}};
    vc(x, 246, ex[0][0], mk_fit(ex[0][0], 27, 16, room), HEAD_C, 0);
    snprintf(t, sizeof t, "Level %d, can reach %d", lv, hi);
    if (bp_text_width(t, mk_fit(t, 30, 26, room)) > room) snprintf(t, sizeof t, "Level %d (up to %d)", lv, hi);
    vc(x, 296, t, mk_fit(t, 30, 16, room), MK_WHITE, 0);
    jobpage_bar(x, 346, 18, 26, lv, hi, fr);
    bp_rule(x, 390, room);
    for (int i = 0; i < 3; i++) {
        const uint32_t c = i ? PAID_C : FREE_C;
        const float y = 428 + 46 * (float)i;
        bp_rect(x, y - 13, 26, 26, 0, c, c, i < 2 ? 1 : .22f);
        if (i == 2) edge(x, y - 13, 26, 26, 1.5f, c, 1);
        const char *const w = short_of(ex[i + 1][0], ex[i + 1][1], room - 40);
        vc(x + 40, y, w, mk_fit(w, 26, 15, room - 40), MK_WHITE, 0);
    }
    bp_rule(x, 558, room);
    float z = 26, step = 39;
    while (z > 15 && bp_para(x, 0, room, k_about, z, step, MK_WHITE, 0) > SY + SH - 24 - 580) { z -= 1; step = z * 1.45f; }
    bp_para(x, 596 + z * .36f, room, k_about, z, step, MK_WHITE, 1);
    help_draw(set_help(row));
}
static int set_touch(float x, float y, int in) {
    if (J.info) return set_press(PB_B);
    if (J.set == SET_STORY + 1 && drawn() && fabsf(y - k_set_y[SET_STORY]) < 26 && fabsf(x - 1036) < 120) return set_press(PB_A);
    if (!in) return 1;
    for (int i = 0; i < SET_N; i++) if (x < LX + LW && fabsf(y - k_set_y[i]) < 26) {
        J.set = i + 1; J.count++;
        if (!set_value(i)) set_press(PB_A); else if (x > 780) set_change(i, x < 1036 ? -1 : 1);
        return 0;
    }
    return 0;
}
/* ---- the touch look: the settings' own (settings_touch.inc), five rows a page, everything a button. What is drawn is noted, a tap looks there */
enum { T_X = 62, T_W = 1454, T_TOP = 206, T_ROWS = 5, T_TILE = 1528, T_TILE_W = 330, T_FOOT = 962, T_FOOT_H = 112 };
enum { B_LEAVE = 1, B_DONE, B_FREE, B_ALL, B_THIS, B_UNDO, B_QUIT, B_TAB, B_HERO = B_TAB + 8, B_CAT = B_HERO + 8, B_LESS = B_CAT + 16, B_MORE = B_LESS + JP_JOBS, B_MID = B_MORE + JP_JOBS, B_INFO = B_MID + JP_JOBS, B_ROW = B_INFO + JP_JOBS };
static struct { float x, y, w, h; int id; } g_btn[64];
static int g_nbtn;
static int over(int i, float x, float y) { return x >= g_btn[i].x && y >= g_btn[i].y && x < g_btn[i].x + g_btn[i].w && y < g_btn[i].y + g_btn[i].h; }
static int btn_at(float x, float y) { for (int i = 0; i < g_nbtn; i++) if (over(i, x, y)) return g_btn[i].id; return 0; }
static int place(int id, float x, float y, float w, float h) {  /* 2 = a finger is on it */
    const int i = g_nbtn < (int)(sizeof g_btn / sizeof *g_btn) ? g_nbtn++ : 0;
    g_btn[i].x = x; g_btn[i].y = y; g_btn[i].w = w; g_btn[i].h = h; g_btn[i].id = id;
    return g_down.on && !J.win && !J.info && over(i, (float)g_down.x, (float)g_down.y) ? 2 : 0;
}
/* the hand at the left of words w wide in the middle of a cell (settings_touch.inc's place and size) */
static void t_hand(float mid_x, float w, float y) { (J.win || J.info ? bp_hand_dim : bp_hand)(fmaxf(mid_x - w / 2 - 4 - 13 * .6f, T_X - 8 + 113 * .6f), y, .6f); }
static float words(float x, float y, float w, float h, const char *s, float z, uint32_t c) {  /* on two lines where one is too small to read; how wide they are */
    const char *best = NULL;
    float bw = 1e9f;
    if (bp_text_width(s, z * .9f) <= w) { z = mk_fit(s, z, z * .9f, w); bp_text_box(x, y, w, h, s, z, c); return bp_text_width(s, z); }
    char a[100];
    for (const char *sp = strchr(s, ' '); sp; sp = strchr(sp + 1, ' ')) {
        snprintf(a, sizeof a, "%.*s", (int)(sp - s), s);
        const float t = fmaxf(bp_text_width(a, z), bp_text_width(sp + 1, z));
        if (t < bw) { bw = t; best = sp; }
    }
    if (!best) { z = mk_fit(s, z, 16, w); bp_text_box(x, y, w, h, s, z, c); return bp_text_width(s, z); }
    snprintf(a, sizeof a, "%.*s", (int)(best - s), s);
    const float q = fminf(mk_fit(a, z, 16, w), mk_fit(best + 1, z, 16, w));
    bp_text_box(x, y + h / 2 - q - 5, w, q + 5, a, q, c); bp_text_box(x, y + h / 2, w, q + 5, best + 1, q, c);
    return fmaxf(bp_text_width(a, q), bp_text_width(best + 1, q));
}
static const int k_side[S_N] = {[S_TAKE] = B_ALL, [S_FREE] = B_FREE, [S_UNDO] = B_UNDO, [S_DONE] = B_DONE, [S_CANCEL] = B_LEAVE};
static int on_side(int id) { return !J.set && J.side >= 0 && k_side[J.side] == id; }
static void tile(int id, float y, float h, const char *s, int chosen, int off) {
    const float z = mk_fit(s, 31, 18, T_TILE_W - 40);
    const int held = place(id, T_TILE, y, T_TILE_W, h);
    mk_touch(TP_TILE, T_TILE, y, T_TILE_W, h, chosen ? 2 : held);
    bp_text_box(T_TILE, y, T_TILE_W, h, s, z, off ? DIM_C : MK_WHITE);
    if (on_side(id)) t_hand(T_TILE + T_TILE_W / 2.f, bp_text_width(s, z), y + h / 2);
}
static void pill(int id, float x, float w, const char *s, int back, int off) {
    const int held = place(id, x, T_FOOT, w, T_FOOT_H);
    mk_touch(TP_PILL, x, T_FOOT, w, T_FOOT_H, held | (back ? 4 : 0));
    bp_text_box(x + (back ? 107 : 0), T_FOOT, w - (back ? 152 : 0), T_FOOT_H, s, mk_fit(s, 33, 20, w - (back ? 170 : 60)), off ? DIM_C : MK_WHITE);
    if (on_side(id)) t_hand(x + w / 2, bp_text_width(s, 33), T_FOOT + T_FOOT_H / 2.f);
}
static void tabs(int n, int now, float room) {
    const float w = fminf(180, (room - 12 * (float)(n - 1)) / (float)n);
    char t[8];
    for (int i = 0; i < n && n > 1; i++) {
        const float x = 404 + (w + 12) * (float)i;
        const int held = place(B_TAB + i, x, T_FOOT, w, T_FOOT_H);
        mk_touch(TP_TILE, x, T_FOOT, w, T_FOOT_H, (i == now) | held);
        snprintf(t, sizeof t, "%d", i + 1);
        bp_text_box(x, T_FOOT, w, T_FOOT_H, t, 34, i == now ? MK_WHITE : DIM_C);
    }
}
static const float T_HIGH = (756 - 26 - 20 + 8) / 5.f - 8;  /* a row; 8 between them, 10 to the frame */
static float t_row(int i) { return T_TOP + 10 + (T_HIGH + 8) * (float)i; }
#define T_VX (T_X + 14 + 378.f)      /* the value's cell, inside */
#define T_VR (T_X + T_W - 22.f)
static void arrows(int i, int row) {
    const float y = t_row(i) + 17, h = T_HIGH - 34;
    for (int d = 0; d < 2; d++) {
        const float x = d ? T_VR - 96 : T_VX;
        mk_touch(TP_BUTTON, x, y, 96, h, place((d ? B_MORE : B_LESS) + row, x, y, 96, h));
        mk_arrow(x + 48, y + h / 2, 40, d ? 1 : -1, MK_WHITE);
    }
}
/* a bar is about 100 shapes. They come last on a page: at a page turn their number changes, and what came after them would count as new and be drawn again (dirty.h) */
static struct { float x, mid; int level, reach, free_levels, top; } g_bar[T_ROWS];
static int g_nbar;
static void bar_later(float x, float mid, int level, int reach, int free_levels) { if (g_nbar < T_ROWS) { g_bar[g_nbar].x = x; g_bar[g_nbar].mid = mid; g_bar[g_nbar].level = level; g_bar[g_nbar].reach = reach; g_bar[g_nbar].top = g_bar_top; g_bar[g_nbar++].free_levels = free_levels; } }
static void bars_draw(void) { for (int i = 0; i < g_nbar; i++) { g_bar_top = g_bar[i].top; jobpage_bar(g_bar[i].x, g_bar[i].mid, 36, 21, g_bar[i].level, g_bar[i].reach, g_bar[i].free_levels); } g_bar_top = JP_TOP; g_nbar = 0; }
static void touch_settings(void) {
    const int page = tset_of(J.set - 1) / T_ROWS;
    bp_text(94, 46, "Settings  \xc2\xb7  Game  \xc2\xb7  Job points", 34, MK_WHITE, 0);
    help_draw(set_help(J.set - 1));
    for (int i = 0; i < T_ROWS && page * T_ROWS + i < SET_N; i++) {
        const int row = k_tset[page * T_ROWS + i];
        const float y = t_row(i), mid = y + T_HIGH / 2, cw = T_VR - T_VX;
        const char *v = set_value(row);
        char name[40];
        mk_touch(TP_ROW, T_X + 14, y, T_W - 28, T_HIGH, 0);
        snprintf(name, sizeof name, "%s", row == SET_STORY ? "Story points" : row == SET_DROP ? "When a job drops" : set_name(row));  /* (short: the cell is narrow) */
        if (strstr(name, "...")) *strstr(name, "...") = 0;
        const float wide = words(T_X + 90, y, 220, T_HIGH, name, 33, MK_WHITE);  /* (the hand's room at the left is always kept) */
        if (row == J.set - 1) t_hand(T_X + 200, wide, mid);
        const int ih = place(B_INFO + row, T_X + 282, y, 96, T_HIGH);
        mk_touch(TP_INFO, T_X + 342, mid, 38, 38, ih);
        if (!v) {
            const int off = why_not(row == SET_EXTRA) != NULL;
            mk_touch(TP_BUTTON, T_VX, y + 17, cw, T_HIGH - 34, 1 | place(B_MID + row, T_VX, y + 17, cw, T_HIGH - 34));
            bp_text_box(T_VX, y, cw, T_HIGH, row == SET_NOW ? "Pick a hero" : "Add or take away", 32, off ? DIM_C : MK_WHITE);
        } else {
            const uint32_t col = still(row) ? DIM_C : MK_WHITE;
            if (!still(row)) arrows(i, row);
            const float x = T_VX + 108, w = cw - 216;
            if (row == SET_STORY && drawn()) {
                mk_touch(TP_BUTTON, x, y + 17, w, T_HIGH - 34, 1 | place(B_MID + row, x, y + 17, w, T_HIGH - 34));
                bp_text_box(x, y + 18, w, T_HIGH / 2 - 14, v, 32, MK_WHITE);
                bp_text_box(x, mid + 2, w, T_HIGH / 2 - 24, "Draw again", 27, HEAD_C);
            } else if (row == SET_FREE) {
                bp_text_box(x, y + 10, w, T_HIGH / 2, v, 33, col);
                const int fr = game_rules()->job_free;
                bar_later(x + w / 2 - 356, mid + 32, fr, fr, fr);
            } else bp_text_box(x, y, w, T_HIGH, v, mk_fit(v, 33, 20, w - 20), col);
        }
        place(B_ROW + row, T_X, y, T_W, T_HIGH);
    }
    int n = 0;
    while (n < 16 && settings_ui_cat(n)) n++;
    const float th = fminf(82, (float)(T_FOOT - 26 - T_TOP) / (float)(n ? n : 1));
    for (int i = 0; i < n; i++) tile(B_CAT + i, T_TOP + th * (float)i, th - 6, settings_ui_cat(i), i == settings_ui_cat_now(), 0);
    pill(B_QUIT, T_X, T_TILE_W, "Quit the game", 0, 0);
    tabs(2, page, 580);
    pill(B_LEAVE, 1920 - 12 - 427, 427, "Back", 1, 0);
}
static void touch_hero(void) {
    const jp_edit *e = ed();
    const int page = J.sel / T_ROWS;
    char t[600];
    snprintf(t, sizeof t, "Job points  \xc2\xb7  %s", hero(J.h));
    bp_text(94, 46, t, 34, MK_WHITE, 0);
    if (!J.n) snprintf(t, sizeof t, "%.30s has no jobs to change yet. The story gives you jobs later.", hero(J.h));
    else if (!J.touched && !J.why && !changed()) snprintf(t, sizeof t, "Tap the arrows to give or take back a point.");
    else {  /* one line, the points below it: what follows only where it fits */
        snprintf(t, sizeof t, "%s", help());
        char *const v = strchr(t, '\v'), *const n = strchr(t, '\n');
        if (v) *v = 0;
        if (n && (!v || n < v)) { *n = ' '; if (bp_text_width(t, 29) > g_help.w) *n = 0; }
    }
    snprintf(t + strlen(t), sizeof t - strlen(t), "\nPoints to spend: %d", e->now.points);
    if (!J.win) help_draw(t);
    for (int i = 0; i < T_ROWS && page * T_ROWS + i < J.n; i++) {
        const int at = page * T_ROWS + i, j = J.list[at], lv = e->now.level[j], hi = e->now.reach[j];
        const float y = t_row(i), mid = y + T_HIGH / 2, x = T_VX + 146;
        const uint32_t cl = lv != e->was.level[j] ? YELLOW : MK_WHITE, ch = hi != e->was.reach[j] ? YELLOW : MK_WHITE;
        mk_touch(TP_ROW, T_X + 14, y, T_W - 28, T_HIGH, 0);
        const int held = place(B_MID + at, T_X, y, 14 + 364, T_HIGH);
        if (held || (J.touched && at == J.sel)) mk_touch(TP_BUTTON, T_X + 20, y + 6, 348, T_HIGH - 12, 2);
        const float wide = words(T_X + 24, y, 340, T_HIGH, job_name(j), 33, MK_WHITE);
        if (at == J.sel && J.side < 0) t_hand(T_X + 194, wide, mid);
        arrows(i, at);
        /* "Level 12, can reach 15", the changed numbers yellow */
        const struct { char s[24]; uint32_t c; } part[4] = {{"Level ", MK_WHITE}, {"", cl}, {", can reach ", MK_WHITE}, {"", ch}};
        char s[4][24];
        for (int q = 0; q < 4; q++) snprintf(s[q], sizeof s[q], "%s", part[q].s);
        snprintf(s[1], sizeof s[1], "%d", lv); snprintf(s[3], sizeof s[3], "%d", hi);
        float px = x;
        for (int q = 0; q < 4; q++) { vc(px, mid - 23, s[q], 33, part[q].c, 0); px += bp_text_width(s[q], 33); }
        if (hi > lv && x + bp_text_width("Level 20, can reach 20", 33) + 30 + bp_text_width("17 not reached", 30) < T_VR - 116) { snprintf(t, sizeof t, "%d not reached", hi - lv); vc(T_VR - 116, mid - 23, t, 30, DIM_C, 2); }
        g_bar_top = e->top[j];
        bar_later(x, mid + 28, lv, hi, jp_free(&e->now));
        g_bar_top = JP_TOP;
        place(B_ROW + at, T_X, y, T_W, T_HIGH);
    }
    /* the right side: the heroes, then what takes points back */
    const float th = fminf(82, (float)(T_FOOT - 26 - T_TOP) / (float)(J.nhero + 4));
    float y = T_TOP;
    for (int i = 0; i < J.nhero; i++, y += th) tile(B_HERO + i, y, th - 6, hero(i), i == J.h, 0);
    words(T_TILE, y + 2, T_TILE_W, th - 10, ed()->costs ? "Take back job points" : "Lower jobs", 29, HEAD_C); y += th;
    tile(B_ALL, y, th - 6, "All jobs", 0, !side_on(S_TAKE)); y += th;
    tile(B_THIS, y, th - 6, J.touched && J.n ? job_name(J.list[J.sel]) : "One job", 0, !J.touched); y += th;
    tile(B_UNDO, y, th - 6, "Undo", 0, !jp_changed(e));
    pill(B_LEAVE, T_X, T_TILE_W, "Cancel", 0, 0);
    tabs((J.n + T_ROWS - 1) / T_ROWS, page, 580);
    const int held = place(B_FREE, 1004, T_FOOT + 16, 454, 80);
    mk_touch(TP_TILE, 1004, T_FOOT + 16, 454, 80, held);
    bp_text_box(1004, T_FOOT + 16, 454, 80, "Change free levels", mk_fit("Change free levels", 32, 18, 420), side_on(S_FREE) ? MK_WHITE : DIM_C);
    if (on_side(B_FREE)) t_hand(1231, bp_text_width("Change free levels", 32), T_FOOT + 56);
    pill(B_DONE, 1920 - 12 - 427, 427, "Done", 0, !changed());
}
static void touch_page(void) {
    g_nbtn = 0;
    if (J.extra) { mk_touch(TP_PAGE, 0, 0, 0, 0, 0); return; }
    mk_touch(TP_PAGE, T_X, T_TOP, T_W, 756 - 26, 0);  /* (the rows' window hides its part of it) */
    mk_touch(TP_WINDOW, 62, 68, 1796, 132, 0);
    mk_touch(TP_WINDOW, T_X, T_TOP, T_W, 756 - 26, 0);
    g_nbar = 0;
    if (J.set) touch_settings(); else touch_hero();
    bars_draw();
}
static int row_press(int row, int pb) {  /* a hero's row, or the settings' */
    if (J.set) { J.set = row + 1; J.count++; return pb < 0 ? 0 : jobpage_press(pb); }
    J.side = -1; J.sel = row; J.touched = 1; J.why = JP_OK; J.count++;
    return pb < 0 ? 0 : jobpage_press(pb);
}
static int side_press(int s) {
    J.side = s;
    const int r = jobpage_press(PB_A);
    if (!J.set && !J.win) J.side = J.n ? -1 : S_CANCEL;
    return r;
}
static int touch_tap(float x, float y) {
    const int id = btn_at((float)g_down.x, (float)g_down.y);
    if (J.info) return jobpage_press(PB_B);
    if (!id || id != btn_at(x, y)) return 0;
    if (id >= B_ROW) return row_press(id - B_ROW, -1);
    if (id >= B_INFO) { row_press(id - B_INFO, -1); return jobpage_press(PB_X); }
    if (id >= B_MID) return row_press(id - B_MID, J.set ? PB_A : -1);
    if (id >= B_MORE) return row_press(id - B_MORE, PB_RIGHT);
    if (id >= B_LESS) return row_press(id - B_LESS, PB_LEFT);
    if (id >= B_CAT) { if (id - B_CAT == settings_ui_cat_now()) return 1; settings_ui_cat_go(id - B_CAT); return 0; }
    if (id >= B_HERO) { while (J.h != id - B_HERO) jobpage_press(PB_R); J.touched = 0; J.side = -1; return 0; }
    if (id >= B_TAB) { if (J.set) J.set = k_tset[(id - B_TAB) * T_ROWS] + 1; else { J.sel = (id - B_TAB) * T_ROWS; J.touched = 0; J.why = JP_OK; } J.count++; return 0; }
    switch (id) {
    case B_LEAVE: return J.set ? 1 : side_press(S_CANCEL);
    case B_DONE: return side_press(S_DONE);
    case B_FREE: return side_press(S_FREE);
    case B_ALL: return side_press(S_TAKE);
    case B_UNDO: return side_press(S_UNDO);
    case B_THIS: return J.touched ? jobpage_press(PB_X) : 0;
    case B_QUIT: settings_ui_cat_go(-1); return 0;
    }
    return 0;
}
static void inside(void *user) {
    (void)user;
    if (g_touch) { touch_page(); return; }
    if (J.set) { settings_draw(); return; }
    if (!J.extra) page_draw();
    else if (J.win) { win_measure(); win_draw(); }  /* "Extra job points": the window is all there is, over the game */
}
/* the window over the page: menukit.h */
static void over_at(void *user, float at[4]) {
    (void)user;
    if (J.win) { win_measure(); at[0] = WX; at[1] = g_win.y; at[2] = WW; at[3] = g_win.h; }
    else { g_info = bp_info_fit(NULL, k_info); at[0] = 420; at[1] = g_info.y; at[2] = 1080; at[3] = g_info.h; }
}
static void over_draw(void *user) { (void)user; if (J.win) win_draw(); else info_draw(); }
void jobpage_draw(int w, int h, int touch, int style) {
    g_touch = touch;
    g_help.x = touch ? 110 : LX + 48; g_help.y = touch ? 68 : HY; g_help.w = touch ? 1700 : LW - 100; g_help.h = touch ? 132 : HH;
    if (touch) {
        const mk_page_t p = {.x = 0, .y = 0, .w = 1920, .h = 1080, .bare = 1, .full = 1, .draw = inside, .over = {J.win || J.info ? over_draw : NULL, over_at}};
        mk_page(&p, w, h);
        return;
    }
    int btn[8], n = 0;
    const char *label[8];
#define KEY(b, l) (btn[n] = (b), label[n++] = (l))
    if (!J.info) KEY(OVG_DPAD_UD, J.win == W_SKILLS ? "Scroll" : "Select");
    if (J.set) {
        if (J.info) KEY(OVG_B, "Close");
        else if (J.win) { KEY(OVG_A, "Choose"); KEY(OVG_B, "Go back"); }
        else { if (set_value(J.set - 1) && !still(J.set - 1)) KEY(OVG_DPAD_LR, "Change"); KEY(OVG_X, "More info"); KEY(OVG_A, J.set - 1 == SET_STORY && drawn() ? "Draw again" : "Choose"); KEY(OVG_B, "Back"); }
    } else if (J.win) {
        if (win_rows() == 4) KEY(OVG_DPAD_LR, "Change");
        KEY(OVG_A, "Choose"); KEY(OVG_B, J.extra ? "Back" : "Go back");
    } else if (J.side >= 0) {
        if (J.nhero > 1) { KEY(OVG_L, ""); KEY(OVG_R, "Hero"); }  /* (alone: nobody to go to) */
        if (J.n) KEY(OVG_DPAD_L, "Jobs");
        KEY(OVG_A, "Choose"); KEY(OVG_B, "Back");
    } else {
        KEY(OVG_DPAD_LR, "Give / take");
        if (J.nhero > 1) { KEY(OVG_L, ""); KEY(OVG_R, "Hero"); }
        KEY(OVG_X, ed()->costs ? "Take back job points" : "Lower this job"); KEY(OVG_A, "Done / more"); KEY(OVG_B, "Menu");
    }
    const mk_page_t p = {.x = LX, .y = LY, .w = SX + SW - LX, .h = HY + HH - LY, .bare = 1, .draw = inside, .over = {J.set ? (J.win || J.info ? over_draw : NULL) : J.win && !J.extra ? over_draw : NULL, over_at}, .nkey = touch ? 0 : n, .btn = btn, .label = label, .style = style};
    mk_page(&p, w, h);
}

/* ---- the mouse */
int jobpage_touch(int action, float wx, float wy) {
    float x, y;
    const int in = mk_point(wx, wy, &x, &y);
    if (action == 0) { g_down.on = 1; g_down.x = (int)x; g_down.y = (int)y; g_down.first = J.first; return 0; }
    if (action == 1 && g_down.on && J.win == W_SKILLS) {  /* the list goes with the finger */
        const int most = skill_rows(NULL, 0) - SHOWN;
        J.first = g_down.first + (int)lroundf(((float)g_down.y - y) / WROW);
        if (J.first > most) J.first = most;
        if (J.first < 0) J.first = 0;
    }
    if (action != 2) { if (action == 3) g_down.on = 0; return 0; }
    if (!g_down.on || abs((int)x - g_down.x) > 24 || abs((int)y - g_down.y) > 24) { g_down.on = 0; return 0; }
    g_down.on = 0;
    if (g_touch && !J.win) return touch_tap(x, y);
    if (J.set && !J.win) return set_touch(x, y, in);
    if (J.win) {
        if (!in || y < g_win.y || y > g_win.y + g_win.h || x < WX || x > WX + WW) return jobpage_press(PB_B);
        for (int i = 0; i < win_rows(); i++) if (fabsf(y - g_row_y[i]) < g_row_h / 2) {
            J.at = i; J.count++;
            if (win_rows() == 4 && i < 2) return x > 960 ? jobpage_press(x < 1170 ? PB_LEFT : PB_RIGHT) : 0;
            return jobpage_press(PB_A);
        }
        return 0;
    }
    if (!in) return jobpage_press(PB_B);
    if (x >= SX) {
        for (int i = 0; i < S_N; i++) if (fabsf(y - (float)k_side_y[i]) < 28) { J.side = i; J.count++; const int r = jobpage_press(PB_A); if (!r && !J.win) J.side = -1; return r; }
        return 0;
    }
    if (y < 164) return jobpage_press(x < LX + LW / 2.f ? PB_L : PB_R);
    const int r = (int)floorf((y - ROW_Y) / ROW_H);
    if (y < ROW_Y || r >= ROWS || J.top + r >= J.n) return 0;
    J.side = -1; J.sel = J.top + r; J.count++;
    return x >= 960 && x < 1140 ? jobpage_press(x < 1050 ? PB_LEFT : PB_RIGHT) : 0;
}
void jobpage_log(char *o, int n) {
    if (J.set) { const char *v = set_value(J.set - 1); snprintf(o, (size_t)n, "job points: row '%s' = '%s'%s", set_name(J.set - 1), v ? v : "", J.info ? ", more info" : ""); return; }
    snprintf(o, (size_t)n, "job points: %s, row %d of %d (%s), side %d, window %d row %d, %d points", hero(J.h), J.sel + 1, J.n, J.n ? job_name(J.list[J.sel]) : "-", J.side, J.win, J.at, ed()->now.points);
}
