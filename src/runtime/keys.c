/* Keyboard and gamepad input for the field (M5 start). docs/NOTES.md "Keyboard and gamepad walking".
 *
 * Walking: the game walks the player from its touch slide pad (JobsMenuSlidePad, FieldClass+0xfbe0). Every field
 * tick FieldClass::MoveCharaControl asks CalcDir (0x419010) for a direction (1 up, 2 down, 4 left, 8 right) and a
 * magnitude, and CalcSubDir (0x4199bc) for the diagonal sector (10 down-right, 9 up-right, 5 up-left, 6 down-left);
 * the main direction walks, the other half of a diagonal is tried when the main one is blocked (corner slide).
 * MoveMainProcess turns the same answers into the held key bits App+0x2c. While a direction key or the stick is
 * held and no finger is on the pad, the generator's HOST_OVERRIDES entry answers both calls from here with the
 * same angle sectors the game uses, as if a finger were held at that angle: same code path, speed and feel as
 * touch. A finger on the pad always wins.
 *
 * Buttons (confirm, cancel, menus, the focus frame on touch-only screens) are padui.c; it calls keys_dir for the
 * directions.
 */
#include "runtime.h"

#include <math.h>
#include <string.h>

int g_pad_keys;

static uint32_t g_held[KEYS_SOURCES];  /* KEY_* bits held, per source */
static uint32_t g_stamp[16];           /* press order per KEY_* bit (index = bit number) */
static uint32_t g_clock;
static float g_sx, g_sy;               /* stick, -1..1, y down */
static int g_last_dir = -1, g_last_sub = -1;

/* Stick zones. The pad's magnitude only selects a zone in MoveCharaControl (no analog speed): below 0.05 nothing,
 * up to 0.075 nothing (but MoveMainProcess already sets the held key bit), up to 0.15 turn on the spot, above
 * walk. So the stick gives 0.1 (turn) from the dead zone to STICK_WALK and 1.0 (walk) above. */
static float g_deadzone = 0.25f;  /* owner 12-12: F1 Controls "Stick dead zone" (keys_set_deadzone), default 0.25 */
#define STICK_DEADZONE g_deadzone
void keys_set_deadzone(float d) { g_deadzone = d < 0.05f ? 0.05f : d > 0.55f ? 0.55f : d; }
float keys_deadzone(void) { return g_deadzone; }
#define STICK_WALK 0.6f

static int bitno(int key) { return __builtin_ctz((unsigned)key); }

static uint32_t held_all(void) {
    uint32_t h = 0;
    for (int i = 0; i < KEYS_SOURCES; i++) h |= g_held[i];
    return h;
}

static float stick_len(void) { return sqrtf(g_sx * g_sx + g_sy * g_sy); }

static void update_active(void) {
    g_pad_keys = held_all() != 0 || stick_len() >= STICK_DEADZONE;
    if (!g_pad_keys) g_last_dir = g_last_sub = -1;  /* log the next walk again */
}

void keys_dir(int src, int key, int down) {
    if (src < 0 || src >= KEYS_SOURCES) return;
    if (down) {
        if (!(held_all() & (uint32_t)key)) g_stamp[bitno(key)] = ++g_clock;
        g_held[src] |= (uint32_t)key;
    } else g_held[src] &= ~(uint32_t)key;
    update_active();
}

void keys_stick(float x, float y) {
    g_sx = x;
    g_sy = y;
    update_active();
}

void keys_release_all(void) {
    memset(g_held, 0, sizeof g_held);
    g_sx = g_sy = 0;
    update_active();
}

/* -> the walking vector in screen space (y down) and its magnitude; 0 = no direction input */
static int input_vector(float *vx, float *vy, float *mag) {
    uint32_t h = held_all();
    if (h) {
        /* per axis the newer of two opposite keys wins; with both axes held the newer key is the main
         * direction and the other the corner slide: 40 degrees off the main axis is inside the game's main
         * sector (+-45) and its diagonal sector (45 +-25) */
        int v = 0, hz = 0;
        if (h & KEY_UP) v = KEY_UP;
        if ((h & KEY_DOWN) && (!v || g_stamp[bitno(KEY_DOWN)] > g_stamp[bitno(KEY_UP)])) v = KEY_DOWN;
        if (h & KEY_LEFT) hz = KEY_LEFT;
        if ((h & KEY_RIGHT) && (!hz || g_stamp[bitno(KEY_RIGHT)] > g_stamp[bitno(KEY_LEFT)])) hz = KEY_RIGHT;
        float ux = hz == KEY_LEFT ? -1.0f : hz == KEY_RIGHT ? 1.0f : 0.0f;
        float uy = v == KEY_UP ? -1.0f : v == KEY_DOWN ? 1.0f : 0.0f;
        if (v && hz) {
            const float c = 0.76604444f, s = 0.64278761f;  /* cos, sin 40 degrees */
            if (g_stamp[bitno(v)] > g_stamp[bitno(hz)]) ux *= s, uy *= c;  /* vertical is main */
            else ux *= c, uy *= s;
        }
        *vx = ux; *vy = uy; *mag = 1.0f;
        return ux != 0 || uy != 0;
    }
    float l = stick_len();
    if (l < STICK_DEADZONE) return 0;
    *vx = g_sx / l;
    *vy = g_sy / l;
    *mag = l < STICK_WALK ? 0.1f : 1.0f;
    return 1;
}

