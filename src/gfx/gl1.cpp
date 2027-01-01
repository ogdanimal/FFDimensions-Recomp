// GLES 1.x state tracker + WebGPU (Dawn) backend. See gl1.h.
//
// Every draw is converted on the CPU: vertices are fetched from the client arrays, transformed by
// projection x modelview to clip space, remapped from the GL viewport into the whole render target
// (the viewport rectangle becomes part of the scissor), z moved from GL's [-w, w] to WebGPU's [0, w],
// and strips/fans/loops are unrolled to lists. The GPU side is one ubershader (texture environment,
// alpha test, linear/exp fog) and one pipeline per blend/depth/topology combination.
// Game facts this relies on (docs/decomp/RENDER.md): one texture unit, no FBOs, no lighting, the game
// does its own matrix maths, about 200 small draws per frame.
#include "gl1.h"
#include "../runtime/pixpack.h"
extern "C" unsigned artkeep_round(void);  // runtime/artkeep.h
extern "C" size_t artkeep_limit(void);
#include "upscale.h"
#include "titleword.h"
#include "../runtime/wsaxis.h"  // ws_pixel_k (pixel-perfect prototype)
#ifdef __ANDROID__
#include <android/log.h>
#endif

#include <webgpu/webgpu_cpp.h>

#include <algorithm>
#ifdef __aarch64__
#include <arm_neon.h>  // shelf_key
#endif
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>
#include <memory>
#include <thread>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../third_party/stb/stb_image_write.h"
#include "testhooks.h"  /* test_getenv: compiled out of release builds (Fable 6.3) */

extern "C" int g_fixed_clock;  // runtime: deterministic runs (imports_libc.c)
extern "C" int padui_scene(void);  // the game's scene: 1 = the title screen
extern "C" int padui_menu_off_px(int win_w, int win_h);  // BACKLOG #9: the controller look's menu pages move down (wsaxis.h ws_menu_off_px)
static struct { bool on, anchored; float sx, sy, ax, ay; int halign; bool tint; float tr, tg, tb, right, dx; } g_fit;  // text fit (gl1_text_fit), with a colour for the string (gl1_text_tint)
static struct { bool on, anchored; float dx, w; } g_tc;  // text centre (gl1_text_centre): finding 8, the game's centre anchor uses a wider measure
// owner finding 13 (option D): an inactive list's text grey. gl1_grey_capture: the next draw (the game's dim FillRect over a waiting list) is not
// drawn; its box (target clip space) greys, in the next frame, every font-atlas draw (GL_ALPHA texture) centred inside it: colour min(c, 0x80).
// Only draws that came BEFORE the fill in the frame (seq): the fill dimmed what was under it; windows drawn after it (Magic's type column) stayed lit
struct GreyRect { float x0, y0, x1, y1; int seq; };
static struct { bool capture; int seq; std::vector<GreyRect> cur, next; } g_grey;
static int g_tint_map = -1;  // the field map id for FFD_TINT_LOG (gl1_tint_map)
struct TintQuad { uint32_t col; double x0, y0, x1, y1; uint32_t src, dst; };
static std::vector<TintQuad> g_tintq;  // FFD_TINT_LOG: this frame's candidate quads
static void tint_frame_end(int tw, int th, int frame) {
    if (g_tintq.empty()) return;
    std::map<uint32_t, TintQuad> u;  // union box per colour
    for (const TintQuad &q : g_tintq) {
        auto it = u.find(q.col);
        if (it == u.end()) { u[q.col] = q; continue; }
        TintQuad &a = it->second; a.x0 = std::min(a.x0, q.x0); a.y0 = std::min(a.y0, q.y0); a.x1 = std::max(a.x1, q.x1); a.y1 = std::max(a.y1, q.y1);
    }
    g_tintq.clear();
    static std::set<uint64_t> seen;
    for (auto &kv : u) {
        const TintQuad &q = kv.second;
        double ix = std::max(0.0, std::min(q.x1, (double)tw) - std::max(q.x0, 0.0)), iy = std::max(0.0, std::min(q.y1, (double)th) - std::max(q.y0, 0.0));
        bool full = q.x0 <= 1 && q.y0 <= 1 && q.x1 >= tw - 1 && q.y1 >= th - 1;
        if (full || ix * iy < 0.3 * tw * th) continue;
        uint64_t key = ((uint64_t)(uint32_t)g_tint_map << 40) ^ ((uint64_t)q.col << 8) ^ (uint64_t)(int)((q.x1 - q.x0) / 16);
        if (seen.insert(key).second)
            fprintf(stderr, "[gl1] tint: map %d frame %d col %08x blend %#x/%#x box %.0f %.0f %.0f %.0f of %dx%d (not the whole view)\n", g_tint_map, frame, q.col,
                    q.src, q.dst, q.x0, q.y0, q.x1, q.y1, tw, th);
    }
}
static int g_moff_scissor;  // that move for the draw being recorded: the game's own scissor boxes follow it (current_scissor)

