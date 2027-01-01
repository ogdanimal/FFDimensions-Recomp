/* Enhancements that need the game's state (gen 13; docs/NOTES.md "Fast-forward", "Widescreen").
 *
 * Fast-forward: the game paces its 30 Hz logic on clock_gettime (docs/decomp/TIMING.md), so imp_clock_gettime adds an
 * offset that grows (k - 1) times as fast as real time while fast-forward is held. Untouched until the first use, so a
 * run that never fast-forwards reads the clocks exactly as before. Play time (saved) is scaled back to real time.
 *
 * Widescreen: a host-wide logical width W (640 = the original) from the setting and the window. A screen opts in per
 * frame (today: the field, FieldClass::SceneDraw); in such a frame
 *   - its own pass is drawn through a viewport widened to W (gl1_set_wide), with the pass told W
 *     (the field: FieldClass+0xc, its view width, which the original code already derives everything from);
 *   - full-screen FillRect(0, 0, 640, 384) fades / flashes / wipes are widened the same way;
 *   - the pillar art MainScene::Paint draws beside the 640x384 box is dropped (always, widescreen off too: SetFixViewPort hook);
 *   - touches the pass converts to its own coordinates learn W (the field's character taps, SetTriggerKeyPush).
 * Everything else (menus, windows, battle, touch rects, the slide pad) stays in the centred 640x384 box.
 * The generator emits `if (g_enh_on && rt_enhance(c, off)) return;` at the entry of the ENHANCE_HOOKS functions;
 * g_enh_on is 0 while widescreen is off, so the game then runs exactly as before, except that the border art is not drawn. */
#include "textwrap.h"
#include "dlgfaces.h"
#include "jobwork.h"
#include "talkbox.h"
#include "talktype.h"
#include "portraits.h"
#include "testhooks.h"
#include "win32.h"  /* clock_gettime on Windows; before runtime.h */
#include "pixpack.h"
#include "runtime.h"
#include "font.h"
#include "ff.h"
#include "../gfx/gl1.h"
#include "wsaxis.h"
#include "mapedge.h"
#include "edgeload.h"
#include "entrance.h"
#include "minimap.h"
#include "interp_more.h"  /* interp_more_efc */
#include "interp_core.h"  /* interp_core_real32: B68 judges the real (not motion-smoothed) positions */
static int32_t ent_r32(uint64_t a) { return interp_core_real32((const void *)(uintptr_t)a); }

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

int g_enh_on;
static int g_enh_log;  /* FFD_ENH_LOG=1: log what the widescreen hooks see (tests) */

static uint64_t rd64(uint64_t a) { uint64_t v; memcpy(&v, (void *)(uintptr_t)a, 8); return v; }
static int32_t rd32(uint64_t a) { int32_t v; memcpy(&v, (void *)(uintptr_t)a, 4); return v; }
static int rd8(uint64_t a) { return *(const uint8_t *)(uintptr_t)a; }
static float rdf(uint64_t a) { float v; memcpy(&v, (void *)(uintptr_t)a, 4); return v; }
static void wr64(uint64_t a, uint64_t v) { memcpy((void *)(uintptr_t)a, &v, 8); }
static void wr32(uint64_t a, int32_t v) { memcpy((void *)(uintptr_t)a, &v, 4); }
static uint16_t rd16(uint64_t a) { uint16_t v; memcpy(&v, (void *)(uintptr_t)a, 2); return v; }
static void wr16(uint64_t a, uint16_t v) { memcpy((void *)(uintptr_t)a, &v, 2); }
static void wrf(uint64_t a, float v) { memcpy((void *)(uintptr_t)a, &v, 4); }

static uint64_t game_class(void) {
    uint64_t app = rd64(IMG(0x465268));  /* g_myApplet */
    return app ? rd64(app) : 0;
}

/* ------------------------------------------------------------------ fast-forward (logic: ff.c; this is the 1.2.0 engine side) */
extern uint64_t rt_fixed_clock_ns(void);

int64_t ff_eng_ref_ns(void) {
    if (g_fixed_clock) return (int64_t)rt_fixed_clock_ns();
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000000ll + ts.tv_nsec;
}
int64_t ff_eng_game_clock_ns(void) {  /* what imp_clock_gettime(0) reads before quantising */
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (int64_t)ts.tv_sec * 1000000000ll + ts.tv_nsec + rt_ff_offset_ns();
}
int ff_eng_playtime(int64_t *ms) {  /* GameClass+0x1a130 (int32 ms, saved) */
    uint64_t gc = game_class();
    if (!gc) return 0;
    *ms = rd32(gc + 0x1a130);
    return 1;
}
void ff_eng_set_playtime(int64_t ms) {
    uint64_t gc = game_class();
    if (gc) wr32(gc + 0x1a130, (int32_t)ms);
}

/* ------------------------------------------------------------------ widescreen */
static float g_ws_aspect;  /* 0 off, -1 = the window's shape, else width / height */
static int g_ws_frame;     /* this frame's logical width when a screen opted in, else 0 */
static int g_mapedge_pass; /* DrawMapField's wider / zoomed pass is drawing (map edges outdoors, mapedge.h) */
static const mapedge_page_t *g_credits_pass;  /* ... on a page of the end credits (mapedge_credits) */
static int g_credits_dx;   /* ... how far its names move into the middle of their half (mapedge_credits_dx) */
static int g_nowrap_pass;  /* ... on the slot game's map, its x wrap off (mapedge_nowrap_map) */
static float g_wide_now;   /* the factor last given to gl1_set_wide */
static int g_ws_frame_h;   /* order B: this frame's field view height when narrower than 5:3, else 0 */
static float g_wide_now_y; /* the factor last given to gl1_set_wide_y */
#define FIELD_PRIM_CAP 0x3330  /* tile batch capacity in vertices while wide (the game's 0xccc = 546 tiles; 4x) */

/* ---- the battle turn marker above the head (owner 12-13, BACKLOG #10; docs/decomp/TURNMARK-B55.md, docs/TURNMARK.md) ----
 * sysanm block 1 anim 1, drawn only by GameClass::DrawBtlIconAnime(gfx, 1, frame, x, y, flip, 0xa0) at the acting member's sprite centre;
 * its part sits at (-26, +12) rotated 270 (pointing right). The art points down: around the call, PushMatrix; Translate(x, y - 24 - gap);
 * Scale(s); RotateRad(z, pi/2); Translate(12, 0); the original at (0, 0), no flip; PopMatrix. */
static int g_turnmark;
/* owner 12-14 ("way too far" / poorly placed): measured at 1080p the drawn marker sat 17 units right of the sprite's centre with its tip 9
 * units inside the hair (crouched or standing alike): x - 17, the tip 33 + gap above the given y */
#define TM_BOX_DY (-20.0f)  /* the sprite box sits 20 units above the anim point (measured: Aigis / Alba / Dusk tops within 1 px) */
#define TM_HEAD_GAP 5.0f  /* Aigis's gap (owner: "the way it should be for everyone") */
/* those numbers were measured with the battlefield TM_UP (20) units higher (the controller look, windows at Standard). That translate runs
 * inside the marker's own frame (scaled, turned a quarter): it moves the marker s * up to the right and not up. So for another up (Lower 4,
 * touch look 0): what is missing to the right, and down to the head */
#define TM_UP 20
#define TM_DY (-39.0f)  /* owner 12-14: -33 touched Aigis's (taller) hair */
static float tm_scale(void) {
    static float s = -1;  /* TEST FFD_TURNMARK_SCALE: the scale (owner's pick between 0.75 and 1.0) */
    if (s < 0) { const char *e = test_getenv("FFD_TURNMARK_SCALE"); s = e && *e ? (float)atof(e) : 0.75f; if (!(s > 0.2f && s < 3.0f)) s = 0.75f; }
    return s;
}
static float tm_gap(void) {
    static float g = -1;  /* TEST FFD_TURNMARK_GAP: px between the head (sprite top, centre - 24) and the tip */
    if (g < 0) { const char *e = test_getenv("FFD_TURNMARK_GAP"); g = e && *e ? (float)atof(e) : 4.0f; if (!(g >= 0 && g < 60)) g = 4.0f; }
    return g;
}
void rt_turnmark_set(int mode) { g_turnmark = mode; if (mode) g_enh_on = 1; }
/* the marker above the head: always (1), or in the controller look (2 auto, owner 12-14) */
static int g_tm_force = -1;  /* rt_turnmark_preview: 0 side, 1 above for the hidden frames of the settings' Preview; -1 = the setting */
static int tm_above(void) { return g_tm_force >= 0 ? g_tm_force : g_turnmark == 1 || (g_turnmark == 2 && ctrlui_active()); }

static int g_fm_dx = -1;
static char *g_fm_src;  /* the open message's text (fm_relay) */
static int g_fm_face;  /* the open message shows its speaker's face (dlgfaces.h; set with the message hooks below) */
static int g_fm_hold;    /* it was wrapped again for the original box: the hooks stay until the next one */
static int g_fm_prev, g_yn_dx = -1, g_yn_low;  /* W 12-20 (A): a preview box frame (rt_dlg_preview_box); the Yes / No list's box edge and Lower shift when it opened */
static int g_fm_large = -1;  /* W 12-20: F1 dialog Size latched with the message's layout (SetMessage), as its width: -1 = none yet (the setting) */
static int g_msg_frame = -100;  /* the last frame FieldClass::DrawMessage ran */
int rt_msg_shown(void) { return g_hook_frame - g_msg_frame <= 1; }
/* savedpics.c: how often a message was drawn (a hidden draw-only frame counts), and its state at the last draw of the field (0 closed, 1 opening,
 * 2 page in, 3 waiting for a key, 4 closing, 5 timed). rt_msg_shown is still true one frame after the last one (v0.9.1 saved a Preview picture then) */
static unsigned g_msg_draws; static int g_msg_state;
unsigned rt_msg_draws(int *state) { if (state) *state = g_msg_state; return g_msg_draws; }
extern int g_msg_typed;  /* host settings.c: the text of talks letter by letter (tt_draw) */
static void enh_recompute(void) {
    /* Fable N1 (12-13): a wide field message laid out before Widescreen went Off keeps its hooks until the next message (its long lines
     * do not fit the game's 128-byte draw buffer, 0x3c5680) */
    /* Talks: "Inside" went back to "Own box" with a message open: its text, wrapped and moved by the hooks, and its Yes / No list above the higher window
     * need them until the next one (the list then follows the box down, fm_yn_follow) */
    static int was_inside;
    if (was_inside && !g_talk.inside && g_fm_src) g_fm_hold = 1;
    was_inside = g_talk.inside;
    g_enh_on = g_ws_aspect != 0 || gl1_pixel_on() || gl1_field_zoom() > 1.0f || g_turnmark || !mm_is_standard(g_mm_place, g_mm_size, g_mm_area) || g_mm_ncover || langpack_active() || font_custom_on || g_fm_dx >= 0 || g_fm_hold || pixpack_on() || g_interp_smooth || dlgfaces_on() || g_fm_face || g_talk.inside || g_msg_typed || jobwork_story_on();  /* (g_fm_face: Dialogue portraits went off with a face message open: its hooks stay until it is wrapped again) */
    if (!g_enh_on) { free(g_fm_src); g_fm_src = NULL; }  /* without the hooks the next message is not seen: never wrap an old text */
}
void rt_enhance_recompute(void) { enh_recompute(); }
/* savedpics.c: one hidden frame with the marker at the side (0) or above the head (1), whatever the setting says; -1 = the setting again */
void rt_turnmark_preview(int v) { g_tm_force = v; if (v > 0) g_enh_on = 1; else if (v < 0) enh_recompute(); }  /* a language pack turned on / off live (game.c) */
void rt_widescreen_set(float aspect) {
    g_ws_aspect = aspect;
    enh_recompute();  /* + text fit (textfit.c) */  /* pixel scaling, the field zoom and the turn marker
                                                                                          * need the hooks with widescreen off too */
    g_enh_log = getenv("FFD_ENH_LOG") != NULL;
    rt_log("widescreen: %s\n", aspect == 0 ? "off" : aspect < 0 ? "fit window" : "on");
}

static float g_ws_fx;  /* this frame's exact logical width (384 x aspect, not rounded), 0 = 4:3 */
static float g_ws_fy;  /* order B: this frame's exact logical height (640 / aspect) when the window is narrower than 5:3, else 0 */

/* W for a surface of dw x dh pixels (the game's own 640x384 letterbox is the narrowest) */
static int ws_width(int dw, int dh) {
    ws_axes_t r = ws_axes(g_ws_aspect, dw, dh);
    return r.w ? r.w : 640;
}

/* gen 14 B30: the flags 0 cells (main-menu command grid 0x33..0x3c, Job tabs 0x45 / 0x46, Item Use 0x93) are drawn by DrawMainMenu /
 * DrawJob / DrawItem from their layout.dat records (label, frame, cursor) and hit through AddWidget, which reads the same record x. The
 * one place is that x: a BE s16 at *(GameClass+0x4de60) + 14 * id + 5. It is patched from a pristine copy every time dx changes (never
 * accumulated) and restored when the wide frame ends; nothing is written while widescreen never ran. */
static int ws_dx(void);
#define LAYOUT_TAB 0x4de60
/* side: +1 / -1 = the record moves for the whole frame; scoped = only while DrawMainMenu / InitMenuItemCtrl run (ids 0x24..0x31 are also
 * DrawSaveSlotInfo's 0x2a, so they are patched on entry to those two and restored on exit). 0x43 is DrawJob only (global). */
#include "cmdlay.h"
/* Items anchored by the AddItem hook (field menu buttons, slide pad, world-map panel, battle pane) are positioned once, when they are
 * built; a window resize / Picture size change while they live changes dx / dy, so they move by the CHANGE since they were placed (adx /
 * ady: the offset this hook gave them). The game itself moves some after AddItem (the battle command window grows open, the drawer slides,
 * the name pill takes its text width), so an entry is matched by scene, vtable and id (the slide pad also by the width it was given), not
 * by its last x / y / w (Fable 2.4, as 1.1.3 enhance113.c). The command window in the controller look is docked into the band
 * (ctrlui_hooks.c 0x394034: geometry from the canvas): those entries (cmd) are not moved but rebuilt (ctrlui_battle_relayout). */
typedef struct { uint64_t it, vt; int id, kind, ydy, scene, cmd; float bx, by, bw, bh, lx, lw, ly; int adx, ady; } anchored_t;  /* scene: GameClass+0x175f8 when built (Fable 3.4) */  /* ydy: a battle UI item, y follows dy (order B) */
#define ANCH_N 256
static anchored_t g_anch[ANCH_N];
static int g_anch_n, g_anch_next;

static uint64_t game_class(void);
static int g_bcmd_add;  /* SetBtlPlayerCommand builds the command window (case 0x393e9c) */
/* the scene an anchored item / the enemy shift belongs to: GameClass+0x175f8 (0 boot, 1 title, 3 field, 4 battle, 6 error: the scene
 * switch in GameClass's main loop). BattleSceneInit (which runs InitBtl: the pane, the drawer, the enemy rows) runs while +0x175f8 still
 * holds the OLD scene (the requested one is +0x17600), so inside it the scene is the battle (4); before, every item it built was tagged
 * with the field (3) and dropped by the Fable 3.4 check at the first in-battle resync (the touch-look drawer stayed at its old x) */
static int g_bsinit;
static int anch_scene(void) { if (g_bsinit) return 4; uint64_t gc = game_class(); return gc ? rd32(gc + 0x175f8) : -1; }
static void anchor_forget(uint64_t it) { for (int i = 0; i < g_anch_n; i++) if (g_anch[i].it == it) g_anch[i].it = 0; }  /* Fable R.3 */
/* issue #21 (W 12-21, ASan): an anchored item freed inside its scene (battle lists rebuilt each turn) stayed in the table; the next resync
 * read the freed memory and, when its first bytes still matched, wrote x / y into it. The battle pictures' hidden redraws resync often.
 * The guest's free (freed.c) drops every anchored item inside the freed block here */
int rt_enhance_freed(uint64_t p, size_t n) {  /* an item can be a member of a larger object (a list's rows): the whole block */
    int d = 0;
    for (int i = 0; i < g_anch_n; i++) if (g_anch[i].it >= p && g_anch[i].it < p + n) { g_anch[i].it = 0; d++; }
    return d;
}
static void anchor_item(uint64_t it, int kind, int ydy, float bx, float by, float bw, float bh, float lx, float lw) {
    int k = -1;
    for (int i = 0; i < g_anch_n; i++) if (g_anch[i].it == it) k = i;
    if (k < 0) { k = g_anch_n < ANCH_N ? g_anch_n++ : g_anch_next++ % ANCH_N; }
    float ly = rdf(it + 0x2c);
    int adx = kind == 0 ? (int)lroundf(lx - bx) : kind == 2 ? (int)lroundf(bx - lx) : 0, ady = ydy ? (int)lroundf((ly - by) / (float)ydy) : 0;
    g_anch[k] = (anchored_t){it, (uint64_t)rd64(it), rd32(it + 8), kind, ydy, anch_scene(), g_bcmd_add, bx, by, bw, bh, lx, lw, ly, adx, ady};
}

static int ws_dx(void);
static int ws_bdy(void);
static void anchor_resync(int dx, int dy0) {
    int scene = anch_scene(), fdx = ws_dx(), bdy = ws_bdy();
    for (int i = 0; i < g_anch_n; i++) {
        anchored_t *a = &g_anch[i];
        if (a->it == 0) continue;
        if (a->scene != scene) { if (g_enh_log) rt_log("enh: resync drop id %d: scene %d, now %d\n", a->id, a->scene, scene); a->it = 0; continue; }  /* Fable 3.4: its scene (battle, field, menu) ended: the item may be freed, never read it */
        if (rd64(a->it) != a->vt || rd32(a->it + 8) != a->id || (a->kind == 1 && rdf(a->it + 0x30) != a->lw)) { a->it = 0; continue; }
        /* owner 12-18: a battle item's ady is the battle block's drop (ws_bdy: dy - the touch panel's lift, or Large's fit dy) it was moved by,
         * so it is compared with that, not the canvas dy (the drawer went 84 units down at the battle's first resync with Large) */
        int dy = a->scene == 4 && a->ydy == 1 ? bdy : dy0;
        if (a->cmd && ctrlui_active()) { a->adx = dx; a->ady = dy; continue; }  /* docked: rebuilt, not moved */
        float x = rdf(a->it + 0x28), y = rdf(a->it + 0x2c);
        if (a->kind == 1) { x = (float)-fdx; a->lw = 640.0f + 2 * fdx; wrf(a->it + 0x30, a->lw); }  /* the slide pad: the whole screen */
        else if (a->kind == 2) x -= (float)(dx - a->adx);
        else if (a->kind == 0) x += (float)(dx - a->adx);
        y += (float)(a->ydy * (dy - a->ady));  /* ydy 1: bottom (battle UI, +dy), -1: top edge (field HUD, -dy), 0: stays; kind 3: y only */
        wrf(a->it + 0x28, x);
        wrf(a->it + 0x2c, y);
        a->adx = dx; a->ady = dy;
    }
}

/* MenuClass widget table x (AddWidget): same idea, keyed by the entry's address (inside the MenuClass object, so never freed) */
typedef struct { uint64_t addr; int32_t base, side, last, axis; } wtab_t;  /* axis 0 = x (dx), 1 = y (dy) */
static wtab_t g_wtab[64];
static int g_wtab_n;

static void widget_note(uint64_t addr, int32_t base, int side, int32_t last, int axis) {
    int k = -1;
    for (int i = 0; i < g_wtab_n; i++) if (g_wtab[i].addr == addr) k = i;
    if (k < 0) k = g_wtab_n < 64 ? g_wtab_n++ : 0;
    g_wtab[k] = (wtab_t){addr, base, side, last, axis};
}

static void widget_resync(int dx, int dy) {
    for (int i = 0; i < g_wtab_n; i++) {
        wtab_t *t = &g_wtab[i];
        if (!t->addr || rd32(t->addr) != t->last) { t->addr = 0; continue; }  /* the game rewrote the entry (page change) */
        t->last = t->base + t->side * (t->axis ? dy : dx);
        memcpy((void *)(uintptr_t)t->addr, &t->last, 4);
    }
}

static int ws_dy(void);
static int ws_ui_dx(void);
static void en_resync(void);
static int g_bpush, g_blower, g_blarge;  /* (defined below) */
static int battle_push(void);
static int anch_scene(void);
static int ws_bdy(void);
static int g_drawer_clip;  /* the battle drawer's draw is clipped to the 16:9 box (0x385418 .. 0x385424) */
static void layout_sync(int dx) {
    static int last_dy;
    int dy = ws_dy();
    cmdlay_save(rt_save_compact());  /* step 6c: latched with the save scene's row widgets (ctrlui_hooks.c) */
    cmdlay_cfgbody();
    cmdlay_name();
    cmdlay_jobpop();
    /* a resize / Picture size change (ui dx, dy or the full margin): items, widget table, enemy rows; the docked battle lists are rebuilt
     * (Fable 2.4: before, only an exact-match item resync ran, on a ui dx or a dy-only change) */
    static int last_dx = -1, last_fdx, last_bdy, last_bl = -1;
    int fdx = ws_dx(), bdy = ws_bdy(), bl = g_blower * 2 + g_blarge;
    /* W 12-20 (B: battle Position / Size live mid-battle): the battle block's drop and the two settings are compared too (Large changes
     * ws_bdy; Lower moves the controller look's band) */
    if (last_dx >= 0 && (dx != last_dx || dy != last_dy || fdx != last_fdx || bdy != last_bdy || (last_bl >= 0 && bl != last_bl))) {
        anchor_resync(dx, dy); widget_resync(dx, dy); en_resync(); ctrlui_battle_relayout();
    }
    last_dx = dx; last_dy = dy; last_fdx = fdx; last_bdy = bdy; last_bl = bl;
    cmdlay_sync(dx, ctrlui_active());
    cmdlay_itempills(dy);
}
static void member_scope(int on) { cmdlay_member_scope(on); }
static void layout_scope(int on) { cmdlay_scope(on, ws_ui_dx()); }

/* Every frame is a wide frame (menus, title, dialogs, battle: B26's canvas, applied in gl1 instead of by overriding
 * MainScene::SetViewPort / Set2DModeMatrix: same picture, the game's stored viewport and touch numbers stay the old
 * 4:3 box). Virtual x 0..640 is where it was; the clip rectangle of the game's draws reaches the side margins
 * (gl1_set_canvas), the full-screen fills reach them (FillRect hook), the pillar art is dropped (SetFixViewPort). */
void rt_enhance_frame_begin(void) {
    /* W 12-20 (B): F1 battle Position / Size are latched at BattleSceneInit; a change made in the settings menu during a battle is taken
     * over here (the draw-only frame behind the menu, then every frame after), and layout_sync moves the battle windows */
    if (anch_scene() == 4 && (g_blower != g_bui_lower || g_blarge != g_bui_large)) { g_blower = g_bui_lower; g_blarge = g_bui_large; }
    /* M 12-23: so does the touch panel's lift when the look changes in a battle (Controller look Auto: a touch, then a button) */
    if (anch_scene() == 4) g_bpush = battle_push();
    if (pixpack_refresh_wanted()) pixpack_refresh(gl1_tex_has_alt, gl1_tex_pack_alt_for, gl1_tex_drop_alt);  /* Pixel mode turned on: the images already loaded */
    g_ws_frame = 0; g_wide_now = 0; g_ws_fx = 0; g_ws_fy = 0; g_ws_frame_h = 0; g_wide_now_y = 0;
    if (gl1_pixel_frame()) enh_recompute();  /* a Picture size change that waited for the field message (owner 42) */
    if (!g_enh_on) { layout_sync(0); return; }
    int dw, dh;
    gl1_window_size(&dw, &dh);
    ws_axes_t r = ws_axes(g_ws_aspect, dw, dh);
    if (r.fy > 0) {  /* order B: narrower than 5:3, the clip rectangle reaches the top / bottom margins */
        g_ws_fy = r.fy;
        gl1_set_canvas_y(g_ws_fy / 384.0f);
    }
    if (r.w <= 640) { layout_sync(0); return; }
    g_ws_frame = r.w;
    g_ws_fx = r.fx;
    gl1_set_canvas(g_ws_fx / 640.0f);
    layout_sync(ws_ui_dx());
}

int rt_ws_width(void) { return g_ws_frame ? g_ws_frame : 640; }
int rt_ws_full_dx(void) { return ws_dx(); }  /* uncapped (padui.c full_mx) */
int rt_ws_dx(void) { return ws_ui_dx(); }  /* the UI margin each side of the 640 box (0 = 4:3; capped at 16:9), for the controller-UI hooks */
static int ws_dy(void) { return ws_margin(g_ws_fy, 384.0f); }
int rt_ws_dy(void) { return ws_dy(); }
/* the battle window block's drop: order B's dy, minus PANEL_LIFT in the touch look (owner 12-18: the game's own touch panel sits ON the bottom
 * edge, its frame cut; lifted so the frame shows). Every battle-UI move uses it (the block's translate, its list items, the target panes, the
 * back rect, padui / ctrlui). F1 "Lower" (g_blower) moves the controller look's band down instead (ctrlui_hooks.c band_up): the touch panel has
 * no room below it. Both set at BattleSceneInit and taken over in the battle when they change (rt_enhance_frame_begin). */
enum { PANEL_LIFT = 6 };
static int g_bpush, g_blower, g_blarge;
static int battle_push(void) { return g_enh_on && !ctrlui_active() ? -PANEL_LIFT : 0; }
int rt_bui_lower(void) { return g_blower; }
/* F1 "Battle window size: Large" (owner 12-18, g_blarge fixed at BattleSceneInit): with pixel scaling the battle UI is drawn in the game's own
 * fit box (Fit's size, gl1_set_fitbox around BattleDraw's UI spans) and laid out with Fit's margins; the battlefield keeps the whole scale.
 * Taps on that UI reach the game unconverted (host game.c, gl1_fitbox_hit) */
static int ws_ui_dx(void);
/* owner 12-18 ("add a margin"): Large's box keeps PANEL_LIFT units free around the battle UI on every side (wsaxis.h ws_large_f) */
static float large_f(void) {
    int dw = 0, dh = 0;
    gl1_window_size(&dw, &dh);
    return ws_large_f(dw, dh, ws_ui_dx(), ws_fit_dy(dw, dh), PANEL_LIFT);
}
/* Large only where it is larger than the whole scale (a 5:4 window: Fit's size = k, the margin would make it smaller: Standard) */
static int large_on(void) {
    if (!g_blarge || anch_scene() != 4) return 0;
    int dw = 0, dh = 0;
    gl1_window_size(&dw, &dh);
    return ws_large_beats(dw, dh, ws_pixel_k(dw, dh), large_f());
}
float rt_bui_large_f(void);
int rt_bui_large(void) { return rt_bui_large_f() > 0.0f; }  /* battle Large, or dialog Large while a message is up (W 12-19: padui's taps on a Large Yes / No missed) */
static int dlg_large_on(void);
static float dlg_large_f(void);
static int g_dlg_fb_frame = -100;  /* the last frame a message / Yes-No list was drawn in the fit box (dialog Large) */
/* the host's / padui's tap mapping: battle Large, or dialog Large while a message is up (M 12-18: not on the title menu) */
float rt_bui_large_f(void) { return large_on() ? large_f() : dlg_large_on() && g_hook_frame - g_dlg_fb_frame <= 2 ? dlg_large_f() : 0.0f; }
static void fitbox_on(void) { gl1_set_fitbox_scale(large_f()); gl1_set_fitbox(1); }
static int ws_bdy(void) {  /* the battle scene (4), or building it */
    int dy = ws_dy();
    if (large_on()) { int dw = 0, dh = 0; gl1_window_size(&dw, &dh); dy = ws_fit_dy(dw, dh); }
    return dy + (g_bpush && anch_scene() == 4 ? g_bpush : 0);
}
int rt_ws_bdy(void) { return ws_bdy(); }
/* owner 12-11 (16:9 cap): UI anchoring (panes, command lists, pills, HUD, world-map panes) uses at most the margin of a centred 16:9 box of the
 * current canvas height; pictures, backgrounds and fills keep ws_dx() and fill the screen. Equal to ws_dx() at 16:9 and narrower. */
