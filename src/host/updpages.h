/* The pages of "Update from inside the game" and the mark on the title (docs: update.h says what the core gives them). This file decides what a page says
 * and what follows a button; settings_ui.c shows it, as the pixel art pages (artflow.h). All words are at the top of updpages.c. */
#pragma once
#include "bluepage.h"

enum { UP_ASK, UP_MARK, UP_LOOK, UP_ADDRESS };  /* up_open: the question; from the title's mark; "Look now"; the browser didn't open: the address */
enum { UP_STAY, UP_CLOSE, UP_QUIT };            /* what the host does after a button or up_poll: nothing; the page is over; save and end the game, the core opens the new version */
void up_open(int how);
const bp_page_t *up_page(void);  /* NULL while the bar runs */
int up_progress(const char **title, const char **phase, const char **note, const char **cancel);  /* 0..100 */
int up_serial(void);             /* another number = another page or other words on it */
int up_do(int button);           /* a button of up_page(), or the bar's Cancel */
int up_back(void);               /* Esc / the pad's B */
int up_news(const char **version, const char **text);  /* 1 = the page has the line "What's new": X, or a click on it, shows these notes (newspage.h) */
int up_poll(int *anew);          /* every frame while it is open; anew: another page stands there now */
int up_wants_ask(void);          /* 1 = the question is due (up_ask_due says when) */
/* The question never comes in a start in which another offer of ours came (SPEC-UPDATE 12.2); the next start asks */
#define UP_OFFERED "FFD_OFFERED"     /* set in the environment by the pages before the game (import.c): the game may be the 1.1.3 library, with its own copy of this file */
void up_offered(void);               /* .. and this by the pages in the game */
int up_ask_over(void);              /* 1 = the question will not come (any more) in this start: other pages may open over the title */
int up_ask_due(int free);            /* every frame; free: the title is there and nothing of ours lies over it. 1, once: show it now */
/* the first moment of a page that came by itself: presses don't count (updpages.c) */
void up_hold(uint64_t ms);                /* it has just come */
void up_down(uint32_t down, uint64_t ms); /* every frame: what is held down now, as a number that changes with it; 0 = nothing */
int up_held(uint64_t ms);                 /* asked for each press: 1 = it doesn't count */
int up_holding(void);
int up_rows(void);               /* 1 = the settings show the rows */
int up_looks(void);              /* the row's value */
int up_browser(void);            /* opens the release page; 0 = no browser came */
/* the mark: on the title, lower right, while a version is there that the player hasn't skipped */
void upmark_draw(int win_w, int win_h);           /* each frame, after the game's picture */
int upmark_button(int pb, int down);              /* 1 = it was the mark's button: the host opens the page */
int upmark_pointer(int action, float x, float y); /* 0 down, 1 move, 2 up, window pixels; 1 = the mark's: not the game's; 2 = pressed: the host opens the page */
