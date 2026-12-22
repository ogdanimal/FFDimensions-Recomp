/* One "Import pixel assets" (owner 12-19): see pixassets.h */
#include "pixassets.h"
#include "pix2010.h"
#include "datadir.h"
#include "../runtime/runtime.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>

static SDL_AtomicInt g_phase;  /* 0 the i-mode part, 1 the custom part */
static SDL_AtomicInt g_two;    /* both parts run: each takes half the bar */
int pa_progress(void) {
    int ph = SDL_GetAtomicInt(&g_phase), two = SDL_GetAtomicInt(&g_two);
    int p = ph == 0 ? pix2010_progress() : custom_progress();
    if (!two) return p;
    return ph == 0 ? p / 2 : 50 + p / 2;
}

/* what the folder holds: the i-mode downloads (a .sp, the chapters' data) and / or art (Inventory.csv, a .png, a font) */
typedef struct { int sp, art, depth; } scan_t;
static int ends_ci(const char *s, const char *e) { size_t a = strlen(s), b = strlen(e); return a >= b && !SDL_strcasecmp(s + a - b, e); }
static SDL_EnumerationResult scan_cb(void *u, const char *dir, const char *fname) {
    scan_t *s = u;
    char p[1400];
    snprintf(p, sizeof p, "%s%s", dir, fname);
    SDL_PathInfo pi;
    if (!SDL_GetPathInfo(p, &pi)) return SDL_ENUM_CONTINUE;
    if (pi.type == SDL_PATHTYPE_DIRECTORY) {
        if (s->depth < 12) { s->depth++; SDL_EnumerateDirectory(p, scan_cb, u); s->depth--; }
    } else if (ends_ci(fname, ".sp") || ends_ci(fname, ".jam") || ends_ci(fname, ".jar")) s->sp = 1;
    else if (!SDL_strcasecmp(fname, "Inventory.csv") || ends_ci(fname, ".png") || ends_ci(fname, ".ttf") || ends_ci(fname, ".otf")) s->art = 1;
    return s->sp && s->art ? SDL_ENUM_SUCCESS : SDL_ENUM_CONTINUE;
}
static const char *base_of(const char *p) {
    const char *s = strrchr(p, '/'), *b = strrchr(p, '\\');
    if (b > s) s = b;
    return s ? s + 1 : p;
}
static void up(char *p) {
    char *s = strrchr(p, '/'), *b = strrchr(p, '\\');
    if (b > s) s = b;
    if (s && s != p) *s = 0;
}
static int is_dir(const char *p) { SDL_PathInfo pi; return SDL_GetPathInfo(p, &pi) && pi.type == SDL_PATHTYPE_DIRECTORY; }

