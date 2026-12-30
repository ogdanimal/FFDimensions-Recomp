/* see update_tar.h; test: tools/ci/update-tar-test.c */
#if defined(__linux__) && !defined(__ANDROID__)
#include "update_tar.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* stb_image's inflate, as in pix2010.c (the implementation is in gl1.cpp): no program of ours needs a zlib on Linux */
int stbi_zlib_decode_noheader_buffer(char *obuffer, int olen, const char *ibuffer, int ilen);

enum { BLOCK = 512, PATH = 1024 };
typedef struct {
    const char *top, *dir;
    char *made[UPDATE_TAR_FILES + 1];   /* what was made here, folders with a / at the end, in this order: exactly this is taken away again */
    int nmade, fd, ended;               /* ended: blocks of zeros so far */
    int64_t left, pad, bytes;           /* of the file being written: its bytes, then what fills its last block */
    uint8_t head[BLOCK]; size_t nhead;
} tar_t;

static void take_back(tar_t *t) {
    char p[PATH];
    if (t->fd >= 0) close(t->fd);
    t->fd = -1;
    for (int i = t->nmade - 1; i >= 0; i--) {
        const size_t n = strlen(t->made[i]);
        snprintf(p, sizeof p, "%s/%s", t->dir, t->made[i]);
        if (n && t->made[i][n - 1] == '/') { p[strlen(p) - 1] = 0; rmdir(p); } else if (n) unlink(p); else rmdir(t->dir);
    }
}
static int number(const uint8_t *f, int n, int64_t *out) {  /* octal, as every tar writes a size below 8 GB; nothing but spaces and zeros around it */
    int i = 0, digits = 0;
    int64_t v = 0;
    while (i < n && f[i] == ' ') i++;
    for (; i < n && f[i] >= '0' && f[i] <= '7'; i++, digits++) v = v * 8 + f[i] - '0';
    for (; i < n; i++) if (f[i] && f[i] != ' ') return 0;
    *out = v;
    return digits > 0;
}
static int sync_dir(const char *p) { const int fd = open(p, O_RDONLY | O_DIRECTORY | O_CLOEXEC); if (fd < 0) return 0; const int ok = !fsync(fd); close(fd); return ok; }
static update_why_t note(tar_t *t, const char *name) { return (t->made[t->nmade] = strdup(name)) ? (t->nmade++, UPDATE_FINE) : UPDATE_DISK; }
static update_why_t not_made(tar_t *t) {  /* the last one noted: a name twice, a folder that was not named before, or the disk */
    const int e = errno;
    free(t->made[--t->nmade]);
    return e == EEXIST || e == ENOENT || e == ENOTDIR ? UPDATE_WRONG_FILE : UPDATE_DISK;
}
static update_why_t entry(tar_t *t) {  /* one head is whole */
    const uint8_t *h = t->head;
    char name[260], p[PATH];
    int64_t size, mode, sum;
    uint32_t is = 0;
    int zeros = 1;
    for (int i = 0; i < BLOCK; i++) { zeros &= !h[i]; is += i >= 148 && i < 156 ? ' ' : h[i]; }
    if (zeros) { t->ended++; return UPDATE_FINE; }
    if (t->ended || !number(h + 148, 8, &sum) || sum != is || memcmp(h + 257, "ustar", 5) || !number(h + 124, 12, &size) || !number(h + 100, 8, &mode)) return UPDATE_WRONG_FILE;
    if (!memcmp(h + 257, "ustar\0" "00", 8) && h[345]) snprintf(name, sizeof name, "%.155s/%.100s", (const char *)h + 345, (const char *)h);  /* POSIX: a long name in two parts */
    else snprintf(name, sizeof name, "%.100s", (const char *)h);
    const size_t top = strlen(t->top);
    if (strncmp(name, t->top, top) || name[top] != '/') return UPDATE_WRONG_FILE;
    char *own = name + top + 1;
    const size_t n = strlen(own);
    if (h[156] == '5') {  /* a folder */
        if (size || (n && own[n - 1] != '/')) return UPDATE_WRONG_FILE;
        if (!n) return UPDATE_FINE;  /* (the one around everything: `dir`, made before) */
        own[n - 1] = 0;
        if (!update_name_ok(own) || t->nmade >= UPDATE_TAR_FILES) return UPDATE_WRONG_FILE;
        snprintf(p, sizeof p, "%s/%s", t->dir, own);
        own[n - 1] = '/';
        if (note(t, own) != UPDATE_FINE) return UPDATE_DISK;
        return mkdir(p, 0755) ? not_made(t) : UPDATE_FINE;
    }
    if ((h[156] && h[156] != '0') || !update_name_ok(own) || t->nmade >= UPDATE_TAR_FILES || size > UPDATE_TAR_BYTES - t->bytes) return UPDATE_WRONG_FILE;
    snprintf(p, sizeof p, "%s/%s", t->dir, own);
    if (note(t, own) != UPDATE_FINE) return UPDATE_DISK;
    t->fd = open(p, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, mode & 0100 ? 0755 : 0644);
    if (t->fd < 0) return not_made(t);
    t->left = size; t->pad = (BLOCK - size % BLOCK) % BLOCK; t->bytes += size;
    return UPDATE_FINE;
}
static int shut(tar_t *t) {  /* the file is whole: on the disk before anything goes on */
    const int fd = t->fd, ok = !fsync(fd);
    t->fd = -1;
    return !close(fd) && ok;
}
static update_why_t feed(tar_t *t, const uint8_t *d, size_t n) {
    while (n) {
        if (t->fd >= 0) {
            const ssize_t w = write(t->fd, d, (int64_t)n < t->left ? n : (size_t)t->left);
            if (w < 0 && errno == EINTR) continue;
            if (w <= 0) return UPDATE_DISK;
            t->left -= w; d += w; n -= (size_t)w;
            if (!t->left && !shut(t)) return UPDATE_DISK;
        } else if (t->pad) {
            const size_t k = (int64_t)n < t->pad ? n : (size_t)t->pad;
            for (size_t i = 0; i < k; i++) if (d[i]) return UPDATE_WRONG_FILE;
            t->pad -= (int64_t)k; d += k; n -= k;
        } else {
            const size_t k = n < BLOCK - t->nhead ? n : BLOCK - t->nhead;
            memcpy(t->head + t->nhead, d, k); t->nhead += k; d += k; n -= k;
            if (t->nhead < BLOCK) return UPDATE_FINE;
            t->nhead = 0;
            const update_why_t r = entry(t);
            if (r != UPDATE_FINE) return r;
            if (t->fd >= 0 && !t->left && !shut(t)) return UPDATE_DISK;  /* (an empty file) */
        }
    }
    return UPDATE_FINE;
}
static uint32_t crc32_of(const uint8_t *d, size_t n) {
    static uint32_t tab[256];
    uint32_t c = ~0u;
    if (!tab[1]) for (uint32_t i = 256; i--;) { uint32_t v = i; for (int k = 0; k < 8; k++) v = v >> 1 ^ (v & 1 ? 0xedb88320u : 0); tab[i] = v; }  /* (tab[1] last but one: whole when seen) */
    while (n--) c = tab[(c ^ *d++) & 255] ^ c >> 8;
    return ~c;
}
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
/* the whole archive unpacked into memory; its checksum and its length stand at the end */
static update_why_t gunzip(const uint8_t *gz, size_t len, uint8_t **out, size_t *n) {
    size_t at = 10;
    if (len < 18 || len > INT32_MAX || memcmp(gz, "\x1f\x8b\x08", 3) || (gz[3] & ~8)) return UPDATE_WRONG_FILE;
    if (gz[3] & 8) { while (at < len && gz[at]) at++; at++; }  /* the packed file's own name: only read over */
    if (at + 8 >= len) return UPDATE_WRONG_FILE;
    *n = le32(gz + len - 4);
    if (*n < 2 * BLOCK || *n % BLOCK || (int64_t)*n > UPDATE_TAR_BYTES) return UPDATE_WRONG_FILE;
    if (!(*out = malloc(*n))) return UPDATE_DISK;
    if (stbi_zlib_decode_noheader_buffer((char *)*out, (int)*n, (const char *)gz + at, (int)(len - 8 - at)) != (int)*n || crc32_of(*out, *n) != le32(gz + len - 8)) { free(*out); *out = NULL; return UPDATE_WRONG_FILE; }
    return UPDATE_FINE;
}
update_why_t update_tar_unpack(const uint8_t *gz, size_t len, const char *top, const char *dir, const volatile int *stop, volatile int64_t *done) {
    tar_t *t = calloc(1, sizeof *t);
    uint8_t *tar = NULL;
    size_t n = 0;
    *done = 0;
    if (!t) return UPDATE_DISK;
    t->top = top; t->dir = dir; t->fd = -1;
    update_why_t r = !update_name_ok(top) || strlen(dir) > PATH - 300 ? UPDATE_WRONG_FILE : gunzip(gz, len, &tar, &n);
    if (r == UPDATE_FINE) {
        if (mkdir(dir, 0755)) r = errno == EACCES || errno == EPERM || errno == EROFS ? UPDATE_NO_RIGHTS : UPDATE_DISK;  /* (also when it is there already: not ours to touch) */
        else if ((r = note(t, "")) != UPDATE_FINE) rmdir(dir);
    }
    for (size_t at = 0; r == UPDATE_FINE && at < n;) {
        const size_t k = n - at < 1 << 18 ? n - at : 1 << 18;
        if (*stop) { r = UPDATE_BROKEN_OFF; break; }
        r = feed(t, tar + at, k);
        at += k; *done = (int64_t)((double)at / (double)n * (double)len);
    }
    free(tar);
    if (r == UPDATE_FINE && (t->fd >= 0 || t->pad || t->nhead || t->ended < 2 || t->nmade < 2)) r = UPDATE_WRONG_FILE;
    char p[PATH];
    for (int i = t->nmade - 1; r == UPDATE_FINE && i >= 0; i--) {  /* the folders' own entries, too: a power cut after this loses nothing */
        const size_t k = strlen(t->made[i]);
        if (k && t->made[i][k - 1] != '/') continue;
        snprintf(p, sizeof p, "%s/%s", dir, t->made[i]);
        if (!sync_dir(p)) r = UPDATE_DISK;
    }
    if (r != UPDATE_FINE) take_back(t);
    for (int i = 0; i < t->nmade; i++) free(t->made[i]);
    free(t);
    return r;
}
#endif
