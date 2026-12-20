// dynarmic A32 CPU for the 1.1.3 prototype. One Jit per host thread (guest threads run on their own host thread).
// Import stubs are ARM `svc #i; bx lr` in guest memory: the SVC callback halts the JIT, the host runs shim i outside
// Jit::Run (so a shim may call back into the guest), then Run resumes at the `bx lr`. Stub 0 is the return stub that
// ends a g32_call. Memory: fastmem at g_base (the JIT inlines base + address); the callbacks below only run when a
// fastmem access faults (the null guard), so they report the access.
#ifdef __ANDROID__
#include <android/log.h>
#endif
#include <dynarmic/interface/A32/a32.h>
#include <dynarmic/interface/A32/config.h>
#include <dynarmic/frontend/A32/a32_ir_emitter.h>
#include <dynarmic/frontend/A32/a32_location_descriptor.h>
#include <dynarmic/ir/terminal.h>

#include "g32.h"  // after the dynarmic headers: its R(i) macro breaks Boost templates

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#ifdef _WIN32
#include <io.h>  // _commit
extern "C" int win32_replace(const char *from, const char *to);  // src/runtime/win32.c
static int file_sync(FILE *f) { return _commit(_fileno(f)); }
static int file_replace(const char *from, const char *to) { return win32_replace(from, to); }  // rename() refuses an existing target
#else
#include <unistd.h>
static int file_sync(FILE *f) { return fsync(fileno(f)); }
static int file_replace(const char *from, const char *to) { return rename(from, to); }
#endif
#include <unordered_map>
#include <vector>
#include "testhooks.h"  /* test_getenv: compiled out of release builds (Fable 6.3) */

int g32_trace;
uint64_t g32_slowmem;
uint64_t g32_svc_count;
uint64_t g32_xlat_insns;  // __atomic relaxed adds: one per translated guest instruction
static uint32_t g_stub_hits[0x20000];  // per-stub calls (for g32_stub_report)
static double g_stub_ms[0x20000];       // FFD113_STUBTIME: per-stub host time (ms; a re-entering stub includes its nested guest code)
static const bool g_stubtime = getenv("FFD113_STUBTIME") != nullptr;
static double stub_now() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

namespace {

struct Stub {
    g32_fn fn;
    const char *name;
    bool reenters;  // calls back into the guest (qsort): must run outside Jit::Run; all others run inside the SVC callback
};
std::vector<Stub> g_stubs;  // index = svc number; fixed after start-up (filled before any thread)
std::mutex g_stub_lock;

constexpr uint32_t kSvcReturn = 0;

// Guest code hooks: PreCodeReadHook ends a block before a hooked pc, so every hooked pc starts a block; that block
// begins with CallSupervisor(kHookBit | index) (guest registers in the JIT state are exact at a block start), then the
// original instructions. Single-step blocks (Jit::Step) are never hooked.
constexpr uint32_t kHookBit = 0x80000000u;
struct Hook {
    uint32_t pc;
    g32_hook_fn fn;          // observe (inline, no halt)
    g32_hook_call_fn cfn;    // call (halt; replace / decide)
    void *user;
    const char *name;
    // an observer added at the pc of a call hook (or the reverse) shares this record: it runs first, with its own user / name
    // (12-12: the FFD113_HOOKS=pos player log at MoveCharaControl and the hold-to-run call hook there; rccheck uses both)
    g32_hook_fn ofn = nullptr;
    void *ouser = nullptr;
    std::atomic<uint64_t> hits{0};
};
std::vector<Hook *> g_hooks;
std::unordered_map<uint32_t, uint32_t> g_hook_at;  // pc -> index
const bool g_hooks_off = test_getenv("FFD113_NO_HOOKS") != nullptr;

// JIT warm-up (hitch fix, docs/V113-PROTO.md "JIT warm-up"): FFD113_JITREC=file records every block the JIT translates (its location
// descriptor, in first-translation order); g32_jit_warm() translates the blocks of such a list ahead, a slice per frame, on the calling
// thread's JIT: PC / CPSR / FPSCR set to the block's location, a halt requested, Run(): the arm64 run_code prelude emits (GetOrEmit) the
// block and returns at the halt check before running it. Registers and state are put back; no guest instruction runs.
FILE *g_jit_rec;
std::mutex g_jit_rec_lock;
std::unordered_map<uint64_t, char> g_jit_rec_seen;
// D5b per-user list (docs/LAUNCHER.md D5): g32_jit_user_open loads <data>/jit-warm.blocks into the warm list and marks its blocks as known;
// blocks translated later are collected in memory (up to the cap); g32_jit_user_save writes old + new, crash-safe.
bool g_user_on;
std::string g_user_path;
std::vector<uint64_t> g_user_list;
size_t g_user_saved, g_user_cap;
void jit_rec(uint64_t loc) {
    std::lock_guard<std::mutex> l(g_jit_rec_lock);
    if (!g_jit_rec_seen.emplace(loc, 1).second) return;
    if (g_jit_rec) fprintf(g_jit_rec, "%016llx\n", (unsigned long long)loc);
    if (g_user_on && g_user_list.size() < g_user_cap && g32_image_exec((uint32_t)loc)) g_user_list.push_back(loc);  // library code only (the list's check)
}
std::vector<uint64_t> g_warm;
size_t g_warm_next;

class Cpu final : public Dynarmic::A32::UserCallbacks {
public:
    explicit Cpu(g32 *c) : ctx(c) {
        Dynarmic::A32::UserConfig cfg{};
        cfg.callbacks = this;
        cfg.arch_version = Dynarmic::A32::ArchVersion::v5TE;
        cfg.fastmem_pointer = reinterpret_cast<uintptr_t>(g_base);
        cfg.recompile_on_fastmem_failure = true;
        cfg.enable_cycle_counting = false;
        cfg.define_unpredictable_behaviour = true;
        jit = new Dynarmic::A32::Jit(cfg);
    }
    ~Cpu() override { delete jit; }

