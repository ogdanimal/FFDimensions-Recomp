/* Saved pictures for the settings Preview (owner 12-20, W): when the current scene can't show a row (a battle art row on the field), the
 * Preview uses a picture of that scene kind saved from the player's own play, kept in <data folder>/previews (never shipped).
 *  - battle.png / battle-orig.png: once per battle, a few seconds in with no message: two draw-only frames that are never shown
 *    (gl1_hidden_next), the battle background in the pixel art, then in the 1.2.0 art (pixpack_force_cat); everything else the same,
 *    so the Battle backgrounds row swaps them exactly.
 *  - field.png / message.png: the field when quiet, and a field frame with a message open (the next frame's own copy).
 * The copies are asynchronous (gl1_capture_async: no wait on the GPU); the 960x540 box average and the PNG are done on a background thread. */
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "savedpics.h"
#include "datadir.h"
#include "settings_ui.h"
#include "../gfx/gl1.h"
#include "../runtime/pixpack.h"
#include "../third_party/stb/stb_image_write.h"  /* declarations: the implementation is in gl1.cpp */

enum { PW = 960, PH = 540 };
typedef struct { char path[1200], key[64]; uint8_t *full; int w, h; } job_t;

static int SDLCALL writer(void *ud) {  /* box-average to 960x540, then the PNG (all off the main thread) */
    job_t *j = ud;
    uint8_t *px = malloc((size_t)PW * PH * 4);
    if (px) {
        const int w = j->w, h = j->h;
        for (int y = 0; y < PH; y++) {
            int y0 = y * h / PH, y1 = (y + 1) * h / PH;
            if (y1 <= y0) y1 = y0 + 1;
            for (int x = 0; x < PW; x++) {
                int x0 = x * w / PW, x1 = (x + 1) * w / PW;
                if (x1 <= x0) x1 = x0 + 1;
                unsigned a[3] = {0, 0, 0}, n = 0;
                for (int yy = y0; yy < y1; yy++)
                    for (int xx = x0; xx < x1; xx++) { const uint8_t *q = j->full + ((size_t)yy * w + xx) * 4; a[0] += q[0]; a[1] += q[1]; a[2] += q[2]; n++; }
                uint8_t *d = px + ((size_t)y * PW + x) * 4;
                d[0] = (uint8_t)(a[0] / n); d[1] = (uint8_t)(a[1] / n); d[2] = (uint8_t)(a[2] / n); d[3] = 255;
            }
        }
        char tmp[1210];
        snprintf(tmp, sizeof tmp, "%s.tmp", j->path);
        if (stbi_write_png(tmp, PW, PH, 4, px, PW * 4)) {
            remove(j->path); rename(tmp, j->path);
            char sz[1210];  /* W 12-20: the window size beside it (the window rows' Preview uses a picture only at that size) */
            snprintf(sz, sizeof sz, "%.*s.txt", (int)strlen(j->path) - 4, j->path);
            FILE *f = fopen(sz, "w");
            if (f) { fprintf(f, "%d %d %s\n", w, h, j->key); fclose(f); }
        }
        else remove(tmp);
        free(px);
    }
    free(j->full);
    free(j);
    return 0;
}

static int dir_of(char *out, size_t n) {
    const char *root = datadir_root();
    if (!root || !root[0]) { const char *e = getenv("FFD_DATA_DIR"); root = e; }
    if (!root || !root[0]) return 0;
    snprintf(out, n, "%s/previews", root);
    SDL_CreateDirectory(out);
    return 1;
}

