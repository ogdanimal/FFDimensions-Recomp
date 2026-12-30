/* The update on Android (update.h's last part). Android's own installer does what the other systems' files do themselves: it is all or nothing, it looks at the
 * key and the version, and it ends the game. So here is little:
 *
 *   <files>/update/new.apk    the package, checked
 *   <files>/update/note.txt   from, to, step
 *   <data folder>/before-update/   the saves, runs and settings as they were before the last update (one copy, the newest)
 *
 * There is NO way back to an older version on Android (only by deleting the app, and its saves with it): a bad release is answered with a newer one. That's
 * what the copy is for; nothing reads it by itself.
 *
 * update_sys_swap comes where reopen_now does: main() at its end, on SDL's Java thread. ReopenActivity (a process of its own) waits until the game has gone,
 * gets the player's yes, installs. When nothing was installed it opens the game again, and the note left here says so. */
#ifdef __ANDROID__
#include "update.h"
#include "update_ver.h"
#include "datadir.h"
#include "../runtime/runtime.h"
#include "../runtime/testhooks.h"
#include <SDL3/SDL.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <jni.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

const char k_update_package[] = "FFDimensions-android-arm64-v%s.apk";
enum { P = 1200 };
typedef struct { char from[UPDATE_VER], to[UPDATE_VER], step[16]; } note_t;  /* step: load, ready, install */
static char g_dir[P];

static int init(void) {
    const char *f = g_dir[0] ? NULL : SDL_GetAndroidInternalStoragePath();
    if (f && strlen(f) < P - 40) snprintf(g_dir, sizeof g_dir, "%s/update", f);
    return g_dir[0] != 0;
}
static const char *at(char *o, const char *n) { snprintf(o, P + 20, "%s/%s", g_dir, n); return o; }
static update_why_t why_of(int e) { return e == ENOSPC || e == EDQUOT ? UPDATE_NO_ROOM : UPDATE_DISK; }
/* an int method of the activity with up to two strings; -1 = no such method, an exception */
static int ask(const char *name, const char *a, const char *b) {
    JNIEnv *e = SDL_GetAndroidJNIEnv();
    int r = -1;
    if (!e || (*e)->PushLocalFrame(e, 8) != 0) return r;
    jobject act = SDL_GetAndroidActivity();
    jmethodID m = act ? (*e)->GetMethodID(e, (*e)->GetObjectClass(e, act), name, b ? "(Ljava/lang/String;Ljava/lang/String;)I" : a ? "(Ljava/lang/String;)I" : "()I") : NULL;
    if (m) {
        jstring s = a ? (*e)->NewStringUTF(e, a) : NULL, t = b ? (*e)->NewStringUTF(e, b) : NULL;
        r = b ? (*e)->CallIntMethod(e, act, m, s, t) : a ? (*e)->CallIntMethod(e, act, m, s) : (*e)->CallIntMethod(e, act, m);
    }
    if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionClear(e); r = -1; }
    (*e)->PopLocalFrame(e, NULL);
    return r;
}

