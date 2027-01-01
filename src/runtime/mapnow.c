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

int mapnow_script(void) { const uint64_t gc = game(); return !gc || field_sync_event(gc + 0x350d0) != 0; }
int mapnow_quiet(void) {  /* sync event: a script runs (a talk is one), or (-1) a battle begins: the scene is still the field, its event lists are gone */
    const uint64_t gc = game();
    return gc && rt_field_idle() && rt_field_shown() == 1 && field_sync_event(gc + 0x350d0) == 0;
}
int mapnow_get(mapnow_t *o) {
    memset(o, 0, sizeof *o);
    const uint64_t gc = game(), f = gc + 0x350d0;
    if (!mapnow_quiet()) return 0;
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
int mapnow_hero(int *picture, int *colour) {  /* the hero's +4: an entry of the 64 pictures the field has loaded, 12 bytes each at +0x9a78: picture, colour, how many use it (SetControlMember, GetCharaImageInfo) */
    const uint64_t gc = game(), f = gc + 0x350d0, hero = gc ? rd64(f + 0x9a68) : 0;
    const int i = hero ? rd32(hero + 4) : -1;
    if (i < 0 || i >= 64) return 0;
    *picture = rd32(f + 0x9a78 + 12u * (uint32_t)i); *colour = rd32(f + 0x9a7c + 12u * (uint32_t)i);
    return *picture >= 0 && *colour >= 0;
}
/* BattleClass = GameClass + 0x44d80: the monsters +0x6cec / +0x6cf0 (16 bytes: which, x, y, flags), background +0x7dc8 / +0x7dcc, song +0x7dd0, +0x7dd4 bit 2 = the map's goes on (InitBtl 0x383e2c reads them);
 * a monster's picture: SetBtlEnemy 0x39b1ac, a hero's: ReadBtlPlayerModel 0x39a6e8 */
int mapnow_battle(mapnow_battle_t *o) {
    const uint64_t gc = game(), f = gc + 0x350d0, bc = gc + 0x44d80;
    if (!gc || rd32(f + 0xc18) >> 16 != 4) return 0;
    if (rd32(gc + 0x175f8) != 3) return 2;
    if (!o) return 1;
    memset(o, 0, sizeof *o);
    o->scen = rd32(gc + 0x19fe0); o->map = rd32(f + 0xdc10);
    o->bg[0] = rd32(bc + 0x7dc8); o->bg[1] = rd32(bc + 0x7dcc); o->song = rd32(bc + 0x7dd4) & 4 ? -1 : rd32(bc + 0x7dd0);
    const uint64_t jobs = rd64(gc + 0x4ddd0), all = rd64(gc + 0x34398);
    const int party = rd32(gc + 0x21424);
    for (int i = 0; jobs && party >= 0 && party < 3 && i < 5; i++) {
        const int id = rd32(gc + 0x21428 + 32u * (uint32_t)party + 4u * (uint32_t)i);
        if (id < 0 || id >= 24) continue;
        const uint8_t *m = (const uint8_t *)(uintptr_t)(gc + 0x1a180 + 0x4c4u * (uint32_t)id), *job = (const uint8_t *)(uintptr_t)(jobs + 0x98u * m[0x34]);
        mapnow_model(m, job[0x11 + m[0x31]], o->hero[o->nhero++]);
    }
    for (int i = 0, n = rd32(bc + 0x6cec); all && i < n && i < 8; i++) {
        const int id = rd32(bc + 0x6cf0 + 16u * (uint32_t)i);
        if (id < 0 || id >= 645) continue;  /* (LoadMonsterData 0x3df604: so many) */
        const uint8_t *r = (const uint8_t *)(uintptr_t)(all + 0x50u * (uint32_t)id);
        int16_t pic;
        memcpy(&pic, r + 0x46, 2);
        const int covered = rd32(bc + 0x6cf0 + 16u * (uint32_t)i + 12) >> 1 & 1;  /* (it comes later: one picture for all of them) */
        o->mon[o->nmon][0] = covered ? 0x42 : pic; o->mon[o->nmon++][1] = covered ? 0 : (int8_t)r[0x48];
    }
    return 1;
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
const char *mapnow_text(int entry) {  /* the chapter's strings: GameClass + 0x25358, their number +0x10; two an entry, the text and who says it. (FieldClass::GetMessageData makes a copy each time) */
    const uint64_t gc = game(), list = gc ? rd64(gc + 0x25358) : 0, s = list && entry >= 0 && entry < rd32(gc + 0x25368) / 2 ? rd64(list + 16u * (uint64_t)entry) : 0;
    return s ? (const char *)(uintptr_t)s : "";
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
