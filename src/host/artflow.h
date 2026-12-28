/* The pixel art pages as one flow (docs/orch/MIX-AND-MATCH.md section 6): first start, "Import pixel art" in the settings, and the page after a new
 * converter. This file decides what each page says and what follows a button; the hosts only show it (firstrun.c's window, the settings' overlay)
 * and open the file picker. Without an address in the build (packsrc.h) the pages are the ones of v0.7.6 */
#pragma once
#include "bluepage.h"
#include "pixassets.h"

enum { AF_ADD, AF_FIRST, AF_UPDATE, AF_NEWS };           /* where it is opened; AF_NEWS: the page "New pixel art" (packnews.h) */
enum { AF_STAY, AF_PICK, AF_CLOSE, AF_LEAVE };           /* what the host does after a button: show the page / progress again; open the file picker,
                                                          * then af_picked; the flow is over, back to the menu; over, on to the game */
void af_next(void);  /* after af_poll returned 1: another page follows the last one ("How should your game look?"): its button says "Next" */
void af_open(int where, const bp_page_t *ready);         /* ready (AF_FIRST): the title and lines of "Your game is ready", without buttons */
const bp_page_t *af_page(void);                          /* NULL while something runs */
int af_do(int button);                                   /* a button of af_page(); while something runs: its Cancel, when it has one */
int af_back(void);                                       /* Esc / the pad's B */
void af_picked(const char *path);                        /* the file or folder chosen; NULL or "" = nothing: the same page again */
void af_browser(void);                                   /* after af_open: straight to "Download in your browser", without opening it */
int af_left(void);                                       /* Android: the app was ended while the player was in the browser (within 3 hours): the
                                                          * place the flow was opened at (AF_...), -1 = no. Asked once */
extern void (*af_other_window)(int on);  /* the first run: 2 = the browser comes now (firstrun.h fr_step_back) */
int af_running(void);
int af_progress(const char **title, const char **phase, const char **note, const char **cancel);  /* 0..100; cancel NULL = it cannot be stopped */
int af_poll(const pa_report_t **r);                      /* every frame: 1 once, when an import has worked: the host turns the art on */
