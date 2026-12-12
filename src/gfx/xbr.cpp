// xBR-lv2 pixel-art upscaler (2x), CPU port of Hyllian's xBR-lv2 shader (libretro/slang-shaders,
// edge-smoothing/xbr/shaders/xbr-lv2-standalone.slang), MIT licence, Copyright (C) 2011-2022 Hyllian - sergiogdb@gmail.com.
// The licence text is in THIRD-PARTY.txt at the repo root.
//
// Changes from the shader: runs per source pixel on the CPU; the shader's per-pixel edge decisions (which do not depend on the
// sub-pixel position) are computed once per source pixel, then the four output sub-pixels are decided; hard edges (the shader's
// XBR_BLENDING = 0 "NOBLEND" branch), so every output pixel is one of the source pixels (no blended colours: a sprite outline
// never picks up the RGB of the clear pixels around it); colour distance includes alpha (premultiplied RGB plus an alpha term),
// and "equal" pixels are compared on the whole RGBA word with all fully clear pixels equal; edges are clamped. CORNER_C is used.
// xbr4x = this 2x pass applied twice.
#include "upscale.h"

#include <cstdlib>
#include <cstring>
#include <vector>

namespace upscale {
namespace {

struct PP { int c[4]; uint32_t w, key; };  // premultiplied r,g,b,a in 0..255; original word; equality key (clear -> 0)

// Distances are integers: the shader's float distance (luma weights 0.2627 / 0.6780 / 0.0593 on RGB, here plus 1.0 on alpha) times 255 * 256.
constexpr int kEq = 20889;                   // XBR_EQ_THRESHOLD 0.32 * 255 * 256
// lv2_cf = 0.30 + 2.0 = 2.3: kLv2 * a <= b is written 23 * a <= 10 * b

inline int dist(const PP &a, const PP &b) {
    return 67 * std::abs(a.c[0] - b.c[0]) + 173 * std::abs(a.c[1] - b.c[1]) + 15 * std::abs(a.c[2] - b.c[2]) + 256 * std::abs(a.c[3] - b.c[3]);
}
inline bool eq(const PP &a, const PP &b) { return dist(a, b) <= kEq; }
inline bool neq(const PP &a, const PP &b) { return !eq(a, b); }
inline bool diff(const PP &a, const PP &b) { return a.key != b.key; }

const float Ao[4] = {1, -1, -1, 1}, Bo[4] = {1, 1, -1, -1}, Co[4] = {1.5f, 0.5f, -0.5f, 0.5f};
const float Ax[4] = {1, -1, -1, 1}, Bx[4] = {0.5f, 2, -0.5f, -2}, Cx[4] = {1, 1, -0.5f, 0};
const float Ay[4] = {1, -1, -1, 1}, By[4] = {2, 0.5f, -2, -0.5f}, Cy[4] = {2, 0, -1, 0.5f};

}  // namespace

// src: w*h RGBA words (little endian, alpha in the top byte); dst: (2w)*(2h).
void xbr2x(const uint32_t *src, int w, int h, uint32_t *dst) {
    const int pw = w + 4, ph = h + 4;
    std::vector<PP> pad((size_t)pw * ph);
    for (int y = 0; y < ph; y++) {
        int sy = y - 2; sy = sy < 0 ? 0 : sy >= h ? h - 1 : sy;
        for (int x = 0; x < pw; x++) {
            int sx = x - 2; sx = sx < 0 ? 0 : sx >= w ? w - 1 : sx;
            uint32_t v = src[(size_t)sy * w + sx];
            PP &p = pad[(size_t)y * pw + x];
            int a = (int)(v >> 24);
            p.w = v;
            p.key = (v >> 24) == 0 ? 0u : v;
            p.c[0] = (int)(v & 255) * a / 255;
            p.c[1] = (int)((v >> 8) & 255) * a / 255;
            p.c[2] = (int)((v >> 16) & 255) * a / 255;
            p.c[3] = a;
        }
    }
    const size_t ow = (size_t)w * 2;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const PP *q = &pad[(size_t)(y + 2) * pw + (x + 2)];
            auto at = [&](int dx, int dy) -> const PP & { return q[(ptrdiff_t)dy * pw + dx]; };
            const PP &E = at(0, 0);
            uint32_t *o = dst + (size_t)y * 2 * ow + (size_t)x * 2;
            const PP &A = at(-1, -1), &B = at(0, -1), &C = at(1, -1), &D = at(-1, 0), &F = at(1, 0), &G = at(-1, 1), &H = at(0, 1), &I = at(1, 1);
            // fast path: a pixel whose four edge neighbours equal it has irlv0 = 0 in all lanes: nothing to blend
            if (B.key == E.key && D.key == E.key && F.key == E.key && H.key == E.key) {
                o[0] = o[1] = o[ow] = o[ow + 1] = E.w;
                continue;
            }
            const PP &A1 = at(-1, -2), &B1 = at(0, -2), &C1 = at(1, -2), &G5 = at(-1, 2), &H5 = at(0, 2), &I5 = at(1, 2);
            const PP &A0 = at(-2, -1), &D0 = at(-2, 0), &G0 = at(-2, 1), &C4 = at(2, -1), &F4 = at(2, 0), &I4 = at(2, 1);
            const PP *b[4] = {&B, &D, &H, &F}, *c[4] = {&C, &A, &G, &I}, *d[4] = {&D, &H, &F, &B}, *f[4] = {&F, &B, &D, &H};
            const PP *g[4] = {&G, &I, &C, &A}, *hh[4] = {&H, &F, &B, &D}, *i[4] = {&I, &C, &A, &G};
            const PP *i4[4] = {&I4, &C1, &A0, &G5}, *i5[4] = {&I5, &C4, &A1, &G0};
            const PP *h5[4] = {&H5, &F4, &B1, &D0}, *f4[4] = {&F4, &B1, &D0, &H5};
            bool irlv0[4], irlv1[4], irlv2l[4], irlv2u[4], edri[4], edr[4], edr_l[4], edr_u[4], px[4];
            int wd1[4], wd2[4], d_fg[4], d_hc[4];
            for (int l = 0; l < 4; l++) {
                irlv0[l] = diff(E, *f[l]) && diff(E, *hh[l]);
                // irlv0 false: edri, edr, edr_l and edr_u are all false in this lane (each is multiplied by irlv0, directly or via edr)
                if (!irlv0[l]) { irlv1[l] = irlv2l[l] = irlv2u[l] = px[l] = false; wd1[l] = wd2[l] = d_fg[l] = d_hc[l] = 0; continue; }
                // CORNER_C
                bool t = (neq(*f[l], *b[l]) && neq(*f[l], *c[l])) || (neq(*hh[l], *d[l]) && neq(*hh[l], *g[l])) ||
                         (eq(E, *i[l]) && ((neq(*f[l], *f4[l]) && neq(*f[l], *i4[l])) || (neq(*hh[l], *h5[l]) && neq(*hh[l], *i5[l])))) ||
                         eq(E, *g[l]) || eq(E, *c[l]);
                irlv1[l] = irlv0[l] && t;
                irlv2l[l] = diff(E, *g[l]) && diff(*d[l], *g[l]);
                irlv2u[l] = diff(E, *c[l]) && diff(*b[l], *c[l]);
                // weighted_distance(e,c,g,i,h5,f4,h,f) and (h,d,i5,f,i4,b,e,i)
                wd1[l] = dist(E, *c[l]) + dist(E, *g[l]) + dist(*i[l], *h5[l]) + dist(*i[l], *f4[l]) + 4 * dist(*hh[l], *f[l]);
                wd2[l] = dist(*hh[l], *d[l]) + dist(*hh[l], *i5[l]) + dist(*f[l], *i4[l]) + dist(*f[l], *b[l]) + 4 * dist(E, *i[l]);
                d_fg[l] = dist(*f[l], *g[l]);
                d_hc[l] = dist(*hh[l], *c[l]);
                px[l] = dist(E, *f[l]) <= dist(E, *hh[l]);
            }
            for (int l = 0; l < 4; l++) edri[l] = irlv0[l] && wd1[l] <= wd2[l];
            for (int l = 0; l < 4; l++) edr[l] = wd1[l] < wd2[l] && irlv1[l] && !(edri[(l + 1) & 3] && edri[(l + 3) & 3]);
            for (int l = 0; l < 4; l++) {
                edr_l[l] = 23 * d_fg[l] <= 10 * d_hc[l] && irlv2l[l] && edr[l] && !edri[(l + 1) & 3] && eq(E, *c[l]);
                edr_u[l] = 23 * d_hc[l] <= 10 * d_fg[l] && irlv2u[l] && edr[l] && !edri[(l + 3) & 3] && eq(E, *g[l]);
            }
            bool any = false;
            for (int l = 0; l < 4; l++) any |= edri[l] || edr[l] || edr_l[l] || edr_u[l];
            if (!any) {
                o[0] = o[1] = o[ow] = o[ow + 1] = E.w;
                continue;
            }
            for (int sy = 0; sy < 2; sy++)
                for (int sx = 0; sx < 2; sx++) {
                    const float fx = 0.25f + 0.5f * sx, fy = 0.25f + 0.5f * sy;
                    bool m[4];
                    for (int l = 0; l < 4; l++) {
                        float v45 = Ao[l] * fy + Bo[l] * fx, v30 = Ax[l] * fy + Bx[l] * fx, v60 = Ay[l] * fy + By[l] * fx;
                        m[l] = (edri[l] && Co[l] + 0.25f < v45) || (edr[l] && Co[l] < v45) || (edr_l[l] && Cx[l] < v30) ||
                               (edr_u[l] && Cy[l] < v60);
                    }
                    // res1 = mix(E, mix(H,F,px.x), m.x) ... literally as the shader
                    const PP *r1 = m[0] ? (px[0] ? &F : &H) : &E;
                    const PP *r2 = m[2] ? (px[2] ? &D : &B) : &E;
                    const PP *res1a = dist(E, *r2) >= dist(E, *r1) ? r2 : r1;
                    r1 = m[1] ? (px[1] ? &B : &F) : &E;
                    r2 = m[3] ? (px[3] ? &H : &D) : &E;
                    const PP *res1b = dist(E, *r2) >= dist(E, *r1) ? r2 : r1;
                    const PP *res = dist(E, *res1b) >= dist(E, *res1a) ? res1b : res1a;
                    o[(size_t)sy * ow + sx] = res->w;
                }
        }
}

void xbr4x(const uint32_t *src, int w, int h, uint32_t *dst) {
    std::vector<uint32_t> mid((size_t)w * h * 4);
    xbr2x(src, w, h, mid.data());
    xbr2x(mid.data(), w * 2, h * 2, dst);
}

}  // namespace upscale
