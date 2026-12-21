// MobileGlues - gl/program.cpp
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v2.1:
//   https://www.gnu.org/licenses/old-licenses/lgpl-2.1.txt
// SPDX-License-Identifier: LGPL-2.1-only
// End of Source File Header

#include <regex.h>
#include "GL/glext.h"
#include "GLES3/gl32.h"
#include "log.h"
#include "shader.h"
#include "program.h"
#include <algorithm>
#include <cstring>
#include <iostream>
#include <memory>
#include <mutex>
#include <regex>
#include <unordered_set>
#include <vector>
#include "../config/settings.h"
#include "../egl/context.h"
#include "drawing.h"
#include "glsl/uniform_defaults.h"

#define DEBUG 0

namespace {

enum class ShouldGenerateFSState : int {
    Never = 0,
    Maybe = 1,
    Unknown = 2
};

struct CachedSamplerEntry {
    uint64_t generation = 0;
    SamplerInfo info{};
};

// Shaders and programs are shared across an EGL share group, never across
// unrelated contexts. Keeping every GLuint-keyed shader/program map inside a
// per-share-group record protected by one mutex eliminates both cross-context
// GLuint collisions and concurrent hash-map races.
struct ShaderProgramGroup {
    UnorderedMap<GLuint, GLenum> shader_types;
    UnorderedMap<GLuint, std::string> shader_original_sources;
    UnorderedMap<GLuint, std::vector<uniform_default_t>> shader_uniform_defaults;
    UnorderedMap<GLuint, bool> shader_is_sampler_buffer_emulated;
    std::unordered_set<GLuint> shader_delete_pending;
    UnorderedMap<GLuint, uint32_t> shader_attach_count;

    UnorderedMap<GLuint, std::vector<GLuint>> program_attached_shaders;
    UnorderedMap<GLuint, ShouldGenerateFSState> program_should_generate_fs;
    UnorderedMap<GLuint, bool> program_is_sampler_buffer_emulated;
    UnorderedMap<GLuint, CachedSamplerEntry> sampler_cache_for_sampler_buffer;
    UnorderedMap<unsigned, GLuint> default_fs_map;
    uint64_t next_sampler_gen = 1;
};

std::mutex& shader_program_mutex() {
    static std::mutex m;
    return m;
}

UnorderedMap<uint64_t, std::unique_ptr<ShaderProgramGroup>>& shader_program_groups() {
    static UnorderedMap<uint64_t, std::unique_ptr<ShaderProgramGroup>> m;
    return m;
}

uint64_t current_share_group_id() {
    return (g_current_ctx != nullptr && g_current_ctx->share_group != nullptr) ? g_current_ctx->share_group->id : 0;
}

ShaderProgramGroup& get_group_locked(uint64_t group_id) {
    auto& slot = shader_program_groups()[group_id];
    if (!slot) {
        slot = std::make_unique<ShaderProgramGroup>();
    }
    return *slot;
}

ShaderProgramGroup* find_group_locked(uint64_t group_id) {
    auto& groups = shader_program_groups();
    auto it = groups.find(group_id);
    return (it == groups.end()) ? nullptr : it->second.get();
}

void erase_shader_locked(ShaderProgramGroup& g, GLuint shader) {
    g.shader_original_sources.erase(shader);
    g.shader_types.erase(shader);
    g.shader_uniform_defaults.erase(shader);
    g.shader_is_sampler_buffer_emulated.erase(shader);
    g.shader_delete_pending.erase(shader);
    g.shader_attach_count.erase(shader);
}

void release_shader_attachment_locked(ShaderProgramGroup& g, GLuint shader) {
    auto it = g.shader_attach_count.find(shader);
    if (it == g.shader_attach_count.end()) return;
    if (it->second > 1) {
        --it->second;
        return;
    }
    g.shader_attach_count.erase(it);
    if (g.shader_delete_pending.find(shader) != g.shader_delete_pending.end()) {
        erase_shader_locked(g, shader);
    }
}

void detach_all_shaders_for_program_locked(ShaderProgramGroup& g, GLuint program) {
    auto it = g.program_attached_shaders.find(program);
    if (it == g.program_attached_shaders.end()) return;
    for (GLuint shader : it->second) {
        release_shader_attachment_locked(g, shader);
    }
}

std::string build_default_fs_source(unsigned es_version) {
    std::ostringstream ss;
    ss << "#version " << es_version << " es\n";
    ss << "precision mediump float;\n\n";
    ss << "out vec4 fragColor;\n\n";
    ss << "void main() {\n";
    ss << "    fragColor = vec4(1.0, 1.0, 1.0, 1.0);\n";
    ss << "}\n";
    return ss.str();
}

} // namespace

