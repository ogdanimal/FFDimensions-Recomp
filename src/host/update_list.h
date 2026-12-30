/* What the update reads from outside: GitHub's list of releases (JSON) and our SHA256SUMS. Both are strangers' text until a signature has fitted, so both
 * readers are strict: anything they do not understand to the end = nothing found. No address is ever taken from here, only names we compare */
#pragma once
#include <stddef.h>
#include "update_ver.h"
typedef struct {
    char version[UPDATE_VER];
    long long size;                        /* our package's, as GitHub says it: for the page and as the download's limit; 0 = not said, and then it is not taken */
    int package, sums, signature, notes;   /* this release has: our package with its version in the name, SHA256SUMS, SHA256SUMS.minisig, NOTES.txt */
} update_release_t;
/* the highest release above `own` that has our package, with its size (drafts and tags with a suffix do not count). package: the name with %s for the version.
 * 1 = found, 0 = none, -1 = the text is not such a list (cut off, a page, too deep) */
int update_list_newest(const char *json, size_t n, const char *own, const char *package, update_release_t *out);
/* the SHA-256 of `name` in a list as sha256sum writes it ("hex  name" or "hex *name", one a line). 1 = found, exactly once; 0 = not, or the list is odd */
int update_list_sum(const char *list, size_t n, const char *name, char hex[65]);
