/* The pages of Dimensional Rifts (Dimensional Job Fiesta, Dimensional Shuffle, both; docs/decomp/FIESTA-SPEC-B151.md 1.5 on the decomp branch), included by
 * settings_ui.c: the Game category's row opens them
 * over the game's picture, in the look of bluepage.h; while one is up it takes the menu's input. Every platform, both menu layouts. They only change
 * what the next start plays (datadir_run_*): the run being played stays as it is until the game closes and opens
 * again, which it does by itself where the system lets it (reopen.h). Nothing is created or chosen before the button on the last page is pressed. */
#include <time.h>
#include "fjoptions.h"
#include "reopen.h"
#include "runfile.h"
#include "winopts.h"  /* winopts_scripted */
#include "../runtime/saves.h"  /* saves_resume_pick */
#define FC(r, g, b) (0xff000000u | (uint32_t)(b) << 16 | (uint32_t)(g) << 8 | (uint32_t)(r))
#define FC_WHITE FC(255, 255, 255)
#define FC_SOFT FC(208, 217, 242)
#define FC_GOOD FC(150, 232, 170)
#define FC_BAD FC(255, 190, 120)
enum { FP_NONE, FP_NEW, FP_LIST, FP_ONE, FP_DELETE, FP_RUN, FP_READY, FP_OPT, FP_FIVE, FP_PICK, FP_HOME, FP_SURE, FP_TWICE, FP_INFO, FP_PIC, FP_ASK, FP_FIN, FP_RESUME, FP_TOPS, FP_TOPSEE };
enum { FB_START, FB_NEWCODE, FB_COPY, FB_PASTE, FB_TYPE, FB_LIST, FB_BACK, FB_CONTINUE, FB_DELETE, FB_NO, FB_YES, FB_LEAVE, FB_LATER, FB_OPT, FB_STD, FB_DONE, FB_TAB, FB_FIVE, FB_TAKE, FB_GO, FB_EXPORT, FB_IMPORT, FB_PAGE, FB_TOPSEE, FB_PIC, FB_FIN, FB_PIC_COPY, FB_PIC_FOLDER, FB_PIC_SHARE, FB_PIC_SAVE, FB_PLACE, FB_QUICK, FB_MODE0, FB_MODE2 = FB_MODE0 + 2,
       FB_O0, FB_RUN0 = FB_O0 + FO_COUNT, FB_JOB0 = FB_RUN0 + 64 };  /* FB_O0 + o: option o; FB_RUN0 + i: run i of the list; FB_JOB0 + j: job id j */
static uint32_t g_fp_five;  /* the choice on the Five jobs page and on Your jobs (bit = job id) */
static int g_fp_pg, g_fp_pgs, g_fp_played;  /* a run's page: which one of how many; the details' play time */
static int g_fp_back2;     /* the options page's row, for the way back from Your jobs */
static int g_fp, g_fp_focus, g_fp_keys, g_fp_nb, g_fp_btn[80], g_fp_n, g_fp_one, g_fp_top, g_fp_bad, g_fp_tab, g_fp_back;
static int fp_top_row(int b);
static int g_fp_mid_no;  /* the click was on one of a row's arrows */
static int g_fp_left;  /* the click was on a row's left arrow */
static float g_fp_px, g_fp_hit[80][4], g_fp_x = -1, g_fp_y = -1, g_fp_k = 1;  /* button rects in page units */
static fj_settings_t g_fp_set;  /* the setup on the New run page, as chosen (a greyed option keeps its choice); its code: */
static char g_fp_code[FJ_CODE_SIZE], g_fp_msg[160];
static datadir_run_t g_fp_run[64];
static int g_fp_fin[64], g_fp_nfin;  /* "Completed runs": the finished ones of them (numbers in g_fp_run), the last finished first */
enum { FM_FIESTA, FM_SHUFFLE, FM_BOTH };
static int g_fp_mode;      /* which of them the New run page sets up */
enum { FG_NEW, FG_CONTINUE, FG_LEAVE };
static int g_fp_go;        /* what the last page ("Ready to go", "Leave the rift?") does */
static const char k_fp_check[] = "Same check, same run: compare it with a friend.";
static const char *const k_fp_mode[3] = {"Dimensional Job Fiesta", "Dimensional Shuffle", "Job Fiesta and Shuffle"};
static int fp_mode_of(const fj_settings_t *s) { return !fj_shuffles(s) ? FM_FIESTA : s->nodraw == FJ_ANY_JOB ? FM_SHUFFLE : FM_BOTH; }
static const char *const k_fp_job[20] = {"", "Jobless", "Warrior", "Monk", "Thief", "White Mage", "Black Mage", "Summoner", "Red Mage", "Dragoon", "Ranger", "Bard", "Dark Knight",
                                         "Memorist", "Dancer", "Paladin", "Ninja", "Seer", "Magus", ""};
static folly_state_t g_fp_st;  /* read when a page opens and each time the Run page is drawn */
static const char *fp_job(int j) { return g_fp_st.jobname[j][0] ? g_fp_st.jobname[j] : k_fp_job[j]; }  /* the game's own name, in its language */

static void fp_say(const char *s, int bad) { snprintf(g_fp_msg, sizeof g_fp_msg, "%s", s); g_fp_bad = bad; }
/* typing a code: textbox.c's code keyboard over the page; the menu sends it the buttons and keys */
static char g_fp_typed[FJ_CODE_SIZE];  /* what was typed last: a refused code can be corrected */
static SDL_Window *fp_win(void) { int n = 0; SDL_Window **w = SDL_GetWindows(&n), *r = w && n > 0 ? w[0] : NULL; SDL_free(w); return r; }
static void fp_take(const char *t);
static void fp_typed(const char *t) {
    g_fp_type = 0;
    if (fp_win()) SDL_StopTextInput(fp_win());
    if (!t) return;
    snprintf(g_fp_typed, sizeof g_fp_typed, "%s", t);
    fp_take(t);
}
static void fp_type_open(void) {
    if (textbox_active()) { fp_say("Finish the name entry in the game first.", 1); return; }
    g_fp_type = 1;
    fp_say("", 0);
    textbox_open_code(g_fp_typed, fp_typed);
    if (fp_win()) SDL_StartTextInput(fp_win());
}
/* The clipboard. A scripted test run never touches the one of whoever uses this computer (on 12-24 such a run pressed "Copy code" and wrote over the owner's):
 * a text stays inside the program, a picture is not copied. TEST FFD_TEST_REAL_COPY=1: the real one after all; FFD_TEST_NO_COPY=1: also a run by hand */
