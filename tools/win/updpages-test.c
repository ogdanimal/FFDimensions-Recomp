/* updpages.c: which page comes for which state of the core, what its buttons do, and the notes. The core and the painter are made up here. SDL's headers only.
 * cc -Ibuild/deps/sdl-src/include -Ibuild/gen -Isrc/runtime -o t tools/win/updpages-test.c && ./t */
#include "../../src/host/updpages.c"
#include <stdarg.h>
#include <stdlib.h>

static update_info_t C = {.notes = ""};
static char did[64];
static int browser_ok = 1, on_title = 1, finish_ok = 1;
void rt_log(const char *f, ...) { (void)f; }
void update_get(update_info_t *o) { *o = C; }
void update_answer(int y) { strcpy(did, y ? "yes" : "no"); }
void update_look(void) { strcpy(did, "look"); C.state = UPDATE_LOOKING; }
void update_start(void) { strcpy(did, "start"); C.state = UPDATE_LOADING; }
void update_cancel(void) { strcpy(did, "cancel"); C.state = UPDATE_FOUND; }
void update_later(void) { strcpy(did, "later"); }
void update_skip(void) { strcpy(did, "skip"); }
int update_finish(void) { strcpy(did, "finish"); if (!finish_ok) { C.state = UPDATE_FAILED; C.why = UPDATE_REFUSED; } return finish_ok; }
const char *update_page(void) { return "https://github.com/ogdanimal/FFDimensions-Recomp/releases/tag/v0.9.7"; }
const char *datadir_app_version(void) { return "0.9.6"; }
int rifts_on_title(void) { return on_title; }
bool hw_url(const char *u) { (void)u; strcpy(did, "browser"); return browser_ok; }
const char *SDL_GetError(void) { return "none"; }
void bp_line(bp_page_t *p, int kind, const char *l, const char *r) { (void)r; if (p->n < BP_LINES) { p->line[p->n].kind = kind; snprintf(p->line[p->n++].left, sizeof p->line[0].left, "%s", l); } }
/* the mark's drawing isn't looked at here */
int font_menu, font_custom_on, font_gen;
int ctrlui_active(void) { return 1; }
int ctrlui_glyph_style(void) { return 0; }
int ov_text_width(float z, const char *s) { return (int)(z * (float)strlen(s) / 2); }
int ov_glyph_width(int h, int s, int b) { (void)s; (void)b; return h; }
int ov_glyph(ov_canvas *c, int x, int y, int h, int s, int b) { (void)c; (void)x; (void)y; (void)s; (void)b; return h; }
void ov_begin(ov_canvas *c, int w, int h, uint32_t bg) { (void)bg; c->w = w; c->h = h; }
int ov_text(ov_canvas *c, int x, int y, float z, const char *s, uint32_t col) { (void)c; (void)x; (void)y; (void)z; (void)s; (void)col; return x; }
void bp_view(ov_canvas *c, float k, float x, float y) { (void)c; (void)k; (void)x; (void)y; }
void bp_window(float x, float y, float w, float h) { (void)x; (void)y; (void)w; (void)h; }
int settings_ui_window_key(void) { return 0; }
int remap_glyph_pad(int b) { return b; }
const char *remap_glyph_key(int b) { (void)b; return "C"; }
static int rx, ry, rw, rh;
void gl1_overlay_rgba_keep(const uint8_t *p, int w, int h, int x, int y, int slot, int up) { (void)p; (void)slot; (void)up; rx = x; ry = y; rw = w; rh = h; }

static int bad;
static void ok(int c, const char *what) { printf("%s %s\n", c ? "PASS" : "FAIL", what); bad |= !c; }
static void at(update_state_t s, update_why_t w, int can) { C.state = s; C.why = w; C.can = can; C.quiet = 0; C.size = 42000000; snprintf(C.version, sizeof C.version, "0.9.7"); did[0] = 0; }
static int button(const char *w) { const bp_page_t *p = up_page(); for (int i = 0; p && i < p->nbtn; i++) if (!strcmp(p->btn[i], w)) return i; return -1; }
static int title_is(const char *t) { const bp_page_t *p = up_page(); return p && !strcmp(p->title, t); }
static int utf8(const char *s) { for (; *s;) { int n = (unsigned char)*s < 0x80 ? 1 : (*s & 0xe0) == 0xc0 ? 2 : (*s & 0xf0) == 0xe0 ? 3 : (*s & 0xf8) == 0xf0 ? 4 : 0; if (!n) return 0; for (int i = 1; i < n; i++) if ((s[i] & 0xc0) != 0x80) return 0; s += n; } return 1; }