    g32 *ctx;
    Dynarmic::A32::Jit *jit;
    uint32_t pending = 0;
    bool have_svc = false;
    bool inline_off = test_getenv("FFD113_NO_INLINE_SVC") != nullptr;

    // a memory callback that does not fault: fastmem missed it (dynarmic without fastmem, e.g. its signal handler failed, sends EVERY access here)
    static void slowmem() { __atomic_fetch_add(&g32_slowmem, 1, __ATOMIC_RELAXED); }
    [[noreturn]] void bad(const char *what, uint32_t a) {
        g32_fatal("guest %s at %#x (pc %#x, lr %#x)", what, a, jit->Regs()[15], jit->Regs()[14]);
    }
    std::uint8_t MemoryRead8(uint32_t a) override { if (a < G_NULL_GUARD) bad("read8", a); slowmem(); return gld8(a); }
    std::uint16_t MemoryRead16(uint32_t a) override { if (a < G_NULL_GUARD) bad("read16", a); slowmem(); return (uint16_t)gld16(a); }
    std::uint32_t MemoryRead32(uint32_t a) override { if (a < G_NULL_GUARD) bad("read32", a); slowmem(); return gld32(a); }
    std::uint64_t MemoryRead64(uint32_t a) override {
        if (a < G_NULL_GUARD) bad("read64", a);
        slowmem();
        return (uint64_t)gld32(a) | (uint64_t)gld32(a + 4) << 32;
    }
    void MemoryWrite8(uint32_t a, std::uint8_t v) override { if (a < G_NULL_GUARD) bad("write8", a); slowmem(); gst8(a, v); }
    void MemoryWrite16(uint32_t a, std::uint16_t v) override { if (a < G_NULL_GUARD) bad("write16", a); slowmem(); gst16(a, v); }
    void MemoryWrite32(uint32_t a, std::uint32_t v) override { if (a < G_NULL_GUARD) bad("write32", a); slowmem(); gst32(a, v); }
    void MemoryWrite64(uint32_t a, std::uint64_t v) override {
        if (a < G_NULL_GUARD) bad("write64", a);
        gst32(a, (uint32_t)v);
        gst32(a + 4, (uint32_t)(v >> 32));
    }
    void InterpreterFallback(uint32_t pc, size_t n) override { g32_fatal("interpreter fallback at %#x (%zu instructions)", pc, n); }
    bool PreCodeReadHook(bool, std::uint32_t pc, Dynarmic::A32::IREmitter &ir) override {
        __atomic_fetch_add(&g32_xlat_insns, 1, __ATOMIC_RELAXED);
        if ((g_jit_rec || g_user_on) && !ir.current_location.SingleStepping() && Dynarmic::A32::LocationDescriptor{ir.block.Location()}.PC() == pc) jit_rec(ir.block.Location().Value());
        if (g_hook_at.empty() || ir.current_location.SingleStepping()) return true;
        auto it = g_hook_at.find(pc);
        if (it == g_hook_at.end()) return true;
        if (Dynarmic::A32::LocationDescriptor{ir.block.Location()}.PC() != pc) {  // mid-block: end here, link to pc
            ir.SetTerm(Dynarmic::IR::Term::LinkBlockFast{ir.current_location});
            return false;
        }
        ir.CallSupervisor(ir.Imm32(kHookBit | it->second));
        if (!g_hooks[it->second]->cfn) return true;  // observe: the original instructions follow in this block
        // call hook: the block is only the hook. PC = pc in the JIT state, the callback halts, g32_call's loop runs the hook
        // and then returns to LR or single-steps the original first instruction (Step blocks are not hooked) and runs on.
        ir.BranchWritePC(ir.Imm32(pc));
        ir.SetTerm(Dynarmic::IR::Term::ReturnToDispatch{});
        return false;
    }
    void CallSVC(std::uint32_t swi) override {
        if ((swi & kHookBit) && g_hooks[swi & ~kHookBit]->cfn) {  // call hook: run it outside Jit::Run
            pending = swi;
            have_svc = true;
            jit->HaltExecution(Dynarmic::HaltReason::UserDefined1);
            return;
        }
        if (swi & kHookBit) {  // observe hook: registers in, nothing out
            Hook *h = g_hooks[swi & ~kHookBit];
            auto &regs = jit->Regs();
            uint32_t saved[16];
            memcpy(saved, ctx->r, sizeof saved);
            memcpy(ctx->r, regs.data(), sizeof ctx->r);
            ctx->r[15] = h->pc;
            h->hits.fetch_add(1, std::memory_order_relaxed);
            h->fn(ctx, h->pc, h->user);
            memcpy(ctx->r, saved, sizeof saved);
            return;
        }
        if (swi != kSvcReturn && swi < g_stubs.size() && !g_stubs[swi].reenters && !inline_off) {
            // leaf shim: run it here (as Vita3K does), no halt / re-dispatch. Shims change r0/r1 only (results).
            auto &regs = jit->Regs();
            memcpy(ctx->r, regs.data(), sizeof ctx->r);
            g32_svc_count++;
            g_stub_hits[swi]++;
            if (g32_trace) g32_log("[svc] %s (r0 %#x r1 %#x r2 %#x r3 %#x lr %#x)\n", g_stubs[swi].name, ctx->r[0], ctx->r[1], ctx->r[2], ctx->r[3], ctx->r[14]);
            if (g_stubtime) { double t0 = stub_now(); g_stubs[swi].fn(ctx); g_stub_ms[swi] += stub_now() - t0; } else
            g_stubs[swi].fn(ctx);
            regs[0] = ctx->r[0];
            regs[1] = ctx->r[1];
            return;
        }
        pending = swi;
        have_svc = true;
        jit->HaltExecution(Dynarmic::HaltReason::UserDefined1);
    }
    void ExceptionRaised(uint32_t pc, Dynarmic::A32::Exception e) override {
        if (e == Dynarmic::A32::Exception::PreloadData || e == Dynarmic::A32::Exception::PreloadDataWithIntentToWrite ||
            e == Dynarmic::A32::Exception::PreloadInstruction || e == Dynarmic::A32::Exception::Yield)
            return;
        g32_fatal("guest exception %d at pc %#x (lr %#x)", (int)e, pc, jit->Regs()[14]);
    }
    void AddTicks(std::uint64_t) override {}
    std::uint64_t GetTicksRemaining() override { return 1ull << 40; }
};

thread_local g32 *t_cur;

}  // namespace

