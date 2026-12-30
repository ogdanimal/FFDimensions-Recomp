/* One file into memory through net_fetch: the loop that packdl.c (the pixel art) and update.c share. Each address, the first and every redirect, must pass
 * the caller's own list; a broken-off download of a known size goes on where it was. Nothing touches the disk here. Test: tools/ci/dl-rules.c, net-get-test.c */
#pragma once
#include "net_fetch.h"

enum { DL_RUN, DL_OK, DL_STOPPED, DL_OFFLINE, DL_GONE, DL_BUSY, DL_WRONG, DL_SPACE, DL_CERTIFICATE, DL_LOGIN, DL_SLOW, DL_NONE, DL_MEMORY, DL_ADDRESS /* sent on to an address that is not on the caller's list */ };
typedef struct {
    const char *url;
    int (*address_ok)(const char *url);
    int64_t size;         /* exactly so many bytes; 0 = not known, at most `most` */
    int64_t most;         /* never more than this */
    const char *starts;   /* the file's first bytes (else it is some page: DL_BUSY); NULL = anything */
    const char *sha256;   /* 64 small hex digits; NULL = the caller checks it */
} net_want_t;
/* Blocks: on a thread. DL_OK: *out (free) and *len; else *out is NULL and the result says why. *got: the bytes so far */
int net_get(const net_want_t *want, net_fetch_fn fetch, const volatile int *stop, volatile int64_t *got, uint8_t **out, size_t *len);
