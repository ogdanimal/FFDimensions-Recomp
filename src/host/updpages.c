/* See updpages.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../runtime/win32.h"  /* Windows: unsetenv; before runtime.h */
#include <SDL3/SDL_misc.h>
#include "updpages.h"
#include "update.h"
#include "datadir.h"
#include "hidewin.h"
#include "remap.h"
#include "rifts_title.h"
#include "settings.h"
#include "settings_ui.h"
#include "../gfx/gl1.h"
#include "../runtime/font.h"
#include "../runtime/runtime.h"

/* ---- all words. Short and easy; "update" is ours, "Game version" in the settings is Square's */
#define T_MARK      "Version %s is here"
#define T_ASK       "Look for updates?"
#define T_ASK1      "When the game starts, it can look on GitHub"
#define T_ASK1B     "for a new version of this port."
#define T_ASK2      "You always choose if you want it."
#define T_ASK3      "You can change this in the settings."
#define T_FOUND     "Version %s is here"
#define T_NONOTES   "There is a new version."
#define T_MORE      "What's new"         /* with X: the whole notes (newspage.h); the owner, 12-30 */
#define T_MORE_SOFT "(the whole list)"
#define T_HAVE      "You have version %s. Your saves stay as they are."
#define T_DRIVE     "The game can't update itself on this drive."
#define T_CANNOT    "The game can't update itself here:"
#define T_LOOKING   "Looking for updates"
#define T_MOMENT    "One moment..."
#define T_NEWEST    "You have the newest version"
#define T_NEWEST1   "Version %s"
#define T_GET       "Getting version %s"
#define T_DOWN      "Downloading"
#define T_CHECK     "Checking"
#ifdef __ANDROID__  /* (no app may open itself again there) */
#define T_NOASK     "Android may install it without asking again."  /* (ReopenActivity: setRequireUserAction) */
#define T_AGAIN     "When it is done, open the game again."
#define T_BEFORE    "Then open the game again yourself."
#else
#define T_AGAIN     "The game starts again by itself when it is done."
#define T_BEFORE    "The game will restart by itself."  /* said before the press, too (owner 12-30) */
#define T_RESTART   "Restarting the game"
#endif
#define T_NOLOOK    "Couldn't look for updates"
#define T_FAILED    "The update didn't work"
#define T_SAME      "Nothing has changed. You still have version %s."
#define T_BACKNOW   "You have your old version back: %s."
#define T_DIDNT     "The new version didn't start. Your saves are all there."
#define T_STAYED    "You have version %s now"  /* it never came up before, and the way back was refused: the new one it is */
#define T_SAVES     "Your saves are all there."
#define T_NOTIN     "The update was not installed"
#define T_NOCHANGE  "Nothing has changed."
#define T_UNSIGNED  "Version %s isn't ready yet"  /* newer, but without our signature (a build with a key) */
#define T_UNSIGNED1 "There is a newer version on GitHub,"
#define T_UNSIGNED2 "but it isn't signed by us yet."
#define T_UNSIGNED3 "Please try again later."
#define T_NOTOURS   "Version %s could not be checked"  /* there is a signature, but not ours */
#define T_NOTOURS1  "It may not be from us, so nothing was installed."
#define T_NOTOURS2  "Please don't install it by hand."
#define T_NEED      "It needs %d MB more."
#define T_ADDR      "Open this page in your browser"
#define B_UPDATE    "Update"
#define B_UPD_SOFT  "(securely from our GitHub page, %d MB)"  /* owner 12-30 */
#define B_UPD_SOFT0 "(securely from our GitHub page)"         /* its size isn't known */
#define B_PAGE      "Open the GitHub page"
#define B_PAGE_SOFT "(in your browser)"
#define B_SKIP      "Skip this version"
#define B_LATER     "Later"
#define B_RETRY     "Try again"
#define B_START     "Start game"
static update_info_t g_i;              /* as the page shows it */
static const char *why_words(update_why_t w) {
    switch (w) {
    case UPDATE_NO_RIGHTS: return "It may not write into its own folder.";
    case UPDATE_NO_SIGNATURE: return "The new version couldn't be checked.";
    case UPDATE_HIDDEN_COPY: return "Move the game to your Applications folder first.";
    case UPDATE_SECOND_GAME: return "Close the other game first.";
    case UPDATE_NO_ROOM: return "There isn't enough free space.";
    case UPDATE_OFFLINE: return "There is no internet connection.";
    case UPDATE_BUSY: return "GitHub is busy. Try again later.";
    case UPDATE_BROKEN_OFF: return "The download stopped halfway.";
    case UPDATE_WRONG_FILE: return "The file wasn't right, so it wasn't used.";
    case UPDATE_DISK: return "The new files couldn't be saved.";
    case UPDATE_REFUSED: return "Your system didn't let the new version start.";
    case UPDATE_NOT_PASSED: return "The new version didn't pass its own check.";
    case UPDATE_ADDRESS: return "Please look on the GitHub page instead.";
    case UPDATE_LEFTOVERS: return g_i.left && *g_i.left ? "These are in the way, from an earlier update:" : "Files of an earlier update are in the way.";
    case UPDATE_OTHER_OWNER: return "Its folder belongs to another user of this computer.";
    case UPDATE_NO_WAY_BACK: return "It had trouble starting, but it runs now.";
    case UPDATE_SAVES: return "Your saves couldn't be copied.";
    case UPDATE_NOT_SWAPPED: return "The new version couldn't be put in place.";
    default: return "Something went wrong.";
    }
}

