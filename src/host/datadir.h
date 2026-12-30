/* The per-user data folder of the all-in-one launcher (docs/LAUNCHER.md section 3): one root, one subfolder per game version,
 * shared files at the top.
 *
 *   <root>/config.txt     import=ffd-1.2.0 / import=ffd-1.1.3 (one line per imported version), last_version=1.2.0|1.1.3
 *   <root>/settings.ini   shared by both versions (D6a)
 *   <root>/v120/game/{lib/arm64-v8a/libjniproxy.so, assets/main.obb, raw/}
 *   <root>/v113/game/{lib/armeabi/libjniproxy.so, assets/main.113....obb, raw/}
 *   <root>/saves/files/save.bin (+ backups), shared by both versions (older builds: v120/ffd-data, v113/files, moved in at the first start)
 *
 * Old 1.2.0 installs keep game/ and ffd-data/ at the root; datadir_open() moves them under v120/ (D8a, rename on the same volume).
 * Every path is resolved item by item: the v120/ copy when it exists, else the old root copy (the fallback reader), so an
 * interrupted or failed move still plays. Owner decisions live behind these seams: D6 = datadir_settings_path(), D8 = DATADIR_MIGRATE
 * and datadir_migrate(), D1/D4 = datadir_last() (default version), saves = the one shared folder (12-10). */
#pragma once
#include <stddef.h>
#include "../runtime/fourjob.h"
#include "runcount.h"
#include "../runtime/savelimit.h"  /* sl_state_t */

typedef enum { FFD_V120 = 0, FFD_V113 = 1, FFD_NVER } ffd_ver_t;

typedef struct {
    char dir[1200];    /* <root>/v120 or <root>/v113 */
    char game[1200];   /* the game files folder (a new import writes here): lib/<abi>/libjniproxy.so, assets/, raw/ */
    char lib[1200];    /* the engine library */
    char obb[1200];    /* the data pack */
    char raw[1200];    /* res/raw folder */
    char saves[1200];  /* the shared <root>/saves (game_set_data_dir / FFD113_DATA; save.bin in its files/) */
} ffd_paths_t;

/* Resolve the root (Android: the app files dir; desktop: FFD_DATA_DIR, else SDL_GetPrefPath), create it, and move an old 1.2.0
 * layout into v120/ (when migration is on, see datadir.c). 0 ok, nonzero = no data folder (message on stderr). */
void datadir_env_clean(void);  /* first thing in main: what an outer game told its own 1.1.3 engine (datadir_open) is not for this program */
int datadir_open(void);
long long datadir_free_bytes(const char *path);  /* free space on its drive; -1 = unknown */
const char *datadir_root(void);
/* One game per data folder (0.9.2, datadir_lock.inc): datadir_open holds a system lock on a file in the folder; a second start says
 * "already open" and ends. unlock: this process lets go now (Windows: before its next game starts). in_use: 1 = that is why datadir_open failed. */
void datadir_unlock(void);
int datadir_in_use(void);
int datadir_refused(void);  /* 1 = datadir_open ended this start: another window has the folder, or the player chose Quit in its box. Nothing is wrong with the program */

/* Paths for a version, with the fallback reader for 1.2.0's old root layout. */
void datadir_paths(ffd_ver_t v, ffd_paths_t *p);
const char *datadir_settings_path(void);       /* D6a: <root>/settings.ini for both versions */
const char *datadir_version_name(ffd_ver_t v); /* "1.2.0" / "1.1.3" */
const char *datadir_app_version(void);         /* this app's own number, as the release has it ("dev" without one) */

/* config.txt. imported = an import= line for v; ready = imported (Android 1.2.0: or adb-pushed files without one) and lib + obb present. */
int datadir_imported(ffd_ver_t v);
int datadir_ready(ffd_ver_t v);
/* the content check behind "ready" (import.c import_check_files; not in the 1.1.3 library, which gets checked files): 0 = damaged */
extern int (*datadir_check)(ffd_ver_t v, const char *lib, const char *obb);
int datadir_is_link(const char *p);  /* a symlink / junction: removers delete the link, not its target */
int datadir_set_imported(ffd_ver_t v, int on);  /* rewrites config.txt atomically; 0 ok */
int datadir_import_gen(ffd_ver_t v);            /* import_gen= line: the importer generation of v's import (1 = none, an older build) */
int datadir_set_import_gen(ffd_ver_t v, int gen); /* 0 ok */
ffd_ver_t datadir_last(void);                   /* last_version=, else the default (D4a: 1.2.0) */
int datadir_set_last(ffd_ver_t v);
int datadir_count_ready(void);

