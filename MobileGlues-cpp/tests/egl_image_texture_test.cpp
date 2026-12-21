// Host harness for glEGLImageTargetTexture2DOES lazy metadata invalidation
// and MultiBindWrapper glBindImageTextures lazy internal-format resolution.
#include <cstdio>
#include <map>
#include <vector>

#include <GL/gl.h>
#include <GL/glext.h>

#include "config/settings.h"
#include "gl/ExtWrappers/MultiBindWrapper.h"
#include "gl/framebuffer.h"
#include "gl/mg.h"
#include "gl/texture.h"
#include "gl/transfer.h"
#include "gles/loader.h"

// Externals referenced by texture.cpp and MultiBindWrapper.cpp.
struct gles_func_t g_gles_func{};
struct gles_caps_t g_gles_caps{};
global_settings_t global_settings{};
gl_state_s g_default_gl_state{};
thread_local gl_state_t gl_state = &g_default_gl_state;
static hardware_s g_hw{320, false};
hardware_t hardware = &g_hw;

static GLenum g_last_frontend_error = GL_NO_ERROR;
void mg_set_gl_error(GLenum err) { g_last_frontend_error = err; }
extern "C" void write_log(const char*, ...) {}
int __android_log_print(int, const char*, const char*, ...) { return 0; }
const char* glEnumToString(GLenum) { return "GL_ENUM"; }
void set_gl_state_proxy_width(GLsizei v) { gl_state->proxy_width = v; }
void set_gl_state_proxy_height(GLsizei v) { gl_state->proxy_height = v; }
void set_gl_state_proxy_intformat(GLenum v) { gl_state->proxy_intformat = v; }
void set_gl_state_current_tex_unit(GLuint v) { gl_state->current_tex_unit = v; }
GLenum map_tex_target(GLenum target) { return target; }
GLenum pname_convert(GLenum pname) { return pname; }

// Minimal transfer / FSR stubs for texture.cpp.
mg_fsr_read_scope_t::mg_fsr_read_scope_t() = default;
mg_fsr_read_scope_t::~mg_fsr_read_scope_t() = default;
GLenum mg_convert_renderbuffer_internal_format(GLenum fmt) { return fmt; }
bool mg_upload_has_data(const void* pixels) { return pixels != nullptr; }
mg_upload_fix_t::mg_upload_fix_t(GLsizei, GLsizei, GLsizei, GLenum format_in, GLenum type_in,
                                 const void* pixels_in, GLenum, bool)
    : format(format_in), type(type_in), pixels(pixels_in), has_data_(pixels_in != nullptr) {}
mg_upload_fix_t::~mg_upload_fix_t() = default;
extern "C" bool mg_readback_pair_supported(GLenum, GLenum) { return true; }
extern "C" bool mg_transfer_readback(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*) { return false; }

// Minimal frontend wrappers called by texture.cpp / MultiBindWrapper.cpp.
extern "C" {
void glGetIntegerv(GLenum pname, GLint* params) {
    if (GLES.glGetIntegerv) GLES.glGetIntegerv(pname, params);
}
void glGenFramebuffers(GLsizei n, GLuint* fbs) {
    for (GLsizei i = 0; i < n; ++i) fbs[i] = 100 + i;
}
void glDeleteFramebuffers(GLsizei, const GLuint*) {}
void glBindFramebuffer(GLenum, GLuint) {}
void glFramebufferTexture2D(GLenum, GLenum, GLenum, GLuint, GLint) {}
GLenum glCheckFramebufferStatus(GLenum) { return GL_FRAMEBUFFER_COMPLETE; }
void glReadBuffer(GLenum) {}
void glBindSampler(GLuint, GLuint) {}
void glBindVertexBuffer(GLuint, GLuint, GLintptr, GLsizei) {}
}

// Recorded calls from glBindImageTexture (called by glBindImageTextures).
struct ImageBindCall {
    GLuint unit;
    GLuint texture;
    GLenum format;
};
static std::vector<ImageBindCall> g_image_binds;
extern "C" void glBindImageTexture(GLuint unit, GLuint texture, GLint, GLboolean, GLint, GLenum, GLenum format) {
    g_image_binds.push_back({unit, texture, format});
}

