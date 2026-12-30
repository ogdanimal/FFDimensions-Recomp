/* the few numbers of libcurl's interface used here (net_curl.c loads the system's library at the press; no header is needed to build). They never
 * change: libcurl keeps its interface. tools/ci/curl-opts.c compares them with curl's own header */
#pragma once
enum {
    CO_WRITEDATA = 10001, CO_URL = 10002, CO_RANGE = 10007, CO_WRITEFUNCTION = 20011, CO_USERAGENT = 10018, CO_LOW_SPEED_LIMIT = 19, CO_LOW_SPEED_TIME = 20,
    CO_HTTPHEADER = 10023, CO_HEADERDATA = 10029, CO_SSLVERSION = 32, CO_NOPROGRESS = 43, CO_NETRC = 51, CO_FOLLOWLOCATION = 52, CO_XFERINFODATA = 10057,
    CO_SSL_VERIFYPEER = 64, CO_CONNECTTIMEOUT = 78, CO_HEADERFUNCTION = 20079, CO_HTTPGET = 80, CO_SSL_VERIFYHOST = 81, CO_NOSIGNAL = 99, CO_NOPROXY = 10177,
    CO_UNRESTRICTED_AUTH = 105, CO_MAXFILESIZE_LARGE = 30117, CO_PROTOCOLS = 181, CO_REDIR_PROTOCOLS = 182, CO_XFERINFOFUNCTION = 20219,
    CO_SUPPRESS_CONNECT_HEADERS = 265,
    CI_RESPONSE_CODE = 0x200002, CI_SSL_VERIFYRESULT = 0x20000d, CI_HTTP_CONNECTCODE = 0x200016,
    CP_HTTP = 1, CP_HTTPS = 2, C_TLS12 = 6, C_GLOBAL_DEFAULT = 3, C_VERSION_SSL = 4,
    CE_OK = 0, CE_RESOLVE_PROXY = 5, CE_RESOLVE_HOST = 6, CE_CONNECT = 7, CE_PARTIAL = 18, CE_WRITE = 23, CE_TIMEOUT = 28, CE_SSL_CONNECT = 35, CE_ABORTED = 42,
    CE_GOT_NOTHING = 52, CE_SEND = 55, CE_RECV = 56, CE_PEER = 60, CE_FILESIZE = 63, CE_CACERT = 77, CE_SSL_CACERT_OLD = 51, CE_PROXY = 97
};
typedef struct { int age; const char *version; unsigned version_num; const char *host; int features; const char *ssl_version; long ssl_version_num; const char *libz_version;
                 const char *const *protocols; } curl_info_t;  /* the start of curl_version_info_data */
