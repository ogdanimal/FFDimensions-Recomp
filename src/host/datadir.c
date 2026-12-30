/* Per-user data folder layout + the move of old 1.2.0 installs, see datadir.h and docs/LAUNCHER.md section 3. */
#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE /* glibc: nftw / FTW_* need X/Open extensions, which -std=gnu11 alone does not give */
#endif
#include "dlgback.h"
#include "datadir.h"
#include "winlog.h"

#include <SDL3/SDL.h>
#include "hidewin.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "../runtime/sha256.h"
#include "../runtime/obbfile.h"
#include "../runtime/overlay.h"  /* ov_check: Dimensional Shuffle */
#include "../runtime/saves.h"  /* rt_no_dialogs */
#include "../runtime/sheetahead.h"
#include "../runtime/savecheck.h"
#ifdef _WIN32
#include "../runtime/win32.h"
#include <io.h> /* _commit */
#include <windows.h>  /* GetDiskFreeSpaceExA */
#else
#include <sys/statvfs.h>
#include <unistd.h>
#endif
#include "runfile.h"
#ifndef FFD_APP_VERSION  /* CMakeLists: the release's number */
#define FFD_APP_VERSION "dev"
#endif
#include "testhooks.h"  /* test_getenv: compiled out of release builds (Fable 6.3) */

/* D8: move old root game/ + ffd-data/ into v120/ at start, on every platform (Android since 12-10, once the device tools learned v120/:
 * refdiff.app_path). FFD_DATADIR_MIGRATE=0 (args.txt ENV line on Android) turns it off for a test; the fallback reader plays either way. */
#define DATADIR_MIGRATE_DEFAULT 1
#define DEFAULT_VERSION FFD_V120 /* D4a */

#define CONFIG_NAME "config.txt"
static const char *const VDIR[FFD_NVER] = {"v120", "v113"};
static const char *const VNAME[FFD_NVER] = {"1.2.0", "1.1.3"};
static const char *const VIMPORT[FFD_NVER] = {"import=ffd-1.2.0", "import=ffd-1.1.3"};
#define V113_OBB "main.113.com.square_enix.android_googleplay.ffl_gp.obb"

static char g_root[1024];
static const char *saves_root(void);  /* <root>/saves, or the Dimensional Job Fiesta run's (datadir_runs.inc) */
static int g_migrate;  /* D8 on: new 1.2.0 folders go to v120/; off (Android default): to the root as before */
static char g_settings[1100];

static int is_dir(const char *p) { struct stat st; return stat(p, &st) == 0 && S_ISDIR(st.st_mode); }
static int is_file(const char *p) { struct stat st; return stat(p, &st) == 0 && S_ISREG(st.st_mode); }
static int exists(const char *p) { struct stat st; return stat(p, &st) == 0; }

const char *datadir_root(void) { return g_root; }
const char *datadir_settings_path(void) { return g_settings; }
const char *datadir_version_name(ffd_ver_t v) { return VNAME[v]; }
const char *datadir_app_version(void) { return FFD_APP_VERSION; }

/* <root>/v120/<rel> if it exists, else the old <root>/<rel> if that exists (fallback reader), else where a new one goes. */
static void pick120(char *out, size_t n, const char *rel) {
    char nw[1200], old[1200];
    snprintf(nw, sizeof nw, "%s/v120/%s", g_root, rel);
    snprintf(old, sizeof old, "%s/%s", g_root, rel);
    snprintf(out, n, "%s", exists(nw) ? nw : exists(old) ? old : g_migrate ? nw : old);
}

static void legacy_files(ffd_ver_t v, char *out, size_t n);
static void pick120(char *out, size_t n, const char *rel);
void datadir_paths(ffd_ver_t v, ffd_paths_t *p) {
    snprintf(p->dir, sizeof p->dir, "%s/%s", g_root, VDIR[v]);
    if (v == FFD_V120) {
        pick120(p->game, sizeof p->game, "game");  /* game/ moves as one piece: lib, obb and raw come from the same copy */
        snprintf(p->lib, sizeof p->lib, "%s/lib/arm64-v8a/libjniproxy.so", p->game);
        snprintf(p->obb, sizeof p->obb, "%s/assets/main.obb", p->game);
        snprintf(p->raw, sizeof p->raw, "%s/raw", p->game);
    } else {
        snprintf(p->game, sizeof p->game, "%s/game", p->dir);
        snprintf(p->lib, sizeof p->lib, "%s/lib/armeabi/libjniproxy.so", p->game);
        snprintf(p->obb, sizeof p->obb, "%s/assets/" V113_OBB, p->game);
        snprintf(p->raw, sizeof p->raw, "%s/raw", p->game);
    }
    /* the one shared saves folder; fallback reader: when the move of an old save.bin failed, that version keeps using its old folder */
    snprintf(p->saves, sizeof p->saves, "%s", saves_root());
    char sb[1400];
    snprintf(sb, sizeof sb, "%s/files/save.bin", p->saves);
    if (!datadir_run()[0] && !is_file(sb)) {  /* (a run without a save yet is a new game, never an old folder's save) */
        char lf[1300], lb[1400];
        legacy_files(v, lf, sizeof lf);
        snprintf(lb, sizeof lb, "%s/save.bin", lf);
        if (is_file(lb)) { *strrchr(lf, '/') = 0; snprintf(p->saves, sizeof p->saves, "%s", lf); }
    }
}

/* ---- config.txt: key=value lines; unknown lines are kept ---- */
#define CFG_MAX 32
static char g_cfg[CFG_MAX][128];
static int g_ncfg;

static SDL_SpinLock g_cfg_lock;  /* the file: read by an import thread too (datadir_imported); the lines in g_cfg are the main thread's */
static void cfg_read(void) {
    char path[1100], line[256];
    snprintf(path, sizeof path, "%s/" CONFIG_NAME, g_root);
    g_ncfg = 0;
    FILE *f = fopen(path, "r");
    if (!f) return;
    while (g_ncfg < CFG_MAX && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (line[0]) snprintf(g_cfg[g_ncfg++], sizeof g_cfg[0], "%s", line);
    }
    fclose(f);
}

static int cfg_write(void) {
    char path[1100], tmp[1110];
    snprintf(path, sizeof path, "%s/" CONFIG_NAME, g_root);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) return -1;
    /* import=ffd-1.2.0 first: builds before the launcher read only the first line */
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < g_ncfg; i++)
            if ((strcmp(g_cfg[i], VIMPORT[FFD_V120]) == 0) == (pass == 0)) fprintf(f, "%s\n", g_cfg[i]);
    if (fflush(f) != 0) { fclose(f); remove(tmp); return -1; }
#ifdef _WIN32
    _commit(_fileno(f));  /* Fable 1.10: on disk before the rename */
#else
    fsync(fileno(f));
#endif
    if (fclose(f) != 0) { remove(tmp); return -1; }
    SDL_LockSpinlock(&g_cfg_lock);
#ifdef _WIN32
    const int bad = win32_replace(tmp, path) != 0;  /* rename() would refuse the existing file */
#else
    const int bad = rename(tmp, path) != 0;
#endif
    SDL_UnlockSpinlock(&g_cfg_lock);
    if (bad) remove(tmp);
    return bad ? -1 : 0;
}

static int cfg_find(const char *line) {
    for (int i = 0; i < g_ncfg; i++) if (!strcmp(g_cfg[i], line)) return i;
    return -1;
}
static int cfg_find_key(const char *key) {  /* "last_version=" */
    size_t k = strlen(key);
    for (int i = 0; i < g_ncfg; i++) if (!strncmp(g_cfg[i], key, k)) return i;
    return -1;
}
static void cfg_del(int i) { memmove(g_cfg[i], g_cfg[i + 1], (size_t)(g_ncfg - i - 1) * sizeof g_cfg[0]); g_ncfg--; }

int datadir_imported(ffd_ver_t v) {  /* from any thread */
    char path[1100], line[256];
    int yes = 0;
    snprintf(path, sizeof path, "%s/" CONFIG_NAME, g_root);
    SDL_LockSpinlock(&g_cfg_lock);
    FILE *f = fopen(path, "r");
    for (int n = 0; f && !yes && n < CFG_MAX && fgets(line, sizeof line, f);) {  /* the lines cfg_read takes */
        line[strcspn(line, "\r\n")] = 0;
        if (line[0]) { n++; yes = !strcmp(line, VIMPORT[v]); }
    }
    if (f) fclose(f);
    SDL_UnlockSpinlock(&g_cfg_lock);
    return yes;
}

static void join(char *out, size_t n, const char *a, const char *b);
/* a symlink, or on Windows any reparse point (junction, directory symlink): the removers of our own folders delete the link, never what
 * it points to (Fable B2, owner 12-21: an artist's custom\art linked to their working folder lost those files on Remove / re-import) */
int datadir_is_link(const char *p) {
#ifdef _WIN32
    DWORD a = GetFileAttributesA(p);  /* (UTF-8 code page: tools/win/ffd.exe.manifest) */
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
#else
    struct stat st;
    return lstat(p, &st) == 0 && S_ISLNK(st.st_mode);
#endif
}
static int files_there(ffd_ver_t v, const ffd_paths_t *p) {
    if (!is_file(p->lib) || !is_file(p->obb)) return 0;
#ifdef __ANDROID__
    if (v == FFD_V120 && !datadir_imported(v)) {  /* files pushed with adb (docs/PLATFORM-ANDROID.md) come without config.txt: then res/raw must be
                                                   * complete (Fable 1.9: a half-finished push is not "ready"): its 8 files */
        static const char *const k_raw[] = {"cancel.ogg", "failed.ogg", "language.dat", "moogle.png", "ok.ogg", "person.anmb2", "r_chocobo.png", "select.ogg"};
        for (size_t i = 0; i < sizeof k_raw / sizeof k_raw[0]; i++) {
            char f[1400];
            join(f, sizeof f, p->raw, k_raw[i]);
            if (!is_file(f)) return 0;
        }
        return 1;
    }
#endif
    return datadir_imported(v);
}
int (*datadir_check)(ffd_ver_t v, const char *lib, const char *obb);
int datadir_ready(ffd_ver_t v) {
    ffd_paths_t p;
    datadir_paths(v, &p);
    return files_there(v, &p) && (!datadir_check || datadir_check(v, p.lib, p.obb));
}

