/* The download's rules (src/host/packdl.c) against a made-up network: no socket, no game files. tools/ci/host-checks.sh builds and runs it */
#include "../../src/host/packdl.h"
#include "../../src/host/net_head.h"
#include "../../src/runtime/sha256.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
void rt_log(const char *f, ...) { (void)f; }
static int g_bad, g_n;
static void check(int ok, const char *what) { g_n++; if (!ok) { g_bad++; printf("FAILED: %s\n", what); } }

#define SIZE 100000
#define F "https://drive.usercontent.google.com/f"
static uint8_t g_file[SIZE];
static char g_sha[65];
static pack_source_t g_src = {.drive = "https://drive.google.com/start", .page = "", .size = SIZE};
/* one step = the answer to one request */
typedef struct { int status; const char *loc, *type, *etag, *mod, *range; long long len; long long send; int rc; int junk; long long want_from; const char *want_if; } step_t;
static const step_t *g_s; static int g_steps, g_at; static int *g_stop_at; static volatile int g_stop; static const char *g_order; static char g_urls[4096];
#define NOLEN -1
#define FULL -9  /* from the asked place to the end */
static int fake(const char *url, int64_t from, const char *ifr, const volatile int *stop, const net_sink_t *k) {
    snprintf(g_urls + strlen(g_urls), sizeof g_urls - strlen(g_urls), "%s|", url);
    if (g_at >= g_steps) { g_order = "more requests than expected"; return NET_OFFLINE; }
    const step_t *s = &g_s[g_at++];
    if (s->want_from != from) g_order = "asked for another place";
    if ((s->want_if != NULL) != (ifr != NULL) || (ifr && strcmp(ifr, s->want_if))) g_order = "another If-Range";
    if (!s->status) return s->rc;
    net_head_t h = {.status = s->status, .length = s->len == FULL ? SIZE - (s->status == 206 ? from : 0) : s->len};
#define CP(f, v) if (v) snprintf(h.f, sizeof h.f, "%s", v)
    CP(location, s->loc); CP(content_type, s->type); CP(etag, s->etag); CP(last_modified, s->mod); CP(content_range, s->range);
    if (k->head(k->u, &h)) return NET_STOPPED;
    int64_t a = s->status == 206 ? from : 0, n = s->send == FULL ? SIZE - a : s->send;
    static uint8_t junk[4096];
    if (s->junk) { memset(junk, '<', sizeof junk); return k->data(k->u, junk, sizeof junk) ? NET_STOPPED : s->rc; }
    while (n > 0) {
        size_t c = n > 7001 ? 7001 : (size_t)n;
        if (a + (int64_t)c > SIZE) { if (k->data(k->u, junk, c)) return NET_STOPPED; }  /* more than the file has */
        else if (k->data(k->u, g_file + a, c)) return NET_STOPPED;
        a += (int64_t)c; n -= (int64_t)c;
        if (g_stop_at && a >= *g_stop_at) g_stop = 1;
        if (*stop) return NET_STOPPED;
    }
    return s->rc;
}
static void run(const char *name, int want, int used, const step_t *s, int n) {
    uint8_t *out = NULL; volatile int64_t got = 0; char t[300];
    g_s = s; g_steps = n; g_at = 0; g_order = NULL; g_stop = 0; g_urls[0] = 0;
    int r = dl_get(&g_src, fake, &g_stop, &got, &out);
    snprintf(t, sizeof t, "%s: result %d, expected %d", name, r, want); check(r == want, t);
    snprintf(t, sizeof t, "%s: %d requests, expected %d", name, g_at, used); check(g_at == used, t);
    snprintf(t, sizeof t, "%s: %s", name, g_order ? g_order : ""); check(!g_order, t);
    snprintf(t, sizeof t, "%s: the bytes", name); check((out != NULL) == (r == DL_OK) && (!out || !memcmp(out, g_file, SIZE)), t);
    free(out);
}
#define RUN(name, want, used, ...) do { const step_t s[] = {__VA_ARGS__}; run(name, want, used, s, (int)(sizeof s / sizeof *s)); } while (0)
#define OKAY {200, .etag = "\"a\"", .len = SIZE, .send = FULL}
#define CUT(k) {200, .etag = "\"a\"", .len = SIZE, .send = k, .rc = NET_LOST}

