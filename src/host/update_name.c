/* update_name_ok (update.h): may an unpacker write this name inside its new folder? Asked for every entry, by the tar.gz reader and the zip reader.
 * Only plain names of ours: letters, digits, . _ - and /, on every system the same rule. Test: tools/ci/update-tar-test.c */
#include "update.h"
#include <string.h>

static int same(const char *a, const char *b, size_t n) {  /* without a look at large and small letters; b is large */
    for (size_t i = 0; i < n; i++) if ((a[i] >= 'a' && a[i] <= 'z' ? a[i] - 32 : a[i]) != b[i]) return 0;
    return b[n] == 0;
}
static int device(const char *s, size_t n) {  /* CON, NUL, COM1 .. are no files on Windows, with any ending */
    static const char *const names[] = {"CON", "PRN", "AUX", "NUL"};
    const char *dot = memchr(s, '.', n);
    if (dot) n = (size_t)(dot - s);
    for (int i = 0; i < 4; i++) if (same(s, names[i], n)) return 1;
    return n == 4 && s[3] >= '0' && s[3] <= '9' && (same(s, "COM", 3) || same(s, "LPT", 3));
}
int update_name_ok(const char *name) {
    if (!name || !*name || strlen(name) > 120) return 0;
    for (const char *p = name;; p++) {
        const size_t n = strcspn(p, "/");
        if (!n || p[0] == '.' || p[0] == '-' || p[n - 1] == '.' || device(p, n)) return 0;  /* empty (a full path, //, a / at the end), hidden, "..", a name Windows shortens */
        for (size_t i = 0; i < n; i++) if (!((p[i] >= 'a' && p[i] <= 'z') || (p[i] >= 'A' && p[i] <= 'Z') || (p[i] >= '0' && p[i] <= '9') || p[i] == '.' || p[i] == '_' || p[i] == '-')) return 0;
        p += n;
        if (!*p) return 1;
    }
}
