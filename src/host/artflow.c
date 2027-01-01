/* see artflow.h */
#include "artflow.h"
#include "packsrc.h"
#include "packdl.h"
#include "packkeep.h"
#include "packnews.h"
#include "custom_assets.h"
#include "datadir.h"
#include "pix2010.h"
#include "../runtime/runtime.h"
#include "../runtime/sha256.h"
#include "../runtime/testhooks.h"
#include <SDL3/SDL.h>
#include "hidewin.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { P_HOME, P_CHOOSE, P_ABOUT, P_BROWSER, P_UNKNOWN, P_FAILED, P_NOGET, P_NOADD, P_DONE, P_RUN };  /* P_NOGET: the download did not work; P_NOADD: it did, but not its import */
enum { A_NONE, A_LEAVE, A_CLOSE, A_HOME, A_CHOOSE, A_ABOUT, A_BROWSER, A_OPEN, A_PICK, A_DOWNLOAD, A_ANYWAY, A_FROM, A_AGAIN };
static int g_where, g_at, g_from;   /* g_from: the page a pick, a check or an import was started on */
static bp_page_t g_p, g_ready;
static int g_act[4];
static int g_next;  /* af_next */
static char g_mb[24], g_size[32], g_drive[60], g_addr[300], g_zipline[200], g_phase[80], g_why[400];
static uint64_t g_shown;  /* when the page came up */
static int g_get, g_got, g_downloaded;  /* a download runs; how the last one ended; the bytes in memory are one */

/* the pages' words (owner 12-27: a new player reads what Pixel Mode is, in easy words, and every page says the same thing the same way): Pixel Mode is
 * the switch, pixel art is how it looks, HD is the game's own look; "i-mode" only as the name of the choice "Original i-mode" */
#define GET_WORDS "Get the pixel art"
#define OWN_WORDS "Use my own pixel art"
#define MAKERS "Optional. Art from the 2010 game, and by ogdanimal, Jorsall1 and PowerPanda."
static void btn2(const char *t, const char *soft, const char *brief, int act) {
    if (g_p.nbtn >= 4) return;
    if (g_p.n && g_p.line[g_p.n - 1].kind == BP_TIP)  /* "What is Pixel Mode?": the yellow line follows the hand (owner 12-28) */
        g_p.tip[g_p.nbtn] = act == A_BROWSER ? "Download it yourself, then import the .zip into the game." : act == A_PICK || act == A_CHOOSE ? "Import your own .zip file or folder." : NULL;
    g_act[g_p.nbtn] = act; g_p.soft[g_p.nbtn] = soft; g_p.brief[g_p.nbtn] = brief; g_p.btn[g_p.nbtn++] = t;
}
static void btn(const char *t, int act) { btn2(t, NULL, NULL, act); }
static void btn_browser(void) { btn2("Open in my browser", "(from MediaFire)", NULL, A_BROWSER); }
static void btn_get(void) { btn2(GET_WORDS, g_drive, NULL, A_DOWNLOAD); btn_browser(); }
static void btn_own(void) { btn2(OWN_WORDS, "(a .zip or a folder)", NULL, pack_source() ? A_PICK : A_CHOOSE); }
static int about(void) { return g_where == AF_ADD ? P_HOME : P_ABOUT; }  /* the page with "Get the pixel art" (opened from the settings: the first one) */
static void esc_last(void) { g_p.esc = g_p.btn[g_p.nbtn - 1]; }
static const char *pick_word(void) {
#ifdef __APPLE__
    return "Choose folder or .zip";
#elif defined(__ANDROID__)
    return "Choose a folder or .zip";
#else
    return "Choose a .zip or a file in the folder";
#endif
}