namespace {

// ------------------------------------------------------------------ GL constants
enum : uint32_t {
    GL_POINTS = 0, GL_LINES = 1, GL_LINE_LOOP = 2, GL_LINE_STRIP = 3, GL_TRIANGLES = 4,
    GL_TRIANGLE_STRIP = 5, GL_TRIANGLE_FAN = 6,
    GL_NEVER = 0x200, GL_LESS, GL_EQUAL, GL_LEQUAL, GL_GREATER, GL_NOTEQUAL, GL_GEQUAL, GL_ALWAYS,
    GL_ZERO = 0, GL_ONE = 1, GL_SRC_COLOR = 0x300, GL_ONE_MINUS_SRC_COLOR, GL_SRC_ALPHA,
    GL_ONE_MINUS_SRC_ALPHA, GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA, GL_DST_COLOR, GL_ONE_MINUS_DST_COLOR,
    GL_SRC_ALPHA_SATURATE,
    GL_FOG = 0xB60, GL_FOG_DENSITY = 0xB62, GL_FOG_START = 0xB63, GL_FOG_END = 0xB64,
    GL_FOG_MODE = 0xB65, GL_FOG_COLOR = 0xB66, GL_EXP = 0x800, GL_EXP2 = 0x801, GL_LINEAR = 0x2601,
    GL_CULL_FACE = 0xB44, GL_LIGHTING = 0xB50, GL_DEPTH_TEST = 0xB71, GL_ALPHA_TEST = 0xBC0,
    GL_BLEND = 0xBE2, GL_SCISSOR_TEST = 0xC11, GL_TEXTURE_2D = 0xDE1,
    GL_VERTEX_ARRAY = 0x8074, GL_NORMAL_ARRAY = 0x8075, GL_COLOR_ARRAY = 0x8076, GL_TEXTURE_COORD_ARRAY = 0x8078,
    GL_BYTE = 0x1400, GL_UNSIGNED_BYTE, GL_SHORT, GL_UNSIGNED_SHORT, GL_INT, GL_UNSIGNED_INT, GL_FLOAT,
    GL_FIXED = 0x140C,
    GL_MODELVIEW = 0x1700, GL_PROJECTION = 0x1701, GL_TEXTURE = 0x1702,
    GL_ALPHA = 0x1906, GL_RGB = 0x1907, GL_RGBA = 0x1908, GL_LUMINANCE = 0x1909, GL_LUMINANCE_ALPHA = 0x190A,
    GL_UNSIGNED_SHORT_4_4_4_4 = 0x8033, GL_UNSIGNED_SHORT_5_5_5_1 = 0x8034, GL_UNSIGNED_SHORT_5_6_5 = 0x8363,
    GL_TEXTURE_ENV = 0x2300, GL_TEXTURE_ENV_MODE = 0x2200, GL_TEXTURE_ENV_COLOR = 0x2201,
    GL_MODULATE = 0x2100, GL_DECAL = 0x2101, GL_ADD = 0x104, GL_REPLACE = 0x1E01,
    GL_NEAREST = 0x2600, GL_TEXTURE_MAG_FILTER = 0x2800, GL_TEXTURE_MIN_FILTER = 0x2801,
    GL_TEXTURE_WRAP_S = 0x2802, GL_TEXTURE_WRAP_T = 0x2803, GL_REPEAT = 0x2901, GL_CLAMP_TO_EDGE = 0x812F,
    GL_NEAREST_MIPMAP_NEAREST = 0x2700, GL_NEAREST_MIPMAP_LINEAR = 0x2702,
    GL_MIRRORED_REPEAT = 0x8370,
    GL_PALETTE8_RGBA8_OES = 0x8B96,
    GL_COLOR_BUFFER_BIT = 0x4000, GL_DEPTH_BUFFER_BIT = 0x100,
};
constexpr uint32_t GL_BLEND_ENV = 0xBE2;  // GL_BLEND doubles as a texture env mode

// ------------------------------------------------------------------ math
struct Mat4 { float m[16]; };
Mat4 identity() { Mat4 r{}; r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1; return r; }
Mat4 mul(const Mat4 &a, const Mat4 &b) {  // column-major, a * b
    Mat4 r;
    for (int c = 0; c < 4; c++)
        for (int rr = 0; rr < 4; rr++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a.m[k * 4 + rr] * b.m[c * 4 + k];
            r.m[c * 4 + rr] = s;
        }
    return r;
}
inline void xform(const Mat4 &m, const float v[4], float o[4]) {
    for (int r = 0; r < 4; r++) o[r] = m.m[r] * v[0] + m.m[4 + r] * v[1] + m.m[8 + r] * v[2] + m.m[12 + r] * v[3];
}

// ------------------------------------------------------------------ state
struct ArrayPtr { int size = 4; uint32_t type = GL_FLOAT; int stride = 0; const uint8_t *ptr = nullptr; bool on = false; };

struct MatStack {
    Mat4 st[32];
    int top = 0;
    MatStack() { st[0] = identity(); }  // GL starts every matrix at identity
    Mat4 &cur() { return st[top]; }
};

struct Tex {
    uint32_t w = 0, h = 0;         // logical size: what the game and the GL state see
    uint32_t gw = 0, gh = 0;       // GPU size: w, h times the upscale factor (sprite upscaler, upscale.h)
    std::vector<uint8_t> letters;  // a sheet of letters (alpha only) as the game sent it last, w x h bytes: the next time only what is new goes out (letters_again)
    std::vector<uint8_t> src;      // RGBA source of an upscale candidate (kept so a setting change can redo the upload)
    uint64_t up_hash = 0;          // hash of the source the GPU texture holds, when upscaled
    int up_k = 1;                  // upscale factor of the GPU texture
    int pend_k = 0;                // deferred upscale queued for this texture (factor), 0 = none; the GPU holds the plain copy meanwhile
    uint64_t pend_hash = 0;        // source hash the queued scale is for
    uint32_t base_fmt = GL_RGBA;   // GL base format of the last upload (env-mode semantics)
    uint32_t min_f = GL_NEAREST_MIPMAP_LINEAR, mag_f = GL_LINEAR, wrap_s = GL_REPEAT, wrap_t = GL_REPEAT;
    wgpu::Texture tex;
    wgpu::TextureView view;
    wgpu::BindGroup bg;            // texture + sampler, rebuilt when either changes
    bool host = false;             // a host overlay image: the image options leave it alone
    bool map_sheet = false;        // uploaded from FieldClass::LoadChipImage (a field map tile sheet; gl1_mark_next_upload_map)
    bool title_art = false;        // the title logo (upscale::title_art): upscaled in every mode, no size / content rule (owner 12-11)
    bool word_room = false;        // a title logo with room for the port's own word (titleword.h)
    bool pack = false;             // Pixel mode: the player's converted 2010 art (pixpack.c): nearest, never upscaled
    uint32_t alt = 0;              // Pixel mode: the name of this texture's pack version (gl1_tex_pack_alt), 0 = none; record() picks per draw
    bool hand = false;             // .. and this pack version has a second one for the pointing hand, under its name | kHandBit (issue #25)
    uint8_t pack_kind = 0, pack_auto = 0;  // its kind (pixpack.h PIX_*) and whether it is a half-size 1.2.0 version (rule B only)
    uint8_t pack_layout = 0;       // a battle background's layout (wsaxis.h PIXBG_*: pixpack_bg_layout at its upload) and, for PIXBG_OWN, its size
    uint16_t pack_iw = 0, pack_ih = 0;
    uint64_t key[2] = {0, 0};      // what the GPU texture holds, for the shelf (shelf_key); 0, 0 = not known, never on the shelf
    bool kept = false;             // on the shelf: from an earlier battle, for the next one
    bool shared = false;           // came back from the shelf: never written again (a kept frame may show it), other pixels get a texture of their own
    uint32_t top_avg = 0;          // mean colour (0xRRGGBBAA) of the opaque texels of rows 0..3 (gl1_tex_top_avg), 0 = none
};

constexpr uint32_t kTitleWord = 0xfffff000u;  // the title's own word (title_word), this name and the next few: below the overlays' names
constexpr uint32_t kHandBit = 0x20000000u;  // of a pack version's name (0x40000000 | the game's): glGenTextures never reaches it

struct Viewport { int x = 0, y = 0, w = 0, h = 0; };

// Per-draw shader parameters (uniform block, 256-byte slots for dynamic offsets).
struct Uniforms {
    float env_color[4];
    float fog_color[4];
    uint32_t tex_on, env_mode, alpha_func, flags;  // flags bit0 = alpha-only texture, bit1 = fog on, bit2 = no alpha,
                                                   // bit3 = sharp-bilinear (tex_size = texel count)
    float alpha_ref, tex_size[2], pad;
};
static_assert(sizeof(Uniforms) == 64, "uniform layout");
constexpr uint32_t kUniformSlot = 256;

// mc = map-tile clamp rect (u0, v0, u1, v1; Graphics B step 1): the quad's full cell range in normalised UV, all zero for every other draw
struct Vtx { float pos[4]; float col[4]; float uv[2]; float fog; float pad; float mc[4]; };

struct PipeKey {
    uint8_t blend_on, topo, depth_cmp, depth_write, color_write;
    uint16_t src, dst;
    bool operator==(const PipeKey &o) const {  // (not memcmp: there is a filler byte before src, and a copy may leave anything in it)
        return blend_on == o.blend_on && topo == o.topo && depth_cmp == o.depth_cmp && depth_write == o.depth_write && color_write == o.color_write && src == o.src && dst == o.dst;
    }
};
struct PipeKeyHash { size_t operator()(const PipeKey &k) const {
    return (size_t)k.blend_on | (size_t)k.topo << 1 | (size_t)k.depth_cmp << 3 | (size_t)k.depth_write << 7 |
           (size_t)k.color_write << 8 | (size_t)k.src << 9 | (size_t)k.dst << 22; } };

struct DrawCmd {
    PipeKey key;
    uint32_t tex;          // texture name, or ~0u for none
    uint32_t uniform;      // index into the frame's uniform list
    uint32_t first, count; // vertices in the frame buffer
    int sx, sy, sw, sh;    // scissor in target pixels, top-left origin
    // Graphics B step 1b: lw > 0 = a map-layer draw: rendered up front into the layer target `ltex` (lw x lh pixels, the draw's
    // own vertices at one canvas unit per pixel times k), never into the main target; the composite quad that follows it
    // in the list samples that target as an ordinary texture
    uint32_t ltex;
    int lw, lh;
    uint32_t base = ~0u;   // W 12-20: the bound texture before a Pixel mode swap (the kept battle frame picks again at its replay)
};

struct State {
    uint32_t enabled_tex2d = 0, blend = 0, depth_test = 0, alpha_test = 0, fog = 0, scissor_test = 0, cull = 0;
    ArrayPtr vtx, col, tc, nrm;
    float color[4] = {1, 1, 1, 1};
    uint32_t matrix_mode = GL_MODELVIEW;
    MatStack mv, proj, texm;
    Viewport vp;
    int sc_x = 0, sc_y = 0, sc_w = 0, sc_h = 0;
    float clear_color[4] = {0, 0, 0, 0};
    uint32_t blend_src = GL_ONE, blend_dst = GL_ZERO;
    uint32_t alpha_func = GL_ALWAYS; float alpha_ref = 0;
    uint32_t depth_func = GL_LESS; bool depth_mask = true;
    uint32_t fog_mode = GL_EXP; float fog_density = 1, fog_start = 0, fog_end = 1, fog_color[4] = {0, 0, 0, 0};
    uint32_t env_mode = GL_MODULATE; float env_color[4] = {0, 0, 0, 0};
    uint32_t bound = 0;
    uint32_t next_name = 1;
};

State S;
std::unordered_map<uint32_t, Tex> g_tex;   // name 0 is the default texture object

// frame recording
std::vector<Vtx> g_verts;
std::vector<Uniforms> g_unis;
std::vector<DrawCmd> g_draws;
int g_last_draws = 0;
int g_layer_n = 0;  // map layer targets used this frame (Graphics B step 1b)
// Graphics B step 1c: the layer targets of this frame, so a later layer can clear its opaque texels out of an earlier one (erase draws)
struct LayerTgt { uint32_t ltex; int k, sx, sy, sw, sh, lw, lh; double tx, ty, TW, TH, offu, offv; bool pack; };  // pack: Pixel mode art drawn into it
std::vector<LayerTgt> g_lt;
// the last layer target, while its composite quad (or a layer draw merged into it) is still the newest draw: a map draw that
// follows with nothing in between and fits inside its rectangle is drawn into the SAME target (premultiplied over), so stacked
// layers are filtered as one image and no line shows where an upper layer ends over a different lower one
struct LastLayer { size_t end = 0; uint32_t ltex = 0; double ox, oy, W, H, offu, offv; int k, sx, sy, sw, sh; double tx, ty, TW, TH; size_t comp = 0; } g_ll;  // comp: its composite draw
int g_frame_no = 0;
// host overlays: each one this frame gets its own texture name (256 per frame, cycling after); the first marks where the game's draws end
int g_overlay_n = 0;
size_t g_game_draws = SIZE_MAX;
// the last game frame (draws before its overlays), replayed under the settings overlay while the game is paused
std::vector<Vtx> g_snap_verts;
std::vector<Uniforms> g_snap_unis;
std::vector<DrawCmd> g_snap_draws;
bool g_replaying = false;
int g_snap_w = 0, g_snap_h = 0;  // target size the snapshot was drawn at
int g_vsync = -1;  // -1: from FFD_NO_VSYNC
#ifdef __ANDROID__
int g_low_latency = 0;     // owner 12-12 (lever 1 of the input-delay study): with vsync, Mailbox when the surface has it, else Fifo;
#else                      // the default before settings apply = settings.h LOW_LATENCY_DEFAULT (off on Android: worse pacing on the RP5)
int g_low_latency = 1;
#endif
int g_mailbox_avail = -1;  // -1 not known yet (no surface: headless), 0 / 1 from the surface's capabilities
int g_present_fifo = 1;    // the configured present mode blocks at the display's rate (Fifo); 1 without a surface
bool g_trace = false;  // FFD_GL_TRACE=<frame> or <first>-<last>: log every draw of those frames
// is frame f in FFD_GL_TRACE (one frame number, or an inclusive range a-b; parsed once)
bool trace_wanted(int f) {
    static int lo = -1, hi = -2, parsed;
    if (!parsed) {
        parsed = 1;
        const char *tr = getenv("FFD_GL_TRACE");
        if (tr && *tr) {
            char *end;
            lo = hi = (int)strtol(tr, &end, 10);
            if (*end == '-') hi = (int)strtol(end + 1, nullptr, 10);
        }
    }
    return f >= lo && f <= hi;
}
int g_tw = 1280, g_th = 720;  // window (surface) size in pixels: what the game and the host overlays draw in
// Image options (gl1_set_image_options). Defaults = the original look: the game's own filters, one target pixel per
// window pixel, a plain copy to the window.
int g_filter = GL1_FILTER_ORIGINAL, g_ss = 1, g_post = GL1_POST_OFF;
float g_rs = 1;               // render scale: target pixels per window pixel (2 = supersampling, <1 = native 640x384)
int g_rw = 1280, g_rh = 720;  // offscreen render target (game draws) in pixels
int g_max_tex = 4096;         // the device's maxTextureDimension2D (default limits are 4096 on Dawn/Metal: 2x supersampling a 4K window needs 7680)
float g_wide = 0;             // >1: game draws use the GL viewport widened about its centre by this factor (gl1_set_wide)
float g_canvas = 0;           // >1: game draws are clipped to that widened viewport but mapped as before (gl1_set_canvas)
float g_wide_y = 0;           // the same two on the y axis (order B: windows narrower than 5:3), about the centre
float g_canvas_y = 0;
bool g_own_edges = false;     // gl1_own_edges
bool g_drop = false;          // drop the game's draws until the frame ends (gl1_drop_game_draws)
int g_fitbox = 0;             // gl1_set_fitbox: game draws in the game's own fit box (Large battle windows)
float g_fitbox_f = 1.0f;      // ... scaled by this about the target's centre (gl1_set_fitbox_scale: Large's margin)
struct FitBox { float x0, y0, x1, y1; };
std::vector<FitBox> g_fitbox_cur, g_fitbox_last;  // the fit-box draws' extents (NDC) this frame / the last recorded frame
void update_render_size();

// ------------------------------------------------------------------ GPU
struct Gpu {
    wgpu::Instance instance;
    wgpu::Adapter adapter;
    wgpu::Device device;
    wgpu::Queue queue;
    wgpu::Surface surface;
    wgpu::TextureFormat surface_fmt = wgpu::TextureFormat::BGRA8Unorm;
    bool surface_ok = false;
    wgpu::Texture target, depth;       // offscreen frame (RGBA8) + depth: the game's draws, g_rw x g_rh
    wgpu::TextureView target_view, depth_view;
    wgpu::Texture out, out_depth;      // window-sized frame: the final pass + host overlays; presented and screenshotted
    wgpu::TextureView out_view, out_depth_view;
    wgpu::RenderPipeline post_pipe;
    wgpu::BindGroupLayout post_bgl;
    wgpu::BindGroup post_bg;
    wgpu::Buffer post_ubuf;
    wgpu::Sampler linear_sampler;
    wgpu::ShaderModule shader, blit_shader;
    wgpu::BindGroupLayout bgl_uni, bgl_tex;
    wgpu::PipelineLayout layout;
    std::unordered_map<PipeKey, wgpu::RenderPipeline, PipeKeyHash> pipes;
    wgpu::RenderPipeline blit_pipe;
    wgpu::BindGroupLayout blit_bgl;
    wgpu::BindGroup blit_bg;
    wgpu::Sampler blit_sampler;
    wgpu::Buffer vbuf, ubuf;
    uint64_t vbuf_size = 0, ubuf_size = 0;
    wgpu::BindGroup uni_bg;
    std::unordered_map<uint32_t, wgpu::Sampler> samplers;
    Tex white;
    // map-sheet layer passes: NEAREST sampler and depth target. Here, not function-local statics, so gl1_gpu_shutdown releases them
    // with the device: a static's destructor in ffd113.dll would run at DLL detach, after Dawn's driver threads are gone (12-10 crash)
    wgpu::Sampler layer_sampler;
    struct LayerDepth { wgpu::Texture tex; wgpu::TextureView view; uint32_t w = 0, h = 0, last = 0; };
    std::vector<LayerDepth> layer_depth;  // one per layer target size in use (a pass's attachments share one size)
    bool ready = false;
};
Gpu G;

void log_msg(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void log_msg(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
#ifdef __ANDROID__
    __android_log_vprint(ANDROID_LOG_INFO, "ffd", fmt, ap);  // stderr is not logcat on Android
    va_end(ap);
    va_start(ap, fmt);
#endif
    fputs("[gl1] ", stderr);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

Mat4 &cur_matrix() {
    return S.matrix_mode == GL_PROJECTION ? S.proj.cur() : S.matrix_mode == GL_TEXTURE ? S.texm.cur() : S.mv.cur();
}
MatStack &cur_stack() { return S.matrix_mode == GL_PROJECTION ? S.proj : S.matrix_mode == GL_TEXTURE ? S.texm : S.mv; }

// ------------------------------------------------------------------ vertex fetch
float fetch1(const uint8_t *p, uint32_t type, int i, bool normalize) {
    switch (type) {
    case GL_FLOAT: { float f; memcpy(&f, p + 4 * i, 4); return f; }
    case GL_FIXED: { int32_t v; memcpy(&v, p + 4 * i, 4); return v / 65536.0f; }
    case GL_SHORT: { int16_t v; memcpy(&v, p + 2 * i, 2); return normalize ? std::max(v / 32767.0f, -1.0f) : v; }
    case GL_UNSIGNED_SHORT: { uint16_t v; memcpy(&v, p + 2 * i, 2); return normalize ? v / 65535.0f : v; }
    case GL_BYTE: { int8_t v = (int8_t)p[i]; return normalize ? std::max(v / 127.0f, -1.0f) : v; }
    case GL_UNSIGNED_BYTE: return normalize ? p[i] / 255.0f : p[i];
    default: return 0;
    }
}
int type_size(uint32_t type) {
    switch (type) {
    case GL_BYTE: case GL_UNSIGNED_BYTE: return 1;
    case GL_SHORT: case GL_UNSIGNED_SHORT: return 2;
    default: return 4;
    }
}
void fetch(const ArrayPtr &a, int idx, float out[4], bool normalize) {
    int stride = a.stride ? a.stride : a.size * type_size(a.type);
    const uint8_t *p = a.ptr + (size_t)idx * stride;
    for (int i = 0; i < a.size && i < 4; i++) out[i] = fetch1(p, a.type, i, normalize);
}

// ------------------------------------------------------------------ draw recording
uint32_t push_uniforms() {
    Uniforms u{};
    const Tex *t = nullptr;
    if (S.enabled_tex2d) {
        auto it = g_tex.find(S.bound);
        if (it != g_tex.end() && it->second.tex) t = &it->second;
    }
    memcpy(u.env_color, S.env_color, sizeof u.env_color);
    memcpy(u.fog_color, S.fog_color, sizeof u.fog_color);
    u.tex_on = t != nullptr;
    u.env_mode = S.env_mode == GL_REPLACE ? 1 : S.env_mode == GL_DECAL ? 2 : S.env_mode == GL_BLEND_ENV ? 3
                 : S.env_mode == GL_ADD ? 4 : 0;
    u.alpha_func = S.alpha_test ? S.alpha_func - GL_NEVER : 7;
    u.alpha_ref = S.alpha_ref;
    u.flags = (t && t->base_fmt == GL_ALPHA ? 1u : 0u) | (S.fog ? 2u : 0u) |
              (t && (t->base_fmt == GL_RGB || t->base_fmt == GL_LUMINANCE) ? 4u : 0u);
    if (t && !t->host && ((g_filter == GL1_FILTER_SHARP && t->mag_f != GL_NEAREST) || (t->pack && g_filter != GL1_FILTER_NEAREST))) {  // sharp-bilinear (shader, linear sampler); Pixel mode art: always unless Nearest (B SETTINGS-B.md section 7: even pixels at any scale)
        u.flags |= 8u;
        u.tex_size[0] = (float)t->gw;  // GPU texel count (an upscaled sprite has k times the game's)
        u.tex_size[1] = (float)t->gh;
    }
    if (!g_unis.empty() && memcmp(&g_unis.back(), &u, sizeof u) == 0) return (uint32_t)g_unis.size() - 1;
    g_unis.push_back(u);
    return (uint32_t)g_unis.size() - 1;
}
uint32_t push_uniform_copy(const Uniforms &u) {
    if (!g_unis.empty() && memcmp(&g_unis.back(), &u, sizeof u) == 0) return (uint32_t)g_unis.size() - 1;
    g_unis.push_back(u);
    return (uint32_t)g_unis.size() - 1;
}

// Scissor in target pixels (top-left origin) = GL viewport, intersected with the GL scissor box.
void current_scissor(int &x, int &y, int &w, int &h, bool use_viewport) {
    int x0 = 0, y0 = 0, x1 = g_tw, y1 = g_th;  // GL bottom-left coordinates
    if (use_viewport) {
        x0 = std::max(x0, S.vp.x); y0 = std::max(y0, S.vp.y);
        x1 = std::min(x1, S.vp.x + S.vp.w); y1 = std::min(y1, S.vp.y + S.vp.h);
    }
    if (S.scissor_test) {
        int sx = S.sc_x, sy = S.sc_y, sw = S.sc_w, sh = S.sc_h;
        if (int pk = g_game_draws == SIZE_MAX && !g_fitbox ? ws_pixel_k(g_tw, g_th) : 0) {  // pixel-perfect prototype: the game sets its scissors in
            // its own fit box (scale min(W/640, H/384), centred); map them into the whole-scale box 640k x 384k (wsaxis.h)
            double fs = std::min((double)g_tw / 640.0, (double)g_th / 384.0), r = pk / fs;
            double fox = (g_tw - 640.0 * fs) / 2, foy = (g_th - 384.0 * fs) / 2, pox = (g_tw - 640.0 * pk) / 2, poy = (g_th - 384.0 * pk) / 2;
            sx = (int)std::lround((sx - fox) * r + pox); sy = (int)std::lround((sy - foy) * r + poy);
            sw = (int)std::lround(sw * r); sh = (int)std::lround(sh * r);
        } else if (g_fitbox && g_fitbox_f != 1.0f && g_game_draws == SIZE_MAX) {  // Large's margin: the game's fit-box scissors scaled with the box
            double f = g_fitbox_f, cx = g_tw * 0.5, cy = g_th * 0.5;
            sx = (int)std::lround(cx + (sx - cx) * f); sy = (int)std::lround(cy + (sy - cy) * f);
            sw = (int)std::lround(sw * f); sh = (int)std::lround(sh * f);
        }
        sy -= g_moff_scissor;  // #9: GL y is bottom-up, the box moved down
        x0 = std::max(x0, sx); y0 = std::max(y0, sy);
        x1 = std::min(x1, sx + sw); y1 = std::min(y1, sy + sh);
    }
    if (x1 < x0) x1 = x0;
    if (y1 < y0) y1 = y0;
    x = x0; w = x1 - x0; h = y1 - y0; y = g_th - y1;
    if (g_game_draws == SIZE_MAX && (g_rw != g_tw || g_rh != g_th)) {  // game draws land in the render target
        int rx0 = (int)std::lround((double)x * g_rw / g_tw), ry0 = (int)std::lround((double)y * g_rh / g_th);
        int rx1 = (int)std::lround((double)(x + w) * g_rw / g_tw), ry1 = (int)std::lround((double)(y + h) * g_rh / g_th);
        x = std::min(rx0, g_rw); y = std::min(ry0, g_rh); w = std::min(rx1, g_rw) - x; h = std::min(ry1, g_rh) - y;
    }
}

uint8_t topo_of(uint32_t mode) { return mode <= GL_LINE_STRIP ? (mode == GL_POINTS ? 2 : 1) : 0; }

// Graphics B step 1: field map tile draws (DrawMapChips, docs/decomp/GFX-B43.md). The game insets every quad's UVs by half a
// texel (31 texels stretched over 32 units) and draws LINEAR: a faint grid when magnified. A draw is a map draw only when
// the bound texture was tagged at upload (guest call stack holds LoadChipImage) AND every UV sits on the 0.5 / 31.5 mod 32
// texel pattern. Then each quad's UVs go to the full cell range and the shader clamps to the quad's own texel centres.
bool map_tiles(std::vector<Vtx> &tv, int count, bool game, double &ppu_out) {
    static const bool log = getenv("FFD_MAPSEAM_LOG") != nullptr;
    auto it = g_tex.find(S.bound);
    if (it == g_tex.end() || !it->second.tex) return false;
    Tex &t = it->second;
    bool shape = !t.host && t.w == 512 && t.h == 512 && t.base_fmt == GL_RGBA && t.wrap_s == GL_CLAMP_TO_EDGE &&
                 t.wrap_t == GL_CLAMP_TO_EDGE && count % 6 == 0;
    bool pat = shape;
    for (int i = 0; pat && i < count; i++)
        for (int a = 0; a < 2; a++) {
            double m = std::fmod((double)tv[i].uv[a] * 512.0, 32.0);
            if (std::fabs(m - 0.5) > 1e-3 && std::fabs(m - 31.5) > 1e-3) { pat = false; break; }
        }
    if (log && pat != t.map_sheet) {
        static std::set<uint32_t> seen;
        if (seen.insert(S.bound).second)
            fprintf(stderr, "mapseam: tag %d pattern %d only: tex %u %ux%u fmt %#x wrap %#x/%#x n %d uv0 %.5f %.5f\n", (int)t.map_sheet,
                    (int)pat, S.bound, t.w, t.h, t.base_fmt, t.wrap_s, t.wrap_t, count, tv[0].uv[0], tv[0].uv[1]);
    }
    if (!(pat && t.map_sheet)) return false;
    // pixels per 640x384 canvas unit in the render target: at the native 384-line render nothing changes
    double ppu = (double)S.vp.h * (game ? (double)g_rh / g_th : 1.0) / 384.0;
    if (log) {
        static std::set<uint32_t> seen;
        if (seen.insert(S.bound).second) fprintf(stderr, "mapseam: map draw classified: tex %u n %d ppu %.3f filter mag %#x\n", S.bound, count, ppu, t.mag_f);
    }
    if (ppu <= 1.001) return false;
    ppu_out = ppu;
    for (int q = 0; q < count; q += 6) {
        float lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
        for (int i = q; i < q + 6; i++)
            for (int a = 0; a < 2; a++) {
                double x = (double)tv[i].uv[a] * 512.0;
                x += std::fmod(x, 32.0) < 1.0 ? -0.5 : 0.5;  // back to the cell edge
                tv[i].uv[a] = (float)(x / 512.0);
                lo[a] = std::min(lo[a], tv[i].uv[a]); hi[a] = std::max(hi[a], tv[i].uv[a]);
            }
        for (int i = q; i < q + 6; i++) { tv[i].mc[0] = lo[0]; tv[i].mc[1] = lo[1]; tv[i].mc[2] = hi[0]; tv[i].mc[3] = hi[1]; }
    }
    return true;
}

// Graphics B step 1b: a magnified 2D-view map draw, redone as one canvas-size layer. The vertices at g_verts[start, start+n) (clip
// space of the render target, UVs already on the full cell range) are drawn 1:1 (one canvas unit = k pixels, k = the sheet's upscale
// factor, 1 until the map upscaler exists) with NEAREST into the layer target, premultiplied; a screen quad then samples that
// target with the user's filter and the game's blend (SRC_ALPHA, 1-SRC_ALPHA, as premultiplied: ONE, 1-SRC_ALPHA).
// Gate (2D view): the sheet is LINEAR (the game sets NEAREST in 3D view), the projection is an orthographic one, the blend is the
// map's, no fog / depth, and every quad corner sits on the integer canvas grid (a constant sub-unit offset is kept). Anything else
// (3D view, the encounter zoom) keeps the step 1 path: returns false.
float g_map_ppu, g_map_ppu_last;  // screen pixels of one map unit in this frame's flat map draws, and in the last frame's (0 = no flat map)
struct MapXf { float a, b, c, d, sx, ox, sy, oy; } g_mxf;  // record(): model x -> clip a*x+b, y -> c*y+d; clip -> target clip sx*x+ox, sy*y+oy
bool map_canvas(uint32_t start, uint32_t n, DrawCmd &d) {
    static const bool off = test_getenv("FFD_NO_MAPLAYER") != nullptr;
    static const bool log = getenv("FFD_MAPSEAM_LOG") != nullptr;
    auto it = g_tex.find(S.bound);
    if (off || it == g_tex.end() || g_game_draws != SIZE_MAX || g_rw <= 0) return false;
    const Tex &t = it->second;
    const Mat4 m = mul(S.proj.cur(), S.mv.cur());
    const Mat4 &pm = S.proj.cur();
    if (t.mag_f != GL_LINEAR || pm.m[3] != 0 || pm.m[7] != 0 || pm.m[11] != 0 || pm.m[15] != 1) return false;
    for (int i : {1, 2, 3, 4, 6, 7, 8, 9, 11}) if (m.m[i] != 0) return false;  // scale + translate only
    if (m.m[0] <= 0 || m.m[5] == 0 || m.m[15] != 1) return false;
    g_map_ppu = g_mxf.a * g_mxf.sx * (float)g_tw * 0.5f;
    if (!S.blend || S.blend_src != GL_SRC_ALPHA || S.blend_dst != GL_ONE_MINUS_SRC_ALPHA || S.fog || S.depth_test || S.env_mode != GL_MODULATE) return false;
    if (n == 0 || n % 6) return false;
    const MapXf &X = g_mxf;
    const double ydir = X.c < 0 ? 1.0 : -1.0;  // screen-down direction of model y
    const int k = std::max(1, t.up_k);
    // model (game canvas) units from the target-clip positions, undoing the viewport remap and the matrix
    auto mx = [&](double px) { return ((px / g_rw * 2.0 - 1.0 - X.ox) / X.sx - X.b) / X.a; };
    auto my = [&](double py) { return ((1.0 - py / g_rh * 2.0 - X.oy) / X.sy - X.d) / X.c; };
    std::vector<double> u(n), v(n);
    for (uint32_t i = 0; i < n; i++) {
        const Vtx &a = g_verts[start + i];
        if (a.pos[3] != 1.0f) return false;
        u[i] = ((a.pos[0] - X.ox) / X.sx - X.b) / X.a;
        v[i] = ydir * (((a.pos[1] - X.oy) / X.sy - X.d) / X.c);
    }
    double offu = u[0] - std::round(u[0]), offv = v[0] - std::round(v[0]);
    double bx0 = 1e9, by0 = 1e9, bx1 = -1e9, by1 = -1e9;
    for (uint32_t i = 0; i < n; i++) {
        u[i] -= offu; v[i] -= offv;
        if (std::fabs(u[i] - std::round(u[i])) > 0.02 || std::fabs(v[i] - std::round(v[i])) > 0.02) {
            if (log) fprintf(stderr, "maplayer: off-grid vertex %u: u %.4f v %.4f (off %.4f %.4f)\n", i, u[i], v[i], offu, offv);
            return false;
        }
        u[i] = std::round(u[i]); v[i] = std::round(v[i]);
        bx0 = std::min(bx0, u[i]); bx1 = std::max(bx1, u[i]); by0 = std::min(by0, v[i]); by1 = std::max(by1, v[i]);
    }
    // layer extent in canvas units: the map's bounding box inside the scissor box (what the target can show), integer edges
    double sxa = mx(d.sx) - offu, sxb = mx(d.sx + d.sw) - offu;
    double sya = ydir * my(d.sy) - offv, syb = ydir * my(d.sy + d.sh) - offv;
    double sx0 = std::floor(std::min(sxa, sxb)), sx1 = std::ceil(std::max(sxa, sxb));
    double sy0 = std::floor(std::min(sya, syb)), sy1 = std::ceil(std::max(sya, syb));
    double ox = std::max(bx0, sx0), ex = std::min(bx1, sx1), oy = std::max(by0, sy0), ey = std::min(by1, sy1);
    if (ex <= ox || ey <= oy) { g_verts.resize(start); return true; }  // nothing visible
    double W = ex - ox, H = ey - oy;
    // the layer target covers the whole scissor box (so a merged layer always fits its frame);
    // the composite quad covers only the map's rectangle (ox..ex, oy..ey)
    // the size rounds up to 16 canvas units: the scissor box's extent flips by a unit as the map scrolls (sub-unit offsets), and a new
    // size re-creates the target (a 4608 x 5184 one with xbrz4x at zoom 1.5: an allocation + zero fill every frame while walking, owner 12-15)
    const double tx = sx0, ty = sy0, TW = std::ceil((sx1 - sx0) / 16.0) * 16.0, TH = std::ceil((sy1 - sy0) / 16.0) * 16.0;
    if (log) { static int c; if (c++ < 12) fprintf(stderr, "maplayer: k %d layer tex %u rect x %g..%g y %g..%g off %.3f %.3f scissor %d,%d %dx%d\n", k, S.bound, ox, ex, oy, ey, offu, offv, d.sx, d.sy, d.sw, d.sh); }
    if (TW * k > g_max_tex || 2 * TH * k > g_max_tex) return false;  // the target holds the layer (upper half) and the covered-amount map (lower half)
    const int lw = (int)(TW * k), lh = (int)(TH * k);
    // mask = false: the layer in the upper half of the target; true: the lower half (only erase draws write it: how much of each texel a later layer covers)
    auto push_layer_verts = [&](const std::vector<Vtx> &src, bool mask, bool keepcol = false, const LayerTgt *T = nullptr) {
        const double ttx = T ? T->tx : tx, tty = T ? T->ty : ty, tTW = T ? T->TW : TW, tTH = T ? T->TH : TH;
        for (uint32_t i = 0; i < n; i++) {
            Vtx a = src[i];
            a.pos[0] = (float)((u[i] - ttx) / tTW * 2.0 - 1.0);
            a.pos[1] = (float)(((1.0 - (v[i] - tty) / tTH * 2.0) + (mask ? -1.0 : 1.0)) * 0.5);
            a.pos[2] = 0.5f; a.pos[3] = 1.0f;
            a.mc[0] = a.mc[1] = a.mc[2] = a.mc[3] = 0;  // no clamp needed at 1:1
            if (mask && !keepcol) a.col[0] = a.col[1] = a.col[2] = a.col[3] = 1.0f;
            g_verts.push_back(a);
        }
    };
    std::vector<Vtx> src(g_verts.begin() + start, g_verts.begin() + start + n);
    g_verts.resize(start);
    // the map cell grid (canvas units): the first quad's corner, and its size divided by the number of sheet cells it shows.
    // The game draws a run of tiles that follow each other on the sheet as ONE wide quad (DrawMapChips), so a first quad may be two or
    // more cells wide. Until 12-25 its whole size was taken as the cell. A layer with such a first quad then had a grid twice as wide:
    // at every second tile edge it kept the smooth filter while the layer under it, cleared there by the erase draws, cut hard, and the
    // first pixel column inside the covered cell showed the upper tile at part strength over whatever lay below: a thin dark line one
    // pixel wide and one tile high, at most window sizes, coming and going with the scroll (a player's report on v0.9.0, the snow village)
    double cell_x = 1e9, cell_y = 1e9, cell_x1 = -1e9, cell_y1 = -1e9, cell_u0 = 1e9, cell_u1 = -1e9, cell_v0 = 1e9, cell_v1 = -1e9;
    for (uint32_t i = 0; i < 6 && i < n; i++) {
        cell_x = std::min(cell_x, u[i]); cell_x1 = std::max(cell_x1, u[i]); cell_y = std::min(cell_y, v[i]); cell_y1 = std::max(cell_y1, v[i]);
        cell_u0 = std::min(cell_u0, (double)src[i].uv[0]); cell_u1 = std::max(cell_u1, (double)src[i].uv[0]);
        cell_v0 = std::min(cell_v0, (double)src[i].uv[1]); cell_v1 = std::max(cell_v1, (double)src[i].uv[1]);
    }
    // (a map sheet is 16 x 16 cells, and the UVs are on the full cell range since map_tiles)
    const double cells_x = std::max(1.0, std::round((cell_u1 - cell_u0) * 16.0)), cells_y = std::max(1.0, std::round((cell_v1 - cell_v0) * 16.0));
    const double cell_w = (cell_x1 - cell_x) / cells_x, cell_h = (cell_y1 - cell_y) / cells_y;
    static const int log_at = getenv("FFD_MAPSEAM_FRAME") ? atoi(getenv("FFD_MAPSEAM_FRAME")) : -1;  // FFD_MAPSEAM_LOG: the layers of this frame
    // FFD_MAPSEAM_LOG: every layer whose cell is not the usual 32 x 32 canvas units (a sheet that is not 16 x 16 cells, a flipped or odd first quad)
    if (log && (cell_w != 32.0 || cell_h != 32.0)) { static int c; if (c++ < 5000) fprintf(stderr, "maplayer: ODD CELL %g x %g: frame %d tex %u, first quad %g x %g, uv %g..%g %g..%g, sheet %u x %u\n", cell_w, cell_h, g_frame_no, S.bound, cell_x1 - cell_x, cell_y1 - cell_y, cell_u0, cell_u1, cell_v0, cell_v1, t.w, t.h); }
    if (log && g_frame_no == log_at) { fprintf(stderr, "maplayer: frame %d tex %u: first quad %g x %g at %g %g (%g x %g cells: a cell is %g x %g); %u quads; k %d target at %g %g size %g x %g\n", g_frame_no, S.bound, cell_x1 - cell_x, cell_y1 - cell_y, cell_x, cell_y, cells_x, cells_y, cell_w, cell_h, n / 6, k, tx, ty, TW, TH); }
    static const bool g_no_celledge = test_getenv("FFD_NO_CELLEDGE") != nullptr;  // TEST: the composite's cell edges as before 12-19
    // erase draws: this layer's texels that are fully opaque are cleared out of every EARLIER layer target of the frame with the same
    // geometry (colour half and weight of the mask half), so that lower layer neither draws nor bleeds colour that this layer covers.
    // The draws belong to the earlier target's pass, after its own draws; nothing in the game's draw order moves
    auto erase_into_earlier = [&](uint32_t self) {
        for (const LayerTgt &T : g_lt) {
            if (T.ltex == self || T.k != k || std::fabs(T.offu - offu) > 1e-3 || std::fabs(T.offv - offv) > 1e-3 || T.sx != d.sx || T.sy != d.sy ||
                T.sw != d.sw || T.sh != d.sh) continue;
            for (int mk = 0; mk < 2; mk++) {
                const uint32_t first = (uint32_t)g_verts.size();
                push_layer_verts(src, mk, true, &T);
                DrawCmd ed = d;
                ed.key.blend_on = 1; ed.key.src = mk ? GL_ONE : GL_ZERO; ed.key.dst = mk ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA;
                ed.key.depth_cmp = 7; ed.key.depth_write = 0;
                ed.ltex = T.ltex; ed.lw = T.lw; ed.lh = 2 * T.lh;
                ed.sx = 0; ed.sy = mk ? T.lh : 0; ed.sw = T.lw; ed.sh = T.lh;
                ed.first = first; ed.count = n;
                Uniforms lu = g_unis[d.uniform];
                lu.flags = (lu.flags & ~8u) | 64u | (mk ? 128u : 0u);
                lu.alpha_func = 6; lu.alpha_ref = 0.99f;
                ed.uniform = push_uniform_copy(lu);
                g_draws.push_back(ed);
            }
        }
    };
    const LastLayer &L = g_ll;
    if (L.ltex && L.end == g_draws.size() && L.k == k && L.offu == offu && L.offv == offv && L.sx == d.sx && L.sy == d.sy && L.sw == d.sw &&
        L.sh == d.sh && L.tx == tx && L.ty == ty && L.TW == TW && L.TH == TH && ox >= L.ox && oy >= L.oy && ex <= L.ox + L.W && ey <= L.oy + L.H) {
        // merge into the previous layer target: its composite quad already sits at this place in the draw order
        for (int mk = 0; mk < 1; mk++) {
            const uint32_t first = (uint32_t)g_verts.size();
            push_layer_verts(src, mk);
            DrawCmd md = d;
            md.key.blend_on = 1; md.key.src = GL_ONE; md.key.dst = GL_ONE_MINUS_SRC_ALPHA;  // premultiplied over the layers below
            md.key.depth_cmp = 7; md.key.depth_write = 0;
            md.ltex = L.ltex;
            md.lw = lw; md.lh = 2 * lh;
            md.sx = 0; md.sy = mk ? lh : 0; md.sw = lw; md.sh = lh;
            md.first = first; md.count = n;
            Uniforms lu = g_unis[d.uniform];
            lu.flags = (lu.flags & ~8u) | 16u;
            if (mk) { md.tex = ~0u; lu.tex_on = 0; lu.alpha_func = 7; }
            md.uniform = push_uniform_copy(lu);
            g_draws.push_back(md);
        }
        erase_into_earlier(L.ltex);
        if (t.pack) for (LayerTgt &T : g_lt) if (T.ltex == L.ltex && !T.pack) {
            T.pack = true;
            if (g_filter == GL1_FILTER_ORIGINAL && g_ll.comp < g_draws.size()) {  // the composite now samples Pixel mode art: the sharp shader too
                Uniforms cu = g_unis[g_draws[g_ll.comp].uniform];
                cu.flags |= 8u; cu.tex_size[0] = (float)T.lw; cu.tex_size[1] = (float)(2 * T.lh);
                g_draws[g_ll.comp].uniform = push_uniform_copy(cu);
            }
        }
        g_ll.end = g_draws.size();
        if (log) { static int c; if (c++ < 12) fprintf(stderr, "maplayer: merged tex %u into layer %#x\n", S.bound, L.ltex); }
        return true;
    }
    DrawCmd ld = d;
    uint32_t li = 0;
    for (int mk = 0; mk < 1; mk++) {
        const uint32_t first = (uint32_t)g_verts.size();
        push_layer_verts(src, mk);
        ld = d;
        ld.key.blend_on = 0; ld.key.src = ld.key.dst = 0;
        ld.key.depth_cmp = 7; ld.key.depth_write = 0;
        if (!mk) li = (uint32_t)g_layer_n++;
        ld.ltex = 0xF0000000u + li;
        ld.lw = lw; ld.lh = 2 * lh;
        ld.sx = 0; ld.sy = mk ? lh : 0; ld.sw = lw; ld.sh = lh;
        ld.first = first; ld.count = n;
        Uniforms lu = g_unis[d.uniform];
        lu.flags = (lu.flags & ~8u) | 16u;  // nearest + premultiplied output
        if (mk) { ld.tex = ~0u; lu.tex_on = 0; lu.alpha_func = 7; }
        ld.uniform = push_uniform_copy(lu);
        g_draws.push_back(ld);
    }
    erase_into_earlier(ld.ltex);
    g_lt.push_back({ld.ltex, k, d.sx, d.sy, d.sw, d.sh, lw, lh, tx, ty, TW, TH, offu, offv, t.pack});
    // composite quad: the map's canvas rectangle (plus the constant sub-unit offset) back in render-target clip space; UVs are
    // that rectangle inside the layer target, and mc clamps the sample to its edge texel centres (hard map edge, as the game)
    auto cxp = [&](double x) { return (float)((X.a * x + X.b) * X.sx + X.ox); };
    auto cyp = [&](double y) { return (float)((X.c * (ydir * y) + X.d) * X.sy + X.oy); };
    const float u0 = (float)((ox - tx) / TW), u1 = (float)((ex - tx) / TW), v0 = (float)((oy - ty) / TH * 0.5), v1 = (float)((ey - ty) / TH * 0.5);  // layer = upper half of the target
    uint32_t cstart = (uint32_t)g_verts.size();
    auto rect = [&](double xa, double xb, double ya, double yb) {  // canvas units of the layer
        const float x0 = cxp(xa + offu), x1 = cxp(xb + offu), y0 = cyp(ya + offv), y1 = cyp(yb + offv);
        const float ua = (float)((xa - tx) / TW), ub = (float)((xb - tx) / TW), va = (float)((ya - ty) / TH * 0.5), vb = (float)((yb - ty) / TH * 0.5);
        const float qx[6] = {x0, x1, x0, x1, x1, x0}, qy[6] = {y0, y0, y1, y0, y1, y1}, qu[6] = {ua, ub, ua, ub, ub, ua}, qv[6] = {va, va, vb, va, vb, vb};
        for (int i = 0; i < 6; i++) {
            Vtx a{};
            a.pos[0] = qx[i]; a.pos[1] = qy[i]; a.pos[2] = 0.5f; a.pos[3] = 1.0f;
            a.col[0] = a.col[1] = a.col[2] = a.col[3] = 1.0f;
            a.uv[0] = qu[i]; a.uv[1] = qv[i]; a.fog = 1;
            a.mc[0] = u0; a.mc[1] = v0; a.mc[2] = u1; a.mc[3] = v1;
            g_verts.push_back(a);
        }
    };
    rect(ox, ex, oy, ey);
    // With the cell grid on, a strip one canvas unit wide goes around the map's rectangle, on every side where the target has room.
    // Which layer draws a pixel is then never decided by where the quad ends, only by the frame's one cell grid: a quad edge exactly
    // through a pixel's middle left that pixel to nobody (the layer below, erased under this layer's tile, took the cell above the
    // edge; this quad did not reach the pixel: cave map 900, one black row a tile long, 12-25). In the strips the shader takes the
    // cell's own hard sample (mc stays the map's rectangle; outside it the target is empty), so nothing is drawn there but such a
    // pixel. The strips are quads of their own with the rectangle's own corner numbers: the rectangle's pixels are computed as before
    const bool grid_on = cell_w > 0 && cell_h > 0 && !g_no_celledge;
    if (grid_on) {
        const double px0 = ox - 1 >= tx ? 1 : 0, px1 = ex + 1 <= tx + TW ? 1 : 0, py0 = oy - 1 >= ty ? 1 : 0, py1 = ey + 1 <= ty + TH ? 1 : 0;
        if (px0 > 0) rect(ox - 1, ox, oy - py0, ey + py1);
        if (px1 > 0) rect(ex, ex + 1, oy - py0, ey + py1);
        if (py0 > 0) rect(ox, ex, oy - 1, oy);
        if (py1 > 0) rect(ox, ex, ey, ey + 1);
    }
    DrawCmd cd = d;
    cd.key.src = GL_ONE; cd.key.dst = GL_ONE_MINUS_SRC_ALPHA;  // premultiplied SRC_ALPHA / 1-SRC_ALPHA
    cd.tex = ld.ltex;
    cd.first = cstart; cd.count = (uint32_t)g_verts.size() - cstart;
    {
        Uniforms cu{};
        cu.tex_on = 1; cu.env_mode = 0; cu.alpha_func = 7; cu.flags = 32u;  // 32: normalise by the cell mask
        if (grid_on) {  // 256: cell edges as the game (shader); env_color = the cell grid in target texels
            cu.flags |= 256u;
            // The grid's origin is the same for every layer of a frame (their first quads differ by whole cells), and WHICH cell a pixel is
            // in comes from the pixel's own whole number in the render target: fog_color = cells per pixel (xy) and the cell coordinate of
            // pixel 0 (zw), the same numbers bit for bit in every layer of the frame (see ONE grid below). Until 12-25 each layer took the
            // cell from its own texture coordinate. Where a tile edge passed exactly through a pixel's middle (every few frames of a
            // scroll at a scale that is no whole number) the layer above and the layer under it, cleared there by the erase draws, could
            // round to different sides: each said "the other's cell", neither drew, and a row or column one pixel thick stayed black for
            // that frame (M, 12-25).
            const double gx = cell_x - std::floor(cell_x / cell_w) * cell_w, gy = cell_y - std::floor(cell_y / cell_h) * cell_h;
            cu.env_color[0] = (float)((gx - tx) * k); cu.env_color[1] = (float)((gy - ty) * k);
            cu.env_color[2] = (float)(cell_w * k); cu.env_color[3] = (float)(cell_h * k);
            const double au = (mx(g_rw) - mx(0)) / g_rw, bu = mx(0) - offu;                  // canvas unit u of a pixel x: au * x + bu
            const double av = ydir * (my(g_rh) - my(0)) / g_rh, bv = ydir * my(0) - offv;    // .. and v of a pixel y (downwards)
            // (zw: of the pixel's middle, so the shader can work from the whole pixel number)
            // A pixel whose middle lies exactly on a cell edge belongs to the cell right of / under the edge, as the graphics system's own
            // rule for two quads that meet there: the cell is read a 512th of a pixel right of and under the middle. Not more: the
            // graphics systems place a quad's edge on 256ths of a pixel (8 bits below the pixel: Direct3D's rule, and what Vulkan and
            // Metal drivers offer in practice; a system may place finer, then an edge less than a 512th right of a middle is read as
            // "left" there and "right" here: one pixel of a hard edge, no hole, since no layer's drawing depends on where a quad ends).
            // An edge that lies one 256th right of the middle leaves the pixel to the left quad. (With a 128th, at field zoom 1.5,
            // pillars' edges near the middle of the picture came out one pixel wide of the game's own drawing: the picture is
            // 1280.5 / 1280 wide of the canvas, so edges miss the middles by little)
            const double tie = 0.5 + 1.0 / 512.0;
            float grid[4] = {(float)(au / cell_w), (float)(av / cell_h), (float)((bu + tie * au - gx) / cell_w), (float)((bv + tie * av - gy) / cell_h)};
            // ONE grid for the frame. Each layer measures its sub-unit offset from its own vertices, so the numbers above differ between
            // layers in their last bits (seen 12-25: -0x1.85fffep+2 against -0x1.86p+2), and a pixel exactly on an edge could still fall
            // to different sides. The first layer's numbers are handed, as they are, to every later layer of the frame whose own agree
            // with them to a ten-thousandth of a cell. A layer that scrolls at its own pace (clouds, far water) has another grid and
            // keeps its own numbers.
            struct FrameGrid { int frame; float f[4]; };
            static std::vector<FrameGrid> grids;
            if (!grids.empty() && grids[0].frame != g_frame_no) grids.clear();
            bool shared = false;
            for (const FrameGrid &G : grids)
                if (std::fabs(G.f[0] - grid[0]) <= 1e-5f * std::fabs(G.f[0]) && std::fabs(G.f[1] - grid[1]) <= 1e-5f * std::fabs(G.f[1]) &&
                    std::fabs(G.f[2] - grid[2]) < 1e-4f && std::fabs(G.f[3] - grid[3]) < 1e-4f) { memcpy(grid, G.f, sizeof grid); shared = true; break; }
            if (!shared) {
                FrameGrid G; G.frame = g_frame_no; memcpy(G.f, grid, sizeof grid); grids.push_back(G);
                if (log && grids.size() > 1) { static int c; if (c++ < 5000) fprintf(stderr, "maplayer: SECOND GRID: frame %d tex %u, grid %zu of the frame: per pixel %g %g, pixel 0 at %g %g (the first: %g %g, %g %g); cell %g x %g, off %.4f %.4f\n", g_frame_no, S.bound, grids.size(), grid[0], grid[1], grid[2], grid[3], grids[0].f[0], grids[0].f[1], grids[0].f[2], grids[0].f[3], cell_w, cell_h, offu, offv); }
            }
            memcpy(cu.fog_color, grid, sizeof grid);
            if (log && g_frame_no == log_at) fprintf(stderr, "maplayer: frame %d tex %u grid: per pixel %a %a, pixel 0 at %a %a; origin %g %g; texel origin %g %g; quad %g..%g x %g..%g\n", g_frame_no, S.bound,
                                                     cu.fog_color[0], cu.fog_color[1], cu.fog_color[2], cu.fog_color[3], gx, gy, cu.env_color[0], cu.env_color[1], ox, ex, oy, ey);
        }
        if (g_filter == GL1_FILTER_SHARP || (t.pack && g_filter != GL1_FILTER_NEAREST)) { cu.flags |= 8u; cu.tex_size[0] = (float)lw; cu.tex_size[1] = (float)(2 * lh); }
        cd.uniform = push_uniform_copy(cu);
    }
    g_draws.push_back(cd);
    g_ll = {g_draws.size(), ld.ltex, ox, oy, W, H, offu, offv, k, d.sx, d.sy, d.sw, d.sh, tx, ty, TW, TH, g_draws.size() - 1};
    return true;
}

// The title's own word (titleword.h) after the logo's draw d: tv = its corners. The place comes from the corners, the fade from their colour, the blending is the
// logo's. Over pixel art it has the size and the filter of that art; over the HD Redrawn logo it stands on whole window pixels.
extern bool g_host_upload;
void upload(Tex &t, uint32_t name, int w, int h, uint32_t base_fmt, const uint8_t *rgba);
void title_word(const std::vector<Vtx> &tv, const DrawCmd &d, bool pixel_art) {
    const Vtx *a = &tv[0], *b = a;
    for (const Vtx &v : tv) {  // two opposite corners
        if (std::fabs(v.pos[3] - 1.0f) > 1e-4f) return;
        if (v.uv[0] <= a->uv[0] && v.uv[1] <= a->uv[1]) a = &v;
        if (v.uv[0] >= b->uv[0] && v.uv[1] >= b->uv[1]) b = &v;
    }
    const float sheet = (float)TW_SHEET, du = (b->uv[0] - a->uv[0]) * sheet, dv = (b->uv[1] - a->uv[1]) * sheet;
    if (du < 1 || dv < 1) return;
    const float kx = (b->pos[0] - a->pos[0]) * 0.5f * (float)g_tw / du, ky = (a->pos[1] - b->pos[1]) * 0.5f * (float)g_th / dv;  // window pixels to one of the sheet
    if (kx <= 0 || ky <= 0) return;
    const int *box = k_tw_box[pixel_art];
    auto wx = [&](float x) { return (a->pos[0] + 1) * 0.5f * (float)g_tw + (x - a->uv[0] * sheet) * kx; };
    auto wy = [&](float y) { return (1 - a->pos[1]) * 0.5f * (float)g_th + (y - a->uv[1] * sheet) * ky; };
    const int rim = pixel_art ? 1 : 0;  // (its own soft edge, as the art's: a border on part of a window pixel)
    int px = 2, line = 2;
    float x0, y0, x1, y1;
    if (pixel_art) { x0 = wx((float)(box[0] - rim)); y0 = wy((float)(box[1] - rim)); x1 = wx((float)(box[2] + rim)); y1 = wy((float)(box[3] + rim)); }
    else {
        titleword_size(std::min(kx, ky), &px, &line);
        const int w = titleword_w(px, line, rim), h = titleword_h(px, line, rim);
        x0 = std::floor(wx((float)(box[0] + box[2]) * 0.5f) - (float)w * 0.5f + 0.5f); x1 = x0 + (float)w;
        y0 = std::floor(wy((float)(box[1] + box[3]) * 0.5f) - (float)h * 0.5f + 0.5f); y1 = y0 + (float)h;
    }
    // one texture for each size in use: while the logo appears the game draws a second, larger and fainter one for a few frames, and the word follows it
    struct Kept { int px = 0, line = 0, pack = -1; long long frame = -1; };
    static Kept kept[8];
    Kept *k = nullptr;
    for (Kept &e : kept) if (e.px == px && e.line == line && e.pack == (int)pixel_art) k = &e;
    const bool have = k && g_tex.count(kTitleWord + (uint32_t)(k - kept));
    if (!k)
        for (Kept &e : kept) if (e.frame + 1 < (long long)g_frame_no && (!k || e.frame < k->frame)) k = &e;  // not one of this frame or the last (the menus draw that one again)
    if (!k) return;
    const uint32_t name = kTitleWord + (uint32_t)(k - kept);
    k->px = px; k->line = line; k->pack = (int)pixel_art; k->frame = (long long)g_frame_no;
    if (!have) {
        const uint32_t tw = (uint32_t)titleword_w(px, line, rim), th = (uint32_t)titleword_h(px, line, rim);
        std::vector<uint8_t> img((size_t)tw * th * 4);
        titleword_draw(img.data(), px, line, rim);
        Tex &t = g_tex[name];
        t = Tex{};
        t.min_f = t.mag_f = GL_NEAREST;
        t.wrap_s = t.wrap_t = GL_CLAMP_TO_EDGE;
        t.pack = pixel_art; t.host = !pixel_art;
        const bool was = g_host_upload;
        g_host_upload = true;
        upload(t, name, (int)tw, (int)th, GL_RGBA, img.data());
        g_host_upload = was;
    }
    DrawCmd w = d;
    w.tex = w.base = name;
    const uint32_t bound = S.bound;
    S.bound = name;
    w.uniform = push_uniforms();
    S.bound = bound;
    w.first = (uint32_t)g_verts.size();
    w.count = 6;
    Vtx q[4];
    for (int i = 0; i < 4; i++) {
        q[i] = *a;
        q[i].pos[0] = (i & 1 ? x1 : x0) * 2 / (float)g_tw - 1; q[i].pos[1] = 1 - (i & 2 ? y1 : y0) * 2 / (float)g_th;
        q[i].uv[0] = i & 1 ? 1.0f : 0.0f; q[i].uv[1] = i & 2 ? 1.0f : 0.0f;
    }
    for (int i : {0, 1, 2, 2, 1, 3}) g_verts.push_back(q[i]);
    g_draws.push_back(w);
}

// S.vp of a draw of the game's: its box as it is put on the picture (true: moved or scaled)
bool game_box(bool game, bool &in_box, int &moff) {
    // the game's own letterbox box (the viewport MainScene::SetViewPort sets, +-2 px)
    double box_s = std::min((double)g_tw / 640.0, (double)g_th / 384.0);
    in_box = std::abs(S.vp.w - (int)std::lround(640 * box_s)) <= 2 && std::abs(S.vp.h - (int)std::lround(384 * box_s)) <= 2;
    // Widescreen (order A / B): the margins dx / dy (src/runtime/wsaxis.h) are the exact (window - box) / 2 in canvas units, so the
    // fills, the wide pass and the edge-anchored items reach the window edge only when the box sits in the middle. The game truncates
    // its box and its origin separately: at 1024x768 it is y 76, h 614 (exact 76.8, 614.4), 78 px above and 76 below, and dy = 48 units
    // = 76.75 px left the top row black (12-11, W). Re-centre the box on whole pixels (77 / 77): same size and scale, moved by at most 1 px.
    // BACKLOG #9 (owner 12-13): the controller look's menu pages move down by moff window pixels, centred above the prompt bar; the clip
    // below reaches the whole window height so the FillRect edge rule's strips cover the top
    moff = game && in_box ? padui_menu_off_px(g_tw, g_th) : 0;
    if (((g_canvas > 1.0f || g_canvas_y > 1.0f) && game && in_box) || moff) {
        if (int pk = g_fitbox ? 0 : ws_pixel_k(g_tw, g_th)) { S.vp.w = 640 * pk; S.vp.h = 384 * pk; }  // pixel-perfect prototype: whole-scale box (wsaxis.h)
        else if (g_fitbox) { S.vp.w = (int)std::lround(640 * box_s * g_fitbox_f); S.vp.h = (int)std::lround(384 * box_s * g_fitbox_f); }  // Large: the game's own fit box (x f: the margin)
        S.vp.x = (g_tw - S.vp.w) / 2;
        S.vp.y = (g_th - S.vp.h) / 2 - moff;  // GL y is bottom-up
        return true;
    }
    return false;
}
// Issue #40: a summon's box reaches past its texture (Ramuh's). HD Redrawn leaves the texture's last row empty, a pixel
// picture can use it, and the sampler repeats it below: black bars under the robe. The box ends where the texture ends. Only a plain rectangle
// (two values of u, two of v), whatever its turn or mirror
// with both ends on every side (nothing is moved before that is known)
void cut_to_texture(std::vector<Vtx> &tv) {
    auto at = [](float x, float y) { return std::fabs(x - y) < 1e-5f; };
    for (int a = 0; a < 2; a++) {
        float lo = 1e9f, hi = -1e9f;
        for (const Vtx &v : tv) { lo = std::min(lo, v.uv[a]); hi = std::max(hi, v.uv[a]); }
        for (const Vtx &v : tv) {
            if (!at(v.uv[a], lo) && !at(v.uv[a], hi)) return;
            bool across = false;
            for (const Vtx &o : tv) across |= at(o.uv[1 - a], v.uv[1 - a]) && !at(o.uv[a], v.uv[a]);
            if (!across) return;
        }
    }
    for (int a = 0; a < 2; a++) {
        float lo = 1e9f, hi = -1e9f;
        for (const Vtx &v : tv) { lo = std::min(lo, v.uv[a]); hi = std::max(hi, v.uv[a]); }
        if ((lo >= 0 && hi <= 1) || hi <= 0 || lo >= 1) continue;
        const std::vector<Vtx> was = tv;
        for (Vtx &v : tv) {
            const float to = std::clamp(v.uv[a], 0.0f, 1.0f);
            if (to == v.uv[a]) continue;
            for (const Vtx &o : was)  // the corner across, on the same line of the other axis
                if (at(o.uv[1 - a], v.uv[1 - a]) && !at(o.uv[a], v.uv[a])) {
                    const float t = (to - o.uv[a]) / (v.uv[a] - o.uv[a]);
                    for (int k = 0; k < 4; k++) v.pos[k] = o.pos[k] + (v.pos[k] - o.pos[k]) * t;
                    v.uv[a] = to;
                    break;
                }
        }
    }
}
void record(uint32_t mode, int count, const uint32_t *idx, const uint16_t *idx16, const uint8_t *idx8, int first) {
    if (!S.vtx.on || !S.vtx.ptr || count <= 0) return;
    // Pixel mode: a texture with a pack version draws it when the rule says so for this draw (pixpack_use: the field map's rule, battles)
    struct BindRestore { uint32_t v; bool on; ~BindRestore() { if (on) S.bound = v; } } bind_restore{S.bound, false};
    bool pack_mon = false;  // a monster's picture of the pack
    if (S.enabled_tex2d) {
        auto it = g_tex.find(S.bound);
        if (it != g_tex.end() && it->second.alt && pixpack_use(it->second.pack_kind, it->second.pack_auto) && g_tex.count(it->second.alt)) {
            bind_restore.on = true;
            S.bound = it->second.alt;
            pack_mon = it->second.pack_kind >> 4 == PXC_MON;
        }
    }
    bool game = g_game_draws == SIZE_MAX;
    if (g_drop && game) return;
    // widescreen pass (gl1_set_wide): the GL viewport grows about its centre, so the pass's own projection fills more
    // of the window; restored when this draw is recorded
    struct VpRestore { Viewport v; bool on; ~VpRestore() { if (on) S.vp = v; } } vp_restore{S.vp, false};
    bool in_box;
    int moff;
    if (game_box(game, in_box, moff)) vp_restore.on = true;
    bool wide_pass = false;
    if ((g_wide > 1.0f || g_wide_y > 1.0f) && game) {
        wide_pass = true;
        if (g_wide > 1.0f) {
            int w = (int)std::lround(S.vp.w * (double)g_wide);
            S.vp.x = S.vp.x + S.vp.w / 2 - w / 2;
            S.vp.w = w;
        }
        if (g_wide_y > 1.0f) {
            int h = (int)std::lround(S.vp.h * (double)g_wide_y);
            S.vp.y = S.vp.y + S.vp.h / 2 - h / 2;
            S.vp.h = h;
        }
        vp_restore.on = true;
    }
    auto index = [&](int i) -> int {
        if (idx16) return idx16[i];
        if (idx8) return idx8[i];
        if (idx) return (int)idx[i];
        return first + i;
    };
    // transformed vertices, in order
    Mat4 mvp = mul(S.proj.cur(), S.mv.cur());
    const Mat4 &mv = S.mv.cur();
    const Mat4 ident = identity();
    bool tex_matrix = memcmp(&S.texm.cur(), &ident, sizeof(Mat4)) != 0;
    // GL viewport -> whole-target clip remap: x' = x*sx + w*ox
    float sx = (float)S.vp.w / g_tw, ox = (2.0f * S.vp.x + S.vp.w) / g_tw - 1.0f;
    float sy = (float)S.vp.h / g_th, oy = (2.0f * S.vp.y + S.vp.h) / g_th - 1.0f;
    g_mxf = {mvp.m[0], mvp.m[12], mvp.m[5], mvp.m[13], sx, ox, sy, oy};
    std::vector<Vtx> tv((size_t)count);
    bool fit = g_fit.on && mode == GL_TRIANGLES && S.enabled_tex2d && count > 0;
    bool tc = g_tc.on && mode == GL_TRIANGLES && S.enabled_tex2d && count > 0;
    if (tc && !g_tc.anchored) {  // the string's first glyph draw (its shadow, when it has one): the glyph quads' box in its own space (origin = the anchor)
        float x0 = 1e30f, x1 = -1e30f;
        for (int i = 0; i < count; i++) { float p[4] = {0, 0, 0, 1}; fetch(S.vtx, index(i), p, false); x0 = std::min(x0, p[0]); x1 = std::max(x1, p[0]); }
        g_tc.dx = -(x0 + x1) * 0.5f;
        g_tc.anchored = true;
        // the game's text projection is an ortho over its surface (surface px = these vertex units): 384 lines tall
        float m5 = S.proj.cur().m[5], sxm = S.mv.cur().m[0];
        g_tc.w = m5 != 0.0f ? (x1 - x0) * (sxm != 0.0f ? sxm : 1.0f) * 384.0f / (2.0f / std::fabs(m5)) : 0.0f;
    }
    if (fit && !g_fit.anchored) {  // the first glyph draw of the string (the shadow, when it has one): its box gives the anchor
        float x0 = 1e30f, x1 = -1e30f, y0 = 1e30f, y1 = -1e30f;
        for (int i = 0; i < count; i++) {
            float p[4] = {0, 0, 0, 1};
            fetch(S.vtx, index(i), p, false);
            x0 = std::min(x0, p[0]); x1 = std::max(x1, p[0]); y0 = std::min(y0, p[1]); y1 = std::max(y1, p[1]);
        }
        g_fit.ax = g_fit.halign == 1 ? (x0 + x1) * 0.5f : g_fit.halign == 2 ? x1 : x0;
        g_fit.ay = (y0 + y1) * 0.5f;
        if (g_fit.right > 0) {  // gl1_text_right: the game placed the string's left edge `right` units before that edge, but its glyphs are drawn a little narrower or wider
            const float m5 = std::fabs(S.proj.cur().m[5]), k = m5 != 0.0f ? 2.0f / m5 / 384.0f : 0.0f;  // (the text's projection: surface pixels, 384 units tall)
            g_fit.dx = std::floor(g_fit.sx * (g_fit.right * k - (x1 - x0)) + 0.5f);
        }
        g_fit.anchored = true;
    }
    for (int i = 0; i < count; i++) {
        int k = index(i);
        float p[4] = {0, 0, 0, 1}, c[4], t[4] = {0, 0, 0, 1}, clip[4];
        fetch(S.vtx, k, p, false);
        if (tc) p[0] += g_tc.dx;
        if (fit) { p[0] = g_fit.ax + (p[0] - g_fit.ax) * g_fit.sx + g_fit.dx; p[1] = g_fit.ay + (p[1] - g_fit.ay) * g_fit.sy; }
        xform(mvp, p, clip);
        Vtx &v = tv[i];
        v.pos[0] = clip[0] * sx + clip[3] * ox;
        v.pos[1] = clip[1] * sy + clip[3] * oy;
        v.pos[2] = (clip[2] + clip[3]) * 0.5f;
        v.pos[3] = clip[3];
        if (S.col.on && S.col.ptr) {
            c[0] = c[1] = c[2] = 0; c[3] = 1;
            fetch(S.col, k, c, true);
        } else memcpy(c, S.color, sizeof c);
        if (fit && g_fit.tint) { c[0] *= g_fit.tr; c[1] *= g_fit.tg; c[2] *= g_fit.tb; }  // (multiplied: a white label takes the colour, its dark shadow stays dark)
        memcpy(v.col, c, sizeof c);
        if (S.tc.on && S.tc.ptr) {
            fetch(S.tc, k, t, false);
            if (tex_matrix) { float o[4]; xform(S.texm.cur(), t, o); t[0] = o[0] / (o[3] ? o[3] : 1); t[1] = o[1] / (o[3] ? o[3] : 1); }
        }
        v.uv[0] = t[0]; v.uv[1] = t[1];
        v.fog = 1;
        if (S.fog) {
            float e[4];
            xform(mv, p, e);
            float d = std::fabs(e[2]);
            float f = S.fog_mode == GL_LINEAR ? (S.fog_end - d) / (S.fog_end - S.fog_start)
                      : S.fog_mode == GL_EXP ? std::exp(-S.fog_density * d)
                                              : std::exp(-(S.fog_density * d) * (S.fog_density * d));
            v.fog = std::clamp(f, 0.0f, 1.0f);
        }
        v.pad = 0;
    }
    if (pack_mon && count >= 4 && count <= 6) cut_to_texture(tv);
    if (g_own_edges && game && S.enabled_tex2d && count >= 4 && count <= 6) {
        float lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
        for (const Vtx &v : tv) for (int a = 0; a < 2; a++) { lo[a] = std::min(lo[a], v.uv[a]); hi[a] = std::max(hi[a], v.uv[a]); }
        if (hi[0] > lo[0] && hi[1] > lo[1]) for (Vtx &v : tv) { v.mc[0] = lo[0]; v.mc[1] = lo[1]; v.mc[2] = hi[0]; v.mc[3] = hi[1]; }
    }
    if (bind_restore.on && count > 0 && g_tex[S.bound].hand) {  // issue #25: a draw of the hand's cell only (161, 113 .. 191, 143)
        bool hand = true;
        for (const Vtx &v : tv) hand &= v.uv[0] >= 160.5f / 256 && v.uv[0] <= 191.5f / 256 && v.uv[1] >= 112.5f / 256 && v.uv[1] <= 143.5f / 256;
        if (hand && g_tex.count(S.bound | kHandBit)) S.bound |= kHandBit;
    }
    if (g_fitbox && game && count > 0) {  // Large: where this battle-UI draw landed (taps there go to the game unconverted)
        FitBox b{1e30f, 1e30f, -1e30f, -1e30f};
        for (const Vtx &v : tv) { float w = v.pos[3] != 0.0f ? v.pos[3] : 1.0f, x = v.pos[0] / w, y = v.pos[1] / w;
            b.x0 = std::min(b.x0, x); b.x1 = std::max(b.x1, x); b.y0 = std::min(b.y0, y); b.y1 = std::max(b.y1, y); }
        b.x0 = std::max(b.x0, -1.0f); b.x1 = std::min(b.x1, 1.0f); b.y0 = std::max(b.y0, -1.0f); b.y1 = std::min(b.y1, 1.0f);
        if (b.x1 > b.x0 && b.y1 > b.y0 && (b.x1 - b.x0) * (b.y1 - b.y0) < 2.0f && g_fitbox_cur.size() < 4096)  // < half the window: not a fade
            g_fitbox_cur.push_back(b);
    }
    int grey_seq = g_grey.seq++;
    {   // TEST FFD_TEXT_BOXES=1: where every string of a frame landed, in target pixels (one line of glyph quads in one draw), clipped by the scissor; a frame is
        // written when it differs from the one before (tools/smoke/text-touch.py looks for strings that touch)
        static const bool tb = test_getenv("FFD_TEXT_BOXES") != nullptr;
        if (tb && mode == GL_TRIANGLES && S.enabled_tex2d && count >= 6 && count % 6 == 0 && g_tw > 0 && g_th > 0) {
            static std::string now, last;
            static int at = -1;
            if (at != g_frame_no) {
                if (now != last) fprintf(stderr, "textboxes: frame %d of %dx%d\n%s", at, g_tw, g_th, now.c_str());
                last.swap(now); now.clear(); at = g_frame_no;
            }
            float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f, qh = 0;
            for (int i = 0; i < count; i++) {
                const Vtx &v = tv[(size_t)i];
                const float w = v.pos[3] != 0.0f ? v.pos[3] : 1.0f, x = (v.pos[0] / w + 1) * 0.5f * g_tw, y = (1 - v.pos[1] / w) * 0.5f * g_th;
                x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y);
                if (i == 5) qh = y1 - y0;
            }
            int cx, cy, cw, ch;
            current_scissor(cx, cy, cw, ch, true);
            const float full = x1 - x0;
            x0 = std::max(x0, (float)cx); x1 = std::min(x1, (float)(cx + cw)); y0 = std::max(y0, (float)cy); y1 = std::min(y1, (float)(cy + ch));
            if (qh > 6 && y1 - y0 <= qh + 1 && x1 > x0 && y1 > y0 && now.size() < 60000) {  // one line, something of it inside the scissor
                char t[128];
                snprintf(t, sizeof t, "tb %.1f %.1f %.1f %.1f n%d w%.1f h%.1f c%02x%02x%02x%02x\n", x0, y0, x1, y1, count / 6, full, qh, (int)(tv[0].col[0] * 255), (int)(tv[0].col[1] * 255), (int)(tv[0].col[2] * 255), (int)(tv[0].col[3] * 255));
                now += t;
            }
        }
    }
    {   // TEST FFD_TINT_LOG=1 (owner 12-14, map 2116): during the widened / zoomed field pass, the frame's blended untextured quads of one
        // colour (a screen tint / flash, maybe split into strips by the wide fill rule) whose union covers much of the target but not all of
        // it (sized for the original screen): checked at the frame's end (tint_frame_end), once per map + colour + size
        static const bool tl = test_getenv("FFD_TINT_LOG") != nullptr;
        if (tl && g_wide > 0.0f && !S.enabled_tex2d && S.blend && count >= 4 && g_tw > 0 && g_th > 0 && tv[0].col[3] > 0.004f) {
            TintQuad q{0, 1e30, 1e30, -1e30, -1e30, S.blend_src, S.blend_dst};
            for (const Vtx &v : tv) { if (v.pos[3] == 0) continue; double x = (v.pos[0] / v.pos[3] + 1.0) * 0.5 * g_tw, y = (1.0 - v.pos[1] / v.pos[3]) * 0.5 * g_th;
                q.x0 = std::min(q.x0, x); q.x1 = std::max(q.x1, x); q.y0 = std::min(q.y0, y); q.y1 = std::max(q.y1, y); }
            q.col = ((uint32_t)(tv[0].col[0] * 255) << 24) | ((uint32_t)(tv[0].col[1] * 255) << 16) | ((uint32_t)(tv[0].col[2] * 255) << 8) | (uint32_t)(tv[0].col[3] * 255);
            g_tintq.push_back(q);
        }
    }
    if (g_grey.capture && !S.enabled_tex2d) {  // the dim fill itself (untextured; review N7: a textured draw in between is not taken): its box only
        g_grey.capture = false;
        GreyRect r = {1e30f, 1e30f, -1e30f, -1e30f, grey_seq};
        for (const Vtx &v : tv) { float w = v.pos[3] != 0.0f ? v.pos[3] : 1.0f, x = v.pos[0] / w, y = v.pos[1] / w;
            r.x0 = std::min(r.x0, x); r.x1 = std::max(r.x1, x); r.y0 = std::min(r.y0, y); r.y1 = std::max(r.y1, y); }
        if (r.x1 > r.x0 && r.y1 > r.y0) g_grey.next.push_back(r);
        static const bool glog = getenv("FFD_GREY_LOG") != nullptr;
        if (glog) log_msg("grey: frame %d box %.3f,%.3f - %.3f,%.3f (n %d tex %d)\n", g_frame_no, r.x0, r.y0, r.x1, r.y1, count, (int)S.enabled_tex2d);
        return;
    }
    if (!g_grey.cur.empty() && S.enabled_tex2d) {
        auto it = g_tex.find(S.bound);
        if (it != g_tex.end() && it->second.base_fmt == GL_ALPHA) {
            float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
            for (const Vtx &v : tv) { float w = v.pos[3] != 0.0f ? v.pos[3] : 1.0f, x = v.pos[0] / w, y = v.pos[1] / w;
                x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); }
            float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f;
            for (const GreyRect &r : g_grey.cur)
                if (grey_seq < r.seq && cx >= r.x0 && cx <= r.x1 && cy >= r.y0 && cy <= r.y1) {
                    for (Vtx &v : tv) for (int c = 0; c < 3; c++) v.col[c] = std::min(v.col[c], 128.0f / 255.0f);
                    break;
                }
        }
    }
    double map_ppu = 0;
    bool is_map = mode == GL_TRIANGLES && S.enabled_tex2d && map_tiles(tv, count, game, map_ppu);
    // unroll to a list
    uint32_t start = (uint32_t)g_verts.size();
    switch (mode) {
    case GL_TRIANGLES: for (int i = 0; i + 2 < count; i += 3) { g_verts.push_back(tv[i]); g_verts.push_back(tv[i + 1]); g_verts.push_back(tv[i + 2]); } break;
    case GL_TRIANGLE_STRIP:
        for (int i = 0; i + 2 < count; i++) {
            if (i & 1) { g_verts.push_back(tv[i + 1]); g_verts.push_back(tv[i]); g_verts.push_back(tv[i + 2]); }
            else { g_verts.push_back(tv[i]); g_verts.push_back(tv[i + 1]); g_verts.push_back(tv[i + 2]); }
        }
        break;
    case GL_TRIANGLE_FAN: for (int i = 1; i + 1 < count; i++) { g_verts.push_back(tv[0]); g_verts.push_back(tv[i]); g_verts.push_back(tv[i + 1]); } break;
    case GL_LINES: for (int i = 0; i + 1 < count; i += 2) { g_verts.push_back(tv[i]); g_verts.push_back(tv[i + 1]); } break;
    case GL_LINE_STRIP: case GL_LINE_LOOP:
        for (int i = 0; i + 1 < count; i++) { g_verts.push_back(tv[i]); g_verts.push_back(tv[i + 1]); }
        if (mode == GL_LINE_LOOP && count > 2) { g_verts.push_back(tv[count - 1]); g_verts.push_back(tv[0]); }
        break;
    case GL_POINTS: for (int i = 0; i < count; i++) g_verts.push_back(tv[i]); break;
    default: return;
    }
    uint32_t n = (uint32_t)g_verts.size() - start;
    if (!n) return;
    DrawCmd d{};
    d.key.blend_on = S.blend ? 1 : 0;
    d.key.src = S.blend ? (uint16_t)S.blend_src : 0;
    d.key.dst = S.blend ? (uint16_t)S.blend_dst : 0;
    d.key.topo = topo_of(mode);
    d.key.depth_cmp = S.depth_test ? (uint8_t)(S.depth_func - GL_NEVER) : 7;
    d.key.depth_write = S.depth_test && S.depth_mask;
    d.key.color_write = 1;
    d.tex = S.enabled_tex2d ? S.bound : ~0u;
    d.base = bind_restore.on ? bind_restore.v : d.tex;
    d.uniform = push_uniforms();
    d.first = start;
    d.count = n;
    // wide canvas: same mapping, the clip rectangle reaches the margins. Only for the game's own letterbox box (the
    // viewport MainScene::SetViewPort sets, +-2 px); another viewport keeps its clip.
    if ((((g_canvas > 1.0f || g_canvas_y > 1.0f) && game && in_box) || moff) && !wide_pass) {
        // the clip from the exact widened extents, outward to whole pixels (ORCH 12-13, W: at 3818x2032 fit the box is 3386 wide at x 216;
        // lround(3386 * 1.1273) = 3817 centred with integer halves gave x 1 .. 3818 and left column 0 black on every menu / battle screen).
        // Only the clip: the vertices were mapped through the box above.
        if (g_canvas > 1.0f) {
            double c = S.vp.x + S.vp.w * 0.5, half = S.vp.w * (double)g_canvas * 0.5;
            int x0 = (int)std::floor(c - half + 1e-6), x1 = (int)std::ceil(c + half - 1e-6);
            S.vp.x = x0; S.vp.w = x1 - x0;
        }
        if (g_canvas_y > 1.0f) {
            double c = S.vp.y + S.vp.h * 0.5, half = S.vp.h * (double)g_canvas_y * 0.5;
            int y0 = (int)std::floor(c - half + 1e-6), y1 = (int)std::ceil(c + half - 1e-6);
            S.vp.y = y0; S.vp.h = y1 - y0;
        }
        if (moff) { S.vp.y = 0; S.vp.h = g_th; }  // #9: the whole window height
        vp_restore.on = true;
    }
    g_moff_scissor = moff;
    current_scissor(d.sx, d.sy, d.sw, d.sh, true);
    g_moff_scissor = 0;
    if (g_trace) {
        const Vtx &a = g_verts[start];
        const Tex *t = d.tex != ~0u && g_tex.count(d.tex) ? &g_tex[d.tex] : nullptr;
        log_msg("draw %zu: mode %u n %d tex %d(%ux%u fmt %#x) env %#x envc %.3f %.3f %.3f %.3f blend %d %#x/%#x depth %d/%d "
                "sc %d,%d %dx%d v0 pos %.3f %.3f %.3f %.3f uv %.3f %.3f col %.2f %.2f %.2f %.2f\n",
                g_draws.size(), mode, count, d.tex == ~0u ? -1 : (int)d.tex, t ? t->w : 0, t ? t->h : 0,
                t ? t->base_fmt : 0, S.env_mode, S.env_color[0], S.env_color[1], S.env_color[2], S.env_color[3], d.key.blend_on, d.key.src, d.key.dst, d.key.depth_cmp,
                d.key.depth_write, d.sx, d.sy, d.sw, d.sh, a.pos[0], a.pos[1], a.pos[2], a.pos[3], a.uv[0], a.uv[1],
                a.col[0], a.col[1], a.col[2], a.col[3]);
        for (int i = 1; i < count && i < 24; i++)
            log_msg("    in%d pos %.3f %.3f %.3f %.3f uv %.3f %.3f col %.2f %.2f %.2f %.2f\n", i, tv[i].pos[0], tv[i].pos[1],
                    tv[i].pos[2], tv[i].pos[3], tv[i].uv[0], tv[i].uv[1], tv[i].col[0], tv[i].col[1], tv[i].col[2], tv[i].col[3]);
    }
    if (d.sw <= 0 || d.sh <= 0) { g_verts.resize(start); return; }
    if (is_map && map_canvas(start, n, d)) return;
    g_draws.push_back(d);
    if (game && S.enabled_tex2d) {
        auto it = g_tex.find(S.bound);
        if (it != g_tex.end() && it->second.word_room && padui_scene() == 1) title_word(tv, d, it->second.pack);  // (the opening and the credits are other scenes)
    }
}

// ------------------------------------------------------------------ textures
static inline void letters_rgba(const uint8_t *a, int n, uint8_t *o) {  // white with that alpha
    for (int x = 0; x < n; x++) { const uint32_t v = 0x00ffffffu | (uint32_t)a[x] << 24; memcpy(o + (size_t)x * 4, &v, 4); }
}
// Convert a GL upload to RGBA8. Returns false for formats we don't handle.
bool to_rgba(uint32_t fmt, uint32_t type, int w, int h, const uint8_t *src, std::vector<uint8_t> &out) {
    out.resize((size_t)w * h * 4);
    if (!src) { std::fill(out.begin(), out.end(), 0); return true; }
    size_t n = (size_t)w * h;
    uint8_t *o = out.data();
    if (type == GL_UNSIGNED_BYTE) {
        // GL_UNPACK_ALIGNMENT defaults to 4: rows of RGB/LA/A uploads are padded
        int ch = fmt == GL_RGBA ? 4 : fmt == GL_RGB ? 3 : fmt == GL_LUMINANCE_ALPHA ? 2 : 1;
        size_t row = ((size_t)w * ch + 3) & ~(size_t)3;
        if (fmt == GL_ALPHA) {  // (a loop of its own: the sheets of letters are the largest uploads of the game)
            for (int y = 0; y < h; y++) letters_rgba(src + row * y, w, o + (size_t)y * w * 4);
            return true;
        }
        for (int y = 0; y < h; y++) {
            const uint8_t *s = src + row * y;
            uint8_t *d = o + (size_t)y * w * 4;
            for (int x = 0; x < w; x++, d += 4, s += ch) {
                switch (fmt) {
                case GL_RGBA: memcpy(d, s, 4); break;
                case GL_RGB: d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = 255; break;
                case GL_LUMINANCE: d[0] = d[1] = d[2] = s[0]; d[3] = 255; break;
                case GL_LUMINANCE_ALPHA: d[0] = d[1] = d[2] = s[0]; d[3] = s[1]; break;
                default: return false;
                }
            }
        }
        return true;
    }
    for (size_t i = 0; i < n; i++) {
        uint16_t v;
        memcpy(&v, src + 2 * i, 2);
        uint8_t *d = o + 4 * i;
        if (type == GL_UNSIGNED_SHORT_5_6_5) {
            d[0] = (uint8_t)((v >> 11) * 255 / 31); d[1] = (uint8_t)(((v >> 5) & 63) * 255 / 63); d[2] = (uint8_t)((v & 31) * 255 / 31); d[3] = 255;
        } else if (type == GL_UNSIGNED_SHORT_4_4_4_4) {
            d[0] = (uint8_t)((v >> 12) * 17); d[1] = (uint8_t)(((v >> 8) & 15) * 17); d[2] = (uint8_t)(((v >> 4) & 15) * 17); d[3] = (uint8_t)((v & 15) * 17);
        } else if (type == GL_UNSIGNED_SHORT_5_5_5_1) {
            d[0] = (uint8_t)((v >> 11) * 255 / 31); d[1] = (uint8_t)(((v >> 6) & 31) * 255 / 31); d[2] = (uint8_t)(((v >> 1) & 31) * 255 / 31); d[3] = (v & 1) ? 255 : 0;
        } else return false;
    }
    return true;
}

wgpu::Sampler sampler_for(const Tex &t) {
    bool min_lin = !(t.min_f == GL_NEAREST || t.min_f == GL_NEAREST_MIPMAP_NEAREST || t.min_f == GL_NEAREST_MIPMAP_LINEAR);
    bool mag_lin = t.mag_f != GL_NEAREST;
    if (t.pack) min_lin = mag_lin = g_filter != GL1_FILTER_NEAREST;  // Pixel mode art: the sharp-bilinear shader (push_uniform) on a linear sampler, unless the
                                                                      // filter is Nearest (the game re-sets LINEAR on 2D map sheets every frame)
    if (!t.host && g_filter == GL1_FILTER_NEAREST) min_lin = mag_lin = false;
    else if (!t.host && g_rs < 1 && t.base_fmt == GL_ALPHA) min_lin = mag_lin = true;  // native size: the font atlas is minified
    auto wrap = [](uint32_t w) { return w == GL_CLAMP_TO_EDGE ? 0u : w == GL_MIRRORED_REPEAT ? 2u : 1u; };
    uint32_t key = (min_lin ? 1u : 0u) | (mag_lin ? 2u : 0u) | wrap(t.wrap_s) << 2 | wrap(t.wrap_t) << 4;
    auto it = G.samplers.find(key);
    if (it != G.samplers.end()) return it->second;
    auto am = [](uint32_t w) { return w == 0 ? wgpu::AddressMode::ClampToEdge : w == 2 ? wgpu::AddressMode::MirrorRepeat : wgpu::AddressMode::Repeat; };
    wgpu::SamplerDescriptor sd{};
    sd.addressModeU = am(wrap(t.wrap_s));
    sd.addressModeV = am(wrap(t.wrap_t));
    sd.minFilter = min_lin ? wgpu::FilterMode::Linear : wgpu::FilterMode::Nearest;
    sd.magFilter = mag_lin ? wgpu::FilterMode::Linear : wgpu::FilterMode::Nearest;
    wgpu::Sampler s = G.device.CreateSampler(&sd);
    G.samplers[key] = s;
    return s;
}

// ---- sprite upscaler (upscale.h; docs/NOTES.md "Graphics A step 2"). FFD_UPSCALE_LOG=1 logs runs, stats and slow frames.
int g_upscale = 0;               // 0 off, else the factor 2, 3 or 4
int g_up_algo = 0;               // 0: Scale2x / Scale3x / xBR 4x by factor; 1: xBRZ (3x / 4x)
bool g_upscale_log = false;
static const bool g_no_mapcell = test_getenv("FFD_NO_MAPCELL") != nullptr;  // debug: map sheets scaled whole (seam comparison)
bool g_next_map = false;          // the next compressed upload is a field map sheet (gl1_mark_next_upload_map)
bool g_host_upload = false;      // the upload in progress is a host overlay image: never upscaled
bool g_stats_done = false;
uint32_t g_up_gen = 1;           // bumped by gl1_set_upscale: results of an older generation are dropped
std::unordered_map<uint64_t, std::vector<uint32_t>> g_up_inflight;  // (hash*8+k) -> texture names waiting for that scale
bool g_up_active = false;        // a burst of jobs is in flight (log)
// TEST FFD_UPSCALE_FORCE=1: every RGBA game texture up to 1024x1024 is scaled, the size and content rules skipped (painted pictures
// such as battle backgrounds and title art, UI panels / buttons / frames: the owner's before / after sheet, 12-11). Fonts are ALPHA: never.
const bool g_up_force = [] { const char *e = test_getenv("FFD_UPSCALE_FORCE"); return e && *e && *e != '0'; }();
// Scaled copies waiting for their GPU upload. Real clock: at most kUpBytesPerFrame of them per frame (at least one), so a scene
// load whose scales finish at once (2x / 3x, or cache hits on a return to a map) does not upload tens of MB in one frame.
// Fixed clock: all at once (repeatable runs).
struct ReadyUp { uint64_t hash; int k; size_t bytes; std::shared_ptr<const uint32_t[]> px; std::vector<uint32_t> names; };
std::deque<ReadyUp> g_up_ready;
constexpr size_t kUpBytesPerFrame = 8u << 20;
int g_queue_done = 0, g_queue_frames = 0;  // since the queue last became non-empty (log)
std::chrono::steady_clock::time_point g_prev_frame_end;
bool g_have_prev_frame = false;

void log_upscale_stats() {
    uint64_t extra = 0;
    for (auto &kv : g_tex)
        if (kv.second.gw * (uint64_t)kv.second.gh > kv.second.w * (uint64_t)kv.second.h)
            extra += kv.second.gw * (uint64_t)kv.second.gh - kv.second.w * (uint64_t)kv.second.h;
    upscale::Stats st = upscale::stats();
    uint64_t src_bytes = 0;
    for (auto &kv : g_tex) src_bytes += kv.second.src.size();
    log_msg("upscale stats: runs %llu cache_hits %llu cache_bytes %llu evictions %llu gpu_texels_extra %llu src_bytes %llu inflight %zu\n",
            (unsigned long long)st.runs, (unsigned long long)st.hits, (unsigned long long)st.cache_bytes, (unsigned long long)st.evictions,
            (unsigned long long)extra, (unsigned long long)src_bytes, upscale::worker_outstanding());
}

// Threaded scaling (docs/NOTES.md "Graphics A step 3c"): a cache miss uploads the plain copy at once and posts a job to the scaler
// thread; gl1_gpu_end_frame collects finished results and uploads the scaled copies.

void log_upscale_run(int w, int h, int k, uint64_t hash, double ms, bool cell) {
    log_msg("upscale: %dx%d -> %dx%d mode %s%s hash %08x ms %.3f\n", w, h, w * k, h * k, g_up_algo ? (k == 3 ? "xbrz3x" : "xbrz4x") : k == 2 ? "scale2x" : k == 3 ? "scale3x" : "xbr4x", cell ? " cell32" : "", (unsigned)hash, ms);
}

// ---- The shelf (M 12-29). A battle throws the field's textures away, and after it the game loads the same map and sends every sheet again, each twice in
// Pixel Mode, all in one frame: 9 of its 21 ms on a handheld, most of it fresh memory. A texture the game deletes stays here, and a later upload of the same
// pixels takes it instead of sending them. "The same": size and 128 bits over all of them (of the game's own sheets: over its palette and
// indices, before they are made into pixels). Only the game's own RGBA pictures and their pack versions; never
// letters (ALPHA), the port's own pictures or upscaled copies. A few frames after each map load (gl1_shelf_map) what is left goes, but for what a battle
// left (its background, the party, the windows' art): that stays for the next battle, whose first frame sends it all again otherwise; at most half of the
// room, the oldest go first. All goes at any change of art, Pixel Mode, filter or scaling, in the background, and with the device.
// Android: only the LAST battle's stay, not every battle's since the start (the next one is nearly always in the same place); and with less than 3 GB of
// memory there is no shelf. A game in front is hardly told any more that memory is short (since Android 14), so it has to be small from the start.
// 18 battles on 8 backgrounds on the Retroid Pocket Nova, the driver's memory: no shelf 151 MB, every battle's 199, the last one's 165; the longest frame
// after a battle 22.4, 16.6 and 16.2 ms.
#ifdef __ANDROID__
constexpr size_t kShelfMost = 48u << 20;
constexpr bool kShelfLast = true;
#else
constexpr size_t kShelfMost = 96u << 20;
constexpr bool kShelfLast = false;  // only the last battle's stay for the next one
#endif
std::vector<Tex> g_shelf;
size_t g_shelf_bytes = 0;
int g_shelf_left = 0;            // frames until it is tidied after a map load, 0 = no load since
bool g_shelf_fight = false;      // .. and that load came after a battle
struct { int put, full, took, sent; size_t bytes; double hash_ms; } g_shelf_n;  // since the last map load (log)
uint64_t g_shelf_src[2] = {0, 0};  // gl1_compressed_tex_image_2d: the key of the upload under way, from the game's bytes
// (asked for at the first use: Android's test settings are read after the library's globals are made)
bool shelf_off() {
#ifdef __ANDROID__
    static const bool v = test_getenv("FFD_TEST_NO_SHELF") || getenv("FFD_TEXDUMP") || artkeep_limit() < 32u << 20;  // (artkeep.c: 16 MB = a device with less than 3 GB)
#else
    static const bool v = test_getenv("FFD_TEST_NO_SHELF") || getenv("FFD_TEXDUMP");  // TEST: as before
#endif
    return v;
}
bool shelf_log() { static const bool v = test_getenv("FFD_SHELF_LOG") != nullptr; return v; }

void shelf_key(const uint8_t *px, size_t n, uint64_t key[2]) {  // 32 x 32 bit products in lanes, as XXH3 does it: written so that the compiler makes vectors of them
    const uint64_t M = 0x9E3779B97F4A7C15ull, N = 0xC2B2AE3D27D4EB4Full;
    typedef uint64_t v8 __attribute__((vector_size(64)));
    typedef uint64_t at_any __attribute__((vector_size(64), aligned(1), may_alias));
    v8 a, c, v;
    for (int j = 0; j < 8; j++) { a[j] = (n + 1) * M ^ (uint64_t)(j + 1) * N; c[j] = (uint64_t)(2 * j + 1) * N; }
    auto add = [&] {
        const v8 d = v ^ c;
        v8 p;
#ifdef __aarch64__
        uint64x2_t q[4];  // (Android's compiler takes the products apart by itself: three times slower)
        memcpy(q, &d, 64);
        for (int j = 0; j < 4; j++) q[j] = vmull_u32(vmovn_u64(q[j]), vshrn_n_u64(q[j], 32));
        memcpy(&p, q, 64);
#else
        p = (d & 0xffffffffull) * (d >> 32);
#endif
        a += p + __builtin_shufflevector(v, v, 1, 0, 3, 2, 5, 4, 7, 6);
        c += M;  // (another place, other bits)
    };
    auto stir = [&] { a ^= a >> 47 ^ c; for (int j = 0; j < 8; j++) a[j] *= M; };
    size_t i = 0;
    for (; i + 64 <= n; i += 64) {
        v = *(const at_any *)(px + i);
        add();
        if (i % 1024 == 960) stir();
    }
    if (i < n) { v = v8{}; memcpy(&v, px + i, n - i); add(); }
    stir();
    key[0] = key[1] = n;
    for (int j = 0; j < 8; j++) {
        key[0] = (key[0] ^ a[j]) * M; key[0] ^= key[0] >> 32;
        key[1] = (key[1] ^ a[7 - j]) * N; key[1] ^= key[1] >> 31;
    }
    key[1] |= 1;  // never 0, 0
}
void shelf_look(const uint8_t *px, size_t n, uint64_t key[2]) {
    const auto t0 = std::chrono::steady_clock::now();
    shelf_key(px, n, key);
    g_shelf_n.bytes += n;
    if (shelf_log()) g_shelf_n.hash_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}
void shelf_clear(const char *why) {
    if (shelf_log() && !g_shelf.empty()) log_msg("shelf: %zu textures, %zu KB given back (%s)\n", g_shelf.size(), g_shelf_bytes >> 10, why);
    g_shelf.clear();
    g_shelf_bytes = 0;
}
size_t shelf_size(const Tex &t) { return (size_t)t.gw * t.gh * 4 + t.src.size(); }
void shelf_drop(size_t most, bool map) {  // map: everything goes that is not from a battle; then the earliest battles' until it is `most` bytes
    size_t out = 0, n = 0;
    auto sweep = [&](bool kept) {
        for (size_t i = 0; i < g_shelf.size();) {
            if (g_shelf[i].kept != kept || (kept && g_shelf_bytes <= most)) { i++; continue; }
            const size_t b = shelf_size(g_shelf[i]);
            g_shelf_bytes -= b; out += b; n++;
            g_shelf.erase(g_shelf.begin() + (long)i);
        }
    };
    if (map) sweep(false);
    sweep(true);
    if (n && shelf_log()) log_msg("shelf: %zu textures, %zu KB given back, %zu with %zu KB stay\n", n, out >> 10, g_shelf.size(), g_shelf_bytes >> 10);
}
void shelf_put(Tex &t) {  // the game deletes this one: it moves over
    if (shelf_off() || !G.ready || !t.tex || !t.key[1] || t.host) return;
    const size_t n = shelf_size(t);
    if (n > kShelfMost) return;
    if (g_shelf_bytes + n > kShelfMost) shelf_drop(kShelfMost - n, false);
    if (g_shelf_bytes + n > kShelfMost) { g_shelf_n.full++; return; }
    g_shelf.push_back(std::move(t));
    g_shelf_bytes += n;
    g_shelf_n.put++;
}
bool shelf_take(Tex &t, const uint64_t key[2], uint32_t w, uint32_t h, bool all) {  // all: what upload() found out about it as well
    for (size_t i = 0; i < g_shelf.size(); i++) {
        Tex &s = g_shelf[i];
        if (s.key[0] != key[0] || s.key[1] != key[1] || s.gw != w || s.gh != h) continue;
        g_shelf_bytes -= shelf_size(s);
        s.kept = false;
        if (all) {
            s.min_f = t.min_f; s.mag_f = t.mag_f; s.wrap_s = t.wrap_s; s.wrap_t = t.wrap_t;
            s.alt = 0; s.hand = false;
            t = std::move(s);
        } else {
            t.tex = s.tex; t.view = s.view; t.gw = w; t.gh = h;
            t.key[0] = key[0]; t.key[1] = key[1];
            t.up_k = 1; t.up_hash = 0;
        }
        t.bg = nullptr;
        t.shared = true;
        g_shelf.erase(g_shelf.begin() + (long)i);
        g_shelf_n.took++;
        return true;
    }
    return false;
}
void shelf_frame(void) {  // each frame's end
    static unsigned round;
    static int pack = -1, up = -1, filter = -1;
    const unsigned r = artkeep_round();  // other art, an import, the system is short of memory
    const int p = pixpack_on(), u = g_upscale * 2 + g_up_algo, f = (int)g_filter;
    if (r != round || p != pack || u != up || f != filter) { shelf_clear("other art or settings"); round = r; pack = p; up = u; filter = f; }
    if (g_shelf_left > 0 && --g_shelf_left == 0) {
        if (shelf_log()) log_msg("shelf: frame %d, since the last map: %d put, %d too many, %d taken back, %d sent, looking at %zu KB %.2f ms\n", g_frame_no, g_shelf_n.put, g_shelf_n.full, g_shelf_n.took,
                                 g_shelf_n.sent, g_shelf_n.bytes >> 10, g_shelf_n.hash_ms);
        g_shelf_n = {};
        if (g_shelf_fight) for (Tex &t : g_shelf) t.kept = !(kShelfLast && t.kept);  // (still kept: from an earlier battle, and this one did not want it)
        g_shelf_fight = false;
        shelf_drop(kShelfMost / 2, true);
    }
}

// Write px (gw x gh = w*k x h*k RGBA) to t's GPU texture.
void write_gpu(Tex &t, const uint8_t *px, int k, uint64_t hash) {
    const int gw = (int)t.w * k, gh = (int)t.h * k;
    uint64_t key[2] = {0, 0};
    if (!shelf_off() && k == 1 && t.base_fmt == GL_RGBA && !t.host && !g_host_upload) {
        if (g_shelf_src[1]) { key[0] = g_shelf_src[0]; key[1] = g_shelf_src[1]; }
        else shelf_look(px, (size_t)gw * gh * 4, key);
        if (shelf_take(t, key, (uint32_t)gw, (uint32_t)gh, false)) return;
        g_shelf_n.sent++;
    }
    if (t.shared) { t.tex = nullptr; t.shared = false; }
    t.key[0] = key[0]; t.key[1] = key[1];
    if (!t.tex || t.gw != (uint32_t)gw || t.gh != (uint32_t)gh) {
        wgpu::TextureDescriptor td{};
        td.size = {(uint32_t)gw, (uint32_t)gh, 1};
        td.format = wgpu::TextureFormat::RGBA8Unorm;
        td.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst;
        t.tex = G.device.CreateTexture(&td);
        t.view = t.tex.CreateView();
        t.gw = gw; t.gh = gh;
    }
    wgpu::TexelCopyTextureInfo dst{};
    dst.texture = t.tex;
    wgpu::TexelCopyBufferLayout lay{};
    lay.bytesPerRow = (uint32_t)gw * 4;
    lay.rowsPerImage = (uint32_t)gh;
    wgpu::Extent3D ext{(uint32_t)gw, (uint32_t)gh, 1};
    G.queue.WriteTexture(&dst, px, (size_t)gw * gh * 4, &lay, &ext);
    t.up_k = k;
    t.up_hash = k > 1 ? hash : 0;
    t.bg = nullptr;
}

// Write t's pixels to the GPU: from `px` (w x h RGBA), upscaled when the setting is on and the picture is sprite art.
// t.src, when non-empty, is the same data. Off: exactly the plain upload. A scaled copy that is not cached yet is scaled on the
// worker thread: the plain copy shows meanwhile.
void upload_pixels(Tex &t, const uint8_t *px, uint32_t name) {
    const int w = (int)t.w, h = (int)t.h;
    if (!G.ready) { t.gw = t.w; t.gh = t.h; t.pend_k = 0; return; }
    int k = 1;
    uint64_t hash = 0;
    bool unknown = false;
    const bool cell = t.map_sheet && w == 512 && h == 512 && upscale::cell_candidate(w, h);  // map tile sheet: per-cell mode, always scaled (no content rule)
    const bool force = (g_up_force && !cell) || t.title_art;
    if (g_upscale && !t.src.empty()) {
        hash = upscale::hash_pixels(px, w, h);
        if (cell) hash ^= upscale::kCellMix;
        if (g_up_algo) hash ^= upscale::kXbrzMix;  // xBRZ copies: their own cache / verdict / in-flight keys
        bool ok;
        if (cell || force) k = g_upscale;
        else if (!upscale::verdict_get(hash, &ok)) { unknown = true; k = g_upscale; }
        else if (ok) k = g_upscale;
    }
    if (k > 1) {
        if (!unknown && t.tex && t.up_k == k && t.up_hash == hash && t.gw == (uint32_t)(w * k) && t.gh == (uint32_t)(h * k)) { t.pend_k = 0; return; }  // already there
        if (t.pend_k == k && t.pend_hash == hash && t.up_k == 1 && t.tex && t.gw == t.w && t.gh == t.h) return;  // plain copy of this source already there, scale posted
        upscale::Result r = upscale::lookup(hash, k);
        if (r.px) {
            if (g_fixed_clock) {
                t.pend_k = 0;
                write_gpu(t, (const uint8_t *)r.px.get(), k, hash);
                return;
            }
            t.pend_k = k; t.pend_hash = hash;  // real clock: plain now, the cached scaled copy within the per-frame upload cap
            write_gpu(t, px, 1, 0);
            g_up_ready.push_back({hash, k, (size_t)w * h * k * k * 4, r.px, {name}});
            if (!g_up_active) { g_queue_done = 0; g_queue_frames = 0; g_up_active = true; }
            return;
        }
        t.pend_k = k; t.pend_hash = hash;
        write_gpu(t, px, 1, 0);
        auto &names = g_up_inflight[hash * 8 + (uint64_t)k];
        bool first = names.empty();
        if (std::find(names.begin(), names.end(), name) == names.end()) names.push_back(name);
        if (first) {
            if (upscale::worker_outstanding() == 0) { g_queue_done = 0; g_queue_frames = 0; g_up_active = true; }
            upscale::worker_post({hash, std::make_shared<const std::vector<uint8_t>>(px, px + (size_t)w * h * 4), w, h, k, g_up_gen, cell, cell && g_no_mapcell, force, g_up_algo});
        }
        return;
    }
    t.pend_k = 0;
    write_gpu(t, px, 1, 0);
}

// Frame end: collect finished scales and upload them. Fixed clock (headless / reference runs): wait for every posted job first, so
// the result of a frame's loads always appears at the end of that frame and runs repeat.
void collect_upscales() {
    if (!g_up_active && g_up_inflight.empty() && g_up_ready.empty()) return;
    std::vector<upscale::Done> done;
    upscale::worker_collect(&done, g_fixed_clock != 0);
    g_queue_frames++;
    for (auto &d : done) {
        if (d.gen != g_up_gen || !G.ready) continue;  // a mode switch (or a lost device) cancelled it
        auto fit = g_up_inflight.find(d.hash * 8 + (uint64_t)d.k);
        if (fit == g_up_inflight.end()) continue;
        std::vector<uint32_t> names = std::move(fit->second);
        g_up_inflight.erase(fit);
        upscale::verdict_set(d.hash, d.eligible);
        if (d.px) {
            if (g_upscale_log) log_upscale_run(d.w, d.h, d.k, d.hash, d.ms, d.cell);
            upscale::cache_insert(d.hash, d.k, d.px, (size_t)d.w * d.h * d.k * d.k);
            g_up_ready.push_back({d.hash, d.k, (size_t)d.w * d.h * d.k * d.k * 4, d.px, std::move(names)});
            continue;
        }
        for (uint32_t name : names) {  // not sprite art: the plain copy stays
            auto it = g_tex.find(name);
            if (it == g_tex.end()) continue;
            Tex &t = it->second;
            if (t.pend_k == d.k && t.pend_hash == d.hash) { t.pend_k = 0; g_queue_done++; }
        }
    }
    size_t budget = g_fixed_clock ? SIZE_MAX : kUpBytesPerFrame;
    for (bool first = true; !g_up_ready.empty(); first = false) {
        ReadyUp &r = g_up_ready.front();
        if (!first && r.bytes > budget) break;  // next frame
        budget -= std::min(budget, r.bytes);
        for (uint32_t name : r.names) {
            auto it = g_tex.find(name);
            if (it == g_tex.end()) continue;
            Tex &t = it->second;
            if (t.pend_k != r.k || t.pend_hash != r.hash || r.k != g_upscale || !G.ready) continue;
            t.pend_k = 0;
            write_gpu(t, (const uint8_t *)r.px.get(), r.k, r.hash);
            g_queue_done++;
        }
        g_up_ready.pop_front();
    }
    if (g_up_active && g_up_inflight.empty() && g_up_ready.empty() && upscale::worker_outstanding() == 0) {
        g_up_active = false;
        if (g_upscale_log) log_msg("upscale queue: frame %d done %d left 0 frames %d\n", g_frame_no + 1, g_queue_done, g_queue_frames);
    }
}

void upload(Tex &t, uint32_t name, int w, int h, uint32_t base_fmt, const uint8_t *rgba) {
    t.base_fmt = base_fmt;
    t.w = w; t.h = h;
    {  /* gl1_tex_top_avg: rows 0..3, texels with alpha > 0 (the content rect sits at the origin; the rest of a power-of-two texture is empty) */
        uint64_t sum[3] = {0, 0, 0}, n = 0;
        for (int y = 0; y < h && y < 4; y++)
            for (int x = 0; x < w; x++) {
                const uint8_t *p = rgba + ((size_t)y * w + x) * 4;
                if (p[3]) { sum[0] += p[0]; sum[1] += p[1]; sum[2] += p[2]; n++; }
            }
        t.top_avg = n ? (uint32_t)(sum[0] / n) << 24 | (uint32_t)(sum[1] / n) << 16 | (uint32_t)(sum[2] / n) << 8 | 0xffu : 0;
    }
    t.title_art = !g_host_upload && !t.host && !t.pack && base_fmt == GL_RGBA && w == 512 && h == 512 && !t.map_sheet &&
                  upscale::title_art(upscale::hash_pixels(rgba, w, h));
    t.word_room = !g_host_upload && !t.host && base_fmt == GL_RGBA && w == TW_SHEET && h == TW_SHEET && !t.map_sheet && titleword_room(rgba, t.pack);
    bool cand = !g_host_upload && !t.host && !t.pack && base_fmt == GL_RGBA && (upscale::size_candidate(w, h) || (t.map_sheet && w == 512 && h == 512) || t.title_art ||
                                                                      (g_up_force && w >= 2 && h >= 2 && w <= 1024 && h <= 1024));
    {  // TEST: FFD_TEXDUMP=<dir> writes every game texture upload as <dir>/<n>_<name>_<w>x<h>.png and logs one line: what the upscaler sees
        static const char *dump = getenv("FFD_TEXDUMP");
        static int seq;
        if (dump && *dump && !g_host_upload && !t.host) {
            char f[1024];
            snprintf(f, sizeof f, "%s/%04d_%u_%dx%d.png", dump, seq++, name, w, h);
            stbi_write_png(f, w, h, 4, rgba, w * 4);
            log_msg("texdump: %s frame %d fmt %#x map_sheet %d size_cand %d eligible %d hash %016llx\n", f, g_frame_no, base_fmt, (int)t.map_sheet,
                    (int)upscale::size_candidate(w, h), base_fmt == GL_RGBA ? (int)upscale::scan_eligible(rgba, w, h) : -1,
                    (unsigned long long)upscale::hash_pixels(rgba, w, h));
        }
    }
    std::vector<uint8_t>().swap(t.letters);
    if (cand) t.src.assign(rgba, rgba + (size_t)w * h * 4);
    else std::vector<uint8_t>().swap(t.src);
    upload_pixels(t, rgba, name);
}

wgpu::BindGroup tex_bind_group(Tex &t) {
    if (!t.bg) {
        wgpu::BindGroupEntry e[2]{};
        e[0].binding = 0; e[0].textureView = t.view;
        e[1].binding = 1; e[1].sampler = sampler_for(t);
        wgpu::BindGroupDescriptor bd{};
        bd.layout = G.bgl_tex;
        bd.entryCount = 2;
        bd.entries = e;
        t.bg = G.device.CreateBindGroup(&bd);
    }
    return t.bg;
}

// ------------------------------------------------------------------ shaders + pipelines
const char *kShader = R"(
struct U {
  env_color: vec4f,
  fog_color: vec4f,
  mode: vec4u,      // tex_on, env_mode, alpha_func, flags
  alpha_ref: vec4f,
};
@group(0) @binding(0) var<uniform> u: U;
@group(1) @binding(0) var tex: texture_2d<f32>;
@group(1) @binding(1) var smp: sampler;

struct VI { @location(0) pos: vec4f, @location(1) col: vec4f, @location(2) uv: vec2f, @location(3) fog: f32, @location(4) mc: vec4f };
struct VO { @builtin(position) pos: vec4f, @location(0) col: vec4f, @location(1) uv: vec2f, @location(2) fog: f32,
            @location(3) @interpolate(flat, either) mc: vec4f };

@vertex fn vs(i: VI) -> VO {
  var o: VO;
  o.pos = i.pos; o.col = i.col; o.uv = i.uv; o.fog = i.fog; o.mc = i.mc;
  return o;
}

fn alpha_pass(f: u32, a: f32, r: f32) -> bool {
  switch f {
    case 0u: { return false; }
    case 1u: { return a < r; }
    case 2u: { return a == r; }
    case 3u: { return a <= r; }
    case 4u: { return a > r; }
    case 5u: { return a != r; }
    case 6u: { return a >= r; }
    default: { return true; }
  }
}

@fragment fn fs(i: VO) -> @location(0) vec4f {
  // sharp-bilinear (flags bit 3): bilinear only across the edge between two texels, so art scaled by a fraction stays
  // crisp without the uneven pixels of nearest; alpha_ref.yz = texture size in texels
  // map tile (mc = the quad's full cell range, zero otherwise): sample inside the quad's own texel centres, never the neighbour cell
  var uv = i.uv;
  if (i.mc.z > i.mc.x) {
    let half = 0.5 / vec2f(textureDimensions(tex));
    uv = clamp(uv, i.mc.xy + half, i.mc.zw - half);
  }
  let texel = uv * u.alpha_ref.yz;
  let scale = max(1.0 / max(fwidth(texel), vec2f(1e-6)), vec2f(1.0));
  let region = 0.5 - 0.5 / scale;
  let d = fract(texel) - 0.5;
  let suv = (floor(texel) + (d - clamp(d, -region, region)) * scale + 0.5) / max(u.alpha_ref.yz, vec2f(1.0));
  var t = textureSample(tex, smp, select(uv, suv, (u.mode.w & 8u) != 0u));
  // map layer composite, cell edges (owner 12-19, the slot game's seam left of the lever): where the filter across a map cell's edge
  // changes the alpha (an opaque cell next to an empty / transparent one), the game's own tile path (each cell sampled inside its own
  // texel centres: a hard edge) is used, so the layer below, which starts at that edge, is never uncovered by a half-transparent pixel;
  // between two opaque cells the smooth filter stays (no seams). env_color = cell origin x / y and size w / h in target texels
  let dimc = vec2f(textureDimensions(tex));
  let tcx = select(uv, suv, (u.mode.w & 8u) != 0u) * dimc;
  // (the cell of this pixel: from the pixel's place, the same in every layer of the frame; see map_canvas)
  let cel = floor(floor(i.pos.xy) * u.fog_color.xy + u.fog_color.zw);
  let clo = u.env_color.xy + cel * u.env_color.zw + 0.5;
  let uvc = clamp(tcx, clo, clo + max(u.env_color.zw, vec2f(1.0)) - 1.0) / dimc;
  let tc = textureSample(tex, smp, uvc);
  let mlc = 1.0 - textureSample(tex, smp, uvc + vec2f(0.0, 0.5)).r;
  // (the composite quad's added strip around the map's rectangle, see map_canvas: always the cell's own sample)
  let strip = i.mc.z > i.mc.x && (any(i.uv < i.mc.xy) || any(i.uv > i.mc.zw));
  // The edge is hard only where the layer's OWN art changes its alpha there: own alpha = what is left in the target + what a later
  // layer's erase draws took (they take opaque texels only; the lower half of the target holds how much). Until 12-25 the alpha
  // left in the target was compared, so a layer also cut hard where a later layer had merely erased it. Whenever that later layer
  // then did not cover the pixel fully (its grid twice as wide, its cell rounded to the other side, the end of its quad, a grid
  // shifted against this one), the pixel fell on an erased texel here, nothing was drawn and the dark behind showed: the thin dark
  // lines and black rows of 12-25. An erased part is filled smoothly from the texels that are not covered (below)
  let uvm = select(uv, suv, (u.mode.w & 8u) != 0u) + vec2f(0.0, 0.5);
  let mls = 1.0 - textureSample(tex, smp, uvm).r;
  let cedge = (u.mode.w & 256u) != 0u && (abs((tc.a + 1.0 - mlc) - (t.a + 1.0 - mls)) > 0.02 || strip);
  if (cedge) { t = tc; }
  if ((u.mode.w & 32u) != 0u) {
    // map layer composite (Graphics B step 1c): the lower half of the target holds, in r, how much of each texel a LATER layer
    // covers opaquely (erase draws). Those texels carry no colour; the filtered layer is divided by the filtered weight 1 - r
    // (normalised convolution), so a pixel next to a covered texel takes its colour from the uncovered ones only
    let ml = select(mls, mlc, cedge);
    t = clamp(t / max(ml, 0.01), vec4f(0.0), vec4f(1.0));
  }
  var c = i.col;
  if (u.mode.x != 0u) {
    let alpha_only = (u.mode.w & 1u) != 0u;
    let no_alpha = (u.mode.w & 4u) != 0u;
    switch u.mode.y {
      case 1u: { // REPLACE
        if (alpha_only) { c = vec4f(c.rgb, t.a); }
        else if (no_alpha) { c = vec4f(t.rgb, c.a); }
        else { c = t; }
      }
      case 2u: { // DECAL
        if (!alpha_only) {
          let ta = select(t.a, 1.0, no_alpha);
          c = vec4f(mix(c.rgb, t.rgb, ta), c.a);
        }
      }
      case 3u: { // BLEND: rgb = Cf*(1-Ct) + Cc*Ct, a = Af*At
        if (alpha_only) { c = vec4f(c.rgb, c.a * t.a); }
        else { c = vec4f(mix(c.rgb, u.env_color.rgb, t.rgb), c.a * t.a); }
      }
      case 4u: { // ADD
        if (alpha_only) { c = vec4f(c.rgb, c.a * t.a); }
        else { c = vec4f(min(c.rgb + t.rgb, vec3f(1.0)), c.a * t.a); }
      }
      default: { // MODULATE
        c = c * t;
      }
    }
  }
  if (!alpha_pass(u.mode.z, c.a, u.alpha_ref.x)) { discard; }
  if ((u.mode.w & 2u) != 0u) { c = vec4f(mix(u.fog_color.rgb, c.rgb, i.fog), c.a); }
  if ((u.mode.w & 64u) != 0u) {  // erase (step 1c): a later layer's opaque texels (alpha test) clear a lower layer's target: colour half
    // dst*(1-a); mask half (128) adds a to rgb (the covered amount), alpha untouched
    return vec4f(c.a, c.a, c.a, select(c.a, 0.0, (u.mode.w & 128u) != 0u));
  }
  if ((u.mode.w & 16u) != 0u) { c = vec4f(c.rgb * c.a, c.a); }  // map layer target: premultiplied
  return c;
}
)";