/* The game's angle: Atan2ToDeg(dx, dy) = atan2f(dx, dy) in degrees (0 = down, 90 = right, 180 = up), rounded
 * up (fcvtps), +360 mod 360. Sectors from CalcDir / CalcSubDir. */
static int angle_of(float vx, float vy) {
    int a = (int)ceilf(atan2f(vx, vy) * 57.29578f);
    return (a + 360) % 360;
}
static int calc_dir(int a) {
    if (a >= 316 || a < 45) return KEY_DOWN;
    if (a < 135) return KEY_RIGHT;
    if (a < 225) return KEY_UP;
    return KEY_LEFT;
}
static int calc_sub(int a) {
    if (a >= 20 && a <= 70) return KEY_DOWN | KEY_RIGHT;   /* 10 */
    if (a >= 110 && a <= 160) return KEY_UP | KEY_RIGHT;   /* 9 */
    if (a >= 200 && a <= 250) return KEY_UP | KEY_LEFT;    /* 5 */
    if (a >= 290 && a <= 340) return KEY_DOWN | KEY_LEFT;  /* 6 */
    return 0;
}

static const char *dir_name(int d) {
    switch (d) {
    case KEY_UP: return "up"; case KEY_DOWN: return "down"; case KEY_LEFT: return "left"; case KEY_RIGHT: return "right";
    case KEY_DOWN | KEY_RIGHT: return "down-right"; case KEY_UP | KEY_RIGHT: return "up-right";
    case KEY_UP | KEY_LEFT: return "up-left"; case KEY_DOWN | KEY_LEFT: return "down-left";
    default: return "none";
    }
}
/* CalcDir code -> the key bit MoveMainProcess ORs into App+0x2c (0x20000 up, 0x80000 down, 0x10000 left, 0x40000 right) */
static uint32_t dir_keybit(int d) {
    switch (d) { case KEY_UP: return 0x20000; case KEY_DOWN: return 0x80000; case KEY_LEFT: return 0x10000; case KEY_RIGHT: return 0x40000; }
    return 0;
}

/* B36: the held key bit (one direction, dominant axis) for the current pad / keyboard input, 0 = none. padui ORs it into
 * App+0x2c while the field UI is suspended (FieldClass+0xe46c > 0), where MoveMainProcess does not write it. */
uint32_t keys_walk_keybit(void) {
    float vx, vy, mag;
    if (!input_vector(&vx, &vy, &mag)) return 0;
    return dir_keybit(calc_dir(angle_of(vx, vy)));
}

/* The answer for CalcDir / CalcSubDir while a key or the stick is held, shared by both engines (1.2.0 rt_pad_override below,
 * 1.1.3 src/v113/pad113.c). 0 = no direction input (run the game's own code); else *dir = CalcDir code, *sub = CalcSubDir code,
 * *mag = the magnitude CalcDir stores. frame = the caller's frame counter, for the log line only. */
int keys_answer(int frame, int *dir, int *sub, float *mag) {
    float vx, vy;
    if (!input_vector(&vx, &vy, mag)) return 0;
    int a = angle_of(vx, vy);
    *dir = calc_dir(a);
    *sub = calc_sub(a);
    if (*dir != g_last_dir || *sub != g_last_sub) {
        rt_log("keys: walk %s (CalcDir %d, key bit %#x, magnitude %.2f, angle %d)%s%s, frame %d\n", dir_name(*dir), *dir,
               dir_keybit(*dir), *mag, a, *sub ? ", corner slide " : "", *sub ? dir_name(*sub & ~*dir) : "", frame);
        g_last_dir = *dir;
        g_last_sub = *sub;
    }
    return 1;
}

#ifndef FFD_V113  /* the 1.2.0 generator's HOST_OVERRIDES entry (raw 64-bit guest pointers); 1.1.3 has its own hook */
int rt_pad_override(ctx_t *c, uint64_t off) {
    uint64_t pad = c->x[0];
    if (*(const uint8_t *)(uintptr_t)(pad + 0xf)) return 0;  /* a finger is on the pad: the game's own answer */
    int dir, sub;
    float mag;
    if (!keys_answer(g_hook_frame, &dir, &sub, &mag)) return 0;
    if (off == 0x419010) {  /* CalcDir(float *magnitude) */
        if (c->x[1]) memcpy((void *)(uintptr_t)c->x[1], &mag, 4);
        c->x[0] = (uint64_t)dir;
    } else c->x[0] = (uint64_t)sub;  /* CalcSubDir() */
    return 1;
}
#endif