static int anch_scene(void);
/* owner 12-18 (ORCH): Compact (Fit's layout) is for the BATTLE windows only, while a battle is shown or built; everything else keeps v0.6.1's box */
static int ws_ui_dx_battle(void);
static int ws_ui_dx(void) {
    float fy = g_ws_fy > 0.0f ? g_ws_fy : 384.0f;
    if (anch_scene() != 4) return ws_ui_margin_canvas(ws_dx(), fy);
    return ws_ui_dx_battle();
}
static int ws_ui_dx_battle(void) {  /* the battle windows' anchoring margin (the touch command column's shift), also before the scene is 4 */
    float fy = g_ws_fy > 0.0f ? g_ws_fy : 384.0f;
    int dw = 0, dh = 0;
    gl1_window_size(&dw, &dh);
    int pk = ws_pixel_k(dw, dh);  /* B FULLWIDTH-FIT: Full = the whole canvas margin at any Picture size; Large (in use with pixel scaling): Fit's layout */
    return ws_win_dx(g_bui_full, ws_large_in_use(g_blarge, dw, dh, pk, ws_dx(), g_ws_fx, fy, PANEL_LIFT), ws_dx(), g_ws_fx, fy, ws_side_inset_u(dw, dh, pk));
}
int rt_ws_ui_dx(void) { return ws_ui_dx(); }
int rt_ws_capped(void) { return ws_dx() > ws_ui_dx(); }  /* order B: the margin above and below the 384 box (0 = 5:3 and wider, or off) */

static void set_wide(float f) {
    g_wide_now = f;
    gl1_set_wide(f);
}
static void set_wide_y(float f) {
    g_wide_now_y = f;
    gl1_set_wide_y(f);
}

/* a nested guest call from inside a hook: the hooked function's arguments must survive it */
static void call_saved(ctx_t *c, uint64_t fn, int n, const uint64_t *args) {
    uint64_t x[32], sp = c->sp;
    vreg_t v[32];
    memcpy(x, c->x, sizeof x);
    memcpy(v, c->v, sizeof v);
    guest_call(c, fn, n, args);
    memcpy(c->x, x, sizeof x);
    memcpy(c->v, v, sizeof v);
    c->sp = sp;
}

/* run the hooked function's own body (the entry hook sees `inside` and lets it through) */
static void call_body(ctx_t *c, uint64_t off, int *inside) {
    *inside = 1;
    uint64_t lr = c->x[30];
    call_indirect(c, IMG(off));
    c->x[30] = lr;
    *inside = 0;
}


/* the margin on each side of the 640 box in this frame (0 = not wide); the same rounding as the FillRect hook */
static int ws_dx(void) { return g_ws_frame && g_ws_fx > 640.0f ? (int)ceilf((g_ws_fx - 640.0f) * 0.5f) : 0; }

/* gen 14 step 3 (battle): set while BattleSceneDraw runs / while the pane widgets are being built */
static int g_ui_dy_add;  /* order B: inside StartBattleMenuSkill / StartBattleMenuEquipChange (their lists move down by dy, x stays) */
static int g_ui_pushed;  /* order B: BattleDraw's window block runs through a translate by dy (the dy pushed; 0 = none) */
int rt_ui_pushed(void) { return g_ui_pushed; }
static int g_in_battle, g_pane_add, g_tgt_add;  /* g_tgt_add: inside InitTargetCursor (touch mode only): right items +dx, left items -dx */
int g_band_nobleed;
/* owner 12-14 (frame only, controller look): the battle bottom message box keeps its frame on the 16:9 box (the DrawWindow bleed) but its fill
 * stops at the frame (no FillRect edge bleed) on wider screens: set around BottomMsgDraw (0x38540c .. 0x385418) */
static int g_bmsg_nofill;  /* controller-UI battle band (ctrlui_hooks.c): the DrawWindow being drawn is a band slot, no bleed to the edges */
/* gen 14 step 4: groups anchored to the right edge by AddItem (world-map right panel, field menu buttons) */
static int g_grp_add, g_field_add, g_in_money;  /* g_in_money: DrawMoneyWindow runs (its window is moved by hand: no edge bleed) */
static int g_raw_fill;  /* a FillRect of our own: no edge rule */

/* FillRect(gfx, x, y, w, h, c0..c3) (0x372d44) in one flat colour (ToRGBA order, i.e. 0xRRGGBBAA), registers saved around it */
static void fill4(ctx_t *c, uint64_t gfx, int x, int y, int w, int h, uint32_t c0, uint32_t c1, uint32_t c2, uint32_t c3);
static void fill_flat(ctx_t *c, uint64_t gfx, int x, int y, int w, int h, uint32_t col) { fill4(c, gfx, x, y, w, h, col, col, col, col); }
/* FillRect(gfx, x, y, w, h, c0, c1, c2, c3): corner colours (0xRRGGBBAA as ToRGBA) */
static void fill4(ctx_t *c, uint64_t gfx, int x, int y, int w, int h, uint32_t c0, uint32_t c1, uint32_t c2, uint32_t c3) {
    uint64_t sx[32], sp = c->sp;
    vreg_t v[32];
    memcpy(sx, c->x, sizeof sx);
    memcpy(v, c->v, sizeof v);
    c->sp = sp - 32;
    wr64(c->sp, c3);  /* the 9th argument (colour 3) */
    uint64_t a[8] = {gfx, (uint32_t)x, (uint32_t)y, (uint32_t)w, (uint32_t)h, c0, c1, c2};
    g_raw_fill = 1;
    guest_call(c, IMG(0x372d44), 8, a);
    g_raw_fill = 0;
    memcpy(c->x, sx, sizeof sx);
    memcpy(c->v, v, sizeof v);
    c->sp = sp;
}

/* owner 12-19 (v30 Menu-styles, i-mode thin / thick): DrawWindow's window fill as eight flat bands (Bands.csv) instead of its two gradient
 * halves. Each half (top: y + 1 .. y + h/2 - 1, bottom: .. y + h - 1) draws the bands that fall inside it; every band goes through the
 * FillRect hook again (its edge rules apply as to the gradient). 1.1.3: enhance113.c hk_fill8 */
static int g_dw_y, g_dw_h;
static int menu_bands_fill(ctx_t *c) {
    static int in_bands;  /* the nested FillRect keeps DrawWindow's return address (x30): it must not split again */
    const uint32_t *b = in_bands ? NULL : pixpack_menu_bands();
    if (!b) return 0;
    int32_t x = (int32_t)c->x[1], y = (int32_t)c->x[2], w = (int32_t)c->x[3], h = (int32_t)c->x[4];
    uint32_t a = (uint32_t)c->x[5] & 0xff;
    int y0 = g_dw_y + 1, y1 = g_dw_y + g_dw_h - 1;
    if (y1 <= y0) return 0;
    uint64_t gfx = c->x[0], sx[32], sp = c->sp;
    vreg_t v[32];
    memcpy(sx, c->x, sizeof sx);
    memcpy(v, c->v, sizeof v);
    for (int i = 0; i < 8; i++) {
        int t = y0 + (y1 - y0) * i / 8, e = y0 + (y1 - y0) * (i + 1) / 8;
        if (t < y) t = y;
        if (e > y + h) e = y + h;
        if (e <= t) continue;
        uint32_t col = b[i] | a;
        c->sp = sp - 32;
        wr64(c->sp, col);
        uint64_t args[8] = {gfx, (uint32_t)x, (uint32_t)t, (uint32_t)w, (uint32_t)(e - t), col, col, col};
        in_bands = 1;
        guest_call(c, IMG(0x372d44), 8, args);
        in_bands = 0;
        memcpy(c->x, sx, sizeof sx);
        memcpy(c->v, v, sizeof v);
        c->sp = sp;
    }
    return 1;
}

/* what DrawBtlBg does after its picture (owner 01-01: it was lost where we draw the picture ourselves, wide windows and Pixel Mode): the two effects of the
 * background (battle +0x28, +0x30; the scripts' command 54) and its flash or fade (+0x50; command 24: the dark field while Ramuh strikes) */
static void btlbg_rest(ctx_t *c, uint64_t battle, uint64_t gfx) {
    for (int o = 0x28; o <= 0x30; o += 8) {
        uint64_t e[3] = {rd64(battle + o), gfx, 0};
        if (e[0]) guest_call(c, IMG(0x36cd44), 3, e);  /* MtxEfcCtrl::Draw */
    }
    uint64_t a[7] = {battle, gfx, battle + 0x50, 0, 0, 640, 384};
    guest_call(c, IMG(0x387204), 7, a);  /* ScreenEffectDraw */
}

/* DrawImageEx(gfx, tex, x, y, w, h, u, v, uw, vh, flag, colour, mode) with the registers saved around it */
static void draw_image_ex(ctx_t *c, uint64_t gfx, uint64_t tex, const float f[8], int flag, uint32_t col, int mode);
/* Pixel mode phase 2 (W, 12-18): the battle background's pack picture (host: 1024 x 512 at 1x, see PIXBG_* in wsaxis.h) drawn at exactly 2x
 * over the whole canvas: the picture where the i-mode game had it (screen = 2 x i-mode + (12, -72), B128: the enemy places of both games),
 * plain floor below it, the picture's bottom rows (its dark edge) at the canvas bottom. The intro zoom, tint and shake as the game's. */
static void pixel_btlbg(ctx_t *c, uint64_t gfx, uint64_t tex, float sc, float shx, float shy, uint32_t col, int dx, int dy) {
    float f[9][8];
    int flag[9] = {0}, iw = 0, ih = 0;
    const int lay = gl1_tex_pack_layout((uint32_t)rd32(tex + 4), &iw, &ih);  /* 0.9.3: a painted picture, the player's own shape (wsaxis.h) */
    const int n = lay == PIXBG_OWN && iw > 0 && ih > 0 ? pixbg_quads_own(iw, ih, sc, shx, shy, dx, dy, f, flag) : lay == PIXBG_WHOLE ? pixbg_quads_whole(sc, shx, shy, dx, dy, f)
                                                                                                                 : pixbg_quads(sc, shx, shy, dx, dy, f);
    for (int i = 0; i < n; i++) draw_image_ex(c, gfx, tex, f[i], flag[i], col, 9);
}
static void draw_image_ex(ctx_t *c, uint64_t gfx, uint64_t tex, const float f[8], int flag, uint32_t col, int mode) {
    uint64_t x[32], sp = c->sp;
    vreg_t v[32];
    memcpy(x, c->x, sizeof x);
    memcpy(v, c->v, sizeof v);
    c->x[0] = gfx; c->x[1] = tex; c->x[2] = (uint32_t)flag; c->x[3] = col; c->x[4] = (uint32_t)mode;
    for (int i = 0; i < 8; i++) { c->v[i].d[0] = 0; c->v[i].d[1] = 0; c->v[i].f[0] = f[i]; }
    call_indirect(c, IMG(0x373aa4));
    memcpy(c->x, x, sizeof x);
    memcpy(c->v, v, sizeof v);
    c->sp = sp;
}

/* MtxGraphics3D::PushMatrix 0x37162c / Translate 0x371740 (gfx, x, y, z) / PopMatrix 0x371688 with the registers saved around them */
static void gfx_matrix_gy(ctx_t *c, uint64_t gfx, int op, float tx, float ty) {
    uint64_t x[32], sp = c->sp;
    vreg_t v[32];
    memcpy(x, c->x, sizeof x);
    memcpy(v, c->v, sizeof v);
    c->x[0] = gfx;
    for (int i = 0; i < 3; i++) { c->v[i].d[0] = 0; c->v[i].d[1] = 0; }
    c->v[0].f[0] = tx;
    c->v[1].f[0] = ty;
    call_indirect(c, IMG(op == 0 ? 0x37162c : op == 1 ? 0x371740 : 0x371688));
    memcpy(c->x, x, sizeof x);
    memcpy(c->v, v, sizeof v);
    c->sp = sp;
}
static void gfx_matrix_g(ctx_t *c, uint64_t gfx, int op, float tx) { gfx_matrix_gy(c, gfx, op, tx, 0); }
static void gfx_matrix(ctx_t *c, int op, float tx) { gfx_matrix_g(c, c->x[19], op, tx); }
void rt_gfx_matrix(ctx_t *c, uint64_t gfx, int op, float tx) { gfx_matrix_g(c, gfx, op, tx); }  /* controller-UI battle band (ctrlui_hooks.c) */
void rt_gfx_translate(ctx_t *c, uint64_t gfx, float tx, float ty) { gfx_matrix_gy(c, gfx, 1, tx, ty); }
void rt_gfx_scale(ctx_t *c, uint64_t gfx, float sx, float sy) {  /* MtxGraphics3D::Scale 0x3717c4 (gfx, sx, sy, sz = 1) (finding 22b) */
    uint64_t x[32], sp = c->sp;
    vreg_t v[32];
    memcpy(x, c->x, sizeof x);
    memcpy(v, c->v, sizeof v);
    c->x[0] = gfx;
    for (int i = 0; i < 4; i++) { c->v[i].d[0] = 0; c->v[i].d[1] = 0; }
    c->v[0].f[0] = sx; c->v[1].f[0] = sy; c->v[2].f[0] = 1.0f; c->v[3].f[0] = 1.0f;
    call_indirect(c, IMG(0x3717c4));
    memcpy(c->x, x, sizeof x);
    memcpy(c->v, v, sizeof v);
    c->sp = sp;
}

/* MtxGraphics3D::Scale 0x3717c4 (gfx, sx, sy, sz, w) with the registers saved around it */
#define EN_EXTRA 40  /* owner 12-08: 16:9 moved too little with s = dx; k = dx + 40, still clamped by the formation's left edge */
/* Widescreen battle: the enemies move left by s (B37). s for a full margin dx0 from the formation rows (this+0x6cec / 0x6cf0): the leftmost
 * row (a visible one first) to dx0 - 8 from the left edge, at most dx0 + EN_EXTRA, never right. A back attack too (owner 12-21, B's
 * BACKATTACK-B.md fix A): the game draws it mirrored about x = 245 (draw only), so the same field shift puts the enemies s further RIGHT,
 * away from the party at the left (they stood close together at 16:9); s = 0 at 4:3 */
static int en_s;
int ctrlui_back_k(void);
static void en_resync(void);
static int en_shift_for(uint64_t b, int dx0) {
    int s = 0;
    if (dx0 > 0) {
        int n = rd32(b + 0x6cec), lf = 1 << 30, lv = 1 << 30;
        for (int i = 0; i < n && i < 8; i++) {
            uint64_t r = b + 0x6cf0 + (uint64_t)i * 16;
            int id = rd32(r), x = rd32(r + 4), fl = rd32(r + 12);
            if (!id) continue;
            if (id == 48 || id == 94 || (id >= 294 && id <= 298) || id == 401 || id == 426 || id == 434 || id == 464 || id == 558 || id == 559 || id == 579 || id == 627) x -= 8;
            if (x < lf) lf = x;
            if (!(fl & 1) && x < lv) lv = x;
        }
        int L = lv < (1 << 30) ? lv : lf;
        if (L < (1 << 30)) { s = L + dx0 - 8; if (s > dx0 + EN_EXTRA) s = dx0 + EN_EXTRA; if (s < 0) s = 0; }
        if (rd32(b + 0x7de8) & 4) {
            if (ctrlui_active()) s += ctrlui_back_k();  /* owner 12-21: + the party's k of a normal battle (the party keeps its place) */
            else if (s > ws_ui_dx_battle()) s = ws_ui_dx_battle() > 0 ? ws_ui_dx_battle() : 0;
            /* M 12-21 (RP5, Pixel-perfect 1920x1080: s 200, the goblins under the touch command column): the touch look's column moves right
             * by the battle windows' margin only; the enemies at most as far, so every formation stays as clear of it as in the game's own
             * layout (the mirror puts them right of the party) */
        }
    }
    return s;
}
int ctrlui_back_k(void);
void ws_enemy_resync(void) { en_resync(); }  /* a look flip mid-battle (ctrlui_hooks.c): a back attack's k follows the look */
/* Fable 2.4: the battle whose enemy slots got the shift (slots BattleClass +0x1a8 + i * 0x840, enemy flag +0x14, base x +0x63c), the shift
 * applied and each slot's x as written; a resize moves the live enemy slots by the difference (a slot whose x is no longer the one written
 * is left alone: battle over or reused), and the action scripts take the new shift (en_s) */
static uint64_t g_en_b;
#define EN_SLOTS 13  /* BattleClass::InitBtlAct: 13 BTLACT slots (5 party + 8 enemies); the formation rows follow at +0x6cec (Fable R.4) */
static int g_en_applied, g_en_x[EN_SLOTS], g_en_scene;
static void en_resync(void) {
    if (!g_en_b) return;
    if (anch_scene() != g_en_scene) { g_en_b = 0; return; }  /* Fable R.3: only in the battle that shifted them (slots stay set after it) */
    int s = en_shift_for(g_en_b, ws_dx()), d = s - g_en_applied, n = 0;
    if (!d) return;
    for (int i = 0; i < EN_SLOTS; i++) {
        uint64_t b = g_en_b + 0x1a8 + (uint64_t)i * 0x840;
        if (rd32(b + 0x14) != 1 || rd32(b + 0x63c) != g_en_x[i]) continue;
        g_en_x[i] -= d;
        wr32(b + 0x63c, g_en_x[i]);
        /* the drawn position: the slot's work object (+0x648) keeps (x, y) float pairs at +0x1c, +0x28 and +0xb8 (found by probe: all equal
         * to the base x / y while the enemy is idle; 1.1.3's twin is +0x5f8 with +0x10 / +0x1c / +0x98); they move by the same amount */
        uint64_t w = rd64(b + 0x648);
        if (w) { static const uint32_t xo[3] = {0x1c, 0x28, 0xb8}; for (int k = 0; k < 3; k++) wrf(w + xo[k], rdf(w + xo[k]) - (float)d); }
        n++;
    }
    if (!n) { g_en_b = 0; return; }
    g_en_applied = en_s = s;
    if (g_enh_log) rt_log("enh: enemy resync s %d (%+d), %d slots\n", s, -d, n);
}

/* MtxGraphics3D::SetScissor 0x370fa8 (gfx, x, y, w, h: canvas units) / ResetScissor 0x3710cc, registers saved around them */
static void gfx_scissor(ctx_t *c, uint64_t gfx, int on, int x, int y, int w, int h) {
    uint64_t r[32], sp = c->sp;
    vreg_t v[32];
    memcpy(r, c->x, sizeof r);
    memcpy(v, c->v, sizeof v);
    c->x[0] = gfx; c->x[1] = (uint32_t)x; c->x[2] = (uint32_t)y; c->x[3] = (uint32_t)w; c->x[4] = (uint32_t)h;
    call_indirect(c, IMG(on ? 0x370fa8 : 0x3710cc));
    memcpy(c->x, r, sizeof r);
    memcpy(c->v, v, sizeof v);
    c->sp = sp;
}
static void gfx_scale(ctx_t *c, uint64_t gfx, float sx, float sy) {
    uint64_t x[32], sp = c->sp;
    vreg_t v[32];
    memcpy(x, c->x, sizeof x);
    memcpy(v, c->v, sizeof v);
    c->x[0] = gfx;
    for (int i = 0; i < 4; i++) { c->v[i].d[0] = 0; c->v[i].d[1] = 0; }
    c->v[0].f[0] = sx; c->v[1].f[0] = sy; c->v[2].f[0] = 1.0f; c->v[3].f[0] = 1.0f;
    call_indirect(c, IMG(0x3717c4));
    memcpy(c->x, x, sizeof x);
    memcpy(c->v, v, sizeof v);
    c->sp = sp;
}

/* the string's width with the game's own MtxGraphics3D width function (0 when unknown) */
int rt_str_width(ctx_t *c, uint64_t str) {
    uint64_t gc = game_class();
    uint64_t gfx = gc ? rd64(gc + 0x172f8) : 0;
    if (!gfx || !str) return 0;
    uint64_t a[2] = {gfx, str}, sx[32], sp = c->sp;
    vreg_t v[32];
    memcpy(sx, c->x, sizeof sx); memcpy(v, c->v, sizeof v);
    int w = (int)(int32_t)guest_call(c, IMG(0x3749c8), 2, a);
    memcpy(c->x, sx, sizeof sx); memcpy(c->v, v, sizeof v); c->sp = sp;
    return w > 0 && w < 2000 ? w : 0;
}

/* instruction-level hooks (generator ENHANCE_PRE): registers may be edited before the instruction runs */
/* Wide message text (v0.1.2, BACKLOG #1; docs/TEXTWRAP.md). The battle bottom message box (0, 275, 640, 109) bleeds to the capped wide
 * edges (DrawWindow, ws_ui_dx); its text is hand-broken for the 4:3 box and laid out with width -1. With a wide box, StartBottomMessage gets
 * a reflowed copy (textwrap.c) and a real width, and the lines are drawn from the box's left edge. Widescreen off: nothing changes. */
enum { BM_MARGIN = 40, BM_RIGHT = 70 };  /* text from box left + 40 to the arrow's left (580 + dx) - 10; the arrow keeps 60 from the box's right */
static int g_bm_dx = -1;  /* the dx the open message was laid out for; -1 = laid out as the original (draws at x 120) */
static int bm_wide_on(void) {
    static int off = -1;  /* TEST FFD_NO_WIDETEXT=1: the original layout (before / after shots) */
    if (off < 0) off = test_getenv("FFD_NO_WIDETEXT") != NULL;
    return !off && ws_ui_dx() > 0;
}

/* a longer copy of a message line from the game's _MALLOC (0x376514; the memory list StartBottomMessage chose is still set) and the old
 * line to _FREE (0x376508): the game frees its lines with _FREE */
static uint64_t bm_malloc(ctx_t *c, uint64_t n) { ctx_t saved = *c; uint64_t p = guest_call(c, IMG(0x376514), 1, &n); *c = saved; return p; }
static void bm_free(ctx_t *c, uint64_t p) { ctx_t saved = *c; guest_call(c, IMG(0x376508), 1, &p); *c = saved; }
static char *bm_grow(char *old, size_t size, void *ud) {
    ctx_t *c = ud, saved = *c;
    uint64_t a = (uint64_t)size;
    char *p = (char *)(uintptr_t)guest_call(c, IMG(0x376514), 1, &a);
    if (p) {
        memcpy(p, old, strlen(old) + 1);
        uint64_t o = (uint64_t)(uintptr_t)old;
        guest_call(c, IMG(0x376508), 1, &o);
    }
    *c = saved;
    return p;
}

/* Field / town / event dialogue (owner 12-13 "it all should match", BACKLOG #1): with a wide box the message window (80, 480) becomes the battle
 * box's width (-dx .. 640 + dx), the text wraps to it in every language (ja / ko had no width), reflowed and CJK line starts fixed, the name box,
 * the text and the arrow move with it. The dx is latched when SetMessage lays the text out (g_fm_dx; -1 = the original layout). */
enum { FM_MARGIN = 42 };  /* the original text x 122 - box x 80 */
static unsigned char g_fm_pad[64];  /* the original text's blank runs: page pads (tw_blank_runs) */
static int g_fm_npad;
static char *g_fm_tb;
static char *g_fm_test_name;  /* TEST FFD_TEST_FMSG_FILE "@Name" */  /* the 1 KiB typing buffer (0x3c5680) */
#define FM_CUI_IN 26  /* #16: 42 - 16, the controller look's text inset change */
/* owner 12-18, F1 Display "Dialog windows": Compact (default) = Fit's width (the battle Compact margin), Full = to the screen edges (v0.6.1);
 * Large keeps Fit's layout (drawn in the fit box). Equal at Fit up to 16:9. */
static int fm_ui_dx(void) {
    float fy = g_ws_fy > 0.0f ? g_ws_fy : 384.0f;
    int dw = 0, dh = 0;
    gl1_window_size(&dw, &dh);
    int pk = ws_pixel_k(dw, dh);  /* (ws_ui_dx: B FULLWIDTH-FIT) */
    return ws_win_dx(g_dlg_full, ws_large_in_use(g_dlg_large, dw, dh, pk, ws_dx(), g_ws_fx, fy, 0), ws_dx(), g_ws_fx, fy, ws_side_inset_u(dw, dh, pk));
}
/* Large (owner 12-18, as the battle rows): the message window and the Yes / No list drawn in Fit's box with the 6-unit margin, where that is
 * larger than the whole scale; Lower: a bottom message (FieldClass +0x368 = 1: y 292) moves down to 6 units above the screen's bottom edge */
static float dlg_large_f(void) {
    int dw = 0, dh = 0;
    gl1_window_size(&dw, &dh);
    float fy = g_ws_fy > 0.0f ? g_ws_fy : 384.0f;
    return ws_large_f(dw, dh, ws_ui_margin(ws_dx(), g_ws_fx, fy), ws_fit_dy(dw, dh), 0);
}
static int dlg_large_on(void) {
    if (!(g_fm_large >= 0 ? g_fm_large : g_dlg_large) || anch_scene() == 4) return 0;
    int dw = 0, dh = 0;
    gl1_window_size(&dw, &dh);
    return ws_large_beats(dw, dh, ws_pixel_k(dw, dh), dlg_large_f());
}
static int g_fm_bottom = 382;  /* the message window's bottom (y + h of its DrawWindow, latched each draw) */
/* Lower (M 12-18: the window was cut by the screen edge): the window's bottom 6 units above the screen's bottom edge, in window pixels with
 * the scale in use; never higher than Standard (wsaxis.h) */
static int fm_lower(void) {
    if (!g_dlg_lower) return 0;
    int dw = 0, dh = 0;
    gl1_window_size(&dw, &dh);
    return ws_fm_lower_by(dw, dh, ws_pixel_k(dw, dh), dlg_large_on() ? dlg_large_f() : 0.0f, g_fm_bottom);  /* (wsaxis.h) */
}
/* the speaker's face in the window (dlgfaces.h; owner 12-25, layout A): latched per message like the box. With one, the text starts right of it, not 16 / 42
 * from the window's left and its lines are that much shorter, in the old 4:3 box too: there the message is wrapped by us as in the wide box (the
 * hand-made breaks are for 396 units). No face (the setting off, no pictures, a speaker without one): not one number changes. */
