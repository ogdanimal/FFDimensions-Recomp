/* "Map" on the field in the touch look: opens the page of mappage.h, as R and the keyboard's E do. On the world map the game has a button of its own
 * (script button 1): ours stands for it there too and taps it, so there is one Map button, always at the same place.
 * Android's layout editor (TouchControl.MAP) can move and size it (owner, 12-28). While the on-screen gamepad is up, the gamepad draws it, in the look
 * of its other buttons. */
#pragma once
void mapbtn_draw(int win_w, int win_h);          /* each frame, after the game's picture; draws nothing where there is no map */
int mapbtn_pointer(int action, float x, float y);  /* 0 down, 1 move, 2 up, in window pixels; 1 = it is this button's: the game must not get it */
int mapbtn_at(float x, float y);                 /* any thread: a point (0..1 of the window) is on the button now */
int mapbtn_over(const float b[4]);               /* a box (left, top, right, bottom, 0..1 of the window) lies on it */
int mapbtn_cover(float b[4]);                    /* 1 = the mini map keeps clear of it: left, top, right, bottom, 0..1 of the window */
