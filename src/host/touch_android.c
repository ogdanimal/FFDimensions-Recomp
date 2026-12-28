/* touch_android.c: the native half of the on-screen gamepad (v0.1.2, owner; docs/TOUCH-CONTROLS.md).
 *
 * The overlay (android/.../recomp/touch/) was written by epic-ship-it (https://github.com/epic-ship-it) for Goemon64Recomp-Android,
 * ogdanimal/Goemon64Recomp-Android#25, and ported here from Hybrid Heaven: Recompiled. Its Java side draws and hit-tests the pad and
 * sends the RESULT here: a virtual gamepad state (an SDL button mask and the axes) on every change.
 *
 * FFD port: instead of a state that the input poll merges (the N64 recomps' controller_button_state), each change becomes SDL gamepad
 * events, pushed into SDL's queue (SDL_PushEvent is thread-safe; this runs on Android's UI thread). Both engines' window hosts
 * (main_sdl.c, and src/v113/main_win.c in libffd113.so, which shares this process's SDL) then read the overlay exactly like a
 * physical pad: the remap in Settings > Controls applies, the controller look follows it, and a tap shorter than a frame is still
 * a press (the down and up events are both queued). The events carry their own joystick id (TOUCH_PAD_ID), which matches no real
 * pad: it is a pad of its own for the per-pad stick (winopts_pad_stick) and reads as Xbox-style glyphs (A/B/X/Y as drawn).
 *
 * What the overlay asks back (show it? how big? is a menu up?) comes from the engine that is running: this process's settings and
 * F1 menu, or, while 1.1.3 plays, libffd113's through touch_set_info (launcher.c, from ffd113_touch_info). */
#ifdef __ANDROID__
#include "touch_android.h"
#include "settings.h"
#include "settings_ui.h"
#include "textbox.h"
#include "mapbtn.h"
#include "gpu_surface.h"
#include "remap.h"  /* REMAP_TOUCH_PAD_ID */
#include "../runtime/runtime.h"
#include <SDL3/SDL.h>
#include <jni.h>
#include <stdatomic.h>
#include <stdint.h>

/* the numbers TouchControl.Sdl mirrors */
_Static_assert(SDL_GAMEPAD_BUTTON_SOUTH == 0 && SDL_GAMEPAD_BUTTON_EAST == 1 && SDL_GAMEPAD_BUTTON_WEST == 2 && SDL_GAMEPAD_BUTTON_NORTH == 3 &&
               SDL_GAMEPAD_BUTTON_BACK == 4 && SDL_GAMEPAD_BUTTON_START == 6 && SDL_GAMEPAD_BUTTON_LEFT_SHOULDER == 9 &&
               SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER == 10 && SDL_GAMEPAD_BUTTON_DPAD_UP == 11 && SDL_GAMEPAD_BUTTON_DPAD_DOWN == 12 &&
               SDL_GAMEPAD_BUTTON_DPAD_LEFT == 13 && SDL_GAMEPAD_BUTTON_DPAD_RIGHT == 14, "update TouchControl.Sdl in android/.../recomp/touch/TouchControl.java");
_Static_assert(SDL_GAMEPAD_AXIS_LEFTX == 0 && SDL_GAMEPAD_AXIS_LEFTY == 1 && SDL_GAMEPAD_AXIS_LEFT_TRIGGER == 4 &&
               SDL_GAMEPAD_AXIS_RIGHT_TRIGGER == 5, "update TouchControl.Sdl in android/.../recomp/touch/TouchControl.java");

#define TOUCH_PAD_ID ((SDL_JoystickID)REMAP_TOUCH_PAD_ID)  /* remap.h: its buttons skip the gamepad remap (Fable N14) */
enum { N_AXES = 6 };

static uint32_t g_mask;           /* the buttons the overlay holds now (UI thread only) */
static Sint16 g_axis[N_AXES];
typedef int (*touch_info_fn)(int what);
static _Atomic(touch_info_fn) g_info;  /* the running engine's answers; NULL = this process's (local_info). Set by the game thread, read on the
                                       * UI thread (Fable N7): atomic */

void touch_set_info(int (*fn)(int what)) { atomic_store(&g_info, fn); }