static int g_fm_face_on, g_fm_entry = -1, g_fm_wx;  /* (g_fm_face: above, with g_fm_src) */
static char g_fm_face_file[64];
static int fm_face_find(char *out, size_t n) {
    const char *t = test_getenv("FFD_TEST_FMSG_SPEAKER");  /* TEST: the speaker's name as the data has it ("<cha3>", "Cid"), for every message */
    return dlgfaces_file(g_fm_entry, t && *t ? t : NULL, out, n);
}
/* Settings > Interface > Dialog windows (talkbox.h has every number): the name as the first line in a window that is lower or higher. The game draws the name before
 * the window, so its own name box is left out for the time of DrawMessage (the byte +0x5b0 of the field, 0x3c51d4: "no name") and the name drawn here,
 * right after the window. Not wrapped by it: a changed name or height shows at the next draw. FieldClass: +0x368 where the message stands (1 = at
 * the bottom), +0x378 the name */
static talk_box_t g_fm_box = {TALK_TOP, TALK_H, 0, 0, 0, TALK_STEP, 0, TALK_TOP + 8, 77, 288, 0};  /* the message drawn last */
static int g_fm_ln;  /* the lines of it drawn so far */
static talk_box_t fm_box(uint64_t f) {
    const char *nm = (const char *)(uintptr_t)rd64(f + 0x378);
    return talk_box(&g_talk, nm && *nm && !rd8(f + 0x5b0), rd32(f + 0x368) == 1, ctrlui_active());
}
static int fm_yn_up(uint64_t f) { return rd32(f + 0x368) == 1 ? fm_lower() + fm_box(f).top - TALK_TOP : 0; }  /* a list above the message moves by this */
static int g_fm_low_now;  /* the Lower shift while DrawMessage runs: its text clip (0x3c548c) is in game units, outside the translate */
static int fm_shift(void) { return -(80 + g_fm_dx); }  /* old box left 80 -> new box left -dx */
/* #47 (owner 12-15, B99): the line width is the box's text area. The controller look draws the text 16 in from the box (#16) instead of 42, so
 * its lines wrap and align on the box width - 32 (latched per message with the look: g_fm_cui), every line 26 left; the classic look keeps
 * the game's 42 margins. Narrow box: 396 (+ 52). */
static int g_fm_cui;
/* its size and place (talkbox.h) are latched with the lines, which are wrapped beside it: fm_follow takes new ones with a new wrap. room: free screen left of the window */
typedef struct { int k, out; float room; } fm_fk_t;
static fm_fk_t g_fm_fk;
static talk_face_t fm_ff(int bottom) { return talk_face(g_fm_face ? g_fm_fk.k : 0, g_fm_fk.out, g_fm_fk.room, g_fm_dx < 0, bottom, g_fm_cui); }
static fm_fk_t fm_fk_now(int dx) {
    int dw = 0, dh = 0;
    float right, low;
    gl1_window_size(&dw, &dh);
    const int pk = ws_pixel_k(dw, dh);
    const float u = ws_fm_edges(dw, dh, pk, dlg_large_on() ? dlg_large_f() : 0.0f, dx >= 0 ? dx : -80, TALK_BOTTOM, &right, &low);
    return (fm_fk_t){g_talk.face, g_talk.outside, talk_room(dx < 0, pk, (float)dw - right - (float)g_ws_side_inset, u)};
}
static int fm_face_dw(void) { return fm_ff(1).text - (g_fm_cui ? FM_MARGIN - FM_CUI_IN : FM_MARGIN); }  /* the text's left edge moves by this (0 without a face) */
/* A face in the old 4:3 box (ORCH 12-26): the writers' own line breaks and pages are kept when they still fit: the game splits the message at
 * today's width and at the width beside the face; the same number of lines = its own split at the new width is used (g_fm_keep). Only a message
 * that would get more lines is wrapped by us as a whole, as in the wide box. */
static int g_fm_keep;
static int fm_ours(void) { return g_fm_dx >= 0 || (g_fm_face && !g_fm_keep); }  /* the message is wrapped by us (the wide box, or a face and lines too long for it) */
static int fm_wrap_w(void) { const talk_face_t t = fm_ff(1); return (g_fm_dx >= 0 ? 640 + 2 * g_fm_dx : 480) - t.text - t.right; }  /* the box without the text's margins, 42 each (16 in the controller look), a face's text further in */
/* #47: the game's wrap breaks between any two characters when the font is in a CJK mode (CalcWordEnd: font language 0 / 6 / 7 / 8), and
 * inside words with Latin text ("energ" / "y!"). English / French text (GameClass +0xc 1 / 2; Spanish runs as 1) is always split with the
 * font in its word mode: the font's language (MtxFont +0xa0) is set for the split (SetMessage's CalcStrLineCount .. CreateStrParseMessage)
 * and put back after it. Normally a no-op (the font already matches). */
static uint64_t g_fm_font;
static int32_t g_fm_font_lang;
static void fm_word_guard_end(void) { if (g_fm_font) { wr32(g_fm_font + 0xa0, g_fm_font_lang); g_fm_font = 0; } }
static void fm_word_guard(void) {
    fm_word_guard_end();
    uint64_t app = rd64(IMG(0x465268)), gc = app ? rd64(app) : 0, font = app ? rd64(app + 8) : 0;  /* g_myApplet: App, its font */
    if (!gc || !font) return;
    int gl = rd32(gc + 0xc), fl = rd32(font + 0xa0);
    /* Korean (ORCH 12-26: Korean readers expect whole words): its text has spaces, and the game's Korean font mode (8) breaks between any two
     * characters, so the split runs in the Latin mode (1: at spaces and after '-'). A Korean message is split by the game only where we give it a
     * width: the wide box; the old box has hand-made breaks and no width */
    const int want = gl == 5 ? 1 : gl;
    if ((gl == 1 || gl == 2 || gl == 5) && fl != want && (fl == 0 || (fl >= 6 && fl <= 8))) {
        g_fm_font = font; g_fm_font_lang = fl;
        wr32(font + 0xa0, want);
        if (gl != 5 || g_enh_log) rt_log("widetext: field message split in word mode (font language %d, text %d)\n", fl, gl);
    }
}
/* A message that is open follows Settings > Dialog windows at once (owner 12-23; before, a change started with the next message): its text
 * is wrapped again with the game's own functions, and the reader goes on where they were (tw_place). FieldClass: +0x340 state (1 typing, 2 next
 * page moves in, 3 waits for a key, 4 a Yes / No list is open, 5 closes by time), +0x344 the next one, +0x354 page, +0x358 its finished lines, +0x35c typed
 * characters, +0x36c lines, +0x370 their array. The text is kept from SetMessage (g_fm_src) */
static int g_fm_w0 = 396;  /* the game's own wrap width for it (396, -1 = ja / ko) */
static int g_yn_cui;       /* the look the Yes / No list was placed for */
static tw_font_t g_fm_ft;
static int fm_wrap_w(void);
static void fm_keep_find(ctx_t *c, const char *text) {  /* (the font at the message's size, the word guard on: as SetMessage's own count) */
    g_fm_keep = 0;
    if (g_fm_dx >= 0 || !g_fm_face || !text) return;
    uint64_t app = rd64(IMG(0x465268)), gc = app ? rd64(app) : 0, font = app ? rd64(app + 8) : 0;
    if (!gc || !font) return;
    const int w1 = fm_wrap_w(), w0 = g_fm_w0 == 396 ? 480 - 2 * (g_fm_cui ? FM_MARGIN - FM_CUI_IN : FM_MARGIN) : g_fm_w0;  /* today's: 396 (448 in the controller look), ja / ko -1 */
    ctx_t saved = *c;
    uint64_t a[4] = {gc, font, (uint64_t)(uintptr_t)text, (uint64_t)(uint32_t)w0};
    const int n0 = (int)(int32_t)guest_call(c, IMG(0x3ebf9c), 4, a);  /* GameClass::CalcStrLineCount */
    a[3] = (uint64_t)(uint32_t)w1;
    const int n1 = (int)(int32_t)guest_call(c, IMG(0x3ebf9c), 4, a);
    *c = saved;
    g_fm_keep = n0 > 0 && n0 == n1;
    if (g_enh_log) rt_log("fm: a face in the old box: %d lines today, %d beside the face: %s\n", n0, n1, g_fm_keep ? "the game's own breaks" : "wrapped by us");
}
static float fm_font_scale(void) { uint64_t app = rd64(IMG(0x465268)), font = app ? rd64(app + 8) : 0; float s = 0; if (font) memcpy(&s, (void *)(uintptr_t)(font + 0xe8), 4); return s; }
static int g_fm_append, g_fm_laid = -1, g_fm_laid_w;  /* the old page's lines come first (scrolled away) ; the dx and the width the lines are wrapped for */
static char g_fm_rbuf[4096];
static int g_yn_open;  /* a Yes / No list was opened for this message */
/* the lines after the game's split: line starts, blank page pads (only a fresh message). Returns the count; *slot may be a new array */
static int fm_lines_fix(ctx_t *c, uint64_t *slot, int n, int per, int fresh) {
    char **ln = (char **)(uintptr_t)*slot;
    if (!ln || n < 2 || n > 255) return n;
    tw_kinsoku(ln, n, bm_grow, c);
    if (!fresh || per < 1 || per > 8) return n;
    static int map[256];
    int m = tw_blank_pages(ln, n, per, g_fm_pad, g_fm_npad, map, 255), same = m == n;
    for (int j = 0; same && j < m; j++) same = map[j] == j;
    if (same || m < 1) return n;
    uint64_t na = bm_malloc(c, (uint64_t)m * 8);
    if (!na) return n;
    for (int j = 0; j < m; j++) {
        uint64_t v = map[j] >= 0 ? (uint64_t)(uintptr_t)ln[map[j]] : bm_malloc(c, 1);
        if (map[j] < 0 && !v) {  /* Fable N2: no NULL line (the draw strlen()s it): keep the game's lines, free what this made */
            for (int q = 0; q < j; q++) if (map[q] < 0) { uint64_t e; memcpy(&e, (void *)(uintptr_t)(na + 8u * (uint64_t)q), 8); bm_free(c, e); }
            bm_free(c, na);
            return n;
        }
        if (map[j] < 0) *(char *)(uintptr_t)v = 0;
        memcpy((void *)(uintptr_t)(na + 8u * (uint64_t)j), &v, 8);
    }
    static char used[256];
    memset(used, 0, sizeof used);
    for (int j = 0; j < m; j++) if (map[j] >= 0) used[map[j]] = 1;
    for (int k = 0; k < n; k++) if (ln[k] && !used[k]) bm_free(c, (uint64_t)(uintptr_t)ln[k]);  /* the dropped (blank) lines */
    bm_free(c, (uint64_t)(uintptr_t)ln);
    *slot = na;
    if (g_enh_log) rt_log("widetext: field message %d -> %d lines (blank page pads, %d per page)\n", n, m, per);
    return m;
}
/* A message that goes on from the open one: SetMessage moves its n lines up by a page (to make room for the page on screen) from the first line
 * on, so with more lines than a page it copies its own copies: lines lost, the others twice, and fm_relay frees those twice (1.1.3 ends there).
 * The texts a player can reach have at most 2 lines, in wide fonts too (B 12-23). Moved from the last line here; the array has the room */
static int fm_lines_up(uint64_t arr, int n, int per) {  /* 1 = done, SetMessage must not move them */
    if (!arr || per < 1 || n <= per) return 0;
    memmove((void *)(uintptr_t)(arr + 8u * (uint64_t)per), (void *)(uintptr_t)arr, (size_t)n * 8);
    if (g_enh_log) rt_log("widetext: a message goes on with %d lines, %d per page\n", n, per);
    return 1;
}
static void fm_lines_free(ctx_t *c, uint64_t arr, int n) {
    char **ln = (char **)(uintptr_t)arr;
    for (int k = 0; ln && k < n; k++) if (ln[k]) bm_free(c, (uint64_t)(uintptr_t)ln[k]);
    if (ln) bm_free(c, arr);
}
/* wrap the open message for the box g_fm_dx; 1 = done. keep: the old lines are left to the caller (a hidden Preview frame puts them back) */
static talktype_t g_tt = {.done = 1};  /* the text letter by letter (tt_draw, below) */
static int fm_relay(ctx_t *c, uint64_t f, int keep) {
    uint64_t app = rd64(IMG(0x465268)), gc = app ? rd64(app) : 0, font = app ? rd64(app + 8) : 0, gd = gc ? rd64(gc + 0x44c90) : 0, old = rd64(f + 0x370);
    int st = rd32(f + 0x340), nold = rd32(f + 0x36c), per = gd ? (int)*(uint8_t *)(uintptr_t)(gd + 0x70) : 0;
    if (!g_fm_src || !font || !old || nold < 1 || per < 1 || per > 8 || (st != 1 && (st < 3 || st > 5)) || rd32(f + 0x344) != st) return 0;  /* (a page moves: a few frames later) */
    ctx_t saved = *c;
    uint64_t la[2] = {app, 1}, big[3] = {font, 0x14, 0}, sml[3] = {font, 0x10, 0}, arr = 0;
    guest_call(c, IMG(0x3ad1f0), 2, la);  /* App::setMemoryListType(1), as SetMessage */
    guest_call(c, IMG(0x3701c0), 3, big);  /* MtxFont::SetSize */
    fm_word_guard();
    fm_keep_find(c, g_fm_src);
    const int narrow = !fm_ours();  /* the game's own text and breaks: the original box without a face, or with one that its lines fit beside */
    const char *t = !narrow && tw_reflow(g_fm_src, g_fm_rbuf, sizeof g_fm_rbuf) ? g_fm_rbuf : g_fm_src;
    if (!narrow) g_fm_npad = tw_blank_runs(g_fm_src, per, g_fm_pad, 64);
    uint64_t a[5] = {gc, font, (uint64_t)(uintptr_t)t, (uint64_t)(uint32_t)(narrow && !g_fm_face && g_fm_w0 != 396 ? g_fm_w0 : fm_wrap_w()), 0};
    int n = (int)(int32_t)guest_call(c, IMG(0x3ebf9c), 4, a);  /* GameClass::CalcStrLineCount */
    if (n > 0 && n <= 255 && (arr = bm_malloc(c, (uint64_t)n * 8)) != 0) {
        memset((void *)(uintptr_t)arr, 0, (size_t)n * 8);
        a[4] = arr;
        guest_call(c, IMG(0x3e95bc), 5, a);  /* GameClass::CreateStrParseMessage */
    }
    fm_word_guard_end();
    if (arr && !narrow) n = fm_lines_fix(c, &arr, n, per, 1);
    guest_call(c, IMG(0x3701c0), 3, sml);
    guest_call(c, IMG(0x3ad1f8), 1, la);  /* App::resetMemoryListType */
    *c = saved;
    if (!arr) return 0;
    int pg = rd32(f + 0x354), ln = st == 1 ? rd32(f + 0x358) : 0;
    tw_place((char *const *)(uintptr_t)old, g_fm_append ? per : 0, nold, (char *const *)(uintptr_t)arr, n, per, st != 1, g_yn_open && (pg + 1) * per >= nold, &pg, &ln);
    if (st == 5 && (pg + 1) * per < n) st = 3;  /* there is a page after this one now */
    if (!keep) { fm_lines_free(c, old, nold); g_fm_append = 0; g_fm_ft.scale = fm_font_scale(); g_fm_ft.gen = font_gen; }
    memcpy((void *)(uintptr_t)(f + 0x370), &arr, 8);
    wr32(f + 0x36c, n); wr32(f + 0x354, pg); wr32(f + 0x358, ln); wr32(f + 0x35c, 0); wr32(f + 0x340, st); wr32(f + 0x344, st);
    if (!keep) tt_whole(&g_tt, pg);  /* (nothing is typed twice) */
    g_fm_laid = g_fm_dx; g_fm_laid_w = fm_wrap_w();
    if (g_enh_log) rt_log("widetext: the open message wrapped again: %d -> %d lines, width %d, page %d, state %d\n", nold, n, fm_wrap_w(), pg, st);
    return 1;
}
/* a bottom message is on screen: its right and bottom edge in window pixels; returns a game unit in pixels, 0 = none */
static int g_msg_low;  /* the message drawn last is a bottom one */
float rt_msg_edges(int dw, int dh, float *right, float *bottom) {
    if (!rt_msg_shown() || !g_msg_low || dw <= 0 || dh <= 0) return 0.0f;
    return ws_fm_edges(dw, dh, ws_pixel_k(dw, dh), dlg_large_on() ? dlg_large_f() : 0.0f, g_fm_dx >= 0 ? g_fm_dx : -80, g_fm_bottom + fm_lower(), right, bottom);
}
int rt_msg_tight(void) { return rt_msg_shown() && g_yn_open && g_fm_box.tight; }  /* a list above the Low window: no room for the key hints */
/* before each draw of a message: the box of today's settings (not in a hidden Preview frame, which sets its own: rt_dlg_preview_box) */
static int fm_want(void) {  /* the box a message gets now: its dx, -1 = the original one (no wide view, or the TEST narrow box for before shots) */
    return bm_wide_on() && !(test_getenv("FFD_TEST_FIELD_NARROW") && atoi(test_getenv("FFD_TEST_FIELD_NARROW")) > 0) ? fm_ui_dx() : -1;
}
static void fm_follow(ctx_t *c, uint64_t f) {
    if (g_fm_prev) return;
    int want = fm_want(), was = g_fm_dx, cui = g_fm_cui, ww = 0, wh = 0, face = g_fm_face, face_was = g_fm_face, on = dlgfaces_on(), on_was = g_fm_face_on;
    char file[sizeof g_fm_face_file], file_was[sizeof g_fm_face_file];
    memcpy(file_was, g_fm_face_file, sizeof file_was);
    memcpy(file, g_fm_face_file, sizeof file);
    if (on != on_was) face = fm_face_find(file, sizeof file);  /* Talks > Portraits switched (or the pictures came or went) with the message open */
    gl1_window_size(&ww, &wh);
    const fm_fk_t fk = fm_fk_now(want), fk_was = g_fm_fk;
    const talk_face_t t0 = fm_ff(1), t1 = talk_face(face ? fk.k : 0, fk.out, fk.room, want < 0, 1, g_fm_cui);
    if (tw_font_due(&g_fm_ft, want != was || face != face_was || t0.text != t1.text || t0.right != t1.right, want >= 0 || face, fm_font_scale(), font_gen, font_reset_want, ww, wh)) {
        g_fm_dx = want; g_fm_cui = ctrlui_active(); g_fm_face = face; g_fm_face_on = on; g_fm_fk = fk; memcpy(g_fm_face_file, file, sizeof file);
        if (!fm_relay(c, f, 0)) { g_fm_dx = was; g_fm_cui = cui; g_fm_face = face_was; g_fm_face_on = on_was; g_fm_fk = fk_was; memcpy(g_fm_face_file, file_was, sizeof file); return; }
        g_fm_hold = 1;
    } else if (face == face_was && t0.text == t1.text && t0.right == t1.right) g_fm_face_on = on, g_fm_fk = fk;  /* (nothing to wrap: the speaker has no picture either way) */
    g_fm_large = g_dlg_large;
}
/* the open Yes / No list goes where it would open now (its x / y are its tap areas' too) */
static int fm_yn_off(int dx) { return dx >= 0 ? dx : g_yn_cui ? -80 : 0; }  /* the list's x against the old one (StartMessageSelect 0x3c4abc) */
static void fm_yn_follow(uint64_t f) {
    uint64_t l = g_yn_open && rd32(f + 0x340) != 0 ? rd64(f + 0xfc08) : 0;
    if (!l) return;
    int dx = fm_yn_off(g_fm_dx) - fm_yn_off(g_yn_dx), dy = fm_yn_up(f) - g_yn_low;
    float p[2];
    if (!dx && !dy) return;
    memcpy(p, (void *)(uintptr_t)(l + 0x28), 8);
    if (p[1] + (float)dy < 4) dy = p[1] > 4 ? (int)(4 - p[1]) : 0;  /* (a long list opened above the lower window: its first row stays on the screen) */
    if (!dx && !dy) return;
    p[0] += (float)dx; p[1] += (float)dy;
    memcpy((void *)(uintptr_t)(l + 0x28), p, 8);
    g_yn_dx = g_fm_dx;
    g_yn_low += dy;
}
static int fm_text_x(void) { return 80 + FM_MARGIN - (g_fm_cui ? FM_CUI_IN : 0) + fm_face_dw() + (g_fm_dx >= 0 ? fm_shift() : 0); }  /* where a left line starts */
/* the name in the window: the game's own DrawString at the lines' left edge, in the message's letters (size 0x14; the text sets its size and white itself
 * after this) */
static void fm_name_draw(ctx_t *c, uint64_t gfx, const char *name) {
    const uint64_t app = rd64(IMG(0x465268)), gc = app ? rd64(app) : 0, font = rd64(gfx + 0x4b0);
    if (!gc || !name) return;
    ctx_t saved = *c;
    uint64_t big[3] = {font, 0x14, 0}, sml[3] = {font, 0x10, 0}, col[3] = {gc, gfx, TALK_NAME_RGBA};
    uint64_t str[6] = {gc, gfx, (uint64_t)(uintptr_t)name, (uint64_t)(uint32_t)fm_text_x(), (uint64_t)(uint32_t)g_fm_box.name_y, 9};
    if (font) guest_call(c, IMG(0x3701c0), 3, big);  /* MtxFont::SetSize */
    guest_call(c, IMG(0x3dc458), 3, col);  /* GameClass::SetColor */
    guest_call(c, IMG(0x3e8948), 6, str);  /* GameClass::DrawString */
    if (font) guest_call(c, IMG(0x3701c0), 3, sml);
    *c = saved;
}
/* ---- the text of talks letter by letter (settings.ini message_text; talktype.h counts; 1.1.3: enhance113.c, from pull request 33). The message stays in the
 * game's state 3 (+0x340) with its page laid out; only the letters drawn are cut. MoveMessage looks at no key in that state while the state's step counter
 * (+0x360) is below 2 (0x3c4ecc, signed): it is set back at each drawing while letters come, so the page is held and nothing of the game is left out. A script
 * that closes the window (+0x344) still gets through. At once as before: questions (flag 8 of +0x34c: their list takes Confirm from the first step), pages
 * that turn or close by themselves (flag 1, +0x364) or take no key (no flag 4) */
enum { TT_HOLD = -8 };  /* steps in hand: several run between two pictures at fast forward. Small: if the hooks go off in the middle, the page is free after 10 */
static int g_tt_serial, g_tt_held, g_tt_cut = -1, g_tt_rest, g_tt_n;  /* the messages so far; the counter is ours; the letters this drawing shows (-1 = all) and those left for its next line; lines swapped */
static struct { uint64_t at, was; char s[1024]; } g_tt_line[8];
int rt_msg_typing(void) { return g_tt_cut >= 0 && rt_msg_shown(); }  /* savedpics.c: a picture of a message waits for its last letter */
static int tt_key_down(ctx_t *c) {  /* what the game itself asks in state 3: KeyTrigger(0x1f03fe), or a finger */
    const uint64_t gc = game_class();
    if (gc && (rd32(gc + 0x17548) & 0x1f03fe)) return 1;
    ctx_t saved = *c;
    const uint64_t t = guest_call(c, IMG(0x37ff24), 0, NULL);  /* GetTouchInfo */
    *c = saved;
    return t && rd8(t + 4) && rd8(t + 0x14);
}
/* once in each step of the field, from MoveMainProcess's own MenuWidget::Update (0x3b4738, padui.c rt_observe; no hook of its own): after MoveMessage (0x3b4540) and
 * before the game takes a finger's press away while a talk runs (ResetSystemMenuButtonState 0x3b4300, from 0x3b47c4: +0x14 = 0). At the drawing it was gone, and a
 * tap did nothing (M 12-31). Asked in every step, so fast forward loses none */
