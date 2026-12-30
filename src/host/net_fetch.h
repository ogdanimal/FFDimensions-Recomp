/* One HTTPS request by the system's own network library (docs/orch/DOWNLOAD.md section 8): net_win.c (WinHTTP), net_curl.c (Linux), and the Mac's and
 * Android's. It only fetches: no file, no redirect, no second try, no rule. Every rule is in packdl.c, which a made-up transport tests */
#pragma once
#include "atom.h"
#include <stddef.h>
#include <stdint.h>
typedef struct {
    int     status;                 /* the HTTP status */
    int64_t length;                 /* Content-Length, -1 = none */
    char    location[2048], content_type[128], content_range[96], etag[160], last_modified[64];   /* "" = none, or longer than this */
} net_head_t;
typedef struct {
    int (*head)(void *u, const net_head_t *h);            /* once, before the first byte (a proxy's own answer is not one); not 0 = stop */
    int (*data)(void *u, const void *bytes, size_t n);    /* in order, any size; not 0 = stop */
    void *u;
} net_sink_t;
enum { NET_OK, NET_STOPPED, NET_OFFLINE, NET_TIMEOUT, NET_CERTIFICATE, NET_LOGIN, NET_LOST, NET_NONE };
/* Blocks: call it on a thread. from > 0: "Range: bytes=<from>-" and "If-Range: <if_range>". *stop not 0: return as soon as the system lets you.
 * Any status is NET_OK (a 404 too). NET_LOGIN: a proxy or server that asks for a name and password; never answered. NET_LOST: the connection ended
 * too early. NET_NONE: this system has no network library.
 * One request at a time in the whole program: who asks holds the line (packdl.h dl_line_take). Loading the library and net_cancel count on it */
typedef int (*net_fetch_fn)(const char *url, int64_t from, const char *if_range, const atom_int *stop, const net_sink_t *sink);
int net_fetch(const char *url, int64_t from, const char *if_range, const atom_int *stop, const net_sink_t *sink);      /* net_fetch.c: the tests' gate (net_gate.h), then the system's. Refused = NET_OFFLINE */
int net_sys_fetch(const char *url, int64_t from, const char *if_range, const atom_int *stop, const net_sink_t *sink);  /* the system's own; only net_fetch.c calls it */
void net_cancel(void);  /* from another thread, after *stop was set: ends a request that is waiting; may do nothing */
