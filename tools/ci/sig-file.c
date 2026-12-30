/* sig-file SHA256SUMS SHA256SUMS.minisig: does the game take this signature? The program's own check (src/host/update_sig.c) with the keys in it.
 * Exit 0 = yes, 1 = no, 3 = this source has no key yet. Used by tools/sign-release.sh */
#include "../../src/host/update_sig.h"
#include <stdio.h>
#include <stdlib.h>
static size_t whole(const char *p, uint8_t *b, size_t room) {
    FILE *f = fopen(p, "rb");
    if (!f) { fprintf(stderr, "can't read %s\n", p); exit(2); }
    const size_t n = fread(b, 1, room, f);
    fclose(f);
    if (n == room) { fprintf(stderr, "%s is too long\n", p); exit(2); }
    return n;
}
int main(int argc, char **argv) {
    static uint8_t t[65537], s[4097];  /* the sizes the game takes (update_job.c) */
    if (argc != 3) return 2;
    if (!update_sig_ready()) return 3;
    const size_t n = whole(argv[1], t, sizeof t), k = whole(argv[2], s, sizeof s);
    return !update_sig_ok(t, n, (const char *)s, k);
}