int datadir_set_imported(ffd_ver_t v, int on) {
    cfg_read();
    int i = cfg_find(VIMPORT[v]);
    if (on == (i >= 0)) return 0;
    if (on) { if (g_ncfg >= CFG_MAX) return -1; snprintf(g_cfg[g_ncfg++], sizeof g_cfg[0], "%s", VIMPORT[v]); }
    else cfg_del(i);
    return cfg_write();
}

/* v0.5.1 (ORCH 12-15): "import_gen=ffd-1.2.0:N", the generation of the importer that made the import (import.c IMPORT_GEN), so the
 * RecompLauncher prepare step can redo an import an older build made when the current one writes more (v0.5.0: the window icon). An
 * import without the line (older builds) is generation 1. Older builds keep the line when they rewrite config.txt (they keep every line). */
static const char *const VGEN[FFD_NVER] = {"import_gen=ffd-1.2.0:", "import_gen=ffd-1.1.3:"};
int datadir_import_gen(ffd_ver_t v) {
    cfg_read();
    int i = cfg_find_key(VGEN[v]);
    return i < 0 ? 1 : atoi(g_cfg[i] + strlen(VGEN[v]));
}
int datadir_set_import_gen(ffd_ver_t v, int gen) {
    cfg_read();
    int i = cfg_find_key(VGEN[v]);
    if (i < 0) { if (g_ncfg >= CFG_MAX) return -1; i = g_ncfg++; }
    snprintf(g_cfg[i], sizeof g_cfg[0], "%s%d", VGEN[v], gen);
    return cfg_write();
}

ffd_ver_t datadir_last(void) {
    cfg_read();
    int i = cfg_find_key("last_version=");
    if (i >= 0)
        for (int v = 0; v < FFD_NVER; v++) if (!strcmp(g_cfg[i] + 13, VNAME[v])) return (ffd_ver_t)v;
    return DEFAULT_VERSION;
}

int datadir_set_last(ffd_ver_t v) {
    cfg_read();
    int i = cfg_find_key("last_version=");
    char line[64];
    snprintf(line, sizeof line, "last_version=%s", VNAME[v]);
    if (i >= 0 && !strcmp(g_cfg[i], line)) return 0;
    if (i >= 0) cfg_del(i);
    if (g_ncfg >= CFG_MAX) return -1;
    snprintf(g_cfg[g_ncfg++], sizeof g_cfg[0], "%s", line);
    return cfg_write();
}

int datadir_count_ready(void) {
    int n = 0;
    for (int v = 0; v < FFD_NVER; v++) n += datadir_ready((ffd_ver_t)v);
    return n;
}

/* ---- 12-10 owner decision: one shared saves folder <root>/saves (replaces D3a copy saves) ----
 * Both engines keep save.bin in <data>/files/. Old builds kept one per version: 1.2.0 in v120/ffd-data/files (or the root's ffd-data),
 * 1.1.3 in v113/files. The first start of this build moves them in, one rename per file (the crash-safe D8a style; a failed rename leaves
 * the old file where it was, and the fallback reader in datadir_paths keeps using it): only one old save.bin = moved in; both = the newer
 * by mtime becomes save.bin and the other is kept next to it as save.bin.from-<version> (never deleted). One log line with the result. */
static void legacy_files(ffd_ver_t v, char *out, size_t n) {
    if (v == FFD_V120) {
        char d[1200];
        pick120(d, sizeof d, "ffd-data");
        snprintf(out, n, "%s/files", d);
    } else snprintf(out, n, "%s/%s/files", g_root, VDIR[FFD_V113]);
}

static int move_file(const char *from, const char *to) {
#ifdef _WIN32
    return win32_replace(from, to);
#else
    return rename(from, to);
#endif
}

static void datadir_migrate_saves(void) {
    char sdir[1200], sfiles[1300], shared[1400];
    snprintf(sdir, sizeof sdir, "%s/saves", g_root);
    snprintf(sfiles, sizeof sfiles, "%s/files", sdir);
    snprintf(shared, sizeof shared, "%s/save.bin", sfiles);
    if (is_file(shared)) return;
    char old[FFD_NVER][1400];
    time_t mt[FFD_NVER] = {0};
    int has[FFD_NVER], n = 0;
    for (int v = 0; v < FFD_NVER; v++) {
        char f[1300];
        legacy_files((ffd_ver_t)v, f, sizeof f);
        snprintf(old[v], sizeof old[v], "%s", f);
        char sb[1500];
        snprintf(sb, sizeof sb, "%s/save.bin", f);
        struct stat st;
        has[v] = stat(sb, &st) == 0 && S_ISREG(st.st_mode);
        if (has[v]) { mt[v] = st.st_mtime; n++; }
    }
    if (!n) return;
    mkdir(sdir, 0755);
    mkdir(sfiles, 0755);
    int win = has[FFD_V120] && (!has[FFD_V113] || mt[FFD_V120] >= mt[FFD_V113]) ? FFD_V120 : FFD_V113, lose = win == FFD_V120 ? FFD_V113 : FFD_V120;
    char src[1500], dst[1500];
    int bad = 0;
    static const char *const ext[] = {"", ".bak"};
    if (n == 2) {  /* the other one first: a crash in between leaves the newer one alone, which the next start moves as "only one" */
        for (int e = 0; e < 2; e++) {
            snprintf(src, sizeof src, "%s/save.bin%s", old[lose], ext[e]);
            snprintf(dst, sizeof dst, "%s/save.bin.from-%s%s", sfiles, VNAME[lose], ext[e]);
            if (is_file(src) && move_file(src, dst) != 0) { if (!e) bad = 1; }
        }
    }
    if (!bad)
        for (int e = 0; e < 2; e++) {
            snprintf(src, sizeof src, "%s/save.bin%s", old[win], ext[e]);
            snprintf(dst, sizeof dst, "%s/save.bin%s", sfiles, ext[e]);
            if (is_file(src) && move_file(src, dst) != 0) { if (!e) bad = 1; }
        }
    for (int k = 0; k < 2 && !bad; k++) {  /* the install id file (ffl.bin): from whichever version had one */
        int v = k ? lose : win;
        snprintf(src, sizeof src, "%s/ffl.bin", old[v]);
        snprintf(dst, sizeof dst, "%s/ffl.bin", sfiles);
        if (is_file(src) && !exists(dst)) move_file(src, dst);
    }
    if (bad) fprintf(stderr, "datadir: saves: cannot move the old save.bin into %s (%s); still using the old place\n", sfiles, strerror(errno));
    else if (n == 1) fprintf(stderr, "datadir: saves: moved %s's save.bin into %s\n", VNAME[win], sfiles);
    else fprintf(stderr, "datadir: saves: both versions had a save.bin; the newer (%s) is now %s, %s's kept as save.bin.from-%s\n", VNAME[win], shared, VNAME[lose], VNAME[lose]);
}

/* ---- owner 12-11: save import. A save.bin dropped into <root>/import/ (desktop, any platform) or, on Android, into the app's external files
 * folder <Android/data/<pkg>/files>/import/ (adb push works there for a release build, where run-as and /data/data do not; RELEASE-RC2.md)
 * replaces saves/files/save.bin at the next start. Checked first: exactly 260000 bytes and at least one slot with status 3 and a good checksum
 * (the layout saves.c checks). A bad file is renamed save.bin.rejected and the save stays untouched. A good one is copied crash-safe (tmp + rename);
 * the old save.bin (+ .bak, the game's backup of it) is kept as save.bin.before-import(.bak), or .before-import.2, .3, ... when that name
 * is taken (a second import never overwrites an earlier kept save); then the import file is deleted. One log line
 * (SDL_Log: stderr on the desktop, logcat tag SDL on Android, where stderr goes nowhere). */
#define IMPORT_SAVE_SIZE 260000
static int import_valid_slots(const unsigned char *b) {
    int ok = 0;
    for (int n = 0; n < 16; n++) {
        const unsigned char *sl = b + 0x80 + n * 0x3b5c;
        if (sl[0] != 3) continue;
        unsigned sum = 0;
        for (int i = 0; i < 0x3b5c - 1; i++) sum += sl[i];
        if ((sum & 0xff) == sl[0x3b5c - 1]) ok++;
    }
    return ok;
}
/* a file that a player brings in or takes along: also the contents (savecheck.h). Not for the player's own backups, which must always come back */
static int outside_save_ok(const unsigned char *b) {
    const char *why = NULL;
    if (save_file_ok(b, IMPORT_SAVE_SIZE, &why)) return 1;
    SDL_Log("datadir: this save cannot be played: %s", why ? why : "?");
    return 0;
}
/* .. and its Quick Save's back part (savecheck.h save_place_wrong). Only for what comes in: an own file is never refused for it */
static int outside_place_ok(const unsigned char *b) {
    const uint8_t *s = save_slot(b, SAVE_SLOTS - 1);
    const char *why = save_slot_whole(s) ? save_place_wrong(s) : NULL;
    if (why) SDL_Log("datadir: this Quick Save cannot be played: %s", why);
    return !why;
}
static void datadir_import_one(const char *dir, const char *sdir) {  /* sdir: the saves folder it goes to */
    char src[1300], rej[1320];
    snprintf(src, sizeof src, "%s/save.bin", dir);
    if (!is_file(src)) return;
    snprintf(rej, sizeof rej, "%s.rejected", src);
    FILE *f = fopen(src, "rb");
    if (!f) { SDL_Log("datadir: import: cannot read %s (%s); the save is untouched\n", src, strerror(errno)); return; }
    unsigned char *b = (unsigned char *)malloc(IMPORT_SAVE_SIZE + 1);
    size_t n = b ? fread(b, 1, IMPORT_SAVE_SIZE + 1, f) : 0;
    fclose(f);
    int slots = b && n == IMPORT_SAVE_SIZE ? import_valid_slots(b) : 0;
    if (n != IMPORT_SAVE_SIZE || !slots) {
        SDL_Log("datadir: import: %s rejected (%s); the save is untouched, the file is now %s\n", src,
                n != IMPORT_SAVE_SIZE ? (n > IMPORT_SAVE_SIZE ? "longer than 260000 bytes" : "shorter than 260000 bytes") : "no valid slot", rej);
        move_file(src, rej);
        free(b);
        return;
    }
    char sfiles[1300], dst[1400], tmp[1420], keep[1440], bak[1420], keepbak[1460];
    snprintf(sfiles, sizeof sfiles, "%s/files", sdir);
    mkdir(sdir, 0755);
    mkdir(sfiles, 0755);
    snprintf(dst, sizeof dst, "%s/save.bin", sfiles);
    snprintf(tmp, sizeof tmp, "%s.import-tmp", dst);
    snprintf(keep, sizeof keep, "%s/save.bin.before-import", sfiles);
    for (int k = 2; is_file(keep) && k < 1000; k++)  /* Fable 1.1: a second import (Android checks two folders in one start) keeps the first original */
        snprintf(keep, sizeof keep, "%s/save.bin.before-import.%d", sfiles, k);
    snprintf(bak, sizeof bak, "%s.bak", dst);
    snprintf(keepbak, sizeof keepbak, "%s.bak", keep);
    FILE *o = fopen(tmp, "wb");
    int ok = o && fwrite(b, 1, IMPORT_SAVE_SIZE, o) == IMPORT_SAVE_SIZE && fflush(o) == 0;
#ifdef _WIN32
    if (ok) ok = _commit(_fileno(o)) == 0;
#else
    if (ok) ok = fsync(fileno(o)) == 0;
#endif
    if (o && fclose(o) != 0) ok = 0;
    free(b);
    if (!ok) { SDL_Log("datadir: import: cannot write %s (%s); the save is untouched\n", tmp, strerror(errno)); remove(tmp); return; }
    int had = is_file(dst);
    if (had && move_file(dst, keep) != 0) { SDL_Log("datadir: import: cannot keep the old save as %s (%s); the save is untouched\n", keep, strerror(errno)); remove(tmp); return; }
    if (is_file(bak)) move_file(bak, keepbak);
    if (move_file(tmp, dst) != 0) {
        SDL_Log("datadir: import: cannot put %s in place (%s); the old save is back\n", dst, strerror(errno));
        if (had) move_file(keep, dst);
        remove(tmp);
        return;
    }
    remove(src);
    SDL_Log("datadir: import: %s (%d valid slot%s) is now the save %s%s%s\n", src, slots, slots == 1 ? "" : "s", dst,
            had ? "; the old one is kept as " : "", had ? keep : "");
}
static void datadir_import_save(void) {
    char d[1200];
    if (datadir_run()[0]) {  /* a run takes only its own restored backup; the others wait for the next normal start */
        snprintf(d, sizeof d, "%s/runs/%s/import", g_root, datadir_run());
        datadir_import_one(d, saves_root());
        return;
    }
    snprintf(d, sizeof d, "%s/import", g_root);
    datadir_import_one(d, saves_root());
#ifdef __ANDROID__
    const char *ex = SDL_GetAndroidExternalStoragePath();  /* /storage/emulated/0/Android/data/<pkg>/files: adb push reaches it, no permission needed */
    if (ex) { snprintf(d, sizeof d, "%s/import", ex); datadir_import_one(d, saves_root()); }
#endif
}

