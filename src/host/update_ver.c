/* See update_ver.h; test: tools/ci/update-ver-test.c */
#include "update_ver.h"
#include <stdio.h>
#include <string.h>

#ifndef FFD_APP_VERSION  /* both CMakeLists: the release's number, and whether this is the build of its tag */
#define FFD_APP_VERSION "dev"
#endif
#ifndef FFD_FROM_TAG
#define FFD_FROM_TAG 0
#endif
static int parts(const char *v, long p[4]) {  /* how many numbers, 0 = not a version */
    int n = 0;
    if (!v) return 0;
    for (p[0] = p[1] = p[2] = p[3] = 0;; v++) {
        int digits = 0;
        if (n == 4) return 0;
        for (; *v >= '0' && *v <= '9'; v++) if (++digits > 5) return 0; else p[n] = p[n] * 10 + *v - '0';
        if (!digits || (digits > 1 && v[-digits] == '0')) return 0;
        n++;
        if (!*v) return n >= 3 ? n : 0;
        if (*v != '.') return 0;
    }
}
int update_ver_ok(const char *v) { long p[4]; return parts(v, p) != 0; }
int update_ver_newer(const char *a, const char *b) {
    long x[4], y[4];
    if (!parts(a, x) || !parts(b, y)) return 0;
    for (int i = 0; i < 4; i++) if (x[i] != y[i]) return x[i] > y[i];
    return 0;
}
int update_ver_of_tag(const char *tag, char out[UPDATE_VER]) {
    out[0] = 0;
    if (!tag || tag[0] != 'v' || !update_ver_ok(tag + 1)) return 0;  /* (at most 4 * 5 digits and 3 points: it fits) */
    snprintf(out, UPDATE_VER, "%s", tag + 1);
    return 1;
}
/* the words before the number are for tools/pack/check-version.sh: a package whose program and 1.1.3 engine name different versions could never finish an update */
#ifdef __ANDROID__  /* its 1.1.3 engine never asks for its own version (Android compares them), and the linker would throw the words away */
__attribute__((used, retain))
#endif
#if FFD_FROM_TAG
#define KIND "release"  /* the build of the tag: it looks for new versions. A release without this word could never be updated from */
#else
#define KIND "own"
#endif
static const char k_own[] = "ffd-version: " FFD_APP_VERSION "\0ffd-build: " KIND;  /* one text, so that both stay */
const char *update_ver_own(void) { return k_own + 13; }
int update_ver_release(void) { return FFD_FROM_TAG && update_ver_ok(FFD_APP_VERSION); }
