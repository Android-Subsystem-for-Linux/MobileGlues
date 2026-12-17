// MobileGlues - gl/shader.cpp
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v2.1:
//   https://www.gnu.org/licenses/old-licenses/lgpl-2.1.txt
// SPDX-License-Identifier: LGPL-2.1-only
// End of Source File Header

#include <cctype>
#include <mutex>
#include "shader.h"

#include <GL/gl.h>
#include "log.h"
#include "program.h"
#include "../gles/loader.h"
#include "../includes.h"
#include "glsl/glsl_for_es.h"
#include "../config/settings.h"
#include "FSR1/FSR1.h"

#define DEBUG 0

struct shader_t shaderInfo;

UnorderedMap<GLuint, bool> shader_map_is_sampler_buffer_emulated;

// The uniform initialisers stripped from each translated shader, applied by
// glLinkProgram once a program using the shader links. A shader without any has
// no entry.
UnorderedMap<GLuint, std::vector<uniform_default_t>> shader_uniform_defaults;

// Original desktop GLSL source passed to glShaderSource so glGetShaderiv(
// GL_SHADER_SOURCE_LENGTH) and glGetShaderSource return what the application
// uploaded rather than the translated ESSL length/text.
static std::mutex shader_original_sources_mutex;
static UnorderedMap<GLuint, std::string> shader_original_sources;

// Cached shader type populated in glCreateShader so glShaderSource and
// glAttachShader do not pay a synchronous GLES.glGetShaderiv(GL_SHADER_TYPE)
// round trip for every shader.
static std::mutex shader_types_mutex;
static UnorderedMap<GLuint, GLenum> shader_types;

GLenum mg_get_shader_type(GLuint shader) {
    if (shader != 0) {
        std::lock_guard<std::mutex> lock(shader_types_mutex);
        auto it = shader_types.find(shader);
        if (it != shader_types.end()) {
            return it->second;
        }
    }
    GLint type = 0;
    GLES.glGetShaderiv(shader, GL_SHADER_TYPE, &type);
    if (shader != 0 && type != 0) {
        std::lock_guard<std::mutex> lock(shader_types_mutex);
        shader_types[shader] = static_cast<GLenum>(type);
    }
    return static_cast<GLenum>(type);
}

bool can_run_essl3(unsigned int esversion, const char* glsl) {
    if (strncmp(glsl, "#version 100", 12) == 0) {
        return true;
    }

    unsigned int glsl_version = 0;
    if (strncmp(glsl, "#version 300 es", 15) == 0) {
        glsl_version = 300;
    } else if (strncmp(glsl, "#version 310 es", 15) == 0) {
        glsl_version = 310;
    } else if (strncmp(glsl, "#version 320 es", 15) == 0) {
        glsl_version = 320;
    } else {
        return false;
    }
    return esversion >= glsl_version;
}

bool is_direct_shader(const char* glsl) {
    bool es3_ability = can_run_essl3(hardware->es_version, glsl);
    return es3_ability;
}

bool check_if_sampler_buffer_used(std::string str) {
    return str.find("samplerBuffer") != std::string::npos;
}

void glShaderSource(GLuint shader, GLsizei count, const GLchar* const* string, const GLint* length) {
    LOG()
    shaderInfo.id = 0;
    shaderInfo.converted = "";
    shaderInfo.frag_data_changed_converted.clear();
    shaderInfo.frag_data_changed = 0;
    shader_uniform_defaults.erase(shader);
    size_t l = 0;
    for (int i = 0; i < count; i++)
        l += (length && length[i] >= 0) ? length[i] : strlen(string[i]);
    std::string glsl_src, essl_src;
    glsl_src.reserve(l + 1);
    if (length) {
        for (int i = 0; i < count; i++) {
            if (length[i] >= 0)
                glsl_src += std::string_view(string[i], length[i]);
            else
                glsl_src += string[i];
        }
    } else {
        for (int i = 0; i < count; i++) {
            glsl_src += string[i];
        }
    }

    bool is_sampler_buffer_emulated = hardware->emulate_texture_buffer && check_if_sampler_buffer_used(glsl_src);

    if (is_direct_shader(glsl_src.c_str())) {
        LOG_D("[INFO] [Shader] Direct shader source: ")
        LOG_D("%s", glsl_src.c_str())
        essl_src = glsl_src;
    } else {
        int glsl_version = getGLSLVersion(glsl_src.c_str());
        LOG_D("[INFO] [Shader] Shader source: ")
        LOG_D("%s", glsl_src.c_str())
        GLenum shaderType = mg_get_shader_type(shader);
        int return_code = 0;
        std::vector<uniform_default_t> uniform_defaults;
        essl_src = GLSLtoGLSLES(glsl_src.c_str(), shaderType, hardware->es_version, glsl_version, return_code,
                                &uniform_defaults);

        if (essl_src.empty()) {
            LOG_E("Failed to convert shader %d.", shader)
            return;
        }
        if (!uniform_defaults.empty()) {
            LOG_D("[INFO] [Shader] %zu uniform default(s) kept for shader %u", uniform_defaults.size(), shader)
            shader_uniform_defaults[shader] = std::move(uniform_defaults);
        }
        LOG_D("\n[INFO] [Shader] Converted Shader source: \n%s", essl_src.c_str())
    }
    if (!essl_src.empty()) {
        {
            std::lock_guard<std::mutex> lock(shader_original_sources_mutex);
            shader_original_sources[shader] = glsl_src;
        }
        shaderInfo.id = shader;
        shaderInfo.converted = essl_src;
        const char* converted = essl_src.c_str();
        GLES.glShaderSource(shader, 1, &converted, nullptr);
        if (hardware->emulate_texture_buffer)
            shader_map_is_sampler_buffer_emulated[shader] = is_sampler_buffer_emulated;
    } else
        LOG_E("Failed to convert glsl.")
    CHECK_GL_ERROR
}

