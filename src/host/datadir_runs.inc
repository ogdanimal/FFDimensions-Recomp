/* Dimensional Job Fiesta runs (docs/decomp/FIESTA-SPEC-B151.md 1.1 on the decomp branch), included by datadir.c.
 *   <root>/runs/<id>/run.txt              key=value: code, created, final=1 (the final part was reached: the forbidden job stays out),
 *                                        five=<5 job ids> (the player's choice once the sides have joined),
 *                                        saves_used=<chapter:number,..>, quick_used=<number> (limited saving, savelimit.h),
 *                                        shuffle=<16 hex digits> (Dimensional Shuffle: what its first start changed, overlay.h ov_digest),
 *                                        won=, over=, .. (what the run's picture tells: runcount.h)
 *   <root>/runs/<id>/starting             there while the run is starting: still there at the next start = that start died, the player is asked
 *   <root>/runs/<id>/saves/files/save.bin (+ saves/backups), import/save.bin (a restored backup until the next start)
 *   config.txt: active_run=<id>           what the NEXT start plays; none = the normal game
 * The run this process plays is decided once, in datadir_open before any save is moved, imported or backed up (runs_latch), and every save path
 * follows it until the end of the process. A run never reads or writes <root>/saves or <root>/import. */
static void run_stamp(datadir_run_t *r, char *when, size_t n);
static datadir_run_t g_run;  /* the latched run; id "" = the normal game */
static char g_saves_root[1200];  /* <root>/saves, or <run>/saves */

const char *datadir_run(void) { return g_run.id; }
const datadir_run_t *datadir_run_info(void) { return g_run.id[0] ? &g_run : NULL; }

static int run_id_ok(const char *id) {  /* our own names only (YYYYMMDD-HHMMSS, or with -2, -3 ...): never a path */
    size_t L = strlen(id);
    if (L < 15 || L > 20) return 0;
    for (size_t i = 0; i < L; i++) if (!(id[i] >= '0' && id[i] <= '9') && id[i] != '-') return 0;
    return id[8] == '-';
}
static void run_dir(char *out, size_t n, const char *id) { snprintf(out, n, "%s/runs/%s", g_root, id); }
static int run_dir_ok(const char *id) {  /* a real folder below a real <root>/runs */
    char d[1200];
    snprintf(d, sizeof d, "%s/runs", g_root);
    if (!run_id_ok(id) || is_link(d, NULL)) return 0;
    run_dir(d, sizeof d, id);
    return is_dir(d) && !is_link(d, NULL);
}
/* what this version plays. TEST FFD_FJ_ALL=1: every setup a code can hold, also what is not finished yet */
int datadir_run_plays(const fj_settings_t *s) { return fj_ready(s) || test_getenv("FFD_FJ_ALL") != NULL; }
/* 0 = playable, else DATADIR_RUN_* : r filled as far as it could be read */
static int run_read(const char *id, datadir_run_t *r) {
    datadir_run_wait();
    memset(r, 0, sizeof *r);
    snprintf(r->id, sizeof r->id, "%s", id);
    char p[1300], line[256];
    if (!run_dir_ok(id)) return r->state = DATADIR_RUN_UNREADABLE;
    snprintf(p, sizeof p, "%s/runs/%s/run.txt", g_root, id);
    FILE *f = fopen(p, "r");
    if (!f) return r->state = DATADIR_RUN_UNREADABLE;
    while (fgets(line, sizeof line, f)) run_text_line(line, r);
    int bad = ferror(f);
    fclose(f);
    if (bad || !r->code[0]) return r->state = DATADIR_RUN_UNREADABLE;
    if (fj_jobs_count(r->five) != 5) r->five = 0;
    int d = fj_decode(r->code, &r->set);
    if (d == -1) return r->state = DATADIR_RUN_DAMAGED;
    if (d != 0 || !datadir_run_plays(&r->set)) return r->state = DATADIR_RUN_NEWER;
    return r->state = DATADIR_RUN_OK;
}
/* run.txt is written at the end of every battle. On a handheld that takes up to 9 ms (fsync; RP5 12-24), more than half a frame: a thread of its own
 * does it. Only one at a time, and whatever writes, reads or copies run.txt waits for it first, so an older text never replaces a newer one. */
