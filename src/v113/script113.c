/* 1.1.3 test shortcuts (hook port P2, docs/V113-PROTO.md): the 1.2.0 headless --map / --battle / --flag / --var / --mode
 * options as direct guest calls from the host between frames (the same calls src/host/game.c makes), plus the window host's
 * focus pause (proto_suspend / proto_resume in proto_game.c). Bases verified at runtime (V113-OFFSETS.md): FieldClass = GameClass+0x32c08,
 * BattleClass = GameClass+0x40518. Function addresses: docs/decomp/v113-hookmap.tsv (1.1.3 vaddr, Thumb bit set). TEST ONLY. */
#include "g32.h"
#include "proto_game.h"
#include "testhooks.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FIELD_OFF  0x32c08u
#define BATTLE_OFF 0x40518u
#define SCENARIO_OFF 0x3ef54u  /* var5[3], the scenario the next map load uses (1.2.0 GameClass+0x43534; V113-OFFSETS.md) */
#define F_SET_MAP_CHANGE_LOAD 0xa1e63u  /* FieldClass::SetMapChangeLoad(int mapId, int, int x, int y, int dir) */
#define F_SET_MAP_CHANGE   0xa0cd1u  /* FieldClass::SetMapChange(int, int mapId, int, int x, int y, int dir, bool, bool) */
#define F_SET_NEXT_MODE    0xa1ee7u  /* FieldClass::SetNextMode(int) */
#define F_SET_NAME_INPUT   0xa9a6du  /* FieldClass::SetMenuNameInput(int description, int default, int member, int flag) */
#define F_SET_FLAG         0xb3609u  /* FieldClass::SetFlag(int type, int index, bool) */
#define F_SET_VARIABLE     0xb3841u  /* FieldClass::SetVariable(int type, int index, int value) */
#define F_INIT_DROP        0x92729u  /* BattleClass::InitDropData() */
#define F_INIT_APPEAR      0x7de2du  /* BattleClass::InitAppearEnemy() */
#define F_LOAD_FORMATION   0x9d4e9u  /* BattleClass::LoadFormation(int) */

int g_force_back_from = -1;  /* --force-back FRAME (test only, hooks113.c): the next battle start from FRAME is a back attack */

enum { EV_MAP, EV_BATTLE, EV_FLAG, EV_VAR, EV_MODE, EV_NAME, EV_BPOKE, EV_FPOKE };
typedef struct { int kind, frame, v[5]; } ev_t;
#if FFD_TEST_HOOKS
#define MAX_EV 1024  /* long test runs: hundreds of map changes in one start */
#else
#define MAX_EV 32
#endif
static ev_t g_ev[MAX_EV];
static int g_nev;

static gaddr game_class(void) {  /* *(*g_myApplet), g_myApplet at 1.1.3 vaddr 0x28c808 */
    gaddr app = gld32(IMG32(0x28c808));
    return app ? gld32(app) : 0;
}

int script113_option(const char *opt, const char *val) {
    ev_t e = {0};
    int n;
    if (!strcmp(opt, "--map")) {  /* N:id[:x:y:dir[:scenario]]; the player lands at the map's entrance, not at x,y (docs/SAVEEDIT.md) */
        e.kind = EV_MAP;
        e.v[3] = 0;
        e.v[4] = -1;
        n = sscanf(val, "%d:%d:%d:%d:%d:%d", &e.frame, &e.v[0], &e.v[1], &e.v[2], &e.v[3], &e.v[4]);
        if (n < 2) { fprintf(stderr, "--map N:id[:x:y:dir[:scenario]]\n"); exit(2); }
    } else if (!strcmp(opt, "--battle")) {  /* N:formation */
        e.kind = EV_BATTLE;
        if (sscanf(val, "%d:%d", &e.frame, &e.v[0]) != 2) { fprintf(stderr, "--battle N:formation\n"); exit(2); }
    } else if (!strcmp(opt, "--force-back")) {  /* FRAME */
        g_force_back_from = atoi(val);
        return 1;
    } else if (!strcmp(opt, "--flag") || !strcmp(opt, "--var")) {  /* N:type:index:value */
        e.kind = opt[2] == 'f' ? EV_FLAG : EV_VAR;
        if (sscanf(val, "%d:%d:%d:%d", &e.frame, &e.v[0], &e.v[1], &e.v[2]) != 4) { fprintf(stderr, "%s N:type:index:value\n", opt); exit(2); }
    } else if (!strcmp(opt, "--fpoke")) {  /* N:offset:size:value = TEST: the same into the FieldClass object (GameClass+FIELD_OFF), as 1.2.0's */
        e.kind = EV_FPOKE;
        if (sscanf(val, "%d:%i:%i:%i", &e.frame, &e.v[0], &e.v[1], &e.v[2]) != 4) { fprintf(stderr, "--fpoke N:offset:size:value\n"); exit(2); }
    } else if (!strcmp(opt, "--bpoke")) {  /* N:offset:size:value = TEST (Fable 2.2): write 1/2/4 bytes into the BattleClass object (GameClass+BATTLE_OFF) */
        e.kind = EV_BPOKE;
        if (sscanf(val, "%d:%i:%i:%i", &e.frame, &e.v[0], &e.v[1], &e.v[2]) != 4) { fprintf(stderr, "--bpoke N:offset:size:value\n"); exit(2); }
    } else if (!strcmp(opt, "--name-entry")) {  /* N:member[:description:default] = the event's NAME_INPUT, as 1.2.0's */
        e.kind = EV_NAME;
        e.v[1] = 60; e.v[2] = 20;
        if (sscanf(val, "%d:%d:%d:%d", &e.frame, &e.v[0], &e.v[1], &e.v[2]) < 2) { fprintf(stderr, "--name-entry N:member[:text:default]\n"); exit(2); }
    } else if (!strcmp(opt, "--mode")) {  /* N:mode = FieldClass::SetNextMode(mode) */
        e.kind = EV_MODE;
        if (sscanf(val, "%d:%i", &e.frame, &e.v[0]) != 2) { fprintf(stderr, "--mode N:mode\n"); exit(2); }
    } else
        return 0;
    if (g_nev == MAX_EV) { fprintf(stderr, "too many script events\n"); exit(2); }
    g_ev[g_nev++] = e;
    return 1;
}