void rt_talk_step(ctx_t *c) {
    if (g_tt.done || !g_msg_typed) return;
    if (tt_press(&g_tt, tt_key_down(c)) && g_enh_log) rt_log("talk text: the page is whole by a press\n");
}
static void tt_draw(uint64_t f) {  /* DrawMessage: how much of the page to draw */
    const int st = (int)rd32(f + 0x340), fl = (int)rd32(f + 0x34c), page = (int)rd32(f + 0x354), was = g_tt.done, serial = g_tt.serial, pg = g_tt.page;
    const int64_t now = ff_eng_ref_ns() + rt_ff_offset_ns();
    g_tt_cut = -1;
    if (g_fm_prev) return;  /* a hidden Preview frame: all */
    if (st == 2) tt_idle(&g_tt, now);  /* (the old page scrolls out: whole) */
    if (st != 3) { g_tt_held = 0; return; }  /* (another state: the game began to count anew) */
    const uint64_t gc = game_class(), gd = gc ? rd64(gc + 0x44c90) : 0, arr = rd64(f + 0x370);
    if (!gd || !arr) return;
    const int first = page * rd8(gd + 0x70), cnt = (int)rd32(f + 0x36c);
    int n = 0;
    for (int i = first < 0 ? 0 : first; i < first + (int)rd32(f + 0x358) && i < cnt; i++) n += tt_letters((const char *)(uintptr_t)rd64(arr + 8 * (uint64_t)i));
    const int own = rd32(f + 0x364) == 0 && !(fl & 9) && (fl & 4);
    tt_see(&g_tt, g_tt_serial, page, n, own ? tt_rate(g_msg_typed) : 0, now);
    if (g_enh_log && !g_tt.done && (serial != g_tt.serial || pg != g_tt.page)) rt_log("talk text: page %d, %d letters, %d a second\n", page, n, tt_rate(g_msg_typed));
    else if (g_enh_log && g_tt.done && !was) rt_log("talk text: the page is whole by itself\n");
    g_tt_cut = tt_left(&g_tt);
    if (g_tt_cut >= 0 && rd32(f + 0x344) == 3) { wr32(f + 0x360, TT_HOLD); g_tt_held = 1; }
    else if (g_tt_held) { wr32(f + 0x360, rd8(gd + 0x6c)); g_tt_held = 0; }  /* all letters are out: a press goes on at once, no second wait */
}
static void tt_line(uint64_t arr, uint64_t off) {  /* before DrawMessageText loads the line's text (0x3c55a4), its width is measured: a cut copy in the game's list, for this drawing */
    const uint64_t s = rd64(arr + off);
    const int n = tt_letters((const char *)(uintptr_t)s), k = g_tt_n;
    if (s && k < 8 && tt_cut((const char *)(uintptr_t)s, g_tt_rest, g_tt_line[k].s, sizeof g_tt_line[k].s)) {
        const uint64_t p = (uint64_t)(uintptr_t)g_tt_line[k].s;
        g_tt_line[k].at = arr + off; g_tt_line[k].was = s;
        memcpy((void *)(uintptr_t)(arr + off), &p, 8);
        g_tt_n++;
    }
    g_tt_rest = g_tt_rest > n ? g_tt_rest - n : 0;
}
static void tt_back(void) {  /* the game's own lines again (it frees them) */
    while (g_tt_n > 0) { g_tt_n--; memcpy((void *)(uintptr_t)g_tt_line[g_tt_n].at, &g_tt_line[g_tt_n].was, 8); }
}
static int fm_hook(ctx_t *c, uint64_t addr) {
    if (addr == 0x3c471c) g_tt_serial++;  /* a new message (or more lines for the open one) */
    if (g_tt_cut >= 0) {
        if (addr == 0x3c5590) tt_line(rd64(c->x[20] + 0x370), c->x[28]);
        if (addr == 0x3c527c) { c->v[0].f[0] = -2000.0f; return 1; }  /* no arrow before the last letter */
    }
    switch (addr) {
    case 0x3c46a4: {  /* SetMessage: w22 = the width (396 or -1), x2 = x19 = the text */
        static char test[4096], *test_text;
        static int test_n = -1;  /* TEST FFD_TEST_FMSG_FILE=path: every field message shows that file's text; a first line "@Name" = the speaker */
        if (test_n < 0) {
            const char *f = test_getenv("FFD_TEST_FMSG_FILE");
            FILE *t = f && *f ? fopen(f, "rb") : NULL;
            test_n = t ? (int)fread(test, 1, sizeof test - 1, t) : 0;
            if (t) fclose(t);
            while (test_n > 0 && (test[test_n - 1] == '\n' || test[test_n - 1] == '\r')) test_n--;
            test[test_n] = 0;
            test_text = test;
            if (test[0] == '@') { char *nl = strchr(test, '\n'); if (nl) { *nl = 0; g_fm_test_name = test + 1; test_text = nl + 1; } }
        }
        if (test_n > 0) c->x[2] = c->x[19] = (uint64_t)(uintptr_t)test_text;
        g_fm_large = g_dlg_large;
        g_fm_dx = fm_want();
        g_fm_hold = 0;
        g_fm_w0 = (int32_t)c->x[22];
        g_fm_laid = g_fm_dx;
        g_fm_ft.scale = fm_font_scale(); g_fm_ft.gen = font_gen - (font_reset_want != 0);
        g_yn_open = 0;
        g_fm_append = (int)(c->x[25] & 1);
        if (!g_fm_append) {  /* (a message that goes on in the open window keeps that window's face) */
            g_fm_entry = (int32_t)c->x[28] == 0 ? (int)(int32_t)c->x[27] : -1;  /* SetMessage(w1 = 0: the story list, w2 = the entry) */
            g_fm_face_on = dlgfaces_on();
            g_fm_face = fm_face_find(g_fm_face_file, sizeof g_fm_face_file);
        }
        if (c->x[2] && (int32_t)c->x[28] == 0) {  /* the story's job points: the number this message tells (jobwork.h) */
            const char *t = jobwork_text((int)(int32_t)c->x[27], (const char *)(uintptr_t)c->x[2]);
            if (t) c->x[2] = c->x[19] = (uint64_t)(uintptr_t)t;
        }
        free(g_fm_src);
        g_fm_src = c->x[2] ? strdup((const char *)(uintptr_t)c->x[2]) : NULL;  /* for a new wrap while it is open (fm_relay) */
        enh_recompute();  /* Fable N1: a narrow message ends the hold above */
        if (!g_enh_on) { g_fm_cui = 0; return 1; }  /* .. and is the game's own from here on: nothing would draw it wrapped for our text edge */
        g_fm_cui = ctrlui_active();
        g_fm_fk = fm_fk_now(g_fm_dx);
        g_fm_laid_w = fm_wrap_w();
        fm_word_guard();
        fm_keep_find(c, (const char *)(uintptr_t)c->x[2]);
        if (!fm_ours()) {
            if (g_fm_face) c->x[22] = (uint64_t)(uint32_t)fm_wrap_w();  /* its own breaks beside the face (they fit: fm_keep_find) */
            else if (g_fm_cui && (int32_t)c->x[22] == 396) c->x[22] = (uint64_t)(uint32_t)fm_wrap_w();  /* ja / ko keep -1 (no wrap) */
            return 1;
        }
        c->x[22] = (uint64_t)(uint32_t)fm_wrap_w();
        {
            uint64_t gd = rd64(rd64(rd64(c->x[23])) + 0x44c90);
            int per = gd ? (int)*(uint8_t *)(uintptr_t)(gd + 0x70) : 3;
            g_fm_npad = c->x[2] ? tw_blank_runs((const char *)(uintptr_t)c->x[2], per, g_fm_pad, 64) : 0;
        }
        if (c->x[2] && tw_reflow((const char *)(uintptr_t)c->x[2], g_fm_rbuf, sizeof g_fm_rbuf)) c->x[2] = (uint64_t)(uintptr_t)g_fm_rbuf;
        return 1;
    }
    case 0x3c46f0:  /* TEST: the speaker. A copy from the game's own allocator: the game frees the name when the next message starts (the buffer itself
                     * ended the program there: "free(): invalid pointer" after the last page, B 12-26) */
        if (g_fm_test_name) { uint64_t p = bm_malloc(c, strlen(g_fm_test_name) + 1); if (p) { strcpy((char *)(uintptr_t)p, g_fm_test_name); c->x[0] = p; } }
        return 1;
    case 0x3c4718:  /* CreateStrParseMessage: the same text (x19 stays the game's own) */
        if (fm_ours() && c->x[2] == c->x[19] && tw_reflow((const char *)(uintptr_t)c->x[2], g_fm_rbuf, sizeof g_fm_rbuf)) c->x[2] = (uint64_t)(uintptr_t)g_fm_rbuf;
        return 1;
    case 0x3c471c: {  /* the lines of this message: field +0x370, count w21 */
        fm_word_guard_end();
        uint64_t arr = rd64(c->x[20] + 0x370), gd = rd64(rd64(rd64(c->x[23])) + 0x44c90);
        int n = (int)(int32_t)c->x[21], per = gd ? (int)*(uint8_t *)(uintptr_t)(gd + 0x70) : 3;
        if (g_enh_log) rt_log("fm: split into %d lines at width %d (%s box%s%s)\n", n, (int)(int32_t)c->x[22], g_fm_dx >= 0 ? "wide" : "old", g_fm_face ? ", a face" : "", c->x[25] & 1 ? ", goes on" : "");
        if (c->x[25] & 1) {  /* it goes on from the open message */
            if (fm_ours()) fm_lines_fix(c, &arr, n, per, 0);
            if (fm_lines_up(arr, n, per)) c->x[21] = 0;  /* (the count of its loop only; the total is in w28) */
            return 1;
        }
        if (!fm_ours()) return 1;
        /* empty lines = page breaks (the data pads its pages with them); only a fresh message */
        int m = fm_lines_fix(c, &arr, n, per, 1);
        if (m == n && arr == rd64(c->x[20] + 0x370)) return 1;
        memcpy((void *)(uintptr_t)(c->x[20] + 0x370), &arr, 8);
        c->x[21] = (uint64_t)(uint32_t)m;
        c->x[28] = (uint64_t)(uint32_t)m;  /* the count SetMessage stores (+0x36c) */
        return 1;
    }
    }
    /* #16 (M, F1 measured 12-14): the speaker name sat 0.7..2.3 units left of its tag's centre (the game centres by its own width measure,
     * wider than the drawn glyphs). Controller look: drawn left-anchored at the same centre x with the renderer's drawn-width centring
     * (padui_centre_text), off again right after the draw (0x3c539c). 1.1.3: enhance113.c 0xaea30 / 0xaea34. */
    static int nt_ct;
    if (addr == 0x3c5398 && ctrlui_active()) { c->x[5] = (c->x[5] & ~(uint64_t)7) | 1; padui_centre_text(1); nt_ct = 1; }
    if (addr == 0x3c539c) { if (nt_ct) { nt_ct = 0; padui_centre_text(0); } return 1; }
    if (addr == 0x3c4af8) {  /* StartMessageSelect: the list y (s8 = 292 - h under a bottom message): F1 Dialog windows Lower (its taps follow) */
        g_yn_low = 0;
        if (rd32(c->x[19] + 0x368) == 1) { g_yn_low = fm_yn_up(c->x[19]); c->v[8].f[0] += (float)g_yn_low; }  /* (and by Talks: above a higher window) */
        return 1;
    }
    if (addr == 0x3c4abc) {  /* StartMessageSelect: the Yes / No (DIVERGE, inn, Moogle) list x23 = max(8, 600 - w), the window w + 4 wide.
        * B75 (12-14, controller look): its right edge = the message window's (80..560 narrow, -dx..640+dx wide); else the old + dx */
        int w = (int32_t)c->x[21], right = g_fm_dx < 0 ? 560 : 640 + g_fm_dx;
        g_yn_dx = g_fm_dx;
        g_yn_cui = ctrlui_active() != 0;
        g_yn_open = 1;
        {  /* w22 = its height: the game cuts it to 288 right after this (0x3c4ac4); above a higher window 5 rows, the others scroll */
            const int most = fm_box(c->x[19]).list_max;
            if ((int32_t)c->x[22] > most) c->x[22] = (uint64_t)(uint32_t)most;
        }
        if (ctrlui_active()) c->x[23] = (uint64_t)(uint32_t)(right - (w + 4));
        else if (g_fm_dx >= 0) c->x[23] = (uint64_t)(uint32_t)((int32_t)c->x[23] + g_fm_dx);
        return 1;
    }
    /* the name in the window (talkbox.h): the lines' y. DrawMessageText adds 24 after each whole line (0x3c55b0); w21 is the y of the line about to be drawn,
     * and after the loop that of the typed one (0x3c5694) */
    if ((addr == 0x3c5590 || addr == 0x3c563c) && g_fm_box.inside) {
        c->x[21] = (uint64_t)(uint32_t)((int32_t)c->x[21] + (g_fm_ln ? g_fm_box.step - TALK_STEP : g_fm_box.line_dy));
        g_fm_ln++;
    }
    /* #16 (owner 12-14, "match the menus"): in the controller look the message text sits 16 units in from the box (the game: 42, x 122 in
     * the 80..560 box). #47 (12-15): the lines also wrap and align on that wider area (fm_wrap_w), so every line moves 26 left: left lines
     * start 16 in, right-aligned lines end 16 in, centred lines stay centred. DrawMessageText's line x (x3 at 0x3c5590, x22 at 0x3c563c the
     * typed line). The look is the one the message was laid out with (g_fm_cui). 1.1.3: enhance113.c hk_fmsg 0xaec32 / 0xaeca6. */
    if ((addr == 0x3c5590 || addr == 0x3c563c) && (g_fm_cui || g_fm_face)) {
        int r = addr == 0x3c5590 ? 3 : 22;
        c->x[r] = (uint64_t)(uint32_t)((int32_t)c->x[r] - (g_fm_cui ? FM_CUI_IN : 0) + fm_face_dw());  /* a face: the text starts right of it */
    }
    /* the centred / right-aligned lines' width (the game: 396 / 397): the wrap width */
    if ((addr == 0x3c556c || addr == 0x3c5614) && (g_fm_dx >= 0 || g_fm_cui || g_fm_face)) {
        int w = fm_wrap_w(), ra = addr == 0x3c556c ? 23 : 8, rb = addr == 0x3c556c ? 22 : 9;
        c->x[ra] = (uint64_t)(uint32_t)w;
        c->x[rb] = (uint64_t)(uint32_t)(w + 1);
        return 1;
    }
    /* the typed part of the line: the game's stack buffer is 128 bytes, a wide CJK line can be longer. Fable N3: the narrow box in the
     * controller look wraps wider too (448), so it takes the 1 KiB buffer as well */
    if ((addr == 0x3c5680 || addr == 0x3c568c) && (g_fm_dx >= 0 || g_fm_cui || g_fm_face)) {
        if (addr == 0x3c568c) { if (g_fm_tb) c->x[2] = (uint64_t)(uintptr_t)g_fm_tb; return 1; }
        static char tb[1024];
        memset(tb, 0, sizeof tb);
        c->x[0] = (uint64_t)(uintptr_t)tb;
        c->x[3] = sizeof tb;
        if ((int64_t)c->x[2] > (int64_t)sizeof tb - 1) c->x[2] = sizeof tb - 1;
        g_fm_tb = tb;
        { static int nl; if (g_enh_log && nl++ < 6) rt_log("fm: typed line %d bytes into the 1 KiB buffer (%s box)\n", (int)c->x[2], g_fm_dx >= 0 ? "wide" : "narrow"); }
        return 1;
    }
    if (addr == 0x3c5434) {
        g_fm_ln = 0;
        if (g_fm_box.inside) { c->x[3] = (uint64_t)(uint32_t)g_fm_box.top; c->x[5] = (uint64_t)(uint32_t)g_fm_box.h; }
    }
    if (addr == 0x3c5434) g_fm_wx = (int32_t)c->x[2] + (g_fm_dx >= 0 ? fm_shift() : 0);  /* the window's left edge (without talk_face_t.shift) */
    if ((addr == 0x3c535c || addr == 0x3c5398) && g_fm_face) {  /* the name's own box and the name in it: right of a face that is higher than the window */
        const int r = addr == 0x3c535c ? 2 : 3;
        c->x[r] = (uint64_t)(uint32_t)((int32_t)c->x[r] + fm_ff(1).name_box);
    }
    if (addr == 0x3c548c && g_fm_face) {  /* the window is drawn, its text not yet: the face, in the window's own units (so Lower and Large move it too) */
        const int bottom = rd32(c->x[20] + 0x368) == 1;
        const talk_face_t q = fm_ff(bottom);
        dlgfaces_draw(g_fm_face_file, (float)g_fm_wx, &q, &g_fm_box, bottom);
    }
    if (addr == 0x3c548c && g_fm_box.inside) {
        fm_name_draw(c, c->x[0], (const char *)(uintptr_t)rd64(c->x[20] + 0x378));  /* (x0 = the MtxGraphics3D, x20 = the field) */
        c->x[2] = (uint64_t)(uint32_t)g_fm_box.clip; c->x[4] = (uint64_t)(uint32_t)g_fm_box.clip_h;
    }
    if (addr == 0x3c548c && g_fm_low_now)  /* M 12-19 (bug A): the message text's clip follows the Lower shift (the text vanished at 1920x1080) */
        c->x[2] = (uint64_t)(uint32_t)((int32_t)c->x[2] + g_fm_low_now);
    /* the "next" arrow of a question: its message waits like any other for one step (state 3) before the Yes / No beside it takes the keys, so the arrow came up and went
     * (owner 12-28: "the screen briefly flashes"). Not drawn on a question's last page */
    if (addr == 0x3c527c && ctrlui_active() && (rd8(c->x[20] + 0x34c) & 8)) {
        const uint64_t gd = rd64(c->x[0] + 0x44c90);
        const int per = gd ? rd8(gd + 0x70) : 3;
        if ((rd32(c->x[20] + 0x354) + 1) * per >= rd32(c->x[20] + 0x36c)) { c->v[0].f[0] = -2000.0f; return 1; }
    }
    if (g_fm_dx < 0) return addr >= 0x3c4000 && addr < 0x3c6000;
    switch (addr) {
    case 0x3c5434: case 0x3c5818:  /* DrawWindow(x2 = x + 80, w4 = 480) */
        if ((int32_t)c->x[3] >= 192) g_fm_bottom = (int32_t)c->x[3] + (int32_t)c->x[5];  /* a bottom message's y + h (Lower) */
        gl1_pixel_hold();  /* laid out for this canvas: a Picture size change waits (owner 42) */
        {   const int in = addr == 0x3c5434 ? fm_ff(1).shift : 0;  /* a face that would lean over the screen's edge: the window begins further in */
            c->x[2] = (uint64_t)(uint32_t)((int32_t)c->x[2] + fm_shift() + in);
            c->x[4] = (uint64_t)(uint32_t)(640 + 2 * g_fm_dx - in);
        }
        return 1;
    case 0x3c548c:  /* clip (x1 = x + 82, w3 = 476) */
        c->x[1] = (uint64_t)(uint32_t)((int32_t)c->x[1] + fm_shift() + fm_ff(1).shift);
        c->x[3] = (uint64_t)(uint32_t)(640 + 2 * g_fm_dx - 4 - fm_ff(1).shift);
        return 1;
    case 0x3c5590: c->x[3] = (uint64_t)(uint32_t)((int32_t)c->x[3] + fm_shift()); return 1;
    case 0x3c563c: c->x[22] = (uint64_t)(uint32_t)((int32_t)c->x[22] + fm_shift()); return 1;
    case 0x3c535c: c->x[2] = (uint64_t)(uint32_t)((int32_t)c->x[2] + fm_shift()); return 1;
    case 0x3c5398: c->x[3] = (uint64_t)(uint32_t)((int32_t)c->x[3] + fm_shift()); return 1;
    case 0x3c527c: case 0x3c57d4: c->v[0].f[0] -= (float)fm_shift(); return 1;  /* 544 + 80 + dx: 16 from the wide box's right */
    }
    return 0;
}

int textfit_pre(ctx_t *c, uint64_t addr);  /* textfit.c */
void textfit_layout_entry(ctx_t *c);
/* owner 12-14 (ORCH): the title's cloud icon (Square Enix's cloud save transfer: Java startCloud -> net.gorry.fflcloud's Google Play
 * activity; a no-op in this port, the only entry to that service) is gone in every look, controller_ui=off and no enhancement included
 * (generator TITLE_PRE: always called): its DrawImage x (s0) goes off screen and the tap test 572 < x (s2 = 572) can never pass, so no
 * hit area is left. 1.1.3 has no cloud icon. */
int ctrlui_w_pre(ctx_t *c, uint64_t addr);  /* ctrlui_w.c */
void rt_title_pre(ctx_t *c, uint64_t addr) {
    if (addr == 0x3e0ba8) ctrlui_w_pre(c, addr);  /* the title menu's entries: "Dimensional Rifts" among them */
    else if (addr == 0x3adb94) {  /* App::initFont's end (x19 = App, x20 = MtxGraphics3D): GetStringWidth in the same step (a Yes / No list opens just as
        * the window's size changes) read the freed font: the current font (+0x4b0) is the new one (App +8). Every look, a device game never resizes */
        if (rd64(c->x[20] + 0x4b0)) { uint64_t n = rd64(c->x[19] + 8); memcpy((void *)(uintptr_t)(c->x[20] + 0x4b0), &n, 8); }
        /* the new font's language (+0xa0): the game sets it once, at its start, and after a size change the field held whatever the memory had. The wrap breaks
         * Japanese, Chinese and Korean between any two characters by it; without it they were split at spaces, and a piece wider than its box was tried for
         * ever: the game stood still (12-23). TEST FFD_TEST_FONT_LANG=n: n is left there instead */
        uint64_t gc = rd64(c->x[19]), font = rd64(c->x[19] + 8);
        gl1_window_size(&g_fm_ft.win_w, &g_fm_ft.win_h);
        if (gc && font) {
            const char *t = test_getenv("FFD_TEST_FONT_LANG");
            const int gl = rd32(gc + 0xc), was = rd32(font + 0xa0), l = t && *t ? atoi(t) : font_lang_of(gl);
            wr32(font + 0xa0, l);
            if (g_enh_log) rt_log("font: a new one, language %d (the game counts %d), the memory had %d\n", l, gl, was);
        }
    }
    else if (addr == 0x3dbe7c) c->v[0].f[0] = -1000.0f;      /* TitleSceneDraw: DrawImage(cloud.png, 572, 4, 64, 64) x */
    else if (addr == 0x3daf30) c->v[2].f[0] = 1.0e9f;   /* GameClass::TitleScene: the icon's tap test, lower bound 572 */
}

