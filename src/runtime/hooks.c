/* Debug hooks: the generator emits `if (g_hook_on) rt_hook(c, off)` at the entry of the functions in its
 * DEBUG_HOOKS set. FFD_HOOKS=1 turns them on; they log to stderr with a "[hook]" prefix.
 * Layouts are from docs/decomp/EVENTS.md (event frame ints [5] event index, [6] line; FieldClass+0xf3e0
 * event headers, +0xf3e8 line counts, +0xf3f0 line pointers; a line points at its opcode byte, the length
 * byte sits just before it). */
#include "runtime.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int g_hook_on;      /* hooks called at all (FFD_HOOKS, or a test script waiting for a tag) */
int g_hook_log;     /* FFD_HOOKS: log them */
int g_hook_frame;  /* host frame number, set by the host loop */
void (*g_hook_mark)(const char *tag);  /* tags for test scripts: map<id>, op<hh>, name */

static void mark(const char *fmt, int v) {
    if (!g_hook_mark) return;
    char t[32];
    snprintf(t, sizeof t, fmt, v);
    g_hook_mark(t);
}
static uint8_t seen[1024][256];  /* times each (event, line) was logged since the last LoadMap */

static const char *op_name(int op) {
    switch (op) {
    case 0x00: return "MESSAGE"; case 0x01: return "SENTENCE"; case 0x02: return "MAP_NAME";
    case 0x03: return "VARIABLE"; case 0x04: return "FLAG"; case 0x06: return "TIMER";
    case 0x07: return "MONEY_ADD"; case 0x08: return "ITEM_ADD"; case 0x09: return "EQUIP";
    case 0x0b: return "JOB_CHANGE"; case 0x0d: return "ABILITY"; case 0x0e: return "MAGIC";
    case 0x10: return "MEMBER_HP"; case 0x11: return "MEMBER_MP"; case 0x12: return "MEMBER_CONDITION";
    case 0x13: return "RECOVER"; case 0x14: return "ENTRY_SET"; case 0x16: return "PARTY_EDIT";
    case 0x17: return "PARTY_SET"; case 0x18: return "MEMBER_ENTRY"; case 0x1a: return "MEMBER_ANIME_CHANGE";
    case 0x1b: return "LOOK_CHARA_CHANGE"; case 0x1f: return "CHARA_SPEED"; case 0x20: return "CHARA_POSITION";
    case 0x21: return "CHARA_VISIBLE"; case 0x22: return "CHARA_OFFSET_X"; case 0x23: return "CHARA_OFFSET_Y";
    case 0x24: return "CHARA_HIT"; case 0x25: return "EFFECT"; case 0x26: return "EFFECT_STOP";
    case 0x27: return "PALETTE"; case 0x28: return "PALETTE_STOP"; case 0x29: return "PALETTE_SET";
    case 0x2a: return "FADE"; case 0x2b: return "FLASH"; case 0x2c: return "SHAKE"; case 0x2e: return "MAP_SCROLL";
    case 0x2f: return "MAP_WRITE"; case 0x30: return "EXTRA_OBJ"; case 0x31: return "WINDOW_CLOSE";
    case 0x32: return "WAIT"; case 0x34: return "BGM_FADE"; case 0x35: return "BGM_PLAY"; case 0x36: return "SE_PLAY";
    case 0x37: return "BGM_STOP"; case 0x38: return "SE_STOP"; case 0x39: return "ENCOUNT_BGM_CHANGE";
    case 0x3a: return "ENCOUNT_RATIO_CHANGE"; case 0x3b: return "YES_NO"; case 0x3c: return "DIVERGE";
    case 0x3d: return "IF"; case 0x3f: return "GOTO"; case 0x40: return "GOTO_RANDOM"; case 0x41: return "MAP_CHANGE";
    case 0x42: return "VIEW_MODE_CHANGE"; case 0x43: return "OBLIQUE"; case 0x4f: return "SHOP";
    case 0x50: return "ENCOUNT"; case 0x51: return "SAVE"; case 0x52: return "WEB_CONNECT"; case 0x53: return "CERTIFY";
    case 0x54: return "QUIT_TITLE"; case 0x55: return "GAME_CLEAR"; case 0x56: return "COMMENT"; case 0x57: return "EXIT";
    case 0x5a: return "EVENT_ANIME_CHANGE"; case 0x5e: return "TELEPORT"; case 0x61: return "DOWNLOAD";
    case 0x64: return "MAP_FLAGS_CHANGE"; case 0x65: return "IF_END"; case 0x66: return "CALL"; case 0x67: return "KEY_INPUT";
    case 0x68: return "CHARA_ACTION"; case 0x69: return "CHARA_ACTION_WAIT"; case 0x6a: return "LABEL";
    case 0x6b: return "VARIABLE_SET_LIST"; case 0x6c: return "NAME_INPUT"; case 0x6d: return "JOB_CONTROL";
    case 0x6e: return "FOG_CONTROL"; case 0x6f: return "PARTY_MERGE"; case 0x70: return "MENU_FLAGS_CONTROL";
    case 0x71: return "PARTY_INFO_SWAP"; case 0x72: return "MAP_ZOOM"; case 0x73: return "MEMBER_JOB_POINT";
    case 0x74: return "ENCOUNT_EFFECT"; case 0x75: return "JINGLE_PLAY"; case 0x76: return "HELP";
    case 0x77: return "SOUND_WAIT"; case 0x78: return "MESSAGE_WAIT"; case 0x79: return "MEMBER_NAME_CHANGE";
    case 0x7a: return "CHARA_PARAM_CHANGE"; case 0x7b: return "PARTY_MEMORY_PARAM"; case 0x7c: return "MEMBER_LEVEL";
    case 0x96: return "SCREEN_FILTER"; case 0xa0: return "SYSTEM_BUTTON_SET"; case 0xa1: return "SYSTEM_BUTTON_ERASE";
    case 0xaa: return "VIEW_WORLD_MAP"; case 0xab: return "EQUIP_DISABLE_FLAG_SET";
    default: return "?";
    }
}

