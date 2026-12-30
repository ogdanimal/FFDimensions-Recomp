/* What the update asks for and what it believes (src/host/update_job.c), with a made-up GitHub and a made-up system part. No socket, no file.
 * Signatures are made here with a key that is no secret. tools/ci/host-checks.sh builds and runs it, with test hooks */
#include "../../src/host/update_job.h"
#include "../../src/runtime/sha256.h"
#include "../../src/third_party/monocypher/monocypher-ed25519.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int n, bad;
static void is(int ok, const char *what, const char *more) { n++; if (!ok) { bad++; printf("FAILED: %s%s%s\n", what, more ? ": " : "", more ? more : ""); } }
static char g_log[8000];
void rt_log(const char *f, ...) { va_list a; va_start(a, f); const size_t k = strlen(g_log); vsnprintf(g_log + k, sizeof g_log - k, f, a); va_end(a); }
const char k_update_package[] = "FFDimensions-linux-x64-v%s.tar.gz";

/* ---- the made-up system part ---- */
static int g_can, g_unpack, g_try, g_unpacked, g_tried, g_dropped; static char g_ver[30]; static atom_int g_stop; static int g_stop_in;
update_why_t update_sys_can(int64_t s) { (void)s; return (update_why_t)g_can; }
update_why_t update_sys_unpack(const uint8_t *f, size_t len, const char *v, const atom_int *stop, atom_i64 *done) { (void)f; (void)stop; g_unpacked++; snprintf(g_ver, sizeof g_ver, "%s", v); *done = (int64_t)len * 2; if (g_stop_in == 2) g_stop = 1; return (update_why_t)g_unpack; }
update_why_t update_sys_try(const atom_int *stop) { g_tried++; const int s = *stop; if (g_stop_in == 3) g_stop = 1; return s ? UPDATE_BROKEN_OFF : (update_why_t)g_try; }
void update_sys_drop(void) { g_dropped++; }

