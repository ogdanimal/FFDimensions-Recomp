/* Motion smoothing (60 fps), the 1.2.0 engine side: docs/decomp/ENHANCE.md section 3, approach A. Worker W, 12-11.
 * The blend itself (snapshots, lerp, snap rules, restore) is src/runtime/interp_core.c, shared with 1.1.3 (src/v113/interp113.c).
 * Step 1 (FFD_INTERP_LOG=1, commit 83ee146): the player chara x / y (ints +0x54 / +0x58 of the FieldClass+0xc68 records, map units)
 * and the layer scroll (*(FieldClass+0xdba8), 0x30-byte records) change only on renders where App::run stepped, by 6..7 per tick.
 * Hooks (generator INTERP_HOOKS, entry, observe): render entry, App::run, MoveCharaControl (log), LoadMap, SceneDraw, MainScene::Paint
 * (log). They always run (g_interp_on = 1) so the motion_smoothing setting can change live; with it off they only read memory. */
#include "win32.h"
#include "runtime.h"
#include "interp_core.h"
#include "interp_more.h"
#include "pixpack.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static float rdf(uint64_t a) { float v; memcpy(&v, (const void *)(uintptr_t)a, 4); return v; }

int g_interp_on;  /* the INTERP_HOOKS run */
uint64_t g_paint_scene, g_paint_gfx;  /* MainScene::Paint's arguments, latest render */

static int32_t rd32(uint64_t a) { int32_t v; memcpy(&v, (void *)(uintptr_t)a, 4); return v; }
static uint64_t rd64(uint64_t a) { uint64_t v; memcpy(&v, (void *)(uintptr_t)a, 8); return v; }

#define FIELD_CHARA 0xc68   /* FieldClass: chara record 0 (1.1.3: 0xbc4) */
#define FIELD_LAYERS 0xdba8 /* FieldClass: layer record pointer (1.1.3: 0xbea0) */
static int g_steps;
static uint64_t g_field, g_player;

void rt_interp_init(void) {
    interp_core_init();
    g_interp_on = 1;
}

void rt_interp_render_end(void) { interp_core_render_end(); }

