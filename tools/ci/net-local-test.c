/* The request to a test server on this computer (net_curl.c, a test build that has the pack's address): it is allowed, and no proxy is asked, whatever the
 * environment says. Two small servers here: the right one and the "proxy". Linux, needs libcurl. tools/ci/host-checks.sh builds and runs it */
#include "../../src/host/net_fetch.h"
#include <arpa/inet.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
void rt_log(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); }
typedef struct { int fd, port; volatile int asked; const char *says; } srv_t;
static void *serve(void *u) {
    srv_t *s = u;
    for (;;) {
        char b[4096];
        const int c = accept(s->fd, NULL, NULL);
        if (c < 0) return NULL;
        s->asked++;
        if (read(c, b, sizeof b) > 0) dprintf(c, "HTTP/1.1 200 OK\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n%s", strlen(s->says), s->says);
        close(c);
    }
}
static void up(srv_t *s, const char *says) {
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    socklen_t n = sizeof a;
    pthread_t t;
    s->says = says; s->fd = socket(AF_INET, SOCK_STREAM, 0);
    if (bind(s->fd, (struct sockaddr *)&a, sizeof a) || listen(s->fd, 5) || getsockname(s->fd, (struct sockaddr *)&a, &n) || pthread_create(&t, NULL, serve, s)) { perror("server"); exit(2); }
    s->port = ntohs(a.sin_port);
}
static char g_got[100];
static int on_head(void *u, const net_head_t *h) { *(int *)u = h->status; return 0; }
static int on_data(void *u, const void *b, size_t n) { (void)u; const size_t k = strlen(g_got); if (k + n < sizeof g_got) { memcpy(g_got + k, b, n); g_got[k + n] = 0; } return 0; }
int main(void) {
    static srv_t right, proxy;
    char url[60], p[60];
    int status = 0, bad = 0;
    volatile int stop = 0;
    up(&right, "right"); up(&proxy, "proxy");
    snprintf(p, sizeof p, "http://127.0.0.1:%d", proxy.port); snprintf(url, sizeof url, "http://127.0.0.1:%d/x", right.port);
    setenv("http_proxy", p, 1); setenv("all_proxy", p, 1); setenv("https_proxy", p, 1); unsetenv("no_proxy"); unsetenv("NO_PROXY");
    const net_sink_t k = {on_head, on_data, &status};
    int r = net_sys_fetch(url, 0, NULL, &stop, &k);
    if (r == NET_NONE) { puts("no usable libcurl here: not checked"); return 0; }
    if (r != NET_OK || status != 200 || strcmp(g_got, "right") || right.asked != 1 || proxy.asked) { bad++; printf("FAILED: answer %d, status %d, \"%s\", server asked %d times, proxy %d\n", r, status, g_got, right.asked, proxy.asked); }
    g_got[0] = 0;
    r = net_sys_fetch("http://127.0.0.2:9/x", 0, NULL, &stop, &k);  /* any other address without a certificate: refused before a byte goes out */
    if (r == NET_OK || g_got[0] || proxy.asked) { bad++; printf("FAILED: http to another address: answer %d, proxy asked %d times\n", r, proxy.asked); }
    printf("%s\n", bad ? "wrong" : "right server, no proxy, no other address");
    return bad != 0;
}
