/* What the update's thread does, without a thread, a page or a setting: look on GitHub, fetch, check, unpack, try. Every rule about what may be asked for and
 * what is believed is here; the unit test runs it with a made-up network (tools/ci/update-job-test.c) */
#pragma once
#include "net_get.h"
#include "update.h"
#include "update_list.h"
#define UPDATE_MOST ((int64_t)200000000)   /* no package of ours is larger (today 25 to 45 MB); the transports have the same limit */
typedef struct {
    update_state_t state;     /* UPDATE_NEWEST, UPDATE_FOUND, UPDATE_FAILED (why); UPDATE_IDLE = stopped */
    update_why_t why;
    int can, asked;           /* asked: the server has answered (also with "busy"): the day's look is used up */
    update_release_t r;
    char sha[65], notes[4097];
    int kept;                 /* from update_job_kept, not from the network */
    uint8_t *keep;            /* a found version whose signature fits: what update_job_kept takes at a later start; malloc'd, the caller's */
    size_t keep_n;
} update_found_t;
#define UPDATE_KEEP_MOST ((size_t)80000)
/* the version found at an earlier start, from the data folder: the signed list, its signature and the notes, checked exactly as fresh ones. No network.
 * 1 = right, and newer than `own` (state FOUND); 0 = nothing for this start */
int update_job_kept(const uint8_t *b, size_t n, const char *own, update_found_t *out);
void update_job_look(net_fetch_fn fetch, const char *own, const volatile int *stop, update_found_t *out);
/* the package of `f`: into memory, its SHA-256 as signed, unpacked, tried. *phase: 0 loading (done of f->r.size), 1 checking (done of any). UPDATE_FINE = ready for the
 * swap; else why, and nothing is left behind. Stopped: UPDATE_BROKEN_OFF */
update_why_t update_job_load(net_fetch_fn fetch, const update_found_t *f, const volatile int *stop, volatile int *phase, volatile int64_t *done);
const char *update_job_page(const char *version, char *out, size_t n);   /* the release's page; "" or NULL = the list of all */
int update_job_address_ok(const char *url);
int update_job_test_server(void);                                        /* 1 = a test build with FFD_UPDATE_TEST_URL=http://127.0.0.1:PORT: asks there and nowhere else */
