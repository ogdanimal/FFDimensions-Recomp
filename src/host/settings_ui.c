/* Host settings menu, see settings_ui.h. Rows: game version (only with both versions imported, docs/LAUNCHER.md D1), language, window mode, window size / resolution, vsync, master volume,
 * pause in background, scaling filter, supersampling, post-process, widescreen, fast-forward speed, controller look, button icons, then "Back to the game" and "Quit the game" (press twice). Up / down select a row, left / right
 * change its value (A / Enter / a click on the value steps forward), B / Esc / F1 / Back close. Each change is
 * applied at once; the file is saved when the menu closes. */
#include <stdlib.h>
#include <math.h>
#include "artflow.h"
#include "update.h"
#include "updpages.h"
#include "newspage.h"
#include "jobpage.h"
#include "rifts_title.h"
#include "lookpage.h"
#include "lookpic.h"
#include "packkeep.h"
#include "packnews.h"
#include "packsrc.h"
#include "artsets.h"
#include "settings_ui.h"
#include "mapbtn.h"
#include "textbox.h"
#include "winlog.h"
#include "menusound.h"
#include "remap.h"
#include "settings.h"
#include "ratelist.h"
#include "../runtime/pixpack.h"
#include "../runtime/dlgfaces.h"
#include "../runtime/talkbox.h"
#include "../runtime/talktype.h"
#include "../runtime/softface.h"   /* .. and with soft edges */
#include "../runtime/portraits.h"  /* the faces' folder: the Portraits rows, and read again after an import */
#include "savedpics.h"
#include "par.h"
#include "styleart.h"
#include "../third_party/stb/stb_image.h"  /* declarations: the implementation is in jni.c */
#include "promptbar.h"
#include "overlay.h"
#include "datadir.h"
#include "gameicon.h"
#include "pix2010.h"
#include "custom_assets.h"
#include "pixassets.h"
#include "custom_android.h"  /* M 12-18: the Android side of the custom import */
#include "../runtime/font.h"
#include "../runtime/gamerules.h"
#include "../runtime/rewards.h"  /* TITLE_* */
#include "../runtime/lootrate.h"
#include "../runtime/rewardrate.h"
#include "../runtime/win32.h"  /* Windows: setenv */

#include "../gfx/gl1.h"
#include "../runtime/runtime.h"
#include "../runtime/saves.h"  /* saves_idle */
#include "../runtime/sheetahead.h"
#include "../runtime/testhooks.h"
#include "../runtime/minimap.h"
#include "../runtime/wsaxis.h"  /* the window rows' drawn Preview (settings_winprev.inc) */

#include <SDL3/SDL.h>
/* owner 12-20: the game's own (non-pixel) art is "HD Redrawn art" (1.1.3 players see the same art, so not "1.2.0"); the one place for the word */
#define V2_HD_ART "HD Redrawn art"
#define V2_HD "HD Redrawn"
#include <stdio.h>
#include <string.h>

/* macOS: exclusive fullscreen is meaningless (a window asking for a display mode still gets the desktop's mode at the
 * same pixel size, and a real mode switch would only shrink the picture), so Display has two values there. */
#ifdef __APPLE__
#define MODE_COUNT 2
#else
#define MODE_COUNT WM_COUNT
#endif

enum { R_VER, R_LANG, R_MODE, R_SIZE, R_VSYNC, R_LOWLAT, R_FPS, R_VOLUME, R_PAUSE, R_MUSRES, R_SOUNDS, R_RUNCODE, R_FILTER, R_SS, R_POST, R_WS, R_SCALING, R_BWIDTH, R_BPOS, R_BSIZE, R_DWIDTH, R_DPOS, R_DSIZE, R_FZOOM, R_FF, R_MOTION, R_CUI, R_GLYPH, R_UPSCALE, R_PIXEL, R_MSTYLE,
       R_EXP, R_GIL, R_JP, R_DROPRATE, R_STEALRATE, R_ENC, R_BSPEED, R_INVINCIBLE,  /* battle reward rates, encounter rate (owner 12-11) */
       R_DIFF, R_FOLLOW, R_LVCAP, R_RUN, R_ANYJOB, R_SAVEANY, R_DEADZONE, R_TOUCH, R_TSIZE, R_TMOVE, R_TBATTLE, R_TMENUS, R_FFMODE, R_TURNMARK, R_MFACES, R_DFACES, R_TNAME, R_TPLACE, R_THEIGHT, R_MTEXT, R_MMPLACE, R_MMSIZE, R_MMAREA, R_BSTSHOW, R_BSTNOTE, R_WINR, R_WING, R_WINB, R_FONT, R_PXPRESET, R_PXSRC0, R_PXSRC_LAST = R_PXSRC0 + 9, R_PXMISSING, R_PXGRID, R_PXZOOM, R_PXPERFECT, R_PXCOLOURS, R_PXVARIANTS,  /* issue #17 (W 12-20): Pixel mode art source rows */  /* owner 12-18: custom font / art (value rows) */  /* R_WIN*: #11 window colour (owner 12-13); */ /* R_TOUCH / R_TSIZE: v0.1.2 on-screen gamepad (Android); */ /* owner 12-12: difficulty, always run, stick dead zone (value rows) */
       R_IMPORT, R_DATADIR, R_REMOVE, R_RESTORE, R_SAVEIMP, R_SAVEEXP, R_PIXIMP, R_CUSTIMP, R_CUSTRM, R_KEEPRM, R_PXCUST, R_PXRM, R_SHORTCUT, R_LOGDIR, R_UPD, R_UPDNOW, R_UPDPAGE, R_UPDNEWS, R_TITLE, R_FOLLY, R_REFILL, R_ADDGIL, R_REMAP, R_BSTRESET, R_BSTUNDO, R_WINRESET, R_WINPOP, R_CHEATS, R_JOBPTS, R_BACK, R_TITLE_B, R_QUIT, R_COUNT };  /* R_TITLE_B: Return to title again, between Back and Quit (the owner, 12-23) */  /* R_WINPOP / R_CHEATS: the new menu's pop-ups (settings_menu.inc) */  /* R_IMPORT on: action rows */

static settings_host_t g_host;
int settings_ui_save_file(const char *name, unsigned char *b, size_t *n, char *msg, size_t mn) { return g_host.run_file ? g_host.run_file(1, name, b, n, msg, mn) : -1; }
/* owner 12-12: save backups (datadir.c): the Game-tab row lists them; Left / Right picks one, A twice stages it for the next start */
static int g_help_armed[2], g_help_result[2];  /* owner 12-12 cheat rows: armed (press again), result 1 done / 0 not now / -1 failed / 2 none yet */
static datadir_backup_t g_bk[10];
static int g_bk_n, g_bk_sel, g_bk_armed, g_bk_staged;
static int px_no_diff(void);  /* settings_menu.inc: Pixel Mode's Pixel-perfect display gives the same picture On and Off here (0 = it does not) */
static int g_pix_w, g_pix_h;  /* owner finding 21: the window's drawable size (settings_ui_draw), for the pixel-perfect note on the size row */
#include "../runtime/bestiary.h"
static int g_bst_armed, g_bst_failed;  /* Reset bestiary; failed: 1 = that, 2 = Undo reset */
static int g_bst_back = -1;  /* there is something for Undo reset: asked once when the menu opens (it reads a file), and after each of the two */
static int bst_back(void) { if (g_bst_back < 0) g_bst_back = bst_can_undo(); return g_bst_back; }
static int g_boot_lang, g_boot_ws, g_open, g_sel, g_title_armed, g_quit_armed, g_remove_armed, g_remove_failed, g_version;  /* g_version: the Game version row's choice */
static int g_held[PB_COUNT];
static int g_repeats;         /* settings_ui_update is repeating a held button */
static uint64_t g_updown_ms;  /* Up or Down was let go then */
static int g_log_state;  /* the log row's last result (winlog_open_folder; 3 = it failed), shown as its help on Android */
static char g_save_msg[300];  /* v0.1.2 (#4): the last Import / Export save result (shown as the row's help) */
static int g_save_ok;
/* the "Remap buttons" page (rm_* below) */
enum { RMR_RESET = RM_COUNT, RMR_BACK, RMR_ROWS };
static int g_rm, g_rm_sel, g_rm_col, g_rm_wait, g_rm_pg;  /* g_rm_col: gamepad 1, 2, key 1, 2; g_rm_pg: 0 the buttons, 1 walking and battle */
static uint64_t g_rm_since, g_rm_now;
static char g_rm_msg[96];
static void rm_open(void) { g_rm = 1; g_rm_sel = 0; g_rm_col = 0; g_rm_wait = 0; g_rm_pg = 0; g_rm_msg[0] = 0; }
static uint64_t g_next_repeat[PB_COUNT];
static int g_fp_rep, g_fp_rep_n;  /* Dimensional Rifts: this press is a held one's repeat number .., 0 = a real press; how many so far (a number moves in fives after ten) */
static ov_canvas g_cv;
enum { KEEP_PG = 13, KEEP_PG_KEYS = 14, KEEP_PANEL = 15 };  /* gl1_overlay_rgba_keep's */
static int g_px, g_py, g_pw, g_ph;       /* panel in window pixels (last draw) */
static int g_row_rect[R_COUNT][4];        /* whole row, window pixels */
static int g_left_rect[R_COUNT][4], g_right_rect[R_COUNT][4];  /* the < > arrows of value rows */
static float g_last_x = -1, g_last_y = -1;  /* pointer: hover selects only when it really moved */

/* ---- owner 12-11 (layout B of the mockups): one tab per section, L / R (keyboard Q / E, pad LB / RB) or a tap on a tab switch tabs,
 * Back / Quit under every tab. The menu opens on the Game tab the first time, then on the last tab used in this session. A tab whose rows
 * are all hidden (Android: the window rows) is not shown. Every row keeps its behaviour and its settings key. */
static int g_tab, g_tab_set;
static int g_shortcut_state;  /* R_SHORTCUT: 0 not asked, 1 asked the launcher, 2 not supported */
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic error "-Wexcess-initializers"  /* a list too long would lose its end mark (gcc only warns) */
#endif
static const struct { const char *name; int rows[32]; } k_groups[] = {  /* rows + the -1 end mark */
    {"Game", {R_TITLE, R_VER, R_LANG, R_FOLLY, R_RUNCODE, R_FONT, R_DATADIR, R_IMPORT, R_REMOVE, R_SAVEANY, R_RESTORE, R_SAVEIMP, R_SAVEEXP, R_PIXIMP, R_CUSTIMP, R_CUSTRM, R_KEEPRM, R_SHORTCUT, R_LOGDIR, -1}},
    {"Gameplay", {R_EXP, R_GIL, R_JP, R_DROPRATE, R_STEALRATE, R_ENC, R_TURNMARK, R_BSPEED, R_INVINCIBLE, R_ANYJOB, R_DIFF, R_FOLLOW, R_LVCAP, R_RUN, R_REFILL, R_ADDGIL, R_WINR, R_WING, R_WINB, R_WINRESET, -1}},  /* owner 12-15: the turn marker + menu colour moved here from Display */
#ifdef __ANDROID__
#define PAUSE_MIN ""
#else
#define PAUSE_MIN " A minimized game always pauses."  /* (main_sdl.c, v113/main_win.c: want_pause = minimized || ...) */
#endif
    {"Display", {R_MODE, R_SIZE, R_PAUSE, R_VSYNC, R_LOWLAT, R_FPS, R_WS, R_SCALING, R_BWIDTH, R_BPOS, R_BSIZE, R_MTEXT, R_TNAME, R_DFACES, R_TPLACE, R_THEIGHT, R_DWIDTH, R_DPOS, R_DSIZE, R_MFACES, R_MMPLACE, R_MMSIZE, R_MMAREA, R_FZOOM, R_BSTSHOW, R_BSTNOTE, R_BSTRESET, R_BSTUNDO, -1}},  /* owner 12-18: the dialog rows, a dup of the battle rows */
    {"Picture", {R_FILTER, R_SS, R_POST, R_UPSCALE, R_PIXEL, R_MSTYLE, R_MOTION, -1}},
    {"Controls", {R_CUI, R_GLYPH, R_FF, R_FFMODE, R_DEADZONE, R_TOUCH, R_TSIZE, R_TMOVE, R_TBATTLE, R_TMENUS, R_REMAP, -1}},
    {"Sound", {R_VOLUME, R_SOUNDS, R_MUSRES, -1}},  /* (owner 12-25: "Pause in background" is under Display) */
};
#ifdef __clang__
#pragma clang diagnostic pop
#endif
#define NGROUPS (int)(sizeof k_groups / sizeof k_groups[0])
static void v2l_rows_drop(void);  /* settings_menu.inc */
static int row_visible(int r);
static int group_of(int r) {
    for (int g = 0; g < NGROUPS; g++) for (int i = 0; k_groups[g].rows[i] >= 0; i++) if (k_groups[g].rows[i] == r) return g;
    return -1;
}
static int group_count(int g) { int n = 0; for (int i = 0; k_groups[g].rows[i] >= 0; i++) n += row_visible(k_groups[g].rows[i]); return n; }
/* the rows in drawing order (b: the current tab's), Back and Quit last */
static int layout_rows(int *out) {
    int n = 0;
    for (int g = 0; g < NGROUPS; g++) {
        if (g != g_tab) continue;
        for (int i = 0; k_groups[g].rows[i] >= 0; i++) if (row_visible(k_groups[g].rows[i])) out[n++] = k_groups[g].rows[i];
    }
    out[n++] = R_BACK; out[n++] = R_QUIT;
    return n;
}
static void tab_step(int d) {
    for (int k = 0; k < NGROUPS; k++) {
        g_tab = (g_tab + d + NGROUPS) % NGROUPS;
        if (group_count(g_tab)) break;
    }
    int l[R_COUNT + 2], n = layout_rows(l);
    (void)n;
    g_sel = l[0];
}


static unsigned g_ui_inputs;  /* W 12-20 (M's RP5 pass): every input that can change what the menu shows; the touch layout redraws on a change */
static int pinv_kind_counts(int c);
static int badge_window(ov_canvas *c, float k, int x, int y, int w, int h) {
    if (c) settings_ui_window(c, k, (float)x, (float)y, 0, 0, (float)w / k, (float)h / k);
    return settings_ui_window_key() | (custom_art_gen() & 0x7ff) << 20;
}
void settings_ui_init(const settings_host_t *host, int boot_language) {
    pixpack_recolour(pix2010_colours_px);
    promptbar_window = badge_window;
    settings_pix_kinds(pinv_kind_counts);
    g_host = *host;
    g_boot_lang = boot_language;
    g_boot_ws = g_settings.widescreen;
    g_version = host->running_version;
}

int settings_ui_active(void) { return g_open; }

static int v2_on(void);  /* the new menu (settings_menu.inc, docs/SETTINGS-BUILD.md), the default; FFD_SETTINGS_V2=0 (tests only): the old one */
static void v2_open(void);
static void v2_press(int pb);
static void v2_pointer(float x, float y, int click);
static void v2_wheel(int d, float x);
static void v2_draw(int w, int h);
static void v2_peek(int down);
static void v2_x(int down, uint64_t ms);
static void v2_x_clock(uint64_t ms);
static void v2_pointer_press(float x, float y, int down);
static int row_visible(int r);
static int g_fp_more;  /* its "More info" is up, about the row under the hand */
#include "beastpage.h"
#include "../runtime/anyjob.h"  /* rt_field_idle */
#include "runresult.h"
static int g_fp;  /* the page of Dimensional Rifts shown (settings_folly.inc), 0 = none */
static int g_fp_focus, g_fp_keys, g_fp_type, g_fp_nb;
static void fp_type_end(void);
static void rule_rows_check(void);
static void fp_open(void);
static void fp_press(int pb);
static int fp_at(float x, float y);
static void ui_log_state(void);
static void snd_begin(void);
static void snd_end(int pb, int repeat);
static int g_snd_own;  /* the sound of what this press did, where comparing the menu can't tell (0 = compare): the rows that ask twice in place, the cheats */
static void fp_click(int b);
static void fp_draw(int w, int h);
static int fp_direct_end(void);
static int dd_state(void);
static void moved_path(void);
static int v2_cat_data(int c);  /* settings_menu.inc: Saves & Data, and the version line there */
static const char *app_version_line(void);
static void dd_refresh(void);
static int pg_busy(void);
static void cust_keep(void);  /* settings_cust.inc */
static void pinv_dirty(void);
static struct { int on, hit, row, dir; float x, y, cx, cy; int at[4]; uint64_t next; } g_press;  /* the finger / button that is down in the menu (pointer_tap); row, dir: on an arrow, it repeats while held */
static int inside(const int r[4], float x, float y) { return r[2] > 0 && x >= r[0] && x < r[0] + r[2] && y >= r[1] && y < r[1] + r[3]; }
static int g_opened_once;
int settings_ui_opened(void) { return g_opened_once; }
enum { ONLY_MAP = 1, ONLY_BTNS, ONLY_BEASTS };
static int g_page_only;  /* ONLY_*: that page alone is open: nothing of the settings was looked up, none was changed */
static int g_rm_only;    /* the Remap page alone, from "New default buttons": leaving it goes back to the game */
/* what the settings and the map page have in common */
static void open_begin(void) {
    saves_idle_game();  /* the game rests while the menu is open, so no save is under way behind any of its rows */
    sheetahead_stop();  /* ... and no file is being read ahead */
    g_open = 1;
    settings_mark();  /* settings_ui_flush: what is changed from here on */
    menusound(MS_MOVE);
    g_page_only = g_rm_only = 0;
    g_press.on = 0;  /* (a press from before the menu opened is no tap in it) */
    g_rm = g_rm_wait = 0;
    g_fp = 0;
    memset(g_held, 0, sizeof g_held);
    g_last_x = g_last_y = -1;
}
void settings_ui_open(void) {
    g_ui_inputs++;
    if (g_open) return;
    open_begin();
    g_opened_once++;
    g_bst_back = -1;
    /* (what the pixel art holds is read again after an import or a removal, custom_art_gen; Fable 12-20: not at every opening, a hitch) */
    g_sel = R_LANG;
    for (int r = 0; r < R_LANG; r++) if (row_visible(r)) { g_sel = r; break; }  /* the top row */
    g_title_armed = g_quit_armed = g_remove_armed = 0;
    if (datadir_root()[0]) dd_refresh();
    g_help_armed[0] = g_help_armed[1] = 0; g_help_result[0] = g_help_result[1] = 2;
    if (datadir_root()[0]) { g_bk_n = datadir_backup_list(g_bk, 10); if (g_bk_sel >= g_bk_n) g_bk_sel = 0; g_bk_armed = 0; }
    { int l[R_COUNT + 2];  /* the Game tab the first time, then the last tab of this session */
      if (!g_tab_set || !group_count(g_tab)) { g_tab = 0; while (!group_count(g_tab) && g_tab < NGROUPS - 1) g_tab++; g_tab_set = 1; }
      layout_rows(l); g_sel = l[0]; }
    if (test_getenv("FFD_TEST_F1_PIXIMP")) g_sel = R_PIXIMP;  /* TEST: the menu opens on the pixel assets import row (W 12-19, the F1 path) */
    if (v2_on()) v2_open();
    rt_log("settings: menu open\n");
    rule_rows_check();
}

/* the data folder was moved: save into the new one, unless the caller fixed the settings file (FFD_SETTINGS set by the launcher for 1.1.3 does not count,
 * Fable 1.3: it pointed at the old folder) */
static void moved_path(void) {
    const char *fs = SDL_getenv("FFD_SETTINGS"), *fl = SDL_getenv("FFD_SETTINGS_LAUNCHER");
    if (dd_state() == DM_DONE && (!(fs && *fs) || (fl && *fl == '1'))) settings_set_path(datadir_settings_path());
}
static void ex_free(void), map_closed(void), beasts_closed(void), news_closed(void);
void settings_ui_close(void) {
    if (!g_open) return;
    if (dd_state() == DM_RUNNING) return;  /* the data folder is being moved: the menu stays until it is done */
    cust_keep();
    beasts_closed();
    news_closed();
    map_closed();                          /* (before pg_busy: it forgets which page is open) */
    if (pg_busy()) return;                 /* so does the page of a running pixel import */
    fp_type_end();
    g_open = 0;
    if (g_page_only) {
        settings_ui_flush();  /* (nothing on the page changes a setting; F11 may) */
        rt_log(g_page_only == ONLY_MAP ? "map page: left\n" : g_page_only == ONLY_BEASTS ? "bestiary: left\n" : "settings: new buttons: Continue\n");
        return;
    }
    lookpic_free();
    ex_free();
    ui_log_state();
    moved_path();
    settings_save();
    rt_log("settings: menu closed, saved\n");
    v2l_rows_drop();
    if (dd_state() == DM_DONE && g_host.quit) { rt_log("settings: data folder moved: closing the game\n"); g_host.quit(); }  /* its files are in the new folder */
}

/* owner 12-11 (docs/DATA-FOLDER-PLAN.md): the Data folder row. Desktop: A opens the system folder picker (datadir_pick_folder). Android: a
 * pick-list of the app's own folders (datadir_choices: internal, Android/data on shared storage, an SD card when present), Left / Right choose,
 * A moves. The move runs on a worker thread (datadir_move_*): the row shows its progress, the menu stays open meanwhile, and once it is done
 * A closes the game (the engines keep files of the old folder open; the next start uses the new one). */
static char g_dd_paths[3][1024];
static const char *g_dd_labels[3];
static int g_dd_n, g_dd_sel;
static int dd_state(void) {
    const char *t = test_getenv("FFD_TEST_DD_STATE");  /* TEST: DM_*, as if the data folder were being moved */
    return t ? atoi(t) : datadir_move_status(NULL, NULL, 0);
}
static void dd_refresh(void) {
    g_dd_n = datadir_choices(g_dd_paths, g_dd_labels, 3);
    g_dd_sel = 0;
    for (int i = 0; i < g_dd_n; i++) if (!strcmp(g_dd_paths[i], datadir_root())) g_dd_sel = i;
}
static int dd_value_row(void) { return g_dd_n > 1 && dd_state() != DM_RUNNING && dd_state() != DM_DONE && !datadir_env_override(); }
static void dd_activate(void) {
    int st = dd_state();
    if (st == DM_RUNNING || pk_running()) return;
    if (st == DM_DONE) { settings_ui_close(); return; }  /* closing quits after a move */
    if (datadir_env_override()) return;
    char to[1024];
    if (g_dd_n) {
        if (!strcmp(g_dd_paths[g_dd_sel], datadir_root())) return;
        snprintf(to, sizeof to, "%s", g_dd_paths[g_dd_sel]);
    } else {
        memset(g_held, 0, sizeof g_held);
        if (!datadir_pick_folder(to, sizeof to)) return;
    }
    rt_log("settings: data folder: move to %s\n", to);
    datadir_move_start(to);
}

static int other_version(void) { return g_host.running_version == FFD_V120 ? FFD_V113 : FFD_V120; }
/* owner 12-12: save backups (datadir.c): Left / Right picks one, A twice stages it for the next start */
static void bk_activate(void) {
    if (!g_bk_n || g_bk_staged || !sl_restore_ok()) return;
    if (!g_bk_armed) { g_bk_armed = 1; g_snd_own = MS_MOVE; return; }
    g_bk_armed = 0;
    g_bk_staged = datadir_backup_restore(g_bk[g_bk_sel].name) == 0 ? 1 : -1;
    g_snd_own = g_bk_staged > 0 ? MS_MOVE : MS_NO;
}
/* W41 Pixel mode: the 2010 art import runs on a thread (about 10 s); the pack is usable once FFD_PIXEL_DIR is set (pixpack.c) */
static SDL_Thread *g_pix_thread;
static SDL_AtomicInt g_pix_state;  /* 0 idle, 1 running, 2 done, 3 failed, 4 cancelled (Android: no folder chosen) */
static SDL_AtomicInt g_pix_copied, g_pix_total;  /* Android: copied -1 = the import itself runs, else picking / copying: files so far, of total */
static char g_pix_folder[1200], g_pix_msg[8192], g_pix_line[200];
static int g_pix_rc;
static int g_cu_rm_armed, g_cu_rm_failed;  /* Remove pixel art / an art set (rm_activate) */
static int pix_available(void);
static int SDLCALL pix_import_main(void *u) {
    (void)u;
#ifdef __ANDROID__  /* the system folder picker and the copy first (FfdActivity): the importer reads plain folders */
    int st = datadir_tree_start(g_pix_folder);
    while (st >= 0 && (st = datadir_tree_state()) == 1) { SDL_SetAtomicInt(&g_pix_total, datadir_tree_total()); SDL_SetAtomicInt(&g_pix_copied, datadir_tree_count()); SDL_Delay(50); }
    if (st != 2) {
        if (st != 3) datadir_tree_error(g_pix_msg, sizeof g_pix_msg);
        datadir_tree_clean(g_pix_folder);
        SDL_SetAtomicInt(&g_pix_state, st == 3 ? 4 : 3);
        return 1;
    }
    rt_log("settings: pixel import: %d files copied\n", datadir_tree_count());
#endif
    SDL_SetAtomicInt(&g_pix_copied, -1);
    pk_lock();
    int rc = g_pix_rc = pix2010_import(g_pix_folder, g_pix_msg, sizeof g_pix_msg);
    pk_unlock();
#ifdef __ANDROID__
    datadir_tree_clean(g_pix_folder);
    static char rep[sizeof g_pix_msg];  /* JNI strings: plain 1-3 byte UTF-8 only (a name cut off by the buffer, an emoji: '?') */
    size_t o = 0;
    for (const unsigned char *q = (const unsigned char *)g_pix_msg; *q && o + 4 < sizeof rep; ) {
        int l = *q < 0x80 ? 1 : *q >= 0xc2 && *q < 0xe0 ? 2 : *q >= 0xe0 && *q < 0xf0 ? 3 : 0, ok = l > 0;
        for (int i = 1; i < l && ok; i++) ok = (q[i] & 0xc0) == 0x80;
        if (ok) { memcpy(rep + o, q, (size_t)l); o += (size_t)l; q += l; } else { rep[o++] = '?'; q++; }
    }
    rep[o] = 0;
    if (rc == 0) {  /* the same words as on the desktop's page; settings_ui_poll turns the mode on */
        int n95 = 0, maps = 0;
        pix2010_coverage(&n95, &maps);
        char k[16] = "";  /* 1,545; few chapters: 545 */
        if (n95 >= 1000) snprintf(k, sizeof k, "%d,%03d", n95 / 1000, n95 % 1000); else snprintf(k, sizeof k, "%d", n95);
        snprintf(rep, sizeof rep, "%s of %d,%03d maps can use them.\nPixel mode: On\n\nYou will see them from the next map on. You can change this in the settings.", k, maps / 1000, maps % 1000);
    }
    const char *title = "Pixel art is ready", *text = rep;
    if (rc != 0) title = pix2010_failed(rc, &text);  /* the desktop page's words; the details are in the log */
    datadir_tree_report(title, text);
#endif
    SDL_SetAtomicInt(&g_pix_state, rc == 0 ? 2 : 3);
    return rc;
}
static int pix_available(void) { const char *e = getenv("FFD_PIXEL_DIR"), *c = getenv("FFD_CUSTOM_DIR"), *d = getenv("FFD_SETS_DIR"); return (e && *e) || (c && *c) || (d && *d); }

/* owner 12-20 (via ORCH): rows whose choice can change nothing for THIS player's files are hidden (greyed rows stay for the ones another
 * setting turns on). What the imported pixel art holds, read from the folders: per kind, whether any picture is there (the player's own
 * art, custom/art, or the i-mode conversion, pixel2010/manifest.txt); the half-size stand-ins (manifest "auto") and the recoloured copies
 * (pixel2010/c120) the player's own art does not cover (it is looked up first, pixpack_take); the map variants; the two i-mode menu
 * styles. Read again when the menu opens and after an import or a removal (pinv_dirty) */
