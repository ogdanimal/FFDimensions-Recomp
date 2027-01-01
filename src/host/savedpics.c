/* Saved pictures for the settings Preview (owner 12-20, W): when the current scene can't show a row (a battle art row on the field), the
 * Preview uses a picture of that scene kind saved from the player's own play, kept in <data folder>/previews (never shipped).
 *  - battle.png / battle-orig.png: a few seconds into a battle with no message: two draw-only frames that are never shown
 *    (gl1_hidden_next), the battle background in the pixel art, then in the 1.2.0 art (pixpack_force_cat); everything else the same,
 *    so the Battle backgrounds row swaps them exactly.
 *  - bwin-<n>.png, dwin-<n>.png, turn-side.png, turn-above.png: below.
 * When (W 12-29): a kind that is not saved yet, and each kind once more in the first battle / at the first message after the settings menu was opened, or with another
 * window size or look; not in every battle: at 4K that was up to 50 ms a frame, and one frame of 17 to 20 ms after each battle (owner: "occasionally after battle
 * there's a frametime skip"). The frame after the battle was field.png, which no row has ever shown; it and message.png are not taken any more.
 * The copies are asynchronous (no wait on the GPU) and made small on the graphics card (gl1_capture_async_small); the PNG is written on a background thread. */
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
typedef struct { char path[1200], key[64]; uint8_t *full; int w, h, cw, winw, winh; } job_t;  /* cw > 0: a part of a frame (the turn marker pictures), as it is when it is small; winw, winh: the window it is from */

