/* net_fetch.h with the system's libcurl (Linux), loaded at the press: no library is added to the package, and none is loaded without a press */
#if defined(__linux__) && !defined(__ANDROID__)
#include "packsrc.h"
#if FFD_NET
#include "net_curl_opts.h"
#include "net_head.h"
void rt_log(const char *fmt, ...);  /* runtime.h (which needs the generated code: not for tools/ci/dl-rules.c) */
#include <dlfcn.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>

typedef struct curl_slist curl_slist;
static struct {
    int ready;  /* 1 usable, -1 not */
    int (*global_init)(long);
    void *(*easy_init)(void);
    int (*easy_setopt)(void *, int, ...);
    int (*easy_perform)(void *);
    int (*easy_getinfo)(void *, int, ...);
    void (*easy_cleanup)(void *);
    curl_slist *(*slist_append)(curl_slist *, const char *);
    void (*slist_free_all)(curl_slist *);
    curl_info_t *(*version_info)(int);
} C;
static int load(void) {
    if (C.ready) return C.ready;
    C.ready = -1;
    static const char *const so[] = {"libcurl.so.4", "libcurl-gnutls.so.4"};
    for (int i = 0; i < 2 && C.ready < 0; i++) {
        void *l = dlopen(so[i], RTLD_NOW | RTLD_LOCAL);
        if (!l) continue;
        *(void **)&C.global_init = dlsym(l, "curl_global_init");
        *(void **)&C.easy_init = dlsym(l, "curl_easy_init");
        *(void **)&C.easy_setopt = dlsym(l, "curl_easy_setopt");
        *(void **)&C.easy_perform = dlsym(l, "curl_easy_perform");
        *(void **)&C.easy_getinfo = dlsym(l, "curl_easy_getinfo");
        *(void **)&C.easy_cleanup = dlsym(l, "curl_easy_cleanup");
        *(void **)&C.slist_append = dlsym(l, "curl_slist_append");
        *(void **)&C.slist_free_all = dlsym(l, "curl_slist_free_all");
        *(void **)&C.version_info = dlsym(l, "curl_version_info");
        if (!C.global_init || !C.easy_init || !C.easy_setopt || !C.easy_perform || !C.easy_getinfo || !C.easy_cleanup || !C.slist_append || !C.slist_free_all || !C.version_info) { dlclose(l); continue; }
        const curl_info_t *v = C.version_info(0);
        int https = 0;
        for (const char *const *p = v ? v->protocols : NULL; p && *p; p++) https |= !strcmp(*p, "https");
        rt_log("download: %s %s, %s%s\n", so[i], v ? v->version : "?", v && v->ssl_version ? v->ssl_version : "no TLS", https ? "" : ", no https");
        /* 7.60 (2018): older ones miss options used here; that is also Steam's own old copy */
        if (!v || v->version_num < 0x073c00 || !(v->features & C_VERSION_SSL) || !https || C.global_init(C_GLOBAL_DEFAULT)) { dlclose(l); continue; }
        C.ready = 1;  /* (stays loaded: a request may still be ending on another thread) */
    }
    return C.ready;
}
typedef struct { net_head_t h; const net_sink_t *s; const volatile int *stop; int told, ended; } req_t;
static size_t on_header(char *p, size_t a, size_t b, void *u) {
    req_t *r = u;
    size_t n = a * b;
    if (n > 5 && !memcmp(p, "HTTP/", 5)) {  /* a new answer (100 Continue before the real one) */
        memset(&r->h, 0, sizeof r->h);
        r->h.length = -1;
        const char *sp = memchr(p, ' ', n);
        if (sp && (size_t)(p + n - sp) > 3) r->h.status = (sp[1] - '0') * 100 + (sp[2] - '0') * 10 + (sp[3] - '0');
    } else nh_line(&r->h, p, n);
    return n;
}
static int tell(req_t *r) {
    if (r->told) return r->ended;
    r->told = 1;
    return r->ended = r->s->head(r->s->u, &r->h) != 0;
}
static size_t on_body(char *p, size_t a, size_t b, void *u) {
    req_t *r = u;
    if (*r->stop || tell(r) || r->s->data(r->s->u, p, a * b)) { r->ended = 1; return 0; }
    return a * b;
}
static int on_tick(void *u, int64_t a, int64_t b, int64_t c, int64_t d) { (void)a; (void)b; (void)c; (void)d; return *((req_t *)u)->stop; }