/* ---- the work on a thread: the chosen file is read and compared, then imported ---- */
#define MEM_MAX (200ll << 20)  /* a larger zip is unpacked from the disk, as before v0.8.0 */
enum { J_NONE, J_CHECK, J_IMPORT };
static struct { char pick[1300]; uint8_t *zip; size_t len; int known, job; } g_j;
static pa_report_t g_rep;
static SDL_Thread *g_th;
static SDL_AtomicInt g_done, g_stage;  /* g_done: 1 imported, 2 failed, 3 not the known file; g_stage: 0 checking, 1 importing */
static int ends_ci(const char *s, const char *e) { size_t a = strlen(s), b = strlen(e); return a >= b && !SDL_strcasecmp(s + a - b, e); }
static int is_dir(const char *p) { SDL_PathInfo pi; return SDL_GetPathInfo(p, &pi) && pi.type == SDL_PATHTYPE_DIRECTORY; }
static int sha_is(const void *d, size_t n, const char *hex) {
    sha256_t s; char h[65];
    sha256_init(&s); sha256_update(&s, d, n); sha256_hex(&s, h);
    return !strcmp(h, hex);
}
/* an unpacked pack (Safari unpacks by itself): its Pack.txt is the known one, each file in its list is there unchanged, and there is no other */
typedef struct { int n; } count_t;
static SDL_EnumerationResult SDLCALL count_cb(void *u, const char *dir, const char *name) {
    char p[1500];
    if (name[0] == '.' || !strcmp(name, "__MACOSX")) return SDL_ENUM_CONTINUE;  /* (the import leaves these out too) */
    snprintf(p, sizeof p, "%s%s", dir, name);
    if (is_dir(p)) SDL_EnumerateDirectory(p, count_cb, u); else ((count_t *)u)->n++;
    return ((count_t *)u)->n > 60000 ? SDL_ENUM_SUCCESS : SDL_ENUM_CONTINUE;
}
static int folder_known(const char *dir, const char *list) {
    char p[1500];
    size_t len = 0;
    snprintf(p, sizeof p, "%s/Pack.txt", dir);
    char *t = SDL_LoadFile(p, &len);
    int ok = t && sha_is(t, len, list), n = 1;
    for (char *l = t, *nx; ok && l && *l; l = nx) {
        nx = strpbrk(l, "\r\n");
        if (nx) *nx++ = 0;
        long long size; char sha[65]; int o = 0;
        if (sscanf(l, "file=%lld %64[0-9a-f] %n", &size, sha, &o) != 2 || !o || strstr(l + o, "..")) continue;
        size_t fl = 0;
        snprintf(p, sizeof p, "%s/%s", dir, l + o);
        void *d = SDL_LoadFile(p, &fl);
        ok = d && (long long)fl == size && sha_is(d, fl, sha);
        SDL_free(d);
        n++;
    }
    SDL_free(t);
    count_t c = {0};
    if (ok) SDL_EnumerateDirectory(dir, count_cb, &c);
    return ok && c.n == n;
}
static SDL_EnumerationResult SDLCALL any_cb(void *u, const char *dir, const char *name) { (void)u; (void)dir; (void)name; return SDL_ENUM_SUCCESS; }
static int unread(const char *why) {
    snprintf(g_rep.error, sizeof g_rep.error, "%s", why);
    snprintf(g_rep.pick, sizeof g_rep.pick, "%s", g_j.pick);
    rt_log("pixel art: %s (%s): %s\n", why, SDL_GetError(), g_j.pick);
    return -1;
}
static int job_check(void) {  /* reads a zip into memory; known: it is the file this version knows. -1 = it cannot be read (g_rep.error) */
    const pack_source_t *src = pack_source();
    SDL_PathInfo pi;
    g_j.known = 0;
    if (!SDL_GetPathInfo(g_j.pick, &pi)) return unread(ends_ci(g_j.pick, ".zip") ? "The file can't be read. Is it still there?" : "The folder can't be read. Is it still there?");
    if (pi.type == SDL_PATHTYPE_DIRECTORY && !SDL_EnumerateDirectory(g_j.pick, any_cb, NULL)) return unread("The folder can't be read.");
    if (ends_ci(g_j.pick, ".zip") && pi.type == SDL_PATHTYPE_FILE) {
        if ((long long)pi.size > MEM_MAX) {
            SDL_IOStream *io = SDL_IOFromFile(g_j.pick, "rb");
            if (!io) return unread("The file can't be read.");
            SDL_CloseIO(io);
            return 0;
        }
        g_j.zip = SDL_LoadFile(g_j.pick, &g_j.len);
        if (!g_j.zip) return unread("The file can't be read.");
        g_j.known = src && (long long)g_j.len == src->size && sha_is(g_j.zip, g_j.len, src->sha256);
    } else if (src) {
        char d[1300];
        snprintf(d, sizeof d, "%s", g_j.pick);
        if (!is_dir(d)) { char *s = strrchr(d, '/'), *b = strrchr(d, '\\'); if (b > s) s = b; if (s) *s = 0; }
        g_j.known = folder_known(d, src->list);
    }
    return 0;
}
static int SDLCALL job_main(void *u) {
    (void)u;
    if (g_j.job == J_CHECK) {
        if (job_check()) { SDL_SetAtomicInt(&g_done, 2); return -1; }
        if (pack_source() && !g_j.known) { SDL_SetAtomicInt(&g_done, 3); return 0; }  /* the page asks; the bytes stay in memory */
    }
    SDL_SetAtomicInt(&g_stage, 1);
    int rc = g_j.zip ? pa_import_mem(g_j.pick, g_j.zip, g_j.len, &g_rep) : pa_import(g_j.pick, &g_rep);
    if (g_where == AF_NEWS) { g_rep.news = 1; g_rep.cu.font1 = g_rep.cu.style1 = 0; }  /* a newer pack: Pixel Mode, font and menu style stay, also when the old one had none */
    SDL_SetAtomicInt(&g_done, rc == 0 ? 1 : 2);
    return rc;
}
static void drop_zip(void) { if (g_downloaded) free(g_j.zip); else SDL_free(g_j.zip); g_j.zip = NULL; g_j.len = 0; g_downloaded = 0; }
static void show(int page);
static void job_start(int job) {
    g_j.job = job;
    g_next = 0;
    memset(&g_rep, 0, sizeof g_rep);
    SDL_SetAtomicInt(&g_done, 0);
    SDL_SetAtomicInt(&g_stage, job == J_IMPORT);
    SDL_PropertiesID tp = SDL_CreateProperties();  /* 8 MB of stack: Android's default for a thread is 1 MB */
    SDL_SetPointerProperty(tp, SDL_PROP_THREAD_CREATE_ENTRY_FUNCTION_POINTER, (void *)job_main);
    SDL_SetStringProperty(tp, SDL_PROP_THREAD_CREATE_NAME_STRING, "pixelart");
    SDL_SetNumberProperty(tp, SDL_PROP_THREAD_CREATE_STACKSIZE_NUMBER, 8 << 20);
    g_th = SDL_CreateThreadWithProperties(tp);
    SDL_DestroyProperties(tp);
    if (g_th) { g_at = P_RUN; return; }
    drop_zip();
    snprintf(g_rep.error, sizeof g_rep.error, "Could not start the import.");
    show(P_FAILED);
}

