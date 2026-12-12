/* Motion smoothing (60 fps), the 1.1.3 engine side. Worker W, 12-11. The blend is src/runtime/interp_core.c (shared with 1.2.0's
 * src/runtime/interp.c); this file only finds the 1.1.3 field object and its records:
 *   FieldClass chara record 0 = +0xbc4 (1.2.0 +0xc68), 64 x 200 bytes, same inner offsets (+0x34, +0x54 x, +0x58 y): DrawMapAll 0xaa270
 *     indexes `field + 0xbc4 + i * 0xc8` for DrawChara.
 *   FieldClass layer records = *(+0xbea0) (1.2.0 *(+0xdba8)), 0x30 bytes, DrawMapChips scroll +0x28 / +0x2c: DrawMapAll 0xaa33a..0xaa346.
 * Observe hooks (Thumb): App::run 0x9f292 (the logic step), FieldClass::LoadMap(int,int,int,int,int,bool) 0xa1f64 hooked at its second
 * instruction 0xa1f66 (the entry is FFD113_HOOKS=probe's), FieldClass::SceneDraw 0xa10b0 (r0 = field). render() begin / end are host
 * calls around each render in proto_game.c proto_render. The hooks always run (the setting can change live); with motion_smoothing off
 * they only read guest memory. */
#include "g32.h"
#include "proto_game.h"
#include "../runtime/interp_core.h"

#define FIELD_CHARA 0xbc4u
#define FIELD_LAYERS 0xbea0u

static void hk_step(g32 *c, gaddr pc, void *user) { (void)c; (void)pc; (void)user; interp_core_step(); }
static void hk_loadmap(g32 *c, gaddr pc, void *user) { (void)c; (void)pc; (void)user; interp_core_loadmap(); }
static void hk_scene_draw(g32 *c, gaddr pc, void *user) {
    (void)pc; (void)user;
    gaddr f = c->r[0];
    if (!f) return;
    gaddr lay = gld32(f + FIELD_LAYERS);
    interp_core_scene_draw(f, (uint8_t *)G2H(f + FIELD_CHARA), lay ? (uint8_t *)G2H(lay) : NULL);
}

void interp113_install(void) {
    interp_core_init();
    g32_hook_observe(IMG32(0x9f293), hk_step, NULL, "App::run(interp)");
    g32_hook_observe(IMG32(0xa1f67), hk_loadmap, NULL, "FieldClass::LoadMap+2(interp)");
    g32_hook_observe(IMG32(0xa10b1), hk_scene_draw, NULL, "FieldClass::SceneDraw(interp)");
}