#ifndef _WIN32
#include <ftw.h>
static int rm_entry(const char *path, const struct stat *st, int flag, struct FTW *f) {
    (void)st; (void)flag; (void)f;
    return remove(path) == 0 ? 0 : -1;
}
#endif
/* D5b: the 1.1.3 per-user JIT warm list (<root>/v113/jit-warm.blocks, written by src/v113/cpu.cpp) belongs to the imported library:
 * removing or re-importing 1.1.3 deletes it (the engine also refuses a list whose header names another library) */
void datadir_drop_jit_list(void) {
    ffd_paths_t p;
    datadir_paths(FFD_V113, &p);
    char f[1200];
    for (int i = 0; i < 2; i++) {
        snprintf(f, sizeof f, "%s/jit-warm.blocks%s", p.dir, i ? ".tmp" : "");
        if (remove(f) == 0) fprintf(stderr, "datadir: deleted %s\n", f);
    }
}

int datadir_remove_game(ffd_ver_t v) {
    ffd_paths_t p;
    datadir_paths(v, &p);
    size_t L = strlen(p.game), R = strlen(g_root);
    /* guard: only a folder named game directly inside the root or inside the root's v120/ v113/ is ever deleted */
    if (L < 5 || strcmp(p.game + L - 5, "/game") || strncmp(p.game, g_root, R) || p.game[R] != '/' || strstr(p.game, "/..")) {
        fprintf(stderr, "datadir: refusing to remove %s\n", p.game);
        return -1;
    }
    /* Fable 1.8: import= is cleared only once the files are gone; a failed delete leaves the version imported (its files are still there) */
    if (v == FFD_V113) datadir_drop_jit_list();
    if (!is_dir(p.game)) return datadir_set_imported(v, 0) != 0 ? -1 : 0;
    obbfile_let_go();
#ifndef _WIN32
    if (nftw(p.game, rm_entry, 16, FTW_DEPTH | FTW_PHYS) != 0) { fprintf(stderr, "datadir: cannot remove all of %s (%s)\n", p.game, strerror(errno)); return -1; }
#else
    if (win32_rmtree(p.game) != 0) { fprintf(stderr, "datadir: cannot remove all of %s\n", p.game); return -1; }
#endif
    if (datadir_set_imported(v, 0) != 0) return -1;
    fprintf(stderr, "datadir: removed %s (version %s; saves kept)\n", p.game, VNAME[v]);
    return 0;
}

/* ---- D8a: move <root>/game and <root>/ffd-data into <root>/v120 ----
 * One rename per folder (same volume, atomic). A folder whose new place already exists is left alone (never merged or overwritten:
 * the reader then uses the v120/ copy, the old one stays for the user). A failed rename leaves the old folder in use. */
static void datadir_migrate(void) {
    static const char *const items[] = {"game", "ffd-data"};
    char v120[1100];
    snprintf(v120, sizeof v120, "%s/v120", g_root);
    for (int i = 0; i < 2; i++) {
        char old[1200], nw[1200];
        snprintf(old, sizeof old, "%s/%s", g_root, items[i]);
        snprintf(nw, sizeof nw, "%s/%s", v120, items[i]);
        if (!is_dir(old)) continue;
        if (exists(nw)) { fprintf(stderr, "datadir: %s and %s both exist; using the second, the first is left as it is\n", old, nw); continue; }
        mkdir(v120, 0755);
        if (rename(old, nw) != 0) fprintf(stderr, "datadir: cannot move %s to %s (%s); still reading the old place\n", old, nw, strerror(errno));
        else fprintf(stderr, "datadir: moved %s to %s\n", old, nw);
    }
}


/* ==== user-chosen data folder (owner 12-11, docs/DATA-FOLDER-PLAN.md) ====
 * The default root (desktop SDL_GetPrefPath, Android the app-private files folder) holds datafolder.txt = the chosen root (one line), and,
 * while a move is under way, datafolder.moving = "old root\nnew root\n". datadir_open(): FFD_DATA_DIR > pointer > default. A move copies the
 * root's entries into <new>/.ffd-moving (SHA-256 of every file checked after the write), renames them into <new>, writes the pointer and
 * then deletes the old entries. Start-up finishes an interrupted move from the marker: pointer not yet at <new> = remove <new>/.ffd-moving
 * (the old root is still the one in use); pointer at <new> = delete what is left of the old root. Nothing else is ever deleted. */
#define POINTER_NAME "datafolder.txt"
#define MOVING_NAME "datafolder.moving"
#define MOVING_DIR ".ffd-moving"
static char g_default[1024], g_missing[1024];
static int g_env_root;  /* FFD_DATA_DIR set: no pointer, no move */
/* FFD_DATA_DIR, else RECOMPLAUNCHER_DATA (the folder RecompLauncher gives every game it starts, also with Easy Setup skipped), else NULL */
static const char *env_root(void) {
    const char *e = getenv("FFD_DATA_DIR");
    if (!e || !*e) e = getenv("RECOMPLAUNCHER_DATA");
    return e && *e ? e : NULL;
}

const char *datadir_default_root(void) { return g_default; }
const char *datadir_missing(void) { return g_missing; }
int datadir_env_override(void) { return g_env_root; }

static void strip_slash(char *p) { size_t L = strlen(p); while (L > 1 && (p[L - 1] == '/' || p[L - 1] == '\\')) p[--L] = 0; }
static void join(char *out, size_t n, const char *a, const char *b) { snprintf(out, n, "%s/%s", a, b); }
static int read_lines(const char *path, char l1[1024], char l2[1024]) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    char buf[2200] = "";
    size_t k = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[k] = 0;
    l1[0] = l2 ? (l2[0] = 0) : 0;
    char *nl = strchr(buf, '\n');
    if (nl) *nl = 0;
    snprintf(l1, 1024, "%s", buf);
    if (l2 && nl) { char *e = strchr(nl + 1, '\n'); if (e) *e = 0; snprintf(l2, 1024, "%s", nl + 1); }
    strip_slash(l1);
    if (l2) strip_slash(l2);
    return l1[0] != 0;
}
static int write_atomic(const char *path, const char *text) {
    char tmp[1200];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return -1;
    int ok = fputs(text, f) >= 0 && fflush(f) == 0;
#ifdef _WIN32
    if (ok) ok = _commit(_fileno(f)) == 0;
#else
    if (ok) ok = fsync(fileno(f)) == 0;
#endif
    if (fclose(f) != 0) ok = 0;
    if (!ok || move_file(tmp, path) != 0) { remove(tmp); return -1; }
    return 0;
}
/* paths compared as the file system does: Windows takes either slash and any letter case (ASCII), and ignores a trailing slash */
static int path_ceq(char a, char b) {
#ifdef _WIN32
    if (a == '\\') a = '/';
    if (b == '\\') b = '/';
    return SDL_tolower((unsigned char)a) == SDL_tolower((unsigned char)b);
#else
    return a == b;
#endif
}
static int path_sep(char c) {
#ifdef _WIN32
    return c == '/' || c == '\\';
#else
    return c == '/';
#endif
}
static size_t path_len(const char *p) { size_t L = strlen(p); while (L > 1 && path_sep(p[L - 1])) L--; return L; }
static int same_path(const char *a, const char *b) {
    size_t la = path_len(a), lb = path_len(b);
    if (la != lb) return 0;
    for (size_t i = 0; i < la; i++) if (!path_ceq(a[i], b[i])) return 0;
    return 1;
}
static int path_inside(const char *in, const char *dir) {  /* in is a folder somewhere below dir */
    size_t ld = path_len(dir), li = path_len(in);
    if (li <= ld || !path_sep(in[ld])) return 0;
    for (size_t i = 0; i < ld; i++) if (!path_ceq(in[i], dir[i])) return 0;
    return 1;
}
/* The system's own limit for a whole path: Windows 259 letters (we don't ask for more), elsewhere 1023 bytes and our buffers. in_use: 0 = a new folder, which
 * must leave room for the longest path inside (custom.sets, a run, the copy's .ffd-moving); 1 = the one in use: the longest that can play at all, so a
 * folder that worked in v0.9.0 goes on working (Windows: 220, then \v120\game\lib\arm64-v8a\libjniproxy.so, 39 letters, ends at 259; tried 12-24: with 221
 * the game's files are "not imported"; 1.1.3's pack has a longer name and ends at 187); 2 = the one in use when a run is played: room for the run's save */