int touch_info_local(int what) {
    if (what >= TOUCH_INFO_IDLE) return padui_idle_button(remap_default_action_of_pad(what - TOUCH_INFO_IDLE));  /* (the on-screen buttons are never remapped) */
    if (what >= TOUCH_INFO_GAMEBTN) {
        const float x = (float)(what >> 14 & 0x3fff) / 16383.0f, y = (float)(what & 0x3fff) / 16383.0f;
        const int box = textbox_key_at(x, y);  /* the name's text box lies on the page: only its own keys count */
        return box >= 0 ? box : padui_game_button_at(x, y) || mapbtn_at(x, y);
    }
    switch (what) {
    case TOUCH_INFO_MODE: return g_settings.touch_controls;  /* 0 off, 1 auto, 2 on */
    case TOUCH_INFO_SIZE: return g_settings.touch_size;
    case TOUCH_INFO_MENU: return settings_ui_active() || textbox_paged();  /* (the naming page: its letters are tapped) */
    case TOUCH_INFO_FF: return rt_ff_active();
    case TOUCH_INFO_FACEHIDE: return padui_touch_battle();  /* #14 */
    case TOUCH_INFO_DPAD: return g_settings.touch_dpad;  /* issue #7 */
    case TOUCH_INFO_MENUROW: return padui_menu_row();  /* 0.9.2: Buttons in menus */
    default: return -1;
    }
}

static int info(int what) { touch_info_fn f = atomic_load(&g_info); return f ? f(what) : touch_info_local(what); }

static void push_button(int b, int down) {
    SDL_Event e;
    SDL_zero(e);
    e.type = down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
    e.gbutton.timestamp = SDL_GetTicksNS();
    e.gbutton.which = TOUCH_PAD_ID;
    e.gbutton.button = (Uint8)b;
    e.gbutton.down = down != 0;
    SDL_PushEvent(&e);
}

static void push_axis(int a, Sint16 v) {
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
    e.gaxis.timestamp = SDL_GetTicksNS();
    e.gaxis.which = TOUCH_PAD_ID;
    e.gaxis.axis = (Uint8)a;
    e.gaxis.value = v;
    SDL_PushEvent(&e);
}

static void set_state(uint32_t mask, const float *axes, int n) {
    uint32_t changed = mask ^ g_mask;
    for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT && changed; b++)
        if (changed & (1u << b)) push_button(b, (mask >> b) & 1);
    g_mask = mask;
    for (int a = 0; a < N_AXES; a++) {
        float f = a < n ? axes[a] : 0.0f;
        if (!(f == f)) f = 0.0f;  /* NaN */
        f = f < -1.0f ? -1.0f : f > 1.0f ? 1.0f : f;
        Sint16 v = (Sint16)(f * 32767.0f);
        if (v != g_axis[a]) { g_axis[a] = v; push_axis(a, v); }
    }
}

static void clear_state(void) {
    float zero[N_AXES] = {0};
    set_state(0, zero, N_AXES);  /* every held button gets its up event: nothing stays held when the pad hides or the app pauses */
}

JNIEXPORT void JNICALL Java_com_ffdimensions_recomp_touch_NativeTouch_nativeSetState(JNIEnv *env, jclass cls, jint mask, jfloatArray axes) {
    (void)cls;
    float v[N_AXES] = {0};
    jsize n = 0;
    if (axes) {
        n = (*env)->GetArrayLength(env, axes);
        if (n > N_AXES) n = N_AXES;
        if (n > 0) (*env)->GetFloatArrayRegion(env, axes, 0, n, v);
    }
    set_state((uint32_t)mask, v, (int)n);
}

JNIEXPORT void JNICALL Java_com_ffdimensions_recomp_touch_NativeTouch_nativeSetActive(JNIEnv *env, jclass cls, jboolean active) {
    (void)env; (void)cls;
    if (!active) clear_state();
    SDL_SetBooleanProperty(SDL_GetGlobalProperties(), "ffd.touch_pad", active);  /* both engines read it (settings_ui_poll) */
}

JNIEXPORT void JNICALL Java_com_ffdimensions_recomp_touch_NativeTouch_nativeClearState(JNIEnv *env, jclass cls) {
    (void)env; (void)cls;
    clear_state();
}

/* FfdActivity's surface: the native window goes when this returns (gpu_surface.h) */
JNIEXPORT void JNICALL Java_com_ffdimensions_recomp_FfdActivity_nativeWindowGone(JNIEnv *env, jclass cls) {
    (void)env; (void)cls;
    gpu_surface_window_gone(500);
}