/* ---- the pages */
enum { P_NONE, P_ASK, P_FOUND, P_LOOKING, P_NEWEST, P_RUN, P_FAILED, P_BACK, P_ADDRESS };
enum { A_NONE, A_YES, A_NO, A_UPDATE, A_PAGE, A_SKIP, A_LATER, A_CLOSE, A_LOOK };
enum { NOTES = 4 };
static bp_page_t g_p;
static int g_act[4], g_at, g_loading, g_serial, g_back;  /* g_back: the button that B is. g_loading: Update was pressed: a failure is the update's, not the look's */
static int g_more;  /* the page has the BP_MORE line */
static char g_title[80], g_have[96], g_need[64], g_mb[64], g_note[NOTES][160];

static void btn(const char *words, const char *soft, int act) {
    if (g_p.nbtn >= 4) return;
    g_act[g_p.nbtn] = act; g_p.soft[g_p.nbtn] = soft; g_p.btn[g_p.nbtn++] = words;
}
static void notes(void) {  /* the first four lines of the notes; a long one is cut between two letters, with "..." */
    int n = 0, more = 0;
    for (const char *s = g_i.notes ? g_i.notes : ""; *s;) {
        size_t len = strcspn(s, "\r\n"), use = len;
        if (strspn(s, " \t") < len) {  /* (not only blanks) */
            if (n == NOTES) { more = 1; break; }
            if (use > sizeof g_note[n] - 4) {
                use = sizeof g_note[n] - 4;
                while (use && ((unsigned char)s[use] & 0xc0) == 0x80) use--;
            }
            snprintf(g_note[n], sizeof g_note[n], "%.*s%s", (int)use, s, use < len ? "..." : "");
            more |= use < len;
            bp_line(&g_p, BP_TEXT, g_note[n++], NULL);
        }
        s += len; s += strspn(s, "\r\n");
    }
    if (!n) bp_line(&g_p, BP_BODY, T_NONOTES, NULL);
    else { g_p.spare = T_MORE; g_p.spare_soft = T_MORE_SOFT; }  /* no room for all of them: the painter leaves out the last ones */
    if (more) bp_line(&g_p, BP_MORE, T_MORE, T_MORE_SOFT);
    g_more = more;
}
static void why_lines(int kind) {
    bp_line(&g_p, kind, why_words(g_i.why), NULL);
    if (g_i.why == UPDATE_LEFTOVERS && g_i.left && *g_i.left) { bp_line(&g_p, BP_MID, g_i.left, NULL); return; }  /* (too long: shortened in the middle) */
    if ((g_i.why != UPDATE_NO_ROOM && g_i.why != UPDATE_SAVES) || g_i.need <= 0) return;
    snprintf(g_need, sizeof g_need, T_NEED, (int)((g_i.need + 999999) / 1000000));
    bp_line(&g_p, kind, g_need, NULL);
}
/* an address on two lines: the player types it, so nothing of it may be left out (BP_MID alone would), and with the pixel font on a small screen one line has no
 * room for it. Cut behind the "/" that leaves the longer half shortest */
