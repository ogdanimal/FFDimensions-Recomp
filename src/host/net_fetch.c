/* The only net_fetch: the gate first, then the system's own request (net_win.c, net_curl.c, net_mac.m, net_android.c). A redirect comes back to the
 * caller, who asks for the next address here again: so every address passes the gate */
#include "net_fetch.h"
#include "net_gate.h"
#include "packsrc.h"
#include <stdlib.h>
#include <string.h>

void rt_log(const char *fmt, ...);

net_gate_t net_gate(void) {
    static volatile int known;  /* gate + 1. Two threads may both find 0: they read the same */
    if (!known) known = 1 + (int)(getenv("FFD_NO_NET") ? NET_GATE_SHUT : getenv("FFD_NET_LOCAL_ONLY") ? NET_GATE_LOCAL : NET_GATE_OPEN);
    return (net_gate_t)(known - 1);
}
const char *net_gate_name(net_gate_t g) { return g == NET_GATE_SHUT ? "FFD_NO_NET" : g == NET_GATE_LOCAL ? "FFD_NET_LOCAL_ONLY" : "open"; }

static int starts(const char *s, const char *with) {  /* without a look at large and small letters; `with` is small */
    for (; *with; s++, with++) if ((*s >= 'A' && *s <= 'Z' ? *s + 32 : *s) != *with) return 0;
    return 1;
}
static size_t scheme(const char *url) { return !url ? 0 : starts(url, "http://") ? 7 : starts(url, "https://") ? 8 : 0; }
int net_gate_lets(net_gate_t g, const char *url) {
    static const char here[] = "127.0.0.1";
    const size_t at = scheme(url);
    if (g == NET_GATE_OPEN) return 1;
    if (g != NET_GATE_LOCAL || !at) return 0;
    const char *h = url + at;
    const size_t n = strcspn(h, "/?#");  /* host, perhaps a port; with a name or a backslash in it others may read another host there */
    size_t name = n;
    for (size_t i = 0; i < n; i++) if (h[i] == '@' || h[i] == '\\' || (unsigned char)h[i] <= ' ') return 0;
    for (size_t i = 0; i < n; i++) if (h[i] == ':') name = i;  /* the last one */
    if (name < n) {
        long port = 0;
        if (name + 1 == n || n - name > 6) return 0;
        for (size_t i = name + 1; i < n; i++) { if (h[i] < '0' || h[i] > '9') return 0; port = port * 10 + h[i] - '0'; }
        if (port < 1 || port > 65535) return 0;
    }
    return name == sizeof here - 1 && !memcmp(h, here, name);
}
int net_gate_keeps_browser(net_gate_t g, const char *url) {
    if (!scheme(url) || net_gate_lets(g, url)) return 0;
    rt_log("browser: not opened (%s): %s\n", net_gate_name(g), url);
    return 1;
}
#if FFD_NET
int net_fetch(const char *url, int64_t from, const char *if_range, const volatile int *stop, const net_sink_t *sink) {
    const net_gate_t g = net_gate();
    if (!net_gate_lets(g, url)) {
        const char *h = url ? url + scheme(url) : "";
        rt_log("net: refused (%s): %.*s\n", net_gate_name(g), (int)strcspn(h, "/?#"), h);  /* the host only: an address may carry a key */
        return NET_OFFLINE;
    }
    return net_sys_fetch(url, from, if_range, stop, sink);
}
#endif
