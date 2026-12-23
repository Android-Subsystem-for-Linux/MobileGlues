// Drives the REAL gl/framebuffer.cpp against a fake driver that records which
// texture is physically attached at each colour attachment point. The question
// the shuffle has to answer correctly is only ever this one: when the
// application draws through draw-buffer slot j, does the texture it named in
// bufs[j] actually receive the pixels?
#include <cstdio>
#include <vector>
#include <map>
#include "gl/framebuffer.h"
#include "gles/loader.h"
#include "gl/mg.h"
#include "config/settings.h"

// --- the four externals framebuffer.cpp reaches for --------------------------
struct gles_func_t g_gles_func{};
namespace FSR1_Context { GLuint g_renderFBO = 0; bool g_dirty = false; }
void set_gl_state_current_draw_fbo(GLuint v) { gl_state->current_draw_fbo = v; }
static GLenum last_gl_error = GL_NO_ERROR;
void mg_set_gl_error(GLenum err) { last_gl_error = err; }
int __android_log_print(int, const char*, const char*, ...) { return 0; }
extern "C" void write_log(const char*, ...) {}
global_settings_t global_settings{};
gl_state_s g_default_gl_state{};
thread_local gl_state_t gl_state = &g_default_gl_state;

// --- fake driver ----------------------------------------------------------
static std::map<int, GLuint> physical;   // attachment index -> texture name
static std::map<int, GLenum> physical_target;
static std::map<int, GLint>  physical_layer;
static std::vector<GLenum>   draw_list;  // what the driver was last told
static GLuint bound_draw_fb = 0;

static void fake_bind_fb(GLenum, GLuint fb) { bound_draw_fb = fb; }
static void fake_fbtex2d(GLenum, GLenum att, GLenum textarget, GLuint tex, GLint) {
    physical[att - GL_COLOR_ATTACHMENT0] = tex;
    physical_target[att - GL_COLOR_ATTACHMENT0] = textarget;
}
static void fake_fbrb(GLenum, GLenum att, GLenum, GLuint rb) {
    physical[att - GL_COLOR_ATTACHMENT0] = rb;
}
static void fake_fblayer(GLenum, GLenum att, GLuint tex, GLint, GLint layer) {
    physical[att - GL_COLOR_ATTACHMENT0] = tex;
    physical_layer[att - GL_COLOR_ATTACHMENT0] = layer;
}
static void fake_fbtex(GLenum, GLenum att, GLuint tex, GLint) {
    physical[att - GL_COLOR_ATTACHMENT0] = tex;
}
static void fake_drawbuffers(GLsizei n, const GLenum* b) { draw_list.assign(b, b + n); }
static void fake_getintegerv(GLenum pname, GLint* v) {
    *v = (pname == GL_MAX_COLOR_ATTACHMENTS || pname == GL_MAX_DRAW_BUFFERS) ? 8 : 0;
}
static void fake_deletefb(GLsizei, const GLuint*) {}
static GLenum last_read_buf = 0;
static void fake_readbuffer(GLenum src) { last_read_buf = src; }
static GLenum fake_checkfb(GLenum) { return GL_FRAMEBUFFER_COMPLETE; }
static GLenum fake_geterror() { return GL_NO_ERROR; }
static void fake_blit(GLint,GLint,GLint,GLint,GLint,GLint,GLint,GLint,GLbitfield,GLenum) {}

static int fails = 0;
static void expect(const char* what, GLuint got, GLuint want) {
    if (got != want) { printf("  FAIL %-50s physical=%u expected=%u\n", what, got, want); ++fails; }
}

