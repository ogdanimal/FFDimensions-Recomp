/* see packdl.h */
#include "packdl.h"
#include <stdio.h>
#include <string.h>

const char *dl_text(int st) {
    switch (st) {
    case DL_OFFLINE: return "No internet connection.";
    case DL_GONE: return "The download is not available any more.";
    case DL_BUSY: case DL_ADDRESS: return "Google Drive is not giving out this file right now. Try again tomorrow, or download it in your browser.";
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
int dl_get(const pack_source_t *src, net_fetch_fn fetch, const volatile int *stop, volatile int64_t *got, uint8_t **out) {
    *out = NULL; *got = 0;
    if (src->size <= 0) return DL_WRONG;
    const net_want_t w = {.url = src->drive, .address_ok = dl_address_ok, .size = src->size, .most = 200000000, .starts = "PK", .sha256 = src->sha256};
    return net_get(&w, fetch, stop, got, out, NULL);
}
#else
int dl_address_ok(const char *u) { (void)u; return 0; }
#endif