void mg_shader_program_forget_group(unsigned long long group_id) {
    if (group_id == 0) return;
    std::lock_guard<std::mutex> lock(shader_program_mutex());
    shader_program_groups().erase(group_id);
}

void mg_shader_record_create(GLuint shader, GLenum shaderType, bool trackSamplerBuffer) {
    if (shader == 0) return;
    const uint64_t group_id = current_share_group_id();
    std::lock_guard<std::mutex> lock(shader_program_mutex());
    ShaderProgramGroup& g = get_group_locked(group_id);
    erase_shader_locked(g, shader);
    g.shader_types[shader] = shaderType;
    if (trackSamplerBuffer) {
        g.shader_is_sampler_buffer_emulated[shader] = false;
    }
}

GLenum mg_shader_lookup_type(GLuint shader) {
    if (shader == 0) return 0;
    const uint64_t group_id = current_share_group_id();
    std::lock_guard<std::mutex> lock(shader_program_mutex());
    ShaderProgramGroup* g = find_group_locked(group_id);
    if (!g) return 0;
    auto it = g->shader_types.find(shader);
    return (it != g->shader_types.end()) ? it->second : 0;
}

void mg_shader_cache_type(GLuint shader, GLenum shaderType) {
    if (shader == 0 || shaderType == 0) return;
    const uint64_t group_id = current_share_group_id();
    std::lock_guard<std::mutex> lock(shader_program_mutex());
    ShaderProgramGroup& g = get_group_locked(group_id);
    g.shader_types[shader] = shaderType;
}

void mg_shader_clear_uniform_defaults(GLuint shader) {
    if (shader == 0) return;
    const uint64_t group_id = current_share_group_id();
    std::lock_guard<std::mutex> lock(shader_program_mutex());
    ShaderProgramGroup* g = find_group_locked(group_id);
    if (!g) return;
    g->shader_uniform_defaults.erase(shader);
}

void mg_shader_record_source(GLuint shader, std::string original_source,
                             std::vector<uniform_default_t> uniform_defaults, bool trackSamplerBuffer,
                             bool isSamplerBufferEmulated) {
    if (shader == 0) return;
    const uint64_t group_id = current_share_group_id();
    std::lock_guard<std::mutex> lock(shader_program_mutex());
    ShaderProgramGroup& g = get_group_locked(group_id);
    g.shader_original_sources[shader] = std::move(original_source);
    if (!uniform_defaults.empty()) {
        g.shader_uniform_defaults[shader] = std::move(uniform_defaults);
    } else {
        g.shader_uniform_defaults.erase(shader);
    }
    if (trackSamplerBuffer) {
        g.shader_is_sampler_buffer_emulated[shader] = isSamplerBufferEmulated;
    }
}

bool mg_shader_get_original_source_length(GLuint shader, GLint* out_length) {
    if (shader == 0 || out_length == nullptr) return false;
    const uint64_t group_id = current_share_group_id();
    std::lock_guard<std::mutex> lock(shader_program_mutex());
    ShaderProgramGroup* g = find_group_locked(group_id);
    if (!g) return false;
    auto it = g->shader_original_sources.find(shader);
    if (it == g->shader_original_sources.end()) return false;
    *out_length = it->second.empty() ? 0 : static_cast<GLint>(it->second.size() + 1);
    return true;
}

bool mg_shader_copy_original_source(GLuint shader, GLsizei bufSize, GLsizei* length, GLchar* source,
                                    bool* invalid_value) {
    if (invalid_value) *invalid_value = false;
    if (shader == 0) return false;
    const uint64_t group_id = current_share_group_id();
    std::lock_guard<std::mutex> lock(shader_program_mutex());
    ShaderProgramGroup* g = find_group_locked(group_id);
    if (!g) return false;
    auto it = g->shader_original_sources.find(shader);
    if (it == g->shader_original_sources.end()) return false;

    if (bufSize < 0) {
        if (invalid_value) *invalid_value = true;
        return true;
    }
    if (bufSize == 0 || source == nullptr) {
        if (length != nullptr) *length = 0;
        return true;
    }
    const std::string& orig = it->second;
    const size_t copy_len = std::min(orig.size(), static_cast<size_t>(bufSize - 1));
    if (copy_len > 0) {
        memcpy(source, orig.data(), copy_len);
    }
    source[copy_len] = '\0';
    if (length != nullptr) {
        *length = static_cast<GLsizei>(copy_len);
    }
    return true;
}