static int too_long(const char *root, int in_use) {
#ifdef _WIN32
    static const size_t most[3] = {150, 220, 210};
    return SDL_utf8strlen(root) > most[in_use];
#else
    return strlen(root) > (in_use ? 850u : 800u);
#endif
}
static int usable_dir(const char *p) {  /* exists and a file can be created in it */
    if (!is_dir(p)) return 0;
    char t[1200];
    join(t, sizeof t, p, ".ffd-write-test");
    FILE *f = fopen(t, "wb");
    if (!f) return 0;
    fclose(f);
    remove(t);
    return 1;
}

/* ---- tree helpers (SDL filesystem: the same code on Windows, Linux, Mac, Android) */
typedef struct { int n, cap; char (*name)[256]; } names_t;
static SDL_EnumerationResult SDLCALL names_cb(void *ud, const char *dir, const char *f) {
    (void)dir;
    names_t *l = ud;
    if (l->n == l->cap) {
        int c = l->cap ? l->cap * 2 : 32;
        void *nn = realloc(l->name, (size_t)c * sizeof *l->name);
        if (!nn) return SDL_ENUM_FAILURE;
        l->name = nn; l->cap = c;
    }
    snprintf(l->name[l->n++], sizeof l->name[0], "%s", f);
    return SDL_ENUM_CONTINUE;
}
static int list_dir(const char *p, names_t *l) { l->n = l->cap = 0; l->name = NULL; return SDL_EnumerateDirectory(p, names_cb, l) ? 0 : -1; }
#include "datadir_lock.inc"
static int is_root_meta(const char *name) { return !strcmp(name, POINTER_NAME) || !strcmp(name, MOVING_NAME) || !strcmp(name, MOVING_DIR) || !strncmp(name, POINTER_NAME ".", sizeof POINTER_NAME) || !strcmp(name, LOCK_ROOT) || !strcmp(name, LOCK_DEFAULT); }  /* (the lock files: never copied, moved or counted) */

/* a symlink or junction is never followed (SDL_GetPathInfo / SDL_EnumerateDirectory follow them). Windows: a name-surrogate reparse point
 * (junction, symlink, mount point); OneDrive-style cloud placeholders are reparse points too but hold the file itself, so they are not links.
 * A move refuses a root that holds a link (what it points to would be copied, or left out); remove_tree deletes the link only. */
