/* The game's main.obb kept open between reads: see obbfile.c. Every function may be called from any thread */
#pragma once
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif
FILE *obbfile_open(const char *path);  /* as fopen(path, "rb"): at its start, for the caller alone */
int obbfile_close(FILE *f);            /* as fclose; the file may be kept for the next obbfile_open */
void obbfile_let_go(void);             /* before the file is replaced or removed: nothing stays open that nobody uses */
void obbfile_no_more(void);            /* the same, and nothing is kept from here on (the data folder moves) */
#ifdef __cplusplus
}
#endif