/* ---- the pages ---- */
static void mobile_data(void) {
#ifdef __ANDROID__
    bp_line(&g_p, BP_NEAR, "The download uses mobile data if you are not on Wi-Fi.", NULL);
#endif
}
static void news_lines(void) {
    static const struct { const char *what, *how; } k[] = {PACK_NEWS_FACTS};
    bp_line(&g_p, BP_BODY, PACK_NEWS_TEXT, NULL);
    for (size_t i = 0; i < SDL_arraysize(k); i++) bp_line(&g_p, BP_FACT, k[i].what, k[i].how);
}
static void what_is(void) {  /* "What is Pixel Mode?" (the owner's words, 12-28) without its buttons */
    g_p.title = "What is Pixel Mode?";
    bp_line(&g_p, BP_BODY, "In 2010, this game came out in Japan", NULL);
    bp_line(&g_p, BP_BODY, "as Final Fantasy Legends, in pixel art.", NULL);
    bp_line(&g_p, BP_BODY, "Pixel Mode brings that look back.", NULL);
    bp_line(&g_p, BP_FACT, "What changes", "Heroes, monsters, towns, battles, menus");
    bp_line(&g_p, BP_FACT, "What stays", "The story, the music and your saves");
    bp_line(&g_p, BP_FACT, "Back to HD", "Any time, in Settings (\1)");
    if (pack_source()) {  /* (the button is on this page then: btn_get) */
        mobile_data();
        bp_line(&g_p, BP_TIP, "Choose \"" GET_WORDS "\" and the game sets everything up for you.", NULL);
        g_p.foot = MAKERS;
    }
    g_p.column = 1;
}
static void done_page(void) {
    pa_page(&g_p, PAP_DONE, g_next ? "Next" : g_where == AF_FIRST ? "Start game" : "Back to the game", &g_rep, g_next);
    g_act[0] = A_LEAVE;
}
void af_next(void) { g_next = 1; if (g_at == P_DONE) done_page(); }
static void show(int page) {
    const pack_source_t *src = pack_source();
    memset(&g_p, 0, sizeof g_p);
    g_at = page;
    g_shown = SDL_GetTicks();
    if (src) {
        snprintf(g_mb, sizeof g_mb, "%lld MB", (src->size + 500000) / 1000000);
        snprintf(g_size, sizeof g_size, "(%s)", g_mb);
        snprintf(g_drive, sizeof g_drive, "(%s, from Google Drive)", g_mb);
    }
    switch (page) {
    case P_HOME:
        if (g_where == AF_FIRST) {
            g_p.title = g_ready.title; g_p.foot = g_ready.foot;
            bp_line(&g_p, BP_BODY, "You can start now, in HD.", NULL);
            bp_line(&g_p, BP_BODY, "Or play it in classic pixel art, with Pixel Mode.", NULL);
            for (int i = 0; i < g_ready.n; i++) bp_line(&g_p, g_ready.line[i].kind, g_ready.line[i].left, NULL);  /* (what was not imported) */
            bp_line(&g_p, g_ready.n ? BP_NEAR : BP_NOTE, "You can add Pixel Mode later too: " BP_WAY, NULL);
            btn("Start game", A_LEAVE); btn("What is Pixel Mode?", A_ABOUT); btn_own();
            g_p.column = 1;
            break;
        }
        if (g_where == AF_UPDATE) {
            g_p.title = "Pixel art update";
            if (src) {
                bp_line(&g_p, BP_BODY, "There is better pixel art for Pixel Mode.", NULL);
                bp_line(&g_p, BP_BODY, "Get it, or add yours again.", NULL);
                bp_line(&g_p, BP_NOTE, "Your saves stay as they are.", NULL);
                btn2(GET_WORDS, g_size, NULL, A_ABOUT); btn_own();  /* two steps: this page comes by itself, a button pressed for the game must not go online */
                g_p.column = 1;
            } else {
                bp_line(&g_p, BP_BODY, "This version fixes the pixel art: fallen", NULL);
                bp_line(&g_p, BP_BODY, "characters are drawn in full, and more.", NULL);
                bp_line(&g_p, BP_BODY, "Import your pixel art again to get the fixes.", NULL);
                bp_line(&g_p, BP_NOTE, "Your settings and saves stay as they are.", NULL);
                btn(pick_word(), A_PICK);
            }
            btn("Later", A_LEAVE); esc_last();
            break;
        }
        if (g_where == AF_NEWS && src) {
            g_p.title = PACK_NEWS_TITLE;
            news_lines();
            btn2(GET_WORDS, g_size, NULL, A_ABOUT); btn_own(); btn("Later", A_LEAVE);  /* (two steps, as above) */
            g_p.column = 1; esc_last();
            break;
        }
        if (src) {
            if (pix2010_ready() || custom_any()) {
                g_p.title = "Import pixel art";  /* the row's name (owner 12-24: one name for the row and its window) */
                if (packnews_older()) news_lines(); else  /* (after "Later": the page is not shown again, its words are here) */
                bp_line(&g_p, BP_BODY, "Get our pixel art again, or add your own.", NULL);
                mobile_data();
            } else what_is();
            btn_get(); btn_own(); btn("Back", A_CLOSE);
            g_p.column = 1; esc_last();
            break;
        }  /* fall through: the choose page of v0.7.6 */
    case P_CHOOSE:
        pa_page(&g_p, PAP_CHOOSE, pick_word(), NULL, g_where != AF_FIRST);
        g_act[0] = A_PICK; g_act[1] = page == P_CHOOSE ? A_HOME : A_CLOSE;
        break;
    case P_ABOUT:
        if (g_where == AF_FIRST) what_is();
        else {  /* from "New pixel art" and "Pixel art update": this player knows Pixel Mode */
            g_p.title = GET_WORDS;
            bp_line(&g_p, BP_BODY, "The game can get it and set it up for you.", NULL);
            bp_line(&g_p, BP_BODY, "Or get it yourself, in your browser.", NULL);
            bp_line(&g_p, BP_NOTE, "Your saves stay as they are.", NULL);
            mobile_data();
            g_p.foot = MAKERS;
        }
        if (src) btn_get(); else btn_own();
        btn("Back", A_HOME);
        g_p.column = 1; esc_last();
        break;
    case P_BROWSER: {
        g_p.title = "Open in my browser";
        bp_line(&g_p, BP_BODY, "The MediaFire page opens in your browser.", NULL);
        bp_line(&g_p, BP_BODY, "Download the .zip there, then choose it here.", NULL);
        bp_line(&g_p, BP_BODY, "Don't unpack it.", NULL);
        const char *a = src->page;
        if (!strncmp(a, "https://", 8)) a += 8;
        if (!strncmp(a, "www.", 4)) a += 4;
        snprintf(g_addr, sizeof g_addr, "%s", a);
        bp_line(&g_p, BP_BODY, g_addr, NULL);
        snprintf(g_zipline, sizeof g_zipline, "%s. The page shows adverts that are not ours.", g_mb);
        bp_line(&g_p, BP_NOTE, g_zipline, NULL);
        btn("Choose the .zip", A_PICK); btn("Open the page again", A_OPEN); btn("Back", A_ABOUT);
        g_p.column = 1; esc_last();
        break; }
    case P_UNKNOWN:
        g_p.title = "Is this the right file?";
        bp_line(&g_p, BP_BODY, ends_ci(g_j.pick, ".zip") ? "This zip is not the file this version knows." : "This folder is not the pack this version knows.", NULL);
        bp_line(&g_p, BP_BODY, "It may be another version of the pack,", NULL);
        bp_line(&g_p, BP_BODY, "or a file from someone else.", NULL);
        bp_line(&g_p, BP_BODY, "Import it only if you trust where you got it.", NULL);
        btn("Choose another file...", A_PICK); btn("Import anyway", A_ANYWAY); btn("Back", A_FROM);
        g_p.column = 1; esc_last();
        break;
    case P_FAILED:
        pa_page(&g_p, PAP_FAILED, NULL, &g_rep, g_where != AF_FIRST);
        g_act[0] = A_PICK; g_act[g_p.nbtn - 1] = g_where == AF_FIRST ? A_HOME : g_where == AF_ADD ? A_CLOSE : A_LEAVE;
        break;
    case P_NOGET:
        g_p.title = "The download did not work";
        bp_line(&g_p, BP_MID, dl_text(g_got), NULL);
        btn("Try again", A_DOWNLOAD); btn_browser(); btn_own();
        if (g_where == AF_FIRST) btn("Start game", A_LEAVE); else btn("Back", A_HOME);
        g_p.column = 1; esc_last();
        break;
    case P_NOADD:
        g_p.title = "Pixel art was not added";
        snprintf(g_why, sizeof g_why, "The download is fine, but it could not be added: %s", g_rep.error[0] ? g_rep.error : g_rep.cu.error[0] ? g_rep.cu.error : "the import failed (see the log).");
        bp_line(&g_p, BP_MID, g_why, NULL);
        btn("Try again", A_AGAIN);
        if (g_where == AF_FIRST) btn("Start game", A_LEAVE); else btn("Back", A_HOME);
        esc_last();
        break;
    case P_DONE:
        done_page();
        if (g_j.known && !g_downloaded) rt_log("pixel art: this is the pack this version knows\n");
        break;
    }
    if (g_p.title) rt_log("pixel art: page \"%s\"\n", g_p.title);
}
/* Android may end an app in the background: <data>/.pixel-browser says where the player left for the browser */
static void left_mark(int on) {
#ifdef __ANDROID__
    char p[1300];
    snprintf(p, sizeof p, "%s/.pixel-browser", datadir_root());
    if (!on) { SDL_RemovePath(p); return; }
    SDL_IOStream *f = SDL_IOFromFile(p, "wb");
    if (f) { SDL_IOprintf(f, "%d\n", g_where); SDL_CloseIO(f); }
#else
    (void)on;
#endif
}
int af_left(void) {
    int w = -1;
#ifdef __ANDROID__
    char p[1300];
    SDL_PathInfo pi;
    SDL_Time now;
    size_t n = 0;
    snprintf(p, sizeof p, "%s/.pixel-browser", datadir_root());
    if (!SDL_GetPathInfo(p, &pi)) return -1;
    char *t = SDL_LoadFile(p, &n);
    if (pack_source() && t && n && t[0] >= '0' + AF_ADD && t[0] <= '0' + AF_NEWS && SDL_GetCurrentTime(&now) && now >= pi.modify_time
        && now - pi.modify_time < SDL_SECONDS_TO_NS(3 * 3600)) w = t[0] - '0';
    SDL_free(t);
    left_mark(0);
#endif
    return w;
}
void (*af_other_window)(int on);
static void open_page(void) {
    const pack_source_t *src = pack_source();
    left_mark(1);
    if (test_getenv("FFD_TEST_NO_BROWSER")) { rt_log("pixel art: (test) not opening %s\n", src->page); return; }
    if (af_other_window) af_other_window(2);
    if (!SDL_OpenURL(src->page)) rt_log("pixel art: no browser opened (%s); the address is on the page\n", SDL_GetError());
}

