/* Linux x86_64 release builds: run on glibc 2.34 and later, not only on the glibc we build with
 * (CMake FFD_GLIBC_COMPAT, on by default for Linux x86_64; docs/PLATFORM-LINUX.md).
 * Newer glibc gave some functions new symbol versions (C23 strtol/scanf 2.38, strlcpy 2.38, fmod 2.38, hypotf 2.35, arc4random 2.36,
 * float math 2.43), and every object linked in (ours, SDL, the prebuilt Dawn) binds to the newest. The link wraps those names
 * (-Wl,--wrap=NAME sends each reference to __wrap_NAME) and the wrappers below call the GLIBC_2.2.5 versions, which
 * compute the same results (the newer versions drop the old SVID error handling or add C23 binary prefixes). */
#if defined(FFD_GLIBC_COMPAT) && defined(__linux__) && defined(__x86_64__) && !defined(__ANDROID__)
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/random.h>
#include <wchar.h>

#define OLD(ret, name, args) \
    __asm__(".symver old_" #name ", " #name "@GLIBC_2.2.5"); \
    ret old_##name args;

OLD(float, sqrtf, (float))
OLD(float, acosf, (float))
OLD(float, asinf, (float))
OLD(float, atan2f, (float, float))
OLD(float, acoshf, (float))
OLD(float, atanhf, (float))
OLD(float, coshf, (float))
OLD(float, sinhf, (float))
OLD(float, log10f, (float))
OLD(double, fmod, (double, double))
OLD(float, fmodf, (float, float))
OLD(float, hypotf, (float, float))
OLD(long, strtol, (const char *, char **, int))
OLD(long long, strtoll, (const char *, char **, int))
OLD(unsigned long, strtoul, (const char *, char **, int))
OLD(unsigned long long, strtoull, (const char *, char **, int))
OLD(long, wcstol, (const wchar_t *, wchar_t **, int))
OLD(int, vsscanf, (const char *, const char *, va_list))
OLD(int, vfscanf, (FILE *, const char *, va_list))

float __wrap_sqrtf(float x) { return old_sqrtf(x); }
float __wrap_acosf(float x) { return old_acosf(x); }
float __wrap_asinf(float x) { return old_asinf(x); }
float __wrap_atan2f(float y, float x) { return old_atan2f(y, x); }
float __wrap_acoshf(float x) { return old_acoshf(x); }
float __wrap_atanhf(float x) { return old_atanhf(x); }
float __wrap_coshf(float x) { return old_coshf(x); }
float __wrap_sinhf(float x) { return old_sinhf(x); }
float __wrap_log10f(float x) { return old_log10f(x); }
double __wrap_fmod(double x, double y) { return old_fmod(x, y); }
float __wrap_fmodf(float x, float y) { return old_fmodf(x, y); }
float __wrap_hypotf(float x, float y) { return old_hypotf(x, y); }
long __wrap___isoc23_strtol(const char *s, char **e, int b) { return old_strtol(s, e, b); }
long long __wrap___isoc23_strtoll(const char *s, char **e, int b) { return old_strtoll(s, e, b); }
unsigned long __wrap___isoc23_strtoul(const char *s, char **e, int b) { return old_strtoul(s, e, b); }
unsigned long long __wrap___isoc23_strtoull(const char *s, char **e, int b) { return old_strtoull(s, e, b); }
long __wrap___isoc23_wcstol(const wchar_t *s, wchar_t **e, int b) { return old_wcstol(s, e, b); }
int __wrap___isoc23_vsscanf(const char *s, const char *f, va_list ap) { return old_vsscanf(s, f, ap); }
int __wrap___isoc23_sscanf(const char *s, const char *f, ...) {
    va_list ap;
    va_start(ap, f);
    int r = old_vsscanf(s, f, ap);
    va_end(ap);
    return r;
}
int __wrap___isoc23_fscanf(FILE *fp, const char *f, ...) {
    va_list ap;
    va_start(ap, f);
    int r = old_vfscanf(fp, f, ap);
    va_end(ap);
    return r;
}

/* arc4random (2.36) */
unsigned int __wrap_arc4random(void) {
    unsigned int v = 0;
    while (getrandom(&v, sizeof v, 0) != (ssize_t)sizeof v) {}
    return v;
}

/* BSD semantics: copy at most n - 1, always terminate (n > 0), return the length tried */
size_t __wrap_strlcpy(char *d, const char *s, size_t n) {
    size_t l = strlen(s);
    if (n) { size_t c = l < n - 1 ? l : n - 1; memcpy(d, s, c); d[c] = 0; }
    return l;
}
size_t __wrap_strlcat(char *d, const char *s, size_t n) {
    size_t dl = strnlen(d, n);
    if (dl == n) return n + strlen(s);
    return dl + __wrap_strlcpy(d + dl, s, n - dl);
}
size_t __wrap_wcslcpy(wchar_t *d, const wchar_t *s, size_t n) {
    size_t l = wcslen(s);
    if (n) { size_t c = l < n - 1 ? l : n - 1; wmemcpy(d, s, c); d[c] = 0; }
    return l;
}
size_t __wrap_wcslcat(wchar_t *d, const wchar_t *s, size_t n) {
    size_t dl = wcsnlen(d, n);
    if (dl == n) return n + wcslen(s);
    return dl + __wrap_wcslcpy(d + dl, s, n - dl);
}
#endif
