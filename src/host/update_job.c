/* see update_job.h */
#include "update_job.h"
#include "packsrc.h"
#include "update_sig.h"
#include "../runtime/sha256.h"
#include "../runtime/testhooks.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void rt_log(const char *fmt, ...);
#define REPO "ogdanimal/FFDimensions-Recomp"
const char *update_job_page(const char *version, char *out, size_t n) {  /* put together here, from a version that passed update_ver_ok */
    if (version && update_ver_ok(version)) snprintf(out, n, "https://github.com/" REPO "/releases/tag/v%s", version);
    else snprintf(out, n, "https://github.com/" REPO "/releases");
    return out;
}
#if FFD_NET
static const char *server(void) {
    const char *e = test_getenv("FFD_UPDATE_TEST_URL");
    return e && !strncmp(e, "http://127.0.0.1:", 17) && strlen(e) > 17 && strlen(e) < 23 && strspn(e + 17, "0123456789") == strlen(e + 17) ? e : NULL;
}
int update_job_test_server(void) { return server() != NULL; }
/* begins with one of the hosts and the slash after it (as dl_address_ok): GitHub's list, a release's file, and where GitHub sends a file's reader on to */
int update_job_address_ok(const char *u) {
    static const char *const host[] = {"https://api.github.com/", "https://github.com/", "https://release-assets.githubusercontent.com/", "https://objects.githubusercontent.com/"};
    const char *t = server();
    const size_t n = strlen(u);
    if (n >= 2048) return 0;
    for (size_t i = 0; i < n; i++) if (u[i] <= 0x20 || u[i] >= 0x7f || u[i] == '\\' || u[i] == '"') return 0;
    if (t) return !strncmp(u, t, strlen(t)) && u[strlen(t)] == '/';
    for (size_t i = 0; i < sizeof host / sizeof *host; i++) if (!strncmp(u, host[i], strlen(host[i]))) return 1;
    return 0;
}
static update_why_t why_of(int dl) {
    switch (dl) {
    case DL_OK: return UPDATE_FINE;
    case DL_OFFLINE: case DL_CERTIFICATE: case DL_LOGIN: return UPDATE_OFFLINE;
    case DL_STOPPED: case DL_SLOW: return UPDATE_BROKEN_OFF;
    case DL_WRONG: return UPDATE_WRONG_FILE;
    case DL_NONE: return UPDATE_NO_NETWORK_LIBRARY;
    case DL_MEMORY: return UPDATE_DISK;
    case DL_ADDRESS: return UPDATE_ADDRESS;
    }
    return UPDATE_BUSY;  /* DL_BUSY, DL_GONE */
}
static int file_of(net_fetch_fn fetch, const char *version, const char *name, int64_t size, int64_t most, const char *sha, const atom_int *stop, atom_i64 *got, uint8_t **out, size_t *len) {
    char url[400];
    const char *t = server();
    if (t) snprintf(url, sizeof url, "%s/download/v%s/%s", t, version, name); else snprintf(url, sizeof url, "https://github.com/" REPO "/releases/download/v%s/%s", version, name);
    const net_want_t w = {.url = url, .address_ok = update_job_address_ok, .size = size, .most = most, .sha256 = sha};
    return net_get(&w, fetch, stop, got, out, len);
}
static void plain(const uint8_t *s, size_t n, char *out, size_t room) {  /* the notes: whole UTF-8 letters and line ends, nothing that could move or colour text; else none at all */
    size_t o = 0;
    out[0] = 0;
    for (size_t i = 0; i < n;) {
        const uint8_t c = s[i];
        const size_t k = c < 0x80 ? 1 : c >= 0xc2 && c < 0xe0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : c >= 0xf0 && c < 0xf5 ? 4 : 0;
        uint32_t v = k == 1 ? c : k == 2 ? c & 31u : k == 3 ? c & 15u : c & 7u;
        if (!k || i + k > n || o + k >= room) { out[0] = 0; return; }
        for (size_t j = 1; j < k; j++) { if ((s[i + j] & 0xc0) != 0x80) { out[0] = 0; return; } v = v << 6 | (s[i + j] & 63u); }
        if ((k == 3 && v < 0x800) || (k == 4 && (v < 0x10000 || v > 0x10ffff)) || (v >= 0xd800 && v < 0xe000)) { out[0] = 0; return; }
        const int tab = v == '\t', drop = (v < 0x20 && v != '\n' && !tab) || (v >= 0x7f && v < 0xa0) || (v >= 0x200b && v <= 0x200f) || (v >= 0x2028 && v <= 0x202e) || (v >= 0x2060 && v <= 0x206f) || v == 0xfeff || v == 0x61c;
        if (tab) out[o++] = ' '; else if (!drop) { memcpy(out + o, s + i, k); o += k; }
        i += k;
    }
    out[o] = 0;
}
/* the signed list must be THIS version's: our package's name in it holds the number of the tag. So an old signed list under a new tag gives nothing */
static int is_signed(update_found_t *o, const uint8_t *b, size_t n, const uint8_t *sig, size_t sig_n, char notes[65]) {
    char name[80];
    snprintf(name, sizeof name, k_update_package, o->r.version);
    notes[0] = 0;
    const int fits = update_sig_ok(b, n, (const char *)sig, sig_n);
    if (fits && update_list_sum((const char *)b, n, name, o->sha)) { if (!update_list_sum((const char *)b, n, "NOTES.txt", notes)) notes[0] = 0; return 1; }
    o->sha[0] = 0;
    if (fits) rt_log("update: the signed list has no %s\n", name); else rt_log("update: the signature does not fit version %s\n", o->r.version);
    return 0;
}
static void can(update_found_t *o) {
    o->why = o->r.size > UPDATE_MOST ? UPDATE_WRONG_FILE : update_sys_can(o->r.size);
    o->can = o->why == UPDATE_FINE;
}
/* a version found stays on the title at the next starts without a request: its files as they came, behind this */
#define KEEP_OUT "FFDimensions update found\nversion=%s\nsize=%lld\nsums=%zu\nsignature=%zu\nnotes=%zu\n\n"
#define KEEP_IN  "FFDimensions update found\nversion=%23[0-9.]\nsize=%15lld\nsums=%6zu\nsignature=%6zu\nnotes=%6zu"
static void keep(update_found_t *o, const uint8_t *b, size_t n, const uint8_t *sig, size_t sig_n, const uint8_t *notes, size_t notes_n) {
    char head[200];
    const int k = snprintf(head, sizeof head, KEEP_OUT, o->r.version, (long long)o->r.size, n, sig_n, notes_n);
    const size_t all = (size_t)k + n + sig_n + notes_n;
    if (all > UPDATE_KEEP_MOST || !(o->keep = malloc(all))) return;
    memcpy(o->keep, head, (size_t)k); memcpy(o->keep + k, b, n); memcpy(o->keep + k + n, sig, sig_n);
    if (notes_n) memcpy(o->keep + k + n + sig_n, notes, notes_n);
    o->keep_n = all;
}
void update_job_look(net_fetch_fn fetch, const char *own, const atom_int *stop, update_found_t *o) {
    char url[200];
    const char *t = server();
    uint8_t *b = NULL, *sig = NULL;
    size_t n = 0, sig_n = 0;
    atom_i64 got = 0;
    memset(o, 0, sizeof *o);
    if (t) snprintf(url, sizeof url, "%s/releases", t); else snprintf(url, sizeof url, "https://api.github.com/repos/" REPO "/releases?per_page=20");
    const net_want_t w = {.url = url, .address_ok = update_job_address_ok, .most = 2 << 20};
    int st = net_get(&w, fetch, stop, &got, &b, &n);
    o->asked = st != DL_OFFLINE && st != DL_STOPPED && st != DL_NONE && st != DL_MEMORY;  /* one a day, also when the answer was no use; without a connection nothing was asked */
    if (st == DL_STOPPED) { o->state = UPDATE_IDLE; return; }
    if (st != DL_OK) { o->state = UPDATE_FAILED; o->why = why_of(st); return; }
    const int k = update_list_newest((const char *)b, n, own, k_update_package, &o->r);
    free(b); b = NULL;
    if (k < 0) { rt_log("update: the list was not understood\n"); o->state = UPDATE_FAILED; o->why = UPDATE_BUSY; return; }
    if (!k) { o->state = UPDATE_NEWEST; return; }
    rt_log("update: version %s is there\n", o->r.version);
    o->state = UPDATE_FOUND; o->why = update_sig_ready() ? UPDATE_UNSIGNED : UPDATE_NO_SIGNATURE;  /* until a signature of ours fits (with a key: not signed yet) */
    if (!o->r.sums || !o->r.signature || !update_sig_ready()) return;  /* only the page, then */
    st = file_of(fetch, o->r.version, "SHA256SUMS", 0, 65536, NULL, stop, &got, &b, &n);
    if (st == DL_OK) st = file_of(fetch, o->r.version, "SHA256SUMS.minisig", 0, 4096, NULL, stop, &got, &sig, &sig_n);
    if (st != DL_OK) {
        free(b); free(sig);
        if (st == DL_STOPPED) o->state = UPDATE_IDLE;
        else if (st == DL_WRONG) o->why = UPDATE_NOT_OURS;  /* (larger than any list or signature of ours) */
        else if (st != DL_GONE) { o->state = UPDATE_FAILED; o->why = why_of(st); }
        return;
    }
    char notes[65];
    const int right = is_signed(o, b, n, sig, sig_n, notes);
    if (!right) o->why = UPDATE_NOT_OURS;
    else {
        uint8_t *t_ = NULL;
        size_t t_n = 0;
        if (o->r.notes && notes[0]) {
            st = file_of(fetch, o->r.version, "NOTES.txt", 0, sizeof o->notes - 1, notes, stop, &got, &t_, &t_n);
            if (st == DL_OK) plain(t_, t_n, o->notes, sizeof o->notes); else { free(t_); t_ = NULL; t_n = 0; }  /* (a failure: a version without notes) */
        }
        keep(o, b, n, sig, sig_n, t_, t_n);
        free(t_);
        can(o);
    }
    free(b); free(sig);
    if (st == DL_STOPPED) { free(o->keep); o->keep = NULL; o->keep_n = 0; o->can = 0; o->state = UPDATE_IDLE; }
}
int update_job_kept(const uint8_t *b, size_t n, const char *own, update_found_t *o) {
    char v[24], head[200], sum[65], got[65];
    long long size;
    size_t a, s, t;
    memset(o, 0, sizeof *o);
    if (n > UPDATE_KEEP_MOST) return 0;
    snprintf(head, sizeof head, "%.*s", (int)(n < 180 ? n : 180), (const char *)b);  /* (ends at a 0) */
    if (sscanf(head, KEEP_IN, v, &size, &a, &s, &t) != 5 || a > n || s > n || t > n || !update_ver_ok(v) || size <= 0) return 0;
    const int k = snprintf(head, sizeof head, KEEP_OUT, v, size, a, s, t);  /* one way of writing it only */
    if (k <= 0 || (size_t)k + a + s + t != n || memcmp(head, b, (size_t)k) || !update_ver_newer(v, own)) return 0;
    snprintf(o->r.version, sizeof o->r.version, "%s", v);
    o->r.size = size; o->r.package = o->r.sums = o->r.signature = 1; o->r.notes = t > 0;
    b += k;
    if (!is_signed(o, b, a, b + a, s, sum)) { memset(o, 0, sizeof *o); return 0; }
    if (t) {
        sha256_t h;
        sha256_init(&h); sha256_update(&h, b + a + s, t); sha256_hex(&h, got);
        if (strcmp(got, sum)) { memset(o, 0, sizeof *o); return 0; }
        plain(b + a + s, t, o->notes, sizeof o->notes);
    }
    o->state = UPDATE_FOUND; o->kept = 1;
    can(o);
    return 1;
}
update_why_t update_job_load(net_fetch_fn fetch, const update_found_t *f, const atom_int *stop, atom_int *phase, atom_i64 *done) {
    char name[80];
    uint8_t *b = NULL;
    size_t n = 0;
    *phase = 0; *done = 0;
    if (!f->can || strlen(f->sha) != 64 || f->r.size <= 0 || f->r.size > UPDATE_MOST) return UPDATE_NO_SIGNATURE;
    update_why_t w = update_sys_can(f->r.size);  /* again: hours may have gone by */
    if (w != UPDATE_FINE) return w;
    snprintf(name, sizeof name, k_update_package, f->r.version);
    const int st = file_of(fetch, f->r.version, name, f->r.size, UPDATE_MOST, f->sha, stop, done, &b, &n);
    if (st != DL_OK) return why_of(st);
    *done = 0; *phase = 1;
    w = update_sys_unpack(b, n, f->r.version, stop, done);
    free(b);
    if (w != UPDATE_FINE) return w;
    w = *stop ? UPDATE_BROKEN_OFF : update_sys_try(stop);
    if (w == UPDATE_FINE && *stop) w = UPDATE_BROKEN_OFF;  /* cancelled in its last moment: nobody would take the new version away */
    if (w != UPDATE_FINE) update_sys_drop();
    return w;
}
#else
int update_job_address_ok(const char *u) { (void)u; return 0; }
int update_job_test_server(void) { return 0; }
#endif