/* copies asked for (gl1_capture_async), collected when the GPU is done: no wait on the game's frames */
static struct { int ticket, age; char name[16], key[64]; } g_pend[4];
static int g_ask_key_set; static char g_ask_key[64];  /* the next ask's key (win_frame), else empty */
static void ask(const char *name) {
    for (int i = 0; i < 4; i++) if (!g_pend[i].ticket) { g_pend[i].ticket = gl1_capture_async(); g_pend[i].age = 0; snprintf(g_pend[i].name, sizeof g_pend[i].name, "%s", name); snprintf(g_pend[i].key, sizeof g_pend[i].key, "%s", g_ask_key_set ? g_ask_key : ""); return; }
}
static int free_slot(void) { for (int i = 0; i < 4; i++) if (!g_pend[i].ticket) return 1; return 0; }
static void collect(void) {
    for (int i = 0; i < 4; i++) {
        if (!g_pend[i].ticket) continue;
        int w = 0, h = 0, failed = 0;
        const uint8_t *cap = gl1_capture_async_get(g_pend[i].ticket, &w, &h, &failed);
        char dir[1100];
        if (cap && w >= PW / 4 && h >= PH / 4 && dir_of(dir, sizeof dir)) {
            job_t *j = malloc(sizeof *j);
            if (j && (j->full = malloc((size_t)w * h * 4))) {
                memcpy(j->full, cap, (size_t)w * h * 4);
                j->w = w; j->h = h;
                snprintf(j->key, sizeof j->key, "%s", g_pend[i].key);
                snprintf(j->path, sizeof j->path, "%s/%s.png", dir, g_pend[i].name);
                SDL_Thread *t = SDL_CreateThread(writer, "savedpic", j);
                if (t) SDL_DetachThread(t);
                else writer(j);
                if (getenv("FFD_SAVEDPICS_LOG")) fprintf(stderr, "savedpics: %s %dx%d after %d frames\n", g_pend[i].name, w, h, g_pend[i].age);
            } else free(j);
        }
        if (cap || failed || ++g_pend[i].age > 600) { gl1_capture_async_release(g_pend[i].ticket); g_pend[i].ticket = 0; }
    }
}

/* one hidden draw-only frame, copied */
static void hidden_frame(const char *name, int (*redraw)(void)) {
    ask(name);
    gl1_hidden_next();
    if (!redraw()) gl1_discard_frame();
    gl1_gpu_end_frame();  /* (an empty frame still ends the ask) */
}

/* the battle art rows' replay picture (savedpics_replay, below) */
static struct { int want, ticket, key, have, age; uint8_t *px; } g_rp = {-1, 0, -1, 0, 0, NULL};
static int g_scene = -1, g_frames, g_battle_done, g_field_done, g_msg_frames, g_msg_cool;

/* owner 12-20 (OK for A): the battle / dialog window rows' Preview = the game's own windows. After the battle / message picture moment,
 * one hidden draw-only frame per combination of the row values (Width x Position x Size, combination c = full | lower << 1 | large << 2)
 * that looks different on this screen (settings_win_canon), one per game frame, with the host's values set for that frame only (the hooks
 * read them each frame; the open message's latched box: rt_dlg_preview_box). Saved as bwin-<c> / dwin-<c>.png, the .txt beside it =
 * "w h <settings_win_key>" (look, Picture size, Widescreen): the Preview uses a picture only while all of these match */
void rt_dlg_preview_box(int on);
int ctrlui_battle_list_open(void);   /* ctrlui_hooks.c */
void ctrlui_hidden_layout(int on);
static struct { int kind, next; } g_wq;  /* 1 battle, 2 dialog (0 none); the next combination */
static void win_frames(int scene, int (*battle_state)(void), int msg, int (*redraw)(void)) {
    if (!g_wq.kind) return;
    if (g_wq.kind == 1 ? scene != 4 : scene != 3 || !msg) { g_wq.kind = 0; return; }  /* the battle / message ended */
    if (g_wq.next < 0) { g_wq.next = 0; return; }
    if (g_wq.kind == 1 && (battle_state() == 0 || ctrlui_battle_list_open())) return;  /* a battle message or a command list is up: wait */
    int dw = 0, dh = 0;
    gl1_window_size(&dw, &dh);
    const int battle = g_wq.kind == 1;
    while (g_wq.next < 8 && settings_win_canon(battle, g_wq.next, dw, dh) != g_wq.next) g_wq.next++;  /* looks like an earlier one */
    if (g_wq.next >= 8) { g_wq.kind = 0; return; }
    if (!free_slot()) return;
    char nm[16];
    snprintf(nm, sizeof nm, "%s-%d", battle ? "bwin" : "dwin", g_wq.next);
    settings_win_key(g_ask_key, sizeof g_ask_key);
    g_ask_key_set = 1;
    settings_win_values(battle, g_wq.next);
    if (!battle) rt_dlg_preview_box(1);
    ctrlui_hidden_layout(1);  /* what this layout moves in the battle itself is put back after the picture */
    hidden_frame(nm, redraw);
    ctrlui_hidden_layout(0);
    if (!battle) rt_dlg_preview_box(0);
    settings_win_values(battle, -1);  /* the settings' own values back */
    g_ask_key_set = 0;
    if (getenv("FFD_SAVEDPICS_LOG")) fprintf(stderr, "savedpics: %s (%s)\n", nm, g_ask_key);
    g_wq.next++;
}