// Per-context binding hook defined in texture.cpp.
void mg_texture_bind_context(unsigned long long ctx_id, unsigned long long group_id);

// --- Fake GLES driver ---
static GLuint g_driver_bound_2d = 0;
static std::map<GLuint, GLint> g_driver_internal_format;
static int g_egl_image_calls = 0;
static GLeglImageOES g_last_egl_image = nullptr;
static int g_get_tex_level_param_calls = 0;
static int g_get_error_calls = 0;
static int g_copy_tex_sub_calls = 0;

static void fake_bind_texture(GLenum target, GLuint tex) {
    if (target == GL_TEXTURE_2D) g_driver_bound_2d = tex;
}
static void fake_active_texture(GLenum) {}
static void fake_tex_image_2d(GLenum, GLint, GLint internalformat, GLsizei, GLsizei, GLint, GLenum, GLenum,
                              const void*) {
    g_driver_internal_format[g_driver_bound_2d] = internalformat;
}
static void fake_egl_image_target_2d(GLenum, GLeglImageOES img) {
    ++g_egl_image_calls;
    g_last_egl_image = img;
}
static void fake_get_tex_level_param_iv(GLenum, GLint, GLenum pname, GLint* params) {
    ++g_get_tex_level_param_calls;
    if (pname == GL_TEXTURE_INTERNAL_FORMAT) {
        auto it = g_driver_internal_format.find(g_driver_bound_2d);
        *params = (it != g_driver_internal_format.end()) ? it->second : 0;
    } else {
        *params = 0;
    }
}
static GLenum fake_get_error() {
    ++g_get_error_calls;
    return GL_NO_ERROR;
}
static void fake_copy_tex_sub_2d(GLenum, GLint, GLint, GLint, GLint, GLint, GLsizei, GLsizei) {
    ++g_copy_tex_sub_calls;
}
static void fake_get_integerv(GLenum pname, GLint* params) {
    if (pname == GL_TEXTURE_BINDING_2D) {
        *params = static_cast<GLint>(g_driver_bound_2d);
    } else {
        *params = 0;
    }
}

static int g_fails = 0;
static void check(const char* what, bool cond) {
    if (!cond) {
        std::printf("  FAIL %s\n", what);
        ++g_fails;
    }
}

