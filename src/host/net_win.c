/* net_fetch.h with WinHTTP, a part of Windows (loaded from System32 at the press).
 * Asynchronous: WinHTTP answers through a callback on a thread of its own; the worker (net_sys_fetch) waits for that answer. Only the worker opens and closes handles.
 * net_cancel touches none: it wakes the worker, which closes the request and waits until WinHTTP has said that it is closed, for only then the memory it writes to may go.
 * (Closing a request of a synchronous session from another thread, as until 0.9.6.1, is what Microsoft says never to do.) Test: tools/win/netwin-test.c */
#ifdef _WIN32
#include "packsrc.h"
#if FFD_NET
#include "net_head.h"
void rt_log(const char *fmt, ...);  /* runtime.h (which needs the generated code: not for tools/ci/dl-rules.c) */
#include <windows.h>
#include <winhttp.h>
#include <stdio.h>
#include <stdlib.h>

#ifndef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
#define WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3 0x00002000
#endif
#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif
#define FNS(X) X(WinHttpOpen) X(WinHttpConnect) X(WinHttpOpenRequest) X(WinHttpSetOption) X(WinHttpSetTimeouts) X(WinHttpSendRequest) X(WinHttpReceiveResponse) \
               X(WinHttpQueryHeaders) X(WinHttpReadData) X(WinHttpCloseHandle) X(WinHttpSetStatusCallback)
