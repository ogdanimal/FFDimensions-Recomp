/* Custom asset import on Android (owner 12-18, docs/CUSTOM-ASSETS-PLAN.md; M 12-18). The desktop picks a path and runs custom_import on a
 * thread with its own pages (settings_ui.c cu_start / cu_page); Android has no file dialog for a folder and the importer reads plain files,
 * so FfdActivity asks Folder or Zip, runs the system picker and copies the pick into <data folder>/cu-src (datadir_cu_*). This thread
 * then runs the same custom_import on the copy, deletes the copy and shows the summary in a system dialog with the desktop page's words.
 * settings_ui.c calls: custom_android_start (the row's A), custom_android_line (the row's text while it runs / after a failure) and
 * custom_android_poll (every frame: applies the result, as the desktop's pg_poll). Desktop builds: empty. */
#ifdef __ANDROID__
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>  /* setenv */
#include <string.h>
#include "custom_android.h"
#include "custom_assets.h"
#include "pixassets.h"   /* owner 12-19: the one pixel assets import (i-mode downloads + art + fonts) */
#include "pix2010.h"
#include "../runtime/pixpack.h"
#include "../runtime/font.h"  /* font_custom_set */
#include "datadir.h"
#include "settings.h"
#include "../runtime/runtime.h"  /* rt_log */

static SDL_Thread *g_thread;
static SDL_AtomicInt g_state;   /* 0 idle, 1 running, 2 done, 3 failed, 4 cancelled */
static SDL_AtomicInt g_copied, g_total, g_importing;
static char g_dir[1200], g_pick[1300], g_line[200], g_err[300];
static custom_report_t g_rep;
static pa_report_t g_pa;
static int g_page, g_result;    /* started from a page (settings_ui.c): no system dialogs for the result, kept here for it */

/* "a, b, c and 9 more" (custom/import.txt keeps them all): as settings_ui.c cu_names */
static void names(char *out, size_t n, const char *what, int count, const char *list) {
    char t[200];
    snprintf(t, sizeof t, "%s", list);
    int shown = 1;
    for (const char *q = list; *q; q++) shown += *q == ',';
    if (strlen(list) > 110) {
        char *cut = t + 110;
        while (cut > t && *cut != ',') cut--;
        *cut = 0;
        shown = 1;
        for (const char *q = t; *q; q++) shown += *q == ',';
    }
    if (count > shown) snprintf(out, n, "%s (%d): %s and %d more", what, count, t, count - shown);
    else snprintf(out, n, "%s (%d): %s", what, count, t);
}

/* the desktop summary page's lines (settings_ui.c cu_page), one paragraph each */
static void summary(char *o, size_t n) {
    const custom_report_t *r = &g_rep;
    char l[600];
    size_t k = 0;
#define ADD(s) do { k += (size_t)snprintf(o + k, k < n ? n - k : 0, "%s%s", k ? "\n\n" : "", (s)); } while (0)
    o[0] = 0;
    if (r->total) {
        if (r->total >= 1000) snprintf(l, sizeof l, "%d,%03d pictures", r->total / 1000, r->total % 1000);
        else snprintf(l, sizeof l, "%d picture%s", r->total, r->total == 1 ? "" : "s");
        size_t m = strlen(l);
        for (int i = 0, f = 1; i < CUSTOM_KINDS; i++)
            if (r->n[i]) { m += (size_t)snprintf(l + m, m < sizeof l ? sizeof l - m : 0, "%s%s %d", f ? "\n" : ", ", custom_kind_name(i), r->n[i]); f = 0; }
        /* as settings_ui.c's desktop page (M 12-19) */
        if (r->nvariants) m += (size_t)snprintf(l + m, m < sizeof l ? sizeof l - m : 0, ", map variants %d", r->nvariants);
        if (r->nstyles) m += (size_t)snprintf(l + m, m < sizeof l ? sizeof l - m : 0, ", menu styles %d", r->nstyles);
        ADD(l);
    }
    if (r->font[0]) {
        snprintf(l, sizeof l, "Font: %s (%d characters)\nFont: Custom, after you restart the game. Missing characters use the game's font.", r->font, r->font_chars);
        ADD(l);
    }
    if (r->nkept) { names(l, sizeof l, "Kept the game's own art", r->nkept, r->kept); ADD(l); }
    if (r->nheld) { names(l, sizeof l, "Held for review, not used", r->nheld, r->held); ADD(l); }
    if (r->nunknown) { names(l, sizeof l, "Not used by this game", r->nunknown, r->unknown); ADD(l); }
    if (r->nsize) { names(l, sizeof l, "Wrong size", r->nsize, r->size); ADD(l); }
    if (r->ndamaged) { names(l, sizeof l, "Damaged or changed", r->ndamaged, r->damaged); ADD(l); }
    if (r->total) ADD("Pixel mode: On\nYou will see them from the next map on.");
#undef ADD
}

