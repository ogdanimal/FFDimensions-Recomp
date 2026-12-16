/* touch_android.h: the on-screen gamepad's native half (touch_android.c; docs/TOUCH-CONTROLS.md). Android only. */
#ifndef FFD_TOUCH_ANDROID_H
#define FFD_TOUCH_ANDROID_H

enum { TOUCH_INFO_MODE, TOUCH_INFO_SIZE, TOUCH_INFO_MENU, TOUCH_INFO_FF, TOUCH_INFO_FACEHIDE, TOUCH_INFO_DPAD };  /* dpad: issue #7, the movement control is a d-pad */  /* ff: fast-forward on (the FF button lights) */  /* mode: 0 off, 1 auto, 2 on; size: percent; menu: F1 open */

int touch_info_local(int what);          /* this process's settings and F1 */
void touch_set_info(int (*fn)(int what));  /* launcher.c: libffd113's ffd113_touch_info while 1.1.3 plays, NULL after */

#endif
