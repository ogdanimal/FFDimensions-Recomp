/* see packsrc.h */
#include "packsrc.h"
void rt_log(const char *fmt, ...);  /* runtime.h needs the generated code: not for tools/pack/test-pack-source.sh */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STR2(x) #x
#define STR(x) STR2(x)
/* read out of the finished program by the packaging scripts, check-release-apk.sh and the release workflow */
#if FFD_PACK_ON
static const char k_marker[] = "pack-download: on " STR(FFD_PACK_SIZE) " " FFD_PACK_SHA256;
#else
static const char k_marker[] = "pack-download: off";
#endif

/* the file's name on the browser page, from the page's own address: https://www.mediafire.com/file/<id>/<name>.zip/file */
static const char *page_file(const char *page) {
    static char name[120];
    const char *e = strstr(page, ".zip"), *b = e;
    for (const char *n; e && (n = strstr(e + 1, ".zip")); ) b = e = n;
    while (b > page && b[-1] != '/') b--;
    if (!e || e == b || (e[4] && e[4] != '/') || snprintf(name, sizeof name, "%.*s", (int)(e + 4 - b), b) >= (int)sizeof name) return "The .zip";
    return name;
}
const pack_source_t *pack_source(void) {
    static int said;
    if (!said) { said = 1; rt_log("%s\n", k_marker); }
#if FFD_PACK_ON
    static pack_source_t s = {FFD_PACK_DRIVE, FFD_PACK_PAGE, FFD_PACK_SHA256, FFD_PACK_LIST, NULL, FFD_PACK_SIZE};
    if (!s.file) s.file = page_file(s.page);
    return &s;
#elif FFD_TEST_HOOKS
    /* TEST: "<page> <size> <sha256> <sha256 of Pack.txt> <address on 127.0.0.1>", to see the pages and the download without an address in the build */
    static pack_source_t t;
    static char page[300], sha[65], list[65], url[300];
    static int read;
    if (!read) {
        const char *e = test_getenv("FFD_TEST_PACK");
        read = e && sscanf(e, "%299s %lld %64s %64s %299s", page, &t.size, sha, list, url) >= 4 ? 1 : -1;
        t.drive = url; t.page = page; t.sha256 = sha; t.list = list; t.file = page_file(page);
    }
    return read > 0 ? &t : NULL;
#else
    return NULL;
#endif
}