const char *kBlit = R"(
@group(0) @binding(0) var tex: texture_2d<f32>;
@group(0) @binding(1) var smp: sampler;
struct VO { @builtin(position) pos: vec4f, @location(0) uv: vec2f };
@vertex fn vs(@builtin(vertex_index) i: u32) -> VO {
  var p = array<vec2f, 3>(vec2f(-1.0, -1.0), vec2f(3.0, -1.0), vec2f(-1.0, 3.0));
  var o: VO;
  o.pos = vec4f(p[i], 0.0, 1.0);
  o.uv = vec2f((p[i].x + 1.0) * 0.5, (1.0 - p[i].y) * 0.5);
  return o;
}
@fragment fn fs(i: VO) -> @location(0) vec4f { return vec4f(textureSample(tex, smp, i.uv).rgb, 1.0); }
)";

// Final pass: render target -> window-sized image. mode 0 = copy (nearest at 1:1, linear when the target is 2x),
// 1 = CRT-lite (scanlines on the game's 384 lines + a faint RGB mask), 2 = sharp-bilinear upscale of a small target.
const char *kPost = R"(
struct P { mode: u32, pad0: u32, k: f32, box_y: f32, src: vec2f, dst: vec2f };
@group(0) @binding(0) var tex: texture_2d<f32>;
@group(0) @binding(1) var smp: sampler;
@group(0) @binding(2) var<uniform> p: P;
struct VO { @builtin(position) pos: vec4f, @location(0) uv: vec2f };
@vertex fn vs(@builtin(vertex_index) i: u32) -> VO {
  var q = array<vec2f, 3>(vec2f(-1.0, -1.0), vec2f(3.0, -1.0), vec2f(-1.0, 3.0));
  var o: VO;
  o.pos = vec4f(q[i], 0.0, 1.0);
  o.uv = vec2f((q[i].x + 1.0) * 0.5, (1.0 - q[i].y) * 0.5);
  return o;
}
@fragment fn fs(i: VO) -> @location(0) vec4f {
  let texel = i.uv * p.src;
  let scale = max(p.dst / p.src, vec2f(1.0));
  let region = 0.5 - 0.5 / scale;
  let d = fract(texel) - 0.5;
  let suv = (floor(texel) + (d - clamp(d, -region, region)) * scale + 0.5) / p.src;
  var c = textureSample(tex, smp, select(i.uv, suv, p.mode == 2u)).rgb;
  if (p.mode == 1u) {
    let dd = abs(fract((i.pos.y - p.box_y) / p.k) - 0.5) * 2.0;  // 0 = middle of a game line, 1 = between lines
    let scan = 1.0 - 0.45 * dd * dd;
    var mask = vec3f(0.92, 0.92, 0.92);
    mask[u32(i.pos.x) % 3u] = 1.0;
    c = min(c * scan * mask * 1.18, vec3f(1.0));
  }
  return vec4f(c, 1.0);
}
)";

