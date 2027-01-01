/* One "Import pixel assets" (owner 12-19): see pixassets.h */
#include "pixassets.h"
#include "packnews.h"
#include "artsets.h"
#include "pix2010.h"
#include "packkeep.h"
#include "datadir.h"
#include "settings.h"
#include "../runtime/pixpack.h"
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
    else if (ends_ci(fname, ".zip") && (ends_ci(dir, "/Sets/") || ends_ci(dir, "\\Sets\\"))) s->art = 1;  /* a further art set (custom_assets.c in_sets) */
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

/* what the last page leaves out: the numbers and the names (custom/import.txt has them too) */
static void log_details(const pa_report_t *r) {
    const custom_report_t *c = &r->cu;
    if (r->imode && r->imode_rc == 0) { int n95 = 0, maps = 0; pix2010_coverage(&n95, &maps); rt_log("pixel assets: %d of %d maps can use the i-mode art\n", n95, maps); }
    if (!r->custom || r->custom_rc) return;
    for (int i = 0; i < c->nsets; i++) rt_log("pixel assets: art set \"%s\", %d pictures\n", c->set[i].name, c->set[i].total);
    for (int i = 0; i < CUSTOM_KINDS; i++) if (c->n[i]) rt_log("pixel assets: %s %d\n", custom_kind_name(i), c->n[i]);
    if (c->nvariants || c->nstyles) rt_log("pixel assets: map variants %d, menu styles %d\n", c->nvariants, c->nstyles);
    if (c->nfonts) rt_log("pixel assets: font \"%s\" (%d characters), %d found\n", c->font, c->font_chars, c->nfonts);
    const struct { const char *what; int n; const char *names; } l[] = {{"kept the game's own art", c->nkept, c->kept}, {"held for review, not used", c->nheld, c->held},
        {"not used by this game", c->nunknown, c->unknown}, {"wrong size", c->nsize, c->size}, {"damaged or changed", c->ndamaged, c->damaged}, {"listed but not in the folder", c->nmissing, c->missing}};
    for (size_t i = 0; i < sizeof l / sizeof l[0]; i++) if (l[i].n) rt_log("pixel assets: %s (%d): %s\n", l[i].what, l[i].n, l[i].names);
    if (c->nsetbad) rt_log("pixel assets: %d art sets not added: %s\n", c->nsetbad, c->seterr);
}