static void address(const char *url) {
    static char a[120];
    const size_t n = strlen(url);
    size_t cut = 0;
    for (size_t i = 1; i < n && i < sizeof a; i++) if (url[i - 1] == '/' && (!cut || (i > n - i ? i : n - i) < (cut > n - cut ? cut : n - cut))) cut = i;
    snprintf(a, sizeof a, "%.*s", (int)cut, url);
    if (cut) bp_line(&g_p, BP_MID, a, NULL);
    bp_line(&g_p, BP_MID, url + cut, NULL);
}
static void make(int at) {
    const char *own = datadir_app_version();
    memset(&g_p, 0, sizeof g_p);
    g_more = 0;
    g_back = -1; g_at = at; g_p.title = g_title; g_p.note_size = 32; g_serial++;  /* (the usual 26 is too small on a handheld) */
    switch (at) {
    case P_ASK:
        g_p.title = T_ASK;
        bp_line(&g_p, BP_BODY, T_ASK1, NULL); bp_line(&g_p, BP_BODY, T_ASK1B, NULL); bp_line(&g_p, BP_NOTE, T_ASK2, NULL); bp_line(&g_p, BP_NEAR, T_ASK3, NULL);
        btn("Yes", NULL, A_YES); btn("No", NULL, A_NO);
        break;
    case P_FOUND:
        if ((g_i.why == UPDATE_UNSIGNED || g_i.why == UPDATE_NOT_OURS) && !g_i.can) {  /* perhaps not from us at all: no way to it as the first choice, and nothing of it is shown */
            const int not_ours = g_i.why == UPDATE_NOT_OURS;
            snprintf(g_title, sizeof g_title, not_ours ? T_NOTOURS : T_UNSIGNED, g_i.version);
            bp_line(&g_p, BP_BODY, not_ours ? T_NOTOURS1 : T_UNSIGNED1, NULL); bp_line(&g_p, BP_BODY, not_ours ? T_NOTOURS2 : T_UNSIGNED2, NULL); bp_line(&g_p, BP_NOTE, T_UNSIGNED3, NULL);
            btn("Back", NULL, A_CLOSE); btn(B_PAGE, B_PAGE_SOFT, A_PAGE);
            g_back = 0; g_p.column = 1;
            break;
        }
        snprintf(g_title, sizeof g_title, T_FOUND, g_i.version);
        notes();
        if (g_i.can) { snprintf(g_have, sizeof g_have, T_HAVE, own); bp_line(&g_p, BP_NOTE, g_have, NULL);
#ifdef __ANDROID__
            bp_line(&g_p, BP_NEAR, T_NOASK, NULL);
#endif
            bp_line(&g_p, BP_NEAR, T_BEFORE, NULL);
        }
        else if (g_i.why == UPDATE_DRIVE) bp_line(&g_p, BP_NOTE, T_DRIVE, NULL);
        else { bp_line(&g_p, BP_NOTE, T_CANNOT, NULL); why_lines(BP_NEAR); }
        if (g_i.size > 0) snprintf(g_mb, sizeof g_mb, B_UPD_SOFT, (int)((g_i.size + 999999) / 1000000)); else snprintf(g_mb, sizeof g_mb, "%s", B_UPD_SOFT0);
        if (g_i.can) btn(B_UPDATE, g_mb, A_UPDATE);
        btn(B_PAGE, B_PAGE_SOFT, A_PAGE); btn(B_SKIP, NULL, A_SKIP); btn(B_LATER, NULL, A_LATER);  /* (the last button is what B does: never "skip") */
        g_p.column = 1;
        break;
    case P_LOOKING:
        g_p.title = T_LOOKING;
        bp_line(&g_p, BP_BODY, T_MOMENT, NULL);
        btn("Back", NULL, A_CLOSE);
        break;
    case P_NEWEST:
        g_p.title = T_NEWEST;
        snprintf(g_have, sizeof g_have, T_NEWEST1, own); bp_line(&g_p, BP_BODY, g_have, NULL);
        btn("Back", NULL, A_CLOSE);
        break;
    case P_FAILED:
        g_p.title = g_loading ? T_FAILED : T_NOLOOK;
        why_lines(BP_BODY);
        if (g_loading) { snprintf(g_have, sizeof g_have, T_SAME, own); bp_line(&g_p, BP_NOTE, g_have, NULL); }
        if (g_i.why != UPDATE_ADDRESS) btn(B_RETRY, NULL, A_LOOK);  /* (another try would end there, too) */
        btn(B_PAGE, B_PAGE_SOFT, A_PAGE); btn("Back", NULL, A_CLOSE);
        g_p.column = 1;
        break;
    case P_BACK:
        if (g_i.why == UPDATE_NOT_INSTALLED) { g_p.title = T_NOTIN; bp_line(&g_p, BP_BODY, T_NOCHANGE, NULL); }  /* Android: the player said No to its question */
        else if (g_i.why == UPDATE_NO_WAY_BACK) { snprintf(g_title, sizeof g_title, T_STAYED, own); why_lines(BP_BODY); bp_line(&g_p, BP_NOTE, T_SAVES, NULL); }
        else if (g_i.why != UPDATE_FINE) { g_p.title = T_FAILED; why_lines(BP_BODY); snprintf(g_have, sizeof g_have, T_SAME, own); bp_line(&g_p, BP_NOTE, g_have, NULL); }  /* never put in */
        else { g_p.title = T_FAILED; snprintf(g_have, sizeof g_have, T_BACKNOW, own); bp_line(&g_p, BP_BODY, g_have, NULL); bp_line(&g_p, BP_NOTE, T_DIDNT, NULL); }
        btn(B_PAGE, B_PAGE_SOFT, A_PAGE); btn(B_START, NULL, A_CLOSE);
        g_p.column = 1; g_p.focus = 1;
        break;
    case P_ADDRESS:
        g_p.title = T_ADDR;
        address(update_page());
        btn("Back", NULL, A_CLOSE);
        break;
    default: return;
    }
    if (g_back < 0) g_back = g_p.nbtn - 1;
    g_p.esc = g_p.btn[g_back];
    rt_log("update: page \"%s\"\n", g_p.title);
}
static int page_of(const update_info_t *i) {
    switch (i->state) {
    case UPDATE_ASK: return P_ASK;
    case UPDATE_LOOKING: return P_LOOKING;
    case UPDATE_FOUND: return P_FOUND;
    case UPDATE_LOADING: case UPDATE_CHECKING: case UPDATE_READY: return P_RUN;
    case UPDATE_FAILED: return P_FAILED;
    case UPDATE_WENT_BACK: return P_BACK;
    default: return P_NEWEST;  /* (looked, nothing newer) */
    }
}
/* the pages that come by themselves (up_wants_ask) stand where the player presses A or Enter to begin: no press counts until, for half a second, nothing was down and nothing
 * was pressed. A button that is stuck, or a pad that lies on one, must not lock the page: what hasn't moved for four seconds is no press */