// gl1_capture_async_small: each dot the mean of the frame's dots below it, all in whole numbers (rounded down)
const char *kSmall = R"(
struct S { from_: vec2u, to_: vec2u };
@group(0) @binding(0) var tex: texture_2d<f32>;
@group(0) @binding(1) var<uniform> s: S;
@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  var q = array<vec2f, 3>(vec2f(-1.0, -1.0), vec2f(3.0, -1.0), vec2f(-1.0, 3.0));
  return vec4f(q[i], 0.0, 1.0);
}
@fragment fn fs(@builtin(position) pos: vec4f) -> @location(0) vec4f {
  let d = vec2u(pos.xy);
  let a = d * s.from_ / s.to_;
  let b = max((d + 1u) * s.from_ / s.to_, a + 1u);
  var sum = vec3u(0u);
  for (var y = a.y; y < b.y; y++) { for (var x = a.x; x < b.x; x++) { sum += vec3u(round(textureLoad(tex, vec2u(x, y), 0).rgb * 255.0)); } }
  return vec4f(vec3f(sum / ((b.x - a.x) * (b.y - a.y))) / 255.0, 1.0);
}
)";
wgpu::ShaderModule make_shader(const char *src) {
    wgpu::ShaderSourceWGSL w{};
    w.code = src;
    wgpu::ShaderModuleDescriptor d{};
    d.nextInChain = &w;
    return G.device.CreateShaderModule(&d);
}

