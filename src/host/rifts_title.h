/* Dimensional Rifts on the title screen, both versions: a row of the title's own menu (ctrlui_w.c, SetTitleSceneSelectMode) and, during a run, its mode
 * and code in the lower left corner. Y opens the pages too, without a hint: a quiet shortcut that also works on the "press start" page. */
#pragma once
void rifts_title_draw(int win_w, int win_h);  /* each game frame, after the hint bar */
int rifts_title_button(int pb, int down);     /* 1 = this press opens the pages: the host opens its menu as for F1, then settings_ui_rifts() */
int rifts_title_resume(int *have, int *quick_left);  /* 1, once = Resume was chosen in a run with limited saving and there is a choice: settings_ui_resume() */
int rifts_title_chosen(void);                 /* 1, once = the menu's row was chosen: the same */
int rifts_on_title(void);  /* the title itself (press start or its menu), with nothing of ours over it */
