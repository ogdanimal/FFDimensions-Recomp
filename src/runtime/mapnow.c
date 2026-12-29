/* mapnow.h, the 1.2.0 side. FieldClass = GameClass + 0x350d0: map +0xdc10, size +0xdc18 / +0xdc1c, layers +0xdc38, their records +0xdc40 (0x28 bytes: byte 0 = it is
 * there, +0x10 its tiles), view +0xaf0 (1 = 3D), the hero +0x9a68 (cell +0xc / +0x10), the chapter's bank +0xe474, flags +0xe478 (type 0), +0xe488 (2), +0xe494 (1) and
 * +0xe614 (3) with 0x40 bytes a bank; type 5 at GameClass + 0x1a174; the map's events: number +0xf3d8, their heads +0xf3e0 (docs/decomp/EVENTS.md) */
#include "mapnow.h"
#include <string.h>
#include "ffd_rt.h"
#include "anyjob.h"
#include "rewards.h"
#include "runtime.h"

static int rd32(uint64_t a) { int v; memcpy(&v, (void *)(uintptr_t)a, 4); return v; }
static uint64_t rd64(uint64_t a) { uint64_t v; memcpy(&v, (void *)(uintptr_t)a, 8); return v; }
static uint64_t game(void) { const uint64_t app = rd64(IMG(0x465268)); return app ? rd64(app) : 0; }

int mapnow_get(mapnow_t *o) {
    memset(o, 0, sizeof *o);
    const uint64_t gc = game(), f = gc + 0x350d0;
    if (!gc || !rt_field_idle() || rt_field_shown() != 1 || field_sync_event(f) != 0) return 0;  /* a script runs, or (-1) a battle begins: the scene is still the field, its event lists are gone */
    const uint64_t hero = rd64(f + 0x9a68), rec = rd64(f + 0xdc40);
    const int n = rd32(f + 0xdc38);
    o->scen = rd32(gc + 0x19fe0); o->map = rd32(f + 0xdc10); o->w = rd32(f + 0xdc18); o->h = rd32(f + 0xdc1c); o->view3d = rd32(f + 0xaf0) == 1;
    if (!hero || !rec || o->w < 1 || o->h < 1 || o->w > 1024 || o->h > 1024) return 0;
    o->x = rd32(hero + 0xc); o->y = rd32(hero + 0x10);
    for (int i = 0; i < n && i < 8; i++) if (*(const uint8_t *)(uintptr_t)(rec + 0x28u * (uint64_t)i)) o->layer[i] = (const uint16_t *)(uintptr_t)rd64(rec + 0x28u * (uint64_t)i + 0x10);
    return 1;
}
int mapnow_where(int *scen, int *map) {
    const uint64_t gc = game();
    if (gc) { *scen = rd32(gc + 0x19fe0); *map = rd32(gc + 0x350d0 + 0xdc10); }
    return gc != 0;
}
int mapnow_lang(void) { const uint64_t gc = game(); return gc ? rd32(gc + 0xc) : -1; }  /* SetJigenLanguageType */
int mapnow_flag(void *u, int type, int bank, int id) {
    static const int size[6] = {128, 512, 96, 512, 32, 32};
    static const uint32_t at[6] = {0xe478, 0xe494, 0xe488, 0xe614, 0xe794, 0};
    const uint64_t gc = game(), f = gc + 0x350d0;
    (void)u;
    if (!gc || type < 0 || type > 5 || id < 0 || id >= size[type]) return 0;
    if (bank < 0) bank = rd32(f + 0xe474);
    if (bank < 0 || bank > 5) return 0;
    const uint64_t a = type == 5 ? gc + 0x1a174 : f + at[type] + (type == 1 || type == 3 ? 0x40u : type == 4 ? 4u : 0u) * (uint32_t)bank;
    return (uint32_t)rd32(a + (uint32_t)(id >> 5) * 4) >> (id & 31) & 1;
}
const char *mapnow_name(int id) {
    uint64_t a[2] = {game(), (uint64_t)(uint32_t)id};
    const char *s = a[0] && id > 0 ? (const char *)(uintptr_t)guest_call(ctx_current(), IMG(0x3e7b1c), 2, a) : NULL;  /* GameClass::GetMapName */
    return s ? s : "";
}
int mapnow_seen(int event, int *x, int *y) {  /* the game's 64 figures: 200 bytes each at +0xc68: the event's id at +0, flags at +0x48 (0x4000 = shown: SetCharaAppear, SetCharaHide) */
    const uint64_t gc = game();
    for (int i = 0; gc && i < 64; i++) {
        const uint64_t c = gc + 0x350d0 + 0xc68 + 200u * (uint32_t)i;
        if (rd32(c) == event) { *x = rd32(c + 0xc); *y = rd32(c + 0x10); return rd32(c + 0x48) >> 14 & 1; }
    }
    return -1;
}
int mapnow_there(int event) {
    const uint64_t gc = game(), f = gc + 0x350d0, heads = gc ? rd64(f + 0xf3e0) : 0;
    for (int i = 0, n = heads ? rd32(f + 0xf3d8) : 0; i < n && i < 256; i++) {
        const uint64_t hd = rd64(heads + (uint64_t)i * 8);
        const uint8_t *p = (const uint8_t *)(uintptr_t)hd;
        if (!p || (p[0] << 8 | p[1]) != event) continue;
        uint64_t a[2] = {f, hd};
        return (guest_call(ctx_current(), IMG(0x3d07e8), 2, a) & 1) != 0;  /* FieldClass::CheckEventAppear(char *) */
    }
    return -1;
}
