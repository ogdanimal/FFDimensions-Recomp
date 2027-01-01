/* 1.1.3 widescreen, phases P0 + P1 (the FIELD): docs/V113-WIDESCREEN.md, reference src/runtime/enhance.c (1.2.0).
 * FFD113_WIDESCREEN=off|16:9|21:9|fit|A:B (default off). Off installs no hook at all and the per-frame function returns at once, so
 * the game runs byte-identically. FFD113_ENH_LOG=1 logs what the hooks see (verification of the UNVERIFIED points of the plan).
 *
 * Host frame (P0): enhance113_frame_begin() before each render(): window size -> logical width W (384 x aspect), gl1_set_canvas.
 * The game keeps its own 4:3 letterbox viewport; gl1 clips the game's draws to the viewport widened by the factor.
 * Hooks (1.1.3 vaddr, Thumb; C = call hook that edits registers then lets the original run, N = nested guest call with a re-entry flag):
 *   0xa9ffd  FieldClass::DrawMapField(field, gfx, zoom)   N  view width +0xc = W, gl1_set_wide(W/640) around the body
 *   0x76f25  MtxPrimitive::Init(this, a, b, cap)          C  cap 0xccc -> 0x3330 (tile batches hold the wider view)
 *   0x7387d  MtxGraphics3D::FillRect(gfx,x,y,w,h)         C  edge rule: x <= 0 reaches -dx, x + w >= 640 reaches 640 + dx
 *   0x73945  MtxGraphics3D::FillRect(gfx,x,y,w,h,c0..c3)  N  same; a 4-colour fill keeps its rect + flat side strips
 *   0xa08c5  FieldClass::FieldSceneInit(this)             N  field_add++ (the menu buttons and slide pad built there)
 *   0xe9439  MenuWidget::AddItem(widget, item)            C  items built in FieldSceneInit move +dx; the full-screen pad widens to [-dx, 640+dx]
 *   0xb2379  FieldClass::DrawMoneyWindow(this, gfx)       N  in_money (no FillRect edge rule)
 *   0xb2422 / 0xb2456  DrawMoneyWindow DrawWindow / DrawString calls   C  x -= dx
 *   0xb27ad  FieldClass::DrawMiniMap(this, gfx)           N  Push/Translate(+-dx)/Pop around the body
 *   0xb1661  FieldClass::DrawFar(this, gfx)               N  the far background (airship sky) again as mirrored copies over W x H
 *   0xef635  SpriteClass::BoxFSet(this, x, y, w, h, ..)   C  the same edge rule (transition bars)
 *   0xacf2e / 0xacf34  FieldClass::SetTriggerKeyPush      C  card hit test: divisor W -> 1, minus (W-640)/2
 *   0xacf88            FieldClass::SetTriggerKeyPush      C  card hit test y (order B): divisor H -> 384, minus (H-384)/2
 *   0xb222c  FieldClass::DrawTimer (r1 = window x, r6 = this)  C  right-anchored window x + a share of dx
 *   0xedf36  JobsMenuSlidePad::Update (after the 658.0 literal load) C  clamp literal = item w + 18
 * P4 world map viewer hooks: see the P4 block above hk_testparty and docs/V113-WIDESCREEN.md (Status P4).
 * P2 battle hooks: see the P2 block above enhance113_install and docs/V113-WIDESCREEN.md (Status P2).
 * Not done (TODO): E1 SceneDraw (frame_begin already opts every frame in),
 * anchored items / window-resize resync (anchor_item, widget_resync), SetFixViewPort (N/A: no border art in 1.1.3). */
#include "../runtime/savelimit.h"
#include "g32.h"
#include "proto_game.h"
#include "cmdlay.h"
#include "../runtime/textwrap.h"
#include "../runtime/dlgfaces.h"
#include "../runtime/jobwork.h"
#include "../runtime/talkbox.h"
#include "../runtime/talktype.h"
#include "../runtime/portraits.h"
#include "../runtime/font.h"  /* font_gen, font_reset_want */
int ctrlui_active(void);  /* src/runtime/ctrlui.c */
void ctrlui_battle_relayout(void);  /* src/runtime/ctrlui_hooks.c: rebuild the docked command / target lists (2.4) */
#include "../gfx/gl1.h"
#include "../runtime/pixpack.h"
#include "wsaxis.h"
#include "../runtime/mapedge.h"
#include "../runtime/edgeload.h"
#include "../runtime/entrance.h"
#include "../runtime/minimap.h"
#include "../runtime/interp_more.h"  /* interp_more_efc */
#include "../runtime/interp_core.h"  /* interp_core_real32: B68 judges the real (not motion-smoothed) positions */
static int32_t ent_r32(gaddr a) { return interp_core_real32(G2H(a)); }

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "testhooks.h"  /* test_getenv: compiled out of release builds (Fable 6.3) */

#define FIELD_PRIM_CAP 0x3330

static float g_aspect;  /* 0 off, -1 = the window's shape, else width / height */
static int g_on, g_log;
static int g_frame;     /* this frame's logical width, 0 = 4:3 */
static float g_fx;      /* exact 384 x aspect */
static float g_fy;      /* order B: exact 640 / aspect when the window is narrower than 5:3, else 0 */
static float g_wide_now;
static float g_wide_now_y;  /* order B: the field pass factor on y */
static int g_frame_h;       /* order B: the field view height when narrower than 5:3, else 0 */
static int g_in_money, g_field_add;
static int g_ui_dy_add;  /* order B: StartBattleMenuSkill / StartBattleMenuEquipChange run (their lists move down by dy, x stays) */
static int g_in_battle, g_pane_add, g_cmd_add;  /* g_cmd_add: SetBtlPlayerCommand builds the command window (2.4) */  /* P2: BattleSceneDraw runs / the battle's pane widgets are being built */
static int g_en_s;                   /* P2: the enemy shift of this battle */
static int g_grp_add;                /* P4: the world-map viewer's right-panel widgets are being built (+dx) */

static uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static float bitsf(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static int ws_full_dx(void) { return g_frame && g_fx > 640.0f ? (int)ceilf((g_fx - 640.0f) * 0.5f) : 0; }  /* the whole screen: pictures, fills */
static int ws_dy(void) { return ws_margin(g_fy, 384.0f); }
/* owner 12-11 (16:9 cap, 1.2.0 enhance.c ws_ui_dx): UI anchoring uses at most the margin of a centred 16:9 box of the canvas height */
static int anch_scene(void);
static int g_blarge;  /* F1 "Battle window size: Large", fixed at InitBtl (large_on) */
/* 1.2.0 enhance.c ws_ui_dx: Compact (Fit's layout, owner 12-18) for the battle windows only, v0.6.1's 16:9 box of the canvas elsewhere; Large: Fit's */
static int ws_dx_battle(void);
static int ws_dx(void) {
    float fy = g_fy > 0.0f ? g_fy : 384.0f;
    if (anch_scene() != 4) return ws_ui_margin_canvas(ws_full_dx(), fy);
    return ws_dx_battle();
}
static int ws_dx_battle(void) {  /* the battle windows' anchoring margin (the touch command column's shift), also before the scene is 4 */
    float fy = g_fy > 0.0f ? g_fy : 384.0f;
    int dw = 0, dh = 0;
    gl1_window_size(&dw, &dh);
    int pk = ws_pixel_k(dw, dh);  /* B FULLWIDTH-FIT (1.2.0 enhance.c ws_ui_dx) */
    return ws_win_dx(g_bui_full, ws_large_in_use(g_blarge, dw, dh, pk, ws_full_dx(), g_fx, fy, 6 /* PANEL_LIFT */), ws_full_dx(), g_fx, fy, ws_side_inset_u(dw, dh, pk));
}
static void set_wide(float f) { g_wide_now = f; gl1_set_wide(f); }

static void refresh(void) {
    g_frame = 0; g_fx = 0; g_fy = 0; g_wide_now = 0; g_wide_now_y = 0; g_frame_h = 0;
    if (!g_on) return;
    int dw, dh;
    gl1_window_size(&dw, &dh);
    ws_axes_t r = ws_axes(g_aspect, dw, dh);  /* shared with 1.2.0 (wsaxis.h) */
    if (r.fy > 0) { g_fy = r.fy; g_frame_h = ws_view_h(r.fy); gl1_set_canvas_y(g_fy / 384.0f); }  /* order B: narrower than 5:3 */
    if (r.w <= 640) return;
    g_frame = r.w;
    g_fx = r.fx;
    gl1_set_canvas(g_fx / 640.0f);
}

static void layout_sync(int dx);
/* test knob FFD113_TEST_FIELD=timer,money (works with widescreen off too): pokes FieldClass (gc + 0x32c08) like 1.2.0's --fpoke:
 * timer = flags byte +0 |= 2 (| 8 when "timerpop"), counter +8 = 100; money = byte +0x568 = 1. The game data has no TIMER event. */
static void test_field_poke(void) {
    static const char *e;
    static int init;
    if (!init) { e = test_getenv("FFD113_TEST_FIELD"); init = 1; }
    if (!e) return;
    gaddr app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0;
    if (!gc) return;
    gaddr f = gc + 0x32c08;
    if (strstr(e, "timer")) { gst32(f, (gld32(f) & ~0xffu) | (gld32(f) & 0xff) | (strstr(e, "timerpop") ? 10 : 2)); gst32(f + 8, 100); }
    if (strstr(e, "money")) gst32(f + 0x568, (gld32(f + 0x568) & ~0xffu) | 1);
}

static void anchor_resync(int dx, int dy);
static void widget_resync(int dx, int dy);
static void en_resync(void);
static int g_installed;
static void ws_reconfigure(void);
static int g_bpush, g_blower;  /* (defined below) */
static int battle_push(void);
static int anch_scene(void);
static int ws_bdy(void);
void enhance113_frame_begin(void) {
    test_field_poke();
    /* W 12-20 (B, as 1.2.0 rt_enhance_frame_begin): F1 battle Position / Size changed in the settings menu during a battle: taken over here */
    if (anch_scene() == 4 && (g_blower != g_bui_lower || g_blarge != g_bui_large)) { g_blower = g_bui_lower; g_blarge = g_bui_large; }
    if (anch_scene() == 4) g_bpush = battle_push();  /* M 12-23, as 1.2.0: the look changed in a battle */
    if (pixpack_refresh_wanted()) pixpack_refresh(gl1_tex_has_alt, gl1_tex_pack_alt_for, gl1_tex_drop_alt);  /* Pixel mode turned on: the images already loaded */
    if (gl1_pixel_frame() && g_installed) ws_reconfigure();  /* a Picture size change that waited for the field message (owner 42) */
    refresh();  /* off: only zeroes the margins */
    {   /* Fable 2.4: a window resize or a Picture size change while items / a battle live: place them again (1.2.0 layout_sync order) */
        static int ldx = -1, lfdx, ldy, lbdy, lbl = -1;
        int dx = ws_dx(), fdx = ws_full_dx(), dy = ws_dy(), bdy = ws_bdy(), bl = g_blower * 2 + g_blarge;
        if (ldx >= 0 && (dx != ldx || fdx != lfdx || dy != ldy || bdy != lbdy || (lbl >= 0 && bl != lbl))) { anchor_resync(dx, dy); widget_resync(dx, dy); en_resync(); ctrlui_battle_relayout(); }
        ldx = dx; lfdx = fdx; ldy = dy; lbdy = bdy; lbl = bl;
    }
    if (!g_on) { layout_sync(0); return; }  /* widescreen off: the controller-UI main-menu layout only */
    layout_sync(ws_dx());
}

/* call the hooked function's own body from its hook (the nested call reaches the hook again: the flag lets it through) */
static uint32_t call_body(g32 *c, gaddr fn, int n, int *inside) {
    uint32_t a[4] = {c->r[0], c->r[1], c->r[2], c->r[3]};
    *inside = 1;
    uint32_t r = (uint32_t)g32_call(c, fn, n, a);
    *inside = 0;
    return r;
}

/* Field zoom-out: screen-coordinate event effects at unit scale (1.2.0 enhance.c scr_effects_note). 1.1.3: the same 13 slots at
 * FieldClass+0x64 (0x30 each, flags +8, BTLACT indexes +0x14 / +0x18); an end's MtxObjCtrl = GameClass+0x40c90 + 0x780 * index (BTLACT
 * +0x5f8, FieldClass::MoveEffect 0xb0380), the slot's MtxEfcCtrl = FieldClass+0x2d4 + 4 * slot (SetEffect 0xb0b00); 3D view =
 * FieldClass+0xa5c == 1 (IsViewMode3D). */
static void matrix(g32 *c, gaddr fn, gaddr gfx, float tx);  /* below: PushMatrix / Translate / PopMatrix */
static gaddr g_scr_obj[39];
static int g_scr_n;
static float g_scr_sx, g_scr_sy, g_scr_tx, g_scr_ty;  /* tx, ty: the wide / tall view's margins (owner 12-18, 1.2.0 enhance.c) */
static float g_far_sx, g_far_sy;  /* field zoom: DrawFar's backdrop at unit scale about the view's top-left (1.2.0 enhance.c); 0 = off */
/* the script's EFFECT at a screen position: x + (view width - 640) / 2, y + (view height - 384) / 2 (MoveScript 0xb74e8, three places, r0 = the
 * width / height): always the original view; the draw adds the margins (owner 12-23, chapter cards; 1.2.0 enhance.c 0x3d5020) */
static const uint32_t k_scr_place[6] = {0xb8282, 0xb9a56, 0xb9e40, 0xb82b6, 0xb9a8a, 0xb9e72};
static int hk_scr_place(g32 *c, gaddr pc, void *u) {
    (void)u;
    int k = 0;
    while (k < 5 && pc != IMG32(k_scr_place[k])) k++;
    c->r[0] = k < 3 ? 0x44200000u : 0x43c00000u;  /* 640.0 / 384.0 */
    return G32_HOOK_CONTINUE;
}
static void scr_effects_note(gaddr field, float sx, float sy) {
    static int off = -1;  /* TEST FFD_NO_SCRFX: the zoom applies to them too (before / after shots) */
    if (off < 0) off = test_getenv("FFD_NO_SCRFX") != NULL;
    gaddr app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0;
    g_scr_n = 0;
    if (!gc || off) return;
    for (int i = 0; i < 13; i++) {
        gaddr s = field + 0x64 + (gaddr)i * 0x30;
        if (!gld32(s)) continue;
        uint32_t fl = gld32(s + 8);
        if (g_log) { static uint32_t seen[13]; if (seen[i] != fl) g32_log("field zoom: effect slot %d flags %#x\n", i, fl); seen[i] = fl; }
        if (!(fl & 0x3000) || ((fl & 4) && (fl & 0x10)) || ((fl & 8) && (fl & 0x20))) continue;  /* screen end, no character end */
        for (int e = 0; e < 2; e++) {
            uint32_t idx = gld32(s + 0x14 + 4 * (gaddr)e);
            gaddr o = idx < 13 ? gld32(gc + 0x40c90 + idx * 0x780) : 0;
            if (o) g_scr_obj[g_scr_n++] = o;
        }
        gaddr efc = gld32(field + 0x2d4 + (gaddr)i * 4);
        if (efc) g_scr_obj[g_scr_n++] = efc;
    }
    g_scr_sx = sx; g_scr_sy = sy;
    if (g_scr_n && g_log) { static int last; if (last != g_scr_n) g32_log("field zoom: %d screen-coordinate effect object(s) at unit scale\n", g_scr_n); last = g_scr_n; }
}
static int scr_draw(g32 *c, gaddr body, int nargs, int *in) {  /* MtxObjCtrl::Draw(obj, gfx) 0x767a8 / MtxEfcCtrl::Draw(efc, gfx, m) 0x6f20e */
    if (*in || !g_scr_n) return G32_HOOK_CONTINUE;
    gaddr obj = c->r[0], gfx = c->r[1], m = c->r[2];
    int hit = 0;
    for (int i = 0; i < g_scr_n; i++) hit |= g_scr_obj[i] == obj;
    if (!hit) return G32_HOOK_CONTINUE;
    uint32_t sc[5] = {gfx, fbits(g_scr_sx), fbits(g_scr_sy), fbits(1.0f), fbits(1.0f)};
    matrix(c, IMG32(0x725a1), gfx, 0);  /* PushMatrix */
    g32_call(c, IMG32(0x72711), 5, sc);  /* Scale */
    if (g_scr_tx != 0 || g_scr_ty != 0) { uint32_t t[4] = {gfx, fbits(g_scr_tx), fbits(g_scr_ty), 0}; g32_call(c, IMG32(0x72679), 4, t); }  /* Translate, after the scale */
    /* owner 12-19: the Coins box starts left of / above the original screen; clipped to the centred 640 x 384 (1.2.0 enhance.c) */
    int clip = (g_scr_tx != 0 || g_scr_ty != 0) && !getenv("FFD_NO_SCRFX_CLIP");
    /* owner 12-23: an effect that tints the whole screen is no box (1.2.0 enhance.c) */
    if (clip && body == IMG32(0x6f20f) && gld32(obj + 0x38) && gld32(obj + 0x44) && gld32(obj + 0xac)) {
        const int t = ws_efc_tints((const uint8_t *)G2H(gld32(obj + 0x44)), (const uint8_t *)G2H(gld32(obj + 0xac)), (int)gld32(obj + 0x40));
        const float k = t == 2 ? ws_efc_cover(640.0f + 2.0f * g_scr_tx) : 1.0f;
        if (t) clip = 0;
        if (k > 1.0f) {  /* around the view's centre, the pass's origin */
            uint32_t tr[4] = {gfx, fbits((k - 1.0f) * g_scr_tx), fbits((k - 1.0f) * g_scr_ty), 0}, s[5] = {gfx, fbits(k), fbits(k), fbits(1.0f), fbits(1.0f)};
            g32_call(c, IMG32(0x72679), 4, tr);
            g32_call(c, IMG32(0x72711), 5, s);
        }
    }
    if (clip) { uint32_t a[5] = {gfx, 0, 0, 640, 384}; g32_call(c, IMG32(0x71ec5), 5, a); }  /* MtxGraphics3D::SetScissor */
    c->r[0] = obj; c->r[1] = gfx; c->r[2] = m;
    call_body(c, body, nargs, in);
    if (clip) { uint32_t a[1] = {gfx}; g32_call(c, IMG32(0x72071), 1, a); }  /* ResetScissor */
    matrix(c, IMG32(0x725dd), gfx, 0);  /* PopMatrix */
    return G32_HOOK_RETURN;
}
static int hk_objdraw(g32 *c, gaddr pc, void *u) { static int in; (void)pc; (void)u; return scr_draw(c, IMG32(0x767a9), 2, &in); }
static int hk_efcdraw(g32 *c, gaddr pc, void *u) {
    static int in, in_sm;
    (void)pc; (void)u;
    gaddr o = c->r[0], d = !in_sm && !in && g_interp_smooth ? gld32(o + 0x38) : 0;
    if (d) {  /* motion smoothing of effects and damage numbers (1.2.0 enhance.c 0x36cd44) */
        gaddr la = gld32(o + 0xac);
        im_efc_t e = {o, la, d, (uint8_t *)G2H(o + 0x14), (uint8_t *)G2H(o + 0x28), la ? (uint8_t *)G2H(la) : NULL, (int)gld32(o + 0x40)};
        int k = interp_more_efc(&e);
        call_body(c, IMG32(0x6f20f), 3, &in_sm);
        if (k) interp_more_efc_end();
        return G32_HOOK_RETURN;
    }
    return g_on ? scr_draw(c, IMG32(0x6f20f), 3, &in) : G32_HOOK_CONTINUE;  /* (off: g_scr_* may be left from before) */
}

/* motion smoothing of the menus (B153 part 2; 1.2.0 enhance.c 0x3f4980 .. 0x407ca8): a list's scroll, a menu page's slide and item scroll. The
 * job list's entry has the controller UI's own site too (cui_eng113.c k_pre 0xcff30): one hook per pc, so it runs from here */
int cui113_listdraw_pre(g32 *c, gaddr pc);  /* cui_eng113.c */
static int hk_listdraw(g32 *c, gaddr pc, void *u) {
    static int in[2];
    const int j = u ? 1 : 0;
    gaddr l = c->r[0];
    if (!in[j] && g_interp_smooth && l) {
        const float thr = (j ? gld8(l + 0xa4) && gld8(l + 0xa6) : gld8(l + 0xcc) && gld8(l + 0xce)) ? 0 : 64;
        const im_val_t v[2] = {{(uint8_t *)G2H(l + 0x44), IM_F32, 0, thr}, {(uint8_t *)G2H(l + 0x48), IM_F32, 0, thr}};
        im_undo_t un;
        if (interp_more_small(l, v, 2, &un)) {
            call_body(c, j ? IMG32(0xd156d) : IMG32(0xcff31), 2, &in[j]);
            interp_more_small_end(&un);
            return G32_HOOK_RETURN;
        }
    }
    return j ? G32_HOOK_CONTINUE : cui113_listdraw_pre(c, pc);
}
static float gldf(gaddr a);
static int hk_pagedraw(g32 *c, gaddr pc, void *u) {
    static int in;
    (void)pc;
    gaddr m = c->r[0];
    if (in || !g_interp_smooth || !m) return G32_HOOK_CONTINUE;
    const im_val_t v[2] = {{(uint8_t *)G2H(m + 0xb40), IM_I32, 0, gld32(m + 0xb3c) == 2 ? 0 : 200}, {(uint8_t *)G2H(m + 0xb50), IM_I32, 0, interp_more_itemscroll_thr(gld32(m + 0xb6c), gld8(m + 0xb38), gldf(m + 0xb74))}};
    im_undo_t un;
    if (!interp_more_small(m + 0xb40, v, 2, &un)) return G32_HOOK_CONTINUE;
    call_body(c, u ? IMG32(0xe00b5) : IMG32(0xe19d9), 2, &in);
    interp_more_small_end(&un);
    return G32_HOOK_RETURN;
}

int cui113_particles_look(g32 *c, gaddr pc);  /* cui_eng113.c: the controller UI's battlefield translate at the same entry (one hook per pc) */
static int hk_particles(g32 *c, gaddr pc, void *u) {  /* MtxParticleManager::Draw(manager, gfx) (part 4; 1.2.0 0x3776b8) */
    static int in;
    (void)u;
    gaddr m = c->r[0];
    if (in || !g_interp_smooth || !m) return cui113_particles_look(c, pc);
    int n = 0;
    for (gaddr p = gld32(m); p && n < 4096; p = gld32(p + 4), n++)
        if (gld32(p + 0x10) == 1 && (int)gld32(p + 0x14) > 0)
            interp_more_particle(p, (uint8_t *)G2H(p + 0x18), (uint8_t *)G2H(p + 0x30), (int)gld32(p + 0x14), gld32(p + 0x198));
    if (!n) return cui113_particles_look(c, pc);
    call_body(c, IMG32(0x76ee5), 2, &in);
    interp_more_particles_end();
    return G32_HOOK_RETURN;
}
static int hk_bganime(g32 *c, gaddr pc, void *u) {  /* the drifting layer (part 3; 1.2.0 0x3c9fdc) */
    static int in;
    (void)pc; (void)u;
    gaddr f = c->r[0];
    if (in || !g_interp_smooth || !f) return G32_HOOK_CONTINUE;
    const im_val_t v[2] = {{(uint8_t *)G2H(f + 0xbe7c), IM_I32, 0, 64}, {(uint8_t *)G2H(f + 0xbe80), IM_I32, 0, 64}};
    im_undo_t un;
    if (!interp_more_small(f + 0xbe7c, v, 2, &un)) return G32_HOOK_CONTINUE;
    call_body(c, IMG32(0xb1a91), 2, &in);
    interp_more_small_end(&un);
    return G32_HOOK_RETURN;
}

static int g_mapedge_pass;
static const mapedge_page_t *g_credits_pass;  /* a page of the end credits in the wide pass (mapedge_credits) */
static int g_credits_dx;  /* how far its names move into the middle of their half (mapedge_credits_dx) */
static int g_nowrap_pass;  /* the slot game's map in the wide pass: its x wrap off (mapedge_nowrap_map; 1.2.0 enhance.c) */
/* the map extends its edges (mapedge.h; 1.1.3 offsets from B62, far flag from DrawFar 0xb1660): as 1.2.0 mapedge_map_on */
static int g_mapedge_kept;  /* the sides of the current map that keep the game's outside (mapedge_kept_sides) */
static int mapedge_map_on(gaddr f) {
    gaddr rec = gld32(f + 0xbf2c), app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0;  /* scenario GameClass+0x190c0, map FieldClass+0xbf00 */
    int n = (int)gld32(f + 0xbf28), wrap = 0;
    for (int i = 0; rec && i < n && i < 8; i++) wrap |= gld8(rec + (gaddr)i * 0x1c + 3) || gld8(rec + (gaddr)i * 0x1c + 4);
    int scen = gc ? (int)gld32(gc + 0x190c0) : -1, excl = gc && mapedge_excluded(scen, (int)gld32(f + 0xbf00));
    int on = rec && gc && mapedge_map_ok(gld32(f + 0xa5c) == 1, gld8(f + 0xbe0c), wrap, (int)gld32(f + 0xbdc8), (int)gld32(f + 0xbf10), scen, (int)gld32(f + 0xbf00));
    g_mapedge_kept = on ? mapedge_kept_sides(scen, (int)gld32(f + 0xbf00)) : 0;
    static int last = -1, lastv = -1, logon = -1;
    if (logon < 0) logon = getenv("FFD_MAPEDGE_LOG") != NULL;
    if (logon && ((int)gld32(f + 0xbf00) != last || (int)gld32(f + 0xa5c) != lastv)) {  /* TEST (a map entry or a view-mode switch) */
        last = (int)gld32(f + 0xbf00); lastv = (int)gld32(f + 0xa5c);
        char r[64] = "";
        for (int i = 0, k = 0; rec && i < n && i < 4; i++) k += snprintf(r + k, sizeof r - (size_t)k, " %d%s%s", (int)gld32(rec + (gaddr)i * 0x1c + 8),
                                                                     gld8(rec + (gaddr)i * 0x1c + 3) ? "wx" : "", gld8(rec + (gaddr)i * 0x1c + 4) ? "wy" : "");
        g32_log("mapedge: map %d %dx%d set %d chip %#x view %d far %d rates%s -> %s\n", last, (int)gld32(f + 0xbf08), (int)gld32(f + 0xbf0c), (int)gld32(f + 0xbdc8),
                (int)gld32(f + 0xbf10), (int)gld32(f + 0xa5c), (int)gld8(f + 0xbe0c), r, on ? "clamp" : excl ? "as the game (excluded)" : "as the game");
    }
    return on;
}
/* GetCurrentChipAnime's kinds: 0 loops (divides by the frame count n), 1 goes back and forth (by 2 * (n - 1)), others frame 0 */
static int enh_anime_ok(uint32_t kind, int n) { return kind > 1 || n >= 1 + (int)kind; }
/* FieldClass::GetUpdateChipIDOfPosition(field r0, layer r1, col r2, row r3): map edges outdoors (mapedge.h) */
static int hk_chippos(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    if (!g_mapedge_pass) return G32_HOOK_CONTINUE;
    gaddr f = c->r[0];
    int layer = (int)c->r[1], col = (int)c->r[2], row = (int)c->r[3];
    if (layer < 0 || layer >= (int)gld32(f + 0xbf28)) return G32_HOOK_CONTINUE;
    if (g_credits_pass && layer == g_credits_pass->layer) {  /* the end credits: the plain area behind the text (mapedge_cover; 1.2.0 enhance.c) */
        mapedge_cover(g_credits_pass, &col, &row);
        c->r[2] = (uint32_t)col; c->r[3] = (uint32_t)row;
        return G32_HOOK_CONTINUE;
    }
    if (g_credits_pass && mapedge_page_end(g_credits_pass, layer, &col, &row)) { c->r[2] = (uint32_t)col; c->r[3] = (uint32_t)row; }
    if (g_nowrap_pass) {  /* the slot game: past an edge or above / below the machine, its plain cells (mapedge_repeat; 1.2.0 enhance.c) */
        mapedge_repeat((int)gld32(f + 0xbf08), layer, &col, &row);
        c->r[2] = (uint32_t)col; c->r[3] = (uint32_t)row;
        return G32_HOOK_CONTINUE;
    }
    {   /* findings 25 / 26, B83: every cell past the edge from the game's own tiles (runtime/edgeload.h; 1.2.0 enhance.c 0x3be308); the B65
         * clamp below until the tables are ready and on 3D-view maps. Sheet sets f + 0xbdc8 + 0x10 i, scenario GameClass+0x190c0, map
         * f + 0xbf00, view mode f + 0xa5c */
        gaddr app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0;
        int w = (int)gld32(f + 0xbf08), h = (int)gld32(f + 0xbf0c);
        uint32_t cell;
        int r = gc && gld32(f + 0xa5c) != 1 && (col < 0 || row < 0 || col >= w || row >= h) ?
                edge_cell((int)gld32(gc + 0x190c0), (int)gld32(f + 0xbf00), layer, w, h, col, row, (int)gld32(f + 0xbdc8), (int)gld32(f + 0xbdd8), &cell) : 0;
        if (r == 1) {  /* Fable S1: an animated chip takes its current frame, as the game does inside the map (0xa9c3a ->
                        * GetCurrentChipAnimeOfChipID 0xa9df9; info table f + 0xbe08, 4-byte entries) */
            gaddr info = cell ? gld32(gld32(gld32(f + 0xbe08) + 4 * (gaddr)(cell >> 8)) + 4 * (gaddr)(cell & 0xff)) : 0;
            if (info && gld32(info + 0xc) == 1 && enh_anime_ok(gld32(info + 0x10), (int)gld32(info + 0x14))) {
                uint32_t a[2] = {f, cell};
                cell = (uint32_t)g32_call(c, IMG32(0xa9df9), 2, a);
            }
            c->r[0] = cell;
            return G32_HOOK_RETURN;
        }
        if (r == 3) return G32_HOOK_CONTINUE;
    }
    if (!mapedge_map_on(f)) return G32_HOOK_CONTINUE;
    if (mapedge_clamp((int)gld32(gld32(f + 0xbf2c) + (gaddr)layer * 0x1c + 8), (int)gld32(f + 0xbf08), (int)gld32(f + 0xbf0c), g_mapedge_kept, &col, &row)) {
        c->r[2] = (uint32_t)col; c->r[3] = (uint32_t)row;
    }
    return G32_HOOK_CONTINUE;
}
/* FieldClass::DrawChara(field r0, gfx r1, chara r2, matrix r3) 0xaaf84: an actor parked outside the map is not drawn there (mapedge.h) */
static int hk_drawchara(g32 *c, gaddr pc, void *u) {
    static int in;
    (void)pc; (void)u;
    if (in || !g_mapedge_pass) return G32_HOOK_CONTINUE;
    gaddr f = c->r[0], ch = c->r[2];
    int x = (int)gld32(ch + 0x34) + (int)gld32(ch + 0x54), y = (int)gld32(ch + 0x58);
    if (ch == f + 0xbc4) {  /* the player (record 0): B67 (records f + 0xbc4 + 200 i, look index f + 0x8ecc; 1.2.0 enhance.c 0x3bfed0) */
        int look = (int)gld32(f + 0x8ecc);
        gaddr lr = f + 0xbc4 + (gaddr)look * 200;
        if (look > 0 && look < 0x40 && mapedge_player_parked(look, (int)gld32(ch + 0x54), (int)gld32(ch + 0x58), (int)gld32(lr + 0x54), (int)gld32(lr + 0x58))) {
            if (getenv("FFD_MAPEDGE_LOG")) { static int lm = -1; if (lm != (int)gld32(f + 0xbf00)) { lm = (int)gld32(f + 0xbf00); g32_log("mapedge: map %d player at %d,%d off the camera (look %d), not drawn\n", lm, (int)gld32(ch + 0x54), (int)gld32(ch + 0x58), look); } }
            return G32_HOOK_RETURN;
        }
    }
    {   gaddr app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0;
        if (gc && ent_flat_fire((int)gld32(gc + 0x190c0), (int)gld32(f + 0xbf00), (int)gld32(ch))) return G32_HOOK_RETURN; }
    ent_out eo = {0, 0, 0, 256};
    {   /* B68 (runtime/entrance.h; 1.2.0 enhance.c 0x3bfed0): scripted walk-ins. 1.1.3: records f + 0xbc4 (200 each, same fields), a scene =
         * an event with stack depth *(f + 0xd2e0)[i] > 0 whose root frame **(*(f + 0xd2dc) + 4 i) is active (+0 = 1) and not parallel (+0x10 = 0),
         * count f + 0xd2bc (IsRootEventActive 0xb6ce8, IsEventStackEnabled 0xb6f28); walk queue int[32] at f + 0x6bc4 + 0x80 * slot */
        int idx = (int)((ch - (f + 0xbc4)) / 200), ev = 0, n = (int)gld32(f + 0xd2bc);
        gaddr run = gld32(f + 0xd2e0), stk = gld32(f + 0xd2dc), lsa = gld32(f + 0xbea0);
        for (int i = 0; run && stk && i < n && i < 512 && !ev; i++)
            if ((int32_t)gld32(run + 4u * (gaddr)i) > 0) { gaddr fr = gld32(gld32(stk + 4u * (gaddr)i)); ev = fr && gld32(fr) == 1 && gld32(fr + 16) == 0; }
        int L = (int)gld32(ch + 8), slot = (int)gld32(ch + 0x50), qi = (int)gld32(ch + 0x84), qn = (int)gld32(ch + 0x88), cmd = -1, n1 = -1;
        if (slot >= 0 && slot < 64 && qi >= 1 && qi <= qn && qn <= 32) {
            gaddr q = f + 0x6bc4 + 0x80u * (gaddr)slot;
            cmd = (int)gld32(q + 4u * (gaddr)(qi - 1)); n1 = 1;
            for (int j = qi; j < qn && (int)gld32(q + 4u * (gaddr)j) == cmd; j++) n1++;
        }
        if (idx > 0 && idx < ENT_N && (ch - (f + 0xbc4)) % 200 == 0 && lsa && L >= 0 && L < (int)gld32(f + 0xbf28) &&
            gld32(f + 0xa5c) != 1) {  /* Fable N5: not in the 3D view (view mode 1), whose picture is not the 2D camera's */
            float fx = bitsf(gld32(f + 0xd898)), fy = bitsf(gld32(f + 0xd89c));
            int xr = ent_r32(ch + 0x34) + ent_r32(ch + 0x54), yr = ent_r32(ch + 0x58);  /* the real position (x / y may be motion-smoothed) */
            ent_in a = {idx, xr, yr, (int)gld32(ch + 0x74), (int)gld32(ch + 0x78), cmd, n1,
                        xr - ent_r32(lsa + (gaddr)L * 0x30) - (int)fx, yr - ent_r32(lsa + (gaddr)L * 0x30 + 4) - (int)fy, (int)fx, (int)fy,
                        (int)gld32(f + 0xbf08) * 32, (int)gld32(f + 0xbf0c) * 32, ev, 0, 0, x, y, (int)gld32(ch + 0xac), 0};
            {   int cx = xr / 32, cy = yr / 32, w = (int)gld32(f + 0xbf08), h = (int)gld32(f + 0xbf0c), n = (int)gld32(f + 0xbf28), any = 0;
                gaddr rec = gld32(f + 0xbf2c);
                for (int l = 0; rec && l < n && !any; l++) {  /* a layer that goes round both ways is the sky */
                    gaddr r = rec + (gaddr)l * 0x1c, t = gld8(r) && !(gld8(r + 3) && gld8(r + 4)) ? gld32(r + 0x10) : 0;
                    any = t && cx >= 0 && cy >= 0 && cx < w && cy < h && gld8(t + 2 * ((gaddr)cy * (gaddr)w + (gaddr)cx));
                }
                a.nowhere = rec && xr >= 0 && yr >= 0 && cx < w && cy < h && !any; }
            a.done = gld32(ch + 0x88) <= gld32(ch + 0x84) && gld32(ch + 0x68) <= gld32(ch + 0x44);  /* B97: MoveCharaEvent 0x0a5e8c's "walk over" */
            if (ev && (g_ent.s[idx].mode == 0 || g_ent.s[idx].mode == 4)) {  /* B86: a step-on event (boot 6) whose rect holds its cell: the map's
                                                                             * event headers (*(+0xd2c0), 4-byte pointers, count +0xd2bc) */
                gaddr arr = gld32(f + 0xd2c0);  /* a pointer to the array, as in 1.2.0 */
                int n = arr ? (int)gld32(f + 0xd2bc) : 0, cx = x / 32, cy = y / 32, id = (int)(gld32(ch) & 0xffff);
                for (int i = 0; i < n && i < 512 && !a.door; i++) {
                    gaddr hp = gld32(arr + 4u * (gaddr)i);
                    if (!hp || gld8(hp + 8) != 6 || (gld8(hp) << 8 | gld8(hp + 1)) == id) continue;
                    int ex = gld8(hp + 2), ey = gld8(hp + 3), ew = gld8(hp + 4), eh = gld8(hp + 5);
                    a.door = cx >= ex && cx < ex + (ew ? ew : 1) && cy >= ey && cy < ey + (eh ? eh : 1);
                }
            }
            int m0 = g_ent.s[idx].mode, w0 = g_ent.s[idx].why;
            static int el = -1;  /* Fable N9: FFD_ENT_LOG read once (was a getenv per actor per render), as enhance.c */
            if (el < 0) el = test_getenv("FFD_ENT_LOG") != NULL;
            eo = ent_actor(&a);
            if (w0 != g_ent.s[idx].why && el)  /* TEST: why a walk-in candidate was rejected (as enhance.c, 1.2.0) */
                g32_log("ent: map %d frame %d actor %d eid %d rejected (%s) at %d,%d rel %d,%d\n", g_ent.map, g_ent.frame, idx, (int)gld32(ch),
                        g_ent.s[idx].why == 1 ? "seen before" : g_ent.s[idx].why == 3 ? "on a map exit" : "camera moving", a.x, a.y, a.relx, a.rely);
            if (el && m0 != g_ent.s[idx].mode)
                g32_log("ent: map %d frame %d actor %d eid %d mode %d -> %d at %d,%d rel %d,%d ev %d state %d act %d cmd %d n1 %d e %d tick %d\n", g_ent.map, g_ent.frame, idx,
                        (int)gld32(ch), m0, g_ent.s[idx].mode, a.x, a.y, a.relx, a.rely, ev, a.state, a.action, cmd, n1, g_ent.s[idx].e, g_ent.tick);
            if (eo.skip) return G32_HOOK_RETURN;
        }
    }
    if (mapedge_map_on(f) && mapedge_actor_outside(x, y, (int)gld32(f + 0xbf08), (int)gld32(f + 0xbf0c), g_mapedge_kept)) {
        if (getenv("FFD_MAPEDGE_LOG")) { static gaddr last; if (last != ch) { last = ch; g32_log("mapedge: map %d actor %#x at %d,%d outside, not drawn\n", (int)gld32(f + 0xbf00), (unsigned)(ch - f), x, y); } }
        return G32_HOOK_RETURN;
    }
    /* finding 27: an actor on a wrapping layer, the copy nearest the view's centre (mapedge_wrap_shift; 1.2.0 enhance.c 0x3bfed0). 1.1.3
     * (FieldClass::ToScreenX / Y 0xa4acc): layer scroll *(f + 0xbea0) + 0x30 * layer (x, y), view offset floats f + 0xd898 / 0xd89c, map
     * f + 0xbf08 / 0xbf0c cells, wrap flags in the layer records f + 0xbf2c (0x1c each) +3 / +4 */
    gaddr rec = gld32(f + 0xbf2c), lsa = gld32(f + 0xbea0);
    int L = (int)gld32(ch + 8);
    if (!rec || !lsa || L < 0 || L >= (int)gld32(f + 0xbf28)) return G32_HOOK_CONTINUE;
    float fx = bitsf(gld32(f + 0xd898)), fy = bitsf(gld32(f + 0xd89c));
    int sx = gld8(rec + (gaddr)L * 0x1c + 3) ? mapedge_wrap_shift((int)fx, (int)gld32(f + 0xbf08) * 32) : 0;
    int sy = gld8(rec + (gaddr)L * 0x1c + 4) ? mapedge_wrap_shift((int)fy, (int)gld32(f + 0xbf0c) * 32) : 0;
    {   int wx = 0, wy = 0, n = (int)gld32(f + 0xbf28);  /* layers that do not go round */
        for (int l = 0; l < n; l++) if (gld8(rec + (gaddr)l * 0x1c)) { wx |= !gld8(rec + (gaddr)l * 0x1c + 3); wy |= !gld8(rec + (gaddr)l * 0x1c + 4); }
        if ((wx && gld8(rec + (gaddr)L * 0x1c + 3) && mapedge_wrap_copy(x - (int)gld32(lsa + (gaddr)L * 0x30), (int)fx, (int)gld32(f + 0xbf08) * 32, 336)) ||
            (wy && gld8(rec + (gaddr)L * 0x1c + 4) && mapedge_wrap_copy(y - (int)gld32(lsa + (gaddr)L * 0x30 + 4), (int)fy, (int)gld32(f + 0xbf0c) * 32, 208))) return G32_HOOK_RETURN; }
    if (!sx && !sy && !eo.dx && !eo.dy && eo.alpha >= 256) return G32_HOOK_CONTINUE;
    gaddr la = lsa + (gaddr)L * 0x30;
    uint32_t lx = gld32(la), ly = gld32(la + 4), px = gld32(ch + 0x54), py = gld32(ch + 0x58), al = gld32(ch + 0x6c);
    gst32(la, lx + (uint32_t)sx); gst32(la + 4, ly + (uint32_t)sy); gst32(f + 0xd898, fbits(fx - (float)sx)); gst32(f + 0xd89c, fbits(fy - (float)sy));
    gst32(ch + 0x54, px + (uint32_t)eo.dx); gst32(ch + 0x58, py + (uint32_t)eo.dy); gst32(ch + 0x6c, (uint32_t)((int)al * eo.alpha / 256));  /* B68 offset / fade */
    call_body(c, IMG32(0xaaf85), 4, &in);
    gst32(la, lx); gst32(la + 4, ly); gst32(f + 0xd898, fbits(fx)); gst32(f + 0xd89c, fbits(fy));
    gst32(ch + 0x54, px); gst32(ch + 0x58, py); gst32(ch + 0x6c, al);
    return G32_HOOK_RETURN;
}

/* FieldClass::DrawSentence(field, gfx) 0xafbac: the end credits' names in the middle of their half (1.2.0 enhance.c 0x3c6f58); 16 slots of 0x48 from +0x574, x at +0x2c */
static int hk_sentence(g32 *c, gaddr pc, void *u) {
    static int in;
    (void)pc; (void)u;
    const gaddr f = c->r[0], app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0;
    if (in || !g_credits_dx || !gc || !mapedge_credits((int)gld32(gc + 0x190c0), (int)gld32(f + 0xbf00))) return G32_HOOK_CONTINUE;
    const uint32_t dx = (uint32_t)g_credits_dx;
    for (gaddr i = 0, x = f + 0x574 + 0x2c; i < 16; i++, x += 0x48) gst32(x, gld32(x) + dx);
    call_body(c, IMG32(0xafbad), 2, &in);
    for (gaddr i = 0, x = f + 0x574 + 0x2c; i < 16; i++, x += 0x48) gst32(x, gld32(x) - dx);
    return G32_HOOK_RETURN;
}
static int hk_mapfield(g32 *c, gaddr pc, void *u) {
    static int in, in_haze;
    (void)pc; (void)u;
    if (!in) g_credits_dx = 0;
    if (!in && !in_haze) {  /* B154: the world map's haze (+0xd684, read by Set3DFog 0xaa150) in the colour of the i-mode Dusk sky (1.2.0 enhance.c) */
        gaddr fld = c->r[0];
        uint32_t was = gld32(fld + 0xd684), now = pixpack_haze(was);
        if (now != was) {
            gst32(fld + 0xd684, now);
            call_body(c, IMG32(0xa9ffd), 3, &in_haze);
            gst32(fld + 0xd684, was);
            return G32_HOOK_RETURN;
        }
    }
    if (!g_on) return G32_HOOK_CONTINUE;
    if (!in) {  /* B68 walk-ins (runtime/entrance.h): one tick per field frame; the camera = the first layer without an auto-scroll rate */
        gaddr lsa = gld32(c->r[0] + 0xbea0), la = 0; int nl = (int)gld32(c->r[0] + 0xbf28);
        for (int i = 0; lsa && i < nl && i < 8 && !la; i++) if (!gld32(lsa + 0x30u * (gaddr)i + 0x10) && !gld32(lsa + 0x30u * (gaddr)i + 0x14)) la = lsa + 0x30u * (gaddr)i;
        int look = (int)gld32(c->r[0] + 0x8ecc); gaddr lr = c->r[0] + 0xbc4 + 200u * (gaddr)(look >= 0 && look < 64 ? look : 0);
        ent_new_frame((int)gld32(c->r[0] + 0xbf00), (la ? ent_r32(la) : 0) - ent_r32(lr + 0x54), (la ? ent_r32(la + 4) : 0) - ent_r32(lr + 0x58), look); }
    /* field zoom-out (docs/FIELD-ZOOM.md, setting field_zoom): view size z x the canvas, viewport unchanged. The card game (scenario
     * GameClass+0x190c0 = 7, map FieldClass+0xbf00 = 350) stays at 1x: its touch test (SetTriggerKeyPush) assumes unit scale. */
    float zoom = gl1_field_zoom();
    if (zoom != 1.0f) {
        gaddr app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0;
        if (gc && gld32(gc + 0x190c0) == 7 && gld32(c->r[0] + 0xbf00) == 350) zoom = 1.0f;
    }
    if (in || (!g_frame && !g_frame_h && zoom == 1.0f)) return G32_HOOK_CONTINUE;
    float prev = g_wide_now, prev_y = g_wide_now_y;
    int vw = g_frame ? g_frame : 640, vh = g_frame_h ? g_frame_h : 384, zx = g_frame || zoom != 1.0f, zy = g_frame_h || zoom != 1.0f;
    /* zoomed: the 8 tile batches (FieldClass+0xbea4, MtxPrimitive 0x44 each, capacity +0x30, fill +0x10) follow the zoomed view,
     * re-inited live (MtxPrimitive::Init, as 1.2.0); zoom off: FieldSceneInit's cap (hk_prim_init) as before */
    const float zw = zoom != 1.0f ? ws_zoom_view(vw, zoom) : (float)vw, zh = zoom != 1.0f ? ws_zoom_view(vh, zoom) : (float)vh;
    gaddr prims = zoom != 1.0f ? gld32(c->r[0] + 0xbea4) : 0;
    int cap = prims ? ws_field_prim_cap(zw, zh, FIELD_PRIM_CAP) : 0;
    for (int i = 0; prims && i < 8; i++)
        if ((int)gld32(prims + (gaddr)i * 0x44 + 0x30) < cap) {
            uint32_t a[4] = {prims + (uint32_t)i * 0x44, 4, 1, (uint32_t)cap}, sv[4] = {c->r[0], c->r[1], c->r[2], c->r[3]};
            g32_call(c, IMG32(0x76f25), 4, a);  /* the nested call leaves r0-r3 changed: DrawMapField's arguments are put back */
            for (int j = 0; j < 4; j++) c->r[j] = sv[j];
            if (i == 7) g32_log("field zoom: tile batches raised to %d vertices\n", cap);
        }
    if (zx) {
        gst32(c->r[0] + 0xc, fbits(zw));  /* view width; SceneDraw wrote 640 at its start */
        set_wide(vw / 640.0f);
    }
    /* not in the 3D view. Zoomed: at unit scale; wide / tall view (owner 12-18, the casino's Coins panel): moved by the view's margins
     * (1.2.0 enhance.c DrawMapField) */
    if ((zoom != 1.0f || vw != 640 || vh != 384) && gld32(c->r[0] + 0xa5c) != 1) {
        g_scr_tx = (zw - 640) * 0.5f; g_scr_ty = (zh - 384) * 0.5f;  /* the (zoomed) view's own size, not the plain one */
        scr_effects_note(c->r[0], zw / (float)vw, zh / (float)vh);
    }
    if (zoom != 1.0f) g_far_sx = zw / (float)vw, g_far_sy = zh / (float)vh;
    if (zy) {  /* order B: view height +0x10, the pass grows vertically (shared rule, wsaxis.h) */
        gst32(c->r[0] + 0x10, fbits(zh));
        g_wide_now_y = vh / 384.0f; gl1_set_wide_y(g_wide_now_y);
    }
    g_mapedge_pass = 1;  /* map edges outdoors (mapedge.h): only in this wider / zoomed pass */
    gaddr fld = c->r[0], lrec = gld32(fld + 0xbf2c);
    int nl = (int)gld32(fld + 0xbf28);
    uint8_t wx[8] = {0};
    g_nowrap_pass = lrec && mapedge_nowrap_map((int)gld32(fld + 0xbf00));  /* the slot game: no x wrap in this pass (mapedge.h) */
    for (int i = 0; g_nowrap_pass && i < nl && i < 8; i++) { wx[i] = (uint8_t)gld8(lrec + (gaddr)i * 0x1c + 3); *(uint8_t *)G2H(lrec + (gaddr)i * 0x1c + 3) = 0; }
    const gaddr app_ = gld32(IMG32(0x28c808)), gc_ = app_ ? gld32(app_) : 0;
    g_credits_pass = lrec && gc_ ? mapedge_credits((int)gld32(gc_ + 0x190c0), (int)gld32(fld + 0xbf00)) : NULL;
    if (g_credits_pass && g_credits_pass->layer >= nl) g_credits_pass = NULL;
    if (g_credits_pass) {
        int dw = 0, dh = 0;
        gl1_window_size(&dw, &dh);
        g_credits_dx = mapedge_credits_dx(g_credits_pass, vw, zw, ws_side_inset_u(dw, dh, ws_pixel_k(dw, dh)));
    }
    uint8_t *const cx = g_credits_pass ? (uint8_t *)G2H(lrec + (gaddr)g_credits_pass->layer * 0x1c + 3) : NULL, cx_was = cx ? *cx : 0;
    uint8_t *const ex = g_credits_pass && g_credits_pass->end ? (uint8_t *)G2H(lrec + 3) : NULL, ex_was = ex ? *ex : 0;  /* (its lowest layer; 1.2.0 enhance.c) */
    if (cx) *cx = 0;
    if (ex) *ex = 0;
    call_body(c, IMG32(0xa9ffd), 3, &in);
    if (ex) *ex = ex_was;
    if (cx) *cx = cx_was;
    g_credits_pass = NULL;
    for (int i = 0; g_nowrap_pass && i < nl && i < 8; i++) *(uint8_t *)G2H(lrec + (gaddr)i * 0x1c + 3) = wx[i];
    g_nowrap_pass = 0;
    g_mapedge_pass = 0;
    g_scr_n = 0;
    g_far_sx = g_far_sy = 0;
    if (prims) {  /* the batch fill: a new peak per cap is logged; FULL = tiles dropped */
        static int peak, peak_cap;
        int fill = 0;
        for (int i = 0; i < 8; i++) { int n = (int)gld32(prims + (gaddr)i * 0x44 + 0x10); if (n > fill) fill = n; }
        if (peak_cap != cap) peak = 0, peak_cap = cap;
        if (fill > peak && (fill >= cap || fill >= peak + cap / 16)) {
            g32_log("field zoom %.2f: tile batch fill %d / %d vertices (view %.0f x %.0f)%s\n", zoom, fill, cap, zw, zh, fill >= cap ? " FULL" : "");
            peak = fill;
        }
    }
    if (zx) set_wide(prev);
    if (zy) { g_wide_now_y = prev_y; gl1_set_wide_y(prev_y); }
    return G32_HOOK_RETURN;
}

static int hk_prim_init(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    if (c->r[3] == 0xccc) c->r[3] = FIELD_PRIM_CAP;  /* only FieldSceneInit uses 0xccc (two sites) */
    return G32_HOOK_CONTINUE;
}

int padui_menu_off_u(void);  /* padui.c (BACKLOG #9): the menu page's move down, game units */
extern int g_band_nobleed;  /* cui_eng113.c, set by the shared controller-UI band cases: the window / fill being drawn is a band slot, no bleed (1.2.0 enhance.c) */
static int g_bmsg_nofill;
int ctrlui_active(void);
/* owner 12-14 (frame only, ORCH / W: victory windows etc. at 20:9): in battle, in the controller look, a window's own fill (GameClass::DrawWindow
 * 0xc2c10, its FillRect calls returning to 0xc2cc0 / 0xc2ce2) stays inside the frame: no edge bleed; full-screen fills (fades) keep it.
 * 1.2.0: enhance.c 0x3e1998. */
static int g_in_bands;  /* menu_bands_fill draws DrawWindow's fill in bands: its calls come from there too, but g32_call gives them another return address */
static int btl_window_fill(g32 *c) {
    uint32_t from = (c->r[14] & ~1u) - IMG32(0);
    return g_in_battle && (g_in_bands || (from >= 0xc2c10 && from < 0xc2d40));  /* owner 12-18: the touch look too (its panel's fill ran past the frames to the screen edges) */
}  /* owner 12-14: the battle bottom message box's fill stops at its frame in the controller look (hk_ui_push 0x7fcc4 .. hk_ui_pop; 1.2.0 enhance.c) */
static int edge_rule_ok(void) { return ((g_frame && g_fx > 640.0f) || ws_dy() || padui_menu_off_u()) && g_wide_now <= 1.0f && g_wide_now_y <= 1.0f && !g_in_money && !g_band_nobleed && !g_bmsg_nofill; }

/* owner 12-19 (v30 Menu-styles, i-mode thin / thick; 1.2.0 enhance.c menu_bands_fill): DrawWindow's two gradient halves (FillRect8 from
 * 0xc2cc0 / 0xc2ce2) become eight flat bands; each band runs through hk_fill8 again (the edge rules apply) */
static int g_dw_y, g_dw_h;
static int menu_bands_fill(g32 *c) {
    uint32_t from = (c->r[14] & ~1u) - IMG32(0);
    const uint32_t *b = !g_in_bands && (from == 0xc2cc0 || from == 0xc2ce2) ? pixpack_menu_bands() : NULL;
    if (!b) return 0;
    uint32_t sp = c->r[13], gfx = c->r[0], a = gld32(sp + 4) & 0xff;
    int32_t x = (int32_t)c->r[1], y = (int32_t)c->r[2], w = (int32_t)c->r[3], h = (int32_t)gld32(sp);
    int y0 = g_dw_y + 1, y1 = g_dw_y + g_dw_h - 1;
    if (y1 <= y0) return 0;
    for (int i = 0; i < 8; i++) {
        int t = y0 + (y1 - y0) * i / 8, e = y0 + (y1 - y0) * (i + 1) / 8;
        if (t < y) t = y;
        if (e > y + h) e = y + h;
        if (e <= t) continue;
        uint32_t col = b[i] | a, args[9] = {gfx, (uint32_t)x, (uint32_t)t, (uint32_t)w, (uint32_t)(e - t), col, col, col, col};
        g_in_bands = 1;
        g32_call(c, IMG32(0x73945), 9, args);
        g_in_bands = 0;
    }
    return 1;
}
/* owner 12-19 (v30 Menu-styles, i-mode thick; 1.2.0 enhance.c 0x3e9628): GameClass::DrawWindowFrame(gc, gfx, style, ...) 0xc8300 reads
 * the window skin's rects at [[gc + 0x488d8] + 0x18] + 10 id; skin 0x14's eight point at the thick tile of the style's sheet */
static int hk_frame113(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    int16_t r[8][5];
    static int16_t orig[8][5];  /* W 12-20 (B section 5): the game's own rects, written back when the style is no longer thick (live) */
    static int have_orig;
    gaddr anm = gld32(c->r[0] + 0x488d8), t = anm ? gld32(anm + 0x18) : 0;
    if (!t) return G32_HOOK_CONTINUE;
    if (!have_orig) { for (int i = 0; i < 8; i++) for (int j = 0; j < 5; j++) orig[i][j] = (int16_t)gld16(t + 10u * (gaddr)(0x14 + i) + 2u * (gaddr)j); have_orig = 1; }
    if (!pixpack_thick_rects(r)) memcpy(r, orig, sizeof r);
    if ((int16_t)gld16(t + 10 * 0x14 + 2) == r[0][1]) return G32_HOOK_CONTINUE;
    for (int i = 0; i < 8; i++) for (int j = 0; j < 5; j++) gst16(t + 10u * (gaddr)(0x14 + i) + 2u * (gaddr)j, (uint16_t)r[i][j]);
    return G32_HOOK_CONTINUE;
}
static int g_party_wide;  /* DrawBorderWindow is drawing a party row that ws_party_row_w made wider (touch look, battle) */
/* i-mode thick (ORCH option b; 1.2.0 enhance.c 0x3e9ce4): GameClass::DrawBorderWindow(gc, gfx, x, y, w [sp], h [sp + 4], ...) 0xc8924: a row
 * cell inside a window keeps clear of the window's 6 px frame */
static int hk_border113(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    int x = (int32_t)c->r[2], y = (int32_t)c->r[3], w = (int32_t)gld32(c->r[13]), h = (int32_t)gld32(c->r[13] + 4);
    const uint32_t from = (c->r[14] & ~1u) - IMG32(0);
    if (pixpack_thick_clip(g_hook_frame, &x, &y, &w, &h)) { c->r[2] = (uint32_t)x; c->r[3] = (uint32_t)y; gst32(c->r[13], (uint32_t)w); gst32(c->r[13] + 4, (uint32_t)h); }
    /* the touch look's party rows (1.2.0 enhance.c 0x3e9ce4, ws_party_row_w); after the trim, which knows the window at the game's own width */
    g_party_wide = 0;
    if (g_in_battle && !ctrlui_active() && (from == 0x820f6 || from == 0x81928)) {
        const int to = ws_party_row_w(x, w, ws_dx());
        g_party_wide = to > w;
        gst32(c->r[13], (uint32_t)to);
    }
    return G32_HOOK_CONTINUE;
}
/* BattleClass::BattleDraw's colour over the battle (its FillRect returns to 0x7fc82): 275 high in 1.1.3, see hk_fill5 */
enum { BTL_OLD_H = 275 };
static void btl_tint_h(g32 *c) {
    if ((c->r[14] & ~1u) - IMG32(0) == 0x7fc82 && gld32(c->r[13]) == BTL_OLD_H) gst32(c->r[13], 384);
}
/* FillRect(gfx, x, y, w, h): h [sp]. The x rule edits the registers in place (order A); the y rule (order B) calls the body with
 * the grown rect (h is on the caller's stack) and returns. */
static int hk_fill5(g32 *c, gaddr pc, void *u) {
    static int in;
    (void)pc; (void)u;
    static int no_tint_fix = -1;  /* TEST FFD_NO_TINT_FIX=1 (1.2.0 enhance.c) */
    if (no_tint_fix < 0) no_tint_fix = test_getenv("FFD_NO_TINT_FIX") != NULL;
    if (g_log && !in && (c->r[14] & ~1u) - IMG32(0) == 0x6f016) g32_log("enh: effect fill %d %d %d %d\n", (int32_t)c->r[1], (int32_t)c->r[2], (int32_t)c->r[3], (int32_t)gld32(c->r[13]));
    if (!no_tint_fix && !in && (c->r[14] & ~1u) - IMG32(0) == 0x6f016 && (int32_t)c->r[3] >= 640 && (int32_t)gld32(c->r[13]) >= 384) {
        /* owner 12-14 (map 2116): MtxEfcData::Draw's screen-tint fill covers every view (1.2.0 enhance.c, 0x36cb64) */
        c->r[1] = (uint32_t)((int32_t)c->r[1] - 4000); c->r[2] = (uint32_t)((int32_t)c->r[2] - 4000); c->r[3] = (uint32_t)((int32_t)c->r[3] + 8000);
        gst32(c->r[13], (uint32_t)((int32_t)gld32(c->r[13]) + 8000));
        return G32_HOOK_CONTINUE;
    }
    /* owner 01-01: BattleClass::BattleDraw's colour over the battle (dark while Ramuh strikes) is 640 x 275 in 1.1.3, down to the 2010 battle windows; ours
     * leave the field open there, which stayed bright. The whole screen, as in 1.2.0 (BattleDraw 0x385244: 640 x 384). Its twin: hk_scrfx_h. Both also with
     * widescreen and pixel scaling off (ws_gate) */
    if (!no_tint_fix && !in) btl_tint_h(c);
    if (in || !edge_rule_ok()) return G32_HOOK_CONTINUE;
    int32_t x = (int32_t)c->r[1], y = (int32_t)c->r[2], w = (int32_t)c->r[3], dx = ws_full_dx(), dy = ws_dy() + padui_menu_off_u();  /* #9 */
    if (!(ws_touch_l(x) && ws_touch_r(x, w))) dx = ws_dx();  /* owner 12-11: a plain fill on one edge is part of a window (16:9 box) */
    int32_t h = dy ? (int32_t)gld32(c->r[13]) : 0;
    if (!ws_fill_hit(x, y, w, h, dx, dy) || cmdlay_pick_fill(x, y, w, h)) return G32_HOOK_CONTINUE;
    if (btl_window_fill(c)) return G32_HOOK_CONTINUE;
    uint32_t from = (c->r[14] & ~1u) - IMG32(0);
    if (g_log) g32_log("enh: fill %d %d %d %d from %#x\n", x, y, w, h, (unsigned)from);
    /* ORCH 12-13: DrawMagic's (0, 140, 640, 196) and DrawJob's (0, 160, 640, 176) dark fills stay in the box (no dark side strips); both reach
     * FillRect through the helper returning to 0x9ec7c, so the whole rect (h from the stack) tells them apart (1.2.0: their call sites, enhance.c) */
    if (from == 0x9ec7c && x == 0 && w == 640 && ((y == 140 && (int32_t)gld32(c->r[13]) == 196) || (y == 160 && (int32_t)gld32(c->r[13]) == 176)))
        return G32_HOOK_CONTINUE;
    int gx = x, gy = y, gw = w, gh = h;
    ws_fill_grow(&gx, &gy, &gw, &gh, dx, dy);
    if (!dy) { c->r[1] = (uint32_t)gx; c->r[3] = (uint32_t)gw; return G32_HOOK_CONTINUE; }
    uint32_t a[5] = {c->r[0], (uint32_t)gx, (uint32_t)gy, (uint32_t)gw, (uint32_t)gh};
    in = 1;
    g32_call(c, IMG32(0x7387d), 5, a);
    in = 0;
    return G32_HOOK_RETURN;
}

/* BattleClass::ScreenEffectDraw(battle, gfx, effect, x, y, w, h) 0x8133c: y, w, h [sp..+8]. A flash or tint behind the fighters (DrawBtlBg, the scripts' background
 * fade) ends at 275 in 1.1.3 as well; the two in front of them cover 384. All of them the whole screen, as in 1.2.0 (0x386d64). Not gated: with every setting */
static int hk_scrfx_h(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    const uint32_t sp = c->r[13];
    if (test_getenv("FFD_NO_TINT_FIX")) return G32_HOOK_CONTINUE;
    if (!c->r[3] && !gld32(sp) && gld32(sp + 4) == 640 && gld32(sp + 8) == BTL_OLD_H) gst32(sp + 8, 384);
    return G32_HOOK_CONTINUE;
}
/* FillRect(gfx, x, y, w, h, c0, c1, c2, c3): h [sp], c0..c3 [sp+4..+16] (corners TL, TR, BL, BR) */
static int hk_fill8(g32 *c, gaddr pc, void *u) {
    static int in;
    (void)pc; (void)u;
    if (!in && menu_bands_fill(c)) return G32_HOOK_RETURN;
    if (g_in_battle && !ctrlui_active() && (int32_t)c->r[1] == 171 && (int32_t)c->r[3] == 464) {
        /* owner 12-18: the touch look's selected party row (two gradient fills from 0xc8bb4 / 0xc8bea, x 171 w 464) ends at the closed side
         * tab's left edge (586 + dx), not under the half-transparent tab (it showed through it) */
        uint32_t from = (c->r[14] & ~1u) - IMG32(0);
        if (from == 0xc8bb4 || from == 0xc8bea) c->r[3] = (uint32_t)(586 + ws_dx() - 171 < 464 ? 586 + ws_dx() - 171 : 464);  /* never longer than the game's (Full) */
    }
    if (g_party_wide && ((c->r[14] & ~1u) - IMG32(0) == 0xc8bb4 || (c->r[14] & ~1u) - IMG32(0) == 0xc8bea)) return G32_HOOK_CONTINUE;  /* a widened party row: its width is right, no edge rule */
    if (in || !edge_rule_ok()) return G32_HOOK_CONTINUE;
    int32_t x = (int32_t)c->r[1], y = (int32_t)c->r[2], w = (int32_t)c->r[3], dx = ws_full_dx(), dy = ws_dy() + padui_menu_off_u();  /* #9 */
    uint32_t sp = c->r[13], h = gld32(sp);
    if (!ws_fill_hit(x, y, w, (int32_t)h, dx, dy) || cmdlay_pick_fill(x, y, w, (int32_t)h)) return G32_HOOK_CONTINUE;
    if (btl_window_fill(c)) return G32_HOOK_CONTINUE;
    uint32_t col[4] = {gld32(sp + 4), gld32(sp + 8), gld32(sp + 12), gld32(sp + 16)}, gfx = c->r[0];
    ws_cell_t cell[8];
    int n = ws_fill_cells(x, y, w, (int32_t)h, dx, dy, col, cell);  /* shared grid (wsaxis.h): dy = 0 gives the left / right strips */
    in = 1;
    for (int i = 0; i < n; i++) {
        uint32_t a[9] = {gfx, (uint32_t)cell[i].x, (uint32_t)cell[i].y, (uint32_t)cell[i].w, (uint32_t)cell[i].h,
                         cell[i].c[0], cell[i].c[1], cell[i].c[2], cell[i].c[3]};
        g32_call(c, IMG32(0x73945), 9, a);
    }
    in = 0;
    return G32_HOOK_CONTINUE;  /* then the original rect */
}

static int hk_boxfset(g32 *c, gaddr pc, void *u) {  /* r0 this, r1 x, r2 y, r3 w (checked in the disassembly) */
    (void)pc; (void)u;
    int dx = ws_full_dx();
    if (!dx) return G32_HOOK_CONTINUE;
    int32_t x = (int32_t)c->r[1], w = (int32_t)c->r[3];
    if (x <= 0) { c->r[1] = (uint32_t)(x - dx); c->r[3] = (uint32_t)(w + dx); }
    if (x + w >= 640) c->r[3] = (uint32_t)((int32_t)c->r[3] + dx);
    return G32_HOOK_CONTINUE;
}

static int hk_fieldinit(g32 *c, gaddr pc, void *u) {
    static int in;
    (void)pc; (void)u;
    if (in) return G32_HOOK_CONTINUE;
    refresh();  /* the map may load between frames (--map): W from the current window */
    g_field_add++;
    c->r[0] = call_body(c, IMG32(0xa08c5), 1, &in);
    g_field_add--;
    return G32_HOOK_RETURN;
}

/* MenuItem floats: x +0x1c, y +0x20, w +0x24, h +0x28 (plan: V/I/V/V) */
/* Fable 2.4: items placed by this hook are placed again from their recorded base when dx / dy change while they live (a window resize,
 * Picture size; Widescreen itself keeps its boot value, enhance113_set_aspect), as 1.2.0's anchor_resync (enhance.c). kind 0 = right of
 * the 4:3 box (+dx), 1 = the slide pad (both margins), 2 = left anchor (-dx), 3 = y only (the order-B lists); ydy +1 = flush with the bottom
 * (battle UI), -1 = the top strip (field HUD), 0 = stays. Items move by the CHANGE of dx / dy since they were placed (the game itself moves
 * some after AddItem: the battle command window opens by growing its w / h, the name pill takes its text width), so an entry is
 * matched by vtable and id only (the slide pad also by the width it was given)
 * and dropped when those no longer match (freed or reused). Guest memory stays mapped (mem.c keeps freed pages), so these reads are safe (the 1.2.0 scene check, Fable 3.4,
 * guards host memory). */
typedef struct { gaddr it; uint32_t vt; int32_t id; int kind, ydy, adx, ady, cmd, scene; float lw, h; } anch113_t;
#define ANCH113_N 256
static anch113_t g_anch[ANCH113_N];
static int g_anch_n, g_anch_next;
/* the scene (GameClass +0x166dc; 1.2.0 +0x175f8) an entry / the enemy shift was made in: a resync in another scene drops it (Fable R.3) */
static int g_btlinit;  /* inside InitBtl (hk_btl_init): it runs while the scene field still holds the old scene (3 = field), so its items and
                        * the enemy shift belong to the battle (4) (0 boot, 1 title, 3 field, 4 battle, 6 error, as 1.2.0) */
static int anch_scene(void) { if (g_btlinit) return 4; gaddr app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0; return gc ? (int32_t)gld32(gc + 0x166dc) : -1; }
/* 1.2.0 enhance.c ws_bdy: the battle window block's drop = order B's dy - PANEL_LIFT in the touch look (owner 12-18); F1 Lower (g_blower) moves
 * the controller look's band (ctrlui_hooks.c band_up). Both set at InitBtl and taken over in the battle when they change (enhance113_frame_begin) */
enum { PANEL_LIFT = 6 };
static int g_bpush, g_blower;
static int battle_push(void) { return g_on && !ctrlui_active() ? -PANEL_LIFT : 0; }
int rt_bui_lower(void) { return g_blower; }
/* F1 Large (1.2.0 enhance.c large_on): with pixel scaling the battle UI is drawn in the game's fit box (gl1_set_fitbox) with Fit's layout */
/* owner 12-18 ("add a margin"): Large's box keeps PANEL_LIFT units free around the battle UI on every side (wsaxis.h ws_large_f) */
static float large_f(void) {
    int dw = 0, dh = 0;
    gl1_window_size(&dw, &dh);
    return ws_large_f(dw, dh, ws_dx(), ws_fit_dy(dw, dh), PANEL_LIFT);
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
/* F1 Dialog windows (owner 12-18, 1.2.0 enhance.c dlg_large_f / fm_lower): Large = the message window and the Yes / No list in Fit's box with
 * the margin; Lower = a bottom message (FieldClass +0x330 = 1, y 292) 6 units above the screen's bottom edge */
static float dlg_large_f(void) {
    int dw = 0, dh = 0;
    gl1_window_size(&dw, &dh);
    float fy = g_fy > 0.0f ? g_fy : 384.0f;
    return ws_large_f(dw, dh, ws_ui_margin(ws_full_dx(), g_fx, fy), ws_fit_dy(dw, dh), 0);
}
static int g_fm_prev, g_yn_dx = -1, g_yn_low, g_yn_top;  /* W 12-20 (A, 1.2.0 enhance.c): a preview box frame; the Yes / No list's box edge and Lower shift when it opened (g_yn_top: the part of it that Talks' higher window makes) */
static int g_fm_large = -1;  /* W 12-20: F1 dialog Size latched with the message's layout, as its width (1.2.0 enhance.c): -1 = none yet */
static int g_msg_frame = -100;  /* the last frame FieldClass::DrawMessage ran */
int rt_msg_shown(void) { return g_hook_frame - g_msg_frame <= 1; }
/* savedpics.c: how often a message was drawn (a hidden draw-only frame counts), and its state at the last draw of the field (0 closed, 1 opening,
 * 2 page in, 3 waiting for a key, 4 closing, 5 timed). rt_msg_shown is still true one frame after the last one (v0.9.1 saved a Preview picture then) */
static unsigned g_msg_draws; static int g_msg_state;
unsigned rt_msg_draws(int *state) { if (state) *state = g_msg_state; return g_msg_draws; }
static int dlg_large_on(void) {
    if (!(g_fm_large >= 0 ? g_fm_large : g_dlg_large) || anch_scene() == 4) return 0;
    int dw = 0, dh = 0;
    gl1_window_size(&dw, &dh);
    return ws_large_beats(dw, dh, ws_pixel_k(dw, dh), dlg_large_f());
}
static int g_fm_bottom = 382;  /* the message window's bottom (y + h of its DrawWindow, latched each draw: hk_fmsg) */
static int fm_lower(void) {  /* 1.2.0 enhance.c fm_lower: 6 units above the screen's bottom edge */
    if (!g_dlg_lower) return 0;
    int dw = 0, dh = 0;
    gl1_window_size(&dw, &dh);
    return ws_fm_lower_by(dw, dh, ws_pixel_k(dw, dh), dlg_large_on() ? dlg_large_f() : 0.0f, g_fm_bottom);  /* (wsaxis.h) */
}
static int g_fm_low_now;  /* the Lower shift while DrawMessage runs: its text clip (0xaeae8, y r2) follows it (M 12-19 bug A) */
static int g_dlg_fb_frame = -100;  /* the last frame a message / Yes-No list was drawn in the fit box */
float rt_bui_large_f(void) { return large_on() ? large_f() : dlg_large_on() && g_hook_frame - g_dlg_fb_frame <= 2 ? dlg_large_f() : 0.0f; }
static void fitbox_on(void) { gl1_set_fitbox_scale(large_f()); gl1_set_fitbox(1); }
static int ws_bdy(void) {
    int dy = ws_dy();
    if (large_on()) { int dw = 0, dh = 0; gl1_window_size(&dw, &dh); dy = ws_fit_dy(dw, dh); }
    return dy + (g_bpush && anch_scene() == 4 ? g_bpush : 0);
}
static void anchor_forget(gaddr it) { for (int i = 0; i < g_anch_n; i++) if (g_anch[i].it == it) g_anch[i].it = 0; }
/* as 1.2.0 (issue #21): the guest's free (freed.c) drops what is anchored inside the block; a new object there is not that entry */
int rt_enhance_freed(uint64_t p, size_t n) {
    int d = 0;
    for (int i = 0; i < g_anch_n; i++) if (g_anch[i].it >= p && g_anch[i].it < p + n) { g_anch[i].it = 0; d++; }
    return d;
}
static void anchor_note(gaddr it, int kind, int ydy) {
    int k = -1;
    for (int i = 0; i < g_anch_n; i++) if (g_anch[i].it == it) k = i;
    if (k < 0) k = g_anch_n < ANCH113_N ? g_anch_n++ : g_anch_next++ % ANCH113_N;
    /* a battle item's y is moved by the battle block's drop (ws_bdy: dy - the touch panel's lift, or Large's fit dy): kept and compared in those
     * terms (1.2.0 enhance.c anchor_resync) */
    int bat = ydy == 1 && anch_scene() == 4;
    g_anch[k] = (anch113_t){it, gld32(it), (int32_t)gld32(it + 4), kind, ydy, ws_dx(), bat ? ws_bdy() : ws_dy(), g_cmd_add, anch_scene(), bitsf(gld32(it + 0x24)), bitsf(gld32(it + 0x28))};
}
static void anchor_resync(int dx, int dy0) {
    int n = 0, fdx = ws_full_dx(), scene = anch_scene(), bdy = ws_bdy();
    for (int i = 0; i < g_anch_n; i++) {
        anch113_t *a = &g_anch[i];
        if (!a->it) continue;
        if (a->scene != scene) { a->it = 0; continue; }  /* its scene ended: never read it (Fable R.3, as 1.2.0's 3.4 check) */
        if (gld32(a->it) != a->vt || (int32_t)gld32(a->it + 4) != a->id ||
            (a->kind == 1 && bitsf(gld32(a->it + 0x24)) != a->lw)) {
            if (g_log) g32_log("enh: resync drop %#x id %d\n", a->it, a->id);
            a->it = 0; continue;
        }
        int dy = a->scene == 4 && a->ydy == 1 ? bdy : dy0;
        /* the command window in the controller look is docked into the band (ctrlui_hooks.c 0x394034: width and pill from the canvas):
         * it is rebuilt by the game's own builder (ctrlui_battle_relayout below), not moved (a plain dx move left it too wide / too far
         * left: RP5, Pixel -> Fit and 1920 -> 1440) */
        if (a->cmd && ctrlui_active()) { a->adx = dx; a->ady = dy; continue; }
        float x = bitsf(gld32(a->it + 0x1c)), y = bitsf(gld32(a->it + 0x20));
        if (a->kind == 1) { x = (float)-fdx; a->lw = 640.0f + 2 * fdx; }
        else if (a->kind == 2) x -= (float)(dx - a->adx);
        else if (a->kind == 0) x += (float)(dx - a->adx);
        y += (float)(a->ydy * (dy - a->ady));
        gst32(a->it + 0x1c, fbits(x));
        gst32(a->it + 0x20, fbits(y));
        if (a->kind == 1) gst32(a->it + 0x24, fbits(a->lw));  /* only the slide pad's width is ours (Fable R.6) */
        a->adx = dx; a->ady = dy;
        n++;
    }
    if (g_log) g32_log("enh: resync dx %d dy %d: %d items\n", dx, dy0, n);
}

static int hk_additem(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    gaddr it = c->r[1];
    if (!it) return G32_HOOK_CONTINUE;
    anchor_forget(it);  /* Fable R.3: a new item at a freed one's address (same vtable + id) is not that entry */
    { uint32_t lr = c->r[14] & ~1u; if (lr == IMG32(0xd2c1c) || lr == IMG32(0xd2d50)) cmdlay_list_note(lr == IMG32(0xd2d50), it); }  /* the main page's party / member-pick lists (1.2.0 0x3f82bc / 0x3f8480) */
    if (g_log && g_on)
        g32_log("enh: AddItem widget %#x item %#x vt %#x id %d x %g y %g w %g h %g field_add %d pane %d dx %d\n", c->r[0], it, gld32(it) - G_IMAGE_BASE,
                (int32_t)gld32(it + 4), bitsf(gld32(it + 0x1c)), bitsf(gld32(it + 0x20)), bitsf(gld32(it + 0x24)), bitsf(gld32(it + 0x28)), g_field_add, g_pane_add, ws_dx());
    if (g_ui_dy_add && !g_pane_add) {  /* order B: the skill / item / equip lists, y only */
        float by0 = bitsf(gld32(it + 0x20));
        gst32(it + 0x20, fbits(by0 + (float)ws_bdy()));
        anchor_note(it, 3, 1);
        return G32_HOOK_CONTINUE;
    }
    if (!g_field_add && !g_pane_add && !g_grp_add) return G32_HOOK_CONTINUE;
    int dx = ws_dx();
    float bx = bitsf(gld32(it + 0x1c)), by = bitsf(gld32(it + 0x20)), bw = bitsf(gld32(it + 0x24)), bh = bitsf(gld32(it + 0x28));
    if (g_pane_add && !g_grp_add && !g_field_add) gst32(it + 0x20, fbits(by + (float)ws_bdy()));  /* order B: battle items sit dy lower (the UI flush with the bottom edge) */
    if (g_field_add && !(bx == 0 && by == 0 && bw == 640 && bh == 384) && by + bh <= 64.0f)
        gst32(it + 0x20, fbits(by - (float)ws_dy()));  /* top-edge anchor (12-11): a field HUD item in the top strip (the Menu pill) sits at the top edge (1.2.0 enhance.c) */
    int kind = 0, ydy = g_pane_add && !g_grp_add && !g_field_add ? 1 : g_field_add && by + bh <= 64.0f && !(bx == 0 && by == 0 && bw == 640 && bh == 384) ? -1 : 0;
    if (g_field_add && bx == 0 && by == 0 && bw == 640 && bh == 384) {  /* the slide pad: a full-screen touch capture reaches both margins */
        gst32(it + 0x1c, fbits((float)-ws_full_dx()));
        gst32(it + 0x24, fbits(640.0f + 2 * ws_full_dx()));
        kind = 1;
    } else if (g_pane_add && !g_grp_add && !g_field_add && bx + bw <= 320.0f) {
        gst32(it + 0x1c, fbits(bx - (float)dx));  /* P2: the battle's left-edge item (the auto toggle, x 4) anchors left, not +dx */
        kind = 2;
    } else
        gst32(it + 0x1c, fbits(bx + (float)dx));
    anchor_note(it, kind, ydy);
    return G32_HOOK_CONTINUE;
}

static int hk_money(g32 *c, gaddr pc, void *u) {
    static int in;
    (void)pc; (void)u;
    if (in || !ws_dx()) return G32_HOOK_CONTINUE;
    g_in_money = 1;
    c->r[0] = call_body(c, IMG32(0xb2379), 2, &in);
    g_in_money = 0;
    return G32_HOOK_RETURN;
}
static int g_fm_dx = -1, g_fm_per = 3, g_fm_npad;
int cui_str_width(void *hook, uint64_t str);  /* cui_eng113.c */
static int g_money_right;
static int hk_money_win(g32 *c, gaddr pc, void *u) {  /* DrawWindow(this, gfx, x = 0x28 (r2), ..): left item */
    (void)pc; (void)u;
    if (g_log) g32_log("enh: money DrawWindow r2 %d\n", (int32_t)c->r[2]);
    if (ctrlui_active()) {  /* B75: at the message window's left (80 narrow, -dx wide); finding 24: w ([sp]) = the "%d Gil" text ([sp+0x1c])
        * + 16 each side (at least 80), the text right-aligned 16 in, as 1.2.0 (enhance.c 0x3ca9f8 / 0x3caa40) */
        enum { MONEY_SLACK = 4 };  /* #16: the width's trailing glyph advance, left out so the ink sits 16 in on both sides (enhance.c) */
        int left = g_fm_dx < 0 ? 80 : -g_fm_dx, w = cui_str_width(c, gld32(c->r[13] + 0x1c)) + 32 - MONEY_SLACK;
        if (w < 80) w = 80;
        c->r[2] = (uint32_t)left; gst32(c->r[13], (uint32_t)w);
        g_money_right = left + w - 16 + MONEY_SLACK;
        return G32_HOOK_CONTINUE;
    }
    int dx = ws_dx();
    if (dx) c->r[2] = (uint32_t)((int32_t)c->r[2] - dx);
    return G32_HOOK_CONTINUE;
}
static int hk_money_str(g32 *c, gaddr pc, void *u) {  /* DrawString(.., x = r3): its text */
    (void)pc; (void)u;
    if (g_log) g32_log("enh: money DrawString r3 %d r2 %d\n", (int32_t)c->r[3], (int32_t)c->r[2]);
    if (ctrlui_active()) { c->r[3] = (uint32_t)g_money_right; return G32_HOOK_CONTINUE; }  /* finding 24: the text's right end (hk_money_win) */
    int dx = ws_dx();
    if (dx) c->r[3] = (uint32_t)((int32_t)c->r[3] - dx);
    return G32_HOOK_CONTINUE;
}

static void matrix(g32 *c, gaddr fn, gaddr gfx, float tx) {
    uint32_t a[4] = {gfx, fbits(tx), 0, 0};
    g32_call(c, fn, fn == IMG32(0x72679) ? 4 : 1, a);
}
static int hk_minimap(g32 *c, gaddr pc, void *u) {  /* DrawMiniMap(this, gfx): drawn at x 6 (left) or 514 (right, position != 0); the player's place and
                                                     * size: runtime/minimap.h, as 1.2.0 enhance.c 0x3caf38 */
    static int in;
    (void)pc; (void)u;
    int dx = g_on ? ws_dx() : 0;
    const int std = mm_is_standard(g_mm_place, g_mm_size, g_mm_area) && !g_mm_ncover;
    if (in || (!dx && std)) return G32_HOOK_CONTINUE;
    gaddr f = c->r[0], gfx = c->r[1];
    const int right = gld32(IMG32(0x28c0dc)) != 0;
    float tx = right ? (float)dx : (float)-dx, ty = 0, k = 1;
    if (!std) {
        int dw = 0, dh = 0;
        gl1_window_size(&dw, &dh);
        const float s = dw > 0 && dh > 0 ? ws_box(dw, dh, NULL, NULL) : 1;
        const uint32_t at = gld32(f + 0x330);
        const mm_in_t mi = {right, dx, g_on ? ws_dy() : 0, g_on ? ws_full_dx() - (int)ceilf((float)g_ws_side_inset / s) : 0, !ctrlui_active() || g_mm_pad, gld32(f) >> 1 & 1, !(gld32(f + 0x568) & 0xff) ? 0 : at == 0 ? 1 : at == 1 ? 2 : 0,
                            (float)(g_mm_prompt ? ws_hint_need(dh) : g_ws_hint_inset) / s};
        mm_free_layout(g_mm_place, g_mm_size, g_mm_area, &mi, (float)dw, (float)dh, s, &tx, &ty, &k);
    }
    if (g_log) g32_log("enh: minimap translate %g %g scale %g\n", tx, ty, k);
    matrix(c, IMG32(0x725a1), gfx, 0);
    { uint32_t t[4] = {gfx, fbits(tx), fbits(ty), 0}; g32_call(c, IMG32(0x72679), 4, t); }
    if (k != 1.0f) { uint32_t sc[5] = {gfx, fbits(k), fbits(k), fbits(1.0f), fbits(1.0f)}; g32_call(c, IMG32(0x72711), 5, sc); }
    c->r[0] = f; c->r[1] = gfx;
    c->r[0] = call_body(c, IMG32(0xb27ad), 2, &in);
    matrix(c, IMG32(0x725dd), gfx, 0);
    return G32_HOOK_RETURN;
}

static float gldf(gaddr a) { uint32_t u = gld32(a); float f; memcpy(&f, &u, 4); return f; }
static int hk_script_button(g32 *c, gaddr pc, void *u) {  /* AddScriptButton(this, id, name, x, [sp] y, [sp+4] w, [sp+8] h, ..): owner 12-11, a top-strip
                                                         * script button (Disembark / Embark, Map) at the top edge (-dy) like Menu; 1.2.0 0x3d5c54 */
    (void)pc; (void)u;
    int dy = ws_dy(), y = (int)gld32(c->r[13]), h = (int)gld32(c->r[13] + 8);
    if (dy && y + h <= 64) gst32(c->r[13], (uint32_t)(y - dy));
    return G32_HOOK_CONTINUE;
}

static int hk_far(g32 *c, gaddr pc, void *u) {  /* DrawFar(this, gfx): the far background as a grid of mirrored copies over the view, centred (wsaxis.h ws_far_cell, 1.2.0 0x3c97dc) */
    static int in, in_sm;
    (void)pc; (void)u;
    gaddr field = c->r[0], gfx = c->r[1];
    if (!in_sm && !in && g_interp_smooth && field) {  /* motion smoothing (B153 part 3): the two front layers, once around all the copies */
        const im_val_t v[4] = {{(uint8_t *)G2H(field + 0xbe38), IM_I32, 0, 64}, {(uint8_t *)G2H(field + 0xbe3c), IM_I32, 0, 64},
                               {(uint8_t *)G2H(field + 0xbe44), IM_I32, 0, 64}, {(uint8_t *)G2H(field + 0xbe48), IM_I32, 0, 64}};
        im_undo_t un;
        if (interp_more_small(field + 0xbe38, v, 4, &un)) {
            call_body(c, IMG32(0xb1661), 2, &in_sm);
            interp_more_small_end(&un);
            return G32_HOOK_RETURN;
        }
    }
    if (!g_on) return G32_HOOK_CONTINUE;
    float W = gldf(field + 0xc), H = gldf(field + 0x10);
    const float fsx = g_far_sx, fsy = g_far_sy;  /* field zoom: unit scale about the view's top-left (1.2.0 enhance.c case 0x3c97dc) */
    const float V = fsx != 0 ? W / fsx : W;  /* the columns are centred on the view (wsaxis.h ws_far_cell) */
    int n = ws_far_cols(V) * ws_far_rows(H);
    if (in || (n <= 1 && fsx == 0)) return G32_HOOK_CONTINUE;
    if (g_log) g32_log("enh: far background %gx%g, %d cells%s\n", W, H, n, fsx != 0 ? ", unit scale (field zoom)" : "");
    if (fsx != 0) {
        uint32_t t0[4] = {gfx, fbits(-W * 0.5f), fbits(-H * 0.5f), 0}, s0[5] = {gfx, fbits(fsx), fbits(fsy), fbits(1.0f), fbits(1.0f)},
                 t1[4] = {gfx, fbits(W * 0.5f), fbits(H * 0.5f), 0};
        matrix(c, IMG32(0x725a1), gfx, 0);
        g32_call(c, IMG32(0x72679), 4, t0);
        g32_call(c, IMG32(0x72711), 5, s0);
        g32_call(c, IMG32(0x72679), 4, t1);
        c->r[0] = field; c->r[1] = gfx;
    }
    for (int i = 0; i < n; i++) {
        float tx, ty, sx, sy;
        ws_far_cell(V, W, H, i, &tx, &ty, &sx, &sy);
        if (tx == 0 && ty == 0 && sx == 1.0f && sy == 1.0f) { c->r[0] = field; c->r[1] = gfx; call_body(c, IMG32(0xb1661), 2, &in); continue; }
        uint32_t t[4] = {gfx, fbits(tx), fbits(ty), 0}, sc[5] = {gfx, fbits(sx), fbits(sy), fbits(1.0f), fbits(1.0f)};
        matrix(c, IMG32(0x725a1), gfx, 0);
        g32_call(c, IMG32(0x72679), 4, t);
        g32_call(c, IMG32(0x72711), 5, sc);
        c->r[0] = field; c->r[1] = gfx;
        call_body(c, IMG32(0xb1661), 2, &in);
        matrix(c, IMG32(0x725dd), gfx, 0);
    }
    if (fsx != 0) matrix(c, IMG32(0x725dd), gfx, 0);
    return G32_HOOK_RETURN;
}

/* SetTriggerKeyPush: cardX = trunc(trunc(W/2 + x) / W * 640): the divisor W (r1 at 0xacf2e) becomes 1, then (r0 at 0xacf34) minus (W-640)/2 */
static float g_card_dx;
static int hk_card_div(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    float w = bitsf(c->r[1]);
    if (g_log) g32_log("enh: card fdiv r0 %g r1 %g\n", bitsf(c->r[0]), w);
    g_card_dx = w > 640.5f ? (w - 640.0f) * 0.5f : 0;
    if (g_card_dx > 0) c->r[1] = fbits(1.0f);
    return G32_HOOK_CONTINUE;
}
static int hk_card_mul(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    if (g_log) g32_log("enh: card fmul r0 %g r1 %g dx %g\n", bitsf(c->r[0]), bitsf(c->r[1]), g_card_dx);
    if (g_card_dx > 0) { c->r[0] = fbits(bitsf(c->r[0]) - g_card_dx); c->r[1] = fbits(1.0f); }
    return G32_HOOK_CONTINUE;
}
/* the y twin (order B): cardY = trunc(trunc(H/2 + y) / H * 384 - 26) with H = +0x10; under the taller field pass the view is centred on the
 * box, so cardY = trunc(H/2 + y) - (H - 384) / 2 - 26: at the fdiv (r0 = trunc(H/2 + y), r1 = H) r0 loses (H - 384) / 2 and r1 becomes 384 */
static int hk_card_ydiv(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    float h = bitsf(c->r[1]);
    if (g_log) g32_log("enh: card y fdiv r0 %g H %g\n", bitsf(c->r[0]), h);
    if (h > 384.5f) { c->r[0] = fbits(bitsf(c->r[0]) - (h - 384.0f) * 0.5f); c->r[1] = fbits(384.0f); }
    return G32_HOOK_CONTINUE;
}
/* test log only (FFD113 g_log): r0 = touch - card before MATH_ABS; x at 0xacf52 (limit 27), y at 0xacfb0 (limit 35) */
static int hk_card_cmp(g32 *c, gaddr pc, void *u) {
    (void)u;
    int d = (int)c->r[0], lim = pc == IMG32(0xacf52) ? 27 : 35;
    g32_log("enh: card %c diff %d -> %s\n", lim == 27 ? 'x' : 'y', d, (d < 0 ? -d : d) <= lim ? "HIT" : "miss");
    return G32_HOOK_CONTINUE;
}

/* JobsMenuSlidePad::Update: the clamp literal 658.0 = item width 640 + 18, loaded into r0 just before; r4 = this (item w at +0x24) */
static int hk_slidepad(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    float w = bitsf(gld32(c->r[4] + 0x24)) + 18.0f;
    if (g_log) g32_log("enh: slide pad r0 %g item w %g\n", bitsf(c->r[0]), w - 18.0f);
    if (g_frame && w != 658.0f) c->r[0] = fbits(w);
    return G32_HOOK_CONTINUE;
}

/* FieldClass::DrawTimer, at the `str r2,[sp,#0x20]` after the window x/y are known: r1 = window x (558 = right edge 640 - 82; it slides in
 * from the centre 279), r2 = y, r6 = this = the timer struct (B47 rows 14/16: flags byte +0 (bit 3 pop-up), counter +8, as 1.2.0) */
static int hk_timer(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    int dx = ws_dx();
    gaddr t = c->r[6];
    int x = (int32_t)c->r[1], fl = gld32(t) & 0xff, cnt = (int32_t)gld32(t + 8);
    if (g_log) g32_log("enh: timer x %d y %d flags %#x counter %d\n", x, (int32_t)c->r[2], fl, cnt);
    if (!dx || ((fl & 8) && cnt <= 9)) return G32_HOOK_CONTINUE;
    if (x > 279) c->r[1] = (uint32_t)(x + (int)((int64_t)dx * (x >= 558 ? 279 : x - 279) / 279));
    return G32_HOOK_CONTINUE;
}

/* ---- P2: battle (plan E6 E7 E8 E10 E11 E21 P5-P9 P14 P15; 1.2.0 reference enhance.c) ---- */
#define EN_EXTRA 40  /* as 1.2.0 (owner 12-08): k = dx + 40, still clamped by the formation's left edge */
static const gaddr DRAWIMAGEEX = IMG32(0x7451c) | 1;

/* DrawBtlBg's single DrawImageEx call (0x80fcc): r0 gfx, r1 tex, r2 x0, r3 y0 (float bits), [sp] W, +4 H, +8 u, +0xc v, +0x10 uw, +0x14 vh,
 * +0x18 flag, +0x1c col, +0x20 mode. A mirrored copy (flag 1) beside each side; u / uw inset by half a texel on all three (no bilinear dark seam). */
static int hk_btlbg(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    if (!g_on && !pixpack_on()) return G32_HOOK_CONTINUE;
    int dx = g_on ? ws_full_dx() : 0, dy = g_on ? ws_dy() : 0;
    uint32_t sp = c->r[13];
    float x0 = bitsf(c->r[2]), y0 = bitsf(c->r[3]), W = bitsf(gld32(sp)), H = bitsf(gld32(sp + 4)), iw = bitsf(gld32(sp + 0x10)), ih = bitsf(gld32(sp + 0x14));
    if (pixpack_on() && gl1_tex_pack_active(gld32(c->r[1] + 4)) && iw > 0 && ih > 0) {  /* Pixel mode phase 2: the i-mode picture at exactly 2x */
        float sc = W / (iw + 4.0f), shx = x0 - (640.0f - W) * 0.5f, shy = y0 - (384.0f - sc * ih) * 0.5f, f[9][8];  /* as 1.2.0 (w + 4) */
        int flag[9] = {0}, pw = 0, ph = 0;
        const int lay = gl1_tex_pack_layout(gld32(c->r[1] + 4), &pw, &ph);  /* 0.9.3: a painted picture, the player's own shape (wsaxis.h) */
        const int n = lay == PIXBG_OWN && pw > 0 && ph > 0 ? pixbg_quads_own(pw, ph, sc, shx, shy, dx, dy, f, flag) : lay == PIXBG_WHOLE ? pixbg_quads_whole(sc, shx, shy, dx, dy, f)
                                                                                                                     : pixbg_quads(sc, shx, shy, dx, dy, f);
        for (int i = 0; i < n; i++) {
            uint32_t a[13] = {c->r[0], c->r[1], fbits(f[i][0]), fbits(f[i][1]), fbits(f[i][2]), fbits(f[i][3]), fbits(f[i][4]), fbits(f[i][5]),
                              fbits(f[i][6]), fbits(f[i][7]), (uint32_t)flag[i], gld32(sp + 0x1c), gld32(sp + 0x20)};
            g32_call(c, DRAWIMAGEEX, 13, a);
        }
        gst32(sp, fbits(0.0f)); gst32(sp + 4, fbits(0.0f));  /* the game's own quad: empty */
        return G32_HOOK_CONTINUE;
    }
    if (!dx && (!dy || ws_btlbg_mode() == WS_BTLBG_OFF)) return G32_HOOK_CONTINUE;
    if (g_log) g32_log("enh: btlbg x0 %g y0 %g W %g H %g iw %g ih %g u %g v %g flag %d col %08x mode %d\n", x0, y0, W, H, iw, ih, bitsf(gld32(sp + 8)), bitsf(gld32(sp + 0xc)), (int)gld32(sp + 0x18), gld32(sp + 0x1c), (int)gld32(sp + 0x20));
    gst32(sp + 8, fbits(0.5f));
    gst32(sp + 0x10, fbits(iw - 1.0f));
    if (dy) { gst32(sp + 0xc, fbits(0.5f)); gst32(sp + 0x14, fbits(ih - 1.0f)); }  /* order B: v inset as u (the original quad too) */
    /* the quads of the 1.2.0 DrawBtlBg hook (wsaxis.h ws_btlbg_quads): the copies here, the original (orig, maybe zoomed) is the game's own call */
    ws_quad_t q[3];
    float gh;
    int n = ws_btlbg_quads(x0, y0, W, H, dx, dy, q, &gh);
    for (int i = 0; i < n; i++) {
        if (q[i].orig) { c->r[2] = fbits(q[i].x); c->r[3] = fbits(q[i].y); gst32(sp, fbits(q[i].w)); gst32(sp + 4, fbits(q[i].h)); continue; }
        uint32_t a[13] = {c->r[0], c->r[1], fbits(q[i].x), fbits(q[i].y), fbits(q[i].w), fbits(q[i].h), fbits(0.5f), gld32(sp + 0xc),
                          fbits(iw - 1.0f), gld32(sp + 0x14), (uint32_t)q[i].flag, gld32(sp + 0x1c), gld32(sp + 0x20)};
        g32_call(c, DRAWIMAGEEX, 13, a);
    }
    if (gh > 0) {
        uint32_t avg = gl1_tex_top_avg(gld32(c->r[1] + 4));
        if (avg) {
            uint32_t top = ws_dim(avg, 3, 4), a[9] = {c->r[0], 0, (uint32_t)-dy, 640, (uint32_t)(int)ceilf(gh), top, top, avg, avg};
            g32_call(c, IMG32(0x73945), 9, a);
        }
    }
    return G32_HOOK_CONTINUE;  /* then the original quad */
}

static int hk_btl_draw(g32 *c, gaddr pc, void *u) {
    static int in;
    (void)pc; (void)u;
    if (in) return G32_HOOK_CONTINUE;
    g_in_battle++;
    c->r[0] = call_body(c, IMG32(0x7f8e9), 2, &in);
    g_in_battle--;
    gl1_set_fitbox(0);  /* F1 Large: the pause box's span (hk_pause_box) ends here */
    return G32_HOOK_RETURN;
}
/* F1 Large (owner 12-18, 1.2.0 enhance.c 0x387360 / 0x3855cc / 0x38543c): TopMessageDraw 0x814b4 (the action-name banner), BattleResultDraw
 * 0x7fdcc (the victory screen) and BattleScaduleWinDraw 0x82750 (the results windows) are drawn in the fit box */
static int hk_large_fn(g32 *c, gaddr pc, void *u) {
    static int in[3];
    (void)u;
    int k = pc == IMG32(0x814b4) ? 0 : pc == IMG32(0x7fdcc) ? 1 : 2;
    if (in[k] || !large_on()) return G32_HOOK_CONTINUE;
    int was = gl1_get_fitbox();
    fitbox_on();
    c->r[0] = call_body(c, IMG32((k == 0 ? 0x814b4 : k == 1 ? 0x7fdcc : 0x82750) | 1u), 2, &in[k]);
    gl1_set_fitbox(was);
    return G32_HOOK_RETURN;
}
static void matrix_y(g32 *c, gaddr fn, gaddr gfx, float ty);
static void matrix_xy(g32 *c, gaddr fn, gaddr gfx, float tx, float ty);
/* DrawMessage 0xae8d6 / DrawMessageSelect 0xaeed8 (field, gfx): F1 Dialog windows Large (fit box) / Lower (DrawMessage: a translate) */
static void fm_follow(g32 *c, gaddr f), fm_yn_follow(gaddr f), fm_lines_free(g32 *c, gaddr arr, int n);  /* below, with the message hooks */
static int fm_relay(g32 *c, gaddr f, int keep);
static void ty_draw(gaddr f);
static talktype_t g_ty;
static tw_font_t g_fm_ft;
static float fm_font_scale(void) { gaddr app = gld32(IMG32(0x28c808)), font = app ? gld32(app + 4) : 0; uint32_t b = font ? gld32(font + 0xb8) : 0; float s; memcpy(&s, &b, 4); return s; }  /* App::initFont 0x9f1f6 */
static int fm_wrap_w(void);
static int g_fm_laid = -1, g_fm_laid_w, g_yn_open;  /* the dx and the width the open message's lines are wrapped for; a Yes / No list was opened for it */
/* a bottom message is on screen: its right and bottom edge in window pixels; returns a game unit in pixels, 0 = none */
static int g_msg_low;  /* the message drawn last is a bottom one */
float rt_msg_edges(int dw, int dh, float *right, float *bottom) {
    if (!rt_msg_shown() || !g_msg_low || dw <= 0 || dh <= 0) return 0.0f;
    return ws_fm_edges(dw, dh, ws_pixel_k(dw, dh), dlg_large_on() ? dlg_large_f() : 0.0f, g_fm_dx >= 0 ? g_fm_dx : -80, g_fm_bottom + fm_lower(), right, bottom);
}
static int rt_msg_tight_now(void);
int rt_msg_tight(void) { return rt_msg_shown() && g_yn_open && rt_msg_tight_now(); }  /* a list above the Low window: no room for the key hints */
static int hk_dlg_fn(g32 *c, gaddr pc, void *u) {
    static int in[2];
    (void)u;
    int k = pc == IMG32(0xae8d6) ? 0 : 1;
    if (in[k]) return G32_HOOK_CONTINUE;
    gaddr field = c->r[0], gfx = c->r[1];
    if (k == 0) { g_msg_state = (int)gld32(field + 0x308); if (g_msg_state) g_msg_draws++; }
    if (k == 0 && gld32(field + 0x308) != 0) g_msg_frame = g_hook_frame;  /* a message is up (+0x308 the message state, 0 = none: DrawMessage runs every field frame) */
    /* a hidden Preview frame (g_fm_prev) with another width: the text wrapped for it and the list moved, for this one draw */
    const int up = gld32(field + 0x308) != 0;
    uint8_t keep[0x40], list[8];
    gaddr l = k == 1 && g_fm_prev && g_yn_open && up ? gld32(field + 0xd890) : 0;
    int ydx = g_yn_dx, ylow = g_yn_low, laid = g_fm_laid, laid_w = g_fm_laid_w, tmp = 0;
    if (k == 0 && up) {
        g_msg_low = gld32(field + 0x330) == 1;
        fm_follow(c, field);
        if (g_fm_prev && g_fm_dx >= 0 && (g_fm_dx != g_fm_laid || fm_wrap_w() != g_fm_laid_w)) { memcpy(keep, G2H(field + 0x308), sizeof keep); tmp = fm_relay(c, field, 1); }
    }
    if (k == 1) {
        if (l) memcpy(list, G2H(l + 0x1c), 8);
        fm_yn_follow(field);
    }
    if (k == 0) ty_draw(field);
    int lg = dlg_large_on(), low = k == 0 && gld32(field + 0x330) == 1 ? fm_lower() : 0;
    c->r[0] = field; c->r[1] = gfx;
    if (!lg && !low && !tmp && !l) return G32_HOOK_CONTINUE;
    int was = gl1_get_fitbox();
    if (lg) { gl1_set_fitbox_scale(dlg_large_f()); gl1_set_fitbox(1); g_dlg_fb_frame = g_hook_frame; }
    if (low) { matrix_y(c, IMG32(0x725a1), gfx, 0); matrix_y(c, IMG32(0x72679), gfx, (float)low); }
    c->r[0] = field; c->r[1] = gfx;
    if (k == 0) g_fm_low_now = low;
    c->r[0] = call_body(c, IMG32((k == 0 ? 0xae8d6 : 0xaeed8) | 1u), 2, &in[k]);
    g_fm_low_now = 0;
    if (low) matrix_y(c, IMG32(0x725dd), gfx, 0);
    if (lg) gl1_set_fitbox(was);
    if (tmp) {
        fm_lines_free(c, gld32(field + 0x338), (int)gld32(field + 0x334));
        memcpy(G2H(field + 0x308), keep, sizeof keep);
        g_fm_laid = laid; g_fm_laid_w = laid_w;
    }
    if (l) { memcpy(G2H(l + 0x1c), list, 8); g_yn_dx = ydx; g_yn_low = ylow; }
    return G32_HOOK_RETURN;
}
static int hk_pause_box(g32 *c, gaddr pc, void *u) {  /* BattleSceneDraw after the pause's dark FillRect (0x7fa42): the box in the fit box */
    (void)c; (void)pc; (void)u;
    if (large_on()) fitbox_on();
    return G32_HOOK_CONTINUE;
}
static int hk_btl_init(g32 *c, gaddr pc, void *u) {
    static int in;
    (void)pc; (void)u;
    if (in) return G32_HOOK_CONTINUE;
    /* owner 12-18: 1.1.3's own touch panel sits ON the bottom edge (its frame cut): the touch look's block is lifted PANEL_LIFT units, the same
     * route as order B's push (translate, items, lists, back rect), as 1.2.0. "Lower" has no room here: it moves the controller look's band */
    g_bpush = battle_push();
    g_blower = g_bui_lower;
    g_blarge = g_bui_large;
    g_pane_add++; g_btlinit++;
    c->r[0] = call_body(c, IMG32(0x7de69), 1, &in);
    g_pane_add--; g_btlinit--;
    return G32_HOOK_RETURN;
}
static int hk_btl_cmd(g32 *c, gaddr pc, void *u) {
    static int in;
    (void)pc; (void)u;
    if (in) return G32_HOOK_CONTINUE;
    g_pane_add++; g_cmd_add++;
    c->r[0] = call_body(c, IMG32(0x8bd49), 1, &in);
    g_pane_add--; g_cmd_add--;
    return G32_HOOK_RETURN;
}

/* order B (owner 12-11): the battle UI flush with the bottom edge. BattleDraw's BottomMsgDraw (0x7fcc4) and window block (0x7fd28: party,
 * enemy, target mode, skill info, BattleMenuDraw) are drawn through a translate by dy (r4 = gfx); popped where both paths join before
 * MenuWidget::Draw (0x7fcd0), whose items are moved at AddItem. 1.2.0: enhance.c 0x38540c / 0x385548 / 0x385418. */
static int g_ui_pushed, g_ui_susp;
int rt_ui_pushed(void) { return g_ui_susp ? 0 : g_ui_pushed; }
static void matrix_y(g32 *c, gaddr fn, gaddr gfx, float ty) {
    uint32_t a[4] = {gfx, 0, fbits(ty), 0};
    g32_call(c, fn, fn == IMG32(0x72679) ? 4 : 1, a);
}
static void matrix_xy(g32 *c, gaddr fn, gaddr gfx, float tx, float ty) {  /* (0x72679: gfx, x, y, z) */
    uint32_t a[4] = {gfx, fbits(tx), fbits(ty), 0};
    g32_call(c, fn, 4, a);
}
static int hk_ui_push(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    if (large_on()) fitbox_on();  /* F1 Large: the battle UI from here to the drawer's end (hk_drawer_end) in the fit box */
    int dy = ws_bdy();
    if (dy && !g_ui_pushed) { g_ui_pushed = dy; matrix_y(c, IMG32(0x725a1), c->r[4], 0); matrix_y(c, IMG32(0x72679), c->r[4], (float)dy); }
    if (pc == IMG32(0x7fcc4) && ctrlui_active()) g_bmsg_nofill = 1;
    return G32_HOOK_CONTINUE;
}
static int g_drawer_clip;
static int hk_ui_pop(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    if (g_ui_pushed) { g_ui_pushed = 0; matrix_y(c, IMG32(0x725dd), c->r[4], 0); }
    g_bmsg_nofill = 0;
    /* owner 12-11 (16:9 cap): the drawer's MenuWidget::Draw (next) is clipped to the 16:9 box: closed, it hides past the box edge
     * (1.2.0 enhance.c 0x385418 / 0x385424); hk_drawer_end (0x7fcdc, after the call) restores the full canvas */
    if (ws_full_dx() > ws_dx()) { g_drawer_clip = 1; gl1_set_canvas((640.0f + 2.0f * (float)ws_dx()) / 640.0f); }
    return G32_HOOK_CONTINUE;
}
static int hk_drawer_end(g32 *c, gaddr pc, void *u) {
    (void)c; (void)pc; (void)u;
    if (g_drawer_clip) { g_drawer_clip = 0; gl1_set_canvas(g_fx / 640.0f); }
    gl1_set_fitbox(0);  /* F1 Large: the UI span ends (hk_ui_push) */
    return G32_HOOK_CONTINUE;
}
/* MenuWidget::Draw calls inside the translated block (BattleMenuDraw 0x8273c, DrawBattleMenuMain / Skill / Item / EquipChange 0x8e17c /
 * 0x8e1d6 / 0x8e246 / 0x8e2ca, SelectTargetDraw 0x8dfe2: the target list, Back and the side-switch pill): the lists' items are moved at AddItem already, so the translate is popped before the call and pushed again at
 * its return (r4 still = gfx is not guaranteed there: the gfx is kept). 1.2.0: enhance.c 0x4138e4. The veneer 0x1016ac cannot carry a hook. */
static gaddr g_ui_gfx;
static int hk_ui_wsusp(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    if (!g_ui_pushed) return G32_HOOK_CONTINUE;
    g_ui_susp = g_ui_pushed; g_ui_gfx = c->r[1];
    matrix_y(c, IMG32(0x725dd), g_ui_gfx, 0);
    return G32_HOOK_CONTINUE;
}
static int hk_ui_wres(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    if (!g_ui_susp) return G32_HOOK_CONTINUE;
    matrix_y(c, IMG32(0x725a1), g_ui_gfx, 0); matrix_y(c, IMG32(0x72679), g_ui_gfx, (float)g_ui_susp);
    g_ui_susp = 0;
    return G32_HOOK_CONTINUE;
}
/* StartBattleMenuSkill(this, bool, bool) 0x8a470 / StartBattleMenuEquipChange(this, int, bool) 0x8afbc: their lists sit dy lower */
static int hk_ui_lists(g32 *c, gaddr pc, void *u) {
    static int in_sk, in_eq;
    (void)u;
    int sk = pc == IMG32(0x8a470), *in = sk ? &in_sk : &in_eq;
    if (*in || !ws_bdy()) return G32_HOOK_CONTINUE;
    g_ui_dy_add++;
    c->r[0] = call_body(c, IMG32(sk ? 0x8a471 : 0x8afbd), 3, in);
    g_ui_dy_add--;
    return G32_HOOK_RETURN;
}

/* InitTargetCursor(this, int): builds the target list + Back (row 11 rect literal 0x8eb14) in 1.1.3 (1.2.0: inside SetBtlPlayerCommand) */
static int hk_btl_target(g32 *c, gaddr pc, void *u) {
    static int in;
    (void)pc; (void)u;
    if (in) return G32_HOOK_CONTINUE;
    g_pane_add++;
    c->r[0] = call_body(c, IMG32(0x8e6a5), 2, &in);
    g_pane_add--;
    return G32_HOOK_RETURN;
}

/* GameClass::DrawWindow(this, gfx, x, y, w [sp], h [sp+4], a [sp+8]) at entry: a battle window touching an edge bleeds to the wide edge */
static int hk_drawwindow(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    g_dw_y = (int32_t)c->r[3]; g_dw_h = (int32_t)gld32(c->r[13] + 4);  /* the i-mode menu styles' bands (hk_fill8 from 0xc2cc0 / 0xc2ce2) */
    pixpack_thick_window(g_hook_frame, (int32_t)c->r[2], (int32_t)c->r[3], (int32_t)gld32(c->r[13]), (int32_t)gld32(c->r[13] + 4));
    int dx = ws_dx();
    if (!dx || !g_in_battle || g_band_nobleed) return G32_HOOK_CONTINUE;
    int32_t x = (int32_t)c->r[2], w = (int32_t)gld32(c->r[13]);
    if (x <= 0) { c->r[2] = (uint32_t)(x - dx); w += dx; }
    if (x + (int32_t)gld32(c->r[13]) >= 640) w += dx;
    gst32(c->r[13], (uint32_t)w);
    return G32_HOOK_CONTINUE;
}

/* FieldClass::GetScrollPosX / Y (0xb0dec / 0xb0ed0) call GetScrollPosition(this, rate, ?, limit r3, [sp] pos, [sp+4] view / 2) with the
 * limit (map tiles - trunc(view / 32)) * 32: the view in whole tiles (1.2.0 enhance.c 0x3c8b84 has the why). At the call the limit becomes
 * map px - view; GetScrollPosition clamps to [0, limit] for >= 1 and centres at limit / 2 below, as 1.2.0. r4 = FieldClass, map tiles at
 * +0xbf08 / +0xbf0c, view at +0xc / +0x10. */
static int scroll_limit(g32 *c, int y) {
    gaddr f = c->r[4];
    int32_t tiles = (int32_t)gld32(f + (y ? 0xbf0c : 0xbf08)), lim = tiles * 32 - (int32_t)ceilf(bitsf(gld32(f + (y ? 0x10 : 0xc))) - 0.001f);
    if (g_log && lim != (int32_t)c->r[3]) g32_log("enh: scroll %c limit %d -> %d (map %d tiles)\n", y ? 'y' : 'x', (int32_t)c->r[3], lim, tiles);
    c->r[3] = (uint32_t)lim;
    return G32_HOOK_CONTINUE;
}
static int hk_scroll_x(g32 *c, gaddr pc, void *u) { (void)pc; (void)u; return scroll_limit(c, 0); }
static int hk_scroll_y(g32 *c, gaddr pc, void *u) { (void)pc; (void)u; return scroll_limit(c, 1); }

/* BattleMain: the bottom-right panel x 586.0 (closed) / 480.0 (open), 4 store sites: the value sits in r0 (0x7f00e, 0x7efb8) or r3 (0x7f09c, 0x7effa) */
static int hk_panel_r0(g32 *c, gaddr pc, void *u) { (void)pc; (void)u; int dx = ws_dx(); if (dx) c->r[0] = fbits(bitsf(c->r[0]) + (float)dx); return G32_HOOK_CONTINUE; }
static int hk_panel_r3(g32 *c, gaddr pc, void *u) { (void)pc; (void)u; int dx = ws_dx(); if (dx) c->r[3] = fbits(bitsf(c->r[3]) + (float)dx); return G32_HOOK_CONTINUE; }

/* MtxTouchPanel::SetTouchRect(this, x, y, w, [sp] h, [sp+4] prio): the battle's literal rects (1.2.0 table) */
void cui113_pre_at(g32 *c, uint32_t pc113);
int g_enh113_touchrect, g_enh113_wmpanel;  /* hk_touchrect installed (widescreen on) */
static int hk_touchrect(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    int dx = ws_dx(), dy = ws_dy(), bdy = ws_bdy();
    if (!ws_full_dx() && !dy && !bdy) { cui113_pre_at(c, 0x7be7e); return G32_HOOK_CONTINUE; }
    float x = bitsf(c->r[1]), y = bitsf(c->r[2]), w = bitsf(c->r[3]), h = bitsf(gld32(c->r[13]));
    if (g_log) g32_log("enh: SetTouchRect %g %g %g %g\n", x, y, w, h);
    /* order B: h is the caller's stack argument [sp]; the rect is rewritten there before the body reads it (as 1.2.0's s3) */
    if ((x == 0 && w == 498 && ((y == 0 && h == 384) || (y == 38 && h == 346))) || (x == 0 && y == 0 && w == 640 && h == 384)) {
        int fdx = ws_full_dx();  /* from the left screen edge; the field area (w 498) ends at the command pane (16:9 box), "anywhere" at the right screen edge */
        if (fdx) { c->r[1] = fbits((float)-fdx); c->r[3] = fbits(w + fdx + (w == 498 ? dx : fdx)); }
        if (dy) {
            if (y == 0) { c->r[2] = fbits((float)-dy); gst32(c->r[13], fbits(h + 2 * dy)); }
            else gst32(c->r[13], fbits(h + dy));
        }
    } else if (x == 498 && y == 274 && w == 142 && h == 110) {
        if (dx) c->r[1] = fbits(x + (float)dx);
        if (bdy) c->r[2] = fbits(y + (float)bdy);  /* order B: under the pane, which sits bdy lower */
    }
    if (g_log) g32_log("enh: SetTouchRect -> %g %g %g %g\n", bitsf(c->r[1]), bitsf(c->r[2]), bitsf(c->r[3]), bitsf(gld32(c->r[13])));
    cui113_pre_at(c, 0x7be7e);  /* the controller UI's SetTouchRect case (cui_eng113.c k_pre), after the widescreen edit as on 1.2.0 */
    return G32_HOOK_CONTINUE;
}

/* enemy shift. P5 at 0x917ac (SetBtlEnemyParam after the base x/y stores): this = [sp+0x24]; formation count +0x6304, rows +0x6308 (id, x, y, flags) */
/* the shift s of the enemy rows for a full margin dx0: the leftmost row (a visible one first) moves to dx0 - 8 from the left edge, at most
 * dx0 + EN_EXTRA, never right (s >= 0); a back attack too (owner 12-21, 1.2.0 enhance.c: the mirrored draw puts them s further right,
 * away from the party). Used at SetBtlEnemyParam and by the resync. */
int ctrlui_back_k(void);
static int en_shift_for(gaddr b, int dx0) {
    int s = 0;
    if (dx0 > 0) {
        int n = (int32_t)gld32(b + 0x6304), lf = 1 << 30, lv = 1 << 30;
        for (int i = 0; i < n && i < 8; i++) {
            gaddr r = b + 0x6308 + (uint32_t)i * 16;
            int id = (int32_t)gld32(r), x = (int32_t)gld32(r + 4), fl = (int32_t)gld32(r + 12);
            if (!id) continue;
            if (id == 48 || id == 94 || (id >= 294 && id <= 298) || id == 401 || id == 426 || id == 434 || id == 464 || id == 558 || id == 559 || id == 579 || id == 627) x -= 8;
            if (x < lf) lf = x;
            if (!(fl & 1) && x < lv) lv = x;
        }
        int L = lv < (1 << 30) ? lv : lf;
        if (L < (1 << 30)) { s = L + dx0 - 8; if (s > dx0 + EN_EXTRA) s = dx0 + EN_EXTRA; if (s < 0) s = 0; }
        if (gld32(b + 0x7390) & 4) {  /* owner 12-21 / M 12-21: 1.2.0 enhance.c en_shift_for */
            if (ctrlui_active()) s += ctrlui_back_k();
            else if (s > ws_dx_battle()) s = ws_dx_battle() > 0 ? ws_dx_battle() : 0;
        }
    }
    return s;
}
/* Fable 2.4: the battle whose enemy slots got the shift, the shift applied and each slot's x as written; en_resync moves the live enemy
 * slots by the difference when dx changes mid-battle (a slot whose x is no longer the one written is left alone: battle over or reused) */
static gaddr g_en_b, g_en_bc;
#define EN_SLOTS 13  /* BattleClass::InitBtlAct: 13 BTLACT slots (5 party + 8 enemies); was 12, missing slot 12 (Fable R.4) */
static int g_en_applied, g_en_x[EN_SLOTS], g_en_scene;
static void en_resync(void) {
    if (!g_en_bc || !g_en_b) return;
    if (anch_scene() != g_en_scene) { g_en_bc = 0; return; }  /* only in the battle that shifted them (Fable R.3) */
    int s = en_shift_for(g_en_b, ws_full_dx()), d = s - g_en_applied, n = 0;
    if (!d) return;
    for (int i = 0; i < EN_SLOTS; i++) {
        gaddr b = g_en_bc + 0x180 + (uint32_t)i * 0x780;
        if (gld32(b + 0x10) != 1 || !(gld32(b) & 0xff) || (int32_t)gld32(b + 0x5ec) != g_en_x[i]) continue;
        g_en_x[i] -= d;
        gst32(b + 0x5ec, (uint32_t)g_en_x[i]);
        /* the drawn position: the slot's work object (BTLACT +0x5f8, MoveBasePos / MovePos) keeps x as floats at +0x10 (base), +0x1c and
         * +0x98 (current / drawn); they move by the same amount, so an idle enemy is drawn at its new spot at once (Ghidra C 0x65744) */
        gaddr w = gld32(b + 0x5f8);
        if (w) { static const uint32_t xo[3] = {0x10, 0x1c, 0x98}; for (int k = 0; k < 3; k++) gst32(w + xo[k], fbits(bitsf(gld32(w + xo[k])) - (float)d)); }
        n++;
    }
    if (!n) { g_en_bc = 0; return; }  /* no live enemy slot of that battle */
    g_en_applied = s;
    g_en_s = s;  /* the action scripts' x (hk_en_script2 / 3) take the same shift */
    if (g_log) g32_log("enh: enemy resync s %d (%+d), %d slots\n", s, -d, n);
}
void ws_enemy_resync(void) { en_resync(); }  /* a look flip mid-battle (ctrlui_hooks.c): a back attack's k follows the look */
static int hk_en_param(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    int dx0 = ws_full_dx();
    gaddr b = gld32(c->r[13] + 0x24);
    int s = en_shift_for(b, dx0);
    g_en_b = b;
    g_en_s = s;  /* applied once after InitBtlStatus (the back attack is decided there) */
    if (g_log) g32_log("enh: enemy base x %d s %d dx %d count %d\n", (int32_t)gld32(c->r[4] + 0x5ec), s, dx0, (int32_t)gld32(b + 0x6304));
    return G32_HOOK_CONTINUE;
}
/* P6 at 0x7ecb6 (InitBtl after bl InitBtlStatus): this = r6; BTLACT array BC+0x180, stride 0x780, 12 slots (the formation rows start at +0x6304), enemy flag +0x10, base x +0x5ec */
static int hk_en_shift(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    gaddr bc = c->r[6];
    if (gld32(bc + 0x7390) & 4) g_en_s = en_shift_for(bc, ws_full_dx());  /* a back attack (decided now): + k */
    if (g_log) g32_log("enh: after InitBtlStatus back %#x s %d\n", gld32(bc + 0x7390) & 0xff, g_en_s);
    if (g_en_s) {  /* (a back attack too: en_shift_for) */
        for (int i = 0; i < EN_SLOTS; i++) {
            gaddr b = bc + 0x180 + (uint32_t)i * 0x780;
            if (g_log) g32_log("enh:  slot %d active %d enemy %d x %d y %d\n", i, gld32(b) & 0xff, (int32_t)gld32(b + 0x10), (int32_t)gld32(b + 0x5ec), (int32_t)gld32(b + 0x5f0));
            if (gld32(b + 0x10) == 1 && (gld32(b) & 0xff)) gst32(b + 0x5ec, gld32(b + 0x5ec) - (uint32_t)g_en_s);
            g_en_x[i] = (int32_t)gld32(b + 0x5ec);
        }
    } else {
        g_en_s = 0;
        for (int i = 0; i < EN_SLOTS; i++) g_en_x[i] = (int32_t)gld32(bc + 0x180 + (uint32_t)i * 0x780 + 0x5ec);
    }
    g_en_bc = bc;
    g_en_applied = g_en_s;
    g_en_scene = anch_scene();
    return G32_HOOK_CONTINUE;
}
static int hk_en_script3(g32 *c, gaddr pc, void *u) {  /* 0x87300: r0 = the x int (before i2f), r6 = BTLACT */
    (void)pc; (void)u;
    int en = gld32(c->r[6] + 0x10) == 1;
    if (g_log) g32_log("enh: script mode 3 enemy %d x %d s %d\n", en, (int32_t)c->r[0], g_en_s);
    if (g_en_s && en) c->r[0] = (uint32_t)((int32_t)c->r[0] - g_en_s);
    return G32_HOOK_CONTINUE;
}
static int hk_en_script2(g32 *c, gaddr pc, void *u) {  /* 0x864d8: x in [sp+0xec], r5 = BTLACT */
    (void)pc; (void)u;
    int en = gld32(c->r[5] + 0x10) == 1;
    if (g_log) g32_log("enh: script mode 2 enemy %d x %d s %d\n", en, (int32_t)gld32(c->r[13] + 0xec), g_en_s);
    if (g_en_s && en) gst32(c->r[13] + 0xec, gld32(c->r[13] + 0xec) - (uint32_t)g_en_s);
    return G32_HOOK_CONTINUE;
}
static int hk_en_cursor(g32 *c, gaddr pc, void *u) {  /* 0x8eecc: movs r0,#6 just before MATH_MAX */
    (void)pc; (void)u;
    if (g_en_s) c->r[0] = (uint32_t)(6 - g_en_s);
    return G32_HOOK_CONTINUE;
}

/* ---- P3: menus (plan E5 E15 E17 P4 P10; 1.2.0 reference enhance.c layout_apply / MoveSlide; controller UI skipped) ----
 * The layout.dat table (GameClass+0x488dc, a guest pointer; BE16 count, 14-byte records from +2; x = BE s16 at record + 5) is patched from a pristine copy:
 * global ids every frame (frame_begin), the scoped ids (command window frames 0x2b..0x31, Time / Gil labels 0x24..0x29) only inside DrawMainMenu /
 * InitMenuItemCtrl (the same ids are DrawSaveSlotInfo's). AddWidget's table x then follows the record; a widget not driven by a record
 * (Change / Back, flags & 3) takes the edge rule: x <= 8 -> -dx, x + w >= 624 -> +dx. */
static int g_in_dmm, g_in_imic, g_in_dmi;
static int layout_id_patched(int id) { return cmdlay_id_patched(id); }
int rt_save_compact(void);
static void layout_sync(int dx) { cmdlay_save(rt_save_compact()); cmdlay_cfgbody(); cmdlay_name(); cmdlay_jobpop(); cmdlay_sync(dx, ctrlui_active()); cmdlay_itempills(ws_dy()); }  /* the 1.2.0 order (enhance.c layout_sync) */  /* every frame, before render (src/runtime/cmdlay.c, shared with 1.2.0) */
static void layout_scope(int on) { cmdlay_scope(on, ws_dx()); }

extern int any113_save;  /* hooks113.c, "Save anywhere" */
static int hk_dmm(g32 *c, gaddr pc, void *u) {  /* MenuClass::DrawMainMenu(this, gfx, int) */
    (void)pc; (void)u;
    if (g_in_dmm) return G32_HOOK_CONTINUE;
    const gaddr menu = c->r[0], gfx = c->r[1];
    const int lay = cmdlay_wanted(ws_dx());
    const uint32_t grey = limit113_grey(menu);  /* limited saving */
    if (!lay && !grey && !sl_anywhere()) return G32_HOOK_CONTINUE;
    any113_save = sl_anywhere();
    if (lay) {
        layout_scope(1);
        c->r[2] = (uint32_t)cmdlay_keep_begin((int)c->r[2]);  /* issue #20 */
    }
    c->r[0] = call_body(c, IMG32(0xe1bcd), 3, &g_in_dmm);
    any113_save = 0;
    if (lay) {
        cmdlay_own_draw(gfx);
        cmdlay_keep_end();
        layout_scope(0);
    }
    limit113_ungrey(menu, grey);
    return G32_HOOK_RETURN;
}
static int hk_imic(g32 *c, gaddr pc, void *u) {  /* MenuClass::InitMenuItemCtrl(this, int) */
    (void)pc; (void)u;
    if (g_in_imic || !cmdlay_wanted(ws_dx())) return G32_HOOK_CONTINUE;
    layout_scope(1);
    c->r[0] = call_body(c, IMG32(0xd2a65), 2, &g_in_imic);
    layout_scope(0);
    return G32_HOOK_RETURN;
}

static int hk_dmi(g32 *c, gaddr pc, void *u) {  /* GameClass::DrawMemberInfo (4 register args, no stack args): the member rows spread (controller list only) */
    (void)pc; (void)u;
    if (g_in_dmi) return G32_HOOK_CONTINUE;
    cmdlay_member_scope(1);
    c->r[0] = call_body(c, IMG32(0xcc555), 4, &g_in_dmi);
    cmdlay_member_scope(0);
    return G32_HOOK_RETURN;
}

/* MenuClass::AddWidget(this, id, flags), at the `str r2,[r1,#4]` that stores the layout x: r2 = x, r1 = the table entry, r5 = id, w = [sp+4], flags = [sp+0x10] */
/* Fable 2.4: the MenuClass widget table entries this hook moves (the battle command window, id 0x186, the Back / Change pills): the
 * hook pc is the x store `str r2, [r1, #4]` (r1 = the entry: id +0, x +4, y +8, w +0xc, h +0x10), so the entry's x / y addresses are
 * recorded and moved again on a dx / dy change, as 1.2.0's widget_resync (inside the MenuClass object: never freed). An entry the game
 * rewrote (a new page) is dropped. */
typedef struct { gaddr addr; int32_t base, side, last, axis; } wtab113_t;  /* axis 0 = x (dx), 1 = y (dy) */
static wtab113_t g_wtab[64];
static int g_wtab_n;
static void widget_note(gaddr addr, int32_t base, int side, int32_t last, int axis) {
    int k = -1;
    for (int i = 0; i < g_wtab_n; i++) if (g_wtab[i].addr == addr) k = i;
    if (k < 0) k = g_wtab_n < 64 ? g_wtab_n++ : 0;
    g_wtab[k] = (wtab113_t){addr, base, side, last, axis};
}
static void widget_resync(int dx, int dy) {
    for (int i = 0; i < g_wtab_n; i++) {
        wtab113_t *t = &g_wtab[i];
        if (!t->addr || (int32_t)gld32(t->addr) != t->last) { t->addr = 0; continue; }
        t->last = t->base + t->side * (t->axis ? dy : dx);
        gst32(t->addr, (uint32_t)t->last);
    }
}
static int hk_addwidget(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    int dx = ws_dx();
    int32_t fl = (int32_t)gld32(c->r[13] + 0x10), x = (int32_t)c->r[2], w = (int32_t)gld32(c->r[13] + 4), id = (int32_t)c->r[5];
    if (g_log && dx) g32_log("enh: AddWidget id %#x x %d w %d flags %d dx %d\n", id, x, w, fl, dx);
    if (!(fl & 3) || id == 0x142 || id == 0x143 || id == 0x192 || layout_id_patched(id)) return G32_HOOK_CONTINUE;
    int32_t y = (int32_t)gld32(c->r[13] + 8), h = (int32_t)c->r[0], dy = ws_dy();
    int side = y < 300 && y + h > 64 ? 0 : x <= 8 ? -1 : (x + w >= 624 ? 1 : 0);  /* only from the strips at the bottom and top (1.2.0: enhance.c 0x406624) */
    if (dx && side) c->r[2] = (uint32_t)(x + side * dx);
    if (side) widget_note(c->r[1] + 4, x, side, (int32_t)c->r[2], 0);
    /* order B (owner 12-10): a record in the bottom strip touching the bottom edge (y >= 300, y + h >= 376: Back / Change pills) goes +dy
     * (1.2.0: enhance.c 0x406624). y = [sp+8] (loaded right after this pc, stored at entry +8), h = r0 */
    int yside = y >= 300 && y + h >= 376 ? 1 : y <= 8 && y + h <= 64 ? -1 : 0;  /* the twin (12-11): top strip -> top edge */
    if (dy && yside) gst32(c->r[13] + 8, (uint32_t)(y + yside * dy));
    if (yside) widget_note(c->r[1] + 8, y, yside, y + yside * dy, 1);
    return G32_HOOK_CONTINUE;
}

/* MenuClass::MoveSlide(this): state (+0xb3c) 3 slides the page offset (+0xb40) by 160 a step until |off| >= 640, then off = dir (+0xb44) * 640 and state 4.
 * On the wide canvas the old page must leave the whole picture: N = 160 * ceil((640 + dx) / 160) (a multiple of 160: state 5 still reaches 0). */
static int hk_moveslide(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    gaddr m = c->r[0];
    int dx = ws_full_dx();
    if (!dx || gld32(m + 0xb3c) != 3) return G32_HOOK_CONTINUE;
    int32_t n = 160 * ((640 + dx + 159) / 160), off = (int32_t)gld32(m + 0xb40), dir = (int32_t)gld32(m + 0xb44);
    if (g_log) g32_log("enh: MoveSlide off %d dir %d n %d\n", off, dir, n);
    if (abs(off) < n) gst32(m + 0xb40, (uint32_t)(off + dir * 0xa0));
    else { gst32(m + 0xb40, (uint32_t)(dir * n)); gst32(m + 0xb3c, 4); }
    return G32_HOOK_RETURN;
}

/* GameClass::DrawLayoutData(this, gfx, id, x) at `adds r5, r4, r0`: r4 = the record x as an unsigned 16 bit value (a patched x < 0 is stored as s16) */
static int hk_laydraw(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    if (c->r[4] & 0x8000) c->r[4] = (uint32_t)(int32_t)(int16_t)c->r[4];
    return G32_HOOK_CONTINUE;
}

/* ---- P4: world map viewer (plan E13 E14 P16-P21 P26-P32; 1.2.0 reference enhance.c; owner decision: the map pane sits at the left screen edge) ----
 * DrawWorldMap (0xe5f08): the pane = SetScissor(gfx, 0, 0, 384, 384) + one Push/Translate(-dx) until the scissor reset; the flat gap strip
 * (384 - dx, 0, 4 + 2dx, 384) is drawn before the right panel frame (x 388 -> +dx). The panel widgets (Town / Dungeon, place list, scrollbar, Back) are built
 * by SetWorldMapParam / CreateWorldMapPlaceList (g_grp_add: AddItem +dx). The player icon strip is right-anchored (r4 += dx, its tap rects +dx).
 * ExecWorldMap's touch reads return a vector2 through a hidden pointer (an sp slot): the pane moved by -dx, so x + dx. */
static const gaddr PUSHMATRIX = IMG32(0x725a1), TRANSLATE = IMG32(0x72679), POPMATRIX = IMG32(0x725dd);

static int hk_wm_scissor(g32 *c, gaddr pc, void *u) {  /* 0xe5f6e: r1 = x 0 */
    (void)pc; (void)u;
    int dx = ws_dx();
    if (g_log) g32_log("enh: world map scissor x %d y %d dx %d\n", (int32_t)c->r[1], (int32_t)c->r[2], dx);
    if (dx && (int32_t)c->r[1] == 0) c->r[1] = (uint32_t)-dx;
    return G32_HOOK_CONTINUE;
}
static int hk_wm_push(g32 *c, gaddr pc, void *u) {  /* 0xe5f76: r0 = gfx (r6) */
    (void)pc; (void)u;
    int dx = ws_dx();
    if (!dx) return G32_HOOK_CONTINUE;
    matrix(c, PUSHMATRIX, c->r[0], 0);
    matrix(c, TRANSLATE, c->r[0], (float)-dx);
    return G32_HOOK_CONTINUE;
}
static int hk_wm_pop(g32 *c, gaddr pc, void *u) {  /* 0xe66a2: the ResetScissor call, r6 = gfx */
    (void)pc; (void)u;
    if (ws_dx()) matrix(c, POPMATRIX, c->r[6], 0);
    return G32_HOOK_CONTINUE;
}
int padui_worldmap_on(void);  /* padui.c (runtime.h): B69 */
uint32_t wm_edge_col(void);   /* the same */
static int g_wm_nobleed;  /* the panel frame is being drawn without the edge bleed (set here, cleared at hk_wm_panel_end) */
static int hk_wm_panel(g32 *c, gaddr pc, void *u) {  /* 0xe66cc: DrawWindow(this, gfx = r1, x = r2 388, y = r3 44, ..) */
    (void)pc; (void)u;
    int dx = ws_dx();
    if (g_log) g32_log("enh: world map panel x %d y %d dx %d\n", (int32_t)c->r[2], (int32_t)c->r[3], dx);
    int dy = ws_dy();
    if (dy) {  /* order B (12-11): narrower than 5:3, the margins above / below the box get the flat edge colour (1.2.0: enhance.c 0x40fc64) */
        uint32_t col = wm_edge_col(), t[9] = {c->r[1], (uint32_t)-ws_full_dx(), (uint32_t)-dy, (uint32_t)(640 + 2 * ws_full_dx()), (uint32_t)dy, col, col, col, col};
        g32_call(c, IMG32(0x73945), 9, t);
        t[2] = 384;
        g32_call(c, IMG32(0x73945), 9, t);
    }
    if (!dx) { cui113_pre_at(c, 0xe66cc); return G32_HOOK_CONTINUE; }
    uint32_t col = 0x182038ffu, a[9] = {c->r[1], (uint32_t)(384 - dx), 0, (uint32_t)(4 + 2 * dx), 384, col, col, col, col};
    if (!padui_worldmap_on()) g32_call(c, IMG32(0x73945), 9, a);  /* B69: the controller look's panel windows start at 384 - dx */
    int fdx = ws_full_dx();
    if (fdx > dx) {  /* ORCH 12-13 (W, 3818x2032): wider than 16:9 the panes stop at the 16:9 box; the margins beyond it get the same flat colour
                      * (black left of the map before) and the panel frame draws without the edge bleed (hk_wm_panel_end clears it): its right
                      * edge is at 640 + dx after the move, so the fill rule added a light strip out to 640 + the full margin (1.2.0: enhance.c) */
        uint32_t e = wm_edge_col(), m[9] = {c->r[1], (uint32_t)-fdx, (uint32_t)-dy, (uint32_t)(fdx - dx), (uint32_t)(384 + 2 * dy), e, e, e, e};
        g32_call(c, IMG32(0x73945), 9, m);
        m[1] = (uint32_t)(640 + dx);
        g32_call(c, IMG32(0x73945), 9, m);
        g_band_nobleed = 1; g_wm_nobleed = 1;
    }
    c->r[2] = (uint32_t)((int32_t)c->r[2] + dx);
    cui113_pre_at(c, 0xe66cc);  /* B69: the controller look's panel windows (ctrlui_hooks.c 0x40fc78; one hook per pc) */
    return G32_HOOK_CONTINUE;
}
static int hk_wm_panel_end(g32 *c, gaddr pc, void *u) {  /* 0xe66d0: right after the panel's DrawWindow */
    (void)c; (void)pc; (void)u;
    if (g_wm_nobleed) { g_wm_nobleed = 0; g_band_nobleed = 0; }
    return G32_HOOK_CONTINUE;
}
static int hk_wm_icons(g32 *c, gaddr pc, void *u) {  /* 0xe678a: r4 = 640 - 44 n (strip x) */
    (void)pc; (void)u;
    int dx = ws_dx();
    if (g_log) g32_log("enh: world map icon strip x %d dx %d\n", (int32_t)c->r[4], dx);
    c->r[4] = (uint32_t)((int32_t)c->r[4] + dx);
    return G32_HOOK_CONTINUE;
}
static int hk_wm_icontap(g32 *c, gaddr pc, void *u) {  /* 0xdc844: SetTouchRect, r1 = x (float bits) */
    (void)pc; (void)u;
    int dx = ws_dx();
    if (g_log) g32_log("enh: world map icon tap x %g dx %d\n", bitsf(c->r[1]), dx);
    if (dx) c->r[1] = fbits(bitsf(c->r[1]) + (float)dx);
    return G32_HOOK_CONTINUE;
}
/* the seven touch reads (hook after the call; the vector2 is at sp + N, x first). u = N */
static int hk_wm_touch(g32 *c, gaddr pc, void *u) {
    if (!g_on) return G32_HOOK_CONTINUE;  /* the widescreen gate (ws_gate) for the one hook with its own user value */
    int dx = ws_dx();
    gaddr p = c->r[13] + (gaddr)(uintptr_t)u;
    if (g_log) g32_log("enh: world map touch %#x x %g y %g dx %d\n", pc, bitsf(gld32(p)), bitsf(gld32(p + 4)), dx);
    if (dx) gst32(p, fbits(bitsf(gld32(p)) + (float)dx));
    return G32_HOOK_CONTINUE;
}
static int hk_wm_param(g32 *c, gaddr pc, void *u) {  /* MenuClass::SetWorldMapParam: the panel's two tab buttons */
    static int in;
    (void)pc; (void)u;
    if (in) return G32_HOOK_CONTINUE;
    g_grp_add++;
    c->r[0] = call_body(c, IMG32(0xd43e1), 1, &in);
    g_grp_add--;
    return G32_HOOK_RETURN;
}
static int hk_wm_places(g32 *c, gaddr pc, void *u) {  /* MenuClass::CreateWorldMapPlaceList: place list + scrollbar + Back */
    static int in;
    (void)pc; (void)u;
    if (in) return G32_HOOK_CONTINUE;
    g_grp_add++;
    c->r[0] = call_body(c, IMG32(0xe7cd9), 2, &in);  /* (this, int tab): 2 args (B74, 12-14: with 1 the tab was dropped, LB / RB always rebuilt Town) */
    g_grp_add--;
    return G32_HOOK_RETURN;
}

static int hk_testparty(g32 *c, gaddr pc, void *u) { (void)pc; (void)u; if (c->r[0] < 2) c->r[0] = 2; return G32_HOOK_CONTINUE; } 
/* test knob FFD113_TEST_SLIDE=1: the party-size check of SelectMember (0xdc292, r0 = count) reads 2, so MoveSlide runs with the 1-member test party */

static float g_cfg_aspect;  /* settings.ini widescreen (settings113.c): 0 off, -1 fit, else a ratio; FFD113_WIDESCREEN overrides */

/* Backlog #2 (B53, 12-13; addresses checked in the disassembly): the save / load confirm page's member-list down arrow 8 units lower
 * (cmdlay_saveinfo_arrow_y), only inside DrawSaveSlotInfo's bl MenuWidget::Draw (0xcbc9e, return 0xcbca2). The arrow: bl DrawIcon at 0xd190a
 * in JobsMenuItemListControl::Draw, x in r3, y = the first stack word (float bits). */
static int hk_saveinfo(g32 *c, gaddr pc, void *u) {
    (void)u;
    uint32_t off = (uint32_t)(pc - IMG32(0));
    if (off == 0xcbc9e) cmdlay_saveinfo_list(1);
    else if (off == 0xcbca2) cmdlay_saveinfo_list(0);
    else {
        uint32_t b = gld32(c->r[13]);
        float y;
        memcpy(&y, &b, 4);
        y = cmdlay_saveinfo_arrow_y(y);
        memcpy(&b, &y, 4);
        gst32(c->r[13], b);
    }
    return G32_HOOK_CONTINUE;
}

/* App::initFont's end (r4 = App, r5 = MtxGraphics3D): the graphics' current font (+0x4a4) is the freed one until the next SetFont; a Yes / No list that
 * opens in the step in which the window's size changed measured with it (1.2.0 enhance.c 0x3adb94) */
/* The new font also gets its language here: the game sets it once, at its start, and after a size change the field held whatever the memory had. The wrap breaks
 * Japanese, Chinese and Korean between any two characters by it; without it they were split at spaces, and a piece wider than its box was tried for ever: the
 * game stood still (12-23; 1.2.0 the same). TEST FFD_TEST_FONT_LANG=n: n is left there instead */
static int hk_initfont(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    if (gld32(c->r[5] + 0x4a4)) gst32(c->r[5] + 0x4a4, gld32(c->r[4] + 4));
    gaddr gc = gld32(c->r[4]), font = gld32(c->r[4] + 4);
    gl1_window_size(&g_fm_ft.win_w, &g_fm_ft.win_h);
    if (gc && font) {
        const char *t = test_getenv("FFD_TEST_FONT_LANG");
        const int gl = (int32_t)gld32(gc + 8), was = (int32_t)gld32(font + 0x94), l = t && *t ? atoi(t) : font_lang_of(gl);
        gst32(font + 0x94, (uint32_t)l);
        if (g_log) g32_log("font: a new one, language %d (the game counts %d), the memory had %d\n", l, gl, was);
    }
    return G32_HOOK_CONTINUE;
}
static void install_menu_hooks(void) {  /* installed with widescreen off too: cmdlay serves the controller UI as well */
    g32_hook_call(IMG32(0xcbc9e), hk_saveinfo, NULL, "DrawSaveSlotInfo: member list draw (backlog #2)");
    g32_hook_call(IMG32(0xcbca2), hk_saveinfo, NULL, "DrawSaveSlotInfo: after the member list");
    g32_hook_call(IMG32(0xd190a), hk_saveinfo, NULL, "JobsMenuItemListControl::Draw: down arrow (backlog #2)");
    g32_hook_call(IMG32(0xe9439), hk_additem, NULL, "MenuWidget::AddItem(ws)");
    g32_hook_call(IMG32(0xe1bcc), hk_dmm, NULL, "MenuClass::DrawMainMenu(ws)");
    g32_hook_call(IMG32(0xd2a64), hk_imic, NULL, "MenuClass::InitMenuItemCtrl(ws)");
    g32_hook_call(IMG32(0xcc554), hk_dmi, NULL, "GameClass::DrawMemberInfo(ws)");
}

/* ---- Wide message text (v0.1.2, BACKLOG #1; docs/TEXTWRAP.md; 1.2.0 twin in src/runtime/enhance.c) ----
 * BattleClass::StartBottomMessage 0x8f184 (battle r4; lines +0x732c, count +0x7330), BottomMsgDraw 0x815e4. With a wide box (ws_dx > 0)
 * the hand-broken text is reflowed (textwrap.c), laid out at the box's width (scaled to the font's current size, MtxFont +0x10, as
 * 1.2.0), drawn from the box's left edge, the down arrow in the box's right corner, and CJK line starts fixed (tw_kinsoku). */
enum { BM_MARGIN = 40, BM_RIGHT = 70 };
static int g_bm_dx = -1;
static gaddr g_bm_buf, g_bm_test;
static g32 *g_bm_c;
static int bm_wide_on(void) {
    static int off = -1;
    if (off < 0) off = test_getenv("FFD_NO_WIDETEXT") != NULL;
    return !off && ws_dx() > 0;
}
static char *bm_grow(char *old, size_t size, void *ud) {  /* a longer line from the game's _MALLOC (0x763d0), the old one to _FREE (0x763c0) */
    (void)ud;
    uint32_t a = (uint32_t)size;
    gaddr p = (gaddr)g32_call(g_bm_c, IMG32(0x763d0) | 1u, 1, &a);
    if (!p) return NULL;
    memcpy(G2H(p), old, strlen(old) + 1);
    uint32_t o = H2G(old);
    g32_call(g_bm_c, IMG32(0x763c0) | 1u, 1, &o);
    return (char *)G2H(p);
}
static int hk_bmsg(g32 *c, gaddr pc, void *u) {
    (void)u;
    uint32_t off = (uint32_t)(pc - IMG32(0));
    if (off == 0x8f18a) {  /* StartBottomMessage: str r1 (the text), [sp, #0x10] */
        static int test_n = -1;
        if (test_n < 0) {  /* TEST FFD_TEST_BMSG_FILE: every battle message shows that file's text */
            const char *f = test_getenv("FFD_TEST_BMSG_FILE");
            FILE *t = f && *f ? fopen(f, "rb") : NULL;
            char tmp[2048];
            test_n = t ? (int)fread(tmp, 1, sizeof tmp - 1, t) : 0;
            if (t) fclose(t);
            while (test_n > 0 && (tmp[test_n - 1] == '\n' || tmp[test_n - 1] == '\r')) test_n--;
            tmp[test_n] = 0;
            if (test_n > 0) { g_bm_test = g_data_alloc(2048, 4); memcpy(G2H(g_bm_test), tmp, (size_t)test_n + 1); }
        }
        if (test_n > 0) c->r[1] = g_bm_test;
        g_bm_dx = -1;
        if (!bm_wide_on() || !c->r[1]) return G32_HOOK_CONTINUE;
        g_bm_dx = ws_dx();
        if (!g_bm_buf) g_bm_buf = g_data_alloc(2048, 4);
        if (tw_reflow(gstr(c->r[1]), (char *)G2H(g_bm_buf), 2048)) {
            c->r[1] = g_bm_buf;
            g32_log("widetext: battle message reflowed, dx %d\n", g_bm_dx);
        }
        return G32_HOOK_CONTINUE;
    }
    /* the battle's message box, Korean: whole words too (the font's Latin mode for the two layout calls; enhance.c 0x397d24 / 0x397d54) */
    static gaddr bm_ko_font; static uint32_t bm_ko_lang;
    if (off == 0x8f208 && bm_ko_font) { gst32(bm_ko_font + 0x94, bm_ko_lang); bm_ko_font = 0; }
    if (off == 0x8f1e0 && g_bm_dx >= 0 && !bm_ko_font) {
        gaddr app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0, font = c->r[1];
        if (gc && font && gld32(gc + 8) == 5 && gld32(font + 0x94) == 8) {
            bm_ko_font = font; bm_ko_lang = 8; gst32(font + 0x94, 1);
            if (g_log) g32_log("widetext: battle message split in word mode (Korean)\n");
        }
    }
    if (off == 0x8f1e0 || off == 0x8f204) {  /* CalcStrLineCount / CreateStrParseMessage (r1 = the font, r3 = -1) */
        if (g_bm_dx >= 0 && (int32_t)c->r[3] == -1) {
            float sz = c->r[1] ? bitsf(gld32(c->r[1] + 0x10)) : 20.0f;
            if (!(sz > 4.0f && sz < 80.0f)) sz = 20.0f;
            int w = 640 + 2 * g_bm_dx - BM_MARGIN - BM_RIGHT;
            c->r[3] = (uint32_t)(int)((float)w * sz / 20.0f * 0.98f);
        }
        return G32_HOOK_CONTINUE;
    }
    if (off == 0x8f208) {  /* after CreateStrParseMessage: CJK line starts */
        if (g_bm_dx < 0) return G32_HOOK_CONTINUE;
        gaddr arr = gld32(c->r[4] + 0x732c);
        int n = (int)gld32(c->r[4] + 0x7330);
        if (!arr || n < 2 || n > 255) return G32_HOOK_CONTINUE;
        char *ln[256];
        for (int k = 0; k < n; k++) { gaddr a = gld32(arr + 4u * (uint32_t)k); ln[k] = a ? (char *)G2H(a) : NULL; }
        g_bm_c = c;
        int fixes = tw_kinsoku(ln, n, bm_grow, NULL);
        for (int k = 0; k < n; k++) if (ln[k]) gst32(arr + 4u * (uint32_t)k, H2G(ln[k]));
        static int pad[256];  /* a later speaker line starts a page (as 1.2.0) */
        int total = tw_page_pad(ln, n, 4, pad);
        if (total > n && total < 256) {
            uint32_t sz = (uint32_t)total * 4u;
            gaddr na = (gaddr)g32_call(c, IMG32(0x763d0) | 1u, 1, &sz);
            int j = 0, fail = 0;
            for (int i = 0; na && i < n && !fail; i++) {
                for (int q = 0; q < pad[i]; q++) {
                    uint32_t one = 1;
                    gaddr e = (gaddr)g32_call(c, IMG32(0x763d0) | 1u, 1, &one);
                    if (!e) { fail = 1; break; }  /* Fable N2: no NULL line (the draw strlen()s it) */
                    gst8(e, 0);
                    gst32(na + 4u * (uint32_t)j++, e);
                }
                if (fail) break;
                gst32(na + 4u * (uint32_t)j++, ln[i] ? H2G(ln[i]) : 0);
            }
            if (na && fail) {  /* keep the game's lines; free the pads made so far (not the game's own lines) and the array */
                for (int q = 0; q < j; q++) {
                    uint32_t e = gld32(na + 4u * (uint32_t)q);
                    int own = 1;
                    for (int i = 0; i < n; i++) if (ln[i] && e == H2G(ln[i])) own = 0;
                    if (own) g32_call(c, IMG32(0x763c0) | 1u, 1, &e);
                }
                uint32_t o = na;
                g32_call(c, IMG32(0x763c0) | 1u, 1, &o);
                na = 0;
            }
            if (na) {
                uint32_t o = arr;
                g32_call(c, IMG32(0x763c0) | 1u, 1, &o);
                gst32(c->r[4] + 0x732c, na);
                gst32(c->r[4] + 0x7330, (uint32_t)total);
            }
        }
        if (fixes || total > n) g32_log("widetext: %d lines (%d with page starts), %d line-start fix(es)\n", n, total, fixes);
        return G32_HOOK_CONTINUE;
    }
    if (off == 0x81696) {  /* BottomMsgDraw: DrawString x r3 = 120 */
        if (g_bm_dx >= 0 && c->r[3] == 120) c->r[3] = (uint32_t)(BM_MARGIN - ws_dx());
        return G32_HOOK_CONTINUE;
    }
    if (off == 0x8174a) {  /* BottomMsgDraw: DrawIcon(0x95 = the down arrow) x r3 = 580.0f */
        if (g_bm_dx >= 0 && c->r[3] == 0x44110000u) c->r[3] = fbits(580.0f + (float)ws_dx());
        return G32_HOOK_CONTINUE;
    }
    return G32_HOOK_CONTINUE;
}

/* ---- the battle turn marker above the head (owner 12-13, BACKLOG #10; 1.2.0 twin in enhance.c case 0x3f3a04) ----
 * BattleClass::DrawMenuActCursor 0x817ac calls GameClass::DrawBtlIconAnime(gfx r1, 1, frame r3, x [sp], y [sp+4], flip [sp+8], 0xa0)
 * at 0x8183a. Around it: PushMatrix; Translate(x, y - 24 - gap); Scale(s); RotateRad(z, pi/2); Translate(12, 0); the call at (0, 0), no flip;
 * PopMatrix at 0x8183e. Installed with widescreen off too (the setting is independent). */
static int g_turnmark, g_tm_pushed;
static gaddr g_tm_axis, g_tm_g3d;
void rt_turnmark_set(int mode) { g_turnmark = mode; }  /* 1 above, 2 auto (above in the controller look) */
static int g_tm_force = -1;
void rt_turnmark_preview(int v) { g_tm_force = v; }  /* (enhance.c) */
static float tm_scale(void) {
    static float s = -1;
    if (s < 0) { const char *e = test_getenv("FFD_TURNMARK_SCALE"); s = e && *e ? (float)atof(e) : 0.75f; if (!(s > 0.2f && s < 3.0f)) s = 0.75f; }
    return s;
}
int ctrlui_actor_head_top(int *top);
int ctrlui_battlefield_up(void);
static float tm_gap(void);
/* owner 12-14: the tip 5 above the acting sprite's head (as enhance.c), else the fixed offset */
static float tm_head(float y) { int ht; return ctrlui_actor_head_top(&ht) ? y + (float)ht - 20.0f - 5.0f : y - 39.0f - tm_gap(); }  /* box 20 above the anim point, as enhance.c */
static float tm_gap(void) {
    static float g = -1;
    if (g < 0) { const char *e = test_getenv("FFD_TURNMARK_GAP"); g = e && *e ? (float)atof(e) : 4.0f; if (!(g >= 0 && g < 60)) g = 4.0f; }
    return g;
}
static int hk_turnmark(g32 *c, gaddr pc, void *u) {
    (void)u;
    uint32_t off = (uint32_t)(pc - IMG32(0));
    if (off == 0x8183e) {  /* after the call: PopMatrix */
        if (g_tm_pushed) { uint32_t a0 = g_tm_g3d; g32_call(c, IMG32(0x725dc) | 1u, 1, &a0); g_tm_pushed = 0; }
        return G32_HOOK_CONTINUE;
    }
    if (g_tm_force >= 0 && c->r[2] == 1) gst32(c->r[13] + 12, 255);  /* the Preview's two pictures: full strength (enhance.c; the 7th argument, 160 in the game) */
    if (!(g_tm_force >= 0 ? g_tm_force : g_turnmark == 1 || (g_turnmark == 2 && ctrlui_active())) || c->r[2] != 1 || !c->r[1]) return G32_HOOK_CONTINUE;
    gaddr sp = c->r[13], g3d = c->r[1];
    float x = bitsf(gld32(sp)), y = bitsf(gld32(sp + 4)), s = tm_scale();
    const int flip = (gld32(sp + 8) & 0xff) != 0;  /* a back attack */
    const float low = (float)(20 - ctrlui_battlefield_up());
    if (!g_tm_axis) { g_tm_axis = g_data_alloc(12, 4); gst32(g_tm_axis, fbits(0.0f)); gst32(g_tm_axis + 4, fbits(0.0f)); gst32(g_tm_axis + 8, fbits(1.0f)); }
    uint32_t a[5];
    a[0] = g3d; g32_call(c, IMG32(0x725a0) | 1u, 1, a);  /* PushMatrix */
    a[0] = g3d; a[1] = fbits(x + ws_tm_dx(flip) + s * low); a[2] = fbits(tm_head(y) + low);  /* owner 12-14: as enhance.c ws_tm_dx / TM_DY / TM_UP */ a[3] = fbits(0.0f);
    g32_call(c, IMG32(0x72678) | 1u, 4, a);  /* Translate(tip) */
    a[0] = g3d; a[1] = fbits(s); a[2] = fbits(s); a[3] = fbits(1.0f); a[4] = fbits(1.0f);
    g32_call(c, IMG32(0x72710) | 1u, 5, a);  /* Scale */
    a[0] = g3d; a[1] = g_tm_axis; a[2] = fbits(1.5707964f);
    g32_call(c, IMG32(0x727c0) | 1u, 3, a);  /* RotateRad(z, pi/2) */
    a[0] = g3d; a[1] = fbits(12.0f); a[2] = fbits(0.0f); a[3] = fbits(0.0f);
    g32_call(c, IMG32(0x72678) | 1u, 4, a);  /* Translate(12, 0) */
    gst32(sp, fbits(0.0f)); gst32(sp + 4, fbits(0.0f)); gst32(sp + 8, 0);  /* at the origin, not mirrored */
    g_tm_g3d = g3d;
    g_tm_pushed = 1;
    return G32_HOOK_CONTINUE;
}

/* ---- Field / town / event dialogue on the wide box (owner 12-13 "it all should match"; 1.2.0 twin: enhance.c fm_hook) ----
 * FieldClass::SetMessage 0xade50: the width (396, -1 for ja / ko) to the wide box's text width, the text reflowed, CJK line starts,
 * blank lines that padded a page start the next page again. DrawMessage passes x = 0 to Window 0xaee30 / Name 0xae950 / Text 0xaea54:
 * at their entries x moves to the wide box's left; the window / clip / alignment widths, the absolute text x (122), the typing buffer
 * (128 bytes -> 1 KiB), the arrow (DrawMessageIcon 0xaed74, x + 544) and the Yes / No list (StartMessageSelect, 0xae27c) follow. */
enum { FM_MARGIN = 42 };
static unsigned char g_fm_pad[64];
static gaddr g_fm_buf, g_fm_tb, g_fm_test, g_fm_test_name;
static int fm_shift(void) { return -(80 + g_fm_dx); }
/* #47 (B99, 1.2.0 twin: enhance.c fm_wrap_w / fm_word_guard): the controller look wraps and aligns the lines on the box width - 32 (text
 * 16 in, #16), latched per message (g_fm_cui), every line 26 left; and English / French text (GameClass +8 = 1 / 2) is split with the font
 * (App +4) in its word mode (MtxFont +0x94), put back after the split. */
#define FM_CUI_IN 26
static int g_fm_cui;
/* the speaker's face in the window (runtime/dlgfaces.h, 1.2.0 twin: enhance.c): latched per message; with one the text starts right of
 * it, the lines are that much shorter, and the message is wrapped by us in the old 4:3 box too */
static int g_fm_face, g_fm_face_on, g_fm_entry = -1, g_fm_wx;
static char g_fm_face_file[64];
static int fm_face_find(char *out, size_t n) {
    const char *t = test_getenv("FFD_TEST_FMSG_SPEAKER");  /* TEST: the speaker's name as the data has it ("<cha3>", "Cid"), for every message */
    return dlgfaces_file(g_fm_entry, t && *t ? t : NULL, out, n);
}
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
static int g_fm_keep;  /* a face in the old 4:3 box and the game's own split beside it has as many lines as today's: its breaks are kept (enhance.c) */
static int fm_ours(void) { return g_fm_dx >= 0 || (g_fm_face && !g_fm_keep); }  /* the message is wrapped by us (the wide box, or a face and lines too long for it) */
static int fm_wrap_w(void) { const talk_face_t t = fm_ff(1); return (g_fm_dx >= 0 ? 640 + 2 * g_fm_dx : 480) - t.text - t.right; }  /* the box without the text's margins, 42 each (16 in the controller look), a face's text further in */
static gaddr g_fm_font;
static int32_t g_fm_font_lang;
static void fm_word_guard_end(void) { if (g_fm_font) { gst32(g_fm_font + 0x94, (uint32_t)g_fm_font_lang); g_fm_font = 0; } }
static void fm_word_guard(void) {
    fm_word_guard_end();
    gaddr app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0, font = app ? gld32(app + 4) : 0;  /* g_myApplet: App, its font */
    if (!gc || !font) return;
    int gl = (int32_t)gld32(gc + 8), fl = (int32_t)gld32(font + 0x94);
    const int want = gl == 5 ? 1 : gl;  /* Korean: whole words (the Latin mode for the split; enhance.c) */
    if ((gl == 1 || gl == 2 || gl == 5) && fl != want && (fl == 0 || (fl >= 6 && fl <= 8))) {
        g_fm_font = font; g_fm_font_lang = fl;
        gst32(font + 0x94, (uint32_t)want);
        if (gl != 5 || g_log) g32_log("widetext: field message split in word mode (font language %d, text %d)\n", fl, gl);
    }
}
static int g_fm_nobleed;  /* a message box / name tag DrawWindow runs without the edge bleed (set in hk_fmsg, cleared right after) */
static void hk_fm_nobleed_end(g32 *c, gaddr pc, void *u) {
    (void)c; (void)pc; (void)u;
    if (g_fm_nobleed) { g_fm_nobleed = 0; g_band_nobleed = 0; }
}
float padui_centre_text(int on);  /* padui.c */
static int g_nt_ct;  /* #16: the name tag's drawn-width centring is on (0xaea30 .. 0xaea34) */
static void hk_nt_end(g32 *c, gaddr pc, void *u) { (void)c; (void)pc; (void)u; if (g_nt_ct) { g_nt_ct = 0; padui_centre_text(0); } }
/* An open message follows Settings > Dialog windows at once (owner 12-23; 1.2.0 twin: enhance.c fm_relay / fm_follow / fm_yn_follow).
 * FieldClass here: +0x308 state, +0x30c the next one, +0x31c page, +0x320 its finished lines, +0x324 typed characters, +0x334 lines, +0x338
 * their array; the Yes / No list +0xd890 (x +0x1c, y +0x20) */
static char *g_fm_src;
static int g_fm_w0 = 396;  /* the game's own wrap width for it (396, -1 = ja / ko) */
static int g_yn_cui;       /* the look the Yes / No list was placed for */
static int g_fm_append;
static gaddr g_fm_rbuf;  /* the text for a new wrap (the game reads it: guest memory) */
static gaddr fm_malloc(g32 *c, uint32_t n) { return (gaddr)g32_call(c, IMG32(0x763d0) | 1u, 1, &n); }
static void fm_free(g32 *c, gaddr p) { uint32_t a = p; if (p) g32_call(c, IMG32(0x763c0) | 1u, 1, &a); }
static void fm_lines_free(g32 *c, gaddr arr, int n) {
    for (int k = 0; arr && k < n; k++) fm_free(c, gld32(arr + 4u * (uint32_t)k));
    fm_free(c, arr);
}
/* the lines after the game's split: line starts, blank page pads (only a fresh message). Returns the count; *arr may be a new array */
static int fm_lines_fix(g32 *c, gaddr *arrp, int n, int fresh) {
    gaddr arr = *arrp;
    if (!arr || n < 2 || n > 255) return n;
    char *ln[256];
    for (int k = 0; k < n; k++) { gaddr a = gld32(arr + 4u * (uint32_t)k); ln[k] = a ? (char *)G2H(a) : NULL; }
    g_bm_c = c;
    tw_kinsoku(ln, n, bm_grow, NULL);
    for (int k = 0; k < n; k++) if (ln[k]) gst32(arr + 4u * (uint32_t)k, H2G(ln[k]));
    if (!fresh) return n;
    static int map[256];
    int m = tw_blank_pages(ln, n, g_fm_per, g_fm_pad, g_fm_npad, map, 255), same = m == n;
    for (int j = 0; same && j < m; j++) same = map[j] == j;
    if (same || m < 1) return n;
    gaddr na = fm_malloc(c, (uint32_t)m * 4u);
    if (!na) return n;
    static char used[256];
    memset(used, 0, sizeof used);
    for (int j = 0; j < m; j++) {
        gaddr v;
        if (map[j] >= 0) { v = ln[map[j]] ? H2G(ln[map[j]]) : 0; used[map[j]] = 1; }
        else {
            v = fm_malloc(c, 1);
            if (!v) {  /* Fable N2: no NULL line (the draw strlen()s it): keep the game's lines, free what this made */
                for (int q = 0; q < j; q++) if (map[q] < 0) fm_free(c, gld32(na + 4u * (uint32_t)q));
                fm_free(c, na);
                return n;
            }
            gst8(v, 0);
        }
        gst32(na + 4u * (uint32_t)j, v);
    }
    for (int k = 0; k < n; k++) if (ln[k] && !used[k]) fm_free(c, H2G(ln[k]));
    fm_free(c, arr);
    *arrp = na;
    g32_log("widetext: field message %d -> %d lines (blank page pads, %d per page)\n", n, m, g_fm_per);
    return m;
}
static int fm_ui_dx(void) {  /* owner 12-18, F1 Dialog windows: Compact = Fit's width, Full = the screen edges (1.2.0 fm_ui_dx) */
    float fy = g_fy > 0.0f ? g_fy : 384.0f;
    int dw = 0, dh = 0;
    gl1_window_size(&dw, &dh);
    int pk = ws_pixel_k(dw, dh);  /* (ws_dx: B FULLWIDTH-FIT) */
    return ws_win_dx(g_dlg_full, ws_large_in_use(g_dlg_large, dw, dh, pk, ws_full_dx(), g_fx, fy, 0), ws_full_dx(), g_fx, fy, ws_side_inset_u(dw, dh, pk));
}
/* a message that goes on with more lines than a page: moved up from the last line here (1.2.0 twin: enhance.c fm_lines_up). SetMessage's own loop
 * (0xadf8c) copies its own copies then: lines lost, the others twice, and "guest free: not an allocated block" when fm_relay frees them */
static int fm_lines_up(gaddr arr, int n) {
    if (!arr || g_fm_per < 1 || n <= g_fm_per) return 0;
    memmove(G2H(arr + 4u * (uint32_t)g_fm_per), G2H(arr), (size_t)n * 4);
    g32_log("widetext: a message goes on with %d lines, %d per page\n", n, g_fm_per);
    return 1;
}
static int fm_wrap_w(void);
static void fm_keep_find(g32 *c, gaddr text) {  /* (the font at the message's size, the word guard on: as SetMessage's own count; 1.2.0 twin in enhance.c) */
    g_fm_keep = 0;
    if (g_fm_dx >= 0 || !g_fm_face || !text) return;
    gaddr app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0, font = app ? gld32(app + 4) : 0;
    if (!gc || !font) return;
    const int w1 = fm_wrap_w(), w0 = g_fm_w0 == 396 ? 480 - 2 * (g_fm_cui ? FM_MARGIN - FM_CUI_IN : FM_MARGIN) : g_fm_w0;  /* today's: 396 (448 in the controller look), ja / ko -1 */
    uint32_t a[4] = {gc, font, text, (uint32_t)w0};
    const int n0 = (int)(int32_t)g32_call(c, IMG32(0xca1ec) | 1u, 4, a);  /* GameClass::CalcStrLineCount */
    a[3] = (uint32_t)w1;
    const int n1 = (int)(int32_t)g32_call(c, IMG32(0xca1ec) | 1u, 4, a);
    g_fm_keep = n0 > 0 && n0 == n1;
    if (g_log) g32_log("fm: a face in the old box: %d lines today, %d beside the face: %s\n", n0, n1, g_fm_keep ? "the game's own breaks" : "wrapped by us");
}
static int fm_relay(g32 *c, gaddr f, int keep) {
    gaddr app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0, font = app ? gld32(app + 4) : 0, old = gld32(f + 0x338);
    int st = (int32_t)gld32(f + 0x308), nold = (int32_t)gld32(f + 0x334), per = g_fm_per;
    if (!g_fm_src || !gc || !font || !old || nold < 1 || nold > 255 || (st != 1 && (st < 3 || st > 5)) || (int32_t)gld32(f + 0x30c) != st) return 0;
    if (!g_fm_rbuf) g_fm_rbuf = g_data_alloc(4096, 4);
    if (strlen(g_fm_src) >= 4096) return 0;
    strcpy((char *)G2H(g_fm_rbuf), g_fm_src);
    uint32_t la[2] = {app, 1}, big[3] = {font, 0x14, 0}, sml[3] = {font, 0x10, 0};
    gaddr arr = 0;
    g32_call(c, IMG32(0x9e8ce) | 1u, 2, la);  /* App::setMemoryListType(1), as SetMessage */
    g32_call(c, IMG32(0x71478) | 1u, 3, big);  /* MtxFont::SetSize */
    fm_word_guard();
    fm_keep_find(c, g_fm_rbuf);
    const int narrow = !fm_ours();  /* the game's own text and breaks: the original box without a face, or with one that its lines fit beside */
    if (!narrow) {
        g_fm_npad = tw_blank_runs(g_fm_src, per, g_fm_pad, 64);
        if (!tw_reflow(g_fm_src, (char *)G2H(g_fm_rbuf), 4096)) strcpy((char *)G2H(g_fm_rbuf), g_fm_src);
    }
    uint32_t a[5] = {gc, font, g_fm_rbuf, (uint32_t)(narrow && !g_fm_face && g_fm_w0 != 396 ? g_fm_w0 : fm_wrap_w()), 0};
    int n = (int)(int32_t)g32_call(c, IMG32(0xca1ec) | 1u, 4, a);  /* GameClass::CalcStrLineCount */
    if (n > 0 && n <= 255 && (arr = fm_malloc(c, (uint32_t)n * 4u)) != 0) {
        memset(G2H(arr), 0, (size_t)n * 4);
        a[4] = arr;
        g32_call(c, IMG32(0xc82a8) | 1u, 5, a);  /* GameClass::CreateStrParseMessage */
    }
    fm_word_guard_end();
    if (arr && !narrow) n = fm_lines_fix(c, &arr, n, 1);
    g32_call(c, IMG32(0x71478) | 1u, 3, sml);
    g32_call(c, IMG32(0x9e8dc) | 1u, 1, la);  /* App::resetMemoryListType */
    if (!arr) return 0;
    char *lo[256], *lw[256];
    for (int k = 0; k < nold; k++) { gaddr v = gld32(old + 4u * (uint32_t)k); lo[k] = v ? (char *)G2H(v) : NULL; }
    for (int k = 0; k < n; k++) { gaddr v = gld32(arr + 4u * (uint32_t)k); lw[k] = v ? (char *)G2H(v) : NULL; }
    int pg = (int32_t)gld32(f + 0x31c), ln = st == 1 ? (int32_t)gld32(f + 0x320) : 0;
    tw_place(lo, g_fm_append ? per : 0, nold, lw, n, per, st != 1, g_yn_open && (pg + 1) * per >= nold, &pg, &ln);
    if (st == 5 && (pg + 1) * per < n) st = 3;
    if (!keep) { fm_lines_free(c, old, nold); g_fm_append = 0; g_fm_ft.scale = fm_font_scale(); g_fm_ft.gen = font_gen; }
    gst32(f + 0x338, arr); gst32(f + 0x334, (uint32_t)n); gst32(f + 0x31c, (uint32_t)pg); gst32(f + 0x320, (uint32_t)ln); gst32(f + 0x324, 0);
    gst32(f + 0x308, (uint32_t)st); gst32(f + 0x30c, (uint32_t)st);
    if (!keep) tt_whole(&g_ty, pg);  /* (nothing is typed twice) */
    g_fm_laid = g_fm_dx; g_fm_laid_w = fm_wrap_w();
    g32_log("widetext: the open message wrapped again: %d -> %d lines, width %d, page %d, state %d\n", nold, n, fm_wrap_w(), pg, st);
    return 1;
}
static int fm_want(void) {  /* the box a message gets now: its dx, -1 = the original one (no wide view, or the TEST narrow box for before shots) */
    const char *nar = test_getenv("FFD_TEST_FIELD_NARROW");
    return bm_wide_on() && !(nar && atoi(nar) > 0) ? fm_ui_dx() : -1;
}
static void fm_follow(g32 *c, gaddr f) {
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
    } else if (face == face_was && t0.text == t1.text && t0.right == t1.right) g_fm_face_on = on, g_fm_fk = fk;  /* (nothing to wrap: the speaker has no picture either way) */
    g_fm_large = g_dlg_large;
}
/* Settings > Interface > Dialog windows (runtime/talkbox.h; 1.2.0 twin: enhance.c): the name as the first line in a lower or higher window. FieldClass here: +0x330 where
 * the message stands (1 = at the bottom), +0x33c the name, +0x568 "no name" */
static talk_box_t g_fm_box = {TALK_TOP, TALK_H, 0, 0, 0, TALK_STEP, 0, TALK_TOP + 8, 77, 288, 0};  /* the message drawn last */
static talk_box_t g_yn_box;  /* the box its Yes / No list was opened above (0xae27c, used at 0xae2b0) */
static int g_fm_ln;  /* the lines of it drawn so far */
static int rt_msg_tight_now(void) { return g_fm_box.tight; }
static talk_box_t fm_box(gaddr f) {
    const gaddr nm = gld32(f + 0x33c);
    return talk_box(&g_talk, nm && gld8(nm) && !gld8(f + 0x568), gld32(f + 0x330) == 1, ctrlui_active());
}
static int fm_text_x(void) { return 80 + FM_MARGIN - (g_fm_cui ? FM_CUI_IN : 0) + fm_face_dw() + (g_fm_dx >= 0 ? fm_shift() : 0); }  /* where a left line starts */
/* the name in the window, by the game's own DrawString in the message's letters (the text sets its size and white itself after this) */
static void fm_name_draw(g32 *c, gaddr gfx, gaddr name) {
    const gaddr app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0, font = gld32(gfx + 0x4a4);
    if (!gc || !name) return;
    uint32_t big[3] = {font, 0x14, 0}, sml[3] = {font, 0x10, 0}, col[3] = {gc, gfx, TALK_NAME_RGBA};
    uint32_t str[6] = {gc, gfx, name, (uint32_t)fm_text_x(), (uint32_t)g_fm_box.name_y, 9};
    if (font) g32_call(c, IMG32(0x71478) | 1u, 3, big);  /* MtxFont::SetSize */
    g32_call(c, IMG32(0xbeb90) | 1u, 3, col);  /* GameClass::SetColor */
    g32_call(c, IMG32(0xc79a4) | 1u, 6, str);  /* GameClass::DrawString */
    if (font) g32_call(c, IMG32(0x71478) | 1u, 3, sml);
}
static int fm_yn_off(int dx) { return dx >= 0 ? dx : g_yn_cui ? -80 : 0; }  /* the list's x against the old one (StartMessageSelect 0xae27c) */
static int fm_yn_top(gaddr f) { return gld32(f + 0x330) == 1 ? fm_box(f).top - TALK_TOP : 0; }
static void fm_yn_follow(gaddr f) {
    gaddr l = g_yn_open && gld32(f + 0x308) != 0 ? gld32(f + 0xd890) : 0;
    if (!l) return;
    int dx = fm_yn_off(g_fm_dx) - fm_yn_off(g_yn_dx), dy = (gld32(f + 0x330) == 1 ? fm_lower() + fm_yn_top(f) : 0) - g_yn_low;
    float p[2];
    g_yn_top = fm_yn_top(f);
    if (!dx && !dy) return;
    memcpy(p, G2H(l + 0x1c), 8);
    if (p[1] + (float)dy < 4) dy = p[1] > 4 ? (int)(4 - p[1]) : 0;  /* (a long list opened above the lower window: its first row stays on the screen) */
    if (!dx && !dy) return;
    p[0] += (float)dx; p[1] += (float)dy;
    memcpy(G2H(l + 0x1c), p, 8);
    g_yn_dx = g_fm_dx;
    g_yn_low += dy;
}
/* widescreen and pixel scaling off (ws_gate): Lower does not move the window then, but Talks does (hk_fmsg always runs): an open list goes up and down with it */
static void fm_yn_talk(gaddr f) {
    gaddr l = g_yn_open && gld32(f + 0x308) != 0 ? gld32(f + 0xd890) : 0;
    int dy = l ? fm_yn_top(f) - g_yn_top : 0;
    float y;
    if (!dy) return;
    memcpy(&y, G2H(l + 0x20), 4);
    if (y + (float)dy < 4) dy = y > 4 ? (int)(4 - y) : 0;  /* (its first row stays on the screen) */
    y += (float)dy;
    memcpy(G2H(l + 0x20), &y, 4);
    g_yn_low += dy; g_yn_top += dy;
}
/* ---- the text of talks letter by letter (settings.ini message_text; talktype.h counts). Every script message asks for the instant speed, and the game's own
 * typing state (1) reads one entry past the line list at the end (docs/TEXTWRAP.md), so the message stays in state 3 with its page laid out and only
 * the letters drawn are counted. Confirm, the d-pad or a tap shows the rest of the page and goes no further; the arrow waits for the last letter. The
 * idea and its rules are Jorsall1's (ff-dimensions port, field_scene.cpp "Message Text: Typed", MIT licence).
 * Messages that close or turn by themselves (+0x32c, flag 1, no flag 4) show at once, and so do questions (flag 8): their Yes / No list takes
 * Confirm from the first tick, so a press to finish the text would answer it. */
extern int g_msg_typed;  /* host settings.c: TT_INSTANT .. TT_FAST */
static int g_ty_serial, g_ty_cut = -1;  /* the messages so far; the letters this drawing shows, -1 = all */
static gaddr g_ty_buf;
int rt_msg_typing(void) { return g_ty_cut >= 0 && rt_msg_shown(); }  /* savedpics.c: a picture of a message waits for its last letter */
static int64_t ty_now(void) { return ff_eng_ref_ns() + rt_ff_offset_ns(); }
static int ty_first(gaddr f) { return (int32_t)gld32(f + 0x31c) * g_fm_per; }
static int ty_page_letters(gaddr f, int upto) {  /* the letters of the page's lines before line `upto` */
    int first = ty_first(f), end = first + (int32_t)gld32(f + 0x320), cnt = (int32_t)gld32(f + 0x334), n = 0;
    gaddr arr = gld32(f + 0x338);
    if (end > cnt) end = cnt;
    if (end > upto) end = upto;
    for (int i = first < 0 ? 0 : first; arr && i < end; i++) n += tt_letters(gstr(gld32(arr + 4u * (uint32_t)i)));
    return n;
}
static void ty_see(gaddr f) {  /* once a tick and at each drawing: while a sound is waited for no tick comes here (MoveScenePause), and the letters go on */
    const int st = (int32_t)gld32(f + 0x308), fl = (int32_t)gld32(f + 0x314), was = g_ty.done;
    const int own = gld32(f + 0x32c) == 0 && !(fl & 9) && (fl & 4);
    if (st == 2) tt_idle(&g_ty, ty_now());  /* (the old page scrolls out: whole) */
    if (st != 3) return;
    const int serial = g_ty.serial, page = g_ty.page;
    tt_see(&g_ty, g_ty_serial, (int32_t)gld32(f + 0x31c), ty_page_letters(f, 1 << 30), own ? tt_rate(g_msg_typed) : 0, ty_now());
    if (g_log && !g_ty.done && (serial != g_ty.serial || page != g_ty.page)) g32_log("talk text: page %d, %d letters, %d a second\n", g_ty.page, g_ty.total, tt_rate(g_msg_typed));
    else if (g_log && g_ty.done && !was) g32_log("talk text: the page is whole by itself\n");
}
static void ty_draw(gaddr f) {  /* DrawMessage: how much of the page to draw. A hidden Preview frame: all */
    g_ty_cut = -1;
    if (g_fm_prev) return;
    ty_see(f);
    if (gld32(f + 0x308) == 3) g_ty_cut = tt_left(&g_ty);
}
static int hk_ty_move(g32 *c, gaddr pc, void *u) {  /* FieldClass::MoveMessage, once a tick: held while the page is being typed */
    (void)pc; (void)u;
    const gaddr f = c->r[0];
    if (gld32(f + 0x308) != 3 || gld32(f + 0x30c) != 3) return G32_HOOK_CONTINUE;
    ty_see(f);
    if (g_ty.done) return G32_HOOK_CONTINUE;
    gaddr app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0;
    int key = gc && (gld32(gc + 0x16648) & 0x1f03fe) != 0;  /* GameClass::KeyTrigger, the game's own mask */
    if (!key) {
        uint32_t keep[16];
        memcpy(keep, c->r, sizeof keep);
        gaddr t = (gaddr)g32_call(c, IMG32(0x7c340) | 1u, 0, NULL);  /* GetTouchInfo */
        memcpy(c->r, keep, sizeof keep);
        key = t && gld8(t + 4) && gld8(t + 0x14);
    }
    if (tt_press(&g_ty, key) && g_log) g32_log("talk text: the page is whole by a press\n");
    gst32(f + 0x328, gld32(f + 0x328) + 1);  /* the state's tick counter goes on: no second wait after the last letter */
    return G32_HOOK_RETURN;
}
static void ty_line(g32 *c) {  /* DrawMessageText's DrawString of one whole line: r2 text, r6 the line, r5 = &field->lines */
    if (g_ty_cut < 0 || !c->r[2]) return;
    const gaddr f = c->r[5] - 0x338;
    const int line = (int32_t)c->r[6], row = line - ty_first(f), left = g_ty_cut - ty_page_letters(f, line);
    if (row < 0 || row >= 8) return;
    if (!g_ty_buf) g_ty_buf = g_data_alloc(8 * 1024, 4);
    const gaddr o = g_ty_buf + 1024u * (uint32_t)row;
    if (tt_cut(gstr(c->r[2]), left > 0 ? left : 0, (char *)G2H(o), 1024)) c->r[2] = o;
}
static int hk_fmsg(g32 *c, gaddr pc, void *u) {
    (void)u;
    uint32_t off = (uint32_t)(pc - IMG32(0));
    if (off == 0xadf70) g_ty_serial++;  /* a new message (or more lines for the open one) */
    if (off == 0xaec32) ty_line(c);
    if (off == 0xaed74 && g_ty_cut >= 0) return G32_HOOK_RETURN;  /* DrawMessageIcon: no arrow before the last letter */
    if (off == 0xae2b0) {  /* StartMessageSelect: the list y (r0 = float bits: 292 - h under a bottom message, 92 at the top, 0): F1 Dialog
        * windows Lower moves it with the message (its taps follow; 1.2.0 enhance.c 0x3c4af8) */
        uint32_t b = c->r[0];
        g_yn_low = g_yn_top = 0;
        if (b && b != 0x42b80000u) { float y; memcpy(&y, &b, 4); g_yn_top = g_yn_box.top - TALK_TOP; g_yn_low = fm_lower() + g_yn_top; y += (float)g_yn_low; memcpy(&c->r[0], &y, 4); }
        return G32_HOOK_CONTINUE;
    }
    if (off == 0xae950 || off == 0xaea54) {  /* DrawMessageName, then DrawMessageText (field r0) */
        g_fm_box = fm_box(c->r[0]);
        if (off == 0xae950 && g_fm_box.inside) return G32_HOOK_RETURN;  /* the name is drawn in the window: no box of its own */
    }
    if ((off == 0xaec32 || off == 0xaeca6) && g_fm_box.inside) {  /* the lines' y. 0xaec32: r4 (24 more after each line, 0xaec38) and [sp]; 0xaeca6: the
                                                                   * typed line's at [sp+0x14], worked out anew from the first line and 24 a line */
        const gaddr sp = c->r[13];
        if (off == 0xaec32) {
            c->r[4] = (uint32_t)((int32_t)c->r[4] + (g_fm_ln ? g_fm_box.step - TALK_STEP : g_fm_box.line_dy));
            gst32(sp, c->r[4]);
            g_fm_ln++;
        } else gst32(sp + 0x14, (uint32_t)((int32_t)gld32(sp + 0x14) + g_fm_box.line_dy + g_fm_ln * (g_fm_box.step - TALK_STEP)));
    }
    if ((g_fm_cui || g_fm_face) && (off == 0xaec32 || off == 0xaeca6)) {  /* #16 / #47: text 16 in from the box, lines on the wider area (enhance.c
        * 0x3c5590 / 0x3c563c): every line 26 left. 0xaec32: x r3; 0xaeca6: x r2 (stored to [sp+0x44]) */
        int r = off == 0xaec32 ? 3 : 2;
        c->r[r] = (uint32_t)((int32_t)c->r[r] - (g_fm_cui ? FM_CUI_IN : 0) + fm_face_dw());  /* a face: the text starts right of it */
        if (off == 0xaeca6) return G32_HOOK_CONTINUE;
    }
    if ((off == 0xaebf2 || off == 0xaec92) && (g_fm_dx >= 0 || g_fm_cui || g_fm_face)) {  /* centred / right lines: 396 -> the wrap width */
        c->r[1] = (uint32_t)fm_wrap_w();
        return G32_HOOK_CONTINUE;
    }
    if (off == 0xaea30 && g_fm_face) c->r[3] = (uint32_t)((int32_t)c->r[3] + fm_ff(1).name_box);  /* (with its box, 0xae9f8) */
    if (off == 0xaea30) {  /* #16: DrawMessageName's DrawString (anchor [sp+4] 0x12): drawn-width centring in the controller look (enhance.c 0x3c5398) */
        if (ctrlui_active()) { uint32_t sp = c->r[13]; gst32(sp + 4, (gld32(sp + 4) & ~7u) | 1u); padui_centre_text(1); g_nt_ct = 1; }
        return G32_HOOK_CONTINUE;
    }
    switch (off) {
    case 0xade92: g_fm_per = (int)c->r[4]; if (g_fm_per < 1 || g_fm_per > 8) g_fm_per = 3; return G32_HOOK_CONTINUE;  /* per page (+0x70) */
    case 0xadf12: {  /* bl CalcStrLineCount(font, text r2, width r3); the text again at [sp+0x38], the width at [sp+0x10] */
        static int test_n = -1;
        if (test_n < 0) {  /* TEST FFD_TEST_FMSG_FILE: every field message shows that file's text, a first line "@Name" = the speaker */
            const char *f = test_getenv("FFD_TEST_FMSG_FILE");
            FILE *t = f && *f ? fopen(f, "rb") : NULL;
            char tmp[4096];
            test_n = t ? (int)fread(tmp, 1, sizeof tmp - 1, t) : 0;
            if (t) fclose(t);
            while (test_n > 0 && (tmp[test_n - 1] == '\n' || tmp[test_n - 1] == '\r')) test_n--;
            tmp[test_n] = 0;
            if (test_n > 0) {
                g_fm_test = g_data_alloc(4096, 4);
                memcpy(G2H(g_fm_test), tmp, (size_t)test_n + 1);
                char *h = (char *)G2H(g_fm_test);
                if (h[0] == '@') { char *nl = strchr(h, '\n'); if (nl) { *nl = 0; g_fm_test_name = g_fm_test + 1; g_fm_test += (gaddr)(nl + 1 - h); } }
            }
        }
        gaddr sp = c->r[13];
        if (test_n > 0) { c->r[2] = g_fm_test; gst32(sp + 0x38, g_fm_test); }
        g_fm_large = g_dlg_large;
        g_fm_dx = fm_want();
        g_fm_w0 = (int32_t)c->r[3];
        g_fm_laid = g_fm_dx;
        g_fm_ft.scale = fm_font_scale(); g_fm_ft.gen = font_gen - (font_reset_want != 0);
        g_yn_open = 0;
        g_fm_append = (int)(c->r[5] & 1);  /* ([sp+0x14] gets it after this call) */
        if (!g_fm_append) {  /* (a message that goes on in the open window keeps that window's face) */
            g_fm_entry = gld32(sp + 0x3c) == 0 ? (int)(int32_t)gld32(sp + 0x40) : -1;  /* SetMessage(r1 = 0: the story list, r2 = the entry): 0xade5a / 0xade58 */
            g_fm_face_on = dlgfaces_on();
            g_fm_face = fm_face_find(g_fm_face_file, sizeof g_fm_face_file);
        }
        if (c->r[2] && gld32(sp + 0x3c) == 0) {  /* the story's job points: the number this message tells (jobwork.h) */
            static gaddr jp;
            const char *t = jobwork_text((int)(int32_t)gld32(sp + 0x40), gstr(c->r[2]));
            if (t && !jp) jp = g_data_alloc(1024, 4);
            if (t && jp) { snprintf((char *)G2H(jp), 1024, "%s", t); c->r[2] = jp; gst32(sp + 0x38, jp); }
        }
        free(g_fm_src);
        g_fm_src = c->r[2] ? strdup(gstr(c->r[2])) : NULL;  /* for a new wrap while it is open (fm_relay) */
        g_fm_cui = ctrlui_active();
        g_fm_fk = fm_fk_now(g_fm_dx);
        g_fm_laid_w = fm_wrap_w();
        fm_word_guard();
        fm_keep_find(c, c->r[2]);
        if (!fm_ours() && (g_fm_face || (g_fm_cui && (int32_t)c->r[3] == 396))) { c->r[3] = (uint32_t)fm_wrap_w(); gst32(sp + 0x10, c->r[3]); }  /* ja / ko without a face: -1 */
        if (!fm_ours() || !c->r[2]) return G32_HOOK_CONTINUE;
        c->r[3] = (uint32_t)fm_wrap_w();
        gst32(sp + 0x10, c->r[3]);
        g_fm_npad = tw_blank_runs(gstr(c->r[2]), g_fm_per, g_fm_pad, 64);
        if (!g_fm_buf) g_fm_buf = g_data_alloc(4096, 4);
        if (tw_reflow(gstr(c->r[2]), (char *)G2H(g_fm_buf), 4096)) { c->r[2] = g_fm_buf; gst32(sp + 0x38, g_fm_buf); }
        return G32_HOOK_CONTINUE;
    }
    case 0xadf3e:  /* TEST: the speaker, as a copy from the game's own allocator (the game frees the name when the next message starts) */
        if (g_fm_test_name) { const char *t = gstr(g_fm_test_name); gaddr p = fm_malloc(c, (uint32_t)strlen(t) + 1); if (p) { strcpy((char *)G2H(p), t); c->r[0] = p; } }
        return G32_HOOK_CONTINUE;
    case 0xadf70: {  /* after CreateStrParseMessage: the lines at *[sp+0x44] (field +0x338), count [sp+0x48]; [sp+0x14] = append */
        fm_word_guard_end();
        gaddr sp = c->r[13], slot = gld32(sp + 0x44), arr = gld32(slot);
        const gaddr was = arr;
        int n = (int)gld32(sp + 0x48);
        if (g_log) g32_log("fm: split into %d lines at width %d (%s box%s%s)\n", n, (int)(int32_t)gld32(sp + 0x10), g_fm_dx >= 0 ? "wide" : "old", g_fm_face ? ", a face" : "", gld32(sp + 0x14) ? ", goes on" : "");
        if (gld32(sp + 0x14)) {  /* it goes on from the open message */
            if (fm_ours()) fm_lines_fix(c, &arr, n, 0);
            if (fm_lines_up(arr, n)) gst32(sp + 0x48, 0);  /* (the count of its loop only; the total is at [sp+0x3c]) */
            return G32_HOOK_CONTINUE;
        }
        if (!fm_ours()) return G32_HOOK_CONTINUE;
        int m = fm_lines_fix(c, &arr, n, 1);
        if (m == n && arr == was) return G32_HOOK_CONTINUE;
        gst32(slot, arr);
        gst32(sp + 0x48, (uint32_t)m);
        gst32(sp + 0x3c, (uint32_t)m);  /* the total SetMessage stores (+0x334) */
        return G32_HOOK_CONTINUE;
    }
    }
    if (off == 0xae27c) {  /* StartMessageSelect's Yes / No list x (r0; w = r5, the window w + 4): B75 in the controller look, the right edge =
        * the message window's (80..560 narrow, -dx..640+dx wide), as 1.2.0 (enhance.c 0x3c4abc); else the old + dx */
        int w = (int32_t)c->r[5], right = g_fm_dx < 0 ? 560 : 640 + g_fm_dx;
        g_yn_dx = g_fm_dx;
        g_yn_cui = ctrlui_active() != 0;
        g_yn_open = 1;
        {  /* [sp+0x1c] = its height: the game cuts it to 288 right after this (0xae284); [sp+0x24] = the field (for the last time) */
            const gaddr sp = c->r[13];
            g_yn_box = fm_box(gld32(sp + 0x24));
            if ((int32_t)gld32(sp + 0x1c) > g_yn_box.list_max) gst32(sp + 0x1c, (uint32_t)g_yn_box.list_max);
        }
        if (ctrlui_active()) c->r[0] = (uint32_t)(right - (w + 4));
        else if (g_fm_dx >= 0) c->r[0] = (uint32_t)((int32_t)c->r[0] + g_fm_dx);
        return G32_HOOK_CONTINUE;
    }
    if (g_fm_dx < 0 && (g_fm_cui || g_fm_face) && (off == 0xaecd6 || off == 0xaecf6)) {  /* Fable N3: the narrow box in the controller look wraps wider (448),
                                                                          * so its typed line takes the 1 KiB buffer too (no x shift: narrow) */
        if (off == 0xaecd6) {
            if (!g_fm_tb) g_fm_tb = g_data_alloc(1024, 4);
            memset(G2H(g_fm_tb), 0, 1024);
            c->r[0] = g_fm_tb;
            if (c->r[2] > 1023) c->r[2] = 1023;
            { static int nl; if (g_log && nl++ < 6) g32_log("fm: typed line %u bytes into the 1 KiB buffer (narrow box)\n", c->r[2]); }
        } else if (g_fm_tb) c->r[2] = g_fm_tb;
        return G32_HOOK_CONTINUE;
    }
    if (off == 0xaea94) {
        g_fm_ln = 0;
        if (g_fm_box.inside) { c->r[3] = (uint32_t)g_fm_box.top; gst32(c->r[13] + 4, (uint32_t)g_fm_box.h); }
    }
    if (off == 0xaea94) g_fm_wx = (int32_t)c->r[2];  /* the window's left edge (its x came shifted: 0xaea54; without talk_face_t.shift) */
    if (off == 0xae9f8 && g_fm_face) c->r[2] = (uint32_t)((int32_t)c->r[2] + fm_ff(1).name_box);  /* the name's own box: right of a face that is higher than the window */
    if (off == 0xaeae8 && g_fm_face) {  /* the window is drawn, its text not yet: the face, in the window's own units (enhance.c 0x3c548c) */
        const int bottom = gld32(c->r[6] + 0x330) == 1;
        const talk_face_t q = fm_ff(bottom);
        dlgfaces_draw(g_fm_face_file, (float)g_fm_wx, &q, &g_fm_box, bottom);
    }
    if (off == 0xaeae8 && g_fm_box.inside) {  /* the clip: x r1, y r2, w r3, h [sp]; r0 = the MtxGraphics3D, r6 = the field */
        uint32_t keep[16];
        memcpy(keep, c->r, sizeof keep);
        fm_name_draw(c, c->r[0], gld32(c->r[6] + 0x33c));
        memcpy(c->r, keep, sizeof keep);
        c->r[2] = (uint32_t)g_fm_box.clip;
        gst32(c->r[13], (uint32_t)g_fm_box.clip_h);
    }
    if (off == 0xaeae8 && g_fm_low_now) c->r[2] = (uint32_t)((int32_t)c->r[2] + g_fm_low_now);  /* the text clip follows Lower (M 12-19) */
    if (off == 0xaed74 && ctrlui_active() && (gld8(c->r[0] + 0x314) & 8)) {  /* a question's last page: no "next" arrow for a step (enhance.c 0x3c527c) */
        const gaddr gd = gld32(c->r[0] - 0x32c08u + 0x40474);  /* the field sits in the game class (rewards113.c) */
        const int per = gd ? gld8(gd + 0x70) : 3;
        if (((int)gld32(c->r[0] + 0x31c) + 1) * per >= (int)gld32(c->r[0] + 0x334)) { c->r[2] = (uint32_t)-2000; return G32_HOOK_CONTINUE; }
    }
    if (g_fm_dx < 0) return G32_HOOK_CONTINUE;
    switch (off) {
    case 0xae950: case 0xaea54: case 0xaee30: c->r[2] = (uint32_t)((int32_t)c->r[2] + fm_shift()); break;  /* x: the wide box's left */
    case 0xaed74: c->r[2] = (uint32_t)((int32_t)c->r[2] + 80 + g_fm_dx); break;  /* the arrow: x + 544 = 16 from the wide box's right */
    case 0xaea94: case 0xaee60: if ((int32_t)c->r[3] >= 192) g_fm_bottom = (int32_t)c->r[3] + (int32_t)gld32(c->r[13] + 4);  /* y + h (Lower) */
        gl1_pixel_hold();
        {   const int in = off == 0xaea94 ? fm_ff(1).shift : 0;  /* a face that would lean over the screen's edge: the window begins further in */
            c->r[2] = (uint32_t)((int32_t)c->r[2] + in); gst32(c->r[13], (uint32_t)(640 + 2 * g_fm_dx - in)); } /* DrawWindow w [sp]; a Picture size change waits (owner 42) */  /* fall through */
    case 0xae9f8:  /* the speaker name tag's DrawWindow */
        /* owner 12-13 (issue #6, v0.1.4): wider than 16:9 the box and the name tag keep to their frame: no FillRect edge bleed behind them
         * out to the screen edges (cleared after the call, hk_fm_nobleed_end; 1.2.0: enhance.c 0x3e1998). Up to 16:9 unchanged. */
        if (ws_full_dx() > 0 && !g_band_nobleed) { g_band_nobleed = 1; g_fm_nobleed = 1; }  /* owner 12-18: always (Compact dialog windows) */
        break;
    case 0xaeae8: c->r[1] = (uint32_t)((int32_t)c->r[1] + fm_ff(1).shift); c->r[3] = (uint32_t)(640 + 2 * g_fm_dx - 4 - fm_ff(1).shift); break;  /* the clip width */
    case 0xaec32: c->r[3] = (uint32_t)((int32_t)c->r[3] + fm_shift()); break;  /* DrawString x (122 + align) */
    case 0xaecd6: {  /* strncpy(sp+0x48 (128 bytes), line, n): a 1 KiB buffer */
        if (!g_fm_tb) g_fm_tb = g_data_alloc(1024, 4);
        memset(G2H(g_fm_tb), 0, 1024);
        c->r[0] = g_fm_tb;
        if (c->r[2] > 1023) c->r[2] = 1023;
        break;
    }
    case 0xaecf6: c->r[2] = g_fm_tb ? g_fm_tb : c->r[2]; c->r[3] = (uint32_t)((int32_t)c->r[3] + fm_shift()); break;  /* the typed part */
    case 0xaed12: c->r[2] = (uint32_t)((int32_t)c->r[2] + fm_shift()); break;  /* the whole typed line */
    }
    return G32_HOOK_CONTINUE;
}

void rewards113_install(void);  /* rewards113.c: battle reward rates, every setting */
static int g_installed;  /* the widescreen hooks are in (enhance113_install) */

static int ws_gate(g32 *c, gaddr pc, void *u) {  /* every widescreen hook: nothing while widescreen and pixel scaling are both off */
    if (!g_on) {  /* owner 12-19: the i-mode menu styles' window bands also with widescreen and pixel scaling off */
        if (u == (void *)hk_drawwindow) { g_dw_y = (int32_t)c->r[3]; g_dw_h = (int32_t)gld32(c->r[13] + 4);
            pixpack_thick_window(g_hook_frame, (int32_t)c->r[2], (int32_t)c->r[3], (int32_t)gld32(c->r[13]), (int32_t)gld32(c->r[13] + 4)); }
        else if (u == (void *)hk_fill8 && menu_bands_fill(c)) return G32_HOOK_RETURN;
        else if (u == (void *)hk_fill5 && !test_getenv("FFD_NO_TINT_FIX")) btl_tint_h(c);  /* the battle's dark moments reach the bottom with every setting */
        else if (u == (void *)hk_dlg_fn && pc == IMG32(0xaeed8)) fm_yn_talk(c->r[0]);  /* DrawMessageSelect(field) */
        else if (u == (void *)hk_minimap) return hk_minimap(c, pc, NULL);  /* the mini map's place and size are not widescreen's */
        return G32_HOOK_CONTINUE;
    }
    return ((g32_hook_call_fn)u)(c, pc, NULL);
}
static void ws_hook(gaddr addr, g32_hook_call_fn fn, const char *name) { g32_hook_call(addr, ws_gate, (void *)fn, name); }

/* g_aspect / g_on from FFD113_WIDESCREEN (wins) or the settings (enhance113_set_aspect + the pixel scaling flag); live */
static void ws_reconfigure(void) {
    const char *s = getenv("FFD113_WIDESCREEN");
    char cfg[32];
    int was = g_on;
    if (!s || !*s) {
        if (g_cfg_aspect == 0 && !gl1_pixel_on() && gl1_field_zoom() <= 1.0f) s = "off";
        else if (g_cfg_aspect == 0) snprintf(cfg, sizeof cfg, "pixel"), s = cfg;  /* pixel scaling or the field zoom with widescreen off: aspect 0 (k < 2 = no pixel canvas) */
        else if (g_cfg_aspect < 0) s = "fit";
        else snprintf(cfg, sizeof cfg, "%d:%d", (int)(g_cfg_aspect * 1000 + 0.5f), 1000), s = cfg;
    }
    if (!strcmp(s, "off")) g_on = 0;
    else if (!strcmp(s, "fit")) g_aspect = -1, g_on = 1;
    else if (!strcmp(s, "pixel")) g_aspect = 0, g_on = 1;
    else {
        int a = 0, b = 0;
        if (sscanf(s, "%d:%d", &a, &b) != 2 || a <= 0 || b <= 0) { g32_log("FFD113_WIDESCREEN=%s: not off|fit|A:B, widescreen off\n", s); g_on = 0; }
        else g_aspect = (float)a / (float)b, g_on = 1;
    }
    if (g_on != was || g_log) g32_log("widescreen: %s\n", s);
}

/* Fable 2.4 (a): the Widescreen setting keeps its boot value until a restart (F1 says so: SHF_WS_RESTART); a live change only half
 * applied (the canvas at once, the battle scene not). Picture size still applies live (gl1_pixel_on, ws_reconfigure + the resync). */
void enhance113_set_aspect(float a) {
    static int set;  /* the first call = the boot settings (before or after install, by host) */
    if (!set) g_cfg_aspect = a, set = 1;
    else if (a != g_cfg_aspect) g32_log("widescreen: the change applies after a restart\n");
    if (g_installed) ws_reconfigure();
}  /* settings_apply_enhancements: after gl1_set_pixel */

/* language packs (src/runtime/langpack.c, GitHub issue #3): GameClass::LoadMessageData_UTF8 0xbfbac (Thumb; out r0, this r1, buf r2,
 * offset r3, then language, strings per entry, languages on the stack) reads its table from a guest copy with the English column
 * replaced. The copy lives until the next call (the loader copies every string out before it returns). Always installed: off, it passes. */
int text_patch_on(void);  /* jobtext.h: the texts of the job gifts, then the language pack */
uint8_t *text_patch(const uint8_t *t, size_t limit, int per, int nlang, int lang, size_t *out_len);
static int hk_langpack(g32 *c, gaddr pc, void *u) {
    static gaddr prev;
    (void)pc; (void)u;
    if (prev) { g_free(prev); prev = 0; }
    if (!c->r[2]) return G32_HOOK_CONTINUE;
    uint32_t sp = c->r[13], src = c->r[2] + c->r[3];
    size_t n = 0, limit = src < 0xf0000000u ? 0xf0000000u - src : 0;  /* never past the guest heap's end */
    if (limit > ((size_t)64 << 20)) limit = (size_t)64 << 20;
    /* the story file (the one table read from offset 0 with 2 strings an entry in 6 languages; the others are sections of system_message.dat, at their
     * offsets): its English speaker names, for the faces (runtime/dlgfaces.h; 1.2.0: saves_rt.c, by the caller) */
    if (c->r[3] == 0 && gld32(sp + 4) == 2 && gld32(sp + 8) == 6) {
        /* the file's real length (ORCH 12-26): ReadStoryMessageData (0xc2080) keeps the loaded bytes as {pointer, length} at its [sp+0x34]
         * ("add r0, sp, #0x34" before LoadFile, 0xc20b4; "ldr r2, [sp, #0x34]" 0xc20c0), and its sp is ours here. Not that buffer: no names */
        const uint32_t len = gld32(sp + 0x38);
        if (gld32(sp + 0x34) == c->r[2] && len > 0 && len <= limit) { dlgfaces_table((const uint8_t *)G2H(src), len, 2, 6); jobwork_table((const uint8_t *)G2H(src), len, 2, 6); }
        else g32_log("dlgfaces: the story file's buffer is not where it is expected: no speaker names\n");
    }
    if (!text_patch_on()) return G32_HOOK_CONTINUE;
    uint8_t *t = text_patch((const uint8_t *)G2H(src), limit, (int)gld32(sp + 4), (int)gld32(sp + 8), (int)gld32(sp), &n);
    if (!t) return G32_HOOK_CONTINUE;
    gaddr g = n < 0x7fffffffu ? g_malloc((uint32_t)n) : 0;
    if (g) {
        memcpy(G2H(g), t, n);
        prev = g;
        c->r[2] = g;
        c->r[3] = 0;
    }
    free(t);
    return G32_HOOK_CONTINUE;
}

void textfit113_install(void);  /* textfit113.c: long labels drawn smaller to fit (owner 12-13) */
/* owner 12-15 (0-1700 walk-in cut at the old screen edge; 1.2.0 enhance.c 0x3c068c): FieldClass::DrawChara's split draw (a chara half in
 * deep snow / grass) calls SetScissor(gfx, r1 x 0, r2 y, r3 w 640, [sp] h), the original screen; on a wide / tall view it spans the view */
static int hk_chara_scissor(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    if (g_frame > 640) { int dx = (g_frame - 640) / 2; c->r[1] = (uint32_t)(-dx); c->r[3] = (uint32_t)(640 + 2 * dx); }
    if (g_frame_h > 384) {  /* tall view: the solid top (y 0) starts dy higher; both halves end dy lower (v0.5.0 N1: the feet half, y = split
        * line, h = 384 - split, was cut at the old bottom edge) */
        int dy = (g_frame_h - 384) / 2;
        if (c->r[2] == 0) c->r[2] = (uint32_t)(-dy);
        gst32(c->r[13], gld32(c->r[13]) + (uint32_t)dy);
    }
    return G32_HOOK_CONTINUE;
}

void enhance113_install(void) {
    rewards113_install();
    { void bgm113_init(void); bgm113_init(); }  /* issue #15: the area's song goes on after a battle (bgm113.c) */
    textfit113_install();
    g32_hook_call(IMG32(0xbfbad), hk_langpack, NULL, "GameClass::LoadMessageData_UTF8(langpack)");
    g32_hook_call(IMG32(0x9f22e), hk_initfont, NULL, "App::initFont: the current font is the new one");
    install_menu_hooks();
    g_log = getenv("FFD113_ENH_LOG") != NULL;
    /* owner 12-11 (ORCH): the hooks are always installed (g32 hooks cannot be added once the game runs), each behind ws_gate: off (no
     * widescreen, no pixel scaling) they pass straight through, so a Scaling / Widescreen change in F1 applies live as in 1.2.0 */
    g_installed = 1;
    ws_reconfigure();
    g32_hook_call(IMG32(0xab673), hk_chara_scissor, NULL, "DrawChara: split-draw scissor (owner 12-15)");
    g32_hook_call(IMG32(0xc8925), hk_border113, NULL, "GameClass::DrawBorderWindow: i-mode thick rows (owner 12-19)");
    g32_hook_call(IMG32(0xc8301), hk_frame113, NULL, "GameClass::DrawWindowFrame: i-mode thick frame rects (owner 12-19)");
    g32_hook_call(IMG32(0xab6d9), hk_chara_scissor, NULL, "DrawChara: split-draw scissor 2 (owner 12-15)");
    g32_hook_call(IMG32(0x8183a), hk_turnmark, NULL, "DrawMenuActCursor: the turn marker (BACKLOG #10)");
    g32_hook_call(IMG32(0x8183e), hk_turnmark, NULL, "DrawMenuActCursor: after the turn marker");
    {   /* field dialogue on the wide box (owner 12-13) */
        static const uint32_t a[] = {0xade92, 0xadf12, 0xadf3e, 0xadf70, 0xae950, 0xaea54, 0xaee30, 0xaed74, 0xaea94, 0xaee60, 0xaeae8,
                                     0xaebf2, 0xaec92, 0xaec32, 0xaecd6, 0xaecf6, 0xaed12, 0xae27c, 0xae9f8, 0xae2b0};
        for (unsigned i = 0; i < sizeof a / sizeof a[0]; i++) g32_hook_call(IMG32(a[i]), hk_fmsg, NULL, "FieldClass message (wide box)");
        g32_hook_call(IMG32(0xae404), hk_ty_move, NULL, "FieldClass::MoveMessage (the text of talks letter by letter)");
        static const uint32_t e[] = {0xae9fc, 0xaea98, 0xaee64};  /* after the name tag / box DrawWindow calls: the edge bleed back on */
        for (unsigned i = 0; i < sizeof e / sizeof e[0]; i++) g32_hook_observe(IMG32(e[i]), hk_fm_nobleed_end, NULL, "FieldClass message (frame only)");
        for (int i = 0; i < 6; i++) g32_hook_call(IMG32(k_scr_place[i]), hk_scr_place, NULL, "MoveScript EFFECT (original view)");
        g32_hook_call(IMG32(0xaea30), hk_fmsg, NULL, "DrawMessageName+DrawString (#16 centring)");
        g32_hook_call(IMG32(0xaeca6), hk_fmsg, NULL, "DrawMessageText typed line x (#16 inset)");
        g32_hook_observe(IMG32(0xaea34), hk_nt_end, NULL, "DrawMessageName after DrawString (#16)");
    }
    {   /* wide message text (BACKLOG #1) */
        static const uint32_t a[] = {0x8f18a, 0x8f1e0, 0x8f204, 0x8f208, 0x81696, 0x8174a};
        for (unsigned i = 0; i < sizeof a / sizeof a[0]; i++) ws_hook(IMG32(a[i]), hk_bmsg, "StartBottomMessage / BottomMsgDraw(wide text)");
    }
    g32_hook_call(IMG32(0xafbad), hk_sentence, NULL, "FieldClass::DrawSentence(credits)");
    g32_hook_call(IMG32(0xa9ffd), hk_mapfield, NULL, "FieldClass::DrawMapField(ws, haze)");  /* (not gated: Pixel mode's haze with widescreen off) */
    ws_hook(IMG32(0xa9bed), hk_chippos, "FieldClass::GetUpdateChipIDOfPosition(map edges)");
    ws_hook(IMG32(0xaaf85), hk_drawchara, "FieldClass::DrawChara(map edges)");
    ws_hook(IMG32(0x76f25), hk_prim_init, "MtxPrimitive::Init(ws)");
    ws_hook(IMG32(0x767a9), hk_objdraw, "MtxObjCtrl::Draw(field zoom)");
    g32_hook_call(IMG32(0x6f20f), hk_efcdraw, NULL, "MtxEfcCtrl::Draw(field zoom, motion smoothing)");  /* (not gated: smoothing with widescreen off) */
    g32_hook_call(IMG32(0xcff31), hk_listdraw, NULL, "JobsMenuListControl::Draw(motion smoothing, ctrlui)");
    g32_hook_call(IMG32(0xd156d), hk_listdraw, (void *)1, "JobsMenuItemListControl::Draw(motion smoothing)");
    g32_hook_call(IMG32(0xe19d9), hk_pagedraw, NULL, "MenuClass::DrawMenu(motion smoothing)");
    g32_hook_call(IMG32(0xe00b5), hk_pagedraw, (void *)1, "MenuClass::DrawShop(motion smoothing)");
    ws_hook(IMG32(0x7387d), hk_fill5, "MtxGraphics3D::FillRect5(ws)");
    g32_hook_call(IMG32(0x8133d), hk_scrfx_h, NULL, "BattleClass::ScreenEffectDraw: the whole screen");
    ws_hook(IMG32(0x73945), hk_fill8, "MtxGraphics3D::FillRect8(ws)");
    ws_hook(IMG32(0xa08c5), hk_fieldinit, "FieldClass::FieldSceneInit(ws)");
    ws_hook(IMG32(0xb2379), hk_money, "FieldClass::DrawMoneyWindow(ws)");
    ws_hook(IMG32(0xb2422), hk_money_win, "DrawMoneyWindow+DrawWindow(ws)");
    ws_hook(IMG32(0xb2456), hk_money_str, "DrawMoneyWindow+DrawString(ws)");
    ws_hook(IMG32(0xb27ad), hk_minimap, "FieldClass::DrawMiniMap(ws)");
    g32_hook_call(IMG32(0xb1661), hk_far, NULL, "FieldClass::DrawFar(ws, motion smoothing)");
    g32_hook_call(IMG32(0x76ee5), hk_particles, NULL, "MtxParticleManager::Draw(motion smoothing, ctrlui)");
    g32_hook_call(IMG32(0xb1a91), hk_bganime, NULL, "FieldClass::DrawBGLayerAnime(motion smoothing)");
    ws_hook(IMG32(0xba1d5), hk_script_button, "FieldClass::AddScriptButton(ws)");
    ws_hook(IMG32(0xef635), hk_boxfset, "SpriteClass::BoxFSet(ws)");
    ws_hook(IMG32(0xb0e66), hk_scroll_x, "GetScrollPosX+GetScrollPosition(ws)");
    ws_hook(IMG32(0xb0f4a), hk_scroll_y, "GetScrollPosY+GetScrollPosition(ws)");
    ws_hook(IMG32(0xacf2e), hk_card_div, "SetTriggerKeyPush+fdiv(ws)");
    ws_hook(IMG32(0xacf34), hk_card_mul, "SetTriggerKeyPush+fmul(ws)");
    ws_hook(IMG32(0xacf88), hk_card_ydiv, "SetTriggerKeyPush+fdiv y(ws)");
    if (g_log) {
        ws_hook(IMG32(0xacf52), hk_card_cmp, "SetTriggerKeyPush+abs x(log)");
        ws_hook(IMG32(0xacfb0), hk_card_cmp, "SetTriggerKeyPush+abs y(log)");
    }
    ws_hook(IMG32(0xedf36), hk_slidepad, "JobsMenuSlidePad::Update(ws)");
    ws_hook(IMG32(0xb222c), hk_timer, "FieldClass::DrawTimer(ws)");
    g32_hook_call(IMG32(0x80fcc), hk_btlbg, NULL, "DrawBtlBg+DrawImageEx(ws, Pixel mode)");  /* not ws_gate: Pixel mode needs it without widescreen */
    ws_hook(IMG32(0x7f8e8), hk_btl_draw, "BattleClass::BattleSceneDraw(ws)");
    ws_hook(IMG32(0x7de68), hk_btl_init, "BattleClass::BattleSceneInit(ws)");
    ws_hook(IMG32(0x8bd48), hk_btl_cmd, "BattleClass::SetBtlPlayerCommand(ws)");
    ws_hook(IMG32(0x8e6a4), hk_btl_target, "BattleClass::InitTargetCursor(ws)");
    ws_hook(IMG32(0xc2c10), hk_drawwindow, "GameClass::DrawWindow(ws)");
    ws_hook(IMG32(0x7f00e), hk_panel_r0, "BattleMain+586.0 a(ws)");
    ws_hook(IMG32(0x7f09c), hk_panel_r3, "BattleMain+586.0 b(ws)");
    ws_hook(IMG32(0x7efb8), hk_panel_r0, "BattleMain+480.0 a(ws)");
    ws_hook(IMG32(0x7effa), hk_panel_r3, "BattleMain+480.0 b(ws)");
    ws_hook(IMG32(0x7fcc4), hk_ui_push, "BattleDraw+BottomMsgDraw push(ws)");
    ws_hook(IMG32(0xae8d6), hk_dlg_fn, "FieldClass::DrawMessage(ws, Dialog windows)");
    ws_hook(IMG32(0xaeed8), hk_dlg_fn, "FieldClass::DrawMessageSelect(ws, Dialog windows)");
    ws_hook(IMG32(0x814b4), hk_large_fn, "BattleClass::TopMessageDraw(ws, Large)");
    ws_hook(IMG32(0x7fdcc), hk_large_fn, "BattleClass::BattleResultDraw(ws, Large)");
    ws_hook(IMG32(0x82750), hk_large_fn, "BattleClass::BattleScaduleWinDraw(ws, Large)");
    ws_hook(IMG32(0x7fa46), hk_pause_box, "BattleSceneDraw: the pause box (ws, Large)");
    ws_hook(IMG32(0x7fd28), hk_ui_push, "BattleDraw+windows push(ws)");
    ws_hook(IMG32(0x7fcd0), hk_ui_pop, "BattleDraw+MenuWidget::Draw pop(ws)");
    ws_hook(IMG32(0x7fcdc), hk_drawer_end, "BattleDraw: after the drawer draw, canvas clip back(ws)");
    {
        static const uint32_t call[6] = {0x8273c, 0x8e17c, 0x8e1d6, 0x8e246, 0x8e2ca, 0x8dfe2};
        for (int i = 0; i < 6; i++) {
            ws_hook(IMG32(call[i]), hk_ui_wsusp, "battle MenuWidget::Draw call: translate off(ws)");
            ws_hook(IMG32(call[i] + 4), hk_ui_wres, "battle MenuWidget::Draw return: translate on(ws)");
        }
    }
    ws_hook(IMG32(0x8a470), hk_ui_lists, "BattleClass::StartBattleMenuSkill(ws)");
    ws_hook(IMG32(0x8afbc), hk_ui_lists, "BattleClass::StartBattleMenuEquipChange(ws)");
    ws_hook(IMG32(0x7be7e), hk_touchrect, "MtxTouchPanel::SetTouchRect(ws)");
    g_enh113_touchrect = 1;  /* cui_eng113.c: the controller UI case rides on this hook */
    ws_hook(IMG32(0x917ac), hk_en_param, "SetBtlEnemyParam(ws)");
    ws_hook(IMG32(0x7ecb6), hk_en_shift, "InitBtl+InitBtlStatus(ws)");
    ws_hook(IMG32(0x87300), hk_en_script3, "BattleScriptExec mode 3(ws)");
    ws_hook(IMG32(0x864d8), hk_en_script2, "BattleScriptExec mode 2(ws)");
    ws_hook(IMG32(0x8eecc), hk_en_cursor, "DrawTargetCursor(ws)");
    ws_hook(IMG32(0xdee70), hk_addwidget, "MenuClass::AddWidget(ws)");
    if (test_getenv("FFD113_TEST_SLIDE")) ws_hook(IMG32(0xdc292), hk_testparty, "TESTSLIDE party>=2");
    ws_hook(IMG32(0xdc5d8), hk_moveslide, "MenuClass::MoveSlide(ws)");
    ws_hook(IMG32(0xc74c8), hk_laydraw, "GameClass::DrawLayoutData(ws)");
    ws_hook(IMG32(0xe5f6e), hk_wm_scissor, "DrawWorldMap+SetScissor(ws)");
    ws_hook(IMG32(0xe5f76), hk_wm_push, "DrawWorldMap+PushMatrix(ws)");
    ws_hook(IMG32(0xe66a2), hk_wm_pop, "DrawWorldMap+ResetScissor(ws)");
    ws_hook(IMG32(0xe66cc), hk_wm_panel, "DrawWorldMap+DrawWindow(ws)");
    g_enh113_wmpanel = 1;  /* cui_eng113.c: the B69 controller-look case rides on this hook */
    ws_hook(IMG32(0xe66d0), hk_wm_panel_end, "DrawWorldMap+after DrawWindow(ws)");
    ws_hook(IMG32(0xe678a), hk_wm_icons, "DrawPlayerIconList(ws)");
    ws_hook(IMG32(0xdc844), hk_wm_icontap, "CalcPlayerIconTapIndex+SetTouchRect(ws)");
    {
        static const struct { uint32_t a, n; } t[] = {{0xdb8b0, 0x88}, {0xdb8da, 0x80}, {0xdb982, 0x88}, {0xdbd14, 0x80}, {0xdbd2e, 0x78}, {0xdbd5c, 0x68}, {0xdbd72, 0x60}};
        for (int i = 0; i < 7; i++) g32_hook_call(IMG32(t[i].a), hk_wm_touch, (void *)(uintptr_t)t[i].n, "ExecWorldMap touch(ws)");
    }
    ws_hook(IMG32(0xd43e0), hk_wm_param, "MenuClass::SetWorldMapParam(ws)");
    ws_hook(IMG32(0xe7cd8), hk_wm_places, "MenuClass::CreateWorldMapPlaceList(ws)");
}

int rt_ws_capped(void) { return ws_full_dx() > ws_dx(); }
int rt_ws_full_dx(void) { return ws_full_dx(); }  /* uncapped (padui.c full_mx) */
int rt_ws_dx(void) { return ws_dx(); }  /* the controller-UI hooks (ctrlui_hooks.c cui_ws_dx) */
int rt_ws_dy(void) { return ws_dy(); }  /* order B */
int rt_ws_bdy(void) { return ws_bdy(); }  /* order B + the Pixel-mode push (battle) */

/* W 12-20 (A, 1.2.0 enhance.c rt_dlg_preview_box): a hidden frame lays the open message's box out with the dialog values set now */
void rt_dlg_preview_box(int on) {
    static int saved, sdx, slg;
    static fm_fk_t sfk;
    if (on) {
        if (!saved) { sdx = g_fm_dx; slg = g_fm_large; sfk = g_fm_fk; saved = 1; }
        g_fm_large = g_dlg_large;
        g_fm_prev = 1;
        if (sdx >= 0) {
            float fy = g_fy > 0.0f ? g_fy : 384.0f;
            int dw = 0, dh = 0;
            gl1_window_size(&dw, &dh);
            int pk = ws_pixel_k(dw, dh);
            g_fm_dx = ws_win_dx(g_dlg_full, ws_large_in_use(g_dlg_large, dw, dh, pk, ws_full_dx(), g_fx, fy, 0), ws_full_dx(), g_fx, fy, ws_side_inset_u(dw, dh, pk));
        }
        g_fm_fk.room = fm_fk_now(g_fm_dx).room;
    } else if (saved) { g_fm_dx = sdx; g_fm_large = slg; g_fm_fk = sfk; saved = 0; g_fm_prev = 0; }
}