void mg_shader_record_delete(GLuint shader) {
    if (shader == 0) return;
    const uint64_t group_id = current_share_group_id();
    std::lock_guard<std::mutex> lock(shader_program_mutex());
    ShaderProgramGroup* g = find_group_locked(group_id);
    if (!g) return;
    auto it = g->shader_attach_count.find(shader);
    if (it != g->shader_attach_count.end() && it->second > 0) {
        // GL keeps a deleted shader alive until detached from every program;
        // retain uniform defaults and source metadata so a subsequent
        // glLinkProgram still applies stripped uniform initialisers.
        g->shader_delete_pending.insert(shader);
        return;
    }
    erase_shader_locked(*g, shader);
}

bool mg_program_resolve_sampler_buffer(GLuint program, uint64_t* out_group_id, uint64_t* out_generation,
                                       bool* out_has_cached, SamplerInfo* out_info) {
    const uint64_t group_id = current_share_group_id();
    if (out_group_id) *out_group_id = group_id;
    if (out_generation) *out_generation = 0;
    if (out_has_cached) *out_has_cached = false;

    std::lock_guard<std::mutex> lock(shader_program_mutex());
    ShaderProgramGroup* g = find_group_locked(group_id);
    if (!g) return false;

    const auto emu = g->program_is_sampler_buffer_emulated.find(program);
    if (emu == g->program_is_sampler_buffer_emulated.end() || !emu->second) {
        return false;
    }
    const auto cached = g->sampler_cache_for_sampler_buffer.find(program);
    if (cached != g->sampler_cache_for_sampler_buffer.end()) {
        if (out_has_cached) *out_has_cached = true;
        if (out_generation) *out_generation = cached->second.generation;
        if (out_info) *out_info = cached->second.info;
    }
    return true;
}

uint64_t mg_program_store_sampler_buffer(GLuint program, SamplerInfo info) {
    const uint64_t group_id = current_share_group_id();
    std::lock_guard<std::mutex> lock(shader_program_mutex());
    ShaderProgramGroup& g = get_group_locked(group_id);
    const uint64_t gen = g.next_sampler_gen++;
    g.sampler_cache_for_sampler_buffer[program] = CachedSamplerEntry{gen, std::move(info)};
    return gen;
}

std::string updateLayoutLocation(const std::string& esslSource, GLuint color, const char* name) {
    const std::string& shaderCode = esslSource;

    std::string pattern = std::string(R"((layout\s*$[^)]*location\s*=\s*\d+[^)]*$\s*)?)") +
                          R"(out\s+((?:highp|mediump|lowp|\w+\s+)*\w+)\s+)" + name + R"(\s*;)";

    std::string replacement = "layout (location = " + std::to_string(color) + ") out $2 " + name + ";";

    std::regex reg(pattern);
    std::string modifiedCode = std::regex_replace(shaderCode, reg, replacement);

    return modifiedCode;
}

void glBindFragDataLocation(GLuint program, GLuint color, const GLchar* name) {
    LOG()
    LOG_D("glBindFragDataLocation(%d, %d, %s)", program, color, name)

    if (strlen(name) > 8 && strncmp(name, "outColor", 8) == 0) {
        const char* numberStr = name + 8;
        bool isNumber = true;
        for (int i = 0; numberStr[i] != '\0'; ++i) {
            if (!isdigit(numberStr[i])) {
                isNumber = false;
                break;
            }
        }

        if (isNumber) {
            unsigned int extractedColor = static_cast<unsigned int>(std::stoul(numberStr));
            if (extractedColor == color) {
                // outColor was bound in glsl process. exit now
                LOG_D("Find outColor* with color *, skipping")
                return;
            }
        }
    }

    // Copied before the call, not aliased into it: the result is assigned back
    // over the same member that supplies the input.
    const std::string origin_glsl =
        shaderInfo.frag_data_changed ? shaderInfo.frag_data_changed_converted : shaderInfo.converted;

    shaderInfo.frag_data_changed_converted = updateLayoutLocation(origin_glsl, color, name);
    shaderInfo.frag_data_changed = 1;
}

