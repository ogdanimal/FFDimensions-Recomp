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

#endif
