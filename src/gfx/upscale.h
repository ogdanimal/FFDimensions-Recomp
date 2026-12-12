// Pixel-art upscaler for sprite textures (docs/NOTES.md "Graphics A step 2"). Our own implementation of the public
// Scale2x / Scale3x (EPX / AdvMAME) rules; no third-party code.
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace upscale {

// src: w*h RGBA pixels (as uint32); dst: (w*k)*(h*k). Whole-pixel equality, edges clamped.
void scale2x(const uint32_t *src, int w, int h, uint32_t *dst);
void scale3x(const uint32_t *src, int w, int h, uint32_t *dst);
// xBR-lv2 (xbr.cpp, MIT, Hyllian; THIRD-PARTY.txt): 2x, and 2x applied twice = 4x. Hard edges, every output pixel is a source pixel.
void xbr2x(const uint32_t *src, int w, int h, uint32_t *dst);
void xbr4x(const uint32_t *src, int w, int h, uint32_t *dst);
// xBRZ (xbrz_glue.cpp: Zenju's xBRZ 1.8, GPL-3.0, src/third_party/xbrz; THIRD-PARTY.txt) at factor k (3 or 4): blends edges, so an output
// pixel may be a mix of source colours. Its scaled copies are keyed by hash ^ kXbrzMix (never meet a Scale2x / 3x / xBR copy of the same k).
void xbrz_scale(int k, const uint32_t *src, int w, int h, uint32_t *dst);
constexpr uint64_t kXbrzMix = 0xB72B72B72B72B72Bull;
// 64-bit hash of w, h and the pixel bytes (not cryptographic).
uint64_t hash_pixels(const uint8_t *rgba, int w, int h);

// Is this image sprite art worth upscaling? Pure content scan (thread safe); verdicts are cached by hash on the render thread only.
// Caller has already checked: RGBA, not a host overlay, dimensions within kMaxW x kMaxH and kMaxPixels.
constexpr int kMaxW = 256, kMaxH = 512, kMaxPixels = 256 * 512;
bool size_candidate(int w, int h);
bool scan_eligible(const uint8_t *rgba, int w, int h);
// Cell mode (graphics B2, docs/NOTES.md): field map tile sheets are scaled per 32x32 cell, each cell on its own with its own edge
// pixels repeated outside, so no colour crosses a cell border. xBRZ (which blends) gets each cell padded by 4 px with itself wrapped
// around instead (12-12): the repeated edge gave it a seam per cell edge and a dark dot per corner. The hash of a cell-mode copy is the pixel hash xor kCellMix
// (cache / verdict / inflight keys never meet those of the whole-image scale of the same pixels).
constexpr uint64_t kCellMix = 0xCE11CE11CE11CE11ull;
constexpr int kCellSize = 32;
bool cell_candidate(int w, int h);  // multiples of kCellSize, w*h <= 512*512
// The title logo (owner 12-11: the only painted picture upscaled): the 512x512 RGBA logo texture by its pixel hash (hash_pixels), both
// engines (the same file): 9c3dcfa220539389 = English, French, Chinese, Korean; bbcc4f365bb9f5d7 = Japanese. No size / content rule.
bool title_art(uint64_t hash);
bool verdict_get(uint64_t hash, bool *ok);  // render thread only
void verdict_set(uint64_t hash, bool ok);   // render thread only

struct Result {
    std::shared_ptr<const uint32_t[]> px;  // (w*k)*(h*k) pixels
    bool ran;                              // false = cache hit
    double ms;                             // scaler time when ran
};
// k = 2 (scale2x), 3 (scale3x) or 4 (xbr4x). LRU cache keyed by (hash, k), bounded to kCacheBytes of pixels. Render thread only.
// Cache cap by factor (docs/NOTES.md "Graphics A step 3b"): set_mode(k) applies the cap and evicts down; k = 0 (off) keeps the last cap.
constexpr size_t kCacheBytes2 = 64u << 20, kCacheBytes3 = 128u << 20, kCacheBytes4 = 192u << 20;
void set_mode(int k);
// Cache lookup only (counts a hit and refreshes LRU); px is null on a miss.
Result lookup(uint64_t hash, int k);
void cache_insert(uint64_t hash, int k, const std::shared_ptr<const uint32_t[]> &px, size_t pixels);  // counts a run

// Scaler worker thread (docs/NOTES.md "Graphics A step 3c"): content scan + scale off the render thread, one low-priority thread,
// started on the first post, joined by worker_shutdown. It touches neither the caches nor the GPU.
struct Job {
    uint64_t hash;
    std::shared_ptr<const std::vector<uint8_t>> src;  // w*h RGBA
    int w, h, k;
    uint32_t gen;
    bool cell = false;  // per-cell mode, no content scan (always scaled)
    bool whole = false; // with cell: scale the whole sheet at once instead (debug comparison, FFD_NO_MAPCELL=1)
    bool force = false; // TEST (FFD_UPSCALE_FORCE=1): no content scan, scaled whatever it is (painted pictures, UI panels: owner sheet)
    int algo = 0;       // 0: Scale2x / Scale3x / xBR by k; 1: xBRZ at k
};
struct Done {
    uint64_t hash = 0;
    int k = 0, w = 0, h = 0;
    uint32_t gen = 0;
    bool eligible = false;
    bool cell = false;
    std::shared_ptr<const uint32_t[]> px;  // null when not eligible
    double ms = 0;
};
void worker_post(Job job);
void worker_set_generation(uint32_t gen);  // jobs of another generation that have not started are dropped
// Moves finished results to *out. wait_all: first block until every posted job is finished (fixed-clock runs).
void worker_collect(std::vector<Done> *out, bool wait_all);
size_t worker_outstanding();  // posted and not yet collected
void worker_shutdown();

struct Stats { uint64_t runs = 0, hits = 0, cache_bytes = 0, evictions = 0; };
Stats stats();

}  // namespace upscale
