/* Host settings menu, see settings_ui.h. Rows: game version (only with both versions imported, docs/LAUNCHER.md D1), language, window mode, window size / resolution, vsync, master volume,
 * pause in background, scaling filter, supersampling, post-process, widescreen, fast-forward speed, controller look, button icons, then "Back to the game" and "Quit the game" (press twice). Up / down select a row, left / right
 * change its value (A / Enter / a click on the value steps forward), B / Esc / F1 / Back close. Each change is
 * applied at once; the file is saved when the menu closes. */
#include <stdlib.h>
#include <math.h>
#include "settings_ui.h"
#include "winlog.h"
#include "remap.h"
#include "settings.h"
#include "../runtime/pixpack.h"
#include "savedpics.h"
#include "../third_party/stb/stb_image.h"  /* declarations: the implementation is in jni.c */
#include "overlay.h"
#include "datadir.h"
#include "gameicon.h"
#include "pix2010.h"
#include "custom_assets.h"
#include "pixassets.h"
#include "custom_android.h"  /* M 12-18: the Android side of the custom import */
#include "../runtime/font.h"
#include "../runtime/win32.h"  /* Windows: setenv */

#include "../gfx/gl1.h"
#include "../runtime/runtime.h"
#include "../runtime/testhooks.h"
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

enum { R_VER, R_LANG, R_MODE, R_SIZE, R_VSYNC, R_LOWLAT, R_FPS, R_VOLUME, R_PAUSE, R_MUSRES, R_FILTER, R_SS, R_POST, R_WS, R_SCALING, R_BWIDTH, R_BPOS, R_BSIZE, R_DWIDTH, R_DPOS, R_DSIZE, R_FZOOM, R_FF, R_MOTION, R_CUI, R_GLYPH, R_UPSCALE, R_PIXEL, R_MSTYLE,
       R_EXP, R_GIL, R_JP, R_ENC, R_BSPEED, R_INVINCIBLE,  /* battle reward rates, encounter rate (owner 12-11) */
       R_DIFF, R_LVCAP, R_RUN, R_DEADZONE, R_TOUCH, R_TSIZE, R_TMOVE, R_FFMODE, R_TURNMARK, R_WINR, R_WING, R_WINB, R_FONT, R_PXPRESET, R_PXSRC0, R_PXSRC_LAST = R_PXSRC0 + 9, R_PXMISSING, R_PXGRID, R_PXZOOM, R_PXCOLOURS, R_PXVARIANTS,  /* issue #17 (W 12-20): Pixel mode art source rows */  /* owner 12-18: custom font / art (value rows) */  /* R_WIN*: #11 window colour (owner 12-13); */ /* R_TOUCH / R_TSIZE: v0.1.2 on-screen gamepad (Android); */ /* owner 12-12: difficulty, always run, stick dead zone (value rows) */
       R_IMPORT, R_DATADIR, R_REMOVE, R_RESTORE, R_SAVEIMP, R_SAVEEXP, R_PIXIMP, R_CUSTIMP, R_CUSTRM, R_SHORTCUT, R_LOGDIR, R_REFILL, R_ADDGIL, R_REMAP, R_WINRESET, R_WINPOP, R_CHEATS, R_BACK, R_QUIT, R_COUNT };  /* R_WINPOP / R_CHEATS: the new menu's pop-ups (settings_menu.inc) */  /* R_IMPORT on: action rows */

static settings_host_t g_host;
/* owner 12-12: save backups (datadir.c): the Game-tab row lists them; Left / Right picks one, A twice stages it for the next start */
static int g_help_armed[2], g_help_result[2];  /* owner 12-12 cheat rows: armed (press again), result 1 done / 0 not now / -1 failed / 2 none yet */
static datadir_backup_t g_bk[10];
static int g_bk_n, g_bk_sel, g_bk_armed, g_bk_staged;
static int g_pix_w, g_pix_h;  /* owner finding 21: the window's drawable size (settings_ui_draw), for the pixel-perfect note on the size row */
static int g_boot_lang, g_boot_ws, g_open, g_sel, g_quit_armed, g_remove_armed, g_remove_failed, g_version;  /* g_version: the Game version row's choice */
static int g_held[PB_COUNT];
static int g_log_state;  /* the log row's last result (winlog_open_folder; 3 = it failed), shown as its help on Android */
static char g_save_msg[300];  /* v0.1.2 (#4): the last Import / Export save result (shown as the row's help) */
static int g_save_ok;
/* the "Remap buttons" page (rm_* below) */
enum { RMR_RESET = RM_COUNT, RMR_BACK, RMR_ROWS };
static int g_rm, g_rm_sel, g_rm_col, g_rm_wait;
static uint64_t g_rm_since, g_rm_now;
static char g_rm_msg[96];
static void rm_open(void) { g_rm = 1; g_rm_sel = 0; g_rm_col = 0; g_rm_wait = 0; g_rm_msg[0] = 0; }
static uint64_t g_next_repeat[PB_COUNT];
static ov_canvas g_cv;
static int g_px, g_py, g_pw, g_ph;       /* panel in window pixels (last draw) */
static int g_row_rect[R_COUNT][4];        /* whole row, window pixels */
static int g_left_rect[R_COUNT][4], g_right_rect[R_COUNT][4];  /* the < > arrows of value rows */
static float g_last_x = -1, g_last_y = -1;  /* pointer: hover selects only when it really moved */

/* ---- owner 12-11 (layout B of the mockups): one tab per section, L / R (keyboard Q / E, pad LB / RB) or a tap on a tab switch tabs,
 * Back / Quit under every tab. The menu opens on the Game tab the first time, then on the last tab used in this session. A tab whose rows
 * are all hidden (Android: the window rows) is not shown. Every row keeps its behaviour and its settings key. */