static char g_fp_clip[128];
static int fp_clip_own(void) { return (winopts_scripted() && !test_getenv("FFD_TEST_REAL_COPY")) || test_getenv("FFD_TEST_NO_COPY"); }
static int fp_clip_put(const char *t) {  /* 1 = copied */
    if (!fp_clip_own()) return SDL_SetClipboardText(t);
    snprintf(g_fp_clip, sizeof g_fp_clip, "%s", t);
    rt_log("clipboard: a test run, the text stays inside the program\n");
    return 1;
}
static char *fp_clip_get(void) { return fp_clip_own() ? SDL_strdup(g_fp_clip) : SDL_GetClipboardText(); }  /* SDL_free */
static void fp_type_end(void) { if (g_fp_type) textbox_key(TEXTBOX_CANCEL); }
int settings_ui_type_key(int key, int mod, int repeat) {
    if (!g_open || !g_fp_type || (key >= (int)SDLK_F1 && key <= (int)SDLK_F12) || key == (int)SDLK_AC_BACK) return 0;
    if (key == SDLK_BACKSPACE) textbox_key(TEXTBOX_BACKSPACE);
    else if (repeat) {}
    else if (key == SDLK_RETURN || key == (int)SDLK_KP_ENTER) textbox_key(TEXTBOX_ENTER);
    else if (key == SDLK_ESCAPE) textbox_key(TEXTBOX_CANCEL);
    else if (key == (int)SDLK_UP) textbox_pad(PB_UP);
    else if (key == (int)SDLK_DOWN) textbox_pad(PB_DOWN);
    else if (key == (int)SDLK_LEFT) textbox_pad(PB_LEFT);
    else if (key == (int)SDLK_RIGHT) textbox_pad(PB_RIGHT);
    else if (key == SDLK_V && (mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI))) { char *t = fp_clip_get(); if (t) textbox_input(t); SDL_free(t); }
    return 1;
}
static void fp_finished(void) {
    g_fp_nfin = 0;
    for (int i = 0; i < g_fp_n; i++) {
        const datadir_run_t *r = &g_fp_run[i];
        if (r->state != DATADIR_RUN_OK || !r->count.day[0]) continue;
        int k = g_fp_nfin++;
        for (; k && strcmp(g_fp_run[g_fp_fin[k - 1]].count.day, r->count.day) < 0; k--) g_fp_fin[k] = g_fp_fin[k - 1];
        g_fp_fin[k] = i;
    }
}
static int g_fp_resume_scn;  /* the chapter of what Resume loads, as the title's lines take it (read when a run's page opens: files) */
static void fp_show(int page, int focus) {
    g_fp_more = 0; g_fp_pg = 0; g_fp_pgs = 1; g_fp = page; g_fp_focus = focus; g_fp_x = g_fp_y = -1; g_fp_nb = 0; g_fp_top = 0;
    fp_say("", 0);
    if (g_host.folly_state) g_host.folly_state(&g_fp_st);
    if (page == FP_RUN) g_fp_resume_scn = saves_resume_chapter();
    if (page == FP_NEW || page == FP_LIST || page == FP_HOME || page == FP_FIN) { g_fp_n = datadir_run_list(g_fp_run, 64); fp_finished(); }
    rt_log("settings: Dimensional Rifts page %d\n", page);
}
static const char *g_fp_no;  /* "Your run": why it cannot be continued here, NULL = it can */
static void fp_show_one(void) {  /* a run that cannot be continued: "Continue" is grey, the hand on "Back" */
    const datadir_run_t *r = &g_fp_run[g_fp_one];
    g_fp_no = r->state == DATADIR_RUN_OK ? datadir_run_trouble(&r->set, r->shuffle) : "";
    fp_show(FP_ONE, g_fp_no ? 2 : 0);
}
static void fp_recode(void) { fj_encode(&g_fp_set, g_fp_code); }
static void fp_newcode(void) {  /* a new seed; the options stay as they are */
    uint64_t v = ((uint64_t)SDL_rand_bits() << 32 | SDL_rand_bits()) ^ SDL_GetPerformanceCounter() * 0x9e3779b97f4a7c15ull ^ (uint64_t)time(NULL) << 20;
    g_fp_set.seed = (v ^ v >> 40) & 0xffffffffffull;
    if (!g_fp_set.seed) g_fp_set.seed = 1;
    fp_recode();
}
/* ---- the options pages: one row for each option this version can play (fjoptions.c) */
static int fp_page_shown(int t) { for (int o = 0; o < FO_COUNT; o++) if (fo_page(o) == t && fo_shown(o, datadir_run_plays)) return 1; return 0; }
enum { FT_JOBS, FT_POINTS, FT_WORLD, FT_FOES, FT_RULES, FT_SAVING, FT_COUNT };  /* g_fp_tab: what is shuffled has two pages, with the Preset on both */
static int fp_on_tab(int o, int t) {
    const int p = fo_page(o);
    if (!fo_shown(o, datadir_run_plays)) return 0;
    return t == FT_JOBS ? p == FOP_JOBS : t == FT_POINTS ? p == FOP_POINTS : t == FT_RULES ? p == FOP_RULES : t == FT_SAVING ? p == FOP_SAVING : p == FOP_RANDOM && (o == FO_PRESET || (o >= FO_ORDER) == (t == FT_FOES));
}
static int fp_tab_used(int t) {
    if (t == FT_JOBS ? g_fp_mode == FM_SHUFFLE : (t == FT_WORLD || t == FT_FOES) && g_fp_mode == FM_FIESTA) return 0;
    for (int o = 0; o < FO_COUNT; o++) if (o != FO_PRESET && fp_on_tab(o, t)) return 1;
    return 0;
}
static void fp_tab_step(int d) {
    for (int k = 1; k <= FT_COUNT; k++) {
        int t = (g_fp_tab + (d < 0 ? FT_COUNT - k : k)) % FT_COUNT;
        if (fp_tab_used(t)) { g_fp_tab = t; break; }
    }
    g_fp_focus = 0;
}
static void fp_changed(void) {  /* (a code that draws nothing has no seed) */
    fj_settings_t n = g_fp_set;
    fj_normal(&n);
    if (fj_needs_seed(&n) && !g_fp_set.seed) fp_newcode(); else fp_recode();
}
static int fp_change(int b, int d) {  /* left / right on a row; 1 = it was one */
    if (g_fp != FP_OPT || (b != FB_TAB && (b < FB_O0 || b >= FB_O0 + FO_COUNT))) return 0;
    if (b == FB_TAB) { fp_tab_step(d); return 1; }
    if (fo_picks(&g_fp_set, b - FB_O0)) { g_fp_five = g_fp_set.jobs << 2; g_fp_back2 = g_fp_focus; fp_show(FP_PICK, 0); return 1; }
    fo_step(&g_fp_set, b - FB_O0, d * (!g_fp_rep ? 1 : g_fp_rep <= 10 ? 2 : 5), datadir_run_plays);
    fp_changed();
    return 1;
}
static void fp_open(void) {
    memset(g_held, 0, sizeof g_held);
    if (datadir_run_info()) { fp_show(run_result_ask(1) ? FP_ASK : FP_RUN, 0); return; }
    fp_show(FP_HOME, 0);
    if (g_fp_n) g_fp_focus = fp_page_shown(FOP_RANDOM) ? 3 : 1;  /* there is a run: the hand on "Continue a run" */
}
static int g_fp_direct;  /* opened from the title screen: no menu behind the first page */
void settings_ui_rifts(void) { if (g_open) { fp_open(); g_fp_direct = 1; } }
static int g_fp_have, g_fp_left_n;  /* the title's Resume in a run with limited saving: what is there (SAVES_*), the Quick Save's loads (-1 = not counted) */
void settings_ui_resume(int have, int quick_left) { if (g_open) { g_fp_have = have; g_fp_left_n = quick_left; fp_show(FP_RESUME, 0); g_fp_direct = 1; } }
const char *settings_ui_run_mode(const fj_settings_t *s) { return k_fp_mode[fp_mode_of(s)]; }
static int fp_direct_end(void) { if (!g_fp_direct || g_fp) return 0; g_fp_direct = 0; settings_ui_close(); return 1; }
static void fp_standard(void) {  /* the mode's standard, not the player's settings: one code, the same rules for everyone. The seed stays */
    const uint64_t seed = g_fp_set.seed;
    fj_defaults(&g_fp_set);
    if (g_fp_mode == FM_SHUFFLE) g_fp_set.nodraw = FJ_ANY_JOB;
    if (g_fp_mode != FM_FIESTA) g_fp_set.preset = 2;  /* Balanced */
    g_fp_set.seed = seed;
    if (seed) fp_recode(); else fp_newcode();
}
static void fp_mode(int m) {
    if (!g_fp_code[0] || g_fp_mode != m) { g_fp_mode = m; g_fp_set.seed = 0; fp_standard(); }
    fp_show(FP_NEW, 0);
}
static void fp_take(const char *t) {  /* a code typed or pasted */
    fj_settings_t s;
    int r = fj_decode(t, &s);
    if (r == -1) { fp_say("This is not a valid code.", 1); return; }
    if (r || !datadir_run_plays(&s)) { fp_say("This code needs a newer version.", 1); return; }
    g_fp_set = s;
    g_fp_mode = fp_mode_of(&s);  /* a code tells what it is */
    fp_recode();
    fp_say("Code taken over.", 0);
}
/* the game must not close now: a move would be cut off, or go on beside the next game */
static const char *fp_busy(void) {
    return dd_state() == DM_RUNNING ? "The data folder is being moved. Please wait until it is done." : dd_state() == DM_DONE ? "The data folder was moved. Close the settings first." :
           pg_busy() ? "The pixel art is being added. Please wait until it is done." : NULL;
}
static void fp_ready(int go) {
    if (fp_busy()) { fp_say(fp_busy(), 1); return; }
    g_fp_go = go; fp_show(FP_READY, 1); }  /* the hand on "Not yet" / "Stay" */