typedef struct { char p[1300], t[RUN_TEXT]; int n; } run_job_t;
static SDL_Thread *g_run_th;
/* Another window on the same run may have written since this one read run.txt (no lock in 0.9.1): right before each write the file is read again, and r takes
 * what it has more (sl_merge, rc_merge); final=, five= and shuffle=, once in the file, stay as they are there */
static void run_merge(datadir_run_t *r) {
    datadir_run_t f;
    if (run_read(r->id, &f) != DATADIR_RUN_OK || strcmp(f.code, r->code)) return;
    sl_merge(&r->used, &f.used);
    rc_merge(&r->count, &f.count);
    r->final |= f.final;
    if (f.five) r->five = f.five;
    if (f.shuffle) r->shuffle = f.shuffle;
}
static void run_job(datadir_run_t *r, run_job_t *j) {
    run_merge(r);
    snprintf(j->p, sizeof j->p, "%s/runs/%s/run.txt", g_root, r->id);
    j->n = run_text(r, j->t, sizeof j->t);
}
static int SDLCALL run_writer(void *u) {
    run_job_t *j = u;
    if (!write_crash_safe(j->p, (const unsigned char *)j->t, (size_t)j->n)) SDL_Log("datadir: the run's counts could not be written");  /* (the next battle writes both) */
    free(j);
    return 0;
}
void datadir_run_wait(void) {
    if (g_run_th) SDL_WaitThread(g_run_th, NULL);
    g_run_th = NULL;
}
static int run_write(datadir_run_t *r) {
    run_job_t j;
    datadir_run_wait();
    run_job(r, &j);
    return write_crash_safe(j.p, (const unsigned char *)j.t, (size_t)j.n) ? 0 : -1;
}
static void run_write_soon(datadir_run_t *r) {
    run_job_t *j = malloc(sizeof *j);
    datadir_run_wait();
    if (!j) { run_write(r); return; }
    run_job(r, j);
    if (!(g_run_th = SDL_CreateThread(run_writer, "run.txt", j))) run_writer(j);
}
int datadir_run_choose_five(uint32_t jobs) {
    if (!g_run.id[0] || g_run.five || fj_jobs_count(jobs) != 5) return -1;
    g_run.five = jobs;
    if (run_write(&g_run)) { g_run.five = 0; return -1; }
    SDL_Log("datadir: the run's five jobs for the final part: %05x", jobs);
    return 0;
}
int datadir_run_used(sl_state_t *st) {
    if (!g_run.id[0]) return -1;
    g_run.used = *st;
    const int bad = run_write(&g_run);
    *st = g_run.used;  /* (with what another window counted) */
    if (bad) SDL_Log("datadir: the run's count of saves could not be written");
    return bad;
}
void datadir_run_reached_final(void) {
    if (!g_run.id[0] || g_run.final) return;
    g_run.final = 1;
    SDL_Log("datadir: the run has reached the final part%s", run_write(&g_run) ? ": could not be written" : "");
}
static int g_starting;
static void run_note(char *p, size_t n, const char *id) { snprintf(p, n, "%s/runs/%s/starting", g_root, id); }
void datadir_run_starting(void) {
    char p[1300];
    if (!g_run.id[0]) return;
    run_note(p, sizeof p, g_run.id);
    g_starting = write_crash_safe(p, (const unsigned char *)"1\n", 2);  /* (when it cannot be written the run plays all the same) */
}
void datadir_run_started(void) {
    char p[1300];
    if (!g_starting) return;
    g_starting = 0;
    run_note(p, sizeof p, g_run.id);
    remove(p);
}
void datadir_run_shuffled(uint64_t digest) {
    if (!g_run.id[0] || g_run.shuffle || !digest) return;
    g_run.shuffle = digest;
    SDL_Log("datadir: the run's shuffle is %016llx%s", (unsigned long long)digest, run_write(&g_run) ? ": could not be written" : "");
}
void datadir_run_battle(unsigned result, unsigned flags, int next) {
    (void)flags;
    if (!g_run.id[0] || !rc_battle(&g_run.count, result, next)) return;
    run_write_soon(&g_run);
}
void datadir_run_finished(int play, const uint8_t job[8], const uint8_t level[8]) {
    char when[32];
    datadir_run_t now;
    if (!g_run.id[0]) return;
    run_stamp(&now, when, sizeof when);
    if (!rc_finish(&g_run.count, when, play, job, level)) return;
    SDL_Log("datadir: the run is finished: %d battles won, %d Game Overs, %d s%s", g_run.count.won, g_run.count.over, play, run_write(&g_run) ? ": could not be written" : "");
}
/* the archive the next start plays from (import.c, launcher.c: last_version if both are there); 0 = no game imported yet */
static int run_obb(char *out, size_t n) {
    const char *f = getenv("FFD_GAME_VERSION");
    ffd_ver_t v = f && !strcmp(f, "1.1.3") ? FFD_V113 : f && !strcmp(f, "1.2.0") ? FFD_V120 : datadir_last();
    if (!datadir_ready(v)) v = v == FFD_V120 ? FFD_V113 : FFD_V120;
    if (!datadir_ready(v)) return 0;
    ffd_paths_t p;
    datadir_paths(v, &p);
    snprintf(out, n, "%s", p.obb);
    return 1;
}
const char *datadir_run_trouble(const fj_settings_t *s, uint64_t shuffle) {
    char obb[1200];
    const char *why = NULL;
    if (too_long(g_root, 2)) return "The data folder's path is too long for a run. Move the data folder to a shorter path first.";  /* (the next start would stop with a box) */
    return run_obb(obb, sizeof obb) && ov_check(obb, s, shuffle, &why) ? why : NULL;
}
int datadir_run_pending(char *id, size_t n) {  /* what the next start plays; 1 = a run */
    cfg_read();
    int i = cfg_find_key("active_run=");
    snprintf(id, n, "%s", i >= 0 ? g_cfg[i] + strlen("active_run=") : "");
    return id[0] != 0;
}
int datadir_run_set_active(const char *id) {  /* NULL / "" = the normal game; from the next start. 0 ok */
    if (id && *id && !run_dir_ok(id)) return -1;
    cfg_read();
    int i = cfg_find_key("active_run=");
    if (i >= 0) cfg_del(i);
    else if (!id || !*id) return 0;
    if (id && *id) {
        if (g_ncfg >= CFG_MAX) return -1;
        snprintf(g_cfg[g_ncfg++], sizeof g_cfg[0], "active_run=%s", id);
    }
    return cfg_write();
}
/* the question before a start that cannot play its run (built as missing_dialog). Nothing is deleted. 0 = the normal game from now on, as "Leave the rift";
 * 1 = quit; 2 = nobody was asked: the normal game this once. kept = its folder is there, so "Continue a run" lists it */