// Dawn's compiled shaders, kept in memory until the game ends. All our pipelines share one shader, but without this Dawn compiled it anew for each new
// blend or depth state: about 35 ms on Windows (D3D12), four of them in the first picture of the first map (12-27). Now only the first one compiles
// (Dawn may ask from any thread, also while the program ends: both are never destroyed)
std::mutex &g_blob_lock = *new std::mutex;
std::unordered_map<std::string, std::string> &g_blobs = *new std::unordered_map<std::string, std::string>;
size_t blobs_load(size_t kn, const uint8_t *k, size_t vn, uint8_t *v) {  // the size; the data too when there is room for it. 0 = not there
    std::lock_guard<std::mutex> l(g_blob_lock);
    auto it = g_blobs.find(std::string((const char *)k, kn));
    if (it == g_blobs.end()) return 0;
    if (v && vn >= it->second.size()) memcpy(v, it->second.data(), it->second.size());
    return it->second.size();
}
void blobs_store(size_t kn, const uint8_t *k, size_t vn, const uint8_t *v) {
    std::lock_guard<std::mutex> l(g_blob_lock);
    g_blobs[std::string((const char *)k, kn)] = std::string((const char *)v, vn);
}

wgpu::BlendFactor bf(uint32_t f) {
    switch (f) {
    case GL_ZERO: return wgpu::BlendFactor::Zero;
    case GL_ONE: return wgpu::BlendFactor::One;
    case GL_SRC_COLOR: return wgpu::BlendFactor::Src;
    case GL_ONE_MINUS_SRC_COLOR: return wgpu::BlendFactor::OneMinusSrc;
    case GL_SRC_ALPHA: return wgpu::BlendFactor::SrcAlpha;
    case GL_ONE_MINUS_SRC_ALPHA: return wgpu::BlendFactor::OneMinusSrcAlpha;
    case GL_DST_ALPHA: return wgpu::BlendFactor::DstAlpha;
    case GL_ONE_MINUS_DST_ALPHA: return wgpu::BlendFactor::OneMinusDstAlpha;
    case GL_DST_COLOR: return wgpu::BlendFactor::Dst;
    case GL_ONE_MINUS_DST_COLOR: return wgpu::BlendFactor::OneMinusDst;
    case GL_SRC_ALPHA_SATURATE: return wgpu::BlendFactor::SrcAlphaSaturated;
    default: return wgpu::BlendFactor::One;
    }
}

// Everything Dawn needs to build the pipeline of a blend / depth state (it copies it: this may go right after the call)
struct PipeDesc {
    wgpu::VertexAttribute at[5]{};
    wgpu::VertexBufferLayout vbl{};
    wgpu::BlendState bs{};
    wgpu::ColorTargetState cts{};
    wgpu::FragmentState fs{};
    wgpu::DepthStencilState ds{};
    wgpu::RenderPipelineDescriptor pd{};
    PipeDesc(const PipeDesc &) = delete;
    explicit PipeDesc(const PipeKey &k) {
        at[0] = {nullptr, wgpu::VertexFormat::Float32x4, offsetof(Vtx, pos), 0};
        at[1] = {nullptr, wgpu::VertexFormat::Float32x4, offsetof(Vtx, col), 1};
        at[2] = {nullptr, wgpu::VertexFormat::Float32x2, offsetof(Vtx, uv), 2};
        at[3] = {nullptr, wgpu::VertexFormat::Float32, offsetof(Vtx, fog), 3};
        at[4] = {nullptr, wgpu::VertexFormat::Float32x4, offsetof(Vtx, mc), 4};
        vbl.stepMode = wgpu::VertexStepMode::Vertex;
        vbl.arrayStride = sizeof(Vtx);
        vbl.attributeCount = 5;
        vbl.attributes = at;
        bs.color = {wgpu::BlendOperation::Add, bf(k.src), bf(k.dst)};
        bs.alpha = bs.color;
        cts.format = wgpu::TextureFormat::RGBA8Unorm;
        cts.blend = k.blend_on ? &bs : nullptr;
        cts.writeMask = k.color_write ? wgpu::ColorWriteMask::All : wgpu::ColorWriteMask::None;
        fs.module = G.shader;
        fs.entryPoint = "fs";
        fs.targetCount = 1;
        fs.targets = &cts;
        static const wgpu::CompareFunction cmp[8] = {
            wgpu::CompareFunction::Never, wgpu::CompareFunction::Less, wgpu::CompareFunction::Equal,
            wgpu::CompareFunction::LessEqual, wgpu::CompareFunction::Greater, wgpu::CompareFunction::NotEqual,
            wgpu::CompareFunction::GreaterEqual, wgpu::CompareFunction::Always};
        ds.format = wgpu::TextureFormat::Depth32Float;
        ds.depthWriteEnabled = k.depth_write ? wgpu::OptionalBool::True : wgpu::OptionalBool::False;
        ds.depthCompare = cmp[k.depth_cmp & 7];
        pd.layout = G.layout;
        pd.vertex.module = G.shader;
        pd.vertex.entryPoint = "vs";
        pd.vertex.bufferCount = 1;
        pd.vertex.buffers = &vbl;
        pd.primitive.topology = k.topo == 0 ? wgpu::PrimitiveTopology::TriangleList
                                : k.topo == 1 ? wgpu::PrimitiveTopology::LineList : wgpu::PrimitiveTopology::PointList;
        pd.primitive.cullMode = wgpu::CullMode::None;
        pd.depthStencil = &ds;
        pd.fragment = &fs;
    }
};

double pipe_ms() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
bool pipe_log() { static const bool on = test_getenv("FFD_PIPE_LOG") != nullptr; return on; }  // TEST: a line per new pipeline
void pipe_said(const char *how, const PipeKey &k, double ms) {
    log_msg("pipe: %s {%d, %d, %d, %d, %d, %#x, %#x} %.1f ms, frame %d\n", how, k.blend_on, k.topo, k.depth_cmp, k.depth_write, k.color_write, k.src, k.dst, ms, g_frame_no);
}

wgpu::RenderPipeline pipeline(const PipeKey &k) {
    auto it = G.pipes.find(k);
    if (it != G.pipes.end()) return it->second;
    const double t = pipe_log() ? pipe_ms() : 0;
    PipeDesc d(k);
    wgpu::RenderPipeline p = G.device.CreateRenderPipeline(&d.pd);
    if (pipe_log()) pipe_said("in a picture", k, pipe_ms() - t);
    G.pipes[k] = p;
    return p;
}

// The pipelines made ahead, while the logos and the title run. A new one takes 12 to 35 ms on a handheld, where the graphics driver builds each one itself,
// and four of them came in the first picture of the first map (12-27). One at a time, on Dawn's own thread. The game never waits for them: one that is not
// there yet, or not in this list, is made in the picture that needs it, as before
struct WarmPipe { uint8_t blend_on, topo, depth_cmp, depth_write, color_write; uint16_t src, dst; };  // (as PipeKey)
const WarmPipe kWarm[] = {  // in the order the games need them (FFD_PIPE_LOG=1 lists the new ones). Not here: the two of the very first picture
    {1, 0, 3, 1, 1, GL_SRC_ALPHA, GL_ONE},                  // the title
    {1, 0, 7, 0, 1, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA},
    {1, 1, 3, 1, 1, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA},  // lines: the frames of the windows
    {0, 0, 7, 0, 1, GL_ZERO, GL_ZERO},                      // the first map: its layers
    {1, 0, 7, 0, 1, GL_ONE, GL_ONE_MINUS_SRC_ALPHA},
    {1, 0, 7, 0, 1, GL_ZERO, GL_ONE_MINUS_SRC_ALPHA},
    {1, 0, 7, 0, 1, GL_ONE, GL_ONE},
    {1, 0, 7, 0, 1, GL_SRC_ALPHA, GL_ONE},                  // light, spells
    {1, 0, 7, 0, 1, GL_ZERO, GL_SRC_COLOR},                 // shade on some maps
    {1, 0, 7, 0, 1, GL_ONE_MINUS_DST_COLOR, GL_ZERO},       // the game's other three ways to blend (1.2.0 0x370884): never seen in 102 test runs
    {1, 0, 7, 0, 1, GL_ONE_MINUS_DST_COLOR, GL_ONE},
    {1, 0, 7, 0, 1, GL_ONE_MINUS_DST_COLOR, GL_ONE_MINUS_SRC_COLOR},
};
struct { size_t next; bool busy, stop; double t; wgpu::Future f; } g_warm;
void warm_pipes() {  // after each picture (not before the first one: that would come later)
    if (g_warm.busy) G.instance.ProcessEvents();  // (its callback runs in here, on this thread)
    static const bool off = test_getenv("FFD_TEST_NO_WARM") != nullptr;  // TEST: as before
    while (!off && !g_warm.busy && !g_warm.stop && g_warm.next < std::size(kWarm)) {
        const WarmPipe &w = kWarm[g_warm.next++];
        PipeKey k;
        memset(&k, 0, sizeof k);  // (keys are compared as bytes)
        k.blend_on = w.blend_on; k.topo = w.topo; k.depth_cmp = w.depth_cmp; k.depth_write = w.depth_write; k.color_write = w.color_write; k.src = w.src; k.dst = w.dst;
        if (G.pipes.count(k)) continue;
        PipeDesc d(k);
        g_warm.busy = true;
        g_warm.t = pipe_ms();
        g_warm.f = G.device.CreateRenderPipelineAsync(&d.pd, wgpu::CallbackMode::AllowProcessEvents,
            [k](wgpu::CreatePipelineAsyncStatus st, wgpu::RenderPipeline p, wgpu::StringView) {
                g_warm.busy = false;
                if (st != wgpu::CreatePipelineAsyncStatus::Success) { g_warm.stop = true; return; }  // (the device is gone, say)
                if (pipe_log()) pipe_said(G.pipes.count(k) ? "ahead, too late" : "ahead", k, pipe_ms() - g_warm.t);
                G.pipes.emplace(k, std::move(p));
            });
        if (pipe_log()) log_msg("pipe: asking took %.2f ms\n", pipe_ms() - g_warm.t);
    }
}

void make_targets() {
    wgpu::TextureDescriptor td{};
    td.size = {(uint32_t)g_rw, (uint32_t)g_rh, 1};
    td.format = wgpu::TextureFormat::RGBA8Unorm;
    td.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopySrc;
    G.target = G.device.CreateTexture(&td);
    G.target_view = G.target.CreateView();
    td.size = {(uint32_t)g_tw, (uint32_t)g_th, 1};
    G.out = G.device.CreateTexture(&td);
    G.out_view = G.out.CreateView();
    td.format = wgpu::TextureFormat::Depth32Float;
    td.usage = wgpu::TextureUsage::RenderAttachment;
    G.out_depth = G.device.CreateTexture(&td);
    G.out_depth_view = G.out_depth.CreateView();
    td.size = {(uint32_t)g_rw, (uint32_t)g_rh, 1};
    G.depth = G.device.CreateTexture(&td);
    G.depth_view = G.depth.CreateView();
    if (G.post_pipe) {  // copy at 1:1 stays nearest (bit-exact); anything scaled or shaded samples linear
        bool exact = g_post == GL1_POST_OFF && g_rw == g_tw && g_rh == g_th;
        wgpu::BindGroupEntry e[3]{};
        e[0].binding = 0; e[0].textureView = G.target_view;
        e[1].binding = 1; e[1].sampler = exact ? G.blit_sampler : G.linear_sampler;
        e[2].binding = 2; e[2].buffer = G.post_ubuf; e[2].size = 32;
        wgpu::BindGroupDescriptor bd{};
        bd.layout = G.post_bgl;
        bd.entryCount = 3;
        bd.entries = e;
        G.post_bg = G.device.CreateBindGroup(&bd);
    }
    if (G.blit_pipe) {
        wgpu::BindGroupEntry e[2]{};
        e[0].binding = 0; e[0].textureView = G.out_view;
        e[1].binding = 1; e[1].sampler = G.blit_sampler;
        wgpu::BindGroupDescriptor bd{};
        bd.layout = G.blit_bgl;
        bd.entryCount = 2;
        bd.entries = e;
        G.blit_bg = G.device.CreateBindGroup(&bd);
    }
}

