/* "What's new": the whole notes of a version on a page that scrolls. Opened from the update's page (the new version's notes, updpages.c) and from the settings (this
 * version's own, built into the program from release-notes/v<version>.short.txt). Our own page over the menu: while it is open the game gets no key and no touch */
#pragma once
const char *news_own(void);                       /* this version's notes; "" = none were there when it was built */
void news_open(const char *version, const char *text);  /* both are kept until news_close */
int news_press(int pb);                           /* 1 = the player leaves it */
void news_wheel(int d);                           /* a row up (-1) or down */
int news_touch(int action, float x, float y);     /* 0 down, 1 move, 2 up, 3 gone; window pixels; 1 = the player leaves it */
void news_draw(int w, int h, int touch, int style);
void news_close(void);
void news_log(char *out, int n);