/* the settings handle: a Back press, which opens (or closes) F1 in both engines (remap.c: Back / Select is always the menu) */
JNIEXPORT void JNICALL Java_com_ffdimensions_recomp_touch_NativeTouch_nativeRequestMenuToggle(JNIEnv *env, jclass cls) {
    (void)env; (void)cls;
    push_button(SDL_GAMEPAD_BUTTON_BACK, 1);
    push_button(SDL_GAMEPAD_BUTTON_BACK, 0);
}

/* Java's TouchLayout.Visibility: 0 AUTO, 1 ALWAYS, 2 NEVER */
JNIEXPORT jint JNICALL Java_com_ffdimensions_recomp_touch_NativeTouch_nativeGetMode(JNIEnv *env, jclass cls) {
    (void)env; (void)cls;
    int m = info(TOUCH_INFO_MODE);
    return m == 2 ? 1 : m == 0 ? 2 : 0;
}

JNIEXPORT jint JNICALL Java_com_ffdimensions_recomp_touch_NativeTouch_nativeGetSize(JNIEnv *env, jclass cls) {
    (void)env; (void)cls;
    return info(TOUCH_INFO_SIZE);
}

JNIEXPORT jint JNICALL Java_com_ffdimensions_recomp_touch_NativeTouch_nativeGetStickSensitivity(JNIEnv *env, jclass cls) {
    (void)env; (void)cls;
    return 50;  /* the overlay's default response curve; FFD has no setting for it (Settings > Controls > Stick dead zone applies) */
}

/* fast-forward is on: the FF button is drawn lit (owner 12-13), in hold and toggle mode */
JNIEXPORT jboolean JNICALL Java_com_ffdimensions_recomp_touch_NativeTouch_nativeIsFastForward(JNIEnv *env, jclass cls) {
    (void)env; (void)cls;
    return info(TOUCH_INFO_FF) > 0 ? JNI_TRUE : JNI_FALSE;
}

/* BACKLOG #14, owner 12-24 (Buttons in battle): what the overlay leaves out in the touch look (runtime.h padui_touch_battle). Polled with the menu flag. */
JNIEXPORT jint JNICALL Java_com_ffdimensions_recomp_touch_NativeTouch_nativeGetBattle(JNIEnv *env, jclass cls) {
    (void)env; (void)cls;
    int b = info(TOUCH_INFO_FACEHIDE);
    return b > 0 ? b : 0;
}
/* a touch at x, y (0..1 of the surface) is on one of the game's own buttons in a touch-look battle or on the name entry page (or a key of its text box): it is the game's, whatever control lies there */
JNIEXPORT jboolean JNICALL Java_com_ffdimensions_recomp_touch_NativeTouch_nativeOverGameButton(JNIEnv *env, jclass cls, jfloat x, jfloat y) {
    (void)env; (void)cls;
    if (!(x >= 0 && x <= 1 && y >= 0 && y <= 1)) return JNI_FALSE;
    return info(TOUCH_INFO_GAMEBTN | (int)(x * 16383.0f) << 14 | (int)(y * 16383.0f)) > 0 ? JNI_TRUE : JNI_FALSE;
}

/* the on-screen button does nothing on the game's page: a tap on it goes to the row under it */
JNIEXPORT jboolean JNICALL Java_com_ffdimensions_recomp_touch_NativeTouch_nativePageIgnores(JNIEnv *env, jclass cls, jint button) {
    (void)env; (void)cls;
    return button >= 0 && button < SDL_GAMEPAD_BUTTON_COUNT && info(TOUCH_INFO_IDLE | button) > 0 ? JNI_TRUE : JNI_FALSE;
}

/* 0.9.2 "Buttons in menus" (owner 12-25): what the overlay does with A / B / X / Y while a menu page is up (runtime.h padui_menu_row). Polled with the menu flag. */
JNIEXPORT jint JNICALL Java_com_ffdimensions_recomp_touch_NativeTouch_nativeGetMenuRow(JNIEnv *env, jclass cls) {
    (void)env; (void)cls;
    int r = info(TOUCH_INFO_MENUROW);
    return r > 0 ? r : 0;
}
/* the overlay's row of buttons under a menu page begins here (0..1 of the surface's width; 0 = no row): the prompt line of both engines ends before it (settings_ui_poll) */
JNIEXPORT void JNICALL Java_com_ffdimensions_recomp_touch_NativeTouch_nativeSetMenuRowLeft(JNIEnv *env, jclass cls, jfloat left) {
    (void)env; (void)cls;
    SDL_SetFloatProperty(SDL_GetGlobalProperties(), "ffd.touch_row_left", left > 0.0f && left < 1.0f ? left : 0.0f);
}

