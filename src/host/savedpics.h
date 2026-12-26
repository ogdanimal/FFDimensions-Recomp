/* Saved pictures for the settings Preview (savedpics.c): a picture per scene kind from the player's own play, in <data folder>/previews */
#pragma once
#include <stddef.h>
/* battle_state() = 2 waiting for a command, 1 no message, 0 a message (B 12-20)
 * after each game frame (not the menu's): scene 3 field / 4 battle; quiet_field() = on the field with nothing open (called only when a field picture is due); msg = a message is up;
 * redraw = the host's draw-only frame (game_redraw / proto_redraw) */
void savedpics_after_frame(int scene, int (*quiet_field)(void), int (*battle_state)(void), int msg, int (*redraw)(void));
int savedpics_path(const char *name, char *out, size_t n);  /* 1 if <data>/previews/<name>.png exists */
/* the end of a dialog picture's key (dwin-<n>.txt) since v0.9.2: the picture was saved only when its frame drew the open message box. v0.9.0 and
 * v0.9.1 could save the field without it (owner 12-25); their pictures lack the word, and the dialog rows show their note until a new message */
#define SAVEDPICS_DWIN_WORD " box"
/* the last battle drawn again with today's art (key = the settings it depends on; a new key asks for a new picture): 960x540 RGBA or
 * NULL (no battle seen this run, or not ready yet); savedpics_menu_frame after each menu frame draws it */
const uint8_t *savedpics_replay(int key, int *w, int *h);
void savedpics_menu_frame(void);
int savedpics_gen(void);  /* changes when a new replay picture is ready */
int savedpics_replay_possible(void);  /* a battle of this run is kept (its replay is ready or can be drawn) */
