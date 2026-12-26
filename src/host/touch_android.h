/* touch_android.h: the on-screen gamepad's native half (touch_android.c; docs/TOUCH-CONTROLS.md). Android only. */
#ifndef FFD_TOUCH_ANDROID_H
#define FFD_TOUCH_ANDROID_H

enum { TOUCH_INFO_MODE, TOUCH_INFO_SIZE, TOUCH_INFO_MENU, TOUCH_INFO_FF, TOUCH_INFO_FACEHIDE, TOUCH_INFO_DPAD, TOUCH_INFO_MENUROW };  /* menurow: 0.9.2 Buttons in menus (padui_menu_row) */  /* dpad: issue #7, the movement control is a d-pad */  /* ff: fast-forward on (the FF button lights) */  /* mode: 0 off, 1 auto, 2 on; size: percent; menu: F1 open */
enum { TOUCH_INFO_IDLE = 1 << 29 };  /* | an SDL gamepad button: does the on-screen one do nothing on the game's page (padui_idle_button) */
enum { TOUCH_INFO_GAMEBTN = 1 << 28 };  /* | x << 14 | y, each 0..16383 of the surface: is one of the game's own buttons there (padui_game_button_at) */

int touch_info_local(int what);          /* this process's settings and F1 */
void touch_set_info(int (*fn)(int what));  /* launcher.c: libffd113's ffd113_touch_info while 1.1.3 plays, NULL after */

#endif