int main() {
    global_settings.fsr1_setting = FSR1_Quality_Preset::Disabled;
    GLES.glBindTexture = fake_bind_texture;
    GLES.glActiveTexture = fake_active_texture;
    GLES.glTexImage2D = fake_tex_image_2d;
    GLES.glEGLImageTargetTexture2DOES = fake_egl_image_target_2d;
    GLES.glGetTexLevelParameteriv = fake_get_tex_level_param_iv;
    GLES.glGetError = fake_get_error;
    GLES.glCopyTexSubImage2D = fake_copy_tex_sub_2d;
    GLES.glGetIntegerv = fake_get_integerv;

    // Select a tracked context so mg_driver_texture_binding() is active.
    mg_texture_bind_context(1, 1);

    std::printf("1. glEGLImageTargetTexture2DOES issues 0 sync queries and invalidates stale metadata\n");
    glBindTexture(GL_TEXTURE_2D, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, 640, 480, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    TextureObject* tex1 = mgGetTexObjectByID(1);
    check("tex1 seeded with stale width", tex1 != nullptr && tex1->width == 640);
    check("tex1 seeded with stale height", tex1 != nullptr && tex1->height == 480);
    check("tex1 seeded with stale depth format", tex1 != nullptr && tex1->internal_format == GL_DEPTH_COMPONENT24);

    g_egl_image_calls = 0;
    g_get_tex_level_param_calls = 0;
    g_get_error_calls = 0;
    g_driver_internal_format[1] = GL_RGBA8;
    GLeglImageOES imgA = reinterpret_cast<GLeglImageOES>(0x1001);
    glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, imgA);

    check("forwarded to backend glEGLImageTargetTexture2DOES", g_egl_image_calls == 1 && g_last_egl_image == imgA);
    check("0 glGetTexLevelParameteriv round-trips", g_get_tex_level_param_calls == 0);
    check("0 glGetError round-trips", g_get_error_calls == 0);
    check("tex1 width invalidated to 0", tex1->width == 0);
    check("tex1 height invalidated to 0", tex1->height == 0);
    check("tex1 internal_format invalidated to 0", tex1->internal_format == 0);
    check("tex1 depth set to 1", tex1->depth == 1);
    check("tex1 target stays TEXTURE_2D", tex1->target == TextureTarget::TEXTURE_2D);

    std::printf("2. glCopyTexSubImage2D and glBindImageTextures lazily query and cache internal_format\n");
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, 32, 32);
    check("glCopyTexSubImage2D lazily queried once", g_get_tex_level_param_calls == 1);
    check("glCopyTexSubImage2D cached GL_RGBA8", tex1->internal_format == GL_RGBA8);
    check("glCopyTexSubImage2D took colour path", g_copy_tex_sub_calls == 1);

    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, 32, 32);
    check("second glCopyTexSubImage2D hit cache (0 extra queries)", g_get_tex_level_param_calls == 1);

    // Prepare T2 backed by an EGLImage while T3 is the currently bound texture.
    glBindTexture(GL_TEXTURE_2D, 2);
    g_driver_internal_format[2] = GL_RGBA16F;
    GLeglImageOES imgB = reinterpret_cast<GLeglImageOES>(0x2002);
    glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, imgB);
    TextureObject* tex2 = mgGetTexObjectByID(2);
    check("tex2 internal_format invalidated to 0", tex2 != nullptr && tex2->internal_format == 0);

    glBindTexture(GL_TEXTURE_2D, 3);
    check("driver currently holds tex3", g_driver_bound_2d == 3);

    g_image_binds.clear();
    g_get_tex_level_param_calls = 0;
    const GLuint tex2Name = 2;
    glBindImageTextures(0, 1, &tex2Name);
    check("glBindImageTextures lazily queried once", g_get_tex_level_param_calls == 1);
    check("glBindImageTextures restored driver binding to tex3", g_driver_bound_2d == 3);
    check("glBindImageTextures cached GL_RGBA16F on tex2", tex2->internal_format == GL_RGBA16F);
    check("glBindImageTextures passed GL_RGBA16F", g_image_binds.size() == 1 && g_image_binds[0].format == GL_RGBA16F);

    glBindImageTextures(0, 1, &tex2Name);
    check("second glBindImageTextures hit cache (0 extra queries)", g_get_tex_level_param_calls == 1);

    std::printf("3. rebind / resize invalidates stale format; null image preserves state\n");
    glBindTexture(GL_TEXTURE_2D, 2);
    g_driver_internal_format[2] = GL_RGB10_A2;
    g_get_tex_level_param_calls = 0;
    g_get_error_calls = 0;
    GLeglImageOES imgC = reinterpret_cast<GLeglImageOES>(0x3003);
    glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, imgC);
    check("rebind made 0 sync queries", g_get_tex_level_param_calls == 0 && g_get_error_calls == 0);
    check("rebind invalidated stale GL_RGBA16F", tex2->internal_format == 0);

    g_image_binds.clear();
    glBindImageTextures(0, 1, &tex2Name);
    check("post-rebind glBindImageTextures fetched fresh GL_RGB10_A2",
          g_get_tex_level_param_calls == 1 && g_image_binds.size() == 1 && g_image_binds[0].format == GL_RGB10_A2);

    g_get_tex_level_param_calls = 0;
    g_get_error_calls = 0;
    glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, nullptr);
    check("null image made 0 sync queries", g_get_tex_level_param_calls == 0 && g_get_error_calls == 0);
    check("null image left cached metadata intact", tex2->internal_format == GL_RGB10_A2);

    if (g_fails != 0) {
        std::printf("\n%d failure(s)\n", g_fails);
        return 1;
    }
    std::printf("All egl_image_texture_test checks passed.\n");
    return 0;
}