/* Owner decision 12-10: ONE save folder for both engines, <root>/saves (files/save.bin inside, as both engines expect). datadir_open()
 * moves the old per-version saves in once (datadir_migrate_saves, logs one line). Old copy_saves= lines in config.txt are ignored. */

/* F1 "Remove <v> game files" (never the playing version: the caller's rule): drops v's import= line first (so a half-done removal never
 * counts as imported), then deletes its game folder (<root>/v1xx/game, or 1.2.0's old <root>/game). Saves are never touched. 0 ok. */
/* User-chosen data folder (owner 12-11, docs/DATA-FOLDER-PLAN.md). datadir_open() resolves FFD_DATA_DIR > <default>/datafolder.txt > the
 * default, finishes an interrupted move, and asks (Quit / Use the default for this run) when the pointer's folder is missing (the pointer is kept).
 * A move runs on a worker thread: copy into <new>/.ffd-moving with a SHA-256 check of every file, rename into place, write the pointer, delete
 * the old copy. A folder that already holds a data folder (config.txt) is switched to as it is (nothing copied, nothing deleted). The game must
 * restart after DM_DONE (the engines keep files of the old root open). */
enum { DM_IDLE, DM_RUNNING, DM_DONE, DM_FAILED };
const char *datadir_default_root(void);
const char *datadir_missing(void);          /* "" or the pointer's folder that was not available at this start */
int datadir_env_override(void);             /* FFD_DATA_DIR decides the folder: no move */
int datadir_move_start(const char *new_root);       /* 0 = started (or switched at once), -1 = refused: reason from datadir_move_status */
int datadir_move_status(int *pct, char *msg, size_t n);
int datadir_moving(void);  /* Fable 1.2: a move is copying / renaming: Quit and the window close wait until it is done */  /* DM_*; msg = the new root (DM_DONE) or the reason (DM_FAILED) */
int datadir_pick_folder(char *out, size_t n);       /* desktop: SDL_ShowOpenFolderDialog (W: Windows / Linux checks); Android: 0 */
int datadir_pick_file(char *out, size_t n);  /* desktop: a .zip or a file in the folder (custom asset import); 1 = picked */
#ifdef __ANDROID__
/* W41 Pixel mode import: the system folder picker; the needed files of the chosen folder are copied into dir, a
 * folder called pix-src (FfdActivity.pixTree*). Any thread. state: 1 busy, 2 ready, 3 cancelled, 4 failed, -1 no Java side */
int datadir_tree_start(const char *dir);
int datadir_tree_state(void);
int datadir_tree_count(void);                       /* files copied so far */
int datadir_tree_total(void);                       /* files to copy, 0 = not known yet */
void datadir_tree_error(char *out, size_t n);
void datadir_tree_clean(const char *dir);           /* delete the copy */
void datadir_tree_report(const char *title, const char *text);  /* a system dialog, returns at once */
/* M 12-18, custom asset import (custom_android.c): FfdActivity's Folder / Zip choice, picker and copy into dir (<data>/cu-src) */
int datadir_cu_start(const char *dir);
int datadir_cu_state(void);                         /* 1 choosing or copying, 2 ready, 3 cancelled, 4 failed */
int datadir_cu_count(void);
int datadir_cu_total(void);
void datadir_cu_error(char *out, size_t n);
int datadir_cu_path(char *out, size_t n);           /* the copied folder or zip; 0 = ok */
void datadir_cu_clean(const char *dir);
#endif
int datadir_choices(char paths[][1024], const char **labels, int max);  /* Android pick-list (app folders, SD card if present); desktop: 0 */
int datadir_remove_game(ffd_ver_t v);
void datadir_drop_jit_list(void);  /* delete v113/jit-warm.blocks (D5b): on 1.1.3 remove and re-import */
/* owner 12-12: automatic save backups (saves/backups/, the last 10, made at each start). list: newest first; restore: stages the
 * backup as <root>/import/save.bin (the next start imports it; 0 = staged) */
