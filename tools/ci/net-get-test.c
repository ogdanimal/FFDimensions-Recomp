/* net_get.c where dl-rules.c does not reach: a file whose size is not known before (the update's list, signature and notes), other first bytes, no
 * SHA-256. A made-up network: no socket. tools/ci/host-checks.sh builds and runs it */
#include "../../src/host/net_get.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
void rt_log(const char *f, ...) { (void)f; }
static int g_n, g_bad;
static void check(int ok, const char *name, const char *what) { g_n++; if (!ok) { g_bad++; printf("FAILED: %s: %s\n", name, what); } }
enum { MOST = 200000 };
static uint8_t g_file[MOST + 10];
typedef struct { int status; const char *loc, *type, *etag; long long len, send; int rc; } step_t;  /* len: -1 = the answer names none */
static const step_t *g_s; static int g_steps, g_at, g_went_on; static volatile int g_stop; static long long g_stop_at;
static int ours(const char *u) { return !strncmp(u, "https://a.example/", 18); }
static int fake(const char *url, int64_t from, const char *ifr, const volatile int *stop, const net_sink_t *k) {
    (void)url; if (from || ifr) g_went_on = 1;
    if (g_at >= g_steps) { g_at++; return NET_OFFLINE; }
    const step_t *s = &g_s[g_at++];
    if (!s->status) return s->rc;
    net_head_t h = {.status = s->status, .length = s->len};
    if (s->loc) snprintf(h.location, sizeof h.location, "%s", s->loc);
    if (s->type) snprintf(h.content_type, sizeof h.content_type, "%s", s->type);
    if (s->etag) snprintf(h.etag, sizeof h.etag, "%s", s->etag);
    if (k->head(k->u, &h)) return NET_STOPPED;
    for (long long a = 0; a < s->send;) {
        long long c = s->send - a > 7001 ? 7001 : s->send - a;
        if (k->data(k->u, g_file + a, (size_t)c)) return NET_STOPPED;
        a += c;
        if (g_stop_at && a >= g_stop_at) g_stop = 1;
        if (*stop) return NET_STOPPED;
    }
    return s->rc;
}
static void run(const char *name, const net_want_t *w, int want, int used, long long bytes, const step_t *s, int n) {
    uint8_t *out = (uint8_t *)1; size_t len = 99; volatile int64_t got = 99;
    g_s = s; g_steps = n; g_at = 0; g_stop = 0; g_went_on = 0;
    int r = net_get(w, fake, &g_stop, &got, &out, &len);
    char t[80]; snprintf(t, sizeof t, "result %d, expected %d", r, want); check(r == want, name, t);
    snprintf(t, sizeof t, "%d requests, expected %d", g_at, used); check(g_at == used, name, t);
    check(r == DL_OK ? out && (long long)len == bytes && got == bytes && !memcmp(out, g_file, len) : !out && !len, name, "the bytes");
    check(!g_went_on, name, "goes on in the middle of a file of unknown size");
    if (out != (uint8_t *)1) free(out);
}
#define RUN(name, w, want, used, bytes, ...) do { const step_t s_[] = {__VA_ARGS__}; run(name, w, want, used, bytes, s_, (int)(sizeof s_ / sizeof *s_)); } while (0)
int main(void) {
    for (int i = 0; i < MOST + 10; i++) g_file[i] = (uint8_t)(i * 7 + i / 251);
    const net_want_t w = {.url = "https://a.example/list", .address_ok = ours, .most = MOST};
    RUN("a length given", &w, DL_OK, 1, 500, {200, .len = 500, .send = 500});
    RUN("no length", &w, DL_OK, 1, 150001, {200, .len = -1, .send = 150001});
    RUN("exactly the most", &w, DL_OK, 1, MOST, {200, .len = MOST, .send = MOST}); RUN("exactly the most, no length", &w, DL_OK, 1, MOST, {200, .len = -1, .send = MOST});
    RUN("one more, said so", &w, DL_WRONG, 1, 0, {200, .len = MOST + 1, .send = MOST + 1}); RUN("one more, not said", &w, DL_WRONG, 1, 0, {200, .len = -1, .send = MOST + 1});
    RUN("a length that is no number", &w, DL_WRONG, 1, 0, {200, .len = -2, .send = 500});
    RUN("nothing in it", &w, DL_OK, 1, 0, {200, .len = 0, .send = 0});
    RUN("more than it said", &w, DL_SLOW, 3, 0, {200, .len = 400, .send = 500}, {200, .len = 400, .send = 500}, {200, .len = 400, .send = 500});
    RUN("less than it said, then right", &w, DL_OK, 2, 500, {200, .len = 500, .send = 300}, {200, .len = 500, .send = 500});
    RUN("cut off, then right", &w, DL_OK, 2, 9000, {200, .etag = "\"a\"", .len = -1, .send = 7001, .rc = NET_LOST}, {200, .etag = "\"a\"", .len = -1, .send = 9000});
    RUN("the second time shorter", &w, DL_OK, 2, 20, {200, .len = -1, .send = 7001, .rc = NET_LOST}, {200, .len = -1, .send = 20});
    RUN("cut off three times", &w, DL_SLOW, 3, 0, {200, .len = -1, .send = 7001, .rc = NET_LOST}, {200, .len = -1, .send = 7001, .rc = NET_LOST}, {200, .len = -1, .send = 7001, .rc = NET_LOST}, {200, .len = 5, .send = 5});
    RUN("the rest without having asked", &w, DL_WRONG, 1, 0, {206, .len = 500, .send = 500});
    RUN("a redirect", &w, DL_OK, 2, 5, {302, .loc = "https://a.example/x"}, {200, .len = 5, .send = 5});
    RUN("a redirect to another host", &w, DL_ADDRESS, 1, 0, {302, .loc = "https://a.example.evil/x"}, {200, .len = 5, .send = 5});
    RUN("a page", &w, DL_BUSY, 1, 0, {200, .type = "text/html; charset=utf-8", .len = 5, .send = 5});
    RUN("404", &w, DL_GONE, 1, 0, {404}); RUN("403, GitHub's limit", &w, DL_BUSY, 1, 0, {403}); RUN("429", &w, DL_BUSY, 1, 0, {429});
    RUN("no internet", &w, DL_OFFLINE, 1, 0, {.rc = NET_OFFLINE});
    g_stop_at = 14000; RUN("stopped on the way", &w, DL_STOPPED, 1, 0, {200, .len = -1, .send = 100000}); g_stop_at = 0;
    net_want_t v = w;
    memcpy(g_file, "\x1f\x8b\x08", 3); v.starts = "\x1f\x8b\x08";
    RUN("the right first bytes", &v, DL_OK, 1, 300, {200, .len = -1, .send = 300}); RUN("too short for its first bytes", &v, DL_WRONG, 1, 0, {200, .len = -1, .send = 2});
    v.starts = "PK"; RUN("other first bytes", &v, DL_BUSY, 1, 0, {200, .len = -1, .send = 300});
    v = w; v.sha256 = "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"; RUN("the SHA-256 of nothing", &v, DL_OK, 1, 0, {200, .len = 0}); RUN("another SHA-256", &v, DL_WRONG, 1, 0, {200, .len = 5, .send = 5});
    v = w; v.url = "https://b.example/x"; RUN("another host from the start", &v, DL_ADDRESS, 0, 0, {200, .len = 5, .send = 5});
    v = w; v.most = 0; RUN("no limit given", &v, DL_WRONG, 0, 0, {200, .len = 5, .send = 5}); v.most = 10; v.size = 11; RUN("a size over the limit", &v, DL_WRONG, 0, 0, {200, .len = 11, .send = 11}); v.size = -1; RUN("a size below 0", &v, DL_WRONG, 0, 0, {200, .len = 11, .send = 11});
    printf("%d checks, %d wrong\n", g_n, g_bad);
    return g_bad != 0;
}