static int g_tab, g_tab_set;
static int g_shortcut_state;  /* R_SHORTCUT: 0 not asked, 1 asked the launcher, 2 not supported */
static const struct { const char *name; int rows[18]; } k_groups[] = {  /* rows + the -1 end mark */
    {"Game", {R_VER, R_LANG, R_FONT, R_DATADIR, R_IMPORT, R_REMOVE, R_RESTORE, R_SAVEIMP, R_SAVEEXP, R_PIXIMP, R_CUSTIMP, R_CUSTRM, R_SHORTCUT, R_LOGDIR, -1}},
    {"Gameplay", {R_EXP, R_GIL, R_JP, R_ENC, R_TURNMARK, R_BSPEED, R_INVINCIBLE, R_DIFF, R_LVCAP, R_RUN, R_REFILL, R_ADDGIL, R_WINR, R_WING, R_WINB, R_WINRESET, -1}},  /* owner 12-15: the turn marker + menu colour moved here from Display */
    {"Display", {R_MODE, R_SIZE, R_VSYNC, R_LOWLAT, R_FPS, R_WS, R_SCALING, R_BWIDTH, R_BPOS, R_BSIZE, R_DWIDTH, R_DPOS, R_DSIZE, R_FZOOM, -1}},  /* owner 12-18: the dialog rows, a dup of the battle rows */
    {"Picture", {R_FILTER, R_SS, R_POST, R_UPSCALE, R_PIXEL, R_MSTYLE, R_MOTION, -1}},
    {"Controls", {R_CUI, R_GLYPH, R_FF, R_FFMODE, R_DEADZONE, R_TOUCH, R_TSIZE, R_TMOVE, R_REMAP, -1}},
    {"Sound", {R_VOLUME, R_MUSRES, R_PAUSE, -1}},
};
#define NGROUPS (int)(sizeof k_groups / sizeof k_groups[0])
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
void settings_ui_init(const settings_host_t *host, int boot_language) {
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
static void v2_draw(int w, int h);
static void v2_peek(int down);
static void v2_big(int down);
static void v2_pointer_press(float x, float y, int down);
static int row_visible(int r);
static int dd_state(void);
static void dd_refresh(void);
static int pg_busy(void);
static void pinv_dirty(void);
static int g_opened_once;
int settings_ui_opened(void) { return g_opened_once; }
void settings_ui_open(void) {
    g_ui_inputs++;
    if (g_open) return;
    g_open = 1;
    g_opened_once = 1;
    /* (what the pixel art holds is read again after an import or a removal, custom_art_gen; Fable 12-20: not at every opening, a hitch) */
    g_sel = R_LANG;
    for (int r = 0; r < R_LANG; r++) if (row_visible(r)) { g_sel = r; break; }  /* the top row */
    g_quit_armed = g_remove_armed = 0;
    g_rm = g_rm_wait = 0;
    memset(g_held, 0, sizeof g_held);
    g_last_x = g_last_y = -1;
    if (datadir_root()[0]) dd_refresh();
    g_help_armed[0] = g_help_armed[1] = 0; g_help_result[0] = g_help_result[1] = 2;
    if (datadir_root()[0]) { g_bk_n = datadir_backup_list(g_bk, 10); if (g_bk_sel >= g_bk_n) g_bk_sel = 0; g_bk_armed = 0; }
    { int l[R_COUNT + 2];  /* the Game tab the first time, then the last tab of this session */
      if (!g_tab_set || !group_count(g_tab)) { g_tab = 0; while (!group_count(g_tab) && g_tab < NGROUPS - 1) g_tab++; g_tab_set = 1; }
      layout_rows(l); g_sel = l[0]; }
    if (test_getenv("FFD_TEST_F1_PIXIMP")) g_sel = R_PIXIMP;  /* TEST: the menu opens on the pixel assets import row (W 12-19, the F1 path) */
    if (v2_on()) v2_open();
    rt_log("settings: menu open\n");
}

void settings_ui_close(void) {
    if (!g_open) return;
    if (dd_state() == DM_RUNNING) return;  /* the data folder is being moved: the menu stays until it is done */
    if (pg_busy()) return;                 /* so does the page of a running pixel import */
    g_open = 0;
    /* moved: save into the new folder, unless the caller fixed the settings file (FFD_SETTINGS set by the launcher for 1.1.3 does not count,
     * Fable 1.3: it pointed at the old folder) */
    const char *fs = SDL_getenv("FFD_SETTINGS"), *fl = SDL_getenv("FFD_SETTINGS_LAUNCHER");
    if (dd_state() == DM_DONE && (!(fs && *fs) || (fl && *fl == '1'))) settings_set_path(datadir_settings_path());
    settings_save();
    rt_log("settings: menu closed, saved\n");
    if (dd_state() == DM_DONE && g_host.quit) { rt_log("settings: data folder moved: closing the game\n"); g_host.quit(); }  /* its files are in the new folder */
}

/* owner 12-11 (docs/DATA-FOLDER-PLAN.md): the Data folder row. Desktop: A opens the system folder picker (datadir_pick_folder). Android: a
 * pick-list of the app's own folders (datadir_choices: internal, Android/data on shared storage, an SD card when present), Left / Right choose,
 * A moves. The move runs on a worker thread (datadir_move_*): the row shows its progress, the menu stays open meanwhile, and once it is done
 * A closes the game (the engines keep files of the old folder open; the next start uses the new one). */
static char g_dd_paths[3][1024];
static const char *g_dd_labels[3];
static int g_dd_n, g_dd_sel;
static int dd_state(void) { return datadir_move_status(NULL, NULL, 0); }
static void dd_refresh(void) {
    g_dd_n = datadir_choices(g_dd_paths, g_dd_labels, 3);
    g_dd_sel = 0;
    for (int i = 0; i < g_dd_n; i++) if (!strcmp(g_dd_paths[i], datadir_root())) g_dd_sel = i;
}
static int dd_value_row(void) { return g_dd_n > 1 && dd_state() != DM_RUNNING && dd_state() != DM_DONE && !datadir_env_override(); }
static void dd_activate(void) {
    int st = dd_state();
    if (st == DM_RUNNING) return;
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
    if (!g_bk_n || g_bk_staged) return;
    if (!g_bk_armed) { g_bk_armed = 1; return; }
    g_bk_armed = 0;
    g_bk_staged = datadir_backup_restore(g_bk[g_bk_sel].name) == 0 ? 1 : -1;
}
/* W41 Pixel mode: the 2010 art import runs on a thread (about 10 s); the pack is usable once FFD_PIXEL_DIR is set (pixpack.c) */
static SDL_Thread *g_pix_thread;
static SDL_AtomicInt g_pix_state;  /* 0 idle, 1 running, 2 done, 3 failed, 4 cancelled (Android: no folder chosen) */
static SDL_AtomicInt g_pix_copied, g_pix_total;  /* Android: copied -1 = the import itself runs, else picking / copying: files so far, of total */
static char g_pix_folder[1200], g_pix_msg[8192], g_pix_line[200];
static int g_pix_rc;
/* owner 12-18: the custom asset import (custom_assets.h), the same page machinery as the pixel import (g_cu_mode: the page is this one's) */
static SDL_Thread *g_cu_thread;
static SDL_AtomicInt g_cu_state;  /* 0 idle, 1 running, 2 done, 3 failed */
static char g_cu_pick[1200];
static custom_report_t g_cu_rep;  /* Android's custom import (custom_android.c) and the desktop's merged report's custom part */
static pa_report_t g_pa;           /* owner 12-19: the desktop's one "Import pixel assets" (pixassets.c) */
static int g_cu_mode, g_cu_rm_armed, g_cu_rm_failed;
static int SDLCALL cu_main(void *u) {
    (void)u;
    int rc = pa_import(g_cu_pick, &g_pa);  /* owner 12-19: i-mode downloads and / or art + fonts, one run */
    g_cu_rep = g_pa.cu;
    SDL_SetAtomicInt(&g_cu_state, rc == 0 ? 2 : 3);
    return rc;
}
/* a name list shortened to about two lines: "a, b, c and 9 more" (custom/import.txt keeps them all) */
static void cu_names(char *out, size_t n, const char *what, int count, const char *names) {
    char t[200];
    snprintf(t, sizeof t, "%s", names);
    int shown = 1;
    for (const char *q = names; *q; q++) shown += *q == ',';
    if (strlen(names) > 110) {
        char *cut = t + 110;
        while (cut > t && *cut != ',') cut--;
        *cut = 0;
        shown = 1;
        for (const char *q = t; *q; q++) shown += *q == ',';
    }
    if (count > shown) snprintf(out, n, "%s (%d): %s and %d more", what, count, t, count - shown);
    else snprintf(out, n, "%s (%d): %s", what, count, t);
}
static int pix_available(void);
static void cu_page(bp_page_t *p, int ok) {
#ifndef __ANDROID__
    pa_page(p, ok ? PAP_DONE : PAP_FAILED, "Back to the game", &g_pa, 1);
    return;
#endif
    static char l[10][600];
    int k = 0;
    memset(p, 0, sizeof *p);
    if (!ok) {
        p->title = "Custom assets were not added";
        bp_line(p, BP_TEXT, g_cu_rep.error, NULL);
        bp_line(p, BP_PATH, g_cu_pick, NULL);
        p->btn[0] = "Choose again"; p->btn[1] = p->esc = "Back"; p->nbtn = 2;
        return;
    }
    const custom_report_t *r = &g_cu_rep;
    p->title = "Custom assets are ready";
    if (r->total) {
        if (r->total >= 1000) snprintf(l[k], sizeof l[k], "%d,%03d pictures", r->total / 1000, r->total % 1000); else snprintf(l[k], sizeof l[k], "%d picture%s", r->total, r->total == 1 ? "" : "s");
        bp_line(p, BP_BODY, l[k++], NULL);
        size_t o = 0;
        l[k][0] = 0;
        for (int i = 0; i < CUSTOM_KINDS; i++) if (r->n[i]) o += (size_t)snprintf(l[k] + o, o < sizeof l[k] ? sizeof l[k] - o : 0, "%s%s %d", o ? ", " : "", custom_kind_name(i), r->n[i]);
        if (r->nvariants) o += (size_t)snprintf(l[k] + o, o < sizeof l[k] ? sizeof l[k] - o : 0, ", map variants %d", r->nvariants);
        if (r->nstyles) o += (size_t)snprintf(l[k] + o, o < sizeof l[k] ? sizeof l[k] - o : 0, ", menu styles %d", r->nstyles);
        bp_line(p, BP_NOTE, l[k++], NULL);
    }
    if (r->font[0]) {
        snprintf(l[k], sizeof l[k], "Font: %s (%d characters)", r->font, r->font_chars);
        bp_line(p, BP_BODY, l[k++], NULL);
        bp_line(p, BP_NOTE, "Font: Custom, after you restart the game. Missing characters use the game's font.", NULL);
    }
    if (r->nkept) { cu_names(l[k], sizeof l[k], "Kept the game's own art", r->nkept, r->kept); bp_line(p, BP_TEXT, l[k++], NULL); }
    if (r->nheld) { cu_names(l[k], sizeof l[k], "Held for review, not used", r->nheld, r->held); bp_line(p, BP_TEXT, l[k++], NULL); }
    if (r->nunknown && k < 9) { cu_names(l[k], sizeof l[k], "Not used by this game", r->nunknown, r->unknown); bp_line(p, BP_TEXT, l[k++], NULL); }
    if (r->nsize && k < 9) { cu_names(l[k], sizeof l[k], "Wrong size", r->nsize, r->size); bp_line(p, BP_TEXT, l[k++], NULL); }
    if (r->ndamaged && k < 9) { cu_names(l[k], sizeof l[k], "Damaged or changed", r->ndamaged, r->damaged); bp_line(p, BP_TEXT, l[k++], NULL); }
    if (r->total) bp_line(p, BP_PAIR, "Pixel mode: ", "On");
    p->btn[0] = "Back to the game"; p->nbtn = 1;
}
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
    int rc = g_pix_rc = pix2010_import(g_pix_folder, g_pix_msg, sizeof g_pix_msg);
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
    const char *title = "Pixel assets are ready", *text = rep;
    if (rc != 0) title = pix2010_failed(rc, &text);  /* the desktop page's words; the details are in the log */
    datadir_tree_report(title, text);
#endif
    SDL_SetAtomicInt(&g_pix_state, rc == 0 ? 2 : 3);
    return rc;
}
static int pix_available(void) { const char *e = getenv("FFD_PIXEL_DIR"), *c = getenv("FFD_CUSTOM_DIR"); return (e && *e) || (c && *c); }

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
static const pinv_t *pinv(void) {
    if (g_pinv.ok && g_pinv.gen == custom_art_gen()) return &g_pinv;
    memset(&g_pinv, 0, sizeof g_pinv);
    g_pinv.ok = 1; g_pinv.gen = custom_art_gen();
    if (!datadir_root()[0]) return &g_pinv;
    char p[1300];
    pinv_names art = {0}, c120 = {0}, var = {0};
    snprintf(p, sizeof p, "%s/art", custom_dir());
    if (custom_ready()) SDL_EnumerateDirectory(p, pinv_png, &art);
    qsort(art.v, (size_t)art.n, sizeof *art.v, pinv_cmp);
    for (int i = 0; i < art.n; i++) g_pinv.has[pixpack_cat_of(art.v[i])]++;
    if (pix2010_ready()) {
        snprintf(p, sizeof p, "%s/manifest.txt", pix2010_dir());
        FILE *f = fopen(p, "rb");
        char line[800], name[64], src[24];
        while (f && fgets(line, sizeof line, f))
            if (sscanf(line, "file %63s %23s", name, src) == 2) {
                int c = pixpack_cat_of(name);
                if (strcmp(src, "auto")) g_pinv.has[c]++;
                else if (!pinv_in(&art, name)) g_pinv.half[c]++;
            }
        if (f) fclose(f);
        snprintf(p, sizeof p, "%s/c120/made.txt", pix2010_dir());
        if (SDL_GetPathInfo(p, NULL)) {
            snprintf(p, sizeof p, "%s/c120", pix2010_dir());
            SDL_EnumerateDirectory(p, pinv_png, &c120);
            for (int i = 0; i < c120.n; i++) if (!pinv_in(&art, c120.v[i])) g_pinv.c120[pixpack_cat_of(c120.v[i])]++;
        }
    }
    if (custom_ready()) {  /* owner 12-20: the player's art has recoloured copies of its own (custom/c120) */
        pinv_names cc = {0};
        snprintf(p, sizeof p, "%s/c120", custom_dir());
        SDL_EnumerateDirectory(p, pinv_png, &cc);
        for (int i = 0; i < cc.n; i++) g_pinv.c120[pixpack_cat_of(cc.v[i])]++;
        pinv_free(&cc);
        snprintf(p, sizeof p, "%s/variants", custom_dir());
        SDL_EnumerateDirectory(p, pinv_png, &var);
        g_pinv.variants = var.n;
        for (int st = 1; st <= 2; st++) { snprintf(p, sizeof p, "%s/styles/%s/sysimg0_0.png", custom_dir(), st == 1 ? "thin" : "thick"); g_pinv.style[st] = SDL_GetPathInfo(p, NULL); }
    }
    for (int c = 0; c < PXC_COUNT; c++) g_pinv.any |= g_pinv.has[c] != 0;
    pinv_free(&art); pinv_free(&c120); pinv_free(&var);
    return &g_pinv;
}
/* Fable 12-20 (menu fps): the folder checks the rows ask every frame (stat, a folder listing, fopen), read once per menu opening / import /
 * removal (custom_art_gen) */