void glGetShaderiv(GLuint shader, GLenum pname, GLint* params) {
    LOG()
    GLES.glGetShaderiv(shader, pname, params);
    if (pname == GL_SHADER_SOURCE_LENGTH && params != nullptr) {
        bool found = false;
        GLint len = 0;
        {
            std::lock_guard<std::mutex> lock(shader_original_sources_mutex);
            auto it = shader_original_sources.find(shader);
            if (it != shader_original_sources.end()) {
                len = it->second.empty() ? 0 : static_cast<GLint>(it->second.size() + 1);
                found = true;
            }
        }
        if (found) {
            *params = len;
            CHECK_GL_ERROR
            return;
        }
    }
    if (global_settings.ignore_error >= IgnoreErrorLevel::Partial && pname == GL_COMPILE_STATUS && !*params) {
        GLchar infoLog[512];
        GLES.glGetShaderInfoLog(shader, 512, nullptr, infoLog);
        LOG_W_FORCE("Shader %d compilation failed: \n%s", shader, infoLog)
        LOG_W_FORCE("Now try to cheat.")
        *params = GL_TRUE;
    }
    CHECK_GL_ERROR
}

void glGetShaderSource(GLuint shader, GLsizei bufSize, GLsizei* length, GLchar* source) {
    LOG()
    bool found = false;
    {
        std::lock_guard<std::mutex> lock(shader_original_sources_mutex);
        auto it = shader_original_sources.find(shader);
        if (it != shader_original_sources.end()) {
            found = true;
            if (bufSize == 0 || (bufSize > 0 && source == nullptr)) {
                if (length != nullptr) *length = 0;
                return;
            }
            if (bufSize > 0) {
                const std::string& orig = it->second;
                const size_t copy_len = std::min(orig.size(), static_cast<size_t>(bufSize - 1));
                if (copy_len > 0) {
                    memcpy(source, orig.data(), copy_len);
                }
                source[copy_len] = '\0';
                if (length != nullptr) {
                    *length = static_cast<GLsizei>(copy_len);
                }
                return;
            }
        }
    }
    if (found) {
        mg_set_gl_error(GL_INVALID_VALUE);
        return;
    }
    GLES.glGetShaderSource(shader, bufSize, length, source);
    CHECK_GL_ERROR
}

void glDeleteShader(GLuint shader) {
    LOG()
    if (shader != 0) {
        {
            std::lock_guard<std::mutex> lock(shader_original_sources_mutex);
            shader_original_sources.erase(shader);
        }
        {
            std::lock_guard<std::mutex> lock(shader_types_mutex);
            shader_types.erase(shader);
        }
        shader_uniform_defaults.erase(shader);
        shader_map_is_sampler_buffer_emulated.erase(shader);
    }
    GLES.glDeleteShader(shader);
    CHECK_GL_ERROR
}

#ifndef __APPLE__
extern "C" {
GLAPI GLAPIENTRY void glGetShaderSourceARB(GLuint shader, GLsizei bufSize, GLsizei* length, GLchar* source)
    __attribute__((alias("glGetShaderSource")));
GLAPI GLAPIENTRY void glDeleteShaderARB(GLuint shader) __attribute__((alias("glDeleteShader")));
}
#endif

GLuint glCreateShader(GLenum shaderType) {
    if (global_settings.fsr1_setting != FSR1_Quality_Preset::Disabled && !fsrInitialized) {
        InitFSRResources();
    }

    LOG()
    LOG_D("glCreateShader(%s)", glEnumToString(shaderType))
    GLuint shader = GLES.glCreateShader(shaderType);
    if (shader != 0) {
        {
            std::lock_guard<std::mutex> lock(shader_types_mutex);
            shader_types[shader] = shaderType;
        }
        if (hardware->emulate_texture_buffer) shader_map_is_sampler_buffer_emulated[shader] = false;
    }
    CHECK_GL_ERROR
    return shader;
}