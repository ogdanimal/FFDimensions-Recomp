/* The game's own window icon, see gameicon.h. */
#include "gameicon.h"
#include "hidewin.h"
#include "datadir.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

/* the decoder is compiled once per engine (src/runtime/jni.c, src/v113/jni32.c: PNG only, no stdio) */
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "../third_party/stb/stb_image.h"

static uint8_t *read_small(const char *path, int *len) {  /* the whole file, at most 1 MiB (the icon is 4 KB) */
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    uint8_t *d = NULL;
    if (fseek(f, 0, SEEK_END) == 0) {
        long n = ftell(f);
        if (n > 0 && n <= (1 << 20) && fseek(f, 0, SEEK_SET) == 0 && (d = malloc((size_t)n)) && fread(d, 1, (size_t)n, f) == (size_t)n) *len = (int)n;
        else { free(d); d = NULL; }
    }
    fclose(f);
    return d;
}

static int g_imported;
#ifdef __ANDROID__
/* v0.5.1 (Fable 1215b N5): gameicon.c is linked into both libmain and libffd113, and import.c (libmain) sets only libmain's flag, so the
 * 1.1.3 host (its own copy) never saw an import. The import also leaves <data folder>/.shortcut-pending: whichever library applies the icon
 * next offers the shortcut once and removes it. */
static void pending_path(char *out, size_t n) { snprintf(out, n, "%s/.shortcut-pending", datadir_root()); }
void gameicon_imported(void) {
    g_imported = 1;
    char p[1300]; pending_path(p, sizeof p);
    FILE *f = fopen(p, "wb");
    if (f) fclose(f);
}
static int take_pending(void) {  /* this library's flag or the shared marker; both cleared */
    char p[1300]; pending_path(p, sizeof p);
    FILE *f = fopen(p, "rb");
    int was = g_imported || f;
    if (f) { fclose(f); remove(p); }
    g_imported = 0;
    return was;
}
#else
void gameicon_imported(void) { g_imported = 1; }
#endif

int gameicon_path(int ver, char *out, size_t n) {
    for (int k = 0; k < 2; k++) {
        ffd_paths_t p;
        datadir_paths((ffd_ver_t)(k ? !ver : ver), &p);
        snprintf(out, n, "%s/%s", p.game, GAMEICON_FILE);
        FILE *f = fopen(out, "rb");
        if (f) { fclose(f); return 1; }
    }
    out[0] = 0;
    return 0;
}

#ifdef __ANDROID__
#include <jni.h>
/* FfdActivity.<name>(String): 1 = the method ran and returned true (void methods: ran) */
static int call_activity(const char *name, const char *sig, const char *arg) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jobject act = (jobject)SDL_GetAndroidActivity();
    if (!env || !act) return 0;
    int ok = 0;
    jclass c = (*env)->GetObjectClass(env, act);
    jmethodID m = c ? (*env)->GetMethodID(env, c, name, sig) : NULL;
    if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); m = NULL; }
    if (m) {
        jstring js = (*env)->NewStringUTF(env, arg);
        if (sig[strlen(sig) - 1] == 'Z') ok = (*env)->CallBooleanMethod(env, act, m, js);
        else { (*env)->CallVoidMethod(env, act, m, js); ok = 1; }
        if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); ok = 0; }
        (*env)->DeleteLocalRef(env, js);
    }
    if (c) (*env)->DeleteLocalRef(env, c);
    (*env)->DeleteLocalRef(env, act);
    return ok;
}
#endif

int gameicon_shortcut(int ver) {
#ifdef __ANDROID__
    char path[1300];
    return gameicon_path(ver, path, sizeof path) && call_activity("pinGameShortcut", "(Ljava/lang/String;)Z", path);
#else
    (void)ver;
    return 0;
#endif
}

#ifdef __ANDROID__
static void offer_shortcut_once(int ver) {
    char mark[1300];
    snprintf(mark, sizeof mark, "%s/.shortcut-offered", datadir_root());
    FILE *f = fopen(mark, "rb");
    if (f) { fclose(f); return; }
    if ((f = fopen(mark, "wb"))) fclose(f);  /* asked once, whatever the answer (Settings > Saves & Data > Home-screen shortcut adds it later) */
    const SDL_MessageBoxButtonData b[2] = {{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Add shortcut"}, {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Not now"}};
    const SDL_MessageBoxData md = {SDL_MESSAGEBOX_INFORMATION, NULL, "Final Fantasy Dimensions (recomp)",
                                   "Add a home-screen shortcut with the game's own icon (from your imported files)?\n\n"
                                   "You can also add it later: Settings > Saves & Data > Home-screen shortcut.", 2, b, NULL};
    int hit = 0;
    SDL_ShowCursor();  /* (the pointer may be hidden over the game: mouseidle.h) */
    if (SDL_ShowMessageBox(&md, &hit) && hit == 1) gameicon_shortcut(ver);
}
#endif

int gameicon_apply(SDL_Window *win, int ver) {
#ifdef __ANDROID__
    (void)win;
    char ap[1300];
    if (!gameicon_path(ver, ap, sizeof ap)) return 0;
    int set = call_activity("setGameIcon", "(Ljava/lang/String;)Z", ap);
    if (take_pending()) offer_shortcut_once(ver);
    return set;
#endif
    if (!win) return 0;
    for (int k = 0; k < 2; k++) {
        ffd_paths_t p;
        char path[1300];
        datadir_paths((ffd_ver_t)(k ? !ver : ver), &p);
        snprintf(path, sizeof path, "%s/%s", p.game, GAMEICON_FILE);
        int len = 0, w, h, n;
        uint8_t *d = read_small(path, &len), *px = d ? stbi_load_from_memory(d, len, &w, &h, &n, 4) : NULL;
        free(d);
        if (!px) continue;
        int ok = 0;
        if (w > 0 && h > 0 && w <= 1024 && h <= 1024) {
            SDL_Surface *s = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_RGBA32, px, w * 4);
            if (s) { ok = SDL_SetWindowIcon(win, s); SDL_DestroySurface(s); }
        }
        stbi_image_free(px);
        if (ok) return 1;
    }
    return 0;
}