/* ---- a run as a file (runfile.h). The bytes of a file that waits for a yes (a second run with the same code) stay here until the answer */
static unsigned char *g_fp_file;
static size_t g_fp_file_n;
static void fp_file_drop(void) { free(g_fp_file); g_fp_file = NULL; g_fp_file_n = 0; }
static void fp_export(void) {
    const datadir_run_t *r = g_fp == FP_RUN ? datadir_run_info() : &g_fp_run[g_fp_one];
    static const char *const mode[3] = {"Job-Fiesta", "Shuffle", "Job-Fiesta-and-Shuffle"};
    char msg[300] = "", name[80], date[16];
    size_t n;
    int saved = 0;
    if (!r || !g_host.run_file) return;
    unsigned char *b = malloc(RUNFILE_MAX);
    if (!b || datadir_run_pack(r->id, b, &n, &saved, msg, sizeof msg)) { free(b); fp_say(msg[0] ? msg : "This run could not be exported.", 1); return; }
    const time_t t = time(NULL);
    strftime(date, sizeof date, "%Y-%m-%d", localtime(&t));
    runfile_name(r, mode[fp_mode_of(&r->set)], date, name, sizeof name);
    memset(g_held, 0, sizeof g_held);
    const int e = g_host.run_file(1, name, b, &n, msg, sizeof msg);
    free(b);
    if (e) fp_say(e > 0 ? "Nothing was exported." : msg, e < 0);
    else fp_say(saved ? "The run is exported with its last save." : "The run is exported. It has no save yet.", 0);
}
static void fp_import(int twice) {
    char msg[300] = "";
    if (fp_busy()) { fp_say(fp_busy(), 1); return; }
    if (!twice) {
        if (!g_host.run_file) return;
        fp_file_drop();
        g_fp_file_n = RUNFILE_MAX;
        g_fp_file = malloc(RUNFILE_MAX);
        memset(g_held, 0, sizeof g_held);
        const int e = g_fp_file ? g_host.run_file(0, NULL, g_fp_file, &g_fp_file_n, msg, sizeof msg) : -1;
        if (e) { fp_file_drop(); fp_say(e > 0 ? "No file was chosen." : msg, e < 0); return; }
    }
    const int e = g_fp_file ? datadir_run_unpack(g_fp_file, g_fp_file_n, twice, msg, sizeof msg) : -1;
    if (e == 1) { fp_show(FP_TWICE, 0); return; }
    fp_file_drop();
    fp_show(FP_LIST, 0);  /* the new run is the first one there: the newest */
    if (e && !g_fp_n) g_fp_focus = 0;
    fp_say(msg, e != 0);
}
static void fp_pic_open(void);
static void fp_pic_do(int b);  /* settings_runpic.inc: the picture of a run */
static void fp_pic_close(void);
static void fp_pic_entry(float y);
static void fp_pic_draw(void);
static int g_fp_see, g_fp_see_pg, g_fp_see_pgs;  /* what "Top job levels" of a run was opened from: FP_RUN, FP_INFO, and its page */
static void fp_do(int b) {
    char id[24];
    switch (b) {
    case FB_NEWCODE: fp_newcode(); fp_say("", 0); break;
    case FB_OPT: g_fp_back = g_fp_focus; if (!fp_tab_used(g_fp_tab)) fp_tab_step(1); fp_show(FP_OPT, 0); break;
    case FB_STD:
        if (g_fp == FP_TOPS) { memset(g_fp_set.top, JP_TOP, sizeof g_fp_set.top); fp_changed(); break; }
        fp_standard(); fp_say("All options are back to the standard.", 0); break;
    case FB_DONE: fp_show(FP_NEW, g_fp_back); break;
    case FB_COPY: if (fp_clip_put(g_fp == FP_RUN ? datadir_run_info()->code : g_fp_code)) fp_say("Code copied.", 0); else fp_say("The code could not be copied.", 1); break;
    case FB_TYPE: fp_type_open(); break;
    case FB_PASTE: { char *t = fp_clip_get(); fp_take(t ? t : ""); SDL_free(t); break; }
    case FB_START:
        if (fj_validate(&g_fp_set)) { fp_say(fj_validate(&g_fp_set), 1); break; }
        { const char *no = datadir_run_trouble(&g_fp_set, 0); if (no) { fp_say(no, 1); break; } }
        fp_ready(FG_NEW);
        break;
    case FB_MODE0: case FB_MODE0 + 1: case FB_MODE2: fp_mode(b - FB_MODE0); break;
    case FB_GO: {  /* first what the next start plays; only when that is written the game closes */
        if (fp_busy()) { fp_say(fp_busy(), 1); break; }
        const int r = g_fp_go == FG_NEW ? datadir_run_create(g_fp_code, id, sizeof id) : datadir_run_set_active(g_fp_go == FG_LEAVE ? NULL : g_fp_run[g_fp_one].id);
        if (r) { const char *no = g_fp_go == FG_NEW && r == -3 ? datadir_run_trouble(&g_fp_set, 0) : r == -2 ? "This code needs a newer version." : NULL;
                 fp_say(no ? no : g_fp_go == FG_NEW ? "The run could not be written to the data folder." : "This could not be saved. Nothing has changed.", 1); break; }
        fp_say("", 0);
        if (reopen_possible()) reopen_request(); else g_host.quit();
        g_fp = FP_NONE;
        break;
    }
    case FB_FIVE: g_fp_five = 0; fp_show(FP_FIVE, 0); break;
    case FB_TAKE:
        if (g_fp == FP_TOPS) { fp_changed(); fp_show(FP_OPT, g_fp_back2); break; }
        if (g_fp == FP_PICK) {
            if (!g_fp_five) { fp_say("Pick at least one job.", 1); break; }
            g_fp_set.jobs = g_fp_five >> 2;
            if (g_fp_set.jobs == FJ_ALL_JOBS) g_fp_set.nodraw = FJ_ANY_JOB;  /* every job: the same as no draw */
            fp_recode();
            fp_show(FP_OPT, g_fp_back2);
            break;
        }
        if (fj_jobs_count(g_fp_five) != 5) { fp_say("Choose five jobs first.", 1); break; }
        fp_show(FP_SURE, 0);
        break;
    case FB_EXPORT: fp_export(); break;
    case FB_PIC: case FB_PIC_COPY: case FB_PIC_FOLDER: case FB_PIC_SHARE: case FB_PIC_SAVE: fp_pic_do(b); break;
    case FB_PLACE: case FB_QUICK: saves_resume_pick(b == FB_QUICK ? SAVES_QUICK : SAVES_PLACE); g_fp = FP_NONE; break;  /* the title's Resume page opens at the next tick */
    case FB_PAGE: g_fp_pg = (g_fp_pg + 1) % g_fp_pgs; break;
    case FB_IMPORT: fp_import(0); break;
    case FB_NO: if (g_fp == FP_TWICE) { fp_file_drop(); fp_show(FP_LIST, 0); g_fp_focus = g_fp_n; break; }  /* the hand on "Import a run" again */
        if (g_fp == FP_SURE) fp_show(FP_FIVE, fj_jobs_count(fj_lock_last()->there)); else fp_show_one(); break;  /* the hand on "Take these five" again */
    case FB_YES: {
        if (g_fp == FP_TWICE) { fp_import(1); break; }
        if (g_fp == FP_SURE) {
            if (datadir_run_choose_five(g_fp_five)) { fp_say("This could not be saved.", 1); break; }
            fj_lock_five_set(g_fp_five);
            fp_show(FP_RUN, 0);
            break;
        }
        char next[24];  /* it would play next, but could not start (the normal game plays): the player has just said yes, so that goes first */
        if (!datadir_run_info() && datadir_run_pending(next, sizeof next) && !strcmp(next, g_fp_run[g_fp_one].id)) datadir_run_set_active(NULL);
        if (datadir_run_delete(g_fp_run[g_fp_one].id) == 0) { fp_show(FP_LIST, 0); if (!g_fp_n) fp_show(FP_HOME, 0); fp_say("The run is deleted.", 0); } else fp_say("The run could not be deleted.", 1);
        break;
    }
    case FB_LIST: g_fp_back = g_fp_focus; fp_show(FP_LIST, 0); break;
    case FB_FIN: g_fp_back = g_fp_focus; fp_show(FP_FIN, 0); break;
    case FB_CONTINUE: fp_ready(FG_CONTINUE); break;
    case FB_DELETE: fp_show(FP_DELETE, 0); break;
    case FB_LEAVE: fp_ready(FG_LEAVE); break;
    case FB_TOPSEE: g_fp_see = g_fp; g_fp_back2 = g_fp_focus; g_fp_see_pg = g_fp_pg; g_fp_see_pgs = g_fp_pgs; fp_show(FP_TOPSEE, 0); break;
    case FB_BACK: if (g_fp == FP_PIC) fp_pic_close(); else if (g_fp == FP_TOPSEE) { fp_show(g_fp_see, g_fp_back2); g_fp_pg = g_fp_see_pg; g_fp_pgs = g_fp_see_pgs; } else if (g_fp == FP_INFO) fp_show(FP_LIST, g_fp_one); else if (g_fp == FP_ONE) fp_show(FP_LIST, 0); else if (g_fp == FP_LIST || g_fp == FP_FIN) fp_show(FP_HOME, g_fp_back); else if (g_fp == FP_NEW) fp_show(FP_HOME, g_fp_mode); else if (g_fp == FP_FIVE) fp_show(FP_RUN, 0); else if (g_fp == FP_PICK) fp_show(FP_OPT, g_fp_back2); else g_fp = FP_NONE; break;
    case FB_LATER: if (g_fp_go == FG_LEAVE) fp_show(FP_RUN, 0); else if (g_fp_go == FG_NEW) fp_show(FP_NEW, 0); else fp_show_one(); break;
    default:
        if (b >= FB_JOB0) {
            const uint32_t j = 1u << (b - FB_JOB0);
            if (g_fp == FP_FIVE && !(g_fp_five & j) && fj_jobs_count(g_fp_five) == 5) { fp_say("Five are chosen already: take one out first.", 1); break; }
            g_fp_five ^= j;
            fp_say("", 0);
            break;
        }
        if (g_fp == FP_FIN) { if (b >= FB_RUN0 && b - FB_RUN0 < g_fp_nfin) { g_fp_one = g_fp_fin[b - FB_RUN0]; fp_pic_open(); } break; }
        if (b >= FB_RUN0 && b - FB_RUN0 < g_fp_n) { g_fp_one = b - FB_RUN0; fp_show_one(); } break;
    }
}
static int fp_opt_row(int b) { return b >= FB_O0 && b < FB_O0 + FO_COUNT; }
static int fp_run_row(int b) { return b >= FB_RUN0 && b - FB_RUN0 < g_fp_n && g_fp_run[b - FB_RUN0].state == DATADIR_RUN_OK; }
static void fp_details(int i) {  /* everything about a run of the list, to read (owner 12-23). Nothing here starts or changes it */
    g_fp_played = datadir_run_played(g_fp_run[i].id);
    g_fp_one = i;
    fp_show(FP_INFO, 0);
}
static void fp_press(int pb) {
    if (g_fp_type) { textbox_pad(pb); return; }
    if (!g_fp_nb) return;  /* not drawn yet */
    if (pb != PB_A) g_fp_left = 0;
    if (g_fp_more) { if (pb == PB_X || pb == PB_A || pb == PB_B || pb == PB_START) g_fp_more = 0; return; }
    if (g_fp == FP_LIST && pb == PB_X) { if (fp_run_row(g_fp_btn[g_fp_focus])) fp_details(g_fp_btn[g_fp_focus] - FB_RUN0); return; }
    if (g_fp == FP_INFO && pb == PB_X) { fp_do(FB_BACK); return; }
    if ((g_fp == FP_INFO || g_fp == FP_RUN) && g_fp_pgs > 1 && (pb == PB_L || pb == PB_R)) { g_fp_pg = (g_fp_pg + (pb == PB_L ? g_fp_pgs - 1 : 1)) % g_fp_pgs; return; }
    if (g_fp == FP_OPT && pb == PB_X) { g_fp_more = fp_opt_row(g_fp_btn[g_fp_focus]); return; }
    if (g_fp == FP_OPT) {
        const int b = g_fp_btn[g_fp_focus], left = g_fp_left;
        g_fp_left = 0;
        if (pb == PB_L || pb == PB_R) { fp_tab_step(pb == PB_L ? -1 : 1); return; }
        if (pb == PB_UP || pb == PB_DOWN || pb == PB_LEFT || pb == PB_RIGHT || pb == PB_A) fp_say("", 0);
        if (pb == PB_A && !g_fp_mid_no && b == FB_O0 + FO_TOPS && g_fp_set.tops == FJ_TOPS_OWN && !fo_grey(&g_fp_set, FO_TOPS)) { g_fp_back2 = g_fp_focus; fp_show(FP_TOPS, 0); return; }
        if ((pb == PB_LEFT || pb == PB_RIGHT || pb == PB_A) && fp_change(b, pb == PB_LEFT || left ? -1 : 1)) return;
    }
    if (g_fp == FP_TOPS) {
        const int b = g_fp_btn[g_fp_focus], left = g_fp_left;
        g_fp_left = 0;
        if (fp_top_row(b)) {
            const int k = b - FB_JOB0 - JP_FIRST;
            if (pb == PB_LEFT || pb == PB_RIGHT || pb == PB_A) {
                const int v = g_fp_set.top[k], up = pb != PB_LEFT && !left;
                g_fp_set.top[k] = (uint8_t)(g_fp_rep > 10 ? (up ? (v < 20 ? v + 1 : 20) : (v ? v - 1 : 0)) : up ? (v + 1) % 21 : (v + 20) % 21);
                fp_changed();
                return;
            }
            if (pb == PB_L || pb == PB_R) { g_fp_focus = k < 9 ? (k == 8 ? 16 : k + 9) : k - 9; return; }
        }
        if (pb == PB_B || pb == PB_START) { fp_do(FB_TAKE); return; }
    }
    if (pb == PB_UP || pb == PB_LEFT) g_fp_focus = (g_fp_focus + g_fp_nb - 1) % g_fp_nb;
    else if (pb == PB_DOWN || pb == PB_RIGHT) g_fp_focus = (g_fp_focus + 1) % g_fp_nb;
    else if (pb == PB_A) fp_do(g_fp_btn[g_fp_focus]);
    else if (pb == PB_B || pb == PB_START) fp_do(g_fp == FP_DELETE || g_fp == FP_SURE || g_fp == FP_TWICE ? FB_NO : g_fp == FP_READY ? FB_LATER : g_fp == FP_OPT ? FB_DONE : FB_BACK);
}
#define FP_INFO_X 1494  /* the "i" of a row, for the mouse and the finger: on its right */
static int fp_at(float x, float y) {
    if (g_fp_x < 0) return -1;
    x = x / g_fp_k - g_fp_x; y = y / g_fp_k - g_fp_y;
    g_fp_px = x;
    for (int i = 0; i < g_fp_nb; i++) if (x >= g_fp_hit[i][0] && x < g_fp_hit[i][2] && y >= g_fp_hit[i][1] && y < g_fp_hit[i][3]) return i;
    return -1;
}
static int fp_arrow(float x, float y, int *row) {  /* on an option's arrow, which repeats while held: -1 / 1, and its button */
    if (g_fp == FP_TOPS && (*row = fp_at(x, y)) >= 0 && fp_top_row(g_fp_btn[*row])) { const float u = g_fp_px - g_fp_hit[*row][0]; return u >= 295 && u < 375 ? -1 : u >= 427 ? 1 : 0; }
    if (g_fp != FP_OPT || g_fp_more || g_fp_type || (*row = fp_at(x, y)) < 0 || !fp_opt_row(g_fp_btn[*row])) return 0;
    const int o = g_fp_btn[*row] - FB_O0;
    if (fo_grey(&g_fp_set, o) || fo_picks(&g_fp_set, o)) return 0;
    return g_fp_px >= 1040 && g_fp_px < 1130 ? -1 : g_fp_px >= 1410 && g_fp_px < FP_INFO_X ? 1 : 0;
}
static void fp_click(int b) {  /* the pointer on button b: an option's left arrow goes back, the rest of the row forward */
    g_fp_focus = b;
    if (g_fp == FP_OPT && g_fp_px >= FP_INFO_X && fp_opt_row(g_fp_btn[b])) { g_fp_more = 1; return; }
    if (g_fp == FP_LIST && g_fp_px >= FP_INFO_X && fp_run_row(g_fp_btn[b])) { fp_details(g_fp_btn[b] - FB_RUN0); return; }
    g_fp_left = g_fp == FP_OPT && g_fp_px >= 1040 && g_fp_px < 1130;
    g_fp_mid_no = g_fp == FP_OPT && (g_fp_left || (g_fp_px >= 1410 && g_fp_px < FP_INFO_X));
    if (fp_top_row(g_fp_btn[b])) g_fp_left = g_fp_px - g_fp_hit[b][0] < 375;
    fp_press(PB_A);
    g_fp_left = g_fp_mid_no = 0;
}
static int g_fp_grey;  /* fp_buttons: the first one is grey, the hand never stands on it */
static void fp_button(int b, float x, float base, const char *t, float z) {  /* one button, its text's left end at x */
    if (g_fp_nb >= 80) return;
    int i = g_fp_nb++, on = i == g_fp_focus;
    g_fp_btn[i] = b;
    bp_text(x, base, t, z, on ? FC_WHITE : FC_SOFT, 0);
    if (on) bp_hand(x - 14, base - z * .35f, z / 43);
    float *r = g_fp_hit[i];
    r[0] = x - 70; r[1] = base - z * 1.15f; r[2] = x + bp_text_width(t, z) + 40; r[3] = base + z * .5f;
}
static void fp_buttons(const int *b, const char *const *t, int n, float y) {  /* next to each other, centred, with room for the hand before each */
    float w = 0, z = 40, gap = 130;
    for (;; z -= 1) {
        w = 0;
        for (int i = 0; i < n; i++) w += bp_text_width(t[i], z);
        if (n > 1) gap = fminf(130, (1030 - w) / (float)(n - 1));
        if (gap >= 24 + 2.05f * z || z <= 32) break;  /* (the hand, and a little on both sides) */
    }
    if (n == 4 && gap < 20 + 2.05f * z) {  /* a pixel font in a small window does not get smaller: two and two */
        const float left = fmaxf(bp_text_width(t[0], z), bp_text_width(t[2], z)), x = 960 - (left + 130 + fmaxf(bp_text_width(t[1], z), bp_text_width(t[3], z))) / 2 + 25;
        for (int i = 0; i < 4; i++) {
            const float bx = x + (i & 1 ? left + 130 : 0), by = y + (i < 2 ? -30 : 24);
            if (g_fp_grey && !i) bp_text(bx, by, t[i], z, FC(152, 160, 200), 0); else fp_button(b[i], bx, by, t[i], z);
        }
        return;
    }
    float x = fmaxf(960 - (w + gap * (float)(n - 1)) / 2 + 25, 378 + 2.7f * z);  /* (the hand stays off the frame, with the pixel font too) */
    for (int i = 0; i < n; i++) { if (g_fp_grey && !i) bp_text(x, y, t[i], z, FC(152, 160, 200), 0); else fp_button(b[i], x, y, t[i], z); x += bp_text_width(t[i], z) + gap; }
}
static float fp_fit(const char *t, float z, float w);
static float fp_window_beside(const char *title, float h, float side) {  /* side: what the words left and right of the title need (0 = none there) */
    float y = 532 - h / 2;
    bp_window(360, y, 1200, h);
    bp_text(960, y + 90, title, side > 0 ? fp_fit(title, 50, 1040 - 2 * side) : 50, FC_WHITE, 1);
    bp_rule(440, y + 122, 1040);
    return y;
}
static float fp_window(const char *title, float h) { return fp_window_beside(title, h, 0); }
static float fp_fit(const char *t, float z, float w) { while (z > 18 && bp_text_width(t, z) > w) z--; return z; }  /* a code has 12 to 28 characters */
static void fp_codebox(float y, const char *code, const fj_settings_t *s) {
    char c[FJ_CHECK_SIZE] = "", t[40], l[FJ_CODE_SIZE] = "";
    fj_check(s, c);
    snprintf(t, sizeof t, "Check %s", c);
    const float room = c[0] ? fminf(730, 960 - 30 - bp_text_width(t, 34)) : 730, z = fp_fit(code, 42, room);  /* (a clear gap before the check) */
    const size_t L = strlen(code), half = 4 + 5 * ((L / 5 + 1) / 2);
    const int one = (z >= 26 && bp_text_width(code, z) <= room + 10) || half >= L;
    float zl = 30, x = 480, x1 = 1440;
    int wide = 0;
    if (!one) {  /* a long code: two lines, before it gets too small to read (a pixel font can't get smaller at all) */
        snprintf(l, sizeof l, "%.*s", (int)half, code);
        zl = fminf(fp_fit(l, 30, room), fp_fit(code + half, 30, room));
        wide = bp_text_width(l, zl) > room + 10 || bp_text_width(code + half, zl) > room + 10;
    }
    if (wide) {  /* still too wide beside the check: a wider box, the first line over all of it, the check without its word at the end of the second */
        x = 440; x1 = 1480;
        size_t n = 4;
        for (size_t m = 9; m < L; m += 5) { snprintf(l, sizeof l, "%.*s", (int)m, code); if (bp_text_width(l, zl) > x1 - x) break; n = m; }
        snprintf(l, sizeof l, "%.*s", (int)n, code);
        bp_dark_box(416, y, 1088, 92, 14);
        bp_text(x, y + 40, l, zl, FC_WHITE, 0);
        bp_text(x, y + 78, code + n, zl, FC_WHITE, 0);
        if (c[0]) bp_text(x1, y + 78, c, zl, FC_GOOD, 2);
        return;
    }
    bp_dark_box(440, y, 1040, 92, 14);
    if (one) bp_text_vc(x, y, 92, code, z, FC_WHITE, 0);
    else {
        bp_text(x, y + 40, l, zl, FC_WHITE, 0);
        bp_text(x, y + 76, code + half, zl, FC_WHITE, 0);
    }
    if (!c[0]) return;  /* a setup that cannot be drawn */
    bp_text_vc(x1, y, 92, t, 34, FC_GOOD, 2);
}
/* a text made at run time, on as many lines as it needs (a pixel font cannot shrink); returns the y of the next line */
static float fp_wrap(float y, const char *t, float z, float step, uint32_t c) {
    char l[260];
    snprintf(l, sizeof l, "%s", t);
    for (char *p = l; *p; y += step) {
        char *cut = NULL;
        for (char *q = p;; q++) {
            if (*q && *q != ' ') continue;
            const char was = *q;
            *q = 0;
            const int fits = bp_text_width(p, z) <= 1060;
            *q = was;
            if (fits || !cut) cut = q;
            if (!fits || !was) break;
        }
        char *next = *cut ? cut + 1 : cut;
        *cut = 0;
        bp_text(960, y, p, z, c, 1);
        p = next;
    }
    return y;
}
static void fp_message(float y) {
    if (!g_fp_msg[0]) return;
    const uint32_t c = g_fp_bad ? FC_BAD : FC_GOOD;
    if (fp_fit(g_fp_msg, 30, 1080) < 25) fp_wrap(y - 18, g_fp_msg, 28, 34, c);  /* a long one: two lines, not small print */
    else bp_text(960, y, g_fp_msg, fp_fit(g_fp_msg, 30, 1080), c, 1);
}