enum { CALM = 500, STUCK = 4000 };
static struct { int on; uint32_t down; uint64_t since; } g_hold;
void up_hold(uint64_t ms) { g_hold.on = 1; g_hold.down = 0; g_hold.since = ms; }
void up_down(uint32_t down, uint64_t ms) {
    if (!g_hold.on) return;
    if (down != g_hold.down) { g_hold.down = down; g_hold.since = ms; }
    if (ms - g_hold.since >= (down ? STUCK : CALM)) g_hold.on = 0;
}
int up_held(uint64_t ms) { if (g_hold.on) g_hold.since = ms; return g_hold.on; }
int up_holding(void) { return g_hold.on; }
void up_open(int how) {
    g_loading = g_hold.on = 0;
    if (how == UP_LOOK) update_look();
    update_get(&g_i);
    make(how == UP_ADDRESS ? P_ADDRESS : page_of(&g_i));
}
int up_serial(void) { return g_serial; }
const bp_page_t *up_page(void) { return g_at == P_RUN ? NULL : &g_p; }
int up_progress(const char **title, const char **phase, const char **note, const char **cancel) {
    snprintf(g_title, sizeof g_title, T_GET, g_i.version);
    *title = g_title; *phase = g_i.state == UPDATE_LOADING ? T_DOWN : T_CHECK; *note = T_AGAIN; *cancel = g_i.state == UPDATE_READY ? NULL : "Cancel";
#ifndef __ANDROID__
    if (g_i.state == UPDATE_READY) *phase = T_RESTART;
#endif
    const int pct = g_i.size > 0 ? (int)(g_i.done * 100 / g_i.size) : 0;
    return pct < 0 ? 0 : pct > 100 ? 100 : pct;
}
int up_browser(void) {
    if (SDL_OpenURL(update_page())) return 1;
    rt_log("update: no browser opened (%s)\n", SDL_GetError());
    return 0;
}
static int act(int a) {
    switch (a) {
    case A_YES: update_answer(1); return UP_CLOSE;
    case A_NO: update_answer(0); return UP_CLOSE;
    case A_UPDATE: g_loading = 1; update_start(); return UP_STAY;
    case A_PAGE: if (!up_browser()) make(P_ADDRESS); return UP_STAY;
    case A_SKIP: update_skip(); return UP_CLOSE;
    case A_LATER: update_later(); return UP_CLOSE;
    case A_LOOK: g_loading = 0; update_look(); return UP_STAY;
    default: return UP_CLOSE;
    }
}
int up_do(int button) {
    if (g_at == P_RUN) { if (g_i.state != UPDATE_READY) update_cancel(); return UP_STAY; }
    if (button < 0 || button >= g_p.nbtn) return UP_STAY;
    rt_log("update: \"%s\"\n", g_p.btn[button]);
    return act(g_act[button]);
}
int up_news(const char **version, const char **text) { *version = g_i.version; *text = g_i.notes ? g_i.notes : ""; return g_at == P_FOUND && (g_more || bp_more_there()); }
int up_back(void) { return up_do(g_at == P_RUN ? 0 : g_back); }
int up_poll(int *anew) {
    const update_info_t was = g_i;
    update_get(&g_i);
    *anew = 0;
    if (g_at == P_ADDRESS) return UP_STAY;
#ifdef __ANDROID__
    const int now = g_i.state == UPDATE_READY && was.state != UPDATE_READY;
#else  /* one picture later: "Restarting the game" stands on the screen while the game saves and closes */
    static int shown;
    const int now = g_i.state == UPDATE_READY && shown;
    shown = g_i.state == UPDATE_READY && was.state != UPDATE_READY;
#endif
    if (now) { if (update_finish()) return UP_QUIT; update_get(&g_i); }
    const int at = page_of(&g_i);
    if (at != g_at || (at != P_RUN && (g_i.state != was.state || g_i.can != was.can || g_i.why != was.why || strcmp(g_i.version, was.version) || g_i.notes != was.notes))) { make(at); *anew = 1; }
    return UP_STAY;
}
static int never(const update_info_t *i) { return i->state == UPDATE_OFF && (i->why == UPDATE_LAUNCHER || i->why == UPDATE_OWN_BUILD || i->why == UPDATE_NO_NETWORK_LIBRARY); }
int up_rows(void) { update_info_t i; update_get(&i); return !never(&i); }
int up_looks(void) { update_info_t i; update_get(&i); return i.yes; }
int up_wants_ask(void) { update_info_t i; update_get(&i); return i.state == UPDATE_ASK || i.state == UPDATE_WENT_BACK; }
static struct { int looked, offered, still, done; } g_q;
void up_offered(void) { g_q.offered = 1; }
int up_ask_over(void) { return g_q.done || g_q.offered || !up_wants_ask(); }
int up_ask_due(int free) {
    if (!g_q.looked) {  /* the mark is for this start only: a game that opens itself again must not inherit it */
        g_q.looked = 1;
        if (getenv(UP_OFFERED)) { g_q.offered = 1; unsetenv(UP_OFFERED); }
    }
    if (g_q.done) return 0;
    g_q.still = free && !g_q.offered && up_wants_ask() ? g_q.still + 1 : 0;
    if (g_q.still < 300) return 0;
    return g_q.done = 1;
}

