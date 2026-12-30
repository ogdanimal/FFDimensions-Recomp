/* The notes of a version as rows of a page (newspage.c): plain text in, no drawing, no SDL. A line that begins with "- " is a point, with two blanks or more
 * before it a point below a point (smaller, further in; the owner, 12-30); a line without it is a
 * heading when a point follows it and it doesn't end like a sentence, else plain text. Nothing else in the text means anything: no links, no colours */
#pragma once
enum { NT_HEAD, NT_POINT, NT_TEXT, NT_GAP, NT_SUB };
enum { NT_BYTES = 4096, NT_ROWS = 2100 };        /* the longest notes a release may have (tools/ci/short-notes.py); more rows than so many bytes can give */
typedef struct { short kind, first; int at, len; } nt_row_t;  /* text + at, len bytes; first: 1 = the row a point or a line begins with; NT_GAP: an empty row, above a heading */
typedef float nt_width_t(void *user, const char *s, int len, int kind);  /* how wide that is when it is drawn */
/* cut into rows no wider than room (a point's: room - indent, NT_SUB: room - 2 * indent), at blanks, before and after letters of Chinese and Japanese, inside a word only when it is longer
 * than a row. Always whole letters. Returns the number of rows, max at most */
int nt_rows(const char *text, float room, float indent, nt_width_t *width, void *user, nt_row_t *r, int max);
int nt_lines(const char *text);                  /* its lines that aren't blank */