int pa_import(const char *pick, pa_report_t *r) { return pa_import_mem(pick, NULL, 0, r); }
static int faces_there(void) { char p[1400]; snprintf(p, sizeof p, "%s/custom.sets/powerpanda/portraits", datadir_root()); return is_dir(p); }  /* (portraits.c's folder) */
static int import_all(const char *pick, const void *zip, size_t len, pa_report_t *r);
int pa_import_mem(const char *pick, const void *zip, size_t len, pa_report_t *r) {
    void *own = NULL;
    SDL_PathInfo pi;
    if (!zip && pick && ends_ci(pick, ".zip") && SDL_GetPathInfo(pick, &pi) && pi.type == SDL_PATHTYPE_FILE && (long long)pi.size <= PK_MAX)
        zip = own = SDL_LoadFile(pick, &len);  /* read once: what is imported is what is kept. A larger one is unpacked from the disk */
    pk_lock();  /* (the rebuild from the kept zip may be running) */
    int rc = import_all(pick, zip, len, r);
    pk_unlock();
    SDL_free(own);
    return rc;
}
static int import_all(const char *pick, const void *zip, size_t len, pa_report_t *r) {
    memset(r, 0, sizeof *r);
    r->imode_rc = r->custom_rc = r->kept = -1;
    snprintf(r->pick, sizeof r->pick, "%s", pick ? pick : "");
    SDL_SetAtomicInt(&g_phase, 0);
    SDL_SetAtomicInt(&g_two, 0);
    if (!pick || !*pick) { snprintf(r->error, sizeof r->error, "Nothing was chosen."); return -1; }
    if (datadir_open() != 0) { snprintf(r->error, sizeof r->error, "The data folder could not be opened."); return -1; }
    char src[1300], unz[1300] = "";
    custom_begin();
    if (zip || (ends_ci(pick, ".zip") && !is_dir(pick))) {  /* unpacked once for both parts */
        snprintf(unz, sizeof unz, "%s/custom.pixel-unzip", datadir_root());  /* custom*: the delete guard (custom_assets.c own_path); not custom.unzip (custom_import clears that) */
        custom_rm_tree(unz);
        if (zip ? custom_unzip_mem(zip, len, unz, r->error, sizeof r->error) : custom_unzip(pick, unz, r->error, sizeof r->error)) { custom_rm_tree(unz); return -1; }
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
        snprintf(r->error, sizeof r->error, "No pixel art was found there: choose the folder or .zip with your Final Fantasy Legends (i-mode) downloads, your art or your font.");
        if (unz[0]) custom_rm_tree(unz);
        return -1;
    }
    SDL_SetAtomicInt(&g_two, sc.sp && sc.art);
    if (sc.sp) r->imode_rc = pix2010_import(src, r->imode_msg, sizeof r->imode_msg);
    if (sc.sp && r->imode_rc == 0) r->kept = (zip ? pk_keep_zip(zip, len) : pk_keep_folder()) == 0;  /* (the folder may be the unpacked large zip) */
    SDL_SetAtomicInt(&g_phase, 1);
    char hf[1400];
    const int had = custom_styles(), had_font = custom_font_file(hf, sizeof hf), had_faces = faces_there();
    if (sc.art) r->custom_rc = custom_import_part(src, &r->cu);
    if (r->custom_rc == 0 && !had) { const int st = custom_styles(); r->cu.style1 = st & 1 ? 1 : st ? 2 : 0; }
    if (r->custom_rc == 0) r->cu.font1 = r->cu.font[0] && !had_font;
    r->faces1 = r->custom_rc == 0 && !had_faces && faces_there();
    if (unz[0]) custom_rm_tree(unz);
    rt_log("pixel assets: i-mode rc %d, custom rc %d\n", r->imode_rc, r->custom_rc);
    log_details(r);
    return r->imode_rc == 0 || r->custom_rc == 0 ? 0 : -1;
}

