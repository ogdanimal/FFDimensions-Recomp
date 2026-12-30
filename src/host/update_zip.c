/* see update_zip.h */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "update_zip.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int stbi_zlib_decode_noheader_buffer(char *obuffer, int olen, const char *ibuffer, int ilen);  /* stb_image's inflate; the implementation is in jni.c */

typedef struct { char name[208]; const uint8_t *data; uint32_t csize, usize, crc; int packed; } ent_t;
static uint32_t le16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return le16(p) | le16(p + 2) << 16; }
static uint32_t crc_of(const uint8_t *d, size_t n) {
    static uint32_t tab[256];
    uint32_t c = ~0u;
    if (!tab[1]) for (uint32_t i = 256; i--;) { uint32_t v = i; for (int k = 0; k < 8; k++) v = v >> 1 ^ (v & 1 ? 0xedb88320u : 0); tab[i] = v; }
    while (n--) c = tab[(c ^ *d++) & 255] ^ c >> 8;
    return ~c;
}
/* the zip's own list of files, read strictly: our packages are plain zips without a comment, so anything unusual is no package of ours. -1 = refused */
static int read_list(const uint8_t *z, size_t len, const char *version, ent_t *e) {
    char top[208] = "", parts[40];
    size_t ntop = 0;
    if (len < 22 || len > 0x7fffffff) return -1;
    const uint8_t *end = z + len - 22;
    if (le32(end) != 0x06054b50 || le16(end + 20) || le16(end + 4) || le16(end + 6) || le16(end + 8) != le16(end + 10)) return -1;
    const uint32_t n = le16(end + 10), size = le32(end + 12), off = le32(end + 16);
    if (!n || n > UPDATE_ZIP_FILES + 20 || off > len - 22 || size != len - 22 - off) return -1;
    const int np = snprintf(parts, sizeof parts, "ffd-%s/", version);
    const uint8_t *p = z + off;
    int64_t all = 0;
    int k = 0;
    for (uint32_t i = 0; i < n; i++) {
        if (end - p < 46 || le32(p) != 0x02014b50) return -1;
        const uint32_t flags = le16(p + 8), how = le16(p + 10), nn = le16(p + 28), nx = le16(p + 30), nc = le16(p + 32), at = le32(p + 42), kind = le32(p + 38) >> 28;
        const uint32_t csize = le32(p + 20), usize = le32(p + 24);
        char name[416];
        if ((flags & ~0x0806u) || (how && how != 8) || nn < 2 || nn >= sizeof name || (size_t)(end - p) < 46u + nn + nx + nc || (kind && kind != 8 && kind != 4)) return -1;  /* (kind: a plain file or a folder, no link) */
        memcpy(name, p + 46, nn); name[nn] = 0;
        if (strlen(name) != nn) return -1;
        const uint8_t *next = p + 46 + nn + nx + nc;
        if (!ntop) {  /* one folder around everything, whatever its name */
            ntop = strcspn(name, "/");
            if (ntop >= sizeof top || name[ntop] != '/') return -1;
            memcpy(top, name, ntop + 1); top[ntop] = 0;
            if (!update_name_ok(top)) return -1;
            top[ntop++] = '/';
        }
        if (strncmp(name, top, ntop)) return -1;
        char *own = name + ntop;
        const size_t no = strlen(own);
        if (!no || own[no - 1] == '/') { if (usize || (no && (own[no - 1] = 0, !update_name_ok(own)))) return -1; p = next; continue; }  /* a folder's own entry: made when a file needs it */
        if (k == UPDATE_ZIP_FILES || no >= sizeof e->name || !update_name_ok(own)) return -1;
        if (strchr(own, '/') ? strncmp(own, parts, (size_t)np) != 0 : !_stricmp(own, "list.txt")) return -1;  /* only the version's own folder; our own list isn't theirs */
        if (at > off || off - at < 30 || le32(z + at) != 0x04034b50 || le16(z + at + 26) != nn || memcmp(z + at + 30, p + 46, nn)) return -1;
        const uint64_t from = (uint64_t)at + 30 + nn + le16(z + at + 28);
        if (from + csize > off || (!how && csize != usize) || (all += usize) > UPDATE_ZIP_BYTES) return -1;
        for (int j = 0; j < k; j++) {  /* the same name twice, also in other letters; a file that is a folder for another one */
            const size_t a = strlen(e[j].name), b = strlen(own), m = a < b ? a : b;
            if (!_strnicmp(e[j].name, own, m) && (a == b || (a < b ? own : e[j].name)[m] == '/')) return -1;
        }
        strcpy(e[k].name, own);
        e[k].data = z + from; e[k].csize = csize; e[k].usize = usize; e[k].crc = le32(p + 16); e[k].packed = how == 8;
        k++;
        p = next;
    }
    return p == end ? k : -1;
}
static const ent_t *find(const ent_t *e, int n, const char *version, const char *name) {
    char w[260];
    if (version) snprintf(w, sizeof w, "ffd-%s/%s", version, name); else snprintf(w, sizeof w, "%s", name);
    for (int i = 0; i < n; i++) if (!strcmp(e[i].name, w)) return e + i;
    return NULL;
}
static update_why_t why_of(DWORD e) { return e == ERROR_DISK_FULL || e == ERROR_HANDLE_DISK_FULL ? UPDATE_NO_ROOM : e == ERROR_ACCESS_DENIED || e == ERROR_WRITE_PROTECT ? UPDATE_NO_RIGHTS : UPDATE_DISK; }
static update_why_t put(const wchar_t *dir, const char *name, const uint8_t *d, size_t n, const volatile int *stop, volatile int64_t *done, double share) {
    wchar_t p[1400];
    if (swprintf(p, 1400, L"%ls\\%hs", dir, name) < 0) return UPDATE_DISK;
    const size_t root = wcslen(dir) + 1;
    for (wchar_t *s = p + root; *s; s++) if (*s == '/') {  /* the folders on the way */
        *s = 0;
        if (!CreateDirectoryW(p, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) return why_of(GetLastError());
        *s = '\\';
    }
    HANDLE f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return why_of(GetLastError());
    update_why_t r = UPDATE_FINE;
    for (size_t at = 0; at < n && r == UPDATE_FINE;) {
        DWORD w = 0;
        const DWORD k = n - at < 1 << 20 ? (DWORD)(n - at) : 1 << 20;
        if (*stop) r = UPDATE_BROKEN_OFF;
        else if (!WriteFile(f, d + at, k, &w, NULL) || w != k) r = why_of(GetLastError());
        at += k; *done += (int64_t)(k * share);
    }
    if (r == UPDATE_FINE && !FlushFileBuffers(f)) r = why_of(GetLastError());  /* on the disk, before anything is built on it (a power cut) */
    if (!CloseHandle(f) && r == UPDATE_FINE) r = UPDATE_DISK;
    return r;
}
update_why_t update_zip_unpack(const uint8_t *zip, size_t len, const char *version, const wchar_t *dir, const volatile int *stop, volatile int64_t *done) {
    ent_t *e = calloc(UPDATE_ZIP_FILES, sizeof *e);
    char *list = e ? malloc(UPDATE_ZIP_FILES * 210 + 40) : NULL, own[60];
    update_why_t r = UPDATE_WRONG_FILE;
    int64_t all = 1;
    *done = 0;
    if (!list) { free(e); return UPDATE_DISK; }
    const int n = read_list(zip, len, version, e);
    snprintf(own, sizeof own, "ffd-%s.manifest", version);
    if (n > 0 && find(e, n, NULL, "ffd.exe") && find(e, n, version, own) && find(e, n, version, "files.txt") && find(e, n, version, "SDL3.dll")) {
        char *l = list + sprintf(list, "update-new\n");
        for (int i = 0; i < n; i++) { l += sprintf(l, "%s\n", e[i].name); all += e[i].usize; }
        r = CreateDirectoryW(dir, NULL) ? put(dir, "list.txt", (const uint8_t *)list, (size_t)(l - list), stop, done, 0) : why_of(GetLastError());
    }
    for (int i = 0; i < n && r == UPDATE_FINE; i++) {
        uint8_t *u = NULL;
        const uint8_t *d = e[i].data;
        if (*stop) { r = UPDATE_BROKEN_OFF; break; }
        if (e[i].packed) {
            if (!(u = malloc((size_t)e[i].usize + 1))) { r = UPDATE_DISK; break; }
            if (stbi_zlib_decode_noheader_buffer((char *)u, (int)e[i].usize, (const char *)d, (int)e[i].csize) != (int)e[i].usize) r = UPDATE_WRONG_FILE;
            d = u;
        }
        if (r == UPDATE_FINE && crc_of(d, e[i].usize) != e[i].crc) r = UPDATE_WRONG_FILE;
        if (r == UPDATE_FINE) r = put(dir, e[i].name, d, e[i].usize, stop, done, (double)len / (double)all);
        free(u);
    }
    if (r == UPDATE_FINE) *done = (int64_t)len;
    free(list); free(e);
    return r;
}
#endif