int main(void) {
    static const struct { const char *in, *hex; } sha[] = {  /* the standard's test values */
        {"", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"}, {"abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
        {"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"}};
    for (int i = 0; i < 3; i++) { sha256_t s; char h[65]; sha256_init(&s); sha256_update(&s, (const uint8_t *)sha[i].in, strlen(sha[i].in)); sha256_hex(&s, h); check(!strcmp(h, sha[i].hex), "SHA-256 test value"); }
    { sha256_t s; char h[65]; sha256_init(&s); for (int i = 0; i < 1000; i++) { uint8_t b[1000]; memset(b, 'a', 1000); sha256_update(&s, b, 1000); } sha256_hex(&s, h);
      check(!strcmp(h, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"), "SHA-256 of a million a"); }

    static const char *const good[] = {"https://drive.google.com/", "https://drive.google.com/uc?id=a_b-C&export=download", "https://drive.usercontent.google.com/download?id=x&confirm=t"};
    static const char *const bad[] = {"", "/download?id=x", "download", "//drive.google.com/x", "http://drive.google.com/x", "https://drive.google.com", "https://drive.google.com.evil.example/x",
        "https://drive.google.com@evil.example/x", "https://drive.google.com:443/x", "https://evil.example/https://drive.google.com/", "https://evil.example/?u=https://drive.google.com/", "HTTPS://drive.google.com/x",
        "https://DRIVE.google.com/x", " https://drive.google.com/x", "https://drive.google.com/a b", "https://drive.google.com/a\\b", "https://drive.google.com/a\"b", "https://drive.google.com/a\r\nX: y", "https://drive.google.com/\xc3\xa4",
        "https://drive.google.com\\@evil.example/", "https://xdrive.google.com/", "https://accounts.google.com/", "https://www.google.com/", "file:///etc/passwd", "ftp://drive.google.com/x", "https://docs.google.com/x",
        "http://127.0.0.1/x", "http://127.0.0.1:80@evil.example/", "http://127.0.0.1:x/", "http://127.0.0.2:80/", "http://localhost:80/", "https://drive.usercontent.google.com.evil.example/"};
    for (size_t i = 0; i < sizeof good / sizeof *good; i++) check(dl_address_ok(good[i]), good[i]);
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) check(!dl_address_ok(bad[i]), bad[i][0] ? bad[i] : "the empty address");
    { static char l[3000]; memset(l, 'a', 2999); memcpy(l, "https://drive.google.com/", 25); check(!dl_address_ok(l), "an address of 2999 characters"); }

    net_head_t h = {.length = -1};
#define L(s) nh_line(&h, s, strlen(s))
    L("content-length: 41\r\n"); L("LOCATION:  https://x/ \r\n"); L("ETag: \"q\""); check(h.length == 41 && !strcmp(h.location, "https://x/") && !strcmp(h.etag, "\"q\""), "header lines");
    L("Content-Length: 12x"); check(h.length == -2, "a length that is no number"); L("Content-Length: 99999999999999999999999"); check(h.length == -2, "a length too long for a number");
    L("Content-Length: -5"); check(h.length == -2, "a negative length"); L("Content-Length:"); check(h.length == -1, "an empty length");
    { static char l[3100] = "Location: https://drive.google.com/"; memset(l + 35, 'a', 3000); L(l); check(!h.location[0], "a Location longer than its field"); }

    for (int i = 0; i < SIZE; i++) g_file[i] = (uint8_t)(i * 7 + i / 251);
    memcpy(g_file, "PK\3\4", 4);
    { sha256_t s; sha256_init(&s); sha256_update(&s, g_file, SIZE); sha256_hex(&s, g_sha); g_src.sha256 = g_sha; }

    RUN("plain", DL_OK, 1, OKAY);
    RUN("no length", DL_OK, 1, {200, .len = NOLEN, .send = FULL});
    RUN("one redirect", DL_OK, 2, {303, .loc = F, .len = 0}, OKAY); check(!strcmp(g_urls, "https://drive.google.com/start|" F "|"), "the redirect's address is used");
    RUN("five redirects", DL_OK, 6, {301, .loc = F}, {302, .loc = F}, {303, .loc = F}, {307, .loc = F}, {308, .loc = F}, OKAY);
    RUN("six redirects", DL_BUSY, 6, {302, .loc = F}, {302, .loc = F}, {302, .loc = F}, {302, .loc = F}, {302, .loc = F}, {302, .loc = F}, OKAY);
    RUN("redirect to another host", DL_ADDRESS, 1, {302, .loc = "https://drive.google.com.evil.example/x"}, OKAY);
    RUN("redirect to http", DL_ADDRESS, 1, {302, .loc = "http://drive.google.com/x"}, OKAY);
    RUN("redirect to a login page", DL_ADDRESS, 1, {302, .loc = "https://accounts.google.com/x"}, OKAY);
    RUN("relative redirect", DL_ADDRESS, 1, {302, .loc = "/x"}, OKAY);
    RUN("redirect without an address", DL_BUSY, 1, {302}, OKAY);
    RUN("300", DL_BUSY, 1, {300, .loc = F}, OKAY); RUN("304", DL_BUSY, 1, {304}, OKAY); RUN("305", DL_BUSY, 1, {305, .loc = F}, OKAY);
    RUN("401", DL_LOGIN, 1, {401}, OKAY); RUN("407", DL_LOGIN, 1, {407}, OKAY); RUN("login by the transport", DL_LOGIN, 1, {.rc = NET_LOGIN}, OKAY);
    RUN("403", DL_BUSY, 1, {403}, OKAY); RUN("404", DL_GONE, 1, {404}, OKAY); RUN("410", DL_GONE, 1, {410}, OKAY); RUN("429", DL_BUSY, 1, {429}, OKAY); RUN("500", DL_BUSY, 1, {500}, OKAY); RUN("503", DL_BUSY, 1, {503}, OKAY);
    RUN("204", DL_BUSY, 1, {204}, OKAY);
    RUN("a web page", DL_BUSY, 1, {200, .type = "text/html; charset=utf-8", .len = 900}, OKAY);
    RUN("a page that calls itself a file", DL_BUSY, 1, {200, .type = "application/octet-stream", .len = NOLEN, .junk = 1}, OKAY);
    RUN("another length", DL_WRONG, 1, {200, .len = SIZE - 1, .send = FULL}, OKAY); RUN("a length that is no number", DL_WRONG, 1, {200, .len = -2, .send = FULL}, OKAY);
    RUN("one byte more", DL_WRONG, 1, {200, .len = NOLEN, .send = SIZE + 1}, OKAY);
    RUN("cut off, then the rest", DL_OK, 2, CUT(70010), {206, .range = "bytes 70010-99999/100000", .len = FULL, .send = FULL, .want_from = 70010, .want_if = "\"a\""});
    RUN("ended early without an error", DL_OK, 2, {200, .etag = "\"a\"", .len = SIZE, .send = 14002}, {206, .range = "bytes 14002-99999/100000", .len = FULL, .send = FULL, .want_from = 14002, .want_if = "\"a\""});
    RUN("cut off, the rest through a redirect", DL_OK, 4, {302, .loc = F}, CUT(7001), {302, .loc = F, .want_from = 7001, .want_if = "\"a\""}, {206, .range = "bytes 7001-99999/100000", .len = FULL, .send = FULL, .want_from = 7001, .want_if = "\"a\""});
    RUN("cut off, the server starts again", DL_OK, 2, CUT(70010), {200, .etag = "\"b\"", .len = SIZE, .send = FULL, .want_from = 70010, .want_if = "\"a\""});
    RUN("cut off, no mark to go on", DL_OK, 2, {200, .len = SIZE, .send = 70010, .rc = NET_LOST}, {200, .len = SIZE, .send = FULL});
    RUN("a weak ETag is no mark, the date is", DL_OK, 2, {200, .etag = "W/\"a\"", .mod = "Tue, 22 Dec 2026", .len = SIZE, .send = 70010, .rc = NET_LOST},
        {206, .range = "bytes 70010-99999/100000", .len = FULL, .send = FULL, .want_from = 70010, .want_if = "Tue, 22 Dec 2026"});
#define PART(r) RUN("the rest from another place: " r, DL_WRONG, 2, CUT(70010), {206, .range = r, .len = FULL, .send = FULL, .want_from = 70010, .want_if = "\"a\""})
    PART("bytes 70009-99999/100000"); PART("bytes 70010-99998/100000"); PART("bytes 70010-99999/100001"); PART("bytes 70010-99999/*"); PART(""); PART("bytes 0-99999/100000");
    RUN("the rest without having asked", DL_WRONG, 1, {206, .range = "bytes 0-99999/100000", .len = SIZE, .send = FULL}, OKAY);
    RUN("cut off three times", DL_SLOW, 3, CUT(7001), {206, .range = "bytes 7001-99999/100000", .len = FULL, .send = 7001, .rc = NET_LOST, .want_from = 7001, .want_if = "\"a\""},
        {206, .range = "bytes 14002-99999/100000", .len = FULL, .send = 7001, .rc = NET_LOST, .want_from = 14002, .want_if = "\"a\""}, OKAY);
    RUN("no internet", DL_OFFLINE, 1, {.rc = NET_OFFLINE}, OKAY); RUN("internet gone after a cut", DL_SLOW, 2, CUT(7001), {.rc = NET_OFFLINE, .want_from = 7001, .want_if = "\"a\""});
    RUN("too slow", DL_SLOW, 1, {.rc = NET_TIMEOUT}, OKAY); RUN("certificate", DL_CERTIFICATE, 1, {.rc = NET_CERTIFICATE}, OKAY); RUN("no library", DL_NONE, 1, {.rc = NET_NONE}, OKAY);
    RUN("certificate at the second address", DL_CERTIFICATE, 2, {302, .loc = F}, {.rc = NET_CERTIFICATE});
    g_file[SIZE - 1] ^= 1;
    RUN("right size, one bit different", DL_WRONG, 1, OKAY);
    g_file[SIZE - 1] ^= 1;
    for (int at = 1; at < SIZE; at += 20000) { g_stop_at = &at; RUN("stopped on the way", DL_STOPPED, 1, OKAY, OKAY); g_stop_at = NULL; }
    g_src.size = 0; RUN("no size in the build", DL_WRONG, 0, OKAY); g_src.size = 300000000; RUN("a size over the limit", DL_WRONG, 0, OKAY); g_src.size = SIZE;
    g_src.drive = "https://evil.example/x"; RUN("another host in the build", DL_ADDRESS, 0, OKAY);
    for (int i = DL_OFFLINE; i <= DL_MEMORY; i++) check(dl_text(i)[0] != 0, "a text for every failure");
    printf("download rules: %d checks, %d failed\n", g_n, g_bad);
    return g_bad != 0;
}