int main() {
    GLES.glBindFramebuffer       = fake_bind_fb;
    GLES.glFramebufferTexture2D  = fake_fbtex2d;
    GLES.glFramebufferRenderbuffer = fake_fbrb;
    GLES.glFramebufferTextureLayer = fake_fblayer;
    GLES.glFramebufferTexture    = fake_fbtex;
    GLES.glDrawBuffers           = fake_drawbuffers;
    GLES.glGetIntegerv           = fake_getintegerv;
    GLES.glDeleteFramebuffers    = fake_deletefb;
    GLES.glReadBuffer            = fake_readbuffer;
    GLES.glCheckFramebufferStatus= fake_checkfb;
    GLES.glGetError              = fake_geterror;
    GLES.glBlitFramebuffer       = fake_blit;

    glBindFramebuffer(GL_FRAMEBUFFER, 7);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 100, 0); // colortex0
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, 101, 0); // colortex1
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT2, GL_TEXTURE_2D, 102, 0); // colortex2

    printf("1. identity order leaves everything alone\n");
    { GLenum b[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1}; glDrawBuffers(2, b); }
    expect("slot0 holds colortex0", physical[0], 100);
    expect("slot1 holds colortex1", physical[1], 101);

    printf("2. swap: slot0 must receive colortex1, slot1 colortex0\n");
    { GLenum b[] = {GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT0}; glDrawBuffers(2, b); }
    expect("slot0 holds colortex1", physical[0], 101);
    expect("slot1 holds colortex0", physical[1], 100);

    printf("3. back to identity -- the regression a75f818 half-fixed\n");
    { GLenum b[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1}; glDrawBuffers(2, b); }
    expect("slot0 back to colortex0", physical[0], 100);
    expect("slot1 back to colortex1", physical[1], 101);

    printf("4. single non-identity target -- the destination-victim case\n");
    { GLenum b[] = {GL_COLOR_ATTACHMENT1}; glDrawBuffers(1, b); }
    expect("slot0 holds colortex1", physical[0], 101);
    { GLenum b[] = {GL_COLOR_ATTACHMENT0}; glDrawBuffers(1, b); }
    expect("slot0 back to colortex0", physical[0], 100);
    expect("slot1 back to colortex1", physical[1], 101);

    printf("5. shuffle -> different shuffle, without an identity in between\n");
    { GLenum b[] = {GL_COLOR_ATTACHMENT2}; glDrawBuffers(1, b); }
    expect("slot0 holds colortex2", physical[0], 102);
    { GLenum b[] = {GL_COLOR_ATTACHMENT1}; glDrawBuffers(1, b); }
    expect("slot0 holds colortex1", physical[0], 101);
    expect("slot2 back to colortex2", physical[2], 102);

    printf("6. a renderbuffer attachment survives a call that must not move it\n");
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, 900);
    { GLenum b[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1}; glDrawBuffers(2, b); }
    expect("slot0 still the renderbuffer", physical[0], 900);

    printf("7. a record survives the table growing under it\n");
    // Every scenario above uses one framebuffer, so until here nothing had ever
    // made the table grow. Sixty-four more names take it through several
    // rehashes and then come back to fbo 7, which must still know its home
    // attachments.
    //
    // This does not reproduce a reference held across an insert -- the case the
    // unique_ptr in the table exists for. It passes with or without it, because
    // no path in framebuffer.cpp currently keeps a framebuffer_t& while asking
    // for a different name; the pointer there is precaution, not load-bearing.
    // What this does catch is a record being lost or corrupted by the growth
    // itself, which nothing else covers.
    for (GLuint extra = 100; extra < 164; ++extra) {
        glBindFramebuffer(GL_FRAMEBUFFER, extra);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 7000 + extra, 0);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 7);
    physical.clear();
    { GLenum b[] = {GL_COLOR_ATTACHMENT1}; glDrawBuffers(1, b); }
    expect("slot0 holds colortex1 after 64 inserts", physical[0], 101);
    { GLenum b[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1}; glDrawBuffers(2, b); }
    // Scenario 6 left a renderbuffer on attachment 0, so that is what home means
    // here -- and getting it back is the whole point: the record still knows.
    expect("slot0 restored to the renderbuffer", physical[0], 900);
    expect("slot1 restored to colortex1", physical[1], 101);

    printf("8. deleting the framebuffer drops its record\n");
    { GLuint fb = 7; glDeleteFramebuffers(1, &fb); }
    glBindFramebuffer(GL_FRAMEBUFFER, 7);          // driver recycles the name
    physical.clear();
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, 555);
    { GLenum b[] = {GL_COLOR_ATTACHMENT0}; glDrawBuffers(1, b); }
    expect("recycled name did not inherit colortex0", physical[0], 555);

    printf("9. default framebuffer maps desktop GL_BACK_LEFT/GL_FRONT_LEFT to GL_BACK\n");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    {
        GLenum b[] = {GL_BACK_LEFT};
        glDrawBuffers(1, b);
    }
    expect("FBO 0 glDrawBuffers(GL_BACK_LEFT) -> GL_BACK", draw_list.empty() ? 0 : draw_list[0], GL_BACK);
    glDrawBuffer(GL_FRONT_LEFT);
    expect("FBO 0 glDrawBuffer(GL_FRONT_LEFT) -> GL_BACK", draw_list.empty() ? 0 : draw_list[0], GL_BACK);
    glDrawBuffer(GL_NONE);
    expect("FBO 0 glDrawBuffer(GL_NONE) -> GL_NONE", draw_list.empty() ? 0 : draw_list[0], GL_NONE);
    glReadBuffer(GL_BACK_LEFT);
    expect("FBO 0 glReadBuffer(GL_BACK_LEFT) -> GL_BACK", last_read_buf, GL_BACK);

    printf("10. GL_EXT_framebuffer_object aliases share core state and handle 1D/3D\n");
    physical.clear();
    physical_target.clear();
    physical_layer.clear();
    glBindFramebufferEXT(GL_FRAMEBUFFER, 42);
    expect("glBindFramebufferEXT bound FBO 42", bound_draw_fb, 42);
    glFramebufferTexture1DEXT(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_1D, 201, 0);
    expect("1D EXT attaches texture 201", physical[0], 201);
    expect("1D EXT maps GL_TEXTURE_1D -> GL_TEXTURE_2D", physical_target[0], GL_TEXTURE_2D);
    glFramebufferTexture3DEXT(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_3D, 202, 0, 5);
    expect("3D EXT attaches texture 202", physical[1], 202);
    expect("3D EXT forwards zoffset=5 to layer", static_cast<GLuint>(physical_layer[1]), 5);
    glFramebufferRenderbufferEXT(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT2, GL_RENDERBUFFER, 203);
    expect("renderbuffer EXT attaches 203", physical[2], 203);
    expect("glCheckFramebufferStatusEXT complete", glCheckFramebufferStatusEXT(GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);

    // Shuffling draw buffers must preserve attachments recorded through *EXT entry points.
    {
        GLenum b[] = {GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT0};
        glDrawBuffers(2, b);
    }
    expect("shuffle moves 3D EXT texture 202 to slot 0", physical[0], 202);
    expect("shuffle preserves 3D zoffset=5 on slot 0", static_cast<GLuint>(physical_layer[0]), 5);
    expect("shuffle moves 1D EXT texture 201 to slot 1", physical[1], 201);
    expect("shuffle preserves 1D->2D target on slot 1", physical_target[1], GL_TEXTURE_2D);

    // Invalid textarget must set GL_INVALID_OPERATION and not overwrite the attachment.
    last_gl_error = GL_NO_ERROR;
    glFramebufferTexture1DEXT(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 999, 0);
    expect("1D EXT rejects GL_TEXTURE_2D", last_gl_error, GL_INVALID_OPERATION);
    expect("1D EXT error leaves physical[0] unmodified", physical[0], 202);
    expect("1D EXT error leaves physical[1] unmodified", physical[1], 201);
    last_gl_error = GL_NO_ERROR;
    glFramebufferTexture3DEXT(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, 999, 0, 1);
    expect("3D EXT rejects GL_TEXTURE_2D", last_gl_error, GL_INVALID_OPERATION);
    expect("3D EXT error leaves physical[0] unmodified", physical[0], 202);
    expect("3D EXT error leaves physical[1] unmodified", physical[1], 201);
    {
        GLuint fb = 42;
        glDeleteFramebuffersEXT(1, &fb);
    }
    expect("glDeleteFramebuffersEXT unbinds active FBO", bound_draw_fb, 0);

    printf("11. renderbuffer internal format conversion maps desktop unsized formats\n");
    expect("GL_RGBA -> GL_RGBA8", mg_convert_renderbuffer_internal_format(GL_RGBA), GL_RGBA8);
    expect("GL_RGB -> GL_RGB8", mg_convert_renderbuffer_internal_format(GL_RGB), GL_RGB8);
    expect("GL_RED -> GL_R8", mg_convert_renderbuffer_internal_format(GL_RED), GL_R8);
    expect("GL_RG -> GL_RG8", mg_convert_renderbuffer_internal_format(GL_RG), GL_RG8);
    expect("GL_DEPTH_COMPONENT -> GL_DEPTH_COMPONENT24",
           mg_convert_renderbuffer_internal_format(GL_DEPTH_COMPONENT), GL_DEPTH_COMPONENT24);
    expect("GL_DEPTH_COMPONENT32 -> GL_DEPTH_COMPONENT24",
           mg_convert_renderbuffer_internal_format(GL_DEPTH_COMPONENT32), GL_DEPTH_COMPONENT24);
    expect("GL_DEPTH_STENCIL -> GL_DEPTH24_STENCIL8",
           mg_convert_renderbuffer_internal_format(GL_DEPTH_STENCIL), GL_DEPTH24_STENCIL8);
    expect("GL_STENCIL_INDEX -> GL_STENCIL_INDEX8",
           mg_convert_renderbuffer_internal_format(GL_STENCIL_INDEX), GL_STENCIL_INDEX8);
    expect("GL_STENCIL_INDEX4 -> GL_STENCIL_INDEX8",
           mg_convert_renderbuffer_internal_format(GL_STENCIL_INDEX4), GL_STENCIL_INDEX8);
    expect("sized GL_RGBA16F preserved",
           mg_convert_renderbuffer_internal_format(GL_RGBA16F), GL_RGBA16F);
    expect("sized GL_DEPTH_COMPONENT32F preserved",
           mg_convert_renderbuffer_internal_format(GL_DEPTH_COMPONENT32F), GL_DEPTH_COMPONENT32F);

    printf("\n%s (%d failures)\n", fails ? "FAILED" : "all checks passed", fails);
    return fails != 0;
}