int pa_import(const char *pick, pa_report_t *r) {
    memset(r, 0, sizeof *r);
    r->imode_rc = r->custom_rc = -1;
    snprintf(r->pick, sizeof r->pick, "%s", pick ? pick : "");
    SDL_SetAtomicInt(&g_phase, 0);
    SDL_SetAtomicInt(&g_two, 0);
    if (!pick || !*pick) { snprintf(r->error, sizeof r->error, "Nothing was chosen."); return -1; }
    if (datadir_open() != 0) { snprintf(r->error, sizeof r->error, "The data folder could not be opened."); return -1; }
    char src[1300], unz[1300] = "";
    if (ends_ci(pick, ".zip") && !is_dir(pick)) {  /* unpacked once for both parts */
        snprintf(unz, sizeof unz, "%s/custom.pixel-unzip", datadir_root());  /* custom*: the delete guard (custom_assets.c own_path); not custom.unzip (custom_import clears that) */
        custom_rm_tree(unz);
        if (custom_unzip(pick, unz, r->error, sizeof r->error)) { custom_rm_tree(unz); return -1; }
        snprintf(src, sizeof src, "%s", unz);
    } else if (is_dir(pick)) snprintf(src, sizeof src, "%s", pick);
    else {  /* a file inside the folder: its folder; from inside a chapter (Chapter_N, its bin) up to the downloads' folder */
        snprintf(src, sizeof src, "%s", pick);
        up(src);
        for (int i = 0; i < 3; i++) {
            const char *b = base_of(src);
            if (SDL_strncasecmp(b, "Chapter_", 8) && SDL_strcasecmp(b, "bin")) break;
            up(src);
        }
        if (!is_dir(src)) { snprintf(r->error, sizeof r->error, "The chosen folder could not be read."); return -1; }
    }
    scan_t sc = {0};
    SDL_EnumerateDirectory(src, scan_cb, &sc);
    r->imode = sc.sp; r->custom = sc.art;
    rt_log("pixel assets: %s: i-mode downloads %s, art / fonts %s\n", pick, sc.sp ? "yes" : "no", sc.art ? "yes" : "no");
    if (!sc.sp && !sc.art) {
        snprintf(r->error, sizeof r->error, "No pixel assets were found there: choose the folder or .zip with your Final Fantasy Legends (i-mode) downloads, your art or your font.");
        if (unz[0]) custom_rm_tree(unz);
        return -1;
    }
    SDL_SetAtomicInt(&g_two, sc.sp && sc.art);
    if (sc.sp) r->imode_rc = pix2010_import(src, r->imode_msg, sizeof r->imode_msg);
    SDL_SetAtomicInt(&g_phase, 1);
    if (sc.art) r->custom_rc = custom_import(src, &r->cu);
    if (unz[0]) custom_rm_tree(unz);
    rt_log("pixel assets: i-mode rc %d, custom rc %d\n", r->imode_rc, r->custom_rc);
    return r->imode_rc == 0 || r->custom_rc == 0 ? 0 : -1;
}

/* a name list shortened to about one line: "a, b, c and 9 more" (custom/import.txt keeps them all) */
static void names(char *out, size_t n, const char *what, int count, const char *list) {
    char t[200];
    snprintf(t, sizeof t, "%s", list);
    int shown = 1;
    for (const char *q = list; *q; q++) shown += *q == ',';
    if (strlen(list) > 90) {
        char *cut = t + 90;
        while (cut > t && *cut != ',') cut--;
        *cut = 0;
        shown = 1;
        for (const char *q = t; *q; q++) shown += *q == ',';
    }
    if (count > shown) snprintf(out, n, "%s (%d): %s and %d more", what, count, t, count - shown);
    else snprintf(out, n, "%s (%d): %s", what, count, t);
}
static void thousands(char *o, size_t n, int v) { if (v >= 1000) snprintf(o, n, "%d,%03d", v / 1000, v % 1000); else snprintf(o, n, "%d", v); }