extern "C" {

static void init_return_stub() {  // stub 0: `svc #0` ends a g32_call
    std::lock_guard<std::mutex> l(g_stub_lock);
    if (!g_stubs.empty()) return;
    g_stubs.push_back({nullptr, "<return>", false});
    gst32(G_STUB_BASE, 0xEF000000u);
    gst32(G_STUB_BASE + 4, 0xE12FFF1Eu);
}

g32 *g32_thread_new(uint32_t stack_size) {
    init_return_stub();
    g32 *c = (g32 *)calloc(1, sizeof *c);
    c->jit = new Cpu(c);
    c->r[13] = g_stack_alloc(stack_size);
    t_cur = c;
    return c;
}

void g32_thread_adopt(g32 *c) { t_cur = c; }
g32 *g32_current(void) { return t_cur; }

void g32_jit_rec_open(const char *path) {
    g_jit_rec = fopen(path, "w");
    if (g_jit_rec) setvbuf(g_jit_rec, nullptr, _IOLBF, 0);
    g32_log("jit: recording translated blocks to %s%s\n", path, g_jit_rec ? "" : " (cannot open)");
}
int g32_jit_warm_load(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) { g32_log("jit: warm list %s not found\n", path); return 0; }
    unsigned long long v;
    while (fscanf(f, "%llx", &v) == 1) g_warm.push_back((uint64_t)v);
    fclose(f);
    g32_log("jit: warm list %s: %zu blocks\n", path, g_warm.size());
    return (int)g_warm.size();
}
// jit-warm.blocks format (version 1): a header line "ffd113-jit-warm 1 <SHA-256 of the 1.1.3 library>", then one location descriptor per
// line, 16 lowercase hex digits. Accepted only whole: the header must match this library, every line must be exactly 16 hex digits + \n
// (so a truncated last line fails), and every entry's PC must lie in the library's executable segments. Anything else: the file is
// logged, deleted and the session starts with an empty list (rewritten at the next save). Never a crash: no exceptions, bounded size.
#define JIT_LIST_MAGIC "ffd113-jit-warm 1 "
static std::string jit_list_header() { return std::string(JIT_LIST_MAGIC) + g32_image_sha256(); }
static void jit_list_drop(const char *path, const char *why) {
    g32_log("jit: per-user warm list %s ignored and deleted (%s)\n", path, why);
    remove(path);
}
// parse the file into out; returns nullptr if valid, else the reason
static const char *jit_list_parse(const char *path, size_t cap, std::vector<uint64_t> &out) {
    FILE *f = fopen(path, "rb");
    if (!f) return "";  // none yet: not an error
    std::string hdr = jit_list_header();
    size_t max = hdr.size() + 1 + cap * 17;
    std::string d;
    d.resize(max + 1);
    size_t n = fread(&d[0], 1, max + 1, f);
    fclose(f);
    d.resize(n);
    if (n == 0) return "empty";
    if (n > max) return "too large";
    if (strlen(g32_image_sha256()) != 64) return "library hash unknown";
    if (d.compare(0, hdr.size() + 1, hdr + "\n") != 0)
        return d.compare(0, strlen(JIT_LIST_MAGIC), JIT_LIST_MAGIC) == 0 ? "made for another library" : "no version 1 header";
    size_t p = hdr.size() + 1;
    if ((n - p) % 17) return "truncated or malformed";
    out.reserve((n - p) / 17);
    for (; p < n; p += 17) {
        uint64_t v = 0;
        for (int k = 0; k < 16; k++) {
            char c = d[p + k];
            int x = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
            if (x < 0) return "malformed entry";
            v = v << 4 | (uint64_t)x;
        }
        if (d[p + 16] != '\n') return "malformed entry";
        if (!g32_image_exec((uint32_t)v)) return "entry outside the library's code";
        out.push_back(v);
    }
    return nullptr;
}
int g32_jit_user_open(const char *path, size_t cap) {
    std::vector<uint64_t> got;
    const char *why = jit_list_parse(path, cap, got);
    if (why && *why) jit_list_drop(path, why);
    if (why) got.clear();
    std::lock_guard<std::mutex> l(g_jit_rec_lock);
    g_user_path = path;
    g_user_cap = cap;
    g_user_list.clear();
    for (uint64_t v : got)
        if (g_jit_rec_seen.emplace(v, 1).second) g_user_list.push_back(v);
    g_warm.insert(g_warm.end(), g_user_list.begin(), g_user_list.end());
    g_user_saved = g_user_list.size();
    g_user_on = true;
    g32_log("jit: per-user warm list %s: %zu blocks (cap %zu)\n", path, g_user_list.size(), cap);
    return (int)g_user_list.size();
}
int g32_jit_user_save(void) {
    std::vector<uint64_t> copy;
    {
        std::lock_guard<std::mutex> l(g_jit_rec_lock);
        if (!g_user_on || g_user_list.size() == g_user_saved) return 0;
        copy = g_user_list;
    }
    std::string tmp = g_user_path + ".tmp";
    FILE *f = fopen(tmp.c_str(), "wb");  // binary: the format is \n-terminated lines (Windows text mode would write \r\n)
    if (!f) return -1;
    fprintf(f, "%s\n", jit_list_header().c_str());
    for (uint64_t v : copy) fprintf(f, "%016llx\n", (unsigned long long)v);
    bool ok = fflush(f) == 0 && file_sync(f) == 0;
    ok = fclose(f) == 0 && ok;
    if (!ok || file_replace(tmp.c_str(), g_user_path.c_str()) != 0) { remove(tmp.c_str()); g32_log("jit: cannot write %s\n", g_user_path.c_str()); return -1; }
    {
        std::lock_guard<std::mutex> l(g_jit_rec_lock);
        g_user_saved = copy.size();
    }
    g32_log("jit: per-user warm list saved, %zu blocks\n", copy.size());
    return (int)copy.size();
}
// translate listed blocks on this thread's JIT until budget_ms is spent; returns the number translated (0 = list done / none)
int g32_jit_warm(double budget_ms) {
    if (!t_cur || g_warm_next >= g_warm.size()) return 0;
    Cpu *cpu = static_cast<Cpu *>(t_cur->jit);
    auto &regs = cpu->jit->Regs();
    uint32_t pc0 = regs[15], cpsr0 = cpu->jit->Cpsr(), fpscr0 = cpu->jit->Fpscr();
    auto t0 = std::chrono::steady_clock::now();
    int n = 0;
    while (g_warm_next < g_warm.size()) {
        Dynarmic::A32::LocationDescriptor loc{Dynarmic::IR::LocationDescriptor{g_warm[g_warm_next++]}};
        if (loc.SingleStepping() || loc.IT().IsInITBlock()) continue;  // a block inside an IT block: rare, left to the game
        if (loc.PC() >= G_STUB_BASE && loc.PC() < G_IMAGE_BASE) continue;  // import stubs (svc + bx lr): tiny, and their translation hung here (IR recursion)
        regs[15] = loc.PC();
        cpu->jit->SetCpsr(0x10u | (loc.TFlag() ? 0x20u : 0) | (loc.EFlag() ? 0x200u : 0));
        cpu->jit->SetFpscr(loc.FPSCR().Value());
        cpu->jit->HaltExecution(Dynarmic::HaltReason::UserDefined2);
        cpu->jit->Run();
        cpu->jit->ClearHalt(Dynarmic::HaltReason::UserDefined2);
        n++;
        if ((n & 7) == 0 && std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() >= budget_ms) break;
    }
    regs[15] = pc0;
    cpu->jit->SetCpsr(cpsr0);
    cpu->jit->SetFpscr(fpscr0);
    return n;
}

