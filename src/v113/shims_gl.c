/* OpenGL ES 1.x shims for the 32-bit library: AAPCS32 soft-float, so every argument (float or not) is the next 32-bit
 * slot (r0..r3, then the stack). Pointers are guest addresses; the state tracker (src/gfx/gl1.cpp) gets host pointers. */
#include "g32.h"

#include <time.h>
#include "../gfx/gl1.h"
#include "../runtime/pixpack.h"
#include "../runtime/tilefill.h"

#include <stdio.h>
#include <stdlib.h>

#define U(i) g32_arg(c, i)
#define I_(i) ((int)g32_arg(c, i))
#define F(i) g32_argf(c, i)
#define P(i) (g32_arg(c, i) ? G2H(g32_arg(c, i)) : NULL)
#define FN(n) static void s_##n(g32 *c)

FN(glAlphaFunc) { gl1_alpha_func(U(0), F(1)); }
FN(glBindFramebuffer) { (void)c; }
FN(glBindTexture) { gl1_bind_texture(U(0), U(1)); }
FN(glBlendFunc) { gl1_blend_func(U(0), U(1)); }
FN(glCheckFramebufferStatus) { g32_ret(c, 0x8CD5); }
FN(glClear) { gl1_clear(U(0)); }
FN(glClearColor) { gl1_clear_color(F(0), F(1), F(2), F(3)); }
FN(glColor4f) { gl1_color4f(F(0), F(1), F(2), F(3)); }
FN(glColorPointer) { gl1_color_pointer(I_(0), U(1), I_(2), P(3)); }
uint32_t g32_tex_n;
double g32_tex_ms;
static double tex_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
extern int g_in_icp;  /* hooks113.c */
FN(glCompressedTexImage2D) {  /* target, level, internalformat, width | height, border, imageSize, data */
    gl1_mark_next_upload_map(g_in_chip);  /* hooks113.c: inside FieldClass::LoadChipImage */
    double t0 = tex_now();
    int kind = 0, aut = 0;
    uint8_t *pk = g_in_icp ? pixpack_take(I_(3), I_(4), &kind, &aut) : NULL;  /* Pixel mode: hooks113.c hk_icpfile tagged it */
    void *own = NULL;  /* the sheet's own copy: the game's memory stays as it is */
    const void *data = P(7);
    if (tilefill_on() && g_in_icp && data && I_(3) > 0 && I_(4) > 0 && I_(6) >= 1024 + I_(3) * I_(4) && (own = malloc((size_t)I_(6)))) {
        memcpy(own, data, (size_t)I_(6));
        if (tilefill_sheet(pixpack_seen(), (uint8_t *)own + 1024, I_(3), I_(4), 1, own)) data = own;
    }
    gl1_compressed_tex_image_2d(U(0), I_(1), U(2), I_(3), I_(4), I_(6), data);
    free(own);
    if (pk) { gl1_tex_pack_alt(I_(3), I_(4), pk, kind, aut); free(pk); }  /* Pixel mode: its pack version beside it (record() picks) */
    if (g_in_icp) pixpack_note(gl1_bound_texture(), I_(3), I_(4)); else pixpack_forget(gl1_bound_texture());  /* Pixel mode turned on later (pixpack_refresh) */
    g32_tex_n++; g32_tex_ms += tex_now() - t0;
}
FN(glDeleteFramebuffers) { (void)c; }
FN(glDeleteRenderbuffers) { (void)c; }
FN(glDeleteTextures) { const uint32_t *t = (const uint32_t *)P(1); for (int i = 0; t && i < I_(0); i++) pixpack_forget(t[i]); gl1_delete_textures(I_(0), t); }
FN(glDepthFunc) { gl1_depth_func(U(0)); }
FN(glDepthMask) { gl1_depth_mask((int)(U(0) & 0xff)); }
FN(glDisable) { gl1_enable(U(0), 0); }
FN(glDisableClientState) { gl1_client_state(U(0), 0); }
FN(glDrawArrays) { gl1_draw_arrays(U(0), I_(1), I_(2)); }
FN(glDrawElements) { gl1_draw_elements(U(0), I_(1), U(2), P(3)); }
FN(glEnable) { gl1_enable(U(0), 1); }
FN(glEnableClientState) { gl1_client_state(U(0), 1); }
FN(glFinish) { (void)c; }
FN(glFlush) { (void)c; }
FN(glFogf) { gl1_fogf(U(0), F(1)); }
FN(glFogfv) { gl1_fogfv(U(0), (const float *)P(1)); }
FN(glGenTextures) { gl1_gen_textures(I_(0), (uint32_t *)P(1)); }
FN(glGetError) { g32_ret(c, 0); }
FN(glGetString) {
    static gaddr s[4];
    if (!s[0]) {
        s[0] = g_strdup("FFDimensions-Recomp");
        s[1] = g_strdup("GLES1 state tracker");
        s[2] = g_strdup("OpenGL ES-CM 1.1");
        s[3] = g_strdup("GL_OES_framebuffer_object GL_OES_compressed_paletted_texture");
    }
    unsigned e = U(0);
    g32_ret(c, e == 0x1F00 ? s[0] : e == 0x1F01 ? s[1] : e == 0x1F02 ? s[2] : s[3]);
}
FN(glIsTexture) { g32_ret(c, (uint32_t)gl1_is_texture(U(0))); }
FN(glLineWidth) { gl1_line_width(F(0)); }
FN(glLoadIdentity) { (void)c; gl1_load_identity(); }
FN(glLoadMatrixf) { gl1_load_matrixf((const float *)P(0)); }
FN(glMatrixMode) { gl1_matrix_mode(U(0)); }
FN(glNormalPointer) { gl1_normal_pointer(U(0), I_(1), P(2)); }
FN(glPopMatrix) { (void)c; gl1_pop_matrix(); }
FN(glPushMatrix) { (void)c; gl1_push_matrix(); }
FN(glScissor) { gl1_scissor(I_(0), I_(1), I_(2), I_(3)); }
FN(glTexCoordPointer) { gl1_texcoord_pointer(I_(0), U(1), I_(2), P(3)); }
FN(glTexEnvfv) { gl1_tex_envfv(U(0), U(1), (const float *)P(2)); }
FN(glTexEnvi) { gl1_tex_envi(U(0), U(1), I_(2)); }
FN(glTexImage2D) {  /* target, level, internalformat, width | height, border, format, type, pixels */
    double t0 = tex_now();
    int kind = 0, aut = 0;
    uint8_t *pk = g_in_icp && I_(1) == 0 ? pixpack_take(I_(3), I_(4), &kind, &aut) : NULL;  /* Pixel mode: an INP sheet (plain RGBA), same loader */
    gl1_tex_image_2d(U(0), I_(1), I_(2), I_(3), I_(4), U(6), U(7), P(8));
    if (pk) { gl1_tex_pack_alt(I_(3), I_(4), pk, kind, aut); free(pk); }
    if (g_in_icp && I_(1) == 0) pixpack_note(gl1_bound_texture(), I_(3), I_(4)); else if (I_(1) == 0) pixpack_forget(gl1_bound_texture());
    g32_tex_n++; g32_tex_ms += tex_now() - t0;
}
FN(glTexParameteri) { gl1_tex_parameteri(U(0), U(1), I_(2)); }
FN(glTranslatef) { gl1_translatef(F(0), F(1), F(2)); }
FN(glVertexPointer) { gl1_vertex_pointer(I_(0), U(1), I_(2), P(3)); }
FN(glViewport) { gl1_viewport(I_(0), I_(1), I_(2), I_(3)); }

#define I(n) {#n, s_##n}
const g32_import g32_imports_gl[] = {
    I(glAlphaFunc), I(glBindFramebuffer), I(glBindTexture), I(glBlendFunc), I(glCheckFramebufferStatus),
    I(glClear), I(glClearColor), I(glColor4f), I(glColorPointer), I(glCompressedTexImage2D),
    I(glDeleteFramebuffers), I(glDeleteRenderbuffers), I(glDeleteTextures), I(glDepthFunc), I(glDepthMask),
    I(glDisable), I(glDisableClientState), I(glDrawArrays), I(glDrawElements), I(glEnable),
    I(glEnableClientState), I(glFinish), I(glFlush), I(glFogf), I(glFogfv), I(glGenTextures), I(glGetError),
    I(glGetString), I(glIsTexture), I(glLineWidth), I(glLoadIdentity), I(glLoadMatrixf), I(glMatrixMode),
    I(glNormalPointer), I(glPopMatrix), I(glPushMatrix), I(glScissor), I(glTexCoordPointer), I(glTexEnvfv),
    I(glTexEnvi), I(glTexImage2D), I(glTexParameteri), I(glTranslatef), I(glVertexPointer), I(glViewport),
    {NULL, NULL}};