// One glUniform*v call for one stripped initialiser. `values` is laid out the way
// the GL call wants it: elements in order, each column-major.
static void set_uniform_default(GLint location, const uniform_default_t& d) {
    const size_t n = d.values.size();
    if (n != static_cast<size_t>(d.rows) * static_cast<size_t>(d.columns) * static_cast<size_t>(d.count)) return;
    const GLsizei count = d.count;

    if (d.base == uniform_base_t::Float) {
        std::vector<GLfloat> v(n);
        for (size_t k = 0; k < n; ++k)
            v[k] = static_cast<GLfloat>(d.values[k]);
        if (d.columns == 1) {
            switch (d.rows) {
            case 1:
                GLES.glUniform1fv(location, count, v.data());
                return;
            case 2:
                GLES.glUniform2fv(location, count, v.data());
                return;
            case 3:
                GLES.glUniform3fv(location, count, v.data());
                return;
            case 4:
                GLES.glUniform4fv(location, count, v.data());
                return;
            default:
                return;
            }
        }
        switch (d.columns * 10 + d.rows) {
        case 22:
            GLES.glUniformMatrix2fv(location, count, GL_FALSE, v.data());
            return;
        case 33:
            GLES.glUniformMatrix3fv(location, count, GL_FALSE, v.data());
            return;
        case 44:
            GLES.glUniformMatrix4fv(location, count, GL_FALSE, v.data());
            return;
        case 23:
            GLES.glUniformMatrix2x3fv(location, count, GL_FALSE, v.data());
            return;
        case 32:
            GLES.glUniformMatrix3x2fv(location, count, GL_FALSE, v.data());
            return;
        case 24:
            GLES.glUniformMatrix2x4fv(location, count, GL_FALSE, v.data());
            return;
        case 42:
            GLES.glUniformMatrix4x2fv(location, count, GL_FALSE, v.data());
            return;
        case 34:
            GLES.glUniformMatrix3x4fv(location, count, GL_FALSE, v.data());
            return;
        case 43:
            GLES.glUniformMatrix4x3fv(location, count, GL_FALSE, v.data());
            return;
        default:
            return;
        }
    }

    if (d.base == uniform_base_t::Uint) {
        std::vector<GLuint> v(n);
        for (size_t k = 0; k < n; ++k)
            v[k] = static_cast<GLuint>(d.values[k]);
        switch (d.rows) {
        case 1:
            GLES.glUniform1uiv(location, count, v.data());
            return;
        case 2:
            GLES.glUniform2uiv(location, count, v.data());
            return;
        case 3:
            GLES.glUniform3uiv(location, count, v.data());
            return;
        case 4:
            GLES.glUniform4uiv(location, count, v.data());
            return;
        default:
            return;
        }
    }

    // Int, and Bool, which GL sets through the integer entry points.
    std::vector<GLint> v(n);
    for (size_t k = 0; k < n; ++k)
        v[k] = static_cast<GLint>(d.values[k]);
    switch (d.rows) {
    case 1:
        GLES.glUniform1iv(location, count, v.data());
        return;
    case 2:
        GLES.glUniform2iv(location, count, v.data());
        return;
    case 3:
        GLES.glUniform3iv(location, count, v.data());
        return;
    case 4:
        GLES.glUniform4iv(location, count, v.data());
        return;
    default:
        return;
    }
}

