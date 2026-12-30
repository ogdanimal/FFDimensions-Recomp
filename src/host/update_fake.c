/* The update's states made up (FFD_TEST_UPDATE), for looking at the pages and measuring them: no network, no file, nothing is changed. Test builds only; update.c asks here
 * first. FFD_TEST_UPDATE = ask, off, idle, newest, found, quiet, cannot-N, nolook-N, fail-N, back, back-N, launcher (N = a number of update_why_t). FFD_TEST_UPDATE_NOTES: other
 * notes, "|" = a new line. FFD_TEST_UPDATE_SECS: how long the made-up download takes (5). FFD_TEST_UPDATE_MB: the package's size (42; 0 = not known) */
#include "../runtime/testhooks.h"
#if FFD_TEST_HOOKS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL_timer.h>
#include "update_fake.h"
void rt_log(const char *fmt, ...);

static int64_t SIZE = 42000000;
static update_info_t g = {.state = UPDATE_OFF, .why = UPDATE_OWN_BUILD};
static int g_fail, g_nolook, g_secs = 5;
static uint64_t g_ms;
static char g_notes[1024];
static void found(void) { g.state = UPDATE_FOUND; g.can = 1; g.why = UPDATE_FINE; g.quiet = 0; g.size = SIZE; g.done = 0; snprintf(g.version, sizeof g.version, "0.9.7"); g.notes = g_notes; }
static void first(void) {
    static int read;
    if (read) return;
    read = 1;
    g.notes = "";
    const char *e = test_getenv("FFD_TEST_UPDATE"), *n = test_getenv("FFD_TEST_UPDATE_NOTES");
    snprintf(g_notes, sizeof g_notes, "%s", n ? n : "- Battles start faster.|- The map page is smoother.|- Names in the credits are in the middle.");
    for (char *p = g_notes; *p; p++) if (*p == '|') *p = '\n';
    const char *sec = test_getenv("FFD_TEST_UPDATE_SECS");
    if (sec && atoi(sec) > 0) g_secs = atoi(sec);
    const char *mb = test_getenv("FFD_TEST_UPDATE_MB");
    if (mb) SIZE = (int64_t)atoi(mb) * 1000000;
    const char *d = strchr(e, '-');
    const int why = d ? atoi(d + 1) : 0;
    g.why = UPDATE_FINE;
    g.need = why == UPDATE_NO_ROOM || why == UPDATE_SAVES ? 58000000 : 0;
    if (!strcmp(e, "ask")) g.state = UPDATE_ASK;
    else if (!strcmp(e, "off")) g.state = UPDATE_OFF;
    else if (!strcmp(e, "launcher")) g.why = UPDATE_LAUNCHER;
    else if (!strcmp(e, "newest")) g.state = UPDATE_NEWEST;
    else if (!strcmp(e, "back") || !strncmp(e, "back-", 5)) { g.state = UPDATE_WENT_BACK; g.why = (update_why_t)why; }
    else if (!strncmp(e, "nolook-", 7)) { g.state = UPDATE_IDLE; g_nolook = why; }
    else if (!strncmp(e, "cannot-", 7)) { found(); g.can = 0; g.why = (update_why_t)why; }
    else if (!strncmp(e, "fail-", 5)) { found(); g_fail = why; }
    else if (!strcmp(e, "found") || !strcmp(e, "quiet")) { found(); g.quiet = e[0] == 'q'; }
    else g.state = UPDATE_IDLE;
}
static void fail(int why) { g.state = UPDATE_FAILED; g.why = (update_why_t)why; }
static void later(void) {  /* the made-up look and download go on by the clock: 1 s to look, 5 s to load, 1 s to check */
    static uint64_t last;
    const uint64_t now = SDL_GetTicks(), ms = last ? now - last : 0;
    last = now;
    if (g.state == UPDATE_LOOKING && (g_ms += ms) > 1000) { if (g_nolook) fail(g_nolook); else if (g.version[0]) found(); else g.state = UPDATE_NEWEST; }
    else if (g.state == UPDATE_LOADING) {
        g.done += (int64_t)ms * SIZE / (g_secs * 1000);
        if (g_fail && g.done > SIZE / 2) fail(g_fail);
        else if (g.done >= SIZE) { g.state = UPDATE_CHECKING; g.done = 0; }
    } else if (g.state == UPDATE_CHECKING && (g.done += (int64_t)ms * SIZE / 1000) >= SIZE) { g.done = SIZE; g.state = UPDATE_READY; }
}
int update_fake(void) { static int on = -1; if (on < 0) { const char *e = getenv("FFD_TEST_UPDATE"); on = e && *e; } return on; }
void update_fake_get(update_info_t *out) { first(); later(); g.yes = g.state != UPDATE_OFF && g.state != UPDATE_ASK; *out = g; }
void update_fake_do(int what) {
    switch (what) {
    case FAKE_YES: g.state = UPDATE_IDLE; g.why = UPDATE_FINE; break;
    case FAKE_NO: g.state = UPDATE_OFF; g.why = UPDATE_FINE; break;
    case FAKE_LOOK: g.state = UPDATE_LOOKING; g_ms = 0; break;
    case FAKE_START: if (g.state == UPDATE_FOUND && g.can) { g.state = UPDATE_LOADING; g.done = 0; } break;
    case FAKE_CANCEL: if (g.state == UPDATE_LOADING || g.state == UPDATE_CHECKING) found(); break;
    case FAKE_QUIET: g.quiet = 1; break;
    case FAKE_FINISH: rt_log("update (made up): here the game would save, close and open the new version\n"); break;  /* (it stays READY, as the real one) */
    }
}
#endif