/* ---- for the hosts ---- */
void af_open(int where, const bp_page_t *ready) {
    if (af_running()) return;
    g_where = where; g_from = P_HOME;
    if (ready) g_ready = *ready;
    show(P_HOME);
}
void af_browser(void) { if (pack_source() && !af_running()) show(P_BROWSER); }
int af_running(void) { return g_th != NULL || g_get; }
const bp_page_t *af_page(void) { return g_at == P_RUN ? NULL : &g_p; }
int af_do(int b) {
    if (g_at == P_RUN && g_get) {  /* Cancel */
        rt_log("pixel art: download cancelled\n");
        dl_cancel();
        g_get = 0;
        show(about());
        return AF_STAY;
    }
    if (g_at == P_RUN || b < 0 || b >= g_p.nbtn) return AF_STAY;
    const int act = g_act[b];
    if ((g_at == P_ABOUT || g_at == P_HOME) && (act == A_DOWNLOAD || act == A_BROWSER) && SDL_GetTicks() - g_shown < 300 && (!dl_scripted() || test_getenv("FFD_TEST_DOUBLE"))) {
        rt_log("pixel art: a press right after the page came up: ignored\n");  /* the second half of a double tap or click must not go online (Fable 12-22, S3) */
        return AF_STAY;
    }
    rt_log("pixel art: \"%s\"\n", g_p.btn[b]);
    if (act != A_ANYWAY && act != A_AGAIN) drop_zip();
    if (g_at == P_BROWSER && act != A_OPEN && act != A_PICK) left_mark(0);
    switch (act) {
    case A_LEAVE: return AF_LEAVE;
    case A_CLOSE: return AF_CLOSE;
    case A_HOME: show(P_HOME); break;
    case A_CHOOSE: show(P_CHOOSE); break;
    case A_ABOUT: show(about()); break;
    case A_BROWSER: show(P_BROWSER); open_page(); break;
    case A_OPEN: open_page(); break;
    case A_FROM: show(g_from); break;
    case A_PICK: if (g_at != P_UNKNOWN && g_at != P_FAILED) g_from = g_at; return AF_PICK;
    case A_ANYWAY: case A_AGAIN: job_start(J_IMPORT); break;
    case A_DOWNLOAD:
        if (dl_start()) { int64_t n; g_got = dl_poll(&n); show(P_NOGET); break; }
        g_get = 1; g_at = P_RUN;
        break;
    }
    return AF_STAY;
}
int af_back(void) { return g_at == P_RUN ? af_do(0) : g_p.esc ? af_do(g_p.nbtn - 1) : AF_STAY; }
void af_picked(const char *path) {
    if (!path || !*path || af_running()) return;  /* nothing chosen: the page is still there */
    left_mark(0);
    drop_zip();
    snprintf(g_j.pick, sizeof g_j.pick, "%s", path);
    job_start(J_CHECK);
}
int af_progress(const char **title, const char **phase, const char **note, const char **cancel) {
    if (g_get) {
        int64_t got = 0;
        dl_poll(&got);
        const long long size = pack_source()->size;
        snprintf(g_phase, sizeof g_phase, "%lld of %s", (long long)(got + 500000) / 1000000, g_mb);
        *title = "Getting the pixel art"; *phase = g_phase; *note = "Then your pixel art is set up. That takes about a minute."; *cancel = "Cancel";
        return (int)(got * 100 / size);
    }
    *title = PAP_TITLE; *note = PAP_NOTE; *cancel = NULL;
    if (!SDL_GetAtomicInt(&g_stage)) { *phase = "Checking the file"; return 0; }
    if (pk_running()) { *phase = "First: renewing the i-mode art for this version"; return 0; }  /* the import waits for it (pk_lock) */
    *phase = PAP_PHASE;
    return pa_progress();
}
int af_poll(const pa_report_t **r) {
    if (g_get) {
        int64_t got;
        g_got = dl_poll(&got);
        if (g_got == DL_RUN) return 0;
        g_get = 0;
        if (g_got != DL_OK) { dl_cancel(); show(P_NOGET); return 0; }
        drop_zip();
        g_j.zip = dl_take(&g_j.len);
        g_downloaded = g_j.known = 1;
        g_j.pick[0] = 0;
        snprintf(g_j.pick, sizeof g_j.pick, "%s (downloaded)", pack_source()->file);
        job_start(J_IMPORT);
        return 0;
    }
    int d = SDL_GetAtomicInt(&g_done);
    if (!g_th || !d) return 0;
    SDL_WaitThread(g_th, NULL);
    g_th = NULL;
    if (d == 3) { show(P_UNKNOWN); return 0; }
    *r = &g_rep;
    if (d == 2 && g_downloaded) { show(P_NOADD); return 0; }  /* (the bytes stay for Try again) */
    show(d == 1 ? P_DONE : P_FAILED);
    drop_zip();
    return d == 1;
}
