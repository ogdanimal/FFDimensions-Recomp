#pragma once
#include "overlay.h"
void promptbar_draw(int win_w, int win_h);  /* after game_render(), with the other host overlays; no-op unless ctrlui_active() */
int promptbar_corner(int *top);  /* this frame's hint line: its left edge and its top in window pixels; no line: far to the right */
extern int (*promptbar_window)(ov_canvas *c, float k, int x, int y, int w, int h);  /* the settings menu's window at these pixels; c NULL: only what it looks like now: another number = another look, its bits 16..19 the menu style. The host sets it, the headless program has none */