static void call(uint32_t fn, int n, const uint32_t *a) { proto_call(IMG32(fn), n, a); }

void script113_frame(int f) {  /* before render f */
    for (int k = 0; k < g_nev; k++) {
        ev_t *e = &g_ev[k];
        if (e->frame != f) continue;
        gaddr gc = game_class();
        if (!gc) { g32_log("script: frame %d: no GameClass yet, event skipped\n", f); continue; }
        uint32_t fld = gc + FIELD_OFF, btl = gc + BATTLE_OFF;
        switch (e->kind) {
        case EV_MAP: {
            if (e->v[4] >= 0) {  /* scenario switch (TRIGGERS.md B21.4 B): var5[3] = N, then SetMapChangeLoad (type 1) */
                gst32(gc + SCENARIO_OFF, (uint32_t)e->v[4]);
                uint32_t l[6] = {fld, (uint32_t)e->v[0], (uint32_t)-1, (uint32_t)e->v[1], (uint32_t)e->v[2], (uint32_t)e->v[3]};
                g32_log("script: scenario %d, SetMapChangeLoad(map %d, %d, %d, dir %d) at frame %d\n", e->v[4], e->v[0], e->v[1], e->v[2], e->v[3], f);
                call(F_SET_MAP_CHANGE_LOAD, 6, l);
                break;
            }
            /* SetMapChange(field, 0, mapId, -1, x, y, dir, false, false) */
            uint32_t a[9] = {fld, 0, (uint32_t)e->v[0], (uint32_t)-1, (uint32_t)e->v[1], (uint32_t)e->v[2], (uint32_t)e->v[3], 0, 0};
            g32_log("script: SetMapChange(map %d, %d, %d, dir %d) at frame %d\n", e->v[0], e->v[1], e->v[2], e->v[3], f);
            call(F_SET_MAP_CHANGE, 9, a);
            break;
        }
        case EV_BATTLE: {  /* InitDropData, InitAppearEnemy, LoadFormation(formation), SetNextMode(0x40000) */
            int md = (int)gld32(gc + 0x166dc) == 3 ? (int)(gld32(fld + 0xb74) >> 16) : -1;  /* only while the field runs (1.2.0: src/host/game.c) */
            if (md != 2) { g32_log("script: battle %d at frame %d ignored (field mode %d)\n", e->v[0], f, md); break; }
            uint32_t b[2] = {btl, (uint32_t)e->v[0]};
            call(F_INIT_DROP, 1, b);
            call(F_INIT_APPEAR, 1, b);
            call(F_LOAD_FORMATION, 2, b);
            uint32_t m[2] = {fld, 0x40000};
            g32_log("script: battle formation %d (SetNextMode(0x40000)) at frame %d\n", e->v[0], f);
            call(F_SET_NEXT_MODE, 2, m);
            break;
        }
        case EV_FLAG:
        case EV_VAR: {
            uint32_t a[4] = {fld, (uint32_t)e->v[0], (uint32_t)e->v[1], (uint32_t)e->v[2]};
            g32_log("script: %s[%d][%d] = %d at frame %d\n", e->kind == EV_VAR ? "var" : "flag", e->v[0], e->v[1], e->v[2], f);
            call(e->kind == EV_VAR ? F_SET_VARIABLE : F_SET_FLAG, 4, a);
            break;
        }
        case EV_BPOKE: case EV_FPOKE: {
            uint32_t a = (e->kind == EV_FPOKE ? fld : btl) + (uint32_t)e->v[0];
            if (e->v[1] == 1) gst8(a, (uint8_t)e->v[2]); else if (e->v[1] == 2) gst16(a, (uint16_t)e->v[2]); else gst32(a, (uint32_t)e->v[2]);
            g32_log("script: %s+%#x (%d) = %#x at frame %d\n", e->kind == EV_FPOKE ? "field" : "battle", e->v[0], e->v[1], (unsigned)e->v[2], f);
            break;
        }
        case EV_NAME: {
            uint32_t a[5] = {fld, (uint32_t)e->v[1], (uint32_t)e->v[2], (uint32_t)e->v[0], 0}, m[2] = {fld, 0x30003};
            g32_log("script: name entry, member %d at frame %d\n", e->v[0], f);
            call(F_SET_NAME_INPUT, 5, a);
            call(F_SET_NEXT_MODE, 2, m);
            break;
        }
        case EV_MODE: {
            uint32_t a[2] = {fld, (uint32_t)e->v[0]};
            g32_log("script: SetNextMode(%#x) at frame %d\n", e->v[0], f);
            call(F_SET_NEXT_MODE, 2, a);
            break;
        }
        }
    }
}

