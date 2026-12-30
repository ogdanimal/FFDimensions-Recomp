/* The gate in front of the internet (src/host/net_gate.h, net_fetch.c) with a made-up system part: no socket. tools/ci/host-checks.sh builds it and runs it
 * five times: no switch, FFD_NO_NET, FFD_NET_LOCAL_ONLY, both, and FFD_NO_NET empty. Argument: the gate that must be read then (0 open, 1 local, 2 shut) */
#include "../../src/host/net_fetch.h"
#include "../../src/host/net_gate.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char g_log[4000];
static int g_sent, g_n, g_bad;
void rt_log(const char *f, ...) { va_list a; va_start(a, f); vsnprintf(g_log, sizeof g_log, f, a); va_end(a); }
int net_sys_fetch(const char *url, int64_t from, const char *if_range, const volatile int *stop, const net_sink_t *sink) { (void)url; (void)from; (void)if_range; (void)stop; (void)sink; g_sent++; return NET_OK; }
static void is(int ok, const char *what, const char *url) { g_n++; if (!ok) { g_bad++; printf("FAILED: %s: %s\n", what, url ? url : "NULL"); } }

int main(int c, char **v) {
    static const char *const here[] = {"http://127.0.0.1:8000/ok", "https://127.0.0.1/x", "http://127.0.0.1", "http://127.0.0.1:1?x", "http://127.0.0.1#x", "HTTP://127.0.0.1:65535/", "https://127.0.0.1/a@b:c\\d"};
    static const char *const out[] = {"https://127.0.0.1.example.com/", "https://127.0.0.1@example.com/", "https://x@127.0.0.1/", "https://127.0.0.1:80@example.com/", "https://127.0.0.1\\@example.com/",
        "https://example.com\\@127.0.0.1/", "https://example.com/127.0.0.1", "https://example.com#127.0.0.1", "https://example.com?127.0.0.1", "https://example.com:127.0.0.1/", "https://a127.0.0.1/", "https://127.0.0.10/",
        "https://localhost/", "https://127.1/", "https://2130706433/", "https://0x7f000001/", "https://0177.0.0.1/", "https://127.0.0.1./", "https://[::1]/", "https://[::ffff:127.0.0.1]/", "https://127.0.0.2/", "https://0.0.0.0/",
        "http://127.0.0.1:/x", "http://127.0.0.1:0/", "http://127.0.0.1:65536/", "http://127.0.0.1:99999999999999999999/", "http://127.0.0.1:80:90/", "http://127.0.0.1:8a/", "http://127.0.0.1:-1/", "http://127.0.0.1:+80/",
        "http:// 127.0.0.1/", "http://127.0.0.1 /", "http://127.0.0.1\t/", "http://127.0.0.1\n.example.com/", " http://127.0.0.1/", "http:///127.0.0.1/", "http:/127.0.0.1/", "http:127.0.0.1", "//127.0.0.1/", "127.0.0.1", "127.0.0.1:80/",
        "ftp://127.0.0.1/", "file://127.0.0.1/x", "httpsx://127.0.0.1/", "https://", "http", "", NULL};
    const int nh = sizeof here / sizeof *here, no = sizeof out / sizeof *out, want = c > 1 ? atoi(v[1]) : 0;
    for (int i = 0; i < nh; i++) { is(net_gate_lets(NET_GATE_LOCAL, here[i]), "this machine is refused", here[i]); is(!net_gate_lets(NET_GATE_SHUT, here[i]), "passes a shut gate", here[i]); is(net_gate_lets(NET_GATE_OPEN, here[i]), "refused by an open gate", here[i]); }
    for (int i = 0; i < no; i++) { is(!net_gate_lets(NET_GATE_LOCAL, out[i]), "another machine passes", out[i]); is(!net_gate_lets(NET_GATE_SHUT, out[i]), "passes a shut gate", out[i]); is(net_gate_lets(NET_GATE_OPEN, out[i]), "refused by an open gate", out[i]); }
    /* what this run's environment says, through net_fetch itself: a refused address never reaches the system's part, and the log names the host, not the rest */
    is((int)net_gate() == want, "the environment's gate is read wrong", net_gate_name(net_gate()));
    static const char far[] = "https://example.com/file?key=secret", near_[] = "http://127.0.0.1:8000/ok";
    int r = net_fetch(far, 0, NULL, NULL, NULL);
    is(want ? r == NET_OFFLINE && !g_sent : r == NET_OK && g_sent == 1, "net_fetch, an address outside", far);
    is(want ? strstr(g_log, "example.com") && strstr(g_log, want == 2 ? "(FFD_NO_NET)" : "(FFD_NET_LOCAL_ONLY)") && !strstr(g_log, "secret") : !g_log[0], "the log's line", g_log);
    g_sent = 0; r = net_fetch(near_, 0, NULL, NULL, NULL);
    is(want == 2 ? r == NET_OFFLINE && !g_sent : r == NET_OK && g_sent == 1, "net_fetch, this machine", near_);
    g_sent = 0; if (want) is(net_fetch(NULL, 0, NULL, NULL, NULL) == NET_OFFLINE && !g_sent, "net_fetch without an address", NULL);
    /* the browser: a folder opens as before, a page of the internet does not */
    g_log[0] = 0;
    is(!net_gate_keeps_browser(net_gate(), "file:///games/pictures"), "a folder is kept shut", "file://");
    is(!g_log[0], "a line about a folder", g_log);
    is(net_gate_keeps_browser(net_gate(), "https://github.com/x") == (want != 0), "the browser", "https://github.com/x");
    is(want ? strstr(g_log, "https://github.com/x") != NULL : !g_log[0], "the browser's line", g_log);
    printf("%d checks, %d wrong\n", g_n, g_bad);
    return g_bad != 0;
}