int main(void) {
    int anew, good = 1;
    at(UPDATE_ASK, UPDATE_FINE, 0); up_open(UP_ASK);
    ok(title_is(T_ASK) && up_wants_ask() && up_rows() && !up_looks(), "not answered: the question, rows there, the row says Off");
    ok(up_do(0) == UP_CLOSE && !strcmp(did, "yes"), "Yes"); up_open(UP_ASK); ok(up_back() == UP_CLOSE && !strcmp(did, "no"), "B at the question = No");
    /* the first moment of the question: nothing counts before half a second of quiet */
#define PRESS(t) (!up_held(t))
    up_hold(1000); up_down(0, 1016); ok(!PRESS(1100) && !PRESS(1300), "a press in the first moment doesn't count"); up_down(0, 1700); ok(!PRESS(1700), "a player who presses on and on: half a second counts from the last press");
    up_down(0, 2199); ok(up_holding(), "not quite half a second"); up_down(0, 2200); ok(PRESS(2200) && PRESS(2201), "half a second of quiet: from now on presses count");
    up_hold(1000); up_down(7, 1000); up_down(7, 2500); ok(!PRESS(2500), "held from before the page came"); up_down(7, 2600); up_down(0, 3000); up_down(0, 3400); ok(up_holding(), "let go: half a second from there"); up_down(0, 3500); ok(PRESS(3500), "then it counts");
    up_hold(1000); up_down(7, 1000); up_down(9, 3000); up_down(9, 6000); ok(up_holding(), "another one down"); up_down(9, 7000); ok(PRESS(7000), "a stuck button doesn't lock the page");
    up_hold(1000); up_down(0, 1500); ok(!up_holding(), "nobody touches anything: ready after half a second");
    C.notes = "- one\n- two";
    at(UPDATE_FOUND, UPDATE_FINE, 1); up_open(UP_MARK);
    ok(button(B_UPDATE) == 0 && button(B_PAGE) == 1 && button(B_SKIP) == 2 && button(B_LATER) == 3 && !strcmp(up_page()->soft[0], "(securely from our GitHub page, 42 MB)") && !strcmp(up_page()->soft[1], B_PAGE_SOFT), "new version: four buttons, where it comes from, the size");
    C.size = 123456789; up_open(UP_MARK); ok(!strcmp(up_page()->soft[0], "(securely from our GitHub page, 124 MB)"), "a size with three digits");
    C.size = 0; up_open(UP_MARK); ok(button(B_UPDATE) == 0 && !strcmp(up_page()->soft[0], "(securely from our GitHub page)"), "the size isn't known"); C.size = 42000000; up_open(UP_MARK);
    ok(up_back() == UP_CLOSE && !strcmp(did, "later"), "B never skips a version");
    for (int w = UPDATE_NO_RIGHTS; w <= UPDATE_DRIVE; w++) { at(UPDATE_FOUND, (update_why_t)w, 0); up_open(UP_MARK); { const bp_page_t *q = up_page(); int said = 0; for (int i = 0; i < q->n; i++) { said |= w == UPDATE_DRIVE ? !strcmp(q->line[i].left, T_DRIVE) : !strcmp(q->line[i].left, why_words((update_why_t)w)); good &= strcmp(q->line[i].left, why_words(UPDATE_FINE)) != 0; } good &= said; } good &= button(B_UPDATE) < 0 && button(B_PAGE) == 0 && button(B_LATER) == up_page()->nbtn - 1; }
    ok(good, "not possible here: no Update button, the page first");
    at(UPDATE_FOUND, UPDATE_FINE, 1); up_open(UP_MARK); browser_ok = 0; ok(up_do(1) == UP_STAY && title_is(T_ADDR) && up_page()->n == 2 && !strcmp(up_page()->line[0].left, "https://github.com/ogdanimal/") && !strcmp(up_page()->line[1].left, "FFDimensions-Recomp/releases/tag/v0.9.7"), "no browser: the whole address on a page, on two lines");
    up_poll(&anew); ok(!anew && title_is(T_ADDR) && up_back() == UP_CLOSE, "the address stays until Back"); browser_ok = 1;
    const char *t, *ph, *n, *c;
    at(UPDATE_FOUND, UPDATE_FINE, 1); up_open(UP_MARK); up_do(0); up_poll(&anew); C.done = 21000000; up_poll(&anew);
    ok(!up_page() && up_progress(&t, &ph, &n, &c) == 50 && c, "download: the bar, half, with Cancel");
    ok(up_back() == UP_STAY && !strcmp(did, "cancel") && (up_poll(&anew), anew) && title_is("Version 0.9.7 is here"), "Cancel: the version's page again");
    up_do(0); up_poll(&anew); C.state = UPDATE_READY; ok(up_poll(&anew) == UP_QUIT && !strcmp(did, "finish"), "ready: save and end the game");
    at(UPDATE_FOUND, UPDATE_FINE, 1); up_open(UP_MARK); up_do(0); up_poll(&anew); finish_ok = 0; C.state = UPDATE_READY; ok(up_poll(&anew) == UP_STAY && title_is(T_FAILED), "refused at the end: the page says so"); finish_ok = 1;
    good = 1;
    for (int w = UPDATE_OFFLINE; w <= UPDATE_REFUSED; w++) { at(UPDATE_FOUND, UPDATE_FINE, 1); up_open(UP_MARK); up_do(0); up_poll(&anew); at(UPDATE_FAILED, (update_why_t)w, 0); up_poll(&anew); good &= title_is(T_FAILED) && strcmp(up_page()->line[0].left, "Something went wrong.") != 0 && button("Back") == up_page()->nbtn - 1; }
    ok(good, "each reason of a failed update has its own words");
    at(UPDATE_IDLE, UPDATE_FINE, 0); up_open(UP_LOOK); ok(title_is(T_LOOKING), "Look now"); at(UPDATE_FAILED, UPDATE_OFFLINE, 0); up_poll(&anew); ok(title_is(T_NOLOOK), "a failed look isn't a failed update");
    at(UPDATE_NEWEST, UPDATE_FINE, 0); up_poll(&anew); ok(title_is(T_NEWEST), "the newest version");
    at(UPDATE_WENT_BACK, UPDATE_FINE, 0); up_open(UP_ASK); ok(up_wants_ask() && title_is(T_FAILED) && up_page()->focus == 1, "the old version back");
    at(UPDATE_WENT_BACK, UPDATE_NOT_INSTALLED, 0); up_open(UP_ASK); ok(up_wants_ask() && title_is(T_NOTIN) && !strcmp(up_page()->line[0].left, T_NOCHANGE) && up_page()->n == 1 && up_page()->focus == 1, "not installed (Android's question): no word of an old version");
    /* the reasons of 12-30 */
#define LINE(k) up_page()->line[k].left
    C.notes = "- an advertisement"; at(UPDATE_FOUND, UPDATE_UNSIGNED, 0); up_open(UP_LOOK); C.state = UPDATE_FOUND; up_poll(&anew);
    ok(title_is("Version 0.9.7 isn't ready yet") && button("Back") == 0 && button(B_PAGE) == 1 && up_page()->nbtn == 2 && up_page()->focus == 0 && up_page()->esc == up_page()->btn[0] && !strstr(LINE(0), "adv") && up_page()->n == 3, "not signed by us: Back first, the page last, none of its notes");
    ok(up_back() == UP_CLOSE && strcmp(did, "browser"), "B there never opens the browser"); C.notes = "- one";
    at(UPDATE_FOUND, UPDATE_LEFTOVERS, 0); up_open(UP_MARK); ok(button(B_UPDATE) < 0 && !strcmp(LINE(2), "Files of an earlier update are in the way."), "leftovers");
    C.left = "FFDimensions.update, FFDimensions.update.txt"; up_open(UP_MARK); ok(!strcmp(LINE(2), "These are in the way, from an earlier update:") && !strcmp(LINE(3), C.left) && up_page()->n == 4, "leftovers: their names"); C.left = "";
    at(UPDATE_FOUND, UPDATE_OTHER_OWNER, 0); up_open(UP_MARK); ok(button(B_UPDATE) < 0 && !strcmp(LINE(2), "Its folder belongs to another user of this computer."), "another user's folder");
    at(UPDATE_WENT_BACK, UPDATE_NO_WAY_BACK, 0); up_open(UP_ASK); { int same = 0; for (int i = 0; i < up_page()->n; i++) same |= !!strstr(LINE(i), "Nothing has changed") || !!strstr(LINE(i), "still"); char t[80]; snprintf(t, sizeof t, T_STAYED, datadir_app_version());
      ok(up_wants_ask() && title_is(t) && !same && !strcmp(LINE(1), T_SAVES) && up_page()->focus == 1, "the way back was refused: the new version is what you have"); }
    at(UPDATE_FOUND, UPDATE_NO_ROOM, 0); C.need = 57000001; up_open(UP_MARK); ok(!strcmp(LINE(3), "It needs 58 MB more."), "how much room is missing"); C.need = 0; up_open(UP_MARK); ok(up_page()->n == 3, "not known: not said");
    at(UPDATE_FOUND, UPDATE_FINE, 1); up_open(UP_MARK); up_do(0); up_poll(&anew); at(UPDATE_FAILED, UPDATE_ADDRESS, 0); up_poll(&anew); ok(title_is(T_FAILED) && button(B_RETRY) < 0 && button(B_PAGE) == 0, "an address we don't know: the page, no other try");
    good = 1; for (int w = UPDATE_OFFLINE; w <= UPDATE_NO_WAY_BACK; w++) if (w != UPDATE_NOT_INSTALLED && w != UPDATE_UNSIGNED) for (int x = UPDATE_OFFLINE; x < w; x++) good &= strcmp(why_words((update_why_t)w), why_words((update_why_t)x)) != 0 && strcmp(why_words((update_why_t)w), "Something went wrong.") != 0;
    ok(good, "no two reasons say the same");
    good = 1; static const update_why_t B[] = {UPDATE_NOT_SWAPPED, UPDATE_SECOND_GAME, UPDATE_SAVES}; for (int k = 0; k < 3; k++) { at(UPDATE_WENT_BACK, B[k], 0); up_open(UP_ASK); good &= title_is(T_FAILED) && !strcmp(LINE(0), why_words(B[k])) && !strcmp(LINE(1), "Nothing has changed. You still have version 0.9.6.") && up_page()->focus == 1; }
    ok(good, "never put in: why, and that nothing has changed; no word of an old version that is back");
    C.notes = ""; at(UPDATE_FOUND, UPDATE_FINE, 1); up_open(UP_MARK); ok(!strcmp(up_page()->line[0].left, T_NONOTES), "no notes");
    C.notes = " \n\t\n"; up_open(UP_MARK); ok(!strcmp(up_page()->line[0].left, T_NONOTES), "only blanks");
    C.notes = "a\r\nb\n\nc\nd\ne\nf"; up_open(UP_MARK); ok(!strcmp(up_page()->line[3].left, "d") && !strcmp(up_page()->line[4].left, T_MORE), "four lines, then where the rest is");
    static char lang[1200]; good = 1;
    for (int k = 0; k < 4; k++) { lang[0] = 0; for (int i = 0; i < k; i++) strcat(lang, "x"); for (int i = 0; i < 200; i++) strcat(lang, "\xe3\x81\x82"); C.notes = lang; up_open(UP_MARK); const char *l = up_page()->line[0].left; good &= utf8(l) && strlen(l) > 100 && !strcmp(l + strlen(l) - 3, "..."); }
    ok(good, "a long line is cut between two letters"); C.notes = "";
    good = 1; for (int w = UPDATE_LAUNCHER; w <= UPDATE_NO_NETWORK_LIBRARY; w++) { at(UPDATE_OFF, (update_why_t)w, 0); good &= !up_rows() && !up_wants_ask(); } ok(good, "launcher, own build, no library: nothing at all");
    at(UPDATE_OFF, UPDATE_FINE, 0); ok(up_rows() && !up_looks() && !up_wants_ask(), "the player said No: the rows stay");
    static const int S[][2] = {{640, 360}, {1280, 720}, {1200, 900}, {1280, 800}, {3840, 2160}, {3440, 1440}, {5120, 1440}, {800, 600}}; good = 1;
    for (size_t i = 0; i < sizeof S / sizeof S[0]; i++) { const float w = (float)S[i][0], h = (float)S[i][1], pic = w < h * 16 / 9 ? w : h * 16 / 9; at(UPDATE_FOUND, UPDATE_FINE, 1); upmark_draw(S[i][0], S[i][1]); good &= g_m.w > 0 && g_m.x > w / 2 + pic * .175f && g_m.x + g_m.w < w && g_m.y + g_m.h < h; }
    ok(good, "the mark: inside the window, right of Square's line, eight window sizes");
    ok(upmark_button(PB_X, 1) && !upmark_button(PB_Y, 1) && upmark_pointer(0, g_m.x + 3, g_m.y + 3) == 1 && upmark_pointer(2, g_m.x + 3, g_m.y + 3) == 2, "the mark: X, and a click on it");
    ok(upmark_pointer(0, g_m.x + 3, g_m.y + 3) == 1 && upmark_pointer(1, 5, 5) == 1 && upmark_pointer(2, 5, 5) == 1 && !upmark_pointer(0, 5, 5), "let go beside it: nothing; a click elsewhere is the game's");
    C.quiet = 1; upmark_draw(1280, 720); ok(g_m.w == 0 && !upmark_button(PB_X, 1), "skipped: no mark"); C.quiet = 0; on_title = 0; upmark_draw(1280, 720); ok(g_m.w == 0 && !upmark_button(PB_X, 1), "not on the title: no mark");
    return bad;
}
