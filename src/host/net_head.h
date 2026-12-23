/* the header fields of net_fetch.h's net_head_t, for the transports that get them as text lines */
#pragma once
#include "net_fetch.h"
#include <stdlib.h>
#include <string.h>
static int nh_is(const char *line, size_t n, const char *name) {  /* "<name>:", any letter case */
    size_t l = strlen(name);
    if (n <= l || line[l] != ':') return 0;
    for (size_t i = 0; i < l; i++) { char a = line[i], b = name[i]; if (a >= 'A' && a <= 'Z') a += 32; if (b >= 'A' && b <= 'Z') b += 32; if (a != b) return 0; }
    return 1;
}
static void nh_line(net_head_t *h, const char *line, size_t n) {
    static const struct { const char *name; size_t off, size; } f[] = {
#define NH(name, m) {name, offsetof(net_head_t, m), sizeof ((net_head_t *)0)->m}
        NH("Location", location), NH("Content-Type", content_type), NH("Content-Range", content_range), NH("ETag", etag), NH("Last-Modified", last_modified)
#undef NH
    };
    while (n && (line[n - 1] == '\r' || line[n - 1] == '\n' || line[n - 1] == ' ' || line[n - 1] == '\t')) n--;
    const char *c = memchr(line, ':', n);
    if (!c) return;
    const char *v = c + 1, *e = line + n;
    while (v < e && (*v == ' ' || *v == '\t')) v++;
    size_t vn = (size_t)(e - v);
    if (nh_is(line, n, "Content-Length")) {
        int64_t x = 0;
        for (size_t i = 0; i < vn; i++) { if (v[i] < '0' || v[i] > '9' || x > INT64_MAX / 16) { x = -2; break; } x = x * 10 + (v[i] - '0'); }
        h->length = vn ? x : -1;  /* -2: nonsense, never the right size */
        return;
    }
    for (size_t i = 0; i < sizeof f / sizeof *f; i++)
        if (nh_is(line, n, f[i].name)) {
            char *o = (char *)h + f[i].off;
            if (vn >= f[i].size || memchr(v, 0, vn)) { o[0] = 0; return; }
            memcpy(o, v, vn);
            o[vn] = 0;
        }
}
