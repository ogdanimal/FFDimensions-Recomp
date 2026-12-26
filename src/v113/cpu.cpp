// dynarmic A32 CPU for the 1.1.3 prototype. One Jit per host thread (guest threads run on their own host thread).
// Import stubs are ARM `svc #i; bx lr` in guest memory: the SVC callback halts the JIT, the host runs shim i outside
// Jit::Run (so a shim may call back into the guest), then Run resumes at the `bx lr`. Stub 0 is the return stub that
// ends a g32_call. Memory: fastmem at g_base (the JIT inlines base + address); the callbacks below only run when a
// fastmem access faults (the null guard), so they report the access.
#ifdef _WIN32
extern "C" void win32_log_drain(int ms);  /* src/runtime/win32.c: the log file's drain (Fable A4) */
#endif
#ifdef __ANDROID__
#include <android/log.h>
#endif
#include <dynarmic/interface/A32/a32.h>
#include <dynarmic/interface/A32/config.h>
#include <dynarmic/frontend/A32/a32_ir_emitter.h>
#include <dynarmic/frontend/A32/a32_location_descriptor.h>
#include <dynarmic/common/fp/rounding_mode.h>
#include <dynarmic/ir/cond.h>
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
#include <shared_mutex>
#include <string>
#ifdef _WIN32
#include <io.h>  // _commit
extern "C" int win32_replace(const char *from, const char *to);  // src/runtime/win32.c
static int file_sync(FILE *f) { return _commit(_fileno(f)); }
static int file_replace(const char *from, const char *to) { return win32_replace(from, to); }  // rename() refuses an existing target
#else
#include <pthread.h>  // hangdog: pthread_threadid_np (macOS)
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
// Hooks can be added while the guest runs (the controller look switched on in the menu, a pad used for the first time: cui113_poll) and the
// guest's sound thread translates and runs code of its own then (Fable F1): the table never moves, the map is read under a lock. An
// entry is complete before its index can be found.
struct HookTable {
    static constexpr uint32_t kMax = 4096;
    Hook *v[kMax] = {};
    std::atomic<uint32_t> n{0};
    Hook *operator[](uint32_t i) const { return v[i]; }
    uint32_t size() const { return n.load(std::memory_order_acquire); }
    void push_back(Hook *h) { uint32_t i = n.load(std::memory_order_relaxed); if (i >= kMax) g32_fatal("too many hooks"); v[i] = h; n.store(i + 1, std::memory_order_release); }
    Hook *const *begin() const { return v; }
    Hook *const *end() const { return v + size(); }
} g_hooks;
std::shared_mutex g_hook_lock;
std::unordered_map<uint32_t, uint32_t> g_hook_at;  // pc -> index (g_hook_lock)
uint32_t hook_find(uint32_t pc) {  // UINT32_MAX = none
    std::shared_lock<std::shared_mutex> l(g_hook_lock);
    auto it = g_hook_at.find(pc);
    return it == g_hook_at.end() ? UINT32_MAX : it->second;
}
const bool g_hooks_off = test_getenv("FFD113_NO_HOOKS") != nullptr;

