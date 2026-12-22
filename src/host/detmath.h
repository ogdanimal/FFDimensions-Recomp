/* Deterministic math for the pixel art converter (owner 12-21, v0.7.6): the same bits on Windows (UCRT), Linux (glibc), macOS and Android
 * (bionic). The C library's cbrt / pow / exp / atan2 / sin / cos differ in the last bit between those (Windows: cbrt in about half of all
 * calls), and the map tileset colour fit (pix2010.c) turns such a bit into another colour choice: 138 tilesets came out differently on
 * Windows. Here only + - * / and sqrt (exactly rounded by IEEE 754 everywhere) and exact frexp / ldexp, compiled with -ffp-contract=off
 * (no fused multiply-add on arm64). Accuracy: a few ulp, cbrt correctly rounded. Include after <math.h>; pix2010.c maps the names. */
#pragma once
#include <math.h>
#include <stdint.h>
#pragma STDC FP_CONTRACT OFF

/* exact products and sums (Dekker / Knuth, no FMA) */
static inline void dm_split(double a, double *hi, double *lo) { double c = 134217729.0 * a, h = c - (c - a); *hi = h; *lo = a - h; }
static inline void dm_mul(double a, double b, double *p, double *e) {
    double ah, al, bh, bl;
    *p = a * b;
    dm_split(a, &ah, &al); dm_split(b, &bh, &bl);
    *e = ((ah * bh - *p) + ah * bl + al * bh) + al * bl;
}
static inline void dm_sum(double a, double b, double *s, double *e) { *s = a + b; double z = *s - a; *e = (a - (*s - z)) + (b - z); }

/* y^3 - x as a double, from exact pieces (the sign and size are what matter) */
static inline double dm_cube_minus(double y, double x) {
    double p, pe, q1, q1e, q2, q2e, s, t, u, v;
    dm_mul(y, y, &p, &pe);          /* y^2 = p + pe exactly */
    dm_mul(p, y, &q1, &q1e);        /* p*y exactly */
    dm_mul(pe, y, &q2, &q2e);       /* pe*y exactly */
    dm_sum(q1, -x, &s, &t);
    dm_sum(s, q2, &u, &v);
    return u + (v + t + q1e + q2e);
}
static inline double det_cbrt(double x) {
    if (x == 0 || x != x || x == INFINITY || x == -INFINITY) return x;
    int neg = x < 0, e;
    if (neg) x = -x;
    double m = frexp(x, &e);        /* x = m * 2^e, m in [0.5, 1) */
    while (e % 3) { m *= 0.5; e++; }  /* m in [0.125, 1), e a multiple of 3 (exact) */
    double y = 0.4 + m * (1.04 - 0.46 * m);  /* about cbrt(m) on [0.125, 1) */
    for (int i = 0; i < 6; i++) y = y - (y * y * y - m) / (3 * y * y);
    /* correctly rounded: of y and its neighbours, the one whose cube is nearest m */
    double best = y, bd = fabs(dm_cube_minus(y, m));
    for (int s = -2; s <= 2; s++) {
        if (!s) continue;
        double c = nextafter(y, s < 0 ? 0.0 : 2.0);
        if (s == -2 || s == 2) c = nextafter(c, s < 0 ? 0.0 : 2.0);
        double d = fabs(dm_cube_minus(c, m));
        if (d < bd) { bd = d; best = c; }
    }
    best = ldexp(best, e / 3);
    return neg ? -best : best;
}