static int run_dialog(const char *why, int kept) {
    char text[400];
    snprintf(text, sizeof text, "%s\n\n%sYour normal game is not touched. Play it now, or quit?", why, kept ? "Your run is kept. You find it under Continue a run.\n\n" : "");
    SDL_Log("datadir: the run cannot start: %s", why);
    const char *t = test_getenv("FFD_TEST_RUN_DIALOG");  /* TEST: the button, 0 or 1 */
    if (t) { fprintf(stderr, "dialog (test, button %s): %s\n", t, text); return atoi(t) == 1; }
    if (rt_no_dialogs()) { fprintf(stderr, "dialog (FFD_NO_DIALOGS): Dimensional Rifts: %s -> the normal game\n", why); return 2; }
    const SDL_MessageBoxButtonData bt[2] = {{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 1, "Quit"}, {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 0, "Play the normal game"}};
    SDL_MessageBoxData d = {SDL_MESSAGEBOX_WARNING, NULL, "FFDimensions: Dimensional Rifts", text, 2, bt, NULL};
    int id = 1;
    SDL_ShowCursor();  /* (the pointer may be hidden over the game: mouseidle.h) */
    if (!SDL_ShowMessageBox(&d, &id)) return 2;
    return id == 1;
}
/* once, before anything looks at a save. second = the other engine's copy of this file: the first one's decision (FFD_DATADIR_RUN). 0 ok, 1 = quit */
static int runs_latch(int second) {
    char id[128];
    snprintf(g_saves_root, sizeof g_saves_root, "%s/saves", g_root);
    memset(&g_run, 0, sizeof g_run);
    if (second) { const char *e = getenv("FFD_DATADIR_RUN"); snprintf(id, sizeof id, "%s", e ? e : ""); }
    else datadir_run_pending(id, sizeof id);
    if (id[0]) {
        datadir_run_t r;
        int st = run_read(id, &r);
        for (int k = 0; k < 3 && st == DATADIR_RUN_UNREADABLE && run_dir_ok(id); k++) { SDL_Delay(100); st = run_read(id, &r); }  /* (another program may hold the file for a moment) */
        if (second && test_getenv("FFD_TEST_RUN_UNREAD")) st = DATADIR_RUN_UNREADABLE;  /* TEST: as if only the exe could read it */
        /* also a shuffled run that these files cannot play, before any save folder is chosen: the engine's own check (ov_boot) can only end the program, and
         * would do so at every start */
        char obb[1200];
        const char *why = st == DATADIR_RUN_DAMAGED ? "The code of your run is damaged." : st == DATADIR_RUN_NEWER ? "Your run needs a newer version of FFDimensions." :
                          st != DATADIR_RUN_OK ? "Your run cannot be read." : NULL;
        if (!why && !second && run_obb(obb, sizeof obb) && ov_check(obb, &r.set, r.shuffle, &why) && !why) why = "Your run cannot be read.";
        char note[1300];
        run_note(note, sizeof note, id);
        if (!why && !second && remove(note) == 0) why = "The last start of your run did not get to the title screen.";  /* (gone now: after "Quit" the next start tries again) */
        if (second && why) rt_error_exit("Dimensional Rifts", "%s Please open the game again.\n\nYour saves are not affected.", why);  /* never the normal rules on the run's save */
        if (!why) {
            g_run = r;
            snprintf(g_saves_root, sizeof g_saves_root, "%s/runs/%s/saves", g_root, r.id);
            mkdir(g_saves_root, 0755);
            if (!second) SDL_Log("datadir: Dimensional Rifts run %s (%s)", r.id, r.code);
            if (!second && rc_open(&g_run.count, FFD_APP_VERSION, datadir_run_played(r.id) >= 0)) run_write(&g_run);
        } else if (!second) {
            const int a = run_dialog(why, run_dir_ok(id));
            if (a == 1) return 1;
            if (a == 0 && datadir_run_set_active(NULL)) SDL_Log("datadir: that could not be written: the normal game this once");  /* asked again next time */
        }
    }
    if (!second) setenv("FFD_DATADIR_RUN", g_run.id, 1);
    return 0;
}
static void run_stamp(datadir_run_t *r, char *when, size_t n) {  /* now: the folder's name in r->id, and as text */
    time_t t = time(NULL);
    struct tm tmv;
#ifdef _WIN32
    localtime_s(&tmv, &t);
#else
    localtime_r(&t, &tmv);
#endif
    strftime(r->id, sizeof r->id, "%Y%m%d-%H%M%S", &tmv);
    strftime(when, n, "%Y-%m-%d %H:%M", &tmv);
}
/* a new run with this code, active from the next start. id: 24 bytes. 0 ok, -1 = could not be written, -2 = not a code this version plays,
 * -3 = not with these game files (datadir_run_trouble) */
