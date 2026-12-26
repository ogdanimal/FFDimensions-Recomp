// Pixel-art upscaler: our own implementation of the public Scale2x / Scale3x (EPX / AdvMAME) rules.
// For a pixel E with neighbours B (up), D (left), F (right), H (down), Scale2x makes four pixels, each taking a
// neighbour's colour only where two adjacent neighbours agree and the opposite pair does not; Scale3x extends the same
// test to nine pixels (corner and edge cases). Pixels are compared as whole RGBA words, so alpha edges stay exact.
#include "upscale.h"
#include "../host/anycore.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <list>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#if defined(__APPLE__)
#include <pthread.h>
#include <pthread/qos.h>
#elif defined(_WIN32)
#include <windows.h>
#else
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace upscale {

namespace {

inline uint32_t px_at(const uint32_t *s, int w, int h, int x, int y) {
    x = x < 0 ? 0 : x >= w ? w - 1 : x;
    y = y < 0 ? 0 : y >= h ? h - 1 : y;
    return s[(size_t)y * w + x];
}

struct Cache {
    struct Entry { uint64_t key; std::shared_ptr<const uint32_t[]> px; size_t bytes; };
    std::list<Entry> lru;  // front = most recent
    std::unordered_map<uint64_t, std::list<Entry>::iterator> map;
    size_t bytes = 0;
    size_t cap = kCacheBytes2;
    Stats st;
    std::unordered_map<uint64_t, bool> verdicts;
};
Cache &C() { static Cache c; return c; }

void evict(Cache &c) {
    while (c.bytes > c.cap && c.lru.size() > 1) {  // evict least recently used (never the newest)
        auto &last = c.lru.back();
        c.bytes -= last.bytes;
        c.st.evictions++;
        c.map.erase(last.key);
        c.lru.pop_back();
    }
}

}  // namespace

void set_mode(int k) {
    Cache &c = C();
    if (k == 2) c.cap = kCacheBytes2;
    else if (k == 3) c.cap = kCacheBytes3;
    else if (k == 4) c.cap = kCacheBytes4;
    else return;
    evict(c);
}

Result lookup(uint64_t hash, int k) {
    Cache &c = C();
    auto it = c.map.find(hash * 8 + (uint64_t)k);
    if (it == c.map.end()) return {nullptr, false, 0.0};
    c.lru.splice(c.lru.begin(), c.lru, it->second);
    c.st.hits++;
    return {it->second->px, false, 0.0};
}

void scale2x(const uint32_t *src, int w, int h, uint32_t *dst) {
    const size_t ow = (size_t)w * 2;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint32_t E = src[(size_t)y * w + x];
            uint32_t B = px_at(src, w, h, x, y - 1), D = px_at(src, w, h, x - 1, y);
            uint32_t F = px_at(src, w, h, x + 1, y), H = px_at(src, w, h, x, y + 1);
            uint32_t e0 = E, e1 = E, e2 = E, e3 = E;
            if (B != H && D != F) {
                e0 = D == B ? D : E;
                e1 = B == F ? F : E;
                e2 = D == H ? D : E;
                e3 = H == F ? F : E;
            }
            uint32_t *o = dst + (size_t)y * 2 * ow + (size_t)x * 2;
            o[0] = e0; o[1] = e1; o[ow] = e2; o[ow + 1] = e3;
        }
}

void scale3x(const uint32_t *src, int w, int h, uint32_t *dst) {
    const size_t ow = (size_t)w * 3;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint32_t A = px_at(src, w, h, x - 1, y - 1), B = px_at(src, w, h, x, y - 1), Cc = px_at(src, w, h, x + 1, y - 1);
            uint32_t D = px_at(src, w, h, x - 1, y), E = src[(size_t)y * w + x], F = px_at(src, w, h, x + 1, y);
            uint32_t G = px_at(src, w, h, x - 1, y + 1), H = px_at(src, w, h, x, y + 1), I = px_at(src, w, h, x + 1, y + 1);
            uint32_t e[9] = {E, E, E, E, E, E, E, E, E};
            if (B != H && D != F) {
                e[0] = D == B ? D : E;
                e[1] = (D == B && E != Cc) || (B == F && E != A) ? B : E;
                e[2] = B == F ? F : E;
                e[3] = (D == B && E != G) || (D == H && E != A) ? D : E;
                e[5] = (B == F && E != I) || (H == F && E != Cc) ? F : E;
                e[6] = D == H ? D : E;
                e[7] = (D == H && E != I) || (H == F && E != G) ? H : E;
                e[8] = H == F ? F : E;
            }
            uint32_t *o = dst + (size_t)y * 3 * ow + (size_t)x * 3;
            for (int j = 0; j < 3; j++)
                for (int i = 0; i < 3; i++) o[(size_t)j * ow + i] = e[j * 3 + i];
        }
}