void rt_enhance_pre(ctx_t *c, uint64_t addr) {
    if (addr == 0x3d5020 || addr == 0x3d54dc || addr == 0x3d5804) {  /* the script's EFFECT at a screen position (owner 12-23: the chapter cards sat a margin too
        * far right): x + (view width - 640) / 2, but the view is the wide one after a wide picture and the original one before the first. Always the
        * original, as on the device: the draw adds the margins (scr_effects_note, g_scr_tx / g_scr_ty) */
        c->v[1].f[0] = 640.0f; c->v[3].f[0] = 384.0f;
        return;
    }
    if (addr == 0x37eb98) {  /* W41: LoadTextureFromICPFile after the buffer load (x20 = the MtxTexture): a monster's size override */
        int w, h;
        if (pixpack_override(&w, &h) && c->x[20]) { wr32(c->x[20] + 0x38, w); wr32(c->x[20] + 0x3c, h); }
        return;
    }
    if (addr == 0x3c068c || addr == 0x3c06f0) {  /* owner 12-15 (0-1700 walk-in cut at the old screen edge): DrawChara's split draw (a chara
        * half in deep snow / grass: top solid, feet see-through) scissors to SetScissor(gfx, x1 0, y w2, w3 640, h w4), the original screen.
        * On a wide view the scissor spans the wide frame (and a tall one, order B, the view's height), so the sprite is not cut there. */
        if (g_ws_frame > 640) { int dx = (g_ws_frame - 640) / 2; c->x[1] = (uint64_t)(uint32_t)(-dx); c->x[3] = (uint64_t)(uint32_t)(640 + 2 * dx); }
        if (g_ws_frame_h > 384) {  /* tall view (16:10, 4:3, tall pixel-perfect): the solid top (y 0) starts dy higher; both halves end dy lower
            * (v0.5.0 N1: the see-through feet, y = split line, h = 384 - split, were cut at the old bottom edge) */
            int dy = (g_ws_frame_h - 384) / 2;
            if ((int32_t)c->x[2] == 0) { c->x[2] = (uint64_t)(uint32_t)(-dy); c->x[4] = (uint64_t)(uint32_t)((int32_t)c->x[4] + dy); }
            else c->x[4] = (uint64_t)(uint32_t)((int32_t)c->x[4] + dy);
        }
        return;
    }
    if (textfit_pre(c, addr)) return;
    if (addr >= 0x3c4000 && addr < 0x3c6000 && fm_hook(c, addr)) return;
    /* the battle's message box, Korean: whole words too (the font's Latin mode for the two layout calls; set at the first, put back after the second) */
    static uint64_t bm_ko_font; static int32_t bm_ko_lang;
    if (addr == 0x397d54 && bm_ko_font) { wr32(bm_ko_font + 0xa0, bm_ko_lang); bm_ko_font = 0; }
    if (addr == 0x397d24 && g_bm_dx >= 0 && !bm_ko_font) {
        uint64_t app = rd64(IMG(0x465268)), gc = app ? rd64(app) : 0, font = c->x[1];
        if (gc && font && rd32(gc + 0xc) == 5 && rd32(font + 0xa0) == 8) {
            bm_ko_font = font; bm_ko_lang = 8; wr32(font + 0xa0, 1);
            if (g_enh_log) rt_log("widetext: battle message split in word mode (Korean)\n");
        }
    }
    if (addr == 0x397c48) {  /* StartBottomMessage entry */
        static char buf[2048], test[2048];
        static int test_n = -1;  /* TEST FFD_TEST_BMSG_FILE=path: every battle message shows that file's text (long-text checks, docs/TEXTWRAP.md) */
        if (test_n < 0) {
            const char *f = test_getenv("FFD_TEST_BMSG_FILE");
            FILE *t = f && *f ? fopen(f, "rb") : NULL;
            test_n = t ? (int)fread(test, 1, sizeof test - 1, t) : 0;
            if (t) fclose(t);
            while (test_n > 0 && (test[test_n - 1] == '\n' || test[test_n - 1] == '\r')) test_n--;
            test[test_n] = 0;
        }
        if (test_n > 0) c->x[1] = (uint64_t)(uintptr_t)test;
        g_bm_dx = -1;
        if (!bm_wide_on() || !c->x[1]) return;
        g_bm_dx = ws_ui_dx();
        const char *s = (const char *)(uintptr_t)c->x[1];
        if (tw_reflow(s, buf, sizeof buf)) {
            if (g_enh_log) rt_log("widetext: battle message reflowed, dx %d\n", g_bm_dx);
            c->x[1] = (uint64_t)(uintptr_t)buf;
        }
        return;
    }
    if (addr == 0x397d24 || addr == 0x397d50) {  /* the two layout calls: the box's text width instead of -1 */
        /* The game measures with the font's CURRENT size (MtxFont +0x10, a float; SetSize 0x3701c0), not the 20 that BottomMsgDraw draws
         * with: the width is given in those units, 2 % short for the rounding of the glyph advances at the other size. */
        if (g_bm_dx >= 0 && (int32_t)c->x[3] == -1) {
            float sz = c->x[1] ? rdf(c->x[1] + 0x10) : 20.0f;
            if (!(sz > 4.0f && sz < 80.0f)) sz = 20.0f;
            int w = 640 + 2 * g_bm_dx - BM_MARGIN - BM_RIGHT;
            c->x[3] = (uint64_t)(uint32_t)(int)((float)w * sz / 20.0f * 0.98f);
            if (g_enh_log && addr == 0x397d24) rt_log("widetext: width %d at size 20 (font size now %.1f)\n", w, sz);
        }
        return;
    }
    if (addr == 0x38757c || addr == 0x3875b4 || addr == 0x3875ec || addr == 0x387624) {  /* BottomMsgDraw line draws: x 120 -> box left + margin */
        if (g_bm_dx >= 0 && (int32_t)c->x[3] == 120) c->x[3] = (uint64_t)(uint32_t)(BM_MARGIN - ws_ui_dx());
        return;
    }
    if (addr == 0x397d54) {  /* StartBottomMessage, the lines made (x20 = battle; lines +0x7d80, count +0x7d88) */
        if (g_bm_dx < 0 || !c->x[20]) return;
        char **ln = (char **)(uintptr_t)rd64(c->x[20] + 0x7d80);
        int n = (int)rd32(c->x[20] + 0x7d88);
        if (ln && n > 1 && n < 256) {
            int k = tw_kinsoku(ln, n, bm_grow, c);
            /* a later speaker line starts a page (4 lines): a longer array from _MALLOC, padding lines as their own "" (the game frees
             * every line), the old array freed, the count updated */
            static int pad[256];
            int total = tw_page_pad(ln, n, 4, pad);
            if (total > n && total < 256) {
                uint64_t na = bm_malloc(c, (uint64_t)total * 8);
                int j = 0, fail = 0;
                for (int i = 0; na && i < n && !fail; i++) {
                    for (int q = 0; q < pad[i]; q++) {
                        uint64_t e = bm_malloc(c, 1);
                        if (!e) { fail = 1; break; }  /* Fable N2: no NULL line (the draw strlen()s it) */
                        *(char *)(uintptr_t)e = 0;
                        memcpy((void *)(uintptr_t)(na + 8u * (uint64_t)j++), &e, 8);
                    }
                    if (fail) break;
                    uint64_t v = (uint64_t)(uintptr_t)ln[i];
                    memcpy((void *)(uintptr_t)(na + 8u * (uint64_t)j++), &v, 8);
                }
                if (na && fail) {  /* keep the game's lines; free the pads made so far (not the game's own line pointers) */
                    for (int q = 0; q < j; q++) {
                        uint64_t e;
                        memcpy(&e, (void *)(uintptr_t)(na + 8u * (uint64_t)q), 8);
                        int own = 1;
                        for (int i = 0; i < n; i++) if (e == (uint64_t)(uintptr_t)ln[i]) own = 0;
                        if (own) bm_free(c, e);
                    }
                    bm_free(c, na);
                    na = 0;
                }
                if (na) {
                    bm_free(c, (uint64_t)(uintptr_t)ln);
                    uint64_t nav = na;
                    memcpy((void *)(uintptr_t)(c->x[20] + 0x7d80), &nav, 8);
                    int32_t tc = total;
                    memcpy((void *)(uintptr_t)(c->x[20] + 0x7d88), &tc, 4);
                }
            }
            if (g_enh_log) rt_log("widetext: %d lines (%d with page starts), %d line-start fix(es)\n", n, total, k);
        }
        return;
    }
    if (addr == 0x3876b8) {  /* BottomMsgDraw: the down arrow to the wide box's right corner */
        if (g_bm_dx >= 0 && c->v[0].f[0] == 580.0f) c->v[0].f[0] = 580.0f + (float)ws_ui_dx();
        return;
    }
    if (addr == 0x419368) {  /* JobsMenuSlidePad::Update: the centre clamp literal 658 = item width 640 + 18 (the pad item may be wider) */
        float w = rdf(c->x[19] + 0x30) + 18.0f;
        if (w != 658.0f) { uint32_t b; memcpy(&b, &w, 4); c->x[8] = b; }
        return;
    }
    /* FieldClass::SetTriggerKeyPush, card hit test (B28.3): cardX = trunc(trunc(W/2 + x) / W * 640) squeezes the card pitch to a 640 scale
     * while the 28 px radius stays. The touch is in the 640 box's coordinates (x = 0 at the box's left edge), the view is centred on it, so
     * the card is at trunc(W/2 + x) - (W - 640) / 2: s1 (= W, 0x3c2974) becomes 1 for the fdiv, and at the fmul (s1 = 640) the shift is
     * subtracted and s1 is 1 again. */
    static float card_dx;
    if (addr == 0x3c2974) {
        float w = c->v[1].f[0];
        card_dx = w > 640.5f ? (w - 640.0f) * 0.5f : 0;
        if (card_dx > 0) c->v[1].f[0] = 1.0f;
        return;
    }
    if (addr == 0x3c297c) {
        if (card_dx > 0) { c->v[0].f[0] -= card_dx; c->v[1].f[0] = 1.0f; }
        if (g_enh_log) rt_log("enh: card x touch %g card %g\n", c->v[8].f[0], c->v[0].f[0] * c->v[1].f[0]);
        return;
    }
    /* FieldClass::GetScrollPosX / Y (ORCH 12-13, W: a strip of out-of-map tiles on the right of the card table): the camera's scroll limit
     * is (map tiles - trunc(view / 32)) * 32, i.e. the view counted in WHOLE tiles. 640 x 384 are whole tiles (20 x 12); a wide or zoomed
     * view is not (16:9: 684 = 21.375 tiles), so a map no wider than the view sat (view mod 32) / 2 units left of centre with the rest of
     * the view beyond its right edge, and a wider map scrolled up to that much past its right / bottom edge. At `cmp w9, #1` the limit w19
     * becomes map px - view (exact) and w9 picks the same branch the game would for it: >= 0 = clamp to [0, limit], < 0 = centred at
     * limit / 2. A whole-tile view gives the original values. x21 = FieldClass + 0xdc18 (x) / 0xdc1c (y), w23 = the map's tiles. */
    if (addr == 0x3c8b84 || addr == 0x3c8d00) {
        int y = addr == 0x3c8d00;
        float v = rdf(c->x[21] - (y ? 0xdc1c : 0xdc18) + (y ? 0x10 : 0xc));
        int32_t lim = (int32_t)c->x[23] * 32 - (int32_t)ceilf(v - 0.001f);
        if (g_enh_log && lim != (int32_t)c->x[19]) rt_log("enh: scroll %c limit %d -> %d (map %d tiles, view %g)\n", y ? 'y' : 'x', (int32_t)c->x[19], lim, (int32_t)c->x[23], v);
        c->x[19] = (uint32_t)lim;
        c->x[9] = lim >= 0 ? 1 : 0;
        return;
    }
    if (addr == 0x3c8ba8 || addr == 0x3c8d24) {  /* the same functions, a fixed layer (rate w20 = 0, the card table): w0 = slack tiles * 16 = the
                                                * whole-tile slack halved (centred); w0 = half the exact slack instead */
        int y = addr == 0x3c8d24;
        float v = rdf(c->x[21] - (y ? 0xdc1c : 0xdc18) + (y ? 0x10 : 0xc));
        int32_t lim = (int32_t)c->x[23] * 32 - (int32_t)ceilf(v - 0.001f), half = lim / 2;
        if (g_enh_log && half != (int32_t)c->x[0]) rt_log("enh: scroll %c fixed %d -> %d (map %d tiles, view %g)\n", y ? 'y' : 'x', (int32_t)c->x[0], half, (int32_t)c->x[23], v);
        c->x[0] = (uint32_t)half;
        return;
    }
    if (addr == 0x3e8334) {  /* DrawLayoutData builds the record x from two ldrb (unsigned): a record patched below 0 (Use at the left edge) needs the sign */
        if ((c->x[15] & 0xffff) >= 0x8000) c->x[15] = (uint64_t)(uint32_t)(int32_t)(int16_t)c->x[15];
        return;
    }
    if (addr == 0x39b4b8) {  /* d0 = {x, y} centre of the sprite box: x - s (x20 = BattleClass) */
        int dx0 = ws_dx(), s = en_shift_for(c->x[20], dx0);
        en_s = s;  /* nothing moves here: the shift is applied once after InitBtlStatus (0x383fe8), which decides the back attack (B38) */
        if (g_enh_log) rt_log("enh: enemy base x %d s %d dx %d\n", (int)c->v[0].s[0], s, dx0);
        return;
    }
    if (addr == 0x383fe8) {
        /* InitBtl: right after bl InitBtlStatus (the back attack roll and the party passives that clear it are final): shift the enemy bases (x19 = BattleClass) */
        if (rd32(c->x[19] + 0x7de8) & 4) en_s = en_shift_for(c->x[19], ws_dx());  /* a back attack (decided now): + k */
        if (en_s) {  /* (a back attack too: en_shift_for) */
            for (int i = 0; i < EN_SLOTS; i++) {  /* was 16: slots 13-15 ran into the formation rows (+0x6cec) */
                uint64_t b = c->x[19] + 0x1a8 + (uint64_t)i * 0x840;
                if (rd32(b + 0x14) == 1) wr32(b + 0x63c, rd32(b + 0x63c) - en_s);
                g_en_x[i] = rd32(b + 0x63c);
            }
        } else {
            en_s = 0;
            for (int i = 0; i < EN_SLOTS; i++) g_en_x[i] = rd32(c->x[19] + 0x1a8 + (uint64_t)i * 0x840 + 0x63c);
        }
        g_en_b = c->x[19];
        g_en_applied = en_s;
        g_en_scene = anch_scene();
        if (g_enh_log) rt_log("enh: after InitBtlStatus back %d s %d\n", (rd32(c->x[19] + 0x7de8) >> 2) & 1, en_s);
        return;
    }
    if (addr == 0x38e518 || addr == 0x38c790) {  /* opcode 0x50 mode 3 (w23, BTLACT x22) / opcode 0x53 mode 2 (w22, BTLACT x24) of an enemy */
        if (en_s && rd32((addr == 0x38e518 ? c->x[22] : c->x[24]) + 0x14) == 1) {
            int r = addr == 0x38e518 ? 23 : 22;
            if (g_enh_log) rt_log("enh: script move x %d -> %d\n", (int)c->x[r], (int)c->x[r] - en_s);
            c->x[r] = (uint32_t)((int32_t)c->x[r] - en_s);
        }
        return;
    }
    if (addr == 0x397934) { if (en_s) c->x[0] = (uint32_t)(6 - en_s); return; }
    int dx = ws_ui_dx();  /* UI anchoring below (16:9 cap); the two full-screen uses take ws_dx() */
    if (addr == 0x4135a8) {  /* MenuWidget::Update: IsPointIn(touch, x s0, y s1, w s2, h s3) = (0, 0, 640, 384): a press may start anywhere
                              * on the canvas, the side margins (order A) or the top / bottom margins (order B) */
        int dy = ws_dy();
        int fdx = ws_dx();  /* the whole screen, not the 16:9 UI box */
        if (fdx) { c->v[0].f[0] = (float)-fdx; c->v[2].f[0] = 640.0f + 2 * fdx; }
        if (dy) { c->v[1].f[0] = (float)-dy; c->v[3].f[0] = 384.0f + 2 * dy; }
        return;
    }
    if (addr == 0x384018) {  /* InitBtl's inlined battle bg load: snprintf(buf, 64, "btlbg%d_%d"-style, id w3, variant w4) for GetTexture slot 0xc.
                              * FFD_TEST_BTLBG=id:variant picks the picture (test shots only) */
        const char *e = test_getenv("FFD_TEST_BTLBG");
        int id, var;
        if (e && sscanf(e, "%d:%d", &id, &var) == 2) { c->x[3] = (uint32_t)id; c->x[4] = (uint32_t)var; }
        if (g_enh_log) rt_log("enh: battle bg id %d variant %d\n", (int)c->x[3], (int)c->x[4]);
        return;
    }
    if (addr == 0x37fb84 || addr == 0x37fc94) {  /* MtxTouchPanel::GetHit[Start]TouchRectID, the hit exit (x10 = rect index, s0 / s1 = touch): test log only */
        if (g_enh_log) {
            uint64_t r = c->x[0] + c->x[10] * 24;
            rt_log("enh: touch hit%s %g %g rect %g %g %g %g id %d\n", addr == 0x37fc94 ? " start" : "", c->v[0].f[0], c->v[1].f[0], rdf(r + 0x74), rdf(r + 0x78),
                   rdf(r + 0x7c), rdf(r + 0x80), (int)rd32(r + 0x6c));
        }
        return;
    }
    if (addr == 0x3c29bc) {  /* FieldClass::SetTriggerKeyPush card hit test, y (reached only when the x test passed): the card's view y v
                              * (0..H, H = +0x10 = s12) goes to touch space as trunc(v / H * 384 + s11) (s0 = v / H, s1 = 384, s11 = -26).
                              * The taller field pass (order B) centres the view on the box, so touch y = v - (H - 384) / 2: s0 is
                              * rewritten so the fmadd gives that (the y twin of card_dx above). */
        float H = c->v[12].f[0];
        if (H > 384.5f) c->v[0].f[0] = (c->v[0].f[0] * H - (H - 384.0f) * 0.5f) / 384.0f;
        if (g_enh_log) {
            int cy = (int)(c->v[0].f[0] * c->v[1].f[0] + c->v[11].f[0]), d = (int)(c->v[9].f[0] - (float)cy);
            rt_log("enh: card y H %g touch %g card %d -> %s\n", H, c->v[9].f[0], cy, (d < 0 ? -d : d) <= 35 ? "HIT" : "miss");
        }
        return;
    }
    if (addr == 0x406624) {  /* MenuClass::AddWidget(id, flags) stores the layout.dat x (w22) into the widget table: draw, label and hit rect read it.
                              * Only DrawWidget-drawn entries (flags & 3) move, and by the edge-only rule (B30): a record touching the left edge
                              * (x <= 8) goes -dx, one touching the right edge (x + w >= 624) +dx, the rest stay. Yes/No (dialog buttons) and 0x192
                              * (a pane) are excluded; ids whose layout record is patched (layout_ids) already moved with it. The entry is
                              * remembered (also at dx 0) so a window resize while the page is open re-anchors it (widget_resync). */
        int32_t fl = (int32_t)c->x[19], x = (int32_t)c->x[22], w = (int32_t)c->x[24], id = (int32_t)c->x[20];
        if (!g_enh_on || !(fl & 3) || id == 0x142 || id == 0x143 || id == 0x192 || cmdlay_id_patched(id)) return;
        int32_t y = (int32_t)c->x[23], h = (int32_t)c->x[0], dy = ws_dy();
        /* owner 12-26: only from the strips at the bottom (Back, Change, Row) and at the top. "Change jobs" on the touch look's Job page touches the edge too, but it
         * stands inside a window of the page, which stays: it stuck out of it */
        int side = y < 300 && y + h > 64 ? 0 : x <= 8 ? -1 : (x + w >= 624 ? 1 : 0);
        if (g_enh_log && dx) rt_log("enh: AddWidget id %#x x %d w %d y %d h %d flags %d dx %d -> %d\n", id, x, w, y, h, fl, dx, side * dx);
        if (side) {
            c->x[22] = (uint32_t)(x + side * dx);
            widget_note(c->x[8] + 0x8a8, x, side, x + side * dx, 0);
        }
        /* order B (owner 12-10): a record in the bottom strip touching the bottom edge (y >= 300, y + h >= 376: the Back / Change pills) goes +dy;
         * the menu box stays. y = w23 (stored at +0x8ac), h = w0 */
        if (y >= 300 && y + h >= 376) {
            c->x[23] = (uint32_t)(y + dy);
            widget_note(c->x[8] + 0x8ac, y, 1, y + dy, 1);
        } else if (y <= 8 && y + h <= 64) {  /* the twin (12-11): a record in the top strip touching the top edge goes -dy */
            c->x[23] = (uint32_t)(y - dy);
            widget_note(c->x[8] + 0x8ac, y, -1, y - dy, 1);
        }
        return;
    }
    if (addr == 0x38540c || addr == 0x385548) {  /* BattleDraw: BottomMsgDraw / the window block (party, enemy, target mode, skill info, BattleMenuDraw):
                                                  * order B (owner 12-11), the battle UI flush with the bottom edge: drawn dy lower (x19 = gfx) */
        if (large_on()) fitbox_on();  /* Large: from here to 0x38543c (the drawer / pane widget, the victory windows) in Fit's size */
        int dy = ws_bdy();
        if (dy && !g_ui_pushed) { g_ui_pushed = dy; gfx_matrix_gy(c, c->x[19], 0, 0, 0); gfx_matrix_gy(c, c->x[19], 1, 0, (float)dy); }
        if (addr == 0x38540c && ctrlui_active()) g_bmsg_nofill = 1;
        return;
    }
    if (addr == 0x38543c) { gl1_set_fitbox(0); return; }  /* BattleDraw: after BattleScaduleWinDraw: the screen effects at the whole scale again */
    if (addr == 0x385170) { if (large_on()) fitbox_on(); return; }  /* BattleSceneDraw: the pause box after its dark fill (off when it returns) */
    if (addr == 0x385418) {  /* both paths join before MenuWidget::Draw (its items are moved at AddItem): pop */
        if (g_ui_pushed) { g_ui_pushed = 0; gfx_matrix_gy(c, c->x[19], 2, 0, 0); }
        g_bmsg_nofill = 0;
        /* owner 12-11 (16:9 cap): the drawer (BattleClass+0x6e38: handle + AUTO / PAUSE / ESCAPE) slides out past the 16:9 box's right edge
         * when closed; its draw is clipped to the box so the hidden part stays hidden on wider screens (0x385424 restores) */
        if (ws_dx() > ws_ui_dx()) { g_drawer_clip = 1; gl1_set_canvas((640.0f + 2.0f * (float)ws_ui_dx()) / 640.0f); }
        return;
    }
    if (addr == 0x385424) {
        if (g_drawer_clip) { g_drawer_clip = 0; gl1_set_canvas(g_ws_fx / 640.0f); }
        return;
    }
    if (addr == 0x40fc64) {  /* DrawWorldMap (order B, 12-11): narrower than 5:3, the black margins above / below the box get the flat menu edge
                              * colour, as the side gap does at wide aspects (owner 12-08); the 384 x 384 map square and the panel stay in the box */
        int dy = ws_dy();
        int fdx = ws_dx();  /* a fill: the whole width */
        if (dy) { fill_flat(c, c->x[19], -fdx, -dy, 640 + 2 * fdx, dy, wm_edge_col()); fill_flat(c, c->x[19], -fdx, 384, 640 + 2 * fdx, dy, wm_edge_col()); }
    }
    if ((addr == 0x3ca9f8 || addr == 0x3caa40) && ctrlui_active()) {  /* B75 (12-14, controller look): the money window (inn, shop talk) starts at
        * the message window's left (80 narrow, -dx wide; the game's 40), its text moves with it */
        /* owner finding 24: the window fits its text (the "%d Gil" string x20, right-aligned by the game, anchor 0x14) with the 16 side
         * inset on both sides (at least 80 wide); the text's right end 16 in from the window's right edge */
        static int right;
        int left = g_fm_dx < 0 ? 80 : -g_fm_dx;
        if (addr == 0x3ca9f8) {
            /* #16 (M): the string width ends with the last glyph's advance, ~4 units of space past its ink (measured 3.7..4.6 units at
             * five shapes: ink 16 from the left edge, 20 from the right); leave it out so both sides read 16 (1.1.3: enhance113.c) */
            enum { MONEY_SLACK = 4 };
            int w = rt_str_width(c, c->x[20]) + 32 - MONEY_SLACK;
            if (w < 80) w = 80;
            c->x[2] = (uint32_t)left; c->x[4] = (uint32_t)w;
            right = left + w - 16 + MONEY_SLACK;
        } else c->x[3] = (uint32_t)right;
        return;
    }
    if (!dx) return;
    switch (addr) {
    case 0x3ca79c: {  /* FieldClass::DrawTimer: w21 = the window x (558 = right edge 640 - 82; it slides in from the centre 279): at the right edge +dx,
                       * on the slide a share of dx, not on the centred pop-up (counter 0..4 with the timer on: x = 287..320) */
        uint64_t t = c->x[20];
        uint8_t fl = (uint8_t)rd32(t) & 0xff;
        int cnt = rd32(t + 8), x = (int32_t)c->x[21];
        if ((fl & 8) && cnt <= 9) break;
        if (x > 279) c->x[21] = (uint32_t)(x + (int)((int64_t)dx * (x >= 558 ? 279 : x - 279) / 279));
        break;
    }
    case 0x3ca9f8:  /* DrawMoneyWindow: DrawWindow(gfx, x = 0x28, y, w, h): left item, -dx (w2 = x) */
        c->x[2] = (uint32_t)((int32_t)c->x[2] - dx);
        break;
    case 0x3caa40:  /* ... and its text (DrawString x = w3) */
        c->x[3] = (uint32_t)((int32_t)c->x[3] - dx);
        break;
    case 0x384304:  /* BattleMain: the bottom-right panel's absolute x (586.0 closed / 480.0 open) is anchored to the right edge */
    case 0x384840:
        c->v[0].f[0] += (float)dx;
        break;
    case 0x40f6f0:  /* DrawWorldMap: SetScissor(gfx, 0, 0, 384, 384) = the left pane (owner decision: it sits at the left screen edge, x - dx) */
        if ((int32_t)c->x[1] == 0) c->x[1] = (uint32_t)-dx;
        break;
    case 0x40f6f8:  /* ... and everything the pane draws (map image, markers, selection) up to the scissor reset goes through one translate (x19 = gfx) */
        gfx_matrix(c, 0, 0);
        gfx_matrix(c, 1, (float)-dx);
        break;
    case 0x40fc54:
        gfx_matrix(c, 2, 0);
        break;
    case 0x402314:  /* ExecWorldMap: the three GetPosition results (touch, s0 = x) are in the pane's coordinates: the pane moved by -dx, so x + dx */
    case 0x402554:
    case 0x402564:
    case 0x4021bc:  /* the same for the touch-move / touch-start reads (GetMovePosition 0x37fcac, GetStartPosition 0x37fccc) */
    case 0x402340:
    case 0x402518:
    case 0x402528:
        if (g_enh_log) rt_log("enh: world map touch x %g y %g dx %d at %#llx\n", c->v[0].f[0], c->v[1].f[0], dx, (unsigned long long)addr);
        c->v[0].f[0] += (float)dx;
        break;
    case 0x40fc64:  /* DrawWorldMap: DrawWindow(388, 44, 252, 292) = the right panel's frame (w2 = x); its widgets move with AddItem */
        /* owner decision 12-08: the gap between the moved panes (384 - dx .. 388 + dx) gets the flat menu edge colour, the colour
         * DrawMenuBG has at its edges (0xff382018 as color4b = ToRGBA 0x182038ff) and the other menus show in their margins */
        if (!padui_worldmap_on()) fill_flat(c, c->x[19], 384 - dx, 0, 4 + 2 * dx, 384, 0x182038ffu);  /* B69: the controller look's panel windows start at 384 - dx */
        if (ws_dx() > dx) {  /* ORCH 12-13 (W, 3818x2032): wider than 16:9 the panes stop at the 16:9 box; the margins beyond it get the same flat
                              * colour (black left of the map before). The panel frame's own bleed is stopped in DrawWindow (case 0x3e1998) */
            int fdx = ws_dx(), dy = ws_dy();
            fill_flat(c, c->x[19], -fdx, -dy, fdx - dx, 384 + 2 * dy, wm_edge_col());
            fill_flat(c, c->x[19], 640 + dx, -dy, fdx - dx, 384 + 2 * dy, wm_edge_col());
        }
        c->x[2] = (uint32_t)((int32_t)c->x[2] + dx);
        break;
    case 0x40fda8:  /* DrawPlayerIconList: the strip starts at 640 - 44 n (w26, +44 per icon): right-anchored */
        c->x[26] = (uint32_t)((int32_t)c->x[26] + dx);
        break;
    case 0x403408:  /* CalcPlayerIconTapIndex: SetTouchRect(x = 640 - 44 n + 44 i, ..): s0 = x, follows the drawn strip */
        c->v[0].f[0] += (float)dx;
        break;
    }
}

/* Field zoom-out: event effects placed in SCREEN coordinates (FieldClass::AddEffect flag 0x1000 = end 0, 0x2000 = end 1: no ToScreen, e.g.
 * the "Prologue" chapter card) are drawn at unit scale; effects on characters or map tiles shrink with the map. The 13 effect slots
 * (FieldClass+0x64, 0x30 each): +0 state, +8 flags (0x4 | 0x10 << end = on a character), +0x14 / +0x18 the ends' BTLACT index; an end's
 * MtxObjCtrl = GameClass+0x45570 + 0x840 * index (BTLACT +0x648, as FieldClass::MoveEffect 0x3c7a30), the slot's MtxEfcCtrl =
 * FieldClass+0x2d8 + 8 * slot (SetEffect 0x3c8690). A slot counts when an end is in screen coordinates and no end is on a character.
 * MtxEfcCtrl::Draw (DrawMapAll; the card's visual) and MtxObjCtrl::Draw (DrawEffect) run under the field's modelview (scales only, origin =
 * the view centre), so a scale of (zoomed / unzoomed view) around them undoes the zoom for these effects alone. */
static uint64_t g_scr_obj[39];
static int g_scr_n;
static float g_scr_sx, g_scr_sy, g_scr_tx, g_scr_ty;  /* tx, ty: the wide / tall view's margins (owner 12-18, the casino's Coins panel) */
static float g_far_sx, g_far_sy;  /* field zoom: DrawFar's backdrop (the sky in the 3D view) at unit scale, anchored at the view's top-left; 0 = off */
static void scr_effects_note(uint64_t field, float sx, float sy) {
    static int off = -1;  /* TEST FFD_NO_SCRFX: the zoom applies to them too (before / after shots) */
    if (off < 0) off = test_getenv("FFD_NO_SCRFX") != NULL;
    uint64_t gc = game_class();
    g_scr_n = 0;
    if (!gc || off) return;
    for (int i = 0; i < 13; i++) {
        uint64_t s = field + 0x64 + (uint64_t)i * 0x30;
        if (!rd32(s)) continue;
        uint32_t fl = rd32(s + 8);
        if (g_enh_log) { static uint32_t seen[13]; if (seen[i] != fl) rt_log("field zoom: f%d effect slot %d flags %#x\n", g_hook_frame, i, fl); seen[i] = fl; }
        if (!(fl & 0x3000) || ((fl & 4) && (fl & 0x10)) || ((fl & 8) && (fl & 0x20))) continue;  /* screen end, no character end */
        for (int e = 0; e < 2; e++) {
            uint32_t idx = rd32(s + 0x14 + 4 * (uint64_t)e);
            uint64_t o = idx < 13 ? rd64(gc + 0x45570 + (uint64_t)idx * 0x840) : 0;
            if (o) g_scr_obj[g_scr_n++] = o;
        }
        uint64_t efc = rd64(field + 0x2d8 + (uint64_t)i * 8);
        if (efc) g_scr_obj[g_scr_n++] = efc;
    }
    g_scr_sx = sx; g_scr_sy = sy;
    if (g_scr_n && g_enh_log) { static int last; if (last != g_scr_n) rt_log("field zoom: %d screen-coordinate effect object(s) at unit scale\n", g_scr_n); last = g_scr_n; }
}

/* the map extends its edges (mapedge.h): outdoor tileset with a black / empty outside chip, not 3D, no far picture, no wrapping layer,
 * not on the exclusion list; FFD_MAPEDGE_LOG prints the inputs once per map */
static int g_mapedge_kept;  /* the sides of the current map that keep the game's outside (mapedge_kept_sides) */
static int mapedge_map_on(uint64_t f) {
    uint64_t rec = rd64(f + 0xdc40), gc = game_class();
    int n = (int)rd32(f + 0xdc38), wrap = 0;
    for (int i = 0; rec && i < n && i < 8; i++) wrap |= rd8(rec + (uint64_t)i * 0x28 + 3) || rd8(rec + (uint64_t)i * 0x28 + 4);
    int scen = gc ? (int)rd32(gc + 0x19fe0) : -1, excl = gc && mapedge_excluded(scen, (int)rd32(f + 0xdc10));
    int on = rec && gc && mapedge_map_ok(rd32(f + 0xaf0) == 1, rd8(f + 0xdaf8), wrap, (int)rd32(f + 0xdab0), (int)rd32(f + 0xdc20), scen, (int)rd32(f + 0xdc10));
    g_mapedge_kept = on ? mapedge_kept_sides(scen, (int)rd32(f + 0xdc10)) : 0;
    static int last = -1, lastv = -1, logon = -1;
    if (logon < 0) logon = getenv("FFD_MAPEDGE_LOG") != NULL;
    if (logon && ((int)rd32(f + 0xdc10) != last || (int)rd32(f + 0xaf0) != lastv)) {  /* TEST (a map entry or a view-mode switch) */
        last = (int)rd32(f + 0xdc10); lastv = (int)rd32(f + 0xaf0);
        char r[64] = "";
        for (int i = 0, k = 0; rec && i < n && i < 4; i++) k += snprintf(r + k, sizeof r - (size_t)k, " %d%s%s", (int)rd32(rec + (uint64_t)i * 0x28 + 8),
                                                                     rd8(rec + (uint64_t)i * 0x28 + 3) ? "wx" : "", rd8(rec + (uint64_t)i * 0x28 + 4) ? "wy" : "");
        rt_log("mapedge: map %d %dx%d set %d chip %#x view %d far %d rates%s -> %s\n", last, (int)rd32(f + 0xdc18), (int)rd32(f + 0xdc1c), (int)rd32(f + 0xdab0),
               (int)rd32(f + 0xdc20), (int)rd32(f + 0xaf0), rd8(f + 0xdaf8), r, on ? "clamp" : excl ? "as the game (excluded)" : "as the game");
    }
    return on;
}