/* JNI strings: plain 1-3 byte UTF-8 only (a cut name, an emoji: '?'), as settings_ui.c's pixel report */
static void jni_safe(char *s) {
    unsigned char *q = (unsigned char *)s, *w = q;
    while (*q) {
        int l = *q < 0x80 ? 1 : *q >= 0xc2 && *q < 0xe0 ? 2 : *q >= 0xe0 && *q < 0xf0 ? 3 : 0, ok = l > 0;
        for (int i = 1; i < l && ok; i++) ok = (q[i] & 0xc0) == 0x80;
        if (ok) { memmove(w, q, (size_t)l); w += l; q += l; } else { *w++ = '?'; q++; }
    }
    *w = 0;
}

static int SDLCALL cu_main(void *u) {
    (void)u;
    int st = datadir_cu_start(g_dir);
    while (st >= 0 && (st = datadir_cu_state()) == 1) { SDL_SetAtomicInt(&g_total, datadir_cu_total()); SDL_SetAtomicInt(&g_copied, datadir_cu_count()); SDL_Delay(50); }
    if (st != 2 || datadir_cu_path(g_pick, sizeof g_pick) != 0 || !g_pick[0]) {
        if (st != 3) { datadir_cu_error(g_err, sizeof g_err); snprintf(g_pa.error, sizeof g_pa.error, "%s", g_err); }
        datadir_cu_clean(g_dir);
        SDL_SetAtomicInt(&g_state, st == 3 ? 4 : 3);
        return 1;
    }
    rt_log("custom: %d files copied, importing %s\n", datadir_cu_count(), g_pick);
    SDL_SetAtomicInt(&g_importing, 1);
    int rc = pa_import(g_pick, &g_pa);  /* owner 12-19: i-mode downloads and / or art + fonts (pixassets.c), as the desktop */
    g_rep = g_pa.cu;
    datadir_cu_clean(g_dir);
    static char text[4096];
    if (g_page) g_pa.pick[0] = 0;  /* (our own copy's path) */
    else {
    bp_page_t pg;  /* the desktop page's words, as plain lines for the system dialog */
    pa_page(&pg, rc == 0 ? PAP_DONE : PAP_FAILED, "OK", &g_pa, 1);
    size_t o = 0;
    text[0] = 0;
    for (int i = 0; i < pg.n && o + 2 < sizeof text; i++)
        if (pg.line[i].kind != BP_PATH) o += (size_t)snprintf(text + o, sizeof text - o, "%s%s%s", o ? "\n" : "", pg.line[i].left, pg.line[i].right ? pg.line[i].right : "");
    (void)summary;
    jni_safe(text);
    datadir_tree_report(pg.title, text);
    }
    if (rc != 0) snprintf(g_err, sizeof g_err, "%s", g_pa.error[0] ? g_pa.error : g_pa.cu.error[0] ? g_pa.cu.error : "The import failed (see the log).");
    rt_log("custom: import %s\n", rc == 0 ? "done" : g_rep.error);
    SDL_SetAtomicInt(&g_state, rc == 0 ? 2 : 3);
    return rc;
}

int custom_android_running(void) { return g_thread != NULL; }

void custom_android_tidy(void) {
    char p[1300];
    SDL_PathInfo pi;
    if (g_thread || !datadir_root()[0]) return;
    snprintf(p, sizeof p, "%s/cu-src", datadir_root());
    if (SDL_GetPathInfo(p, &pi)) { datadir_cu_clean(p); rt_log("custom: the copy of an import that did not end removed\n"); }
    snprintf(p, sizeof p, "%s/custom.pixel-unzip", datadir_root());
    if (SDL_GetPathInfo(p, &pi)) { custom_rm_tree(p); rt_log("custom: the unpacked .zip of an import that did not end removed\n"); }
}