#ifdef __ANDROID__
// gl1.h gl1_gpu_window_gone (M 12-22). In use: g_win_busy is set first, then the number is checked; gone: the number changes first, then it
// waits for g_win_busy (both seq_cst): one of the two always sees the other
static std::atomic<int> g_win_serial{0}, g_win_busy{0};
static int g_win_ours;  // the window G.surface was made for (render thread)
struct WindowUse {
    bool ok;
    WindowUse() { g_win_busy++; ok = g_win_serial.load() == g_win_ours; if (!ok) g_win_busy--; }
    ~WindowUse() { end(); }
    void end() { if (ok) { ok = false; g_win_busy--; } }
    WindowUse(const WindowUse &) = delete;
};
}  // namespace
extern "C" int gl1_gpu_window_gone(int ms) {
    g_win_serial++;
    for (auto t0 = std::chrono::steady_clock::now(); g_win_busy.load() != 0;) {
        if (std::chrono::steady_clock::now() - t0 > std::chrono::milliseconds(ms)) return 0;
        std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
    return 1;
}
extern "C" int gl1_gpu_window_serial(void) { return g_win_serial.load(); }
extern "C" void gl1_gpu_window_use(int serial) { g_win_ours = serial; }
namespace {
#else
struct WindowUse { bool ok = true; void end() { ok = false; } };  // other systems: the window lives as long as the surface (end: no present, a hidden frame)
#endif

void configure_surface() {
    if (!G.surface) return;
    WindowUse use;
    if (!use.ok) { G.surface_ok = false; return; }  // (Android) the window is gone already: the next foreground makes a new surface
    wgpu::SurfaceConfiguration sc{};
    sc.device = G.device;
    sc.format = G.surface_fmt;
    sc.usage = wgpu::TextureUsage::RenderAttachment;
    sc.width = (uint32_t)g_tw;
    sc.height = (uint32_t)g_th;
    if (g_vsync < 0) g_vsync = getenv("FFD_NO_VSYNC") ? 0 : 1;
    sc.presentMode = wgpu::PresentMode::Fifo;  // the one mode every surface has
    // Asking for a mode the surface lacks (Immediate on the RP5's Adreno 650) fails Configure: the surface stays unconfigured and every
    // frame logs "[Surface] is not configured". So only modes the capabilities list.
    wgpu::SurfaceCapabilities caps{};
    G.surface.GetCapabilities(G.adapter, &caps);
    bool imm = false, mbx = false;
    for (size_t i = 0; i < caps.presentModeCount; i++) {
        imm |= caps.presentModes[i] == wgpu::PresentMode::Immediate;
        mbx |= caps.presentModes[i] == wgpu::PresentMode::Mailbox;
    }
    g_mailbox_avail = mbx;
    if (!g_vsync) {  // no vsync: Immediate, else Mailbox, else Fifo (unchanged by the low-latency setting)
        sc.presentMode = imm ? wgpu::PresentMode::Immediate : mbx ? wgpu::PresentMode::Mailbox : wgpu::PresentMode::Fifo;
        static int logged;
        if (!imm && !logged++) log_msg("vsync off: no Immediate present mode on this surface, using %s\n", mbx ? "Mailbox" : "Fifo");
    } else if (g_low_latency && mbx) {
        // low latency: Mailbox shows the newest finished picture at the next vblank instead of queueing them (Fifo); no tearing
        sc.presentMode = wgpu::PresentMode::Mailbox;
    }
    g_present_fifo = sc.presentMode == wgpu::PresentMode::Fifo;
    static int last_mode = -1;  // the chosen mode, logged once per change
    if ((int)sc.presentMode != last_mode) {
        last_mode = (int)sc.presentMode;
        log_msg("present mode: %s (vsync %s, low latency %s, Mailbox %s on this surface)\n",
                sc.presentMode == wgpu::PresentMode::Mailbox ? "Mailbox" : sc.presentMode == wgpu::PresentMode::Immediate ? "Immediate" : "Fifo",
                g_vsync ? "on" : "off", g_low_latency ? "on" : "off", mbx ? "available" : "not available");
    }
    sc.alphaMode = wgpu::CompositeAlphaMode::Auto;
    G.surface.Configure(&sc);
    G.surface_ok = true;
}

void ensure_buffer(wgpu::Buffer &b, uint64_t &size, uint64_t need, wgpu::BufferUsage usage) {
    if (size >= need && b) return;
    uint64_t n = std::max<uint64_t>(need, 64 * 1024);
    n = (n * 3 / 2 + 255) & ~255ull;
    wgpu::BufferDescriptor bd{};
    bd.size = n;
    bd.usage = usage | wgpu::BufferUsage::CopyDst;
    b = G.device.CreateBuffer(&bd);
    size = n;
}

std::vector<uint8_t> g_shot;  // RGBA of the last screenshot request
const char *g_shot_path = nullptr;
static bool g_cap_want;
static std::vector<uint8_t> g_cap;  // gl1_capture: RGBA of the game picture
static int g_cap_w, g_cap_h, g_cap_serial;
/* Fable 12-20 (menu hitches): the settings menu's capture (menu open, a picture setting changed) waited for the GPU read-back in the frame;
 * it goes through the asynchronous copy now (the same frame's picture, ready a frame or two later: gl1_capture bumps the serial then) */
extern "C" int gl1_capture_async(void);
extern "C" void gl1_capture_async_release(int ticket);
static int g_cap_ticket;
extern "C" void gl1_capture_request(void) { if (g_cap_ticket) gl1_capture_async_release(g_cap_ticket); g_cap_ticket = gl1_capture_async(); }
extern "C" void gl1_capture_cancel(void) { g_cap_want = false; if (g_cap_ticket) { gl1_capture_async_release(g_cap_ticket); g_cap_ticket = 0; } }
static bool g_hidden;  // gl1_hidden_next: this frame is not presented (savedpics.c)
static int g_n_hidden, g_n_shown, g_n_wrong;  // counted for the log
extern "C" void gl1_hidden_next(void) { g_hidden = true; }
// W 12-20 (ORCH: no hitch in battles): an asynchronous copy of the game picture. The frame copies G.out into a buffer of its own and asks
// for the mapping without waiting; gl1_capture_async_get finds it done a frame or more later (instance.ProcessEvents runs the callback)
struct AsyncCap { int ticket = 0, w = 0, h = 0, fw = 0, fh = 0; uint32_t row = 0; wgpu::Buffer buf; int state = 0; bool gone = false; std::vector<uint8_t> px; };  // state 0 waiting 1 done 2 failed; gone: released while waiting
static std::vector<std::unique_ptr<AsyncCap>> g_acaps;
struct AcapWant { int ticket; bool small; int keep; };
static std::vector<AcapWant> g_acap_wants;  // Fable 12-20: one ticket per request (two in a frame shared one: a job never completed)
static int g_acap_next = 1;
// The mapping's callback frees nothing: Dawn still holds the buffer's lock when it calls it, and dropping the last reference there let Dawn
// unlock freed memory (M 12-22, a freed-memory trap on opening the settings). The buffers go here, outside of any callback
static int acap_test(void) {  // TEST FFD_TEST_ACAP: 1 every mapping fails (cancelled), 2 a copy per frame that nobody collects or releases, 4 log at the end, 8 quit with the last ones waiting
    static int t = -1;
    if (t < 0) { const char *e = test_getenv("FFD_TEST_ACAP"); t = e ? atoi(e) : 0; }
    return t;
}
static int g_acap_n[3];  // (test log: copies done, failed, cancelled at the end)
static void acaps_sweep(void) {
    for (size_t i = 0; i < g_acaps.size();) {
        AsyncCap &c = *g_acaps[i];
        if (c.state != 0 && c.buf) { g_acap_n[c.state - 1]++; if (c.state == 1) c.buf.Unmap(); c.buf = nullptr; }
        if (c.state != 0 && c.gone) g_acaps.erase(g_acaps.begin() + (long)i);
        else i++;
    }
}
static void acaps_poll(void) {  // not from a callback
    if (g_acaps.empty()) return;
    if (G.instance) G.instance.ProcessEvents();
    acaps_sweep();
}
extern "C" int gl1_capture_async(void) { g_acap_wants.push_back({g_acap_next, false, -1}); return g_acap_next++; }
// The same made small on the graphics card, SMALL_W x SMALL_H, so that 2 MB come back and not 33 (4K): each dot the mean of those below it, in whole numbers, as
// savedpics.c worked it out before. keep 0 / 1: the frame itself also stays on the card, for gl1_kept_part
enum { SMALL_W = 960, SMALL_H = 540 };
static struct { wgpu::RenderPipeline pipe; wgpu::Buffer size; wgpu::Texture tex, keep[2]; int kw[2], kh[2]; bool used; } g_small;
extern "C" int gl1_capture_async_small(int keep) { g_acap_wants.push_back({g_acap_next, true, keep}); return g_acap_next++; }
extern "C" void gl1_capture_async_full(int ticket, int *w, int *h) { *w = *h = 0; for (auto &c : g_acaps) if (c->ticket == ticket) { *w = c->fw; *h = c->fh; } }  // the size of the frame it is from
static void acap_map(AsyncCap *c);
extern "C" int gl1_kept_part(int which, int x, int y, int w, int h) {  // a part of a kept frame, 0 = not there
    which &= 1;
    if (!G.ready || !g_small.keep[which] || x < 0 || y < 0 || w < 1 || h < 1 || x + w > g_small.kw[which] || y + h > g_small.kh[which]) return 0;
    auto c = std::make_unique<AsyncCap>();
    c->ticket = g_acap_next++; c->w = w; c->h = h; c->fw = g_small.kw[which]; c->fh = g_small.kh[which]; c->row = ((uint32_t)w * 4 + 255) & ~255u;
    wgpu::BufferDescriptor bd{};
    bd.size = (uint64_t)c->row * h;
    bd.usage = wgpu::BufferUsage::MapRead | wgpu::BufferUsage::CopyDst;
    c->buf = G.device.CreateBuffer(&bd);
    wgpu::TexelCopyTextureInfo src{};
    src.texture = g_small.keep[which];
    src.origin = {(uint32_t)x, (uint32_t)y, 0};
    wgpu::TexelCopyBufferInfo dst{};
    dst.buffer = c->buf;
    dst.layout.bytesPerRow = c->row;
    dst.layout.rowsPerImage = (uint32_t)h;
    wgpu::Extent3D ext{(uint32_t)w, (uint32_t)h, 1};
    wgpu::CommandEncoder enc = G.device.CreateCommandEncoder();
    enc.CopyTextureToBuffer(&src, &dst, &ext);
    wgpu::CommandBuffer cb = enc.Finish();
    G.queue.Submit(1, &cb);
    const int t = c->ticket;
    acap_map(c.get());
    g_acaps.push_back(std::move(c));
    return t;
}
extern "C" void gl1_kept_parts_drop(void) { g_small.keep[0] = nullptr; g_small.keep[1] = nullptr; }
static void acap_map(AsyncCap *c) {  // the mapping, without waiting
    c->buf.MapAsync(wgpu::MapMode::Read, 0, (uint64_t)c->row * c->h, wgpu::CallbackMode::AllowProcessEvents,
                    [c](wgpu::MapAsyncStatus st, wgpu::StringView) {
                        if (st != wgpu::MapAsyncStatus::Success) { c->state = 2; return; }
                        const uint8_t *p = (const uint8_t *)c->buf.GetConstMappedRange(0, (size_t)c->row * c->h);
                        c->px.resize((size_t)c->w * c->h * 4);
                        for (int y = 0; y < c->h; y++) memcpy(&c->px[(size_t)y * c->w * 4], p + (size_t)y * c->row, (size_t)c->w * 4);
                        c->state = 1;  // (unmapped and dropped in acaps_sweep)
                    });
    if (acap_test() & 1) c->buf.Unmap();
}
static void small_make() {
    wgpu::TextureDescriptor td{};
    td.size = {SMALL_W, SMALL_H, 1};
    td.format = wgpu::TextureFormat::RGBA8Unorm;
    td.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::CopySrc;
    g_small.tex = G.device.CreateTexture(&td);
    wgpu::BufferDescriptor bd{};
    bd.size = 16;
    bd.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
    g_small.size = G.device.CreateBuffer(&bd);
}
static void small_pass(wgpu::CommandEncoder &enc) {  // G.out -> g_small.tex
    const uint32_t size[4] = {(uint32_t)g_tw, (uint32_t)g_th, SMALL_W, SMALL_H};
    if (!g_small.tex) small_make();
    G.queue.WriteBuffer(g_small.size, 0, size, sizeof size);
    wgpu::BindGroupEntry e[2]{};
    e[0].binding = 0; e[0].textureView = G.out_view;
    e[1].binding = 1; e[1].buffer = g_small.size; e[1].size = sizeof size;
    wgpu::BindGroupDescriptor bd{};
    bd.layout = g_small.pipe.GetBindGroupLayout(0);
    bd.entryCount = 2; bd.entries = e;
    wgpu::RenderPassColorAttachment ca{};
    ca.view = g_small.tex.CreateView();
    ca.loadOp = wgpu::LoadOp::Clear;
    ca.storeOp = wgpu::StoreOp::Store;
    wgpu::RenderPassDescriptor rp{};
    rp.colorAttachmentCount = 1;
    rp.colorAttachments = &ca;
    wgpu::RenderPassEncoder pass = enc.BeginRenderPass(&rp);
    pass.SetPipeline(g_small.pipe);
    pass.SetBindGroup(0, G.device.CreateBindGroup(&bd));
    pass.Draw(3);
    pass.End();
}
static bool small_keep_ready(int k) { return g_small.keep[k] && g_small.kw[k] == g_tw && g_small.kh[k] == g_th; }
static void small_keep_make(int k) {
    wgpu::TextureDescriptor td{};
    td.size = {(uint32_t)g_tw, (uint32_t)g_th, 1};
    td.format = wgpu::TextureFormat::RGBA8Unorm;
    td.usage = wgpu::TextureUsage::CopyDst | wgpu::TextureUsage::CopySrc;
    g_small.keep[k] = G.device.CreateTexture(&td);
    g_small.kw[k] = g_tw; g_small.kh[k] = g_th;
}
extern "C" int gl1_capture_small_prepare(int keep) {
    if (!G.ready) return 0;
    if (!g_small.tex) { small_make(); return 1; }
    if (!g_small.used) {  // (one pass: the first use of a pipeline takes its time)
        g_small.used = true;
        wgpu::CommandEncoder enc = G.device.CreateCommandEncoder();
        small_pass(enc);
        wgpu::CommandBuffer cb = enc.Finish();
        G.queue.Submit(1, &cb);
        return 1;
    }
    for (int k = 0; keep && k < 2; k++) if (!small_keep_ready(k)) { small_keep_make(k); return 1; }
    return 0;
}
extern "C" const uint8_t *gl1_capture_async_get(int ticket, int *w, int *h, int *failed) {
    acaps_poll();
    for (auto &c : g_acaps) if (c->ticket == ticket) {
        if (failed) *failed = c->state == 2;
        if (c->state != 1) return nullptr;
        if (w) *w = c->w;
        if (h) *h = c->h;
        return c->px.data();
    }
    if (failed) *failed = std::none_of(g_acap_wants.begin(), g_acap_wants.end(), [&](const AcapWant &a) { return a.ticket == ticket; });  // unknown (and not the next frame's): gone
    return nullptr;
}
extern "C" void gl1_capture_async_release(int ticket) {
    g_acap_wants.erase(std::remove_if(g_acap_wants.begin(), g_acap_wants.end(), [&](const AcapWant &a) { return a.ticket == ticket; }), g_acap_wants.end());  // released before its frame: no copy
    for (auto &c : g_acaps) if (c->ticket == ticket) c->gone = true;  // one still waiting: its callback holds the pointer, it goes when that has run
    acaps_sweep();
}
extern "C" const uint8_t *gl1_capture(int *w, int *h, int *serial) {
    if (g_cap_ticket) {
        int cw = 0, ch = 0, failed = 0;
        const uint8_t *p = gl1_capture_async_get(g_cap_ticket, &cw, &ch, &failed);
        if (p && cw > 0 && ch > 0) {
            g_cap.assign(p, p + (size_t)cw * ch * 4);
            g_cap_w = cw; g_cap_h = ch; g_cap_serial++;
        }
        if (p || failed) { gl1_capture_async_release(g_cap_ticket); g_cap_ticket = 0; }
    }
    if (w) *w = g_cap_w;
    if (h) *h = g_cap_h;
    if (serial) *serial = g_cap_serial;
    return g_cap.empty() ? nullptr : g_cap.data();
}

// render target size from the window size and the image options
void update_render_size() {
    float rs = 1;
    if (g_post == GL1_POST_SHARP) {  // the game's 640x384 box at one target pixel per game pixel
        float k = std::min(g_tw / 640.0f, g_th / 384.0f);
        if (k > 1) rs = 1 / k;
    } else if (g_ss > 1) {
        rs = (float)g_ss;
        rs = std::min(rs, (float)std::min(8192, g_max_tex) / std::max(g_tw, g_th));  // the device's texture size limit, 8192 at most
        if (rs < 1) rs = 1;
    }
    g_rs = rs;
    g_rw = std::max(1, (int)std::lround(g_tw * (double)rs));
    g_rh = std::max(1, (int)std::lround(g_th * (double)rs));
}

}  // namespace

// ================================================================== GL entry points
extern "C" {

void gl1_enable(GLenum1 cap, int on) {
    switch (cap) {
    case GL_TEXTURE_2D: S.enabled_tex2d = on; break;
    case GL_BLEND: S.blend = on; break;
    case GL_DEPTH_TEST: S.depth_test = on; break;
    case GL_ALPHA_TEST: S.alpha_test = on; break;
    case GL_FOG: S.fog = on; break;
    case GL_SCISSOR_TEST: S.scissor_test = on; break;
    case GL_CULL_FACE: S.cull = on; break;
    default: break;  // lighting etc.: the game turns them off every frame
    }
}
void gl1_client_state(GLenum1 a, int on) {
    switch (a) {
    case GL_VERTEX_ARRAY: S.vtx.on = on; break;
    case GL_COLOR_ARRAY: S.col.on = on; break;
    case GL_TEXTURE_COORD_ARRAY: S.tc.on = on; break;
    case GL_NORMAL_ARRAY: S.nrm.on = on; break;
    }
}
void gl1_vertex_pointer(int size, GLenum1 type, int stride, const void *p) { S.vtx.size = size; S.vtx.type = type; S.vtx.stride = stride; S.vtx.ptr = (const uint8_t *)p; }
void gl1_color_pointer(int size, GLenum1 type, int stride, const void *p) { S.col.size = size; S.col.type = type; S.col.stride = stride; S.col.ptr = (const uint8_t *)p; }
void gl1_texcoord_pointer(int size, GLenum1 type, int stride, const void *p) { S.tc.size = size; S.tc.type = type; S.tc.stride = stride; S.tc.ptr = (const uint8_t *)p; }
void gl1_normal_pointer(GLenum1 type, int stride, const void *p) { S.nrm.size = 3; S.nrm.type = type; S.nrm.stride = stride; S.nrm.ptr = (const uint8_t *)p; }
void gl1_color4f(float r, float g, float b, float a) { S.color[0] = r; S.color[1] = g; S.color[2] = b; S.color[3] = a; }
void gl1_matrix_mode(GLenum1 m) { S.matrix_mode = m; }
void gl1_load_identity(void) { cur_matrix() = identity(); }
void gl1_load_matrixf(const float *m) { memcpy(cur_matrix().m, m, 64); }
void gl1_translatef(float x, float y, float z) {
    Mat4 t = identity();
    t.m[12] = x; t.m[13] = y; t.m[14] = z;
    cur_matrix() = mul(cur_matrix(), t);
}
void gl1_push_matrix(void) {
    MatStack &s = cur_stack();
    if (s.top + 1 < 32) { s.st[s.top + 1] = s.st[s.top]; s.top++; }
}
void gl1_pop_matrix(void) {
    MatStack &s = cur_stack();
    if (s.top > 0) s.top--;
}
void gl1_viewport(int x, int y, int w, int h) { S.vp = {x, y, w, h}; }
void gl1_scissor(int x, int y, int w, int h) { S.sc_x = x; S.sc_y = y; S.sc_w = w; S.sc_h = h; }
void gl1_clear_color(float r, float g, float b, float a) { S.clear_color[0] = r; S.clear_color[1] = g; S.clear_color[2] = b; S.clear_color[3] = a; }

void gl1_clear(uint32_t mask) {
    // A clear is a full-target quad (scissor box applies, the viewport doesn't), depth always/written.
    bool cbit = mask & GL_COLOR_BUFFER_BIT, dbit = mask & GL_DEPTH_BUFFER_BIT;
    if (!cbit && !dbit) return;
    uint32_t start = (uint32_t)g_verts.size();
    static const float q[6][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, -1}, {1, 1}, {-1, 1}};
    for (auto &c : q) {
        Vtx v{};
        v.pos[0] = c[0]; v.pos[1] = c[1]; v.pos[2] = 1.0f; v.pos[3] = 1;  // depth clear value 1
        memcpy(v.col, S.clear_color, sizeof v.col);
        v.fog = 1;
        g_verts.push_back(v);
    }
    DrawCmd d{};
    d.key.blend_on = 0;
    d.key.topo = 0;
    d.key.depth_cmp = 7;
    d.key.depth_write = dbit;
    d.key.color_write = cbit;
    d.tex = ~0u;
    Uniforms u{};
    u.alpha_func = 7;
    g_unis.push_back(u);
    d.uniform = (uint32_t)g_unis.size() - 1;
    d.first = start;
    d.count = 6;
    current_scissor(d.sx, d.sy, d.sw, d.sh, false);
    if (d.sw <= 0 || d.sh <= 0) { g_verts.resize(start); return; }
    g_draws.push_back(d);
}

void gl1_blend_func(GLenum1 s, GLenum1 d) { S.blend_src = s; S.blend_dst = d; }
void gl1_alpha_func(GLenum1 f, float r) { S.alpha_func = f; S.alpha_ref = std::clamp(r, 0.0f, 1.0f); }
void gl1_depth_func(GLenum1 f) { S.depth_func = f; }
void gl1_depth_mask(int on) { S.depth_mask = on != 0; }
void gl1_fogf(GLenum1 p, float v) {
    switch (p) {
    case GL_FOG_MODE: S.fog_mode = (uint32_t)v; break;
    case GL_FOG_DENSITY: S.fog_density = v; break;
    case GL_FOG_START: S.fog_start = v; break;
    case GL_FOG_END: S.fog_end = v; break;
    }
}
void gl1_fogfv(GLenum1 p, const float *v) {
    if (p == GL_FOG_COLOR) memcpy(S.fog_color, v, 16);
    else gl1_fogf(p, v[0]);
}
void gl1_tex_envi(GLenum1 target, GLenum1 p, int v) {
    if (target == GL_TEXTURE_ENV && p == GL_TEXTURE_ENV_MODE) S.env_mode = (uint32_t)v;
}
void gl1_tex_envfv(GLenum1 target, GLenum1 p, const float *v) {
    if (target == GL_TEXTURE_ENV && p == GL_TEXTURE_ENV_COLOR) memcpy(S.env_color, v, 16);
    else if (target == GL_TEXTURE_ENV && p == GL_TEXTURE_ENV_MODE) S.env_mode = (uint32_t)v[0];
}
static void drop_alt(uint32_t name);
void gl1_gen_textures(int n, uint32_t *out) {
    for (int i = 0; i < n; i++) {
        while (g_tex.count(S.next_name)) S.next_name++;
        out[i] = S.next_name++;
    }
}
void gl1_delete_textures(int n, const uint32_t *names) {
    for (int i = 0; i < n; i++) {
        if (names[i] == 0) continue;
        drop_alt(names[i]);
        if (auto it = g_tex.find(names[i]); it != g_tex.end()) shelf_put(it->second);
        g_tex.erase(names[i]);
        if (S.bound == names[i]) S.bound = 0;
    }
}
int gl1_is_texture(uint32_t name) { return name != 0 && g_tex.count(name) != 0; }
void gl1_bind_texture(GLenum1, uint32_t name) {
    S.bound = name;
    g_tex[name];  // binding creates the object
}
void gl1_tex_parameteri(GLenum1, GLenum1 p, int v) {
    Tex &t = g_tex[S.bound];
    switch (p) {
    case GL_TEXTURE_MIN_FILTER: t.min_f = (uint32_t)v; break;
    case GL_TEXTURE_MAG_FILTER: t.mag_f = (uint32_t)v; break;
    case GL_TEXTURE_WRAP_S: t.wrap_s = (uint32_t)v; break;
    case GL_TEXTURE_WRAP_T: t.wrap_t = (uint32_t)v; break;
    default: return;
    }
    t.bg = nullptr;
}
// The game sends its whole sheet of letters again whenever a letter shows for the first time: at 4K some 10 ms (M 12-29). It is compared with the one sent last, and
// only the part of the changed rows that is new goes to the graphics card, into the same texture as a whole one would. false = not such a sheet, or the first time:
// all of it. FFD_LETTER_LOG=1: a line for each
static bool letters_again(Tex &t, int w, int h, const uint8_t *px) {
    const size_t row = ((size_t)w + 3) & ~(size_t)3;  // (GL_UNPACK_ALIGNMENT 4)
    if (t.letters.size() != (size_t)w * h || t.w != (uint32_t)w || t.h != (uint32_t)h || t.gw != t.w || t.gh != t.h || !t.tex || !G.ready || t.host || t.pack || t.map_sheet || t.alt) return false;
    std::vector<uint8_t> part;
    int writes = 0;
    size_t sent = 0;
    for (int y = 0; y < h;) {
        if (!memcmp(&t.letters[(size_t)y * w], px + row * y, (size_t)w)) { y++; continue; }
        const int y0 = y;
        int x0 = w, x1 = 0;
        for (int same = 0; y < h && same < 8; y++) {  // (rows that are the same between two that are not: one piece)
            const uint8_t *a = &t.letters[(size_t)y * w], *b = px + row * y;
            if (!memcmp(a, b, (size_t)w)) { same++; continue; }
            same = 0;
            int l = 0, r = w;
            while (a[l] == b[l]) l++;
            while (a[r - 1] == b[r - 1]) r--;
            x0 = std::min(x0, l); x1 = std::max(x1, r);
        }
        const int pw = x1 - x0, ph = y - y0;
        part.resize((size_t)pw * ph * 4);
        for (int j = 0; j < ph; j++) {
            letters_rgba(px + row * (y0 + j) + x0, pw, &part[(size_t)j * pw * 4]);
            memcpy(&t.letters[(size_t)(y0 + j) * w + x0], px + row * (y0 + j) + x0, (size_t)pw);
        }
        wgpu::TexelCopyTextureInfo dst{};
        dst.texture = t.tex;
        dst.origin = {(uint32_t)x0, (uint32_t)y0, 0};
        wgpu::TexelCopyBufferLayout lay{};
        lay.bytesPerRow = (uint32_t)pw * 4;
        lay.rowsPerImage = (uint32_t)ph;
        wgpu::Extent3D ext{(uint32_t)pw, (uint32_t)ph, 1};
        G.queue.WriteTexture(&dst, part.data(), part.size(), &lay, &ext);
        writes++; sent += (size_t)pw * ph;
    }
    t.top_avg = 0;  // (upload's: white, or nothing in the first rows)
    for (size_t i = 0; i < (size_t)w * std::min(h, 4) && !t.top_avg; i++) if (t.letters[i]) t.top_avg = 0xffffffffu;
    static const bool lg = getenv("FFD_LETTER_LOG") != nullptr;
    if (lg) log_msg("letters: sheet %dx%d frame %d, %d parts, %zu dots\n", w, h, g_frame_no, writes, sent);
    return true;
}
void gl1_tex_image_2d(GLenum1, int level, int, int w, int h, GLenum1 fmt, GLenum1 type, const void *px) {
    if (level != 0 || w <= 0 || h <= 0) return;  // the game uploads level 0 only
    static const bool all = getenv("FFD_TEXDUMP") != nullptr || test_getenv("FFD_LETTERS_ALL") != nullptr;  // TEST: as before, all of it each time
    const bool letters = fmt == GL_ALPHA && type == GL_UNSIGNED_BYTE && px && (size_t)w * h >= 256 * 256 && !g_host_upload && !all;
    if (letters && letters_again(g_tex[S.bound], w, h, (const uint8_t *)px)) return;
    std::vector<uint8_t> rgba;
    if (!to_rgba(fmt, type, w, h, (const uint8_t *)px, rgba)) {
        log_msg("glTexImage2D: unhandled format %#x type %#x\n", fmt, type);
        return;
    }
    uint32_t base = type == GL_UNSIGNED_BYTE ? fmt : type == GL_UNSIGNED_SHORT_5_6_5 ? GL_RGB : GL_RGBA;
    g_tex[S.bound].map_sheet = false;  // a plain upload into a name that was a map sheet
    g_tex[S.bound].pack = false;
    drop_alt(S.bound);
    Tex &t = g_tex[S.bound];
    upload(t, S.bound, w, h, base, rgba.data());
    if (!letters) return;
    const size_t row = ((size_t)w + 3) & ~(size_t)3;
    t.letters.resize((size_t)w * h);
    for (int y = 0; y < h; y++) memcpy(&t.letters[(size_t)y * w], (const uint8_t *)px + row * y, (size_t)w);
}
void gl1_compressed_tex_image_2d(GLenum1, int level, GLenum1 ifmt, int w, int h, int size, const void *data) {
    if (level != 0 || w <= 0 || h <= 0 || !data) return;
    if (ifmt != GL_PALETTE8_RGBA8_OES) { log_msg("glCompressedTexImage2D: unhandled format %#x\n", ifmt); return; }
    if (size < 1024 + w * h) { log_msg("glCompressedTexImage2D: short data (%d for %dx%d)\n", size, w, h); return; }
    const uint8_t *pal = (const uint8_t *)data, *idx = pal + 1024;
    drop_alt(S.bound);
    if (!shelf_off() && G.ready) {
        shelf_look(pal, 1024 + (size_t)w * h, g_shelf_src);
        g_shelf_src[0] ^= g_next_map ? 0x6d61702073686565ull : 0x70616c6574746564ull;  // (never the key of a picture that came as RGBA)
        if (!g_upscale && shelf_take(g_tex[S.bound], g_shelf_src, (uint32_t)w, (uint32_t)h, true)) { g_shelf_src[0] = g_shelf_src[1] = 0; return; }
    }
    std::vector<uint8_t> rgba((size_t)w * h * 4);
    for (size_t i = 0; i < (size_t)w * h; i++) memcpy(&rgba[4 * i], pal + 4 * idx[i], 4);
    g_tex[S.bound].map_sheet = g_next_map;  // before the upload: the upscaler picks the per-cell mode from it
    g_tex[S.bound].pack = false;
    upload(g_tex[S.bound], S.bound, w, h, GL_RGBA, rgba.data());
    g_shelf_src[0] = g_shelf_src[1] = 0;
    if (g_next_map && getenv("FFD_MAPSEAM_LOG")) fprintf(stderr, "mapseam: map sheet tagged: tex %u %dx%d\n", S.bound, w, h);
}
void gl1_mark_next_upload_map(int on) { g_next_map = on != 0; }
static void drop_alt(uint32_t name) {  // a texture re-uploaded or deleted: its pack version goes too
    auto it = g_tex.find(name);
    if (it == g_tex.end() || !it->second.alt) return;
    for (uint32_t a : {it->second.alt | kHandBit, it->second.alt})
        if (auto p = g_tex.find(a); p != g_tex.end()) { shelf_put(p->second); g_tex.erase(p); }
    it->second.alt = 0;
}
int gl1_tex_pack_active(uint32_t name) {
    auto it = g_tex.find(name);
    return it != g_tex.end() && it->second.alt && g_tex.count(it->second.alt) && pixpack_use(it->second.pack_kind, it->second.pack_auto);
}
int gl1_tex_pack_layout(uint32_t name, int *iw, int *ih) {
    auto it = g_tex.find(name);
    if (it == g_tex.end() || !it->second.alt) return 0;
    if (iw) *iw = it->second.pack_iw;
    if (ih) *ih = it->second.pack_ih;
    return it->second.pack_layout;
}
void gl1_tex_pack_alt(int w, int h, const uint8_t *rgba, int kind, int is_auto) { gl1_tex_pack_alt_for(S.bound, w, h, rgba, kind, is_auto); }  // the bound texture's
uint32_t gl1_bound_texture(void) { return S.bound; }
void gl1_tex_drop_alt(uint32_t name) { drop_alt(name); }
int gl1_tex_has_alt(uint32_t name) { auto it = g_tex.find(name); return it == g_tex.end() || (it->second.alt && g_tex.count(it->second.alt)); }  // gone: nothing to add
void gl1_tex_pack_alt_for(uint32_t name, int w, int h, const uint8_t *rgba, int kind, int is_auto) {  // Pixel mode: a texture's pack version
    if (w <= 0 || h <= 0 || !rgba || name >= kHandBit || !g_tex.count(name)) return;
    uint32_t an = 0x40000000u | name;  // names glGenTextures never reaches (the overlays sit at 0xfffffff0 and up)
    drop_alt(name);
    Tex &o = g_tex[name];
    Tex &a = g_tex[an];
    a = Tex{};
    a.min_f = o.min_f; a.mag_f = o.mag_f; a.wrap_s = o.wrap_s; a.wrap_t = o.wrap_t;
    a.map_sheet = o.map_sheet;
    a.pack = true;
    upload(a, an, w, h, GL_RGBA, rgba);
    if (uint8_t *even = pixpack_even_hand(w, h, rgba, kind)) {  // issue #25: the UI sheet at 2x with the hand's pixels all alike; record() uses it for the hand only
        Tex &b = g_tex[an | kHandBit];
        const Tex &o1 = g_tex[name];
        b = Tex{};
        b.min_f = o1.min_f; b.mag_f = o1.mag_f; b.wrap_s = o1.wrap_s; b.wrap_t = o1.wrap_t;
        b.pack = true;
        upload(b, an | kHandBit, w * 2, h * 2, GL_RGBA, even);
        free(even);
        g_tex[an].hand = true;
    }
    Tex &o2 = g_tex[name];  // upload may have rehashed the map
    { int biw = 0, bih = 0; o2.pack_layout = (uint8_t)pixpack_bg_layout(&biw, &bih); o2.pack_iw = (uint16_t)biw; o2.pack_ih = (uint16_t)bih; }  // (of the take that made rgba)
    o2.alt = an; o2.pack_kind = (uint8_t)kind; o2.pack_auto = (uint8_t)(is_auto < 0 ? 0 : is_auto > 2 ? 2 : is_auto);  // 2 = custom art (pixpack_use)
}
void gl1_draw_arrays(GLenum1 mode, int first, int count) { record(mode, count, nullptr, nullptr, nullptr, first); }
void gl1_draw_elements(GLenum1 mode, int count, GLenum1 type, const void *ind) {
    if (!ind) return;
    if (type == GL_UNSIGNED_SHORT) record(mode, count, nullptr, (const uint16_t *)ind, nullptr, 0);
    else if (type == GL_UNSIGNED_BYTE) record(mode, count, nullptr, nullptr, (const uint8_t *)ind, 0);
    else if (type == GL_UNSIGNED_INT) record(mode, count, (const uint32_t *)ind, nullptr, nullptr, 0);
}
void gl1_line_width(float) {}
void gl1_host_quad(uint32_t tex, float x, float y, float w, float h, float r, float g, float b, float a) { gl1_host_quad_uv(tex, x, y, w, h, 0, 0, 1, 1, r, g, b, a); }
void gl1_host_quad_uv(uint32_t tex, float x, float y, float w, float h, float u0, float v0, float u1, float v1, float r, float g, float b, float a) {
    const State saved = S;
    const float pos[8] = {x, y, x + w, y, x, y + h, x + w, y + h};
    const float uv[8] = {u0, v0, u1, v0, u0, v1, u1, v1};
    S.vtx = {2, GL_FLOAT, 0, (const uint8_t *)pos, true};
    S.tc = {2, GL_FLOAT, 0, (const uint8_t *)uv, true};
    S.col.on = false; S.nrm.on = false;
    S.bound = tex; S.enabled_tex2d = 1;
    S.blend = 1; S.blend_src = GL_SRC_ALPHA; S.blend_dst = GL_ONE_MINUS_SRC_ALPHA;
    S.alpha_test = 0; S.depth_test = 0; S.fog = 0; S.env_mode = GL_MODULATE;
    S.color[0] = r; S.color[1] = g; S.color[2] = b; S.color[3] = a;
    gl1_matrix_mode(GL_TEXTURE); gl1_load_identity();
    record(GL_TRIANGLE_STRIP, 4, nullptr, nullptr, nullptr, 0);
    S = saved;
}

// ================================================================== host side
int gl1_last_frame_draws(void) { return g_last_draws; }

static void overlay_mark(void) {
    if (g_game_draws == SIZE_MAX) g_game_draws = g_draws.size();
}

static void overlay_upload(const uint8_t *rgba, int w, int h, uint32_t kName) {  // (S is the caller's: saved and put back there)
    gl1_bind_texture(GL_TEXTURE_2D, kName);
    gl1_tex_parameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    gl1_tex_parameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    gl1_tex_parameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl1_tex_parameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    g_host_upload = true;  // known before the upload: host images are never upscaled
    {   // straight to upload(): gl1_tex_image_2d would first make a copy of it all, 33 MB for a page at 4K
        drop_alt(kName);
        Tex &t = g_tex[kName];
        t.map_sheet = t.pack = false;
        upload(t, kName, w, h, GL_RGBA, rgba);
    }
    g_host_upload = false;
}
static void overlay_quad(uint32_t kName, float x, float y, float w, float h, float u0, float v0, float u1, float v1, float alpha) {
    State saved = S;
    S = State{};
    S.next_name = saved.next_name;
    gl1_bind_texture(GL_TEXTURE_2D, kName);
    if (!g_tex[kName].host) { g_tex[kName].host = true; g_tex[kName].bg = nullptr; }
    S.enabled_tex2d = 1;
    S.blend = 1;
    S.blend_src = GL_SRC_ALPHA;
    S.blend_dst = GL_ONE_MINUS_SRC_ALPHA;
    S.env_mode = alpha < 1 ? GL_MODULATE : GL_REPLACE;
    S.color[0] = S.color[1] = S.color[2] = 1; S.color[3] = alpha;
    S.vp = {0, 0, g_tw, g_th};
    Mat4 ortho{};  // target pixels, top-left origin -> clip
    ortho.m[0] = 2.0f / g_tw; ortho.m[5] = -2.0f / g_th; ortho.m[10] = 1; ortho.m[15] = 1;
    ortho.m[12] = -1; ortho.m[13] = 1;
    S.proj.cur() = ortho;
    float xy[8] = {x, y, x + w, y, x, y + h, x + w, y + h};
    float uv[8] = {u0, v0, u1, v0, u0, v1, u1, v1};
    S.vtx = {2, GL_FLOAT, 0, (const uint8_t *)xy, true};
    S.tc = {2, GL_FLOAT, 0, (const uint8_t *)uv, true};
    record(GL_TRIANGLE_STRIP, 4, nullptr, nullptr, nullptr, 0);
    S = saved;
}
/* Parts of kept pictures go to the graphics card through buffers of our own that are used again and again. queue.WriteTexture makes a new buffer, and clears it first,
 * for whatever does not fit its 4 MB; at 4K that was half of the sending. The copies are recorded at the head of the frame (up_record), so they come before its draws */
static void (*g_rows)(int n, int run, void (*fn)(void *, int, int), void *user);  // par_rows, when the program has it (without a window there is no SDL)
void gl1_rows(void (*par)(int, int, void (*)(void *, int, int), void *)) { g_rows = par; }
struct UpBuf { wgpu::Buffer b; uint8_t *p = nullptr; uint64_t used = 0; bool sent = false; };  // p: mapped, there is room
struct UpCopy { std::shared_ptr<UpBuf> b; uint64_t at; uint32_t row; wgpu::Texture tex; uint32_t x, y, w, h; };
static struct { std::vector<std::shared_ptr<UpBuf>> bufs; std::vector<UpCopy> copies; int idle = 0; } g_up;
static constexpr uint64_t kUpSize = 4u << 20;
static constexpr size_t kUpMost = 8;
static std::shared_ptr<UpBuf> up_room(uint64_t least) {
    for (int turn = 0; turn < 2; turn++) {
        for (auto &b : g_up.bufs) if (b->p && !b->sent && kUpSize - b->used >= least) return b;
        if (!turn) G.instance.ProcessEvents();  // (those the card is done with come back in here)
    }
    if (g_up.bufs.size() >= kUpMost || least > kUpSize) return nullptr;
    wgpu::BufferDescriptor bd{};
    bd.size = kUpSize;
    bd.usage = wgpu::BufferUsage::MapWrite | wgpu::BufferUsage::CopySrc;
    bd.mappedAtCreation = true;
    auto b = std::make_shared<UpBuf>();
    b->b = G.device.CreateBuffer(&bd);
    b->p = b->b ? (uint8_t *)b->b.GetMappedRange(0, kUpSize) : nullptr;
    if (!b->p) return nullptr;
    g_up.bufs.push_back(b);
    return b;
}
static void up_record(wgpu::CommandEncoder &enc) {
    for (auto &b : g_up.bufs) if (b->used && !b->sent) { b->b.Unmap(); b->p = nullptr; }
    for (const UpCopy &c : g_up.copies) {
        wgpu::TexelCopyBufferInfo src{};
        src.buffer = c.b->b;
        src.layout.offset = c.at; src.layout.bytesPerRow = c.row; src.layout.rowsPerImage = c.h;
        wgpu::TexelCopyTextureInfo dst{};
        dst.texture = c.tex;
        dst.origin = {c.x, c.y, 0};
        wgpu::Extent3D ext{c.w, c.h, 1};
        enc.CopyBufferToTexture(&src, &dst, &ext);
    }
    g_up.copies.clear();
}
static void up_sent() {  // after the submit: asks for the buffers back
    int busy = 0;
    for (auto &b : g_up.bufs) {
        if (b->used && !b->sent) {
            b->sent = true;
            b->b.MapAsync(wgpu::MapMode::Write, 0, kUpSize, wgpu::CallbackMode::AllowProcessEvents, [b](wgpu::MapAsyncStatus st, wgpu::StringView) {
                if (st == wgpu::MapAsyncStatus::Success) { b->p = (uint8_t *)b->b.GetMappedRange(0, kUpSize); b->used = 0; b->sent = false; }
            });
        }
        busy += b->sent;
    }
    g_up.idle = busy ? 0 : g_up.idle + 1;
    if (busy) G.instance.ProcessEvents();
    if (g_up.idle > 600) { g_up.bufs.clear(); g_up.idle = 0; }  // ten quiet seconds: their memory goes back
}
static void up_flush() {  // now, not with the frame
    if (g_up.copies.empty()) return;
    wgpu::CommandEncoder enc = G.device.CreateCommandEncoder();
    up_record(enc);
    wgpu::CommandBuffer cb = enc.Finish();
    G.queue.Submit(1, &cb);
    up_sent();
}
static size_t g_sent;  // the dots of overlay pictures sent to the graphics card in this frame (sent_frame_end)
static void overlay_put(const uint8_t *rgba, int w, int h, uint32_t kName) {
    g_sent += (size_t)w * (size_t)h;
    State saved = S;
    S = State{};
    S.next_name = saved.next_name;
    if (auto it = g_tex.find(kName); it != g_tex.end()) for (const UpCopy &c : g_up.copies) if (c.tex.Get() == it->second.tex.Get()) { up_flush(); break; }  // (what was sent before stays the earlier one)
    overlay_upload(rgba, w, h, kName);
    S = saved;
}
static float g_ov_fade = 1;
void gl1_overlay_fade(float alpha) { g_ov_fade = alpha; }
static void overlay_rgba_named(const uint8_t *rgba, int w, int h, int x, int y, uint32_t kName, bool upload) {
    if (upload) overlay_put(rgba, w, h, kName);
    if (g_ov_fade > 0) overlay_quad(kName, (float)x, (float)y, (float)w, (float)h, 0, 0, 1, 1, g_ov_fade);
}
static uint32_t layer_name(int slot) { return 0xfffffd00u - (uint32_t)slot % GL1_LAYERS; }  // below the kept overlays' names
int gl1_overlay_layer_has(int slot, int w, int h) { auto it = g_tex.find(layer_name(slot)); return it != g_tex.end() && it->second.tex && (int)it->second.w == w && (int)it->second.h == h; }
void gl1_overlay_layer_put(int slot, const uint8_t *rgba, int w, int h) { if (w > 0 && h > 0 && rgba) overlay_put(rgba, w, h, layer_name(slot)); }
void gl1_overlay_layer_draw(int slot, float x, float y, float w, float h, float u0, float v0, float u1, float v1, float alpha) {
    if (w <= 0 || h <= 0 || alpha <= 0) return;
    overlay_mark();
    overlay_quad(layer_name(slot), x, y, w, h, u0, v0, u1, v1, alpha);
}
void gl1_overlay_rgba(const uint8_t *rgba, int w, int h, int x, int y) {
    if (w <= 0 || h <= 0) return;
    overlay_mark();
    // names gl1_gen_textures never reaches; 256 images per frame (the upload is by name, a reused name would overwrite an earlier image)
    overlay_rgba_named(rgba, w, h, x, y, 0xfffffff0u - (uint32_t)(g_overlay_n++ & 255), true);
}
// W 12-20 (M's RP5 pass: the touch menu re-uploaded 8 MB a frame): an overlay kept under its own name (slot 0..31); upload = 0 draws the
// texture uploaded last time for this slot (same size), without sending the pixels again
void gl1_overlay_rgba_keep(const uint8_t *rgba, int w, int h, int x, int y, int slot, int upload) {
    if (w <= 0 || h <= 0 || slot < 0 || slot > 31) return;
    overlay_mark();
    const uint32_t kName = 0xfffffe00u - (uint32_t)slot;  // below the per-frame names (0xfffffef1 ..)
    auto it = g_tex.find(kName);
    if (it == g_tex.end() || (int)it->second.w != w || (int)it->second.h != h) upload = 1;
    overlay_rgba_named(rgba, w, h, x, y, kName, upload != 0);
}

static int part_put(uint32_t kName, const uint8_t *rgba, int w, int h, int x0, int y0, int x1, int y1) {
    x0 = std::max(x0, 0); y0 = std::max(y0, 0); x1 = std::min(x1, w); y1 = std::min(y1, h);
    auto it = g_tex.find(kName);
    if (it == g_tex.end() || !it->second.tex || (int)it->second.w != w || (int)it->second.h != h || (int)it->second.gw != w || (int)it->second.gh != h) return 0;
    if (x0 >= x1 || y0 >= y1) return 1;
    Tex &t = it->second;
    if (!t.src.empty()) t.src.clear();  // (it would be the picture before)
    g_sent += (size_t)(x1 - x0) * (size_t)(y1 - y0);
    if (!G.ready) return 1;
    const uint32_t line = (uint32_t)(x1 - x0) * 4, row = (line + 255) & ~255u;
    for (int y = y0; y < y1;) {
        auto b = up_room((uint64_t)row * (uint64_t)std::min(y1 - y, 16));
        if (!b) {  // all are on their way: the ordinary way, after what is noted already
            up_flush();
            wgpu::TexelCopyTextureInfo dst{};
            dst.texture = t.tex;
            dst.origin = {(uint32_t)x0, (uint32_t)y, 0};
            wgpu::TexelCopyBufferLayout lay{};
            lay.bytesPerRow = (uint32_t)w * 4;
            lay.rowsPerImage = (uint32_t)(y1 - y);
            wgpu::Extent3D ext{(uint32_t)(x1 - x0), (uint32_t)(y1 - y), 1};
            G.queue.WriteTexture(&dst, rgba + ((size_t)y * (size_t)w + (size_t)x0) * 4, ((size_t)(y1 - y - 1) * (size_t)w + (size_t)(x1 - x0)) * 4, &lay, &ext);
            break;
        }
        const int n = (int)std::min((uint64_t)(y1 - y), (kUpSize - b->used) / row);
        struct Lines { uint8_t *to; const uint8_t *from; size_t row, step, line; } q{b->p + b->used, rgba + ((size_t)y * (size_t)w + (size_t)x0) * 4, row, (size_t)w * 4, line};
        const auto copy = [](void *u, int i, int past) { const auto &c = *(const Lines *)u; for (; i < past; i++) memcpy(c.to + (size_t)i * c.row, c.from + (size_t)i * c.step, c.line); };
        if (!g_rows || (uint64_t)row * (uint64_t)n < 500000) copy(&q, 0, n); else g_rows(n, std::max(16, 200000 / (int)row), copy, &q);
        g_up.copies.push_back({b, b->used, row, t.tex, (uint32_t)x0, (uint32_t)y, (uint32_t)(x1 - x0), (uint32_t)n});
        b->used += (uint64_t)row * (uint64_t)n;
        y += n;
    }
    return 1;
}
int gl1_overlay_rgba_part(const uint8_t *rgba, int w, int h, int slot, int x0, int y0, int x1, int y1) { return slot < 0 || slot > 31 ? 0 : part_put(0xfffffe00u - (uint32_t)slot, rgba, w, h, x0, y0, x1, y1); }
int gl1_overlay_layer_part(int slot, const uint8_t *rgba, int w, int h, int x0, int y0, int x1, int y1) { return part_put(layer_name(slot), rgba, w, h, x0, y0, x1, y1); }
void gl1_overlay_fill(int x, int y, int w, int h, float r, float g, float b, float a) {
    if (w <= 0 || h <= 0) return;
    overlay_mark();
    State saved = S;
    S = State{};
    S.next_name = saved.next_name;
    S.blend = 1;
    S.blend_src = GL_SRC_ALPHA;
    S.blend_dst = GL_ONE_MINUS_SRC_ALPHA;
    S.color[0] = r; S.color[1] = g; S.color[2] = b; S.color[3] = a;
    S.vp = {0, 0, g_tw, g_th};
    Mat4 ortho{};
    ortho.m[0] = 2.0f / g_tw; ortho.m[5] = -2.0f / g_th; ortho.m[10] = 1; ortho.m[15] = 1;
    ortho.m[12] = -1; ortho.m[13] = 1;
    S.proj.cur() = ortho;
    float xy[8] = {(float)x, (float)y, (float)(x + w), (float)y, (float)x, (float)(y + h), (float)(x + w), (float)(y + h)};
    S.vtx = {2, GL_FLOAT, 0, (const uint8_t *)xy, true};
    record(GL_TRIANGLE_STRIP, 4, nullptr, nullptr, nullptr, 0);
    S = saved;
}

int gl1_replay_last_frame(void) {
    if (!g_draws.empty() || g_snap_draws.empty()) return -1;
    g_verts = g_snap_verts;
    g_unis = g_snap_unis;
    g_draws = g_snap_draws;
    if (g_snap_w > 0 && (g_snap_w != g_rw || g_snap_h != g_rh))  // resized since: positions are clip space, scissors pixels
        for (DrawCmd &d : g_draws) {
            if (d.lw > 0) continue;  // a layer target's own scissor
            int x1 = (d.sx + d.sw) * g_rw / g_snap_w, y1 = (d.sy + d.sh) * g_rh / g_snap_h;
            d.sx = d.sx * g_rw / g_snap_w; d.sy = d.sy * g_rh / g_snap_h;
            d.sw = std::max(x1 - d.sx, 1); d.sh = std::max(y1 - d.sy, 1);
        }
    g_replaying = true;
    return 0;
}

/* W 12-20 (owner: the battle art rows' preview outside a battle): a battle frame kept with its textures (both the 1.2.0 one and the Pixel
 * mode one of each draw), replayed later with each draw's texture chosen again by the current settings (pixpack_use), so a Monsters /
 * Party / Effects / Backgrounds change shows on the last battle. The kept textures are copies of the handles: they outlive the battle */
struct KeptDraw { DrawCmd d; uint32_t alt; uint8_t kind, aut; };
struct KeptFrame {
    std::vector<Vtx> verts; std::vector<Uniforms> unis; std::vector<KeptDraw> draws;
    std::unordered_map<uint32_t, Tex> tex;     // the kept textures by name
    int w = 0, h = 0;
};
/* two frames of the same battle moment: [0] the background in the pixel art, [1] in the 1.2.0 art. The background's layout depends on
 * its art (enhance.c pixel_btlbg), so its draws stay as kept and the frame is chosen by the Battle backgrounds setting; every other
 * draw picks its art again */
static struct {
    int want = -1;
    bool swapped = false;
    KeptFrame f[2];
    std::unordered_map<uint32_t, Tex> saved;   // during a replay: the game's own textures under those names
    std::vector<uint32_t> absent;              // ... and the names it did not have
} g_kept;
extern "C" void gl1_keep_next(int slot) { g_kept.want = slot & 1; }
extern "C" int gl1_kept(int slot) { return !g_kept.f[slot & 1].draws.empty(); }
static void kept_take(size_t n_game) {  // in gl1_gpu_end_frame, while the frame's lists are intact
    KeptFrame &F = g_kept.f[g_kept.want];
    g_kept.want = -1;
    F.verts = g_verts; F.unis = g_unis; F.draws.clear(); F.tex.clear();
    auto keep = [&](uint32_t id) { if (id == ~0u || id >= 0xF0000000u || F.tex.count(id)) return; auto it = g_tex.find(id); if (it != g_tex.end()) F.tex[id] = it->second; };
    for (size_t i = 0; i < n_game && i < g_draws.size(); i++) {
        KeptDraw k{g_draws[i], 0, 0, 0};
        auto it = k.d.base != ~0u ? g_tex.find(k.d.base) : g_tex.end();
        if (it != g_tex.end() && it->second.alt) { k.alt = it->second.alt; k.kind = it->second.pack_kind; k.aut = it->second.pack_auto; if (k.d.tex == (k.alt | kHandBit)) k.alt = k.d.tex; }
        keep(k.d.tex); keep(k.d.base); keep(k.alt);
        F.draws.push_back(k);
    }
    F.w = g_rw; F.h = g_rh;
    log_msg("kept frame: %zu draws, %zu textures\n", F.draws.size(), F.tex.size());
}
static void kept_restore(void) {  // after the replayed frame: the game's own textures back under their names
    if (!g_kept.swapped) return;
    for (auto &kv : g_kept.saved) g_tex[kv.first] = kv.second;
    for (uint32_t id : g_kept.absent) g_tex.erase(id);
    g_kept.saved.clear(); g_kept.absent.clear(); g_kept.swapped = false;
}
extern "C" int gl1_replay_kept(int slot) {  // fills this frame with a kept one (a hidden frame: gl1_hidden_next first)
    KeptFrame &F = g_kept.f[slot & 1];
    if (F.draws.empty() || !g_draws.empty()) return -1;
    for (auto &kv : F.tex) {
        auto it = g_tex.find(kv.first);
        if (it != g_tex.end()) g_kept.saved[kv.first] = it->second; else g_kept.absent.push_back(kv.first);
        g_tex[kv.first] = kv.second;
    }
    g_kept.swapped = true;
    g_verts = F.verts;
    g_unis.clear();
    for (const KeptDraw &k : F.draws) {
        DrawCmd d = k.d;
        Uniforms u = F.unis[d.uniform];
        if (d.base != ~0u && d.lw <= 0 && (k.kind >> 4) != PXC_BTLBG) {
            d.tex = k.alt && F.tex.count(k.alt) && pixpack_on() && pixpack_use_battle(k.kind, k.aut) ? k.alt : d.base;
            auto it = g_tex.find(d.tex);
            const Tex *t = it != g_tex.end() && it->second.tex ? &it->second : nullptr;  // the texture-dependent parts of push_uniforms
            u.flags = (u.flags & ~(1u | 4u | 8u)) | (t && t->base_fmt == GL_ALPHA ? 1u : 0u) | (t && (t->base_fmt == GL_RGB || t->base_fmt == GL_LUMINANCE) ? 4u : 0u);
            if (t && !t->host && ((g_filter == GL1_FILTER_SHARP && t->mag_f != GL_NEAREST) || (t->pack && g_filter != GL1_FILTER_NEAREST))) {
                u.flags |= 8u; u.tex_size[0] = (float)t->gw; u.tex_size[1] = (float)t->gh;
            }
        }
        g_unis.push_back(u);
        d.uniform = (uint32_t)g_unis.size() - 1;
        g_draws.push_back(d);
    }
    if (F.w > 0 && (F.w != g_rw || F.h != g_rh))  // resized since
        for (DrawCmd &d : g_draws) {
            if (d.lw > 0) continue;
            int x1 = (d.sx + d.sw) * g_rw / F.w, y1 = (d.sy + d.sh) * g_rh / F.h;
            d.sx = d.sx * g_rw / F.w; d.sy = d.sy * g_rh / F.h;
            d.sw = std::max(x1 - d.sx, 1); d.sh = std::max(y1 - d.sy, 1);
        }
    g_replaying = true;
    return 0;
}

void gl1_set_image_options(int filter, int supersample, int post) {
    filter = std::clamp(filter, 0, 2);
    supersample = std::clamp(supersample, 1, 2);
    post = std::clamp(post, 0, 2);
    if (filter == g_filter && supersample == g_ss && post == g_post) return;
    g_filter = filter;
    g_ss = supersample;
    g_post = post;
    update_render_size();
    log_msg("image options: filter %d, supersample %d, post %d (target %dx%d for %dx%d)\n", g_filter, g_ss, g_post, g_rw, g_rh,
            g_tw, g_th);
    for (auto &kv : g_tex) kv.second.bg = nullptr;  // samplers follow the filter
    if (G.ready) make_targets();
}

void gl1_set_upscale(int mode) {
    /* settings UP_*: 1 Scale2x, 2 Scale3x, 3 xBR 4x, 4 xBRZ 3x, 5 xBRZ 4x */
    int k = mode == 1 ? 2 : mode == 2 ? 3 : mode == 3 ? 4 : mode == 4 ? 3 : mode == 5 ? 4 : 0, algo = mode == 4 || mode == 5;
    if (!g_upscale_log && getenv("FFD_UPSCALE_LOG")) g_upscale_log = true;
    if (k == g_upscale && algo == g_up_algo) return;
    g_upscale = k;
    g_up_algo = algo;
    log_msg("sprite upscale: %s\n", k == 0 ? "off" : algo ? (k == 3 ? "xbrz3x" : "xbrz4x") : k == 2 ? "scale2x" : k == 3 ? "scale3x" : "xbr4x");
    g_up_gen++;  // a switch cancels the scales in flight; cache misses are posted again below
    upscale::worker_set_generation(g_up_gen);
    g_up_inflight.clear();
    g_up_ready.clear();
    for (auto &kv : g_tex) kv.second.pend_k = 0;
    upscale::set_mode(k);
    if (!G.ready) return;
    for (auto &kv : g_tex)  // redo every candidate from its kept source
        if (!kv.second.host && !kv.second.src.empty()) upload_pixels(kv.second, kv.second.src.data(), kv.first);
}

void gl1_discard_frame(void) {
    g_verts.clear();
    g_unis.clear();
    g_draws.clear();
    g_game_draws = SIZE_MAX;
    g_overlay_n = 0;
    g_drop = false;
    g_wide = 0;
    g_canvas = 0;
    g_wide_y = 0;
    g_canvas_y = 0;
}

void gl1_place_px(float x, float y, float *px, float *py, float *unit) {
    const Mat4 m = mul(S.proj.cur(), S.mv.cur());
    const Viewport was = S.vp;
    bool in_box;
    int moff;
    game_box(true, in_box, moff);
    const Viewport v = S.vp;
    S.vp = was;
    float p[4] = {x, y, 0, 1}, c[4];
    xform(m, p, c);
    const float w = c[3] != 0 ? c[3] : 1;
    *px = (float)v.x + (c[0] / w + 1) * 0.5f * (float)v.w;
    *py = (float)(g_th - v.y) - (c[1] / w + 1) * 0.5f * (float)v.h;
    *unit = std::fabs(m.m[0] / w) * 0.5f * (float)v.w;
}
int gl1_supersample(void) { return g_ss; }
void gl1_text_fit(float sx, float sy, int halign) { g_fit = {true, false, sx, sy, 0, 0, halign}; }
void gl1_text_fit_off(void) { g_fit.on = false; }
void gl1_text_right(float w) { if (g_fit.on) g_fit.right = w; }
void gl1_text_tint(float r, float g, float b) { if (!g_fit.on) g_fit = {true, false, 1, 1, 0, 0, 0}; g_fit.tint = true; g_fit.tr = r; g_fit.tg = g; g_fit.tb = b; }
void gl1_text_centre(int on) { if (on) g_tc = {true, false, 0.0f, 0.0f}; else g_tc.on = false; }
float gl1_text_centre_w(void) { return g_tc.anchored ? g_tc.w : 0.0f; }
void gl1_grey_capture(void) { g_grey.capture = true; }
void gl1_tint_map(int map) { g_tint_map = map; }
void gl1_set_wide(float factor) { g_wide = factor > 1.0f ? factor : 0.0f; }
void gl1_set_canvas(float factor) { g_canvas = factor > 1.0f ? factor : 0.0f; }
void gl1_set_wide_y(float factor) { g_wide_y = factor > 1.0f ? factor : 0.0f; }
void gl1_set_canvas_y(float factor) { g_canvas_y = factor > 1.0f ? factor : 0.0f; }
void gl1_set_fitbox(int on) { g_fitbox = on; }
int gl1_get_fitbox(void) { return g_fitbox; }
void gl1_set_fitbox_scale(float f) { g_fitbox_f = f > 0.0f && f <= 1.0f ? f : 1.0f; }
int gl1_fitbox_hit(float x, float y) {
    int dw = 0, dh = 0;
    gl1_window_size(&dw, &dh);
    if (dw <= 0 || dh <= 0) return 0;
    float nx = x / dw * 2.0f - 1.0f, ny = 1.0f - y / dh * 2.0f;
    for (const FitBox &b : g_fitbox_last) if (nx >= b.x0 && nx <= b.x1 && ny >= b.y0 && ny <= b.y1) return 1;
    return 0;
}
extern "C" { int g_ws_pixel_on; }  // wsaxis.h ws_pixel_k
/* owner playtest 42 (12-15): a wide field message is laid out (its box, its line breaks) for the canvas width at SetMessage; a Picture size
 * change while one is on screen waits until a frame draws none (gl1_pixel_hold from the engines' message-box draw, gl1_pixel_frame at each
 * frame start), so the message never shows inset or cut off. The first call (the boot settings) applies at once. */
static int g_px_req = -1, g_px_hold_now, g_px_held;
void gl1_set_pixel(int on) {
    on = on != 0;
    int first = g_px_req < 0;
    g_px_req = on;
    if (first || !(g_px_held || g_px_hold_now)) { g_ws_pixel_on = on;  /* Fable N6: a message first drawn this frame holds too */
        log_msg("scaling: %s\n", on ? "pixel" : "fit"); }
    else if (on != g_ws_pixel_on) log_msg("scaling: %s when the open message closes\n", on ? "pixel" : "fit");
}
int gl1_pixel_on(void) { return g_ws_pixel_on; }
int gl1_pixel_pending(void) { return g_px_req >= 0 && g_px_req != g_ws_pixel_on; }
void gl1_pixel_hold(void) { g_px_hold_now = 1; }
int gl1_pixel_frame(void) {
    g_px_held = g_px_hold_now;
    g_px_hold_now = 0;
    if (g_px_held || !gl1_pixel_pending()) return 0;
    g_ws_pixel_on = g_px_req;
    log_msg("scaling: %s (the message closed)\n", g_px_req ? "pixel" : "fit");
    return 1;
}
static float g_field_zoom = 1.0f;  /* field zoom-out (docs/FIELD-ZOOM.md): the field's view = z x the canvas; 1 = off */
void gl1_set_field_zoom(float z) { if (z < 1.0f) z = 1.0f; if (z != g_field_zoom) log_msg("field zoom: %.2f\n", z); g_field_zoom = z; }
float gl1_field_zoom(void) { return g_field_zoom; }
float gl1_map_ppu(void) { return g_map_ppu_last; }
void gl1_window_size(int *w, int *h) { *w = g_tw; *h = g_th; }
void gl1_drop_game_draws(int on) { g_drop = on != 0; }
void gl1_own_edges(int on) { g_own_edges = on != 0; }

void gl1_set_low_latency(int on) {
    if (g_low_latency == (on != 0)) return;
    g_low_latency = on != 0;
    if (G.surface && G.surface_ok) configure_surface();  // live, as vsync
}
int gl1_low_latency_available(void) { return g_mailbox_avail; }
static void (*g_before_present)(void);
void gl1_set_before_present(void (*fn)(void)) { g_before_present = fn; }
int gl1_present_paced(void) { return g_present_fifo; }

void gl1_set_vsync(int on) {
    if (g_vsync == (on != 0)) return;
    g_vsync = on != 0;
    log_msg("vsync %s\n", g_vsync ? "on" : "off");
    if (G.surface && G.surface_ok) configure_surface();
}

static std::atomic<int> g_gpu_lost;
int gl1_gpu_lost(void) {
    static int at = -2, n;  // TEST FFD_TEST_GPU_LOST=N: the device is lost at the N-th ask
    if (at == -2) { const char *e = test_getenv("FFD_TEST_GPU_LOST"); at = e ? atoi(e) : -1; }
    if (at > 0 && ++n == at && G.device) G.device.ForceLoss(wgpu::DeviceLostReason::Unknown, "FFD_TEST_GPU_LOST");
    return g_gpu_lost.load();
}
int gl1_gpu_init(const void *surface_desc, int width, int height) {
    g_tw = std::max(width, 1);
    g_th = std::max(height, 1);
    wgpu::InstanceFeatureName feats[] = {wgpu::InstanceFeatureName::TimedWaitAny};
    wgpu::InstanceDescriptor id{};
    id.requiredFeatureCount = 1;
    id.requiredFeatures = feats;
    G.instance = wgpu::CreateInstance(&id);
    if (!G.instance) { log_msg("CreateInstance failed\n"); return -1; }
    if (surface_desc) {
        wgpu::SurfaceDescriptor sd{};
        sd.nextInChain = (const wgpu::ChainedStruct *)surface_desc;
        G.surface = G.instance.CreateSurface(&sd);
        if (!G.surface) { log_msg("CreateSurface failed\n"); return -1; }
    }
    wgpu::RequestAdapterOptions ao{};
    ao.featureLevel = wgpu::FeatureLevel::Compatibility;
    ao.powerPreference = test_getenv("FFD_TEST_LOW_GPU") ? wgpu::PowerPreference::LowPower : wgpu::PowerPreference::HighPerformance;  // TEST: the small GPU of a PC with two
    ao.compatibleSurface = G.surface;
    if (const char *b = getenv("FFD_GPU")) {
        std::string s = b;
        ao.backendType = s == "vulkan" ? wgpu::BackendType::Vulkan : s == "gles" ? wgpu::BackendType::OpenGLES
                         : s == "gl" ? wgpu::BackendType::OpenGL : s == "d3d12" ? wgpu::BackendType::D3D12
                         : s == "d3d11" ? wgpu::BackendType::D3D11 : s == "metal" ? wgpu::BackendType::Metal
                                                                    : wgpu::BackendType::Undefined;
    }
    // FFD_GPU_CPU=1: Vulkan, accepting a CPU adapter (llvmpipe under WSL: slow but deterministic).
    // forceFallbackAdapter would ask for SwiftShader, which the prebuilt Dawn doesn't include.
    if (getenv("FFD_GPU_CPU")) ao.backendType = wgpu::BackendType::Vulkan;
    auto f = G.instance.RequestAdapter(&ao, wgpu::CallbackMode::WaitAnyOnly,
        [](wgpu::RequestAdapterStatus st, wgpu::Adapter a, wgpu::StringView msg) {
            if (st == wgpu::RequestAdapterStatus::Success) G.adapter = std::move(a);
            else log_msg("adapter request failed: %.*s\n", (int)msg.length, msg.data);
        });
    G.instance.WaitAny(f, 5000000000ull);
    if (!G.adapter) return -1;
    wgpu::AdapterInfo info{};
    G.adapter.GetInfo(&info);
    log_msg("adapter: %.*s (%.*s), backend %d\n", (int)info.device.length, info.device.data,
            (int)info.description.length, info.description.data, (int)info.backendType);

    wgpu::DeviceDescriptor dd{};
    wgpu::Limits adapter_limits{}, required_limits{};  // ask for the adapter's texture size (the default limit is 4096 on Metal)
    if (G.adapter.GetLimits(&adapter_limits) == wgpu::Status::Success && adapter_limits.maxTextureDimension2D > 4096) {
        required_limits.maxTextureDimension2D = std::min<uint32_t>(adapter_limits.maxTextureDimension2D, 16384);
        dd.requiredLimits = &required_limits;
    }
    dd.SetUncapturedErrorCallback([](const wgpu::Device &, wgpu::ErrorType t, wgpu::StringView m) {
        log_msg("WebGPU error %d: %.*s\n", (int)t, (int)m.length, m.data);
        if (getenv("FFD_GPU_STRICT")) abort();
    });
    dd.SetDeviceLostCallback(wgpu::CallbackMode::AllowSpontaneous,
        [](const wgpu::Device &, wgpu::DeviceLostReason r, wgpu::StringView m) {
            if (r == wgpu::DeviceLostReason::Destroyed || r == wgpu::DeviceLostReason::CallbackCancelled) return;
            log_msg("device lost: %.*s\n", (int)m.length, m.data);
            g_gpu_lost.store(1);  // (any thread) the host's loop asks gl1_gpu_lost
        });
    WGPUDawnCacheDeviceDescriptor cache = WGPU_DAWN_CACHE_DEVICE_DESCRIPTOR_INIT;  // (the C form: the C++ setters do not compile in this Dawn)
    cache.dawnLoadCacheDataCallbackInfo.callback = [](size_t kn, uint8_t const *k, size_t vn, uint8_t *v, void *, void *) -> size_t { return blobs_load(kn, k, vn, v); };
    cache.dawnStoreCacheDataCallbackInfo.callback = [](size_t kn, uint8_t const *k, size_t vn, uint8_t const *v, void *, void *) { blobs_store(kn, k, vn, v); };
    if (!test_getenv("FFD_TEST_NO_BLOBS")) dd.nextInChain = reinterpret_cast<const wgpu::ChainedStruct *>(&cache.chain);  // TEST: as before
    // Issue 34 (Intel Iris Xe, D3D12): single-coloured blocks, 8 x 4 dots each, in the empty parts of sprites, other ones after each map change. A known fault of that driver
    // (gfx-rs/wgpu 10651, 3552): where a new texture is written empty, 0,0,0,0, old memory stays. Two of Dawn's switches together avoid it: each 2D texture gets memory of its own,
    // and that is asked for zeroed; one alone is not enough. For the chips of Intel's Gen12 LP family. FFD_GPU_OWN_MEMORY=1 / 0: on / as Dawn has it, whatever the graphics card
    static const char *const own_memory[] = {"disable_sub_allocation_for_2d_texture_with_copy_dst_or_render_attachment", "d3d12_dont_use_not_zeroed_heap_flag_on_textures_as_commited_resources"};
    WGPUDawnTogglesDescriptor toggles = WGPU_DAWN_TOGGLES_DESCRIPTOR_INIT;
    toggles.enabledToggleCount = 2; toggles.enabledToggles = own_memory;
    const uint32_t family = info.deviceID & 0xff00;
    const bool gen12lp = info.vendorID == 0x8086 && (family == 0x4600 || family == 0x4900 || family == 0x4c00 || family == 0x9a00 || family == 0xa700);
    const char *own = getenv("FFD_GPU_OWN_MEMORY");
    if (own ? *own == '1' : gen12lp && info.backendType == wgpu::BackendType::D3D12) {
        toggles.chain.next = reinterpret_cast<WGPUChainedStruct *>(const_cast<wgpu::ChainedStruct *>(dd.nextInChain));
        dd.nextInChain = reinterpret_cast<const wgpu::ChainedStruct *>(&toggles.chain);
        log_msg("each texture in zeroed memory of its own (issue 34), device %04x\n", info.deviceID);
    }
    auto f2 = G.adapter.RequestDevice(&dd, wgpu::CallbackMode::WaitAnyOnly,
        [](wgpu::RequestDeviceStatus st, wgpu::Device d, wgpu::StringView msg) {
            if (st == wgpu::RequestDeviceStatus::Success) G.device = std::move(d);
            else log_msg("device request failed: %.*s\n", (int)msg.length, msg.data);
        });
    G.instance.WaitAny(f2, 5000000000ull);
    if (!G.device) return -1;
    G.queue = G.device.GetQueue();
    {
        wgpu::Limits dl{};
        if (G.device.GetLimits(&dl) == wgpu::Status::Success) g_max_tex = (int)dl.maxTextureDimension2D;
        log_msg("max texture size %d\n", g_max_tex);
    }

    if (G.surface) {
        wgpu::SurfaceCapabilities caps{};
        G.surface.GetCapabilities(G.adapter, &caps);
        G.surface_fmt = caps.formatCount ? caps.formats[0] : wgpu::TextureFormat::BGRA8Unorm;
        for (size_t i = 0; i < caps.formatCount; i++)  // prefer a non-sRGB 8-bit format (GL ES 1 has no sRGB)
            if (caps.formats[i] == wgpu::TextureFormat::BGRA8Unorm || caps.formats[i] == wgpu::TextureFormat::RGBA8Unorm) {
                G.surface_fmt = caps.formats[i];
                break;
            }
    }

    // layouts
    wgpu::BindGroupLayoutEntry ue{};
    ue.binding = 0;
    ue.visibility = wgpu::ShaderStage::Fragment;
    ue.buffer.type = wgpu::BufferBindingType::Uniform;
    ue.buffer.hasDynamicOffset = true;
    ue.buffer.minBindingSize = sizeof(Uniforms);
    wgpu::BindGroupLayoutDescriptor bld{};
    bld.entryCount = 1;
    bld.entries = &ue;
    G.bgl_uni = G.device.CreateBindGroupLayout(&bld);
    wgpu::BindGroupLayoutEntry te[2]{};
    te[0].binding = 0;
    te[0].visibility = wgpu::ShaderStage::Fragment;
    te[0].texture.sampleType = wgpu::TextureSampleType::Float;
    te[0].texture.viewDimension = wgpu::TextureViewDimension::e2D;
    te[1].binding = 1;
    te[1].visibility = wgpu::ShaderStage::Fragment;
    te[1].sampler.type = wgpu::SamplerBindingType::Filtering;
    bld.entryCount = 2;
    bld.entries = te;
    G.bgl_tex = G.device.CreateBindGroupLayout(&bld);
    wgpu::BindGroupLayout bgls[2] = {G.bgl_uni, G.bgl_tex};
    wgpu::PipelineLayoutDescriptor pld{};
    pld.bindGroupLayoutCount = sizeof bgls / sizeof bgls[0];  // was 3 after b80296f dropped group 2: Dawn read past the array (crash on Windows)
    pld.bindGroupLayouts = bgls;
    G.layout = G.device.CreatePipelineLayout(&pld);
    G.shader = make_shader(kShader);

    // blit (offscreen frame -> surface)
    G.blit_bgl = G.bgl_tex;
    {
        G.blit_shader = make_shader(kBlit);
        wgpu::PipelineLayoutDescriptor bp{};
        bp.bindGroupLayoutCount = 1;
        bp.bindGroupLayouts = &G.blit_bgl;
        wgpu::ColorTargetState cts{};
        cts.format = G.surface_fmt;
        wgpu::FragmentState fs{};
        fs.module = G.blit_shader;
        fs.entryPoint = "fs";
        fs.targetCount = 1;
        fs.targets = &cts;
        wgpu::RenderPipelineDescriptor pd{};
        pd.layout = G.device.CreatePipelineLayout(&bp);
        pd.vertex.module = G.blit_shader;
        pd.vertex.entryPoint = "vs";
        pd.fragment = &fs;
        G.blit_pipe = G.device.CreateRenderPipeline(&pd);
        wgpu::SamplerDescriptor sd{};
        G.blit_sampler = G.device.CreateSampler(&sd);
        sd.minFilter = sd.magFilter = wgpu::FilterMode::Linear;
        G.linear_sampler = G.device.CreateSampler(&sd);
    }
    // final pass (render target -> window-sized image, kPost)
    {
        wgpu::BindGroupLayoutEntry pe[3]{};
        pe[0] = te[0];
        pe[1] = te[1];
        pe[2].binding = 2;
        pe[2].visibility = wgpu::ShaderStage::Fragment;
        pe[2].buffer.type = wgpu::BufferBindingType::Uniform;
        pe[2].buffer.minBindingSize = 32;
        wgpu::BindGroupLayoutDescriptor pd0{};
        pd0.entryCount = 3;
        pd0.entries = pe;
        G.post_bgl = G.device.CreateBindGroupLayout(&pd0);
        wgpu::PipelineLayoutDescriptor bp{};
        bp.bindGroupLayoutCount = 1;
        bp.bindGroupLayouts = &G.post_bgl;
        wgpu::ShaderModule sm = make_shader(kPost);
        wgpu::ColorTargetState cts{};
        cts.format = wgpu::TextureFormat::RGBA8Unorm;
        wgpu::FragmentState fs{};
        fs.module = sm;
        fs.entryPoint = "fs";
        fs.targetCount = 1;
        fs.targets = &cts;
        wgpu::RenderPipelineDescriptor pd{};
        pd.layout = G.device.CreatePipelineLayout(&bp);
        pd.vertex.module = sm;
        pd.vertex.entryPoint = "vs";
        pd.fragment = &fs;
        G.post_pipe = G.device.CreateRenderPipeline(&pd);
        wgpu::BufferDescriptor bd{};
        bd.size = 32;
        bd.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
        G.post_ubuf = G.device.CreateBuffer(&bd);
    }
    {   // gl1_capture_async_small (made here: in a battle it would be a hitch of its own)
        wgpu::ShaderModule sm = make_shader(kSmall);
        wgpu::ColorTargetState cts{};
        cts.format = wgpu::TextureFormat::RGBA8Unorm;
        wgpu::FragmentState fs{};
        fs.module = sm;
        fs.entryPoint = "fs";
        fs.targetCount = 1;
        fs.targets = &cts;
        wgpu::RenderPipelineDescriptor pd{};
        pd.vertex.module = sm;
        pd.vertex.entryPoint = "vs";
        pd.fragment = &fs;
        g_small.pipe = G.device.CreateRenderPipeline(&pd);
    }

    G.ready = true;
    // the 1x1 white texture bound when texturing is off
    static const uint8_t white[4] = {255, 255, 255, 255};
    upload(G.white, 0, 1, 1, GL_RGBA, white);
    // textures uploaded before the device existed (none expected) are lost
    update_render_size();
    make_targets();
    configure_surface();
    log_msg("WebGPU ready: %dx%d, surface %s\n", g_tw, g_th, G.surface ? "yes" : "no (offscreen)");
    return 0;
}

void gl1_gpu_resize(int width, int height) {
    width = std::max(width, 1);
    height = std::max(height, 1);
    if (width == g_tw && height == g_th) return;
    g_tw = width;
    g_th = height;
    update_render_size();
    if (!G.ready) return;
    make_targets();
    configure_surface();
}

// Android: the ANativeWindow is destroyed while the app is in the background. Drop the Dawn surface before that
// (swapchain teardown needs the device alive), and make a new one from the new window on return.
void gl1_gpu_surface_lost(void) {
    if (!G.ready || !G.surface) return;
    if (G.surface_ok) G.surface.Unconfigure();
    G.surface_ok = false;
    G.surface = nullptr;
    if (!g_shelf.empty()) { shelf_clear("in the background"); G.device.Tick(); }  // (Tick: Dawn gives the memory back)
}

int gl1_gpu_surface_new(const void *surface_desc, int width, int height) {
    if (!G.ready || !surface_desc) return -1;
    G.surface = nullptr;
    wgpu::SurfaceDescriptor sd{};
    sd.nextInChain = (const wgpu::ChainedStruct *)surface_desc;
    G.surface = G.instance.CreateSurface(&sd);
    if (!G.surface) { log_msg("CreateSurface failed (new surface)\n"); return -1; }
    width = std::max(width, 1);
    height = std::max(height, 1);
    if (width != g_tw || height != g_th) {
        g_tw = width;
        g_th = height;
        update_render_size();
        make_targets();
    }
    configure_surface();
    log_msg("new surface %dx%d\n", g_tw, g_th);
    return 0;
}

int gl1_gpu_screenshot(const char *png_path) {
    g_shot_path = png_path;
    return 0;  // written at the end of the next frame
}

// FFD_SENT=25: a line for each frame that sends pictures of our pages as large as 25 % of the window or more. While something moves on a page (a map, a list, a
// slider, the hand) only that part may be drawn anew, so no such line may come then (owner 12-28; tools/smoke/page-move.sh). All pages send through overlay_put
static void sent_frame_end() {
    static const int least = getenv("FFD_SENT") ? atoi(getenv("FFD_SENT")) : 0;
    const size_t all = (size_t)g_tw * (size_t)g_th;
    if (least > 0 && all && g_sent * 100 >= all * (size_t)least) log_msg("sent: %d%% of the window in frame %d\n", (int)(g_sent * 100 / all), g_frame_no);
    g_sent = 0;
}
void gl1_shelf_map(unsigned battles) {
    static unsigned had;
    if (battles != had) g_shelf_fight = true;
    had = battles;
    g_shelf_left = 3;
}
void gl1_gpu_end_frame(void) {
    if (G.ready) collect_upscales();
    shelf_frame();
    if (g_upscale_log) {
        auto now = std::chrono::steady_clock::now();
        if (g_have_prev_frame) {
            double ms = std::chrono::duration<double, std::milli>(now - g_prev_frame_end).count();
            static const double thr = getenv("FFD_FRAME_LOG_MS") ? atof(getenv("FFD_FRAME_LOG_MS")) : 25.0;
            if (ms > thr) log_msg("frame: %d ms %.2f\n", g_frame_no + 1, ms);
        }
        g_prev_frame_end = now;
        g_have_prev_frame = true;
        if ((g_frame_no + 1) % 600 == 0) log_upscale_stats();
    }
    g_last_draws = (int)g_draws.size();
    g_grey.cur.swap(g_grey.next);  // this frame's waiting-list boxes grey the next frame's text
    tint_frame_end(g_tw, g_th, (int)g_frame_no);
    sent_frame_end();
    g_grey.next.clear();
    g_grey.capture = false;
    g_grey.seq = 0;
    g_frame_no++;
    pixpack_frame_end();  // Pixel mode: the next frame's field draw tells its map again
    g_map_ppu_last = g_map_ppu; g_map_ppu = 0;
    g_trace = trace_wanted(g_frame_no);
    if (g_trace) log_msg("trace frame %d\n", g_frame_no);
    if (!G.ready) { g_verts.clear(); g_unis.clear(); g_draws.clear(); g_game_draws = SIZE_MAX; g_overlay_n = 0; g_layer_n = 0; g_ll.ltex = 0; g_lt.clear(); return; }
    // FFD_DRAWBOX=1 (Graphics B gate, tools/enhance/bgate.sh): on a screenshot frame, one line per main-target draw with its window-pixel
    // bounding box, so tools/mac/devtools/bgate.swift can check every sprite box drawn between map layers. Layer-target draws (lw > 0) are
    // skipped; map = a layer composite quad or a draw from a tagged map sheet (step 1 path).
    static const bool drawbox = getenv("FFD_DRAWBOX") != nullptr;
    // FFD_DRAWSKIP=i[,j...] (with FFD_DRAWBOX): leave out those draws of the screenshot frame (a sprite's visible footprint = shot with
    // minus shot without it; bgate sprite check)
    if (g_shot_path) if (const char *sk = test_getenv("FFD_DRAWSKIP")) {
        for (const char *q = sk; *q; ) {
            char *e; unsigned long k = strtoul(q, &e, 10);
            if (e == q) break;
            if (k < g_draws.size() && g_draws[k].lw == 0) g_draws[k].count = 0;
            q = *e ? e + 1 : e;
        }
    }
    if (drawbox && g_shot_path) {
        for (size_t i = 0; i < g_draws.size(); i++) {
            const DrawCmd &c = g_draws[i];
            if (c.lw > 0 || c.count == 0) continue;
            auto it = g_tex.find(c.tex);
            const bool map = c.tex >= 0xF0000000u || (it != g_tex.end() && it->second.map_sheet);
            double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
            for (uint32_t v = c.first; v < c.first + c.count && v < g_verts.size(); v++) {
                const Vtx &a = g_verts[v];
                if (a.pos[3] == 0) continue;
                double x = (a.pos[0] / a.pos[3] + 1.0) * 0.5 * g_tw, y = (1.0 - a.pos[1] / a.pos[3]) * 0.5 * g_th;
                x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y);
            }
            if (x1 < x0) continue;
            fprintf(stderr, "drawbox %zu map %d tex %d n %u blend %d s/d %#x/%#x sc %d %d %d %d box %.0f %.0f %.0f %.0f\n", i, (int)map,
                    c.tex == ~0u ? -1 : (int)(c.tex & 0x7fffffff), c.count, (int)c.key.blend_on, c.key.src, c.key.dst, c.sx, c.sy, c.sw, c.sh,
                    std::floor(x0), std::floor(y0), std::ceil(x1) - 1, std::ceil(y1) - 1);
        }
    }

    // upload this frame's vertices and uniforms
    uint64_t vbytes = std::max<uint64_t>(g_verts.size() * sizeof(Vtx), 256);
    uint64_t ubytes = std::max<uint64_t>(g_unis.size(), 1) * kUniformSlot;
    wgpu::Buffer old_u = G.ubuf;
    ensure_buffer(G.vbuf, G.vbuf_size, vbytes, wgpu::BufferUsage::Vertex);
    ensure_buffer(G.ubuf, G.ubuf_size, ubytes, wgpu::BufferUsage::Uniform);
    if (!G.uni_bg || old_u.Get() != G.ubuf.Get()) {
        wgpu::BindGroupEntry e{};
        e.binding = 0;
        e.buffer = G.ubuf;
        e.size = sizeof(Uniforms);
        wgpu::BindGroupDescriptor bd{};
        bd.layout = G.bgl_uni;
        bd.entryCount = 1;
        bd.entries = &e;
        G.uni_bg = G.device.CreateBindGroup(&bd);
    }
    if (!g_verts.empty()) G.queue.WriteBuffer(G.vbuf, 0, g_verts.data(), g_verts.size() * sizeof(Vtx));
    if (!g_unis.empty()) {
        std::vector<uint8_t> ub(g_unis.size() * kUniformSlot);
        for (size_t i = 0; i < g_unis.size(); i++) memcpy(&ub[i * kUniformSlot], &g_unis[i], sizeof(Uniforms));
        G.queue.WriteBuffer(G.ubuf, 0, ub.data(), ub.size());
    }

    wgpu::CommandEncoder enc = G.device.CreateCommandEncoder();
    up_record(enc);
    size_t n_game = std::min(g_game_draws, g_draws.size());
    auto run_draws = [&](wgpu::RenderPassEncoder &pass, size_t from, size_t to, bool layer_pass = false, uint32_t only_ltex = 0) {
        pass.SetVertexBuffer(0, G.vbuf, 0, G.vbuf_size);
        wgpu::RenderPipeline last_pipe;
        uint32_t last_tex = ~1u;
        Tex *last_t = nullptr;
        for (size_t k = from; k < to; k++) {
            const DrawCmd &d = g_draws[k];
            if ((d.lw > 0) != layer_pass || (layer_pass && d.ltex != only_ltex)) continue;
            PipeKey key = d.key;
            wgpu::RenderPipeline p = pipeline(key);
            if (p.Get() != last_pipe.Get()) { pass.SetPipeline(p); last_pipe = p; }
            uint32_t off = d.uniform * kUniformSlot;
            pass.SetBindGroup(0, G.uni_bg, 1, &off);
            Tex *t = nullptr;
            if (d.tex != ~0u) {
                auto it = g_tex.find(d.tex);
                if (it != g_tex.end() && it->second.tex) t = &it->second;
            }
            if (!t) t = &G.white;
            if (layer_pass) {  // the sheet at 1:1 into a layer: always NEAREST, whatever the game set
                wgpu::Sampler &nsamp = G.layer_sampler;
                if (!nsamp) {
                    wgpu::SamplerDescriptor sd{};
                    sd.addressModeU = sd.addressModeV = wgpu::AddressMode::ClampToEdge;
                    sd.minFilter = sd.magFilter = wgpu::FilterMode::Nearest;
                    nsamp = G.device.CreateSampler(&sd);
                }
                wgpu::BindGroupEntry e[2]{};
                e[0].binding = 0; e[0].textureView = t->view;
                e[1].binding = 1; e[1].sampler = nsamp;
                wgpu::BindGroupDescriptor bd{};
                bd.layout = G.bgl_tex;
                bd.entryCount = 2;
                bd.entries = e;
                pass.SetBindGroup(1, G.device.CreateBindGroup(&bd));
            } else if (d.tex != last_tex || t != last_t || !t->bg) {
                pass.SetBindGroup(1, tex_bind_group(*t));
                last_tex = d.tex;
                last_t = t;
            }
            pass.SetScissorRect((uint32_t)d.sx, (uint32_t)d.sy, (uint32_t)d.sw, (uint32_t)d.sh);
            pass.Draw(d.count, 1, d.first, 0);
        }
    };
    // map layers (step 1b): each layer draw renders into its own target before the main pass; the composite quads in the main
    // pass then sample them in the game's draw order
    std::set<uint32_t> layers_done;
    for (size_t k = 0; k < n_game; k++) {
        const DrawCmd &d = g_draws[k];
        if (d.lw <= 0 || !layers_done.insert(d.ltex).second) continue;  // a target's merged draws all run in its first pass
        // the composite samples the target with the user's filter; a layer with Pixel mode art keeps that art's own rule (sampler_for:
        // nearest, the Sharp filter's shader on a linear sampler), or the map tiles came out soft at Original while the characters were
        // sharp (B, 12-19; since the layer targets, v0.6.1)
        bool lpack = false;
        for (const LayerTgt &T : g_lt) if (T.ltex == d.ltex) { lpack = T.pack; break; }
        uint32_t want = g_filter == GL1_FILTER_NEAREST ? GL_NEAREST : GL_LINEAR;  // Pixel mode layers: the sharp shader on linear (lpack, B section 7)
        (void)lpack;
        auto target = [&](uint32_t id) -> Tex & {
            Tex &t = g_tex[id];
            if (!t.tex || t.gw != (uint32_t)d.lw || t.gh != (uint32_t)d.lh) {
                wgpu::TextureDescriptor td{};
                td.size = {(uint32_t)d.lw, (uint32_t)d.lh, 1};
                td.format = wgpu::TextureFormat::RGBA8Unorm;
                td.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding;
                t.tex = G.device.CreateTexture(&td);
                t.view = t.tex.CreateView();
                t.bg = nullptr;
                t.gw = t.w = (uint32_t)d.lw; t.gh = t.h = (uint32_t)d.lh;
                t.host = true; t.base_fmt = GL_RGBA; t.wrap_s = t.wrap_t = GL_CLAMP_TO_EDGE;
            }
            if (t.mag_f != want || t.min_f != want) { t.mag_f = t.min_f = want; t.bg = nullptr; }
            return t;
        };
        wgpu::TextureView ldepth_view;
        {
            auto &ld = G.layer_depth;
            for (auto &e : ld) if (e.w == (uint32_t)d.lw && e.h == (uint32_t)d.lh) { ldepth_view = e.view; e.last = (uint32_t)g_frame_no; }
            if (!ldepth_view) {
                // drop sizes unused for a while (a map change), then add this one
                ld.erase(std::remove_if(ld.begin(), ld.end(), [](const Gpu::LayerDepth &e) { return (uint32_t)g_frame_no - e.last > 120; }), ld.end());
                wgpu::TextureDescriptor td{};
                td.size = {(uint32_t)d.lw, (uint32_t)d.lh, 1};
                td.format = wgpu::TextureFormat::Depth32Float;
                td.usage = wgpu::TextureUsage::RenderAttachment;
                Gpu::LayerDepth e;
                e.tex = G.device.CreateTexture(&td);
                e.view = e.tex.CreateView();
                e.w = (uint32_t)d.lw; e.h = (uint32_t)d.lh; e.last = (uint32_t)g_frame_no;
                ldepth_view = e.view;
                ld.push_back(e);
            }
        }
        auto layer_pass = [&](Tex &t) {
            wgpu::RenderPassColorAttachment ca{};
            ca.view = t.view;
            ca.loadOp = wgpu::LoadOp::Clear;
            ca.storeOp = wgpu::StoreOp::Store;
            ca.clearValue = {0, 0, 0, 0};
            wgpu::RenderPassDepthStencilAttachment da{};
            da.view = ldepth_view;
            da.depthLoadOp = wgpu::LoadOp::Clear;
            da.depthStoreOp = wgpu::StoreOp::Discard;
            da.depthClearValue = 1.0f;
            wgpu::RenderPassDescriptor rp{};
            rp.colorAttachmentCount = 1;
            rp.colorAttachments = &ca;
            rp.depthStencilAttachment = &da;
            wgpu::RenderPassEncoder pass = enc.BeginRenderPass(&rp);
            run_draws(pass, k, n_game, true, d.ltex);
            pass.End();
        };
        layer_pass(target(d.ltex));
    }
    {   // the game's draws -> render target (g_rw x g_rh)
        wgpu::RenderPassColorAttachment ca{};
        ca.view = G.target_view;
        ca.loadOp = wgpu::LoadOp::Clear;   // GLSurfaceView buffers are undefined each frame; the game clears
        ca.storeOp = wgpu::StoreOp::Store;
        ca.clearValue = {0, 0, 0, 1};
        wgpu::RenderPassDepthStencilAttachment da{};
        da.view = G.depth_view;
        da.depthLoadOp = wgpu::LoadOp::Clear;
        da.depthStoreOp = wgpu::StoreOp::Discard;
        da.depthClearValue = 1.0f;
        wgpu::RenderPassDescriptor rp{};
        rp.colorAttachmentCount = 1;
        rp.colorAttachments = &ca;
        rp.depthStencilAttachment = &da;
        wgpu::RenderPassEncoder pass = enc.BeginRenderPass(&rp);
        run_draws(pass, 0, n_game);
        pass.End();
    }
    {   // final pass: render target -> window-sized image (copy, CRT-lite or sharp upscale)
        struct { uint32_t mode, pad; float k, box_y, src[2], dst[2]; } pu{};
        pu.mode = (uint32_t)g_post;
        pu.k = std::max(std::min(g_tw / 640.0f, g_th / 384.0f), 0.01f);
        pu.box_y = (g_th - 384.0f * pu.k) * 0.5f;
        pu.src[0] = (float)g_rw; pu.src[1] = (float)g_rh;
        pu.dst[0] = (float)g_tw; pu.dst[1] = (float)g_th;
        G.queue.WriteBuffer(G.post_ubuf, 0, &pu, sizeof pu);
        wgpu::RenderPassColorAttachment ca{};
        ca.view = G.out_view;
        ca.loadOp = wgpu::LoadOp::Clear;
        ca.storeOp = wgpu::StoreOp::Store;
        ca.clearValue = {0, 0, 0, 1};
        wgpu::RenderPassDescriptor rp{};
        rp.colorAttachmentCount = 1;
        rp.colorAttachments = &ca;
        wgpu::RenderPassEncoder pass = enc.BeginRenderPass(&rp);
        pass.SetPipeline(G.post_pipe);
        pass.SetBindGroup(0, G.post_bg);
        pass.Draw(3);
        pass.End();
    }
    wgpu::Buffer cap_rb;  // gl1_capture: the game picture before the host overlays
    uint32_t cap_row = ((uint32_t)g_tw * 4 + 255) & ~255u;
    if (g_cap_want) {
        wgpu::BufferDescriptor bd{};
        bd.size = (uint64_t)cap_row * g_th;
        bd.usage = wgpu::BufferUsage::MapRead | wgpu::BufferUsage::CopyDst;
        cap_rb = G.device.CreateBuffer(&bd);
        wgpu::TexelCopyTextureInfo src{};
        src.texture = G.out;
        wgpu::TexelCopyBufferInfo dst{};
        dst.buffer = cap_rb;
        dst.layout.bytesPerRow = cap_row;
        dst.layout.rowsPerImage = (uint32_t)g_th;
        wgpu::Extent3D ext{(uint32_t)g_tw, (uint32_t)g_th, 1};
        enc.CopyTextureToBuffer(&src, &dst, &ext);
    }
    if (acap_test() & 2) gl1_capture_async();
    std::vector<AsyncCap *> acaps;  // gl1_capture_async: one copy per ticket asked for this frame
    if (std::any_of(g_acap_wants.begin(), g_acap_wants.end(), [](const AcapWant &a) { return a.small; })) small_pass(enc);
    for (const AcapWant &want : g_acap_wants) {
        auto c = std::make_unique<AsyncCap>();
        c->ticket = want.ticket; c->fw = g_tw; c->fh = g_th;
        c->w = want.small ? SMALL_W : g_tw; c->h = want.small ? SMALL_H : g_th; c->row = want.small ? ((uint32_t)SMALL_W * 4 + 255) & ~255u : cap_row;
        if (want.small && want.keep >= 0) {
            const int k = want.keep & 1;
            if (!small_keep_ready(k)) small_keep_make(k);
            wgpu::TexelCopyTextureInfo a{}, b{};
            a.texture = G.out; b.texture = g_small.keep[k];
            wgpu::Extent3D all{(uint32_t)g_tw, (uint32_t)g_th, 1};
            enc.CopyTextureToTexture(&a, &b, &all);
        }
        wgpu::BufferDescriptor bd{};
        bd.size = (uint64_t)c->row * c->h;
        bd.usage = wgpu::BufferUsage::MapRead | wgpu::BufferUsage::CopyDst;
        c->buf = G.device.CreateBuffer(&bd);
        wgpu::TexelCopyTextureInfo src{};
        src.texture = want.small ? g_small.tex : G.out;
        wgpu::TexelCopyBufferInfo dst{};
        dst.buffer = c->buf;
        dst.layout.bytesPerRow = c->row;
        dst.layout.rowsPerImage = (uint32_t)c->h;
        wgpu::Extent3D ext{(uint32_t)c->w, (uint32_t)c->h, 1};
        enc.CopyTextureToBuffer(&src, &dst, &ext);
        acaps.push_back(c.get());
        g_acaps.push_back(std::move(c));
    }
    g_acap_wants.clear();
    /* never collected: the oldest FINISHED ones go (Fable 12-20: a waiting one's MapAsync callback still holds its pointer) */
    for (size_t i = 0; g_acaps.size() > 8 && i < g_acaps.size();) {
        if (g_acaps[i]->state != 0 && std::find(acaps.begin(), acaps.end(), g_acaps[i].get()) == acaps.end()) g_acaps.erase(g_acaps.begin() + (long)i);
        else i++;
    }
    if (n_game < g_draws.size()) {  // host overlays (menus, text box, focus frames) at window resolution, over the result
        wgpu::RenderPassColorAttachment ca{};
        ca.view = G.out_view;
        ca.loadOp = wgpu::LoadOp::Load;
        ca.storeOp = wgpu::StoreOp::Store;
        wgpu::RenderPassDepthStencilAttachment da{};
        da.view = G.out_depth_view;
        da.depthLoadOp = wgpu::LoadOp::Clear;
        da.depthStoreOp = wgpu::StoreOp::Discard;
        da.depthClearValue = 1.0f;
        wgpu::RenderPassDescriptor rp{};
        rp.colorAttachmentCount = 1;
        rp.colorAttachments = &ca;
        rp.depthStencilAttachment = &da;
        wgpu::RenderPassEncoder pass = enc.BeginRenderPass(&rp);
        run_draws(pass, n_game, g_draws.size());
        pass.End();
    }

    // screenshot: copy the offscreen frame to a mappable buffer
    wgpu::Buffer rb;
    uint32_t rb_row = ((uint32_t)g_tw * 4 + 255) & ~255u;
    if (g_shot_path) {
        wgpu::BufferDescriptor bd{};
        bd.size = (uint64_t)rb_row * g_th;
        bd.usage = wgpu::BufferUsage::MapRead | wgpu::BufferUsage::CopyDst;
        rb = G.device.CreateBuffer(&bd);
        wgpu::TexelCopyTextureInfo src{};
        src.texture = G.out;
        wgpu::TexelCopyBufferInfo dst{};
        dst.buffer = rb;
        dst.layout.bytesPerRow = rb_row;
        dst.layout.rowsPerImage = (uint32_t)g_th;
        wgpu::Extent3D ext{(uint32_t)g_tw, (uint32_t)g_th, 1};
        enc.CopyTextureToBuffer(&src, &dst, &ext);
    }

    // present: blit the offscreen frame to the window
    wgpu::SurfaceTexture st{};
    bool present = false;
    WindowUse use;  // held until after the present
    static const bool never = test_getenv("FFD_TEST_NO_PRESENT") != nullptr;  // TEST: draw every frame, show none: with FFD_GPU_WAIT the frame's own GPU time, no display in it
    if (!G.surface || !G.surface_ok || g_hidden || never) use.end();
    if (use.ok) {
        G.surface.GetCurrentTexture(&st);
        if (st.status == wgpu::SurfaceGetCurrentTextureStatus::SuccessOptimal ||
            st.status == wgpu::SurfaceGetCurrentTextureStatus::SuccessSuboptimal) {
            wgpu::RenderPassColorAttachment ca{};
            ca.view = st.texture.CreateView();
            ca.loadOp = wgpu::LoadOp::Clear;
            ca.storeOp = wgpu::StoreOp::Store;
            ca.clearValue = {0, 0, 0, 1};
            wgpu::RenderPassDescriptor rp{};
            rp.colorAttachmentCount = 1;
            rp.colorAttachments = &ca;
            wgpu::RenderPassEncoder pass = enc.BeginRenderPass(&rp);
            pass.SetPipeline(G.blit_pipe);
            pass.SetBindGroup(0, G.blit_bg);
            pass.Draw(3);
            pass.End();
            present = true;
        } else if (st.status == wgpu::SurfaceGetCurrentTextureStatus::Outdated ||
                   st.status == wgpu::SurfaceGetCurrentTextureStatus::Lost) {
#ifdef __ANDROID__
            // The ANativeWindow is being destroyed (background / screen off: Java's surfaceDestroyed runs before our
            // lifecycle watcher can drop the surface). Reconfiguring against a dead window loses the whole device
            // (CreateSwapChain: VK_ERROR_SURFACE_LOST), so stop presenting until gl1_gpu_surface_new / gl1_gpu_resize.
            G.surface_ok = false;
#else
            configure_surface();
#endif
        }
    }
    wgpu::CommandBuffer cb = enc.Finish();
    G.queue.Submit(1, &cb);
    up_sent();
    {   // TEST FFD_GPU_WAIT=1: wait for this frame's GPU work before presenting, so the host's FFD_SLOW "gpu" phase holds the GPU's execution time
        static const bool gw = test_getenv("FFD_GPU_WAIT") != nullptr;
        if (gw) {
            auto f = G.queue.OnSubmittedWorkDone(wgpu::CallbackMode::WaitAnyOnly, [](wgpu::QueueWorkDoneStatus, wgpu::StringView) {});
            G.instance.WaitAny(f, 60000000000ull);
        }
    }
    if (present && g_before_present) g_before_present();  // v0.5.0 frame rate: winopts holds the present to an even time after the limiter's wake
#ifdef __ANDROID__
    {   // TEST FFD_TEST_PRESENT_MS=N: a slow frame between taking the window's picture and presenting it (the race of gl1_gpu_window_gone)
        static const char *e = test_getenv("FFD_TEST_PRESENT_MS");
        if (present && e) std::this_thread::sleep_for(std::chrono::milliseconds(atoi(e)));
        if (present && g_win_serial.load() != g_win_ours) present = false;  // slower than gl1_gpu_window_gone waits: not to a dead window
    }
#endif
    if (present) G.surface.Present();
    if (g_hidden) g_n_hidden++;
    if (present) g_n_shown++;
    if (present && g_hidden && !g_n_wrong++) log_msg("FAULT: a hidden frame was shown\n");  // (screenshots copy the frame before the window gets it: they cannot see this)
    use.end();
    warm_pipes();
    if (!G.surface) {  // offscreen: don't let hundreds of frames queue up (a screenshot map waits for all of them)
        static int n;
        if (++n % 4 == 0) {
            auto f = G.queue.OnSubmittedWorkDone(wgpu::CallbackMode::WaitAnyOnly, [](wgpu::QueueWorkDoneStatus, wgpu::StringView) {});
            G.instance.WaitAny(f, 60000000000ull);
        }
    }

    if (g_shot_path) {
        auto done = std::make_shared<bool>(false);  // (shared with the callback: after a timed-out wait it can still run, when the instance goes)
        auto f = rb.MapAsync(wgpu::MapMode::Read, 0, (uint64_t)rb_row * g_th, wgpu::CallbackMode::WaitAnyOnly,
                             [done](wgpu::MapAsyncStatus s, wgpu::StringView) { *done = s == wgpu::MapAsyncStatus::Success; });
        G.instance.WaitAny(f, 60000000000ull);
        if (*done) {
            const uint8_t *p = (const uint8_t *)rb.GetConstMappedRange(0, (size_t)rb_row * g_th);
            std::vector<uint8_t> img((size_t)g_tw * g_th * 3);
            for (int y = 0; y < g_th; y++)
                for (int x = 0; x < g_tw; x++) memcpy(&img[((size_t)y * g_tw + x) * 3], p + (size_t)y * rb_row + x * 4, 3);
            if (stbi_write_png(g_shot_path, g_tw, g_th, 3, img.data(), g_tw * 3)) log_msg("screenshot %s\n", g_shot_path);
            else log_msg("screenshot %s: write failed\n", g_shot_path);
            rb.Unmap();
        } else log_msg("screenshot: map failed\n");
        g_shot_path = nullptr;
    }
    if (g_cap_want) {
        g_cap_want = false;
        auto done = std::make_shared<bool>(false);
        auto f = cap_rb.MapAsync(wgpu::MapMode::Read, 0, (uint64_t)cap_row * g_th, wgpu::CallbackMode::WaitAnyOnly,
                                 [done](wgpu::MapAsyncStatus s, wgpu::StringView) { *done = s == wgpu::MapAsyncStatus::Success; });
        G.instance.WaitAny(f, 60000000000ull);
        if (*done) {
            const uint8_t *p = (const uint8_t *)cap_rb.GetConstMappedRange(0, (size_t)cap_row * g_th);
            g_cap.resize((size_t)g_tw * g_th * 4);
            for (int y = 0; y < g_th; y++) memcpy(&g_cap[(size_t)y * g_tw * 4], p + (size_t)y * cap_row, (size_t)g_tw * 4);
            g_cap_w = g_tw; g_cap_h = g_th; g_cap_serial++;
            cap_rb.Unmap();
        } else log_msg("capture: map failed\n");
    }
    for (AsyncCap *c : acaps) acap_map(c);  // after the submit
    if (g_kept.want >= 0 && !g_replaying) kept_take(std::min(g_game_draws, g_draws.size()));
    kept_restore();
    G.device.Tick();
    if (!(acap_test() & 8)) acaps_poll();  // a copy nobody asks about any more: its buffer goes too
    if (!g_replaying && !g_hidden) {  // keep the game's part of this frame for gl1_replay_last_frame (swap: no copy)
        std::swap(g_fitbox_cur, g_fitbox_last);  // Large: the battle UI's extents of this frame, for taps
        size_t n = std::min(g_game_draws, g_draws.size());
        std::swap(g_verts, g_snap_verts);
        std::swap(g_unis, g_snap_unis);
        std::swap(g_draws, g_snap_draws);
        g_snap_draws.resize(n);
        g_snap_w = g_rw;
        g_snap_h = g_rh;
    }
    g_replaying = false;
    g_hidden = false;
    g_drop = false;
    g_fitbox = 0;
    g_fitbox_cur.clear();
    g_wide = 0;
    g_canvas = 0;
    g_wide_y = 0;
    g_canvas_y = 0;
    g_game_draws = SIZE_MAX;
    g_overlay_n = 0;
    g_layer_n = 0;
    g_lt.clear();
    g_ll.ltex = 0;
    g_verts.clear();
    g_unis.clear();
    g_draws.clear();
}

