/* Motion smoothing (60 fps), the 1.1.3 engine side. Worker W, 12-11. The blend is src/runtime/interp_core.c (shared with 1.2.0's
 * src/runtime/interp.c); this file only finds the 1.1.3 field object and its records:
 *   FieldClass chara record 0 = +0xbc4 (1.2.0 +0xc68), 64 x 200 bytes, same inner offsets (+0x34, +0x54 x, +0x58 y): DrawMapAll 0xaa270
 *     indexes `field + 0xbc4 + i * 0xc8` for DrawChara.
 *   FieldClass layer records = *(+0xbea0) (1.2.0 *(+0xdba8)), 0x30 bytes, DrawMapChips scroll +0x28 / +0x2c: DrawMapAll 0xaa33a..0xaa346.
 * Observe hooks (Thumb): App::run 0x9f292 (the logic step), FieldClass::LoadMap(int,int,int,int,int,bool) 0xa1f64 hooked at its second
 * instruction 0xa1f66 (the entry is FFD113_HOOKS=probe's), FieldClass::SceneDraw 0xa10b0 (r0 = field). render() begin / end are host
 * calls around each render in proto_game.c proto_render. The hooks always run (the setting can change live); with motion_smoothing off
 * they only read guest memory. */
#include "../runtime/pixpack.h"
#include "g32.h"
#include <string.h>
#include "proto_game.h"
#include "../runtime/interp_core.h"
#include "../runtime/interp_more.h"

#define FIELD_CHARA 0xbc4u
#define FIELD_LAYERS 0xbea0u

static void hk_step(g32 *c, gaddr pc, void *user) { (void)c; (void)pc; (void)user; interp_core_step(); interp_more_step(); }
gaddr g113_paint_scene, g113_paint_gfx;  /* MainScene::Paint's arguments, latest render (proto_redraw) */
static void hk_paint(g32 *c, gaddr pc, void *user) { (void)pc; (void)user; g113_paint_scene = c->r[0]; g113_paint_gfx = c->r[1]; }
static void hk_loadmap(g32 *c, gaddr pc, void *user) { (void)c; (void)pc; (void)user; interp_core_loadmap(); }
static void hk_scene_draw(g32 *c, gaddr pc, void *user) {
    (void)pc; (void)user;
    gaddr f = c->r[0];
    if (!f) return;
    if (pixpack_on()) {  /* W41 Pixel mode: the map's rule for this frame (scenario GameClass+0x190c0, map f + 0xbf00) */
        gaddr app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0;
        const int set[2] = {(int)gld32(f + 0xbdc8), (int)gld32(f + 0xbdd8)}, pal[2] = {(int)gld32(f + 0xbdcc), (int)gld32(f + 0xbddc)};  /* (LoadChipImage 0xa81c8) */
        pixpack_scene(gc ? (int)gld32(gc + 0x190c0) : -1, (int)gld32(f + 0xbf00), set, pal);
    }
    /* issue #21 (W 12-21): as 1.2.0 (src/runtime/interp.c): in battle mode (the field's mode word, 1.1.3 +0xb74 (1.2.0 +0xc18), high half
     * 4: FieldClass::SceneDraw 0xa10b0 tests the same word) the layer records are freed: no field blending there */
    if ((gld32(f + 0xb74) >> 16) == 4) return;
    gaddr lay = gld32(f + FIELD_LAYERS);
    const gaddr info = gld32(f + 0xbf2c);
    interp_core_look((int)gld32(f + 0x8ecc), info ? (const uint8_t *)G2H(info) : NULL, 0x1c, (int)gld32(f + 0xbf28));
    interp_core_scene_draw(f, (uint8_t *)G2H(f + FIELD_CHARA), lay ? (uint8_t *)G2H(lay) : NULL);
    interp_more_field((uint8_t *)G2H(f), f, FIELD_CHARA, 0xd6b4, 0xd6c8, 0xa5c);  /* height / y offset, world-map tilt / zoom (B98) */
    for (gaddr j = 0; !gld32(f + 0xa5c) && j < 13; j++) {  /* the 13 field effects, as 1.2.0 (interp.c) */
        const gaddr r = f + 100 + 0x30 * j, e = gld32(r) ? gld32(f + 0x2d4 + 4 * j) : 0;
        for (gaddr k = 0; e && k < 2; k++)
            if ((gld32(r + 8) >> k & 0x14) == 0x14) {
                float kx, ky;
                memcpy(&kx, G2H(f + 0xbea8), 4); memcpy(&ky, G2H(f + 0xbeac), 4);
                interp_more_field_effect(e, (int)gld32(r + 0xc + 4 * k), kx, ky);
                break;
            }
    }
}