int datadir_run_create(const char *code, char *id, size_t idn) {
    datadir_run_t r;
    memset(&r, 0, sizeof r);
    r.count.counted = 1;
    if (datadir_moving()) return -1;
    if (fj_decode(code, &r.set) != 0 || !datadir_run_plays(&r.set) || fj_encode(&r.set, r.code) != 0) return -2;
    if (datadir_run_trouble(&r.set, 0)) return -3;
    char base[24], d[1200], s[1300];
    run_stamp(&r, r.created, sizeof r.created);
    snprintf(base, sizeof base, "%s", r.id);
    snprintf(d, sizeof d, "%s/runs", g_root);
    if (is_link(d, NULL)) return -1;
    mkdir(d, 0755);
    int made = 0;
    for (int k = 1; k < 1000 && !made; k++) {
        if (k == 1) snprintf(r.id, sizeof r.id, "%s", base); else snprintf(r.id, sizeof r.id, "%s-%d", base, k);
        run_dir(d, sizeof d, r.id);
        made = mkdir(d, 0755) == 0;
        if (!made && errno != EEXIST) return -1;
    }
    if (!made) return -1;
    snprintf(s, sizeof s, "%s/saves", d);
    if (mkdir(s, 0755) != 0 || run_write(&r) != 0 || datadir_run_set_active(r.id) != 0) { remove_tree(d); return -1; }
    SDL_Log("datadir: new Dimensional Rifts run %s (%s): it starts at the next start", r.id, r.code);
    snprintf(id, idn, "%s", r.id);
    return 0;
}
static int run_newest(const void *a, const void *b) { return -strcmp(((const datadir_run_t *)a)->id, ((const datadir_run_t *)b)->id); }
static int name_newest(const void *a, const void *b) { return -strcmp(a, b); }
int datadir_run_list(datadir_run_t *out, int max) {  /* newest first, also those this version cannot play (state) */
    char d[1200];
    names_t l;
    snprintf(d, sizeof d, "%s/runs", g_root);
    if (!is_dir(d) || is_link(d, NULL) || list_dir(d, &l) != 0) return 0;
    int n = 0;
    if (l.n > 1) qsort(l.name, (size_t)l.n, sizeof *l.name, name_newest);  /* the newest ones when there are more than fit */
    for (int i = 0; i < l.n && n < max; i++) if (run_dir_ok(l.name[i])) run_read(l.name[i], &out[n++]);
    free(l.name);
    qsort(out, (size_t)n, sizeof *out, run_newest);
    return n;
}
int datadir_run_delete(const char *id) {  /* its folder and saves. Never the run being played or the one the next start plays. 0 ok */
    char p[128], d[1200];
    datadir_run_pending(p, sizeof p);
    if (!run_id_ok(id) || !strcmp(id, g_run.id) || !strcmp(id, p) || datadir_moving()) return -1;
    snprintf(d, sizeof d, "%s/runs", g_root);
    if (is_link(d, NULL)) return -1;
    run_dir(d, sizeof d, id);
    int r = remove_tree(d);
    SDL_Log("datadir: Dimensional Rifts run %s %s", id, r ? "could not be deleted" : "deleted");
    return r;
}
enum { RUN_PLACE_AT = 0x80 + 15 * 0x3b5c };  /* slot 16 (saves.c SLOT0, SLOT_SIZE) */
static int run_save_ok(const unsigned char *b, int limited) {  /* limited: the player may have no save at all yet, only the place */
    int used = 0;
    for (int n = 0; n < 16; n++) used |= b[0x80 + n * 0x3b5c];
    return (limited && !used) || (import_valid_slots(b) && outside_save_ok(b));
}
static int run_place_ok(const unsigned char *b) {  /* its slot is there and whole: the save and, behind it, where the player stood (a sum of its own) */
    const unsigned char *s = b + RUN_PLACE_AT;
    unsigned sum = 0;
    for (int i = 1; i < RUNFILE_PLACE - 1; i++) sum += s[i];
    return s[0] == 3 && (sum & 0xff) == s[RUNFILE_PLACE - 1] && import_valid_slots(b) && outside_save_ok(b);
}
/* ---- one run as a file (runfile.h). The bytes only: import.c asks for the place and reads or writes there */
int datadir_run_pack(const char *id, unsigned char *out, size_t *n, int *saved, char *msg, size_t mn) {
    datadir_run_t r;
    saves_idle(0);
    *n = 0;
    if (run_read(id, &r) != DATADIR_RUN_OK) { snprintf(msg, mn, "Only a run that this version can play can be exported."); return -1; }  /* (a newer one may hold more than we know of) */
    char p[1300];
    snprintf(p, sizeof p, "%s/runs/%s/saves/files/save.bin", g_root, r.id);
    size_t k = 0;
    const int limited = r.set.saves || r.set.quicksave;  /* sl_on */
    unsigned char *b = is_file(p) ? read_all(p, &k) : NULL;
    if (is_file(p) && (!b || k != RUNFILE_SAVE || !run_save_ok(b, limited))) { free(b); snprintf(msg, mn, "The save of this run could not be read."); return -1; }
    size_t pk = 0;
    snprintf(p, sizeof p, "%s/runs/%s/saves/files/place.bin", g_root, r.id);
    unsigned char *pl = limited && is_file(p) ? read_all(p, &pk) : NULL;  /* where the player was: only its slot goes along */
    if (limited && is_file(p) && (!pl || pk != RUNFILE_SAVE || !run_place_ok(pl))) { free(b); free(pl); snprintf(msg, mn, "The save of this run could not be read."); return -1; }
    *saved = b || pl;
    *n = runfile_pack(&r, datadir_version_name(datadir_last()), b, limited, pl ? pl + RUN_PLACE_AT : NULL, out);
    free(b);
    free(pl);
    if (!*n) snprintf(msg, mn, "This run could not be exported.");
    return *n ? 0 : -1;
}
/* a run from such a file, beside the others: never chosen, never over one that is there. twice = 0: 1 = there is one with this code already (nothing done).
 * All of it goes into runs/<id>.part first, which nothing here takes for a run; its new name is the last step. 0 ok, -1 (msg = why) */