// Desktop GL gives a uniform its initialiser when the program links; ESSL has no
// initialisers, so the translated shaders reported theirs and they are set here,
// right after the link and before the application can touch the program. A
// uniform the driver optimised away has no location and is skipped. The GL
// uniform entry points act on the current program, so it is switched and put
// back through the driver directly: this layer's own tracking is not touched.
static void apply_uniform_defaults(GLuint program) {
    const uint64_t group_id = current_share_group_id();
    std::vector<uniform_default_t> defaults_to_apply;
    bool tracked = false;
    {
        std::lock_guard<std::mutex> lock(shader_program_mutex());
        ShaderProgramGroup* g = find_group_locked(group_id);
        if (!g || g->shader_uniform_defaults.empty()) return;

        auto prog_it = g->program_attached_shaders.find(program);
        if (prog_it != g->program_attached_shaders.end()) {
            tracked = true;
            for (GLuint shader : prog_it->second) {
                const auto def_it = g->shader_uniform_defaults.find(shader);
                if (def_it != g->shader_uniform_defaults.end() && !def_it->second.empty()) {
                    defaults_to_apply.insert(defaults_to_apply.end(), def_it->second.begin(), def_it->second.end());
                }
            }
            if (defaults_to_apply.empty()) return;
        }
    }

    GLint linked = 0;
    GLES.glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (!linked) return;

    if (!tracked) {
        GLuint shaders[8] = {};
        GLsizei attached = 0;
        GLES.glGetAttachedShaders(program, 8, &attached, shaders);
        std::lock_guard<std::mutex> lock(shader_program_mutex());
        ShaderProgramGroup* g = find_group_locked(group_id);
        if (!g) return;
        for (GLsizei i = 0; i < attached; ++i) {
            const auto def_it = g->shader_uniform_defaults.find(shaders[i]);
            if (def_it != g->shader_uniform_defaults.end() && !def_it->second.empty()) {
                defaults_to_apply.insert(defaults_to_apply.end(), def_it->second.begin(), def_it->second.end());
            }
        }
    }

    if (defaults_to_apply.empty()) return;

    GLint previous = -1;
    GLES.glGetIntegerv(GL_CURRENT_PROGRAM, &previous);
    GLES.glUseProgram(program);
    for (const auto& d : defaults_to_apply) {
        GLint location = GLES.glGetUniformLocation(program, d.name.c_str());
        // An array may be listed under its first element's name.
        if (location < 0) location = GLES.glGetUniformLocation(program, (d.name + "[0]").c_str());
        if (location < 0) {
            LOG_D("uniform default: %s is not active in program %u, skipped", d.name.c_str(), program)
            continue;
        }
        LOG_D("uniform default: %s -> location %d in program %u", d.name.c_str(), location, program)
        set_uniform_default(location, d);
    }
    if (previous >= 0) GLES.glUseProgram(static_cast<GLuint>(previous));
}

void glLinkProgram(GLuint program) {
    LOG()

    LOG_D("glLinkProgram(%d)", program)
    if (!shaderInfo.converted.empty() && shaderInfo.frag_data_changed) {
        const GLchar* patched = shaderInfo.frag_data_changed_converted.c_str();
        GLES.glShaderSource(shaderInfo.id, 1, &patched, nullptr);
        GLES.glCompileShader(shaderInfo.id);
        GLint status = 0;
        GLES.glGetShaderiv(shaderInfo.id, GL_COMPILE_STATUS, &status);
        if (status != GL_TRUE) {
            char tmp[500];
            GLES.glGetShaderInfoLog(shaderInfo.id, 500, nullptr, tmp);
            LOG_E("Failed to compile patched shader, log:\n%s", tmp)
        }
        GLES.glDetachShader(program, shaderInfo.id);
        GLES.glAttachShader(program, shaderInfo.id);
        CHECK_GL_ERROR
    }
    shaderInfo.id = 0;
    shaderInfo.converted = "";
    shaderInfo.frag_data_changed_converted.clear();
    shaderInfo.frag_data_changed = 0;

    // Generate default fragment shader if needed (scoped to this share group).
    const uint64_t group_id = current_share_group_id();
    const unsigned es_version = hardware->es_version;
    bool should_gen_fs = false;
    GLuint default_fs = 0;
    {
        std::lock_guard<std::mutex> lock(shader_program_mutex());
        ShaderProgramGroup* g = find_group_locked(group_id);
        if (g) {
            auto it = g->program_should_generate_fs.find(program);
            if (it != g->program_should_generate_fs.end() && it->second == ShouldGenerateFSState::Maybe) {
                should_gen_fs = true;
                auto fs_it = g->default_fs_map.find(es_version);
                if (fs_it != g->default_fs_map.end()) {
                    default_fs = fs_it->second;
                }
            }
        }
    }

    if (should_gen_fs) {
        if (!default_fs) {
            const std::string fs_src = build_default_fs_source(es_version);
            GLuint created_fs = GLES.glCreateShader(GL_FRAGMENT_SHADER);
            if (created_fs) {
                const char* src = fs_src.c_str();
                GLES.glShaderSource(created_fs, 1, &src, nullptr);
                GLES.glCompileShader(created_fs);

                GLint success = 0;
                GLES.glGetShaderiv(created_fs, GL_COMPILE_STATUS, &success);
                if (!success) {
                    GLint logLength = 0;
                    GLES.glGetShaderiv(created_fs, GL_INFO_LOG_LENGTH, &logLength);
                    std::vector<char> log(logLength > 0 ? static_cast<size_t>(logLength) : 1, '\0');
                    if (logLength > 0) {
                        GLES.glGetShaderInfoLog(created_fs, logLength, nullptr, log.data());
                    }
                    LOG_E("Default fragment shader compile error for program %u :\n%s\n", program, log.data());
                    GLES.glDeleteShader(created_fs);
                    created_fs = 0;
                }
            }
            if (created_fs) {
                GLuint duplicate_fs = 0;
                {
                    std::lock_guard<std::mutex> lock(shader_program_mutex());
                    ShaderProgramGroup& g = get_group_locked(group_id);
                    GLuint& slot = g.default_fs_map[es_version];
                    if (slot == 0) {
                        slot = created_fs;
                        default_fs = created_fs;
                    } else {
                        default_fs = slot;
                        duplicate_fs = created_fs;
                    }
                }
                if (duplicate_fs) {
                    GLES.glDeleteShader(duplicate_fs);
                }
            }
        }

        if (default_fs) {
            LOG_D("Try to attach missing default FS for program %u...", program);
            GLES.glAttachShader(program, default_fs);
        }
    }

    GLES.glLinkProgram(program);
    apply_uniform_defaults(program);

    CHECK_GL_ERROR
}