static struct { int gen, cready, pready, font, cmade; } g_fsc = {-1, 0, 0, 0, 0};
static void fsc(void) {
    if (g_fsc.gen == custom_art_gen()) return;
    char fp[1300];
    g_fsc.gen = custom_art_gen(); g_fsc.cready = custom_ready(); g_fsc.pready = pix2010_ready();
    g_fsc.font = custom_font_file(fp, sizeof fp); g_fsc.cmade = pixpack_colours_made();
}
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
#ifndef __ANDROID__
/* owner 12-16: the same pages as at the first run (bluepage.h), over the game's picture; while one is up it takes the menu's input */
enum { PG_NONE, PG_CHOOSE, PG_RUN, PG_DONE, PG_FAILED };
static int g_pg, g_pg_focus, g_pg_keys;  /* g_pg_keys: the last input in the menu was the keyboard or the mouse (as firstrun.c) */
static int g_upd_auto;  /* the menu was opened for the pixel art update page (art_update_poll); Later closes it */
static bp_page_t g_pgp;
static float g_pg_x = -1, g_pg_y = -1;
static void pix_import_start(void);
static int pg_busy(void) {
    if (g_pg == PG_RUN && SDL_GetAtomicInt(g_cu_mode ? &g_cu_state : &g_pix_state) == 1) return 1;
    g_pg = PG_NONE;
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
static void pg_open(void) {  /* owner 12-19: the one import's choose page (pixassets.h) */
    if (!datadir_ready(FFD_V120)) { pg_failed(3); return; }
    g_cu_mode = 1;
    g_pg = PG_CHOOSE; g_pg_focus = 0; g_pg_x = g_pg_y = -1;
#ifdef __APPLE__
    pa_page(&g_pgp, PAP_CHOOSE, "Choose folder or .zip", NULL, 1);
#else
    pa_page(&g_pgp, PAP_CHOOSE, "Choose a .zip or a file in the folder", NULL, 1);
#endif
    rt_log("settings: page \"%s\"\n", g_pgp.title);
}
static void cu_start(void);
static void pg_press(int pb) {
    if (g_pg == PG_RUN) return;
    int last = g_pgp.nbtn - 1;
    if (pb == PB_UP || pb == PB_LEFT || pb == PB_DOWN || pb == PB_RIGHT) { if (last > 0) g_pg_focus = !g_pg_focus; return; }
    if (pb != PB_A && pb != PB_B && pb != PB_START) return;
    if (g_cu_mode) {  /* the pixel assets import's pages: choose / failed = choose (again) / back; done = back to the game */
        if (g_pg == PG_DONE) { g_pg = PG_NONE; g_cu_mode = 0; settings_ui_close(); return; }
        if (g_pgp.nbtn == 1 && g_pg == PG_FAILED) { g_pg = PG_NONE; g_cu_mode = 0; return; }  /* only "Back" (the game files first) */
        if (pb == PB_A && g_pg_focus == 0) { g_pg = PG_NONE; g_upd_auto = 0; cu_start(); return; }
        g_pg = PG_NONE; g_cu_mode = 0;
        if (g_upd_auto) { g_upd_auto = 0; settings_ui_close(); }  /* "Later" on the pixel art update page: the menu opened for it closes too */
        return;
    }
    if (g_pg == PG_DONE) { g_pg = PG_NONE; settings_ui_close(); return; }  /* "Back to the game" */
    if (pb != PB_A || (g_pg_focus == last && g_pgp.btn[last] == g_pgp.esc)) { g_pg = PG_NONE; return; }
    pix_import_start();
}
static void pg_poll(void) {
    if (g_cu_mode) {
        int cs = SDL_GetAtomicInt(&g_cu_state);
        if (g_pg != PG_RUN || cs < 2) return;
        SDL_WaitThread(g_cu_thread, NULL);
        g_cu_thread = NULL;
        SDL_SetAtomicInt(&g_cu_state, 0);
        if (cs == 2) {
            unsetenv("FFD_FONT_FILE");  /* a newly imported font replaces the old one's path */
            custom_env();  /* the new folders (unset by a remove before) */
            font_custom_set(g_settings.font_custom, 1);
            if (g_pa.imode && g_pa.imode_rc == 0) { setenv("FFD_PIXEL_DIR", pix2010_dir(), 1); g_settings.pixel_mode = 1; }
            if (g_pa.custom && g_pa.custom_rc == 0) g_settings.custom_assets = 1;
            pinv_dirty();
            if (g_cu_rep.total) g_settings.pixel_mode = 1;
            if (g_cu_rep.font[0]) g_settings.font_custom = 1;
            settings_apply_enhancements();
            pixpack_reimported();  /* B review 12-20: the pictures already loaded show the new import */
            settings_save();
        }
        g_pg = cs == 2 ? PG_DONE : PG_FAILED; g_pg_focus = 0; g_pg_x = g_pg_y = -1;
        cu_page(&g_pgp, cs == 2);
        rt_log("settings: page \"%s\"\n", g_pgp.title);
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
static void pg_draw(int w, int h) {
    static ov_canvas box, keys;
    float k = (float)w / 1920 < (float)h / 1080 ? (float)w / 1920 : (float)h / 1080;
    const int X0 = 330, Y0 = g_cu_mode ? 20 : 232, W = 1260, H = g_cu_mode ? 1024 : 610;  /* the part of the 1920x1080 page the windows and their shadow are in (the custom summary is taller) */
    ov_begin(&box, (int)((float)W * k), (int)((float)H * k), 0);
    bp_view(&box, k, (float)-X0 * k, (float)-Y0 * k);
    if (g_pg == PG_RUN && g_cu_mode) bp_bar(bp_progress(PAP_TITLE, PAP_PHASE, PAP_NOTE), pa_progress());
    else if (g_pg == PG_RUN) bp_bar(bp_progress(PIXP_TITLE, PIXP_PHASE, PIXP_NOTE), pix2010_progress());
    else bp_draw(&g_pgp, 0, g_pg_focus);
    g_pg_x = ((float)w - 1920 * k) / 2 + (float)X0 * k; g_pg_y = ((float)h - 1080 * k) / 2 + (float)Y0 * k;
    ov_begin(&keys, w, (int)(54 * k + .5f), 0);
    if (g_pg == PG_RUN) bp_keys(&keys, k, 0, NULL, NULL, 0); else bp_page_keys(&keys, k, g_pg_keys && !g_settings.button_glyphs ? CTRLUI_KEYBOARD : ctrlui_pad_style(), &g_pgp);
    gl1_overlay_rgba(keys.px, keys.w, keys.h, 0, h - keys.h);
    gl1_overlay_rgba(box.px, box.w, box.h, (int)g_pg_x, (int)g_pg_y);
}
#endif
/* v0.7.6 (M's upgrade pass, 12-21): an i-mode conversion made by an older converter (pix2010.h PIX2010_CONVERTER) keeps the old pixel art, and
 * its source is not kept in the data folder (the import reads the player's folder or .zip), so it cannot be made again at start: once per
 * converter version, a few seconds in, the menu opens on the import's choose page with a note; "Later" leaves it (the Characters row's help
 * still says it). Marker pixel2010/update-<version>.txt: shown */
static void art_update_text(bp_page_t *p, const char *btn) {  /* the page's words, the same on every platform */
    memset(p, 0, sizeof *p);
    p->title = "Pixel art update";
    bp_line(p, BP_BODY, "This version fixes the pixel art: fallen", NULL);
    bp_line(p, BP_BODY, "characters are drawn in full, and more.", NULL);
    bp_line(p, BP_BODY, "Add your pixel assets again to get the fixes.", NULL);
    bp_line(p, BP_NOTE, "Your settings and saves stay as they are.", NULL);
    p->btn[0] = btn; p->btn[1] = p->esc = "Later"; p->nbtn = 2;
}
#ifdef __ANDROID__
/* Android (M 12-21: the desktop pages are not built here): its own copy of the pages; Choose = the "Import pixel assets" row's import
 * (custom_android_start: the system picker, the copy, pa_import) with its progress and its result as pages here; Later / Back closes.
 * M 12-22 (owner: the pixel art step of the desktop's first start): the same pages once after the game's files were imported (import.c
 * sets FFD_FIRST_IMPORT in this process), over the title: "Your game is ready", Add ... / Start game */
enum { UP_NONE, UP_OFFER, UP_RUN, UP_FAILED, UP_DONE };
static int g_upd, g_upd_from, g_upd_focus, g_upd_first;  /* from: the page the import was started on */
static int pg_busy(void) { return g_upd == UP_RUN; }
static bp_page_t g_updp;
static float g_upd_x = -1, g_upd_y = -1;
static void upd_draw(int w, int h) {
    static ov_canvas box, keys;
    float k = (float)w / 1920 < (float)h / 1080 ? (float)w / 1920 : (float)h / 1080;
    const int X0 = 330, Y0 = 20, W = 1260, H = 1024;  /* as pg_draw */
    ov_begin(&box, (int)((float)W * k), (int)((float)H * k), 0);
    bp_view(&box, k, (float)-X0 * k, (float)-Y0 * k);
    if (g_upd == UP_RUN) {
        int pct = 0, ph = custom_android_progress(&pct);
        bp_bar(bp_progress(PAP_TITLE, ph == 0 ? "Choose a folder or a .zip file" : ph == 1 ? "Copying your files" : PAP_PHASE, PAP_NOTE), pct);
    } else bp_draw(&g_updp, 0, g_upd_focus);
    g_upd_x = ((float)w - 1920 * k) / 2 + (float)X0 * k; g_upd_y = ((float)h - 1080 * k) / 2 + (float)Y0 * k;
    ov_begin(&keys, w, (int)(54 * k + .5f), 0);
    if (g_upd == UP_RUN) bp_keys(&keys, k, 0, NULL, NULL, 0); else bp_page_keys(&keys, k, ctrlui_pad_style(), &g_updp);
    gl1_overlay_rgba(keys.px, keys.w, keys.h, 0, h - keys.h);
    gl1_overlay_rgba(box.px, box.w, box.h, (int)g_upd_x, (int)g_upd_y);
}
static void upd_page(int state, int focus) { g_upd = state; g_upd_focus = focus; g_upd_x = g_upd_y = -1; if (state != UP_RUN) rt_log("settings: page \"%s\"\n", g_updp.title); }
static void upd_ready_page(void) {  /* as import.c first_run's last page */
    memset(&g_updp, 0, sizeof g_updp);
    g_updp.title = "Your game is ready";
    bp_line(&g_updp, BP_BODY, datadir_ready(FFD_V113) ? "Versions 1.2.0 and 1.1.3 were imported." : "Version 1.2.0 was imported.", NULL);
    bp_line(&g_updp, BP_NOTE, "The pixel assets are optional. You can also add them later: Settings, Pixel Mode.", NULL);
    g_updp.btn[0] = "Add Final Fantasy Legends Pixel Assets (i-mode)"; g_updp.btn[1] = g_updp.esc = "Start game"; g_updp.nbtn = 2; g_updp.column = 1;
}
static void upd_press(int pb) {
    if (g_upd == UP_RUN) return;
    if (pb == PB_UP || pb == PB_LEFT || pb == PB_DOWN || pb == PB_RIGHT) { if (g_updp.nbtn > 1) g_upd_focus = !g_upd_focus; return; }
    if (pb != PB_A && pb != PB_B && pb != PB_START) return;
    if (g_upd != UP_DONE && g_updp.nbtn > 1 && pb != PB_B && g_upd_focus == 0) { g_upd_from = g_upd; custom_android_start(1); upd_page(UP_RUN, 0); rt_log("settings: pixel art page: import\n"); return; }
    if (g_upd == UP_FAILED && g_upd_first) { upd_ready_page(); upd_page(UP_OFFER, 1); return; }  /* "Back" */
    rt_log("settings: pixel art page: closed\n");
    g_upd = UP_NONE;
    settings_ui_close();
}
static void upd_poll(void) {  /* the import the page started has ended */
    if (g_upd != UP_RUN) return;
    const pa_report_t *r;
    int st = custom_android_result(&r);
    if (!st) return;
    if (st == 4) { upd_page(g_upd_from, 0); return; }  /* nothing chosen: that page again (g_updp still holds it) */
    pa_page(&g_updp, st == 2 ? PAP_DONE : PAP_FAILED, g_upd_first ? "Start game" : "Back to the game", r, !g_upd_first);
    upd_page(st == 2 ? UP_DONE : UP_FAILED, 0);
}
#endif
static void art_update_poll(void) {
    static int frames, done;
    if (done) return;
#ifdef __ANDROID__
    if (++frames == 60) custom_android_tidy();
    if (frames == 60 && getenv("FFD_FIRST_IMPORT")) {
        done = 1;
        unsetenv("FFD_FIRST_IMPORT");
        char mk[1300];  /* asked once per data folder: a later import of the game's files does not ask again */
        snprintf(mk, sizeof mk, "%s/.pixel-offered", datadir_root());
        if (!datadir_ready(FFD_V120) || pix2010_ready() || custom_ready() || SDL_GetPathInfo(mk, NULL)) return;  /* (its shapes are those of 1.2.0's files / there already) */
        SDL_IOStream *mf = SDL_IOFromFile(mk, "wb");
        if (mf) SDL_CloseIO(mf);
        settings_ui_open();
        g_upd_first = 1;
        upd_ready_page();
        upd_page(UP_OFFER, 1);
        return;
    }
    if (frames < 240) return;
#else
    if (++frames < 240) return;
#endif
    done = 1;
    if (!g_settings.pixel_mode || !pix2010_ready() || !datadir_ready(FFD_V120)) return;
    char mk[1400];
    int have = pix2010_converter();
    snprintf(mk, sizeof mk, "%s/update-%d.txt", pix2010_dir(), PIX2010_CONVERTER);
    if (have >= PIX2010_CONVERTER || SDL_GetPathInfo(mk, NULL)) return;
    SDL_IOStream *f = SDL_IOFromFile(mk, "wb");
    if (f) { SDL_IOprintf(f, "the pixel art update page was shown (converter %d)\n", PIX2010_CONVERTER); SDL_CloseIO(f); }
    settings_ui_open();
#ifdef __ANDROID__
    art_update_text(&g_updp, "Choose a folder or .zip");
    upd_page(UP_OFFER, 0);
#else
    pg_open();
    if (g_pg != PG_CHOOSE) return;
    g_upd_auto = 1;
    art_update_text(&g_pgp, g_pgp.btn[0]);
#endif
    rt_log("settings: page \"Pixel art update\" (converter %d, now %d)\n", have, PIX2010_CONVERTER);
}
void settings_ui_poll(void) {  /* every frame: on Android the import can end while the menu is closed */
    art_update_poll();
#ifdef __ANDROID__
    pix_poll();
    custom_android_poll();
    upd_poll();
    ctrlui_host_pad(SDL_GetBooleanProperty(SDL_GetGlobalProperties(), "ffd.touch_pad", false));  /* touch_android.c nativeSetActive */
#endif
}
static void pix_import_start(void) {
    if (g_pix_thread) return;
#ifdef __ANDROID__
    if (dd_state() == DM_RUNNING || dd_state() == DM_DONE) return;  /* the data folder is moving: the copy would go to the old one */
    if (!datadir_ready(FFD_V120)) { snprintf(g_pix_line, sizeof g_pix_line, "Import the 1.2.0 game files first: pixel mode builds its images in their shapes."); return; }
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
#ifndef __ANDROID__
    if (g_pix_thread) pg_show(PG_RUN, NULL, 0); else pg_failed(-1);
#endif
}
#ifndef __ANDROID__
static void cu_start(void) {
    if (g_cu_thread || g_pix_thread) return;
    if (!datadir_pick_file(g_cu_pick, sizeof g_cu_pick)) return;
    memset(&g_cu_rep, 0, sizeof g_cu_rep);
    memset(&g_pa, 0, sizeof g_pa);
    SDL_SetAtomicInt(&g_cu_state, 1);
    g_cu_mode = 1;
    SDL_PropertiesID tp = SDL_CreateProperties();
    SDL_SetPointerProperty(tp, SDL_PROP_THREAD_CREATE_ENTRY_FUNCTION_POINTER, (void *)cu_main);
    SDL_SetStringProperty(tp, SDL_PROP_THREAD_CREATE_NAME_STRING, "custom");
    SDL_SetNumberProperty(tp, SDL_PROP_THREAD_CREATE_STACKSIZE_NUMBER, 8 << 20);
    g_cu_thread = SDL_CreateThreadWithProperties(tp);
    SDL_DestroyProperties(tp);
    if (!g_cu_thread) { SDL_SetAtomicInt(&g_cu_state, 0); snprintf(g_pa.error, sizeof g_pa.error, "Could not start the import."); g_pg = PG_FAILED; cu_page(&g_pgp, 0); return; }
    g_pg = PG_RUN; g_pg_focus = 0; g_pg_x = g_pg_y = -1;
}
#endif
static int value_row(int r) { return r < R_IMPORT || (r == R_DATADIR && dd_value_row()) || r == R_RESTORE; }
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
    if (r == R_VER) return two_versions();
    if (r == R_REMOVE) return two_versions() && g_host.remove_version;
    if (r == R_IMPORT) return g_host.import_files != NULL;
    if (r == R_DATADIR) return datadir_root()[0] != 0;  /* app mode only (the test hosts run without a data folder) */
    if (r == R_RESTORE) return datadir_root()[0] != 0;
    if (r == R_FPS) return g_host.display_rates != NULL;  /* v0.5.0: the window hosts (and Android) */
#ifndef __ANDROID__
    if (r == R_TOUCH || r == R_TSIZE || r == R_TMOVE) return 0;  /* the on-screen gamepad is Android's (FfdActivity) */
#endif
    if (r == R_SAVEIMP) return g_host.save_import != NULL && datadir_root()[0] != 0;
    if (r == R_PIXIMP) return datadir_root()[0] != 0;
    if (r == R_CUSTIMP) return 0;  /* owner 12-19: one import (R_PIXIMP), Android too (custom_android.c runs pixassets.c) */
    if (r == R_CUSTRM) return datadir_root()[0] != 0 && (fs_pix_ready() || fs_custom_ready());  /* owner 12-20: Remove pixel art (all of it) */
    if (r == R_MSTYLE) return datadir_root()[0] != 0 && (pinv()->style[1] || pinv()->style[2]);  /* owner 12-20: hidden until a style is imported */
    if (r == R_LOWLAT && gl1_low_latency_available() == 0) return 0;  /* owner 12-20: this display has no Mailbox mode (was greyed) */
    if (r == R_FONT) return datadir_root()[0] != 0 && fs_font();
    if (r == R_PXSRC0 + PXC_BATTLECHR - 1 || r == R_PXSRC0 + PXC_PORTRAIT - 1) return 0;  /* owner 12-20: in the one Characters row (PXC_FIELDCHR) */
    if (r == R_PXPRESET || (r >= R_PXSRC0 && r <= R_PXVARIANTS)) {  /* issue #17: with Pixel mode on and some pixel art imported */
        if (!g_settings.pixel_mode || !datadir_root()[0] || !(pix_available() || fs_custom_ready())) return 0;
        /* owner 12-20: hidden when the choice changes nothing for this player's pixel art (pinv) */
        if (r >= R_PXSRC0 && r <= R_PXSRC_LAST) return pinv_src_has(r - R_PXSRC0 + 1);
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

static int fps_max(void) {  /* the highest rate this display can run */
    int r[32], n = g_host.display_rates ? g_host.display_rates(r, 32) : 0, mx = 0;
    for (int i = 0; i < n; i++) if (r[i] > mx) mx = r[i];
    return mx ? mx : 60;
}
static int fps_even(int fr, float hz) { float q = hz / (float)fr; return q >= 0.99f && fabsf(q - roundf(q)) < 0.02f * q; }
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
static const char *row_off(int r) {
    const settings_t *S = &g_settings;
    switch (r) {
    case R_WINPOP: case R_WINR: case R_WING: case R_WINB: case R_WINRESET:  /* owner 12-20 (a): the game draws an i-mode style's windows in its own bands */
        return v2_style_now() ? "The i-mode menu style has its own colours." : NULL;
    case R_BPOS: return ctrlui_active() ? NULL : "Only in the controller look: the touch look's battle windows stay where the game puts them.";
    /* B FULLWIDTH-FIT (W 12-20): computed for this window and these settings, not from the setting names */
    case R_BWIDTH: case R_DWIDTH: {
        int lg = r == R_BWIDTH ? S->battle_large : S->dialog_large;
        if (lg && S->scaling == SC_PIXEL && wp_large_works(r == R_BWIDTH, g_pix_w, g_pix_h)) return r == R_BWIDTH ? "Needs battle Size: Standard." : "Needs dialog Size: Standard.";
        return wp_no_change(r, g_pix_w, g_pix_h, ctrlui_active()) ? "The windows already reach the screen edges on this screen." : NULL;
    }
    case R_BSIZE: case R_DSIZE:
        if (S->scaling != SC_PIXEL) return "Needs Picture size: Pixel-perfect (Display).";
        return wp_large_works(r == R_BSIZE, g_pix_w, g_pix_h) ? NULL : "On this screen Large is not larger than Standard.";
    case R_LOWLAT: return gl1_low_latency_available() == 0 ? "This display has no Mailbox mode: pictures are shown as with VSync." : !S->vsync ? "Needs VSync on." : NULL;
    case R_SIZE: return S->window_mode == WM_BORDERLESS ? "Borderless fullscreen fills the desktop. The window size is set in a window (Window mode)." : NULL;
    case R_TSIZE: case R_TMOVE: return S->touch_controls == 0 ? "Needs Touch controls on." : NULL;
    case R_FZOOM: return S->pixel_mode && pix_available() && !S->pix_zoom ? "Pixel mode keeps the field at 1x, every pixel the same size (Pixel Mode > Field zoom in Pixel mode)." : NULL;
    default: return NULL;
    }
}
/* Fable 12-20 (v2t_choose): a touch choice steps change() until the row shows it; the settings are applied once at the end, not for each
 * value passed on the way */
static int g_apply_defer, g_apply_pending;
static void apply_settings(void) { if (g_apply_defer) g_apply_pending = 1; else settings_apply_enhancements(); }
static void change(int d) {
    if (row_off(g_sel)) return;  /* greyed: nothing to change (row_off) */
    if (g_sel >= R_PXMISSING && g_sel <= R_PXVARIANTS) {  /* owner 12-19 rule rows (owner 12-20: the Map switch rule row is gone, 95 % covered is fixed) */
        if (g_sel == R_PXMISSING) g_settings.pix_missing = !g_settings.pix_missing;
        else if (g_sel == R_PXGRID) g_settings.pix_smooth = !g_settings.pix_smooth;
        else if (g_sel == R_PXZOOM) g_settings.pix_zoom = !g_settings.pix_zoom;
        else if (g_sel == R_PXCOLOURS) g_settings.pix_c120 = !g_settings.pix_c120;
        else g_settings.pix_novariants = !g_settings.pix_novariants;
        apply_settings();
        return;
    }
    if (g_sel >= R_PXSRC0 && g_sel <= R_PXSRC_LAST) {  /* issue #17: Auto / i-mode / Your art / 1.2.0 (no i-mode where the importer makes none) */
        int c = g_sel - R_PXSRC0 + 1, *v = &g_settings.pix_src[c];
        *v = *v == PXS_ORIG ? PXS_AUTO : PXS_ORIG; (void)d;  /* owner 12-20: Pixel art / HD Redrawn art */
        if (c == PXC_FIELDCHR) g_settings.pix_src[PXC_BATTLECHR] = g_settings.pix_src[PXC_PORTRAIT] = *v;  /* Characters: every place they appear */
        g_settings.pix_preset = settings_pix_preset_of(&g_settings);  /* M's recheck 2: all back to Pixel art = Full again */
        apply_settings();
        return;
    }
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
    case R_FPS: {  /* v0.5.0: the choices this display can run, then "Display rate" (0) */
        int ok[FRAME_RATE_COUNT], n = 0, mx = fps_max();
        for (int i = 0; i < FRAME_RATE_COUNT; i++) if (k_frame_rates[i] == 0 || k_frame_rates[i] <= mx + 1) ok[n++] = k_frame_rates[i];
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
    case R_EXP: case R_GIL: case R_JP: {  /* Off, 0.5x .. 4x in steps of 0.5x, wrapping like the other rows (owner v0.1.5: Off) */
        int *v = g_sel == R_EXP ? &g_settings.exp_rate : g_sel == R_GIL ? &g_settings.gil_rate : &g_settings.jp_rate;
        *v = ((*v / 50 + d + 9) % 9) * 50;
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
    case R_IMPORT: if (d > 0) { memset(g_held, 0, sizeof g_held); g_host.import_files(); } break;
    case R_SAVEIMP: if (d > 0) { memset(g_held, 0, sizeof g_held); g_save_ok = g_host.save_import(g_save_msg, sizeof g_save_msg) == 0; } break;
    case R_SAVEEXP: if (d > 0) { memset(g_held, 0, sizeof g_held); g_save_ok = g_host.save_export(g_save_msg, sizeof g_save_msg) == 0; } break;
    case R_PIXIMP:
        if (d > 0) {
            memset(g_held, 0, sizeof g_held);
#ifdef __ANDROID__
            custom_android_start(0);  /* owner 12-19: Folder / Zip, the copy, then the one import (custom_android.c -> pixassets.c) */
#else
            pg_open();
#endif
        }
        break;
    case R_PIXEL: if (pix_available()) { g_settings.pixel_mode = !g_settings.pixel_mode; apply_settings(); } break;
    case R_FONT: g_settings.font_custom = !g_settings.font_custom; apply_settings(); break;  /* live (W 12-20: font.c font_custom_set) */
    case R_PXPRESET:  /* issue #17: Full (every source Auto), Characters (field characters + party pixel, the rest 1.2.0), Custom (the rows as set) */
        g_settings.pix_preset = (g_settings.pix_preset + d + 3) % 3;
        for (int c = 1; c < PXC_COUNT && g_settings.pix_preset < 2; c++)
            g_settings.pix_src[c] = g_settings.pix_preset == 0 || c == PXC_FIELDCHR || c == PXC_BATTLECHR || c == PXC_PORTRAIT ? PXS_AUTO : PXS_ORIG;
        apply_settings();
        break;
    case R_MSTYLE:  /* live (W 12-20: pixpack_refresh); owner 12-20: only the styles imported */
        for (int i = 0; i < 3; i++) { g_settings.menu_style = (g_settings.menu_style + (d < 0 ? 2 : 1)) % 3; if (pinv_style_ok(g_settings.menu_style)) break; }
        apply_settings();
        break;
#ifdef __ANDROID__
    case R_CUSTIMP: if (d > 0) { memset(g_held, 0, sizeof g_held); custom_android_start(0); } break;
#else
    case R_CUSTIMP: if (d > 0) { memset(g_held, 0, sizeof g_held); cu_start(); } break;
#endif
    case R_CUSTRM:
        if (d <= 0) break;
        if (!g_cu_rm_armed) { g_cu_rm_armed = 1; g_cu_rm_failed = 0; break; }
        g_cu_rm_armed = 0;
        {   /* owner 12-20: Remove pixel art: the whole imported set (the i-mode conversion and the player's art, fonts, styles, variants) */
            int a = pix2010_remove(), b = custom_remove();
            g_cu_rm_failed = a != 0 || b != 0;
        }
        /* Fable 12-20: only what is gone (a removal that failed part way keeps the rest in use) */
        if (!custom_ready()) { unsetenv("FFD_CUSTOM_DIR"); unsetenv("FFD_FONT_FILE"); g_settings.font_custom = 0; g_settings.menu_style = 0; }
        if (!pix2010_ready()) unsetenv("FFD_PIXEL_DIR");
        if (!pix_available()) g_settings.pixel_mode = 0;
        pinv_dirty();
        apply_settings();
        settings_save();
        if (!row_visible(g_sel)) g_sel = R_PIXIMP;
        break;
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
    case R_RUN: g_settings.always_run = !g_settings.always_run; apply_settings(); break;
    case R_TOUCH: g_settings.touch_controls = (g_settings.touch_controls + d + 3) % 3; break;  /* FfdActivity polls it (touch_android.c) */
    case R_TSIZE: {
        static const int k[6] = {70, 85, 100, 115, 130, 150};
        int i = 2;
        for (int j = 0; j < 6; j++) if (k[j] == g_settings.touch_size) i = j;
        i += d;
        g_settings.touch_size = k[i < 0 ? 0 : i > 5 ? 5 : i];
        break;
    }
    case R_TMOVE: g_settings.touch_dpad = !g_settings.touch_dpad; break;  /* issue #7: polled by the overlay (touch_android.c) */
    case R_DEADZONE: remap_deadzone_pct = remap_deadzone_pct + 5 * d < 10 ? 10 : remap_deadzone_pct + 5 * d > 50 ? 50 : remap_deadzone_pct + 5 * d;
        apply_settings(); break;
    case R_REMAP: if (d > 0) rm_open(); break;
    case R_WINRESET: if (d > 0) { g_settings.window_color = WINDOW_COLOR_DEFAULT; apply_settings(); } break;
    case R_REFILL: case R_ADDGIL: {
        int k = g_sel == R_REFILL ? 0 : 1;
        if (d <= 0) break;
        if (!g_help_armed[k]) { g_help_armed[k] = 1; g_help_result[k] = 2; break; }
        g_help_armed[k] = 0;
        g_help_result[k] = g_host.game_helper(k == 0 ? HELPER_REFILL : HELPER_ADD_GIL);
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
    if (r != g_sel) g_quit_armed = g_remove_armed = g_bk_armed = g_help_armed[0] = g_help_armed[1] = 0;
    g_sel = r;
}

/* ---- the "Remap buttons" page (owner 12-12, remap.h): rows = the actions, columns gamepad / key 1 / key 2; Reset and Back at the foot.
 * A on a cell waits 5 s for the next pad button (gamepad column) or key (key columns); F1 / the pad's Back cancel; a clash swaps. */
static void rm_press(int pb) {
    if (g_rm_wait) return;
    switch (pb) {
    case PB_UP: g_rm_sel = (g_rm_sel + RMR_ROWS - 1) % RMR_ROWS; break;
    case PB_DOWN: g_rm_sel = (g_rm_sel + 1) % RMR_ROWS; break;
    case PB_LEFT: if (g_rm_col > 0) g_rm_col--; break;
    case PB_RIGHT: if (g_rm_col < 2) g_rm_col++; break;
    case PB_A:
        if (g_rm_sel == RMR_BACK) g_rm = 0;
        else if (g_rm_sel == RMR_RESET) { remap_defaults(); snprintf(g_rm_msg, sizeof g_rm_msg, "Buttons and keys reset to the defaults."); }
        else { g_rm_wait = 1; g_rm_since = g_rm_now; g_rm_msg[0] = 0; }
        break;
    case PB_B: case PB_START: g_rm = 0; break;
    default: break;
    }
}
int settings_ui_capture_pad(int b) {
    if (!g_open || !g_rm || !g_rm_wait) return 0;
    g_rm_wait = 0;
    if (b == SDL_GAMEPAD_BUTTON_BACK && !(g_rm_col == 0 && g_rm_sel == RM_MENU)) { snprintf(g_rm_msg, sizeof g_rm_msg, "Cancelled."); return 1; }
    if (g_rm_col != 0) { snprintf(g_rm_msg, sizeof g_rm_msg, "That column takes a key: press a key on the keyboard."); return 1; }
    if (!remap_pad_name(b)[0]) { snprintf(g_rm_msg, sizeof g_rm_msg, "That button cannot be used."); return 1; }  /* Fable N16: Guide, Misc2-6 have no settings.ini name (saved as none) */
    remap_bind_pad(g_rm_sel, b);
    snprintf(g_rm_msg, sizeof g_rm_msg, "%s: %s", remap_action_label(g_rm_sel), remap_pad_name(b));
    memset(g_held, 0, sizeof g_held);
    return 1;
}
int settings_ui_capture_key(int sc) {
    if (!g_open || !g_rm || !g_rm_wait) return 0;
    g_rm_wait = 0;
    if (sc == SDL_SCANCODE_AC_BACK || (sc == SDL_SCANCODE_F1 && !(g_rm_col != 0 && g_rm_sel == RM_MENU))) { snprintf(g_rm_msg, sizeof g_rm_msg, "Cancelled."); return 1; }  /* B: Android Back cancels, never bound */
    if (g_rm_col == 0) { snprintf(g_rm_msg, sizeof g_rm_msg, "That column takes a gamepad button."); return 1; }
    remap_bind_key(g_rm_sel, g_rm_col - 1, sc);
    snprintf(g_rm_msg, sizeof g_rm_msg, "%s: %s", remap_action_label(g_rm_sel), remap_key_name(sc));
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
    case PB_A: if (g_sel == R_DATADIR) dd_activate(); else if (g_sel == R_RESTORE) bk_activate(); else if (g_sel == R_REMAP) rm_open(); else change(1); break;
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
    int dir = pb == PB_UP || pb == PB_DOWN || pb == PB_LEFT || pb == PB_RIGHT;
    if (pb == PB_Y && v2_on() && !g_rm) { v2_peek(down); return; }  /* hold to see the game */
    if (pb == PB_X && v2_on() && !g_rm) { v2_big(down); return; }   /* hold: the preview larger */
    if (!down) { g_held[pb] = 0; return; }
    if (g_held[pb]) return;
#ifndef __ANDROID__
    if (g_pg) { pg_press(pb); return; }
#else
    if (g_upd) { upd_press(pb); return; }
#endif
    if (dir) { g_held[pb] = 1; g_next_repeat[pb] = ms + 400; }
    press(pb);
}

/* owner 12-20 (ORCH): Auto's look follows the input in the open menu too, so the menu switches layout at once (the selected row is shared);
 * padui's hold still applies (a menu over a battle keeps the controller look until the field) */
/* M's RP5 pass 12-20: the press that switches the open menu from the touch layout to the controller layout only switches (DOWN moved the
 * hand a row, UP on the first row wrapped to the last); its release is dropped too. A touch that switches to the touch layout acts where it lands */
static int v2t_on(void);
static unsigned char g_switch_up[PB_COUNT];
static int switch_press(int pb, int down, int src) {
    if (pb < 0 || pb >= PB_COUNT) return 0;
    if (!down) { if (g_switch_up[pb]) { g_switch_up[pb] = 0; return 1; } return 0; }
    if (!g_open) return 0;
    const int touch_before = v2_on() && v2t_on();
    ctrlui_input(src);
#ifdef __ANDROID__
    const int page = g_upd;
#else
    const int page = g_pg;
#endif
    if (touch_before && !v2t_on() && !page) { g_switch_up[pb] = 1; return 1; }  /* (a page looks the same in both: the press counts) */
    return 0;
}
void settings_ui_button(int pb, int down, uint64_t ms) { if (switch_press(pb, down, KEYS_GAMEPAD)) return; ui_button(pb, down, ms, 0); }
void settings_ui_key(int pb, int down, uint64_t ms) { if (switch_press(pb, down, KEYS_KEYBOARD)) return; ui_button(pb, down, ms, 1); }
/* owner 12-20: Android's Back (and the overlay's menu handle) goes one level up, as the menu's B: a Yes / No window or pop-up closes, the
 * rows go back to the categories, the remap page back to the menu, then the menu closes. Not a pad press: Auto's look stays */
void settings_ui_back(uint64_t ms) {
    if (!g_open) return;
    ui_button(PB_B, 1, ms, 0);
    ui_button(PB_B, 0, ms, 0);
}

void settings_ui_update(uint64_t ms) {
    g_rm_now = ms;
    if (!g_open) return;
#ifndef __ANDROID__
    pg_poll();
#endif
    if (g_rm_wait && ms - g_rm_since > 5000) { g_rm_wait = 0; snprintf(g_rm_msg, sizeof g_rm_msg, "No button pressed: unchanged."); }
    static int no_rep = -1;  /* TEST FFD_TEST_NO_REPEAT: scripted presses on a slow software render (4K Xvfb) never auto-repeat */
    if (no_rep < 0) no_rep = test_getenv("FFD_TEST_NO_REPEAT") != NULL;
    for (int b = PB_UP; b <= PB_RIGHT && !no_rep; b++)
        if (g_held[b] && ms >= g_next_repeat[b]) {
            /* a stall (a slow fullscreen switch) can hold back the key-up event: do not repeat for the time we were away */
            if (ms - g_next_repeat[b] > 250) { g_next_repeat[b] = ms + 400; continue; }
            g_next_repeat[b] = ms + 90;
            g_ui_inputs++;
            press(b);
        }
}

static const int *g_tab_rect_ext(int g);
static int inside(const int r[4], float x, float y) { return r[2] > 0 && x >= r[0] && x < r[0] + r[2] && y >= r[1] && y < r[1] + r[3]; }

void settings_ui_pointer_reset(void) { g_last_x = g_last_y = -1; }

void settings_ui_pointer_press(float x, float y, int down) {
    g_ui_inputs++;
    if (g_open && down) ctrlui_input_pointer();  /* (Auto: touch / mouse, see settings_ui_button) */
    if (g_open && v2_on() && !g_rm) v2_pointer_press(x, y, down);
}
void settings_ui_pointer(float x, float y, int click) {
    if (!g_open) return;
    if (click) g_ui_inputs++;  /* a move alone: the touch layout's key sees what it changes (a held button, the row under a mouse) */
    /* the first position after opening or a window change is only noted: a resize moves the pointer relative to the
     * window without the user touching the mouse */
    int moved = g_last_x >= 0 && (x != g_last_x || y != g_last_y);
    g_last_x = x;
    g_last_y = y;
    if (!click && !moved) return;
#ifdef __ANDROID__
    if (g_upd) {
        int b = g_upd_x < 0 ? -1 : bp_at(x - g_upd_x, y - g_upd_y);
        if (b >= 0) { g_upd_focus = b; if (click) upd_press(PB_A); }
        return;
    }
#endif
#ifndef __ANDROID__
    g_pg_keys = 1;
    if (g_pg) {
        int b = g_pg == PG_RUN || g_pg_x < 0 ? -1 : bp_at(x - g_pg_x, y - g_pg_y);
        if (b >= 0) { g_pg_focus = b; if (click) pg_press(PB_A); }
        return;
    }
#endif
    if (click && SDL_getenv("FFD_LOG_TOUCH")) rt_log("settings_ui: click %.0f %.0f, panel %d %d %d %d\n", x, y, (int)g_px, (int)g_py, (int)g_pw, (int)g_ph);
    if (v2_on() && !g_rm) { v2_pointer(x, y, click); return; }
    if (click)
        for (int g = 0; g < NGROUPS; g++) if (inside(g_tab_rect_ext(g), x, y)) { g_tab = g; g_tab = (g_tab + NGROUPS - 1) % NGROUPS; tab_step(1); return; }
    for (int r = 0; r < R_COUNT; r++) {
        if (!row_visible(r) || !inside(g_row_rect[r], x, y)) continue;
        select_row(r);
        if (!click) return;
        if (r == R_DATADIR && !(value_row(r) && (inside(g_left_rect[r], x, y) || inside(g_right_rect[r], x, y)))) { dd_activate(); return; }
        if (r == R_RESTORE && !inside(g_left_rect[r], x, y) && !inside(g_right_rect[r], x, y)) { bk_activate(); return; }
        if (value_row(r) && inside(g_left_rect[r], x, y)) change(-1);
        else if (!value_row(r) || x >= g_left_rect[r][0]) change(1);  /* the value or its > arrow; action rows anywhere */
        return;
    }
    if (click && (x < g_px || y < g_py || x >= g_px + g_pw || y >= g_py + g_ph)) settings_ui_close();  /* outside */
}

/* ------------------------------------------------------------------ drawing */
static const char *const k_pxcat_names[PXC_COUNT] = {"", "Map tiles", "Characters", "Party in battle", "Monsters", "Battle backgrounds",
                                                     "Effects", "Title cards", "Menu portraits", "Icons", "Damage numbers"};
static const char *row_label(int r) {
    if (r >= R_PXSRC0 && r <= R_PXSRC_LAST) return k_pxcat_names[r - R_PXSRC0 + 1];
    if (r == R_PXPRESET) return "Preset";
    if (r == R_PXMISSING) return "Missing art";
    if (r == R_PXGRID) return "Pixel grid";
    if (r == R_PXZOOM) return "Field zoom in Pixel mode";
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
    case R_FZOOM: return "Field zoom";
    case R_TURNMARK: return "Turn marker";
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
    case R_ENC: return "Encounter rate";
    case R_BSPEED: return "Battle speed";
    case R_INVINCIBLE: return "Invincible";
    case R_DIFF: return "Difficulty";
    case R_LVCAP: return "Level cap";
    case R_RUN: return "Always run";
    case R_TOUCH: return "Touch controls";
    case R_TSIZE: return "Touch controls size";
    case R_TMOVE: return "Touch movement";
    case R_DEADZONE: return "Stick dead zone";
    case R_REMAP: return "Remap buttons...";
    case R_WINRESET: return "Reset menu colour";
    case R_WINPOP: return "Menu colour...";
    case R_CHEATS: return "Cheats...";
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
#ifdef __ANDROID__
        if (custom_android_line()) return custom_android_line();  /* M 12-18: copying / importing / why it failed */
#endif
        return SDL_GetAtomicInt(&g_cu_state) == 1 ? "Importing the custom assets..." : "Import custom assets (folder or zip)...";
    case R_CUSTRM: return g_cu_rm_armed ? "Remove the pixel art? Press again" : g_cu_rm_failed ? "Could not remove all of the pixel art (see the log)" : "Remove pixel art";
    case R_PIXIMP: {
        pix_poll();
#ifndef __ANDROID__
        if (SDL_GetAtomicInt(&g_cu_state) == 1) return "Importing the pixel assets...";
        return "Import Final Fantasy Legends Pixel Assets (i-mode)...";  /* owner 12-19: the name stays; it takes art + fonts too */
#else
        return custom_android_running() ? "Importing the pixel assets..." : "Import Final Fantasy Legends Pixel Assets (i-mode)...";  /* Android: the help line shows the steps */
#endif
    }
    case R_SHORTCUT: return "Home-screen shortcut...";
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

static void row_value(int r, char *out, size_t n) {
    if (r == R_PXMISSING) { snprintf(out, n, "%s", g_settings.pix_missing ? "Half size" : V2_HD " as is"); return; }
    if (r == R_PXGRID) { snprintf(out, n, "%s", g_settings.pix_smooth ? "Smooth" : "Sharp"); return; }
    if (r == R_PXZOOM) { snprintf(out, n, "%s", g_settings.pix_zoom ? "Allowed" : "Locked to 1x"); return; }
    if (r == R_PXCOLOURS) { snprintf(out, n, "%s", g_settings.pix_c120 ? V2_HD " colours" : "i-mode"); return; }
    if (r == R_PXVARIANTS) { snprintf(out, n, "%s", g_settings.pix_novariants ? "Off" : "On"); return; }
    if (r >= R_PXSRC0 && r <= R_PXSRC_LAST) { snprintf(out, n, "%s", g_settings.pix_src[r - R_PXSRC0 + 1] == PXS_ORIG ? V2_HD_ART : "Pixel art"); return; }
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
        if (g_settings.scaling == SC_PIXEL && g_pix_w > 0 && g_pix_h > 0) {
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
    case R_MUSRES: snprintf(out, n, "%s", g_settings.music_resume ? "Continue" : "Restart"); break;
    case R_FILTER: { static const char *v[3] = {"Original", "Sharp", "Nearest"}; snprintf(out, n, "%s", v[g_settings.filter]); break; }
    case R_SS: snprintf(out, n, "%s", g_settings.supersample == 2 ? "2x" : "Off"); break;
    case R_POST: { static const char *v[3] = {"Off", "CRT-lite", "Sharp pixels"}; snprintf(out, n, "%s", v[g_settings.post]); break; }
    case R_WS: { static const char *v[WS_COUNT] = {"Off", "16:9", "21:9", "Fit window"}; snprintf(out, n, "%s", v[g_settings.widescreen]); break; }
    case R_SCALING: snprintf(out, n, "%s", g_settings.scaling == SC_PIXEL ? "Pixel-perfect" : "Fit"); break;
    case R_BWIDTH: snprintf(out, n, "%s", g_settings.battle_full ? "Full" : "Compact"); break;
    case R_BPOS: snprintf(out, n, "%s", g_settings.battle_lower ? "Lower" : "Standard"); break;
    case R_BSIZE: snprintf(out, n, "%s", g_settings.battle_large ? "Large" : "Standard"); break;
    case R_DWIDTH: snprintf(out, n, "%s", g_settings.dialog_full ? "Full" : "Compact"); break;
    case R_DPOS: snprintf(out, n, "%s", g_settings.dialog_lower ? "Lower" : "Standard"); break;
    case R_DSIZE: snprintf(out, n, "%s", g_settings.dialog_large ? "Large" : "Standard"); break;
    case R_TURNMARK: snprintf(out, n, "%s", g_settings.turn_marker == 1 ? "Above head" : g_settings.turn_marker == 0 ? "Side" : "Auto"); break;
    case R_WINR: case R_WING: case R_WINB: snprintf(out, n, "%d", g_settings.window_color >> (r == R_WINR ? 10 : r == R_WING ? 5 : 0) & 31); break;
    case R_FZOOM: { static const char *v[FZ_COUNT] = {"Off", "1.25x", "1.5x"};
        if (g_settings.pixel_mode && pix_available() && g_settings.field_zoom && !g_settings.pix_zoom) snprintf(out, n, "Off (pixel mode)");
        else snprintf(out, n, "%s", v[g_settings.field_zoom]);
        break; }
    case R_PIXEL: snprintf(out, n, "%s", !pix_available() ? "Import the assets first" : g_settings.pixel_mode ? "On" : "Off"); break;
    case R_FONT: snprintf(out, n, "%s", g_settings.font_custom ? "Custom" : "Game"); break;  /* live (W 12-20) */
    case R_PXPRESET: { static const char *const v[3] = {"Full", "Characters only", "Custom"}; snprintf(out, n, "%s", v[g_settings.pix_preset % 3]); break; }
    case R_MSTYLE: { static const char *const nm[3] = {V2_HD, "i-mode thin", "i-mode thick"};  /* live (W 12-20) */
        snprintf(out, n, "%s", nm[g_settings.menu_style % 3]); break; }
    case R_FF: snprintf(out, n, "%dx", g_settings.ff_speed); break;
    case R_FFMODE: snprintf(out, n, "%s", g_settings.ff_mode ? "Toggle" : "Hold"); break;
    case R_MOTION: snprintf(out, n, "%s", g_settings.motion_smoothing ? "On" : "Off"); break;
    case R_EXP: settings_rate_text(g_settings.exp_rate, out, (int)n); break;
    case R_GIL: settings_rate_text(g_settings.gil_rate, out, (int)n); break;
    case R_JP: settings_rate_text(g_settings.jp_rate, out, (int)n); break;
    case R_ENC: settings_rate_text(g_settings.encounter_rate, out, (int)n); break;
    case R_BSPEED: settings_rate_text(g_settings.battle_speed, out, (int)n); break;
    case R_INVINCIBLE: snprintf(out, n, "%s", g_settings.invincible ? "On" : "Off"); break;
    case R_DIFF: { static const char *const v[3] = {"Easy", "Normal", "Hard"}; snprintf(out, n, "%s", v[g_settings.difficulty]); break; }
    case R_LVCAP: snprintf(out, n, "LV %d", g_settings.level_cap); break;
    case R_RUN: snprintf(out, n, "%s", g_settings.always_run ? "On" : "Off"); break;
    case R_TOUCH: { static const char *v[3] = {"Off", "Auto", "Always"}; snprintf(out, n, "%s", v[g_settings.touch_controls]); break; }
    case R_TSIZE: snprintf(out, n, "%d %%", g_settings.touch_size); break;
    case R_TMOVE: snprintf(out, n, "%s", g_settings.touch_dpad ? "D-pad" : "Stick"); break;
    case R_DEADZONE: snprintf(out, n, "%d %%", remap_deadzone_pct); break;

    case R_CUI: { static const char *v[3] = {"Off", "Auto", "On"}; snprintf(out, n, "%s", v[g_settings.controller_ui]); break; }
    case R_GLYPH: { static const char *v[BG_COUNT] = {"Auto", "Xbox", "PlayStation", "Nintendo", "Keyboard"}; snprintf(out, n, "%s", v[g_settings.button_glyphs]); break; }
    case R_UPSCALE: { static const char *v[UP_COUNT] = {"Off", "Scale2x", "Scale3x", "xBR 4x", "xBRZ 3x", "xBRZ 4x"}; snprintf(out, n, "%s", v[g_settings.upscale]); break; }
    default: out[0] = 0; break;
    }
}

static const char *row_help(int r) {
    { const char *o = row_off(r); if (o) return o; }  /* greyed: why, and what turns it on */
    if (r == R_PXMISSING) return pinv_missing_help(-1);
    if (r == R_PXGRID) return "Sharp: with Motion smoothing, characters move in whole pixel-art pixels, so they never sit half a pixel off the map. Smooth: every in-between step.";
    if (r == R_PXZOOM) return "Locked: the field stays at 1x in Pixel mode, every pixel the same size. Allowed: Field zoom (Display) applies, the pixels a little smaller.";
    if (r == R_PXCOLOURS) return fs_colours_made() ? "i-mode: the 2010 colours. HD Redrawn colours: the pixel art recoloured to the HD Redrawn colours where the two games differ (red water turns blue)."
                                                        : "HD Redrawn colours needs the pixel art imported again (Import pixel art): the import makes the recoloured pictures.";
    if (r == R_PXVARIANTS) return "Your map sheets made for one map only (custom/variants). Off: those maps use the shared sheet. From the next map.";
    if (r >= R_PXSRC0 && r <= R_PXSRC_LAST)
        return "Pixel art: the pixel art you imported, and the HD Redrawn art where it has none. HD Redrawn art: the game's own art.";  /* owner 12-20: no art sets named */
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
    case R_VSYNC: return "Off may tear; the game still runs at 60 frames per second.";
    case R_FPS: {  /* even = the display's refresh is a whole multiple of the rate (within 1 %) */
        static char h[200];
        float hz = g_host.display_hz ? g_host.display_hz() : 0;
        int fr = g_settings.frame_rate ? g_settings.frame_rate : (int)(hz + 0.5f), d = hz > 1 ? (int)(hz + 0.5f) : 0;
        if (d && fr > 0 && fps_even(fr, hz)) snprintf(h, sizeof h, "Pictures per second. The game runs 30 steps a second; motion smoothing fills the frames between.");
        else if (d && fr > 0) {
            char ev[64] = ""; int k = 0;
            for (int i = 0; i < FRAME_RATE_COUNT; i++) if (k_frame_rates[i] && k_frame_rates[i] <= d + 1 && fps_even(k_frame_rates[i], hz)) k += snprintf(ev + k, sizeof ev - (size_t)k, "%s%d", k ? ", " : "", k_frame_rates[i]);
            snprintf(h, sizeof h, "Uneven on this %d Hz display: frames alternate in length. Even here: %s, Display rate.", d, ev);
        } else snprintf(h, sizeof h, "Pictures per second. The game runs 30 steps a second; motion smoothing fills the frames between.");
        return h; }
    case R_LOWLAT: return gl1_low_latency_available() == 0 ? "This display has no Mailbox mode: pictures are shown as with VSync."
#ifdef __ANDROID__
                                                           : "Shows each picture sooner (Mailbox mode); may stutter on some devices. Off by default here.";
#else
                                                           : "Shows each picture sooner with VSync on (Mailbox mode). Applies at once.";
#endif
    case R_VOLUME: return "All of the game's sound. Music and sound effect volumes are in the game's own Config menu.";
    case R_PAUSE: return "Pause the game and its sound while another window has the focus.";
    case R_MUSRES: return "Continue: after a battle the area's music goes on from where it was. Restart: it starts over, as in the original game.";
    case R_FILTER: return g_settings.pixel_mode && pix_available() ? "Original = the game's smoothing; Sharp = crisp, even pixels; Nearest = hard pixels. With Pixel mode on, the pixel art stays sharp in Original and Sharp; Nearest makes its pixels hard. The HD Redrawn art follows all three."
                                                         : "Original = the game's smoothing; Sharp = crisp, even pixels; Nearest = hard pixels.";
    case R_SS: return "2x draws the picture at twice the size and averages it down: smoother edges, more GPU work.";
    case R_POST: return "CRT-lite adds scanlines; Sharp pixels draws the game at 640x384 and scales it up crisply.";
    case R_WS: return "A wider picture on the field, world map, menus and battles.";
    case R_BWIDTH: return "Compact: the battle windows keep Fit's layout, centred. Full: they reach the screen edges. Only changes something with Pixel-perfect and Size Standard.";
    case R_BPOS: return "Lower: the battle windows sit closer to the bottom edge. Only changes the Controller look's battle windows.";
    case R_BSIZE: return "Large: the battle windows about as big as with Fit, with a margin (the battle stays pixel-perfect). Only changes something with Pixel-perfect where Fit is larger.";
    case R_DWIDTH: return "Compact: the message window keeps Fit's width, centred. Full: it reaches the screen edges. Only changes something with Pixel-perfect and Size Standard. Starts with the next message.";
    case R_DPOS: return "Lower: a message at the bottom sits closer to the bottom edge. Messages at the top stay.";
    case R_DSIZE: return "Large: the message window about as big as with Fit, with a margin (the game stays pixel-perfect). Only changes something with Pixel-perfect where Fit is larger. Starts with the next message.";
    case R_SCALING: return gl1_pixel_pending() ? "The open message keeps its size: the change shows when it closes."
                                               : "Pixel-perfect: whole-number scale, more of the game around the edges. Needs 1280x768 or larger.";
    case R_WINRESET: return "Back to the classic blue (7, 10, 25).";
    case R_WINPOP: return "The colour of the game's menus and this settings menu in the controller look: red, green and blue sliders, as the classic games' Config.";
    case R_CHEATS: return "Refill HP / MP and add 10,000 Gil. Only on the field, with no event, menu or battle running.";
    case R_WINR: case R_WING: case R_WINB: return "The colour of the game's menus and this settings menu in the controller look (red, green and blue, 0 to 31 each; 7, 10, 25 is the classic blue).";
    case R_TURNMARK: return "The battle marker on the member whose turn it is: Auto (above the head with a controller, the original with touch), "
                             "Side (the original, a triangle to their left) or Above head (pointing down, smaller, as in the older Final Fantasy games).";
    case R_FZOOM: return g_settings.pixel_mode && pix_available() && !g_settings.pix_zoom ? "Pixel mode keeps the field at 1x, so every pixel stays the same size (Pixel Mode > Field zoom in Pixel mode)."
                                                                   : "Shows more of towns, dungeons and the world map around you. Menus, battles and buttons keep their size.";
    case R_PIXEL: return pix_available() ? "Draws the Final Fantasy Legends (i-mode) art you imported: map tiles, characters and monsters, 2x and sharp. Maps this art "
                                           "does not cover keep the HD Redrawn art."
                                         : "Import the pixel art first, with the import row on this page.";
#ifdef __ANDROID__
    case R_FFMODE: return "Hold: fast-forward while the button is held. Toggle: each press turns fast-forward on or off (Tab, the right "
                           "trigger, the touch FF button). Opening this menu turns it off.";
    case R_FF: return "Hold the gamepad's right trigger to fast-forward; the sound is muted meanwhile.";
#else
    case R_FFMODE: return "Hold: fast-forward while Tab or the right trigger is held. Toggle: each press turns fast-forward on or off. Opening this menu turns it off.";
    case R_FF: return "Hold Tab or the gamepad's right trigger to fast-forward; the sound is muted meanwhile.";
#endif
    case R_MOTION: return "Smooth 60 fps walking and scrolling on the field (the game steps at 30); one step of display lag.";
    case R_CUI: return "Gamepad and keyboard look: button prompts, no touch buttons. Auto follows the last input. Applies at once.";
    case R_GLYPH: return "Which button icons the controller look shows: Auto follows the last used device.";
    case R_UPSCALE: return g_settings.pixel_mode && pix_available() ? "Smooths pixel art: characters, monsters, icons, map tiles, the title logo. With Pixel mode on it smooths only the HD Redrawn art left in the picture; the pixel art stays sharp."
                                                          : "Smooths pixel art: characters, monsters, icons, map tiles, the title logo. Applies at once.";
    case R_BSPEED: return "Battles run faster all the time (the field is unchanged). 1x = the original game.";
    case R_INVINCIBLE: return "The party takes no HP damage. Not in battles where losing continues the story.";
    case R_DIFF: return "Easy: enemies have 0.75x HP and deal half damage. Hard: 1.5x HP, 1.5x damage. Normal = the original game. "
                        "From the next battle; not in battles where losing continues the story.";
    case R_LVCAP: return g_settings.level_cap == 255
        ? "Party members can level up to 255 and max HP / MP rise past 9999 / 999; past about 200 the 255 stat cap limits the gain. "
          "99 = the original game. A lower cap keeps the EXP."
        : "Party members can level up to this level, with the LV90-99 growth past 99; max HP / MP can pass 9999 / 999. 99 = the original game. "
          "A lower cap keeps the EXP.";
    case R_TOUCH: return "An on-screen gamepad over the game. Auto: shown until a gamepad is used, back at the next touch. Hold its menu button (three lines) "
                         "for opacity, vibration and moving the buttons.";
    case R_TSIZE: return "The size of the on-screen gamepad.";
    case R_TMOVE: return "What the on-screen gamepad moves with. Stick: an analog stick. D-pad: four direction buttons; slide your thumb "
                         "between two for a diagonal.";
    case R_DEADZONE: return "How far the stick must move before it counts (walking, and the stick as a d-pad in menus). 25 % is the default.";
    case R_REMAP: return "Choose the gamepad button and the keyboard keys of every action. F1 and the gamepad's Back button always open this menu.";
    case R_RUN: return "Off: hold the left trigger or Shift to walk twice as fast on the field and the world map (not on the chocobo "
                       "or the airship). On: always walk that fast.";
    case R_REFILL: return "Cheat: every party member's HP and MP to full (KO'd members are not revived). Only on the field, with no event, "
                          "menu or battle running. Press twice.";
    case R_ADDGIL: return "Cheat: adds 10,000 Gil (up to 9,999,999). Only on the field, with no event, menu or battle running. Press twice.";
    case R_ENC: return "The chance of a random battle per step: 2x about halves the steps between battles. Off = none; story battles and bosses always happen.";
    case R_JP: return "AP: the job level progress each battle gives. Battle rewards only; applies from the next battle. 1x = the original game, Off = none.";
    case R_EXP: case R_GIL: return "Battle rewards only; applies from the next battle. 1x = the original game, Off = none.";
    case R_SAVEIMP: return g_save_msg[0] ? g_save_msg : "Choose a save.bin (or a .zip with one inside), e.g. from an older install or another device. It replaces the "
                                                          "save at the next start; the current save is kept as a backup.";
    case R_FONT: return "Custom: the game's text in the font you imported. Characters it lacks use the game's font.";
    case R_MSTYLE: return "The menu windows, hand and arrows from your imported art: HD Redrawn, i-mode thin (eight blue bands, 3 px frame) or i-mode thick (6 px frame). With Pixel mode on.";
    case R_PXPRESET: return "Full: every kind of picture in pixel art where you have it. Characters only: the field characters and the party in pixel art, "
                            "everything else in the HD Redrawn art. Custom: as set in the Art source rows.";
#ifdef __ANDROID__
    case R_CUSTIMP: return "Choose the folder with your pictures and font, or a .zip file (an art pack with Inventory.csv, or PNGs named like the game's textures). They are copied into the data folder; nothing leaves your device.";
#else
    case R_CUSTIMP:
#ifdef __APPLE__  /* M 12-18: the Mac's picker takes a folder or a .zip (mac_pick.m); the SDL picker elsewhere takes files only */
        return "Choose the folder or a .zip with your pictures and fonts (an art pack with Inventory.csv, or PNGs named like "
               "the game's textures). They are copied into the data folder; nothing leaves your device.";
#else
        return "Choose a .zip, or any file in the folder with your pictures and fonts (an art pack with Inventory.csv, or PNGs named like "
               "the game's textures). They are copied into the data folder; nothing leaves your device.";
#endif
#endif
    case R_CUSTRM: return "Deletes all the pixel art you imported from the data folder: the pictures, fonts, menu styles and map variants. "
                          "The game and your saves stay. Import pixel art brings it back.";
    case R_PIXIMP:  /* two help lines at most (M 12-19: the longer text was cut off with "..."; these fill ~90% / ~84%) */
#ifndef __ANDROID__  /* owner 12-19: one import for the i-mode downloads and your own art and font */
#ifdef __APPLE__
        return "Choose a folder or a .zip: i-mode downloads, art (PNGs named like the game's textures, or a folder with Inventory.csv), fonts, "
               "or all. Copied to the data folder; nothing leaves your device.";
#else
        return "Choose a .zip, or a file in its folder: i-mode downloads, art (PNGs named like the game's textures, or a folder with Inventory.csv), "
               "fonts, or all. Copied to the data folder; nothing leaves your device.";
#endif
#endif
#ifdef __ANDROID__
        if (custom_android_line()) return custom_android_line();
        return "Choose a folder or a .zip: i-mode downloads, art (PNGs named like the game's textures, or a folder with Inventory.csv), fonts, "
               "or all. Copied to the data folder; nothing leaves your device.";
#endif
        pix_poll(); return g_pix_line[0] ? g_pix_line : "Choose the folder with your Final Fantasy Legends (i-mode) downloads (the chapter folders with their .sp files). "
                                                         "Its art is converted into the data folder for Pixel mode; nothing leaves your device.";
    case R_SAVEEXP: return g_save_msg[0] ? g_save_msg : "Write a copy of your save (save.bin) to a place you choose, e.g. before uninstalling or to move it to another device.";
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
    case R_IMPORT: return "Add the other version of the game from your Google Play files (choose all its files at once).";
#else
    case R_IMPORT: return "Add the other version of the game from your Google Play files (a folder picker opens).";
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
    if (r == R_PXSRC0 + PXC_FIELDCHR - 1)
        return S->pix_src[PXC_FIELDCHR] == PXS_ORIG ? V2_HD_ART ": the characters in the game's own art, everywhere."
                                                    : "Pixel art: the characters on the field, in battle, in the menus and on the save list.";
    if (r >= R_PXSRC0 && r <= R_PXSRC_LAST)
        return S->pix_src[r - R_PXSRC0 + 1] == PXS_ORIG ? "HD Redrawn art: these pictures in the game's own art." : "Pixel art: the pixel art you imported, and the HD Redrawn art where it has none.";
    switch (r) {
    case R_PXMISSING: return pinv_missing_help(S->pix_missing);
    case R_PXGRID: return S->pix_smooth ? "Smooth: with Motion smoothing, characters move through every in-between step."
                                        : "Sharp: with Motion smoothing, characters move in whole pixel-art pixels, so they never sit half a pixel off the map.";
    case R_PXCOLOURS: if (!fs_colours_made()) return NULL;
        return S->pix_c120 ? "HD Redrawn colours: the pixel art recoloured to the HD Redrawn colours where the two games differ (red water turns blue, the black mage's robe blue). Shapes stay."
                           : "i-mode: the pixel art in its own 2010 colours.";
    case R_PXZOOM: return S->pix_zoom ? "Allowed: Field zoom (Display) applies in Pixel mode, the pixels a little smaller."
                                      : "Locked to 1x: the field stays at 1x in Pixel mode, every pixel the same size.";
    case R_PXVARIANTS: return S->pix_novariants ? "Off: maps with sheets of their own (custom/variants) use the shared sheet. From the next map."
                                                : "On: map sheets made for one map only (custom/variants) are used on that map. From the next map.";
    case R_PXPRESET: return S->pix_preset == 1 ? "Characters only: the characters in pixel art, everything else in the HD Redrawn art."
                          : S->pix_preset == 2 ? "Custom: as set in the Art source rows."
                                               : "Full: every kind of picture in pixel art where you have it.";
    case R_PIXEL: return !pix_available() ? NULL : S->pixel_mode ? "On: draws the Final Fantasy Legends (i-mode) art you imported: map tiles, characters and monsters, 2x and sharp. "
                                                                   "Maps this art does not cover keep the HD Redrawn art." : "Off: the game's HD Redrawn art.";
    case R_FONT: return S->font_custom ? "Custom: the game's text in the font you imported. Characters it lacks use the game's font." : "Game: the game's own font.";
    case R_MSTYLE: return S->menu_style == 1 ? "i-mode thin: the menu windows, hand and arrows from your imported art, eight blue bands and a 3 px frame. With Pixel mode on."
                        : S->menu_style == 2 ? "i-mode thick: the menu windows, hand and arrows from your imported art with a 6 px frame. With Pixel mode on."
                                             : "HD Redrawn: the game's own menu windows, hand and arrows.";
    case R_VSYNC: return S->vsync ? "On: each picture waits for the display, so it never tears." : "Off: pictures may tear; the game still runs at 60 frames per second.";
    case R_LOWLAT: if (gl1_low_latency_available() == 0) return NULL;
#ifdef __ANDROID__
        return S->low_latency ? "On: shows each picture sooner (Mailbox mode); may stutter on some devices." : "Off: the usual presentation (the default here).";
#else
        return S->low_latency ? "On: shows each picture sooner with VSync on (Mailbox mode). Applies at once." : "Off: the usual VSync presentation, a little more delay. Applies at once.";
#endif
    case R_PAUSE: return S->pause_unfocused ? "On: the game and its sound pause while another window has the focus." : "Off: the game keeps running while another window has the focus.";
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
        return S->scaling == SC_PIXEL ? "Pixel-perfect: whole-number scale, more of the game around the edges. Needs 1280x768 or larger." : "Fit: the picture as large as the window allows.";
    case R_FZOOM: if (S->pixel_mode && pix_available() && !S->pix_zoom) return NULL;
        return S->field_zoom ? "Shows more of towns, dungeons and the world map around you. Menus, battles and buttons keep their size." : "Off: the field at the game's own size.";
    case R_BWIDTH: return S->battle_full ? "Full: the battle windows reach the screen edges. Only changes something with Pixel-perfect and Size Standard."
                                         : "Compact: the battle windows keep Fit's layout, centred.";
    case R_BPOS: return S->battle_lower ? "Lower: the battle windows sit closer to the bottom edge. Only changes the Controller look's battle windows."
                                        : "Standard: the battle windows where the game puts them.";
    case R_BSIZE: return S->battle_large ? "Large: the battle windows about as big as with Fit, with a margin (the battle stays pixel-perfect). Only changes something with Pixel-perfect where Fit is larger."
                                         : "Standard: the battle windows at the game's own size.";
    case R_DWIDTH: return S->dialog_full ? "Full: the message window reaches the screen edges. Only changes something with Pixel-perfect and Size Standard. Starts with the next message."
                                         : "Compact: the message window keeps Fit's width, centred. Starts with the next message.";
    case R_DPOS: return S->dialog_lower ? "Lower: a message at the bottom sits closer to the bottom edge. Messages at the top stay." : "Standard: messages where the game puts them.";
    case R_DSIZE: return S->dialog_large ? "Large: the message window about as big as with Fit, with a margin (the game stays pixel-perfect). Only changes something with Pixel-perfect where Fit is larger. Starts with the next message."
                                         : "Standard: the message window at the game's own size. Starts with the next message.";
    case R_TURNMARK: return S->turn_marker == 1 ? "Above head: the turn marker points down over the member whose turn it is, smaller, as in the older Final Fantasy games."
                          : S->turn_marker == 0 ? "Side: the original turn marker, a triangle to the left of the member whose turn it is."
                                                : "Auto: the turn marker above the head with a controller, the original with touch.";
    case R_MOTION: return S->motion_smoothing ? "On: smooth 60 fps walking and scrolling on the field (the game steps at 30); one step of display lag."
                                              : "Off: the field moves in the game's own 30 steps a second.";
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
    case R_RUN: return S->always_run ? "On: always walk twice as fast on the field and the world map (not on the chocobo or the airship)."
                                     : "Off: hold the left trigger or Shift to walk twice as fast on the field and the world map (not on the chocobo or the airship).";
    case R_TOUCH: return S->touch_controls == 0 ? "Off: no on-screen gamepad."
                       : S->touch_controls == 2 ? "Always: the on-screen gamepad stays over the game. Hold its menu button (three lines) for opacity, vibration and moving the buttons."
                                                : "Auto: the on-screen gamepad is shown until a gamepad is used, and back at the next touch. Hold its menu button (three lines) for opacity, vibration and moving the buttons.";
    case R_FFMODE: return S->ff_mode ? "Toggle: each press turns fast-forward on or off. Opening this menu turns it off."
                                     : "Hold: fast-forward while the button is held.";
    case R_TMOVE: return S->touch_dpad ? "D-pad: four direction buttons; slide your thumb between two for a diagonal." : "Stick: the on-screen gamepad moves with an analog stick.";
    default: return NULL;
    }
}

static void draw_row(int r, int y, int h, float s, int t, float big, int mx, int vx, int vw, int aw) {
    int sel = r == g_sel;
    if (sel) ov_fill(&g_cv, mx - (int)(10 * s), y, g_pw - 2 * mx + (int)(20 * s), h, 0xffa06a48u);
    if (sel) ov_outline(&g_cv, mx - (int)(10 * s), y, g_pw - 2 * mx + (int)(20 * s), h, t, 0xffe1f5faU);
    int ty = y + (h - ov_font_height(big)) / 2;
    uint32_t lc = (r == R_QUIT && g_quit_armed) || (r == R_REMOVE && g_remove_armed) || (r == R_RESTORE && g_bk_armed) || (r == R_REFILL && g_help_armed[0]) || (r == R_ADDGIL && g_help_armed[1]) ? 0x60d0ff : 0xffffff;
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
    if (glyph >= 0) {
        int gh = h - 6, st = ctrlui_glyph_style() == CTRLUI_KEYBOARD ? CTRLUI_XBOX : ctrlui_glyph_style();
        ov_glyph_raw(&g_cv, x + (w - ov_glyph_width(gh, st, glyph)) / 2, y + 3, gh, st, glyph);
        return;
    }
    const char *t = sel && g_rm_wait ? (g_rm_col == 0 ? "press a button..." : "press a key...") : text;
    ov_text(&g_cv, x + (w - ov_text_width(big, t)) / 2, y + (h - ov_font_height(big)) / 2, big, t, *text || (sel && g_rm_wait) ? 0xffffff : 0x808080);
}
static int draw_remap(float s, int t, float big, float small, int mx, int y0) {
    (void)t;
    int rh = (int)(26 * s), gap = (int)(10 * s), bottom = g_ph - (int)(118 * s), foot = bottom - 2 * (int)(30 * s) - gap;
    int ax = mx, cw = (g_pw - 2 * mx - (int)(250 * s)) / 3, cx = mx + (int)(250 * s);
    static const char *const head[3] = {"Gamepad", "Key 1", "Key 2"};
    ov_text(&g_cv, ax, y0, small, "Action", 0x80c8ff);
    for (int c = 0; c < 3; c++) ov_text(&g_cv, cx + c * cw + (cw - ov_text_width(small, head[c])) / 2, y0, small, head[c], 0x80c8ff);
    int y = y0 + (int)(24 * s);
    for (int a = 0; a < RM_COUNT; a++, y += rh) {
        int sel = a == g_rm_sel;
        if (sel) ov_fill(&g_cv, mx - (int)(10 * s), y, g_pw - 2 * mx + (int)(20 * s), rh - 2, 0xff4a3428u);
        ov_text(&g_cv, ax, y + (rh - ov_font_height(big)) / 2, big, remap_action_label(a), 0xffffff);
        int b = remap_pad[a], g = remap_pad_ovg(b);
        if (g == OVG_DPAD_UD || g == OVG_DPAD_LR) g = -1;  /* the d-pad arms read better as words */
        char pn[32];
        snprintf(pn, sizeof pn, "%s", b == SDL_GAMEPAD_BUTTON_DPAD_UP ? "D-pad up" : b == SDL_GAMEPAD_BUTTON_DPAD_DOWN ? "D-pad down" :
                 b == SDL_GAMEPAD_BUTTON_DPAD_LEFT ? "D-pad left" : b == SDL_GAMEPAD_BUTTON_DPAD_RIGHT ? "D-pad right" : remap_pad_name(b));
        rm_cell(cx, y, cw - (int)(6 * s), rh - 2, big, sel && g_rm_col == 0, pn, g_rm_wait && sel && g_rm_col == 0 ? -1 : g);
        for (int k = 0; k < 2; k++) rm_cell(cx + (k + 1) * cw, y, cw - (int)(6 * s), rh - 2, big, sel && g_rm_col == k + 1, remap_key_name(remap_key[a][k]), -1);
    }
    ov_fill(&g_cv, mx, foot - gap / 2, g_pw - 2 * mx, 1, 0xff806050u);
    static const char *const footn[2] = {"Reset to defaults", "Back"};
    for (int k = 0; k < 2; k++) {
        int fy = foot + k * (int)(30 * s), sel = g_rm_sel == RMR_RESET + k, h = (int)(26 * s);
        if (sel) ov_fill(&g_cv, mx - (int)(10 * s), fy, g_pw - 2 * mx + (int)(20 * s), h, 0xffa06a48u);
        ov_text(&g_cv, mx, fy + (h - ov_font_height(big)) / 2, big, footn[k], 0xffffff);
    }
    return bottom + (int)(14 * s);
}

static void settings_ui_draw_in(int win_w, int win_h);
void settings_ui_draw(int win_w, int win_h) {  /* owner 12-20: the menu's text in the imported font when Font = Custom (font.c font_menu) */
    if (!g_open) return;
    font_menu = font_custom_on;
    settings_ui_draw_in(win_w, win_h);
    font_menu = 0;
}
static void settings_ui_draw_in(int win_w, int win_h) {
    if (!g_open) return;
    g_pix_w = win_w; g_pix_h = win_h;
#ifndef __ANDROID__
    if (g_pg) { pg_draw(win_w, win_h); return; }
#else
    if (g_upd) { upd_draw(win_w, win_h); return; }
#endif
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
    ov_begin(&g_cv, g_pw, g_ph, 0xf0302018u);  /* dark navy, as the name entry box */
    int t = (int)(2 * s) > 1 ? (int)(2 * s) : 1;
    ov_outline(&g_cv, 0, 0, g_pw, g_ph, t, 0xffe0e0e0u);
    float title = 30 * s, big = 21 * s, small = 17 * s;
    int mx = (int)(32 * s);
    ov_text(&g_cv, mx, (int)(14 * s), title, g_rm ? "Remap buttons" : "Settings", 0xffffff);
    int y0 = (int)(64 * s), vx = (int)(400 * s), vw = g_pw - vx - mx, aw = (int)(40 * s);
    int fy = g_rm ? draw_remap(s, t, big * 0.9f, small, mx, y0) : draw_grouped(s, t, big, small, mx, y0, vx, vw, aw);
    /* help for the selected row, the pending language change, the controls */
    ov_fill(&g_cv, mx, fy - (int)(10 * s), g_pw - 2 * mx, t, 0xff806050u);
    {   /* the help text, wrapped at word breaks onto up to two lines inside the panel (a long path breaks anywhere) */
        const char *h = !g_rm ? row_help(g_sel) : g_rm_msg[0] ? g_rm_msg : g_rm_wait ? "Waiting 5 s. F1 or the gamepad's Back button cancel."
                        : "Up/Down choose an action, Left/Right the column (gamepad, key 1, key 2), A rebind it. A button or key used by another "
                          "action swaps with it.";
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
#ifdef __ANDROID__
    const char *ctl = "D-pad / touch select and change    L / R tab    A choose    B / Select close";
#else
    const char *ctl = "Up/Down select    Left/Right change    Q/E or LB/RB tab    A/Enter choose    B/Esc/F1 close";
#endif
    ov_text(&g_cv, mx, g_ph - (int)(34 * s), small, ctl, 0xa0a0a0);
    gl1_overlay_rgba(g_cv.px, g_pw, g_ph, g_px, g_py);
}

#include "settings_menu.inc"  /* the new menu (owner 12-19): three windows, nine categories */
