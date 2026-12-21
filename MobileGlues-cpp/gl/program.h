// MobileGlues - gl/program.h
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v2.1:
//   https://www.gnu.org/licenses/old-licenses/lgpl-2.1.txt
// SPDX-License-Identifier: LGPL-2.1-only
// End of Source File Header

#ifndef MOBILEGLUES_PROGRAM_H
#define MOBILEGLUES_PROGRAM_H

#include <GL/gl.h>

#ifdef __cplusplus
#include <cstdint>
#include <string>
#include <vector>
#include "glsl/uniform_defaults.h"

struct SamplerInfo;

void mg_shader_record_create(GLuint shader, GLenum shaderType, bool trackSamplerBuffer);
GLenum mg_shader_lookup_type(GLuint shader);
void mg_shader_cache_type(GLuint shader, GLenum shaderType);
void mg_shader_clear_uniform_defaults(GLuint shader);
void mg_shader_record_source(GLuint shader, std::string original_source,
                             std::vector<uniform_default_t> uniform_defaults, bool trackSamplerBuffer,
                             bool isSamplerBufferEmulated);
bool mg_shader_get_original_source_length(GLuint shader, GLint* out_length);
bool mg_shader_copy_original_source(GLuint shader, GLsizei bufSize, GLsizei* length, GLchar* source,
                                    bool* invalid_value);
void mg_shader_record_delete(GLuint shader);

bool mg_program_resolve_sampler_buffer(GLuint program, uint64_t* out_group_id, uint64_t* out_generation,
                                       bool* out_has_cached, SamplerInfo* out_info);
uint64_t mg_program_store_sampler_buffer(GLuint program, SamplerInfo info);

extern "C"
{
#endif

    GLAPI GLAPIENTRY void glBindFragDataLocation(GLuint program, GLuint color, const GLchar* name);
    GLAPI GLAPIENTRY void glLinkProgram(GLuint program);
    GLAPI GLAPIENTRY void glGetProgramiv(GLuint program, GLenum pname, GLint* params);
    GLAPI GLAPIENTRY void glUseProgram(GLuint program);
    GLAPI GLAPIENTRY GLuint glCreateProgram();
    GLAPI GLAPIENTRY void glDeleteProgram(GLuint program);
    GLAPI GLAPIENTRY void glAttachShader(GLuint program, GLuint shader);
    GLAPI GLAPIENTRY void glDetachShader(GLuint program, GLuint shader);
    GLAPI GLAPIENTRY GLuint glCreateShader(GLenum shaderType);
    GLAPI GLAPIENTRY void glGetActiveUniformName(GLuint program, GLuint uniformIndex, GLsizei bufSize, GLsizei* length,
                                                 GLchar* uniformName);

#ifdef __cplusplus
}
#endif

#endif // MOBILEGLUES_PROGRAM_H
