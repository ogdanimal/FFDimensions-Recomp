/* see net_get.h */
#include "net_get.h"
#include "packsrc.h"
#if FFD_NET
#include "../runtime/sha256.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void rt_log(const char *fmt, ...);  /* runtime.h (which needs the generated code: not for tools/ci) */
typedef struct {
    const net_want_t *w;
    uint8_t *buf;
    size_t cap;
    int64_t have, from, length;  /* from: where this request asked to go on; length: what this answer says it has */
    volatile int64_t *got;
    char next[2048], tag[160];   /* a redirect; what If-Range sends */
    int result, status;          /* result: DL_RUN while nothing is decided */
} get_t;
static int on_head(void *u, const net_head_t *h) {
    get_t *g = u;
    const int64_t size = g->w->size;
    char want[96];
    g->status = h->status; g->length = h->length;
    switch (h->status) {
    case 301: case 302: case 303: case 307: case 308:
        snprintf(g->next, sizeof g->next, "%s", h->location);
        return 1;  /* (its page is not read) */
    case 206:
        snprintf(want, sizeof want, "bytes %lld-%lld/%lld", (long long)g->from, (long long)size - 1, (long long)size);
        if (g->from > 0 && !strcmp(h->content_range, want)) return 0;
        g->result = DL_WRONG;
        return 1;
    case 200:
        g->have = 0; *g->got = 0;  /* from the start, also when the rest was asked for */
        if (!strncmp(h->content_type, "text/html", 9)) { g->result = DL_BUSY; return 1; }  /* a page instead of the file */
        if (h->length != -1 && (size ? h->length != size : h->length < 0 || h->length > g->w->most)) { g->result = DL_WRONG; return 1; }
        /* for If-Range: a strong ETag, else the date; none: a cut-off download starts again */
        g->tag[0] = 0;
        if (!size) return 0;
        if (h->etag[0] == '"') snprintf(g->tag, sizeof g->tag, "%s", h->etag);
        else if (h->last_modified[0]) snprintf(g->tag, sizeof g->tag, "%s", h->last_modified);
        return 0;
    case 401: case 407: g->result = DL_LOGIN; return 1;
    case 404: case 410: g->result = DL_GONE; return 1;
    }
    g->result = DL_BUSY;  /* 403, 429, 5xx, anything else */
    return 1;
}
static int not_it(const get_t *g) {  /* the first bytes are another file's */
    const size_t n = g->w->starts ? strlen(g->w->starts) : 0;
    return n && (size_t)g->have >= n && memcmp(g->buf, g->w->starts, n);
}
static int on_data(void *u, const void *d, size_t n) {
    get_t *g = u;
    const int64_t most = g->w->size ? g->w->size : g->w->most;
    if ((g->status != 200 && g->status != 206) || n > (uint64_t)(most - g->have)) { g->result = DL_WRONG; return 1; }
    if ((size_t)g->have + n > g->cap) {  /* only when the size is not known */
        size_t cap = g->cap * 2 > (size_t)g->have + n ? g->cap * 2 : (size_t)g->have + n;
        if (cap > (size_t)most) cap = (size_t)most;
        uint8_t *b = realloc(g->buf, cap);
        if (!b) { g->result = DL_MEMORY; return 1; }
        g->buf = b; g->cap = cap;
    }
    memcpy(g->buf + g->have, d, n);
    g->have += (int64_t)n;
    if (not_it(g)) { g->result = DL_BUSY; return 1; }  /* some page */
    *g->got = g->have;
    return 0;
}
int net_get(const net_want_t *w, net_fetch_fn fetch, const volatile int *stop, volatile int64_t *got, uint8_t **out, size_t *len) {
    get_t g = {.w = w, .got = got};
    char url[2048];
    int lost = 0, hops = 0;
    *out = NULL; *got = 0; if (len) *len = 0;
    if (w->size < 0 || w->most <= 0 || w->size > w->most || strlen(w->url) >= sizeof url) return DL_WRONG;
    g.cap = w->size ? (size_t)w->size : w->most < 65536 ? (size_t)w->most : 65536;
    if (!(g.buf = malloc(g.cap))) return DL_MEMORY;
    snprintf(url, sizeof url, "%s", w->url);
    const net_sink_t sink = {on_head, on_data, &g};
    while (g.result == DL_RUN) {
        if (*stop) { g.result = DL_STOPPED; break; }
        if (!w->address_ok(url)) { rt_log("download: refused address\n"); g.result = DL_ADDRESS; break; }
        if (!g.tag[0]) g.have = 0;
        g.from = g.have; g.next[0] = 0; g.status = 0; g.length = -1;
        int rc = fetch(url, g.from, g.from > 0 ? g.tag : NULL, stop, &sink);
        if (*stop) { g.result = DL_STOPPED; break; }
        rt_log("download: request %d: result %d, status %d, %lld of %lld bytes\n", hops + lost + 1, rc, g.status, (long long)g.have, (long long)w->size);
        if (g.result != DL_RUN) break;
        if (g.status >= 301 && g.status <= 308) {
            if (!g.next[0] || ++hops > 5) { g.result = DL_BUSY; break; }
            memcpy(url, g.next, sizeof url);
            continue;
        }
        if (g.status && (w->size ? g.have == w->size : rc == NET_OK && (g.length < 0 || g.have == g.length))) break;  /* all there */
        switch (rc) {
        case NET_OFFLINE: g.result = lost ? DL_SLOW : DL_OFFLINE; break;
        case NET_TIMEOUT: g.result = DL_SLOW; break;
        case NET_CERTIFICATE: g.result = DL_CERTIFICATE; break;
        case NET_LOGIN: g.result = DL_LOGIN; break;
        case NET_NONE: g.result = DL_NONE; break;
        default:  /* the connection ended early: again from here, from the first address on */
            if (++lost >= 3) g.result = DL_SLOW;
            snprintf(url, sizeof url, "%s", w->url);
            hops = 0;
        }
    }
    if (g.result == DL_RUN && w->starts && (size_t)g.have < strlen(w->starts)) g.result = DL_WRONG;
    if (g.result == DL_RUN && w->sha256) {  /* the finished bytes, never the ones on their way */
        sha256_t s; char hex[65];
        sha256_init(&s); sha256_update(&s, g.buf, (size_t)g.have); sha256_hex(&s, hex);
        if (strcmp(hex, w->sha256)) g.result = DL_WRONG;
    }
    if (g.result != DL_RUN) { free(g.buf); return g.result; }
    *out = g.buf; if (len) *len = (size_t)g.have;
    return DL_OK;
}
#endif
