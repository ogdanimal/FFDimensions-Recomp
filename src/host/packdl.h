/* The download of the pixel art pack: every rule of docs/orch/DOWNLOAD.md sections 2 to 4 (addresses, redirects, sizes, resume, the SHA-256). The
 * file is never on disk before it is whole and right: it is loaded into memory, checked there, and the import unpacks that same memory */
#pragma once
#include "net_fetch.h"
#include "packsrc.h"

enum { DL_RUN, DL_OK, DL_STOPPED, DL_OFFLINE, DL_GONE, DL_BUSY, DL_WRONG, DL_SPACE, DL_CERTIFICATE, DL_LOGIN, DL_SLOW, DL_NONE, DL_MEMORY };
const char *dl_text(int state);                 /* what the page says about a failure */
int dl_address_ok(const char *url);             /* exactly one of the two hosts, https, plain characters */
/* the whole download with a given transport; *out (free) and DL_OK, or why not. got: the bytes so far */
int dl_get(const pack_source_t *src, net_fetch_fn fetch, const volatile int *stop, volatile int64_t *got, uint8_t **out);

/* on a thread, one at a time */
void dl_args(int argc, char **argv);            /* at the start: do the options script key presses or taps (--key ...)? */
int dl_scripted(void);                          /* such a run, or a scripted first start: in a release build it never goes online */
int dl_start(void);                             /* 0 = running */
int dl_poll(int64_t *got);                      /* DL_RUN while it runs, then the result */
uint8_t *dl_take(size_t *len);                  /* after DL_OK: the zip (free) */
void dl_cancel(void);                           /* at once: a request that hangs ends by itself, its result is dropped */