static uint8_t rd8(uint64_t a) { return *(const uint8_t *)(uintptr_t)a; }
static int32_t rd32(uint64_t a) { int32_t v; memcpy(&v, (const void *)(uintptr_t)a, 4); return v; }
static uint64_t rd64(uint64_t a) { uint64_t v; memcpy(&v, (const void *)(uintptr_t)a, 8); return v; }

static void move_event_script(ctx_t *c) {
    /* FFD_HOOKS=1 logs each (event, line) twice per map load (parallel events loop every tick); =all logs all */
    static int all = -1;
    if (all < 0) all = getenv("FFD_HOOKS") && !strcmp(getenv("FFD_HOOKS"), "all");
    uint64_t field = c->x[0], frame = c->x[1];
    int idx = rd32(frame + 5 * 4), line = rd32(frame + 6 * 4);
    int nlines = rd32(rd64(field + 0xf3e8) + (uint64_t)idx * 4);
    int nmap = rd32(field + 0xf3d8);
    uint64_t hdr = rd64(rd64(field + 0xf3e0) + (uint64_t)idx * 8);
    int id = rd8(hdr) << 8 | rd8(hdr + 1);
    if (line >= nlines) {
        if (!g_hook_log || !all) return;
        fprintf(stderr, "[hook] f%d event %s%d id %d line %d: end\n", g_hook_frame, idx >= nmap ? "c" : "", idx, id, line);
        return;
    }
    uint64_t lines = rd64(rd64(field + 0xf3f0) + (uint64_t)idx * 8);
    uint64_t lp = rd64(lines + (uint64_t)line * 8);
    mark("op%02x", rd8(lp));
    if (!g_hook_log || (!all && idx < 1024 && line < 256 && seen[idx][line]++ >= 2)) return;
    /* lines are packed one after another without their length byte: the next line's start gives the length */
    int64_t d = line + 1 < nlines ? (int64_t)(rd64(lines + (uint64_t)(line + 1) * 8) - lp) : 0;
    int len = d > 0 && d < 64 ? (int)d : 12, op = rd8(lp);
    char hex[3 * 24 + 1] = "";
    for (int i = 1; i < len && i < 24; i++) snprintf(hex + 3 * (i - 1), 4, " %02x", rd8(lp + (uint64_t)i));
    fprintf(stderr, "[hook] f%d event %s%d id %d boot %d line %d/%d op %02x %s:%s\n", g_hook_frame, idx >= nmap ? "c" : "",
            idx, id, rd8(hdr + 8), line, nlines, op, op_name(op), hex);
}