/* ---- files ---- */
static int store(const char *p, const uint8_t *d, size_t n, const atom_int *stop, atom_i64 *done) {  /* whole and on the disk, or not there. 0, else errno (-1: stopped) */
    char t[P + 60];
    snprintf(t, sizeof t, "%s.tmp", p);
    const int f = open(t, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    int e = f < 0 ? errno : 0;
    for (size_t at = 0; at < n && !e;) {
        const ssize_t w = write(f, d + at, n - at < 1 << 20 ? n - at : 1 << 20);
        if (stop && *stop) e = -1;
        else if (w < 0 && errno != EINTR) e = errno;
        else if (w > 0) { at += (size_t)w; if (done) *done = (int64_t)at; }
    }
    if (!e && fsync(f)) e = errno;
    if (f >= 0 && close(f) && !e) e = errno;
    if (!e && rename(t, p)) e = errno;
    if (e) unlink(t);
    return e;
}
static int note_read(note_t *n) {
    char p[P + 20], t[200];
    memset(n, 0, sizeof *n);
    FILE *f = init() ? fopen(at(p, "note.txt"), "rb") : NULL;
    if (!f) return 0;
    t[fread(t, 1, sizeof t - 1, f)] = 0;
    fclose(f);
    return sscanf(t, "FFDimensions update\nfrom=%23[0-9.]\nto=%23[0-9.]\nstep=%15[a-z]", n->from, n->to, n->step) == 3 && update_ver_ok(n->from) && update_ver_ok(n->to);
}
static int note_write(const char *to, const char *step) {
    char p[P + 20], t[200];
    const int k = snprintf(t, sizeof t, "FFDimensions update\nfrom=%s\nto=%s\nstep=%s\n", update_ver_own(), to, step);
    return store(at(p, "note.txt"), (const uint8_t *)t, (size_t)k, NULL, NULL);
}
static void clear(void) {
    static const char *const names[] = {"new.apk", "new.apk.tmp", "note.txt.tmp", "note.txt"};
    char p[P + 20];
    for (int i = 0; i < 4; i++) unlink(at(p, names[i]));
    rmdir(g_dir);
}

/* ---- the copy of the player's things ---- */
enum { COPY_MOST = 4 << 20 };
static int g_count;       /* 1 = only add up what the copy will need, write nothing */
static int64_t g_needed;
/* "there is none" (ENOENT) is fine where something may be missing. Whatever else can't be read is NOT nothing: then there is no whole copy, so no update, and the last one stays */
static int no(const char *p) { const int e = errno; rt_log("update: %s: %s\n", p, strerror(e)); return 0; }
static struct dirent *next(DIR *r, const char *p, int *ok) {  /* NULL = the end; broken off before it: *ok = 0 */
    errno = 0;
    struct dirent *e = readdir(r);
    if (!e && errno) *ok = no(p);
    return e;
}
static int folder(const char *p) { return g_count || mkdir(p, 0700) == 0 || errno == EEXIST || no(p); }
static int copy(const char *from, const char *to) {  /* 1 = copied, or there is none */
    FILE *f = fopen(from, "rb");
    if (!f) return errno == ENOENT || no(from);
    if (g_count) { struct stat s; const int ok = fstat(fileno(f), &s) == 0 || no(from); if (ok) g_needed += s.st_size + 8192; fclose(f); return ok; }
    uint8_t *b = malloc(COPY_MOST + 1);
    const size_t n = b ? fread(b, 1, COPY_MOST + 1, f) : 0;
    const int ok = b && !ferror(f) && n <= COPY_MOST && store(to, b, n, NULL, NULL) == 0;
    fclose(f);
    free(b);
    if (!ok) rt_log("update: %s can't be copied\n", from);
    return ok;
}
/* every file in a saves folder (save.bin, place.bin, the game's .bak, the visited places, what an import set aside): new kinds of files come along by themselves */
static int copy_files(const char *from, const char *to) {
    char a[P + 400], b[P + 400];
    struct stat st;
    int ok = 1;
    if (!folder(to)) return 0;
    DIR *r = opendir(from);
    if (!r) return errno == ENOENT || no(from);  /* (never saved yet) */
    for (struct dirent *e; ok && (e = next(r, from, &ok));) {
        if (e->d_name[0] == '.' || (size_t)snprintf(a, sizeof a, "%s/%s", from, e->d_name) >= sizeof a || (size_t)snprintf(b, sizeof b, "%s/%s", to, e->d_name) >= sizeof b) continue;
        if (stat(a, &st)) { ok = no(a); break; }
        if (!S_ISREG(st.st_mode)) continue;
        if (st.st_size > COPY_MOST && strcmp(e->d_name, "save.bin")) { rt_log("update: %s is too large to be a save, not copied\n", a); continue; }  /* (nothing of ours: it must not stand in the way of every update) */
        ok = copy(a, b);
    }
    closedir(r);
    return ok;
}
static int copy_all(const char *d) {
    char a[P + 400], b[P + 400];
    const char *root = datadir_root();
    ffd_paths_t v120, v113;
    int ok = 1;
    if (!folder(d)) return 0;
    datadir_paths(FFD_V120, &v120); datadir_paths(FFD_V113, &v113);
    snprintf(b, sizeof b, "%s/settings.ini", d); ok &= copy(datadir_settings_path(), b);
    snprintf(b, sizeof b, "%s/config.txt", d); snprintf(a, sizeof a, "%s/config.txt", root); ok &= copy(a, b);
    snprintf(b, sizeof b, "%s/saves", d); snprintf(a, sizeof a, "%s/saves/files", root); ok &= copy_files(a, b);
    /* a version whose old saves couldn't be moved still plays from its own old folder (datadir_paths) */
    const char *const old[] = {v120.saves, v113.saves}, *const nm[] = {"saves-1.2.0", "saves-1.1.3"};
    snprintf(a, sizeof a, "%s/", root);
    for (int i = 0; i < 2; i++) {
        const size_t n = strlen(a);
        if (strncmp(old[i], a, n) || !strcmp(old[i] + n, "saves") || !strncmp(old[i] + n, "runs/", 5)) continue;
        char f[P + 400];
        snprintf(f, sizeof f, "%s/files", old[i]); snprintf(b, sizeof b, "%s/%s", d, nm[i]); ok &= copy_files(f, b);
    }
    snprintf(b, sizeof b, "%s/runs", d); ok &= folder(b);
    snprintf(a, sizeof a, "%s/runs", root);
    DIR *r = opendir(a);
    if (!r && errno != ENOENT) ok = no(a);  /* (no run was ever made) */
    for (struct dirent *e; r && ok && (e = next(r, "runs", &ok));) {
        struct stat st;
        if (e->d_name[0] == '.' || strlen(e->d_name) > 120) continue;
        snprintf(b, sizeof b, "%s/runs/%s", root, e->d_name);
        if (stat(b, &st)) { ok = no(b); break; }
        if (!S_ISDIR(st.st_mode)) continue;  /* (no run) */
        snprintf(b, sizeof b, "%s/runs/%s", d, e->d_name); ok &= folder(b);
        snprintf(b, sizeof b, "%s/runs/%s/run.txt", d, e->d_name); snprintf(a, sizeof a, "%s/runs/%s/run.txt", root, e->d_name); ok &= copy(a, b);
        snprintf(b, sizeof b, "%s/runs/%s/saves", d, e->d_name); snprintf(a, sizeof a, "%s/runs/%s/saves/files", root, e->d_name); ok &= copy_files(a, b);
    }
    if (r) closedir(r);
    return ok;
}
static int drop_one(const char *p, const struct stat *st, int kind, struct FTW *f) { (void)st; (void)kind; (void)f; remove(p); return 0; }
static void drop_tree(const char *p) {  /* a link is removed, never followed (nftw may follow the one it starts at) */
    struct stat st;
    if (lstat(p, &st)) return;
    if (S_ISDIR(st.st_mode)) nftw(p, drop_one, 16, FTW_DEPTH | FTW_PHYS);
    else unlink(p);
}
/* one copy, the newest: made beside the last one, which goes only when the new one is whole. What a cut-off try left never stands in the way */
static int copy_aside(void) {
    char d[P + 40], nw[P + 40], old[P + 40];
    struct stat st;
    const char *root = datadir_root();
    snprintf(d, sizeof d, "%s/before-update", root); snprintf(nw, sizeof nw, "%s.new", d); snprintf(old, sizeof old, "%s.old", d);
    update_need(0);
    if (lstat(d, &st) && (errno != ENOENT || (rename(old, d) && errno != ENOENT))) return no(d);  /* (cut off between the two renames below: the last copy is the one aside, and it goes back before anything is dropped) */
    drop_tree(old); drop_tree(nw);
    g_count = 1; g_needed = 0;
    const int all = copy_all(nw);
    g_count = 0;
    if (!all) return 0;
    const long long room = datadir_free_bytes(root);
    if (room >= 0 && room < g_needed) { rt_log("update: no room for the copy of the saves: %lld of %lld bytes\n", room, (long long)g_needed); update_need(g_needed - room); return 0; }
    if (!copy_all(nw)) { drop_tree(nw); return 0; }
    if (!lstat(d, &st) && rename(d, old)) { rt_log("update: the last copy can't be moved: %s\n", strerror(errno)); drop_tree(nw); return 0; }
    if (rename(nw, d)) { rt_log("update: the new copy can't be moved: %s\n", strerror(errno)); rename(old, d); drop_tree(nw); return 0; }
    drop_tree(old);
    return 1;
}

/* ---- update.h ---- */
update_why_t update_sys_can(int64_t package_size) {
    if (!init() || ask("updatePossible", NULL, NULL) != 1) return UPDATE_NO_RIGHTS;
    char f[P];
    snprintf(f, sizeof f, "%s", g_dir);
    *strrchr(f, '/') = 0;
    const long long room = datadir_free_bytes(f);
    const long long want = package_size * 3 + 50000000;  /* ours, the installer's copy, the new app */
    if (room < 0 || room >= want) return UPDATE_FINE;
    update_need(want - room);
    return UPDATE_NO_ROOM;
}
update_why_t update_sys_unpack(const uint8_t *file, size_t len, const char *version, const atom_int *stop, atom_i64 *done) {
    char p[P + 20];
    *done = 0;
    if (!init() || !update_ver_newer(version, update_ver_own())) return UPDATE_WRONG_FILE;
    clear();
    if (mkdir(g_dir, 0700) && errno != EEXIST) return why_of(errno);
    int e = note_write(version, "load");
    if (!e) e = store(at(p, "new.apk"), file, len, stop, done);
    if (e) clear();
    return !e ? UPDATE_FINE : e < 0 ? UPDATE_BROKEN_OFF : why_of(e);
}
update_why_t update_sys_try(const atom_int *stop) {
    char p[P + 20];
    note_t n;
    if (!note_read(&n)) return UPDATE_REFUSED;
    const int r = ask("updateCheck", at(p, "new.apk"), n.to);
    if (*stop) return UPDATE_BROKEN_OFF;
    if (r) { rt_log("update: the package doesn't fit (%d)\n", r); return r == 5 || r == 8 ? UPDATE_REFUSED : UPDATE_WRONG_FILE; }  /* 5: it needs a newer Android; 8: Android didn't tell */
    return note_write(n.to, "ready") ? UPDATE_DISK : UPDATE_FINE;
}
void update_sys_drop(void) { if (init()) clear(); }
int update_sys_swap(void) {
    char p[P + 20];
    note_t n;
    if (!note_read(&n) || strcmp(n.step, "ready")) { rt_log("update: nothing to install\n"); return -1; }
    if (test_getenv("FFD_TEST_UPDATE_REFUSE")) return -1;
    if (!copy_aside()) { rt_log("update: no copy of the saves, so no update\n"); return UPDATE_STAYS(UPDATE_SAVES); }
    const int e = note_write(n.to, "install");  /* found by the old version again = it wasn't installed. Without that note nobody could tell the player: no installer */
    if (e) { rt_log("update: the note can't be written (%s), so no update\n", strerror(e)); return UPDATE_STAYS(why_of(e)); }
    rt_log("update: %s -> %s, over to Android's installer\n", n.from, n.to);
    ask("update", at(p, "new.apk"), NULL);  /* the black page ends this process: whoever comes back from here is still the old game, and opens again */
    rt_log("update: the page for the installer did not come\n");
    return -1;
}
int update_sys_start(int argc, char **argv) { (void)argc; (void)argv; return -1; }
int update_sys_boot(char went_back[24]) {
    note_t n;
    went_back[0] = 0;
    if (!init()) return -1;
    if (note_read(&n) && !strcmp(n.from, update_ver_own()) && !strcmp(n.step, "install")) snprintf(went_back, 24, "%s", n.to);  /* the player said no, or Android did */
    clear();
    return -1;
}
void update_sys_lives(void) {}
void update_sys_closing(void) {}
int update_sys_check(void) { return 1; }  /* (Android has no --update-check) */
#endif
