/* The download of the pixel art pack: every rule of docs/orch/DOWNLOAD.md sections 2 to 4 (addresses, redirects, sizes, resume, the SHA-256). The
 * file is never on disk before it is whole and right: it is loaded into memory, checked there, and the import unpacks that same memory */
#pragma once
#include "atom.h"
#include "net_get.h"  /* DL_OK and the other results */
#include "packsrc.h"

const char *dl_text(int state);                 /* what the page says about a failure */
int dl_address_ok(const char *url);             /* exactly one of the two hosts, https, plain characters */
/* the whole download with a given transport; *out (free) and DL_OK, or why not. got: the bytes so far */
int dl_get(const pack_source_t *src, net_fetch_fn fetch, const atom_int *stop, atom_i64 *got, uint8_t **out);

/* on a thread, one at a time */
void dl_args(int argc, char **argv);            /* at the start: do the options script key presses or taps (--key ...)? */
int dl_line_take(const atom_int *stop);     /* one request at a time, for both downloads: waits for the line; 0 = stopped meanwhile. On the download's own thread */
void dl_line_free(void);
int dl_scripted(void);                          /* such a run, or a scripted first start: in a release build it never goes online */
int dl_start(void);                             /* 0 = running */
int dl_poll(int64_t *got);                      /* DL_RUN while it runs, then the result */
uint8_t *dl_take(size_t *len);                  /* after DL_OK: the zip (free) */
void dl_cancel(void);                           /* at once: a request that hangs ends by itself, its result is dropped */
