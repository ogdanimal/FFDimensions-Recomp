/* The bestiary: every monster a player can meet, by number; one that was not met is "???". Two views of the same list (owner 12-28): the compact one, a list with
 * the chosen monster beside it, and the big one, a large picture of it. Opened from the main menu; a page over the resting game, drawn with menukit.h.
 * What there is to show comes from bestiary.h */
#pragma once

int beastpage_open(void);       /* 1 = open; 0: there is nothing to show */
void beastpage_close(void);
int beastpage_press(int pb);    /* a PB_* button; 1 = the player leaves the page. Left / Right mark a monster: the caller gives only their first press, none of a held one */
void beastpage_release(int pb); /* it was let go: Y held down shows all */
int beastpage_touch(int action, float x, float y);  /* a finger or the mouse, in window pixels: 0 down, 1 move, 2 up, 3 it does not count; 1 = the player leaves the page */
void beastpage_wheel(int d, float x, float y);  /* the mouse wheel at a window pixel: d entries on, or d places where they stand */
void beastpage_stick2(int d);   /* the right stick, or its keys: -1 up, 1 down, 0 let go: moves the places */
void beastpage_draw(int w, int h, int touch, int style);  /* each frame. style: CTRLUI_*, for the key line */
void beastpage_log(char *o, int n);  /* TEST: what the page shows now */