// Calls between the library's functions (issue 30, 12-26). A Thumb `bl` to an ARM routine (every software float operation) passes a linker
// bridge, `bx pc; nop` + `ldr ip, [pc]; add pc, ip, pc`, and mostly a PLT entry, `add ip, pc, #a; add ip, ip, #b; ldr pc, [ip, #c]!`.
// dynarmic ends a block at `add pc, ...` with ReturnToDispatch: out of the generated code and a search for the next block, for every float
// operation. On 1.1.3's world map that was a quarter of the main thread. The targets are fixed (the words after a bridge are code, a PLT
// slot is written once by loader.c: g32_image_load applies all relocations, the static constructors run only later), so such an entry is translated as a direct link to where it leads.
// ip is left as it was: the ABI gives it to bridges. An entry or a stop on the way that is hooked stays a stop (follow_calls).
//
// The software floats themselves (half of that thread): the library is built for processors without a float unit, every operation is a call
// of a routine of 20 to 60 instructions. Their public entries (k_float, by symbol) are translated as the one float instruction they stand
// for, right at the place the call leads to: r0 / r1 in, r0 out, back to lr. The JIT's FPSCR is 0: round to nearest, tiny numbers kept,
// NaN by ARM's rules. Equal to libgcc's routines bit for bit, with two exceptions (floattest113.c: 699 million cases against the original
// routines on x86-64, Linux and Windows, 12-26, nothing else differed): fadd, fsub and frsub round loosely in the original where an operand or
// the result is below 2^-126 (a sum of two such numbers can even come out as 0), a real instruction gives the correct value; and a NaN may
// carry other bits. The game never met such a small number in 740 million operations (world map, town, menus, battles with magic). It makes a
// NaN in one place, JobsMenuItemListControl::SyncScroll (a list with nothing to scroll: 0 / -0), and turns it into an integer: 0 either way.
// The routines may leave anything in r1 to r3, ip and the flags; no caller in the library reads them (all 4,500 calls looked at). The entries
// that answer in the flags (cfcmp*) stay as they are.
// TEST FFD113_FAST=0: nothing of this, 1: only the calls, 3: both (default); g32_float_native() switches the floats while running.
enum { FAST_CALLS = 1, FAST_FLOATS = 2 };
std::atomic<int> g_fast{[] { const char *e = test_getenv("FFD113_FAST"); return e && *e ? atoi(e) : FAST_CALLS | FAST_FLOATS; }()};
enum FloatOp { F_NONE, F_ADD, F_SUB, F_RSUB, F_MUL, F_DIV, F_EQ, F_LT, F_LE, F_GE, F_GT, F_I2F, F_UI2F, F_F2I, F_F2UI };
const struct { const char *name; FloatOp op; } k_float[] = {
    {"__aeabi_fadd", F_ADD}, {"__aeabi_fsub", F_SUB}, {"__aeabi_frsub", F_RSUB}, {"__aeabi_fmul", F_MUL}, {"__aeabi_fdiv", F_DIV},
    {"__aeabi_fcmpeq", F_EQ}, {"__aeabi_fcmplt", F_LT}, {"__aeabi_fcmple", F_LE}, {"__aeabi_fcmpge", F_GE}, {"__aeabi_fcmpgt", F_GT},
    {"__aeabi_i2f", F_I2F}, {"__aeabi_ui2f", F_UI2F}, {"__aeabi_f2iz", F_F2I}, {"__aeabi_f2uiz", F_F2UI},
};
FloatOp float_at(uint32_t pc) {  // the routine whose entry pc is; the table is made at the first translation (the library is loaded then)
    static const std::unordered_map<uint32_t, FloatOp> at = [] {
        std::unordered_map<uint32_t, FloatOp> m;
        for (const auto &f : k_float) if (const uint32_t a = g32_image_symbol(f.name)) if (!(a & 3)) m[a] = f.op;  // (ARM code, as libgcc has it)
        return m;
    }();
    const auto it = at.find(pc);
    return it == at.end() ? F_NONE : it->second;
}
#if FFD_TEST_HOOKS
std::atomic<long> g_float_made[F_F2UI + 1];  // TEST (floattest113.c): how often each routine was translated as an instruction (counted when code is made, not when it runs)
#endif
void emit_float(FloatOp op, Dynarmic::A32::IREmitter &ir) {
#if FFD_TEST_HOOKS
    g_float_made[op].fetch_add(1, std::memory_order_relaxed);
#endif
    using Dynarmic::A32::Reg;
    using Dynarmic::FP::RoundingMode;
    namespace IR = Dynarmic::IR;
    const Reg r0 = static_cast<Reg>(0), r1 = static_cast<Reg>(1), lr = static_cast<Reg>(14);  // (g32.h has macros of the names)
    const auto u32 = [](const IR::Value &v) { return IR::U32{v}; };
    const IR::U32 a = ir.GetRegister(r0), b = ir.GetRegister(r1);
    const auto truth = [&](IR::Cond c) {  // the conditions after an ARM float compare; not comparable (a NaN) = none of them
        ir.SetCpsrNZCV(ir.FPCompare(a, b, false));
        return ir.ConditionalSelect(c, ir.Imm32(1), ir.Imm32(0));
    };
    IR::U32 r = a;
    switch (op) {
    case F_ADD: r = u32(ir.FPAdd(a, b)); break;
    case F_SUB: r = u32(ir.FPSub(a, b)); break;
    case F_RSUB: r = u32(ir.FPSub(b, a)); break;
    case F_MUL: r = u32(ir.FPMul(a, b)); break;
    case F_DIV: r = u32(ir.FPDiv(a, b)); break;
    case F_EQ: r = truth(IR::Cond::EQ); break;
    case F_LT: r = truth(IR::Cond::MI); break;
    case F_LE: r = truth(IR::Cond::LS); break;
    case F_GE: r = truth(IR::Cond::GE); break;
    case F_GT: r = truth(IR::Cond::GT); break;
    case F_I2F: r = ir.FPSignedFixedToSingle(a, 0, RoundingMode::ToNearest_TieEven); break;
    case F_UI2F: r = ir.FPUnsignedFixedToSingle(a, 0, RoundingMode::ToNearest_TieEven); break;
    case F_F2I: r = ir.FPToFixedS32(a, 0, RoundingMode::TowardsZero); break;
    case F_F2UI: r = ir.FPToFixedU32(a, 0, RoundingMode::TowardsZero); break;
    case F_NONE: break;
    }
    ir.SetRegister(r0, r);
    ir.BXWritePC(ir.GetRegister(lr));  // as the routine's bx lr: back to Thumb or ARM
    ir.SetTerm(IR::Term::PopRSBHint{});
}
std::mutex g_skip_lock;
std::unordered_map<uint32_t, char> g_skipped;  // addresses a translated block jumps over: a hook added there later needs new blocks (hook_add)
// one step of a fixed call: true = the code at pc (T = thumb) only goes on to another place, now in pc / T
bool follow_one(uint32_t &pc, bool &thumb) {
    if (!g32_image_exec(pc)) return false;
    if (thumb) {
        if ((pc & 3) || gld16(pc) != 0x4778) return false;  // bx pc (its nop follows): on in ARM state behind it
        pc += 4; thumb = false;
        return true;
    }
    if (pc & 3) return false;
    const uint32_t a = gld32(pc), b = gld32(pc + 4), c = gld32(pc + 8);
    uint32_t to;
    if (a == 0xE59FC000u && b == 0xE08CF00Fu) to = (pc + 12 + c) & ~3u;  // ldr ip, [pc]; add pc, ip, pc; .word: no change of state
    else if ((a & 0xFFFFF000u) == 0xE28FC000u && (b & 0xFFFFF000u) == 0xE28CC000u && (c & 0xFFFFF000u) == 0xE5BCF000u) {  // a PLT entry
        const auto imm = [](uint32_t i) { const uint32_t r = i >> 7 & 30, v = i & 255; return r ? v >> r | v << (32 - r) : v; };
        to = gld32(pc + 8 + imm(a) + imm(b) + (c & 0xFFF));  // the slot; bit 0 = the target's state
        thumb = (to & 1) != 0;
        to &= thumb ? ~1u : ~3u;
    } else return false;
    if (!g32_image_exec(to) && !(to >= G_STUB_BASE && to < G_IMAGE_BASE)) { thumb = false; return false; }  // not a place of ours: as it was
    pc = to;
    return true;
}
// follow bridges and PLT entries from pc; false = there is none. Stops at a hooked address: the block there runs the hook
bool follow_calls(uint32_t &pc, bool &thumb) {
    uint32_t over[8];
    int n = 0;
    while (n < 8) {
        const uint32_t was = pc;
        if (n && hook_find(pc) != UINT32_MAX) break;
        if (!follow_one(pc, thumb)) break;
        over[n++] = was;
    }
    if (n > 1) {  // (the first one is the block itself: found by its own address)
        std::lock_guard<std::mutex> l(g_skip_lock);
        for (int i = 1; i < n; i++) g_skipped.emplace(over[i], 1);
    }
    return n > 0;
}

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
    // hangdog (FFD_HANGDOG, 12-21): where this guest thread is, for a stall dump from the watchdog thread
    std::atomic<const char *> hd_stub{nullptr}, hd_hook{nullptr};
    std::atomic<int> hd_in_hook{0}, hd_in_jit{0};
    int hd_tid = 0;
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
    // the translation of a block start that only leads on (follow_calls); true = done
    static bool fast_block(uint32_t pc, bool thumb, Dynarmic::A32::IREmitter &ir) {
        const int mode = g_fast.load(std::memory_order_relaxed);
        if (!mode || ir.current_location.IT().IsInITBlock()) return false;
        uint32_t to = pc;
        bool tt = thumb;
        const bool led = (mode & FAST_CALLS) && follow_calls(to, tt);
        const FloatOp op = (mode & FAST_FLOATS) && !tt ? float_at(to) : F_NONE;
        if (op != F_NONE && (!led || hook_find(to) == UINT32_MAX)) {  // (not led: to = pc, which has no hook)
            if (led) { std::lock_guard<std::mutex> l(g_skip_lock); g_skipped.emplace(to, 1); }
            emit_float(op, ir);
            return true;
        }
        if (!led) return false;
        ir.SetTerm(Dynarmic::IR::Term::LinkBlock{ir.current_location.SetPC(to).SetTFlag(tt)});
        return true;
    }
    bool PreCodeReadHook(bool is_thumb, std::uint32_t pc, Dynarmic::A32::IREmitter &ir) override {
        __atomic_fetch_add(&g32_xlat_insns, 1, __ATOMIC_RELAXED);
        if ((g_jit_rec || g_user_on) && !ir.current_location.SingleStepping() && Dynarmic::A32::LocationDescriptor{ir.block.Location()}.PC() == pc) jit_rec(ir.block.Location().Value());
        if (ir.current_location.SingleStepping()) return true;
        const uint32_t hi = g_hooks.size() ? hook_find(pc) : UINT32_MAX;
        if (hi == UINT32_MAX) return Dynarmic::A32::LocationDescriptor{ir.block.Location()}.PC() != pc || !fast_block(pc, is_thumb, ir);
        if (Dynarmic::A32::LocationDescriptor{ir.block.Location()}.PC() != pc) {  // mid-block: end here, link to pc
            ir.SetTerm(Dynarmic::IR::Term::LinkBlockFast{ir.current_location});
            return false;
        }
        ir.CallSupervisor(ir.Imm32(kHookBit | hi));
        if (!g_hooks[hi]->cfn) return true;  // observe: the original instructions follow in this block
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
            hd_stub.store(g_stubs[swi].name, std::memory_order_relaxed);
            if (g_stubtime) { double t0 = stub_now(); g_stubs[swi].fn(ctx); g_stub_ms[swi] += stub_now() - t0; } else
            g_stubs[swi].fn(ctx);
            hd_stub.store(nullptr, std::memory_order_relaxed);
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
std::mutex g_cpus_lock;
std::vector<Cpu *> g_cpus;  // hangdog: every guest thread's Cpu (never removed: threads live as long as the game)
int hd_gettid() {  // a number for the log (Linux / Android: the kernel tid; macOS: the low bits of pthread_threadid_np)
#if defined(_WIN32)
    return 0;
#elif defined(__APPLE__)
    uint64_t id = 0;
    pthread_threadid_np(nullptr, &id);
    return (int)id;
#else
    return (int)gettid();
#endif
}
void hd_dump_guest(Cpu *cpu, const char *where) {
    auto &r = cpu->jit->Regs();
    const char *st = cpu->hd_stub.load(), *hk = cpu->hd_hook.load();
    g32_log("hangdog: guest thread tid %d %s: pc %#x (img %#x) lr %#x (img %#x) sp %#x r0 %#x r1 %#x r2 %#x r3 %#x cpsr %#x depth %d, last hook %s%s, stub %s\n",
            cpu->hd_tid, where, r[15], r[15] - G_IMAGE_BASE, r[14], r[14] - G_IMAGE_BASE, r[13], r[0], r[1], r[2], r[3], cpu->jit->Cpsr(),
            cpu->ctx->depth, hk ? hk : "-", cpu->hd_in_hook.load() ? " (inside it)" : "", st ? st : "-");
}
// Run, but a hangdog halt (UserDefined3) only logs where the guest is and carries on
void jit_run(Cpu *cpu) {
    for (;;) {
        cpu->hd_in_jit.store(1, std::memory_order_relaxed);
        auto hr = cpu->jit->Run();
        cpu->hd_in_jit.store(0, std::memory_order_relaxed);
        if (!Dynarmic::Has(hr, Dynarmic::HaltReason::UserDefined3)) return;
        cpu->jit->ClearHalt(Dynarmic::HaltReason::UserDefined3);
        hd_dump_guest(cpu, "running guest code");
        if (cpu->have_svc || Dynarmic::Has(hr, Dynarmic::HaltReason::UserDefined1)) return;
    }
}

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
    static_cast<Cpu *>(c->jit)->hd_tid = hd_gettid();
    { std::lock_guard<std::mutex> l(g_cpus_lock); g_cpus.push_back(static_cast<Cpu *>(c->jit)); }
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
    std::unique_lock<std::shared_mutex> l(g_hook_lock);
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
    g_hooks.push_back(h);
    g_hook_at[pc] = g_hooks.size() - 1;
    bool over;
    { std::lock_guard<std::mutex> k(g_skip_lock); over = g_skipped.count(pc) != 0; }
    if (over) {  // blocks made before jump over this address: this thread's are made again (none of our hooks sits on a bridge today; the log would say it)
        g32_log("hook %s: %#x lies on a call path that was translated already: this thread's code is made again\n", name, pc - G_IMAGE_BASE);
        if (t_cur) static_cast<Cpu *>(t_cur->jit)->jit->ClearCache();
    }
}