void rt_interp(ctx_t *c, uint64_t off) {
    switch (off) {
    case 0x41b50c:  /* Java_..._MainActivity_render: a new render() */
        interp_core_render_begin();
        break;
    case 0x3adc20:  /* App::run: the logic step of this render */
        interp_core_step();
        interp_more_step();
        g_steps++;
        break;
    case 0x3b780c:  /* FieldClass::MoveCharaControl(field, int *chara): the controlled chara */
        g_field = c->x[0];
        g_player = c->x[1];
        break;
    case 0x3b1bd4:  /* FieldClass::LoadMap: a new map, no history to blend from */
        interp_core_loadmap();
        break;
    case 0x3b0328: {  /* FieldClass::SceneDraw(field, gfx) */
        uint64_t f = c->x[0];
        if (pixpack_on()) {  /* W41 Pixel mode: the map's rule for this frame, before the blend asks for it (issue 30), as 1.1.3 does. Scenario GameClass+0x19fe0, map
                              * f + 0xdc10; LoadChipImage 0x3bb5e0 keeps chipset and palette at +0xdab0 / +0xdab4 + 16 slot */
            uint64_t app = rd64(IMG(0x465268)), gc = app ? rd64(app) : 0;  /* g_myApplet */
            const int set[2] = {(int)rd32(f + 0xdab0), (int)rd32(f + 0xdac0)}, pal[2] = {(int)rd32(f + 0xdab4), (int)rd32(f + 0xdac4)};
            pixpack_scene(gc ? (int)rd32(gc + 0x19fe0) : -1, (int)rd32(f + 0xdc10), set, pal);
        }
        /* issue #21 (W 12-21, a second reporter; found with ASan): in an encounter the field's mode word (+0xc18, high half) is 4 (battle)
         * while SceneDraw still runs and GameClass+0x175f8 still says field; the field's layer records (*(f + 0xdba8)) are freed there.
         * Reading them, and writing blended values back, corrupted whatever took that memory (with the battle pictures' captures: a crash
         * at the first turn). No field blending in battle mode */
        if (((uint32_t)rd32(f + 0xc18) >> 16) == 4) break;
        interp_core_look(rd32(f + 0x9d78), (const uint8_t *)(uintptr_t)rd64(f + 0xdc40), 0x28, rd32(f + 0xdc38));
        interp_core_scene_draw((uintptr_t)f, (uint8_t *)(uintptr_t)(f + FIELD_CHARA), (uint8_t *)(uintptr_t)rd64(f + FIELD_LAYERS));
        interp_more_field((uint8_t *)(uintptr_t)f, (uintptr_t)f, FIELD_CHARA, 0xfa00, 0xfa14, 0xaf0);
        for (uint32_t j = 0; !rd32(f + 0xaf0) && j < 13; j++) {  /* the 13 field effects (+100, 0x30 each): on [0], how they are placed [2], whose [3], [4]; the effect: +0x2d8 */
            const uint64_t r = f + 100 + 0x30u * j, e = rd32(r) ? rd64(f + 0x2d8 + 8u * j) : 0;
            for (uint32_t k = 0; e && k < 2; k++)
                if ((rd32(r + 8) >> k & 0x14) == 0x14) { interp_more_field_effect((uintptr_t)e, rd32(r + 0xc + 4 * k), rdf(f + 0xdbb8), rdf(f + 0xdbbc)); break; }
        }
        break;
    }
    case 0x384fd8: {  /* BattleClass::BattleSceneDraw(battle, gfx): the 13 battlers' drawn positions (B98 battle 1) */
        uint64_t b = c->x[0];
        im_val_t v[13 * 5];
        int n = 0;
        for (int i = 0; i < 13; i++) {
            uint64_t o = b ? rd64(b + 0x1a8 + (uint64_t)i * 0x840 + 0x648) : 0;  /* BTLACT -> MtxObjCtrl */
            uint8_t *p = o ? (uint8_t *)(uintptr_t)o : NULL;
            /* drawn x / y (+0xb8 / +0xbc = current + hit shake, written once per tick); the flip and the hit-shake offset are guards:
             * a turn or a new random shake offset snaps the slot (the shake stays crisp) */
            v[n++] = (im_val_t){p ? p + 0xb8 : NULL, IM_F32, (uint8_t)i, 64};
            v[n++] = (im_val_t){p ? p + 0xbc : NULL, IM_F32, (uint8_t)i, 64};
            v[n++] = (im_val_t){p ? p + 0x40 : NULL, IM_GUARD, (uint8_t)i, 0};
            v[n++] = (im_val_t){p ? p + 0x34 : NULL, IM_GUARD, (uint8_t)i, 0};
            v[n++] = (im_val_t){p ? p + 0x38 : NULL, IM_GUARD, (uint8_t)i, 0};
        }
        interp_more_blend(IM_SRC_BATTLE, (uintptr_t)b, v, n);
        break;
    }
    case 0x3c5f60: {  /* FieldClass::DrawFade(field, gfx, int *fade): [0] on, [3] wipe kind (0 = plain fade), [5] counter, [6] duration */
        uint64_t p = c->x[2];
        if (p && rd32(p) != 0 && rd32(p + 12) == 0) interp_more_ratio((uintptr_t)p, (uint8_t *)(uintptr_t)(p + 20), (uint8_t *)(uintptr_t)(p + 24), 2);
        break;
    }
    case 0x387204: {  /* BattleClass::ScreenEffectDraw(gfx, .., ScreenEffect *se, ..): [0] flags (bit 1 on), [5] counter, [6] duration */
        uint64_t p = c->x[2];
        if (p && (rd32(p) >> 1 & 1)) interp_more_ratio((uintptr_t)p, (uint8_t *)(uintptr_t)(p + 20), (uint8_t *)(uintptr_t)(p + 24), 2);
        break;
    }
    case 0x3f69bc: {  /* MainScene::Paint: its scene and gfx, for a draw-only frame while the settings menu is open (game_redraw) */
        g_paint_scene = c->x[0];
        g_paint_gfx = c->x[1];
        if (!g_interp_log || !g_field || !g_player || ((uint32_t)rd32(g_field + 0xc18) >> 16) == 4) break;  /* (battle mode: the layer records are freed, see SceneDraw) */
        uint64_t p = g_player, lay = rd64(g_field + FIELD_LAYERS);
        char l[256] = "";
        if (lay)
            for (int i = 0; i < INTERP_NLAYER; i++) {
                size_t n = strlen(l);
                snprintf(l + n, sizeof l - n, " L%d(%d,%d s %d,%d)", i, rd32(lay + i * 0x30), rd32(lay + i * 0x30 + 4), rd32(lay + i * 0x30 + 0x28),
                         rd32(lay + i * 0x30 + 0x2c));
            }
        rt_log("interp: r%d f%d steps %d chara %#llx +34 %d +54 %d +58 %d [3] %d [4] %d layers%s\n", interp_core_render_count(), g_hook_frame,
               g_steps, (unsigned long long)(p - g_field), rd32(p + 0x34), rd32(p + 0x54), rd32(p + 0x58), rd32(p + 12), rd32(p + 16), l);
        break;
    }
    }
}