/* the last page after our pack (the owner's words, 12-28): only what is true for this import */
static void set_up_page(bp_page_t *p, const pa_report_t *r, int next, const char *thanks) {
    static char foot[600];
    const int font = r->cu.font1, faces = r->faces1 && g_settings.menu_portraits;
    bp_line(p, BP_BODY, "Everything is set up, and Pixel Mode is on.", NULL);
    bp_line(p, BP_FACT, "In pixel art", r->cu.style1 ? "Heroes, monsters, towns, battles, menus" : "Heroes, monsters, towns, battles");
    if (font || faces) bp_line(p, BP_FACT, "Also new", font && faces ? "A pixel font, and portraits in the menus" : font ? "A pixel font" : "Portraits in the menus");
    bp_line(p, BP_FACT, "Change it", "Any time, in Settings (\1)");
    if (next) bp_line(p, BP_BODY, "Next, choose how much of it you want to see.", NULL);
    snprintf(foot, sizeof foot, "%s", thanks);
    p->foot = foot; p->column = 1;
}
/* the last page (owner 12-22): what was added and what shows now, one or two sentences; below them only what went wrong */
/* after the page "New pixel art": what came, and how to see it (packnews.h). Nothing was turned on or off */
static void news_done_page(bp_page_t *p, const char *thanks) {
    static const struct { const char *what, *how; } k[2][2] = {{PACK_NEWS_MENUS}, {PACK_NEWS_TALKS}};
    static char foot[600];
    const int on[2] = {g_settings.menu_portraits != 0, g_settings.dialog_portraits != 0};
    bp_line(p, BP_BODY, PACK_NEWS_DONE, NULL);
    for (int i = 0; i < 2; i++) bp_line(p, BP_FACT, k[i][on[i]].what, k[i][on[i]].how);
    bp_line(p, BP_FACT, "Change them", PACK_NEWS_WAY);
    bp_line(p, BP_FACT, "Pixel Mode", g_settings.pixel_mode ? "Stays on" : "Stays off");
    snprintf(foot, sizeof foot, "%s", thanks);
    p->foot = foot; p->column = 1;
}
static void done_page(bp_page_t *p, const char *btn, const pa_report_t *r, int next) {
    const custom_report_t *c = &r->cu;
    const int art = r->custom && r->custom_rc == 0 && c->total > 0, font = r->custom && r->custom_rc == 0 && c->font[0], imode = r->imode && r->imode_rc == 0, sets = art && c->nsets > 1;
    char l[600], thanks[600] = "";
    p->title = art || imode ? "Your pixel art is here" : "Your font is ready";
    if (art && !c->own) {  /* the makers, further down as a thank-you (owner 12-27) */
        size_t o = 0;
        for (int i = 0; i < c->nsets && o < sizeof thanks; i++) if (c->set[i].name[0]) o += (size_t)snprintf(thanks + o, sizeof thanks - o, "%s%s", o ? ", " : "Thank you for the art: ", artset_say(c->set[i].name));
        if (o && o + 1 < sizeof thanks) snprintf(thanks + o, sizeof thanks - o, ".");
    }
    int own = 0;
    for (int i = 1; i < PXC_COUNT; i++) own |= g_settings.pix_src[i] != PXS_AUTO;
    const int wrong = (r->imode && !imode) || c->nsetbad || (c->nfonts && !c->font[0]);  /* a part was not added, a line below says so: not "Everything is set up" */
    const int news = r->news && thanks[0] && sets && !wrong && !next;
    const int ours = news || (thanks[0] && !own && (sets || imode) && !wrong);
    const int off = r->news && !news && !g_settings.pixel_mode && (art || imode);  /* a newer pack, for the portraits only: nothing was turned on */
    if (news) { news_done_page(p, thanks); thanks[0] = 0; }
    else if (off) {
        bp_line(p, BP_BODY, "The new art was added. Pixel Mode stays off.", NULL);
        bp_line(p, BP_NOTE, "You can change this: " BP_WAY, NULL);
    } else if (ours) { set_up_page(p, r, next, thanks); thanks[0] = 0; }
    l[0] = 0;
    if (off || ours || thanks[0]) {}
    else if (sets) {
        static const char *const N[] = {"Two", "Three", "Four"};
        size_t o = 0;
        l[0] = 0;
        if (c->nsets <= 4) o = (size_t)snprintf(l, sizeof l, "%s art packs were added: ", N[c->nsets - 2]); else o = (size_t)snprintf(l, sizeof l, "%d art packs were added: ", c->nsets);
        for (int i = 0; i < c->nsets && o < sizeof l; i++) o += (size_t)snprintf(l + o, sizeof l - o, "%s%s", i ? ", " : "", c->set[i].name[0] ? artset_say(c->set[i].name) : "your pixel art");
        if (o + 1 < sizeof l) snprintf(l + o, sizeof l - o, ".");
    } else if (art && c->nsets == 1 && c->set[0].name[0]) snprintf(l, sizeof l, "One art pack was added: %s.", artset_say(c->set[0].name));
    else if (art) snprintf(l, sizeof l, font ? "Your pixel art and your font were added." : "Your pixel art was added.");
    else if (imode) snprintf(l, sizeof l, font ? "The original i-mode art and your font were added." : "The original i-mode art was added.");
    else snprintf(l, sizeof l, "%s", c->font1 || g_settings.font_custom ? "Your font was added. The game uses it now." : "Your font was added. It is off: " BP_WAY);
    if (l[0]) bp_line(p, BP_BODY, l, NULL);
    if (off || ours) {}
    else if (art && c->own) {
        bp_line(p, BP_BODY, "The game shows your pictures now. Where you have none, it shows what you chose before.", NULL);
        if (c->style1) bp_line(p, BP_BODY, "The menus are in pixel art too.", NULL);
    } else if (art || imode) {
        if (own || !(sets || imode)) {  /* (one pack alone may hold a few pictures only) */
            bp_line(p, BP_BODY, own ? "Pixel Mode is on. What you chose there stays." : "Pixel Mode is on.", NULL);
            if (c->style1) bp_line(p, BP_BODY, "The menus are in pixel art too.", NULL);
        } else if (c->style1) {
            bp_line(p, BP_BODY, "Pixel Mode is on: your game is in pixel art now,", NULL);
            bp_line(p, BP_BODY, "and the menus too.", NULL);
        } else bp_line(p, BP_BODY, "Pixel Mode is on: your game is in pixel art now.", NULL);
    }
    if (next && !ours) bp_line(p, BP_BODY, "Next, choose how much of it you want to see.", NULL);
    if (!off && !ours) bp_line(p, BP_NOTE, art && c->own ? "To change it back: Settings, Pixel Mode, Customize." : art || imode ? "Want HD back? " BP_WAY : "You can change this: " BP_WAY, NULL);
    if (thanks[0]) bp_line(p, BP_NEAR, thanks, NULL);
    if (r->imode && r->imode_rc != 0) { const char *t2; snprintf(l, sizeof l, "The i-mode art was not added: %s.", pix2010_failed(r->imode_rc, &t2)); bp_line(p, BP_MID, l, NULL); }
    if (r->custom && r->custom_rc != 0) { snprintf(l, sizeof l, "Your art was not added: %s", c->error); bp_line(p, BP_MID, l, NULL); }
    if (r->custom && r->custom_rc == 0) {
        const int badfont = c->nfonts && !c->font[0], left = c->nsize + c->nmissing + c->ndamaged - (badfont ? c->nfonts : 0);
        if (c->nsetbad == 1) bp_line(p, BP_MID, "One art pack could not be added. The log says why.", NULL);
        else if (c->nsetbad) { snprintf(l, sizeof l, "%d art packs could not be added. The log says why.", c->nsetbad); bp_line(p, BP_MID, l, NULL); }
        if (badfont) bp_line(p, BP_MID, "The font can't be used and was not added.", NULL);
        if (left > 0) { snprintf(l, sizeof l, left == 1 ? "One picture was left out: damaged, missing or the wrong size." : "%d pictures were left out: damaged, missing or the wrong size.", left); bp_line(p, BP_MID, l, NULL); }
    }
    if (!r->kept) bp_line(p, BP_NOTE, "No copy was kept: a later version may ask for these files again.", NULL);
    p->btn[0] = btn; p->nbtn = 1;
}