static void fp_what(const fj_settings_t *s, char *o, size_t n) {  /* what is shuffled, then the job options that are not standard */
    char jobs[240], sh[240];
    fo_shuffle_text(s, sh, sizeof sh);
    fo_text(s, jobs, sizeof jobs);
    snprintf(o, n, "%s%s%s", sh, sh[0] && jobs[0] ? ", " : "", jobs);
}
/* what the run's options change, in two columns: a name, its value (owner 12-23). The preset first and what it does, the jobs, the rules */
typedef struct { const char *name, *value; } fp_spec_t;
static int fp_specs(const fj_settings_t *s, fp_spec_t *o) {
    static char text[FO_COUNT][32];
    fj_settings_t d;
    int n = 0;
    fj_defaults(&d);
    static const int page[] = {FOP_RANDOM, FOP_JOBS, FOP_POINTS, FOP_RULES, FOP_SAVING};
    for (int part = 0; part < 5; part++)
        for (int k = 0; k < FO_COUNT; k++) {
            const int p = fo_page(k);
            if (p != page[part] || (k == FO_DRAW && s->nodraw == FJ_ANY_JOB && fp_mode_of(s) == FM_SHUFFLE)) continue;
            snprintf(text[k], sizeof text[k], "%s", fo_value(s, k));
            if (!strcmp(text[k], fo_value(&d, k))) continue;
            if (k == FO_GAMEOVER) snprintf(text[k], sizeof text[k], "Last map");  /* (half a page wide: the long ones ran into each other in a pixel font) */
            o[n++] = (fp_spec_t){k == FO_CHAPSAVE ? "Save at chapter end" : fo_name(k), text[k]};
        }
    return n;
}
static void fp_info_dot(int i, float base) {  /* the "i" at the right end of row i, for the mouse and the finger */
    const int on = i == g_fp_focus;
    if (g_fp_keys != 2) return;
    g_fp_hit[i][2] = 1552;
    if (on) bp_rect(1506, base - 26, 32, 32, 16, FC(150, 232, 170), FC(150, 232, 170), 1); else bp_dot(1506, base - 26, 32);
    bp_text_box(1506, base - 26, 32, 32, "i", 28, on ? FC(8, 12, 52) : FC_WHITE);
}
/* from b down to end; with too little room there: all of it on the pages after this one, whose room starts at top. Sets g_fp_pgs */
static void fp_spec_list(const fj_settings_t *s, float b, float top, float end, float hint) {
    fp_spec_t o[FO_COUNT];
    const int n = fp_specs(s, o);
    static const char rest[] = "Everything else is standard.";
    if (!n) { g_fp_pgs = 1; if (!g_fp_pg) bp_text(960, b + 10, "All options are standard.", 30, FC_SOFT, 1); return; }
    const int rows = (n + 1) / 2;
    float row = 44;
    int per = rows;
    while (row > 32 && b + row * (float)rows + 8 > end) row -= 1;
    if (!g_fp_pg && b + row * (float)rows + 8 <= end) g_fp_pgs = 1;
    else {
        for (row = 44; row > 32 && top + row * (float)rows + 8 > end; ) row -= 1;
        if (top + row * (float)rows + 8 > end) per = (int)((end - 8 - top) / row);
        g_fp_pgs = 1 + (rows + per - 1) / per;
        if (!g_fp_pg) { if (!g_fp_msg[0]) bp_text(960, hint - 8, "Options and rules: next page", 28, FC_SOFT, 1); return; }  /* (an answer stands there) */
        b = top;
    }
    const int first = g_fp_pgs == 1 ? 0 : (g_fp_pg - 1) * per * 2, last = first + per * 2 < n ? first + per * 2 : n, h = (last - first + 1) / 2;
    const float z = row >= 40 ? 30 : row > 34 ? 28 : 26;
    for (int i = first; i < last; i++) {
        const int c = (i - first) / h;
        const float x = c ? 975 : 425, y = b + row * (float)((i - first) % h), vw = bp_text_width(o[i].value, z);
        bp_text(x, y, o[i].name, fp_fit(o[i].name, z, 520 - vw - 20), FC_SOFT, 0);
        bp_text(x + 520, y, o[i].value, z, FC_WHITE, 2);
    }
    bp_text(960, b + row * (float)h + 6, rest, 24, FC_SOFT, 1);
}
/* the run being played (live), or one of the list to read: what the game has not shown yet stays "? ? ?" in both */
static void fp_draw_run(const datadir_run_t *r, int live) {
    static const char *const when[FJ_MAX] = {"Prologue", "Chapter 1", "Chapter 2", "Chapter 3", "Chapter 4", "Final part"};
    fj_draw_t d;
    if (!r || fj_draw(&r->set, &d) != 0) { g_fp = FP_NONE; return; }
    const int in = live && g_host.folly_state && g_host.folly_state(&g_fp_st) && g_fp_st.in_game;
    const int tall = d.n > 4;
    fj_settings_t what_top;
    fj_shuffle(&r->set, &what_top);
    const int tops = what_top.tops != FJ_TOPS_STANDARD;  /* "Top job levels..." stands under the list of options, on whatever page that is */
    const float line = tall ? 44 : 50, foot = tall ? 60 : 0;
    float y = fp_window_beside(k_fp_mode[fp_mode_of(&r->set)], 900 + foot, 24 + fmaxf(live ? 60 + bp_text_width("Results", 28) : 0, bp_text_width("Page 1 of 2", 28)));
    fp_codebox(y + 138, r->code, &r->set);
    if (live) bp_text(960, y + 258, k_fp_check, 24, FC_SOFT, 1);
    else {
        char t[120];
        int o = snprintf(t, sizeof t, "Started %s", r->created[0] ? r->created : "?");
        if (g_fp_played >= 3600) snprintf(t + o, sizeof t - (size_t)o, ", %dh %02dm played", g_fp_played / 3600, g_fp_played / 60 % 60);
        else snprintf(t + o, sizeof t - (size_t)o, g_fp_played >= 0 ? ", %dm played" : ", no save yet", g_fp_played / 60);
        bp_text(960, y + 261, t, 28, FC_SOFT, 1);  /* (a pixel font is taller: clear of the box above and the headings below) */
    }
    const float end = y + 768 + foot;
    if (g_fp_pg >= g_fp_pgs) g_fp_pg = 0;
    const int none = !fj_has_draw(&r->set), own = r->set.nodraw == FJ_OWN_CHOICE;
    const int choose = in && fj_lock_must_choose();
    float bn = y + 330, b = 0;
    if (g_fp_pg) goto list;
    if (own) {
        char t[260] = "Jobs of this run: ";
        for (int j = 0; j < 17; j++) if (r->set.jobs >> j & 1) snprintf(t + strlen(t), sizeof t - strlen(t), "%s%s", fp_job(j + 2), r->set.jobs >> j == 1 ? "." : ", ");
        bn = fp_wrap(bn, t, 32, 44, FC_WHITE);
    } else if (none) {
        char t[80]; snprintf(t, sizeof t, "Everyone stays %s for the whole game.", fp_job(1));
        fj_settings_t what;
        fj_shuffle(&r->set, &what);  /* (a preset can shuffle the order of the jobs) */
        bp_text(960, bn, !r->set.nodraw ? t : what.order ? "The story gives you the jobs in a new order." : "You get the jobs as in the normal game.", 36, FC_WHITE, 1); bn += 44;
    } else for (int s = 0; s < 2; s++) {
        float x = 440 + 540 * (float)s;
        bp_text(x, y + (live ? 306 : 314), s ? "Warriors of Darkness" : "Warriors of Light", 36, FC_WHITE, 0);
        int got = r->set.reveal == FJ_REVEAL_START ? d.n : in ? fj_revealed(g_fp_st.learned, s) : 0;
        for (int k = 0; k < d.n; k++) {
            b = y + (tall ? 356 : 364) + line * (float)k;
            bp_text(x, b, when[k], tall ? 30 : 32, FC_SOFT, 0);
            const int out = k < got && r->set.forbidden && d.job[s][k] == d.forbidden[s] && (fj_lock_final() || r->set.reveal == FJ_REVEAL_START);
            char t[64]; snprintf(t, sizeof t, "%s%s", k < got ? fp_job(d.job[s][k]) : "? ? ?", !out ? "" : fj_lock_final() ? " (forbidden)" : " (not at the end)");
            bp_text(x + 210, b, t, fp_fit(t, tall ? 30 : 32, 310), out && fj_lock_final() ? FC_BAD : k < got ? FC_WHITE : FC_SOFT, 0);
        }
    }
    b = none ? bn + 36 : tall ? y + 362 + line * (float)d.n + 14 : y + 584;
    if (!in && !none && r->set.reveal != FJ_REVEAL_START) { bp_text(960, b, live ? "Load a save to see your jobs." : "Continue the run to see its jobs.", 30, FC_SOFT, 1); b += 44; }
    else if (in && r->set.nodraw != FJ_ANY_JOB) {
        int off = 0;
        const fj_final_t *l = fj_lock_last();
        const int joined = fj_lock_joined(), open = joined || r->set.reveal == FJ_REVEAL_START;
        const uint32_t five = joined ? fj_lock_five() : 0;
        if (choose) b = fp_wrap(b, "Light and Dark fight together now. Choose five jobs.", 28, 38, FC_BAD) + 4;
        if (l->n) {
            char t[200] = "Further jobs in the final part: ";
            for (int i = 0; i < l->n; i++) snprintf(t + strlen(t), sizeof t - strlen(t), "%s%s", i ? ", " : "", open ? fp_job(l->extra[i]) : "? ? ?");
            b = fp_wrap(b, t, 28, 38, joined ? FC_GOOD : FC_SOFT) + 4;
        }
        if (five) {
            char t[200] = "The five jobs now: ";
            for (int j = 2; j <= 18; j++) if (five >> j & 1) snprintf(t + strlen(t), sizeof t - strlen(t), "%s%s", fp_job(j), five >> j == 1 ? "." : ", ");
            b = fp_wrap(b, t, 28, 38, FC_GOOD) + 4;
        }
        for (int i = 0; i < 2; i++) if (g_fp_st.rule[i][0]) b = fp_wrap(b, g_fp_st.rule[i], 28, 38, FC_BAD) + 4;
        for (int m = 0; m < 8 && !g_fp_st.rule[0][0]; m++) {  /* a save copied in keeps its jobs; two lines at most */
            const folly_state_t *st = &g_fp_st;
            if (!st->used[m] || st->job[m] < 2 || st->job[m] > 18) continue;
            int s = st->side[m] & 2 ? 1 : 0, ok = 0;
            for (int k = 0; k < d.n; k++) ok |= d.job[s][k] == st->job[m];
            ok |= fj_rule_jobs(&r->set, &d, s, m, st->learned, fj_lock_state()) >> st->job[m] & 1;
            if (ok || ++off > 2) continue;
            char t[160];
            snprintf(t, sizeof t, "%s's job is not one of this run: %s", st->hero[m], fp_job(st->job[m]));
            bp_text(960, b, t, 30, FC_BAD, 1); b += 44;
        }
        if (off > 2) { char t[80]; snprintf(t, sizeof t, "and %d more", off - 2); bp_text(960, b - 10, t, 26, FC_BAD, 1); b += 30; }
        char t[120]; snprintf(t, sizeof t, joined && !none && !r->set.split && !r->set.shared && r->set.rule < FJ_RULE_FIXED ? "Light and Dark share their jobs now." : "A hero stays %s until you change the job.", fp_job(1));
        if (!none || own) { bp_text(960, b, t, 30, FC_SOFT, 1); b += 44; }
    }
    { char t[120]; if (sl_left_text(&r->set, &r->used, !live ? -1 : in ? g_fp_st.chapter : g_fp_resume_scn, t, sizeof t)) { bp_text(960, b, t, fp_fit(t, 30, 1080), FC_GOOD, 1); b += 44; } }
list:
    fp_spec_list(&r->set, g_fp_pg ? 0 : b, y + 316, end - (tops ? 76 : 0), end);
    fp_message(y + 770 + foot);
    static const int back[1] = {FB_BACK};
    static const char *const backt[1] = {"Back"};
    const int id[4] = {choose ? FB_FIVE : FB_COPY, FB_EXPORT, FB_LEAVE, FB_BACK};  /* (four fit: while the five jobs wait, they take the place of the copy) */
    const char *const tx[4] = {choose ? "Five jobs..." : "Copy code", "Export this run", "Leave the rift", "Keep playing"};  /* owner 12-23: "Back" beside "Leave the rift" asked what the difference is */
    if (live) fp_buttons(id, tx, 4, y + 840 + foot); else fp_buttons(back, backt, 1, y + 840 + foot);
    if (tops && (g_fp_pg || g_fp_pgs == 1)) fp_button(FB_TOPSEE, 960 - bp_text_width("Top job levels...", 34) / 2, y + 724 + foot, "Top job levels...", 34);
    if (live) fp_pic_entry(y);
    if (g_fp_pgs > 1) { char t[40]; snprintf(t, sizeof t, "Page %d of %d", g_fp_pg + 1, g_fp_pgs); fp_button(FB_PAGE, 1480 - bp_text_width(t, 28), y + 90, t, 28); }
}
static void fp_joblist(uint32_t all, const uint32_t side[2], float b, float row) {  /* jobs to tick (g_fp_five), and who can take them */
    const float z = row > 40 ? 30 : 27;
    for (int j = 2; j <= 18; j++) {
        if (!(all >> j & 1)) continue;
        const int i = g_fp_nb++, on = i == g_fp_focus, got = g_fp_five >> j & 1;
        const uint32_t c = on || got ? FC_WHITE : FC_SOFT, box = got ? FC(150, 232, 170) : FC(8, 12, 52);
        g_fp_btn[i] = FB_JOB0 + j;
        if (on) bp_row_mark(440, b - z * .35f - row * .48f, 1040, row * .96f, 8);
        bp_rect(474, b - z * .35f - 13, 26, 26, 6, box, box, 1);
        bp_text(526, b, fp_job(j), z, c, 0);
        bp_text(1450, b, side[0] >> j & 1 ? side[1] >> j & 1 ? "Light and Dark" : "Light" : "Dark", z, c, 2);
        if (on) bp_hand(456, b - 10, .74f);
        float *q = g_fp_hit[i];
        q[0] = 400; q[1] = b - z * .35f - row / 2; q[2] = 1490; q[3] = q[1] + row;
        b += row;
    }
}
static void fp_draw_five(void) {  /* which five of the run's jobs: once, for the rest of the run */
    const datadir_run_t *r = datadir_run_info();
    if (!r || !fj_lock_must_choose()) { g_fp = FP_RUN; g_fp_focus = 0; return; }
    const uint32_t all = fj_lock_last()->there, *side = fj_lock_last()->pool;
    float y = fp_window("Five jobs in the final part", 956);
    bp_text(960, y + 168, "Choose five jobs. They stay for the rest of the run.", 28, FC_SOFT, 1);
    fp_joblist(all, side, y + 216, 48);
    const int n = fj_jobs_count(g_fp_five);
    char t[120];
    if (g_fp_msg[0]) fp_message(y + 832);
    else if (n == 5 && (fj_jobs_count(g_fp_five & side[0]) < 2 || fj_jobs_count(g_fp_five & side[1]) < 2)) {
        const int s = fj_jobs_count(g_fp_five & side[0]) < 2 ? 0 : 1, k = fj_jobs_count(g_fp_five & side[s]);
        snprintf(t, sizeof t, k ? "The %s heroes can use only one of these." : "The %s heroes can use none of these.", s ? "Dark" : "Light");
        bp_text(960, y + 832, t, 28, FC_BAD, 1);
    } else { snprintf(t, sizeof t, "%d of 5 chosen", n); bp_text(960, y + 832, t, 28, FC_SOFT, 1); }
    static const int id[2] = {FB_TAKE, FB_BACK};
    static const char *const tx[2] = {"Take these five", "Later"};
    fp_buttons(id, tx, 2, y + 908);
}
static void fp_draw_sure(void) {  /* the five cannot be changed again: asked once */
    float y = fp_window("Take these five?", 520);
    char t[260] = "";
    for (int j = 2; j <= 18; j++) if (g_fp_five >> j & 1) snprintf(t + strlen(t), sizeof t - strlen(t), "%s%s", t[0] ? ", " : "", fp_job(j));
    fp_wrap(y + 200, t, 34, 44, FC_WHITE);
    bp_text(960, y + 310, "These five stay for the rest of the run.", 30, FC_SOFT, 1);
    fp_message(y + 370);
    static const int id[2] = {FB_NO, FB_YES};
    static const char *const tx[2] = {"No", "Yes"};
    fp_buttons(id, tx, 2, y + 450);
}
/* the page with a top level for each job: 17 rows in two columns, Left / Right changes it (held: in fives after a while) */
static int fp_top_row(int b) { return g_fp == FP_TOPS && b >= FB_JOB0 + JP_FIRST && b <= FB_JOB0 + JP_LAST; }
static void fp_draw_tops(void) {
    const float y = fp_window("Top job levels", 940), step = 62, x0[2] = {456, 990};
    bp_text(960, y + 164, "How high can each job go? From 0 to 20.", fp_fit("How high can each job go? From 0 to 20.", 28, 1060), FC_SOFT, 1);
    for (int k = 0; k < 17; k++) {
        const int i = g_fp_nb++, on = i == g_fp_focus, col = k >= 9;
        const float x = x0[col], base = y + 226 + step * (float)(col ? k - 9 : k);
        const uint32_t c = on ? FC_WHITE : FC_SOFT;
        char t[8];
        g_fp_btn[i] = FB_JOB0 + JP_FIRST + k;
        if (on) bp_row_mark(x, base - 32, 490, 44, 8);
        bp_text(x + 40, base, fp_job(JP_FIRST + k), fp_fit(fp_job(JP_FIRST + k), 33, 250), c, 0);
        snprintf(t, sizeof t, "%d", g_fp_set.top[k]);
        bp_text(x + 400, base, t, 33, g_fp_set.top[k] == JP_TOP ? c : FC_GOOD, 1);
        if (!(bp_arrow_art(x + 334, base - 11, 24, 'l', c) && bp_arrow_art(x + 466, base - 11, 24, 'r', c))) { bp_text(x + 334, base, "<", 33, c, 1); bp_text(x + 466, base, ">", 33, c, 1); }
        if (on) bp_hand(x + 26, base - 10, .74f);
        float *r = g_fp_hit[i];
        r[0] = x; r[1] = base - 42; r[2] = x + 500; r[3] = base + 20;
    }
    fj_settings_t s = g_fp_set;
    fj_normal(&s);
    const char *t = fj_low(&s) ? "Careful: no job can go very high, so this run will be really hard." : "Jobs that the run doesn't have don't matter.";
    bp_text(960, y + 826, t, fp_fit(t, 28, 1080), fj_low(&s) ? FC_BAD : FC_SOFT, 1);
    static const int id[2] = {FB_TAKE, FB_STD};
    static const char *const tx[2] = {"Done", "All to 20"};
    fp_buttons(id, tx, 2, y + 896);
}
/* the top levels a run has, only to read: also what its game has not shown yet (a player has to know which job is worth the points) */
static void fp_draw_topsee(const datadir_run_t *r) {
    const float y = fp_window("Top job levels", 940), step = 62, x0[2] = {486, 1010};
    fj_draw_t d;
    uint8_t top[JP_JOBS];
    if (!r || fj_draw(&r->set, &d) != 0) { g_fp = FP_NONE; return; }
    fj_tops(&r->set, &d, top);
    bp_text(960, y + 164, "How high each job can go in this run.", fp_fit("How high each job can go in this run.", 28, 1060), FC_SOFT, 1);
    for (int k = 0; k < 17; k++) {
        const float x = x0[k >= 9], base = y + 226 + step * (float)(k >= 9 ? k - 9 : k);
        char t[8];
        bp_text(x, base, fp_job(JP_FIRST + k), fp_fit(fp_job(JP_FIRST + k), 33, 280), FC_WHITE, 0);
        snprintf(t, sizeof t, "%d", top[JP_FIRST + k]);
        bp_text(x + 400, base, t, 33, FC_WHITE, 2);
    }
    static const int id[1] = {FB_BACK};
    static const char *const tx[1] = {"Back"};
    fp_buttons(id, tx, 1, y + 896);
}
static void fp_draw_pick(void) {  /* own choice: which jobs the run has */
    uint32_t side[2] = {0x1fcu, 0x1fcu};
    for (int j = 9; j <= 18; j++) { if (j & 1 || g_fp_set.cross) side[0] |= 1u << j; if (!(j & 1) || g_fp_set.cross) side[1] |= 1u << j; }
    float y = fp_window("Your jobs", 956);
    bp_text(960, y + 164, "Pick the jobs of the run. Each comes when the story gives it.", 28, FC_SOFT, 1);
    fp_joblist(0x7fffc, side, y + 206, 37);
    if (g_fp_msg[0]) fp_message(y + 846);
    else if (g_fp_five && !(g_fp_five & side[0] && g_fp_five & side[1])) {
        char t[120]; snprintf(t, sizeof t, "The %s heroes can use none of these: they stay %s.", g_fp_five & side[0] ? "Dark" : "Light", fp_job(1));
        bp_text(960, y + 846, t, 28, FC_BAD, 1);
    } else { char t[40]; snprintf(t, sizeof t, "%d picked", fj_jobs_count(g_fp_five)); bp_text(960, y + 846, t, 28, FC_SOFT, 1); }
    static const int id[2] = {FB_TAKE, FB_BACK};
    static const char *const tx[2] = {"Take these jobs", "Back"};
    fp_buttons(id, tx, 2, y + 914);
}
static void fp_row(int b, float base, const char *name, const char *value, int grey) {
    const int i = g_fp_nb++, on = i == g_fp_focus;
    const uint32_t c = grey ? FC(152, 160, 200) : on ? FC_WHITE : FC_SOFT;
    g_fp_btn[i] = b;
    if (on) bp_row_mark(440, base - 30, 1040, 40, 8);
    bp_text(470, base, name, 33, c, 0);
    bp_text(1270, base, value, 33, c, 1);
    if (!grey && !(bp_arrow_art(1090, base - 11, 24, 'l', c) && bp_arrow_art(1450, base - 11, 24, 'r', c))) { bp_text(1090, base, "<", 33, c, 1); bp_text(1450, base, ">", 33, c, 1); }
    if (on) bp_hand(456, base - 10, .74f);
    float *r = g_fp_hit[i];
    r[0] = 400; r[1] = base - 29; r[2] = 1490; r[3] = base + 9;
    if (i && g_fp_hit[i - 1][1] < r[1] && g_fp_hit[i - 1][3] > r[1]) g_fp_hit[i - 1][3] = r[1] = (g_fp_hit[i - 1][3] + r[1]) / 2;  /* many rows on a page: two neighbours meet in the middle, they never overlap */
    if (g_fp == FP_OPT && fp_opt_row(b)) fp_info_dot(i, base);
}
static int fp_long(void) { int n = 0; for (const char *c = g_fp_code[0] ? g_fp_code + 3 : ""; *c; c++) n += *c != '-'; return n > FJ_CODE_OLD; }  /* an older version calls such a code "not a valid code" */
static int fp_high(uint32_t step) { return step > 8; }  /* an EXP, Gil or AP rate above 4x */
static const char *fp_needs(const fj_settings_t *s) {  /* the oldest version that plays this run, where friends could have an older one; NULL = nothing to say */
    return fj_droprate(s) || s->stealrate || fp_high(s->exp) || fp_high(s->gil) || fp_high(s->ap) ? "0.9.8" : fp_long() ? "0.9.7.5" : NULL;
}
static void fp_draw_opt(void) {
    static const char *const title[FT_COUNT] = {"Jobs", "Job points", "World", "Jobs and monsters", "Rules", "Saving"};
    float y = fp_window("Run options", 972), b = y + 288;
    int n = 0, at = 0;
    for (int t = 0; t < FT_COUNT; t++) if (fp_tab_used(t)) { n++; if (t <= g_fp_tab) at++; }
    fj_settings_t s = g_fp_set;
    fj_normal(&s);
    fp_codebox(y + 138, g_fp_code, &s);
    int rows = 0;
    for (int o = 0; o < FO_COUNT; o++) rows += fp_on_tab(o, g_fp_tab);
    const float row = rows > 11 ? 480.f / (float)(rows - 1) : 46;
    const char *help = "Left / Right: the other options.";
    if (n > 1) { char t[40]; snprintf(t, sizeof t, "Page %d of %d", at, n); fp_row(FB_TAB, b, t, g_fp_tab == FT_FOES && bp_text_width(title[FT_FOES], 33) > 320 ? "Jobs & monsters" : title[g_fp_tab], 0); b += 50; }
    for (int o = 0; o < FO_COUNT; o++) {
        if (!fp_on_tab(o, g_fp_tab)) continue;
        fp_row(FB_O0 + o, b, fo_name(o), fo_value(&g_fp_set, o), fo_grey(&g_fp_set, o) != NULL);
        b += row;
    }
    const int f = g_fp_focus < g_fp_nb ? g_fp_btn[g_fp_focus] : g_fp_focus == g_fp_nb ? FB_STD : FB_DONE;
    char need[60];
    const char *small = NULL;  /* the second line: why the row cannot be changed, or a warning */
    if (fp_opt_row(f)) {
        const int o = f - FB_O0;
        const char *grey = fo_grey(&g_fp_set, o);
        help = fo_help(&g_fp_set, o);
        if (grey) small = fo_page(o) == FOP_RANDOM && s.preset ? "Choose Custom to change these." : grey;
        else if ((small = fo_note(&g_fp_set, o))) {}
        else if (fp_needs(&s) && ((o == FO_TOPS && fp_long()) || (o == FO_DROPRATE && fj_droprate(&s)) || (o == FO_STEALRATE && s.stealrate) || (o == FO_EXP && fp_high(s.exp)) || (o == FO_GIL && fp_high(s.gil)) || (o == FO_AP && fp_high(s.ap)))) { snprintf(need, sizeof need, "Friends need version %s or newer.", fp_needs(&s)); small = need; }
        else if (fo_page(o) == FOP_RANDOM && o != FO_SHOPS && o != FO_SPELLS && !strcmp(fo_value(&g_fp_set, o), "Wild")) small = "Some runs can be very hard.";
    }
    if (f == FB_STD) help = "All options back to the standard. The random part of the code stays.";
    else if (f == FB_DONE) help = "Back to the new run. The options are in its code.";
    if (fj_validate(&s)) bp_text(960, y + 884, fj_validate(&s), 28, FC_BAD, 1);
    else if (g_fp_msg[0]) fp_message(y + 884);
    else {
        bp_text(960, y + (small ? 850 : 884), help, fp_fit(help, 30, 1080), FC_SOFT, 1);
        if (small) bp_text(960, y + 892, small, fp_fit(small, 28, 1080), FC_WHITE, 1);  /* (42 apart: a pixel font's letters are tall) */
    }
    static const int id[2] = {FB_STD, FB_DONE};
    static const char *const tx[2] = {"Back to standard", "Done"};
    fp_buttons(id, tx, 2, y + 940);
    if (g_fp_more && fp_opt_row(f)) {
        const char *t = test_getenv("FFD_TEST_MORE");  /* TEST: this text, "|" ends a line: how the longest one fits */
        char l[900];
        snprintf(l, sizeof l, "%s", t ? t : fo_more(f - FB_O0));
        for (char *c = t ? strchr(l, '|') : NULL; c; c = strchr(c, '|')) *c = '\n';
        bp_info(fo_name(f - FB_O0), fo_grey(&g_fp_set, f - FB_O0) ? small : NULL, l);
    }
}
static void fp_draw_home(void) {  /* the first page: what each way is, in two short lines (the owner's words, 12-23) */
    static const char *const top = "A run is a new game with its own saves. Your normal saves are safe.";
    static const char *const what[3][2] = {{"You make the rules for jobs! Pick them yourself or leave it to luck.", "Choose how many you get and how your heroes share them."},
                                           {"The same story, but the world is mixed up: chests, shops,", "monsters and more. You choose how wild it gets."},
                                           {"Your own job rules, in a mixed-up world.", "Change as much or as little as you like."}};
    const int modes = fp_page_shown(FOP_RANDOM) ? 3 : 1, fin = g_fp_nfin > 0;
    const float step = fin ? 138 : 150, last = fin ? 104 : 116;  /* (with "Completed runs" there is one more) */
    char t[80], tf[80];
    snprintf(t, sizeof t, !g_fp_n ? "You have no run yet. You can import one." : g_fp_n == 1 ? "Go on with a run you started. You have one run." : "Go on with a run you started. You have %d runs.", g_fp_n);
    if (fin && g_fp_n > 1) snprintf(t, sizeof t, "Go on with a run. You have %d runs, %d of them finished.", g_fp_n, g_fp_nfin);
    else if (fin) snprintf(t, sizeof t, "Go on with a run. You have one run, and it is finished.");
    snprintf(tf, sizeof tf, g_fp_nfin == 1 ? "See the results of the run you finished." : "See the results of the %d runs you finished.", g_fp_nfin);
    float z = fminf(fp_fit(t, 28, 980), fp_fit(tf, 28, 980));  /* one size for all */
    for (int m = 0; m < modes; m++) for (int l = 0; l < 2; l++) { const float f = fp_fit(what[m][l], 28, 980); if (f < z) z = f; }
    const float h = 330 + step * (float)modes + last * (float)(1 + fin);
    float y = fp_window("Dimensional Rifts", h), b = y + 250;
    bp_text(960, y + 172, top, fp_fit(top, 30, 1080), FC_WHITE, 1);
    for (int m = 0; m <= modes + fin; m++) {
        const int run = m >= modes;
        fp_button(m > modes ? FB_FIN : run ? FB_LIST : FB_MODE0 + m, 520, b, m > modes ? "Completed runs" : run ? "Continue a run" : k_fp_mode[m], 40);
        float *r = g_fp_hit[g_fp_nb - 1];  /* the lines below belong to the button, for the mouse and the finger */
        r[2] = 1500; r[3] = b + (run ? 56 : 90);
        for (int l = 0; l < (run ? 1 : 2); l++) bp_text(520, b + 42 + 34 * (float)l, m > modes ? tf : run ? t : what[m][l], z, FC_SOFT, 0);
        b += run ? last : step;
    }
    fp_message(y + h - 80);
    fp_button(FB_BACK, 920, y + h - 36, "Back", 40);
}
static void fp_draw_ready(void) {
    const int leave = g_fp_go == FG_LEAVE, can = reopen_possible(), in = g_host.folly_state && g_host.folly_state(&g_fp_st) && g_fp_st.in_game;
    float y = fp_window(leave ? "Leave the rift?" : "Ready to go", 520);
    const char *a = can ? leave ? "The game closes and opens again in your normal game." : "The game closes for a moment and opens again in your run."
                        : leave ? "Please close the game and open it again. It starts in your normal game." : "Please close the game and open it again. It starts in your run.";
    fp_wrap(y + 210, a, fp_fit(a, 34, 1080), 42, FC_WHITE);
    bp_text(960, y + 296, leave ? "Your run is kept. You can continue it any time." : "Your normal saves are not touched.", 30, FC_SOFT, 1);
    if (g_fp_msg[0]) fp_message(y + 370);
    else if (in) { static const char w[] = "Save first: progress since your last save will be lost."; bp_text(960, y + 356, w, fp_fit(w, 30, 1080), FC_BAD, 1);
        const datadir_run_t *r = datadir_run_info();
        char t[120];
        if (leave && r && sl_left_text(&r->set, &r->used, g_fp_st.chapter, t, sizeof t)) bp_text(960, y + 394, t, fp_fit(t, 30, 1080), FC_SOFT, 1);
    }
    static const int id[2] = {FB_GO, FB_LATER};
    const char *const tx[2] = {!can ? "Close the game" : leave ? "Leave the rift" : "Open the rift", leave ? "Stay" : "Not yet"};
    fp_buttons(id, tx, 2, y + 450);
}
#include "settings_runpic.inc"
static void fp_draw_resume(void) {
    const int place = g_fp_have & SAVES_PLACE;
    const float h = place ? 500 : 430, y = fp_window("Resume", h);
    float b = y + 206;
    char t[60];
    if (g_fp_left_n < 0) snprintf(t, sizeof t, "Quick Save");
    else snprintf(t, sizeof t, "Quick Save (%d %s left)", g_fp_left_n, g_fp_left_n == 1 ? "load" : "loads");
    const float x = 960 - bp_text_width(t, 42) / 2;
    if (place) { fp_button(FB_PLACE, x, b, "Where you were", 42); b += 74; }
    fp_button(FB_QUICK, x, b, t, 42); b += 74;
    fp_button(FB_BACK, x, b, "Back", 42);
    if (g_fp_left_n >= 0) bp_text(960, y + h - 46, "Loading the Quick Save uses up one load.", 28, FC_SOFT, 1);
}
static void fp_draw_in(void) {
    if (g_fp == FP_RESUME) { fp_draw_resume(); return; }
    if (g_fp == FP_HOME) { fp_draw_home(); return; }
    if (g_fp == FP_RUN) { fp_draw_run(datadir_run_info(), 1); return; }
    if (g_fp == FP_INFO) { fp_draw_run(&g_fp_run[g_fp_one], 0); return; }
    if (g_fp == FP_FIVE) { fp_draw_five(); return; }
    if (g_fp == FP_PIC) { fp_pic_draw(); return; }
    if (g_fp == FP_ASK) { fp_pic_ask(); return; }
    if (g_fp == FP_PICK) { fp_draw_pick(); return; }
    if (g_fp == FP_TOPS) { fp_draw_tops(); return; }
    if (g_fp == FP_TOPSEE) { fp_draw_topsee(g_fp_see == FP_RUN ? datadir_run_info() : &g_fp_run[g_fp_one]); return; }
    if (g_fp == FP_SURE) { fp_draw_sure(); return; }
    if (g_fp == FP_NEW) {
        float y = fp_window(k_fp_mode[g_fp_mode], 956), b = y + 496;
        static const char *const num[FJ_MAX + 1] = {"", "one random job", "two random jobs", "three random jobs", "four random jobs", "five random jobs", "six random jobs"};
        fj_settings_t s = g_fp_set;
        fj_normal(&s);
        const char *why = fj_validate(&s);
        char t[1100], jobs[480], rules[400], saves[200];
        if (g_fp_mode == FM_SHUFFLE && s.nodraw == FJ_ANY_JOB) snprintf(t, sizeof t, "Play through the game in a shuffled world.");
        else if (s.nodraw == FJ_OWN_CHOICE) { const int n = fj_jobs_count(s.jobs); snprintf(t, sizeof t, "Play through the game with the %s you picked.", n == 1 ? "one job" : "jobs"); }
        else if (s.nodraw) snprintf(t, sizeof t, "Play through the game with your own rules. The story gives you the jobs.");
        else if (!s.njobs) snprintf(t, sizeof t, "Play through the game with everyone %s.", fp_job(1));
        else snprintf(t, sizeof t, "Play through the game with %s%s.", num[s.njobs], s.shared ? ", the same for both sides" : " for each side");
        bp_text(960, y + 172, t, fp_fit(t, 34, 1080), FC_WHITE, 1);
        const char *const when = s.nodraw == FJ_OWN_CHOICE ? "Each job comes when the story gives it. A run has its own saves." : !fj_has_draw(&s) ? "Your normal saves are not touched." : s.njobs == 1 ? "It comes in the Prologue. A run has its own saves."
                                          : "One job in the Prologue, then one per chapter. A run has its own saves.";
        const float wz = fp_fit(when, 28, 1080);
        bp_text(960, y + 212, when, wz, FC_SOFT, 1);
        if (g_fp_mode != FM_SHUFFLE) bp_text(960, y + 250, "Inspired by the Four Job Fiesta, but not part of that event.", fminf(24, wz), FC_SOFT, 1);  /* (never bigger than the line above it: a pixel font has few sizes) */
        fp_codebox(y + 270, g_fp_code, &s);
        fp_what(&s, jobs, sizeof jobs);
        game_rules_text(&s, rules, sizeof rules);
        const int std = !strcmp(rules, "standard.");
        fo_save_text(&s, saves, sizeof saves);
        if (jobs[0] || !std || saves[0]) {
            snprintf(t, sizeof t, "Options: %s%s%s%s%s", jobs, jobs[0] && !std ? ", " : "", std ? "" : rules, saves[0] && (jobs[0] || !std) ? ", " : "", saves);
            float z = fp_fit(t, 26, 1060);
            if (bp_text_width(t, z) > 1060) { snprintf(t, sizeof t, "Options: many are changed, see Run options."); z = 26; }
            bp_text(960, y + 400, t, z, FC_SOFT, 1);
        }
        int same = -1;
        for (int i = 0; i < g_fp_n && same < 0; i++) if (g_fp_run[i].state == DATADIR_RUN_OK && !strcmp(g_fp_run[i].code, g_fp_code)) same = i;
        if (g_fp_msg[0] && g_fp_bad) fp_message(y + 444);
        else if (why) bp_text(960, y + 444, why, 28, FC_BAD, 1);
        else if (same >= 0) { snprintf(t, sizeof t, "You already have a run with this code (%s): see Continue a run.", g_fp_run[same].created); bp_text(960, y + 444, t, fp_fit(t, 28, 1080), FC_BAD, 1); }
        else if (g_fp_msg[0]) fp_message(y + 444);
        else if (fp_needs(&s) || fo_no_healer(&s)) {
            const char *v = fp_needs(&s);
            if (!v) snprintf(t, sizeof t, "One side gets no White Mage and no Red Mage in this draw.");
            else if (fo_no_healer(&s)) snprintf(t, sizeof t, "No White or Red Mage on one side. Friends need %s or newer.", v);  /* (short: a pixel font has few sizes, and in a small window the smallest is still wide) */
            else snprintf(t, sizeof t, "Friends need version %s or newer for this %scode.", v, fp_long() ? "long " : "");
            bp_text(960, y + 444, t, fp_fit(t, 28, v ? 1080 : 1120), FC_SOFT, 1);
        }
        fp_button(FB_START, 800, b, "Start this run", 38); b += 58;
        fp_button(FB_OPT, 800, b, "Run options...", 38); b += 58;
        fp_button(FB_NEWCODE, 800, b, "New code", 38); b += 58;
        fp_button(FB_COPY, 800, b, "Copy code", 38); b += 58;
        fp_button(FB_TYPE, 800, b, "Type a code", 38); b += 58;
        fp_button(FB_PASTE, 800, b, "Paste a code", 38); b += 58;
        fp_button(FB_BACK, 800, b, "Back", 38);
        bp_text(960, y + 912, k_fp_check, 24, FC_SOFT, 1);
        return;
    }
    if (g_fp == FP_OPT) { fp_draw_opt(); return; }
    if (g_fp == FP_FIN) {
        const int show = 7;
        const float h = 326 + 62 * (float)(g_fp_nfin < 3 ? 3 : g_fp_nfin > show ? show : g_fp_nfin);
        float y = fp_window("Completed runs", h);
        if (g_fp_focus >= g_fp_top + show && g_fp_focus < g_fp_nfin) g_fp_top = g_fp_focus - show + 1;
        if (g_fp_focus < g_fp_top) g_fp_top = g_fp_focus;
        for (int i = 0; i < g_fp_nfin; i++) {
            char t[40];
            const datadir_run_t *r = &g_fp_run[g_fp_fin[i]];
            const float b = i < g_fp_top || i >= g_fp_top + show ? -4000 : y + 196 + 62 * (float)(i - g_fp_top);  /* (as in the list below) */
            const char *m = k_fp_mode[fp_mode_of(&r->set)];
            rc_day(r->count.day, t, sizeof t);
            fp_button(FB_RUN0 + i, 520, b, t, 34);
            bp_text(800, b, m, fp_fit(m, 32, 470), FC_SOFT, 0);
            rc_time(r->count.play, t, sizeof t);
            bp_text(1480, b, t, fp_fit(t, 32, 190), FC_SOFT, 2);
            g_fp_hit[g_fp_nb - 1][2] = 1500;  /* the whole row, for the mouse and the finger */
        }
        if (g_fp_nfin > show) { char t[40]; snprintf(t, sizeof t, "%d-%d of %d", g_fp_top + 1, g_fp_top + show, g_fp_nfin); bp_text(1480, y + 90, t, 28, FC_SOFT, 2); }
        fp_button(FB_BACK, 920, y + h - 54, "Back", 40);
        return;
    }
    if (g_fp == FP_LIST) {
        const int show = 7;
        float y = fp_window("Continue a run", 760);
        if (g_fp_focus >= g_fp_top + show && g_fp_focus < g_fp_n) g_fp_top = g_fp_focus - show + 1;
        if (g_fp_focus < g_fp_top) g_fp_top = g_fp_focus;
        static const char *const mode[3] = {"Job Fiesta", "Shuffle", "Job Fiesta and Shuffle"};
        float mx = 840, mz = 0;  /* mz: one size for the names and the codes of all rows (a pixel font has few sizes and gets much smaller at once), 0 = each its own */
        if (font_custom_on) {
            mx = fmaxf(840, 520 + bp_text_width("2026-12-24 12:00", 34) + 24);
            mz = fp_fit(mode[2], 32, 1480 - bp_text_width("FFD-6BCN-6RV4 ...", 32) - 24 - mx);
        }
        for (int i = 0; i < g_fp_n; i++) {
            char t[120];
            const datadir_run_t *r = &g_fp_run[i];
            float b = i < g_fp_top || i >= g_fp_top + show ? -4000 : y + 196 + 62 * (float)(i - g_fp_top);  /* (off the page: still a stop for the hand) */
            fp_button(FB_RUN0 + i, 520, b, r->created[0] ? r->created : r->id, 34);
            if (r->state == DATADIR_RUN_OK) { const char *const m = mode[fp_mode_of(&r->set)]; bp_text(mx, b, m, mz > 0 ? mz : fp_fit(m, 32, 330), FC_SOFT, 0); }
            snprintf(t, sizeof t, "%s", r->state == DATADIR_RUN_OK ? r->code : r->state == DATADIR_RUN_NEWER ? "needs a newer version" : r->state == DATADIR_RUN_DAMAGED ? "damaged code" : "cannot be read");
            if (r->state == DATADIR_RUN_OK && strlen(t) > 18) snprintf(t, sizeof t, "%.13s ...", r->code);  /* a long code: its start */
            bp_text(1480, b, t, fp_fit(t, mz > 0 && r->state == DATADIR_RUN_OK ? mz : 32, r->state == DATADIR_RUN_OK ? 290 : 460), r->state == DATADIR_RUN_OK ? FC_SOFT : FC_BAD, 2);
            if (r->state == DATADIR_RUN_OK && b > 0) fp_info_dot(i, b);
        }
        if (g_fp_n > show) { char t[40]; snprintf(t, sizeof t, "%d-%d of %d", g_fp_top + 1, g_fp_top + show, g_fp_n); bp_text(1480, y + 90, t, 28, FC_SOFT, 2); }
        if (!g_fp_n) bp_text(960, y + 300, "You have no run yet.", 34, FC_SOFT, 1);
        fp_message(y + 640);
        static const int lb[2] = {FB_IMPORT, FB_BACK};
        static const char *const lt[2] = {"Import a run", "Back"};
        fp_buttons(lb, lt, 2, y + 706);
        return;
    }
    if (g_fp == FP_READY) { fp_draw_ready(); return; }
    const datadir_run_t *r = &g_fp_run[g_fp_one];
    float y = fp_window(g_fp == FP_ONE ? "Your run" : g_fp == FP_TWICE ? "Import it a second time?" : "Delete this run?", 520);
    if (g_fp == FP_ONE) {
        if (r->state == DATADIR_RUN_OK) { fp_codebox(y + 170, r->code, &r->set); char t[80]; snprintf(t, sizeof t, r->imported[0] ? "Imported %s." : "Its save is kept as you left it.", r->imported); bp_text(960, y + 320, t, 30, FC_SOFT, 1); }
        else bp_text(960, y + 230, r->state == DATADIR_RUN_NEWER ? "This run needs a newer version." : r->state == DATADIR_RUN_DAMAGED ? "The code of this run is damaged." : "This run cannot be read.", 34, FC_BAD, 1);
        if (g_fp_no && !g_fp_msg[0]) fp_say(g_fp_no, 1);
        fp_message(y + 374);
        static const int id[4] = {FB_CONTINUE, FB_EXPORT, FB_DELETE, FB_BACK};
        static const char *const tx[4] = {"Continue", "Export this run", "Delete", "Back"};
        g_fp_grey = g_fp_no != NULL;
        fp_buttons(id, tx, 4, y + 450);
        g_fp_grey = 0;
        if (r->state == DATADIR_RUN_OK) fp_pic_entry(y);
        return;
    }
    const int twice = g_fp == FP_TWICE;
    bp_text(960, y + 220, twice ? "You already have a run with this code." : "The run and its saves are deleted for good.", 36, FC_WHITE, 1);
    bp_text(960, y + 280, twice ? "Both stay, each with its own save." : "Your normal saves are not touched.", 30, FC_SOFT, 1);
    fp_message(y + 386);
    static const int yn[2] = {FB_NO, FB_YES};
    static const char *const yt[2] = {"No", "Yes"};
    fp_buttons(yn, yt, 2, y + 450);
}
enum { FP_X0 = 330, FP_Y0 = 20, FP_W = 1260, FP_H = 1000 };  /* the part of the page the windows are in */
static void fp_draw_box(void *user, ov_canvas *box) {  /* the page; fills the buttons' places. bp_parts */
    const float k = *(const float *)user;
    bp_view(box, k, (float)-FP_X0 * k, (float)-FP_Y0 * k);
    g_fp_nb = 0;
    fp_draw_in();
    if (g_fp_focus >= g_fp_nb) g_fp_focus = 0;
}
static void fp_draw_keys(ov_canvas *keys, float k) {  /* its key line, after the page; while bp_sig is set it is only noted */
    static const int kb2[2] = {OVG_A, OVG_B}, kb5[5] = {OVG_DPAD_LR, OVG_L, OVG_R, OVG_A, OVG_B};
    static const char *const kl2[2] = {"Select", "Back"}, *const kl5[5] = {"Change", "", "Page", "Select", "Back"};
    static const int kbm[1] = {OVG_B}, kb6[6] = {OVG_DPAD_LR, OVG_L, OVG_R, OVG_X, OVG_A, OVG_B};
    static const char *const klm[1] = {"Close"}, *const kl6[6] = {"Change", "", "Page", "More info", "Select", "Back"};
    const int opt = g_fp == FP_OPT && !g_fp_more, info = opt && g_fp_focus < g_fp_nb && fp_opt_row(g_fp_btn[g_fp_focus]);
    static const int kbd[3] = {OVG_A, OVG_X, OVG_B}, kbp[4] = {OVG_L, OVG_R, OVG_A, OVG_B};
    static const char *const kld[3] = {"Select", "Details", "Back"}, *const klp[4] = {"", "Page", "Select", "Back"};
    static const int kbt[4] = {OVG_DPAD_LR, OVG_L, OVG_R, OVG_B};
    static const char *const klt[4] = {"Change", "", "Column", "Back"};
    const int top = g_fp_focus < g_fp_nb && fp_top_row(g_fp_btn[g_fp_focus]);  /* a job on "Top job levels" */
    const int det = g_fp == FP_LIST && g_fp_focus < g_fp_nb && fp_run_row(g_fp_btn[g_fp_focus]), pgs = (g_fp == FP_RUN || g_fp == FP_INFO) && g_fp_pgs > 1;
    bp_keys(keys, k, g_fp_keys && !g_settings.button_glyphs ? CTRLUI_KEYBOARD : ctrlui_pad_style(), g_fp_more ? kbm : info ? kb6 : opt ? kb5 : det ? kbd : pgs ? kbp : top ? kbt : kb2, g_fp_more ? klm : info ? kl6 : opt ? kl5 : det ? kld : pgs ? klp : top ? klt : kl2,
#ifdef __ANDROID__
            g_fp_keys == 2 ? 0 :  /* touch: the buttons are tapped */
#endif
            g_fp_more ? 1 : info ? 6 : opt ? 5 : det ? 3 : pgs || top ? 4 : 2);
}
static void fp_draw(int w, int h) {
    static ov_canvas box, keys;
    static dirty_t list;
    static uint64_t shown;
    static int keys_new;  /* the key line drawn last is not on the graphics card yet */
    float k = (float)w / 1920 < (float)h / 1080 ? (float)w / 1920 : (float)h / 1080;
    const float ox = ((float)w - 1920 * k) / 2, oy = ((float)h - 1080 * k) / 2;
    g_fp_k = k; g_fp_x = ox / k; g_fp_y = oy / k;
    /* drawing and sending the page took 13 ms a frame on an RP5: every frame it is only noted, and what is not as in the picture shown last is drawn and sent */
    const int in[4] = {w, h, font_gen, font_menu};
    const uint64_t page = dirty_mix(DIRTY_H0, in, sizeof in);
    const int send = bp_parts(&list, &box, (int)((float)FP_W * k), (int)((float)FP_H * k), 4, page, fp_draw_box, &k);
    uint64_t sig = page;
    bp_sig = &sig;
    fp_draw_keys(&keys, k);
    bp_sig = NULL;
    if (sig != shown || !keys.px) {
        ov_begin(&keys, w, (int)(54 * k + .5f), 0);
        fp_draw_keys(&keys, k);
        shown = sig;
        keys_new = 1;
    }
    /* (slots 1 and 2: the settings menu, 3: the run's code in the corner) */
    if (!g_fp_type) { gl1_overlay_rgba_keep(keys.px, keys.w, keys.h, 0, h - keys.h, 5, keys_new); keys_new = 0; }  /* (the box has its own hint line) */
    const int bx = (int)(ox + (float)FP_X0 * k), by = (int)(oy + (float)FP_Y0 * k), below = h - keys.h;
    if (g_fp_more) {  /* More info (bp_info) dims the box's part of the picture: the rest of it down to the key line the same, so it has no edge */
        const float a = 128 / 255.f;
        gl1_overlay_fill(0, 0, w, by, 0, 0, 0, a);
        gl1_overlay_fill(0, by, bx, below - by, 0, 0, 0, a);
        gl1_overlay_fill(bx + box.w, by, w - bx - box.w, below - by, 0, 0, 0, a);
        gl1_overlay_fill(bx, by + box.h, box.w, below - by - box.h, 0, 0, 0, a);
    }
    gl1_overlay_rgba_keep(box.px, box.w, box.h, bx, by, 4, send);
    if (g_fp_type) textbox_draw(w, h, 0);
}
