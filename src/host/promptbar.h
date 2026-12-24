#pragma once
void promptbar_draw(int win_w, int win_h);  /* after game_render(), with the other host overlays; no-op unless ctrlui_active() */
int promptbar_corner(int *top);  /* this frame's hint line: its left edge and its top in window pixels; no line: far to the right */