/* Fable 12-20: the pictures cost hidden frames and read-backs at each battle / message: taken only once the menu was opened in this run, or
 * while none of that kind is saved yet (a first start: the Preview has something from the first battle / message on). A saved one counts
 * from the first check of the run on (the file looked at once) */
static int saved_exists(const char *name, int *cache) {
    if (*cache < 0) { char p[1300]; SDL_PathInfo pi; *cache = savedpics_path(name, p, sizeof p) && SDL_GetPathInfo(p, &pi); }
    return *cache;
}
static int g_have_battle = -1, g_have_dwin = -1;
void savedpics_after_frame(int scene, int (*quiet_field)(void), int (*battle_state)(void), int msg, int (*redraw)(void)) {
    if (getenv("FFD_NO_SAVEDPICS") || !settings_ui_new_menu()) return;  /* B review 12-20: only the new menu's Preview uses them */
    collect();
    const int want_b = settings_ui_opened() || !saved_exists("battle", &g_have_battle), want_d = settings_ui_opened() || !saved_exists("dwin-0", &g_have_dwin);
    if (scene != g_scene) { g_scene = scene; g_frames = 0; g_battle_done = g_field_done = 0; }
    g_frames++;
    if (g_msg_cool > 0) g_msg_cool--;
    int bs = scene == 4 && !g_battle_done && g_frames >= 60 ? battle_state() : 0;
    if (getenv("FFD_SAVEDPICS_LOG") && scene == 4) { static int last = -1; int v = battle_state(); if (v != last) fprintf(stderr, "savedpics: battle frame %d state %d\n", g_frames, v); last = v; }
    if ((bs == 2 || (bs == 1 && g_frames >= 1800)) && !want_b) g_battle_done = 1;  /* (not wanted now: none this battle) */
    if (want_b && (bs == 2 || (bs == 1 && g_frames >= 1800))) {  /* a battle: waiting for a command (B: a clean moment), else after 30 s any moment without a message */
        g_battle_done = 1;
        g_have_battle = 1;
        if (getenv("FFD_SAVEDPICS_LOG")) fprintf(stderr, "savedpics: battle picture at battle frame %d (%s)\n", g_frames, bs == 2 ? "waiting for a command" : "no message, after 30 s");
        pixpack_force_cat(PXC_BTLBG, 1);
        gl1_keep_next(0);  /* the battle's draws and textures, for the battle art rows' Preview (savedpics_replay) */
        g_rp.have = 0; g_rp.key = -1; g_rp.want = -1;  /* B review 12-20: the last battle's picture is old now (the same key showed it) */
        if (g_rp.ticket) { gl1_capture_async_release(g_rp.ticket); g_rp.ticket = 0; }  /* (a copy still on its way is of the old battle) */
        hidden_frame("battle", redraw);
        pixpack_force_cat(PXC_BTLBG, 0);
        gl1_keep_next(1);
        hidden_frame("battle-orig", redraw);
        pixpack_force_cat(PXC_BTLBG, -1);
        g_wq.kind = 1; g_wq.next = 0;  /* the window rows' pictures: from the next frame (win_frames) */
    }
    if (scene == 3 && !g_field_done && g_frames >= 120 && !msg && settings_ui_opened() && quiet_field()) {  /* (no Preview uses it yet: only after an opening) */  /* the field, 2 s in, nothing open (asked only then: the
                                                                                    * check crashes while a field is still loading) */
        g_field_done = 1;
        hidden_frame("field", redraw);
    }
    g_msg_frames = scene == 3 && msg ? g_msg_frames + 1 : 0;
    if (g_msg_frames == 20 && !g_msg_cool && want_d) {  /* a message on the field: the next shown frame (at most every 30 s) */
        g_have_dwin = 1;
        ask("message");
        g_msg_cool = 1800;
        g_wq.kind = 2; g_wq.next = -1;  /* and the dialog rows' pictures (win_frames), from the next frame (this one's copy is message.png) */
    }
    win_frames(scene, battle_state, msg, redraw);
}

