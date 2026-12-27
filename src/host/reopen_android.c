/* reopen.h on Android: FfdActivity.reopen starts a small black page in a process of its own (ReopenActivity). It ends this process and starts the game
 * again. M 12-23, docs/orch/RIFTS-REOPEN-M.md. libmain.so and libffd113.so each have a copy of this module: one libc, one environment. */
#ifdef __ANDROID__
#include "reopen.h"
#include "datadir.h"
#include "winlog.h"
#include "../runtime/runtime.h"
#include "../runtime/testhooks.h"
#include <SDL3/SDL.h>
#include "hidewin.h"
#include <jni.h>
#include <stdio.h>
#include <stdlib.h>

static void (*g_quit)(void);

static int call(const char *name, int arg) {  /* an int method of the activity, arg -1 = without one; -1 = no such method, an exception */
    JNIEnv *e = SDL_GetAndroidJNIEnv();
    int r = -1;
    if (!e || (*e)->PushLocalFrame(e, 8) != 0) return r;
    jobject a = SDL_GetAndroidActivity();
    jmethodID m = a ? (*e)->GetMethodID(e, (*e)->GetObjectClass(e, a), name, arg < 0 ? "()I" : "(Z)I") : NULL;
    if (m) r = (*e)->CallIntMethod(e, a, m, (jboolean)(arg > 0));
    if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionClear(e); r = -1; }
    (*e)->PopLocalFrame(e, NULL);
    return r;
}
char *reopen_test_args(int k) { (void)k; return NULL; }  /* (args.txt is read at every start) */
int reopen_env(const char *k, char *o, size_t n) { const char *e = getenv(k); snprintf(o, n, "%s", e ? e : ""); return o[0] != 0; }
const char *reopen_failed(int ask) { return ask == 2 ? "Please open the game again. It starts in your run." : "Please open the game again. It starts in your normal game."; }
int reopen_again(void) { return call("reopened", -1) > 0; }
int reopen_begin(int argc, char **argv) { (void)argc; (void)argv; return -1; }  /* (a process of its own each time: nothing to keep) */
int reopen_possible(void) { return call("reopenPossible", -1) == 1; }
void reopen_host(SDL_Window *win, void (*quit)(void)) { (void)win; g_quit = quit; }
void reopen_window(SDL_Window *win) { (void)win; }
void reopen_request(void) {
    char id[128];
    setenv("FFD_REOPEN_ASK", datadir_run_pending(id, sizeof id) ? "2" : "1", 1);  /* 2 = a run plays next */
    rt_log("reopen: the game closes and opens again\n");
    if (g_quit) g_quit();
}
int reopen_now(int rc) {
    char t[8];
    if (!reopen_env("FFD_REOPEN_ASK", t, sizeof t)) return rc;
    unsetenv("FFD_REOPEN_ASK");
    const int ask = atoi(t);
    rt_log("reopen: a new start\n");
    winlog_drain(1000);  /* this process is ended from outside: no atexit */
    fflush(NULL);
    int r = test_getenv("FFD_TEST_REOPEN_FAIL") ? 1 : call("reopen", ask == 2);  /* comes back only when nothing ended this process: 0 = the player has left the app meanwhile */
    rt_log("reopen: failed (%d)\n", r);
    if (r == 0) return rc;
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "Final Fantasy Dimensions", reopen_failed(ask), NULL);
    return rc;
}
void reopen_frame(SDL_Window *win) {  /* tests: FFD_TEST_REOPEN=MS:COUNT (args.txt) */
    static int asked;
    const char *e = asked ? NULL : test_getenv("FFD_TEST_REOPEN");
    int ms = 0, n = 0;
    (void)win;
    if (!e || sscanf(e, "%d:%d", &ms, &n) != 2 || SDL_GetTicks() < (Uint64)ms) return;
    asked = 1;
    if (call("reopened", -1) >= n) return;
    if (reopen_possible()) reopen_request(); else rt_log("reopen: not possible\n");
}
#endif
