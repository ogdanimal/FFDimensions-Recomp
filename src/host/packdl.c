/* see packdl.h */
#include "packdl.h"
void rt_log(const char *fmt, ...);  /* runtime.h (which needs the generated code: not for tools/ci/dl-rules.c) */
#include "../runtime/sha256.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *dl_text(int st) {
    switch (st) {
    case DL_OFFLINE: return "No internet connection.";
    case DL_GONE: return "The download is not available any more.";
    case DL_BUSY: return "Google Drive is not giving out this file right now. Try again tomorrow, or download it in your browser.";
    case DL_WRONG: return "The file is not the one this version expects. It was not used.";
    case DL_SPACE: return "Not enough free space: 300 MB are needed.";
    case DL_CERTIFICATE: return "The secure connection could not be checked. Is your device's date and time right? Some networks (hotel, school) also block this.";
    case DL_LOGIN: return "This network asks for a sign-in before it allows downloads.";
    case DL_SLOW: return "The connection is too slow or was lost.";
    case DL_MEMORY: return "Not enough free memory for the download. Close other programs and try again.";
    case DL_NONE: return "This system can't download from inside the game.";
    }
    return "";
}
#if FFD_NET
/* The text must start with one of the hosts and the slash after it: not "contains", so neither drive.google.com.evil.example nor
 * drive.google.com@evil.example passes. Printable ASCII without space, backslash and quote */
int dl_address_ok(const char *u) {
    static const char *const host[] = {"https://drive.google.com/", "https://drive.usercontent.google.com/"};
    size_t n = strlen(u);
    if (n >= 2048) return 0;
    for (size_t i = 0; i < n; i++) if (u[i] <= 0x20 || u[i] >= 0x7f || u[i] == '\\' || u[i] == '"') return 0;
    for (int i = 0; i < 2; i++) if (!strncmp(u, host[i], strlen(host[i]))) return 1;
#if FFD_TEST_HOOKS && !FFD_PACK_ON  /* TEST: this machine only, the literal address */
    if (!strncmp(u, "http://127.0.0.1:", 17) || !strncmp(u, "https://127.0.0.1:", 18)) {
        const char *p = strchr(u, ':') + 1;
        p = strchr(p, ':') + 1;
        size_t d = strspn(p, "0123456789");
        return d > 0 && d < 6 && p[d] == '/';
    }
#endif
    return 0;
}
typedef struct {
    const pack_source_t *src;
    uint8_t *buf;
    int64_t have, from;        /* from: where this request asked to go on */
    volatile int64_t *got;
    char next[2048], tag[160]; /* a redirect; what If-Range sends */
    int result, status;        /* result: DL_RUN while nothing is decided */
} get_t;
static int on_head(void *u, const net_head_t *h) {
    get_t *g = u;
    char want[96];
    g->status = h->status;
    switch (h->status) {
    case 301: case 302: case 303: case 307: case 308:
        snprintf(g->next, sizeof g->next, "%s", h->location);
        return 1;  /* (its page is not read) */
    case 206:
        snprintf(want, sizeof want, "bytes %lld-%lld/%lld", (long long)g->from, g->src->size - 1, g->src->size);
        if (g->from > 0 && !strcmp(h->content_range, want)) return 0;
        g->result = DL_WRONG;
        return 1;
    case 200:
        g->have = 0; *g->got = 0;  /* from the start, also when the rest was asked for */
        if (!strncmp(h->content_type, "text/html", 9)) { g->result = DL_BUSY; return 1; }  /* Google's page instead of the file */
        if (h->length != -1 && h->length != g->src->size) { g->result = DL_WRONG; return 1; }
        /* for If-Range: a strong ETag, else the date; none: a cut-off download starts again */
        g->tag[0] = 0;
        if (h->etag[0] == '"') snprintf(g->tag, sizeof g->tag, "%s", h->etag);
        else if (h->last_modified[0]) snprintf(g->tag, sizeof g->tag, "%s", h->last_modified);
        return 0;
    case 401: case 407: g->result = DL_LOGIN; return 1;
    case 404: case 410: g->result = DL_GONE; return 1;
    }
    g->result = DL_BUSY;  /* 403, 429, 5xx, anything else */
    return 1;
}
static int on_data(void *u, const void *d, size_t n) {
    get_t *g = u;
    if ((g->status != 200 && g->status != 206) || (int64_t)n > g->src->size - g->have) { g->result = DL_WRONG; return 1; }
    memcpy(g->buf + g->have, d, n);
    g->have += (int64_t)n;
    if (g->have >= 2 && memcmp(g->buf, "PK", 2)) { g->result = DL_BUSY; return 1; }  /* not a zip: some page */
    *g->got = g->have;
    return 0;
}
int dl_get(const pack_source_t *src, net_fetch_fn fetch, const volatile int *stop, volatile int64_t *got, uint8_t **out) {
    get_t g = {.src = src, .got = got};
    char url[2048];
    int lost = 0, hops = 0;
    *out = NULL; *got = 0;
    if (src->size <= 0 || src->size > 200000000 || strlen(src->drive) >= sizeof url) return DL_WRONG;
    if (!(g.buf = malloc((size_t)src->size))) return DL_MEMORY;
    snprintf(url, sizeof url, "%s", src->drive);
    const net_sink_t sink = {on_head, on_data, &g};
    while (g.result == DL_RUN) {
        if (*stop) { g.result = DL_STOPPED; break; }
        if (!dl_address_ok(url)) { rt_log("download: refused address\n"); g.result = DL_BUSY; break; }
        if (!g.tag[0]) g.have = 0;
        g.from = g.have; g.next[0] = 0; g.status = 0;
        int rc = fetch(url, g.from, g.from > 0 ? g.tag : NULL, stop, &sink);
        if (*stop) { g.result = DL_STOPPED; break; }
        rt_log("download: request %d: result %d, status %d, %lld of %lld bytes\n", hops + lost + 1, rc, g.status, (long long)g.have, src->size);
        if (g.result != DL_RUN) break;
        if (g.status >= 301 && g.status <= 308) {
            if (!g.next[0] || ++hops > 5) { g.result = DL_BUSY; break; }
            memcpy(url, g.next, sizeof url);
            continue;
        }
        if (g.status && g.have == src->size) break;  /* all there */
        switch (rc) {
        case NET_OFFLINE: g.result = lost ? DL_SLOW : DL_OFFLINE; break;
        case NET_TIMEOUT: g.result = DL_SLOW; break;
        case NET_CERTIFICATE: g.result = DL_CERTIFICATE; break;
        case NET_LOGIN: g.result = DL_LOGIN; break;
        case NET_NONE: g.result = DL_NONE; break;
        default:  /* the connection ended early: again from here, from the first address on */
            if (++lost >= 3) g.result = DL_SLOW;
            snprintf(url, sizeof url, "%s", src->drive);
            hops = 0;
        }
    }
    if (g.result == DL_RUN) {  /* the finished bytes, never the ones on their way */
        sha256_t s; char hex[65];
        sha256_init(&s); sha256_update(&s, g.buf, (size_t)src->size); sha256_hex(&s, hex);
        g.result = strcmp(hex, src->sha256) ? DL_WRONG : DL_OK;
    }
    if (g.result == DL_OK) *out = g.buf; else free(g.buf);
    return g.result;
}
#else
int dl_address_ok(const char *u) { (void)u; return 0; }
#endif
