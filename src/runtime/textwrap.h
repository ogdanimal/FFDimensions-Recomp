/* textwrap.h: wide message text (textwrap.c; docs/TEXTWRAP.md). */
#ifndef FFD_TEXTWRAP_H
#define FFD_TEXTWRAP_H
#include <stddef.h>

/* Join the hand-made line breaks of a message into running text (speaker lines and empty lines kept), so the game's word wrap can
 * break it at the box's real width. out gets the result (n bytes at most, NUL included); 1 = changed, 0 = out not used. */
int tw_reflow(const char *in, char *out, size_t n);

/* After the game has split a message into lines: fix lines that start with a closing mark (or end with an opening one) in Chinese /
 * Japanese text by moving characters to the next line. grow(old, size, ud) returns a block of size bytes from the game's allocator
 * holding old's string (old freed), or NULL. Returns the number of fixes. */
int tw_kinsoku(char **line, int n, char *(*grow)(char *old, size_t size, void *ud), void *ud);

/* Empty lines to insert before each line (pad[k]) so that every speaker line after the first starts a page of per_page lines.
 * Returns the line count with the padding. */
int tw_page_pad(char *const *line, int n, int per_page, int *pad);

/* Field text: runs of blank lines that pad a page. tw_blank_runs: for each blank run of the original text (after some text, before more),
 * pad[r] = 1 if it ended on a page start. tw_blank_pages: map[j] (j < return value, at most cap) = the line shown at j, or -1 for a new
 * empty padding line; pad runs are dropped and the next line starts a page, other runs stay. */
int tw_blank_runs(const char *text, int per_page, unsigned char *pad, int cap);
int tw_blank_pages(char *const *line, int n, int per_page, const unsigned char *pad, int npad, int *map, int cap);

/* Where the reader goes on after an open message was wrapped anew (Settings > Dialog windows with a message open). old = the lines before (the
 * message's own start at `from`), page / line = the page on screen and its finished lines; nw = the n new lines. page = the new page that
 * holds the first character of the old one (nothing is skipped), or the last page with `last` (a Yes / No list is open: it belongs there);
 * line = the finished lines of it: all with `whole`, else up to the line being typed (that one is typed again). */
void tw_place(char *const *old, int from, int nold, char *const *nw, int n, int per_page, int whole, int last, int *page, int *line);

/* the font's language number for a text of the game: the game counts its texts 0 ja, 1 en (also de, it, es), 2 fr, 3 zh-Hans, 4 zh-Hant, 5 ko, the font as
 * getLanguage does: 6, 7, 8 for the last three */
static inline int font_lang_of(int game) { return game >= 3 && game <= 5 ? game + 3 : game == 0 || game == 2 ? game : 1; }

/* When an open message is wrapped again: its box got another width, or the game's font another size (a size change of the window makes a new font one
 * step after the box; before 12-24 the text was measured with the old one, and lines broke a word early or late) or the player another font. With the
 * font still to come it waits one draw, so one change = one wrap, measured right. The caller keeps one of these, all 0 at the start */
typedef struct { float scale; int gen, win_w, win_h, waited; } tw_font_t;  /* what the lines were measured with (font scale, font_gen); the window the game's font was made for */
int tw_font_due(tw_font_t *t, int box, int follow, float scale, int gen, int pending, int win_w, int win_h);  /* 1 = wrap now. box: another width; follow: a wide box;
                                                                                                          * pending: the player's new font is not in use yet */
#endif
