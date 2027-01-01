/* The full map of the town or dungeon the party is in: its floors and areas, each as a picture with the exits and the chests (closed, open), and how many
 * chests and hidden things are found. An area the party has not been to is "???".
 * Opened from the field (R, the keyboard's E); a page over the resting game, drawn with menukit.h. What a chest holds is not known here (mapdata.h), and a
 * hidden thing that is still there is only counted, never marked. */
#pragma once

int mappage_can(void);          /* 1 = the party is on a map that has a page, and nothing else is up: for a button that opens it */
int mappage_open(void);         /* 1 = open; 0: the party is not on such a map now, or a scene, a message, a menu is up */
void mappage_close(void);
int mappage_press(int pb);      /* a PB_* button; 1 = the player leaves the page */
void mappage_release(int pb);   /* it was let go: A held down shows all */
int mappage_touch(int action, float x, float y);  /* a finger or the mouse, in window pixels: 0 down, 1 move, 2 up, 3 it does not count; 1 = the player leaves the page */
void mappage_pinch(float grown, float x, float y);  /* two fingers: how much farther apart than at first, and the middle between them */
void mappage_draw(int w, int h, int touch, int style);  /* each frame. style: CTRLUI_*, for the key line */
