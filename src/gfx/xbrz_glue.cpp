// The xBRZ Art upscaler choices (owner 12-12): Zenju's xBRZ 1.8 (src/third_party/xbrz, GPL-3.0, THIRD-PARTY.txt) at 3x / 4x.
// Our textures are RGBA bytes (0xAABBGGRR as uint32 on little-endian); xBRZ's ARGB format is 0xAARRGGBB, and its colour distance weighs
// R, G and B differently, so red and blue are swapped on the way in and back on the way out.
#include "upscale.h"
#include "../third_party/xbrz/xbrz.h"
#include <vector>

namespace upscale {

static inline uint32_t swap_rb(uint32_t p) { return (p & 0xff00ff00u) | ((p & 0xffu) << 16) | ((p >> 16) & 0xffu); }

void xbrz_scale(int k, const uint32_t *src, int w, int h, uint32_t *dst) {
    std::vector<uint32_t> in((size_t)w * h);
    for (size_t i = 0; i < in.size(); i++) in[i] = swap_rb(src[i]);
    xbrz::scale((size_t)k, in.data(), dst, w, h, xbrz::ColorFormat::ARGB);
    const size_t n = (size_t)w * k * h * k;
    for (size_t i = 0; i < n; i++) dst[i] = swap_rb(dst[i]);
}

}  // namespace upscale