gaddr g32_stub(g32_fn fn, const char *name) {
    init_return_stub();
    std::lock_guard<std::mutex> l(g_stub_lock);
    uint32_t i = (uint32_t)g_stubs.size();
    if (i >= 0x20000) g32_fatal("too many stubs");
    g_stubs.push_back({fn, name, !strcmp(name, "qsort")});
    gaddr a = G_STUB_BASE + 8 * i;
    gst32(a, 0xEF000000u | i);  // svc #i
    gst32(a + 4, 0xE12FFF1Eu);  // bx lr
    return a;
}

const char *g32_stub_name(gaddr a) {
    if (a < G_STUB_BASE || a >= G_STUB_BASE + 8 * g_stubs.size()) return nullptr;
    return g_stubs[(a - G_STUB_BASE) / 8].name;
}

static void hook_add(gaddr addr, g32_hook_fn fn, g32_hook_call_fn cfn, void *user, const char *name) {
    if (g_hooks_off) return;
    uint32_t pc = addr & ~1u;
    auto at = g_hook_at.find(pc);
    if (at != g_hook_at.end()) {
        Hook *o = g_hooks[at->second];
        if (fn && !o->fn && o->cfn && !o->ofn) { o->ofn = fn; o->ouser = user; return; }  // observer joins a call hook
        if (cfn && !o->cfn && o->fn) {  // a call hook joins an observer: the observer moves to ofn
            o->ofn = o->fn; o->ouser = o->user; o->fn = nullptr;
            o->cfn = cfn; o->user = user; o->name = name;
            return;
        }
        g32_fatal("hook %s: %#x already hooked", name, pc);
    }
    Hook *h = new Hook;
    h->pc = pc;
    h->fn = fn;
    h->cfn = cfn;
    h->user = user;
    h->name = name;
    g_hook_at[pc] = (uint32_t)g_hooks.size();
    g_hooks.push_back(h);
}

