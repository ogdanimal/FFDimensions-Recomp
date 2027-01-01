/* runtime/mapnow.h, the 1.1.3 side (1.2.0: mapnow.c). FieldClass = GameClass + 0x32c08: map +0xbf00, size +0xbf08 / +0xbf0c, layers +0xbf28, their records +0xbf2c
 * (0x1c bytes: byte 0 = it is there, +0x10 its tiles), view +0xa5c, the hero +0x8bc4, the chapter's bank +0xc35c, flags +0xc360 (type 0), +0xc370 (2), +0xc37c (1),
 * +0xc4fc (3); type 5 at GameClass + 0x191fc; the map's events: number +0xd2bc, their heads +0xd2c0 */
#include "g32.h"
#include "proto_game.h"
#include <string.h>
#include "../runtime/mapnow.h"
#include "../runtime/anyjob.h"
#include "../runtime/rewards.h"
#include "../runtime/runtime.h"

static gaddr game(void) { const gaddr app = gld32(IMG32(0x28c808)); return app ? gld32(app) : 0; }

int mapnow_script(void) { const gaddr gc = game(); return !gc || field113_sync_event(gc + 0x32c08u) != 0; }
int mapnow_quiet(void) {  /* 1.2.0: mapnow.c */
    const gaddr gc = game();
    return gc && rt_field_idle() && rt_field_shown() == 1 && field113_sync_event(gc + 0x32c08u) == 0;
}
int mapnow_get(mapnow_t *o) {
    memset(o, 0, sizeof *o);
    const gaddr gc = game(), f = gc + 0x32c08u;
    if (!mapnow_quiet()) return 0;
    const gaddr hero = gld32(f + 0x8bc4), rec = gld32(f + 0xbf2c);
    const int n = (int)gld32(f + 0xbf28);
    o->scen = (int)gld32(gc + 0x190c0); o->map = (int)gld32(f + 0xbf00); o->w = (int)gld32(f + 0xbf08); o->h = (int)gld32(f + 0xbf0c); o->view3d = gld32(f + 0xa5c) == 1;
    if (!hero || !rec || o->w < 1 || o->h < 1 || o->w > 1024 || o->h > 1024) return 0;
    o->x = (int)gld32(hero + 0xc); o->y = (int)gld32(hero + 0x10);
    for (int i = 0; i < n && i < 8; i++) {
        const gaddr at = gld8(rec + 0x1cu * (gaddr)i) ? gld32(rec + 0x1cu * (gaddr)i + 0x10) : 0;
        if (at) o->layer[i] = (const uint16_t *)G2H(at);
    }
    return 1;
}
int mapnow_where(int *scen, int *map) {
    const gaddr gc = game();
    if (gc) { *scen = (int)gld32(gc + 0x190c0); *map = (int)gld32(gc + 0x32c08u + 0xbf00u); }
    return gc != 0;
}
int mapnow_hero(int *picture, int *colour) {  /* 1.2.0: mapnow.c; the pictures at +0x8bcc */
    const gaddr gc = game(), f = gc + 0x32c08u, hero = gc ? gld32(f + 0x8bc4) : 0;
    const int i = hero ? (int)gld32(hero + 4) : -1;
    if (i < 0 || i >= 64) return 0;
    *picture = (int)gld32(f + 0x8bcc + 12u * (gaddr)i); *colour = (int)gld32(f + 0x8bd0 + 12u * (gaddr)i);
    return *picture >= 0 && *colour >= 0;
}
/* 1.2.0: mapnow.c. BattleClass = GameClass + 0x40518 (InitBtl 0x7ebec, SetBtlEnemy, ReadBtlPlayerModel 0x90e5c) */
int mapnow_battle(mapnow_battle_t *o) {
    const gaddr gc = game(), f = gc + 0x32c08u, bc = gc + 0x40518u;
    if (!gc || gld32(f + 0xb74) >> 16 != 4) return 0;
    if (gld32(gc + 0x166dc) != 3) return 2;
    if (!o) return 1;
    memset(o, 0, sizeof *o);
    o->scen = (int)gld32(gc + 0x190c0); o->map = (int)gld32(f + 0xbf00);
    o->bg[0] = (int)gld32(bc + 0x7370); o->bg[1] = (int)gld32(bc + 0x7374); o->song = gld32(bc + 0x737c) & 4 ? -1 : (int)gld32(bc + 0x7378);
    const gaddr jobs = gld32(gc + 0x4888c), all = gld32(gc + 0x31fe4);
    const uint32_t party = gld32(gc + 0x2049c);
    for (uint32_t i = 0; jobs && party < 3 && i < 5; i++) {
        const uint32_t id = gld32(gc + 0x204a0 + 32u * party + 4u * i);
        if (id >= 24) continue;
        const uint8_t *m = (const uint8_t *)G2H(gc + 0x19208 + 0x4c4u * id);
        mapnow_model(m, gld8(jobs + 0x8cu * m[0x34] + 9 + m[0x31]), o->hero[o->nhero++]);
    }
    for (uint32_t i = 0, n = gld32(bc + 0x6304); all && i < n && i < 8; i++) {
        const uint32_t id = gld32(bc + 0x6308 + 16u * i);
        if (id >= 645) continue;
        const gaddr r = all + 0x4cu * id;
        const int covered = gld32(bc + 0x6308 + 16u * i + 12) >> 1 & 1;
        o->mon[o->nmon][0] = covered ? 0x42 : (int16_t)(gld8(r + 0x42) | gld8(r + 0x43) << 8); o->mon[o->nmon++][1] = covered ? 0 : (int8_t)gld8(r + 0x44);
    }
    return 1;
}
int mapnow_lang(void) { const gaddr gc = game(); return gc ? (int)gld32(gc + 8) : -1; }
int mapnow_flag(void *u, int type, int bank, int id) {
    static const int size[6] = {128, 512, 96, 512, 32, 32};
    static const gaddr at[6] = {0xc360, 0xc37c, 0xc370, 0xc4fc, 0xc67c, 0};
    const gaddr gc = game(), f = gc + 0x32c08u;
    (void)u;
    if (!gc || type < 0 || type > 5 || id < 0 || id >= size[type]) return 0;
    if (bank < 0) bank = (int)gld32(f + 0xc35c);
    if (bank < 0 || bank > 5) return 0;
    const gaddr a = type == 5 ? gc + 0x191fc : f + at[type] + (type == 1 || type == 3 ? 0x40u : type == 4 ? 4u : 0u) * (gaddr)bank;
    return gld32(a + (gaddr)(id >> 5) * 4) >> (id & 31) & 1;
}
const char *mapnow_name(int id) {
    uint32_t a[2] = {game(), (uint32_t)id};
    const gaddr s = a[0] && id > 0 ? (gaddr)g32_call(g32_current(), IMG32(0xc6c71), 2, a) : 0;  /* GameClass::GetMapName */
    return s ? (const char *)G2H(s) : "";
}
const char *mapnow_text(int entry) {  /* 1.2.0: mapnow.c. GameClass + 0x243c4, their number +8 */
    const gaddr gc = game(), list = gc ? gld32(gc + 0x243c4) : 0, s = list && entry >= 0 && entry < (int)gld32(gc + 0x243cc) / 2 ? gld32(list + 8u * (gaddr)entry) : 0;
    return s ? (const char *)G2H(s) : "";
}
int mapnow_seen(int event, int *x, int *y) {  /* the figures: +0xbc4, else as 1.2.0 */
    const gaddr gc = game();
    for (int i = 0; gc && i < 64; i++) {
        const gaddr c = gc + 0x32c08u + 0xbc4u + 200u * (gaddr)i;
        if ((int)gld32(c) == event) { *x = (int)gld32(c + 0xc); *y = (int)gld32(c + 0x10); return gld32(c + 0x48) >> 14 & 1; }
    }
    return -1;
}
int mapnow_there(int event) {
    const gaddr gc = game(), f = gc + 0x32c08u, heads = gc ? gld32(f + 0xd2c0) : 0;
    for (int i = 0, n = heads ? (int)gld32(f + 0xd2bc) : 0; i < n && i < 256; i++) {
        const gaddr hd = gld32(heads + (gaddr)i * 4);
        if (!hd || (gld8(hd) << 8 | gld8(hd + 1)) != event) continue;
        uint32_t a[2] = {f, hd};
        return (uint32_t)g32_call(g32_current(), IMG32(0xb6155), 2, a) != 0;  /* (r0 only: above it comes r1, never 0 here) */  /* FieldClass::CheckEventAppear(char *) */
    }
    return -1;
}