/* v0.5.0 (M, B98): BattleClass::BattleSceneDraw 0x7f8e8 (r0 = battle): the 13 battlers' drawn positions. BTLACT = battle + 0x180 +
 * i * 0x780, its MtxObjCtrl at +0x5f8; drawn x / y +0x98 / +0x9c (floats); guards: flip +0x34, hit-shake offset +0x28 / +0x2c */
static void hk_battle_draw(g32 *c, gaddr pc, void *user) {
    (void)pc; (void)user;
    gaddr b = c->r[0];
    if (!b) return;
    im_val_t v[13 * 5];
    int n = 0;
    for (int i = 0; i < 13; i++) {
        gaddr o = gld32(b + 0x180 + (gaddr)i * 0x780 + 0x5f8);
        uint8_t *p = o ? (uint8_t *)G2H(o) : NULL;
        v[n++] = (im_val_t){p ? p + 0x98 : NULL, IM_F32, (uint8_t)i, 64};
        v[n++] = (im_val_t){p ? p + 0x9c : NULL, IM_F32, (uint8_t)i, 64};
        v[n++] = (im_val_t){p ? p + 0x34 : NULL, IM_GUARD, (uint8_t)i, 0};
        v[n++] = (im_val_t){p ? p + 0x28 : NULL, IM_GUARD, (uint8_t)i, 0};
        v[n++] = (im_val_t){p ? p + 0x2c : NULL, IM_GUARD, (uint8_t)i, 0};
    }
    interp_more_blend(IM_SRC_BATTLE, b, v, n);
}
/* FieldClass::DrawFade 0xaf4dc (r2 = fade: [0] on, [3] 0 = plain fade, [5] counter, [6] duration) and BattleClass::ScreenEffectDraw
 * 0x8133c (r2 = ScreenEffect: [0] flags, bit 1 on): the counter at 16x (B, 12-15: the same int layout as 1.2.0) */
static void hk_fade(g32 *c, gaddr pc, void *user) {
    (void)pc;
    gaddr p = c->r[2];
    if (!p) return;
    uint32_t f0 = gld32(p);
    if (user ? (f0 >> 1 & 1) == 0 : (f0 == 0 || gld32(p + 12) != 0)) return;
    interp_more_ratio(p, (uint8_t *)G2H(p + 20), (uint8_t *)G2H(p + 24), 2);
}

/* v0.5.0 (M, B98 battle 3): the battle intro (state +0x63c4 == 1, counter +0x63cc 0..10) from the blended counter. 1.1.3 is soft-float,
 * so the values sit in core registers right after the runtime calls; call hooks (they may change r0..r14) set them before the next
 * instruction: DrawBtlBg 0x80eaa (r0 = __aeabi_i2f(10 - ctr): the bg zoom), 0x80ee8 (r0 = ctr*128/10: the bg alpha), BattleSceneDraw
 * 0x7f950 (r0 = (10 - ctr)*255/10: the white overlay). r5 = the battle in both. */
static int hk_intro(g32 *c, gaddr pc, void *user) {
    (void)pc;
    gaddr b = c->r[5];
    if (!g_interp_smooth || !b || gld32(b + 0x63c4) != 1) return G32_HOOK_CONTINUE;
    interp_more_note(IM_SRC_INTRO, b, (uint8_t *)G2H(b + 0x63cc), 2);
    float v = interp_more_value(IM_SRC_INTRO);
    switch ((int)(intptr_t)user) {
    case 0: { float f = 10.0f - v; uint32_t u; memcpy(&u, &f, 4); c->r[0] = u; break; }
    case 1: c->r[0] = (uint32_t)(int32_t)(v * 128.0f / 10.0f); break;
    case 2: c->r[0] = (uint32_t)(int32_t)((10.0f - v) * 255.0f / 10.0f); break;
    }
    return G32_HOOK_CONTINUE;
}

/* B107 (M, 12-16): FieldClass::Set3DMode 0xa435c (the world map's 3D camera) turns three ints into floats with __aeabi_i2f; these call
 * hooks on the instruction after each call put the unrounded blend in r0 (see src/runtime/interp.c, the 1.2.0 sites). The field is at
 * [sp, #0x24] (r4 is reused after 0xa4408): zoom +0xd6c8 (i2f at 0xa43a8), the look chara's z = field + *(field + 0x8ecc) * 200 + 0xbd8
 * (0xa4416), tilt +0xd6b4 (0xa4430). */