int net_sys_fetch(const char *url, int64_t from, const char *if_range, const volatile int *stop, const net_sink_t *sink) {
    /* With NOSIGNAL libcurl before 7.87 with OpenSSL does not hold back SIGPIPE: one more write to a broken connection would end the game (Fable 12-22,
     * M1). The signal goes to the thread that writes, so it is blocked on this one, the download's own, for good; the game's threads and the programs it
     * starts keep theirs */
    sigset_t pipe_;
    sigemptyset(&pipe_); sigaddset(&pipe_, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &pipe_, NULL);
    if (load() < 0) return NET_NONE;
    void *h = C.easy_init();
    if (!h) return NET_NONE;
    req_t r = {.s = sink, .stop = stop};
    r.h.length = -1;
    curl_slist *l = NULL;
    char range[40], ir[200];
    int bad = 0;
#define SET(o, v) bad |= C.easy_setopt(h, CO_##o, v)
    long protos = CP_HTTPS;
#if FFD_TEST_HOOKS  /* TEST: this machine only, and never by way of a proxy: that could be another one */
    if (!strncmp(url, "http://127.0.0.1:", 17)) { protos = CP_HTTP; SET(NOPROXY, "*"); }
#endif
    SET(PROTOCOLS, protos); SET(REDIR_PROTOCOLS, protos);
    SET(URL, url); SET(HTTPGET, 1L); SET(FOLLOWLOCATION, 0L); SET(USERAGENT, "FFDimensions");
    SET(SSL_VERIFYPEER, 1L); SET(SSL_VERIFYHOST, 2L); SET(SSLVERSION, (long)C_TLS12);
    SET(NOSIGNAL, 1L);  /* without it a timeout can crash a program with threads */
    SET(NETRC, 0L); SET(UNRESTRICTED_AUTH, 0L); SET(SUPPRESS_CONNECT_HEADERS, 1L);
    SET(CONNECTTIMEOUT, 15L); SET(LOW_SPEED_LIMIT, 1L); SET(LOW_SPEED_TIME, 30L);
    SET(MAXFILESIZE_LARGE, (int64_t)200000000);
    SET(HEADERFUNCTION, on_header); SET(HEADERDATA, &r); SET(WRITEFUNCTION, on_body); SET(WRITEDATA, &r);
    SET(NOPROGRESS, 0L); SET(XFERINFOFUNCTION, on_tick); SET(XFERINFODATA, &r);
    if (from > 0 && if_range) {
        snprintf(range, sizeof range, "%lld-", (long long)from);
        snprintf(ir, sizeof ir, "If-Range: %s", if_range);
        SET(RANGE, range);
        l = C.slist_append(NULL, ir);
        bad |= !l;
        SET(HTTPHEADER, l);
    }
#undef SET
    int rc = NET_NONE;
    if (!bad) {
        int e = C.easy_perform(h);
        long verify = 0, proxy = 0;
        C.easy_getinfo(h, CI_HTTP_CONNECTCODE, &proxy);
        C.easy_getinfo(h, CI_SSL_VERIFYRESULT, &verify);
        if (!*stop && r.h.status >= 200 && e == CE_OK && !verify) tell(&r);  /* an answer without a body */
        if (e) rt_log("download: libcurl's answer %d\n", e);
        rc = *stop || r.ended ? NET_STOPPED : verify ? NET_CERTIFICATE : e == CE_OK ? NET_OK
           : e == CE_RESOLVE_PROXY || e == CE_RESOLVE_HOST || e == CE_CONNECT ? NET_OFFLINE : e == CE_TIMEOUT ? NET_TIMEOUT
           : e == CE_SSL_CONNECT || e == CE_PEER || e == CE_SSL_CACERT_OLD || e == CE_CACERT ? NET_CERTIFICATE : NET_LOST;
        if ((rc == NET_LOST || rc == NET_OFFLINE) && (r.h.status == 407 || proxy == 407)) rc = NET_LOGIN;
    }
    C.easy_cleanup(h);
    if (l) C.slist_free_all(l);
    return rc;
}
void net_cancel(void) {}  /* on_tick sees the stop within a second; a name lookup that hangs ends by itself */
#endif
#endif