void glGetProgramiv(GLuint program, GLenum pname, GLint* params) {
    LOG()
    GLES.glGetProgramiv(program, pname, params);
    if (global_settings.ignore_error >= IgnoreErrorLevel::Partial &&
        (pname == GL_LINK_STATUS || pname == GL_VALIDATE_STATUS) && !*params) {
        GLchar infoLog[512];
        GLES.glGetProgramInfoLog(program, 512, nullptr, infoLog);

        LOG_W_FORCE("Program %d linking failed: \n%s", program, infoLog);
        LOG_W_FORCE("Now try to cheat.");
        *params = GL_TRUE;
    }
    CHECK_GL_ERROR
}

void glUseProgram(GLuint program) {
    LOG()
    LOG_D("glUseProgram(%d)", program)
    if (program != gl_state->current_program) {
        gl_state->current_program = program;
        GLES.glUseProgram(program);
        CHECK_GL_ERROR
    }
}

void glAttachShader(GLuint program, GLuint shader) {
    LOG()
    LOG_D("glAttachShader(%u, %u)", program, shader)
    const GLenum type = mg_get_shader_type(shader);
    const uint64_t group_id = current_share_group_id();
    if (program != 0 && shader != 0) {
        std::lock_guard<std::mutex> lock(shader_program_mutex());
        ShaderProgramGroup& g = get_group_locked(group_id);
        if (hardware->emulate_texture_buffer) {
            auto emu_it = g.shader_is_sampler_buffer_emulated.find(shader);
            if (emu_it != g.shader_is_sampler_buffer_emulated.end() && emu_it->second) {
                g.program_is_sampler_buffer_emulated[program] = true;
            }
        }

        if (type == GL_FRAGMENT_SHADER) {
            g.program_should_generate_fs[program] = ShouldGenerateFSState::Never;
        } else if (type == GL_VERTEX_SHADER) {
            auto it = g.program_should_generate_fs.find(program);
            if (it == g.program_should_generate_fs.end() || it->second != ShouldGenerateFSState::Never) {
                g.program_should_generate_fs[program] = ShouldGenerateFSState::Maybe;
            }
        }

        auto& shaders = g.program_attached_shaders[program];
        if (std::find(shaders.begin(), shaders.end(), shader) == shaders.end()) {
            shaders.push_back(shader);
            ++g.shader_attach_count[shader];
        }
    }

    GLES.glAttachShader(program, shader);
    CHECK_GL_ERROR
}

