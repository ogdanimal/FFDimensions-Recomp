/* Motion smoothing (60 fps), the 1.2.0 engine side: docs/decomp/ENHANCE.md section 3, approach A. Worker W, 12-11.
 * The blend itself (snapshots, lerp, snap rules, restore) is src/runtime/interp_core.c, shared with 1.1.3 (src/v113/interp113.c).
 * Step 1 (FFD_INTERP_LOG=1, commit 83ee146): the player chara x / y (ints +0x54 / +0x58 of the FieldClass+0xc68 records, map units)
 * and the layer scroll (*(FieldClass+0xdba8), 0x30-byte records) change only on renders where App::run stepped, by 6..7 per tick.
 * Hooks (generator INTERP_HOOKS, entry, observe): render entry, App::run, MoveCharaControl (log), LoadMap, SceneDraw, MainScene::Paint
 * (log). They always run (g_interp_on = 1) so the motion_smoothing setting can change live; with it off they only read memory. */
#include "win32.h"
#include "runtime.h"
#include "interp_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int g_interp_on;  /* the INTERP_HOOKS run */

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
        interp_core_scene_draw((uintptr_t)f, (uint8_t *)(uintptr_t)(f + FIELD_CHARA), (uint8_t *)(uintptr_t)rd64(f + FIELD_LAYERS));
        break;
    }
    case 0x3f69bc: {  /* MainScene::Paint */
        if (!g_interp_log || !g_field || !g_player) break;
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
