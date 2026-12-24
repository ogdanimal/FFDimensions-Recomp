/* The choice of pixel art files on Android (M 12-18; since 12-22 only the choice: the pages and the import are artflow.c, as on the desktop).
 * Android has no file dialog for a folder and the importer reads plain files, so FfdActivity asks Folder or Zip, runs the system picker and copies
 * the choice into <data folder>/cu-src (datadir_cu_*). The copy stays until the flow is done with it: "Import anyway" reads it again. */
#ifdef __ANDROID__
#include <SDL3/SDL.h>
#include <jni.h>
#include <stdio.h>
#include <string.h>
#include "custom_android.h"
#include "custom_assets.h"
#include "pixassets.h"
#include "datadir.h"
#include "../runtime/runtime.h"  /* rt_log */

static int g_on;  /* a choice or its copy is under way */

static void dir_of(char *p, size_t n) { snprintf(p, n, "%s/cu-src", datadir_root()); }
int custom_android_pick(void) {
    char d[1300];
    if (g_on || !datadir_root()[0]) return g_on;
    dir_of(d, sizeof d);
    datadir_cu_clean(d);
    return g_on = datadir_cu_start(d) >= 0;
}
int custom_android_picked(char *path, size_t n) {
    if (!g_on) return 2;
    int st = datadir_cu_state();
    if (st == 1) return 0;
    g_on = 0;
    if (st == 2 && datadir_cu_path(path, n) == 0 && path[0]) { rt_log("custom: %d files copied, importing %s\n", datadir_cu_count(), path); return 1; }
    if (st != 3) {
        char e[300] = "";
        datadir_cu_error(e, sizeof e);
        rt_log("custom: not copied: %s\n", e);
        datadir_tree_report("Pixel art was not added", e[0] ? e : "Could not copy what you chose.");
    }
    custom_android_tidy();
    return 2;
}
int custom_android_progress(const char **title, const char **phase, const char **note) {
    int c = datadir_cu_count(), t = datadir_cu_total();
    *title = PAP_TITLE; *note = PAP_NOTE;
    *phase = t > 0 ? "Copying your files" : "Choose a folder or a .zip file";
    return t > 0 ? (int)(100LL * c / t) : 0;
}
void custom_android_tidy(void) {
    char p[1300];
    SDL_PathInfo pi;
    if (g_on || !datadir_root()[0]) return;
    dir_of(p, sizeof p);
    if (SDL_GetPathInfo(p, &pi)) { datadir_cu_clean(p); rt_log("custom: the copy of the chosen files removed\n"); }
    snprintf(p, sizeof p, "%s/custom.pixel-unzip", datadir_root());
    if (SDL_GetPathInfo(p, &pi)) { custom_rm_tree(p); rt_log("custom: the unpacked .zip of an import that did not end removed\n"); }
}
void android_save_name(const char *name) {  /* FfdActivity.saveName; startActivityForResult there uses it once */
    char b[128];
    size_t n = 0;
    for (const char *c = name ? name : ""; *c && n < sizeof b - 1; c++) b[n++] = *c < 32 || *c > 126 || strchr("\\/:*?\"<>|", *c) ? '_' : *c;
    b[n] = 0;
    JNIEnv *e = SDL_GetAndroidJNIEnv();
    if (!e || (*e)->PushLocalFrame(e, 8) != 0) return;
    jobject a = SDL_GetAndroidActivity();
    jmethodID m = a ? (*e)->GetMethodID(e, (*e)->GetObjectClass(e, a), "saveName", "(Ljava/lang/String;)V") : NULL;
    if (m) (*e)->CallVoidMethod(e, a, m, n ? (*e)->NewStringUTF(e, b) : NULL);
    if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
    (*e)->PopLocalFrame(e, NULL);
}
#endif
