/* OpenGL ES 1.x shims: unpack the guest arguments and hand them to the state tracker
 * (src/gfx/gl1.cpp). gl_log_open() also logs every call, as in M2.
 * FFD_DUMP_TEX=<dir> dumps RGBA/RGB uploads as .pam files. */
#include "imports.h"
#include "../gfx/gl1.h"
#include "pixpack.h"
#include "tilefill.h"

#include <stdio.h>
#include <stdlib.h>

static FILE *g_gl;
static int g_frame;
static long g_calls, g_frame_calls;

void gl_log_open(const char *path) { g_gl = fopen(path, "w"); }
void gl_frame_end(void) {
    if (g_gl) fprintf(g_gl, "---- frame %d: %ld calls\n", g_frame, g_frame_calls);
    g_frame++;
    g_frame_calls = 0;
}

#define LOG(...)                                         \
    do {                                                 \
        g_calls++;                                       \
        g_frame_calls++;                                 \
        if (g_gl) { fprintf(g_gl, __VA_ARGS__); fputc('\n', g_gl); } \
    } while (0)

#define U(i) ((uint32_t)A(i))
#define I_(i) ((int)A(i))

void imp_glAlphaFunc(ctx_t *c) { LOG("glAlphaFunc(%#x, %g)", U(0), FA(0)); gl1_alpha_func(U(0), FA(0)); }
void imp_glBindFramebuffer(ctx_t *c) { LOG("glBindFramebuffer(%#x, %u)", U(0), U(1)); /* only 0: no FBOs (RENDER.md) */ }
void imp_glBindTexture(ctx_t *c) { LOG("glBindTexture(%#x, %u)", U(0), U(1)); gl1_bind_texture(U(0), U(1)); }
void imp_glBlendFunc(ctx_t *c) { LOG("glBlendFunc(%#x, %#x)", U(0), U(1)); gl1_blend_func(U(0), U(1)); }
void imp_glCheckFramebufferStatus(ctx_t *c) { LOG("glCheckFramebufferStatus(%#x)", U(0)); RET(0x8CD5); }
void imp_glClear(ctx_t *c) { LOG("glClear(%#x)", U(0)); gl1_clear(U(0)); }
void imp_glClearColor(ctx_t *c) { LOG("glClearColor(%g, %g, %g, %g)", FA(0), FA(1), FA(2), FA(3)); gl1_clear_color(FA(0), FA(1), FA(2), FA(3)); }
void imp_glColor4f(ctx_t *c) { LOG("glColor4f(%g, %g, %g, %g)", FA(0), FA(1), FA(2), FA(3)); gl1_color4f(FA(0), FA(1), FA(2), FA(3)); }
void imp_glColorPointer(ctx_t *c) { LOG("glColorPointer(%d, %#x, %d, %p)", I_(0), U(1), I_(2), P(3)); gl1_color_pointer(I_(0), U(1), I_(2), P(3)); }
/* Graphics B step 1: is FieldClass::LoadChipImage (0x3bb5e0, 392 bytes: the map sheets, slots 0x6c/0x6d) on the guest call
 * stack? Walks the frame-pointer chain (x29 -> [fp] = caller fp, [fp + 8] = return address) from the shim's own x30. */