/* v0.5.0 (M, B98 battle 3): the battle intro (bg zoom 1.25 -> 1, bg alpha, white overlay over 10 ticks) from the blended counter. The
 * game computes all three from the int counter against a literal 10; these instruction hooks put the fractional value in. */
/* the intro counter +0x6df0 (0..10, +1 per tick), blended once per render at its first use */
static int intro(uint64_t b) { interp_more_note(IM_SRC_INTRO, (uintptr_t)b, (uint8_t *)(uintptr_t)(b + 0x6df0), 2); return 1; }

void rt_interp_pre(ctx_t *c, uint64_t addr) {
    if (!g_interp_smooth) return;
    uint64_t b;
    switch (addr) {
    case 0x386dcc:  /* DrawBtlBg: s0 = (float)(10 - ctr), x19 = battle */
        b = c->x[19];
        if (b && rd32(b + 0x6de8) == 1 && intro(b)) c->v[0].f[0] = 10.0f - interp_more_value(IM_SRC_INTRO);
        break;
    case 0x386e18: {  /* DrawBtlBg: w8 = ctr*128/10 (the bg alpha ramp 0x80 -> 0xff) */
        b = c->x[19];
        if (b && rd32(b + 0x6de8) == 1 && intro(b)) c->x[8] = (uint32_t)(int32_t)(interp_more_value(IM_SRC_INTRO) * 128.0f / 10.0f);
        break;
    }
    case 0x385054:  /* BattleSceneDraw: w1 = (10 - ctr) * 255 / 10, the white overlay alpha (then min 255, max 0); x20 = battle */
        b = c->x[20];
        if (b && rd32(b + 0x6de8) == 1 && intro(b)) c->x[1] = (uint32_t)(int32_t)((10.0f - interp_more_value(IM_SRC_INTRO)) * 255.0f / 10.0f);
        break;
    /* B107 (M, 12-16): FieldClass::Set3DMode 0x3b5774 (the world map's 3D camera; x21 = field + 0xdbb8) turns three ints into floats. They
     * are blended as ints (interp_more_field / the chara z), so they step 1 unit per logic step; the drawn camera takes the unrounded
     * blend instead. Hooks on the instruction after each scvtf. */
    case 0x3b57d4: {  /* s0 = (float)zoom (+0xfa14), then * 1/4096 */
        float v;
        if (interp_more_cam((void *)(uintptr_t)(c->x[21] + 0x1e5c), "zoom", &v)) c->v[0].f[0] = v;
        break;
    }
    case 0x3b580c: {  /* s1 = (float)tilt (+0xfa00), then * -0.75 + 90 */
        float v;
        if (interp_more_cam((void *)(uintptr_t)(c->x[21] + 0x1e48), "tilt", &v)) c->v[1].f[0] = v;
        break;
    }
    /* even walking (issue 30): the exact scroll and place of a chara, right after the game made floats of the ints */
    case 0x3bf22c: c->v[2].f[0] += interp_core_res_layer((int)(uint32_t)c->x[2], 1); break;   /* DrawMapChips: s2 = (float)scroll y, w2 the layer */
    case 0x3bf3fc: c->v[0].f[0] += interp_core_res_layer((int)(uint32_t)c->x[11], 0); break;  /* .. s0 = (float)scroll x, x11 the layer */
    case 0x3c038c: c->v[8].f[0] += interp_core_res_chara((const uint8_t *)(uintptr_t)c->x[2], 0); break;  /* DrawChara: s8 = (float)screen x, x2 the record */
    case 0x3c03b0: c->v[9].f[0] += interp_core_res_chara((const uint8_t *)(uintptr_t)c->x[2], 1); break;  /* .. s9 = (float)screen y */
    case 0x3c0484: c->v[0].f[0] += interp_core_res_mem((const uint8_t *)(uintptr_t)c->x[23] + 0x38); break;   /* .. the shadow: s0 = (float)y offset, taken off s9 */
    case 0x3c045c: c->v[10].f[0] -= interp_core_res_mem((const uint8_t *)(uintptr_t)c->x[23] + 0x14); break;  /* .. the 3D view: s10 = -(float)height; x23 the record */
    case 0x3b5814: {  /* s11 = (float)z of the look chara (x8 = field + look * 200; z at +0xc68 + 0x14 = +0xc7c): the camera height */
        float v;
        if (interp_more_cam((void *)(uintptr_t)(c->x[8] + 0xc7c), "z", &v)) c->v[11].f[0] = v;
        break;
    }
    }
}