typedef struct { char name[64], when[32]; int play_s; } datadir_backup_t;  /* play_s: the play time in seconds, -1 unknown */
int datadir_backup_list(datadir_backup_t *out, int max);
int datadir_backup_restore(const char *name);
/* v0.1.2 (#4) Import save: check a save (260000 bytes, at least one slot with a good checksum, the start-up import's rules) and stage it as
 * <root>/import/save.bin; the next start makes it the save and keeps the current one as save.bin.before-import. 0 ok, -1 (msg = why). */
int datadir_save_stage(const unsigned char *b, size_t n, char *msg, size_t mn);
const char *datadir_save_path(void);  /* <root>/saves/files/save.bin (Export save) */

/* Dimensional Job Fiesta (docs/decomp/FIESTA-SPEC-B151.md): a run has its own saves in <root>/runs/<id>, never the normal ones. The run a process plays
 * is fixed in datadir_open; start, continue and leave change only what the next start plays. Backups, Restore and Export act on the folder being
 * played; Import save refuses in a run. */
enum { DATADIR_RUN_OK, DATADIR_RUN_UNREADABLE, DATADIR_RUN_DAMAGED, DATADIR_RUN_NEWER };
typedef struct { char id[24], code[FJ_CODE_SIZE], created[32], imported[32]; fj_settings_t set; int state, final; uint32_t five; uint64_t shuffle; run_count_t count; sl_state_t used; } datadir_run_t;  /* final: the final part was reached; five: the jobs chosen for it (bit = id);
                                                                       * shuffle: ov_digest of its first start, 0 = none yet; used: limited saving, what is used up */
const char *datadir_run(void);                 /* the run being played; "" = the normal game */
const datadir_run_t *datadir_run_info(void);   /* NULL = the normal game */
int datadir_run_choose_five(uint32_t jobs);   /* the run being played, once: 0 ok, -1 = refused or not written */
const char *datadir_run_trouble(const fj_settings_t *s, uint64_t shuffle);  /* NULL = this run can be played with the game files that play next, else why not.
                                                                                * shuffle: the run's (datadir_run_t), 0 = a new one */
void datadir_run_starting(void);                /* the run being played, just before the engine starts: noted in its folder until datadir_run_started */
void datadir_run_started(void);                 /* the title is there, or the program ends in order: the note goes (any time, any number of times) */
void datadir_run_shuffled(uint64_t digest);    /* the run being played, once the engine has started: ov_digest(), kept in its run.txt */
int datadir_run_used(sl_state_t *st);     /* the run being played: the saves and loads used, kept in its run.txt; 0 ok */
void datadir_run_reached_final(void);          /* the run being played: kept in its run.txt for good */
/* the run being played, for its picture (runcount.h). ended: the end of a battle; finished: the end of the story (the heroes by number, job 0 = not there) */
void datadir_run_battle(unsigned result, unsigned flags, int next);
void datadir_run_finished(int play, const uint8_t job[8], const uint8_t level[8]);
void datadir_run_wait(void);                    /* the counts of the last battle are on the disk (they are written beside the game); before the process ends */
void datadir_run_aside(void);                   /* before a host starts: the run this process opened is not played after all; the normal game, from now on */
int datadir_run_pending(char *id, size_t n);   /* what the next start plays; 1 = a run */
int datadir_run_set_active(const char *id);    /* NULL = the normal game; 0 ok */
int datadir_run_create(const char *code, char *id, size_t idn);  /* 0 ok, -1 = not written, -2 = not a code this version plays, -3 = datadir_run_trouble */
int datadir_run_list(datadir_run_t *out, int max);  /* newest first */
int datadir_run_plays(const fj_settings_t *s);  /* 1 = this version can play these settings */
int datadir_run_played(const char *id);        /* the play time in its save, seconds; -1 = no save */
int datadir_run_delete(const char *id);        /* 0 ok, -1 = refused or failed */
/* one run as a file (runfile.h). pack: out has RUNFILE_MAX bytes, *saved = 0: the run has no save yet; 0 ok. unpack: 0 ok, a new run beside the others;
 * 1 = twice was 0 and a run with this code is there (nothing done); -1. msg = what to tell the player */
int datadir_run_pack(const char *id, unsigned char *out, size_t *n, int *saved, char *msg, size_t mn);
int datadir_run_unpack(const unsigned char *b, size_t n, int twice, char *msg, size_t mn);