void pa_page(bp_page_t *p, int which, const char *btn, const pa_report_t *r, int next) {
    memset(p, 0, sizeof *p);
    if (which == PAP_CHOOSE) {
        p->title = "Use my own pixel art";
        bp_line(p, BP_BODY, "Choose a folder or a .zip. It can hold", NULL);
        bp_line(p, BP_BODY, "pictures (PNG), fonts, or the game files", NULL);
        bp_line(p, BP_BODY, "of the first version for phones from 2010.", NULL);
        p->btn[0] = btn; p->btn[1] = p->esc = "Back"; p->nbtn = 2;
        return;
    }
    if (which == PAP_FAILED) {
        const char *t2 = r->error;
        p->title = "Pixel art was not added";
        if (!r->error[0] && r->imode && r->imode_rc > 0) p->title = pix2010_failed(r->imode_rc, &t2);
        else if (!r->error[0] && r->custom) t2 = r->cu.error;
        bp_line(p, BP_MID, t2, NULL);
        if (r->pick[0]) bp_line(p, BP_PATH, r->pick, NULL);
        p->btn[0] = "Choose again"; p->btn[1] = p->esc = "Back"; p->nbtn = 2;
        if (r->imode && r->imode_rc == 3) { p->btn[0] = p->esc; p->nbtn = 1; }  /* the game files first */
        return;
    }
    done_page(p, btn, r, next);
}