#ifdef _WIN32
static int utf8_wide(const char *p, wchar_t *w, int n) { return MultiByteToWideChar(CP_UTF8, 0, p, -1, w, n) > 0; }
#endif
static int is_link(const char *p, int *isdir) {
#ifdef _WIN32
    wchar_t w[1100];
    WIN32_FIND_DATAW fd;
    if (!utf8_wide(p, w, 1100)) return 0;
    HANDLE h = FindFirstFileW(w, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    FindClose(h);
    if (isdir) *isdir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    return (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(fd.dwReserved0);
#else
    struct stat ls;
    if (isdir) *isdir = 0;
    return lstat(p, &ls) == 0 && S_ISLNK(ls.st_mode);
#endif
}
static char g_link[1400];  /* the first link tree_size met */
static long long tree_size(const char *p) {  /* -1 = unreadable, -2 = holds a link (g_link) */
    if (is_link(p, NULL)) { snprintf(g_link, sizeof g_link, "%s", p); return -2; }
    SDL_PathInfo pi;
    if (!SDL_GetPathInfo(p, &pi)) return -1;
    if (pi.type == SDL_PATHTYPE_FILE) return (long long)pi.size;
    if (pi.type != SDL_PATHTYPE_DIRECTORY) return 0;
    names_t l;
    if (list_dir(p, &l)) return -1;
    long long t = 0;
    for (int i = 0; i < l.n && t >= 0; i++) {
        char c[1400];
        join(c, sizeof c, p, l.name[i]);
        long long s = tree_size(c);
        t = s < 0 ? s : t + s;
    }
    free(l.name);
    return t;
}
static int remove_tree(const char *p) {
    int dir = 0;
    if (is_link(p, &dir)) {  /* the link itself, never what it points to */
#ifdef _WIN32
        wchar_t w[1100];
        int ok = utf8_wide(p, w, 1100) && (dir ? RemoveDirectoryW(w) : DeleteFileW(w));
#else
        int ok = remove(p) == 0;
#endif
        SDL_Log("datadir: %s the link %s (what it points to is not touched)", ok ? "removed" : "cannot remove", p);
        return ok ? 0 : -1;
    }
    SDL_PathInfo pi;
    if (!SDL_GetPathInfo(p, &pi)) return 0;  /* already gone */
    if (pi.type == SDL_PATHTYPE_DIRECTORY) {
        names_t l;
        if (list_dir(p, &l)) return -1;
        int bad = 0;
        for (int i = 0; i < l.n; i++) { char c[1400]; join(c, sizeof c, p, l.name[i]); bad |= remove_tree(c); }
        free(l.name);
        if (bad) return -1;
    }
    return SDL_RemovePath(p) ? 0 : -1;
}

/* ---- the move (a worker thread; the F1 row polls datadir_move_status) */
static SDL_AtomicInt g_mv_state;  /* DM_* */
static volatile long long g_mv_total, g_mv_done;
static char g_mv_msg[1400], g_mv_new[1024];
static volatile int g_mv_cancel_test;  /* FFD_MOVE_ABORT_AT=<bytes>: test only, the process exits in the middle of the copy */

static int copy_file_verified(const char *src, const char *dst) {
    FILE *in = fopen(src, "rb"), *out = in ? fopen(dst, "wb") : NULL;
    if (!in || !out) { if (in) fclose(in); snprintf(g_mv_msg, sizeof g_mv_msg, "cannot open %s (%s)", in ? dst : src, strerror(errno)); return -1; }
    static unsigned char buf[1 << 20];
    sha256_t a, b;
    sha256_init(&a);
    size_t k;
    int ok = 1;
    static long long abort_at = -2;
    if (abort_at == -2) { const char *e = test_getenv("FFD_MOVE_ABORT_AT"); abort_at = e && *e ? atoll(e) : -1; }
    while (ok && (k = fread(buf, 1, sizeof buf, in)) > 0) {
        sha256_update(&a, buf, k);
        ok = fwrite(buf, 1, k, out) == k;
        g_mv_done += (long long)k;
        if (abort_at >= 0 && g_mv_done >= abort_at) { SDL_Log("datadir: move: FFD_MOVE_ABORT_AT reached, exiting mid-copy (test)"); _exit(3); }
    }
    if (ferror(in)) ok = 0;
    fclose(in);
    if (ok) ok = fflush(out) == 0;
#ifdef _WIN32
    if (ok) ok = _commit(_fileno(out)) == 0;
#else
    if (ok) ok = fsync(fileno(out)) == 0;
#endif
    if (fclose(out) != 0) ok = 0;
    if (!ok) { snprintf(g_mv_msg, sizeof g_mv_msg, "cannot write %s (%s)", dst, strerror(errno)); return -1; }
    in = fopen(dst, "rb");  /* read back */
    if (!in) { snprintf(g_mv_msg, sizeof g_mv_msg, "cannot read back %s", dst); return -1; }
    sha256_init(&b);
    while ((k = fread(buf, 1, sizeof buf, in)) > 0) sha256_update(&b, buf, k);
    fclose(in);
    char ha[65], hb[65];
    sha256_hex(&a, ha); sha256_hex(&b, hb);
    if (strcmp(ha, hb)) { snprintf(g_mv_msg, sizeof g_mv_msg, "the copy of %s does not match (SHA-256)", src); return -1; }
    return 0;
}
static int copy_tree(const char *src, const char *dst) {
    if (is_link(src, NULL)) { snprintf(g_mv_msg, sizeof g_mv_msg, "%s is a link (symlink or junction); remove it, then move again", src); return -1; }
    SDL_PathInfo pi;
    if (!SDL_GetPathInfo(src, &pi)) { snprintf(g_mv_msg, sizeof g_mv_msg, "cannot read %s", src); return -1; }
    if (pi.type == SDL_PATHTYPE_FILE) return copy_file_verified(src, dst);
    if (pi.type != SDL_PATHTYPE_DIRECTORY) return 0;
    if (!SDL_CreateDirectory(dst)) { snprintf(g_mv_msg, sizeof g_mv_msg, "cannot create %s (%s)", dst, SDL_GetError()); return -1; }
    names_t l;
    if (list_dir(src, &l)) { snprintf(g_mv_msg, sizeof g_mv_msg, "cannot list %s", src); return -1; }
    int r = 0;
    for (int i = 0; i < l.n && !r; i++) {
        char a[1400], b[1400];
        join(a, sizeof a, src, l.name[i]); join(b, sizeof b, dst, l.name[i]);
        r = copy_tree(a, b);
    }
    free(l.name);
    return r;
}
static long long free_bytes(const char *p) {
#ifdef _WIN32
    ULARGE_INTEGER fb;
    return GetDiskFreeSpaceExA(p, &fb, NULL, NULL) ? (long long)fb.QuadPart : -1;
#else
    struct statvfs v;
    return statvfs(p, &v) == 0 ? (long long)v.f_bavail * (long long)v.f_frsize : -1;
#endif
}
long long datadir_free_bytes(const char *p) { return free_bytes(p); }
static int SDLCALL move_worker(void *ud) {
    (void)ud;
    char old[1024], nw[1024], stage[1200], marker[1200], ptr[1200];
    snprintf(old, sizeof old, "%s", g_root);
    snprintf(nw, sizeof nw, "%s", g_mv_new);
    join(stage, sizeof stage, nw, MOVING_DIR);
    join(marker, sizeof marker, g_default, MOVING_NAME);
    join(ptr, sizeof ptr, g_default, POINTER_NAME);
    names_t l;
    if (list_dir(old, &l)) { snprintf(g_mv_msg, sizeof g_mv_msg, "cannot list %s", old); goto fail; }
    long long total = 0;
    for (int i = 0; i < l.n; i++) {  /* Fable 1.5: the new root itself is never copied into itself (defence: the start refuses nesting) */
        char me[1400]; join(me, sizeof me, old, l.name[i]);
        if (same_path(me, nw)) snprintf(l.name[i], sizeof l.name[i], "%s", MOVING_NAME);  /* a root-meta name: skipped by the copy, rename and delete loops */
        if (is_root_meta(l.name[i])) continue;
        char c[1400]; join(c, sizeof c, old, l.name[i]);
        g_link[0] = 0;
        long long s = tree_size(c);
        if (s == -2) { snprintf(g_mv_msg, sizeof g_mv_msg, "%s is a link (symlink or junction): a move would not copy what it points to; remove it (or move it by hand), then move again", g_link); goto fail_l; }
        if (s < 0) { snprintf(g_mv_msg, sizeof g_mv_msg, "cannot read %s", c); goto fail_l; }
        total += s;
    }
    g_mv_total = total; g_mv_done = 0;
    long long fr = free_bytes(nw);
    if (fr >= 0 && fr < total + total / 10) { snprintf(g_mv_msg, sizeof g_mv_msg, "not enough free space in %s (%lld MB free, %lld MB needed)", nw, fr >> 20, (total + total / 10) >> 20); goto fail_l; }
    char mk[2200];
    snprintf(mk, sizeof mk, "%s\n%s\n", old, nw);
    if (write_atomic(marker, mk)) { snprintf(g_mv_msg, sizeof g_mv_msg, "cannot write %s", marker); goto fail_l; }
    SDL_Log("datadir: move: %s -> %s (%lld MB), copying", old, nw, total >> 20);
    remove_tree(stage);
    if (!SDL_CreateDirectory(stage)) { snprintf(g_mv_msg, sizeof g_mv_msg, "cannot create %s (%s)", stage, SDL_GetError()); goto fail_stage; }
    for (int i = 0; i < l.n; i++) {
        if (is_root_meta(l.name[i])) continue;
        char a[1400], b[1400];
        join(a, sizeof a, old, l.name[i]); join(b, sizeof b, stage, l.name[i]);
        if (copy_tree(a, b)) goto fail_stage;
    }
    /* every file verified: into place. config.txt goes LAST (Fable 1.2): it marks a complete data folder (datadir_move_start's "already a data
     * folder" test), so a move interrupted between the renames never leaves a partial folder that looks complete */
    for (int pass = 0; pass < 2; pass++)
    for (int i = 0; i < l.n; i++) {
        if (is_root_meta(l.name[i]) || (strcmp(l.name[i], CONFIG_NAME) == 0) != pass) continue;
        char a[1400], b[1400];
        join(a, sizeof a, stage, l.name[i]); join(b, sizeof b, nw, l.name[i]);
        if (is_dir(b)) SDL_RemovePath(b);  /* an empty folder of the same name (checked empty above; a non-empty one stays and the rename fails) */
        if (!SDL_RenamePath(a, b)) { snprintf(g_mv_msg, sizeof g_mv_msg, "cannot rename %s (%s)", a, SDL_GetError()); goto fail_stage; }
    }
    SDL_RemovePath(stage);
    if (same_path(nw, g_default)) remove(ptr);  /* back to the default: no pointer */
    else { char t[1100]; snprintf(t, sizeof t, "%s\n", nw); if (write_atomic(ptr, t)) { snprintf(g_mv_msg, sizeof g_mv_msg, "cannot write %s", ptr); goto fail_stage; } }
    /* switched: from here a failure only leaves old files behind (the marker stays and the next start deletes them) */
    int left = 0;
    for (int i = 0; i < l.n; i++) {
        if (is_root_meta(l.name[i])) continue;
        char a[1400]; join(a, sizeof a, old, l.name[i]);
        if (remove_tree(a)) left = 1;
    }
    lock_moved();  /* the old folder's lock file goes, so an empty folder can go; the new one is held since the move began */
    if (!same_path(old, g_default)) SDL_RemovePath(old);  /* only when empty */
    if (!left) remove(marker);
    free(l.name);
    snprintf(g_mv_msg, sizeof g_mv_msg, "%s", nw);
    snprintf(g_settings, sizeof g_settings, "%s/settings.ini", nw);  /* the menu's save on close goes to the new folder (the old one is gone) */
    SDL_Log("datadir: move: done, the data folder is now %s%s", nw, left ? " (some old files are still open: removed at the next start)" : "; the old copy is deleted");
    SDL_SetAtomicInt(&g_mv_state, DM_DONE);
    return 0;
fail_stage:
    remove_tree(stage);
    remove(marker);
fail_l:
    free(l.name);
fail:
    lock_drop(LK_NEW, 1);  /* the folder it did not move to is not ours */
    SDL_Log("datadir: move: failed, the data folder stays %s: %s", old, g_mv_msg);
    SDL_SetAtomicInt(&g_mv_state, DM_FAILED);
    return 0;
}

int datadir_moving(void) { return SDL_GetAtomicInt(&g_mv_state) == DM_RUNNING; }

int datadir_move_status(int *pct, char *msg, size_t n) {
    int st = SDL_GetAtomicInt(&g_mv_state);
    if (pct) *pct = g_mv_total > 0 ? (int)(g_mv_done * 100 / g_mv_total) : 0;
    if (msg && n) snprintf(msg, n, "%s", st >= DM_DONE ? g_mv_msg : "");
    return st;
}

int datadir_move_start(const char *new_root) {
    saves_idle(0);
    sheetahead_stop();
    int st = SDL_GetAtomicInt(&g_mv_state);
    if (st == DM_RUNNING || st == DM_DONE) return -1;
    datadir_run_wait();
    obbfile_no_more();  /* the old folder is removed after the copy */
    SDL_SetAtomicInt(&g_mv_state, DM_IDLE);
    g_mv_total = g_mv_done = 0;
    char nw[1024];
    snprintf(nw, sizeof nw, "%s", new_root);
    strip_slash(nw);
#define REFUSE(...) do { snprintf(g_mv_msg, sizeof g_mv_msg, __VA_ARGS__); SDL_Log("datadir: move: refused: %s", g_mv_msg); SDL_SetAtomicInt(&g_mv_state, DM_FAILED); return -1; } while (0)
    if (g_env_root) REFUSE("FFD_DATA_DIR is set; it decides the data folder");
    if (strlen(new_root) >= sizeof nw || too_long(nw, 0)) REFUSE("this folder's path is too long. Choose a shorter one.");
    /* checked on the given path first (nothing created yet), and again on the full path (Windows: _fullpath, ".." and relative parts) */
    if (path_inside(nw, g_root) || path_inside(g_root, nw)) REFUSE("one folder is inside the other");
    if (!is_dir(nw) && !SDL_CreateDirectory(nw)) REFUSE("cannot create %s", nw);
    char *r = realpath(nw, NULL);
    if (r) { snprintf(nw, sizeof nw, "%s", r); free(r); strip_slash(nw); }
    if (too_long(nw, 0)) REFUSE("this folder's path is too long. Choose a shorter one.");  /* (behind a link) */
    char rootr[1024];  /* Fable 1.5: both sides resolved (a link or ".." in the data folder's own path) */
    snprintf(rootr, sizeof rootr, "%s", g_root);
    { char *rr = realpath(g_root, NULL); if (rr) { snprintf(rootr, sizeof rootr, "%s", rr); free(rr); strip_slash(rootr); } }
    if (same_path(nw, g_root) || same_path(nw, rootr)) REFUSE("that is already the data folder");
    if (path_inside(nw, g_root) || path_inside(g_root, nw) || path_inside(nw, rootr) || path_inside(rootr, nw)) REFUSE("one folder is inside the other");
    char cfg[1200];
    join(cfg, sizeof cfg, nw, CONFIG_NAME);
    if (lock_take(LK_NEW, nw, LOCK_ROOT, NULL, 0) == 0) REFUSE("%s is open in another window of the game. Close that window first.", nw);
    if (is_file(cfg)) {  /* already a data folder (another computer, an earlier move): use it as it is, copy nothing, delete nothing */
        char ptr[1200], t[1100];
        join(ptr, sizeof ptr, g_default, POINTER_NAME);
        snprintf(t, sizeof t, "%s\n", nw);
        if (same_path(nw, g_default) ? (remove(ptr), 0) : write_atomic(ptr, t)) { lock_drop(LK_NEW, 0); REFUSE("cannot write %s", ptr); }
        snprintf(g_mv_msg, sizeof g_mv_msg, "%s", nw);
        SDL_Log("datadir: move: %s already holds a data folder: using it as it is (nothing copied); %s is left as it is", nw, g_root);
        SDL_SetAtomicInt(&g_mv_state, DM_DONE);
        return 0;
    }
    names_t l;
    if (list_dir(nw, &l)) { lock_drop(LK_NEW, 1); REFUSE("cannot read %s", nw); }
    int other = 0;
    for (int i = 0; i < l.n; i++) {
        if (!strcmp(l.name[i], MOVING_DIR) || !strcmp(l.name[i], ".DS_Store") || is_root_meta(l.name[i])) continue;
        char c[1400];  /* an empty folder does not count (Android: the app's own Android/data folder keeps an empty import/ from the save import) */
        join(c, sizeof c, nw, l.name[i]);
        names_t sub;
        if (is_dir(c) && !list_dir(c, &sub)) { int empty = sub.n == 0; free(sub.name); if (empty) continue; }
        other = 1;
    }
    free(l.name);
    if (other && !same_path(nw, g_default)) { lock_drop(LK_NEW, 1); REFUSE("%s is not empty; choose an empty folder or create a new one", nw); }
    if (!usable_dir(nw)) { lock_drop(LK_NEW, 1); REFUSE("cannot write in %s", nw); }
    snprintf(g_mv_new, sizeof g_mv_new, "%s", nw);
    SDL_SetAtomicInt(&g_mv_state, DM_RUNNING);
    SDL_Thread *t = SDL_CreateThread(move_worker, "datadir-move", NULL);
    if (!t) { SDL_SetAtomicInt(&g_mv_state, DM_IDLE); lock_drop(LK_NEW, 1); REFUSE("cannot start the copy (%s)", SDL_GetError()); }
    SDL_DetachThread(t);
    return 0;
#undef REFUSE
}

/* start-up: finish what an interrupted move left (see the block comment) */
static void finish_move(void) {
    char marker[1200], ptr[1200], old[1024], nw[1024], cur[1024] = "";
    join(marker, sizeof marker, g_default, MOVING_NAME);
    if (!read_lines(marker, old, nw)) { remove(marker); return; }
    join(ptr, sizeof ptr, g_default, POINTER_NAME);
    if (!read_lines(ptr, cur, NULL)) snprintf(cur, sizeof cur, "%s", g_default);
    if (same_path(cur, nw)) {  /* switched: delete the old entries that are still there */
        char ncfg[1200];
        join(ncfg, sizeof ncfg, nw, CONFIG_NAME);
        if (!usable_dir(nw) || !is_file(ncfg)) {  /* Fable 1.4: the new folder is not there (SD card / drive removed): delete nothing, keep the marker */
            SDL_Log("datadir: move: %s is not available; the old copy %s is kept until it is", nw, old);
            return;
        }
        names_t l;
        int left = 0;
        if (!list_dir(old, &l)) {
            for (int i = 0; i < l.n; i++) {
                if (is_root_meta(l.name[i])) continue;
                char a[1400]; join(a, sizeof a, old, l.name[i]);
                left |= remove_tree(a) != 0;
            }
            free(l.name);
            if (!left && !same_path(old, g_default)) { char lf[1400]; join(lf, sizeof lf, old, LOCK_ROOT); remove(lf); }  /* (the lock file of the game that was moving) */
            if (!same_path(old, g_default)) SDL_RemovePath(old);
        }
        SDL_Log("datadir: move: finished an interrupted move: the old copy %s %s", old, left ? "could not be deleted completely" : "is deleted");
        if (left) return;  /* the marker stays: try again next time */
    } else {
        char st[1200];
        join(st, sizeof st, nw, MOVING_DIR);
        remove_tree(st);
        { char lf[1400]; join(lf, sizeof lf, nw, LOCK_ROOT); remove(lf); }  /* (the lock file of the game that was moving) */
        SDL_Log("datadir: move: an interrupted move to %s was undone (its partial copy removed); the data folder is still %s", nw, cur);
    }
    remove(marker);
}

/* the pointer's folder is not there (SD card removed, drive unmounted): a message, then the default for this run or quit */
static int missing_dialog(const char *path) {
    char text[1600];
    snprintf(text, sizeof text, "The data folder\n%s\nis not available (an SD card or drive removed?). Nothing was deleted.\n\n"
             "Use the default folder for this run (its own saves and game files), or quit and make the folder available again.", path);
    if (rt_no_dialogs()) { fprintf(stderr, "dialog (FFD_NO_DIALOGS): data folder missing -> use the default\n"); return 0; }
    const SDL_MessageBoxButtonData bt[2] = {{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 1, "Quit"}, {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 0, "Use the default folder for this run"}};
    SDL_MessageBoxData d = {SDL_MESSAGEBOX_WARNING, NULL, "FFDimensions: data folder not found", text, 2, bt, NULL};
    int id = 1;
    if (!SDL_ShowMessageBox(&d, &id)) return 0;  /* no dialog possible: keep playing on the default */
    return id;
}

/* desktop: the system folder picker (SDL, Windows / Linux / Mac); 1 = picked. Android: none (SDL has no folder dialog there) */
typedef struct { volatile int done; char path[1024]; } pick_t;
static void SDLCALL pick_cb(void *ud, const char *const *list, int filter) {
    (void)filter;
    pick_t *d = ud;
    if (list && list[0]) snprintf(d->path, sizeof d->path, "%s", list[0]);
    d->done = 1;
}
int datadir_pick_folder(char *out, size_t n) {
#ifdef __ANDROID__
    (void)out; (void)n;
    return 0;
#else
    static pick_t d;
    d.done = 0; d.path[0] = 0;
    if (rt_no_dialogs()) {
        const char *e = getenv("FFD_PICK_FOLDER");  /* tests: the folder the picker "returns" */
        fprintf(stderr, "dialog (FFD_NO_DIALOGS): folder picker -> %s\n", e && *e ? e : "cancelled");
        if (!e || !*e) return 0;
        snprintf(out, n, "%s", e);
        return 1;
    }
    SDL_ShowCursor();  /* (the pointer may be hidden over the game: mouseidle.h) */
    SDL_ShowOpenFolderDialog(pick_cb, &d, NULL, g_root[0] ? g_root : NULL, false);
    int quit = 0;  /* Fable 1.12: a quit asked while the picker is up is kept and posted again after it */
    while (!d.done) { SDL_Event ev; while (SDL_PollEvent(&ev)) if (ev.type == SDL_EVENT_QUIT) quit = 1; SDL_Delay(30); }
    dialog_back();
    if (quit) { SDL_Event q; SDL_zero(q); q.type = SDL_EVENT_QUIT; SDL_PushEvent(&q); }
    if (!d.path[0]) return 0;
    snprintf(out, n, "%s", d.path);
    return 1;
#endif
}

/* desktop: the system file picker for the custom asset import (owner 12-18): a .zip, or any file inside the folder to import; 1 = picked */
int datadir_pick_file(char *out, size_t n) {
#ifdef __ANDROID__
    (void)out; (void)n;
    return 0;
#else
    static pick_t d;
    d.done = 0; d.path[0] = 0;
    if (rt_no_dialogs()) {
        const char *e = getenv("FFD_PICK_FILE");  /* tests: the file the picker "returns" */
        fprintf(stderr, "dialog (FFD_NO_DIALOGS): file picker -> %s\n", e && *e ? e : "cancelled");
        if (!e || !*e) return 0;
        snprintf(out, n, "%s", e);
        return 1;
    }
#ifdef __APPLE__
    { int ffd_mac_pick_any(char *o, size_t len), r = ffd_mac_pick_any(out, n); if (r >= 0) return r; }  /* src/host/mac_pick.m: a file or a folder (M 12-18) */
#endif
    static const SDL_DialogFileFilter f[] = {{"A .zip, or any file in the folder", "zip;png;csv;ttf;otf;sp;jar;jam"}, {"All files", "*"}};
    SDL_ShowCursor();
    SDL_ShowOpenFileDialog(pick_cb, &d, NULL, f, 2, NULL, false);
    int quit = 0;
    while (!d.done) { SDL_Event ev; while (SDL_PollEvent(&ev)) if (ev.type == SDL_EVENT_QUIT) quit = 1; SDL_Delay(30); }
    dialog_back();
    if (quit) { SDL_Event q; SDL_zero(q); q.type = SDL_EVENT_QUIT; SDL_PushEvent(&q); }
    if (!d.path[0]) return 0;
    snprintf(out, n, "%s", d.path);
    return 1;
#endif
}

#ifdef __ANDROID__
#include <jni.h>
/* the second entry of Context.getExternalFilesDirs(null) = Android/data/<pkg>/files on a removable SD card (null or missing = none) */
static int android_sd_dir(char *out, size_t n) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jobject act = (jobject)SDL_GetAndroidActivity();
    int found = 0;
    if (!env || !act) return 0;
    jclass cls = (*env)->GetObjectClass(env, act);
    jmethodID m = (*env)->GetMethodID(env, cls, "getExternalFilesDirs", "(Ljava/lang/String;)[Ljava/io/File;");
    jobjectArray arr = m ? (jobjectArray)(*env)->CallObjectMethod(env, act, m, NULL) : NULL;
    if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); arr = NULL; }
    jsize len = arr ? (*env)->GetArrayLength(env, arr) : 0;
    for (jsize i = 1; i < len && !found; i++) {
        jobject f = (*env)->GetObjectArrayElement(env, arr, i);
        if (!f) continue;
        jclass fc = (*env)->GetObjectClass(env, f);
        jmethodID gp = (*env)->GetMethodID(env, fc, "getAbsolutePath", "()Ljava/lang/String;");
        jstring js = gp ? (jstring)(*env)->CallObjectMethod(env, f, gp) : NULL;
        if (js) {
            const char *c = (*env)->GetStringUTFChars(env, js, NULL);
            if (c) { snprintf(out, n, "%s", c); found = is_dir(out); (*env)->ReleaseStringUTFChars(env, js, c); }
            (*env)->DeleteLocalRef(env, js);
        }
        (*env)->DeleteLocalRef(env, fc);
        (*env)->DeleteLocalRef(env, f);
    }
    if (arr) (*env)->DeleteLocalRef(env, arr);
    (*env)->DeleteLocalRef(env, cls);
    (*env)->DeleteLocalRef(env, act);
    return found;
}
#endif

