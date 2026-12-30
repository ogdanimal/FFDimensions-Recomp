/* The update's version numbers (src/host/update_ver.c). tools/ci/host-checks.sh builds and runs it */
#include "../../src/host/update_ver.h"
#include <stdio.h>
#include <string.h>
#ifndef FFD_FROM_TAG
#define FFD_FROM_TAG 0
#endif
static int n, bad;
static void is(int ok, const char *what, const char *a, const char *b) { n++; if (!ok) { bad++; printf("FAILED: %s: %s, %s\n", what, a ? a : "NULL", b ? b : ""); } }
int main(void) {
    static const char *const up[] = {"0.1.0", "0.1.1", "0.5.0", "0.9.0", "0.9.2", "0.9.2.1", "0.9.5", "0.9.5.1", "0.9.6", "0.9.6.1", "0.9.6.2", "0.9.6.10", "0.9.7", "0.9.10", "0.10.0", "0.10.0.1", "1.0.0", "1.0.0.1", "1.0.1", "2.0.0", "10.0.0", "99999.0.0"};
    static const char *const no[] = {"", "1", "0.9", "0.9.", ".0.9.6", "0.9.6.", "0..9.6", "0.9.6.1.2", "v0.9.6", "V0.9.6", "0.9.6-beta", "0.9.6-1", "0.9.6b", "0.9.6 ", " 0.9.6", "0.9.6\n", "0.09.6", "00.9.6", "0.9.06", "+0.9.6", "-1.9.6", "0.9.-6", "0,9,6",
        "0.9.6/..", "0.9.100000", "0.9.4294967302", "0.9.99999999999999999999999", "0x1.9.6", "dev", "\xd9\xa0.\xd9\xa9.\xd9\xa6", NULL};
    const int nu = sizeof up / sizeof *up, nn = sizeof no / sizeof *no;
    char out[UPDATE_VER], tag[64];
    for (int i = 0; i < nu; i++) for (int j = 0; j < nu; j++) is(update_ver_newer(up[i], up[j]) == (i > j), "newer", up[i], up[j]);
    is(!update_ver_newer("0.9.6.0", "0.9.6") && !update_ver_newer("0.9.6", "0.9.6.0"), "the same", "0.9.6.0", "0.9.6");
    for (int i = 0; i < nu; i++) { snprintf(tag, sizeof tag, "v%s", up[i]); is(update_ver_ok(up[i]) && update_ver_of_tag(tag, out) && !strcmp(out, up[i]), "a tag", tag, out); is(!update_ver_of_tag(up[i], out) && !out[0], "a tag without v", up[i], out); }
    for (int i = 0; i < nn; i++) {
        is(!update_ver_ok(no[i]), "not a version", no[i], NULL);
        is(!update_ver_newer(no[i], "0.0.1") && !update_ver_newer("99.0.0", no[i]), "newer with no version", no[i], NULL);
        if (no[i]) { snprintf(tag, sizeof tag, "v%s", no[i]); is(!update_ver_of_tag(tag, out) && !out[0], "not a tag", tag, out); }
    }
    is(!update_ver_of_tag(NULL, out), "no tag", NULL, NULL);
    is(!strcmp(update_ver_own(), FFD_APP_VERSION) && update_ver_release() == FFD_FROM_TAG, "our own number", update_ver_own(), NULL);
    printf("%d checks, %d wrong\n", n, bad);
    return bad != 0;
}