/* JobsMenuSlidePad (0xc0 bytes; FieldClass+0xfbe0): +0xf item pressed, +0xa2 pad shown, +0xa3 finger tracking,
 * +0x68 finger position, +0xac pad centre (640x384 space). CalcDir runs every field tick; log only changes. */
static void slide_pad(ctx_t *c) {
    static int on = -1;
    static char last[128];
    if (on < 0) on = getenv("FFD_HOOKS") && (!strcmp(getenv("FFD_HOOKS"), "pad") || !strcmp(getenv("FFD_HOOKS"), "all"));
    if (!on) return;
    uint64_t p = c->x[0];
    float f[4];
    memcpy(f, (const void *)(uintptr_t)(p + 0x68), 8);
    memcpy(f + 2, (const void *)(uintptr_t)(p + 0xac), 8);
    char s[128];
    snprintf(s, sizeof s, "pressed %d shown %d tracking %d finger (%.0f, %.0f) centre (%.0f, %.0f)", rd8(p + 0xf), rd8(p + 0xa2),
             rd8(p + 0xa3), f[0], f[1], f[2], f[3]);
    if (strcmp(s, last)) { fprintf(stderr, "[hook] f%d slidepad %s\n", g_hook_frame, s); strcpy(last, s); }
}

/* FieldClass::MoveCharaControl(chara): the controlled character's ints [2] layer, [3] x, [4] y, [6] facing
 * (index into MoveDirToMoves; MoveCharaActiveHit). Logs each change of position. */
int g_player_pos[3] = {-1, -1, -1};  /* for the script's --goto (game.c) */
int g_map_loads;                     /* LoadMap count: a --goto ends on a map change */

static void player_pos(ctx_t *c) {
    static int on = -1, last[4] = {-1, -1, -1, -1};
    uint64_t p = c->x[1];
    int now[4] = {rd32(p + 8), rd32(p + 12), rd32(p + 16), rd32(p + 24)};
    memcpy(g_player_pos, now, sizeof g_player_pos);
    if (on < 0) on = getenv("FFD_HOOKS") && (!strcmp(getenv("FFD_HOOKS"), "pad") || !strcmp(getenv("FFD_HOOKS"), "all"));
    if (!on) return;
    if (memcmp(now, last, sizeof now)) {
        fprintf(stderr, "[hook] f%d player layer %d at (%d, %d) facing %d\n", g_hook_frame, now[0], now[1], now[2], now[3]);
        memcpy(last, now, sizeof now);
    }
}

void rt_hook(ctx_t *c, uint64_t off) {
    switch (off) {
    case 0x3d2608: move_event_script(c); break;
    case 0x419010: slide_pad(c); break;
    case 0x3b780c: player_pos(c); break;
    case 0x3b1bd4:
        memset(seen, 0, sizeof seen);
        g_map_loads++;
        mark("map%d", (int)c->x[1]);
        if (g_hook_log) {
            extern uint64_t g_rand_calls;
            fprintf(stderr, "[hook] f%d LoadMap(%d, %d, %d, %d, %d, %d) rand %llu\n", g_hook_frame, (int)c->x[1], (int)c->x[2],
                    (int)c->x[3], (int)c->x[4], (int)c->x[5], (int)(c->x[6] & 0xff), (unsigned long long)g_rand_calls);
        }
        break;
    case 0x3afde4:
        if (g_hook_log) fprintf(stderr, "[hook] f%d SetMapChange(%d, %d, %d, %d, %d, %d, %d, %d)\n", g_hook_frame, (int)c->x[1],
                (int)c->x[2], (int)c->x[3], (int)c->x[4], (int)c->x[5], (int)c->x[6], (int)(c->x[7] & 0xff),
                (int)rd8(c->sp));
        break;
    case 0x3be0d0:
        mark("name", 0);
        if (g_hook_log) fprintf(stderr, "[hook] f%d SetMenuNameInput(title %d, default %d, member %d, flag %d)\n", g_hook_frame,
                (int)c->x[1], (int)c->x[2], (int)c->x[3], (int)c->x[4]);
        break;
    default: if (g_hook_log) fprintf(stderr, "[hook] f%d +%#llx\n", g_hook_frame, (unsigned long long)off); break;
    }
}