void custom_android_start(int page) {
    if (g_thread) { g_page |= page; return; }
    g_page = page; g_result = 3;  /* until it runs */
    memset(&g_pa, 0, sizeof g_pa);
    snprintf(g_pa.error, sizeof g_pa.error, "Could not start the import.");
    if (datadir_move_status(NULL, NULL, 0) == DM_RUNNING || datadir_move_status(NULL, NULL, 0) == DM_DONE) return;
    g_line[0] = g_err[0] = 0;
    if (!datadir_ready(FFD_V120)) { snprintf(g_err, sizeof g_err, "Import the 1.2.0 game files first: pixel mode builds its images in their shapes."); snprintf(g_pa.error, sizeof g_pa.error, "%s", g_err); return; }
    snprintf(g_dir, sizeof g_dir, "%s/cu-src", datadir_root());
    memset(&g_rep, 0, sizeof g_rep);
    SDL_SetAtomicInt(&g_copied, 0);
    SDL_SetAtomicInt(&g_total, 0);
    SDL_SetAtomicInt(&g_importing, 0);
    SDL_SetAtomicInt(&g_state, 1);
    g_pa.error[0] = 0; g_result = 0;
    SDL_PropertiesID tp = SDL_CreateProperties();  /* 8 MB of stack: Android's default for a thread is 1 MB */
    SDL_SetPointerProperty(tp, SDL_PROP_THREAD_CREATE_ENTRY_FUNCTION_POINTER, (void *)cu_main);
    SDL_SetStringProperty(tp, SDL_PROP_THREAD_CREATE_NAME_STRING, "custom");
    SDL_SetNumberProperty(tp, SDL_PROP_THREAD_CREATE_STACKSIZE_NUMBER, 8 << 20);
    g_thread = SDL_CreateThreadWithProperties(tp);
    SDL_DestroyProperties(tp);
    if (!g_thread) { SDL_SetAtomicInt(&g_state, 0); snprintf(g_err, sizeof g_err, "Could not start the import."); g_result = 3; snprintf(g_pa.error, sizeof g_pa.error, "%s", g_err); }
}

int custom_android_progress(int *pct) {
    int c = SDL_GetAtomicInt(&g_copied), t = SDL_GetAtomicInt(&g_total);
    if (SDL_GetAtomicInt(&g_importing)) { *pct = pa_progress(); return 2; }
    *pct = t > 0 ? (int)(100LL * c / t) : 0;
    return t > 0;
}
int custom_android_result(const pa_report_t **r) {
    int st = g_result;
    *r = &g_pa;
    if (st) { g_result = 0; g_err[0] = 0; }  /* the page says it, not the row too */
    return st;
}

const char *custom_android_line(void) {
    if (g_thread && SDL_GetAtomicInt(&g_state) == 1) {
        int c = SDL_GetAtomicInt(&g_copied), t = SDL_GetAtomicInt(&g_total);
        if (SDL_GetAtomicInt(&g_importing)) snprintf(g_line, sizeof g_line, "Adding the pixel assets... %d%%", pa_progress());
        else if (t > 0) snprintf(g_line, sizeof g_line, "Copying the files... %d%%", (int)(100LL * c / t));
        else snprintf(g_line, sizeof g_line, "Choose a folder or a .zip file...");
        return g_line;
    }
    if (g_err[0]) { snprintf(g_line, sizeof g_line, "%s", g_err); return g_line; }
    return NULL;
}

void custom_android_poll(void) {
    int st = SDL_GetAtomicInt(&g_state);
    if (!g_thread || st < 2) return;
    SDL_WaitThread(g_thread, NULL);
    g_thread = NULL;
    SDL_SetAtomicInt(&g_state, 0);
    if (g_page) g_result = st;
    if (st != 2) return;
    g_err[0] = 0;
    unsetenv("FFD_FONT_FILE");  /* B review 12-20: a newly imported font replaces the old one's path (as pg_poll does) */
    custom_env();  /* the new folders (unset by a remove before) */
    font_custom_set(g_settings.font_custom, 1);  /* the font file changed: redraw the game's glyphs with it */
    if (g_pa.imode && g_pa.imode_rc == 0) { setenv("FFD_PIXEL_DIR", pix2010_dir(), 1); g_settings.pixel_mode = 1; }
    if (g_pa.custom && g_pa.custom_rc == 0) g_settings.custom_assets = 1;
    if (g_rep.total) g_settings.pixel_mode = 1;
    if (g_rep.font[0]) g_settings.font_custom = 1;
    custom_art_changed();
    settings_apply_enhancements();
    pixpack_reimported();  /* B review 12-20: the pictures already loaded show the new import */
    settings_save();
    rt_log("custom: assets imported (%d pictures, font \"%s\")\n", g_rep.total, g_rep.font);
}
#endif