void g32_hook_observe(gaddr addr, g32_hook_fn fn, void *user, const char *name) { hook_add(addr, fn, nullptr, user, name); }
void g32_hook_call(gaddr addr, g32_hook_call_fn fn, void *user, const char *name) { hook_add(addr, nullptr, fn, user, name); }

void g32_hook_report(void) {
    for (Hook *h : g_hooks) g32_log("[hook] %s %#x: %llu\n", h->name, h->pc - G_IMAGE_BASE, (unsigned long long)h->hits.load());
}

const char *g32_hook_name(gaddr pc) {
    const uint32_t i = hook_find(pc & ~1u);
    return i == UINT32_MAX ? "?" : g_hooks[i]->name;
}

int g32_float_native(int on) {  // TEST (floattest113.c): the floats as single instructions or as the library's routines; this thread's code is made again
    const int was = g_fast.load() & FAST_FLOATS ? 1 : 0;
    if (on) g_fast.fetch_or(FAST_FLOATS); else g_fast.fetch_and(~FAST_FLOATS);
    if (t_cur) static_cast<Cpu *>(t_cur->jit)->jit->ClearCache();
    return was;
}

long g32_float_made(const char *name) {  // TEST (floattest113.c): how often this routine was translated as an instruction so far; -1 = no such routine
#if FFD_TEST_HOOKS
    for (const auto &f : k_float) if (!strcmp(f.name, name)) return g_float_made[f.op].load();
#endif
    (void)name;
    return -1;
}