void glDetachShader(GLuint program, GLuint shader) {
    LOG()
    LOG_D("glDetachShader(%u, %u)", program, shader)
    if (program != 0 && shader != 0) {
        const uint64_t group_id = current_share_group_id();
        std::lock_guard<std::mutex> lock(shader_program_mutex());
        ShaderProgramGroup* g = find_group_locked(group_id);
        if (g) {
            auto it = g->program_attached_shaders.find(program);
            if (it != g->program_attached_shaders.end()) {
                auto& shaders = it->second;
                auto new_end = std::remove(shaders.begin(), shaders.end(), shader);
                if (new_end != shaders.end()) {
                    shaders.erase(new_end, shaders.end());
                    release_shader_attachment_locked(*g, shader);
                }
            }
        }
    }
    GLES.glDetachShader(program, shader);
    CHECK_GL_ERROR
}

GLuint glCreateProgram() {
    LOG()
    LOG_D("glCreateProgram")
    GLuint program = GLES.glCreateProgram();
    if (program != 0) {
        const uint64_t group_id = current_share_group_id();
        std::lock_guard<std::mutex> lock(shader_program_mutex());
        ShaderProgramGroup& g = get_group_locked(group_id);
        detach_all_shaders_for_program_locked(g, program);
        g.program_attached_shaders[program].clear();
        if (hardware->emulate_texture_buffer) {
            g.program_is_sampler_buffer_emulated[program] = false;
            g.sampler_cache_for_sampler_buffer.erase(program);
        }
        g.program_should_generate_fs[program] = ShouldGenerateFSState::Unknown;
    }

    CHECK_GL_ERROR
    return program;
}

void glDeleteProgram(GLuint program) {
    LOG()
    LOG_D("glDeleteProgram(%u)", program)
    if (program != 0) {
        const uint64_t group_id = current_share_group_id();
        std::lock_guard<std::mutex> lock(shader_program_mutex());
        ShaderProgramGroup* g = find_group_locked(group_id);
        if (g) {
            detach_all_shaders_for_program_locked(*g, program);
            g->program_attached_shaders.erase(program);
            g->program_should_generate_fs.erase(program);
            g->program_is_sampler_buffer_emulated.erase(program);
            g->sampler_cache_for_sampler_buffer.erase(program);
        }
    }
    GLES.glDeleteProgram(program);
    CHECK_GL_ERROR
}

#ifndef __APPLE__
extern "C" {
GLAPI GLAPIENTRY void glDeleteProgramARB(GLuint program) __attribute__((alias("glDeleteProgram")));
GLAPI GLAPIENTRY void glDetachShaderARB(GLuint program, GLuint shader) __attribute__((alias("glDetachShader")));
}
#endif

// GL 3.1's name-only half of the active-uniform query, on top of the ES call that
// already returns the same string.
//
// It was a stub -- a no-op that wrote neither the name nor the length and, being a
// stub rather than an error, left glGetError clean. Callers got whatever was
// already in the buffer they passed.
//
// That is not a cosmetic gap. The standard way to build a name -> location map is
// to walk the active uniforms by index and ask for each name, and a caller doing
// that ended up with a map keyed on garbage: every later lookup missed, so the
// uniforms never got set and kept whatever the driver had zero-initialised them
// to. NeoForge's early loading window does exactly this, and a screenSize of
// (0, 0) turned its every vertex into a division by zero -- gl_Position came out
// non-finite, every primitive was discarded, and the window rendered black with
// nothing anywhere reporting a problem.
void glGetActiveUniformName(GLuint program, GLuint uniformIndex, GLsizei bufSize, GLsizei* length,
                            GLchar* uniformName) {
    LOG()
    LOG_D("glGetActiveUniformName(program: %u, index: %u, bufSize: %d)", program, uniformIndex, bufSize)

    if (length) *length = 0;
    if (bufSize <= 0 || uniformName == nullptr) {
        // Nothing to write. Still forwarded when bufSize is negative so the driver
        // raises the GL_INVALID_VALUE the caller is owed.
        if (bufSize < 0) GLES.glGetActiveUniform(program, uniformIndex, bufSize, nullptr, nullptr, nullptr, nullptr);
        CHECK_GL_ERROR
        return;
    }

    // Same buffer contract in both calls: at most bufSize-1 characters plus the
    // terminator, and a length that excludes it. The size and type this also
    // returns are what glGetActiveUniformsiv is for; they are discarded here.
    GLint size = 0;
    GLenum type = 0;
    GLsizei written = 0;
    uniformName[0] = '\0';
    GLES.glGetActiveUniform(program, uniformIndex, bufSize, &written, &size, &type, uniformName);
    if (length) *length = written;

    LOG_D("  -> \"%s\"", uniformName)
    CHECK_GL_ERROR
}
