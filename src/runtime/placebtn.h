/* Buttons with a job in one place only (owner 12-28): while walking Map, Sprint, Mini map, Random battles; in a battle Auto, Next hero and One / all. Which button or key does
 * which: host/remap.h (RM_MAP .. RM_ALL), a layer over the game's buttons. Both window hosts tell every press here, next to padui_button; padui.c asks once a tick. */
#pragma once

/* a gamepad button (SDL_GAMEPAD_BUTTON_*, RM_PAD_*; touch = the on-screen pad, default table) / a key / a script's PB_*. 1 = its other job (fast-forward, sprint) must not
 * happen now */
int placebtn_pad(int button, int down, int touch);
int placebtn_key(int scancode, int down);
void placebtn_script(int pb, int down);
void placebtn_drop(void);  /* forget what is pressed (a menu, a text box, the window lost the focus) */

/* padui, every tick, with this tick's presses p[PB_*]: does what the new presses ask for and takes them out of p. field: the party walks; fight: a battle, or the magic page
 * asks for the target; held: the game buttons held now (bits PB_*). In p afterwards PB_Y = Auto, PB_X = one / all and, in a battle, PB_L = the next hero, whatever button
 * they are on. L and R together are the escape there: what one of them does alone waits until the other will not join. Returns 1 = open the map */
extern int placebtn_page;  /* in a battle, this tick: L (-1) or R (1) alone, and it is not the next hero's button: a list goes on by one screen */
int placebtn_tick(int *p, int field, int fight, unsigned held);

extern char placebtn_note[80];   /* a short line for the player; the host shows it and clears it */
const char *placebtn_word(int k);  /* the Controls page: 0 sprint, 1 mini map, 2 random battles, 3 one / all, 4 next hero, in the game's language */