void g32_invalidate(gaddr a, uint32_t n) {
    if (t_cur) static_cast<Cpu *>(t_cur->jit)->jit->InvalidateCacheRange(a, n);
}

uint64_t g32_call(g32 *c, gaddr fn, int n, const uint32_t *args) {
    Cpu *cpu = static_cast<Cpu *>(c->jit);
    // A call from host code that the JIT itself is running right now (an inline stub such as a JNI call, or an observe hook): Run cannot be
    // entered twice, Dynarmic ends the program there (v0.9.0 to v0.9.2: the hero pick's sound). The call is left out and said in the log;
    // tools/smoke/played.sh makes that line a failure. (hd_in_jit: set round every Run by jit_run, per guest thread)
    if (cpu->hd_in_jit.load(std::memory_order_relaxed)) {
        static std::atomic<int> said{0};
        if (said.fetch_add(1, std::memory_order_relaxed) < 8)
            g32_log("FAULT: a guest call from inside the running JIT was left out: function %#x (img %#x), %d arguments\n", fn, (fn & ~1u) - G_IMAGE_BASE, n);
        return 0;
    }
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
            if (!cpu->have_svc) jit_run(cpu);
        } else
            jit_run(cpu);
        cpu->jit->ClearHalt(Dynarmic::HaltReason::UserDefined1);
        if (!cpu->have_svc) g32_fatal("JIT stopped without an SVC at pc %#x", regs[15]);
        uint32_t i = cpu->pending;
        if (i & kHookBit) {  // call hook (see PreCodeReadHook)
            Hook *h = g_hooks[i & ~kHookBit];
            h->hits.fetch_add(1, std::memory_order_relaxed);
            memcpy(c->r, regs.data(), sizeof c->r);
            c->r[15] = h->pc;
            if (h->ofn) h->ofn(c, h->pc, h->ouser);  // a joined observer: registers in, nothing out
            cpu->hd_hook.store(h->name, std::memory_order_relaxed);
            cpu->hd_in_hook.fetch_add(1, std::memory_order_relaxed);
            int act = h->cfn(c, h->pc, h->user);
            cpu->hd_in_hook.fetch_sub(1, std::memory_order_relaxed);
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
        const char *outer_stub = cpu->hd_stub.exchange(g_stubs[i].name, std::memory_order_relaxed);
        if (g_stubtime) { double t0 = stub_now(); g_stubs[i].fn(c); g_stub_ms[i] += stub_now() - t0; } else
        g_stubs[i].fn(c);
        cpu->hd_stub.store(outer_stub, std::memory_order_relaxed);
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
    va_start(ap, fmt);
    char detail[700];
    vsnprintf(detail, sizeof detail, fmt, ap);
    va_end(ap);
    rt_fatal_end(detail);  /* saves.c: the log drained, the player told */
}

}  // extern "C"