#ifdef __ANDROID__
/* W41 Pixel mode import: FfdActivity's folder picker + copy (pixTree*). what: the Java method; a string argument or NULL; returns its int */
static int pix_java(const char *what, const char *sig, const char *a, const char *b, char *out, size_t n) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jobject act = (jobject)SDL_GetAndroidActivity();
    int r = -1;
    if (!env || !act) return -1;
    jclass cls = (*env)->GetObjectClass(env, act);
    jmethodID m = (*env)->GetMethodID(env, cls, what, sig);
    jstring ja = a ? (*env)->NewStringUTF(env, a) : NULL, jb = b ? (*env)->NewStringUTF(env, b) : NULL;
    const char ret = sig[strlen(sig) - 1];
    if (m && ret == 'I') r = (*env)->CallIntMethod(env, act, m);
    else if (m && ret == 'V') { (*env)->CallVoidMethod(env, act, m, ja, jb); r = 0; }
    else if (m) {
        jstring js = (jstring)(*env)->CallObjectMethod(env, act, m);
        const char *c = js && !(*env)->ExceptionCheck(env) ? (*env)->GetStringUTFChars(env, js, NULL) : NULL;
        if (c) { snprintf(out, n, "%s", c); (*env)->ReleaseStringUTFChars(env, js, c); r = 0; }
        if (js) (*env)->DeleteLocalRef(env, js);
    }
    if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); r = -1; }
    if (ja) (*env)->DeleteLocalRef(env, ja);
    if (jb) (*env)->DeleteLocalRef(env, jb);
    (*env)->DeleteLocalRef(env, cls);
    (*env)->DeleteLocalRef(env, act);
    return r;
}
int datadir_tree_start(const char *dir) { return pix_java("pixTreeStart", "(Ljava/lang/String;)V", dir, NULL, NULL, 0); }
int datadir_tree_state(void) { return pix_java("pixTreeState", "()I", NULL, NULL, NULL, 0); }
int datadir_tree_count(void) { return pix_java("pixTreeCount", "()I", NULL, NULL, NULL, 0); }
int datadir_tree_total(void) { return pix_java("pixTreeTotal", "()I", NULL, NULL, NULL, 0); }
void datadir_tree_error(char *out, size_t n) { if (pix_java("pixTreeError", "()Ljava/lang/String;", NULL, NULL, out, n)) snprintf(out, n, "Could not copy the chosen folder"); }
void datadir_tree_clean(const char *dir) { pix_java("pixTreeClean", "(Ljava/lang/String;)V", dir, NULL, NULL, 0); }
void datadir_tree_report(const char *title, const char *text) { pix_java("pixReport", "(Ljava/lang/String;Ljava/lang/String;)V", title, text, NULL, 0); }
int datadir_cu_start(const char *dir) { return pix_java("cuTreeStart", "(Ljava/lang/String;)V", dir, NULL, NULL, 0); }
int datadir_cu_state(void) { return pix_java("cuTreeState", "()I", NULL, NULL, NULL, 0); }
int datadir_cu_count(void) { return pix_java("cuTreeCount", "()I", NULL, NULL, NULL, 0); }
int datadir_cu_total(void) { return pix_java("cuTreeTotal", "()I", NULL, NULL, NULL, 0); }
void datadir_cu_error(char *out, size_t n) { if (pix_java("cuTreeError", "()Ljava/lang/String;", NULL, NULL, out, n)) snprintf(out, n, "Could not copy what you chose"); }
int datadir_cu_path(char *out, size_t n) { return pix_java("cuTreePath", "()Ljava/lang/String;", NULL, NULL, out, n); }
void datadir_cu_clean(const char *dir) { pix_java("cuTreeClean", "(Ljava/lang/String;)V", dir, NULL, NULL, 0); }
#endif

