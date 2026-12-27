/* See shareout.h. */
#include "shareout.h"
#include "../runtime/runtime.h"
#include <SDL3/SDL.h>
#include "hidewin.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __ANDROID__
#include <jni.h>
#endif

int so_ways(void) {
#ifdef __ANDROID__
    return SO_SHARE;
#else
    return SO_COPY | SO_FOLDER;
#endif
}
int so_file_url(const char *path, char *out, size_t n) {
    static const char hex[] = "0123456789ABCDEF";
    const int drive = ((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z')) && path[1] == ':' && (path[2] == '\\' || path[2] == '/');
    const int share = path[0] == '\\' && path[1] == '\\' && path[2];  /* \\server\folder */
    size_t k = (size_t)snprintf(out, n, "%s", drive ? "file:///" : share ? "file:" : "file://");
    if (!drive && !share && path[0] != '/') return -1;
    for (const char *p = path; *p; p++) {
        const unsigned char c = (unsigned char)(*p == '\\' && (drive || share) ? '/' : *p);
        /* a Windows path keeps its letters beyond ASCII as they are: the Windows shell reads %C3%A4 in the system's code page, as two letters, and
         * the folder of a user "J\xc3\xa4ger" was not found (PathCreateFromUrlW, tried 12-24). SDL hands the address over as UTF-16 */
        const int plain = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || strchr("/-_.~", c) || (c == ':' && drive && p == path + 1) || (c >= 0x80 && (drive || share));
        if (k + 4 > n) return -1;
        if (plain) out[k++] = (char)c;
        else { out[k++] = '%'; out[k++] = hex[c >> 4]; out[k++] = hex[c & 15]; }
    }
    out[k] = 0;
    return 0;
}
#ifdef __APPLE__
int so_mac_copy(const uint8_t *png, size_t n);  /* shareout_mac.m */
int so_mac_show(const char *path);
int so_copy_picture(const uint8_t *png, size_t n, const uint8_t *rgba, int w, int h) { (void)rgba; (void)w; (void)h; return so_mac_copy(png, n); }
int so_show_file(const char *path) { return so_mac_show(path); }
#elif defined(__ANDROID__)
int so_copy_picture(const uint8_t *png, size_t n, const uint8_t *rgba, int w, int h) { (void)png; (void)n; (void)rgba; (void)w; (void)h; return -1; }
int so_show_file(const char *path) { (void)path; return -1; }
#else
/* SDL asks for the bytes when another program pastes (Linux), or at once (Windows: PNG for the programs that know it, a bitmap for the rest) */
typedef struct { size_t png, bmp; uint8_t b[]; } clip_t;
static const void *SDLCALL clip_give(void *u, const char *type, size_t *n) {
    const clip_t *c = u;
    *n = 0;
    if (!type) return NULL;
    if (!strcmp(type, "image/png")) { *n = c->png; return c->b; }
    if (!strcmp(type, "image/bmp")) { *n = c->bmp; return c->b + c->png; }
    return NULL;
}
static void SDLCALL clip_drop(void *u) { free(u); }
static void le32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
int so_copy_picture(const uint8_t *png, size_t n, const uint8_t *rgba, int w, int h) {
    const size_t row = ((size_t)w * 3 + 3) & ~(size_t)3, bmp = 54 + row * (size_t)h;
    clip_t *c = calloc(1, sizeof *c + n + bmp);
    if (!c) return -1;
    c->png = n; c->bmp = bmp;
    memcpy(c->b, png, n);
    uint8_t *b = c->b + n;  /* 24 bits, from the bottom row up */
    b[0] = 'B'; b[1] = 'M'; le32(b + 2, (uint32_t)bmp); le32(b + 10, 54); le32(b + 14, 40); le32(b + 18, (uint32_t)w); le32(b + 22, (uint32_t)h); b[26] = 1; b[28] = 24;
    le32(b + 34, (uint32_t)(row * (size_t)h)); le32(b + 38, 2835); le32(b + 42, 2835);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        const uint8_t *s = rgba + ((size_t)y * (size_t)w + (size_t)x) * 4;
        uint8_t *d = b + 54 + row * (size_t)(h - 1 - y) + (size_t)x * 3;
        d[0] = s[2]; d[1] = s[1]; d[2] = s[0];
    }
    static const char *types[] = {"image/png", "image/bmp"};
    if (SDL_SetClipboardData(clip_give, clip_drop, c, types, 2)) return 0;  /* (when it fails SDL has already let go of c) */
    rt_log("picture: not copied (%s)\n", SDL_GetError());
    return -1;
}
int so_show_file(const char *path) {
    char dir[1400], url[4300];
    snprintf(dir, sizeof dir, "%s", path);
    char *a = strrchr(dir, '/'), *b = strrchr(dir, '\\');
    if (b > a) a = b;
    if (!a) return -1;
    a[a == dir] = 0;
    if (so_file_url(dir, url, sizeof url) || !SDL_OpenURL(url)) { rt_log("picture: the folder does not open (%s)\n", SDL_GetError()); return -1; }
    return 0;
}
#endif
int so_share_picture(const char *path) {
#ifdef __ANDROID__
    JNIEnv *e = SDL_GetAndroidJNIEnv();
    if (!e || (*e)->PushLocalFrame(e, 8) != 0) return -1;
    jobject a = SDL_GetAndroidActivity();
    jmethodID m = a ? (*e)->GetMethodID(e, (*e)->GetObjectClass(e, a), "sharePicture", "(Ljava/lang/String;)Z") : NULL;  /* FfdActivity */
    const int ok = m && (*e)->CallBooleanMethod(e, a, m, (*e)->NewStringUTF(e, path));
    const int bad = (*e)->ExceptionCheck(e);
    if (bad) (*e)->ExceptionClear(e);
    (*e)->PopLocalFrame(e, NULL);
    return ok && !bad ? 0 : -1;
#else
    (void)path;
    return -1;
#endif
}