/* ---- hangdog (FFD_HANGDOG=1, 12-21: ORCH asked, the one-off 1.1.3 battle freeze): a watchdog thread; when no frame ends for 5 s it logs
 * every host thread's stack (a signal per thread, raw pcs + dladdr) and every guest thread's pc / lr / hook / stub (a guest running JIT code
 * is halted with UserDefined3 and carries on after the log). Up to 3 dumps, 5 s apart. g32_hangdog_frame(n) from the frame loop. */
#if !defined(_WIN32)
#include <dlfcn.h>
#include <pthread.h>
#include <signal.h>
#include <unwind.h>
#if defined(__APPLE__)  // macOS (M 12-21): no /proc, gettid, tgkill or SIGRTMIN: the task's threads from Mach, signalled with pthread_kill
#include <mach/mach.h>
#define HD_SIG SIGUSR2
#else
#include <dirent.h>
#include <sys/syscall.h>
#define HD_SIG (SIGRTMIN + 3)
#endif
namespace {
std::atomic<int> g_hd_frame{0}, g_hd_on{0};
struct HdBt { void *pc[40]; int n; };
HdBt g_hd_bt;
std::atomic<int> g_hd_done{0};
_Unwind_Reason_Code hd_unwind(struct _Unwind_Context *ctx, void *arg) {
    HdBt *b = (HdBt *)arg;
    if (b->n >= 40) return _URC_END_OF_STACK;
    b->pc[b->n++] = (void *)_Unwind_GetIP(ctx);
    return _URC_NO_REASON;
}
void hd_signal(int) {
    g_hd_bt.n = 0;
    _Unwind_Backtrace(hd_unwind, &g_hd_bt);
    g_hd_done.store(1);
}
// one host thread's stack: signal it (the handler unwinds its own stack), then name the pcs. send() returns 0 when the signal went out
template <class Send> void hd_dump_one(long id, const char *name, Send send) {
    g_hd_done.store(0);
    if (send() != 0) return;
    for (int i = 0; i < 100 && !g_hd_done.load(); i++) usleep(2000);
    if (!g_hd_done.load()) { g32_log("hangdog: host thread %ld (%s): no answer\n", id, name); return; }
    std::string line;
    for (int i = 0; i < g_hd_bt.n; i++) {
        Dl_info di{};
        char buf[160];
        if (dladdr(g_hd_bt.pc[i], &di) && di.dli_fname) {
            const char *base = strrchr(di.dli_fname, '/');
            snprintf(buf, sizeof buf, " %s+%#lx%s%s", base ? base + 1 : di.dli_fname, (unsigned long)((char *)g_hd_bt.pc[i] - (char *)di.dli_fbase),
                     di.dli_sname ? ":" : "", di.dli_sname ? di.dli_sname : "");
        } else snprintf(buf, sizeof buf, " %p", g_hd_bt.pc[i]);
        line += buf;
    }
    g32_log("hangdog: host thread %ld (%s):%s\n", id, name, line.c_str());
}
void hd_dump_host() {
#if defined(__APPLE__)
    thread_act_array_t th = nullptr;
    mach_msg_type_number_t n = 0;
    if (task_threads(mach_task_self(), &th, &n) != KERN_SUCCESS) return;
    pthread_t self = pthread_self();
    for (mach_msg_type_number_t i = 0; i < n; i++) {
        pthread_t pt = pthread_from_mach_thread_np(th[i]);
        if (pt && !pthread_equal(pt, self)) {
            uint64_t id = 0;
            char name[64] = "";
            pthread_threadid_np(pt, &id);
            pthread_getname_np(pt, name, sizeof name);
            hd_dump_one((long)id, name[0] ? name : "?", [pt] { return pthread_kill(pt, HD_SIG); });
        }
        mach_port_deallocate(mach_task_self(), th[i]);
    }
    vm_deallocate(mach_task_self(), (vm_address_t)th, n * sizeof th[0]);
#else
    DIR *d = opendir("/proc/self/task");
    if (!d) return;
    int self = hd_gettid();
    while (struct dirent *e = readdir(d)) {
        int tid = atoi(e->d_name);
        if (tid <= 0 || tid == self) continue;
        char path[64], comm[32] = "?";
        snprintf(path, sizeof path, "/proc/self/task/%d/comm", tid);
        if (FILE *f = fopen(path, "r")) { if (fgets(comm, sizeof comm, f)) comm[strcspn(comm, "\n")] = 0; fclose(f); }
        hd_dump_one(tid, comm, [tid] { return (int)syscall(SYS_tgkill, getpid(), tid, HD_SIG); });
    }
    closedir(d);
#endif
}
void *hd_thread(void *) {
    int last = -1, dumps = 0;
    auto t = std::chrono::steady_clock::now();
    for (;;) {
        usleep(250000);
        int f = g_hd_frame.load();
        auto now = std::chrono::steady_clock::now();
        if (f != last) { last = f; t = now; dumps = 0; continue; }
        if (dumps >= 3 || std::chrono::duration<double>(now - t).count() < 5.0) continue;
        dumps++;
        t = now;
        g32_log("hangdog: no frame for 5 s after frame %d (dump %d of 3)\n", f, dumps);
        hd_dump_host();
        std::lock_guard<std::mutex> l(g_cpus_lock);
        for (Cpu *c : g_cpus) {
            const char *st = c->hd_stub.load();
            if (st || c->hd_in_hook.load()) {  // in host code (a stub or a hook): its registers as of the call
                g32 *x = c->ctx;
                g32_log("hangdog: guest thread tid %d in host code: stub %s, hook %s%s, call pc %#x (img %#x) lr %#x (img %#x) depth %d\n", c->hd_tid,
                        st ? st : "-", c->hd_hook.load() ? c->hd_hook.load() : "-", c->hd_in_hook.load() ? " (inside it)" : "", x->r[15], x->r[15] - G_IMAGE_BASE,
                        x->r[14], x->r[14] - G_IMAGE_BASE, x->depth);
            } else if (c->hd_in_jit.load())
                c->jit->HaltExecution(Dynarmic::HaltReason::UserDefined3);  // in the JIT: it logs itself (jit_run) and carries on
            else
                g32_log("hangdog: guest thread tid %d outside guest code (host loop), depth %d\n", c->hd_tid, c->ctx->depth);
        }
    }
    return nullptr;
}
}  // namespace
extern "C" void g32_hangdog_frame(int n) {
    g_hd_frame.store(n, std::memory_order_relaxed);
    static int test = -2;
    if (test == -2) test = test_getenv("FFD_HANGDOG_TEST") ? atoi(test_getenv("FFD_HANGDOG_TEST")) : -1;
    if (n == test) {  // TEST: a 12 s stall after that frame (checks the dumps: at 5 and 10 s). Until a deadline: the dump's signal cuts a sleep short
        auto end = std::chrono::steady_clock::now() + std::chrono::seconds(12);
        while (std::chrono::steady_clock::now() < end) usleep(100000);
    }
}
extern "C" void g32_hangdog_start(void) {
    if (g_hd_on.exchange(1)) return;
    struct sigaction sa{};
    sa.sa_handler = hd_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    sigaction(HD_SIG, &sa, nullptr);
    HdBt b{};
    _Unwind_Backtrace(hd_unwind, &b);  // load the unwinder outside a signal
    pthread_t t;
    pthread_create(&t, nullptr, hd_thread, nullptr);
    pthread_detach(t);
    g32_log("hangdog: on (dumps after 5 s without a frame)\n");
}
#else
extern "C" void g32_hangdog_frame(int) {}
extern "C" void g32_hangdog_start(void) {}
#endif