/* Android pick-list (owner 12-11: the app's own folders only, no permission): app-private internal, Android/data/<pkg>/files on the
 * internal shared storage, and the same on an SD card when one is present. Desktop: 0 (free picker instead). */
int datadir_choices(char paths[][1024], const char **labels, int max) {
    int n = 0;
#ifdef __ANDROID__
    const char *p;
    if (n < max && (p = SDL_GetAndroidInternalStoragePath())) { snprintf(paths[n], 1024, "%s", p); labels[n++] = "Internal (app only)"; }
    if (n < max && (p = SDL_GetAndroidExternalStoragePath())) { snprintf(paths[n], 1024, "%s", p); labels[n++] = "Shared (Android/data)"; }
    if (n < max && android_sd_dir(paths[n], 1024)) labels[n++] = "SD card";
    for (int i = 0; i < n; i++) strip_slash(paths[i]);
#else
    (void)paths; (void)labels; (void)max;
#endif
    return n;
}

/* ---- owner 12-12: automatic save backups (docs/FEATURES-0.1-M.md 1). At every start, after the migration and the import: saves/files/save.bin
 * is copied (crash-safe: tmp + rename) to saves/backups/save-YYYYMMDD-HHMMSS.bin, unless it is byte-identical to the newest backup; the
 * newest BACKUP_KEEP are kept. A failure logs one line and the start goes on. Restore (F1 Game tab): the chosen backup is staged as
 * <root>/import/save.bin, which the next start imports (the save in use is kept as save.bin.before-import). The backups live under the data
 * root, so a data-folder move carries them. */
#define BACKUP_KEEP 10
static unsigned char *read_all(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    unsigned char *b = (unsigned char *)malloc(IMPORT_SAVE_SIZE + 1);
    *n = b ? fread(b, 1, IMPORT_SAVE_SIZE + 1, f) : 0;
    fclose(f);
    return b;
}
static int write_crash_safe(const char *dst, const unsigned char *b, size_t n) {
    char tmp[1300];
    snprintf(tmp, sizeof tmp, "%s.tmp", dst);
    FILE *o = fopen(tmp, "wb");
    int ok = o && fwrite(b, 1, n, o) == n && fflush(o) == 0;
#ifdef _WIN32
    if (ok) ok = _commit(_fileno(o)) == 0;
#else
    if (ok) ok = fsync(fileno(o)) == 0;
#endif
    if (o && fclose(o) != 0) ok = 0;
#ifdef _WIN32
    if (ok) ok = win32_replace(tmp, dst) == 0;  /* in one step, as cfg_write: never a moment without the file */
#else
    if (ok) ok = rename(tmp, dst) == 0;
#endif
    if (!ok) remove(tmp);
    return ok;
}
typedef struct { char name[256]; long long mtime; } backup_ent_t;
static int backup_cmp(const void *a, const void *b) {  /* newest first: by modification time, then by name */
    const backup_ent_t *x = a, *y = b;
    if (x->mtime != y->mtime) return x->mtime > y->mtime ? -1 : 1;
    return -strcmp(x->name, y->name);
}
/* the backups' file names, newest first; returns the count. Fable N19: ordered by modification time, not by name (the names are the local
 * time of the copy: a clock once set ahead, or a time zone change, made old copies sort as the newest, and pruning then removed each new
 * copy as soon as it was written) */
static int backup_names(char (*out)[256], int max) {
    static backup_ent_t e[64];
    if (max > 64) max = 64;
    char d[1300];
    snprintf(d, sizeof d, "%s/backups", saves_root());
    names_t l;
    if (list_dir(d, &l) != 0) { free(l.name); return 0; }
    int n = 0;
    for (int i = 0; i < l.n; i++) {
        const char *f = l.name[i];
        size_t L = strlen(f);
        if (strncmp(f, "save-", 5) || L <= 9 || strcmp(f + L - 4, ".bin") || n >= max) continue;
        char p[1500];
        struct stat st;
        snprintf(p, sizeof p, "%s/%s", d, f);
        snprintf(e[n].name, sizeof e[n].name, "%s", f);
        e[n].mtime = stat(p, &st) == 0 ? (long long)st.st_mtime : 0;
        n++;
    }
    free(l.name);
    qsort(e, (size_t)n, sizeof e[0], backup_cmp);
    for (int i = 0; i < n; i++) snprintf(out[i], 256, "%s", e[i].name);
    return n;
}
static void datadir_backup_save(void) {
    char src[1300], dir[1300], dst[1600];
    snprintf(src, sizeof src, "%s/files/save.bin", saves_root());
    if (!is_file(src)) return;  /* no save yet: nothing to keep */
    size_t n = 0;
    unsigned char *b = read_all(src, &n);
    if (!b || n == 0 || n > IMPORT_SAVE_SIZE) { SDL_Log("datadir: backup: cannot read %s (%s); no backup this time", src, b ? "size" : strerror(errno)); free(b); return; }
    snprintf(dir, sizeof dir, "%s/backups", saves_root());
    mkdir(dir, 0755);
    static char names[64][256];
    int k = backup_names(names, 64);
    if (k > 0) {  /* the same as the newest backup: no new copy (starts without play keep older states) */
        snprintf(dst, sizeof dst, "%s/%s", dir, names[0]);
        size_t m = 0;
        unsigned char *c = read_all(dst, &m);
        int same = c && m == n && !memcmp(b, c, n);
        free(c);
        if (same) { free(b); SDL_Log("datadir: backup: the save is unchanged since %s", names[0]); return; }
    }
    time_t t = time(NULL);
    struct tm tmv;
#ifdef _WIN32
    localtime_s(&tmv, &t);
#else
    localtime_r(&t, &tmv);
#endif
    char name[64];
    strftime(name, sizeof name, "save-%Y%m%d-%H%M%S.bin", &tmv);
    snprintf(dst, sizeof dst, "%s/%s", dir, name);
    if (!write_crash_safe(dst, b, n)) { SDL_Log("datadir: backup: cannot write %s (%s); the game starts anyway", dst, strerror(errno)); free(b); return; }
    free(b);
    k = backup_names(names, 64);
    int pruned = 0;
    for (int i = BACKUP_KEEP; i < k; i++) {
        if (!strcmp(names[i], name)) continue;  /* never the copy just written (Fable N19) */
        snprintf(dst, sizeof dst, "%s/%s", dir, names[i]);
        if (remove(dst) == 0) pruned++;
    }
    SDL_Log("datadir: backup: %s/backups/%s (%d kept%s)", datadir_run()[0] ? "the run's saves" : "saves", name, k - pruned, pruned ? ", the oldest removed" : "");
}
static int run_id_ok(const char *id);  /* datadir_runs.inc */
static int save_played(const unsigned char *b) {  /* the play time of the slot loaded last (system byte 0x0d; docs/decomp/SAVES.md), else the longest */
    int last = b[0x0d], best = -1;
    for (int s = 0; s < 16; s++) {
        const unsigned char *sl = b + 0x80 + s * 0x3b5c;
        if (sl[0] != 3) continue;
        int pt = (sl[3] << 24) | (sl[4] << 16) | (sl[5] << 8) | sl[6];
        if (s == last) return pt;
        if (pt > best) best = pt;
    }
    return best;
}
int datadir_run_played(const char *id) {
    saves_idle(0);
    char p[1300];
    size_t m = 0;
    if (!run_id_ok(id)) return -1;
    int t = -1;
    for (int i = 0; i < 2; i++) {  /* place.bin: where the player is, in a run with limited saving */
        snprintf(p, sizeof p, "%s/runs/%s/saves/files/%s.bin", g_root, id, i ? "place" : "save");
        unsigned char *b = is_file(p) ? read_all(p, &m) : NULL;
        const int k = b && m == IMPORT_SAVE_SIZE ? save_played(b) : -1;
        if (k > t) t = k;
        free(b);
    }
    return t;
}
int datadir_backup_list(datadir_backup_t *out, int max) {
    static char names[64][256];
    int k = backup_names(names, 64), n = 0;
    for (int i = 0; i < k && n < max; i++) {
        datadir_backup_t *e = &out[n];
        memset(e, 0, sizeof *e);
        snprintf(e->name, sizeof e->name, "%s", names[i]);
        const char *d = names[i] + 5;  /* YYYYMMDD-HHMMSS */
        if (strlen(d) >= 15) snprintf(e->when, sizeof e->when, "%.4s-%.2s-%.2s, %.2s:%.2s", d, d + 4, d + 6, d + 9, d + 11);
        else snprintf(e->when, sizeof e->when, "%s", d);
        char p[1500];
        snprintf(p, sizeof p, "%s/backups/%s", saves_root(), names[i]);
        size_t m = 0;
        unsigned char *b = read_all(p, &m);
        e->play_s = b && m == IMPORT_SAVE_SIZE ? save_played(b) : -1;
        free(b);
        n++;
    }
    return n;
}
int datadir_save_stage(const unsigned char *b, size_t n, char *msg, size_t mn) {
    if (datadir_run()[0]) { snprintf(msg, mn, "Not during a run of Dimensional Rifts. Leave the rift first."); return -1; }
    if (n != IMPORT_SAVE_SIZE) { snprintf(msg, mn, "Not a Final Fantasy Dimensions save: it has %zu bytes, a save has 260000.", n); return -1; }
    int slots = import_valid_slots(b);
    if (!slots) { snprintf(msg, mn, "This save has no readable slot (every slot is empty or damaged)."); return -1; }
    if (!outside_save_ok(b) || !outside_place_ok(b)) { snprintf(msg, mn, "This file is damaged."); return -1; }
    char dir[1200], dst[1300];
    snprintf(dir, sizeof dir, "%s/import", g_root);
    mkdir(dir, 0755);
    snprintf(dst, sizeof dst, "%s/save.bin", dir);
    if (!write_crash_safe(dst, b, n)) { snprintf(msg, mn, "Could not write %s.", dst); return -1; }
    SDL_Log("datadir: save import: %d valid slot%s, staged as import/save.bin: it becomes the save at the next start", slots, slots == 1 ? "" : "s");
    snprintf(msg, mn, "Imported (%d slot%s): it becomes your save at the next start; the current one is kept as a backup.", slots, slots == 1 ? "" : "s");
    return 0;
}