uint64_t hash_pixels(const uint8_t *rgba, int w, int h) {
    const uint64_t M = 0x9E3779B97F4A7C15ull;
    uint64_t a = ((uint64_t)w << 32 | (uint32_t)h) * M, b = 0xC2B2AE3D27D4EB4Full;  // two lanes: no long dependency chain
    size_t n = (size_t)w * h * 4, i = 0;
    for (; i + 16 <= n; i += 16) {
        uint64_t v0, v1;
        std::memcpy(&v0, rgba + i, 8);
        std::memcpy(&v1, rgba + i + 8, 8);
        a = (a ^ v0) * M; a ^= a >> 29;
        b = (b ^ v1) * M; b ^= b >> 29;
    }
    for (; i < n; i++) a = (a ^ rgba[i]) * M;
    uint64_t r = (a ^ (b * 0xFF51AFD7ED558CCDull)) * M;
    return r ^ (r >> 32);
}

bool cell_candidate(int w, int h) { return w >= kCellSize && h >= kCellSize && w % kCellSize == 0 && h % kCellSize == 0 && (size_t)w * h <= 512 * 512; }

bool title_art(uint64_t hash) { return hash == 0x9c3dcfa220539389ull || hash == 0xbbcc4f365bb9f5d7ull; }

bool size_candidate(int w, int h) { return w >= 2 && h >= 2 && w <= kMaxW && h <= kMaxH && w * h <= kMaxPixels; }

// The content rule (docs/NOTES.md): at least two and at most 4096 distinct colours, at most 30% of the pixels
// partly transparent, at least 10% fully clear (sprites sit on transparency; opaque pictures are not sprites).
// Paper panels and the title logo (more colours), soft shadows (half semi-alpha) and opaque icons fail it.
bool scan_eligible(const uint8_t *rgba, int w, int h) {
    const uint32_t *px = (const uint32_t *)rgba;
    const size_t n = (size_t)w * h;
    std::vector<uint32_t> tab(16384);  // open addressing, 0 = empty; colour 0 is counted separately
    int colours = 0;
    bool zero_seen = false;
    size_t semi = 0, clear = 0;
    for (size_t i = 0; i < n; i++) {
        uint32_t v = px[i];
        uint32_t a = v >> 24;  // little endian: byte 3 = alpha
        if (a == 0) clear++;
        else if (a != 255) semi++;
        if (colours > 4096) continue;
        if (v == 0) { if (!zero_seen) { zero_seen = true; colours++; } continue; }
        uint32_t s = (v * 2654435761u) >> 18;
        while (tab[s] && tab[s] != v) s = (s + 1) & 16383;
        if (!tab[s]) { tab[s] = v; colours++; }
    }
    return colours >= 2 && colours <= 4096 && semi * 10 <= n * 3 && clear * 10 >= n;
}


// Verdict cache and pixel cache: render thread only (the worker returns verdict and pixels, the render thread stores them).
bool verdict_get(uint64_t hash, bool *ok) {
    Cache &c = C();
    auto it = c.verdicts.find(hash);
    if (it == c.verdicts.end()) return false;
    *ok = it->second;
    return true;
}
void verdict_set(uint64_t hash, bool ok) { C().verdicts[hash] = ok; }

void cache_insert(uint64_t hash, int k, const std::shared_ptr<const uint32_t[]> &px, size_t pixels) {
    Cache &c = C();
    uint64_t key = hash * 8 + (uint64_t)k;
    if (c.map.count(key)) return;
    c.st.runs++;
    size_t bytes = pixels * 4;
    c.lru.push_front({key, px, bytes});
    c.map[key] = c.lru.begin();
    c.bytes += bytes;
    evict(c);
}

// ---- scaler worker thread (docs/NOTES.md "Graphics A step 3c")
namespace {
struct Worker {
    std::mutex m;
    std::condition_variable cv_job, cv_idle;
    std::deque<Job> jobs;
    std::vector<Done> done;
    std::thread th;
    bool stop = false;
    size_t outstanding = 0;  // posted, not yet collected-or-dropped (jobs queued + running + done list)
    std::atomic<uint32_t> cur_gen{1};
};
Worker &W() { static Worker w; return w; }

void lower_priority() {
#if defined(__APPLE__)
    pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
#elif defined(_WIN32)
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#else
    setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10);
#endif
}