void g32_hook_observe(gaddr addr, g32_hook_fn fn, void *user, const char *name) { hook_add(addr, fn, nullptr, user, name); }
void g32_hook_call(gaddr addr, g32_hook_call_fn fn, void *user, const char *name) { hook_add(addr, nullptr, fn, user, name); }

void g32_hook_report(void) {
    for (Hook *h : g_hooks) g32_log("[hook] %s %#x: %llu\n", h->name, h->pc - G_IMAGE_BASE, (unsigned long long)h->hits.load());
}

const char *g32_hook_name(gaddr pc) {
    auto it = g_hook_at.find(pc & ~1u);
    return it == g_hook_at.end() ? "?" : g_hooks[it->second]->name;
}

void g32_invalidate(gaddr a, uint32_t n) {
    if (t_cur) static_cast<Cpu *>(t_cur->jit)->jit->InvalidateCacheRange(a, n);
}

uint64_t g32_call(g32 *c, gaddr fn, int n, const uint32_t *args) {
    Cpu *cpu = static_cast<Cpu *>(c->jit);
    auto &regs = cpu->jit->Regs();
    // a nested call (from inside a shim) keeps the outer guest state
    std::array<uint32_t, 16> saved_regs = regs;
    uint32_t saved_cpsr = cpu->jit->Cpsr();
    uint32_t saved_c[16];
    memcpy(saved_c, c->r, sizeof saved_c);
    bool outer_svc = cpu->have_svc;
    uint32_t outer_pending = cpu->pending;

    // c->r[13]: the thread's stack top at depth 0, the guest sp at the SVC inside a shim (everything below it is free)
    uint32_t sp = c->r[13];
    int extra = n > 4 ? n - 4 : 0;
    sp = (sp - 4u * (uint32_t)extra) & ~7u;
    for (int i = 0; i < extra; i++) gst32(sp + 4u * i, args[4 + i]);
    for (int i = 0; i < 4; i++) regs[i] = i < n ? args[i] : 0;
    regs[13] = sp;
    regs[14] = G_STUB_BASE + 8 * kSvcReturn;
    regs[15] = fn & ~1u;
    cpu->jit->SetCpsr(0x10u | ((fn & 1) ? 0x20u : 0));  // user mode, Thumb when bit 0
    c->depth++;
    for (;;) {
        cpu->have_svc = false;
        static long step_left = test_getenv("FFD113_STEP") ? atol(test_getenv("FFD113_STEP")) : 0;
        if (step_left > 0) {
            while (step_left > 0 && !cpu->have_svc) {
                g32_log("[step] pc %#x cpsr %#x r0 %#x r1 %#x r2 %#x r3 %#x sp %#x lr %#x\n", regs[15], cpu->jit->Cpsr(), regs[0], regs[1], regs[2], regs[3], regs[13], regs[14]);
                cpu->jit->Step();
                step_left--;
            }
            if (!cpu->have_svc) cpu->jit->Run();
        } else
            cpu->jit->Run();
        cpu->jit->ClearHalt(Dynarmic::HaltReason::UserDefined1);
        if (!cpu->have_svc) g32_fatal("JIT stopped without an SVC at pc %#x", regs[15]);
        uint32_t i = cpu->pending;
        if (i & kHookBit) {  // call hook (see PreCodeReadHook)
            Hook *h = g_hooks[i & ~kHookBit];
            h->hits.fetch_add(1, std::memory_order_relaxed);
            memcpy(c->r, regs.data(), sizeof c->r);
            c->r[15] = h->pc;
            if (h->ofn) h->ofn(c, h->pc, h->ouser);  // a joined observer: registers in, nothing out
            int act = h->cfn(c, h->pc, h->user);
            memcpy(regs.data(), c->r, 15 * sizeof c->r[0]);
            if (act == G32_HOOK_RETURN) {
                regs[15] = c->r[14] & ~1u;
                cpu->jit->SetCpsr((cpu->jit->Cpsr() & ~0x20u) | ((c->r[14] & 1) ? 0x20u : 0));
            } else if (act == G32_HOOK_JUMP) {
                regs[15] = c->r[15] & ~1u;  // skip: carry on at the pc the hook set (CPSR T unchanged)
            } else {
                regs[15] = h->pc;
                cpu->have_svc = false;
                cpu->jit->Step();  // the original first instruction, unhooked
                cpu->jit->ClearHalt(Dynarmic::HaltReason::UserDefined1);
                if (cpu->have_svc) g32_fatal("hook %s: the first instruction raised an SVC", h->name);
            }
            continue;
        }
        if (i == kSvcReturn) break;
        if (i >= g_stubs.size()) g32_fatal("svc #%u: no such stub (pc %#x)", i, regs[15]);
        g32_svc_count++;
        g_stub_hits[i]++;
        memcpy(c->r, regs.data(), sizeof c->r);
        if (g32_trace) g32_log("[svc] %s (r0 %#x r1 %#x r2 %#x r3 %#x lr %#x pc %#x cpsr %#x)\n", g_stubs[i].name, c->r[0], c->r[1], c->r[2], c->r[3], c->r[14], c->r[15], cpu->jit->Cpsr());
        if (g_stubtime) { double t0 = stub_now(); g_stubs[i].fn(c); g_stub_ms[i] += stub_now() - t0; } else
        g_stubs[i].fn(c);
        memcpy(regs.data(), c->r, sizeof c->r);
        regs[15] = (regs[15] & ~1u);  // still the stub's `bx lr` (ARM)
    }
    c->depth--;
    uint64_t r = (uint64_t)regs[0] | (uint64_t)regs[1] << 32;
    regs = saved_regs;
    cpu->jit->SetCpsr(saved_cpsr);
    memcpy(c->r, saved_c, sizeof saved_c);
    cpu->have_svc = outer_svc;
    cpu->pending = outer_pending;
    return r;
}

