/* "Job points...": the settings (settings.ini job_*), and "Change job points now...": a hero's jobs, how high each can go and the points for it (docs/decomp/JOBPOINTS.md on the decomp branch; the rules: runtime/jobpoints.h,
 * the running game: runtime/jobwork.h). Nothing is final before "Done"; each hero keeps his changes while the page is open. "Extra points..."
 * is a window alone. Our own pages over the menu: while one is open the game gets no key and no touch */
#pragma once
#include "../runtime/fourjob.h"

/* opens on the settings; from their rows the player comes to the heroes and to "Extra points...". names: rt_fourjob_state / fourjob113_state; apply: a setting changed */
void jobpage_settings(int (*names)(folly_state_t *), void (*apply)(void));
void jobpage_from_menu(int hero);                 /* right after it: opened on the game's own Job page. Begins with this hero's points; leaving them goes back to the game,
                                                  not to the settings. Points that can't be moved now: the settings, the hand on "Change job points now..." */
int jobpage_press(int pb);                        /* 1 = the player leaves it */
void jobpage_wheel(int d);
int jobpage_touch(int action, float x, float y);  /* 0 down, 1 move, 2 up, 3 gone; window pixels; 1 = the player leaves it */
void jobpage_draw(int w, int h, int touch, int style);
void jobpage_close(void);
unsigned jobpage_state(void);                     /* another number = something on it moved or changed (the menu's sounds) */
void jobpage_log(char *out, int n);