void gl1_gpu_shutdown(void) {
    if (g_n_hidden) log_msg("%d frames shown, %d hidden, %d of the hidden ones shown\n", g_n_shown, g_n_hidden, g_n_wrong);
    upscale::worker_shutdown();
    g_up_inflight.clear();
    if (g_upscale_log && !g_stats_done) { g_stats_done = true; log_upscale_stats(); }
    if (!G.ready) return;
    G.ready = false;
    // Order matters: the surface's swapchain must go while the device is alive (Dawn's Vulkan
    // swapchain teardown uses the device's fenced deleter).
    if (G.surface && G.surface_ok) G.surface.Unconfigure();
    G.surface = nullptr;
    shelf_clear("the end");
    g_tex.clear();
    G.white = Tex{};
    G.pipes.clear();
    G.samplers.clear();
    G.uni_bg = nullptr; G.blit_bg = nullptr;
    G.vbuf = nullptr; G.ubuf = nullptr;
    G.target_view = nullptr; G.depth_view = nullptr; G.target = nullptr; G.depth = nullptr;
    g_warm.stop = true;
    if (g_warm.busy) G.instance.WaitAny(g_warm.f, 5000000000ull);  // a pipeline that is being made: its thread uses the device
    if (G.queue) {  // let queued work finish before the device goes
        auto f = G.queue.OnSubmittedWorkDone(wgpu::CallbackMode::WaitAnyOnly, [](wgpu::QueueWorkDoneStatus, wgpu::StringView) {});
        G.instance.WaitAny(f, 5000000000ull);
    }
    /* v0.7.5 hotfix (W 12-21: Windows 1.1.3 exited with 0x80000003 after the settings menu and a battle): GPU objects held outside G
     * went to the static destructors at exit, after the device; Dawn checks that (a breakpoint on Windows). They go here, while the
     * device lives: the kept battle frames (savedpics' Preview) and the async capture copies. A copy still waiting for its map:
     * Unmap cancels it and its callback runs with a failure; if it has not run even then, the copy stays allocated (leaked), as the
     * callback holds its pointer */
    g_up.copies.clear(); g_up.bufs.clear();
    g_small = {};
    g_kept.f[0] = KeptFrame{};
    g_kept.f[1] = KeptFrame{};
    g_kept.saved.clear(); g_kept.absent.clear(); g_kept.swapped = false; g_kept.want = -1;
    if (!(acap_test() & 8)) acaps_poll();
    for (auto &c : g_acaps) if (c->state == 0 && c->buf) { c->buf.Unmap(); g_acap_n[2]++; }
    acaps_poll();
    if (acap_test() & 4) {
        size_t held = 0, wait = 0;
        for (auto &c : g_acaps) { held += c->buf != nullptr; wait += c->state == 0; }
        log_msg("async copies: %d done, %d failed, %d still waiting at the end; %zu kept, %zu buffers held, %zu leaked\n", g_acap_n[0], g_acap_n[1], g_acap_n[2], g_acaps.size(), held, wait);
    }
    for (auto &c : g_acaps) if (c->state == 0) (void)c.release();
    g_acaps.clear();
    g_acap_wants.clear();
    G = Gpu{};
}

uint32_t gl1_tex_top_avg(uint32_t name) {
    auto it = g_tex.find(name);
    return it == g_tex.end() ? 0 : it->second.top_avg;
}

}  // extern "C"