static struct {
    int ready;
#define X(n) __typeof__(n) *n;
    FNS(X)
#undef X
} W;
static _Atomic(HANDLE) g_wake;  /* net_cancel's: "look at stop". Set for nothing it does no harm: whoever wakes looks and waits on */
/* one request and all WinHTTP may write to. It outlives the request: when "it is closed" never comes, it stays allocated, on purpose */
enum { WAITS, ANSWERED, GIVEN_UP };
typedef struct {
    HANDLE answer, closed;
    atom_int turn;           /* one step of the request: WAITS, then once ANSWERED (the callback) or GIVEN_UP (the worker): whoever comes first */
    DWORD error, n;          /* the answer: read by the worker only after ANSWERED */
    char buf[32768];
} req_t;
#ifndef NET_WIN_SEND_MS      /* our own limits beside WinHTTP's: an answer that never comes is a lost connection, no thread that hangs */
#define NET_WIN_SEND_MS 90000  /* name, proxy, connection, sending: up to 15 + 15 + 30 s, and a proxy's own search */
#define NET_WIN_STEP_MS 40000  /* the first answer, each piece: 30 s */
#define NET_WIN_CLOSE_MS 5000
#endif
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
    if (!(g_wake = CreateEventW(NULL, FALSE, FALSE, NULL))) return -1;
    HMODULE me;  /* our callback must be there as long as WinHTTP may call it: the library this is in (ffd113.dll) is never unloaded from here on */
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, (LPCWSTR)(void *)&W, &me);
    return W.ready = 1;
}
static void CALLBACK on_status(HINTERNET h, DWORD_PTR u, DWORD what, void *info, DWORD len) {  /* on WinHTTP's thread, or inside our own call */
    req_t *q = (req_t *)u;
    (void)h;
    if (!q) return;
    if (what == WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING) { SetEvent(q->closed); return; }  /* the last one: q may be gone right after */
    DWORD e = 0, n = 0;
    if (what == WINHTTP_CALLBACK_STATUS_REQUEST_ERROR) { e = ((const WINHTTP_ASYNC_RESULT *)info)->dwError; if (!e) e = ERROR_WINHTTP_CONNECTION_ERROR; }
    else if (what == WINHTTP_CALLBACK_STATUS_READ_COMPLETE) n = len;
    else if (what != WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE && what != WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE) return;
    if (q->turn != WAITS) return;  /* nobody asks any more */
    q->error = e; q->n = n;
    int was = WAITS;
    if (__c11_atomic_compare_exchange_strong(&q->turn, &was, ANSWERED, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) SetEvent(q->answer);
}
/* after a call that was taken: 0 = its answer is there and good; else a NET_ code, and the request is only closed from here on */
static int why(DWORD e);
static int wait_for(req_t *q, const atom_int *stop, DWORD most) {
    const ULONGLONG t = GetTickCount64();
    const HANDLE on[2] = {q->answer, g_wake};
    int rc = NET_LOST;
    for (;;) {
        const ULONGLONG gone = GetTickCount64() - t;
        if (*stop) { rc = NET_STOPPED; break; }
        if (gone >= most) { rt_log("download: no answer from WinHTTP in %lu s\n", (unsigned long)(most / 1000)); break; }
        const DWORD left = (DWORD)(most - gone), k = WaitForMultipleObjects(2, on, FALSE, left < 200 ? left : 200);  /* (a look at stop now and then: the wake may have gone to the request before) */
        if (k == WAIT_OBJECT_0) return q->error ? why(q->error) : 0;
    }
    int was = WAITS;
    if (!__c11_atomic_compare_exchange_strong(&q->turn, &was, GIVEN_UP, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) WaitForSingleObject(q->answer, INFINITE);  /* it came in this very moment, its event with it; we stop all the same */
    return rc;
}
static void req_free(req_t *q) {
    if (q->answer) CloseHandle(q->answer);
    if (q->closed) CloseHandle(q->closed);
    free(q);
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
int net_sys_fetch(const char *url, int64_t from, const char *if_range, const atom_int *stop, const net_sink_t *sink) {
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
    HINTERNET s = W.WinHttpOpen(L"FFDimensions", local ? WINHTTP_ACCESS_TYPE_NO_PROXY : WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
    if (!s && !local) s = W.WinHttpOpen(L"FFDimensions", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
    if (!s) return NET_NONE;
    int rc = NET_NONE, told = 0;  /* told: WinHTTP knows q and says when r is closed */
    HINTERNET con = NULL, r = NULL;
    req_t *q = calloc(1, sizeof *q);
    if (!q || !(q->answer = CreateEventW(NULL, FALSE, FALSE, NULL)) || !(q->closed = CreateEventW(NULL, TRUE, FALSE, NULL))) goto out;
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
    DWORD_PTR ctx = (DWORD_PTR)q;
    if (!W.WinHttpSetOption(r, WINHTTP_OPTION_CONTEXT_VALUE, &ctx, sizeof ctx)) goto out;
    if (W.WinHttpSetStatusCallback(r, on_status, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES, 0) == WINHTTP_INVALID_STATUS_CALLBACK) goto out;
    told = 1;
    if (*stop) goto out;
    /* each step: the turn is open before the call (its answer may come inside it) */
#define STEP(call, most) (q->turn = WAITS, (call) ? wait_for(q, stop, most) : why(GetLastError()))
    if ((rc = STEP(W.WinHttpSendRequest(r, extra, extra == WINHTTP_NO_ADDITIONAL_HEADERS ? 0 : (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0, 0, ctx), NET_WIN_SEND_MS)) != 0) goto out;
    if ((rc = STEP(W.WinHttpReceiveResponse(r, NULL), NET_WIN_STEP_MS)) != 0) goto out;
    int64_t left = -1;  /* bytes that are still to come, -1 = not said */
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
        left = hd.length;
        if (sink->head(sink->u, &hd)) { rc = NET_STOPPED; goto out; }
    }
    for (;;) {
        if (*stop) { rc = NET_STOPPED; break; }
        if ((rc = STEP(W.WinHttpReadData(r, q->buf, sizeof q->buf, NULL), NET_WIN_STEP_MS)) != 0) break;
        if (!q->n) { rc = left > 0 ? NET_LOST : NET_OK; break; }  /* (a server that hangs up early is no error to WinHTTP) */
        if (left > 0) left -= q->n;
        if (sink->data(sink->u, q->buf, q->n)) { rc = NET_STOPPED; break; }
    }
#undef STEP
out:
    if (r) {
        W.WinHttpCloseHandle(r);
        if (told && WaitForSingleObject(q->closed, NET_WIN_CLOSE_MS) != WAIT_OBJECT_0) { rt_log("download: WinHTTP hasn't said that the request is closed\n"); q = NULL; }
    }
    if (q) req_free(q);
    if (con) W.WinHttpCloseHandle(con);
    W.WinHttpCloseHandle(s);
    return *stop ? NET_STOPPED : rc;
}
void net_cancel(void) { const HANDLE h = g_wake; if (h) SetEvent(h); }
#endif
#endif