static int SDLCALL writer(void *ud) {  /* box-average to 960x540, then the PNG (all off the main thread) */
    job_t *j = ud;
    uint8_t *px = malloc((size_t)960 * 540 * 4);
    if (px) {
        const int w = j->w, h = j->h, PW = j->cw && w < 960 ? w : 960, PH = j->cw && w < 960 ? h : 540;  /* (a small part: as it is) */
        const uint8_t *const src = j->full;
        for (int y = 0; y < PH; y++) {
            int y0 = y * h / PH, y1 = (y + 1) * h / PH;
            if (y1 <= y0) y1 = y0 + 1;
            for (int x = 0; x < PW; x++) {
                int x0 = x * w / PW, x1 = (x + 1) * w / PW;
                if (x1 <= x0) x1 = x0 + 1;
                unsigned a[3] = {0, 0, 0}, n = 0;
                for (int yy = y0; yy < y1; yy++)
                    for (int xx = x0; xx < x1; xx++) { const uint8_t *q = src + ((size_t)yy * j->w + xx) * 4; a[0] += q[0]; a[1] += q[1]; a[2] += q[2]; n++; }
                uint8_t *d = px + ((size_t)y * PW + x) * 4;
                d[0] = (uint8_t)(a[0] / n); d[1] = (uint8_t)(a[1] / n); d[2] = (uint8_t)(a[2] / n); d[3] = 255;
            }
        }
        char tmp[1210];
        snprintf(tmp, sizeof tmp, "%s", j->path);
        char *const slash = strrchr(tmp, '/');
        if (slash) { *slash = 0; SDL_CreateDirectory(tmp); }  /* (here and not on the game's thread: files can take their time) */
        snprintf(tmp, sizeof tmp, "%s.tmp", j->path);
        if (stbi_write_png(tmp, PW, PH, 4, px, PW * 4)) {
            remove(j->path); rename(tmp, j->path);
            char sz[1210];  /* W 12-20: the window size beside it (the window rows' Preview uses a picture only at that size) */
            snprintf(sz, sizeof sz, "%.*s.txt", (int)strlen(j->path) - 4, j->path);
            FILE *f = fopen(sz, "w");
            if (f) { fprintf(f, "%d %d %s\n", j->winw, j->winh, j->key); fclose(f); }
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
    return 1;
}

/* which pictures are wanted: none saved yet, or the menu was opened (they are what its Preview shows) since the last whole set, or that one had another window size or look */
enum { S_BATTLE, S_DIALOG, S_TURN, S_N };
static struct { int opened; char key[96]; } g_set[S_N];  /* the last whole set of this run */
static void look_key(char *o, size_t n) {
    int w = 0, h = 0;
    char k[64];
    gl1_window_size(&w, &h);
    settings_win_key(k, sizeof k);
    snprintf(o, n, "%d %d %s", w, h, k);
}
static int wanted(int s, int saved) {
    char k[96];
    if (!saved) return 1;
    if (!settings_ui_opened()) return 0;
    look_key(k, sizeof k);
    return g_set[s].opened != settings_ui_opened() || strcmp(g_set[s].key, k) != 0;
}
static void set_done(int s) { g_set[s].opened = settings_ui_opened(); look_key(g_set[s].key, sizeof g_set[s].key); }

/* copies asked for (gl1_capture_async_small), collected when the GPU is done: no wait on the game's frames */
static struct { int ticket, age; char name[16], key[64]; } g_pend[4];
static int g_ask_key_set; static char g_ask_key[64];  /* the next ask's key (win_frame), else empty */
static int ask(const char *name, int keep) {  /* its place in g_pend (drop), -1 = none free */
    for (int i = 0; i < 4; i++) if (!g_pend[i].ticket) { g_pend[i].ticket = gl1_capture_async_small(keep); g_pend[i].age = 0; snprintf(g_pend[i].name, sizeof g_pend[i].name, "%s", name); snprintf(g_pend[i].key, sizeof g_pend[i].key, "%s", g_ask_key_set ? g_ask_key : ""); return i; }
    return -1;
}
/* a copy that must not be saved after all: its frame was not what the picture is for */
static void drop(int i) { if (i >= 0 && g_pend[i].ticket) { gl1_capture_async_release(g_pend[i].ticket); g_pend[i].ticket = 0; } }
static int free_slot(void) { for (int i = 0; i < 4; i++) if (!g_pend[i].ticket) return 1; return 0; }
/* owner 12-25 (the row "Active turn marker"): two hidden frames of the same battle moment, the marker at the side and above the head
 * (rt_turnmark_preview). They differ only in the marker, so where they differ is where the member stands whose turn it is: the part around
 * it is saved, a close view (turn-side.png, turn-above.png). Nothing differs (no marker in that frame): nothing is saved */
void rt_turnmark_preview(int v);
static struct { uint8_t *px[2]; int w, h, top, part[2], age, cx, cy, cw, ch; } g_tp;  /* px: the pair, small; w, h: the frames' size; part: the tickets of the saved part; top: the member stands highest: nobody is behind the marker above its head */
static int g_turn_this, g_turn_tries, g_have_turn = -1;  /* this battle: 0 none yet, 1 a covered pair, 2 a free one; the saved pair: -1 not looked at, 0 none, 1 covered, 2 free */
static void put_away(job_t *j) {  /* the PNG on a thread of its own */
    SDL_Thread *t = SDL_CreateThread(writer, "savedpic", j);
    if (t) SDL_DetachThread(t);
    else writer(j);
}
static void turn_end(int keep) {  /* keep: a better pair may come in this battle, the places for its two frames stay (2 to 3 ms each to make at 4K) */
    for (int k = 0; k < 2; k++) { free(g_tp.px[k]); g_tp.px[k] = NULL; if (g_tp.part[k]) gl1_capture_async_release(g_tp.part[k]); g_tp.part[k] = 0; }
    if (!keep) gl1_kept_parts_drop();
}
static void turn_take(int which, const uint8_t *cap, int w, int h) {  /* a small one of the pair (PW x PH) of a frame w x h; both there: where they differ, and that part of the kept frames */
    free(g_tp.px[which]);
    g_tp.px[which] = malloc((size_t)PW * PH * 4);
    if (!g_tp.px[which]) return;
    memcpy(g_tp.px[which], cap, (size_t)PW * PH * 4);
    if (!g_tp.px[!which]) { g_tp.w = w; g_tp.h = h; return; }
    int x0 = PW, y0 = PH, x1 = -1, y1 = -1;
    for (int y = 0; y < PH; y++) {
        const uint8_t *a = g_tp.px[0] + (size_t)y * PW * 4, *b = g_tp.px[1] + (size_t)y * PW * 4;
        if (!memcmp(a, b, (size_t)PW * 4)) continue;
        for (int x = 0; x < PW; x++, a += 4, b += 4)
            if (abs(a[0] - b[0]) + abs(a[1] - b[1]) + abs(a[2] - b[2]) > 40) { if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
    }
    const int none = x1 < 0;
    if (!none) { x0 = x0 * w / PW; y0 = y0 * h / PH; x1 = (x1 + 1) * w / PW - 1; y1 = (y1 + 1) * h / PH - 1; }  /* in the frame's dots */
    const int bw = x1 - x0 + 1, bh = y1 - y0 + 1;
    if (none || g_tp.w != w || g_tp.h != h || bw > w / 4 || bh > h / 3) {  /* no marker in the frames, or more than the marker differs */
        if (getenv("FFD_SAVEDPICS_LOG")) fprintf(stderr, "savedpics: turn pictures not saved (%s)\n", none ? "the two frames are the same" : "more than the marker differs");
        turn_end(0);
        g_turn_this = 0; g_have_turn = -1;  /* (another try at a later turn, three in a battle at most: turn_frames) */
        return;
    }
    int ch = (int)(h * .25f) & ~1, cw = ch * 16 / 9 & ~1;  /* a close view: a quarter of the picture's height (ORCH 12-25), where both markers fit well in it */
    if (bw > cw * 4 / 5 || bh > ch * 4 / 5) { ch = (int)(h * .37f) & ~1; cw = ch * 16 / 9 & ~1; }
    if (cw > w) { cw = w & ~1; ch = cw * 9 / 16 & ~1; }
    int cx = x0 + bw * 3 / 4 - cw / 2, cy = y0 + bh * 11 / 20 - ch / 2;  /* the member stands right of the side marker and under the one above */
    cx = cx < 0 ? 0 : cx > w - cw ? w - cw : cx; cy = cy < 0 ? 0 : cy > h - ch ? h - ch : cy;
    g_tp.cx = cx; g_tp.cy = cy; g_tp.cw = cw; g_tp.ch = ch; g_tp.age = 0;
    for (int k = 0; k < 2; k++) { free(g_tp.px[k]); g_tp.px[k] = NULL; g_tp.part[k] = gl1_kept_part(k, cx, cy, cw, ch); }
    if (getenv("FFD_SAVEDPICS_LOG")) fprintf(stderr, "savedpics: turn pictures (%s): the marker within %d,%d %dx%d, saved part %d,%d %dx%d of %dx%d\n", g_tp.top ? "free" : "covered", x0, y0, bw, bh, cx, cy, cw, ch, w, h);
}
static int g_scene;  /* (below) */
static void turn_parts(void) {  /* the two parts, when both are there: a pair is saved whole or not at all */
    if (!g_tp.part[0] && !g_tp.part[1]) return;
    const uint8_t *cap[2];
    int w = 0, h = 0, failed[2] = {0, 0};
    char dir[1100];
    for (int k = 0; k < 2; k++) cap[k] = g_tp.part[k] ? gl1_capture_async_get(g_tp.part[k], &w, &h, &failed[k]) : NULL;
    if ((!cap[0] || !cap[1]) && !failed[0] && !failed[1] && g_tp.part[0] && g_tp.part[1] && ++g_tp.age < 600) return;
    for (int k = 0; k < 2 && cap[0] && cap[1] && dir_of(dir, sizeof dir); k++) {
        job_t *j = calloc(1, sizeof *j);
        const size_t n = (size_t)g_tp.cw * g_tp.ch * 4;
        if (!j || !(j->full = malloc(n))) { free(j); continue; }
        memcpy(j->full, cap[k], n);
        j->w = j->cw = g_tp.cw; j->h = g_tp.ch; j->winw = g_tp.w; j->winh = g_tp.h;
        snprintf(j->key, sizeof j->key, "turn %d %d %d %d %s", g_tp.cx, g_tp.cy, g_tp.cw, g_tp.ch, g_tp.top ? "free" : "covered");
        snprintf(j->path, sizeof j->path, "%s/%s.png", dir, k ? "turn-above" : "turn-side");
        put_away(j);
        if (k && g_tp.top) set_done(S_TURN);
    }
    turn_end(!g_tp.top && g_scene == 4);  /* (the battle may have ended while the copies were on their way: then no better pair comes) */
}
static int collect(void) {  /* 1 = the turn pair was compared: enough for this frame */
    int busy = 0;
    turn_parts();
    for (int i = 0; i < 4; i++) {
        if (!g_pend[i].ticket) continue;
        int w = 0, h = 0, failed = 0;
        const uint8_t *cap = gl1_capture_async_get(g_pend[i].ticket, &w, &h, &failed);
        int fw = 0, fh = 0;
        char dir[1100];
        if (cap) gl1_capture_async_full(g_pend[i].ticket, &fw, &fh);
        const int good = cap && fw >= PW / 4 && fh >= PH / 4 && dir_of(dir, sizeof dir);
        if (good && !strncmp(g_pend[i].name, "turn-", 5)) { turn_take(g_pend[i].name[5] == 'a', cap, fw, fh); busy = 1; }
        else if (good) {
            job_t *j = calloc(1, sizeof *j);
            if (j && (j->full = malloc((size_t)w * h * 4))) {
                memcpy(j->full, cap, (size_t)w * h * 4);
                j->w = w; j->h = h; j->winw = fw; j->winh = fh;
                snprintf(j->key, sizeof j->key, "%s", g_pend[i].key);
                snprintf(j->path, sizeof j->path, "%s/%s.png", dir, g_pend[i].name);
                put_away(j);
                if (getenv("FFD_SAVEDPICS_LOG")) fprintf(stderr, "savedpics: %s %dx%d after %d frames\n", g_pend[i].name, fw, fh, g_pend[i].age);
            } else free(j);
        }
        if (cap || failed || ++g_pend[i].age > 600) {
            if (!cap && !strncmp(g_pend[i].name, "turn-", 5)) { turn_end(0); g_turn_this = 0; }  /* (half a pair is none) */
            gl1_capture_async_release(g_pend[i].ticket); g_pend[i].ticket = 0;
        }
    }
    return busy;
}

/* one hidden draw-only frame, copied */
uint64_t rt_rand_calls(void);  /* each engine: how often the game has rolled its dice (libc rand / lrand48) */
static int hidden_frame(const char *name, int (*redraw)(void)) {
    const int i = ask(name, !strcmp(name, "turn-side") ? 0 : !strcmp(name, "turn-above") ? 1 : -1);
    const uint64_t dice = rt_rand_calls();
    gl1_hidden_next();
    if (!redraw()) gl1_discard_frame();
    gl1_gpu_end_frame();  /* (an empty frame still ends the ask) */
    /* TEST: a hidden frame is a draw and nothing else. If drawing rolls the dice, every picture taken moves what the game does next (ORCH 12-25) */
    const uint64_t rolls = rt_rand_calls() - dice;  /* measured 12-25, both versions: 0 for every kind of picture */
    if (rolls) fprintf(stderr, "savedpics: FAULT: a hidden frame rolled the game's dice (%s: %llu rolls)\n", name, (unsigned long long)rolls);  /* (tools/smoke/played.sh ends a test on it) */
    else if (getenv("FFD_SAVEDPICS_LOG")) fprintf(stderr, "savedpics: hidden frame %s: 0 dice rolls\n", name);
    return i;
}
/* A message's picture counts only when its box was drawn, open, in the very frame that was copied. rt_msg_shown stays true for one frame after the
 * message's last one: v0.9.1 saved that frame (the field, no window) as the dialog rows' Preview when the message closed while its set was taken
 * (owner 12-25). 2 page in, 3 waiting for a key, 5 timed: the box stands; 1 opening: not yet; 4 closing, 0, or no draw at all: over */
unsigned rt_msg_draws(int *state);
int rt_msg_typing(void);
static int box_open(unsigned before, int *later) {
    int st = 0;
    const unsigned now = rt_msg_draws(&st);
    if (later) *later = now != before && st == 1;
    return now != before && (st == 2 || st == 3 || st == 5);
}

/* the battle art rows' replay picture (savedpics_replay, below) */
static struct { int want, ticket, key, have, age; uint8_t *px; } g_rp = {-1, 0, -1, 0, 0, NULL};
static int g_scene = -1, g_frames, g_battle_done, g_msg_frames, g_msg_cool;

/* owner 12-20 (OK for A): the battle / dialog window rows' Preview = the game's own windows. After the battle / message picture moment,
 * one hidden draw-only frame per combination of the row values (Width x Position x Size, combination c = full | lower << 1 | large << 2)
 * that looks different on this screen (settings_win_canon), one per game frame, with the host's values set for that frame only (the hooks
 * read them each frame; the open message's latched box: rt_dlg_preview_box). Saved as bwin-<c> / dwin-<c>.png, the .txt beside it =
 * "w h <settings_win_key>" (look, Picture size, Widescreen): the Preview uses a picture only while all of these match */
void rt_dlg_preview_box(int on);
int ctrlui_battle_list_open(void);   /* ctrlui_hooks.c */
void ctrlui_hidden_layout(int on);
static struct { int kind, next, bs; } g_wq;  /* 1 battle, 2 dialog (0 none); the next combination; bs: the battle's state at its picture */
static int g_have_dwin;  /* (below) */
static int win_next(int battle, int dw, int dh) {  /* to the next one that looks different; 1 = that was the last: the set is whole */
    while (g_wq.next < 8 && settings_win_canon(battle, g_wq.next, dw, dh) != g_wq.next) g_wq.next++;  /* looks like an earlier one */
    if (g_wq.next < 8) return 0;
    set_done(battle ? S_BATTLE : S_DIALOG);
    g_wq.kind = 0;
    return 1;
}
static int win_frames(int scene, int (*battle_state)(void), int msg, int (*redraw)(void)) {
    if (!g_wq.kind) return 0;
    if (g_wq.kind == 1 ? scene != 4 : scene != 3 || !msg) { g_wq.kind = 0; return 0; }  /* the battle / message ended */
    if (g_wq.next < 0) { g_wq.next = 0; return 0; }
    if (g_wq.kind == 1 && (battle_state() == 0 || ctrlui_battle_list_open())) return 0;  /* a battle message or a command list is up: wait */
    if (g_wq.kind == 1 && g_wq.bs == 2 && battle_state() != 2) return 0;  /* begun while a command was awaited: only then (an action hides the command window) */
    int dw = 0, dh = 0;
    gl1_window_size(&dw, &dh);
    const int battle = g_wq.kind == 1;
    if (win_next(battle, dw, dh)) return 0;
    if (!free_slot() || gl1_capture_small_prepare(0)) return 0;
    char nm[16];
    snprintf(nm, sizeof nm, "%s-%d", battle ? "bwin" : "dwin", g_wq.next);
    settings_win_key(g_ask_key, sizeof g_ask_key);
    if (!battle) settings_talk_key(g_ask_key, sizeof g_ask_key);
    if (!battle) SDL_strlcat(g_ask_key, SAVEDPICS_DWIN_WORD, sizeof g_ask_key);
    g_ask_key_set = 1;
    settings_win_values(battle, g_wq.next);
    if (!battle) rt_dlg_preview_box(1);
    ctrlui_hidden_layout(1);  /* what this layout moves in the battle itself is put back after the picture */
    const unsigned drawn = battle ? 0 : rt_msg_draws(NULL);
    const int slot = hidden_frame(nm, redraw);
    ctrlui_hidden_layout(0);
    if (!battle) rt_dlg_preview_box(0);
    settings_win_values(battle, -1);  /* the settings' own values back */
    g_ask_key_set = 0;
    int later = 0;
    if (!battle && !box_open(drawn, &later)) {  /* no open box in that frame: not saved. Still opening: the same one again at the next frame; else the set ends here */
        drop(slot);
        if (!later) g_wq.kind = 0;
        if (!later && !g_wq.next) g_have_dwin = -1;  /* (not even the first one: whether a picture is there is looked up again) */
        if (getenv("FFD_SAVEDPICS_LOG")) fprintf(stderr, "savedpics: %s not saved, the frame had no open message box (%s)\n", nm, later ? "still opening" : "the message is over");
        return 1;
    }
    if (getenv("FFD_SAVEDPICS_LOG")) fprintf(stderr, "savedpics: %s (%s)\n", nm, g_ask_key);
    g_wq.next++;
    win_next(battle, dw, dh);  /* (at once: a frame later the command list may be open, and the whole set came again in the next battle) */
    return 1;
}

/* A saved one counts from the first check of the run on (the file looked at once) */
static int saved_exists(const char *name, int *cache) {
    if (*cache < 0) {
        char p[1300]; SDL_PathInfo pi;
        *cache = savedpics_path(name, p, sizeof p) && SDL_GetPathInfo(p, &pi);
        if (*cache && !strncmp(name, "dwin", 4)) {  /* a dialog picture from before v0.9.2 is as good as none (SAVEDPICS_DWIN_WORD) */
            const size_t n = strlen(p);
            if (n > 4) memcpy(p + n - 4, ".txt", 4);
            char *t = SDL_LoadFile(p, NULL);
            *cache = t && strstr(t, SAVEDPICS_DWIN_WORD) != NULL;
            SDL_free(t);
        }
    }
    return *cache;
}
/* The turn marker pair: at a member's turn (the game waits for a command: the marker is on screen). The marker above the head lies over whoever
 * stands behind it, so a turn of the member standing highest is wanted (ctrlui_actor_slot 0: its place above the head is free). Another member's
 * turn is taken only while no pair is saved at all; a free one replaces it later, in this battle or another. A free pair is renewed once a battle
 * after the menu was opened in this run (the art may have changed) */
int ctrlui_actor_slot(void);
static void turn_frames(int scene, int (*battle_state)(void), int (*redraw)(void)) {
    if (scene != 4 || g_frames < 60 || g_turn_this >= 2 || g_turn_tries >= 3) return;
    if (g_have_turn < 0) {  /* the saved pair, looked at once: its key ends in "free" when the place above the head was */
        char p[1300];
        g_have_turn = 0;
        if (savedpics_path("turn-above", p, sizeof p)) {
            const size_t n = strlen(p);
            memcpy(p + n - 4, ".txt", 4);
            char *t = SDL_LoadFile(p, NULL);
            g_have_turn = t && strstr(t, " free") ? 2 : 1;
            SDL_free(t);
        }
    }
    if (g_have_turn >= 2 && !wanted(S_TURN, 1)) return;  /* (a good pair is there and nobody looks: no cost) */
    const int bs = battle_state();
    if (bs == 1 && gl1_capture_small_prepare(1)) return;  /* ahead of the command window: a quick player leaves it open for ten frames */
    if (g_turn_this && g_have_turn < 2 && ctrlui_actor_slot() != 0) return;
    if (bs != 2 || !g_battle_done) return;  /* (after the battle pair; the command list may be open: these two frames keep the layout, nothing is built again) */
    const int top = ctrlui_actor_slot() == 0;
    if (!top && (g_have_turn || g_turn_this)) return;  /* a covered pair only when there is none */
    int nfree = 0;
    for (int i = 0; i < 4; i++) nfree += !g_pend[i].ticket;
    if (nfree < 2) return;
    if (gl1_capture_small_prepare(1)) return;  /* (one new thing a frame) */
    g_turn_this = top ? 2 : 1; g_turn_tries++;
    if (g_have_turn < g_turn_this) g_have_turn = g_turn_this;
    g_tp.top = top;
    rt_turnmark_preview(0); hidden_frame("turn-side", redraw);
    rt_turnmark_preview(1); hidden_frame("turn-above", redraw);
    rt_turnmark_preview(-1);
    if (getenv("FFD_SAVEDPICS_LOG")) fprintf(stderr, "savedpics: turn frames at battle frame %d (%s)\n", g_frames, top ? "the member standing highest" : "another member: a free pair may replace it");
}
static int g_have_battle = -1, g_have_dwin = -1;
static int g_msg_look; static unsigned g_msg_drawn;  /* the next shown frame is to have an open message box: then its rows' pictures follow */
void savedpics_after_frame(int scene, int (*battle_state)(void), int msg, int (*redraw)(void)) {
    if (getenv("FFD_NO_SAVEDPICS") || !settings_ui_new_menu()) return;  /* B review 12-20: only the new menu's Preview uses them */
    if (g_msg_look) {  /* the frame just shown: with an open box, or no set follows */
        if (!box_open(g_msg_drawn, NULL)) {
            if (g_wq.kind == 2) g_wq.kind = 0;
            g_msg_cool = 0; g_have_dwin = -1;  /* (the next message may try at once; whether a picture is there: looked up again) */
            if (getenv("FFD_SAVEDPICS_LOG")) fprintf(stderr, "savedpics: no message pictures, the frame had no open message box\n");
        }
        g_msg_look = 0;
    }
    const int busy = collect();
    if (scene != g_scene) {
        int turn = g_tp.part[0] || g_tp.part[1];
        for (int i = 0; i < 4; i++) turn |= g_pend[i].ticket && !strncmp(g_pend[i].name, "turn-", 5);
        if (!turn) turn_end(0);  /* (no pair any more in this battle: what was made ready for one goes) */
        g_scene = scene; g_frames = 0; g_battle_done = 0; g_turn_this = g_turn_tries = 0;
    }
    g_frames++;
    if (g_msg_cool > 0) g_msg_cool--;
    int bs = scene == 4 && !g_battle_done && g_frames >= 60 ? battle_state() : 0;
    if (getenv("FFD_SAVEDPICS_LOG") && scene == 4) { static int last = -1; int v = battle_state(); if (v != last) fprintf(stderr, "savedpics: battle frame %d state %d (turn of party slot %d; %llu dice rolls so far)\n", g_frames, v, ctrlui_actor_slot(), (unsigned long long)rt_rand_calls()); last = v; }
    if (busy) return;
    static int was;  /* the frame before was waiting for a command too: not in the frame that opens the command window, the game has enough to do there */
    const int stands = bs == 2 && was == 2;
    was = bs;
    const int due = stands || (bs == 1 && g_frames >= 1800), want_b = due && wanted(S_BATTLE, saved_exists("battle", &g_have_battle));
    if (due && !want_b) g_battle_done = 1;  /* (not wanted now: none this battle) */
    if (want_b && gl1_capture_small_prepare(0)) return;
    if (want_b) {  /* a battle: waiting for a command (B: a clean moment), else after 30 s any moment without a message */
        g_battle_done = 1;
        g_have_battle = 1;
        static int tries, tries_of = -1;  /* a player who is always quicker than the set: three battles after an opening of the menu, then it stays as it is */
        if (tries_of != settings_ui_opened()) { tries_of = settings_ui_opened(); tries = 0; }
        if (++tries >= 3) set_done(S_BATTLE);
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
        g_wq.kind = 1; g_wq.next = 0; g_wq.bs = bs;  /* the window rows' pictures: from the next frame (win_frames) */
        return;
    }
    g_msg_frames = scene == 3 && msg && !rt_msg_typing() ? g_msg_frames + 1 : 0;  /* (letter by letter: from the last letter on) */
    if (g_msg_frames == 20 && !g_msg_cool && wanted(S_DIALOG, saved_exists("dwin-0", &g_have_dwin))) {  /* a message on the field: the next shown frame (at most every 30 s) */
        g_have_dwin = 1;
        g_msg_look = 1; g_msg_drawn = rt_msg_draws(NULL);  /* (looked at after that frame, above) */
        g_msg_cool = 1800;
        g_wq.kind = 2; g_wq.next = -1;  /* the dialog rows' pictures (win_frames), from the frame after that */
    }
    if (win_frames(scene, battle_state, msg, redraw)) return;
    turn_frames(scene, battle_state, redraw);  /* last: the command list may be open for these, not for the ones before (a quick player opens it after ten frames) */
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
        if (cap && w == PW && h == PH) {
            if (!g_rp.px) g_rp.px = malloc((size_t)PW * PH * 4);
            if (g_rp.px) memcpy(g_rp.px, cap, (size_t)PW * PH * 4);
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
    g_rp.ticket = gl1_capture_async_small(-1);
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