void g32_stub_report(const char *tag, int reset) {  // the stubs called since the last reset, most first; tag NULL = reset only
    if (!tag) { memset(g_stub_hits, 0, sizeof g_stub_hits); memset(g_stub_ms, 0, sizeof g_stub_ms); return; }
    std::vector<std::pair<double, uint32_t>> v;
    for (uint32_t i = 1; i < g_stubs.size(); i++) if (g_stub_hits[i]) v.push_back({g_stubtime ? g_stub_ms[i] : (double)g_stub_hits[i], i});
    std::sort(v.rbegin(), v.rend());
    g32_log("[stubs] %s:", tag);
    for (size_t k = 0; k < v.size() && k < 8; k++) {
        if (g_stubtime) g32_log(" %s %u (%.1f ms)", g_stubs[v[k].second].name, g_stub_hits[v[k].second], g_stub_ms[v[k].second]);
        else g32_log(" %s %u", g_stubs[v[k].second].name, g_stub_hits[v[k].second]);
    }
    g32_log("\n");
    if (reset) { memset(g_stub_hits, 0, sizeof g_stub_hits); memset(g_stub_ms, 0, sizeof g_stub_ms); }
}

void g32_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
#ifdef __ANDROID__
    va_list ap2;  /* inside the app stderr goes nowhere: logcat too, tag ffd113 */
    va_copy(ap2, ap);
    __android_log_vprint(ANDROID_LOG_INFO, "ffd113", fmt, ap2);
    va_end(ap2);
#endif
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

void g32_fatal(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "FATAL: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
    fflush(stderr);
    abort();
}

}  // extern "C"