void pa_page(bp_page_t *p, int which, const char *btn, const pa_report_t *r, int ingame) {
    static char l[BP_LINES][600];
    int k = 0;
    memset(p, 0, sizeof *p);
    if (which == PAP_CHOOSE) {
        p->title = "Add Final Fantasy Legends Pixel Assets (i-mode)";  /* owner 12-19: the name stays */
        bp_line(p, BP_BODY, "Choose the folder or .zip with your", NULL);
        bp_line(p, BP_BODY, "Final Fantasy Legends (i-mode) downloads,", NULL);
        bp_line(p, BP_BODY, "art (PNGs or an art folder) and fonts.", NULL);
        p->btn[0] = btn; p->btn[1] = p->esc = "Back"; p->nbtn = 2;
        return;
    }
    if (which == PAP_FAILED) {
        const char *t2 = r->error;
        p->title = "Pixel assets were not added";
        if (!r->error[0] && r->imode && r->imode_rc > 0) p->title = pix2010_failed(r->imode_rc, &t2);
        else if (!r->error[0] && r->custom) t2 = r->cu.error;
        bp_line(p, BP_TEXT, t2, NULL);
        if (r->pick[0]) bp_line(p, BP_PATH, r->pick, NULL);
        p->btn[0] = "Choose again"; p->btn[1] = p->esc = "Back"; p->nbtn = 2;
        if (r->imode && r->imode_rc == 3) { p->btn[0] = p->esc; p->nbtn = 1; }  /* the 1.2.0 game files first */
        return;
    }
    p->title = "Pixel assets are ready";
    if (r->imode) {
        if (r->imode_rc == 0) {
            int n95 = 0, maps = 0;
            char a[16], b[16];
            pix2010_coverage(&n95, &maps);
            thousands(a, sizeof a, n95); thousands(b, sizeof b, maps);
            snprintf(l[k], sizeof l[k], "i-mode art: %s of %s maps can use it.", a, b);
        } else {
            const char *t2;
            const char *t1 = pix2010_failed(r->imode_rc, &t2);
            snprintf(l[k], sizeof l[k], "i-mode art not added: %s", t1);
        }
        bp_line(p, BP_BODY, l[k++], NULL);
    }
    const custom_report_t *c = &r->cu;
    if (r->custom && r->custom_rc != 0) { snprintf(l[k], sizeof l[k], "Your art was not added: %s", c->error); bp_line(p, BP_TEXT, l[k++], NULL); }
    if (r->custom && r->custom_rc == 0 && c->total) {
        char a[16];
        thousands(a, sizeof a, c->total);
        snprintf(l[k], sizeof l[k], "Your art: %s picture%s", a, c->total == 1 ? "" : "s");
        bp_line(p, BP_BODY, l[k++], NULL);
        size_t o = 0;
        l[k][0] = 0;
        for (int i = 0; i < CUSTOM_KINDS; i++) if (c->n[i]) o += (size_t)snprintf(l[k] + o, o < sizeof l[k] ? sizeof l[k] - o : 0, "%s%s %d", o ? ", " : "", custom_kind_name(i), c->n[i]);
        if (c->nvariants) o += (size_t)snprintf(l[k] + o, o < sizeof l[k] ? sizeof l[k] - o : 0, ", map variants %d", c->nvariants);
        if (c->nstyles) o += (size_t)snprintf(l[k] + o, o < sizeof l[k] ? sizeof l[k] - o : 0, ", menu styles %d", c->nstyles);
        bp_line(p, BP_NOTE, l[k++], NULL);
    }
    if (r->custom && r->custom_rc == 0 && c->font[0]) {
        snprintf(l[k], sizeof l[k], "Font: %s (%d characters)", c->font, c->font_chars);
        bp_line(p, BP_NOTE, l[k++], NULL);
    }
    if (r->custom && r->custom_rc == 0) {  /* small and centred like the lines above them (M 12-19: "Kept" was large, left) */
        if (c->nkept && k < BP_LINES - 3) { names(l[k], sizeof l[k], "Kept the game's own art", c->nkept, c->kept); bp_line(p, BP_NOTE, l[k++], NULL); }
        if (c->nheld && k < BP_LINES - 3) { names(l[k], sizeof l[k], "Held for review, not used", c->nheld, c->held); bp_line(p, BP_NOTE, l[k++], NULL); }
        if (c->nunknown && k < BP_LINES - 3) { names(l[k], sizeof l[k], "Not used by this game", c->nunknown, c->unknown); bp_line(p, BP_NOTE, l[k++], NULL); }
        if (c->nsize && k < BP_LINES - 3) { names(l[k], sizeof l[k], "Wrong size", c->nsize, c->size); bp_line(p, BP_NOTE, l[k++], NULL); }
        if (c->ndamaged && k < BP_LINES - 3) { names(l[k], sizeof l[k], "Damaged or changed", c->ndamaged, c->damaged); bp_line(p, BP_NOTE, l[k++], NULL); }
        if (c->nmissing && k < BP_LINES - 3) { names(l[k], sizeof l[k], "Listed but not in the folder", c->nmissing, c->missing); bp_line(p, BP_NOTE, l[k++], NULL); }
    }
    bp_line(p, BP_PAIR, "Pixel mode: ", "On");
    bp_line(p, BP_NOTE, ingame ? "You will see them from the next map on." :
#ifdef __ANDROID__
            "You can change this in the settings.", NULL);
#else
            "You can change this in the settings (F1).", NULL);
#endif
    p->btn[0] = btn; p->nbtn = 1;
}