/* owner 12-20 (ORCH: the draw-list replay): the battle art rows' Preview outside a battle. The last battle's kept frame (gl1_keep_next
 * above) drawn again, each draw's art chosen by today's settings, in a hidden frame after a menu frame; the picture kept in memory */
static int g_gen;  /* a new replay picture (the menu redraws on a change: settings_touch.inc) */
int savedpics_gen(void) { return g_gen; }
int savedpics_replay_possible(void) { return g_rp.have || (gl1_kept(0) && gl1_kept(1)); }
const uint8_t *savedpics_replay(int key, int *w, int *h) {
    if (!gl1_kept(0) || !gl1_kept(1)) return NULL;
    if (key != g_rp.key && !g_rp.ticket) g_rp.want = key;
    *w = PW; *h = PH;
    return g_rp.have ? g_rp.px : NULL;  /* the last one until the new one is ready (no flicker) */
}
void savedpics_menu_frame(void) {
    if (g_rp.ticket) {
        int w = 0, h = 0, failed = 0;
        const uint8_t *cap = gl1_capture_async_get(g_rp.ticket, &w, &h, &failed);
        if (cap && w > 0 && h > 0) {
            if (!g_rp.px) g_rp.px = malloc((size_t)PW * PH * 4);
            for (int y = 0; g_rp.px && y < PH; y++) {  /* box-average to 960x540 */
                int y0 = y * h / PH, y1 = (y + 1) * h / PH;
                if (y1 <= y0) y1 = y0 + 1;
                for (int x = 0; x < PW; x++) {
                    int x0 = x * w / PW, x1 = (x + 1) * w / PW;
                    if (x1 <= x0) x1 = x0 + 1;
                    unsigned a[3] = {0, 0, 0}, n = 0;
                    for (int yy = y0; yy < y1; yy++)
                        for (int xx = x0; xx < x1; xx++) { const uint8_t *q = cap + ((size_t)yy * w + xx) * 4; a[0] += q[0]; a[1] += q[1]; a[2] += q[2]; n++; }
                    uint8_t *d = g_rp.px + ((size_t)y * PW + x) * 4;
                    d[0] = (uint8_t)(a[0] / n); d[1] = (uint8_t)(a[1] / n); d[2] = (uint8_t)(a[2] / n); d[3] = 255;
                }
            }
            g_rp.have = g_rp.px != NULL;
            g_gen++;
            if (getenv("FFD_SAVEDPICS_LOG")) fprintf(stderr, "savedpics: battle replay %d ready\n", g_rp.key);
            char dir[1100], path[1200];  /* TEST: each replay as a file, to compare with battle.png / battle-orig.png of the same battle */
            if (g_rp.have && getenv("FFD_TEST_REPLAY_PNG") && dir_of(dir, sizeof dir)) { snprintf(path, sizeof path, "%s/replay-%d.png", dir, g_rp.key); stbi_write_png(path, PW, PH, 4, g_rp.px, PW * 4); }
        }
        if (cap || failed || ++g_rp.age > 600) { gl1_capture_async_release(g_rp.ticket); g_rp.ticket = 0; }
        return;
    }
    if (g_rp.want < 0 || !gl1_kept(0) || !gl1_kept(1)) return;
    g_rp.key = g_rp.want;
    g_rp.want = -1;
    g_rp.age = 0;
    g_rp.ticket = gl1_capture_async();
    gl1_hidden_next();
    if (gl1_replay_kept(g_rp.key & 1) != 0) gl1_discard_frame();  /* key bit 0: Battle backgrounds in 1.2.0 */
    gl1_gpu_end_frame();
}

int savedpics_path(const char *name, char *out, size_t n) {
    char dir[1100];
    if (!dir_of(dir, sizeof dir)) return 0;
    snprintf(out, n, "%s/%s.png", dir, name);
    FILE *f = fopen(out, "rb");
    if (f) fclose(f);
    return f != NULL;
}