static int hk_cam(g32 *c, gaddr pc, void *user) {
    (void)pc;
    if (!g_interp_smooth) return G32_HOOK_CONTINUE;
    gaddr f = gld32(c->r[13] + 0x24), a;
    if (!f) return G32_HOOK_CONTINUE;
    int k = (int)(intptr_t)user;
    if (k == 0) a = f + 0xd6c8;
    else if (k == 1) a = f + gld32(f + 0x8ecc) * 200u + 0xbd8;
    else a = f + 0xd6b4;
    float v;
    if (interp_more_cam(G2H(a), k == 0 ? "zoom" : k == 1 ? "z" : "tilt", &v)) { uint32_t u; memcpy(&u, &v, 4); c->r[0] = u; }
    return G32_HOOK_CONTINUE;
}

/* even walking (issue 30): the exact scroll and place of a chara, added to r0 right after __aeabi_i2f (as hk_cam). DrawMapChips 0xaa4d8: the scroll y (i2f at
 * 0xaa514) and x (0xaa626), the layer at [sp, #0x58]; the inner DrawChara 0xab300: the screen x (0xab36c) and y (0xab374), the record at [sp, #0x14]; the
 * y offset for the shadow (0xab47c) and minus the height in the 3D view (0xab456) */
static int hk_even(g32 *c, gaddr pc, void *user) {
    (void)pc;
    if (!g_interp_smooth) return G32_HOOK_CONTINUE;
    const int k = (int)(intptr_t)user;
    float r;
    if (k < 2) r = interp_core_res_layer((int)gld32(c->r[13] + 0x58), k == 0);
    else { const gaddr rec = gld32(c->r[13] + 0x14); const uint8_t *h = rec ? (const uint8_t *)G2H(rec) : NULL;
           r = !h ? 0 : k < 4 ? interp_core_res_chara(h, k == 3) : k == 4 ? interp_core_res_mem(h + 0x38) : -interp_core_res_mem(h + 0x14); }
    if (r != 0) { float v; uint32_t u = c->r[0]; memcpy(&v, &u, 4); v += r; memcpy(&u, &v, 4); c->r[0] = u; }
    return G32_HOOK_CONTINUE;
}

void interp113_install(void) {
    interp_core_init();
    g32_hook_observe(IMG32(0x9f293), hk_step, NULL, "App::run(interp)");
    g32_hook_observe(IMG32(0xa1f67), hk_loadmap, NULL, "FieldClass::LoadMap+2(interp)");
    g32_hook_observe(IMG32(0xd1f05), hk_paint, NULL, "MainScene::Paint(redraw)");  /* B 12-20: the game's draw half (Thumb) */
    g32_hook_observe(IMG32(0xa10b1), hk_scene_draw, NULL, "FieldClass::SceneDraw(interp)");
    g32_hook_observe(IMG32(0x7f8e9), hk_battle_draw, NULL, "BattleClass::BattleSceneDraw(interp+)");
    g32_hook_observe(IMG32(0xaf4dd), hk_fade, NULL, "FieldClass::DrawFade(interp+)");
    g32_hook_observe(IMG32(0x8133d), hk_fade, (void *)1, "BattleClass::ScreenEffectDraw(interp+)");
    g32_hook_call(IMG32(0x80eab), hk_intro, (void *)0, "DrawBtlBg zoom(interp+)");
    g32_hook_call(IMG32(0x80ee9), hk_intro, (void *)1, "DrawBtlBg alpha(interp+)");
    g32_hook_call(IMG32(0x7f951), hk_intro, (void *)2, "BattleSceneDraw overlay(interp+)");
    g32_hook_call(IMG32(0xaa519), hk_even, (void *)0, "DrawMapChips scroll y(even)");
    g32_hook_call(IMG32(0xaa62b), hk_even, (void *)1, "DrawMapChips scroll x(even)");
    g32_hook_call(IMG32(0xab371), hk_even, (void *)2, "DrawChara x(even)");
    g32_hook_call(IMG32(0xab379), hk_even, (void *)3, "DrawChara y(even)");
    g32_hook_call(IMG32(0xab481), hk_even, (void *)4, "DrawChara shadow(even)");
    g32_hook_call(IMG32(0xab45b), hk_even, (void *)5, "DrawChara height(even)");
    g32_hook_call(IMG32(0xa43ad), hk_cam, (void *)0, "Set3DMode zoom(interp+)");
    g32_hook_call(IMG32(0xa441b), hk_cam, (void *)1, "Set3DMode z(interp+)");
    g32_hook_call(IMG32(0xa4435), hk_cam, (void *)2, "Set3DMode tilt(interp+)");
}