/* GetCurrentChipAnime's kinds: 0 loops (divides by the frame count n), 1 goes back and forth (by 2 * (n - 1)), others frame 0 */
static int enh_anime_ok(uint32_t kind, int n) { return kind > 1 || n >= 1 + (int)kind; }
static float enh_f32(uint32_t u) { float v; memcpy(&v, &u, 4); return v; }
static int g_party_wide;  /* DrawBorderWindow is drawing a party row that ws_party_row_w made wider (touch look, battle) */
int rt_enhance(ctx_t *c, uint64_t off) {
    static int in_drawchara, in_mapfield, in_fill, in_fill8, in_bsd, in_binit, in_bcmd, in_btlbg, in_btgt, in_world, in_wplace, in_finit, in_dmm, in_imic, in_dmi;
    switch (off) {
    case 0x37eb1c: pixpack_tag((const char *)c->x[1]); return 0;  /* MtxTexture::LoadTextureFromICPFile(tex, name, fm): Pixel mode's upload tag (pixpack.c) */
    case 0x3e82a0: textfit_layout_entry(c); return 0;  /* GameClass::DrawLayoutData(gfx, id, dx, dy): the record id (textfit.c) */
    case 0x3be308: {  /* FieldClass::GetUpdateChipIDOfPosition(field, layer w1, col w2, row w3): map edges outdoors (mapedge.h) */
        if (!g_mapedge_pass) return 0;
        uint64_t f = c->x[0];
        int layer = (int)(uint32_t)c->x[1], col = (int)(uint32_t)c->x[2], row = (int)(uint32_t)c->x[3];
        if (layer < 0 || layer >= (int)rd32(f + 0xdc38)) return 0;
        if (g_credits_pass) {  /* the end credits: the plain area behind the text (mapedge_cover); the other layers as everywhere */
            if (layer == g_credits_pass->layer) {
                mapedge_cover(g_credits_pass, &col, &row);
                c->x[2] = (uint64_t)(uint32_t)col; c->x[3] = (uint64_t)(uint32_t)row;
                return 0;
            }
            if (mapedge_page_end(g_credits_pass, layer, &col, &row)) { c->x[2] = (uint64_t)(uint32_t)col; c->x[3] = (uint64_t)(uint32_t)row; }
        }
        if (g_nowrap_pass) {  /* the slot game: past an edge or above / below the machine, its plain cells (mapedge_repeat) */
            mapedge_repeat((int)rd32(f + 0xdc18), layer, &col, &row);
            c->x[2] = (uint64_t)(uint32_t)col; c->x[3] = (uint64_t)(uint32_t)row;
            return 0;
        }
        {   /* findings 25 / 26, B83 (owner 12-14): every cell past the edge from the game's own tiles (edgeload.h); the B65 clamp below only
             * until the tables are ready, and on the 3D-view maps (mapedge_3d_ok). Sheet sets f + 0xdab0 + 0x10 i, view mode f + 0xaf0 */
            uint64_t gc = game_class();
            int w = (int)rd32(f + 0xdc18), h = (int)rd32(f + 0xdc1c);
            uint32_t cell;
            int r = gc && rd32(f + 0xaf0) != 1 && (col < 0 || row < 0 || col >= w || row >= h) ?
                    edge_cell((int)rd32(gc + 0x19fe0), (int)rd32(f + 0xdc10), layer, w, h, col, row, (int)rd32(f + 0xdab0), (int)rd32(f + 0xdac0), &cell) : 0;
            if (r == 1) {  /* Fable S1: an animated chip (info +0xc == 1) takes its current frame, as the game does inside the map
                            * (0x3be40c: GetCurrentChipAnimeOfChipID 0x3be7fc, a leaf that divides by the frame count and speed) */
                uint64_t info = cell ? rd64(rd64(rd64(f + 0xdaf0) + 8 * (uint64_t)(cell >> 8)) + 8 * (uint64_t)(cell & 0xff)) : 0;
                if (info && rd32(info + 0xc) == 1 && enh_anime_ok(rd32(info + 0x10), (int)rd32(info + 0x14))) {
                    uint64_t a[2] = {f, cell};
                    cell = (uint32_t)guest_call(c, IMG(0x3be7fc), 2, a);
                }
                c->x[0] = cell;
                return 1;
            }
            if (r == 3) return 0;  /* the game's own outside */
        }
        if (!mapedge_map_on(f)) return 0;
        if (mapedge_clamp((int)rd32(rd64(f + 0xdc40) + (uint64_t)layer * 0x28 + 8), (int)rd32(f + 0xdc18), (int)rd32(f + 0xdc1c), g_mapedge_kept, &col, &row)) {
            c->x[2] = (uint64_t)(uint32_t)col; c->x[3] = (uint64_t)(uint32_t)row;
        }
        return 0;
    }
    case 0x3bfed0: {  /* FieldClass::DrawChara(field, gfx, chara record): an actor parked outside the map is not drawn there (mapedge.h) */
        if (in_drawchara) return 0;
        {   static int wl = -1;  /* TEST FFD_WRAP_LOG=1: actors on an x-wrapping layer (finding 27) */
            if (wl < 0) wl = test_getenv("FFD_WRAP_LOG") != NULL;
            uint64_t f = c->x[0], ch = c->x[2], rec = rd64(f + 0xdc40); int L = (int)rd32(ch + 8);
            static int cnt;
            if (wl && rec && L >= 0 && L < (int)rd32(f + 0xdc38) && rd8(rec + (uint64_t)L * 0x28 + 3) && cnt++ < 400)
                rt_log("wrap: actor %#llx x %d+%d layer %d ls %d scroll %.1f half %.1f mapW %d\n", (unsigned long long)(ch - f), (int)rd32(ch + 0x34), (int)rd32(ch + 0x54), L,
                       (int)rd32(rd64(f + 0xdba8) + (uint64_t)L * 0x30), enh_f32(rd32(f + 0xfc14)), enh_f32(rd32(f + 0xc)), (int)rd32(f + 0xdc18) * 32);
        }
        if (!g_mapedge_pass) return 0;
        uint64_t f = c->x[0], ch = c->x[2];
        int x = (int)rd32(ch + 0x34) + (int)rd32(ch + 0x54), y = (int)rd32(ch + 0x58);
        if (ch == f + 0xc68) {  /* the player (record 0): B67 (records f + 0xc68 + 200 i, look index f + 0x9d78, GetCharaOfLook) */
            int look = (int)rd32(f + 0x9d78);
            uint64_t lr = f + 0xc68 + (uint64_t)(int64_t)look * 200;
            if (look > 0 && look < 0x40 && mapedge_player_parked(look, (int)rd32(ch + 0x54), (int)rd32(ch + 0x58), (int)rd32(lr + 0x54), (int)rd32(lr + 0x58))) {
                if (getenv("FFD_MAPEDGE_LOG")) { static int lm = -1; if (lm != (int)rd32(f + 0xdc10)) { lm = (int)rd32(f + 0xdc10); rt_log("mapedge: map %d player at %d,%d off the camera (look %d), not drawn\n", lm, (int)rd32(ch + 0x54), (int)rd32(ch + 0x58), look); } }
                return 1;
            }
        }
        if (ent_flat_fire(game_class() ? (int)rd32(game_class() + 0x19fe0) : -1, (int)rd32(f + 0xdc10), (int)rd32(ch))) return 1;
        ent_out eo = {0, 0, 0, 256};
        {   /* B68 (entrance.h): scripted walk-ins. A scene: one of the map's events (count f + 0xf3d8, stack depth *(f + 0xf420), root frames
             * **(*(f + 0xf418) + 8 i), IsRootEventActive / IsEventSync) active and not parallel;
             * the walk queue: int[32] at f + 0x7a68 + 0x80 * slot (record +0x50), next index +0x84, count +0x88 */
            int idx = (int)((ch - (f + 0xc68)) / 200), ev = 0, n = (int)rd32(f + 0xf3d8);
            uint64_t run = rd64(f + 0xf420), stk = rd64(f + 0xf418), lsa = rd64(f + 0xdba8);
            for (int i = 0; run && stk && i < n && i < 512 && !ev; i++)  /* a blocking scene: stack in use, root frame active (+0 = 1), not parallel (+0x10 = 0) */
                if ((int32_t)rd32(run + 4u * (uint64_t)i) > 0) { uint64_t fr = rd64(rd64(stk + 8u * (uint64_t)i)); ev = fr && rd32(fr) == 1 && rd32(fr + 16) == 0; }
            int L = (int)rd32(ch + 8), slot = (int)rd32(ch + 0x50), qi = (int)rd32(ch + 0x84), qn = (int)rd32(ch + 0x88), cmd = -1, n1 = -1;
            if (slot >= 0 && slot < 64 && qi >= 1 && qi <= qn && qn <= 32) {
                uint64_t q = f + 0x7a68 + 0x80u * (uint64_t)slot;
                cmd = (int)rd32(q + 4u * (uint64_t)(qi - 1)); n1 = 1;
                for (int j = qi; j < qn && (int)rd32(q + 4u * (uint64_t)j) == cmd; j++) n1++;
            }
            if (idx > 0 && idx < ENT_N && (ch - (f + 0xc68)) % 200 == 0 && lsa && L >= 0 && L < (int)rd32(f + 0xdc38) &&
                rd32(f + 0xaf0) != 1) {  /* Fable N5: not in the 3D view (view mode 1), whose picture is not the 2D camera's */
                float fx = enh_f32(rd32(f + 0xfc14)), fy = enh_f32(rd32(f + 0xfc18));
                int xr = ent_r32(ch + 0x34) + ent_r32(ch + 0x54), yr = ent_r32(ch + 0x58);  /* the real position (x / y may be motion-smoothed) */
                ent_in a = {idx, xr, yr, (int)rd32(ch + 0x74), (int)rd32(ch + 0x78), cmd, n1,
                            xr - ent_r32(lsa + (uint64_t)L * 0x30) - (int)fx, yr - ent_r32(lsa + (uint64_t)L * 0x30 + 4) - (int)fy, (int)fx, (int)fy,
                            (int)rd32(f + 0xdc18) * 32, (int)rd32(f + 0xdc1c) * 32, ev, 0, 0, x, y, (int)rd32(ch + 0xac), 0};
                {   int cx = xr / 32, cy = yr / 32, w = (int)rd32(f + 0xdc18), h = (int)rd32(f + 0xdc1c), n = (int)rd32(f + 0xdc38), any = 0;
                    uint64_t rec = rd64(f + 0xdc40);
                    for (int l = 0; rec && l < n && !any; l++) {  /* a layer that goes round both ways is the sky */
                        uint64_t r = rec + (uint64_t)l * 0x28, t = rd8(r) && !(rd8(r + 3) && rd8(r + 4)) ? rd64(r + 0x10) : 0;
                        any = t && cx >= 0 && cy >= 0 && cx < w && cy < h && rd8(t + 2 * ((uint64_t)cy * (uint64_t)w + (uint64_t)cx));
                    }
                    a.nowhere = rec && xr >= 0 && yr >= 0 && cx < w && cy < h && !any; }
                a.done = rd32(ch + 0x88) <= rd32(ch + 0x84) && rd32(ch + 0x68) <= rd32(ch + 0x44);  /* B97: MoveCharaEvent 0x3b7c84's "walk over" */
                if (ev && (g_ent.s[idx].mode == 0 || g_ent.s[idx].mode == 4)) {  /* B86: a step-on event (boot 6) whose rect holds its cell: the map's
                                                                                 * event headers (*(FieldClass+0xf3e0), count +0xf3d8; id BE16 +0, rect +2..+5, boot +8) */
                    uint64_t arr = rd64(f + 0xf3e0);  /* a pointer to the array (GetEventData 0x3cf800: ldr x8, [x0, #0xf3e0]; ldr x0, [x8, w1, sxtw #3]) */
                    int n = arr ? (int)rd32(f + 0xf3d8) : 0, cx = x / 32, cy = y / 32, id = (int)(rd32(ch) & 0xffff);
                    for (int i = 0; i < n && i < 512 && !a.door; i++) {
                        uint64_t hp = rd64(arr + 8u * (uint64_t)i);
                        if (!hp || rd8(hp + 8) != 6 || (rd8(hp) << 8 | rd8(hp + 1)) == id) continue;
                        int ex = rd8(hp + 2), ey = rd8(hp + 3), ew = rd8(hp + 4), eh = rd8(hp + 5);
                        a.door = cx >= ex && cx < ex + (ew ? ew : 1) && cy >= ey && cy < ey + (eh ? eh : 1);
                    }
                }
                int m0 = g_ent.s[idx].mode, w0 = g_ent.s[idx].why;
                eo = ent_actor(&a);
                if (w0 != g_ent.s[idx].why && test_getenv("FFD_ENT_LOG")) rt_log("ent: map %d frame %d actor %d eid %d rejected (%s) at %d,%d rel %d,%d\n", g_ent.map, g_ent.frame, idx, (int)rd32(ch),
                                                                                   g_ent.s[idx].why == 1 ? "seen before" : g_ent.s[idx].why == 3 ? "on a map exit" : "camera moving", a.x, a.y, a.relx, a.rely);
                {   static int el = -1;  /* TEST FFD_ENT_LOG=1: walk-in mode changes */
                    if (el < 0) el = test_getenv("FFD_ENT_LOG") != NULL;
                    if (el && g_ent.frame % 120 == 0) rt_log("entin: frame %d actor %d at %d,%d rel %d,%d half %d,%d ev %d state %d act %d slot %d qi %d qn %d\n", g_ent.frame, idx, a.x, a.y, a.relx, a.rely, a.halfw, a.halfh, ev, a.state, a.action, slot, qi, qn);
                    if (el && m0 != g_ent.s[idx].mode) rt_log("ent: map %d frame %d actor %d eid %d mode %d -> %d at %d,%d rel %d,%d ev %d state %d act %d cmd %d n1 %d e %d tick %d\n", g_ent.map, g_ent.frame, idx, (int)rd32(ch), m0,
                                                              g_ent.s[idx].mode, a.x, a.y, a.relx, a.rely, ev, a.state, a.action, cmd, n1, g_ent.s[idx].e, g_ent.tick);
                }
                if (eo.skip) return 1;
            }
        }
        if (mapedge_map_on(f) && mapedge_actor_outside(x, y, (int)rd32(f + 0xdc18), (int)rd32(f + 0xdc1c), g_mapedge_kept)) {
            if (getenv("FFD_MAPEDGE_LOG")) { static uint64_t last; if (last != ch) { last = ch; rt_log("mapedge: map %d actor %#llx at %d,%d outside, not drawn\n", (int)rd32(f + 0xdc10), (unsigned long long)(ch - f), x, y); } }
            return 1;
        }
        {   /* finding 27: an actor on a wrapping layer, the copy nearest the view's centre (mapedge_wrap_shift; the layer scroll at
             * *(f + 0xdba8) + 0x30 * layer (x, y), the view offset at f + 0xfc14 / 0xfc18 (floats), the map at f + 0xdc18 / 0xdc1c cells) */
            uint64_t rec = rd64(f + 0xdc40), lsa = rd64(f + 0xdba8);
            int L = (int)rd32(ch + 8);
            if (!rec || !lsa || L < 0 || L >= (int)rd32(f + 0xdc38)) return 0;
            float fx = enh_f32(rd32(f + 0xfc14)), fy = enh_f32(rd32(f + 0xfc18));
            int sx = rd8(rec + (uint64_t)L * 0x28 + 3) ? mapedge_wrap_shift((int)fx, (int)rd32(f + 0xdc18) * 32) : 0;
            int sy = rd8(rec + (uint64_t)L * 0x28 + 4) ? mapedge_wrap_shift((int)fy, (int)rd32(f + 0xdc1c) * 32) : 0;
            {   int wx = 0, wy = 0, n = (int)rd32(f + 0xdc38);  /* layers that do not go round */
                for (int l = 0; l < n; l++) if (rd8(rec + (uint64_t)l * 0x28)) { wx |= !rd8(rec + (uint64_t)l * 0x28 + 3); wy |= !rd8(rec + (uint64_t)l * 0x28 + 4); }
                if ((wx && rd8(rec + (uint64_t)L * 0x28 + 3) && mapedge_wrap_copy(x - (int)rd32(lsa + (uint64_t)L * 0x30), (int)fx, (int)rd32(f + 0xdc18) * 32, 336)) ||
                    (wy && rd8(rec + (uint64_t)L * 0x28 + 4) && mapedge_wrap_copy(y - (int)rd32(lsa + (uint64_t)L * 0x30 + 4), (int)fy, (int)rd32(f + 0xdc1c) * 32, 208))) return 1; }
            if (!sx && !sy && !eo.dx && !eo.dy && eo.alpha >= 256) return 0;
            uint64_t la = lsa + (uint64_t)L * 0x30;
            int lx = (int)rd32(la), ly = (int)rd32(la + 4), px = (int)rd32(ch + 0x54), py = (int)rd32(ch + 0x58), al = (int)rd32(ch + 0x6c);
            float nx = fx - (float)sx, ny = fy - (float)sy;
            wr32(la, lx + sx); wr32(la + 4, ly + sy); memcpy((void *)(uintptr_t)(f + 0xfc14), &nx, 4); memcpy((void *)(uintptr_t)(f + 0xfc18), &ny, 4);
            wr32(ch + 0x54, px + eo.dx); wr32(ch + 0x58, py + eo.dy); wr32(ch + 0x6c, al * eo.alpha / 256);  /* B68: draw offset / fade (+0x6c = the alpha DrawChara passes on) */
            call_body(c, off, &in_drawchara);
            wr32(la, lx); wr32(la + 4, ly); memcpy((void *)(uintptr_t)(f + 0xfc14), &fx, 4); memcpy((void *)(uintptr_t)(f + 0xfc18), &fy, 4);
            wr32(ch + 0x54, px); wr32(ch + 0x58, py); wr32(ch + 0x6c, al);
            return 1;
        }
    }
    case 0x3b0328: {  /* FieldClass::SceneDraw(field, gfx): the field opts in to the wide frame */
        gl1_tint_map((int)rd32(c->x[0] + 0xdc10));  /* TEST FFD_TINT_LOG: the map id */
        {   /* B68 walk-ins (entrance.h): the camera = the scroll of the first layer without an auto-scroll rate (+0x10 / +0x14; a sky or
             * snow layer drifts on its own) */
            uint64_t lsa = rd64(c->x[0] + 0xdba8), la = 0; int nl = (int)rd32(c->x[0] + 0xdc38);
            for (int i = 0; lsa && i < nl && i < 8 && !la; i++) if (!rd32(lsa + 0x30u * (uint64_t)i + 0x10) && !rd32(lsa + 0x30u * (uint64_t)i + 0x14)) la = lsa + 0x30u * (uint64_t)i;
            int look = (int)rd32(c->x[0] + 0x9d78); uint64_t lr = c->x[0] + 0xc68 + 200u * (uint64_t)(look >= 0 && look < 64 ? look : 0);
            ent_new_frame((int)rd32(c->x[0] + 0xdc10), (la ? ent_r32(la) : 0) - ent_r32(lr + 0x54), (la ? ent_r32(la + 4) : 0) - ent_r32(lr + 0x58), look); }
        {   static int el = -1; if (el < 0) el = test_getenv("FFD_ENT_LOG") != NULL;  /* TEST: the running events and their root frames */
            uint64_t f = c->x[0], run = rd64(f + 0xf420), stk = rd64(f + 0xf418); int n = (int)rd32(f + 0xf3d8);
            if (el && (g_ent.frame < 40 || g_ent.frame % 30 == 0) && run && stk) { char b[512]; int k = 0;
                for (int i = 0; i < n && i < 256 && k < 480; i++) if ((int32_t)rd32(run + 4u * (uint64_t)i) > 0) {
                    uint64_t fr = rd64(rd64(stk + 8u * (uint64_t)i));
                    k += snprintf(b + k, sizeof b - (size_t)k, " %d:%d/%d/%d", i, (int)rd32(run + 4u * (uint64_t)i), fr ? (int)rd32(fr) : -9, fr ? (int)rd32(fr + 16) : -9); }
                b[k] = 0; rt_log("evs: frame %d%s\n", g_ent.frame, b); } }
        if (g_enh_log) {  /* B28 item 1: FieldClass+0xaf0 (view mode, 1 = 3D) per map */
            static int last_map = -1, last_vm = -1;
            int map = rd32(c->x[0] + 0xdc10), vm = rd32(c->x[0] + 0xaf0);
            if (map != last_map || vm != last_vm) {
                uint64_t gc = game_class();
                rt_log("enh: field map %d scenario %d view mode (+0xaf0) %d requested (+0xaf4) %d\n", map, gc ? rd32(gc + 0x19fe0) : -1, vm, rd32(c->x[0] + 0xaf4));
                last_map = map; last_vm = vm;
            }
        }
        uint64_t dst = rd64(c->x[1] + 8);
        int w = dst ? ws_width(rd32(dst), rd32(dst + 4)) : 640;
        g_ws_frame = w > 640 ? w : 0;
        g_ws_frame_h = dst ? ws_view_h(ws_axes(g_ws_aspect, rd32(dst), rd32(dst + 4)).fy) : 0;  /* order B: field rows */
        return 0;
    }
    case 0x3c6f58: {  /* FieldClass::DrawSentence(field, gfx): the end credits' names in the middle of their half; 16 slots of 0x48 from +0x5bc, x at +0x2c (its clip box goes along) */
        static int in_sentence;
        const uint64_t f = c->x[0], gc = game_class();
        if (in_sentence || !g_credits_dx || !gc || !mapedge_credits((int)rd32(gc + 0x19fe0), (int)rd32(f + 0xdc10))) return 0;
        const uint32_t dx = (uint32_t)g_credits_dx;
        for (uint64_t i = 0, x = f + 0x5bc + 0x2c; i < 16; i++, x += 0x48) wr32(x, rd32(x) + dx);
        call_body(c, off, &in_sentence);
        for (uint64_t i = 0, x = f + 0x5bc + 0x2c; i < 16; i++, x += 0x48) wr32(x, rd32(x) - dx);
        return 1;
    }
    case 0x3beb1c: {  /* FieldClass::DrawMapField(field, gfx, zoom): the field pass, at W */
        if (!in_mapfield) g_credits_dx = 0;
        /* B154: the world map's haze (+0xf9d0, read by Set3DFog, called only from here) in the colour of the i-mode Dusk sky; the game's back after */
        static int in_haze;
        if (!in_haze && !in_mapfield) {
            uint64_t field = c->x[0];
            uint32_t was = rd32(field + 0xf9d0), now = pixpack_haze(was);
            if (now != was) {
                wr32(field + 0xf9d0, now);
                call_body(c, off, &in_haze);
                wr32(field + 0xf9d0, was);
                return 1;
            }
        }
        /* field zoom-out (docs/FIELD-ZOOM.md, setting field_zoom): the view size is z x the canvas, the viewport stays the canvas, so the
         * pass covers z times more map; the HUD and the windows are drawn outside this pass and keep their size. The card game (scenario
         * GameClass+0x19fe0 = 7, map FieldClass+0xdc10 = 350) stays at 1x: its touch test (SetTriggerKeyPush) assumes unit scale. */
        float zoom = gl1_field_zoom();
        if (zoom != 1.0f) { uint64_t gc = game_class(); if (gc && rd32(gc + 0x19fe0) == 7 && rd32(c->x[0] + 0xdc10) == 350) zoom = 1.0f; }
        if (in_mapfield || (!g_ws_frame && !g_ws_frame_h && zoom == 1.0f)) return 0;
        uint64_t field = c->x[0];
        int vw = g_ws_frame ? g_ws_frame : 640, vh = g_ws_frame_h ? g_ws_frame_h : 384;
        /* zoomed: the cap follows the zoomed view (ws_field_prim_cap); zoom off: the widescreen cap as before */
        const float zw = zoom != 1.0f ? ws_zoom_view(vw, zoom) : (float)vw, zh = zoom != 1.0f ? ws_zoom_view(vh, zoom) : (float)vh;
        int cap = zoom != 1.0f ? ws_field_prim_cap(zw, zh, FIELD_PRIM_CAP) : FIELD_PRIM_CAP;
        uint64_t prims = rd64(field + 0xdbb0);  /* 8 tile batches (MtxPrimitive, 0x60 each), FieldSceneInit */
        for (int i = 0; prims && i < 8; i++)
            if ((int)rd32(prims + (uint64_t)i * 0x60 + 0x48) < cap) {  /* +0x48 = capacity; Vertex3f drops past it */
                uint64_t a[4] = {prims + (uint64_t)i * 0x60, 4, 1, (uint64_t)cap};
                call_saved(c, IMG(0x377714), 4, a);  /* MtxPrimitive::Init(4, 1, cap), as FieldSceneInit with 0xccc */
                if (i == 7) rt_log("widescreen: field tile batches raised to %d vertices\n", cap);
            }
        float prev = g_wide_now, prev_y = g_wide_now_y;
        /* not in the 3D view. Zoomed: at unit scale. Wide / tall view (owner 12-18, B: docs/decomp/FIELD-HUD-EFFECTS.md): MoveScript placed
         * the screen ends for a 640 x 384 view, so they sat at the wide view's corner (the casino's Coins panel at the screen corner, its
         * SENTENCE text in the centred box); moved by the view's margins, as the original's (viewW - 640) / 2 */
        if ((zoom != 1.0f || vw != 640 || vh != 384) && rd32(field + 0xaf0) != 1) {
            g_scr_tx = (zw - 640) * 0.5f; g_scr_ty = (zh - 384) * 0.5f;  /* the pass draws them from the (zoomed) view's centre: its own size, not the plain one */
            scr_effects_note(field, zw / (float)vw, zh / (float)vh);
        }
        if (zoom != 1.0f) g_far_sx = zw / (float)vw, g_far_sy = zh / (float)vh;
        if (g_ws_frame || zoom != 1.0f) {
            wrf(field + 0xc, zw);  /* view width; SceneDraw wrote 640 at its start, logic reads it until then */
            set_wide(vw / 640.0f);
        }
        if (g_ws_frame_h || zoom != 1.0f) {  /* order B: view height (+0x10, the pair's second float), the pass grows vertically */
            wrf(field + 0x10, zh);
            set_wide_y(vh / 384.0f);
        }
        g_mapedge_pass = 1;  /* map edges outdoors (mapedge.h): only in this wider / zoomed pass */
        uint8_t wx[8] = {0};
        uint64_t lrec = rd64(field + 0xdc40);
        int nl = (int)rd32(field + 0xdc38);
        g_nowrap_pass = lrec && mapedge_nowrap_map((int)rd32(field + 0xdc10));  /* the slot game: no x wrap in this pass (mapedge.h) */
        for (int i = 0; g_nowrap_pass && i < nl && i < 8; i++) { wx[i] = (uint8_t)rd8(lrec + (uint64_t)i * 0x28 + 3); *(uint8_t *)(uintptr_t)(lrec + (uint64_t)i * 0x28 + 3) = 0; }
        const uint64_t gc_ = game_class();
        g_credits_pass = lrec && gc_ ? mapedge_credits((int)rd32(gc_ + 0x19fe0), (int)rd32(field + 0xdc10)) : NULL;
        if (g_credits_pass && g_credits_pass->layer >= nl) g_credits_pass = NULL;
        if (g_credits_pass) {
            int dw = 0, dh = 0;
            gl1_window_size(&dw, &dh);
            g_credits_dx = mapedge_credits_dx(g_credits_pass, vw, zw, ws_side_inset_u(dw, dh, ws_pixel_k(dw, dh)));
        }
        uint8_t *const cx = g_credits_pass ? (uint8_t *)(uintptr_t)(lrec + (uint64_t)g_credits_pass->layer * 0x28 + 3) : NULL, cx_was = cx ? *cx : 0;
        uint8_t *const ex = g_credits_pass && g_credits_pass->end ? (uint8_t *)(uintptr_t)(lrec + 3) : NULL, ex_was = ex ? *ex : 0;  /* (its lowest layer: mapedge_page_end needs the column before the repeat) */
        if (cx) *cx = 0;
        if (ex) *ex = 0;
        call_body(c, off, &in_mapfield);
        if (ex) *ex = ex_was;
        if (cx) *cx = cx_was;
        g_credits_pass = NULL;
        for (int i = 0; g_nowrap_pass && i < nl && i < 8; i++) *(uint8_t *)(uintptr_t)(lrec + (uint64_t)i * 0x28 + 3) = wx[i];
        g_nowrap_pass = 0;
        g_mapedge_pass = 0;
        g_scr_n = 0;
        g_far_sx = g_far_sy = 0;
        if (zoom != 1.0f && prims) {  /* the batch fill (+0x14 = vertices this frame): a new peak per cap is logged; FULL = tiles dropped */
            static int peak, peak_cap;
            int fill = 0;
            for (int i = 0; i < 8; i++) { int n = (int)rd32(prims + (uint64_t)i * 0x60 + 0x14); if (n > fill) fill = n; }
            if (peak_cap != cap) peak = 0, peak_cap = cap;
            if (fill > peak && (fill >= cap || fill >= peak + cap / 16)) {
                rt_log("field zoom %.2f: tile batch fill %d / %d vertices (view %.0f x %.0f)%s\n", zoom, fill, cap, zw, zh, fill >= cap ? " FULL" : "");
                peak = fill;
            }
        }
        if (g_ws_frame || zoom != 1.0f) set_wide(prev);
        if (g_ws_frame_h || zoom != 1.0f) set_wide_y(prev_y);
        return 1;
    }
    /* motion smoothing of the menus (B153 part 2, interp_more.h interp_more_small): the scroll x / y of a list, not while a finger drags it; the page
     * slide (160 a step; state 2 = under the finger) and the item window's scroll of a menu page or a shop */
    case 0x3f4980: case 0x3f6124: {
        static int in_list[2];
        const int j = off == 0x3f4980 ? 0 : 1;
        if (in_list[j] || !g_interp_smooth || !c->x[0]) return 0;
        uint8_t *l = (uint8_t *)(uintptr_t)c->x[0];
        const float thr = (j ? l[0xb8] && l[0xba] : l[0xe4] && l[0xe6]) ? 0 : 64;
        const im_val_t v[2] = {{l + 0x50, IM_F32, 0, thr}, {l + 0x54, IM_F32, 0, thr}};
        im_undo_t u;
        if (!interp_more_small((uintptr_t)l, v, 2, &u)) return 0;
        call_body(c, off, &in_list[j]);
        interp_more_small_end(&u);
        return 1;
    }
    case 0x409c50: case 0x407ca8: {
        static int in_page;
        if (in_page || !g_interp_smooth || !c->x[0]) return 0;
        uint8_t *m = (uint8_t *)(uintptr_t)c->x[0];
        const im_val_t v[2] = {{m + 0xbd4, IM_I32, 0, m[0xbd0] == 2 ? 0 : 200}, {m + 0xbe4, IM_I32, 0, interp_more_itemscroll_thr((uint32_t)rd32(c->x[0] + 0xc00), m[0xbcc], rdf(c->x[0] + 0xc08))}};
        im_undo_t u;
        if (!interp_more_small((uintptr_t)m + 0xbd4, v, 2, &u)) return 0;
        call_body(c, off, &in_page);
        interp_more_small_end(&u);
        return 1;
    }
    case 0x376a58:    /* MtxObjCtrl::Draw(obj, gfx) */
    case 0x36cd44: {  /* MtxEfcCtrl::Draw(efc, gfx, matrix): a screen-coordinate effect while the field is zoomed or wide (scr_effects_note) */
        static int in_objdraw, in_efcdraw;
        int *in = off == 0x376a58 ? &in_objdraw : &in_efcdraw;
        /* motion smoothing of effects and damage numbers (B153 part 1, interp_more.h): the outer ctrl only; a nested effect follows its layer */
        static int in_efcsm;
        if (off == 0x36cd44 && !in_efcsm && !in_efcdraw && g_interp_smooth && rd64(c->x[0] + 0x48)) {
            uint64_t o = c->x[0], la = rd64(o + 0x108);
            im_efc_t e = {(uintptr_t)o, (uintptr_t)la, rd64(o + 0x48), (uint8_t *)(uintptr_t)(o + 0x20), (uint8_t *)(uintptr_t)(o + 0x34), (uint8_t *)(uintptr_t)la, (int)rd32(o + 0x54)};
            int k = interp_more_efc(&e);
            call_body(c, off, &in_efcsm);  /* (always inside: a nested ctrl computes its layers in the draw, it is never blended) */
            if (k) interp_more_efc_end();
            return 1;
        }
        if (*in || !g_scr_n) return 0;
        uint64_t obj = c->x[0], gfx = c->x[1];
        int hit = 0;
        for (int i = 0; i < g_scr_n; i++) hit |= g_scr_obj[i] == obj;
        if (!hit) return 0;
        gfx_matrix_g(c, gfx, 0, 0);  /* PushMatrix */
        gfx_scale(c, gfx, g_scr_sx, g_scr_sy);
        if (g_scr_tx != 0 || g_scr_ty != 0) gfx_matrix_gy(c, gfx, 1, g_scr_tx, g_scr_ty);  /* after the scale: canvas units at any zoom */
        /* owner 12-19: the Coins box (7:45) is bigger than it looks: it starts left of and above the original screen, which hid that part;
         * moved into the wide view it showed in the margins. Clipped to the original screen (the centred 640 x 384), as on the device */
        static int no_clip = -1;  /* TEST FFD_NO_SCRFX_CLIP=1: no clip (before shots) */
        if (no_clip < 0) no_clip = test_getenv("FFD_NO_SCRFX_CLIP") != NULL;
        int clip = !no_clip && (g_scr_tx != 0 || g_scr_ty != 0) && !rd8(gfx + 0x4e0);  /* not inside a scissor of the game's */
        /* owner 12-23: an effect that tints the whole screen is no box; the clip cut the tint (0x372c4c below) at the original screen, and the
         * picture some lay under it (6:53, the Underwater Temple) */
        if (clip && off == 0x36cd44 && rd64(obj + 0x48) && rd64(obj + 0x58) && rd64(obj + 0x108)) {
            const int t = ws_efc_tints((const uint8_t *)(uintptr_t)rd64(obj + 0x58), (const uint8_t *)(uintptr_t)rd64(obj + 0x108), (int)rd32(obj + 0x54));
            const float k = t == 2 ? ws_efc_cover(640.0f + 2.0f * g_scr_tx) : 1.0f;
            if (t) clip = 0;
            if (k > 1.0f) { gfx_matrix_gy(c, gfx, 1, (k - 1.0f) * g_scr_tx, (k - 1.0f) * g_scr_ty); gfx_scale(c, gfx, k, k); }  /* around the view's centre, the pass's origin */
        }
        if (clip) gfx_scissor(c, gfx, 1, 0, 0, 640, 384);  /* the port's scissor counts from the centred screen (gl1) */
        call_body(c, off, in);
        if (clip) gfx_scissor(c, gfx, 0, 0, 0, 0, 0);
        gfx_matrix_g(c, gfx, 2, 0);  /* PopMatrix */
        return 1;
    }
    case 0x372c4c:    /* MtxGraphics3D::FillRect(gfx, x, y, w, h) */
    case 0x372d44: {  /* MtxGraphics3D::FillRect(gfx, x, y, w, h, c0, c1, c2, c3): corners TL, TR, BL, BR */
        /* B26's edge rule on the wide canvas (the clip rectangle already reaches the margins): a rect touching the left
         * edge (x <= 0) reaches -dx, one touching the right edge (x + w >= 640) reaches 640 + dx. A plain fill grows;
         * a 4-colour fill (the menu gradient, DrawMenuBG and its two copies) keeps its rect and gets flat strips of its
         * edge colours beside it instead of a stretched gradient. Inside the field pass (its own wide viewport and
         * centred ortho) nothing changes. */
        /* Order B: the same rule on y for windows narrower than 5:3 (y <= 0 reaches -dy, y + h >= 384 reaches 384 + dy);
         * the shared grid (wsaxis.h) makes the strips. The bleed guards stop both axes. */
        int *inside = off == 0x372c4c ? &in_fill : &in_fill8;
        if (off == 0x372d44 && (c->x[30] - IMG(0) == 0x3e1a90 || c->x[30] - IMG(0) == 0x3e1ac4) && menu_bands_fill(c)) return 1;
        if (off == 0x372d44 && g_in_battle && !ctrlui_active() && (int32_t)c->x[1] == 171 && (int32_t)c->x[3] == 464
            && (c->x[30] - IMG(0) == 0x3ea050 || c->x[30] - IMG(0) == 0x3ea078))
            c->x[3] = (uint32_t)(586 + ws_ui_dx() - 171 < 464 ? 586 + ws_ui_dx() - 171 : 464);  /* never longer than the game's (Full) */  /* owner 12-18: the touch look's selected party row ends at the closed side tab (586 + dx),
                                                            * not under the half-transparent tab (1.1.3: enhance113.c hk_fill8) */
        if (off == 0x372d44 && g_party_wide && (c->x[30] - IMG(0) == 0x3ea050 || c->x[30] - IMG(0) == 0x3ea078)) return 0;  /* a widened party row: its width is right, no edge rule */
        /* owner 12-14 (map 2116 teal block): an effect's full-screen fill (MtxEfcData::Draw, a screen tint around the effect's origin,
         * -800 .. 800 here) covers one original screen; on the wide / zoomed field view it stopped short (right / bottom). Any effect fill at
         * least a screen big grows by 4000 units each way: it covers every view, the viewport clips it (1.1.3: enhance113.c hk_fill5) */
        static int no_tint_fix = -1;  /* TEST FFD_NO_TINT_FIX=1: the game's rect (the tint sweep's before) */
        if (no_tint_fix < 0) no_tint_fix = test_getenv("FFD_NO_TINT_FIX") != NULL;
        if (g_enh_log && off == 0x372c4c && !*inside && c->x[30] - IMG(0) == 0x36cb64) rt_log("enh: effect fill %d %d %d %d\n", (int32_t)c->x[1], (int32_t)c->x[2], (int32_t)c->x[3], (int32_t)c->x[4]);
        if (!no_tint_fix && off == 0x372c4c && !*inside && c->x[30] - IMG(0) == 0x36cb64 && (int32_t)c->x[3] >= 640 && (int32_t)c->x[4] >= 384) {
            c->x[1] = (uint64_t)(uint32_t)((int32_t)c->x[1] - 4000); c->x[2] = (uint64_t)(uint32_t)((int32_t)c->x[2] - 4000);
            c->x[3] = (uint64_t)(uint32_t)((int32_t)c->x[3] + 8000); c->x[4] = (uint64_t)(uint32_t)((int32_t)c->x[4] + 8000);
            return 0;
        }
        if (*inside || g_in_money || g_band_nobleed || g_bmsg_nofill || g_raw_fill || g_wide_now > 1.0f || g_wide_now_y > 1.0f) return 0;
        /* BACKLOG #9: a menu page moved down (padui_menu_off_u) reaches that much further up and down (the strip above the moved box) */
        int32_t dx = g_ws_frame && g_ws_fx > 640.0f ? (int32_t)ceilf((g_ws_fx - 640.0f) * 0.5f) : 0, dy = ws_dy() + padui_menu_off_u();
        if (!dx && !dy) return 0;
        int32_t x = (int32_t)c->x[1], y = (int32_t)c->x[2], w = (int32_t)c->x[3], h = (int32_t)c->x[4];
        if (off == 0x372c4c && !(ws_touch_l(x) && ws_touch_r(x, w)) && dx > ws_ui_dx()) dx = ws_ui_dx();  /* owner 12-11: a plain fill on one edge is part of a window
                                                                                         * (16:9 box); a full-width one is a background */
        if (!ws_fill_hit(x, y, w, h, dx, dy) || cmdlay_pick_fill(x, y, w, h)) return 0;
        uint64_t from = c->x[30] - IMG(0);
        if (g_enh_log) rt_log("enh: fill%s %d %d %d %d from %#llx\n", off == 0x372c4c ? "" : "4", x, y, w, h, (unsigned long long)from);
        /* ORCH 12-13 (W, owner settings): DrawMagic's (0, 140, 640, 196) and DrawJob's (0, 160, 640, 176) dark fills sit behind the list
         * windows inside the box; grown to the edges they showed as dark side strips beside the panels. They stay in the box (1.1.3 twin:
         * enhance113.c hk_fill5) */
        if (off == 0x372c4c && (from == 0x40d674 || from == 0x40b584)) return 0;
        if (off == 0x372c4c) {
            int gx = x, gy = y, gw = w, gh = h;
            ws_fill_grow(&gx, &gy, &gw, &gh, dx, dy);
            c->x[1] = (uint32_t)gx; c->x[2] = (uint32_t)gy; c->x[3] = (uint32_t)gw; c->x[4] = (uint32_t)gh;
            call_body(c, off, inside);
            return 1;
        }
        uint64_t sv[8], sp = c->sp, p8 = rd64(sp);  /* arguments: x0..x7 and the 8th (colour 3) on the stack */
        memcpy(sv, c->x, sizeof sv);
        uint32_t col[4] = {(uint32_t)sv[5], (uint32_t)sv[6], (uint32_t)sv[7], (uint32_t)p8};
        ws_cell_t cell[8];
        int n = ws_fill_cells(x, y, w, h, dx, dy, col, cell);
        for (int i = 0; i < n; i++) {
            memcpy(c->x, sv, sizeof sv);
            c->x[1] = (uint32_t)cell[i].x; c->x[2] = (uint32_t)cell[i].y; c->x[3] = (uint32_t)cell[i].w; c->x[4] = (uint32_t)cell[i].h;
            c->x[5] = cell[i].c[0]; c->x[6] = cell[i].c[1]; c->x[7] = cell[i].c[2]; wr64(sp, cell[i].c[3]);
            call_body(c, off, inside);
            wr64(sp, p8);
        }
        memcpy(c->x, sv, sizeof sv);
        return 0;  /* then the original rect */
    }
    case 0x403140: {  /* MenuClass::MoveSlide(menu): state 3 slides the page offset (+0xbd4, the dx of DrawLayoutData) by 160 a
                       * step until |off| >= 640, then sets off = dir * 640 (page width). On the wide canvas the old page must
                       * leave the whole picture: N = 160 * ceil((640 + dx) / 160), a multiple of 160 so state 5 still reaches 0. */
        uint64_t m = c->x[0];
        if (!g_ws_frame || g_ws_fx <= 640.0f || rd32(m + 0xbd0) != 3) return 0;
        int32_t dx = (int32_t)ceilf((g_ws_fx - 640.0f) * 0.5f), n = 160 * ((640 + dx + 159) / 160);
        int32_t off = rd32(m + 0xbd4), dir = rd32(m + 0xbd8);
        if (abs(off) < n) wr32(m + 0xbd4, off + dir * 0xa0);
        else { wr32(m + 0xbd4, dir * n); wr32(m + 0xbd0, 4); }
        return 1;
    }
    case 0x386d64: {  /* BattleClass::DrawBtlBg(battle, gfx): the picture (btlbg, one image ~654 wide, drawn centred and scaled by the
                       * zoom intro 1.0..1.25) gets a mirrored copy beside each edge, so the margins show the picture's own edges
                       * continuing. The copies use the original's position / scale / tint / shake arithmetic. */
        int dx = ws_dx(), dy = ws_dy();
        if (in_btlbg || (!dx && (!dy || ws_btlbg_mode() == WS_BTLBG_OFF) && !pixpack_on())) return 0;
        uint64_t bc = c->x[0], gfx = c->x[1];
        uint64_t a1[1] = {0xc}, x[32], sp = c->sp;
        vreg_t v[32];
        memcpy(x, c->x, sizeof x);
        memcpy(v, c->v, sizeof v);
        uint64_t tex = guest_call(c, IMG(0x3d6674), 1, a1);  /* GetTexture(0xc) */
        memcpy(c->x, x, sizeof x);
        memcpy(c->v, v, sizeof v);
        c->sp = sp;
        int ok = tex && rd32(tex + 4);
        float x0 = 0, y0 = 0, W = 0, H = 0, iw = 0, ih = 0;
        uint32_t col = 0xffffffffu;
        if (ok) {
            int32_t cnt = rd32(bc + 0x6df0);
            float sc = 1.0f, shx = 0, shy = 0;
            if (rd32(bc + 0xe4) & 1) { shx = (float)rd32(bc + 0xe8); shy = (float)rd32(bc + 0xec); }
            if (rd32(bc + 0x6de8) == 1) {  /* the fade-in zoom 1.25 -> 1.0, tinted */
                float k = (float)(10 - cnt) * 0.25f / 10.0f;
                k = k < 0.25f ? k : 0.25f;
                k = k > 0.0f ? k : 0.0f;
                sc = k + 1.0f;
                int t = (cnt << 7) / 10 + 0x80;
                col = (uint32_t)(t < 0xff ? t : 0xff) | 0xffffff00u;
            }
            if (pixpack_on() && gl1_tex_pack_active((uint32_t)rd32(tex + 4))) {  /* Pixel mode phase 2: the i-mode picture at exactly 2x */
                pixel_btlbg(c, gfx, tex, sc, shx, shy, col, dx, dy);
                btlbg_rest(c, bc, gfx);
                return 1;
            }
            if (!dx && (!dy || ws_btlbg_mode() == WS_BTLBG_OFF)) { call_body(c, off, &in_btlbg); return 1; }
            iw = (float)rd32(tex + 0x38); ih = (float)rd32(tex + 0x3c);
            float w4 = (float)(rd32(tex + 0x38) + 4);
            x0 = (float)(int)(shx + fmaf(-w4, sc, 640.0f) * 0.5f);
            y0 = (float)(int)(shy + fmaf(-ih, sc, 384.0f) * 0.5f);
            W = sc * w4; H = sc * ih;
            if (g_enh_log) rt_log("enh: btlbg x0 %g W %g sc %g iw %g col %08x\n", x0, W, sc, iw, col);
            /* All three quads (the original's place, and a mirrored copy beside each edge) are drawn here with the same
             * geometry the original uses (x0 integer, W = scale * (iw + 4), u 0..iw over it: byte-identical inside, checked).
             * The picture's outermost texels blend (bilinear) with the empty texels beside the content rect, a dark line on
             * the original's right edge and at every seam. So the u range is inset by half a texel on both ends (0.5 .. iw -
             * 0.5 = the first / last texel centre, no blending) for all three; the quads abut exactly (x0 + W is the copy's
             * x), whatever the scale or alpha, and the seam shows the same texel colour from both sides. No overlay strip. */
            /* order B (taller canvas, dy): the margins per the mode (wsaxis.h ws_btlbg_quads, FFD_BTLBG_Y, owner's choice pending);
             * v is inset by half a texel as u, for every quad, only then. */
            ws_quad_t q[3];
            float gh;
            int n = ws_btlbg_quads(x0, y0, W, H, dx, dy, q, &gh);
            for (int i = 0; i < n; i++) {
                float f[8] = {q[i].x, q[i].y, q[i].w, q[i].h, 0.5f, dy ? 0.5f : 0, iw - 1.0f, dy ? ih - 1.0f : ih};
                draw_image_ex(c, gfx, tex, f, q[i].flag, col, 9);
            }
            if (gh > 0) {
                uint32_t avg = gl1_tex_top_avg((uint32_t)rd32(tex + 4));
                if (avg) fill4(c, gfx, 0, -dy, 640, (int)ceilf(gh), ws_dim(avg, 3, 4), ws_dim(avg, 3, 4), avg, avg);
            }
            btlbg_rest(c, bc, gfx);
            return 1;
        }
        call_body(c, off, &in_btlbg);
        return 1;
    }  /* DrawBtlBg */
    case 0x384fd8:  /* BattleClass::BattleSceneDraw: everything it draws is the battle */
        if (in_bsd) return 0;
        g_in_battle++;
        call_body(c, off, &in_bsd);
        g_in_battle--;
        gl1_set_fitbox(0);  /* Large: the pause box's span ends here (0x385170) */
        return 1;
    case 0x387360:    /* BattleClass::TopMessageDraw (the action-name banner) */
    case 0x3855cc: {  /* BattleClass::BattleResultDraw (the victory screen): Large, in Fit's size */
        static int in_tmd, in_brd;
        int *in = off == 0x387360 ? &in_tmd : &in_brd;
        if (*in || !large_on()) return 0;
        int was = gl1_get_fitbox();
        fitbox_on();
        call_body(c, off, in);
        gl1_set_fitbox(was);
        return 1;
    }
    case 0x3f3a04: {  /* GameClass::DrawBtlIconAnime: anim 1 (the turn marker) above the head, pointing down */
        static int in_tm;
        if (!in_tm && g_tm_force >= 0 && (int32_t)c->x[2] == 1) c->x[5] = 255;  /* the Preview's two pictures: the marker at full strength (the game draws it at 160 of 255), so it reads at a glance */
        if (in_tm || !tm_above() || (int32_t)c->x[2] != 1 || !c->x[1]) return 0;
        uint64_t g3d = c->x[1];
        float x = c->v[0].f[0], y = c->v[1].f[0], s = tm_scale();
        const int flip = (c->x[4] & 0xff) != 0;  /* a back attack; read before the first call, which may use x4 */
        static float zaxis[3] = {0.0f, 0.0f, 1.0f};
        ctx_t saved = *c;
        guest_call(c, IMG(0x37162c), 1, &g3d);  /* PushMatrix */
        int ht;  /* owner 12-14: the tip TM_HEAD_GAP above the acting sprite's head (its opaque top), else the fixed offset */
        float ty = ctrlui_actor_head_top(&ht) ? y + (float)ht + TM_BOX_DY - TM_HEAD_GAP : y + TM_DY - tm_gap();
        const float low = (float)(TM_UP - ctrlui_battlefield_up());
        c->v[0].f[0] = x + ws_tm_dx(flip) + s * low; c->v[1].f[0] = ty + low; c->v[2].f[0] = 0.0f;  /* centred over the sprite */
        guest_call(c, IMG(0x371740), 1, &g3d);  /* Translate(tip) */
        c->v[0].f[0] = s; c->v[1].f[0] = s; c->v[2].f[0] = 1.0f; c->v[3].f[0] = 1.0f;
        guest_call(c, IMG(0x3717c4), 1, &g3d);  /* Scale */
        uint64_t ra[2] = {g3d, (uint64_t)(uintptr_t)zaxis};
        c->v[0].f[0] = 1.5707964f;
        guest_call(c, IMG(0x371848), 2, ra);  /* RotateRad(z, pi/2) */
        c->v[0].f[0] = 12.0f; c->v[1].f[0] = 0.0f; c->v[2].f[0] = 0.0f;
        guest_call(c, IMG(0x371740), 1, &g3d);  /* Translate(12, 0): the part's tip (-12, 0) to the origin */
        *c = saved;
        c->v[0].f[0] = 0.0f; c->v[1].f[0] = 0.0f; c->x[4] = 0;  /* at the origin, not mirrored */
        call_body(c, off, &in_tm);
        ctx_t after = *c;
        guest_call(c, IMG(0x371688), 1, &g3d);  /* PopMatrix */
        *c = after;
        return 1;
    }
    case 0x3e1998: {  /* GameClass::DrawWindow(gfx, x, y, w, h, a): a battle window touching a screen edge bleeds to the wide edge
                       * (the nine-piece frame stretches, its corners keep their size) */
        g_dw_y = (int32_t)c->x[3]; g_dw_h = (int32_t)c->x[5];  /* the i-mode menu styles' bands (FillRect from 0x3e1a90 / 0x3e1ac4) */
        pixpack_thick_window(g_hook_frame, (int32_t)c->x[2], (int32_t)c->x[3], (int32_t)c->x[4], (int32_t)c->x[5]);
        {   static int dl = -1;  /* TEST FFD_DW_LOG=1 (#16 pass): each DrawWindow rect + caller once */
            if (dl < 0) dl = test_getenv("FFD_DW_LOG") != NULL;
            if (dl) { static uint64_t seen[256]; static int ns; uint64_t from = c->x[30] - IMG(0);
                uint64_t key = from * 1000003u ^ ((uint64_t)(uint32_t)c->x[2] << 40) ^ ((uint64_t)(uint32_t)c->x[3] << 20) ^ (uint64_t)(uint32_t)c->x[4] ^ ((uint64_t)(uint32_t)c->x[5] << 50);
                int k = 0; for (; k < ns && seen[k] != key; k++) {}
                if (k == ns && ns < 256) { seen[ns++] = key; rt_log("dw: %d %d %d %d from %#llx\n", (int)(int32_t)c->x[2], (int)(int32_t)c->x[3], (int)(int32_t)c->x[4], (int)(int32_t)c->x[5], (unsigned long long)from); } }
        }
        int dx = ws_ui_dx();  /* owner 12-11: battle windows stop at the centred 16:9 box (supersedes the 12-08 controller-mode 22 cap) */
        static int in_dw;
        if (!in_dw && c->x[30] - IMG(0) == 0x40fc7c && ws_dx() > dx) {  /* DrawWorldMap's right panel frame, already moved +dx (0x40fc64): its
                              * gradient fills would get the FillRect edge bleed out to the full margin (a light strip beside the panel, ORCH 12-13) */
            int sv = g_band_nobleed;
            g_band_nobleed = 1;
            call_body(c, off, &in_dw);
            g_band_nobleed = sv;
            return 1;
        }
        /* owner 12-13 (issue #6, v0.1.4): the field message box and its speaker name tag keep to their frame on screens wider than 16:9 (the
         * FillRect edge bleed drew their band behind the frame out to the screen edges). Their DrawWindow calls: DrawMessageText 0x3c5434,
         * DrawMessageWindow 0x3c5818, DrawMessageName 0x3c535c. Up to 16:9 (ws_dx == ws_ui_dx) unchanged. */
        uint64_t lr = c->x[30] - IMG(0);
        if (!in_dw && !g_in_battle && (lr == 0x3c5438 || lr == 0x3c581c || lr == 0x3c5360) && ws_dx() > 0) {  /* owner 12-18: always (Compact dialog windows are narrower than the screen at any size) */
            int sv = g_band_nobleed;
            g_band_nobleed = 1;
            call_body(c, off, &in_dw);
            g_band_nobleed = sv;
            return 1;
        }
        if (!dx || !g_in_battle || g_band_nobleed) return 0;
        if (!in_dw) {  /* owner 12-18: in both looks (the touch look's panel fill ran past its frames to the screen edges). owner 12-14 (frame only; ORCH / W: the victory windows etc. at 20:9): in the controller look a battle
                                           * window keeps its frame on the 16:9 box (below) but its fill stops at the frame (no FillRect edge bleed) */
            int32_t x = (int32_t)c->x[2], w = (int32_t)c->x[4];
            if (x <= 0) { c->x[2] = (uint32_t)(x - dx); c->x[4] = (uint32_t)(w + dx); }
            if (x + w >= 640) c->x[4] = (uint32_t)((int32_t)c->x[4] + dx);
            g_band_nobleed = 1;
            call_body(c, off, &in_dw);
            g_band_nobleed = 0;
            return 1;
        }
        /* owner 12-08 night (controller mode): battle windows (skill / item lists, their description, the title bar) stop at the 16:9 width on
         * wider screens, centred: the bleed is capped at the 16:9 dx (ceil((384 * 16 / 9 - 640) / 2) = 22); 4:3 / 16:9 unchanged */
        int32_t x = (int32_t)c->x[2], w = (int32_t)c->x[4];
        if (x <= 0) { c->x[2] = (uint32_t)(x - dx); c->x[4] = (uint32_t)(w + dx); }
        if (x + w >= 640) c->x[4] = (uint32_t)((int32_t)c->x[4] + dx);
        return 0;
    }
    case 0x41b244: {  /* SpriteClass::BoxFSet(x, y, w, h, ...): the same edge rule (transition bars, error box) */
        int dx = ws_dx();
        if (!dx) return 0;
        int32_t x = (int32_t)c->x[1], w = (int32_t)c->x[3];
        if (x <= 0) { c->x[1] = (uint32_t)(x - dx); c->x[3] = (uint32_t)(w + dx); }
        if (x + w >= 640) c->x[3] = (uint32_t)((int32_t)c->x[3] + dx);
        return 0;
    }
    case 0x382470:  /* BattleClass::BattleSceneInit: the widget it builds (bottom-right panel + menu button) = the pane */
        if (in_binit) return 0;
        g_bpush = battle_push();  /* the touch look's panel off the edge (above) */
        g_blower = g_bui_lower;  /* F1 Lower: the controller look's band (ctrlui_hooks.c) */
        g_blarge = g_bui_large;  /* F1 Large (large_on) */
        g_pane_add++; g_bsinit++;
        call_body(c, off, &in_binit);
        g_pane_add--; g_bsinit--;
        return 1;
    case 0x393e9c:  /* BattleClass::SetBtlPlayerCommand: the party command list (+ its L/R arrows) = the pane */
        if (in_bcmd) return 0;
        g_pane_add++; g_bcmd_add++;
        call_body(c, off, &in_bcmd);
        g_pane_add--; g_bcmd_add--;
        return 1;
    case 0x396ee4:  /* BattleClass::InitTargetCursor(int): the target list + Back + the side-switch pill. Owner 12-09: on wide screens they use the SCREEN EDGES
                     * (list + Back right, pill left), as in 1.1.3. Not in controller mode: there the list is docked into the band (ctrlui_hooks.c 0x3971e8) */
        if (in_btgt) return 0;
        if (ctrlui_active()) {  /* order B: y only (the side-switch pill sits dy lower with the band; the list is docked) */
            if (!ws_bdy()) return 0;
            g_ui_dy_add++;
            call_body(c, off, &in_btgt);
            g_ui_dy_add--;
            return 1;
        }
        g_tgt_add++;
        call_body(c, off, &in_btgt);
        g_tgt_add--;
        return 1;
    case 0x413988:  /* MenuWidget::AddItem(widget, item): positions are absolute (+0x28), draw / update / hit rect all read them */
        if (c->x[1]) anchor_forget(c->x[1]);  /* Fable R.3: a new item at a freed one's address (same vtable + id) is not that entry */
        if (c->x[1] && (c->x[30] - IMG(0) == 0x3f82bc || c->x[30] - IMG(0) == 0x3f8480)) cmdlay_list_note(c->x[30] - IMG(0) == 0x3f8480, c->x[1]);
        if (g_enh_log && c->x[1]) {
            uint64_t it = c->x[1];
            rt_log("enh: AddItem widget %#llx item %#llx vt %#llx id %d x %g y %g w %g h %g ret %#llx\n", (unsigned long long)c->x[0],
                   (unsigned long long)it, (unsigned long long)(rd64(it) - IMG(0)), rd32(it + 8), rdf(it + 0x28), rdf(it + 0x2c),
                   rdf(it + 0x30), rdf(it + 0x34), (unsigned long long)(c->x[30] - IMG(0)));
        }
        if (g_ui_dy_add && !g_pane_add && !g_tgt_add && c->x[1]) {  /* order B: the skill / item / equip lists, y only */
            uint64_t it = c->x[1];
            float bx = rdf(it + 0x28), by = rdf(it + 0x2c), bw = rdf(it + 0x30), bh = rdf(it + 0x34);
            wrf(it + 0x2c, by + (float)ws_bdy());
            if (g_enh_on) anchor_item(it, 3, 1, bx, by, bw, bh, bx, bw);
            return 0;
        }
        if ((g_pane_add || g_grp_add || g_field_add || g_tgt_add) && c->x[1]) {
            int dx = ws_ui_dx(), ydy = g_pane_add || g_tgt_add;  /* order B: battle items sit dy lower (the UI flush with the bottom edge) */
            uint64_t it = c->x[1];
            float bx = rdf(it + 0x28), by = rdf(it + 0x2c), bw = rdf(it + 0x30), bh = rdf(it + 0x34);
            if (ydy) wrf(it + 0x2c, by + (float)(g_field_add ? ws_dy() : ws_bdy()));
            int pad = g_field_add && bx == 0 && by == 0 && bw == 640 && bh == 384;
            if (g_field_add && !ydy && !pad && by + bh <= 64.0f) {  /* top-edge anchor (12-11, pixel scaling / order B): a field HUD item in the
                                                                    * top strip (the Menu pill) sits at the top edge, -dy */
                ydy = -1;
                wrf(it + 0x2c, by - (float)ws_dy());
            }
            int left = g_tgt_add && !g_pane_add && !g_grp_add && !g_field_add && bx + bw <= 320.0f;  /* the side-switch pill (x 4) */
            if (left) {
                wrf(it + 0x28, bx - (float)dx);
                if (g_enh_on) anchor_item(it, 2, ydy, bx, by, bw, bh, rdf(it + 0x28), rdf(it + 0x30));
                return 0;
            }
            if (pad) {
                wrf(it + 0x28, (float)-ws_dx());  /* the slide pad: a full-screen touch capture reaches both screen margins (its clamp: SlidePad::Update pre-hook) */
                wrf(it + 0x30, 640.0f + 2 * ws_dx());
            } else
                wrf(it + 0x28, bx + (float)dx);
            if (g_enh_on) anchor_item(it, pad, ydy, bx, by, bw, bh, rdf(it + 0x28), rdf(it + 0x30));  /* also at dx 0: a later resize moves it */
        }
        return 0;
    case 0x4138e4: {  /* MenuWidget::Draw(widget, gfx): order B, a widget drawn inside BattleDraw's translated window block (BattleMenuDraw's
                       * command / skill / item lists) has its items moved at AddItem already: the translate is undone around it */
        static int in_mwd;
        if (in_mwd || !g_ui_pushed) return 0;
        uint64_t gfx = c->x[1];
        gfx_matrix_gy(c, gfx, 0, 0, 0);
        gfx_matrix_gy(c, gfx, 1, 0, (float)-g_ui_pushed);
        call_body(c, off, &in_mwd);
        gfx_matrix_gy(c, gfx, 2, 0, 0);
        return 1;
    }
    case 0x392344:  /* BattleClass::StartBattleMenuSkill(bool, bool) / StartBattleMenuEquipChange(int, bool): order B, their lists sit dy lower */
    case 0x392f60: {
        static int in_sk, in_eq;
        int *in = off == 0x392344 ? &in_sk : &in_eq;
        if (*in || !ws_bdy()) return 0;
        g_ui_dy_add++;
        call_body(c, off, in);
        g_ui_dy_add--;
        return 1;
    }
    case 0x3fa330:  /* MenuClass::SetWorldMapParam: the right panel's two buttons (388 / 514, 126 wide) */
        if (in_world) return 0;
        g_grp_add++;
        call_body(c, off, &in_world);
        g_grp_add--;
        return 1;
    case 0x411810:  /* MenuClass::CreateWorldMapPlaceList: place list + scrollbar + Back, the same group */
        if (in_wplace) return 0;
        g_grp_add++;
        call_body(c, off, &in_wplace);
        g_grp_add--;
        return 1;
    case 0x409e80:  /* MenuClass::DrawMainMenu: layout ids 0x24..0x31 are moved only inside it and InitMenuItemCtrl (not DrawSaveSlotInfo) */
        if (in_dmm) return 0;
        layout_scope(1);
        c->x[2] = (uint32_t)cmdlay_keep_begin((int)c->x[2]);  /* issue #20 */
        const uint64_t dmm_gfx = c->x[1];
        call_body(c, off, &in_dmm);
        cmdlay_own_draw(dmm_gfx);
        cmdlay_keep_end();
        layout_scope(0);
        return 1;
    case 0x3ef3f0:  /* DrawMemberInfo */
        if (in_dmi) return 0;
        member_scope(1);
        call_body(c, off, &in_dmi);
        member_scope(0);
        return 1;
    case 0x3f7c84:  /* MenuClass::InitMenuItemCtrl: the main page's item positions from ids 0x2a / 0x30 */
        if (in_imic) return 0;
        layout_scope(1);
        call_body(c, off, &in_imic);
        layout_scope(0);
        return 1;
    case 0x3d5c54: {  /* FieldClass::AddScriptButton(field, id, name, x, y, w, h, ..): owner 12-11, a script button in the top strip (Disembark /
                       * Embark, Map at y 6) sits at the top edge (-dy) like the Menu pill. The y argument is moved: the game calls this again for an
                       * existing button and then rewrites its rect from the arguments (0x3d5de8), so the item itself cannot be anchored. */
        int y = (int)c->x[4], h = (int)c->x[6], dy = ws_dy();
        if (dy && y + h <= 64) c->x[4] = (uint64_t)(uint32_t)(y - dy);
        return 0;
    }
    case 0x3af8e4:  /* FieldClass::FieldSceneInit: the field menu buttons (right edge 636) and the full-screen slide pad */
        if (in_finit) return 0;
        g_field_add++;
        call_body(c, off, &in_finit);
        g_field_add--;
        return 1;
    case 0x3e9ce4: {  /* GameClass::DrawBorderWindow(gc, gfx, x, y, w, h, ...): i-mode thick (ORCH option b): a row cell inside a window keeps
                       * clear of the window's 6 px frame (pixpack_thick_clip; 1.1.3 hk_border113) */
        int x = (int32_t)c->x[2], y = (int32_t)c->x[3], w = (int32_t)c->x[4], h = (int32_t)c->x[5];
        if (pixpack_thick_clip(g_hook_frame, &x, &y, &w, &h)) { c->x[2] = (uint32_t)x; c->x[3] = (uint32_t)y; c->x[4] = (uint32_t)w; c->x[5] = (uint32_t)h; }
        /* DrawPlayerParamWindow's (0x3880c4) and target select's (0x387898) member rows in the touch look: up to the side tab (ws_party_row_w);
         * after the trim, which goes by the game's own width */
        g_party_wide = 0;
        if (g_in_battle && !ctrlui_active() && (c->x[30] - IMG(0) == 0x3880c8 || c->x[30] - IMG(0) == 0x38789c)) {
            const int to = ws_party_row_w(x, w, ws_ui_dx());
            g_party_wide = to > w;
            c->x[4] = (uint32_t)to;
        }
        return 0;
    }
    case 0x3e9628: {  /* GameClass::DrawWindowFrame(gc, gfx, style, ...): owner 12-19 (v30 Menu-styles, i-mode thick): window skin 0x14's eight
                       * rects (sysanm block 0, [[gc + 0x4de58] + 0x20] + 10 id) point at the thick tile in the style's sheet (1.1.3: hk_frame113) */
        int16_t r[8][5];
        static int16_t orig[8][5];  /* W 12-20 (B section 5): the game's own rects, written back when the style is no longer thick (live) */
        static int have_orig;
        uint64_t anm = rd64(c->x[0] + 0x4de58), t = anm ? rd64(anm + 0x20) : 0;
        if (!t) return 0;
        if (!have_orig) { for (int i = 0; i < 8; i++) for (int j = 0; j < 5; j++) orig[i][j] = (int16_t)rd16(t + 10 * (uint64_t)(0x14 + i) + 2 * (uint64_t)j); have_orig = 1; }
        if (!pixpack_thick_rects(r)) memcpy(r, orig, sizeof r);
        if ((int16_t)rd16(t + 10 * 0x14 + 2) == r[0][1]) return 0;
        for (int i = 0; i < 8; i++) for (int j = 0; j < 5; j++) wr16(t + 10 * (uint64_t)(0x14 + i) + 2 * (uint64_t)j, (uint16_t)r[i][j]);
        return 0;
    }
    case 0x3bb5e0: {  /* FieldClass::LoadChipImage(field, slot, chipset, palette): owner 12-18 (v30 Variants), a custom sheet with its own version
                       * on one map; the body skips a sheet already in the slot, so a variant coming or going forces the reload (+0xdab0 + 16 slot) */
        static int in_lc, var_in[2];
        if (in_lc) return 0;
        uint64_t f = c->x[0], gc = game_class();
        int slot = (int)c->x[1], sc = gc ? (int)rd32(gc + 0x19fe0) : -1, map = (int)rd32(f + 0xdc10);
        if (slot < 0 || slot > 1) return 0;
        int want = pixpack_variant(sc, map, slot, (int)c->x[2], (int)c->x[3]);
        if (want || var_in[slot]) wr32(f + 0xdab0 + 16 * (uint64_t)slot, (uint32_t)-2);
        pixpack_chip_hint(sc, map, slot);
        call_body(c, off, &in_lc);
        pixpack_chip_hint(-1, -1, -1);
        var_in[slot] = want;
        return 1;
    }
    case 0x3c5184:    /* FieldClass::DrawMessage(field, gfx): the window, name, text and arrow */
    case 0x3c58b0: {  /* FieldClass::DrawMessageSelect(field, gfx): the Yes / No list (moved by its y at 0x3c4af8 for Lower) */
        static int in_dm, in_ds;  /* owner 12-18, F1 Dialog windows: Large = Fit's box with the margin, Lower = a bottom message lower */
        int *in = off == 0x3c5184 ? &in_dm : &in_ds;
        if (*in) return 0;
        uint64_t field = c->x[0], gfx = c->x[1];
        if (off == 0x3c5184) { g_msg_state = (int)rd32(field + 0x340); if (g_msg_state) g_msg_draws++; }
        if (off == 0x3c5184 && rd32(field + 0x340) != 0) g_msg_frame = g_hook_frame;  /* a message is up (+0x340 the message state, 0 = none: B EVENTS.md; DrawMessage runs every field frame) */
        const int msg = off == 0x3c5184, up = rd32(field + 0x340) != 0;
        /* a hidden Preview frame (g_fm_prev) with another width: the text wrapped for it and the list moved, for this one draw */
        uint8_t keep[0x40], list[8];
        uint64_t l = !msg && g_fm_prev && g_yn_open && up ? rd64(field + 0xfc08) : 0;
        int ydx = g_yn_dx, ylow = g_yn_low, laid = g_fm_laid, laid_w = g_fm_laid_w, tmp = 0;
        if (msg && up) {
            g_msg_low = rd32(field + 0x368) == 1;
            fm_follow(c, field);
            if (g_fm_prev && g_fm_dx >= 0 && (g_fm_dx != g_fm_laid || fm_wrap_w() != g_fm_laid_w)) { memcpy(keep, (void *)(uintptr_t)(field + 0x340), sizeof keep); tmp = fm_relay(c, field, 1); }
        }
        if (!msg) {
            if (l) memcpy(list, (void *)(uintptr_t)(l + 0x28), 8);
            fm_yn_follow(field);
        }
        if (msg && up) g_fm_box = fm_box(field);
        const int ins = msg && up && g_fm_box.inside;  /* the name is drawn in the window (fm_name_draw): not the game's box too */
        int lg = dlg_large_on(), low = msg && rd32(field + 0x368) == 1 ? fm_lower() : 0;
        if (!msg || !up) { if (msg) g_tt_cut = -1; }
        else tt_draw(field);
        const int cut = msg && g_tt_cut >= 0;
        g_tt_rest = g_tt_cut;
        if (!lg && !low && !tmp && !l && !ins && !cut) return 0;
        int was = gl1_get_fitbox();
        if (lg) { gl1_set_fitbox_scale(dlg_large_f()); gl1_set_fitbox(1); g_dlg_fb_frame = g_hook_frame; }
        if (low) { gfx_matrix_gy(c, gfx, 0, 0, 0); gfx_matrix_gy(c, gfx, 1, 0, (float)low); }
        g_fm_low_now = low;
        if (ins) *(uint8_t *)(uintptr_t)(field + 0x5b0) = 1;
        call_body(c, off, in);
        if (cut) tt_back();
        if (ins) *(uint8_t *)(uintptr_t)(field + 0x5b0) = 0;
        g_fm_low_now = 0;
        if (low) gfx_matrix_gy(c, gfx, 2, 0, 0);
        if (lg) gl1_set_fitbox(was);
        if (tmp) {
            fm_lines_free(c, rd64(field + 0x370), rd32(field + 0x36c));
            memcpy((void *)(uintptr_t)(field + 0x340), keep, sizeof keep);
            g_fm_laid = laid; g_fm_laid_w = laid_w;
        }
        if (l) { memcpy((void *)(uintptr_t)(l + 0x28), list, 8); g_yn_dx = ydx; g_yn_low = ylow; }
        return 1;
    }
    case 0x3ca910: {  /* FieldClass::DrawMoneyWindow: moved by -dx in two PRE hooks; the FillRect edge rule must not widen it (x <= 0 at 32:9) */
        static int in_mw;
        if (in_mw || !ws_dx()) return 0;
        g_in_money = 1;
        call_body(c, off, &in_mw);
        g_in_money = 0;
        return 1;
    }
    case 0x3776b8: {  /* MtxParticleManager::Draw(manager, gfx): the particles' x / y (B153 part 4) */
        static int in_pt;
        if (in_pt || !g_interp_smooth || !c->x[0]) return 0;
        int n = 0;
        for (uint64_t p = rd64(c->x[0]); p && n < 4096; p = rd64(p + 8), n++)
            if (rd32(p + 0x1c) == 1 && rd32(p + 0x20) > 0)
                interp_more_particle((uintptr_t)p, (uint8_t *)(uintptr_t)(p + 0x24), (uint8_t *)(uintptr_t)(p + 0x3c), rd32(p + 0x20), rd64(p + 0x1a8));
        if (!n) return 0;
        call_body(c, off, &in_pt);
        interp_more_particles_end();
        return 1;
    }
    case 0x3c9fdc: {  /* FieldClass::DrawBGLayerAnime(field, gfx): the drifting layer's x / y (B153 part 3); it wraps at the map's size: a snap */
        static int in_bg;
        if (in_bg || !g_interp_smooth) return 0;
        uint8_t *f = (uint8_t *)(uintptr_t)c->x[0];
        const im_val_t v[2] = {{f + 0xdb80, IM_I32, 0, 64}, {f + 0xdb84, IM_I32, 0, 64}};
        im_undo_t u;
        if (!f || !interp_more_small((uintptr_t)f + 0xdb80, v, 2, &u)) return 0;
        call_body(c, off, &in_bg);
        interp_more_small_end(&u);
        return 1;
    }
    case 0x3c97dc: {  /* FieldClass::DrawFar(field, gfx): the far background fills the whole wide / tall view, centred (wsaxis.h ws_far_cell) */
        static int in_far, in_farsm;
        uint64_t field = c->x[0], gfx = c->x[1];
        if (!in_farsm && !in_far && g_interp_smooth && field) {  /* motion smoothing (B153 part 3): the two front layers, once around all the copies */
            uint8_t *f = (uint8_t *)(uintptr_t)field;
            const im_val_t v[4] = {{f + 0xdb34, IM_I32, 0, 64}, {f + 0xdb38, IM_I32, 0, 64}, {f + 0xdb40, IM_I32, 0, 64}, {f + 0xdb44, IM_I32, 0, 64}};
            im_undo_t u;
            if (interp_more_small((uintptr_t)f + 0xdb34, v, 4, &u)) {
                call_body(c, off, &in_farsm);
                interp_more_small_end(&u);
                return 1;
            }
        }
        float W = rdf(field + 0xc), H = rdf(field + 0x10);
        /* field zoom: the backdrop is drawn at unit scale about the view's top-left (DrawFar places it at -fc14 = -W/2, -H/2), so the sky
         * meets the 3D ground's fog as at zoom off (zoomed, a band of clear colour showed between them); the copies below still cover W x H */
        const float fsx = g_far_sx, fsy = g_far_sy;
        const float V = fsx != 0 ? W / fsx : W;  /* the view width the copies must cover, in the body's units */
        int n = ws_far_cols(V) * ws_far_rows(H);
        if (in_far || (n <= 1 && fsx == 0)) return 0;
        if (g_enh_log) rt_log("enh: far background %gx%g, %d cells%s\n", W, H, n, fsx != 0 ? ", unit scale (field zoom)" : "");
        if (fsx != 0) {
            gfx_matrix_g(c, gfx, 0, 0);
            gfx_matrix_gy(c, gfx, 1, -W * 0.5f, -H * 0.5f);
            gfx_scale(c, gfx, fsx, fsy);
            gfx_matrix_gy(c, gfx, 1, W * 0.5f, H * 0.5f);
            c->x[0] = field; c->x[1] = gfx;
        }
        for (int i = 0; i < n; i++) {
            float tx, ty, sx, sy;
            ws_far_cell(V, W, H, i, &tx, &ty, &sx, &sy);
            c->x[0] = field; c->x[1] = gfx;
            if (tx == 0 && ty == 0 && sx == 1.0f && sy == 1.0f) { call_body(c, off, &in_far); continue; }  /* the game's own place */
            gfx_matrix_g(c, gfx, 0, 0);
            gfx_matrix_gy(c, gfx, 1, tx, ty);
            gfx_scale(c, gfx, sx, sy);
            call_body(c, off, &in_far);
            gfx_matrix_g(c, gfx, 2, 0);
        }
        if (fsx != 0) gfx_matrix_g(c, gfx, 2, 0);
        return 1;
    }
    case 0x3caf38: {  /* FieldClass::DrawMiniMap(field, gfx): the whole minimap is drawn at x 6 (left) or 514 (right, g_FiledMiniMapPosition != 0): one
                       * translate, and the player's place and size (minimap.h) */
        static int in_mm;
        int dx = ws_ui_dx();
        const int std = mm_is_standard(g_mm_place, g_mm_size, g_mm_area) && !g_mm_ncover;
        if (in_mm || (!dx && std)) return 0;
        uint64_t pp = rd64(IMG(0x45cb58)), gfx = c->x[1], f = c->x[0];
        const int right = !(pp && rd32(pp) == 0);
        float tx = right ? (float)dx : (float)-dx, ty = 0, k = 1;
        if (!std) {
            int dw = 0, dh = 0;
            gl1_window_size(&dw, &dh);
            const float s = dw > 0 && dh > 0 ? ws_box(dw, dh, NULL, NULL) : 1;
            const mm_in_t in = {right, dx, ws_dy(), ws_dx() - (int)ceilf((float)g_ws_side_inset / s), !ctrlui_active() || g_mm_pad, rd32(f) >> 1 & 1, !(rd32(f + 0x5b0) & 0xff) ? 0 : rd32(f + 0x368) == 0 ? 1 : rd32(f + 0x368) == 1 ? 2 : 0,
                                (float)(g_mm_prompt ? ws_hint_need(dh) : g_ws_hint_inset) / s};
            mm_free_layout(g_mm_place, g_mm_size, g_mm_area, &in, (float)dw, (float)dh, s, &tx, &ty, &k);
        }
        if (g_enh_log) rt_log("enh: minimap translate %g %g scale %g\n", tx, ty, k);
        gfx_matrix_g(c, gfx, 0, 0);
        gfx_matrix_gy(c, gfx, 1, tx, ty);
        if (k != 1.0f) gfx_scale(c, gfx, k, k);
        call_body(c, off, &in_mm);
        gfx_matrix_g(c, gfx, 2, 0);
        return 1;
    }
    case 0x37f984: {  /* MtxTouchPanel::SetTouchRect(x, y, w, h, prio): the battle's literal rects (WIDESCREEN.md section 5) */
        int dx = ws_dx(), dy = ws_dy(), bdy = ws_bdy();
        if (!dx && !dy && !bdy) return 0;
        float x = c->v[0].f[0], y = c->v[1].f[0], w = c->v[2].f[0], h = c->v[3].f[0];
        if ((x == 0 && w == 498 && ((y == 0 && h == 384) || (y == 38 && h == 346))) || (x == 0 && y == 0 && w == 640 && h == 384)) {
            /* the field area / "anywhere": from the left screen edge; the field area (w 498) ends at the command pane, which sits at the 16:9
             * box edge (owner 12-11: + ws_ui_dx), "anywhere" (w 640) reaches the right screen edge */
            if (dx) { c->v[0].f[0] = (float)-dx; c->v[2].f[0] = w + dx + (w == 498 ? ws_ui_dx() : dx); }
            if (dy) {  /* order B: the bottom margin; the top one too unless the rect leaves the top message band (y 38) */
                if (y == 0) { c->v[1].f[0] = (float)-dy; c->v[3].f[0] = h + 2 * dy; }
                else c->v[3].f[0] = h + dy;
            }
        } else if (x == 498 && y == 274 && w == 142 && h == 110) {
            if (dx) c->v[0].f[0] = x + ws_ui_dx();  /* back / cancel under the moved pane (16:9 box) */
            if (bdy) c->v[1].f[0] = y + bdy;  /* order B: under the pane, which sits bdy lower */
        }
        return 0;
    }
    case 0x370d70:  /* MtxGraphics3D::SetFixViewPort (only MainScene::Paint, right before the pillar art): called with widescreen off too
                     * (the generator emits no g_enh_on test here): the border art is never drawn, the bars stay black (owner 12-10) */
        gl1_drop_game_draws(1);
        return 0;
    }
    return 0;
}

/* W 12-20 (owner OK, A: the settings Preview of the window rows = the game's own windows from hidden frames): the open message's box is
 * the settings' (fm_follow); a hidden frame lays it out with the dialog values set now (g_dlg_*), its text and the Yes / No list for that
 * frame too (the DrawMessage hook), then the box comes back */
void rt_dlg_preview_box(int on) {
    static int saved, sdx, slg;
    static fm_fk_t sfk;
    if (on) {
        if (!saved) { sdx = g_fm_dx; slg = g_fm_large; sfk = g_fm_fk; saved = 1; }
        g_fm_large = g_dlg_large;
        if (sdx >= 0) g_fm_dx = fm_ui_dx();
        g_fm_fk.room = fm_fk_now(g_fm_dx).room;
        g_fm_prev = 1;
    } else if (saved) { g_fm_dx = sdx; g_fm_large = slg; g_fm_fk = sfk; saved = 0; g_fm_prev = 0; }
}
