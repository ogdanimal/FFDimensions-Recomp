/* net_fetch.h with WinHTTP, a part of Windows (loaded from System32 at the press) */
#ifdef _WIN32
#include "packsrc.h"
#if FFD_NET
#include "net_head.h"
void rt_log(const char *fmt, ...);  /* runtime.h (which needs the generated code: not for tools/ci/dl-rules.c) */
#include <windows.h>
#include <winhttp.h>
#include <stdio.h>

#ifndef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
#define WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3 0x00002000
#endif
#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif
#define FNS(X) X(WinHttpOpen) X(WinHttpConnect) X(WinHttpOpenRequest) X(WinHttpSetOption) X(WinHttpSetTimeouts) X(WinHttpSendRequest) X(WinHttpReceiveResponse) \
               X(WinHttpQueryHeaders) X(WinHttpReadData) X(WinHttpCloseHandle)
static struct {
    int ready;
#define X(n) __typeof__(n) *n;
    FNS(X)
#undef X
} W;
static CRITICAL_SECTION g_cs;
static HINTERNET g_req;  /* the request that is waiting: net_cancel closes it */
static int load(void) {
    if (W.ready) return W.ready;
    W.ready = -1;
    HMODULE m = LoadLibraryExW(L"winhttp.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!m) return -1;
    int ok = 1;
#define X(n) ok &= (W.n = (__typeof__(n) *)(void *)GetProcAddress(m, #n)) != NULL;
    FNS(X)
#undef X
    if (!ok) return -1;
    InitializeCriticalSection(&g_cs);
    return W.ready = 1;
}
static void field(HINTERNET r, DWORD id, char *out, size_t n) {
    WCHAR w[2100];
    DWORD len = sizeof w;
    out[0] = 0;
    if (!W.WinHttpQueryHeaders(r, id, WINHTTP_HEADER_NAME_BY_INDEX, w, &len, WINHTTP_NO_HEADER_INDEX)) return;
    size_t l = wcslen(w);
    if (l >= n) return;
    for (size_t i = 0; i < l; i++) { if (w[i] >= 0x80) { out[0] = 0; return; } out[i] = (char)w[i]; }
    out[l] = 0;
}
static int why(DWORD e) {
    rt_log("download: WinHTTP's answer %lu\n", (unsigned long)e);
    switch (e) {
    case ERROR_WINHTTP_NAME_NOT_RESOLVED: case ERROR_WINHTTP_CANNOT_CONNECT: return NET_OFFLINE;
    case ERROR_WINHTTP_TIMEOUT: return NET_TIMEOUT;
    case ERROR_WINHTTP_SECURE_FAILURE: case ERROR_WINHTTP_SECURE_CERT_DATE_INVALID: case ERROR_WINHTTP_SECURE_CERT_CN_INVALID: case ERROR_WINHTTP_SECURE_INVALID_CA:
    case ERROR_WINHTTP_SECURE_CERT_REV_FAILED: case ERROR_WINHTTP_SECURE_CHANNEL_ERROR: case ERROR_WINHTTP_SECURE_INVALID_CERT: case ERROR_WINHTTP_SECURE_CERT_REVOKED:
    case ERROR_WINHTTP_SECURE_CERT_WRONG_USAGE: case ERROR_WINHTTP_CLIENT_AUTH_CERT_NEEDED: return NET_CERTIFICATE;
    case ERROR_WINHTTP_LOGIN_FAILURE: return NET_LOGIN;
    }
    return NET_LOST;
}
int net_sys_fetch(const char *url, int64_t from, const char *if_range, const volatile int *stop, const net_sink_t *sink) {
    if (load() < 0) return NET_NONE;
    /* only addresses that passed packdl.c dl_address_ok: scheme, host, perhaps a port, a path; plain ASCII */
    int secure = !strncmp(url, "https://", 8), port = secure ? 443 : 80;
    const char *h = strstr(url, "://"), *path = h ? strchr(h + 3, '/') : NULL;
    WCHAR host[100], wpath[2100], wh[300];
    char a[100];
    if (!path || (size_t)(path - (h + 3)) >= sizeof a) return NET_LOST;
    const int local = FFD_TEST_HOOKS && !strncmp(url, "http://127.0.0.1:", 17);  /* TEST: this machine only, and never by way of a proxy: that could be another one */
    if (!secure && !local) return NET_LOST;
    snprintf(a, sizeof a, "%.*s", (int)(path - (h + 3)), h + 3);
    char *c = strchr(a, ':');
    if (c) { *c = 0; port = atoi(c + 1); }
    if (!MultiByteToWideChar(CP_UTF8, 0, a, -1, host, 100) || !MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, 2100)) return NET_LOST;
    HINTERNET s = W.WinHttpOpen(L"FFDimensions", local ? WINHTTP_ACCESS_TYPE_NO_PROXY : WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s && !local) s = W.WinHttpOpen(L"FFDimensions", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s) return NET_NONE;
    int rc = NET_NONE, shared = 0;  /* shared: net_cancel may have closed r */
    HINTERNET con = NULL, r = NULL;
    DWORD v = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
    if (!W.WinHttpSetOption(s, WINHTTP_OPTION_SECURE_PROTOCOLS, &v, sizeof v)) {  /* a Windows without TLS 1.3 */
        v = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
        if (!W.WinHttpSetOption(s, WINHTTP_OPTION_SECURE_PROTOCOLS, &v, sizeof v)) goto out;
    }
    if (!W.WinHttpSetTimeouts(s, 15000, 15000, 30000, 30000)) goto out;
    if (!(con = W.WinHttpConnect(s, host, (INTERNET_PORT)port, 0))) goto out;
    if (!(r = W.WinHttpOpenRequest(con, L"GET", wpath, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0))) goto out;
    /* no redirects (packdl.c checks each address), no cookies, no answer to a login; never the Windows login */
    v = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    if (!W.WinHttpSetOption(r, WINHTTP_OPTION_DISABLE_FEATURE, &v, sizeof v)) goto out;
    v = WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH;
    if (!W.WinHttpSetOption(r, WINHTTP_OPTION_AUTOLOGON_POLICY, &v, sizeof v)) goto out;
    const WCHAR *extra = WINHTTP_NO_ADDITIONAL_HEADERS;
    if (from > 0 && if_range) {
        char t[260];
        snprintf(t, sizeof t, "Range: bytes=%lld-\r\nIf-Range: %s", (long long)from, if_range);
        if (!MultiByteToWideChar(CP_UTF8, 0, t, -1, wh, 300)) goto out;
        extra = wh;
    }
    EnterCriticalSection(&g_cs); g_req = r; LeaveCriticalSection(&g_cs);
    shared = 1;
    if (*stop) goto out;
    if (!W.WinHttpSendRequest(r, extra, extra == WINHTTP_NO_ADDITIONAL_HEADERS ? 0 : (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !W.WinHttpReceiveResponse(r, NULL)) { rc = why(GetLastError()); goto out; }
    {
        net_head_t hd = {.length = -1};
        DWORD st = 0, n = sizeof st;
        char t[128];
        if (!W.WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &st, &n, WINHTTP_NO_HEADER_INDEX)) { rc = why(GetLastError()); goto out; }
        hd.status = (int)st;
        field(r, WINHTTP_QUERY_CONTENT_LENGTH, t, sizeof t - 1);
        if (t[0]) { char ln[160]; snprintf(ln, sizeof ln, "Content-Length: %s", t); nh_line(&hd, ln, strlen(ln)); }
        field(r, WINHTTP_QUERY_LOCATION, hd.location, sizeof hd.location);
        field(r, WINHTTP_QUERY_CONTENT_TYPE, hd.content_type, sizeof hd.content_type);
        field(r, WINHTTP_QUERY_CONTENT_RANGE, hd.content_range, sizeof hd.content_range);
        field(r, WINHTTP_QUERY_ETAG, hd.etag, sizeof hd.etag);
        field(r, WINHTTP_QUERY_LAST_MODIFIED, hd.last_modified, sizeof hd.last_modified);
        if (sink->head(sink->u, &hd)) { rc = NET_STOPPED; goto out; }
    }
    for (;;) {
        static __declspec(thread) char buf[32768];
        DWORD n = 0;
        if (*stop) { rc = NET_STOPPED; break; }
        if (!W.WinHttpReadData(r, buf, sizeof buf, &n)) { rc = why(GetLastError()); break; }
        if (!n) { rc = NET_OK; break; }
        if (sink->data(sink->u, buf, n)) { rc = NET_STOPPED; break; }
    }
out:
    if (r) {
        EnterCriticalSection(&g_cs);
        int mine = !shared || g_req == r;
        if (g_req == r) g_req = NULL;
        LeaveCriticalSection(&g_cs);
        if (mine) W.WinHttpCloseHandle(r);  /* (else net_cancel has closed it) */
    }
    if (con) W.WinHttpCloseHandle(con);
    W.WinHttpCloseHandle(s);
    return *stop ? NET_STOPPED : rc;
}
void net_cancel(void) {
    if (W.ready <= 0) return;
    EnterCriticalSection(&g_cs);
    HINTERNET r = g_req;
    g_req = NULL;
    LeaveCriticalSection(&g_cs);
    if (r) W.WinHttpCloseHandle(r);
}
#endif
#endif