typedef struct { int ok, gen, any, has[PXC_COUNT], half[PXC_COUNT], c120[PXC_COUNT], variants, style[3]; } pinv_t;
static pinv_t g_pinv;
static void pinv_dirty(void) { custom_art_changed(); }
typedef struct { char **v; int n, cap; } pinv_names;
static SDL_EnumerationResult SDLCALL pinv_png(void *u, const char *dir, const char *name) {
    (void)dir;
    pinv_names *l = u;
    size_t n = strlen(name);
    if (n > 4 && n < 64 && !strcmp(name + n - 4, ".png")) {
        if (l->n == l->cap) { int c = l->cap ? l->cap * 2 : 512; char **nv = realloc(l->v, (size_t)c * sizeof *nv); if (!nv) return SDL_ENUM_FAILURE; l->v = nv; l->cap = c; }
        if ((l->v[l->n] = malloc(n - 3))) { memcpy(l->v[l->n], name, n - 4); l->v[l->n][n - 4] = 0; l->n++; }
    }
    return SDL_ENUM_CONTINUE;
}
static int pinv_cmp(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }
static int pinv_in(const pinv_names *l, const char *name) { return l->n && bsearch(&name, l->v, (size_t)l->n, sizeof *l->v, pinv_cmp) != NULL; }
static void pinv_free(pinv_names *l) { for (int i = 0; i < l->n; i++) free(l->v[i]); free(l->v); memset(l, 0, sizeof *l); }
/* the kinds' chosen sets as one number: what is counted below, and the Previews, follow it */
static uint32_t src_hash(void) {
    uint32_t h = 2166136261u;
    for (int c = 1; c < PXC_COUNT; c++) {
        for (const char *p = settings_art_set(&g_settings, c); *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
        h = (h ^ (uint32_t)(g_settings.pix_src[c] == PXS_ORIG)) * 16777619u;
    }
    return h;
}
/* the pictures of every art set (read once per import), the ones Mixed names, the conversion's recoloured ones */
static struct { int gen, n; char id[ARTSETS_MAX][PXSET_ID]; int has[ARTSETS_MAX][PXC_COUNT], conv[PXC_COUNT]; pinv_names art[ARTSETS_MAX], mix, c120; char mixdef[PXSET_ID];
                int mixby[ARTSETS_MAX][PXC_COUNT]; /* how many pictures of a kind the mix takes from a set (Mixed.txt's lines; the default set gives the rest of its own) */
              } g_pls = {.gen = -1};
static void pls_read(void) {
    if (g_pls.gen == custom_art_gen()) return;
    for (int i = 0; i < ARTSETS_MAX; i++) pinv_free(&g_pls.art[i]);
    pinv_free(&g_pls.mix); pinv_free(&g_pls.c120);
    memset(&g_pls, 0, sizeof g_pls);
    g_pls.gen = custom_art_gen();
    const artset_t *s;
    char p[1400], d[1300], line[200], nm[48];
    g_pls.n = artsets(&s);
    for (int i = 0; i < g_pls.n; i++) {
        pinv_names *l = &g_pls.art[i];
        snprintf(g_pls.id[i], sizeof g_pls.id[i], "%s", s[i].id);
        snprintf(p, sizeof p, "%s/art", artset_dir(s[i].id, d, sizeof d));
        SDL_EnumerateDirectory(p, pinv_png, l);
        if (l->n) qsort(l->v, (size_t)l->n, sizeof *l->v, pinv_cmp);  /* (no files: a null base) */
        for (int k = 0; k < l->n; k++) g_pls.has[i][pixpack_cat_of(l->v[k])]++;
    }
    snprintf(p, sizeof p, "%s/Mixed.txt", artset_dir(PXSET_MIXED, d, sizeof d));
    FILE *f = artset_mixed() ? fopen(p, "rb") : NULL;
    snprintf(g_pls.mixdef, sizeof g_pls.mixdef, "%s", PXSET_FIRST);
    while (f && fgets(line, sizeof line, f)) {  /* read as pixpack.c and artsets.c read it, spaces around the "=" too (M's review 12-24) */
        char set[PXSET_ID];
        if (sscanf(line, " %47[a-z0-9_] = %23[a-z0-9-]", nm, set) != 2 || !strcmp(nm, "id") || !strcmp(nm, "name")) continue;
        if (!strcmp(nm, "default")) snprintf(g_pls.mixdef, sizeof g_pls.mixdef, "%s", set);
        else {
            snprintf(p, sizeof p, "%s.png", nm); pinv_png(&g_pls.mix, "", p);
            for (int i = 0; i < g_pls.n; i++) if (!strcmp(g_pls.id[i], set) && pinv_in(&g_pls.art[i], nm)) g_pls.mixby[i][pixpack_cat_of(nm)]++;
        }
    }
    if (f) fclose(f);
    if (g_pls.mix.n) qsort(g_pls.mix.v, (size_t)g_pls.mix.n, sizeof *g_pls.mix.v, pinv_cmp);
    for (int i = 0; i < g_pls.n; i++) if (!strcmp(g_pls.id[i], g_pls.mixdef))  /* the default set: its pictures that no line gives to another set */
        for (int k = 0; k < g_pls.art[i].n; k++) if (!pinv_in(&g_pls.mix, g_pls.art[i].v[k])) g_pls.mixby[i][pixpack_cat_of(g_pls.art[i].v[k])]++;
}
static int pls_ix(const char *id) { for (int i = 0; i < g_pls.n; i++) if (!strcmp(g_pls.id[i], id)) return i; return -1; }
static int pls_shows(const char *name) {  /* the art chosen for its kind has this picture */
    const char *id = settings_art_set(&g_settings, pixpack_cat_of(name));
    if (!strcmp(id, PXSET_OWN)) {  /* where it has none: the choice of before */
        int src;
        const int own = pls_ix(id);
        id = settings_own_base(&g_settings, pixpack_cat_of(name), &src);
        if (own >= 0 && pinv_in(&g_pls.art[own], name)) return 1;
        if (src == PXS_ORIG) return 0;
    }
    const int mixed = !strcmp(id, PXSET_MIXED), i = pls_ix(mixed ? PXSET_FIRST : id), d = mixed ? pls_ix(g_pls.mixdef) : -1;
    return (i >= 0 && pinv_in(&g_pls.art[i], name)) || (d >= 0 && pinv_in(&g_pls.art[d], name)) || (mixed && pinv_in(&g_pls.mix, name));
}
static const char *art_sign(void);
static const pinv_t *pinv(void) {
    static uint32_t hash;
    if (g_pinv.ok && g_pinv.gen == custom_art_gen() && hash == src_hash()) return &g_pinv;
    memset(&g_pinv, 0, sizeof g_pinv);
    g_pinv.ok = 1; g_pinv.gen = custom_art_gen(); hash = src_hash();
    if (!datadir_root()[0]) return &g_pinv;
    char p[1400], d[1300];
    pinv_names var = {0};
    const int again = g_pls.gen != custom_art_gen();
    pls_read();
    for (int i = 0; i < g_pls.n; i++) for (int c = 0; c < PXC_COUNT; c++) g_pinv.has[c] += g_pls.has[i][c];
    if (pix2010_ready()) {
        snprintf(p, sizeof p, "%s/manifest.txt", pix2010_dir());
        FILE *f = fopen(p, "rb");
        char line[800], name[64], src[24];
        memset(g_pls.conv, 0, sizeof g_pls.conv);
        while (f && fgets(line, sizeof line, f))
            if (sscanf(line, "file %63s %23s", name, src) == 2) {
                int c = pixpack_cat_of(name);
                if (strcmp(src, "auto")) { g_pinv.has[c]++; g_pls.conv[c]++; }
                else if (!pls_shows(name)) g_pinv.half[c]++;
            }
        if (f) fclose(f);
        snprintf(p, sizeof p, "%s/c120/made.txt", pix2010_dir());
        if (SDL_GetPathInfo(p, NULL)) {
            snprintf(p, sizeof p, "%s/c120", pix2010_dir());
            if (again) SDL_EnumerateDirectory(p, pinv_png, &g_pls.c120);
            for (int i = 0; i < g_pls.c120.n; i++) if (!pls_shows(g_pls.c120.v[i])) g_pinv.c120[pixpack_cat_of(g_pls.c120.v[i])]++;
        }
    }
    for (int i = 0; i < g_pls.n; i++) {  /* owner 12-20: the player's art has recoloured copies of its own (<set>/c120) */
        pinv_names cc = {0};
        artset_dir(g_pls.id[i], d, sizeof d);
        snprintf(p, sizeof p, "%s/c120", d);
        SDL_EnumerateDirectory(p, pinv_png, &cc);
        for (int k = 0; k < cc.n; k++) {
            const int c = pixpack_cat_of(cc.v[k]);
            const char *id = settings_art_set(&g_settings, c);
            if (!strcmp(id, g_pls.id[i]) || !strcmp(id, PXSET_MIXED)) g_pinv.c120[c]++;
        }
        pinv_free(&cc);
        snprintf(p, sizeof p, "%s/variants", d);
        SDL_EnumerateDirectory(p, pinv_png, &var);
    }
    g_pinv.variants = var.n;
    if (custom_any())
        for (int st = 1; st <= 2; st++) { snprintf(p, sizeof p, "%s/%s/sysimg0_0.png", custom_styles_dir(), st == 1 ? "thin" : "thick"); g_pinv.style[st] = SDL_GetPathInfo(p, NULL); }
    for (int c = 0; c < PXC_COUNT; c++) g_pinv.any |= g_pinv.has[c] != 0;
    pinv_free(&var);
    return &g_pinv;
}
/* Fable 12-20 (menu fps): the folder checks the rows ask every frame (stat, a folder listing, fopen), read once per menu opening / import /
 * removal (custom_art_gen) */
static struct { int gen, cready, pready, font, cmade; } g_fsc = {-1, 0, 0, 0, 0};
static void fsc(void) {
    if (g_fsc.gen == custom_art_gen()) return;
    char fp[1300];
    g_fsc.gen = custom_art_gen(); g_fsc.cready = custom_any(); g_fsc.pready = pix2010_ready();
    g_fsc.font = custom_font_file(fp, sizeof fp); g_fsc.cmade = pixpack_colours_made();
}
static void apply_settings(void);
static int fs_custom_ready(void) { fsc(); return g_fsc.cready; }
static int fs_pix_ready(void) { fsc(); return g_fsc.pready; }
static int fs_font(void) { fsc(); return g_fsc.font; }
static int fs_colours_made(void) { fsc(); return g_fsc.cmade; }
static int pinv_kind_on(int c) { return g_settings.pix_src[c] != PXS_ORIG; }  /* this kind is drawn in Pixel art */
/* the pictures the Missing art row changes: the half-size stand-ins drawn on the field (map tiles; pixpack_use: monsters and battles
 * always take theirs, characters never), of a kind in Pixel art */
static int pinv_missing_n(void) { return pinv_kind_on(PXC_TILES) ? pinv()->half[PXC_TILES] : 0; }
static int pinv_c120_n(void) { int n = 0; for (int c = 1; c < PXC_COUNT; c++) if (pinv_kind_on(c)) n += pinv()->c120[c]; return n; }
static int pinv_src_has(int c) {  /* an Art source row (c: PXC_*) has pictures; Characters = the field, battle and menu characters */
    const pinv_t *v = pinv();
    return c == PXC_FIELDCHR ? v->has[PXC_FIELDCHR] + v->has[PXC_BATTLECHR] + v->has[PXC_PORTRAIT] > 0 : v->has[c] > 0;
}
static int pinv_kind_counts(int c) { return pinv_src_has(c == PXC_BATTLECHR || c == PXC_PORTRAIT ? PXC_FIELDCHR : c); }  /* settings_pix_kinds: those two are in the Characters row */
static int pinv_any_kind(void) {  /* there are pictures of some kind: something to choose in "Customize" and on the look page */
    for (int c = 1; c < PXC_COUNT; c++) if (pinv_src_has(c)) return 1;
    return 0;
}
/* ---- the art (docs/orch/MIX-AND-MATCH.md section 3; the simpler page, owner 12-22) ----
 * Art pack: with several sets Mixed, each set, Original i-mode; with one set Pixel art, Original i-mode; it sets every kind. The kinds have a page of
 * their own (owner 12-24, "Customize Pixel Mode"): HD, Mixed ("Pixel Mix"), each set, i-mode. When they differ, Art pack says "Custom": what is set now, no choice of its own */
#define SRC_ORIG "original"
static int src_multi(void) { return artsets_choice(); }
static const char *src_now(int c) { return g_settings.pix_src[c] == PXS_ORIG ? SRC_ORIG : settings_art_set(&g_settings, c); }
static const char *src_name(const char *id) {
    return !strcmp(id, SRC_ORIG) ? "HD" : !src_multi() && strcmp(id, PXSET_IMODE) ? "Pixel art" : artset_name(id);
}
static void src_set(int c, const char *id) {  /* PXC_FIELDCHR: Characters, every place they appear */
    settings_t *S = &g_settings;
    const char *def = getenv("FFD_SETS_DEFAULT");
    S->pix_src[c] = !strcmp(id, SRC_ORIG) ? PXS_ORIG : strcmp(id, PXSET_OWN) && !strcmp(id, def && *def ? def : PXSET_FIRST) ? PXS_AUTO : PXS_SET;
    snprintf(S->pix_set[c], sizeof S->pix_set[c], "%s", S->pix_src[c] == PXS_SET ? id : "");
    if (c == PXC_FIELDCHR) settings_pix_characters(S);
}
static int src_count(int i, int c) { return c == PXC_FIELDCHR ? g_pls.has[i][PXC_FIELDCHR] + g_pls.has[i][PXC_BATTLECHR] : g_pls.has[i][c]; }  /* (the menu strips are made from the sheets) */
static int src_in(const char *const v[], int n, const char *id) { int i = 0; while (i < n && strcmp(v[i], id)) i++; return i < n; }
/* The pack may say which choices are worth offering on a row (Rows.txt, artsets.h): of all the choices those of its line, in its order; then the sets it does
 * not speak for (the player's own art, another artist's); and what is chosen now stays, listed or not. first: choices that always come first (HD).
 * No list for the row, or nothing of it is here: all of them, as they are */
static int src_offer(const char *row, const char *const all[], int na, int first, const char *now, const char *v[ARTSETS_MAX + 3]) {
    const char *ids[ARTSETS_MAX];
    const int k = artset_row(row, ids);
    int n = 0;
    for (int i = 0; i < first; i++) v[n++] = all[i];
    for (int j = 0; j < k; j++) for (int i = first; i < na; i++) if (!strcmp(all[i], ids[j]) && !src_in(v, n, all[i])) v[n++] = all[i];
    for (int i = first; k >= 0 && i < na; i++)
        if (strcmp(all[i], PXSET_MIXED) && strcmp(all[i], PXSET_IMODE) && !artset_spoken(all[i]) && !src_in(v, n, all[i])) v[n++] = all[i];
    if (n == first) { for (int i = first; i < na; i++) v[n++] = all[i]; return n; }
    for (int i = first; i < na; i++) if (!strcmp(all[i], now) && !src_in(v, n, now)) v[n++] = all[i];
    return n;
}
static int src_list_all(int c, const char *v[ARTSETS_MAX + 3]) {  /* the choices of a kind */
    const artset_t *s;
    int n = 0, ns = artsets(&s);
    pinv();
    const char *now = src_now(c);
    v[n++] = SRC_ORIG;
    if (artset_mixed()) v[n++] = PXSET_MIXED;
    for (int i = 0; i < ns; i++) if (!s[i].hidden && (!src_multi() || src_count(pls_ix(s[i].id), c) || !strcmp(now, s[i].id))) v[n++] = s[i].id;
    if (n < 2) v[n++] = PXSET_FIRST;  /* no art set: "Pixel art" is the i-mode art */
    if ((ns && fs_pix_ready() && (g_pls.conv[c] || (c == PXC_FIELDCHR && g_pls.conv[PXC_BATTLECHR]))) || !strcmp(now, PXSET_IMODE)) v[n++] = PXSET_IMODE;
    return n;
}
static int mix_digits(int c) {  /* owner 12-27: Pixel Mix's damage numbers are the i-mode ones, when they are there (pixpack.c tries_of) */
    pinv();
    return c == PXC_DIGITS && artset_mixed() && fs_pix_ready() && g_pls.conv[c];
}
static int src_list(int c, const char *v[ARTSETS_MAX + 3]) {  /* those on offer */
    const char *all[ARTSETS_MAX + 3];
    const int na = src_list_all(c, all);
    int n = src_offer(c == PXC_FIELDCHR ? "characters" : k_pxcat_tags[c], all, na, 1, src_now(c), v);
    if (mix_digits(c)) {  /* the i-mode choice and the mix's own sets are not offered beside it; what is chosen now stays */
        int k = 1;
        for (int i = 1; i < n; i++) if ((strcmp(v[i], PXSET_IMODE) && !artset_mix_uses(v[i])) || !strcmp(v[i], src_now(c))) v[k++] = v[i];
        n = k;
    }
    return n;
}
static void src_step(int c, int d) {
    const char *v[ARTSETS_MAX + 3], *now = src_now(c);
    int n = src_list(c, v), i = 0;
    while (i < n && strcmp(v[i], now)) i++;
    src_set(c, v[i < n ? (i + (d < 0 ? n - 1 : 1)) % n : 0]);
}
/* Art pack: the sources that can be given to every kind at once */
static int art_list_all(const char *v[ARTSETS_MAX + 3]) {
    const artset_t *s;
    int n = 0, ns = artsets(&s);
    if (artset_mixed()) v[n++] = PXSET_MIXED;
    for (int i = 0; i < ns; i++) if (!s[i].hidden) v[n++] = s[i].id;  /* in the packs' order */
    if (!n) v[n++] = PXSET_FIRST;
    if (ns && fs_pix_ready()) v[n++] = PXSET_IMODE;
    return n;
}
static int art_now(const char *v[], int n) {  /* n: none of them, the kinds differ */
    if (settings_pix_preset_of(&g_settings)) return n;  /* (not pix_preset: an import can change what the choices mean) */
    int c = 1;  /* a kind that has pictures speaks for all: one without has no row and may still stand on HD */
    while (c < PXC_COUNT - 1 && !settings_pix_kind(c)) c++;
    for (int i = 0; i < n; i++) if (!strcmp(v[i], src_now(c))) return i;
    return n;
}
static int art_list(const char *v[ARTSETS_MAX + 3]) {
    const char *all[ARTSETS_MAX + 3];
    const int n = art_list_all(all), i = art_now(all, n);
    return src_offer("pack", all, n, 0, i < n ? all[i] : "", v);
}
static int art_steps(const char *v[], int n) { return n + (art_now(v, n) == n); }
static void art_choose(int i) {  /* a pack for every kind */
    const char *v[ARTSETS_MAX + 3];
    int n = art_list(v);
    if (i >= n) return;
    for (int c = 1; c < PXC_COUNT; c++) src_set(c, v[i]);
    g_settings.pix_preset = settings_pix_preset_of(&g_settings);
}
static void art_step(int d) {
    const char *v[ARTSETS_MAX + 3];
    int n = art_list(v), all = art_steps(v, n);
    art_choose((art_now(v, n) + (d < 0 ? all - 1 : 1)) % all);
}
static const char *art_word(const char *v[], int n, int i) {
    if (i < n) return !strcmp(v[i], PXSET_IMODE) ? "Original i-mode" : src_name(v[i]);
    return look_now(&g_settings) == LOOK_HEROES ? "Pixel heroes" : "Custom";  /* (the look "Pixel heroes, HD world"; that is too long for the row with the pixel font) */
}
static const char *art_help(void) {
    static char h[200];
    const char *v[ARTSETS_MAX + 3];
    const artset_t *s;
    int n = art_list(v), i = art_now(v, n), ns = artsets(&s);
    if (i == n) return look_now(&g_settings) == LOOK_HEROES ? "Pixel characters and monsters, towns and maps in HD." : "What you chose in Customize.";
    if (!strcmp(v[i], PXSET_IMODE)) return "Only pictures from the 2010 phone game. Where it has none: HD.";
    if (!src_multi()) return "The pixel art you added. Where it has none: HD.";
    if (!strcmp(v[i], PXSET_MIXED)) return "The best pictures of your art packs. Recommended.";
    for (int k = 0; k < ns; k++) if (!strcmp(s[k].id, v[i]) && s[k].maker[0]) { snprintf(h, sizeof h, "%s's pixel art.", s[k].maker); return h; }
    snprintf(h, sizeof h, "The pixel art of %s.", src_name(v[i]));
    return h;
}
static const char *src_help(int c) {  /* at most two short lines, also in the pixel font (custpage.c) */
    const char *id = src_now(c);
    if (!strcmp(id, SRC_ORIG)) return c == PXC_TILES ? "HD: the places you walk through in the redrawn HD art." : "HD: these pictures in the redrawn HD art.";
    if (!strcmp(id, PXSET_IMODE)) return "The 2010 phone game's pictures. Where it has none: HD.";
    if (!strcmp(id, PXSET_MIXED) && mix_digits(c)) return "Pixel Mix: the damage numbers of the 2010 phone game.";
    if (!strcmp(id, PXSET_MIXED)) return "Pixel Mix: for each picture, the better one of your art packs.";
    if (!src_multi()) return "The pixel art you added. Where it has none: HD.";
    pinv();
    const int i = pls_ix(id);
    return i < 0 || !src_count(i, c) ? "This pack has none of these. You see the i-mode art or HD." : "This pack's pixel art. The rest: i-mode art, then HD.";
}
/* Remove an art set: which one (Left / Right), as Restore a backup */
static int g_rmset;
static const char *rmset_id(void) {  /* "" = all of the pixel art */
    const artset_t *s;
    int n = artsets(&s), k = 0;
    if (!artsets_several()) return "";
    for (int i = 0; i < n; i++) if (!s[i].hidden && k++ == g_rmset) return s[i].id;
    return "";
}
static void rmset_step(int d) {
    const artset_t *s;
    int n = artsets(&s), k = 1;  /* the last one: all */
    for (int i = 0; i < n; i++) k += !s[i].hidden;
    g_rmset = (g_rmset + (d < 0 ? k - 1 : 1)) % k;
}
static void rmset_question(char *q, size_t n) {
    const char *id = rmset_id();
    if (!strcmp(id, PXSET_OWN)) snprintf(q, n, "Remove your own pixel art?");
    else if (*id) snprintf(q, n, "Remove the art pack %s?", artset_name(id)); else snprintf(q, n, "Remove %sthe pixel art?", artsets_several() ? "all " : "");
}
static int pinv_style_ok(int st) { return st == 0 || pinv()->style[st]; }
/* owner 12-20: the Missing art help says how many pictures it is about (-1: the row's help, else the value's) */
static const char *pinv_missing_help(int v) {
    static char h[320];
    int n = pinv_missing_n();
    char cnt[80];
    snprintf(cnt, sizeof cnt, "%d %s your pixel art doesn't have.", n, n == 1 ? "map picture" : "map pictures");
    if (v < 0) snprintf(h, sizeof h, "Map tiles your pixel art doesn't have: the HD Redrawn art as it is, or shrunk to half size to match. %s", cnt);
    else if (v) snprintf(h, sizeof h, "Half size: map tiles your pixel art doesn't have are shrunk to half size to match it. %s", cnt);
    else snprintf(h, sizeof h, "HD Redrawn as is: map tiles your pixel art doesn't have keep the HD Redrawn art at its size. %s", cnt);
    return h;
}
static void pix_poll(void) {
    int st = SDL_GetAtomicInt(&g_pix_state);
    if (st < 2 || !g_pix_thread) return;
    SDL_WaitThread(g_pix_thread, NULL);
    g_pix_thread = NULL;
    const char *last = g_pix_msg, *q;  /* the summary line (the last one) */
    for (q = g_pix_msg; *q; q++) if (*q == '\n' && q[1]) last = q + 1;
    snprintf(g_pix_line, sizeof g_pix_line, "%.*s", (int)strcspn(last, "\n"), last);
    if (st == 4) { g_pix_line[0] = 0; SDL_SetAtomicInt(&g_pix_state, 0); }
    if (st == 2) {
        setenv("FFD_PIXEL_DIR", pix2010_dir(), 1);
#ifdef __ANDROID__
        g_settings.pixel_mode = 1;  /* owner 12-16: on after a good import, as on the desktop (pg_poll) */
        settings_save();
        rt_log("settings: pixel assets imported, Pixel mode on\n");
#endif
        settings_apply_enhancements();
    }
}
/* owner 12-16: the same pages as at the first run (bluepage.h), over the game's picture; while one is up it takes the menu's input. Android too
 * (M 12-22): the pages are artflow.h's, "Choose" is the system picker and its copy (custom_android.c), which takes a while: g_pg_pick */
enum { PG_NONE, PG_CHOOSE, PG_RUN, PG_DONE, PG_FAILED, PG_FLOW, PG_LOOK, PG_CUST, PG_MAP, PG_BTNS, PG_BEASTS, PG_UPD, PG_NEWS, PG_JOBS };  /* PG_FLOW: the pixel art pages (artflow.h); PG_LOOK: "How should your game look?" (settings_look.inc); PG_CUST: "Customize Pixel Mode" (settings_cust.inc); PG_MAP: the map of the place (settings_map.inc) */
static int g_pg, g_pg_focus, g_pg_keys;  /* g_pg_keys: the last input in the menu was the keyboard or the mouse (as firstrun.c) */
static bp_page_t g_pgp;
static float g_pg_x = -1, g_pg_y = -1;
#ifdef __ANDROID__
static int g_pg_pick;
#else
enum { g_pg_pick = 0 };
#endif
static void pix_import_start(void);
static void look_press(int pb), look_draw(int w, int h), look_pointer(float x, float y, int click), look_import(int begins, const pa_report_t *r), look_poll(void);  /* settings_look.inc */
static int look_hit(float x, float y), look_first(void), look_will(void), v2t_on(void);
static void cust_press(int pb), cust_draw(int w, int h), cust_pointer(float x, float y, int click), cust_focus(int i);  /* settings_cust.inc */
static int cust_hit(float x, float y);
static void btns_press(int pb), btns_fill(void), btns_poll(void);  /* settings_btns.inc */
static void map_press(int pb), map_release(int pb), map_draw(int w, int h), map_touch(int action, float x, float y), map_poll(void);  /* settings_map.inc */
static void beasts_press(int pb), beasts_draw(int w, int h), beasts_touch(int action, float x, float y), beasts_poll(void);  /* settings_beasts.inc */
static const bp_page_t *fl_page(void) { return g_pg == PG_UPD ? up_page() : af_page(); }  /* the page of a flow (PG_FLOW, PG_UPD); NULL: it is at work */
static int g_upd_direct;  /* opened from the title: no menu behind the page */
static int pg_busy(void) {
    if (g_pg == PG_UPD && !up_page()) return 1;
    if (g_pg == PG_RUN && SDL_GetAtomicInt(&g_pix_state) == 1) return 1;
    if (g_pg == PG_FLOW && (g_pg_pick || af_running())) return 1;
    g_pg = PG_NONE; g_upd_direct = 0;  /* (the menu's own key closed the update's page on the title: the next one has the settings behind it) */
    return 0;
}
static void pg_show(int pg, const char *a, int rc) {
    g_pg = pg; g_pg_focus = 0;
    g_pg_x = g_pg_y = -1;
    if (pg == PG_RUN) return;
    pix2010_page(&g_pgp, pg == PG_CHOOSE ? PIXP_CHOOSE : pg == PG_DONE ? PIXP_DONE : PIXP_FAILED, a, rc);
    rt_log("settings: page \"%s\"\n", g_pgp.title);
}
static void pg_failed(int rc) {
    char t[1300];
    snprintf(t, sizeof t, "Folder: %s", g_pix_folder);
    pg_show(PG_FAILED, t, rc);
}
static void pg_open(int where) {  /* AF_ADD, AF_UPDATE */
    if (!pix2010_game_ready()) { pg_failed(3); return; }
    look_import(1, NULL);
    af_open(where, NULL);
    g_pg = PG_FLOW; g_pg_focus = 0; g_pg_x = g_pg_y = -1;
}
static void flow_after(int what) {  /* what a button asks for (artflow.h) */
    g_pg_focus = 0; g_pg_x = g_pg_y = -1;
    if (what == AF_PICK) {
        static char pick[1300];
        if (g_pix_thread || dd_state() == DM_RUNNING || dd_state() == DM_DONE) return;  /* (the data folder is moving) */
#ifdef __ANDROID__
        (void)pick;
        g_pg_pick = custom_android_pick();  /* (flow_picked goes on) */
#else
        af_picked(datadir_pick_file(pick, sizeof pick) ? pick : NULL);
#endif
        memset(g_held, 0, sizeof g_held);
    } else if (what == AF_CLOSE || what == AF_LEAVE) {
        g_pg = PG_NONE;
#ifdef __ANDROID__
        custom_android_tidy();  /* the copy of what was chosen */
#endif
        if (!look_first() && what == AF_LEAVE) settings_ui_close();
    }
}
#ifdef __ANDROID__
static void flow_picked(void) {
    char p[1300];
    int st = g_pg_pick ? custom_android_picked(p, sizeof p) : 0;
    if (!st) return;
    g_pg_pick = 0; g_pg_focus = 0;
    af_picked(st == 1 ? p : NULL);  /* nothing chosen, or it could not be copied (a system dialog said why): the same page again */
}
#endif
static void upd_focus(void) {  /* another page: the hand goes to its first choice. The same one (the browser opened): it stays where it was */
    static int shown = -1;
    if (up_serial() == shown) return;
    shown = up_serial();
    g_pg_focus = up_page() ? up_page()->focus : 0;
}
static void upd_open(int how) { up_open(how); g_pg = PG_UPD; g_pg_x = g_pg_y = -1; upd_focus(); }
void settings_ui_newver(void) {
    if (!g_open) return;
    const int by_itself = up_wants_ask();
    upd_open(by_itself ? UP_ASK : UP_MARK);
    g_upd_direct = 1;
    if (by_itself) up_hold(SDL_GetTicks());
}
/* every key, trigger and finger that is down now, whether it has a job or not (sticks: no, a worn one never rests), and every gamepad button with a job: the others press nothing here, and
 * some are touch sensors, down as long as the pad is in the hands (remap_pad_touch) */
static uint32_t down_now(void) {
    uint32_t h = 0;
    int n = 0;
#define DOWN(kind, id) h = h * 31 + (uint32_t)(kind) * 1009 + (uint32_t)(id) + 1
    const bool *k = SDL_GetKeyboardState(&n);
    for (int i = 0; k && i < n; i++) if (k[i]) DOWN(1, i);
    const SDL_MouseButtonFlags mb = SDL_GetMouseState(NULL, NULL);
    if (mb) DOWN(2, mb);
    SDL_JoystickID *pads = SDL_GetGamepads(&n);
    for (int i = 0; pads && i < n; i++) {
        SDL_Gamepad *g = SDL_GetGamepadFromID(pads[i]);
        const int v = g ? SDL_GetGamepadVendor(g) : 0, p = g ? SDL_GetGamepadProduct(g) : 0;
        for (int b = 0; g && b < SDL_GAMEPAD_BUTTON_COUNT; b++) if (remap_pad_page(v, p, b) && SDL_GetGamepadButton(g, (SDL_GamepadButton)b)) DOWN(3 + i, b);
        for (int a = SDL_GAMEPAD_AXIS_LEFT_TRIGGER; g && a <= SDL_GAMEPAD_AXIS_RIGHT_TRIGGER; a++) if (SDL_GetGamepadAxis(g, (SDL_GamepadAxis)a) > 16000) DOWN(3 + i, 100 + a);
    }
    SDL_free(pads);
    SDL_TouchID *t = SDL_GetTouchDevices(&n);
    for (int i = 0, f; t && i < n; i++) {
        if (SDL_GetTouchDeviceType(t[i]) != SDL_TOUCH_DEVICE_DIRECT) continue;  /* (a finger resting on a trackpad is none) */
        SDL_Finger **fs = SDL_GetTouchFingers(t[i], &f);
        for (int j = 0; fs && j < f; j++) DOWN(20, fs[j]->id);
        SDL_free(fs);
    }
    SDL_free(t);
#undef DOWN
    return h;
}
/* "What's new" (newspage.h): over the update's page, or from its row in the settings; leaving it goes back there, the hand where it was */
static int g_news_upd;
static void news_show(const char *version, const char *text) { g_news_upd = g_pg == PG_UPD; g_pg = PG_NEWS; news_open(version, text); }
static void news_leave(void) { news_close(); g_pg = g_news_upd ? PG_UPD : PG_NONE; g_pg_x = g_pg_y = -1; }
static void news_closed(void) { if (g_pg == PG_JOBS) { jobpage_close(); g_pg = PG_NONE; } if (g_pg == PG_NEWS) { news_close(); g_pg = PG_NONE; g_upd_direct = 0; } }  /* settings_ui_close, by whatever way */
/* "Job points..." (jobpage.h) */
static int g_jobs_direct;  /* opened on the game's Job page: no menu behind it */
static void jobs_open(void) { g_jobs_direct = 0; g_pg = PG_JOBS; jobpage_settings(g_host.folly_state, apply_settings); }
static void jobs_leave(void) { jobpage_close(); g_pg = PG_NONE; g_pg_x = g_pg_y = -1; if (g_jobs_direct) { g_jobs_direct = 0; settings_ui_close(); } }
void settings_ui_jobs(int hero) { if (g_open) { jobs_open(); jobpage_from_menu(hero); g_jobs_direct = 1; } }
static void upd_news(void) { const char *v, *t; if (up_news(&v, &t)) news_show(v, t); }
static int upd_held(void) { return g_pg == PG_UPD && up_held(SDL_GetTicks()); }
static void upd_after(int what);
static void upd_after_poll(int what) { if (what != UP_STAY) upd_after(what); }
static void upd_after(int what) {
    g_pg_x = g_pg_y = -1;
    if (what == UP_STAY) { upd_focus(); return; }
#ifndef __ANDROID__
    if (what == UP_QUIT && !up_page()) {  /* "Restarting the game": the page stays until the window goes; the hosts' settings_ui_close leaves a page that runs alone */
        settings_ui_flush();
        SDL_Event e; SDL_zero(e); e.type = SDL_EVENT_QUIT; SDL_PushEvent(&e);
        return;
    }
#endif
    const int direct = g_upd_direct;
    g_pg = PG_NONE; g_upd_direct = 0;
    if (direct || what == UP_QUIT) settings_ui_close();  /* (saves the settings) */
    if (what == UP_QUIT) { SDL_Event e; SDL_zero(e); e.type = SDL_EVENT_QUIT; SDL_PushEvent(&e); }
}
static int flow_step(int pb, int n, int focus) { return n < 2 ? 0 : (focus + (pb == PB_UP || pb == PB_LEFT ? n - 1 : 1)) % n; }
static void pg_press(int pb) {
    if (g_pg == PG_RUN || g_pg_pick) return;
    if (g_pg == PG_LOOK) { look_press(pb); return; }
    if (g_pg == PG_CUST) { cust_press(pb); return; }
    if (g_pg == PG_MAP) { map_press(pb); return; }
    if (g_pg == PG_BEASTS) { beasts_press(pb); return; }
    if (g_pg == PG_NEWS) { if (news_press(pb)) news_leave(); return; }
    if (g_pg == PG_JOBS) { if (jobpage_press(pb)) jobs_leave(); return; }
    if (g_pg == PG_BTNS) { btns_press(pb); return; }
    if (g_pg == PG_UPD) {
        const bp_page_t *p = up_page();
        if (pb == PB_UP || pb == PB_LEFT || pb == PB_DOWN || pb == PB_RIGHT) { if (p) g_pg_focus = flow_step(pb, p->nbtn, g_pg_focus); }
        else if (pb == PB_A) upd_after(up_do(g_pg_focus));
        else if (pb == PB_X) upd_news();
        else if (pb == PB_B || pb == PB_START) upd_after(up_back());
        return;
    }
    if (g_pg == PG_FLOW) {
        const bp_page_t *p = af_page();
        if (pb == PB_UP || pb == PB_LEFT || pb == PB_DOWN || pb == PB_RIGHT) { if (p) g_pg_focus = flow_step(pb, p->nbtn, g_pg_focus); }
        else if (pb == PB_A) flow_after(af_do(g_pg_focus));
        else if (pb == PB_B || pb == PB_START) flow_after(af_back());
        return;
    }
    int last = g_pgp.nbtn - 1;
    if (pb == PB_UP || pb == PB_LEFT || pb == PB_DOWN || pb == PB_RIGHT) { if (last > 0) g_pg_focus = !g_pg_focus; return; }
    if (pb != PB_A && pb != PB_B && pb != PB_START) return;
    if (g_pg == PG_DONE) { g_pg = PG_NONE; settings_ui_close(); return; }  /* "Back to the game" */
    if (pb != PB_A || (g_pg_focus == last && g_pgp.btn[last] == g_pgp.esc)) { g_pg = PG_NONE; return; }
    pix_import_start();
}
static void pg_poll(void) {
    if (g_pg == PG_UPD) {
        if (up_holding()) up_down(down_now(), SDL_GetTicks());
        int anew;
        const int what = up_poll(&anew);
        if (anew) { upd_focus(); g_pg_x = g_pg_y = -1; }
        upd_after_poll(what);
        return;
    }
    if (g_pg == PG_FLOW) {
#ifdef __ANDROID__
        flow_picked();
#endif
        const pa_report_t *r = NULL;
        const int was = af_running(), ok = af_poll(&r);
        if (ok) {
            unsetenv("FFD_FONT_FILE");  /* a newly imported font replaces the old one's path */
            custom_env();  /* the new folders (unset by a remove before) */
            settings_own_import(&g_settings, r->cu.own_new, r->cu.own_moved);  /* the player's own pictures show at once, for the kinds that came (ORCH 12-26) */
            font_custom_set(g_settings.font_custom, 1);
            if (r->imode && r->imode_rc == 0) { setenv("FFD_PIXEL_DIR", pix2010_dir(), 1); if (!r->news) g_settings.pixel_mode = 1; }  /* (news: also for players who only use the portraits) */
            if (r->custom && r->custom_rc == 0) {
                g_settings.custom_assets = 1;
                if (r->cu.total && !r->news) g_settings.pixel_mode = 1;
                if (r->cu.font1) g_settings.font_custom = 1;  /* the first font only: a later one does not change the player's choice (ORCH 12-24) */
            }
            pinv_dirty();
            if (r->custom_rc == 0 && r->cu.style1 && (!g_settings.menu_style || !pinv_style_ok(g_settings.menu_style))) g_settings.menu_style = r->cu.style1;  /* owner 12-23: as the font, with the first import only */
#ifdef __ANDROID__
            custom_android_tidy();
#endif
            settings_apply_enhancements();
            pixpack_reimported();  /* B review 12-20: the pictures already loaded show the new import */
            settings_save();
            custom_own_shown();
            look_import(0, r);
            if (look_will()) af_next();
        }
        if (was && !af_running()) { g_pg_focus = 0; g_pg_x = g_pg_y = -1; }
        return;
    }
    int st = SDL_GetAtomicInt(&g_pix_state);
    if (g_pg != PG_RUN || st < 2) return;
    pix_poll();
    if (st != 2) { pg_failed(g_pix_rc); return; }
    g_settings.pixel_mode = 1;
    settings_apply_enhancements();
    settings_save();
    pg_show(PG_DONE, "Back to the game", 1);  /* 1: the game is running, its map stays as it is loaded */
}
typedef struct { const bp_page_t *p; const char *title, *phase, *note, *cancel; int pct, tell, style; float k, ox, oy; } pg_in_t;  /* what a page shows now (p NULL: a flow at work); tell: the note is the page's text (the update's) */
static void pg_all(void *user, ov_canvas *c) {  /* the windows, with the bar where something runs. bp_parts */
    const pg_in_t *const q = user;
    bp_view(c, q->k, q->ox, q->oy);
    if (!q->phase) { bp_draw(q->p, 0, g_pg_focus); return; }
    bp_bar(q->tell ? bp_progress_tell(q->title, q->phase, q->note, q->cancel) : q->cancel ? bp_progress_cancel(q->title, q->phase, q->note, q->cancel) : bp_progress(q->title, q->phase, q->note), q->pct);
}
static void pg_keys(const pg_in_t *q, ov_canvas *c) {
    static const int bc = OVG_B;
    if (q->phase) bp_keys(c, q->k, q->cancel ? q->style : 0, &bc, &q->cancel, q->cancel ? 1 : 0); else bp_page_keys(c, q->k, q->style, q->p);
}
static void pg_draw(int w, int h) {
    if (g_pg == PG_LOOK) { look_draw(w, h); return; }
    if (g_pg == PG_CUST) { cust_draw(w, h); return; }
    if (g_pg == PG_MAP) { map_draw(w, h); return; }
    if (g_pg == PG_BEASTS) { beasts_draw(w, h); return; }
    if (g_pg == PG_NEWS) { news_draw(w, h, v2t_on(), g_pg_keys && !g_settings.button_glyphs ? CTRLUI_KEYBOARD : ctrlui_pad_style()); return; }
    if (g_pg == PG_JOBS) { jobpage_draw(w, h, v2t_on(), g_pg_keys && !g_settings.button_glyphs ? CTRLUI_KEYBOARD : ctrlui_pad_style()); return; }
    if (g_pg == PG_BTNS) btns_fill();
    static ov_canvas box, keys;
    float k = (float)w / 1920 < (float)h / 1080 ? (float)w / 1920 : (float)h / 1080;
    const bp_page_t *fp = g_pg == PG_FLOW || g_pg == PG_UPD ? g_pg_pick ? NULL : fl_page() : &g_pgp;  /* NULL: the flow is at work */
    pg_in_t q = {.p = fp, .k = k};
#ifdef __ANDROID__
    if (g_pg_pick) q.pct = custom_android_progress(&q.title, &q.phase, &q.note);
    else
#endif
    if (g_pg == PG_UPD && !fp) { q.pct = up_progress(&q.title, &q.phase, &q.note, &q.cancel); q.tell = 1; }
    else if (g_pg == PG_FLOW && !fp) q.pct = af_progress(&q.title, &q.phase, &q.note, &q.cancel);
    if (fp && g_pg == PG_RUN) { q.title = PIXP_TITLE; q.phase = PIXP_PHASE; q.note = PIXP_NOTE; q.pct = pix2010_progress(); }
    const int X0 = 330, tall = g_pg == PG_FLOW || g_pg == PG_BTNS || g_pg == PG_UPD, Y0 = tall ? 20 : 232, W = 1260, H = tall ? 1024 : 610;  /* the part of the 1920x1080 page the windows and their shadow are in (the custom summary is taller) */
    q.style = g_pg_keys && !g_settings.button_glyphs ? CTRLUI_KEYBOARD : ctrlui_pad_style();
    q.ox = (float)-X0 * k; q.oy = (float)-Y0 * k;
    bp_way_style = v2t_on() ? BP_WAY_TOUCH : q.style;
    bp_more_style = q.style;
    /* every frame the page is only noted; what is not as in the last one is drawn and sent alone: the hand's old and new place, the bar, its number (bp_parts, as all pages) */
    static dirty_t parts;
    static uint64_t shown_keys;
    const int bw = (int)((float)W * k), bh = (int)((float)H * k), kh = (int)(54 * k + .5f), size[] = {w, h, Y0, font_gen, font_menu};
    const uint64_t page = dirty_mix(DIRTY_H0, size, sizeof size);
    const int send = bp_parts(&parts, &box, bw, bh, KEEP_PG, page, pg_all, &q);
    uint64_t sig = page;
    bp_sig = &sig;
    pg_keys(&q, &keys);
    bp_sig = NULL;
    const int anew = sig != shown_keys || !keys.px;
    if (anew) { ov_begin(&keys, w, kh, 0); pg_keys(&q, &keys); shown_keys = sig; }
    g_pg_x = ((float)w - 1920 * k) / 2 + (float)X0 * k; g_pg_y = ((float)h - 1080 * k) / 2 + (float)Y0 * k;
    gl1_overlay_rgba_keep(keys.px, keys.w, keys.h, 0, h - keys.h, KEEP_PG_KEYS, anew);
    gl1_overlay_rgba_keep(box.px, box.w, box.h, (int)g_pg_x, (int)g_pg_y, KEEP_PG, send);
}
/* v0.7.6 (M's upgrade pass, 12-21): an i-mode conversion made by an older converter (pix2010.h PIX2010_CONVERTER) keeps the old pixel art, and
 * its source is not kept in the data folder (the import reads the player's folder or .zip), so it cannot be made again at start: once per
 * converter version, a few seconds in, the menu opens on the import's choose page with a note; "Later" leaves it (the Characters row's help
 * still says it). Marker pixel2010/update-<version>.txt: shown */
#ifdef __ANDROID__
/* M 12-22 (owner: the pixel art step of the desktop's first start): once after the game's files were imported (import.c sets FFD_FIRST_IMPORT in
 * this process), over the title */
static void first_open(int browser) {
    bp_page_t p = {.title = "Your game is ready"};
    p.foot = !datadir_ready(FFD_V120) ? "Version 1.1.3 was imported." : datadir_ready(FFD_V113) ? "Versions 1.2.0 and 1.1.3 were imported." : "Version 1.2.0 was imported.";
    up_offered();  /* the updater's question waits for the next start */
    settings_ui_open();
    pg_open(AF_FIRST);
    af_open(AF_FIRST, &p);
    if (browser) af_browser();
}
#endif
/* the updater's question, once, on the title: not over a page of ours, and not in a start in which the pixel art was offered (SPEC-UPDATE 12) */
static void update_ask_poll(void) {
    if (!up_ask_due(!g_open && !g_pg && !g_fp && rifts_on_title())) return;
    settings_ui_open();
    settings_ui_newver();
}
static int art_update_conv(char *mk, size_t n) {  /* 1 = the i-mode art is of an older converter, and its page was not shown yet; mk: the mark for it */
    snprintf(mk, n, "%s/update-%d.txt", pix2010_dir(), PIX2010_CONVERTER);
    return pix2010_converter() < PIX2010_CONVERTER && !SDL_GetPathInfo(mk, NULL);
}
/* the words on the row Import pixel art while newer pixel art waits there; "" = none. Until it is imported, also after the page was closed with Later. Looked up
 * when the menu opens and after an import (custom_art_gen) */
static const char *art_sign(void) {
    static int gen = -1;
    static const char *s = "";
    if (af_running() || pk_running()) { gen = -1; return ""; }  /* an import, or the art is made again by itself from the kept zip: look again after it */
    if (gen != custom_art_gen()) {
        gen = custom_art_gen();
        s = !pix2010_game_ready() ? "" : packnews_older() ? PACK_NEWS_TITLE : pix2010_ready() && pix2010_converter() < PIX2010_CONVERTER ? "Pixel art update" : "";
    }
    return s;
}
/* the pack's portraits show without Pixel Mode too: news of a pack is for these players as well, the page about the converter is not */
static int faces_from_pack(void) { return g_settings.menu_portraits != PT_SPRITES || g_settings.dialog_portraits; }
/* the page about newer pixel art. It waits for the title at "press start", nothing of ours over it and nothing pressed for ART_STILL frames (owner 12-30: it came over the
 * logos): who presses at once gets it the next time the title is there. The updater's question, when it is due, comes first (up_ask_over) */
enum { ART_STILL = 300 };  /* as the question: sooner, the press meant for the title went to the page */
static void art_update_poll(void) {
    static int frames, done, due, still;
    if (done) return;
#ifdef __ANDROID__
    if (++frames == 60) custom_android_tidy();
    if (frames == 60 && getenv("FFD_FIRST_IMPORT")) {
        done = 1;
        unsetenv("FFD_FIRST_IMPORT");
        char mk[1300];  /* asked once per data folder: a later import of the game's files does not ask again */
        snprintf(mk, sizeof mk, "%s/.pixel-offered", datadir_root());
        if (!pix2010_game_ready() || pix2010_ready() || custom_any() || SDL_GetPathInfo(mk, NULL)) return;  /* (its shapes are those of the game's files, either version's: pix2010.h / there already) */
        SDL_IOStream *mf = SDL_IOFromFile(mk, "wb");
        if (mf) SDL_CloseIO(mf);
        first_open(0);
        return;
    }
    if (frames == 60) {  /* Android ended the app while the player was in the browser: the same page again */
        int where = pix2010_game_ready() ? af_left() : -1;
        if (where >= 0) {
            done = 1;
            if (where == AF_FIRST) first_open(1);
            else { settings_ui_open(); pg_open(where); af_browser(); }
            return;
        }
    }
    if (frames < 240) return;
#else
    if (++frames < 240) return;
#endif
    char mk[1400];
    if (!due) {
        if (g_pg || g_fp) return;  /* a page of ours is open (the look question after a first import, frame 60): this one comes after it, not over it (B's review 12-24) */
        done = 1;
        if (!(g_settings.pixel_mode || faces_from_pack()) || !pix2010_ready() || !pix2010_game_ready()) return;
        if (g_settings.pixel_mode && pix2010_converter() < PIX2010_CONVERTER && pk_rebuild()) return;  /* made again from the kept zip, without a word (-1: a later start) */
        if (g_settings.pixel_mode) pk_recolour();  /* (also for an art set without a kept zip: before the page, an import from it waits for this) */
        if (!(g_settings.pixel_mode && art_update_conv(mk, sizeof mk)) && !packnews_due()) return;
        done = 0; due = 1;
    }
    still = !g_open && !g_pg && !g_fp && rifts_on_title() && padui_title_step() == 1 && up_ask_over() ? still + 1 : 0;
    if (still < ART_STILL) return;
    done = 1;
    if (!(g_settings.pixel_mode || faces_from_pack()) || !pix2010_ready() || !pix2010_game_ready()) return;  /* (the player may have changed something since) */
    const int have = pix2010_converter(), conv = g_settings.pixel_mode && art_update_conv(mk, sizeof mk), news = packnews_due();  /* both: one page, the new pack's (its import renews the rest too) */
    if (!conv && !news) return;
    if (conv) {
        SDL_IOStream *f = SDL_IOFromFile(mk, "wb");
        if (f) { SDL_IOprintf(f, "the pixel art update page was shown (converter %d)\n", PIX2010_CONVERTER); SDL_CloseIO(f); }
    }
    if (news) packnews_asked();
    up_offered();
    settings_ui_open();
    pg_open(news ? AF_NEWS : AF_UPDATE);
    rt_log("settings: page \"%s\" (converter %d, now %d)\n", news ? PACK_NEWS_TITLE : "Pixel art update", have, PIX2010_CONVERTER);
}
/* the boxes of the on-screen gamepad's buttons (minimap.h g_mm_cover): Android's touch_android.c writes them as global properties, maybe from another
 * thread: the count as 0, the numbers, then the count. A number that is missing or not a part of the window: as if there were none (they come again).
 * TEST FFD_TEST_TOUCH_COVERS="l t r b l t r b ..." in a desktop build. Kept while this menu is open (the gamepad hides then) */
static void mm_covers_poll(void) {
    float b[MM_COVERS][4];
    int n = 0;
#ifdef __ANDROID__
    const SDL_PropertiesID g = SDL_GetGlobalProperties();
    if (g_open) return;
    n = SDL_GetBooleanProperty(g, "ffd.touch_pad", false) ? (int)SDL_GetNumberProperty(g, "ffd.touch_covers", 0) : 0;
    static int none;  /* frames in a row with the gamepad on the screen and no boxes: a few of them are the moment they are written */
    none = n > 0 || !SDL_GetBooleanProperty(g, "ffd.touch_pad", false) ? 0 : none + 1;
    if (none && none < 10) return;
    const int n0 = n;
    if (n > MM_COVERS) n = MM_COVERS;
    for (int i = 0; i < n * 4; i++) {
        char nm[32];
        snprintf(nm, sizeof nm, "ffd.touch_cover_%d", i);
        b[i / 4][i % 4] = SDL_GetFloatProperty(g, nm, -1.0f);
        if (!(b[i / 4][i % 4] >= 0.0f && b[i / 4][i % 4] <= 1.0f)) n = 0;
    }
    if (n && SDL_GetNumberProperty(g, "ffd.touch_covers", 0) != n0) return;  /* being written: the ones of before for this frame */
#else
    const char *e = test_getenv("FFD_TEST_TOUCH_COVERS");
    int k = 0, len = 0;
    if (g_open) return;
    while (e && k < MM_COVERS * 4 && sscanf(e, "%f%n", &b[k / 4][k % 4], &len) == 1) { if (!(b[k / 4][k % 4] >= 0.0f && b[k / 4][k % 4] <= 1.0f)) { k = 0; break; } e += len; k++; }
    n = k / 4;
    if (n) g_mm_pad = 1;
#endif
    if (n <= 0 && mapbtn_cover(b[0])) n = 1;  /* no gamepad: our Map button */
    const int turned = !n != !g_mm_ncover;
    if (n > 0) memcpy(g_mm_cover, b, sizeof b[0] * (size_t)n);
    g_mm_ncover = n < 0 ? 0 : n;
    if (turned) rt_log("settings: on-screen gamepad, %d boxes\n", g_mm_ncover);
    if (turned) settings_apply_enhancements();  /* (whether the hooks run at all: enhance.c enh_recompute) */
}
void settings_ui_poll(void) {  /* every frame: on Android the import can end while the menu is closed */
    gl1_own_edges(padui_scene() == 0);  /* the two logos (BootSceneDraw 0x3db7a0 / 0xbe164): one picture as large as the game's, a grey line at its right and lower edge */
    art_update_poll();
    update_ask_poll();
    map_poll();
    btns_poll();
    beasts_poll();
    {  /* the faces (runtime/portraits.c) look at their folder once: after an import or a removed set they are read again, and whether the
        * message hooks run is worked out again (settings_apply_enhancements: dlgfaces_on), so faces come and go without a restart (B, 12-26) */
        static int gen = -1;
        const int now = custom_art_gen();
        unsigned fresh, moved;
        if (gen < 0 && custom_own_pending(&fresh, &moved)) {  /* the import before was cut off, or the game was closed right after it */
            if (settings_own_import(&g_settings, fresh, moved)) {
                settings_apply_enhancements();
                pixpack_reimported();
                settings_save();
                rt_log("settings: your own pictures show now (an import that did not end)\n");
            }
            custom_own_shown();
        }
        if (gen >= 0 && gen != now) {
            portraits_forget();
            settings_apply_enhancements();
            rt_log("settings: the art changed: the faces are read again (%s)\n", portraits_dir() ? "there are some" : "none");
        }
        gen = now;
    }
    look_poll();
    if (pk_poll()) {  /* new i-mode pictures: as after an import (pg_poll) */
        custom_env();
        pinv_dirty();
        pixpack_reimported();
    }
    if (font_guard_frame()) { g_settings.font_custom = 0; settings_save(); }  /* the player's font ended the last start or cannot be read (font.c) */
    int over = g_open && (g_pg || g_fp);  /* a page over the game: its own Menu and Save buttons are not drawn beside it (touch look) */
#ifdef __ANDROID__
    pix_poll();
    const bool tpad = SDL_GetBooleanProperty(SDL_GetGlobalProperties(), "ffd.touch_pad", false);
    if (!g_open) g_mm_pad = tpad;  /* the mini map's lower corners (runtime/minimap.h); the gamepad hides while this menu is open, the answer stays */
    over |= tpad;  /* nor under the on-screen gamepad (touch_android.c nativeSetActive) */
    ctrlui_host_row(tpad ? SDL_GetFloatProperty(SDL_GetGlobalProperties(), "ffd.touch_row_left", 0.0f) : 0.0f);  /* 0.9.2: its row under a menu page (nativeSetMenuRowLeft) */
#else
    {  /* TEST FFD_TEST_TOUCH_ROW=0.63: the prompt line as beside Android's row of on-screen buttons, in a desktop build */
        const char *e = test_getenv("FFD_TEST_TOUCH_ROW");
        if (e && *e) { over = 1; ctrlui_host_row((float)atof(e)); g_mm_pad = 1; }
    }
#endif
    ctrlui_host_pad(over);
    mm_covers_poll();
}
static void pix_import_start(void) {
    if (g_pix_thread) return;
#ifdef __ANDROID__
    if (dd_state() == DM_RUNNING || dd_state() == DM_DONE) return;  /* the data folder is moving: the copy would go to the old one */
    if (!pix2010_game_ready()) { snprintf(g_pix_line, sizeof g_pix_line, "Import the game files first: pixel mode builds its images in their shapes."); return; }
    snprintf(g_pix_folder, sizeof g_pix_folder, "%s/pix-src", datadir_root());
#else
    if (!datadir_pick_folder(g_pix_folder, sizeof g_pix_folder)) return;
#endif
    g_pix_msg[0] = g_pix_line[0] = 0;
    SDL_SetAtomicInt(&g_pix_copied, 0);
    SDL_SetAtomicInt(&g_pix_total, 0);
    SDL_SetAtomicInt(&g_pix_state, 1);
    SDL_PropertiesID tp = SDL_CreateProperties();  /* 8 MB of stack: Android's default for a thread is 1 MB */
    SDL_SetPointerProperty(tp, SDL_PROP_THREAD_CREATE_ENTRY_FUNCTION_POINTER, (void *)pix_import_main);
    SDL_SetStringProperty(tp, SDL_PROP_THREAD_CREATE_NAME_STRING, "pix2010");
    SDL_SetNumberProperty(tp, SDL_PROP_THREAD_CREATE_STACKSIZE_NUMBER, 8 << 20);
    g_pix_thread = SDL_CreateThreadWithProperties(tp);
    SDL_DestroyProperties(tp);
    if (!g_pix_thread) { SDL_SetAtomicInt(&g_pix_state, 3); snprintf(g_pix_line, sizeof g_pix_line, "Could not start the import"); }
    if (g_pix_thread) pg_show(PG_RUN, NULL, 0); else pg_failed(-1);
}
static int value_row(int r) { return r < R_IMPORT || r == R_UPD || (r == R_DATADIR && dd_value_row()) || r == R_RESTORE || (r == R_CUSTRM && artsets_several()); }
static int two_versions(void) {  /* asked for several rows on every menu frame, and the answer reads config.txt and looks at the game files: twice a second is enough (Fable G3) */
    static Uint64 at;
    static int two;
    if (!g_host.choose_version || !g_host.version_count) return 0;
    Uint64 now = SDL_GetTicks();
    if (!at || now - at >= 500) { two = g_host.version_count() >= 2; at = now ? now : 1; }
    return two;
}

/* Android: the window is always the immersive full screen and the compositor vsyncs, so Display / Window size / VSync
 * do nothing there (VSync off asks Vulkan for the Immediate present mode, which many Android GPUs lack): hidden. */
static int row_visible(int r) {
    if (r == R_UPD || r == R_UPDNOW || r == R_UPDPAGE) return up_rows();
    if (r == R_UPDNEWS) return *news_own() != 0;
    if (r == R_VER) return two_versions();
    if (r == R_REMOVE) return two_versions() && g_host.remove_version;
    if (r == R_IMPORT) return g_host.import_files != NULL;
    if (r == R_DATADIR) return datadir_root()[0] != 0;  /* app mode only (the test hosts run without a data folder) */
    if (r == R_RESTORE) return datadir_root()[0] != 0;
    if (r == R_FPS) return g_host.display_rates != NULL;  /* v0.5.0: the window hosts (and Android) */
#ifndef __ANDROID__
    if (r == R_TOUCH || r == R_TSIZE || r == R_TMOVE || r == R_TBATTLE || r == R_TMENUS) return test_getenv("FFD_TEST_TOUCH_ROWS") != NULL;  /* the on-screen gamepad is Android's (FfdActivity) */
#endif
    if (r == R_SAVEIMP) return g_host.save_import != NULL && datadir_root()[0] != 0;
    if (r == R_PIXIMP) return datadir_root()[0] != 0;
    if (r == R_CUSTIMP) return 0;  /* owner 12-19: one import (R_PIXIMP), Android too (custom_android.c runs pixassets.c) */
    if (r == R_CUSTRM) return datadir_root()[0] != 0 && (fs_pix_ready() || fs_custom_ready());  /* owner 12-20: Remove pixel art (all of it) */
    if (r == R_KEEPRM) return pk_size() > 0;
    if (r == R_PXRM) return row_visible(R_CUSTRM) || row_visible(R_KEEPRM);  /* owner 12-24: one way in for both */
    if (r == R_PXCUST) return datadir_root()[0] != 0 && (pix_available() || fs_custom_ready()) && pinv_any_kind();  /* also with Pixel mode off: "All HD" of its first page is a choice like the others. Not for art that is a font or menu styles only: its "Customize..." did nothing (B's review 12-24) */
    if (r == R_MSTYLE) return datadir_root()[0] != 0 && (pinv()->style[1] || pinv()->style[2]);  /* owner 12-20: hidden until a style is imported */
    if (r == R_LOWLAT && gl1_low_latency_available() == 0) return 0;  /* owner 12-20: this display has no Mailbox mode (was greyed) */
    if (r == R_FONT) return datadir_root()[0] != 0 && fs_font();
    if (r == R_PXSRC0 + PXC_BATTLECHR - 1 || r == R_PXSRC0 + PXC_PORTRAIT - 1) return 0;  /* owner 12-20: in the one Characters row (PXC_FIELDCHR) */
    if (r == R_PXPRESET || (r >= R_PXSRC0 && r <= R_PXVARIANTS)) {  /* issue #17: with Pixel mode on and some pixel art imported */
        if (!g_settings.pixel_mode || !datadir_root()[0] || !(pix_available() || fs_custom_ready())) return 0;
        /* owner 12-20: hidden when the choice changes nothing for this player's pixel art (pinv) */
        if (r >= R_PXSRC0 && r <= R_PXSRC_LAST) return pinv_src_has(r - R_PXSRC0 + 1);  /* owner 12-24: on the page Customize Pixel Mode */
        if (r == R_PXMISSING) return pinv_missing_n() > 0;
        if (r == R_PXCOLOURS) return pinv_c120_n() > 0;
        if (r == R_PXVARIANTS) return pinv()->variants > 0;
        return 1;
    }
    if (r == R_SAVEEXP) return g_host.save_export != NULL && datadir_root()[0] != 0;
#ifdef __ANDROID__
    if (r == R_SHORTCUT) { char p[1300]; return datadir_root()[0] != 0 && gameicon_path(g_host.running_version, p, sizeof p); }  /* owner 12-15 */
#else
    if (r == R_SHORTCUT) return 0;  /* Android only: the desktop window already carries the game's icon */
#endif
    if (r == R_TITLE || r == R_TITLE_B) return g_host.title_state && g_host.title_state() != TITLE_NO_GAME;
    if (r == R_FOLLY) return datadir_root()[0] != 0;
    if (r == R_RUNCODE) return datadir_run_info() != NULL;
    if (r == R_LOGDIR) { char p[1400]; return winlog_folder(p, sizeof p, datadir_root()); }  /* owner 12-21: Windows (winlog.c) */
    if (r == R_REFILL || r == R_ADDGIL || r == R_CHEATS) return g_host.game_helper != NULL;
    if (r == R_WINPOP) return row_visible(R_WINR);
    if ((g_host.features & SHF_NO_CONTROLLER) && (r == R_CUI || r == R_GLYPH || r == R_WINR || r == R_WING || r == R_WINB || r == R_WINRESET)) return 0;
    if ((r == R_WINR || r == R_WING || r == R_WINB || r == R_WINRESET) && g_settings.controller_ui == CTRLUI_OFF) return 0;  /* the colour is the controller look's */
#ifdef __ANDROID__
    return r != R_MODE && r != R_SIZE && r != R_VSYNC;
#else
    return 1;
#endif
}

static int step_row(int from, int dir) {
    {
        int l[R_COUNT + 2], n = layout_rows(l), i = 0;
        while (i < n && l[i] != from) i++;
        return i < n ? l[(i + dir + n) % n] : l[0];
    }
    int r = from;
    for (int i = 0; i < R_COUNT; i++) {
        r = (r + dir + R_COUNT) % R_COUNT;
        if (row_visible(r)) return r;
    }
    return from;
}

static int fps_max(void) {  /* the highest rate this display can run (Android: its fastest mode), 0 unknown */
    int r[32], n = g_host.display_rates ? g_host.display_rates(r, 32) : 0, mx = 0;
    for (int i = 0; i < n; i++) if (r[i] > mx) mx = r[i];
    return g_host.display_hz && g_host.display_hz() > 1 ? mx : 0;
}
static int fps_list(int out[RATE_LIST_MAX]) { return rate_list(out, fps_max(), g_settings.frame_rate); }
static int fps_even(int fr) { return g_host.rate_every && g_host.rate_every(fr) > 0; }
static void step_size(int d) {
    int list[64][2];
    int n = g_host.sizes ? g_host.sizes(list, 64) : 0;
    if (n <= 0) return;
    int cur = -1;
    for (int i = 0; i < n; i++)
        if (list[i][0] == g_settings.width && list[i][1] == g_settings.height) cur = i;
    int next;
    if (cur >= 0) next = (cur + d + n) % n;
    else {  /* a custom size: the next listed size by area in that direction */
        long a = (long)g_settings.width * g_settings.height;
        next = d > 0 ? 0 : n - 1;
        for (int i = 0; i < n; i++) {
            long b = (long)list[i][0] * list[i][1];
            if (d > 0 && b > a) { next = i; break; }
            if (d < 0 && b < a) next = i;
        }
    }
    g_settings.width = list[next][0];
    g_settings.height = list[next][1];
    if (g_host.apply_window) g_host.apply_window();
}

/* change the selected row's value by d (-1 / +1); action rows run on d > 0 */
/* owner 12-20 (ORCH): a setting that does nothing because of another one is greyed: still selectable (the help says why and what turns it
 * on), drawn dim, and Left / Right / taps leave it. NULL = live. Re-read every frame, so it follows the other setting at once */
static int v2_style_now(void);  /* settings_menu.inc: the i-mode menu style shown now (0 = Original) */
static int wp_no_change(int r, int dw, int dh, int cui);  /* settings_winprev.inc: the row's two values give the same windows here */
static int wp_large_works(int battle, int dw, int dh);
/* every row of the category Game: 1 = a rule (a run sets it), 2 = a cheat a run allows or not, 0 = free in a run, -1 = nobody has decided (a mistake: rule_rows_check) */
static int rule_row(int r) {
    switch (r) {
    case R_EXP: case R_GIL: case R_JP: case R_DROPRATE: case R_STEALRATE: case R_ENC: case R_BSPEED: case R_INVINCIBLE: case R_DIFF: case R_FOLLOW: case R_LVCAP: case R_RUN: case R_ANYJOB: return 1;
    case R_REFILL: case R_ADDGIL: case R_CHEATS: return 2;
    case R_JOBPTS:  /* the page opens: the run's own values stand in it, grey, and what the run allows works */
    case R_TITLE: case R_VER: case R_LANG: case R_FOLLY: case R_RUNCODE: case R_UPD: case R_UPDNOW: case R_UPDPAGE: case R_UPDNEWS: case R_TURNMARK: case R_WINR: case R_WING: case R_WINB: case R_WINRESET: return 0;
    default: return -1;
    }
}
/* Pixel-perfect is set, but the window is too small for it: the picture is Fit's (ws_pixel_k_for) */
static const char k_like_fit[] = "Makes no difference at this window size: it is too small for Pixel-perfect.";
/* the dialog rows' help ends with "An open message changes at once." Not while a Picture size change waits for that message: its box keeps the old
 * size then, and the row's note says so (owner 12-25) */
int rt_msg_shown(void);
static const char *dlg_help(const char *t) {
    static char b[2][400];
    static int k;
    static const char tail[] = " An open message changes at once.";
    const size_t n = strlen(t), m = sizeof tail - 1;
    if (!(rt_msg_shown() && gl1_pixel_pending()) || n < m || n - m >= sizeof b[0] || strcmp(t + n - m, tail)) return t;
    k ^= 1;
    memcpy(b[k], t, n - m); b[k][n - m] = 0;
    return b[k];
}
static int wp_like_fit(void) { return settings_scaling(&g_settings) == SC_PIXEL && !ws_pixel_k_for(1, g_pix_w, g_pix_h); }
/* Pixel mode's own Pixel-perfect is what makes the picture pixel-perfect now (Display says Fit) */
static int px_perfect_rules(void) { return g_settings.scaling != SC_PIXEL && settings_scaling(&g_settings) == SC_PIXEL; }
/* touch controls are in use: the lower corners are not offered (runtime/minimap.h mm_drawn) */
static int mm_touch(void) { return !ctrlui_active() || g_mm_pad; }
static const char *row_off(int r) {
    const settings_t *S = &g_settings;
    if (game_rules_locked()) {  /* a run: its rules are fixed until it is left (runtime/gamerules.h) */
        const game_rules_t *G = game_rules();
        if (rule_row(r) == 1) return "Set by your run.";
        if ((r == R_REFILL && !G->refill) || (r == R_ADDGIL && !G->add_gil) || (r == R_CHEATS && !G->refill && !G->add_gil)) return "Not allowed in your run.";
    }
    switch (r) {
    case R_TITLE: case R_TITLE_B: {
        const int t = g_host.title_state ? g_host.title_state() : TITLE_NO_GAME;
        return t == TITLE_CAN ? NULL : t == TITLE_BATTLE ? "Not during a battle." : "Not during a scene, a text box or a shop.";
    }
    case R_MMPLACE: case R_MMSIZE: case R_MMAREA: return padui_minimap() ? NULL : "The mini map is off. Turn it on in the game's own menu: Config > Display minimap.";
    case R_MFACES: case R_DFACES: case R_TPLACE:
        if (r == R_TPLACE && S->dialog_portraits == TALK_FACE_OFF) return "This only works when Portraits is on.";
        return portraits_dir() ? NULL : "You have no art pack with face pictures yet. This does nothing until you import one.";  /* ORCH 12-26: shown, and it says why */
    case R_THEIGHT: return S->talk_inside ? NULL : "This only works when the name is inside the window.";
    case R_BSTUNDO: return bst_back() ? NULL : "There is nothing to bring back.";
    case R_BSTRESET: return bst_any() ? NULL : bst_in_run() ? "You haven't met any monster in this Rift yet." : "You haven't met any monster yet.";
    case R_WINPOP: case R_WINR: case R_WING: case R_WINB: case R_WINRESET:  /* owner 12-20 (a): the game draws an i-mode style's windows in its own bands */
        return v2_style_now() ? "The i-mode menu style has its own colours." : r == R_WINRESET && S->window_color == WINDOW_COLOR_DEFAULT ? "This is already the classic blue." : NULL;
    case R_SAVEANY: return game_rules_locked() ? "This is off in a Rift." : NULL;
    case R_RESTORE: return !sl_restore_ok() ? "Locked in this run." : g_bk_n ? NULL : "No backup yet: a copy of your save is kept at every start.";
    case R_PIXIMP: return dd_state() == DM_RUNNING || dd_state() == DM_DONE ? "The data folder is being moved." : NULL;  /* no import, no download meanwhile */
    case R_DATADIR: case R_REMOVE: case R_CUSTRM: case R_KEEPRM: case R_PXRM:  /* one thing at a time (packkeep.c) */
        return pk_running() ? "The i-mode art is being renewed for this version. Try again in a minute." : NULL;
    case R_BPOS: return ctrlui_active() ? NULL : "Only in the controller look: the touch look's battle windows stay where the game puts them.";
    /* B FULLWIDTH-FIT (W 12-20): computed for this window and these settings, not from the setting names */
    case R_DPOS:  /* (owner 12-23) */
        return wp_no_change(r, g_pix_w, g_pix_h, ctrlui_active()) ? "Makes no difference at this window size: the message window already sits at the bottom." : NULL;
    case R_BWIDTH: case R_DWIDTH: {
        int lg = r == R_BWIDTH ? S->battle_large : S->dialog_large;
        if (lg && settings_scaling(S) == SC_PIXEL && wp_large_works(r == R_BWIDTH, g_pix_w, g_pix_h)) return r == R_BWIDTH ? "Needs battle Size: Standard." : "Needs dialog Size: Standard.";
        return !wp_no_change(r, g_pix_w, g_pix_h, ctrlui_active()) ? NULL : settings_scaling(S) != SC_PIXEL ? "Makes no difference with Picture size: Fit." : wp_like_fit() ? k_like_fit
             : "Makes no difference at this window size: the windows already reach the edges.";
    }
    case R_BSIZE: case R_DSIZE:
        if (settings_scaling(S) != SC_PIXEL) return settings_pixel_zoom(S) ? "Needs Pixel-perfect: Pixel Mode > Pixel-perfect display, or Display > Picture size." : "Needs Picture size: Pixel-perfect (Display).";
        return wp_large_works(r == R_BSIZE, g_pix_w, g_pix_h) ? NULL : wp_like_fit() ? k_like_fit : "Makes no difference at this window size: Large is not larger than Standard.";
    case R_LOWLAT: return gl1_low_latency_available() == 0 ? "This display has no Mailbox mode: pictures are shown as with VSync." : !S->vsync ? "Needs VSync on." : NULL;
    case R_SIZE: return S->window_mode == WM_BORDERLESS ? "Borderless fullscreen fills the desktop. The window size is set in a window (Window mode)." : NULL;
    case R_TSIZE: case R_TMOVE: case R_TBATTLE: case R_TMENUS: return S->touch_controls == 0 ? "Needs Touch controls on." : NULL;
    case R_FZOOM: return settings_pixel_zoom(S) ? "Pixel mode has its own zoom. You find it in Pixel Mode > Field zoom in Pixel mode." : NULL;
    case R_SCALING: return px_perfect_rules() ? "Pixel mode has its own switch, and it is on. You find it in Pixel Mode > Pixel-perfect display." : NULL;
    default: return NULL;
    }
}
/* Fable 12-20 (v2t_choose): a touch choice steps change() until the row shows it; the settings are applied once at the end, not for each
 * value passed on the way */
static int g_apply_defer, g_apply_pending;
static void apply_settings(void) { if (g_apply_defer) g_apply_pending = 1; else settings_apply_enhancements(); }
static int g_keep_armed, g_keep_failed;
static void keep_activate(void) {  /* A on Remove the kept download, twice (the new menu asks in between) */
    if (pk_running()) return;
    if (!g_keep_armed) { g_keep_armed = 1; return; }
    g_keep_armed = 0;
    g_keep_failed = pk_remove() != 0;
    if (!row_visible(g_sel)) g_sel = R_PIXIMP;
}
static const char *keep_label(void) {
    static char t[80];
    snprintf(t, sizeof t, g_keep_armed ? "Remove the kept download? Press again" : g_keep_failed ? "Could not remove the kept download" : "Remove the kept download (%lld MB)", (pk_size() + 999999) / 1000000);
    return t;
}
/* one line while the kept zip is read again for a new converter, and when that did not work ("" = nothing to say) */
static void keep_note(char *o, size_t n) {
    if (pk_recolouring()) snprintf(o, n, "The HD Redrawn colours of your art are being renewed for this version.");
    else if (pk_running()) snprintf(o, n, "The i-mode art is being renewed for this version: %d %%", pix2010_progress());
    else if (pk_failed()) snprintf(o, n, "The i-mode art could not be renewed. Import your pixel art again.");
}
static void rm_activate(void) {  /* A on Remove pixel art / Remove an art set, twice (the new menu asks in between) */
    if (pk_running()) return;
    if (!g_cu_rm_armed) { g_cu_rm_armed = 1; g_cu_rm_failed = 0; return; }
    g_cu_rm_armed = 0;
    const char *id = rmset_id();
    if (*id) g_cu_rm_failed = custom_remove_set(id) != 0;
    else {   /* owner 12-20: Remove pixel art: the whole imported set (the i-mode conversion and the player's art, fonts, styles, variants) */
        int a = pix2010_remove(), b = custom_remove(), k = pk_remove();  /* the kept zip too: it is only for the i-mode art */
        g_cu_rm_failed = a != 0 || b != 0 || k != 0;
    }
    g_rmset = 0;
    if (!*id || !strcmp(id, PXSET_OWN)) { if (!custom_own_there()) settings_own_gone(&g_settings); }  /* back to what was chosen before the own pictures came */
    /* Fable 12-20: only what is gone (a removal that failed part way keeps the rest in use) */
    char ff[1300];
    if (!custom_ready()) unsetenv("FFD_CUSTOM_DIR");
    unsetenv("FFD_FONT_FILE");
    if (custom_font_file(ff, sizeof ff)) setenv("FFD_FONT_FILE", ff, 1); else g_settings.font_custom = 0;
    if (custom_styles()) setenv("FFD_STYLES_DIR", custom_styles_dir(), 1); else { unsetenv("FFD_STYLES_DIR"); g_settings.menu_style = 0; }
    if (!pix2010_ready()) unsetenv("FFD_PIXEL_DIR");
    if (!pix_available()) g_settings.pixel_mode = 0;
    g_settings.pix_preset = settings_pix_preset_of(&g_settings);
    pinv_dirty();
    apply_settings();
    pixpack_reimported();  /* the pictures on screen: from what is left */
    settings_save();
    if (!row_visible(g_sel)) g_sel = R_PIXIMP;
}
static void change(int d) {
    if (row_off(g_sel)) return;  /* greyed: nothing to change (row_off) */
    if (g_sel >= R_PXMISSING && g_sel <= R_PXVARIANTS) {  /* owner 12-19 rule rows (owner 12-20: the Map switch rule row is gone, 95 % covered is fixed) */
        if (g_sel == R_PXMISSING) g_settings.pix_missing = !g_settings.pix_missing;
        else if (g_sel == R_PXGRID) g_settings.pix_smooth = !g_settings.pix_smooth;
        else if (g_sel == R_PXZOOM) g_settings.pix_zoom = (g_settings.pix_zoom + d + FZ_COUNT) % FZ_COUNT;
        else if (g_sel == R_PXPERFECT) g_settings.pix_perfect = !g_settings.pix_perfect;
        else if (g_sel == R_PXCOLOURS) g_settings.pix_c120 = !g_settings.pix_c120;
        else g_settings.pix_novariants = !g_settings.pix_novariants;
        apply_settings();
        return;
    }
    if (g_sel >= R_PXSRC0 && g_sel <= R_PXSRC_LAST) {  /* issue #17: Auto / i-mode / Your art / 1.2.0 (no i-mode where the importer makes none) */
        src_step(g_sel - R_PXSRC0 + 1, d);
        g_settings.pix_preset = settings_pix_preset_of(&g_settings);
        apply_settings();
        return;
    }
    if (g_sel == R_UPD) { update_answer(!up_looks()); return; }
    if (g_sel == R_UPDNOW) { if (d > 0) upd_open(UP_LOOK); return; }
    if (g_sel == R_UPDPAGE) { if (d > 0 && !up_browser()) upd_open(UP_ADDRESS); return; }
    if (g_sel == R_UPDNEWS) { if (d > 0) news_show(datadir_app_version(), news_own()); return; }
    switch (g_sel) {
    case R_VER:
        g_version = (g_version + d + FFD_NVER) % FFD_NVER;
        g_host.choose_version(g_version);
        break;
    case R_LANG: {  /* auto, then the six languages */
        int i = g_settings.language < 0 ? -1 : settings_lang_index(g_settings.language);
        i = (i + 1 + d + LANG_COUNT + 1) % (LANG_COUNT + 1) - 1;
        g_settings.language = i < 0 ? -1 : k_lang_codes[i];
        if (g_host.lang_live) g_host.lang_live(settings_language());  /* W 12-20: live at the next quiet moment */
        break;
    }
    case R_MODE:
        g_settings.window_mode = (g_settings.window_mode + d + MODE_COUNT) % MODE_COUNT;
        if (g_host.apply_window) g_host.apply_window();
        memset(g_held, 0, sizeof g_held);  /* a fullscreen switch can stall for a second: no auto-repeat from the old press */
        break;
    case R_SIZE:  /* borderless: the desktop's size, fixed here (the window size is changed in a window) */
        if (g_settings.window_mode != WM_BORDERLESS) step_size(d);
        memset(g_held, 0, sizeof g_held);
        break;
    case R_VSYNC:
        g_settings.vsync = !g_settings.vsync;
        if (g_host.apply_vsync) g_host.apply_vsync();
        break;
    case R_LOWLAT: g_settings.low_latency = !g_settings.low_latency; apply_settings(); break;
    case R_FPS: {  /* from low to high, "Display rate" (0) at the end (ratelist.h) */
        int ok[RATE_LIST_MAX], n = fps_list(ok);
        int cur = 0;
        for (int i = 0; i < n; i++) if (ok[i] == g_settings.frame_rate) cur = i;
        g_settings.frame_rate = ok[(cur + d + n) % n];
        break; }
    case R_VOLUME:
        g_settings.volume += d * 5;
        g_settings.volume = g_settings.volume < 0 ? 0 : g_settings.volume > 100 ? 100 : g_settings.volume;
        if (g_host.apply_volume) g_host.apply_volume();
        break;
    case R_PAUSE: g_settings.pause_unfocused = !g_settings.pause_unfocused; break;
    case R_RUNCODE: g_settings.run_code = !g_settings.run_code; break;
    case R_SOUNDS: g_settings.menu_sounds = !g_settings.menu_sounds; break;  /* (turned on: the change itself is the sample) */
    case R_MUSRES: g_settings.music_resume = !g_settings.music_resume; apply_settings(); break;
    case R_FILTER: g_settings.filter = (g_settings.filter + d + 3) % 3; apply_settings(); break;
    case R_SS: g_settings.supersample = g_settings.supersample == 2 ? 1 : 2; apply_settings(); break;
    case R_POST: g_settings.post = (g_settings.post + d + 3) % 3; apply_settings(); break;
    case R_WS: g_settings.widescreen = (g_settings.widescreen + d + WS_COUNT) % WS_COUNT; apply_settings(); break;
    case R_SCALING: g_settings.scaling = (g_settings.scaling + d + SC_COUNT) % SC_COUNT; apply_settings(); break;
    case R_BWIDTH: g_settings.battle_full = !g_settings.battle_full; apply_settings(); break;
    case R_BPOS: g_settings.battle_lower = !g_settings.battle_lower; apply_settings(); break;
    case R_BSIZE: g_settings.battle_large = !g_settings.battle_large; apply_settings(); break;
    case R_DWIDTH: g_settings.dialog_full = !g_settings.dialog_full; apply_settings(); break;
    case R_DPOS: g_settings.dialog_lower = !g_settings.dialog_lower; apply_settings(); break;
    case R_DSIZE: g_settings.dialog_large = !g_settings.dialog_large; apply_settings(); break;
    case R_MFACES: g_settings.menu_portraits = (g_settings.menu_portraits + d + 3) % 3; apply_settings(); break;  /* live: the game's pages change at their next frame (M, portraits.c) */
    case R_DFACES: g_settings.dialog_portraits = (g_settings.dialog_portraits + d + TALK_FACES) % TALK_FACES; apply_settings(); break;  /* live: an open message is wrapped again at its next draw (B, dlgfaces.c) */
    case R_TNAME: g_settings.talk_inside = !g_settings.talk_inside; apply_settings(); break;  /* live, all four rows of "Talks" (runtime/talkbox.h) */
    case R_TPLACE: g_settings.talk_outside = !g_settings.talk_outside; apply_settings(); break;
    case R_THEIGHT: g_settings.talk_height = (g_settings.talk_height + d + TALK_HEIGHTS) % TALK_HEIGHTS; apply_settings(); break;
    case R_MTEXT: g_settings.message_text = (g_settings.message_text + d + TT_SPEEDS) % TT_SPEEDS; apply_settings(); break;  /* live: an open page that is whole stays whole */
    case R_MMPLACE: {  /* with touch controls: Standard and the two upper corners; a saved lower corner stays until another place is chosen */
        const int n = mm_touch() ? MM_BOTTOM_LEFT : MM_PLACES;
        g_settings.mini_map_place = (mm_drawn(g_settings.mini_map_place, mm_touch()) + d + n) % n;
        apply_settings();
        break; }
    case R_MMSIZE: { const int i = g_settings.mini_map_size / 25 - 3; g_settings.mini_map_size = 75 + (i + d + 4) % 4 * 25; apply_settings(); break; }
    case R_MMAREA: g_settings.mini_map_area = (g_settings.mini_map_area + d + MM_AREAS) % MM_AREAS; apply_settings(); break;
    case R_BSTSHOW: g_settings.bestiary_show = (g_settings.bestiary_show + d + BST_SHOWS) % BST_SHOWS; break;
    case R_BSTNOTE: g_settings.bestiary_notice = !g_settings.bestiary_notice; break;
    case R_TURNMARK: g_settings.turn_marker = (g_settings.turn_marker + 2) % 3; apply_settings(); break;  /* auto -> side -> above -> auto */
    case R_WINR: case R_WING: case R_WINB: {  /* #11: 0..31 per component, as the classic games' window-colour Config */
        int sh = g_sel == R_WINR ? 10 : g_sel == R_WING ? 5 : 0, v = (g_settings.window_color >> sh & 31) + d;
        v = v < 0 ? 0 : v > 31 ? 31 : v;
        g_settings.window_color = (g_settings.window_color & ~(31 << sh)) | v << sh;
        apply_settings();
        break; }
    case R_FZOOM: g_settings.field_zoom = (g_settings.field_zoom + d + FZ_COUNT) % FZ_COUNT; apply_settings(); break;
    case R_FFMODE: g_settings.ff_mode = !g_settings.ff_mode; rt_ff_hold(0); apply_settings(); break;
    case R_FF: g_settings.ff_speed = (g_settings.ff_speed - 2 + d + 3) % 3 + 2; apply_settings(); break;
    case R_MOTION: g_settings.motion_smoothing = !g_settings.motion_smoothing; apply_settings(); break;
    case R_CUI: g_settings.controller_ui = (g_settings.controller_ui + d + 3) % 3; apply_settings(); break;
    case R_GLYPH: g_settings.button_glyphs = (g_settings.button_glyphs + d + BG_COUNT) % BG_COUNT; apply_settings(); break;
    case R_UPSCALE: g_settings.upscale = (g_settings.upscale + d + UP_COUNT) % UP_COUNT; apply_settings(); break;
    case R_EXP: case R_GIL: case R_JP: {  /* Off, 0.5x .. 16x (runtime/rewardrate.h), wrapping like the other rows (owner v0.1.5: Off) */
        int *v = g_sel == R_EXP ? &g_settings.exp_rate : g_sel == R_GIL ? &g_settings.gil_rate : &g_settings.jp_rate;
        *v = reward_pct((unsigned)((reward_step(*v) + d + REWARD_STEPS) % REWARD_STEPS));
        apply_settings();
        break;
    }
    case R_DROPRATE: case R_STEALRATE: {  /* 1x .. 4x by 0.25x (runtime/lootrate.h), round like the others */
        int *v = g_sel == R_DROPRATE ? &g_settings.drop_rate : &g_settings.steal_rate;
        *v = loot_pct((unsigned)((loot_index(*v) + d + LOOT_STEPS) % LOOT_STEPS));
        apply_settings();
        break;
    }
    case R_ENC:  /* owner 12-19: Off, 0.5x .. 4x by 0.5x, as the reward rates */
        g_settings.encounter_rate = ((g_settings.encounter_rate / 50 + d + 9) % 9) * 50;
        apply_settings();
        break;
    case R_BSPEED:  /* 1x .. 4x by 0.5x (2.5x / 3.5x owner 12-20; the effect: src/runtime/battle_speed.c) */
        g_settings.battle_speed = ((g_settings.battle_speed / 50 - 2 + d + 7) % 7 + 2) * 50;
        apply_settings();
        break;
    case R_INVINCIBLE: g_settings.invincible = !g_settings.invincible; apply_settings(); break;
    case R_IMPORT: if (d > 0) { memset(g_held, 0, sizeof g_held); saves_idle(0); g_host.import_files(); } break;
    case R_SAVEIMP: if (d > 0) { memset(g_held, 0, sizeof g_held); saves_idle(0); g_save_ok = g_host.save_import(g_save_msg, sizeof g_save_msg) == 0; } break;
    case R_SAVEEXP: if (d > 0) { memset(g_held, 0, sizeof g_held); saves_idle(0); g_save_ok = g_host.save_export(g_save_msg, sizeof g_save_msg) == 0; } break;
    case R_PIXIMP:
        if (d > 0) {
            memset(g_held, 0, sizeof g_held);
            pg_open(AF_ADD);
        }
        break;
    case R_PIXEL: if (pix_available()) { g_settings.pixel_mode = !g_settings.pixel_mode; apply_settings(); } break;
    case R_FONT: g_settings.font_custom = !g_settings.font_custom; apply_settings(); break;  /* live (W 12-20: font.c font_custom_set) */
    case R_PXPRESET:  /* issue #17: Full (every source Auto), Characters (field characters + party pixel, the rest 1.2.0), Custom (the rows as set) */
        art_step(d);
        apply_settings();
        break;
    case R_MSTYLE:  /* live (W 12-20: pixpack_refresh); owner 12-20: only the styles imported */
        for (int i = 0; i < 3; i++) { g_settings.menu_style = (g_settings.menu_style + (d < 0 ? 2 : 1)) % 3; if (pinv_style_ok(g_settings.menu_style)) break; }
        apply_settings();
        break;
    case R_CUSTIMP: break;  /* (hidden: one import, R_PIXIMP) */
    case R_FOLLY: if (d > 0) fp_open(); break;
    case R_TITLE: case R_TITLE_B:
        if (d <= 0 || !g_host.title_go) break;
        if (g_title_armed) { settings_ui_close(); g_host.title_go(); }
        else g_title_armed = 1;
        break;
    case R_KEEPRM: if (d > 0) keep_activate(); break;
    case R_CUSTRM: if (artsets_several()) { rmset_step(d); g_cu_rm_armed = 0; } else if (d > 0) rm_activate(); break;
    case R_LOGDIR: if (d > 0) {
            memset(g_held, 0, sizeof g_held);
            g_log_state = winlog_open_folder(datadir_root());
            if (!g_log_state) { g_log_state = 3; rt_log("settings: Show log folder: could not open it\n"); }
        } break;
    case R_SHORTCUT: if (d > 0) { memset(g_held, 0, sizeof g_held); g_shortcut_state = gameicon_shortcut(g_host.running_version) ? 1 : 2; } break;
    case R_DATADIR:
        if (dd_value_row() && d) g_dd_sel = (g_dd_sel + d + g_dd_n) % g_dd_n;
        else if (d > 0) dd_activate();
        break;
    case R_REMOVE:
        if (d <= 0) break;
        if (g_remove_armed) {
            g_remove_armed = 0;
            g_remove_failed = g_host.remove_version(other_version()) != 0;  /* Fable 1.8: shown in the row; the version stays imported */
            if (!g_remove_failed) g_version = g_host.running_version;  /* the removed version can no longer be chosen */
            if (!row_visible(g_sel)) g_sel = R_BACK;
        } else { g_remove_armed = 1; g_remove_failed = 0; }
        break;
    case R_DIFF: g_settings.difficulty = (g_settings.difficulty + d + 3) % 3; apply_settings(); break;
    case R_LVCAP: { static const int v[3] = {99, 150, 255}; int i = g_settings.level_cap == 150 ? 1 : g_settings.level_cap == 255 ? 2 : 0;
        g_settings.level_cap = v[(i + d + 3) % 3]; apply_settings(); break; }
    case R_FOLLOW: g_settings.enemies_follow = !g_settings.enemies_follow; apply_settings(); break;
    case R_SAVEANY: g_settings.save_anywhere = !g_settings.save_anywhere; apply_settings(); break;
    case R_ANYJOB: g_settings.any_job = !g_settings.any_job; apply_settings(); break;
    case R_RUN: g_settings.always_run = !g_settings.always_run; apply_settings(); break;
    case R_TOUCH: g_settings.touch_controls = (g_settings.touch_controls + d + 3) % 3; apply_settings(); break;  /* FfdActivity polls it (touch_android.c) */
    case R_TSIZE: {
        static const int k[6] = {70, 85, 100, 115, 130, 150};
        int i = 2;
        for (int j = 0; j < 6; j++) if (k[j] == g_settings.touch_size) i = j;
        i += d;
        g_settings.touch_size = k[i < 0 ? 0 : i > 5 ? 5 : i];
        break;
    }
    case R_TBATTLE: g_settings.touch_battle = !g_settings.touch_battle; apply_settings(); break;  /* (ctrlui_battle_all) */
    case R_TMENUS: g_settings.touch_menus = !g_settings.touch_menus; apply_settings(); break;  /* (ctrlui_menus_all; the overlay polls padui_menu_row) */
    case R_TMOVE: g_settings.touch_dpad = !g_settings.touch_dpad; break;  /* issue #7: polled by the overlay (touch_android.c) */
    case R_DEADZONE: remap_deadzone_pct = remap_deadzone_pct + 5 * d < 10 ? 10 : remap_deadzone_pct + 5 * d > 50 ? 50 : remap_deadzone_pct + 5 * d;
        apply_settings(); break;
    case R_REMAP: if (d > 0) rm_open(); break;
    case R_JOBPTS: if (d > 0) jobs_open(); break;
    case R_BSTRESET:
        if (d <= 0) break;
        g_snd_own = MS_MOVE;
        if (!g_bst_armed) { g_bst_armed = 1; g_bst_failed = 0; break; }
        g_bst_armed = 0;
        g_bst_failed = !bst_reset();
        if (g_bst_failed) g_snd_own = MS_NO;
        g_bst_back = -1;
        rt_log("bestiary: reset%s\n", g_bst_failed ? " FAILED" : "");
        break;
    case R_BSTUNDO:
        if (d <= 0) break;
        g_bst_failed = bst_undo() ? 0 : 2;
        g_snd_own = g_bst_failed ? MS_NO : MS_MOVE;
        g_bst_back = -1;
        rt_log("bestiary: undo%s\n", g_bst_failed ? " FAILED" : "");
        break;
    case R_WINRESET: if (d > 0) { g_settings.window_color = WINDOW_COLOR_DEFAULT; apply_settings(); } break;
    case R_REFILL: case R_ADDGIL: {
        int k = g_sel == R_REFILL ? 0 : 1;
        if (d <= 0) break;
        if (!g_help_armed[k]) { g_help_armed[k] = 1; g_help_result[k] = 2; g_snd_own = MS_MOVE; break; }
        g_help_armed[k] = 0;
        g_help_result[k] = g_host.game_helper(k == 0 ? HELPER_REFILL : HELPER_ADD_GIL);
        g_snd_own = g_help_result[k] != 1 ? MS_NO : k == 0 ? MS_HEAL : MS_SHOP;
        break;
    }
    case R_RESTORE:
        if (g_bk_n && !g_bk_staged) { g_bk_sel = (g_bk_sel + (d < 0 ? 1 : g_bk_n - 1)) % g_bk_n; g_bk_armed = 0; }  /* Right = newer, Left = older */
        break;
    case R_BACK: if (d > 0) settings_ui_close(); break;
    case R_QUIT:
        if (d <= 0) break;
        if (dd_state() == DM_RUNNING) { g_quit_armed = 0; break; }  /* Fable 1.2: no quit while the data folder is being moved (the row shows its progress) */
        if (g_quit_armed) { settings_ui_close(); if (g_host.quit) g_host.quit(); }
        else g_quit_armed = 1;
        break;
    }
}

static void select_row(int r) {
    if (r != g_sel) g_bst_armed = g_title_armed = g_quit_armed = g_remove_armed = g_bk_armed = g_help_armed[0] = g_help_armed[1] = 0;
    g_sel = r;
}

/* ---- the "Remap buttons" page (owner 12-12, remap.h): rows = the actions, columns gamepad / key 1 / key 2; Reset and Back at the foot.
 * A on a cell waits 5 s for the next pad button (gamepad column) or key (key columns); F1 / the pad's Back cancel; a clash swaps. */
static void rm_page(int pg) { g_rm_pg = pg; g_rm_sel = pg ? RM_BASE : 0; }
static void rm_leave(void) { g_rm = 0; if (g_rm_only) settings_ui_close(); }
static void rm_press(int pb) {
    if (g_rm_wait) return;
    switch (pb) {
    case PB_UP: g_rm_sel = (g_rm_sel + RMR_ROWS - 1) % RMR_ROWS; break;
    case PB_DOWN: g_rm_sel = (g_rm_sel + 1) % RMR_ROWS; break;
    case PB_LEFT: if (g_rm_col > 0) g_rm_col--; break;
    case PB_RIGHT: if (g_rm_col < 3) g_rm_col++; break;
    case PB_L: rm_page(0); break;
    case PB_R: rm_page(1); break;
    case PB_A:
        if (g_rm_sel == RMR_BACK) { rm_leave(); return; }
        else if (g_rm_sel == RMR_RESET) { remap_defaults(); snprintf(g_rm_msg, sizeof g_rm_msg, "Buttons and keys reset to the defaults."); }
        else { g_rm_wait = 1; g_rm_since = g_rm_now; g_rm_msg[0] = 0; }
        break;
    case PB_B: case PB_START: rm_leave(); return;
    default: break;
    }
    if (g_rm_sel < RMR_RESET) g_rm_pg = g_rm_sel >= RM_BASE;  /* (up and down go on over both pages) */
}
static int g_rm_tab[2][4];  /* the two pages' names at the top */
static int g_rm_hit[RMR_ROWS][4];  /* the page's rows, window pixels; the columns begin at g_rm_x0, g_rm_cw wide each */
static int g_rm_x0, g_rm_cw;
static int rm_at(float x, float y) {  /* a cell: row * 4 + column; the page beside the cells -2, outside the page -1 */
    for (int r = 0; r < RMR_ROWS; r++) {
        if ((r < RMR_RESET && (r >= RM_BASE) != g_rm_pg) || !inside(g_rm_hit[r], x, y)) continue;
        const int c = r >= RMR_RESET || x < (float)g_rm_x0 ? 0 : (int)((x - (float)g_rm_x0) / (float)(g_rm_cw > 0 ? g_rm_cw : 1));
        return r * 4 + (c > 3 ? 3 : c);
    }
    return x >= g_px && x < g_px + g_pw && y >= g_py && y < g_py + g_ph ? -2 : -1;
}
static void rm_pointer(float x, float y, int click) {  /* a tap on a cell binds it, as A does; Reset and Back at the foot; a tap outside the page goes back */
    if (g_rm_wait) return;
    for (int k = 0; k < 2; k++) if (inside(g_rm_tab[k], x, y)) { if (click) rm_page(k); return; }
    const int h = rm_at(x, y);
    if (h == -1 && click) { rm_leave(); return; }
    if (h < 0) return;
    g_rm_sel = h / 4;
    if (g_rm_sel < RMR_RESET) g_rm_col = h % 4;
    if (click) rm_press(PB_A);
}
/* a pad button as the pad in use names it */
static const char *pad_label(int b) { return remap_pad_label(b, ctrlui_pad_style()); }
int settings_ui_capture_pad(int b) {
    if (!g_open || !g_rm || !g_rm_wait) return 0;
    if (remap_pad_touch_used(b)) return 1;  /* a thumb that lies down on a stick is no answer: it goes on waiting */
    g_rm_wait = 0;
    if (b == SDL_GAMEPAD_BUTTON_BACK && !(g_rm_col < 2 && g_rm_sel == RM_MENU)) { snprintf(g_rm_msg, sizeof g_rm_msg, "Cancelled."); return 1; }
    if (g_rm_col > 1) { snprintf(g_rm_msg, sizeof g_rm_msg, "That column takes a key: press a key on the keyboard."); return 1; }
    if (!remap_pad_name(b)[0]) { snprintf(g_rm_msg, sizeof g_rm_msg, "That button cannot be used."); return 1; }  /* Fable N16: Guide has no settings.ini name (saved as none) */
    int kept = remap_bind_pad(g_rm_sel, g_rm_col, b);
    int n = snprintf(g_rm_msg, sizeof g_rm_msg, "%s: %s%s", remap_action_label(g_rm_sel), pad_label(b), g_rm_col && remap_pad2[g_rm_sel] < 0 ? " is taken away again" : "");
    if (kept & RM_REFUSED) snprintf(g_rm_msg, sizeof g_rm_msg, "%s is needed there. Choose another button.", pad_label(b));
    if (kept & RM_KEPT_PAD) snprintf(g_rm_msg + n, sizeof g_rm_msg - (size_t)n, ". %s opens the settings again.", pad_label(SDL_GAMEPAD_BUTTON_BACK));
    memset(g_held, 0, sizeof g_held);
    return 1;
}
int settings_ui_capture_key(int sc) {
    if (!g_open || !g_rm || !g_rm_wait) return 0;
    g_rm_wait = 0;
    if (sc == SDL_SCANCODE_AC_BACK || (sc == SDL_SCANCODE_F1 && !(g_rm_col > 1 && g_rm_sel == RM_MENU))) { snprintf(g_rm_msg, sizeof g_rm_msg, "Cancelled."); return 1; }  /* B: Android Back cancels, never bound */
    if (g_rm_col < 2) { snprintf(g_rm_msg, sizeof g_rm_msg, "That column takes a gamepad button."); return 1; }
    int kept = remap_bind_key(g_rm_sel, g_rm_col - 2, sc);
    int n = snprintf(g_rm_msg, sizeof g_rm_msg, "%s: %s", remap_action_label(g_rm_sel), remap_key_name(sc));
    if (kept & RM_REFUSED) snprintf(g_rm_msg, sizeof g_rm_msg, "%s is needed there. Choose another key.", remap_key_name(sc));
    if (kept & RM_KEPT_KEY) snprintf(g_rm_msg + n, sizeof g_rm_msg - (size_t)n, ". F1 opens the settings again.");
    memset(g_held, 0, sizeof g_held);
    return 1;
}

static void press(int pb) {
    if (g_rm) { rm_press(pb); return; }
    if (v2_on()) { v2_press(pb); return; }
    switch (pb) {
    case PB_UP: select_row(step_row(g_sel, -1)); break;
    case PB_DOWN: select_row(step_row(g_sel, 1)); break;
    case PB_LEFT: if (value_row(g_sel)) change(-1); break;
    case PB_RIGHT: if (value_row(g_sel)) change(1); break;
    case PB_A: if (g_sel == R_DATADIR) dd_activate(); else if (g_sel == R_RESTORE) bk_activate(); else if (g_sel == R_CUSTRM) rm_activate(); else if (g_sel == R_REMAP) rm_open(); else change(1); break;
    case PB_L: case PB_R: tab_step(pb == PB_L ? -1 : 1); break;
    case PB_B: case PB_START: settings_ui_close(); break;
    default: break;
    }
}

static void ui_button(int pb, int down, uint64_t ms, int keyboard) {
    if (!g_open || pb < 0 || pb >= PB_COUNT) return;
    g_ui_inputs++;
#ifndef __ANDROID__
    if (down) g_pg_keys = keyboard;
#else
    (void)keyboard;
#endif
    if (down) g_fp_keys = keyboard;
    int dir = pb == PB_UP || pb == PB_DOWN || pb == PB_LEFT || pb == PB_RIGHT;
    if (pb == PB_Y && v2_on() && !g_rm && !g_fp && g_pg != PG_MAP && g_pg != PG_BTNS && g_pg != PG_BEASTS && g_pg != PG_NEWS && g_pg != PG_JOBS) { v2_peek(down); return; }  /* hold to see the game */
    if (pb == PB_X && v2_on() && !g_rm && !g_fp && !g_pg) { v2_x(down, ms); return; }   /* More info; hold: the preview larger */
    if (!down) {
        if ((pb == PB_UP || pb == PB_DOWN) && g_held[pb]) g_updown_ms = SDL_GetTicks();
        if (g_pg == PG_MAP) map_release(pb); else if (g_pg == PG_BEASTS) beastpage_release(pb);
        g_held[pb] = 0;
        return;
    }
    if (g_held[pb] || upd_held()) return;
    if (g_pg && g_pg != PG_CUST && g_pg != PG_MAP && g_pg != PG_BEASTS && g_pg != PG_NEWS && g_pg != PG_JOBS) { pg_press(pb); return; }
    if (dir || ((g_pg == PG_BEASTS || g_pg == PG_MAP || g_pg == PG_NEWS) && (pb == PB_L || pb == PB_R))) { g_held[pb] = 1; g_next_repeat[pb] = ms + 400; g_fp_rep_n = 0; }
    if (g_fp) { fp_press(pb); return; }
    if (g_pg) { pg_press(pb); return; }
    press(pb);
}

/* owner 12-20 (ORCH): Auto's look follows the input in the open menu too, so the menu switches layout at once (the selected row is shared);
 * padui's hold still applies (a menu over a battle keeps the controller look until the field) */
/* the press that switches the open menu from the touch layout to the controller layout counts like any other (owner 12-23: the first press after a touch was lost;
 * before, 12-20, it only switched). Only what would change something the player has not seen in this layout yet waits (v2_switch_only: a value, a Yes): then the
 * press switches, and a direction held on begins to repeat as usual. The pages (import, Remap, Dimensional Rifts) look the same in both */
static int v2t_on(void);
static int v2_switch_only(int pb);
static int switch_press(int pb, int down, uint64_t ms, int src) {
    if (pb < 0 || pb >= PB_COUNT || !down || !g_open) return 0;
    const int touch_before = v2_on() && v2t_on();
    ctrlui_input(src);
    if (!touch_before || v2t_on() || g_pg || g_rm || g_fp || !v2_switch_only(pb)) return 0;
    if (pb == PB_LEFT || pb == PB_RIGHT) { g_held[pb] = 1; g_next_repeat[pb] = ms + 400; }
    return 1;
}
void settings_ui_button(int pb, int down, uint64_t ms) { snd_begin(); if (!switch_press(pb, down, ms, KEYS_GAMEPAD)) ui_button(pb, down, ms, 0); snd_end(down ? pb : -1, 0); }
void settings_ui_key(int pb, int down, uint64_t ms) { snd_begin(); if (!switch_press(pb, down, ms, KEYS_KEYBOARD)) ui_button(pb, down, ms, 1); snd_end(down ? pb : -1, 0); }
void settings_ui_from_pad(void) {
    ctrlui_input(KEYS_GAMEPAD);
    g_pg_keys = g_fp_keys = 0;
}
void settings_ui_menu_button(uint64_t ms) { if (g_open && upd_held()) return; snd_begin(); if (g_open && g_rm) settings_ui_back(ms); else settings_ui_close(); snd_end(-1, 0); }
/* owner 12-20: Android's Back (and the overlay's menu handle) goes one level up, as the menu's B: a Yes / No window or pop-up closes, the
 * rows go back to the categories, the remap page back to the menu, then the menu closes. Not a pad press: Auto's look stays */
void settings_ui_back(uint64_t ms) {
    if (!g_open) return;
    snd_begin();
    ui_button(PB_B, 1, ms, 0);
    ui_button(PB_B, 0, ms, 0);
    snd_end(-1, 0);
}

static void press_repeat(uint64_t ms);
static void fp_repeat(int pb) { g_fp_rep = ++g_fp_rep_n; fp_press(pb); g_fp_rep = 0; }
void settings_ui_update(uint64_t ms) {
    g_rm_now = ms;
    if (!g_open) return;
    pg_poll();
    if (g_rm_wait && ms - g_rm_since > 5000) { g_rm_wait = 0; snprintf(g_rm_msg, sizeof g_rm_msg, "No button pressed: unchanged."); }
    v2_x_clock(ms);
    press_repeat(ms);
    static int no_rep = -1;  /* TEST FFD_TEST_NO_REPEAT: scripted presses on a slow software render (4K Xvfb) never auto-repeat */
    if (no_rep < 0) no_rep = test_getenv("FFD_TEST_NO_REPEAT") != NULL;
    for (int b = 0; b < PB_COUNT && !no_rep; b++)  /* (held: a direction, and LB / RB in the bestiary) */
        if (g_held[b] && ms >= g_next_repeat[b]) {
            /* a stall (a slow fullscreen switch) can hold back the key-up event: do not repeat for the time we were away */
            if (ms - g_next_repeat[b] > 250) { g_next_repeat[b] = ms + 400; continue; }
            g_next_repeat[b] = ms + 90;
            g_ui_inputs++;
            snd_begin();
            g_repeats = 1;
            if (g_fp) fp_repeat(b); else if (g_pg) pg_press(b); else press(b);
            g_repeats = 0;
            snd_end(b, 1);
        }
}

static const int *g_tab_rect_ext(int g);

void settings_ui_pointer_reset(void) { g_last_x = g_last_y = -1; }

/* M 12-23: a release is a tap only on the thing that was pressed, and close to the press (a swipe from the categories ended on AP and set it to 1.5x). What was
 * pressed is noted with its place then: the list may glide on while the finger is down (settings_menu.inc), the tap still means that row */
static int v2_hit(float x, float y, int at[4]);
static int g_v2_cf_open(void);
static void press_arrow(float x, float y);
static int fp_arrow(float x, float y, int *row);
static int rm_at(float x, float y);
static int pointer_hit(float x, float y, int at[4]) {  /* what is under the point: a number for each thing, < 0 nothing; at: its place (untouched when it cannot move) */
    if (g_fp) return fp_at(x, y);
    if (g_pg == PG_LOOK) return look_hit(x, y);
    if (g_pg == PG_CUST) return cust_hit(x, y);
    if (g_pg) return g_pg_x < 0 ? -1 : bp_at(x - g_pg_x, y - g_pg_y);
    if (g_rm) return rm_at(x, y);
    return v2_on() ? v2_hit(x, y, at) : -1;
}
void settings_ui_pointer_press(float x, float y, int down) {
    g_ui_inputs++;
    if (g_open && down) ctrlui_input_pointer();  /* (Auto: touch / mouse, see settings_ui_button) */
    if (g_open && down && upd_held()) { g_press.on = 0; return; }
    if (g_open && g_pg == PG_MAP) { g_press.on = 0; if (down) map_touch(0, x, y); return; }
    if (g_open && g_pg == PG_BEASTS) { g_press.on = 0; if (down) beasts_touch(0, x, y); return; }
    if (g_open && g_pg == PG_NEWS) { g_press.on = 0; if (down) news_touch(0, x, y); return; }
    if (g_open && g_pg == PG_JOBS) { g_press.on = 0; if (down) jobpage_touch(0, x, y); return; }
    if (g_open && v2_on() && !g_rm && !g_fp) v2_pointer_press(x, y, down);
    if (g_open && down) { g_press.on = 1; g_press.x = x; g_press.y = y; memset(g_press.at, 0, sizeof g_press.at); g_press.hit = pointer_hit(x, y, g_press.at); press_arrow(x, y); }
}
/* M 12-23: an arrow held with a finger or the mouse steps on like a held direction of the pad; the release after that is no tap */
static void press_arrow(float x, float y) {
    g_press.dir = 0; g_press.cx = x; g_press.cy = y;
    if (g_fp && (g_press.dir = fp_arrow(x, y, &g_press.row))) { g_press.next = SDL_GetTicks() + 400; g_fp_rep_n = -1; }  /* (the press itself did nothing yet: the first step counts as one) */
    if (g_fp || g_pg || g_rm || !v2_on() || g_v2_cf_open()) return;
    for (int r = 0; r < R_COUNT; r++) {
        if (!value_row(r) || r == R_VOLUME && g_press.hit >= 1500 || row_off(r) || !inside(g_row_rect[r], x, y)) continue;
        g_press.dir = inside(g_left_rect[r], x, y) ? -1 : inside(g_right_rect[r], x, y) ? 1 : 0;
        g_press.row = r; g_press.next = SDL_GetTicks() + 400;
        return;
    }
}
static void press_repeat(uint64_t ms) {
    if (!g_press.on || !g_press.dir || ms < g_press.next) return;
    if (g_fp) {
        int row;
        if (fp_arrow(g_press.cx, g_press.cy, &row) != g_press.dir || row != g_press.row) return;
        if (ms - g_press.next > 250) { g_press.next = ms + 400; return; }
        g_press.next = ms + 90; g_press.hit = -3;
        g_ui_inputs++;
        snd_begin();
        g_fp_focus = row;
        fp_repeat(g_press.dir < 0 ? PB_LEFT : PB_RIGHT);
        snd_end(PB_RIGHT, 1);
        return;
    }
    if (!inside(g_press.dir < 0 ? g_left_rect[g_press.row] : g_right_rect[g_press.row], g_press.cx, g_press.cy)) return;
    if (ms - g_press.next > 250) { g_press.next = ms + 400; return; }  /* (a stall, as below) */
    g_press.next = ms + 90; g_press.hit = -3;
    g_ui_inputs++;
    snd_begin();
    if (g_sel != g_press.row) select_row(g_press.row);
    change(g_press.dir);
    snd_end(PB_RIGHT, 1);
}
static int pointer_tap(float x, float *y) {  /* this release is a tap; y: moved to where the pressed row is now */
    const float near = (float)(g_pix_h < g_pix_w ? g_pix_h : g_pix_w) * .045f;  /* a finger rolls a little: about 3 mm on a handheld */
    const int on = g_press.on;
    g_press.on = 0;
    if (!on || g_press.hit == -3 || fabsf(x - g_press.x) > near || fabsf(*y - g_press.y) > near) return 0;
    int now[4] = {0, 0, 0, 0};
    if (g_press.at[2] <= 0) return pointer_hit(x, *y, now) == g_press.hit;
    if (!inside(g_press.at, x, *y)) return 0;
    if (pointer_hit(x, *y, now) == g_press.hit) return 1;
    const int r = g_press.hit;  /* (a row: its number) */
    if (r < 0 || r >= R_COUNT || g_row_rect[r][2] <= 0) return 0;
    *y = (float)g_row_rect[r][1] + (float)g_row_rect[r][3] / 2;
    return 1;
}
static void v2_pointer_end(void);
static void ui_pointer(float x, float y, int click);
void settings_ui_pointer(float x, float y, int click) {  /* a pointer passing over a row is silent, a click or tap that does something is not */
    if (click) snd_begin();
    ui_pointer(x, y, click);
    if (click) snd_end(-2, 0);
}
/* the mouse wheel and a trackpad's two fingers (owner 12-23): the hand one row on for a notch, like Up / Down; what a trackpad sends in fine steps is gathered
 * first. Nothing is ever changed or answered by it. The look stays as it is */
static void wheel_step(int d, float x, float y) {
    const int pb = d < 0 ? PB_UP : PB_DOWN;
    if (g_fp) { if (!g_fp_type && g_fp_focus + d >= 0 && g_fp_focus + d < g_fp_nb) fp_press(pb); }
    else if (g_pg == PG_LOOK) { if (g_pg_focus + d >= 0 && g_pg_focus + d < LOOK_BUTTONS) g_pg_focus += d; }
    else if (g_pg == PG_BEASTS) beastpage_wheel(d, x, y);
    else if (g_pg == PG_NEWS) news_wheel(d);
    else if (g_pg == PG_JOBS) jobpage_wheel(d);
    else if (g_pg == PG_CUST) { const int was = g_pg_focus; cust_focus(was + d); if (g_pg_focus != was + d) cust_focus(was); }  /* (no way round with the wheel) */
    else if (g_pg) {
        const bp_page_t *p = g_pg == PG_FLOW || g_pg == PG_UPD ? fl_page() : &g_pgp;
        if (p && g_pg_focus + d >= 0 && g_pg_focus + d < p->nbtn) pg_press(pb);
    }
    else if (g_rm) { if (!g_rm_wait && g_rm_sel + d >= 0 && g_rm_sel + d < RMR_ROWS) rm_press(pb); }
    else if (v2_on()) v2_wheel(d, x);
}
void settings_ui_wheel(float x, float y, float dy, uint64_t ms) {
    static float sum;
    static uint64_t last, fine;
    if (!g_open || g_press.on || dy == 0 || g_pg == PG_MAP) return;  /* (the map has nothing for a wheel) */
    if (ms - last > 300 || (sum > 0) != (dy > 0)) sum = 0;  /* a new movement */
    last = ms;
    if (dy != rintf(dy)) fine = ms;
#ifdef __APPLE__  /* a notch turned fast comes as one event of several lines; a trackpad's as a tenth of its points: 80 points are a step, so that a swipe with its run-out is some rows, not a page */
    sum += fine && ms - fine < 500 ? dy / 8 : dy > 0 ? 1.0f : -1.0f;
#else
    sum += dy;
#endif
    int n = (int)(sum > 0 ? floorf(sum + .001f) : ceilf(sum - .001f));
    if (!n) return;
    sum -= (float)n;
    if (n > 4) n = 4; else if (n < -4) n = -4;
    g_ui_inputs++;
    snd_begin();
    for (int i = 0; i < (n < 0 ? -n : n); i++) wheel_step(n > 0 ? -1 : 1, x, y);
    snd_end(n > 0 ? PB_UP : PB_DOWN, 0);
}
static void ui_pointer(float x, float y, int click) {
    if (!g_open) return;
    g_press.cx = x; g_press.cy = y;
    if (click) g_ui_inputs++;  /* a move alone: the touch layout's key sees what it changes (a held button, the row under a mouse) */
    /* the first position after opening or a window change is only noted: a resize moves the pointer relative to the
     * window without the user touching the mouse */
    int moved = g_last_x >= 0 && (x != g_last_x || y != g_last_y);
    g_last_x = x;
    g_last_y = y;
    if (!click && !moved) return;
    if (click && upd_held()) { g_press.on = 0; return; }
    if (g_pg == PG_BEASTS) { beasts_touch(click ? 2 : 1, x, y); return; }
    if (g_pg == PG_JOBS) {
#ifndef __ANDROID__
        g_pg_keys = 1;
#endif
        if (jobpage_touch(click ? 2 : 1, x, y)) jobs_leave();
        return;
    }
    if (g_pg == PG_NEWS) {
#ifndef __ANDROID__
        g_pg_keys = 1;
#endif
        if (news_touch(click ? 2 : 1, x, y)) news_leave();
        return;
    }
    if (g_pg == PG_MAP) {
#ifndef __ANDROID__
        g_pg_keys = 1;
#endif
        map_touch(click ? 2 : 1, x, y);
        return;
    }
    if (click && !pointer_tap(x, &y)) { v2_pointer_end(); return; }
    if (!click && g_press.on && (g_fp || g_pg || g_rm || !v2_on() || !v2t_on())) return;  /* down and moving: nothing is chosen on the way (the touch layout has its slider) */
    g_fp_keys = 2;  /* (also for a page this click opens) */
    if (g_fp) {
        if (g_fp_type) { if (click) textbox_click(x, y); return; }
        if (g_fp_more) { if (click) g_fp_more = 0; return; }
        int b = fp_at(x, y);
        if (b >= 0) { g_fp_focus = b; if (click) fp_click(b); }
        return;
    }
#ifndef __ANDROID__
    g_pg_keys = 1;
#endif
    if (g_pg == PG_LOOK) { look_pointer(x, y, click); return; }
    if (g_pg == PG_CUST) { cust_pointer(x, y, click); return; }
    if (g_pg) {
        int b = g_pg == PG_RUN || g_pg_pick || g_pg_x < 0 ? -1 : bp_at(x - g_pg_x, y - g_pg_y);
        if (click) {  /* a download's Cancel comes where "Update" was: the second half of a double click there is no Cancel */
            static uint64_t last;
            const uint64_t now = SDL_GetTicks(), since = now - last;
            last = now;
            if ((g_pg == PG_FLOW || g_pg == PG_UPD) && !fl_page() && since < 600) return;
        }
        if (b == BP_AT_MORE) { if (click) pg_press(PB_X); }
        else if (b >= 0) { g_pg_focus = b; if (click) pg_press(PB_A); }
        return;
    }
    if (click && SDL_getenv("FFD_LOG_TOUCH")) rt_log("settings_ui: click %.0f %.0f, panel %d %d %d %d\n", x, y, (int)g_px, (int)g_py, (int)g_pw, (int)g_ph);
    if (g_rm) { rm_pointer(x, y, click); return; }
    if (v2_on()) { v2_pointer(x, y, click); return; }
    if (click)
        for (int g = 0; g < NGROUPS; g++) if (inside(g_tab_rect_ext(g), x, y)) { g_tab = g; g_tab = (g_tab + NGROUPS - 1) % NGROUPS; tab_step(1); return; }
    for (int r = 0; r < R_COUNT; r++) {
        if (!row_visible(r) || !inside(g_row_rect[r], x, y)) continue;
        select_row(r);
        if (!click) return;
        if (r == R_DATADIR && !(value_row(r) && (inside(g_left_rect[r], x, y) || inside(g_right_rect[r], x, y)))) { dd_activate(); return; }
        if (r == R_RESTORE && !inside(g_left_rect[r], x, y) && !inside(g_right_rect[r], x, y)) { bk_activate(); return; }
        if (r == R_CUSTRM && !inside(g_left_rect[r], x, y) && !inside(g_right_rect[r], x, y)) { rm_activate(); return; }
        if (value_row(r) && inside(g_left_rect[r], x, y)) change(-1);
        else if (!value_row(r) || x >= g_left_rect[r][0]) change(1);  /* the value or its > arrow; action rows anywhere */
        return;
    }
    if (click && (x < g_px || y < g_py || x >= g_px + g_pw || y >= g_py + g_ph)) settings_ui_close();  /* outside */
}

/* ------------------------------------------------------------------ drawing */
static const char *const k_pxcat_names[PXC_COUNT] = {"", "Towns, dungeons, world map", "Characters", "Party in battle", "Monsters", "Battle backgrounds",
                                                     "Magic effects", "Chapter titles", "Menu portraits", "Icons", "Damage numbers"};
static int talk_index(int v, int n) { return v < 0 || v >= n ? 1 : v; }  /* (the settings file is read with tags: this is only for a value from elsewhere) */
static const char *row_label(int r) {
    if (r == R_UPD) return "Look for updates";
    if (r == R_UPDNOW) return "Look now";
    if (r == R_UPDPAGE) return "Open the GitHub page";
    if (r == R_UPDNEWS) return "What's new in this version";
    if (r >= R_PXSRC0 && r <= R_PXSRC_LAST) return k_pxcat_names[r - R_PXSRC0 + 1];
    if (r == R_PXPRESET) return "Art pack";
    if (r == R_PXMISSING) return "Missing art";
    if (r == R_PXGRID) return "Pixel grid";
    if (r == R_PXZOOM) return "Field zoom in Pixel mode";
    if (r == R_PXPERFECT) return "Pixel-perfect display";
    if (r == R_PXCOLOURS) return "Colours";
    if (r == R_PXVARIANTS) return "Map variants";
    switch (r) {  /* owner 12-11: no two rows called "Scaling"; "Display" was the window mode */
        case R_MODE: return "Window mode";
        case R_SCALING: return "Picture size";
        case R_FILTER: return "Pixel filter";
        case R_UPSCALE: return "Art upscaler";
        case R_PIXEL: return "Pixel mode";
        case R_FONT: return "Font";
        case R_MSTYLE: return "Menu style";
        default: break;
    }
    switch (r) {
    case R_VER: return "Game version";
    case R_LANG: return "Language";
    case R_MODE: return "Display";
    case R_SIZE: return g_settings.window_mode == WM_EXCLUSIVE ? "Resolution" : g_settings.window_mode == WM_BORDERLESS ? "Screen size" : "Window size";
    case R_VSYNC: return "VSync";
    case R_LOWLAT: return "Low latency";
    case R_FPS: return "Frame rate";
    case R_VOLUME: return "Master volume";
    case R_PAUSE: return "Pause in background";
    case R_SOUNDS: return "Menu sounds";
    case R_RUNCODE: return "Show the run's code";
    case R_MUSRES: return "Music after battles";
    case R_FILTER: return "Scaling filter";
    case R_SS: return "Supersampling";
    case R_POST: return "Post-process";
    case R_WS: return "Widescreen";
    case R_SCALING: return "Scaling";
    case R_BWIDTH: return "Battle windows";
    case R_BPOS: return "Battle window position";
    case R_BSIZE: return "Battle window size";
    case R_DWIDTH: return "Dialog windows";
    case R_DPOS: return "Dialog window position";
    case R_DSIZE: return "Dialog window size";
    case R_MFACES: return "Menu portraits";
    case R_DFACES: return "Portraits in talks";
    case R_TNAME: return "Speaker's name";
    case R_TPLACE: return "Portrait place";
    case R_THEIGHT: return "Talk window height";
    case R_MTEXT: return "Text in talks";
    case R_FZOOM: return "Field zoom";
    case R_MMPLACE: return "Mini map place";
    case R_MMSIZE: return "Mini map size";
    case R_MMAREA: return "Mini map screen area";
    case R_BSTSHOW: return "Bestiary shows";
    case R_BSTNOTE: return "Bestiary notice";
    case R_BSTUNDO: return g_bst_failed == 2 ? "Could not bring it back (see the log)" : "Undo bestiary reset";
    case R_BSTRESET: return g_bst_armed ? "Empty the bestiary? Press again" : g_bst_failed == 1 ? "Could not empty the bestiary (see the log)" : "Reset bestiary";
    case R_TURNMARK: return "Active turn marker";
    case R_WINR: return "Menu colour: red";  /* owner 12-15: "Window" read as the PC window; these colour the in-game menus */
    case R_WING: return "Menu colour: green";
    case R_WINB: return "Menu colour: blue";
    case R_FF: return "Fast-forward speed";
    case R_FFMODE: return "Fast-forward mode";
    case R_MOTION: return "Motion smoothing";
    case R_CUI: return "Controller look";
    case R_GLYPH: return "Button icons";
    case R_UPSCALE: return "Upscale";
    case R_EXP: return "EXP rate";
    case R_GIL: return "Gil rate";
    case R_JP: return "AP rate";  /* BACKLOG #8 (B54): battles give AP (job levels), not JP */
    case R_DROPRATE: return "Drop rate";
    case R_STEALRATE: return "Steal rate";
    case R_ENC: return "Encounter rate";
    case R_BSPEED: return "Battle speed";
    case R_INVINCIBLE: return "Invincible";
    case R_DIFF: return "Difficulty";
    case R_FOLLOW: return "Enemies follow your level";
    case R_LVCAP: return "Level cap";
    case R_RUN: return "Always sprint";
    case R_SAVEANY: return "Save anywhere";
    case R_ANYJOB: return "Any job for any hero";
    case R_TOUCH: return "Touch controls";
    case R_TSIZE: return "Touch controls size";
    case R_TMOVE: return "Touch movement";
    case R_TBATTLE: return "Buttons in battle";
    case R_TMENUS: return "Buttons in menus";
    case R_DEADZONE: return "Stick dead zone";
    case R_REMAP: return "Remap buttons...";
    case R_WINRESET: return "Reset menu colour";
    case R_WINPOP: return "Menu colour...";
    case R_CHEATS: return "Cheats...";
    case R_JOBPTS: return "Job points...";
    case R_REFILL: case R_ADDGIL: {
        int k = r == R_REFILL ? 0 : 1;
        static const char *const what[2] = {"Refill HP / MP", "Add 10,000 Gil"};
        static char l[2][96];
        if (g_help_armed[k]) snprintf(l[k], sizeof l[k], "%s (cheat)? Press again", what[k]);
        else if (g_help_result[k] == 1) snprintf(l[k], sizeof l[k], "%s: done", what[k]);
        else if (g_help_result[k] == 0) snprintf(l[k], sizeof l[k], "%s: not now (only on the field)", what[k]);
        else if (g_help_result[k] < 0) snprintf(l[k], sizeof l[k], "%s: failed (see the log)", what[k]);
        else snprintf(l[k], sizeof l[k], "%s (cheat)", what[k]);
        return l[k];
    }
    case R_IMPORT: return "Import game files...";
    case R_SAVEIMP: return "Import save...";
    case R_SAVEEXP: return "Export save...";
    case R_CUSTIMP:
        return "Import custom assets (folder or zip)...";
    case R_CUSTRM: return g_cu_rm_armed ? "Remove the pixel art? Press again" : g_cu_rm_failed ? "Could not remove all of the pixel art (see the log)" : artsets_several() ? "Remove an art pack" : "Remove pixel art";
    case R_KEEPRM: return keep_label();
    case R_PXCUST: return "Customize...";
    case R_PXRM: return "Remove pixel art...";
    case R_PIXIMP: {
        pix_poll();
        if (af_running()) return "Importing the pixel art...";
        return "Import pixel art...";  /* owner 12-24: one name for the row and its window; it takes the i-mode downloads, art and fonts */
    }
    case R_SHORTCUT: return "Home-screen shortcut...";
    case R_FOLLY: return "Dimensional Rifts...";
    case R_TITLE: return "Return to title...";
    case R_TITLE_B: return "Return to title";
#ifdef __ANDROID__
    case R_LOGDIR: return "Save log file...";  /* the app's data folder is private: one text file, where the player chooses (poslog.c) */
#else
    case R_LOGDIR: return "Show log folder";
#endif
    case R_DATADIR: {
        static char l[200];
        int pct = 0, st = datadir_move_status(&pct, NULL, 0);
        if (st == DM_RUNNING) snprintf(l, sizeof l, "Moving the data folder... %d%%", pct);
        else if (st == DM_DONE) snprintf(l, sizeof l, "Data folder moved: press to close the game");
        else if (g_dd_n) snprintf(l, sizeof l, "Data folder");
        else {
            const char *p = datadir_root();
            size_t L = strlen(p);
            const char *t = L > 48 ? p + L - 45 : p;
            while (t > p && ((unsigned char)*t & 0xC0) == 0x80) t--;  /* Fable 1.11: start the tail on a UTF-8 character */
            snprintf(l, sizeof l, "Data folder: %s%s", L > 48 ? "..." : "", t);
        }
        return l;
    }
    case R_REMOVE: {
        static char l[96];
        snprintf(l, sizeof l, g_remove_armed ? "Remove %s's game files? Press again" : g_remove_failed ? "Could not remove all %s game files (see the log)"
                 : "Remove %s game files", datadir_version_name((ffd_ver_t)other_version()));
        return l;
    }
    case R_RESTORE: return g_bk_staged > 0 ? "Backup staged: it loads at the next start" : g_bk_staged < 0 ? "Could not stage the backup (see the log)"
                           : g_bk_armed ? "Restore this backup? Press again" : "Restore a save backup";
    case R_BACK: return "Back to the game";
    default: return g_quit_armed ? "Quit the game? Press again to quit" : "Quit the game";
    }
}

static const char *const k_fzoom_words[FZ_COUNT] = {"Off", "1.25x", "1.5x"};
static void row_value(int r, char *out, size_t n) {
    if (r == R_UPD) { snprintf(out, n, "%s", up_looks() ? "On" : "Off"); return; }
    if (r == R_PXMISSING) { snprintf(out, n, "%s", g_settings.pix_missing ? "Half size" : V2_HD " as is"); return; }
    if (r == R_PXGRID) { snprintf(out, n, "%s", g_settings.pix_smooth ? "Smooth" : "Sharp"); return; }
    if (r == R_PXZOOM) { snprintf(out, n, "%s", k_fzoom_words[g_settings.pix_zoom]); return; }
    if (r == R_PXPERFECT) { snprintf(out, n, "%s", g_settings.pix_perfect ? "On" : "Off"); return; }
    if (r == R_PXCOLOURS) { snprintf(out, n, "%s", g_settings.pix_c120 ? V2_HD " colours" : "i-mode"); return; }
    if (r == R_PXVARIANTS) { snprintf(out, n, "%s", g_settings.pix_novariants ? "Off" : "On"); return; }
    if (r == R_CUSTRM) { const char *id = rmset_id(); snprintf(out, n, "%s", *id ? artset_name(id) : "All of it"); return; }
    if (r >= R_PXSRC0 && r <= R_PXSRC_LAST) { snprintf(out, n, "%s", src_name(src_now(r - R_PXSRC0 + 1))); return; }
    switch (r) {
    case R_VER: snprintf(out, n, "%s", datadir_version_name((ffd_ver_t)g_version)); break;
    case R_RESTORE:
        if (!g_bk_n) { snprintf(out, n, "none yet"); break; }
        if (g_bk[g_bk_sel].play_s >= 3600)
            snprintf(out, n, "%s  (%dh %02dm played)", g_bk[g_bk_sel].when, g_bk[g_bk_sel].play_s / 3600, g_bk[g_bk_sel].play_s / 60 % 60);
        else if (g_bk[g_bk_sel].play_s >= 0) snprintf(out, n, "%s  (%dm played)", g_bk[g_bk_sel].when, g_bk[g_bk_sel].play_s / 60);
        else snprintf(out, n, "%s", g_bk[g_bk_sel].when);
        break;
    case R_DATADIR: snprintf(out, n, "%s%s", g_dd_labels[g_dd_sel], strcmp(g_dd_paths[g_dd_sel], datadir_root()) ? "  (A: move here)" : "  (in use)"); break;
    case R_LANG:
        if (g_settings.language < 0) snprintf(out, n, "Auto (%s)", k_lang_names[settings_lang_index(settings_os_language())]);
        else snprintf(out, n, "%s", k_lang_names[settings_lang_index(g_settings.language)]);
        break;
    case R_MODE:
#ifdef __APPLE__
        snprintf(out, n, "%s", g_settings.window_mode == WM_WINDOWED ? "Window" : "Fullscreen");
#else
        snprintf(out, n, "%s", g_settings.window_mode == WM_WINDOWED ? "Window" : g_settings.window_mode == WM_BORDERLESS
                                   ? "Fullscreen (borderless)" : "Fullscreen (exclusive)");
#endif
        break;
    case R_SIZE: {
        /* owner finding 21: with Pixel-perfect the game is drawn at a whole-number scale k = floor(min(W / 640, H / 384)) of the drawable
         * size, so its 640 x 384 picture is 640k x 384k (more of the scene fills the rest); when that is not the window's own fit size the
         * row says chosen -> picture size (owner's option A; kept, owner 12-17) */
        /* Fable N10 / owner 12-15: in borderless fullscreen the row is the screen the game is drawn on (the desktop, the drawable size),
         * not the saved window size, with the same pixel-perfect note; windowed and exclusive show their own size */
        int bl = g_settings.window_mode == WM_BORDERLESS && g_pix_w > 0 && g_pix_h > 0;
        int sw = bl ? g_pix_w : g_settings.width, sh = bl ? g_pix_h : g_settings.height;
        int k = 0, adj = 0;
        if (settings_scaling(&g_settings) == SC_PIXEL && g_pix_w > 0 && g_pix_h > 0) {
            k = g_pix_w / 640 < g_pix_h / 384 ? g_pix_w / 640 : g_pix_h / 384;
            adj = k < 2 || (g_pix_w != 640 * k && g_pix_h != 384 * k);
        }
        if (!adj) snprintf(out, n, "%d x %d", sw, sh);
        else if (k < 2) snprintf(out, n, "%d x %d (too small for pixel perfect)", sw, sh);
        else {
            /* drawable pixels -> the row's units (a window: window units, pixels / the window's pixel density; fullscreen: pixels). 12-17 (M, Mac):
             * the factor was the SAVED width / the drawable width, so a window that is not its saved size (fitted to a smaller display, maximised,
             * resized with the menu open) showed a wrong picture size: 1920 x 1080 chosen, drawn at 3x in a smaller window, "-> 1280 x 768" */
            float d = g_host.pixel_density ? g_host.pixel_density() : 0, r = d > 0 ? 1.0f / d : (float)g_settings.width / (float)g_pix_w;
            if (g_settings.window_mode != WM_WINDOWED) r = 1.0f;
            snprintf(out, n, "%d x %d \xe2\x86\x92 %d x %d (adjusted for pixel perfect)", sw, sh,
                     (int)lroundf(640.0f * k * r), (int)lroundf(384.0f * k * r));
        }
        break; }
    case R_VSYNC: snprintf(out, n, "%s", g_settings.vsync ? "On" : "Off"); break;
    case R_FPS: {
        float hz = g_host.display_hz ? g_host.display_hz() : 0;
        if (g_settings.frame_rate) snprintf(out, n, "%d", g_settings.frame_rate);
        else if (hz > 1) snprintf(out, n, "Display rate (%d Hz)", (int)(hz + 0.5f));
        else snprintf(out, n, "Display rate");
        break; }
    case R_LOWLAT: snprintf(out, n, "%s", gl1_low_latency_available() == 0 ? "Not available" : g_settings.low_latency ? "On" : "Off"); break;
    case R_VOLUME: snprintf(out, n, "%d%%", g_settings.volume); break;
    case R_PAUSE: snprintf(out, n, "%s", g_settings.pause_unfocused ? "On" : "Off"); break;
    case R_RUNCODE: snprintf(out, n, "%s", g_settings.run_code ? "On" : "Off"); break;
    case R_SOUNDS: snprintf(out, n, "%s", g_settings.menu_sounds ? "On" : "Off"); break;
    case R_MUSRES: snprintf(out, n, "%s", g_settings.music_resume ? "Continue" : "Restart"); break;
    case R_FILTER: { static const char *v[3] = {"Original", "Sharp", "Nearest"}; snprintf(out, n, "%s", v[g_settings.filter]); break; }
    case R_SS: snprintf(out, n, "%s", g_settings.supersample == 2 ? "2x" : "Off"); break;
    case R_POST: { static const char *v[3] = {"Off", "CRT-lite", "Sharp pixels"}; snprintf(out, n, "%s", v[g_settings.post]); break; }
    case R_WS: { static const char *v[WS_COUNT] = {"Off", "16:9", "21:9", "Fit window"}; snprintf(out, n, "%s", v[g_settings.widescreen]); break; }
    case R_SCALING: snprintf(out, n, "%s", settings_scaling(&g_settings) == SC_PIXEL ? "Pixel-perfect" : "Fit"); break;  /* (the size in use: Pixel mode's own switch may set it, the row is greyed then and its help says so; "Pixel-perfect (pixel mode)" was too long for the value's place) */
    case R_BWIDTH: snprintf(out, n, "%s", g_settings.battle_full ? "Full" : "Compact"); break;
    case R_BPOS: snprintf(out, n, "%s", g_settings.battle_lower ? "Lower" : "Standard"); break;
    case R_BSIZE: snprintf(out, n, "%s", g_settings.battle_large ? "Large" : "Standard"); break;
    case R_DWIDTH: snprintf(out, n, "%s", g_settings.dialog_full ? "Full" : "Compact"); break;
    case R_DPOS: snprintf(out, n, "%s", g_settings.dialog_lower ? "Lower" : "Standard"); break;
    case R_DSIZE: snprintf(out, n, "%s", g_settings.dialog_large ? "Large" : "Standard"); break;
    case R_MFACES: snprintf(out, n, "%s", g_settings.menu_portraits == PT_HD ? "HD art" : g_settings.menu_portraits ? "Pixel art" : "Sprites"); break;
    case R_DFACES: { static const char *const v[TALK_FACES] = {"Off", "Small", "Medium", "Large"}; snprintf(out, n, "%s", v[talk_index(g_settings.dialog_portraits, TALK_FACES)]); break; }
    case R_TNAME: snprintf(out, n, "%s", g_settings.talk_inside ? "Inside" : "Own box"); break;
    case R_TPLACE: snprintf(out, n, "%s", g_settings.talk_outside ? "Outside" : "Inside"); break;
    case R_THEIGHT: { static const char *const v[TALK_HEIGHTS] = {"Low", "Middle", "High"}; snprintf(out, n, "%s", v[talk_index(g_settings.talk_height, TALK_HEIGHTS)]); break; }
    case R_MTEXT: { static const char *const v[TT_SPEEDS] = {"Instant", "Slow", "Normal", "Fast"}; snprintf(out, n, "%s", v[g_settings.message_text > 0 && g_settings.message_text < TT_SPEEDS ? g_settings.message_text : 0]); break; }
    case R_MMPLACE: { static const char *const v[MM_PLACES] = {"Standard", "Top left", "Top right", "Bottom left", "Bottom right"}; snprintf(out, n, "%s", v[mm_drawn(g_settings.mini_map_place, mm_touch())]); break; }
    case R_MMSIZE: snprintf(out, n, "%d%%", g_settings.mini_map_size); break;
    case R_MMAREA: snprintf(out, n, "%s", g_settings.mini_map_area == MM_AREA_4_3 ? "4:3" : g_settings.mini_map_area == MM_AREA_FULL ? "Full width" : "16:9"); break;
    case R_BSTSHOW: { static const char *const v[BST_SHOWS] = {"Defeated", "Met", "Met + story", "All"}; snprintf(out, n, "%s", v[bst_show()]); break; }
    case R_BSTNOTE: snprintf(out, n, "%s", g_settings.bestiary_notice ? "On" : "Off"); break;
    case R_TURNMARK: snprintf(out, n, "%s", g_settings.turn_marker == 1 ? "Above head" : g_settings.turn_marker == 0 ? "Side" : "Auto"); break;
    case R_WINR: case R_WING: case R_WINB: snprintf(out, n, "%d", g_settings.window_color >> (r == R_WINR ? 10 : r == R_WING ? 5 : 0) & 31); break;
    case R_FZOOM: snprintf(out, n, settings_pixel_zoom(&g_settings) ? "%s (pixel mode)" : "%s", k_fzoom_words[settings_field_zoom(&g_settings)]); break;
    case R_PIXEL: snprintf(out, n, "%s", !pix_available() ? "Not added yet" : g_settings.pixel_mode ? "On" : "Off"); break;
    case R_FONT: snprintf(out, n, "%s", g_settings.font_custom ? "Custom" : "Game"); break;  /* live (W 12-20) */
    case R_PXPRESET: { const char *w[ARTSETS_MAX + 3]; int k = art_list(w); snprintf(out, n, "%s", art_word(w, k, art_now(w, k))); break; }
    case R_MSTYLE: { static const char *const nm[3] = {V2_HD, "i-mode thin", "i-mode thick"};  /* live (W 12-20) */
        snprintf(out, n, "%s", nm[g_settings.menu_style % 3]); break; }
    case R_FF: snprintf(out, n, "%dx", g_settings.ff_speed); break;
    case R_FFMODE: snprintf(out, n, "%s", g_settings.ff_mode ? "Toggle" : "Hold"); break;
    case R_MOTION: snprintf(out, n, "%s", g_settings.motion_smoothing ? "On" : "Off"); break;
    case R_EXP: settings_rate_text(game_rules()->exp, out, (int)n); break;
    case R_GIL: settings_rate_text(game_rules()->gil, out, (int)n); break;
    case R_JP: settings_rate_text(game_rules()->ap, out, (int)n); break;
    case R_DROPRATE: settings_rate_text(game_rules()->drops, out, (int)n); break;
    case R_STEALRATE: settings_rate_text(game_rules()->steals, out, (int)n); break;
    case R_ENC: settings_rate_text(game_rules()->encounters, out, (int)n); break;
    case R_BSPEED: settings_rate_text(game_rules()->battle_speed, out, (int)n); break;
    case R_INVINCIBLE: snprintf(out, n, "%s", game_rules()->invincible ? "On" : "Off"); break;
    case R_DIFF: { static const char *const v[3] = {"Easy", "Normal", "Hard"}; snprintf(out, n, "%s", v[game_rules()->difficulty]); break; }
    case R_LVCAP: snprintf(out, n, "LV %d", game_rules()->level_cap); break;
    case R_RUN: snprintf(out, n, "%s", game_rules()->always_run ? "On" : "Off"); break;
    case R_FOLLOW: snprintf(out, n, "%s", game_rules()->follow ? "On" : "Off"); break;
    case R_SAVEANY: snprintf(out, n, "%s", game_rules()->save_anywhere ? "On" : "Off"); break;
    case R_ANYJOB: snprintf(out, n, "%s", game_rules()->any_job ? "On" : "Off"); break;
    case R_TOUCH: { static const char *v[3] = {"Off", "Auto", "Always"}; snprintf(out, n, "%s", v[g_settings.touch_controls]); break; }
    case R_TSIZE: snprintf(out, n, "%d %%", g_settings.touch_size); break;
    case R_TMOVE: snprintf(out, n, "%s", g_settings.touch_dpad ? "D-pad" : "Stick"); break;
    case R_TBATTLE: snprintf(out, n, "%s", g_settings.touch_battle ? "All" : "Auto"); break;
    case R_TMENUS: snprintf(out, n, "%s", g_settings.touch_menus ? "All" : "Auto"); break;
    case R_DEADZONE: snprintf(out, n, "%d %%", remap_deadzone_pct); break;

    case R_CUI: { static const char *v[3] = {"Off", "Auto", "On"}; snprintf(out, n, "%s", v[g_settings.controller_ui]); break; }
    case R_GLYPH: { static const char *v[BG_COUNT] = {"Auto", "Xbox", "PlayStation", "Nintendo", "Keyboard"}; snprintf(out, n, "%s", v[g_settings.button_glyphs]); break; }
    case R_UPSCALE: { static const char *v[UP_COUNT] = {"Off", "Scale2x", "Scale3x", "xBR 4x", "xBRZ 3x", "xBRZ 4x"}; snprintf(out, n, "%s", v[g_settings.upscale]); break; }
    default: out[0] = 0; break;
    }
}

static const char *row_help(int r) {
    if (r == R_UPD) return "Looks on GitHub for a new version once a day, when the game starts.";
    if (r == R_UPDNOW) return up_looks() ? "Looks on GitHub for a new version right now." : "Looks on GitHub for a new version right now, only this one time.";
    if (r == R_UPDPAGE) return "Opens the page with all versions in your browser.";
    if (r == R_UPDNEWS) { static char t[100]; snprintf(t, sizeof t, "The whole list of what is new in version %s. No internet needed.", datadir_app_version()); return t; }
    { const char *o = row_off(r); if (o) return o; }  /* greyed: why, and what turns it on */
    if (r == R_PXMISSING) return pinv_missing_help(-1);
    if (r == R_PXGRID) return "Sharp: with Motion smoothing, characters move in whole pixel-art pixels, so they never sit half a pixel off the map. Smooth: every in-between step.";
    if (r == R_PXZOOM) return "Shows more of the map while Pixel mode is on. Off keeps every pixel the same size.";
    if (r == R_PXPERFECT) return gl1_pixel_pending() ? "The open message keeps its size: the change shows when it closes."
                                 : "On: every pixel is the same size, so the art looks sharp and even. You also see more of the game around the edges. Off: Pixel Mode uses the Picture size from Display.";
    if (r == R_PXCOLOURS) return fs_colours_made() ? "i-mode: the 2010 colours. HD Redrawn colours: the pixel art recoloured to the HD Redrawn colours where the two games differ (the black mage's robe turns blue)."
                                                        : "HD Redrawn colours needs the pixel art imported again (Import pixel art): the import makes the recoloured pictures.";
    if (r == R_PXVARIANTS) return "Your map sheets made for one map only (custom/variants). Off: those maps use the shared sheet. From the next map.";
    if (r >= R_PXSRC0 && r <= R_PXSRC_LAST)
        return src_help(r - R_PXSRC0 + 1);
    switch (r) {
    case R_VER: return "The version chosen here starts next time. One save is shared by both versions.";
    case R_LANG: if (g_host.lang_live)  /* W 12-20: live at a quiet moment */
                     return settings_language() == LANG_ES ? "Spanish translation by joseas. The text changes at once; in a battle, a message or an event, once it ends."
                                                           : "The text changes at once; in a battle, a message or an event, once it ends. Names already shown change when they are shown again.";
                 return settings_language() == LANG_ES ? "Spanish translation by joseas. The language applies after a restart."
                                                       : "The game reads the language when it starts: a change applies after a restart.";
    case R_MODE:
#ifdef __APPLE__
        return "F11 or the green window button also switches between window and fullscreen.";
#else
        return "F11 or Alt+Enter also switches between window and fullscreen.";
#endif
    case R_SIZE:
        return g_settings.window_mode == WM_EXCLUSIVE ? "The display's resolution in exclusive fullscreen."
             : g_settings.window_mode == WM_BORDERLESS ? "Borderless fullscreen draws on the whole desktop. The window size is set in a window."
                                                       : "You can also drag the window's edges.";
    case R_VSYNC: return "Off may tear. The Frame rate setting still counts.";
    case R_FPS: {
        static char h[200];
        const int fr = g_settings.frame_rate, held = g_host.held_hz ? (int)(g_host.held_hz() + 0.5f) : 0, top = held ? held : fps_max();
        if (held && fr > held + 1) { snprintf(h, sizeof h, "Your screen stays at %d Hz right now: you see %d pictures per second.", held, held); return h; }
        if (top && fr > top + 1) { snprintf(h, sizeof h, "Too fast for your %d Hz screen: you see %d pictures per second.", top, top); return h; }
        if (top && fr && g_host.rate_every && !fps_even(fr)) {  /* the pictures stay for a changing number of refreshes: what is even instead */
            int l[RATE_LIST_MAX], n = fps_list(l), k;
            k = snprintf(h, sizeof h, held ? "Uneven: your screen stays at %d Hz right now. Even: " : "Uneven on your %d Hz screen. Even: ", top);
            for (int i = 0; i < n; i++) if (l[i] && l[i] != fr && l[i] <= top + 1 && fps_even(l[i])) k += snprintf(h + k, sizeof h - (size_t)k, "%s%d", h[k - 2] == ':' ? "" : ", ", l[i]);
            snprintf(h + k, sizeof h - (size_t)k, "%sDisplay rate.", h[k - 2] == ':' ? "" : " or ");
            return h;
        }
        if (fr == 30) return "Pictures per second. 30 saves battery and keeps your device cooler. Motion smoothing adds nothing here.";
        return "Pictures per second. The game runs 30 steps a second; motion smoothing fills the frames between."; }
    case R_LOWLAT: return gl1_low_latency_available() == 0 ? "This display has no Mailbox mode: pictures are shown as with VSync."
#ifdef __ANDROID__
                                                           : "Shows each picture sooner (Mailbox mode); may stutter on some devices. Off by default here.";
#else
                                                           : "Shows each picture sooner with VSync on (Mailbox mode). Applies at once.";
#endif
    case R_VOLUME: return "All of the game's sound. Music and sound effect volumes are in the game's own Config menu.";
    case R_PAUSE: return "Pause the game and its sound while another window has the focus." PAUSE_MIN;
    case R_RUNCODE: return "The run's code, small in the corner while you play.";
    case R_SOUNDS: return "On: a sound when you move, choose or go back. Off: silent.";
    case R_MUSRES: return "Continue: after a battle the area's music goes on from where it was. Restart: it starts over, as in the original game.";
    case R_FILTER: return g_settings.pixel_mode && pix_available() ? "Original = the game's smoothing; Sharp = crisp, even pixels; Nearest = hard pixels. With Pixel mode on, the pixel art stays sharp in Original and Sharp; Nearest makes its pixels hard. The HD Redrawn art follows all three."
                                                         : "Original = the game's smoothing; Sharp = crisp, even pixels; Nearest = hard pixels.";
    case R_SS: return "2x draws the picture at twice the size and averages it down: smoother edges, more GPU work.";
    case R_POST: return "CRT-lite adds scanlines; Sharp pixels draws the game at 640x384 and scales it up crisply.";
    case R_WS: return "A wider picture on the field, world map, menus and battles.";
    case R_BWIDTH: return "Compact: the battle windows keep Fit's layout, centred. Full: they reach the screen edges. Only changes something with Pixel-perfect and Size Standard.";
    case R_BPOS: return "Lower: the battle windows sit closer to the bottom edge. Only changes the Controller look's battle windows.";
    case R_BSIZE: return "Large: the battle windows about as big as with Fit, with a margin (the battle stays pixel-perfect). Only changes something with Pixel-perfect where Fit is larger.";
    case R_DWIDTH: return dlg_help("Compact: the message window keeps Fit's width, centred. Full: it reaches the screen edges. Only changes something with Pixel-perfect and Size Standard. An open message changes at once.");
    case R_DPOS: return "Lower: a message at the bottom sits closer to the bottom edge. Messages at the top stay.";
    case R_DSIZE: return dlg_help("Large: the message window about as big as with Fit, with a margin (the game stays pixel-perfect). Only changes something with Pixel-perfect where Fit is larger. An open message changes at once.");
    case R_MFACES: return "Pick how the heroes look in the menus. This only works with the controller look.";
    case R_DFACES: return "When someone talks, you can see their face. Pick how big the face is, or turn it off.";
    case R_TNAME: return "Pick where the speaker's name goes: in its own box above the window, or inside the window.";
    case R_TPLACE: return "Pick where the face goes: inside the window, or past the left side of it.";
    case R_THEIGHT: return "Pick how tall the window is when someone talks. This only works when the name is inside the window.";
    case R_MTEXT: return "Pick how the words appear when someone talks: all at once, or one letter at a time.";
    case R_SCALING: return gl1_pixel_pending() ? "The open message keeps its size: the change shows when it closes."
                                               : "Pixel-perfect: whole-number scale, more of the game around the edges. Needs 1280x768 or larger.";
    case R_WINRESET: return "Back to the classic blue (7, 10, 25).";
    case R_WINPOP: return "The colour of the game's menus and this settings menu in the controller look: red, green and blue sliders, as the classic games' Config.";
    case R_JOBPTS: return "Change how many job points you get and how high job levels can go without them. Choose if jobs lose levels or abilities when you take points back.";
    case R_CHEATS: return "Refill HP / MP and add 10,000 Gil. Only on the field, with no event, menu or battle running.";
    case R_WINR: case R_WING: case R_WINB: return "The colour of the game's menus and this settings menu in the controller look (red, green and blue, 0 to 31 each; 7, 10, 25 is the classic blue).";
    case R_MMPLACE: return mm_touch() ? "Where the mini map is on the world map. The lower corners need a controller: your thumbs are there." : "Where the mini map is on the world map: the usual place, or a corner you pick.";
    case R_MMSIZE: return "How big the mini map is on the world map.";
    case R_MMAREA: return "How far out the mini map is: closer to the middle, the usual place, or at the edge of a very wide screen.";
    case R_BSTSHOW: return "Which monsters your bestiary shows. White names count for you, gray ones are only shown. Changing this never changes your list.";
    case R_BSTUNDO: return "Brings back what a reset took: the monsters, the counts and your own marks. What came since stays.";
    case R_BSTNOTE: return "On: after a battle, a line at the top tells you which monsters are new in your bestiary. Off: no line.";
    case R_BSTRESET: return bst_in_run() ? "Forgets the monsters you met in this Rift. Your other bestiary stays. You can undo it." : "Forgets all the monsters you met, for all your saves. It asks first, and you can undo it.";
    case R_TURNMARK: return "A small arrow shows whose turn it is in battle. Auto: above the head with a controller, at the side with touch. "
                             "Side: left of the member, as in the original. Above head: it points down, as in older Final Fantasy games.";
    case R_FZOOM: return "Shows more of towns, dungeons and the world map around you. Menus, battles and buttons keep their size.";
    case R_PIXEL: return pix_available() ? "Shows the game in classic pixel art: the art you added. What it doesn't have stays HD."
                                         : "Shows the game in classic pixel art. Get the art first, with \"Import pixel art\" on this page.";
#ifdef __ANDROID__
    case R_FFMODE: return "Hold: fast-forward while the button is held. Toggle: each press turns fast-forward on or off (Tab, the right "
                           "trigger, the touch FF button). Opening this menu turns it off.";
    case R_FF: return "Hold the gamepad's right trigger to fast-forward; the sound is muted meanwhile.";
#else
    case R_FFMODE: return "Hold: fast-forward while Tab or the right trigger is held. Toggle: each press turns fast-forward on or off. Opening this menu turns it off.";
    case R_FF: return "Hold Tab or the gamepad's right trigger to fast-forward; the sound is muted meanwhile.";
#endif
    case R_MOTION: return "Smooth movement on the map and in battles, up to your Frame rate (the game steps at 30); one step of display lag.";
    case R_CUI: return "Gamepad and keyboard look: button prompts, no touch buttons. Auto follows the last input. Applies at once.";
    case R_GLYPH: return "Which button icons the controller look shows: Auto follows the last used device.";
    case R_UPSCALE: return g_settings.pixel_mode && pix_available() ? "Smooths pixel art: characters, monsters, icons, map tiles, the title logo. With Pixel mode on it smooths only the HD Redrawn art left in the picture; the pixel art stays sharp."
                                                          : "Smooths pixel art: characters, monsters, icons, map tiles, the title logo. Applies at once.";
    case R_BSPEED: return "Battles run faster all the time (the field is unchanged). 1x = the original game.";
    case R_INVINCIBLE: return "The party takes no HP damage. Not in battles where losing continues the story.";
    case R_DIFF: return "Easy: enemies have 0.75x HP and deal half damage. Hard: 1.5x HP, 1.5x damage. Normal = the original game. "
                        "From the next battle; not in battles where losing continues the story.";
    case R_FOLLOW: return "Enemies get stronger or weaker with your party's level. EXP, Gil and items stay the same. Best changed outside a battle.";
    case R_LVCAP: return g_settings.level_cap == 255
        ? "Party members can level up to 255 and max HP / MP rise past 9999 / 999; past about 200 the 255 stat cap limits the gain. "
          "99 = the original game. A lower cap keeps the EXP."
        : "Party members can level up to this level, with the LV90-99 growth past 99; max HP / MP can pass 9999 / 999. 99 = the original game. "
          "A lower cap keeps the EXP.";
    case R_TOUCH: return "An on-screen gamepad over the game. Auto: shown until a gamepad is used, back at the next touch. Hold its menu button (three lines) "
                         "for opacity, vibration and moving the buttons.";
    case R_TSIZE: return "The size of the on-screen gamepad.";
    case R_TMENUS: return "Which on-screen buttons stay in the menus. Auto: only the ones you need. All: A, B, X and Y stay on every page.";
    case R_TBATTLE: return "Which on-screen buttons stay in a battle. Auto: the ones you need, you tap the rest. All: every button, and the battle has the controller look.";
    case R_TMOVE: return "What the on-screen gamepad moves with. Stick: an analog stick. D-pad: four direction buttons; slide your thumb "
                         "between two for a diagonal.";
    case R_DEADZONE: return "How far the stick must move before it counts (walking, and the stick as a d-pad in menus). 25 % is the default.";
#ifdef __ANDROID__  /* (owner 12-24: only what exists there; More info, settings_more.inc, says the same) */
    case R_REMAP: return "Choose the gamepad button and the keyboard keys of every action. Actions named Walking or Battle count only there. The gamepad's Back button always opens this menu.";
#else
    case R_REMAP: return "Choose the gamepad button and the keyboard keys of every action. Actions named Walking or Battle count only there. F1 and the gamepad's Back button always open this menu.";
#endif
    case R_SAVEANY: return "Save anywhere and continue from the same spot. Not in battles, during talks, or on a chocobo, ship or airship.";
    case R_ANYJOB: return "Cheat: the Warriors of Light can take the Dark jobs, and the other way round. Turn it off and save before you use the save in another version.";
    case R_RUN: return "Off: hold B, the left trigger or Shift to walk twice as fast on the field and the world map (not on the chocobo "
                       "or the airship). On: always walk that fast.";
    case R_REFILL: return "Cheat: every party member's HP and MP to full (KO'd members are not revived). Only on the field, with no event, "
                          "menu or battle running. Press twice.";
    case R_ADDGIL: return "Cheat: adds 10,000 Gil (up to 9,999,999). Only on the field, with no event, menu or battle running. Press twice.";
    case R_ENC: return "The chance of a random battle per step: 2x about halves the steps between battles. Off = none; story battles and bosses always happen. While walking, a click on the right stick turns them off and on.";
    case R_JP: return "AP: the job level progress each battle gives. At most 999 a battle, before bonuses. Applies from the next battle. 1x = the original game, Off = none.";
    case R_DROPRATE: return "How often monsters drop an item. One monster still drops only one. 1x = the original game.";
    case R_STEALRATE: return "How often Steal and Mug get an item. You can steal only one item from each monster. 1x = the original game.";
    case R_EXP: case R_GIL: return "Battle rewards only; applies from the next battle. 1x = the original game, Off = none.";
    case R_SAVEIMP: return g_save_msg[0] ? g_save_msg : "Choose a save.bin (or a .zip with one inside), e.g. from an older install or another device. It replaces the "
                                                          "save at the next start; the current save is kept as a backup.";
    case R_FONT: return "Custom: the game's text in the font you imported. Characters it lacks use the game's font.";
    case R_MSTYLE: return "The menu windows, hand and arrows from your imported art: HD Redrawn, i-mode thin (eight blue bands, 3 px frame) or i-mode thick (6 px frame). With Pixel mode on.";
    case R_PXPRESET: return art_help();
    case R_PXCUST: return "Mix it your way: choose HD or pixel art for towns, characters, monsters and more.";
    case R_PXRM: return "Takes the pixel art you added out again. The game and your saves stay.";
#ifdef __ANDROID__
    case R_CUSTIMP: return "Choose the folder with your pictures and font, or a .zip file (an art pack with Inventory.csv, or PNGs named like the game's textures). They are copied into the data folder.";
#else
    case R_CUSTIMP:
#ifdef __APPLE__  /* M 12-18: the Mac's picker takes a folder or a .zip (mac_pick.m); the SDL picker elsewhere takes files only */
        return "Choose the folder or a .zip with your pictures and fonts (an art pack with Inventory.csv, or PNGs named like "
               "the game's textures). They are copied into the data folder.";
#else
        return "Choose a .zip, or any file in the folder with your pictures and fonts (an art pack with Inventory.csv, or PNGs named like "
               "the game's textures). They are copied into the data folder.";
#endif
#endif
    case R_CUSTRM: if (artsets_several()) {
            const char *id = rmset_id();
            if (!strcmp(id, PXSET_OWN)) return "Deletes the pictures and the font you added yourself. The art you had chosen before comes back. The other packs stay.";
            return !strcmp(id, PXSET_FIRST) ? "Deletes this art pack from the data folder, with its font, menu styles and map variants. The other packs stay."
                   : *id ? "Deletes this art pack from the data folder. The other packs stay. Kinds that used it go back to the art that is left."
                         : "Deletes every art pack and the i-mode art, with the font, menu styles and map variants. The files you imported them from stay.";
        }
        return "Deletes all the pixel art you imported from the data folder: the pictures, fonts, menu styles and map variants. "
                          "The game and your saves stay. Import pixel art brings it back.";
    case R_KEEPRM: return "Deletes the copy of the files you added last, kept so that a later version can improve the i-mode art by itself. Your pixel art stays. Without the copy, a later version asks for the files again.";
    case R_PIXIMP:  /* two help lines at most (M 12-19: the longer text was cut off with "..."; these fill ~90% / ~84%) */
#ifndef __ANDROID__  /* owner 12-19: one import for the i-mode downloads and your own art and font */
#ifdef __APPLE__
        return "Choose a folder or a .zip: old phone game files, art (PNGs named like the game's textures, or a folder with Inventory.csv), fonts, "
               "or all. Copied to the data folder.";
#else
        return "Choose a .zip, or a file in its folder: old phone game files, art (PNGs named like the game's textures, or a folder with Inventory.csv), "
               "fonts, or all. Copied to the data folder.";
#endif
#endif
#ifdef __ANDROID__
        return "Choose a folder or a .zip: old phone game files, art (PNGs named like the game's textures, or a folder with Inventory.csv), fonts, "
               "or all. Copied to the data folder.";
#endif
        pix_poll(); return g_pix_line[0] ? g_pix_line : "Choose the folder with your Final Fantasy Legends (i-mode) downloads (the chapter folders with their .sp files). "
                                                         "Its art is converted into the data folder for Pixel mode.";
    case R_SAVEEXP: return g_save_msg[0] ? g_save_msg : "Write a copy of your save (save.bin) to a place you choose, e.g. before uninstalling or to move it to another device.";
    case R_TITLE: case R_TITLE_B: return datadir_run_info() ? "Go back to the title screen of your run. What you haven't saved is lost." : "Go back to the title screen. What you haven't saved is lost.";
    case R_FOLLY: return datadir_run_info() ? "You are playing a run: its code, your jobs so far, and leaving it." :
                         "Play the game in a new way. A run has its own saves; your normal saves are not touched.";
#ifdef __ANDROID__
    case R_LOGDIR: return g_log_state == 1 ? "Saved. Send the file when you report a problem." : g_log_state == 3 ? "The log file could not be saved there. Try another place." :
                          "Saves the logs of this run, the run before and the last crashed run as one text file, where you choose. Send it when you report a problem.";
#else
    case R_LOGDIR: return "Opens the folder with this run's log (last-run.txt), the one before (previous-run.txt) and the last crashed run (last-crash.txt): send them when you report a problem.";
#endif
    case R_SHORTCUT: return g_shortcut_state == 1 ? "Confirm in the system dialog: the shortcut starts this app with the game's own icon."
                          : g_shortcut_state == 2 ? "This launcher does not offer pinned shortcuts."
                          : "Adds a home-screen shortcut with the game's own icon (from your imported files). The app's icon stays as it is.";
#ifdef __ANDROID__
    case R_IMPORT: return "Add the other version of the game from your Google Play files (choose all its files at once), or one .apks file.";
#else
    case R_IMPORT: return "Add the other version of the game from your Google Play files: a folder, or one .apks file.";
#endif
    case R_DATADIR: {
        static char h[1600];
        char msg[1400];
        int st = datadir_move_status(NULL, msg, sizeof msg);
        if (st == DM_FAILED) snprintf(h, sizeof h, "Not moved: %s", msg);
        else if (st == DM_DONE) snprintf(h, sizeof h, "The data folder is now %s. Start the game again to use it.", msg);
        else if (datadir_env_override()) snprintf(h, sizeof h, "FFD_DATA_DIR sets the data folder: %s", datadir_root());
        else if (datadir_missing()[0]) snprintf(h, sizeof h, "This run uses the default folder: %s is not available.", datadir_missing());
#ifdef __ANDROID__
        else snprintf(h, sizeof h, "Saves, settings, game files. Uninstalling deletes them; import/save.bin brings a save back.");
#else
        else snprintf(h, sizeof h, "Saves, settings, game files. Pick an empty folder (or make one): all is copied, checked, then removed "
                      "here. A folder that already holds game data is used as it is.");
#endif
        return h;
    }
    case R_REMOVE: return "Deletes that version's unpacked files (about 210 MB). Its saves stay; Import game files brings it back.";
    case R_RESTORE: return "A copy of the save is kept at every start (the last 10). The chosen one replaces the save at the next start; "
                           "the current save is kept as save.bin.before-import.";
    case R_BACK: return "Settings are saved when this menu closes.";
    default: return "Unsaved progress is lost.";
    }
}

/* owner 12-20 (ORCH): the new menu's help explains the highlighted value. The text for the row's current value, from the row help's own
 * sentences; NULL = the row's help (its help is not about values: language, sizes, rates, ...) */
/* issue #18: an import from before 12-20 made no menu / save-list faces (pix2010_portraits writes portraits.txt beside the ones it makes);
 * looked at again at most every 60 calls (the touch layout reads the help every frame) */
static int portraits_missing(void) {
    static int miss = -1, age;
    if (miss >= 0 && age++ < 60) return miss;
    age = 0;
    char p[1400];
    SDL_PathInfo pi;
    int have = 0;
    if (pix2010_ready()) { snprintf(p, sizeof p, "%s/portraits.txt", pix2010_dir()); have |= SDL_GetPathInfo(p, &pi); }
    if (custom_ready()) { snprintf(p, sizeof p, "%s/art/portraits.txt", custom_dir()); have |= SDL_GetPathInfo(p, &pi); }
    else if (custom_any()) have = 1;  /* (every further set's import makes them) */
    return miss = (pix2010_ready() || custom_ready()) && !have;
}
/* an i-mode import by an older converter (issue #19: the women's jobs on the men's sheets; B149: KO poses cut off); same rhythm as
 * portraits_missing */
static int conversion_old(void) {
    static int miss = -1, age;
    if (miss >= 0 && age++ < 60) return miss;
    age = 0;
    return miss = pix2010_ready() && pix2010_converter() < PIX2010_CONVERTER;
}
static const char *row_value_help(int r) {
    const settings_t *S = &g_settings;
    if (row_off(r)) return NULL;  /* greyed: row_help says why */
    if (r == R_PXSRC0 + PXC_FIELDCHR - 1 && S->pix_src[PXC_FIELDCHR] != PXS_ORIG && portraits_missing())
        return "Pixel art: on the field, in battle, in the menus and on the save list. For the menu and save-list faces, import the pixel art again.";
    if (r == R_PXSRC0 + PXC_FIELDCHR - 1 && S->pix_src[PXC_FIELDCHR] != PXS_ORIG && conversion_old())
        return "Pixel art: on the field, in battle, in the menus and on the save list. Import the pixel art again for the newest fixes (fallen characters in full).";
    if (r >= R_PXSRC0 && r <= R_PXSRC_LAST) return src_help(r - R_PXSRC0 + 1);
    switch (r) {
    case R_PXMISSING: return pinv_missing_help(S->pix_missing);
    case R_PXGRID: return S->pix_smooth ? "Smooth: with Motion smoothing, characters move through every in-between step."
                                        : "Sharp: with Motion smoothing, characters move in whole pixel-art pixels, so they never sit half a pixel off the map.";
    case R_PXCOLOURS: if (!fs_colours_made()) return NULL;
        return S->pix_c120 ? "HD Redrawn colours: the pixel art recoloured to the HD Redrawn colours where the two games differ (the black mage's robe turns blue, the red sea brown). Shapes stay."
                           : "i-mode: the pixel art in its own 2010 colours.";
    case R_PXPERFECT: if (gl1_pixel_pending()) return NULL;
        switch (px_no_diff()) {  /* for both values: what the switch does at this window, from the two real sizes (M, a 1280x960 screen: Fit is a whole 2 there) */
        case 3: return "Picture size in Display is Pixel-perfect already: this changes nothing now.";
        case 2: return k_like_fit;
        case 1: return "Makes no difference at this window size: every pixel already has the same size.";
        }
        return S->pix_perfect ? "On: every pixel is the same size, so the art looks sharp and even. You also see more of the game around the edges."
                              : "Off: Pixel Mode uses the Picture size from Display.";
    case R_PXZOOM: return S->pix_zoom ? "Shows more of the map around you. The pixels get a bit smaller and uneven."
                                      : "Off: the map at its normal size. Every pixel has the same size.";
    case R_PXVARIANTS: return S->pix_novariants ? "Off: maps with sheets of their own (custom/variants) use the shared sheet. From the next map."
                                                : "On: map sheets made for one map only (custom/variants) are used on that map. From the next map.";
    case R_PXPRESET: return art_help();
    case R_PIXEL: return !pix_available() ? NULL : S->pixel_mode ? "On: the game is in classic pixel art. What your art doesn't have stays HD." : "Off: HD, the game's own look.";
    case R_FONT: return S->font_custom ? "Custom: the game's text in the font you imported. Characters it lacks use the game's font." : "Game: the game's own font.";
    case R_MSTYLE: return S->menu_style == 1 ? "i-mode thin: the menu windows, hand and arrows from your imported art, eight blue bands and a 3 px frame. With Pixel mode on."
                        : S->menu_style == 2 ? "i-mode thick: the menu windows, hand and arrows from your imported art with a 6 px frame. With Pixel mode on."
                                             : "HD Redrawn: the game's own menu windows, hand and arrows. The i-mode styles from your art need Pixel mode.";
    case R_VSYNC: return S->vsync ? "On: each picture waits for the display, so it never tears." : "Off: pictures may tear. The Frame rate setting still counts.";
    case R_LOWLAT: if (gl1_low_latency_available() == 0) return NULL;
#ifdef __ANDROID__
        return S->low_latency ? "On: shows each picture sooner (Mailbox mode); may stutter on some devices." : "Off: the usual presentation (the default here).";
#else
        return S->low_latency ? "On: shows each picture sooner with VSync on (Mailbox mode). Applies at once." : "Off: the usual VSync presentation, a little more delay. Applies at once.";
#endif
    case R_PAUSE: return S->pause_unfocused ? "On: the game and its sound pause while another window has the focus." PAUSE_MIN : "Off: the game keeps running while another window has the focus." PAUSE_MIN;
    case R_MUSRES: return S->music_resume ? "Continue: after a battle the area's music goes on from where it was." : "Restart: after a battle the area's music starts over, as in the original game.";
    case R_FILTER:
        if (S->pixel_mode && pix_available())  /* owner 12-20: what the filter still changes with Pixel mode on */
            return S->filter == 2 ? "Nearest: hard pixels, the pixel art too. The HD Redrawn art left in the picture follows the filter as well."
                                  : S->filter == 1 ? "Sharp: crisp, even pixels. With Pixel mode on, the pixel art looks the same in Original and Sharp; only the HD Redrawn art changes."
                                                   : "Original: the game's smoothing. With Pixel mode on, the pixel art stays sharp (as with Sharp); only the HD Redrawn art is smoothed.";
        return S->filter == 1 ? "Sharp: crisp, even pixels." : S->filter == 2 ? "Nearest: hard pixels." : "Original: the game's smoothing.";
    case R_SS: return S->supersample == 2 ? "2x: draws the picture at twice the size and averages it down: smoother edges, more GPU work." : "Off: the picture is drawn at the window's size.";
    case R_POST: return S->post == 1 ? "CRT-lite: scanlines and a faint colour mask over the picture." : S->post == 2 ? "Sharp pixels: the game is drawn at 640x384 and scaled up crisply."
                                                                                : "Off: the picture as the game draws it.";
    case R_WS: return S->widescreen == WS_OFF ? "Off: the original picture, with bars at the sides."
                    : S->widescreen == 1 ? "16:9: a wider picture on the field, world map, menus and battles."
                    : S->widescreen == 2 ? "21:9: an even wider picture on the field, world map, menus and battles."
                                         : "Fit window: the picture as wide as the window, on the field, world map, menus and battles.";
    case R_SCALING: if (gl1_pixel_pending()) return NULL;
        return settings_scaling(S) == SC_PIXEL ? "Pixel-perfect: whole-number scale, more of the game around the edges. Needs 1280x768 or larger." : "Fit: the picture as large as the window allows.";
    case R_FZOOM: if (settings_pixel_zoom(S)) return NULL;
        return S->field_zoom ? "Shows more of towns, dungeons and the world map around you. Menus, battles and buttons keep their size." : "Off: the field at the game's own size.";
    case R_BWIDTH: return S->battle_full ? "Full: the battle windows reach the screen edges. Only changes something with Pixel-perfect and Size Standard."
                                         : "Compact: the battle windows keep Fit's layout, centred.";
    case R_BPOS: return S->battle_lower ? "Lower: the battle windows sit closer to the bottom edge. Only changes the Controller look's battle windows."
                                        : "Standard: the battle windows where the game puts them.";
    case R_BSIZE: return S->battle_large ? "Large: the battle windows about as big as with Fit, with a margin (the battle stays pixel-perfect). Only changes something with Pixel-perfect where Fit is larger."
                                         : "Standard: the battle windows at the game's own size.";
    case R_DWIDTH: return S->dialog_full ? dlg_help("Full: the message window reaches the screen edges. Only changes something with Pixel-perfect and Size Standard. An open message changes at once.")
                                         : dlg_help("Compact: the message window keeps Fit's width, centred. An open message changes at once.");
    case R_DPOS: return S->dialog_lower ? "Lower: a message at the bottom sits closer to the bottom edge. Messages at the top stay." : "Standard: messages where the game puts them.";
    case R_DSIZE: return S->dialog_large ? dlg_help("Large: the message window about as big as with Fit, with a margin (the game stays pixel-perfect). Only changes something with Pixel-perfect where Fit is larger. An open message changes at once.")
                                         : dlg_help("Standard: the message window at the game's own size. An open message changes at once.");
    case R_MFACES: return S->menu_portraits == PT_SPRITES ? "Sprites: You see the game's small sprites in the menus." : S->menu_portraits == PT_HD ? "HD art: You see the heroes' faces in smooth, detailed art." :
                          portraits_small_there() ? "Pixel art: You see the heroes' faces in pixel art." : "Your art pack doesn't have the pixel portraits yet. Until you get the new one, you'll see the HD art.";
    case R_DFACES: {
        static const char *const v[TALK_FACES] = {"Off: You don't see a face when someone talks.", "Small: The face fits inside the window.", "Medium: The face is a little taller than the window.", "Large: The face is a lot taller than the window."};
        return v[talk_index(S->dialog_portraits, TALK_FACES)]; }
    case R_TNAME: return S->talk_inside ? "Inside: The name is the first line inside the window." : "Own box: The name has its own small box above the window.";
    case R_TPLACE: return S->talk_outside ? "Outside: The face sticks out past the left side of the window." : "Inside: The face is inside the window.";
    case R_THEIGHT: {
        static const char *const v[TALK_HEIGHTS] = {"Low: The window is short and the lines are close together. You can see more of the game.", "Middle: The lines have the normal space between them.", "High: The window is tall, with extra space around the text."};
        return v[talk_index(S->talk_height, TALK_HEIGHTS)]; }
    case R_MTEXT: {
        static const char *const v[TT_SPEEDS] = {"Instant: When someone talks, you see all the words at once.", "Slow: The words appear slowly, one letter at a time.", "Normal: The words appear one letter at a time.", "Fast: The words appear quickly, one letter at a time."};
        return v[S->message_text > 0 && S->message_text < TT_SPEEDS ? S->message_text : 0]; }
    case R_MMPLACE: {
        static const char *const v[MM_PLACES] = {"Standard: the mini map is where the game puts it.", "Top left: the mini map is in the upper left corner.", "Top right: the mini map is in the upper right corner.",
                                                 "Bottom left: the mini map is in the lower left corner.", "Bottom right: the mini map is in the lower right corner."};
        if (mm_touch() && mm_bottom(S->mini_map_place)) return "Your lower corner comes back when you play with a controller. With touch controls your thumbs are there.";
        return v[mm_drawn(S->mini_map_place, 0)]; }
    case R_MMSIZE: return S->mini_map_size == 100 ? "100%: the usual size." : S->mini_map_size < 100 ? "Smaller: you see more of the world around it." : "Bigger: the mini map is easier to read.";
    case R_MMAREA:
        if (S->mini_map_area == MM_AREA_FULL) return g_pix_w * 9 > g_pix_h * 16 + 16 ? "Full width: the mini map is at the edge of your screen." : "Full width: for very wide screens. On yours it looks like 16:9.";
        return S->mini_map_area == MM_AREA_4_3 ? "4:3: the mini map is closer to the middle." : "16:9: the usual place.";
    case R_BSTSHOW: return S->bestiary_show == BST_SHOW_DEFEATED ? "Defeated: only the monsters you have beaten. The others are ???."
                         : S->bestiary_show == BST_SHOW_STORY ? bst_story_off() ? "Met + story: in this Rift the monsters are mixed up, so it works like Met." : "Met + story: also the monsters that this save's story proves you met."
                         : S->bestiary_show == BST_SHOW_ALL ? "All: every monster of the game. The ones you haven't met are gray. Here you can mark a monster as defeated yourself." : "Met: every monster you have met. The others are ???.";
    case R_BSTNOTE: return S->bestiary_notice ? "On: a line at the top after a battle, when a monster is new in your bestiary." : "Off: no line. Your bestiary still fills up.";
    case R_TURNMARK: return S->turn_marker == 1 ? "Above head: a small arrow points down at the member whose turn it is, as in older Final Fantasy games."
                          : S->turn_marker == 0 ? "Side: a small arrow stands left of the member whose turn it is, as in the original game."
                                                : "Auto: the arrow is above the head with a controller, and at the side with touch.";
    case R_MOTION: return S->motion_smoothing ? "On: smooth movement on the map and in battles, up to your Frame rate (the game steps at 30); one step of display lag."
                                              : "Off: everything moves in the game's own 30 steps a second.";
    case R_CUI: return S->controller_ui == 2 ? "On: the gamepad and keyboard look: button prompts, no touch buttons. Applies at once."
                     : S->controller_ui == 0 ? "Off: the game's own touch look. Applies at once."
                                             : "Auto: the gamepad and keyboard look follows the last input. Applies at once.";
    case R_GLYPH: return S->button_glyphs == 1 ? "Xbox: Xbox button icons." : S->button_glyphs == 2 ? "PlayStation: PlayStation button icons."
                       : S->button_glyphs == 3 ? "Nintendo: Nintendo button icons." : S->button_glyphs == 4 ? "Keyboard: the keyboard's keys."
                                               : "Auto: the button icons follow the last used device.";
    case R_INVINCIBLE: return S->invincible ? "On: the party takes no HP damage. Not in battles where losing continues the story." : "Off: the party takes damage as in the original game.";
    case R_DIFF: return S->difficulty == 0 ? "Easy: enemies have 0.75x HP and deal half damage. From the next battle; not in battles where losing continues the story."
                      : S->difficulty == 2 ? "Hard: enemies have 1.5x HP and deal 1.5x damage. From the next battle; not in battles where losing continues the story."
                                           : "Normal: the original game.";
    case R_FOLLOW: return S->enemies_follow ? "On: enemies get stronger or weaker with your party's level. EXP, Gil and items stay the same. Best changed outside a battle."
                                            : "Off: enemies are as strong as Difficulty says, whatever your level is. Best changed outside a battle.";
    case R_ANYJOB: return S->any_job ? "On: the Job page has a second list, the other side's jobs. Turn it off and save before you use this save in another version."
                                     : "Off: each side has its own jobs. A hero in a job of the other side becomes Jobless on the field.";
    case R_RUN: return S->always_run ? "On: always walk twice as fast on the field and the world map (not on the chocobo or the airship)."
                                     : "Off: hold B, the left trigger or Shift to walk twice as fast on the field and the world map (not on the chocobo or the airship).";
    case R_TOUCH: return S->touch_controls == 0 ? "Off: no on-screen gamepad."
                       : S->touch_controls == 2 ? "Always: the on-screen gamepad stays over the game. Hold its menu button (three lines) for opacity, vibration and moving the buttons."
                                                : "Auto: the on-screen gamepad is shown until a gamepad is used, and back at the next touch. Hold its menu button (three lines) for opacity, vibration and moving the buttons.";
    case R_FFMODE: return S->ff_mode ? "Toggle: each press turns fast-forward on or off. Opening this menu turns it off."
                                     : "Hold: fast-forward while the button is held.";
    case R_TMENUS: return S->touch_menus ? "All: A, B, X and Y stay on every menu page." : "Auto: only the on-screen buttons you need stay in the menus.";
    case R_TBATTLE: return S->touch_battle ? "All: every on-screen button stays in a battle. The battle has the controller look." : "Auto: in a battle only the on-screen buttons you need stay.";
    case R_TMOVE: return S->touch_dpad ? "D-pad: four direction buttons; slide your thumb between two for a diagonal." : "Stick: the on-screen gamepad moves with an analog stick.";
    default: return NULL;
    }
}

static void draw_row(int r, int y, int h, float s, int t, float big, int mx, int vx, int vw, int aw) {
    int sel = r == g_sel;
    if (sel) ov_fill(&g_cv, mx - (int)(10 * s), y, g_pw - 2 * mx + (int)(20 * s), h, 0xffa06a48u);
    if (sel) ov_outline(&g_cv, mx - (int)(10 * s), y, g_pw - 2 * mx + (int)(20 * s), h, t, 0xffe1f5faU);
    int ty = y + (h - ov_font_height(big)) / 2;
    uint32_t lc = (r == R_TITLE && g_title_armed) || (r == R_QUIT && g_quit_armed) || (r == R_REMOVE && g_remove_armed) || (r == R_RESTORE && g_bk_armed) || (r == R_REFILL && g_help_armed[0]) || (r == R_ADDGIL && g_help_armed[1]) ? 0x60d0ff : 0xffffff;
    ov_text(&g_cv, mx, ty, big, row_label(r), lc);
    int *rr = g_row_rect[r];
    rr[0] = g_px + mx - (int)(10 * s); rr[1] = g_py + y; rr[2] = g_pw - 2 * mx + (int)(20 * s); rr[3] = h;
    memset(g_left_rect[r], 0, sizeof g_left_rect[r]);
    memset(g_right_rect[r], 0, sizeof g_right_rect[r]);
    if (!value_row(r)) return;
    char v[96];
    row_value(r, v, sizeof v);
    int fixed = r == R_SIZE && g_settings.window_mode == WM_BORDERLESS;
    if (r == R_SIZE) {  /* TEST FFD_SETTINGS_LOG: the size row's text whenever it changes (the overlay text is not in --shot captures) */
        static char last[160];
        char cur[160];
        snprintf(cur, sizeof cur, "%s = %s%s (drawable %dx%d)", row_label(r), v, fixed ? " [fixed]" : "", g_pix_w, g_pix_h);
        if (test_getenv("FFD_SETTINGS_LOG") && strcmp(cur, last)) { snprintf(last, sizeof last, "%s", cur); rt_log("settings row: %s\n", cur); }
    }
    if (r == R_VOLUME || r == R_WINR || r == R_WING || r == R_WINB) {  /* a bar (window colour: in its component's colour) */
        int bx = vx + aw + (int)(10 * s), bw = vw - 2 * aw - (int)(110 * s), bh = (int)(12 * s), by = y + (h - bh) / 2;
        int num = r == R_VOLUME ? g_settings.volume : g_settings.window_color >> (r == R_WINR ? 10 : r == R_WING ? 5 : 0) & 31, den = r == R_VOLUME ? 100 : 31;
        uint32_t fc = r == R_WINR ? 0xff3838e8u : r == R_WING ? 0xff38c848u : r == R_WINB ? 0xffe87038u : 0xffe1f5faU;
        ov_fill(&g_cv, bx, by, bw, bh, 0xff5a3e30u);
        ov_fill(&g_cv, bx, by, bw * num / den, bh, fc);
        ov_text(&g_cv, bx + bw + (int)(14 * s), ty, big, v, 0xffffff);
    } else {
        float f = big;  /* finding 21: a long value (the size row's pixel-perfect note) steps down a size to stay between < and > */
        int w = ov_text_width(f, v), room = vw - 2 * aw - (int)(8 * s);
        if (w > room) { f = big * (float)room / (float)w; if (f < big * 0.6f) f = big * 0.6f; w = ov_text_width(f, v); }
        ov_text(&g_cv, vx + (vw - w) / 2, y + (h - ov_font_height(f)) / 2, f, v, fixed ? 0xb4b4b4 : 0xffffff);
    }
    uint32_t ac = fixed ? 0x5a5a5a : sel ? 0xffffff : 0xa0a0a0;  /* a fixed value (the screen size in borderless): dim arrows */
    ov_text(&g_cv, vx + (aw - ov_text_width(big, "<")) / 2, ty, big, "<", ac);
    ov_text(&g_cv, vx + vw - aw + (aw - ov_text_width(big, ">")) / 2, ty, big, ">", ac);
    int *lr = g_left_rect[r], *rt = g_right_rect[r];
    lr[0] = g_px + vx; lr[1] = g_py + y; lr[2] = aw; lr[3] = h;
    rt[0] = g_px + vx + vw - aw; rt[1] = g_py + y; rt[2] = aw; rt[3] = h;
}

static int g_tab_rect[8][4];
static const int *g_tab_rect_ext(int g) { return g_tab_rect[g]; }
/* draws the tab bar and the current tab's rows (+ Back / Quit at the foot); returns the y of the help line */
static int draw_grouped(float s, int t, float big, float small, int mx, int y0, int vx, int vw, int aw) {
    for (int r = 0; r < R_COUNT; r++) { memset(g_row_rect[r], 0, sizeof g_row_rect[r]); memset(g_left_rect[r], 0, sizeof g_left_rect[r]); memset(g_right_rect[r], 0, sizeof g_right_rect[r]); }
    int rh = (int)(30 * s), hh = (int)(30 * s), gap = (int)(10 * s);
    int bottom = g_ph - (int)(118 * s);           /* the help / note / controls lines below */
    int foot = bottom - 2 * rh - gap;             /* Back and Quit sit here, always visible */
    int listy = y0;
    {  /* the tab bar */
        int n = 0, tw, tx = mx - (int)(10 * s), bw = g_pw - 2 * mx + (int)(20 * s), th = (int)(36 * s);
        for (int g = 0; g < NGROUPS; g++) n += group_count(g) > 0;
        int glyphs = ctrlui_active(), gw = glyphs ? (int)(44 * s) : 0;
        tw = (bw - 2 * gw) / (n ? n : 1);
        int x = tx + gw, k = 0;
        memset(g_tab_rect, 0, sizeof g_tab_rect);
        for (int g = 0; g < NGROUPS; g++) {
            if (!group_count(g)) continue;
            int on = g == g_tab;
            ov_fill(&g_cv, x + (int)(2 * s), y0, tw - (int)(4 * s), th, on ? 0xffa06a48u : 0xff3c2a20u);
            if (on) ov_outline(&g_cv, x + (int)(2 * s), y0, tw - (int)(4 * s), th, t, 0xffe1f5faU);
            int w = ov_text_width(big, k_groups[g].name);
            ov_text(&g_cv, x + (tw - w) / 2, y0 + (th - ov_font_height(big)) / 2, big, k_groups[g].name, on ? 0xffffff : 0xb0b0b0);
            g_tab_rect[g][0] = g_px + x; g_tab_rect[g][1] = g_py + y0; g_tab_rect[g][2] = tw; g_tab_rect[g][3] = th;
            x += tw; k++;
        }
        if (glyphs) {
            int gh = (int)(26 * s), st = ctrlui_glyph_style();
            ov_glyph(&g_cv, tx + (gw - ov_glyph_width(gh, st, OVG_L)) / 2, y0 + (th - gh) / 2, gh, st, OVG_L);
            ov_glyph(&g_cv, tx + bw - gw + (gw - ov_glyph_width(gh, st, OVG_R)) / 2, y0 + (th - gh) / 2, gh, st, OVG_R);
        }
        listy = y0 + th + (int)(16 * s);
    }
    /* the list: headers (a) + rows, scrolled so that the selected row shows (a); Back / Quit at the foot */
    int items[48][2], ni = 0;  /* {kind 0 header / 1 row, id}: rows only now (the headers were layout A's) */
    for (int g = 0; g < NGROUPS; g++) {
        if (g != g_tab) continue;
        if (!group_count(g)) continue;
        for (int i = 0; k_groups[g].rows[i] >= 0; i++) if (row_visible(k_groups[g].rows[i])) { items[ni][0] = 1; items[ni++][1] = k_groups[g].rows[i]; }
    }
    int tot = 0, sely = 0, selh = 0;
    for (int i = 0; i < ni; i++) { int h = items[i][0] ? rh : hh; if (items[i][0] && items[i][1] == g_sel) { sely = tot; selh = h; } tot += h; }
    static int scroll;
    int avail = foot - gap - listy;
    if (tot <= avail) scroll = 0;
    else {
        if (sely - scroll < hh) scroll = sely - hh;                         /* keep the selected row (and its header) in view */
        if (sely + selh - scroll > avail) scroll = sely + selh - avail;
        if (scroll < 0) scroll = 0;
        if (scroll > tot - avail) scroll = tot - avail;
    }
    int y = listy - scroll;
    for (int i = 0; i < ni; i++) {
        int h = items[i][0] ? rh : hh;
        int fits = y >= listy && y + h <= listy + avail;
        if (fits && !items[i][0] && (i + 1 >= ni || y + h + rh > listy + avail)) fits = 0;  /* no header without its first row */
        if (fits) {
            if (items[i][0]) draw_row(items[i][1], y, h - (int)(4 * s), s, t, big, mx, vx, vw, aw);
            else {
                ov_text(&g_cv, mx, y + (int)(6 * s), small, k_groups[items[i][1]].name, 0x80c8ff);
                ov_fill(&g_cv, mx + ov_text_width(small, k_groups[items[i][1]].name) + (int)(10 * s), y + hh / 2 + (int)(2 * s),
                        g_pw - 2 * mx - ov_text_width(small, k_groups[items[i][1]].name) - (int)(10 * s), 1, 0xff806050u);
            }
        }
        y += h;
    }
    if (tot > avail) {  /* a thin scroll bar */
        int bx = g_pw - mx + (int)(14 * s), bh = avail * avail / tot, by = listy + (avail - bh) * scroll / (tot - avail);
        ov_fill(&g_cv, bx, listy, (int)(3 * s), avail, 0xff3c2a20u);
        ov_fill(&g_cv, bx, by, (int)(3 * s), bh, 0xffe1f5faU);
    }
    ov_fill(&g_cv, mx, foot - gap / 2, g_pw - 2 * mx, 1, 0xff806050u);
    draw_row(R_BACK, foot, rh - (int)(4 * s), s, t, big, mx, vx, vw, aw);
    draw_row(R_QUIT, foot + rh, rh - (int)(4 * s), s, t, big, mx, vx, vw, aw);
    return bottom + (int)(14 * s);
}
/* the remap page (rm_*): title row, a header, one row per action, Reset / Back in the foot slots; returns the y of the help line */
static void rm_cell(int x, int y, int w, int h, float big, int sel, const char *text, int glyph) {
    if (sel) ov_fill(&g_cv, x, y, w, h, g_rm_wait ? 0xff3080c0u : 0xffa06a48u);
    if (sel) ov_outline(&g_cv, x, y, w, h, 1, 0xffe1f5faU);
    if (glyph >= 0 && h >= 18) {  /* (smaller: its name is easier to read) */
        int gh = h - 6, st = ctrlui_glyph_style() == CTRLUI_KEYBOARD ? CTRLUI_XBOX : ctrlui_glyph_style();
        ov_glyph_raw(&g_cv, x + (w - ov_glyph_width(gh, st, glyph)) / 2, y + 3, gh, st, glyph);
        return;
    }
    const char *t = sel && g_rm_wait ? (g_rm_col < 2 ? "press a button..." : "press a key...") : text;
    ov_text(&g_cv, x + (w - ov_text_width(big, t)) / 2, y + (h - ov_font_height(big)) / 2, big, t, *text || (sel && g_rm_wait) ? 0xffffff : 0x808080);
}
static const char *rm_wait_text(void) {
    static char t[80];
    snprintf(t, sizeof t, "Waiting 5 s. F1 or %s on the gamepad cancels.", pad_label(SDL_GAMEPAD_BUTTON_BACK));
    return t;
}
/* one size for the whole table, the largest that keeps every name in its column (the player's own font may be wider: names touched and ran into each other) */
static float rm_fit(float z, const char *const *head, int first, int cw, float cell) {
    for (const float least = z * .55f; z > least; z -= .5f) {
        int wide = 0;
        for (int c = 0; c < 4; c++) wide |= ov_text_width(z, head[c]) > cw - cell;
        for (int a = g_rm_pg ? RM_BASE : 0; !wide && a < (g_rm_pg ? RM_COUNT : RM_BASE); a++) {
            wide = ov_text_width(z, remap_action_label(a)) > first;
            for (int k = 0; k < 2 && !wide; k++) wide = ov_text_width(z, remap_key_name(remap_key[a][k])) > cw - cell || ov_text_width(z, pad_label(k ? remap_pad2[a] : remap_pad[a])) > cw - cell;
        }
        if (!wide) break;
    }
    return z;
}
static int draw_remap(float s, int t, float big, float small, int mx, int y0) {
    (void)t;
    int rh = (int)(26 * s), gap = (int)(10 * s), bottom = g_ph - (int)(118 * s), foot = bottom - 2 * (int)(30 * s) - gap;
    int ax = mx, cw = (g_pw - 2 * mx - (int)(250 * s)) / 4, cx = mx + (int)(250 * s);
    static const char *const head[4] = {"Gamepad 1", "Gamepad 2", "Key 1", "Key 2"}, *const page[2] = {"Buttons", "Walking and battle"};
    big = rm_fit(big, head, (int)(242 * s), cw, 12 * s);
    if (small > big) small = big;
    for (int k = 0, x = ax; k < 2; k++) {  /* the two pages (LB / RB, a tap, or up and down over the end) */
        const int w = ov_text_width(big, page[k]) + (int)(24 * s), h = (int)(26 * s);
        g_rm_tab[k][0] = g_px + x; g_rm_tab[k][1] = g_py + y0; g_rm_tab[k][2] = w; g_rm_tab[k][3] = h;
        ov_fill(&g_cv, x, y0, w, h, k == g_rm_pg ? 0xffa06a48u : 0xff302018u);
        ov_text(&g_cv, x + (int)(12 * s), y0 + (h - ov_font_height(big)) / 2, big, page[k], k == g_rm_pg ? 0xffffff : 0xa0a0a0);
        x += w + (int)(8 * s);
    }
    y0 += (int)(32 * s);
    ov_text(&g_cv, ax, y0, small, "Action", 0x80c8ff);
    for (int c = 0; c < 4; c++) ov_text(&g_cv, cx + c * cw + (cw - ov_text_width(small, head[c])) / 2, y0, small, head[c], 0x80c8ff);
    int y = y0 + (int)(22 * s);
    if (rh * RM_BASE > foot - gap - y) rh = (foot - gap - y) / RM_BASE;
    g_rm_x0 = g_px + cx; g_rm_cw = cw;
    for (int a = g_rm_pg ? RM_BASE : 0; a < (g_rm_pg ? RM_COUNT : RM_BASE); a++, y += rh) {
        int sel = a == g_rm_sel;
        if (sel) ov_fill(&g_cv, mx - (int)(10 * s), y, g_pw - 2 * mx + (int)(20 * s), rh - 2, 0xff4a3428u);
        ov_text(&g_cv, ax, y + (rh - ov_font_height(big)) / 2, big, remap_action_label(a), 0xffffff);
        g_rm_hit[a][0] = g_px + mx - (int)(10 * s); g_rm_hit[a][1] = g_py + y; g_rm_hit[a][2] = g_pw - 2 * mx + (int)(20 * s); g_rm_hit[a][3] = rh;
        for (int k = 0; k < 2; k++) {
            const int b = k ? remap_pad2[a] : remap_pad[a];
            int g = remap_pad_ovg(b);
            if (g == OVG_DPAD_UD || g == OVG_DPAD_LR) g = -1;  /* the d-pad arms read better as words */
            char pn[32];
            snprintf(pn, sizeof pn, "%s", pad_label(b));
            rm_cell(cx + k * cw, y, cw - (int)(6 * s), rh - 2, big, sel && g_rm_col == k, pn, g_rm_wait && sel && g_rm_col == k ? -1 : g);
        }
        for (int k = 0; k < 2; k++) rm_cell(cx + (k + 2) * cw, y, cw - (int)(6 * s), rh - 2, big, sel && g_rm_col == k + 2, remap_key_name(remap_key[a][k]), -1);
    }
    ov_fill(&g_cv, mx, foot - gap / 2, g_pw - 2 * mx, 1, 0xff806050u);
    static const char *const footn[2] = {"Reset to defaults", "Back"};
    for (int k = 0; k < 2; k++) {
        int fy = foot + k * (int)(30 * s), sel = g_rm_sel == RMR_RESET + k, h = (int)(26 * s), *rc = g_rm_hit[RMR_RESET + k];
        rc[0] = g_px + mx - (int)(10 * s); rc[1] = g_py + fy; rc[2] = g_pw - 2 * mx + (int)(20 * s); rc[3] = (int)(30 * s);
        if (sel) ov_fill(&g_cv, mx - (int)(10 * s), fy, g_pw - 2 * mx + (int)(20 * s), h, 0xffa06a48u);
        ov_text(&g_cv, mx, fy + (h - ov_font_height(big)) / 2, big, footn[k], 0xffffff);
    }
    return bottom + (int)(14 * s);
}

static void settings_ui_draw_in(int win_w, int win_h);
void settings_ui_draw(int win_w, int win_h) {  /* owner 12-20: the menu's text in the imported font when Font = Custom (font.c font_menu) */
    if (!g_open || fp_direct_end()) return;
    font_menu = font_custom_on;
    bp_keys_mapped = 1;
    settings_ui_draw_in(win_w, win_h);
    bp_keys_mapped = 0;
    font_menu = 0;
    ui_log_state();
}
static void panel_draw(float s) {  /* the old panel (Remap) into g_cv; after ov_note it is only noted, and the places of its rows are filled in */
    ov_begin(&g_cv, g_pw, g_ph, 0xf0302018u);  /* dark navy, as the name entry box */
    int t = (int)(2 * s) > 1 ? (int)(2 * s) : 1;
    ov_outline(&g_cv, 0, 0, g_pw, g_ph, t, 0xffe0e0e0u);
    float title = 30 * s, big = 21 * s, small = 17 * s;
    int mx = (int)(32 * s);
    ov_text(&g_cv, mx, (int)(14 * s), title, g_rm ? "Remap buttons" : "Settings", 0xffffff);
    int y0 = (int)(64 * s), vx = (int)(400 * s), vw = g_pw - vx - mx, aw = (int)(40 * s);
    int fy = g_rm ? draw_remap(s, t, big * 0.9f, small, mx, y0) : draw_grouped(s, t, big, small, mx, y0, vx, vw, aw);
    /* help for the selected row, the pending language change, the controls */
#ifdef __ANDROID__
    const char *ctl = g_rm ? "D-pad / touch select    A change    B / Select back" : "D-pad / touch select and change    L / R tab    A choose    B / Select close";
#else
    char rmctl[96];  /* the buttons that do it now, after a remap too */
    snprintf(rmctl, sizeof rmctl, "Up/Down/Left/Right select    %s/Enter change    %s/Esc/F1 back", remap_pad[RM_A] >= 0 ? pad_label(remap_pad[RM_A]) : "-", remap_pad[RM_B] >= 0 ? pad_label(remap_pad[RM_B]) : "-");
    const char *ctl = g_rm ? rmctl : "Up/Down select    Left/Right change    Q/E or LB/RB tab    A/Enter choose    B/Esc/F1 close";
#endif
    if (g_rm) for (const float least = small * .55f; small > least && ov_text_width(small, ctl) > g_pw - 2 * mx;) small -= .5f;
    ov_fill(&g_cv, mx, fy - (int)(10 * s), g_pw - 2 * mx, t, 0xff806050u);
    {   /* the help text, wrapped at word breaks onto up to two lines inside the panel (a long path breaks anywhere) */
        const char *h = !g_rm ? row_help(g_sel) : g_rm_msg[0] ? g_rm_msg : g_rm_wait ? rm_wait_text()
                        : "Choose an action and a column, then A. A button that is in use changes places. Gamepad 2 is an extra button for the "
                          "same action, for example a back button.";
        int maxw = g_pw - 2 * mx, line = 0;
        char buf[1600];
        while (*h && line < 2) {
            int n = (int)strlen(h), cut = n;
            snprintf(buf, sizeof buf, "%s", h);
            if (line == 1 || ov_text_width(small, buf) > maxw) {
                cut = 0;
                for (int k = 1; k <= n && k < (int)sizeof buf; k++) {
                    memcpy(buf, h, (size_t)k); buf[k] = 0;
                    if (ov_text_width(small, buf) > maxw) break;
                    if (k == n || h[k] == ' ') cut = k;
                }
                if (!cut) { for (cut = 1; cut < n; cut++) { memcpy(buf, h, (size_t)cut + 1); buf[cut + 1] = 0; if (ov_text_width(small, buf) > maxw) break; } }
                while (cut > 1 && cut < n && ((unsigned char)h[cut] & 0xC0) == 0x80) cut--;  /* Fable 1.11: never split a UTF-8 character */
            }
            memcpy(buf, h, (size_t)cut); buf[cut] = 0;
            if (line == 1 && cut < n && cut > 3) {  /* a third line would not fit: "..." over the last characters, on a UTF-8 boundary */
                int e = cut - 3;
                while (e > 0 && ((unsigned char)buf[e] & 0xC0) == 0x80) e--;
                memcpy(buf + e, "...", 4);
            }
            ov_text(&g_cv, mx, fy + line * (int)(21 * s), small, buf, 0xd2b4aa);
            h += cut;
            while (*h == ' ') h++;
            line++;
        }
    }
    int want = settings_language();
    if (g_host.choose_version && g_version != g_host.running_version) {
        char note[160];
        snprintf(note, sizeof note, "Restart the game to play version %s.", datadir_version_name((ffd_ver_t)g_version));
        ov_text(&g_cv, mx, fy + (int)(44 * s), small, note, 0x60d0ff);
    } else if (g_host.lang_now ? g_host.lang_now() == -2 : want != g_boot_lang) {
        char note[160];
        if (g_host.lang_now) snprintf(note, sizeof note, "%s: once the battle, message or event ends.", k_lang_names[settings_lang_index(want)]);
        else snprintf(note, sizeof note, "Restart the game to play in %s.", k_lang_names[settings_lang_index(want)]);
        ov_text(&g_cv, mx, fy + (int)(44 * s), small, note, 0x60d0ff);
    } else if ((g_host.features & SHF_WS_RESTART) && g_settings.widescreen != g_boot_ws)
        ov_text(&g_cv, mx, fy + (int)(44 * s), small, "Restart the game to apply the widescreen change.", 0x60d0ff);
    ov_text(&g_cv, mx, g_ph - (int)(34 * s), small, ctl, 0xa0a0a0);
}
static void settings_ui_draw_in(int win_w, int win_h) {
    if (!g_open) return;
    g_pix_w = win_w; g_pix_h = win_h;
    if (g_fp) { fp_draw(win_w, win_h); return; }
    if (g_pg) { pg_draw(win_w, win_h); return; }
    if (v2_on() && !g_rm) { v2_draw(win_w, win_h); return; }
    /* keep the panel (its footer hint line) inside the window's safe area (cutouts, bottom inset on handhelds) */
    int top = 0, bot = 0, n = 0;
    SDL_Window **ws = SDL_GetWindows(&n);
    if (ws && n > 0) {
        SDL_Rect sa;
        int ww = 0, wh = 0;
        SDL_GetWindowSize(ws[0], &ww, &wh);
        if (wh > 0 && SDL_GetWindowSafeArea(ws[0], &sa) && sa.h > 0) {
            float k = (float)win_h / (float)wh;
            top = (int)(sa.y * k);
            bot = (int)((wh - sa.y - sa.h) * k);
            if (top < 0) top = 0;
            if (bot < 0) bot = 0;
        }
    }
    SDL_free(ws);
    int eh = win_h - top - bot;
    float s = eh / 720.0f;
    if (win_w / 1280.0f < s) s = win_w / 1280.0f;
    g_pw = (int)(880 * s);
    g_ph = (int)(700 * s);
    g_px = (win_w - g_pw) / 2;
    g_py = top + (eh - g_ph) / 2;
    static ov_notes notes;  /* only what is another one is drawn again: a row, a cell, the text below; all of it for another size */
    ov_note(&notes);
    panel_draw(s);
    const int anew = ov_noted(&notes, &g_cv);
    for (int i = 0; i < anew; i++) { ov_pass(&notes, i); panel_draw(s); }
    ov_clip.on = 0;
    gl1_overlay_rgba_keep(g_cv.px, g_cv.w, g_cv.h, g_px, g_py, KEEP_PANEL, anew > 0);
}

#include "settings_folly.inc"  /* Dimensional Rifts' pages */
#include "settings_menu.inc"  /* the new menu (owner 12-19): three windows, the categories */
#include "settings_look.inc"  /* "How should your game look?" */
#include "settings_map.inc"
#include "settings_beasts.inc"  /* the bestiary */
#include "settings_btns.inc"  /* "New default buttons" */
#include "settings_cust.inc"  /* "Customize Pixel Mode" */

/* the sounds (menusound.h): what an input did is seen by comparing the menu before and after it, so every page and row has them without a call of its own.
 * Something changed, moved, opened or closed: the cursor sound; a message in red, a greyed row, an A that does nothing: "not possible" */
typedef struct {
    int v[40];
    settings_t set;
    fj_settings_t run;
    char fpmsg[sizeof g_fp_msg], rmmsg[sizeof g_rm_msg];
} snd_state_t;
static snd_state_t g_snd0;
static int g_snd_deep;
static void snd_state(snd_state_t *s) {
    memset(s, 0, sizeof *s);
    s->v[0] = g_open;
    if (!g_open) return;
    const int v[] = {g_fp, g_fp_more, g_fp_pg, g_fp_focus, g_fp_top, g_fp_tab, (int)g_fp_five, g_fp_type, g_pg, g_pg_focus, g_pg_pick, g_rm, g_rm_sel, g_rm_col, g_rm_wait, g_rm_pg, g_sel, g_tab, (int)g_version,
                     g_v2_col, g_v2_left, g_v2_cat, g_v2_pop, g_v2_cf, g_v2_cf_yes, g_v2t_page, g_title_armed, g_quit_armed, g_remove_armed, g_fp_bad, g_v2_more, (int)jobpage_state()};
    _Static_assert(sizeof v < sizeof s->v, "snd_state_t: more room in v");
    memcpy(s->v + 1, v, sizeof v);
    memcpy(&s->set, &g_settings, sizeof s->set);
    memcpy(&s->run, &g_fp_set, sizeof s->run);
    memcpy(s->fpmsg, g_fp_msg, sizeof s->fpmsg);
    memcpy(s->rmmsg, g_rm_msg, sizeof s->rmmsg);
}
static void snd_begin(void) { if (!g_snd_deep++) { snd_state(&g_snd0); g_snd_own = 0; } }
static void snd_end(int pb, int repeat) {  /* pb: the button, -1 none / released, -2 a click; repeat: a held one (every second step sounds) */
    static snd_state_t now;
    static int odd;
    if (--g_snd_deep) return;
    snd_state(&now);
    const int same = !memcmp(&now, &g_snd0, sizeof now), typing = g_open && g_fp && g_fp_type && pb >= 0;
    const int off = g_open && !g_fp && !g_pg && !g_rm && !g_v2_cf && !g_v2_more && (g_v2_col == 1 || g_v2_pop) && row_off(g_sel) != NULL;  /* the hand on a greyed row */
    if (repeat ? (odd = !odd) : (odd = 0)) return;
    if (g_snd_own) { menusound(g_snd_own); return; }
    if (!same && g_open && g_fp && g_fp_bad && g_fp_msg[0] && strcmp(now.fpmsg, g_snd0.fpmsg)) menusound(MS_NO);
    else if (!same || typing) menusound(MS_MOVE);
    else if (pb == PB_A || (off && (pb == PB_LEFT || pb == PB_RIGHT))) menusound(MS_NO);
}

/* TEST FFD_LOG_MENU=1: a line whenever what the menu shows has changed (tools/smoke/menu-controls.sh reads them) */
static void ui_log_state(void) {
    static int on = -1;
    static char last[400];
    char t[400], v[96] = "";
    if (on < 0) on = test_getenv("FFD_LOG_MENU") != NULL;
    if (!on) return;
    if (g_open && g_sel >= 0 && g_sel < R_COUNT && value_row(g_sel)) row_value(g_sel, v, sizeof v);
    if (!g_open) snprintf(t, sizeof t, "closed");
    else if (g_fp == FP_OPT && g_fp_focus < g_fp_nb && fp_opt_row(g_fp_btn[g_fp_focus])) {
        const int o = g_fp_btn[g_fp_focus] - FB_O0;
        snprintf(t, sizeof t, "rifts page %d hand %d%s%s '%s' = '%s'", g_fp, g_fp_focus, g_fp_more ? " more info" : "", fo_grey(&g_fp_set, o) ? " grey" : "", fo_name(o), fo_value(&g_fp_set, o));
    }
    else if (g_fp) snprintf(t, sizeof t, "rifts page %d hand %d%s%s", g_fp, g_fp_focus, g_fp_more ? " more info" : "", g_fp_pg ? " next" : "");
    else if (g_pg == PG_CUST) snprintf(t, sizeof t, "customize page row '%s' = '%s'", row_label(g_sel), v);
    else if (g_pg == PG_LOOK) snprintf(t, sizeof t, "look page hand %d", g_pg_focus);
    else if (g_pg == PG_BEASTS) beastpage_log(t, sizeof t);
    else if (g_pg == PG_JOBS) jobpage_log(t, sizeof t);
    else if (g_pg == PG_NEWS) news_log(t, sizeof t);
    else if (g_pg == PG_BTNS) snprintf(t, sizeof t, "new buttons page hand %d", g_pg_focus);
    else if (g_pg) snprintf(t, sizeof t, "import page %d hand %d", g_pg, g_pg_focus);
    else if (g_rm) snprintf(t, sizeof t, "remap row %d col %d %s'%s'", g_rm_sel, g_rm_col, g_rm_wait ? "waits " : "", g_rm_msg);
    else snprintf(t, sizeof t, "%s cat %d %s left %d%s%s%s row '%s' = '%s'", v2_on() && v2t_on() ? "touch" : "pad", g_v2_cat, g_v2_col ? "rows" : "cats", g_v2_left,
                  g_v2_pop ? " pop-up" : "", g_v2_cf ? g_v2_cf_yes ? " asks: yes" : " asks: no" : "", g_v2_more ? " more info" : g_v2_big ? " larger preview" : "", row_label(g_sel), v);
    if (!strcmp(t, last)) return;
    snprintf(last, sizeof last, "%s", t);
    rt_log("menu: %s\n", t);
    if (g_open && !g_fp && !g_pg && !g_rm && g_v2_col && g_sel >= 0 && g_sel < R_COUNT && test_getenv("FFD_SETTINGS_LOG")) {  /* TEST: the help line of the row under the hand */
        const char *h = row_value_help(g_sel) ? row_value_help(g_sel) : row_help(g_sel);
        rt_log("menu help: %s\n", h ? h : "");
    }
}

/* a window as the settings' own, for a page outside of them (namepage.c): the menu style and colour; page point (x, y) = pixel (ox + x * k, oy + y * k) */
int settings_ui_window_solid(float k, float ox, float oy, float x, float y, float w, float h, dirty_box_t *o) { return v2_window_solid(k, ox, oy, x, y, w, h, o); }
void settings_ui_window(ov_canvas *c, float k, float ox, float oy, float x, float y, float w, float h) {
    const float was[3] = {g_v2_k, g_v2_ox, g_v2_oy};
    g_v2_k = k; g_v2_ox = ox; g_v2_oy = oy;
    bp_view(c, k, ox, oy);
    v2_window(c, x, y, w, h);
    g_v2_k = was[0]; g_v2_ox = was[1]; g_v2_oy = was[2];
}
void settings_ui_touch(ov_canvas *c, float k, float ox, float oy, int part, float x, float y, float w, float h, int state) {
    const float was[3] = {g_v2_k, g_v2_ox, g_v2_oy};
    const int st = v2_style_now();
    g_v2_k = k; g_v2_ox = ox; g_v2_oy = oy;
    bp_view(c, k, ox, oy);
    v2t_style_sheet(st);
    switch (part) {
    case TP_PAGE: {  /* x, y, w, h: a TP_WINDOW that comes after it: what it hides is not painted first; w 0 = none */
        dirty_box_t in = {0, 0, 0, 0};
        if (w <= 0 || !v2_window_solid(k, ox, oy, x, y, w, h, &in)) in = (dirty_box_t){0, 0, 0, 0};
        in = (dirty_box_t){in.x0 < 0 ? 0 : in.x0, in.y0 < 0 ? 0 : in.y0, in.x1 > c->w ? c->w : in.x1, in.y1 > c->h ? c->h : in.y1};
        bp_solid((dirty_box_t){0, 0, c->w, c->h});
        if (in.x0 >= in.x1 || in.y0 >= in.y1) { in = (dirty_box_t){0, 0, 0, 0}; v2_fill_all(c, c->w, c->h, 0xFF100A08u); }
        else if (!bp_shape('m', 0x46494c4cu, 0xFF100A08u, -ox / k, -oy / k, (float)c->w / k, (float)c->h / k)) {
            ov_fill(c, 0, 0, c->w, in.y0, 0xFF100A08u); ov_fill(c, 0, in.y1, c->w, c->h - in.y1, 0xFF100A08u);
            ov_fill(c, 0, in.y0, in.x0, in.y1 - in.y0, 0xFF100A08u); ov_fill(c, in.x1, in.y0, c->w - in.x1, in.y1 - in.y0, 0xFF100A08u);
        }
        bp_covered(in.x0, in.y0, in.x1, in.y1);
        for (int i = 0; i < 2; i++) bp_rect(-ox / k, -oy / k + (float)(i * c->h) / k / 2, (float)c->w / k, (float)c->h / k / 2, 0, i ? V2C(66, 78, 150) : V2C(22, 26, 58), i ? V2C(22, 26, 58) : V2C(66, 78, 150), 1);
        bp_covered(0, 0, 0, 0);
        break;
    }
    case TP_WINDOW: v2t_window(c, x, y, w, h); break;
    case TP_ROW:
        v2t_band(x, y, w, h);
        v2t_pieces(c, x, y, 360, h, k_lblframe, 4);
        v2t_pieces(c, x + 364, y, w - 364, h, k_lblframe, 4);
        break;
    case TP_TILE: bp_window_rgb555(x, y, w, h, g_settings.window_color); v2t_button(c, x, y, w, h, state & 1, state & 2); break;
    case TP_BUTTON: v2t_button(c, x, y, w, h, state & 1, state & 2); break;
    case TP_PILL: v2t_pill(c, x, y, w, state & 2, state & 4, "", 30); break;
    case TP_INFO: v2_info_i(x, y, w, state & 2); break;
    }
    g_v2_k = was[0]; g_v2_ox = was[1]; g_v2_oy = was[2];
}
static int cat_at(int i) { for (int c = 0; c < NCATS; c++) if (v2_cat_shown(c) && !i--) return c; return -1; }
const char *settings_ui_cat(int i) { const int c = cat_at(i); return c < 0 ? NULL : k_cats[c].name; }
int settings_ui_cat_now(void) { int n = 0; for (int c = 0; c < g_v2_cat; c++) n += v2_cat_shown(c); return n; }
void settings_ui_cat_go(int i) {
    const int c = i < 0 ? -1 : cat_at(i);
    g_jobs_direct = 0;  /* (the touch look's list at the left: into the settings) */
    if (g_pg == PG_JOBS) jobs_leave();
    if (c >= 0) { v2_disarm(); g_v2_left = c; v2_set_cat(c); g_v2_col = 1; }
    else if (i < 0) { int e[3]; g_v2_col = 0; g_v2_left = NCATS + v2_ends(e) - 1; v2_cf_open(R_QUIT); }
}
int settings_ui_window_key(void) { return v2_style_now() << 16 | g_settings.window_color; }
