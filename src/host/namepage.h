/* The naming page of the controller look (owner 12-24): the hero, their name, the game's own description and all letters on one page. The touch look and
 * the box for run codes stay as they are (textbox.c, which keeps the text and hands the input on while the page is open). Both versions. */
#pragma once
struct SDL_Window;
void namepage_init(void);                          /* once, before the game starts */
void namepage_text_input(struct SDL_Window *win);  /* after textbox_open: text input on. Android: with this page the keyboard on the screen comes only when it is needed */
void namepage_typed(void);                           /* something came from the keyboard: the page's key line names its keys */
void namepage_test_type(const char *hex);           /* TEST, script key text-HEX: these UTF-8 bytes as typed on the keyboard */