/* what the drawn controls cover (0.9.3, the mini map stands clear of them): "ffd.touch_covers" boxes, box i = "ffd.touch_cover_<4i .. 4i+3>": left, top,
 * right, bottom, 0..1 of the surface. The game thread reads them: the count is 0 while the numbers change */
JNIEXPORT void JNICALL Java_com_ffdimensions_recomp_touch_NativeTouch_nativeSetCovers(JNIEnv *env, jclass cls, jfloatArray boxes) {
    (void)cls;
    float v[4 * 16];
    jsize n = boxes ? (*env)->GetArrayLength(env, boxes) / 4 : 0;
    if (n > 16) n = 16;
    if (n > 0) (*env)->GetFloatArrayRegion(env, boxes, 0, 4 * n, v);
    const SDL_PropertiesID p = SDL_GetGlobalProperties();
    SDL_SetNumberProperty(p, "ffd.touch_covers", 0);
    for (int i = 0; i < 4 * n; i++) {
        char name[32];
        SDL_snprintf(name, sizeof name, "ffd.touch_cover_%d", i);
        SDL_SetFloatProperty(p, name, v[i] >= 0.0f ? v[i] <= 1.0f ? v[i] : 1.0f : 0.0f);
    }
    SDL_SetNumberProperty(p, "ffd.touch_covers", n);
}

/* the Map button (mapbtn.c, both engines): what the layout says about it, "ffd.map_set_<i>": moved, centre x, y (0..1 of the surface), its own size, the editor is
 * open, the gamepad is up (it draws the button then) */
JNIEXPORT void JNICALL Java_com_ffdimensions_recomp_touch_NativeTouch_nativeSetMapButton(JNIEnv *env, jclass cls, jfloatArray state) {
    (void)cls;
    float v[6];
    if (!state || (*env)->GetArrayLength(env, state) != 6) return;
    (*env)->GetFloatArrayRegion(env, state, 0, 6, v);
    for (int i = 0; i < 6; i++) {
        char name[32];
        SDL_snprintf(name, sizeof name, "ffd.map_set_%d", i);
        SDL_SetFloatProperty(SDL_GetGlobalProperties(), name, v[i]);
    }
}
/* there is a map to show where the party is: the gamepad has its Map button */
JNIEXPORT jboolean JNICALL Java_com_ffdimensions_recomp_touch_NativeTouch_nativeMapHere(JNIEnv *env, jclass cls) {
    (void)env; (void)cls;
    return SDL_GetNumberProperty(SDL_GetGlobalProperties(), "ffd.map_here", 0) ? JNI_TRUE : JNI_FALSE;
}
JNIEXPORT void JNICALL Java_com_ffdimensions_recomp_touch_NativeTouch_nativeTapMap(JNIEnv *env, jclass cls) {
    (void)env; (void)cls;
    SDL_SetNumberProperty(SDL_GetGlobalProperties(), "ffd.map_tap", 1);
}
/* the colours of our windows (Menu colour) for the editor's bar, 0xAARRGGBB; 0 = not known yet */
JNIEXPORT jint JNICALL Java_com_ffdimensions_recomp_touch_NativeTouch_nativeWindowColour(JNIEnv *env, jclass cls, jboolean bottom) {
    (void)env; (void)cls;
    const uint32_t c = (uint32_t)SDL_GetNumberProperty(SDL_GetGlobalProperties(), bottom ? "ffd.window_bottom" : "ffd.window_top", 0);
    return (jint)((c & 0xff00ff00u) | (c & 0xffu) << 16 | (c >> 16 & 0xffu));
}

/* issue #7: Settings > Controls > Touch movement is D-pad: the stick's place shows a d-pad that sends d-pad buttons. Polled with the size. */
JNIEXPORT jboolean JNICALL Java_com_ffdimensions_recomp_touch_NativeTouch_nativeIsDpad(JNIEnv *env, jclass cls) {
    (void)env; (void)cls;
    return info(TOUCH_INFO_DPAD) > 0 ? JNI_TRUE : JNI_FALSE;
}
/* F1 open: the pad hides and lets every touch through (F1 is touch-driven). Read a few times a second by the overlay. */
JNIEXPORT jboolean JNICALL Java_com_ffdimensions_recomp_touch_NativeTouch_nativeIsMenuOpen(JNIEnv *env, jclass cls) {
    (void)env; (void)cls;
    return info(TOUCH_INFO_MENU) > 0 ? JNI_TRUE : JNI_FALSE;
}
#endif