const char *datadir_save_path(void) {
    static char p[1300];
    snprintf(p, sizeof p, "%s/files/save.bin", saves_root());
    return p;
}

int datadir_backup_restore(const char *name) {
    char src[1500], dir[1200], dst[1300];
    snprintf(src, sizeof src, "%s/backups/%s", saves_root(), name);
    size_t n = 0;
    unsigned char *b = read_all(src, &n);
    if (!b || n != IMPORT_SAVE_SIZE) { SDL_Log("datadir: restore: cannot read %s", src); free(b); return -1; }
    if (datadir_run()[0]) snprintf(dir, sizeof dir, "%s/runs/%s/import", g_root, datadir_run());
    else snprintf(dir, sizeof dir, "%s/import", g_root);
    mkdir(dir, 0755);
    snprintf(dst, sizeof dst, "%s/save.bin", dir);
    int ok = write_crash_safe(dst, b, n);
    free(b);
    SDL_Log("datadir: restore: %s %s", name, ok ? "staged as import/save.bin: it becomes the save at the next start" : "could not be staged");
    return ok ? 0 : -1;
}

#include "datadir_runs.inc"
static const char *saves_root(void) {
    if (!g_saves_root[0]) snprintf(g_saves_root, sizeof g_saves_root, "%s/saves", g_root);  /* (before datadir_open has decided) */
    return g_saves_root;
}

void datadir_env_clean(void) { unsetenv("FFD_DATADIR_ROOT"); unsetenv("FFD_DATADIR_DEFAULT"); unsetenv("FFD_DATADIR_RUN"); unsetenv("FFD_DATADIR_LOCKS"); }  /* (LOCKS: an address in the process that set it) */
void datadir_run_aside(void) {
    if (!g_run.id[0]) return;
    SDL_Log("datadir: the run %s is put aside: the normal game", g_run.id);
    if (datadir_run_set_active(NULL)) SDL_Log("datadir: that could not be written: the normal game this once");
    memset(&g_run, 0, sizeof g_run);
    snprintf(g_saves_root, sizeof g_saves_root, "%s/saves", g_root);
    setenv("FFD_DATADIR_RUN", "", 1);
    datadir_migrate_saves();  /* what datadir_open does for a normal start */
    datadir_import_save();
    datadir_backup_save();
}
static void long_box(int run) {  /* (its own box: this runs before host_errors_init) */
    char text[1500];
    snprintf(text, sizeof text, "The path of the data folder is too long%s:\n%s\n\nMove the folder to a place with a shorter path, or give it a shorter name. Then start the "
             "game again. Your saves are not affected.", run ? " for your run of Dimensional Rifts" : "", g_root);
    fprintf(stderr, "ERROR: %s\n", text);
    if (!rt_no_dialogs()) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "FFDimensions: the data folder's path is too long", text, NULL);
}
static int quit;  /* the player chose Quit in a box here, or another window has the folder: the second caller must not ask again */
int datadir_refused(void) { return quit; }
int datadir_open(void) {
    static int opened;  /* once per process (launcher_app, then import_prepare) */
    if (opened) return 0;
    if (quit) return 1;
    {   /* Fable 1.7: a second module (the 1.1.3 engine: on Windows a DLL with its own copy of this file) takes the folders the first open
         * resolved (published below, before engine_load): no second missing-folder dialog, move finish, migration or save import */
        const char *r = getenv("FFD_DATADIR_ROOT"), *d = getenv("FFD_DATADIR_DEFAULT");
        if (r && *r && d && *d) {
            snprintf(g_root, sizeof g_root, "%s", r);
            snprintf(g_default, sizeof g_default, "%s", d);
            snprintf(g_settings, sizeof g_settings, "%s/settings.ini", g_root);
            g_env_root = env_root() != NULL;
            lock_adopt();  /* the locks are the first module's (datadir_lock.inc) */
            runs_latch(1);
            opened = 1;
            return 0;
        }
    }
#ifdef __ANDROID__
    const char *fd = SDL_GetAndroidInternalStoragePath();
    if (!fd) { fprintf(stderr, "no app files folder: %s\n", SDL_GetError()); return 1; }
    snprintf(g_default, sizeof g_default, "%s", fd);
#else
    const char *env = env_root();
    if (env) {
        g_env_root = 1;
        snprintf(g_default, sizeof g_default, "%s", env);
        char p[1100];  /* mkdir -p */
        snprintf(p, sizeof p, "%s", g_default);
        for (char *c = p + 1; *c; c++)
            if (*c == '/') { *c = 0; mkdir(p, 0755); *c = '/'; }
        mkdir(p, 0755);
        char *r = realpath(g_default, NULL);
        if (r) { snprintf(g_default, sizeof g_default, "%s", r); free(r); }
    } else if (getenv("FFD_DEFAULT_DIR") && *getenv("FFD_DEFAULT_DIR")) {  /* tests: another default root, the pointer logic stays on */
        snprintf(g_default, sizeof g_default, "%s", getenv("FFD_DEFAULT_DIR"));
        mkdir(g_default, 0755);
    } else {
        char *p = SDL_GetPrefPath(NULL, "FFDimensions");
        if (!p) { fprintf(stderr, "no per-user data folder: %s\n", SDL_GetError()); return 1; }
        snprintf(g_default, sizeof g_default, "%s", p);
        SDL_free(p);
    }
#endif
    strip_slash(g_default);
    snprintf(g_root, sizeof g_root, "%s", g_default);
    if (!g_env_root) {  /* 12-11: FFD_DATA_DIR > the pointer (datafolder.txt) > the default */
        if (lock_gate(LK_DEFAULT, g_default, LOCK_DEFAULT)) return quit = 1;  /* (datadir_lock.inc; before a move is finished here) */
        finish_move();
        char ptr[1200], to[1024];
        join(ptr, sizeof ptr, g_default, POINTER_NAME);
        if (read_lines(ptr, to, NULL) && !same_path(to, g_default)) {
            if (usable_dir(to)) snprintf(g_root, sizeof g_root, "%s", to);
            else {
                snprintf(g_missing, sizeof g_missing, "%s", to);
                SDL_Log("datadir: the data folder %s is not available; the pointer is kept", to);
                if (missing_dialog(to)) { SDL_Log("datadir: quit (data folder missing)"); return quit = 1; }
                SDL_Log("datadir: using the default folder %s for this run", g_default);
            }
        }
    }
    if (too_long(g_root, 1)) { long_box(0); return quit = 1; }
    size_t L = strlen(g_root);
    while (L > 1 && g_root[L - 1] == '/') g_root[--L] = 0;
    snprintf(g_settings, sizeof g_settings, "%s/settings.ini", g_root);
    if (lock_gate(LK_ROOT, g_root, LOCK_ROOT)) return quit = 1;  /* one game per data folder (datadir_lock.inc): before anything in it is read or changed */
    const char *m = getenv("FFD_DATADIR_MIGRATE");
    g_migrate = m && *m ? atoi(m) != 0 : DATADIR_MIGRATE_DEFAULT;
    if (g_migrate) datadir_migrate();
    {   /* a run's saves lie deeper: its own, lower limit, only when a run is what this start plays */
        char id[128];
        if (datadir_run_pending(id, sizeof id) && too_long(g_root, 2)) { long_box(1); return quit = 1; }
    }
    if (runs_latch(0)) { SDL_Log("datadir: quit (Dimensional Rifts run)"); return quit = 1; }  /* before anything looks at a save */
    if (!datadir_run()[0]) datadir_migrate_saves();
    datadir_import_save();  /* after the migration: an imported save replaces the shared one */
    datadir_backup_save();  /* owner 12-12: after the import, so the backup is the save this start plays */
    opened = 1;
    setenv("FFD_DATADIR_ROOT", g_root, 1);  /* Fable 1.7: for a second module's datadir_open (see the top) */
    setenv("FFD_DATADIR_DEFAULT", g_default, 1);
    lock_publish();
    winlog_dir(g_root);  /* owner 12-21: Windows: logs\last-run.txt here from now on (winlog.c) */
    const char *tm = getenv("FFD_TEST_MOVE_TO");  /* tests: one move at start, wait for it, log the result, exit (0 done, 2 failed) */
    if (tm && *tm) {
        datadir_move_start(tm);
        while (datadir_move_status(NULL, NULL, 0) == DM_RUNNING) SDL_Delay(20);
        char msg[1400];
        int st = datadir_move_status(NULL, msg, sizeof msg);
        SDL_Log("datadir: test move: %s: %s", st == DM_DONE ? "done" : "failed", msg);
        exit(st == DM_DONE ? 0 : 2);
    }
    return 0;
}