/* ---- the made-up GitHub ---- */
#define API "https://api.github.com/repos/ogdanimal/FFDimensions-Recomp/releases?per_page=20"
#define DL "https://github.com/ogdanimal/FFDimensions-Recomp/releases/download/"
typedef struct { const char *url; int status; const void *body; size_t len; int rc; const char *loc; } page_t;
static page_t g_pages[12]; static int g_npages; static char g_asked[2000];
static void page(const char *url, const void *body, size_t len) { g_pages[g_npages++] = (page_t){.url = url, .status = 200, .body = body, .len = len}; }
static page_t *of(const char *url) { for (int i = 0; i < g_npages; i++) if (!strcmp(g_pages[i].url, url)) return &g_pages[i]; return NULL; }
static int fake(const char *url, int64_t from, const char *ifr, const atom_int *stop, const net_sink_t *k) {
    (void)from; (void)ifr;
    snprintf(g_asked + strlen(g_asked), sizeof g_asked - strlen(g_asked), "%s\n", url);
    const page_t *p = of(url);
    net_head_t h = {.status = p ? p->status : 404, .length = p ? (int64_t)p->len : 0};
    if (p && p->rc) return p->rc;
    if (p && p->loc) snprintf(h.location, sizeof h.location, "%s", p->loc);
    if (k->head(k->u, &h)) return NET_STOPPED;
    if (g_stop_in == 1) g_stop = 1;
    if (*stop) return NET_STOPPED;
    if (p && p->len && k->data(k->u, p->body, p->len)) return NET_STOPPED;
    return NET_OK;
}
static void b64(const uint8_t *d, size_t len, char *o) {
    static const char a[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (size_t i = 0; i < len; i += 3) { const uint32_t v = (uint32_t)d[i] << 16 | (i + 1 < len ? (uint32_t)d[i + 1] << 8 : 0) | (i + 2 < len ? d[i + 2] : 0); *o++ = a[v >> 18]; *o++ = a[v >> 12 & 63]; *o++ = i + 1 < len ? a[v >> 6 & 63] : '='; *o++ = i + 2 < len ? a[v & 63] : '='; }
    *o = 0;
}
static void sign(uint8_t who, const char *text, char *file, size_t room, char key[60]) {
    uint8_t seed[32], sk[64], pk[32], k[42], s[74], h[64], over[80], all[64]; char a[120], b[100];
    memset(seed, who, 32); crypto_ed25519_key_pair(sk, pk, seed); memcpy(k, "Ed12345678", 10); memcpy(k + 10, pk, 32); if (key) b64(k, 42, key);
    memcpy(s, "ED12345678", 10); crypto_blake2b(h, 64, (const uint8_t *)text, strlen(text)); crypto_ed25519_sign(s + 10, sk, h, 64);
    memcpy(over, s + 10, 64); memcpy(over + 64, "x", 1); crypto_ed25519_sign(all, sk, over, 65); b64(s, 74, a); b64(all, 64, b);
    snprintf(file, room, "untrusted comment: x\n%s\ntrusted comment: x\n%s\n", a, b);
}
static void sha(const void *d, size_t len, char hex[65]) { sha256_t s; sha256_init(&s); sha256_update(&s, d, len); sha256_hex(&s, hex); }
static uint8_t g_pack[5000]; static char g_list[4000], g_sums[1000], g_sig[600], g_notes[5000], g_url[6][200];
static const char *g_v, *g_sv; static int g_files;  /* g_files: bit 0 sums, 1 signature, 2 notes stand in GitHub's list */
static void github(void) {  /* a right release g_v; SHA256SUMS names version g_sv */
    char h[65], hn[65];
    g_npages = 0; g_asked[0] = 0; g_log[0] = 0; g_stop = g_stop_in = 0; g_can = g_unpack = g_try = 0; g_unpacked = g_tried = g_dropped = 0;
    snprintf(g_list, sizeof g_list, "[{\"tag_name\":\"v%s\",\"draft\":false,\"assets\":[{\"name\":\"FFDimensions-linux-x64-v%s.tar.gz\",\"size\":%d}%s%s%s]}]", g_v, g_v, (int)sizeof g_pack,
             g_files & 1 ? ",{\"name\":\"SHA256SUMS\",\"size\":1}" : "", g_files & 2 ? ",{\"name\":\"SHA256SUMS.minisig\",\"size\":1}" : "", g_files & 4 ? ",{\"name\":\"NOTES.txt\",\"size\":1}" : "");
    sha(g_pack, sizeof g_pack, h); sha(g_notes, strlen(g_notes), hn);
    snprintf(g_sums, sizeof g_sums, "%s  FFDimensions-linux-x64-v%s.tar.gz\n%s  NOTES.txt\n", h, g_sv, hn); sign(7, g_sums, g_sig, sizeof g_sig, NULL);
    static const char *const f[4] = {"SHA256SUMS", "SHA256SUMS.minisig", "NOTES.txt", NULL};
    for (int i = 0; i < 3; i++) snprintf(g_url[i], sizeof g_url[i], DL "v%s/%s", g_v, f[i]);
    snprintf(g_url[3], sizeof g_url[3], DL "v%s/FFDimensions-linux-x64-v%s.tar.gz", g_v, g_v);
    page(API, g_list, strlen(g_list)); page(g_url[0], g_sums, strlen(g_sums)); page(g_url[1], g_sig, strlen(g_sig)); page(g_url[2], g_notes, strlen(g_notes)); page(g_url[3], g_pack, sizeof g_pack);
}
static void right(void) { g_v = g_sv = "0.9.7"; g_files = 7; strcpy(g_notes, "- Battles start faster.\n- M\xc3\xbcll\n"); github(); }
static update_found_t F;
static char g_long[5000];
static void look(const char *what, update_state_t st, update_why_t why, int can) {
    char t[300]; update_job_look(fake, "0.9.6", &g_stop, &F);
    snprintf(t, sizeof t, "%s: state %d why %d can %d, expected %d %d %d", what, F.state, F.why, F.can, st, why, can); is(F.state == st && (st == UPDATE_NEWEST || st == UPDATE_IDLE || F.why == why) && F.can == can, t, NULL);
    is(can || (!F.notes[0] || F.sha[0]), what, "notes without a right signature");
}
/* a version kept from an earlier start */
static uint8_t g_keep[100000]; static size_t g_keep_n;
static int kept(const uint8_t *b, size_t n_, const char *own) {  /* in a block of exactly that size, for the memory checker */
    uint8_t *c = malloc(n_ + !n_); memcpy(c, b, n_); g_asked[0] = 0; const int r = update_job_kept(c, n_, own, &F); free(c);
    is(!g_asked[0], "a kept version asks for nothing", g_asked); is(r ? F.state == UPDATE_FOUND && F.kept && F.sha[0] : !F.can && !F.sha[0] && !F.notes[0], "all or nothing", NULL); return r;
}
static void keep_one(void) { free(F.keep); right(); look("again", UPDATE_FOUND, UPDATE_FINE, 1); is(F.keep != NULL && F.keep_n < sizeof g_keep, "it can be kept", NULL); g_keep_n = F.keep_n; memcpy(g_keep, F.keep, g_keep_n); free(F.keep); F.keep = NULL; }
static void load(const char *what, update_why_t want) {
    char t[200]; atom_int phase = 9; atom_i64 done = 9; const update_why_t w = update_job_load(fake, &F, &g_stop, &phase, &done);
    snprintf(t, sizeof t, "%s: %d, expected %d", what, w, want); is(w == want, t, NULL);
    is(w == UPDATE_FINE ? g_unpacked == 1 && g_tried == 1 && !g_dropped && phase == 1 && !strcmp(g_ver, F.r.version) : !g_tried || g_dropped, what, "what the system's part was asked for");
}
int main(void) {
    char key[60], page_[200];
    for (size_t i = 0; i < sizeof g_pack; i++) g_pack[i] = (uint8_t)(i * 7 + i / 251);
    sign(7, "x", g_sig, sizeof g_sig, key); setenv("FFD_UPDATE_TEST_KEY", key, 1); unsetenv("FFD_UPDATE_TEST_URL");
    right(); look("a right release", UPDATE_FOUND, UPDATE_FINE, 1); is(!strcmp(F.r.version, "0.9.7") && F.r.size == sizeof g_pack && !strcmp(F.notes, g_notes) && F.asked, "version, size, notes", F.notes);
    { char want[1000]; snprintf(want, sizeof want, API "\n%s\n%s\n%s\n", g_url[0], g_url[1], g_url[2]); is(!strcmp(g_asked, want), "asked for exactly these", g_asked); }
    g_asked[0] = 0; load("and its package", UPDATE_FINE); { char want[300]; snprintf(want, sizeof want, "%s\n", g_url[3]); is(!strcmp(g_asked, want), "one request for the package", g_asked); }
    right(); g_v = g_sv = "0.9.6"; github(); look("ours is the newest", UPDATE_NEWEST, 0, 0); is(F.asked && !strstr(g_asked, "download"), "nothing else is asked for", g_asked);
    right(); g_files = 0; github(); look("no list of sums", UPDATE_FOUND, UPDATE_UNSIGNED, 0); is(!strstr(g_asked, "download"), "nothing else is asked for", g_asked); load("which is not loaded", UPDATE_NO_SIGNATURE);
    right(); g_files = 1; github(); look("no signature", UPDATE_FOUND, UPDATE_UNSIGNED, 0); right(); g_files = 3; github(); look("no notes", UPDATE_FOUND, UPDATE_FINE, 1); is(!F.notes[0] && !strstr(g_asked, "NOTES"), "none are asked for", F.notes);
    right(); sign(8, g_sums, g_sig, sizeof g_sig, NULL); of(g_url[1])->len = strlen(g_sig); look("signed with another key", UPDATE_FOUND, UPDATE_NOT_OURS, 0); is(strstr(g_log, "does not fit version 0.9.7") != NULL, "the log says so", g_log); load("which is not loaded", UPDATE_NO_SIGNATURE);
    right(); g_sums[0] ^= 1; look("the list changed after it was signed", UPDATE_FOUND, UPDATE_NOT_OURS, 0);
    right(); of(g_url[1])->len = 5000; of(g_url[1])->body = g_long; look("a signature larger than any of ours", UPDATE_FOUND, UPDATE_NOT_OURS, 0);
    right(); g_sv = "0.9.5"; github(); look("an old signed list under a new tag", UPDATE_FOUND, UPDATE_NOT_OURS, 0); is(strstr(g_log, "the signed list has no FFDimensions-linux-x64-v0.9.7.tar.gz") != NULL, "a line of its own in the log", g_log); is(!F.sha[0] && !F.notes[0], "nothing of it is kept", NULL);
    right(); g_notes[3] ^= 1; look("the notes changed", UPDATE_FOUND, UPDATE_FINE, 1); is(!F.notes[0], "they are not shown", F.notes);
    right(); of(g_url[2])->status = 404; look("the notes are missing", UPDATE_FOUND, UPDATE_FINE, 1); right(); of(g_url[0])->status = 404; look("the sums are missing", UPDATE_FOUND, UPDATE_UNSIGNED, 0); right(); of(g_url[1])->status = 404; look("the signature is missing", UPDATE_FOUND, UPDATE_UNSIGNED, 0);
    right(); of(g_url[1])->rc = NET_OFFLINE; look("the internet goes in the middle", UPDATE_FAILED, UPDATE_OFFLINE, 0); right(); of(API)->rc = NET_OFFLINE; look("no internet", UPDATE_FAILED, UPDATE_OFFLINE, 0); is(!F.asked, "the day's look is not used up", NULL);
    right(); of(API)->status = 403; look("GitHub's limit", UPDATE_FAILED, UPDATE_BUSY, 0); is(F.asked, "the day's look is used up", NULL); right(); of(API)->status = 503; look("503", UPDATE_FAILED, UPDATE_BUSY, 0); right(); of(API)->rc = NET_CERTIFICATE; look("a wrong certificate", UPDATE_FAILED, UPDATE_OFFLINE, 0); right(); of(API)->rc = NET_NONE; look("no network library", UPDATE_FAILED, UPDATE_NO_NETWORK_LIBRARY, 0);
    right(); of(API)->body = "<html>"; of(API)->len = 6; look("a page", UPDATE_FAILED, UPDATE_BUSY, 0); right(); of(API)->len--; look("a list cut off", UPDATE_FAILED, UPDATE_BUSY, 0);
    right(); of(API)->status = 302; of(API)->loc = "https://evil.example/x"; look("sent on to another host", UPDATE_FAILED, UPDATE_ADDRESS, 0); is(!strstr(g_asked, "evil"), "it is not asked", g_asked);
    right(); g_stop_in = 1; look("stopped", UPDATE_IDLE, 0, 0);
    static const int no[] = {UPDATE_NO_RIGHTS, UPDATE_NO_ROOM, UPDATE_SECOND_GAME, UPDATE_DRIVE, UPDATE_HIDDEN_COPY}; for (size_t i = 0; i < 5; i++) { right(); g_can = no[i]; look("it can't here", UPDATE_FOUND, (update_why_t)no[i], 0); is(F.notes[0] != 0, "the notes are shown all the same", NULL); }

    /* the package */
    right(); look("again", UPDATE_FOUND, UPDATE_FINE, 1); g_can = UPDATE_NO_ROOM; g_asked[0] = 0; load("no room any more", UPDATE_NO_ROOM); is(!g_asked[0], "nothing is asked for", g_asked);
    right(); look("again", UPDATE_FOUND, UPDATE_FINE, 1); g_pack[9] ^= 1; load("one bit of the package changed", UPDATE_WRONG_FILE); g_pack[9] ^= 1; is(!g_unpacked, "it is not unpacked", NULL);
    right(); look("again", UPDATE_FOUND, UPDATE_FINE, 1); of(g_url[3])->len--; load("the package is shorter", UPDATE_WRONG_FILE); is(!g_unpacked, "it is not unpacked", NULL); right(); look("again", UPDATE_FOUND, UPDATE_FINE, 1); of(g_url[3])->status = 404; load("the package is gone", UPDATE_BUSY);
    right(); look("again", UPDATE_FOUND, UPDATE_FINE, 1); of(g_url[3])->status = 302; of(g_url[3])->loc = "https://release-assets.githubusercontent.com/a?sig=x"; page("https://release-assets.githubusercontent.com/a?sig=x", g_pack, sizeof g_pack); load("GitHub's file host", UPDATE_FINE);
    right(); look("again", UPDATE_FOUND, UPDATE_FINE, 1); g_unpack = UPDATE_DISK; load("the disk is full", UPDATE_DISK); right(); look("again", UPDATE_FOUND, UPDATE_FINE, 1); g_try = UPDATE_REFUSED; load("it does not start", UPDATE_REFUSED); is(g_dropped == 1, "it is taken away again", NULL);
    right(); look("again", UPDATE_FOUND, UPDATE_FINE, 1); g_stop_in = 3; load("cancelled in the last moment of its own check", UPDATE_BROKEN_OFF); is(g_dropped == 1 && g_tried == 1, "taken away again", NULL);
    right(); look("again", UPDATE_FOUND, UPDATE_FINE, 1); g_stop_in = 1; load("stopped while loading", UPDATE_BROKEN_OFF); is(!g_unpacked, "nothing was unpacked", NULL); right(); look("again", UPDATE_FOUND, UPDATE_FINE, 1); g_stop_in = 2; load("stopped after unpacking", UPDATE_BROKEN_OFF); is(g_dropped == 1 && !g_tried, "taken away, not tried", NULL);

    /* kept for the next start: checked as fresh ones */
    keep_one(); is(kept(g_keep, g_keep_n, "0.9.6") && F.can && F.why == UPDATE_FINE && !strcmp(F.r.version, "0.9.7") && F.r.size == sizeof g_pack && !strcmp(F.notes, g_notes), "a kept version", F.notes);
    g_asked[0] = 0; load("and its package", UPDATE_FINE); is(!kept(g_keep, g_keep_n, "0.9.7") && !kept(g_keep, g_keep_n, "0.9.8"), "not when we are that version or a newer one", NULL);
    g_can = UPDATE_NO_ROOM; is(kept(g_keep, g_keep_n, "0.9.6") && !F.can && F.why == UPDATE_NO_ROOM && F.notes[0], "it can't here, by now", NULL); g_can = 0;
    { int in = 0; for (size_t i = 0; i < g_keep_n; i++) in += kept(g_keep, i, "0.9.6"); is(!in, "cut off anywhere", NULL); g_keep[g_keep_n] = '\n'; is(!kept(g_keep, g_keep_n + 1, "0.9.6"), "one byte more", NULL); }
    { int in = 0, size_ = 0; const size_t a = (size_t)(strstr((char *)g_keep, "size=") - (char *)g_keep) + 5, z = a + strcspn((char *)g_keep + a, "\n");  /* the size is GitHub's word, not signed: only shown; the load asks anew */
      for (size_t i = 0; i < g_keep_n; i++) for (int b_ = 0; b_ < 8; b_++) { g_keep[i] ^= (uint8_t)(1 << b_); if (kept(g_keep, g_keep_n, "0.9.6")) { if (i >= a && i < z) size_++; else in++; } g_keep[i] ^= (uint8_t)(1 << b_); }
      is(in == 8 && size_, "one bit changed: only in the size and in the one letter of the signature file's untrusted comment", NULL); }
    { char k2[60]; sign(8, "x", g_sig, sizeof g_sig, k2); setenv("FFD_UPDATE_TEST_KEY", k2, 1); is(!kept(g_keep, g_keep_n, "0.9.6"), "another key", NULL); setenv("FFD_UPDATE_TEST_KEY", key, 1); }
    is(!kept((const uint8_t *)"", 0, "0.9.6") && !kept((const uint8_t *)"x\0y", 3, "0.9.6"), "nothing, or something else", NULL);
    right(); g_files = 3; github(); look("no notes", UPDATE_FOUND, UPDATE_FINE, 1); { uint8_t *b_ = F.keep; const size_t n_ = F.keep_n; F.keep = NULL; is(kept(b_, n_, "0.9.6") && F.can && !F.notes[0], "kept without notes", NULL); free(b_); }
    right(); g_files = 0; github(); look("no signature", UPDATE_FOUND, UPDATE_UNSIGNED, 0); is(!F.keep, "is not kept", NULL);
    right(); of(g_url[2])->rc = NET_OFFLINE; look("the internet goes before the notes", UPDATE_FOUND, UPDATE_FINE, 1); is(F.keep != NULL, "kept without them", NULL); free(F.keep); F.keep = NULL;

    /* addresses */
    static const char *const good[] = {"https://api.github.com/x", "https://github.com/x", "https://release-assets.githubusercontent.com/x?a=b", "https://objects.githubusercontent.com/x"}; for (size_t i = 0; i < 4; i++) is(update_job_address_ok(good[i]), "a host of the list", good[i]);
    static const char *const no_[] = {"", "http://github.com/x", "https://github.com", "https://github.com.evil.example/x", "https://github.com@evil.example/x", "https://github.com:443/x", "https://raw.githubusercontent.com/x", "https://gist.github.com/x", "https://GitHub.com/x", "https://github.com/a b", "https://github.com\\@x/", "http://127.0.0.1:80/x", "https://x/https://github.com/", "https://github.com/\n"};
    for (size_t i = 0; i < sizeof no_ / sizeof *no_; i++) is(!update_job_address_ok(no_[i]), "an address outside the list", no_[i]);
    setenv("FFD_UPDATE_TEST_URL", "http://127.0.0.1:8000", 1); is(update_job_test_server() && update_job_address_ok("http://127.0.0.1:8000/x") && !update_job_address_ok("http://127.0.0.1:80001/x") && !update_job_address_ok("https://github.com/x") && !update_job_address_ok("http://127.0.0.1:8000"), "the test server, and nothing else", NULL);
    setenv("FFD_UPDATE_TEST_URL", "http://127.0.0.1:8000@evil.example", 1); is(!update_job_test_server() && !update_job_address_ok("http://127.0.0.1:8000@evil.example/x"), "an odd test server", NULL); setenv("FFD_UPDATE_TEST_URL", "https://evil.example", 1); is(!update_job_test_server() && !update_job_address_ok("https://evil.example/x"), "a test server that is not this machine", NULL); unsetenv("FFD_UPDATE_TEST_URL");
    is(!strcmp(update_job_page("0.9.7", page_, sizeof page_), "https://github.com/ogdanimal/FFDimensions-Recomp/releases/tag/v0.9.7") && !strcmp(update_job_page("0.9.7/../x", page_, sizeof page_), "https://github.com/ogdanimal/FFDimensions-Recomp/releases") && !strcmp(update_job_page(NULL, page_, sizeof page_), "https://github.com/ogdanimal/FFDimensions-Recomp/releases"), "the page for the browser", page_);

    /* the notes: only plain text */
    static const struct { const char *in, *out; } t[] = {{"a\r\nb\tc\n", "a\nb c\n"}, {"a\xd8\x9c" "b", "ab"}, {"\x1b[31mred", "[31mred"}, {"a\xe2\x80\xae" "b", "ab"}, {"\xef\xbb\xbf" "a", "a"}, {"\xe2\x99\xa5 \xf0\x9f\x98\x80", "\xe2\x99\xa5 \xf0\x9f\x98\x80"}, {"a\xff", ""}, {"a\xc3", ""}, {"\xc0\x80", ""}, {"\xed\xa0\x80", ""}, {"\xf4\x90\x80\x80", ""}, {"a\xc2\x9b" "b", "ab"}};
    for (size_t i = 0; i < sizeof t / sizeof *t; i++) { right(); strcpy(g_notes, t[i].in); github(); look("notes", UPDATE_FOUND, UPDATE_FINE, 1); is(!strcmp(F.notes, t[i].out), "the notes as plain text", F.notes); }
    right(); memset(g_notes, 'a', 4096); g_notes[4096] = 0; github(); look("notes of 4 KB", UPDATE_FOUND, UPDATE_FINE, 1); is(strlen(F.notes) == 4096, "all of them", NULL); g_notes[4096] = 'a'; g_notes[4097] = 0; github(); look("one more", UPDATE_FOUND, UPDATE_FINE, 1); is(!F.notes[0], "none", NULL);
    setenv("FFD_UPDATE_TEST_KEY", "none", 1); right(); look("a build without a key", UPDATE_FOUND, UPDATE_NO_SIGNATURE, 0);
    printf("%d checks, %d wrong\n", n, bad);
    return bad != 0;
}