int datadir_run_unpack(const unsigned char *b, size_t n, int twice, char *msg, size_t mn) {
    static datadir_run_t there[64];
    datadir_run_t r;
    const unsigned char *save, *place;
    const char *why = NULL;
    int limited;
    const int f = runfile_parse(b, n, &r, &save, &limited, &place);
    const int d = f == RUNFILE_OK ? fj_decode(r.code, &r.set) : 0;
    if (f == RUNFILE_NO_RUN) why = "This file is not a run of Dimensional Rifts.";
    else if (f == RUNFILE_DAMAGED || d == -1 || (save && (!run_save_ok(save, limited) || !outside_place_ok(save))) || (f == RUNFILE_OK && !d && limited != (r.set.saves || r.set.quicksave))) why = "This file is damaged.";
    else if (f == RUNFILE_NEWER || d || !datadir_run_plays(&r.set)) why = "This run needs a newer version of FFDimensions.";
    else if (fj_encode(&r.set, r.code)) why = "This file is damaged.";
    else if (datadir_moving()) why = "The data folder is being moved. Please wait until it is done.";
    else why = datadir_run_trouble(&r.set, r.shuffle);
    unsigned char *spot = NULL;  /* place.bin: the save with that one slot */
    if (!why && place) {
        if (!(spot = calloc(1, RUNFILE_SAVE))) why = "Not enough memory.";
        else {
            if (save) memcpy(spot, save, RUNFILE_SAVE);  /* (without: a run that never had a save.bin) */
            memcpy(spot + RUN_PLACE_AT, place, RUNFILE_PLACE);
            if (!run_place_ok(spot) || !outside_place_ok(spot)) why = "This file is damaged.";
        }
    }
    if (why) { free(spot); snprintf(msg, mn, "%s", why); return -1; }
    if (fj_jobs_count(r.five) != 5) r.five = 0;
    const int have = twice ? 0 : datadir_run_list(there, 64);
    for (int i = 0; i < have; i++) if (there[i].state == DATADIR_RUN_OK && !strcmp(there[i].code, r.code)) { free(spot); return 1; }
    char part[1300], dir[1200], p[1400];
    run_stamp(&r, r.imported, sizeof r.imported);
    if (!r.created[0]) snprintf(r.created, sizeof r.created, "%s", r.imported);
    snprintf(msg, mn, "The run could not be written to the data folder.");
    snprintf(dir, sizeof dir, "%s/runs", g_root);
    if (is_link(dir, NULL)) { free(spot); return -1; }
    mkdir(dir, 0755);
    snprintf(part, sizeof part, "%s/runs/import.part", g_root);  /* (one that was cut off goes first) */
    if (is_dir(part) || is_link(part, NULL)) remove_tree(part);
    int ok = mkdir(part, 0755) == 0;
    snprintf(p, sizeof p, "%s/saves", part);
    ok = ok && mkdir(p, 0755) == 0;
    if (ok && (save || spot)) {
        snprintf(p, sizeof p, "%s/saves/files", part);
        ok = mkdir(p, 0755) == 0;
        snprintf(p, sizeof p, "%s/saves/files/save.bin", part);
        if (save) ok = ok && write_crash_safe(p, save, RUNFILE_SAVE);
        snprintf(p, sizeof p, "%s/saves/files/place.bin", part);
        if (spot) ok = ok && write_crash_safe(p, spot, RUNFILE_SAVE);
    }
    free(spot);
    char t[RUN_TEXT];
    const int k = run_text(&r, t, sizeof t);
    snprintf(p, sizeof p, "%s/run.txt", part);
    ok = ok && write_crash_safe(p, (const unsigned char *)t, (size_t)k);
    char base[24];
    snprintf(base, sizeof base, "%s", r.id);
    for (int i = 1; ok && i < 1000; i++) {
        if (i > 1) snprintf(r.id, sizeof r.id, "%.16s-%d", base, i);
        run_dir(dir, sizeof dir, r.id);
        if (is_dir(dir) || is_link(dir, NULL)) continue;
        if (rename(part, dir) == 0) { SDL_Log("datadir: Dimensional Rifts run imported as %s (%s)", r.id, r.code); snprintf(msg, mn, "The run is imported. Choose it to continue."); return 0; }
        break;
    }
    remove_tree(part);
    return -1;
}