void run_job(const Job &j, Done &d) {
    d = Done{};
    d.cell = j.cell; d.hash = j.hash; d.k = j.k; d.gen = j.gen; d.w = j.w; d.h = j.h;
    const uint8_t *rgba = j.src->data();
    d.eligible = j.cell || j.force || scan_eligible(rgba, j.w, j.h);
    if (!d.eligible) return;
    size_t cnt = (size_t)j.w * j.h * j.k * j.k;
    std::shared_ptr<uint32_t[]> out(new uint32_t[cnt]);
    auto t0 = std::chrono::steady_clock::now();
    auto scale = [&](const uint32_t *s, int w, int h, uint32_t *o) {
        if (j.algo == 1) xbrz_scale(j.k, s, w, h, o);
        else if (j.k == 2) scale2x(s, w, h, o);
        else if (j.k == 3) scale3x(s, w, h, o);
        else xbr4x(s, w, h, o);
    };
    if (!j.cell || j.whole) scale((const uint32_t *)rgba, j.w, j.h, out.get());
    else {  // each cell alone: its edges clamp to its own pixels, then the result is copied into the cell grid
        const int C = kCellSize, K = j.k, ow = j.w * K;
        std::vector<uint32_t> cin((size_t)C * C), cout_((size_t)C * K * C * K);
        const int CPx = j.algo == 1 ? C + 8 : 0;  // xBRZ: the wrap-padded cell (P = 4 on each side)
        std::vector<uint32_t> pin((size_t)CPx * CPx), pout((size_t)CPx * K * CPx * K);
        for (int cy = 0; cy < j.h / C; cy++)
            for (int cx = 0; cx < j.w / C; cx++) {
                for (int y = 0; y < C; y++)
                    std::memcpy(&cin[(size_t)y * C], (const uint32_t *)rgba + (size_t)(cy * C + y) * j.w + cx * C, C * 4);
                if (j.algo == 1) {
                    // xBRZ blends, so a clamped (repeated) cell edge shows: a seam along every cell edge and a dark dot at every corner
                    // (12-12, ORCH from the showcase). Pad the cell by P px with ITSELF wrapped around (terrain cells tile with
                    // themselves), scale the (C+2P)^2 block and keep the centre. Mirror padding still left faint seams. Cost ~1.56x.
                    const int P = 4, CP = C + 2 * P;
                    for (int y = 0; y < CP; y++)
                        for (int x = 0; x < CP; x++) pin[(size_t)y * CP + x] = cin[(size_t)((y - P + C) % C) * C + (x - P + C) % C];
                    scale(pin.data(), CP, CP, pout.data());
                    for (int y = 0; y < C * K; y++)
                        std::memcpy(out.get() + (size_t)(cy * C * K + y) * ow + (size_t)cx * C * K,
                                    &pout[(size_t)(y + P * K) * CP * K + P * K], (size_t)C * K * 4);
                    continue;
                }
                scale(cin.data(), C, C, cout_.data());
                for (int y = 0; y < C * K; y++)
                    std::memcpy(out.get() + (size_t)(cy * C * K + y) * ow + (size_t)cx * C * K, &cout_[(size_t)y * C * K], (size_t)C * K * 4);
            }
    }
    d.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    d.px = out;
}

void worker_main() {
    anycore();
    Worker &w = W();
    lower_priority();
    std::unique_lock<std::mutex> lk(w.m);
    for (;;) {
        w.cv_job.wait(lk, [&] { return w.stop || !w.jobs.empty(); });
        if (w.stop) return;
        Job j = std::move(w.jobs.front());
        w.jobs.pop_front();
        Done d;
        if (j.gen == w.cur_gen.load()) {
            lk.unlock();
            run_job(j, d);
            lk.lock();
            w.done.push_back(std::move(d));
            w.cv_idle.notify_all();
        } else {  // cancelled before it started
            w.outstanding--;
            w.cv_idle.notify_all();
        }
    }
}
}  // namespace

void worker_post(Job job) {
    Worker &w = W();
    std::lock_guard<std::mutex> lk(w.m);
    if (!w.th.joinable()) { w.stop = false; w.th = std::thread(worker_main); }
    w.jobs.push_back(std::move(job));
    w.outstanding++;
    w.cv_job.notify_one();
}

void worker_set_generation(uint32_t gen) {
    Worker &w = W();
    std::lock_guard<std::mutex> lk(w.m);
    w.cur_gen.store(gen);
}

void worker_collect(std::vector<Done> *out, bool wait_all) {
    Worker &w = W();
    std::unique_lock<std::mutex> lk(w.m);
    if (wait_all) w.cv_idle.wait(lk, [&] { return w.outstanding == w.done.size(); });
    for (auto &d : w.done) out->push_back(std::move(d));
    w.outstanding -= w.done.size();
    w.done.clear();
}

size_t worker_outstanding() {
    Worker &w = W();
    std::lock_guard<std::mutex> lk(w.m);
    return w.outstanding;
}

void worker_shutdown() {
    Worker &w = W();
    {
        std::lock_guard<std::mutex> lk(w.m);
        w.stop = true;
        w.cv_job.notify_all();
    }
    if (w.th.joinable()) w.th.join();
    std::lock_guard<std::mutex> lk(w.m);
    w.jobs.clear(); w.done.clear(); w.outstanding = 0; w.stop = false;
}

Stats stats() {
    Cache &c = C();
    Stats s = c.st;
    s.cache_bytes = c.bytes;
    return s;
}

}  // namespace upscale