static int in_load_chip_image(ctx_t *c) {
    uint64_t lr = c->x[30], fp = c->x[29];
    for (int d = 0; d < 8; d++) {
        uint64_t off = lr - IMG(0);
        if (off >= 0x3bb5e0 && off < 0x3bb5e0 + 392) return 1;
        if (!fp || (fp & 7) || fp < 0x1000) return 0;
        lr = LD64(fp + 8);
        fp = LD64(fp);
    }
    return 0;
}
/* Pixel mode (pixpack.c): the upload is inside MtxTexture::LoadTextureFromICPFile (0x37eb1c, 200 bytes), whose entry tagged the file name */
static int in_icp_file(ctx_t *c) {
    uint64_t lr = c->x[30], fp = c->x[29];
    for (int d = 0; d < 8; d++) {
        uint64_t off = lr - IMG(0);
        if (off >= 0x37eb1c && off < 0x37eb1c + 200) return 1;
        if (!fp || (fp & 7) || fp < 0x1000) return 0;
        lr = LD64(fp + 8);
        fp = LD64(fp);
    }
    return 0;
}
void imp_glCompressedTexImage2D(ctx_t *c) {
    /* target, level, internalformat, width, height, border, imageSize, data */
    gl1_mark_next_upload_map(in_load_chip_image(c));
    uint8_t *pk = NULL;
    int kind = 0, aut = 0;
    int icp = in_icp_file(c);
    if (pixpack_on()) { pk = icp ? pixpack_take(I_(3), I_(4), &kind, &aut) : NULL; pixpack_untag(); }
    LOG("glCompressedTexImage2D(%#x, %d, %#x, %d, %d, %d, %d, %p)", U(0), I_(1), U(2), I_(3), I_(4), I_(5), I_(6), P(7));
    void *own = NULL;  /* the sheet's own copy: the game's memory stays as it is */
    const void *data = P(7);
    if (tilefill_on() && icp && data && I_(3) > 0 && I_(4) > 0 && I_(6) >= 1024 + I_(3) * I_(4) && (own = malloc((size_t)I_(6)))) {
        memcpy(own, data, (size_t)I_(6));
        if (tilefill_sheet(pixpack_seen(), (uint8_t *)own + 1024, I_(3), I_(4), 1, own)) data = own;
    }
    gl1_compressed_tex_image_2d(U(0), I_(1), U(2), I_(3), I_(4), I_(6), data);
    free(own);
    if (icp) pixpack_note(gl1_bound_texture(), I_(3), I_(4)); else pixpack_forget(gl1_bound_texture());  /* Pixel mode turned on later (pixpack_refresh) */
    if (pk) { gl1_tex_pack_alt(I_(3), I_(4), pk, kind, aut); free(pk); }  /* Pixel mode: its pack version beside it (record() picks) */
}
void imp_glDeleteFramebuffers(ctx_t *c) { LOG("glDeleteFramebuffers(%d)", I_(0)); }
void imp_glDeleteRenderbuffers(ctx_t *c) { LOG("glDeleteRenderbuffers(%d)", I_(0)); }
void imp_glDeleteTextures(ctx_t *c) {
    LOG("glDeleteTextures(%d, first %u)", I_(0), I_(0) > 0 ? (unsigned)LD32(A(1)) : 0u);
    for (int i = 0; i < I_(0); i++) pixpack_forget(LD32(A(1) + 4 * (uint64_t)i));
    gl1_delete_textures(I_(0), (const uint32_t *)P(1));
}
void imp_glDepthFunc(ctx_t *c) { LOG("glDepthFunc(%#x)", U(0)); gl1_depth_func(U(0)); }
void imp_glDepthMask(ctx_t *c) { LOG("glDepthMask(%d)", I_(0)); gl1_depth_mask((int)(A(0) & 0xff)); }
void imp_glDisable(ctx_t *c) { LOG("glDisable(%#x)", U(0)); gl1_enable(U(0), 0); }
void imp_glDisableClientState(ctx_t *c) { LOG("glDisableClientState(%#x)", U(0)); gl1_client_state(U(0), 0); }
void imp_glDrawArrays(ctx_t *c) { LOG("glDrawArrays(%#x, %d, %d)", U(0), I_(1), I_(2)); gl1_draw_arrays(U(0), I_(1), I_(2)); }
void imp_glDrawElements(ctx_t *c) {
    LOG("glDrawElements(%#x, %d, %#x, %p)", U(0), I_(1), U(2), P(3));
    gl1_draw_elements(U(0), I_(1), U(2), P(3));
}
void imp_glEnable(ctx_t *c) { LOG("glEnable(%#x)", U(0)); gl1_enable(U(0), 1); }
void imp_glEnableClientState(ctx_t *c) { LOG("glEnableClientState(%#x)", U(0)); gl1_client_state(U(0), 1); }
void imp_glFinish(ctx_t *c) { (void)c; LOG("glFinish()"); }
void imp_glFlush(ctx_t *c) { (void)c; LOG("glFlush()"); }
void imp_glFogf(ctx_t *c) { LOG("glFogf(%#x, %g)", U(0), FA(0)); gl1_fogf(U(0), FA(0)); }
void imp_glFogfv(ctx_t *c) { LOG("glFogfv(%#x, %p)", U(0), P(1)); gl1_fogfv(U(0), (const float *)P(1)); }
void imp_glGenTextures(ctx_t *c) {
    gl1_gen_textures(I_(0), (uint32_t *)P(1));
    LOG("glGenTextures(%d) -> %u", I_(0), I_(0) > 0 ? (unsigned)LD32(A(1)) : 0u);
}
void imp_glGetError(ctx_t *c) { RET(0); }
void imp_glGetString(ctx_t *c) {
    static const char *vendor = "FFDimensions-Recomp", *renderer = "GLES1 state tracker",
                      *version = "OpenGL ES-CM 1.1", *ext = "GL_OES_framebuffer_object GL_OES_compressed_paletted_texture";
    unsigned e = U(0);
    LOG("glGetString(%#x)", e);
    RET(e == 0x1F00 ? vendor : e == 0x1F01 ? renderer : e == 0x1F02 ? version : ext);
}
void imp_glIsTexture(ctx_t *c) { RET(gl1_is_texture(U(0))); }
void imp_glLineWidth(ctx_t *c) { LOG("glLineWidth(%g)", FA(0)); gl1_line_width(FA(0)); }
void imp_glLoadIdentity(ctx_t *c) { (void)c; LOG("glLoadIdentity()"); gl1_load_identity(); }
void imp_glLoadMatrixf(ctx_t *c) { LOG("glLoadMatrixf(%p)", P(0)); gl1_load_matrixf((const float *)P(0)); }
void imp_glMatrixMode(ctx_t *c) { LOG("glMatrixMode(%#x)", U(0)); gl1_matrix_mode(U(0)); }
void imp_glNormalPointer(ctx_t *c) { LOG("glNormalPointer(%#x, %d, %p)", U(0), I_(1), P(2)); gl1_normal_pointer(U(0), I_(1), P(2)); }
void imp_glPopMatrix(ctx_t *c) { (void)c; LOG("glPopMatrix()"); gl1_pop_matrix(); }
void imp_glPushMatrix(ctx_t *c) { (void)c; LOG("glPushMatrix()"); gl1_push_matrix(); }
void imp_glScissor(ctx_t *c) { LOG("glScissor(%d, %d, %d, %d)", I_(0), I_(1), I_(2), I_(3)); gl1_scissor(I_(0), I_(1), I_(2), I_(3)); }
void imp_glTexCoordPointer(ctx_t *c) { LOG("glTexCoordPointer(%d, %#x, %d, %p)", I_(0), U(1), I_(2), P(3)); gl1_texcoord_pointer(I_(0), U(1), I_(2), P(3)); }
void imp_glTexEnvfv(ctx_t *c) { LOG("glTexEnvfv(%#x, %#x, %p)", U(0), U(1), P(2)); gl1_tex_envfv(U(0), U(1), (const float *)P(2)); }
void imp_glTexEnvi(ctx_t *c) { LOG("glTexEnvi(%#x, %#x, %#x)", U(0), U(1), U(2)); gl1_tex_envi(U(0), U(1), I_(2)); }
void imp_glTexImage2D(ctx_t *c) {
    /* target, level, internalformat, width, height, border, format, type, pixels (9th arg on the stack) */
    static int ntex;
    const char *dump = getenv("FFD_DUMP_TEX");
    unsigned fmt = U(6), type = U(7);
    int w = I_(3), h = I_(4);
    const uint8_t *px = (const uint8_t *)(uintptr_t)LD64(c->sp);
    if (dump && px && type == 0x1401 && (fmt == 0x1908 || fmt == 0x1907)) {
        char path[512];
        snprintf(path, sizeof path, "%s/tex%03d_%dx%d.pam", dump, ntex, w, h);
        FILE *f = fopen(path, "wb");
        if (f) {
            int ch = fmt == 0x1908 ? 4 : 3;
            fprintf(f, "P7\nWIDTH %d\nHEIGHT %d\nDEPTH %d\nMAXVAL 255\nTUPLTYPE %s\nENDHDR\n", w, h, ch, ch == 4 ? "RGB_ALPHA" : "RGB");
            fwrite(px, (size_t)ch, (size_t)w * h, f);
            fclose(f);
        }
    }
    ntex++;
    LOG("glTexImage2D(%#x, %d, %#x, %dx%d, %d, %#x, %#x, %p)", U(0), I_(1), U(2), w, h, I_(5), fmt, type, (const void *)px);
    uint8_t *pk = NULL;
    int kind = 0, aut = 0;
    int icp = I_(1) == 0 && in_icp_file(c);
    if (pixpack_on() && icp) { pk = pixpack_take(w, h, &kind, &aut); pixpack_untag(); }  /* an INP sheet (plain RGBA): same loader */
    gl1_tex_image_2d(U(0), I_(1), I_(2), w, h, fmt, type, px);
    if (icp) pixpack_note(gl1_bound_texture(), w, h); else if (I_(1) == 0) pixpack_forget(gl1_bound_texture());
    if (pk) { gl1_tex_pack_alt(w, h, pk, kind, aut); free(pk); }
}
void imp_glTexParameteri(ctx_t *c) { LOG("glTexParameteri(%#x, %#x, %#x)", U(0), U(1), U(2)); gl1_tex_parameteri(U(0), U(1), I_(2)); }
void imp_glTranslatef(ctx_t *c) { LOG("glTranslatef(%g, %g, %g)", FA(0), FA(1), FA(2)); gl1_translatef(FA(0), FA(1), FA(2)); }
void imp_glVertexPointer(ctx_t *c) { LOG("glVertexPointer(%d, %#x, %d, %p)", I_(0), U(1), I_(2), P(3)); gl1_vertex_pointer(I_(0), U(1), I_(2), P(3)); }
void imp_glViewport(ctx_t *c) { LOG("glViewport(%d, %d, %d, %d)", I_(0), I_(1), I_(2), I_(3)); gl1_viewport(I_(0), I_(1), I_(2), I_(3)); }

#define I(n) {#n, imp_##n}
const import_def_t imports_gl[] = {
    I(glAlphaFunc), I(glBindFramebuffer), I(glBindTexture), I(glBlendFunc), I(glCheckFramebufferStatus),
    I(glClear), I(glClearColor), I(glColor4f), I(glColorPointer), I(glCompressedTexImage2D),
    I(glDeleteFramebuffers), I(glDeleteRenderbuffers), I(glDeleteTextures), I(glDepthFunc), I(glDepthMask),
    I(glDisable), I(glDisableClientState), I(glDrawArrays), I(glDrawElements), I(glEnable),
    I(glEnableClientState), I(glFinish), I(glFlush), I(glFogf), I(glFogfv), I(glGenTextures), I(glGetError),
    I(glGetString), I(glIsTexture), I(glLineWidth), I(glLoadIdentity), I(glLoadMatrixf), I(glMatrixMode),
    I(glNormalPointer), I(glPopMatrix), I(glPushMatrix), I(glScissor), I(glTexCoordPointer), I(glTexEnvfv),
    I(glTexEnvi), I(glTexImage2D), I(glTexParameteri), I(glTranslatef), I(glVertexPointer), I(glViewport),
    {NULL, NULL}};