/* exp: x = k ln2 + r, |r| <= ln2/2 (Cody-Waite), Taylor to r^17 */
static inline double det_exp(double x) {
    if (x != x) return x;
    if (x > 709.7) return INFINITY;
    if (x < -745.2) return 0;
    const double ln2_hi = 6.93147180369123816490e-01, ln2_lo = 1.90821492927058770002e-10, inv_ln2 = 1.44269504088896338700e+00;
    double kd = nearbyint(x * inv_ln2);
    double r = (x - kd * ln2_hi) - kd * ln2_lo;
    double t = 1.0;
    for (int n = 17; n >= 1; n--) t = 1.0 + r * t / n;  /* 1 + r (1 + r/2 (1 + r/3 (...))): sum r^n / n! to r^17 */
    return ldexp(t, (int)kd);
}
/* log: x = m 2^e, m in [sqrt(1/2), sqrt(2)), log m = 2 atanh(z), z = (m-1)/(m+1) */
static inline double det_log(double x) {
    if (x != x || x < 0) return NAN;
    if (x == 0) return -INFINITY;
    if (x == INFINITY) return x;
    int e;
    double m = frexp(x, &e);
    if (m < 0.70710678118654752440) { m *= 2; e--; }
    double z = (m - 1) / (m + 1), z2 = z * z, t = 0;
    for (int n = 41; n >= 3; n -= 2) t = z2 * (1.0 / n + t);
    double lm = 2 * z * (1 + t);
    const double ln2_hi = 6.93147180369123816490e-01, ln2_lo = 1.90821492927058770002e-10;
    return (e * ln2_hi + lm) + e * ln2_lo;
}
static inline double det_pow(double x, double y) {
    if (y == 0) return 1;
    if (x == 0) return y > 0 ? 0 : INFINITY;
    if (x < 0) return NAN;  /* (the converter has none) */
    if (x == 1) return 1;
    return det_exp(y * det_log(x));
}

/* sin / cos: t = k pi/2 + r, |r| <= pi/4 (Cody-Waite, three parts of pi/2), Taylor */
static inline double dm_sin_kernel(double r) {
    double r2 = r * r, t = 1.0;
    for (int n = 23; n >= 3; n -= 2) t = 1.0 - r2 / ((double)n * (n - 1)) * t;
    return r * t;
}
static inline double dm_cos_kernel(double r) {
    double r2 = r * r, t = 1.0;
    for (int n = 22; n >= 2; n -= 2) t = 1.0 - r2 / ((double)n * (n - 1)) * t;
    return t;
}
static inline void dm_reduce(double x, double *r, int *q) {
    const double p1 = 1.57079632673412561417e+00, p2 = 6.07710050650619224932e-11, p3 = 2.02226624879595063154e-21, two_pi_inv = 6.36619772367581382433e-01;
    double kd = nearbyint(x * two_pi_inv);
    *r = ((x - kd * p1) - kd * p2) - kd * p3;
    *q = (int)((long long)kd & 3);
}
static inline double det_sin(double x) {
    if (x != x || x == INFINITY || x == -INFINITY) return NAN;
    double r; int q; dm_reduce(x, &r, &q);
    switch (q) { case 0: return dm_sin_kernel(r); case 1: return dm_cos_kernel(r); case 2: return -dm_sin_kernel(r); default: return -dm_cos_kernel(r); }
}
static inline double det_cos(double x) {
    if (x != x || x == INFINITY || x == -INFINITY) return NAN;
    double r; int q; dm_reduce(x, &r, &q);
    switch (q) { case 0: return dm_cos_kernel(r); case 1: return -dm_sin_kernel(r); case 2: return -dm_cos_kernel(r); default: return dm_sin_kernel(r); }
}

/* atan on [0, 1]: two half-angle steps (z / (1 + sqrt(1 + z^2))), then the series; atan2 by octant */
static inline double dm_atan01(double z) {
    for (int i = 0; i < 2; i++) z = z / (1 + sqrt(1 + z * z));
    double z2 = z * z, t = 0;
    for (int n = 29; n >= 3; n -= 2) t = z2 * (1.0 / n - t);
    return 4 * (z * (1 - t));
}
static inline double det_atan2(double y, double x) {
    const double pi = 3.14159265358979311600e+00, pi_2 = 1.57079632679489655800e+00;
    if (x != x || y != y) return NAN;
    if (x == 0 && y == 0) return signbit(x) ? (signbit(y) ? -pi : pi) : y;
    double ax = fabs(x), ay = fabs(y), a;
    if (ay <= ax) a = dm_atan01(ay / ax); else a = pi_2 - dm_atan01(ax / ay);
    if (x < 0) a = pi - a;
    return y < 0 || (y == 0 && signbit(y)) ? -a : a;
}