/* ---- the mark: a small window of ours in the lower right corner of the title. The lower left one is the run's (rifts_title.c), Square's line is in the
 * middle; its letters are about those of the title's menu (owner 12-29) */
enum { KEEP_SLOT = 16, VERSION_SLOT = 18, M_BUTTON = PB_X };
static struct { float x, y, w, h; } g_m;  /* where it stands; w 0 = not there */
static int g_press;
static int due(char *words, size_t n) {
    update_info_t i;
    if (!rifts_on_title()) return 0;
    update_get(&i);
    if (i.state != UPDATE_FOUND || i.quiet) return 0;
    snprintf(words, n, T_MARK, i.version);
    return 1;
}
static void mark_draw(int win_w, int win_h) {
    static ov_canvas cv;
    static char was[128];
    char words[64], key[128];
    g_m.w = 0;
    if (win_w < 1 || win_h < 1 || !due(words, sizeof words)) { g_press = 0; return; }
    const int pad = ctrlui_active(), style = ctrlui_glyph_style();
    const float m = (float)win_w * 3 / 4 < (float)win_h ? (float)win_w * 3 / 4 : (float)win_h, pic = (float)win_w < (float)win_h * 16 / 9 ? (float)win_w : (float)win_h * 16 / 9;
    const float margin = m / 45, room = (float)win_w / 2 - pic * .19f - margin * 2;  /* right of Square's line and its glow */
    font_menu = font_custom_on;  /* the player's own font, as the title's own words */
    float z = m * .034f, gh = 0, w = 0;
    for (;; z *= .96f) {
        gh = pad ? z * 1.25f : 0;
        w = (float)ov_text_width(z, words) + (pad ? (float)ov_glyph_width((int)gh, style, OVG_X) + z * .45f : 0) + z * 1.5f;
        if (w <= room || z < 9) break;
    }
    const float h = z * 1.9f, sh = z * .6f;  /* sh: the shadow's room */
    snprintf(key, sizeof key, "%s|%d|%d|%d|%d|%d|%d|%d|%d %s", words, (int)w, (int)(z * 8), pad ? style + 1 : 0, g_press == 2, font_menu, font_gen, settings_ui_window_key(), remap_glyph_pad(OVG_X), remap_glyph_key(OVG_X));  /* (the player's own button or key) */
    const int anew = strcmp(key, was) != 0;
    if (anew) {
        snprintf(was, sizeof was, "%s", key);
        const float u = m / 1080;  /* a page unit: the window's edge is as thick as on our pages */
        ov_begin(&cv, (int)(w + 2 * sh), (int)(h + 2 * sh), 0);
        bp_view(&cv, u, 0, 0);
        bp_window(sh / u, sh / u, w / u, h / u);
        float x = sh + z * .75f;
        if (pad) { ov_glyph(&cv, (int)x, (int)(sh + (h - gh) / 2), (int)gh, style, OVG_X); x += (float)ov_glyph_width((int)gh, style, OVG_X) + z * .45f; }
        ov_text(&cv, (int)x, (int)(sh + (h - 1.17f * z) / 2), z, words, g_press == 2 ? 0xffc8e0ffu : 0xffffffffu);
    }
    font_menu = 0;
    g_m.w = w; g_m.h = h; g_m.x = (float)win_w - margin - w; g_m.y = (float)win_h - margin - h;
    gl1_overlay_rgba_keep(cv.px, cv.w, cv.h, (int)(g_m.x - sh), (int)(g_m.y - sh), KEEP_SLOT, anew);
}
/* the version, small and quiet in the same corner, right above the mark when that is there (owner 12-30). Only to be read. Made once, then kept */
static void version_draw(int win_w, int win_h) {
    static ov_canvas cv;
    static char was[96];
    static int w, h;
    if (win_w < 1 || win_h < 1 || !rifts_on_title()) return;
    const float m = (float)win_w * 3 / 4 < (float)win_h ? (float)win_w * 3 / 4 : (float)win_h, pic = (float)win_w < (float)win_h * 16 / 9 ? (float)win_w : (float)win_h * 16 / 9;
    const float margin = m / 45, room = (float)win_w / 2 - pic * .19f - margin * 2;  /* as the mark's: right of Square's line */
    const float right = (float)win_w - margin, bottom = g_m.w > 0 ? g_m.y - margin * .35f : (float)win_h - margin;
    char words[48], key[96];
    int page[4], dark = 0;  /* the touch look's page turns white from the slide to its menu on: dark letters there, light ones on black and on a bar beside the page */
    if (!ctrlui_active() && padui_title_step() >= 2) { padui_title_page(page); dark = right <= (float)page[2] && bottom <= (float)page[3]; }
    snprintf(words, sizeof words, "Version %s", datadir_app_version());
    font_menu = font_custom_on;
    snprintf(key, sizeof key, "%s|%d|%d|%d|%d|%d", words, win_w, win_h, font_menu, font_gen, dark);
    const int anew = strcmp(key, was) != 0;
    if (anew) {
        float z = m * .0227f > 10 ? m * .0227f : 10;  /* two thirds of the mark's letters */
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        while (z > 7 && (float)ov_text_width(z, words) > room) z *= .96f;
        snprintf(was, sizeof was, "%s", key);
        const int e = m > 1000 ? (int)(m / 700 + .5f) : 1;  /* the edge, of the other brightness: readable while the page turns white, too */
        w = h = 0;
        if (ov_text_ink(z, words, &x0, &y0, &x1, &y1)) {
            const int over = ov_over;
            w = x1 - x0 + 2 * e + 2; h = y1 - y0 + 2 * e + 2;
            ov_begin(&cv, w, h, 0);
            ov_over = 1;
            for (int dy = -e; dy <= e; dy++) for (int dx = -e; dx <= e; dx++) if ((dx || dy) && dx * dx + dy * dy <= e * e + 1) ov_text(&cv, e + 1 - x0 + dx, e + 1 - y0 + dy, z, words, dark ? 0xf0f0f0 : 0x604030);
            ov_text(&cv, e + 1 - x0, e + 1 - y0, z, words, dark ? 0x606060 : 0xf2e2dc);
            ov_over = over;
        }
    }
    font_menu = 0;
    if (w > 0) gl1_overlay_rgba_keep(cv.px, w, h, (int)right - w, (int)bottom - h, VERSION_SLOT, anew);
}
void upmark_draw(int win_w, int win_h) {
    gl1_overlay_fade(padui_title_fade());
    mark_draw(win_w, win_h);
    version_draw(win_w, win_h);
    gl1_overlay_fade(1);
}
int upmark_button(int pb, int down) { char w[64]; return down && pb == M_BUTTON && due(w, sizeof w); }
int upmark_pointer(int action, float x, float y) {
    const float near = g_m.h * .3f;
    const int on = g_m.w > 0 && x >= g_m.x - near && y >= g_m.y - near && x < g_m.x + g_m.w + near && y < g_m.y + g_m.h + near;
    if (action == 0) g_press = on ? 2 : 0;
    if (!g_press) return 0;
    if (action == 1) g_press = on ? 2 : 1;
    if (action != 2) return 1;
    const int hit = g_press == 2 && on;
    g_press = 0;
    return hit ? 2 : 1;
}
