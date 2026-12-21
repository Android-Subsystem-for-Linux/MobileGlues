// MobileGlues - gl/glsl/glsl_for_es.cpp
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v2.1:
//   https://www.gnu.org/licenses/old-licenses/lgpl-2.1.txt
// SPDX-License-Identifier: LGPL-2.1-only
// End of Source File Header
#include "glsl_for_es.h"

#include <glslang/Public/ShaderLang.h>
#include <glslang/Include/Types.h>
#include <glslang/Public/ShaderLang.h>
#include <spirv_cross/spirv_cross_c.h>
#include <iostream>
#include <fstream>
#include "../log.h"
#include "glslang/SPIRV/GlslangToSpv.h"
#include <cctype>
#include <string>
#include <string_view>
#include <regex>
#include <strstream>
#include <algorithm>
#include <optional>
#include <sstream>
#include "cache.h"
#include "reserved_identifiers.h"
#include "uniform_defaults.h"
#include "../../version.h"

#define DEBUG 0

static TBuiltInResource InitResources() {
    TBuiltInResource Resources{};

    Resources.maxLights = 32;
    Resources.maxClipPlanes = 6;
    Resources.maxTextureUnits = 32;
    Resources.maxTextureCoords = 32;
    Resources.maxVertexAttribs = 64;
    Resources.maxVertexUniformComponents = 4096;
    Resources.maxVaryingFloats = 64;
    Resources.maxVertexTextureImageUnits = 32;
    Resources.maxCombinedTextureImageUnits = 80;
    Resources.maxTextureImageUnits = 32;
    Resources.maxFragmentUniformComponents = 4096;
    Resources.maxDrawBuffers = 32;
    Resources.maxVertexUniformVectors = 128;
    Resources.maxVaryingVectors = 8;
    Resources.maxFragmentUniformVectors = 16;
    Resources.maxVertexOutputVectors = 16;
    Resources.maxFragmentInputVectors = 15;
    Resources.minProgramTexelOffset = -8;
    Resources.maxProgramTexelOffset = 7;
    Resources.maxClipDistances = 8;
    Resources.maxComputeWorkGroupCountX = 65535;
    Resources.maxComputeWorkGroupCountY = 65535;
    Resources.maxComputeWorkGroupCountZ = 65535;
    Resources.maxComputeWorkGroupSizeX = 1024;
    Resources.maxComputeWorkGroupSizeY = 1024;
    Resources.maxComputeWorkGroupSizeZ = 64;
    Resources.maxComputeUniformComponents = 1024;
    Resources.maxComputeTextureImageUnits = 16;
    Resources.maxComputeImageUniforms = 8;
    Resources.maxComputeAtomicCounters = 8;
    Resources.maxComputeAtomicCounterBuffers = 1;
    Resources.maxVaryingComponents = 60;
    Resources.maxVertexOutputComponents = 64;
    Resources.maxGeometryInputComponents = 64;
    Resources.maxGeometryOutputComponents = 128;
    Resources.maxFragmentInputComponents = 128;
    Resources.maxImageUnits = 8;
    Resources.maxCombinedImageUnitsAndFragmentOutputs = 8;
    Resources.maxCombinedShaderOutputResources = 8;
    Resources.maxImageSamples = 0;
    Resources.maxVertexImageUniforms = 0;
    Resources.maxTessControlImageUniforms = 0;
    Resources.maxTessEvaluationImageUniforms = 0;
    Resources.maxGeometryImageUniforms = 0;
    Resources.maxFragmentImageUniforms = 8;
    Resources.maxCombinedImageUniforms = 8;
    Resources.maxGeometryTextureImageUnits = 16;
    Resources.maxGeometryOutputVertices = 256;
    Resources.maxGeometryTotalOutputComponents = 1024;
    Resources.maxGeometryUniformComponents = 1024;
    Resources.maxGeometryVaryingComponents = 64;
    Resources.maxTessControlInputComponents = 128;
    Resources.maxTessControlOutputComponents = 128;
    Resources.maxTessControlTextureImageUnits = 16;
    Resources.maxTessControlUniformComponents = 1024;
    Resources.maxTessControlTotalOutputComponents = 4096;
    Resources.maxTessEvaluationInputComponents = 128;
    Resources.maxTessEvaluationOutputComponents = 128;
    Resources.maxTessEvaluationTextureImageUnits = 16;
    Resources.maxTessEvaluationUniformComponents = 1024;
    Resources.maxTessPatchComponents = 120;
    Resources.maxPatchVertices = 32;
    Resources.maxTessGenLevel = 64;
    Resources.maxViewports = 16;
    Resources.maxVertexAtomicCounters = 0;
    Resources.maxTessControlAtomicCounters = 0;
    Resources.maxTessEvaluationAtomicCounters = 0;
    Resources.maxGeometryAtomicCounters = 0;
    Resources.maxFragmentAtomicCounters = 8;
    Resources.maxCombinedAtomicCounters = 8;
    Resources.maxAtomicCounterBindings = 1;
    Resources.maxVertexAtomicCounterBuffers = 0;
    Resources.maxTessControlAtomicCounterBuffers = 0;
    Resources.maxTessEvaluationAtomicCounterBuffers = 0;
    Resources.maxGeometryAtomicCounterBuffers = 0;
    Resources.maxFragmentAtomicCounterBuffers = 1;
    Resources.maxCombinedAtomicCounterBuffers = 1;
    Resources.maxAtomicCounterBufferSize = 16384;
    Resources.maxTransformFeedbackBuffers = 4;
    Resources.maxTransformFeedbackInterleavedComponents = 64;
    Resources.maxCullDistances = 8;
    Resources.maxCombinedClipAndCullDistances = 8;
    Resources.maxSamples = 4;
    Resources.maxMeshOutputVerticesNV = 256;
    Resources.maxMeshOutputPrimitivesNV = 512;
    Resources.maxMeshWorkGroupSizeX_NV = 32;
    Resources.maxMeshWorkGroupSizeY_NV = 1;
    Resources.maxMeshWorkGroupSizeZ_NV = 1;
    Resources.maxTaskWorkGroupSizeX_NV = 32;
    Resources.maxTaskWorkGroupSizeY_NV = 1;
    Resources.maxTaskWorkGroupSizeZ_NV = 1;
    Resources.maxMeshViewCountNV = 4;

    Resources.limits.nonInductiveForLoops = true;
    Resources.limits.whileLoops = true;
    Resources.limits.doWhileLoops = true;
    Resources.limits.generalUniformIndexing = true;
    Resources.limits.generalAttributeMatrixVectorIndexing = true;
    Resources.limits.generalVaryingIndexing = true;
    Resources.limits.generalSamplerIndexing = true;
    Resources.limits.generalVariableIndexing = true;
    Resources.limits.generalConstantMatrixVectorIndexing = true;

    // Ten fields this table never set, left at 0 by the value-initialisation
    // above. Nine are mesh-shader limits that glslang only reads when a shader
    // asks for them, so 0 was harmless. maxDualSourceDrawBuffersEXT was not:
    // glslang emits
    //     mediump vec4 gl_SecondaryFragDataEXT[gl_MaxDualSourceDrawBuffersEXT];
    // into the ESSL built-in block, and an array sized 0 fails to parse -- which
    // fails the whole built-in table, so every shader routed through glslang was
    // rejected with "unsupported shader version". It only showed on a context
    // whose ESSL version is below the shader's, since a shader the driver can
    // take is passed straight through; ANGLE presents ES 3.1, so turning ANGLE on
    // meant nothing using #version 320 es could compile at all.
    //
    // The values are glslang's own defaults (glslang/ResourceLimits.cpp).
    Resources.maxDualSourceDrawBuffersEXT = 1;
    Resources.maxMeshOutputVerticesEXT = 256;
    Resources.maxMeshOutputPrimitivesEXT = 256;
    Resources.maxMeshWorkGroupSizeX_EXT = 128;
    Resources.maxMeshWorkGroupSizeY_EXT = 128;
    Resources.maxMeshWorkGroupSizeZ_EXT = 128;
    Resources.maxTaskWorkGroupSizeX_EXT = 128;
    Resources.maxTaskWorkGroupSizeY_EXT = 128;
    Resources.maxTaskWorkGroupSizeZ_EXT = 128;
    Resources.maxMeshViewCountEXT = 4;

    return Resources;
}

int getGLSLVersion(const char* glsl_code) {
    std::string code(glsl_code);
    static std::regex version_pattern(R"(#version\s+(\d{3}))");
    std::smatch match;
    if (std::regex_search(code, match, version_pattern)) {
        return std::stoi(match[1].str());
    }

    return -1;
}

std::string forceSupporterOutput(const std::string& glslCode) {
    bool hasPrecisionFloat =
        glslCode.find("precision ") != std::string::npos && glslCode.find("float;") != std::string::npos;
    bool hasPrecisionInt =
        glslCode.find("precision ") != std::string::npos && glslCode.find("int;") != std::string::npos;

    std::string result = glslCode;
    std::string precisionFloat;
    std::string precisionInt;

    if (hasPrecisionFloat && hasPrecisionInt) {
        std::istringstream iss(result);
        std::vector<std::string> lines;
        std::string line;
        while (std::getline(iss, line)) {
            bool isPrecisionLine = (line.find("precision ") != std::string::npos) &&
                                   (line.find("float;") != std::string::npos || line.find("int;") != std::string::npos);
            if (!isPrecisionLine) {
                lines.push_back(line);
            }
        }
        result.clear();
        for (size_t i = 0; i < lines.size(); ++i) {
            if (i != 0) result += '\n';
            result += lines[i];
        }
        precisionFloat = "precision highp float;\n";
        precisionInt = "precision highp int;\n";
    } else {
        precisionFloat = hasPrecisionFloat ? "" : "precision highp float;\n";
        precisionInt = hasPrecisionInt ? "" : "precision highp int;\n";
    }

    size_t lastExtensionPos = result.rfind("#extension");
    size_t insertionPos = 0;

    if (lastExtensionPos != std::string::npos) {
        size_t nextNewline = result.find('\n', lastExtensionPos);
        if (nextNewline != std::string::npos) {
            insertionPos = nextNewline + 1;
        } else {
            insertionPos = result.length();
        }
    } else {
        size_t firstNewline = result.find('\n');
        if (firstNewline != std::string::npos) {
            insertionPos = firstNewline + 1;
        } else {
            result = precisionFloat + precisionInt + result;
            return result;
        }
    }

    result.insert(insertionPos, precisionFloat + precisionInt);
    return result;
}

std::string removeLayoutBinding(const std::string& glslCode) {
    static std::regex bindingRegex(R"(layout\s*\(\s*binding\s*=\s*\d+\s*\)\s*)");
    std::string result = std::regex_replace(glslCode, bindingRegex, "");
    static std::regex bindingRegex2(R"(layout\s*\(\s*binding\s*=\s*\d+\s*,)");
    result = std::regex_replace(result, bindingRegex2, "layout(");
    return result;
}

void trim(std::string& str) {
    str.erase(str.begin(), std::find_if(str.begin(), str.end(), [](int ch) { return !std::isspace(ch); }));
    str.erase(std::find_if(str.rbegin(), str.rend(), [](int ch) { return !std::isspace(ch); }).base(), str.end());
}

std::string processOutColorLocations(const std::string& glslCode) {
    const static std::regex pattern(R"(\n(out highp vec4 outColor)(\d+);)");
    const std::string replacement = "\nlayout(location=$2) $1$2;";
    return std::regex_replace(glslCode, pattern, replacement);
}

std::string GLSLtoGLSLES(const char* glsl_code, GLenum glsl_type, uint essl_version, uint glsl_version,
                         int& return_code, std::vector<uniform_default_t>* uniform_defaults) {
    // The cache holds the translation as SPIRV-Cross produced it, uniform
    // initialisers included, so a hit can report the defaults exactly as a miss
    // does. The trailing tag keeps entries from earlier builds of this version,
    // which were stored already stripped, from being taken for that, and
    // includes glsl_type so vertex/fragment shaders sharing source never collide.
    const bool use_cache = global_settings.max_glsl_cache_size > 0;
    std::string sha256_string;
    if (use_cache) {
        sha256_string.assign(glsl_code);
        sha256_string += "\n//" + std::to_string(MAJOR) + "." + std::to_string(MINOR) + "." +
                         std::to_string(REVISION) + "|" + std::to_string(essl_version) + "|" +
                         std::to_string(glsl_type) + "|udef2";
        if (auto cachedESSL = Cache::get_instance().get(sha256_string.c_str())) {
            LOG_D("GLSL Hit Cache:\n%s\n-->\n%s", glsl_code, cachedESSL->c_str())
            return_code = 0;
            return process_uniform_declarations(*cachedESSL, uniform_defaults);
        }
    }

    return_code = -1;
    // std::string converted = glsl_version<140? GLSLtoGLSLES_1(glsl_code, glsl_type, essl_version,
    // return_code):GLSLtoGLSLES_2(glsl_code, glsl_type, essl_version, return_code);
    std::string converted = GLSLtoGLSLES_2(glsl_code, glsl_type, essl_version, return_code);
    if (return_code >= 0 && !converted.empty()) {
        if (use_cache) {
            Cache::get_instance().put(sha256_string.c_str(), converted.c_str());
        }
        converted = process_uniform_declarations(converted, uniform_defaults);
    }

    return (return_code >= 0) ? converted : glsl_code;
}

std::string replace_line_starting_with(const std::string& glslCode, const std::string& starting,
                                       const std::string& substitution = "") {
    std::string result;
    size_t length = glslCode.size();
    size_t start = 0;
    size_t current = 0;

    auto append_chunk = [&](size_t end) {
        if (end > start) {
            result.append(glslCode, start, end - start);
        }
    };

    while (current < length) {
        // Skip whitespace at line begin
        size_t lineStart = current;
        while (current < length && (glslCode[current] == ' ' || glslCode[current] == '\t')) {
            current++;
        }

        // Check whether the line starts with the requested prefix.
        bool isLineDirective = false;
        if (!starting.empty() && current + starting.size() <= length &&
            glslCode.compare(current, starting.size(), starting) == 0) {
            isLineDirective = true;
        }

        // Move to line end
        while (current < length && glslCode[current] != '\r' && glslCode[current] != '\n') {
            current++;
        }

        // Handle carriage return
        size_t newlineLength = 0;
        if (current < length) {
            if (glslCode[current] == '\r') {
                newlineLength = (current + 1 < length && glslCode[current + 1] == '\n') ? 2 : 1;
            } else {
                newlineLength = 1;
            }
        }

        if (isLineDirective) {
            // Find #line directive ->
            //  1. Append chunk
            append_chunk(lineStart); // from chunk_begin to before `#line`
            // 2. Skip this line (incl. \n)
            current += newlineLength;
            start = current; // 3. Starting from next line

            result += substitution;
        } else {
            // move to a new line
            current += newlineLength;
        }
    }

    // append last block
    append_chunk(current);
    return result;
}

static inline void replace_all(std::string& str, const std::string& from, const std::string& to) {
    size_t start_pos = 0;
    while ((start_pos = str.find(from, start_pos)) != std::string::npos) {
        str.replace(start_pos, from.length(), to);
        start_pos += to.length(); // Handles case where 'to' is a substring of 'from'
    }
}

static size_t find_insertion_point(const std::string& glsl) {
    size_t pos = 0;
    size_t insertion_point = 0;

    size_t version_pos = glsl.find("#version");
    if (version_pos != std::string::npos) {
        size_t version_end = glsl.find('\n', version_pos);
        if (version_end == std::string::npos) {
            version_end = glsl.length();
        } else {
            version_end++;
        }
        insertion_point = version_end;
        pos = version_end;
    } else {
        insertion_point = 0;
        pos = 0;
    }

    while (pos < glsl.length()) {
        size_t line_begin = pos;
        while (pos < glsl.length() && std::isspace(glsl[pos])) {
            pos++;
        }
        if (pos >= glsl.length()) break;

        if (glsl[pos] == '#') {
            pos++;
            while (pos < glsl.length() && std::isspace(glsl[pos])) {
                pos++;
            }
            if (glsl.compare(pos, 9, "extension") == 0) {
                size_t ext_end = glsl.find('\n', pos);
                if (ext_end == std::string::npos) {
                    ext_end = glsl.length();
                } else {
                    ext_end++;
                }
                insertion_point = ext_end;
                pos = ext_end;
            } else {
                break;
            }
        } else {
            break;
        }
    }

    return insertion_point;
}

void process_sampler_buffer(std::string& source) { // a simplized version, should be rewritten in the future
    if (source.find("isamplerBuffer") == std::string::npos) {
        return;
    }

    size_t pos = 0;
    while ((pos = source.find("isamplerBuffer", pos)) != std::string::npos) {
        source.replace(pos, 14, "isampler2D");
        pos += 11;
    }

    std::regex pattern(R"(texelFetch\s*\(\s*(\w+)\s*,\s*([^)]+?)\s*\))");
    source = std::regex_replace(source, pattern,
                                "texelFetch($1, ivec2(($2) % u_BufferTexWidth, ($2) / u_BufferTexWidth), 0)");

    const char* boundaryProtection = R"(
ivec2 bufferCoords(int index) {
    int width = u_BufferTexWidth;
    int x = index % width;
    int y = index / width;
    if (y >= u_BufferTexHeight) {
        y = u_BufferTexHeight - 1;
        x = width - 1;
    }
    return ivec2(x, y);
}
)";

    source = std::regex_replace(source, std::regex("texelFetch\\((\\w+)\\s*,\\s*ivec2\\(([^)]+)\\)\\s*,\\s*0\\)"),
                                "texelFetch($1, bufferCoords($2), 0)");

    size_t insertion_point = find_insertion_point(source);
    if (insertion_point != std::string::npos) {
        source.insert(insertion_point, boundaryProtection);
    }

    const char* uniformDecl = R"(
uniform int u_BufferTexWidth;
uniform int u_BufferTexHeight;
)";

    insertion_point = find_insertion_point(source);
    if (insertion_point != std::string::npos) {
        insertion_point = source.find('\n', insertion_point);
        if (insertion_point != std::string::npos) {
            source.insert(insertion_point + 1, uniformDecl);
        }
    }
}

static void inject_textureQueryLod(std::string& glsl) {
    const std::regex defRegex(R"(vec2\s+mg_textureQueryLod\s*\()", std::regex::ECMAScript);

    if (glsl.find("textureQueryLod") == std::string::npos) {
        return;
    }
    if (std::regex_search(glsl, defRegex)) {
        return;
    }

    const std::string textureQueryLodImpl = R"(
#define textureQueryLod mg_textureQueryLod

vec2 mg_textureQueryLod(sampler2D tex, vec2 uv) {
    vec2 texSizeF = vec2(textureSize(tex, 0));
    vec2 dFdx_uv = dFdx(uv * texSizeF);
    vec2 dFdy_uv = dFdy(uv * texSizeF);
    float maxDerivative = max(length(dFdx_uv), length(dFdy_uv));
    float lod = log2(maxDerivative);
    return vec2(lod);
}
)";

    size_t insertPos = find_insertion_point(glsl);
    glsl.insert(insertPos, "\n" + textureQueryLodImpl + "\n");
}

static inline void inject_temporal_filter(std::string& glsl) {
    const std::regex defRegex(R"(vec4\s+GI_TemporalFilter\s*\()", std::regex::ECMAScript);

    if (glsl.find("GI_TemporalFilter") == std::string::npos) {
        return;
    }
    if (std::regex_search(glsl, defRegex)) {
        return;
    }

    const std::regex uniformRegex(
        R"(^\s*(?:layout\s*\([^)]*\)\s*)?uniform\s+\w+(?:\s*\[\s*\d+\s*\])?\s+\w+(?:\s*\[\s*\d+\s*\])?\s*;.*$)",
        std::regex::ECMAScript | std::regex::multiline);
    std::sregex_iterator it(glsl.begin(), glsl.end(), uniformRegex);
    std::sregex_iterator end;
    size_t insertPos = 0;
    for (; it != end; ++it) {
        insertPos = it->position() + it->length();
    }

    const std::string GI_TemporalFilterImpl = R"(
vec4 GI_TemporalFilter() {
    vec2 uv = gl_FragCoord.xy / screenSize;
    uv += taaJitter * pixelSize;
    vec4 currentGI = texture(colortex0, uv);
    float depth = texture(depthtex0, uv).r;
    vec4 clipPos = vec4(uv * 2.0 - 1.0, depth, 1.0);
    vec4 viewPos = gbufferProjectionInverse * clipPos;
    viewPos /= viewPos.w;
    vec4 worldPos = gbufferModelViewInverse * viewPos;
    vec4 prevClipPos = gbufferPreviousProjection * (gbufferPreviousModelView * worldPos);
    prevClipPos /= prevClipPos.w;
    vec2 prevUV = prevClipPos.xy * 0.5 + 0.5;
    vec4 historyGI = texture(colortex1, prevUV);
    float difference = length(currentGI.rgb - historyGI.rgb);
    float thresholdValue = 0.1;
    float adaptiveBlend = mix(0.9, 0.0, smoothstep(thresholdValue, thresholdValue * 2.0, difference));
    vec4 filteredGI = mix(currentGI, historyGI, adaptiveBlend);
    if (difference > thresholdValue * 2.0) {
        filteredGI = currentGI;
    }
    return filteredGI;
}
)";
    glsl.insert(insertPos, "\n" + GI_TemporalFilterImpl + "\n");
}
#define xstr(s) str(s)
#define str(s) #s

void inject_mg_macro_definition(std::string& glslCode) {
    std::string macro_definitions =
        "\n#define MG_MOBILEGLUES\n"
        "#define MG_MOBILEGLUES_VERSION " xstr(MAJOR) xstr(MINOR) xstr(REVISION) xstr(PATCH) "\n";

    size_t versionPos = glslCode.rfind("#version");
    size_t insertionPos = 0;

    if (versionPos != std::string::npos) {
        size_t nextNewline = glslCode.find('\n', versionPos);
        insertionPos = (nextNewline != std::string::npos) ? nextNewline + 1 : glslCode.length();
    } else {
        size_t firstNewline = glslCode.find('\n');
        insertionPos = (firstNewline != std::string::npos) ? firstNewline + 1 : 0;
    }

    glslCode.insert(insertionPos, macro_definitions);
}

std::string preprocess_glsl(const std::string& glsl, GLenum shaderType) {
    std::string ret = glsl;
    // Remove lines beginning with `#line`
    ret = replace_line_starting_with(ret, "#line");
    // Act as if disable_GL_ARB_derivative_control is false
    replace_all(ret, "#ifdef GL_ARB_derivative_control", "#if 0");
    replace_all(ret, "#ifndef GL_ARB_derivative_control", "#if 1");

    // Polyfill transpose()
    replace_all(ret, "const mat3 rotInverse = transpose(rot);",
                "const mat3 rotInverse = mat3(rot[0][0], rot[1][0], rot[2][0], rot[0][1], rot[1][1], rot[2][1], "
                "rot[0][2], rot[1][2], rot[2][2]);");

    // GI_TemporalFilter injection
    inject_temporal_filter(ret);

    // textureQueryLod injection
    if (!g_gles_caps.GL_EXT_texture_query_lod) {
        inject_textureQueryLod(ret);
    }

    // MobileGlues macros injection
    inject_mg_macro_definition(ret);

    if (hardware->emulate_texture_buffer) {
        // Sampler buffer processing
        process_sampler_buffer(ret);
    }

    return ret;
}

static bool has_compatibility_profile(const std::string& uncommented_glsl) {
    static const std::regex compat_pattern(R"(#version\s+\d{3}\s+compatibility\b)");
    return std::regex_search(uncommented_glsl, compat_pattern);
}

static int get_or_add_glsl_version(std::string& glsl, const std::string& uncommented_glsl,
                                   bool& needs_legacy_lowering) {
    int glsl_version = getGLSLVersion(uncommented_glsl.c_str());
    const bool is_compat = has_compatibility_profile(uncommented_glsl);
    needs_legacy_lowering = (glsl_version == -1) || (glsl_version < 140) || is_compat;
    if (glsl_version == -1) {
        glsl_version = 330;
        glsl.insert(0, "#version 330\n");
    } else if (glsl_version < 140) {
        // glslang rejects compatibility profile for SPIR-V and requires >= 330
        // core for explicit fragment output locations.
        glsl = replace_line_starting_with(glsl, "#version", "#version 330\n");
        glsl_version = 330;
    } else if (is_compat) {
        const int target_ver = glsl_version < 330 ? 330 : glsl_version;
        glsl = replace_line_starting_with(glsl, "#version", "#version " + std::to_string(target_ver) + "\n");
        glsl_version = target_ver;
    }

    LOG_D("GLSL version: %d", glsl_version)
    return glsl_version;
}

std::vector<unsigned int> glsl_to_spirv(GLenum shader_type, int glsl_version, const char* const* shader_src,
                                        int& errc) {
    EShLanguage shader_language;
    switch (shader_type) {
    case GL_VERTEX_SHADER:
        shader_language = EShLanguage::EShLangVertex;
        break;
    case GL_FRAGMENT_SHADER:
        shader_language = EShLanguage::EShLangFragment;
        break;
    case GL_COMPUTE_SHADER:
        shader_language = EShLanguage::EShLangCompute;
        break;
    case GL_TESS_CONTROL_SHADER:
        shader_language = EShLanguage::EShLangTessControl;
        break;
    case GL_TESS_EVALUATION_SHADER:
        shader_language = EShLanguage::EShLangTessEvaluation;
        break;
    case GL_GEOMETRY_SHADER:
        shader_language = EShLanguage::EShLangGeometry;
        break;
    default:
        LOG_D("GLSL type not supported!")
        errc = -1;
        return {};
    }

    glslang::TShader shader(shader_language);
    shader.setStrings(shader_src, 1);

    using namespace glslang;
    shader.setEnvInput(EShSourceGlsl, shader_language, EShClientVulkan, glsl_version);
    shader.setEnvClient(EShClientOpenGL, EShTargetOpenGL_450);
    shader.setEnvTarget(EShTargetSpv, EShTargetSpv_1_5);
    shader.setAutoMapLocations(true);
    shader.setPreamble("#undef VULKAN\n");
    shader.setAutoMapBindings(true);

    TBuiltInResource TBuiltInResource_resources = InitResources();

    if (!shader.parse(&TBuiltInResource_resources, glsl_version, /*forwardCompatible=*/false, EShMsgDefault)) {
        LOG_D("GLSL Compiling ERROR: \n%s", shader.getInfoLog())
        errc = -1;
        return {};
    }
    LOG_D("GLSL Compiled.")

    glslang::TProgram program;
    program.addShader(&shader);

    if (!program.link(EShMsgDefault)) {
        LOG_D("Shader Linking ERROR: %s", program.getInfoLog())
        errc = -1;
        return {};
    }
    LOG_D("Shader Linked.")
    std::vector<unsigned int> spirv_code;
    glslang::SpvOptions spvOptions;
    spvOptions.disableOptimizer = false;
    glslang::GlslangToSpv(*program.getIntermediate(shader_language), spirv_code, &spvOptions);
    errc = 0;
    return spirv_code;
}

// The context owns the ParsedIR, the compiler and every string they hand back, and the only
// destroy used to sit past the early return. A shader the ES backend rejects is a normal
// outcome and failed translations are not cached, so that leaked the lot again on every
// resource-pack reload. Scoped so no exit can skip it.
namespace {
struct spvc_context_guard_t {
    spvc_context context = nullptr;
    spvc_context_guard_t() = default;
    ~spvc_context_guard_t() {
        if (context) spvc_context_destroy(context);
    }
    spvc_context_guard_t(const spvc_context_guard_t&) = delete;
    spvc_context_guard_t& operator=(const spvc_context_guard_t&) = delete;
};
} // namespace

// SPIRV-Cross throws internally and turns that into a result code at its C boundary; on failure
// it leaves the out-parameter untouched. Dropping the code therefore hands the next call a
// handle that was never written, which crashes rather than reporting anything.
static bool spvc_ok(spvc_context context, spvc_result res, const char* what) {
    if (res == SPVC_SUCCESS) {
        return true;
    }
    LOG_E("Error: %s failed in spirv-cross: %s", what, spvc_context_get_last_error_string(context))
    return false;
}

static std::string spirv_to_essl(std::vector<unsigned int> spirv, uint essl_version, GLenum glsl_type,
                                 bool strip_auto_input_locations, bool strip_auto_output_locations, int& errc) {
    spvc_parsed_ir ir = nullptr;
    spvc_compiler compiler_glsl = nullptr;
    spvc_compiler_options options = nullptr;
    const char* result = nullptr;

    const SpvId* p_spirv = spirv.data();
    size_t word_count = spirv.size();

    LOG_D("spirv_code.size(): %d", spirv.size())

    // Declared before 'essl': the compiled source lives in context-owned memory and is only
    // copied out when the std::string is constructed, so the guard has to outlive it.
    spvc_context_guard_t guard;
    if (spvc_context_create(&guard.context) != SPVC_SUCCESS || !guard.context) {
        LOG_E("Error: could not create a spirv-cross context.")
        errc = -1;
        return "";
    }
    spvc_context context = guard.context;

    if (!spvc_ok(context, spvc_context_parse_spirv(context, p_spirv, word_count, &ir), "spvc_context_parse_spirv") ||
        !ir) {
        errc = -1;
        return "";
    }
    if (!spvc_ok(context,
                 spvc_context_create_compiler(context, SPVC_BACKEND_GLSL, ir, SPVC_CAPTURE_MODE_TAKE_OWNERSHIP,
                                              &compiler_glsl),
                 "spvc_context_create_compiler") ||
        !compiler_glsl) {
        errc = -1;
        return "";
    }
    if (!spvc_ok(context, spvc_compiler_create_compiler_options(compiler_glsl, &options),
                 "spvc_compiler_create_compiler_options") ||
        !options) {
        errc = -1;
        return "";
    }
    // A silently dropped GLSL_ES option would emit desktop GLSL and hand it straight to the
    // driver, so these are checked too.
    if (!spvc_ok(context,
                 spvc_compiler_options_set_uint(options, SPVC_COMPILER_OPTION_GLSL_VERSION,
                                                essl_version >= 300 ? essl_version : 300),
                 "spvc_compiler_options_set_uint") ||
        !spvc_ok(context, spvc_compiler_options_set_bool(options, SPVC_COMPILER_OPTION_GLSL_ES, SPVC_TRUE),
                 "spvc_compiler_options_set_bool") ||
        !spvc_ok(context, spvc_compiler_install_compiler_options(compiler_glsl, options),
                 "spvc_compiler_install_compiler_options")) {
        errc = -1;
        return "";
    }
    // Shaders without explicit layout(location = ...) on a given IO direction
    // rely on glBindAttribLocation and name-based varying linking. glslang's
    // setAutoMapLocations() invents sequential locations required by SPIR-V,
    // which in ESSL >= 3.10 would override glBindAttribLocation and mismatch
    // varyings declared in different orders. Check input and output directions
    // independently so an explicit `layout(location = 0) out vec4 fragColor` on
    // a fragment shader does not stop stripping auto-mapped `in` locations when
    // the paired vertex shader strips its `out` locations.
    if (strip_auto_input_locations || (strip_auto_output_locations && glsl_type != GL_FRAGMENT_SHADER)) {
        spvc_resources resources = nullptr;
        if (spvc_ok(context, spvc_compiler_create_shader_resources(compiler_glsl, &resources),
                    "spvc_compiler_create_shader_resources") &&
            resources) {
            const spvc_reflected_resource* list = nullptr;
            size_t count = 0;
            if (strip_auto_input_locations &&
                spvc_ok(context,
                        spvc_resources_get_resource_list_for_type(resources, SPVC_RESOURCE_TYPE_STAGE_INPUT, &list,
                                                                  &count),
                        "spvc_resources_get_resource_list_for_type(STAGE_INPUT)")) {
                for (size_t i = 0; i < count; ++i) {
                    spvc_compiler_unset_decoration(compiler_glsl, list[i].id, SpvDecorationLocation);
                }
            }
            if (strip_auto_output_locations && glsl_type != GL_FRAGMENT_SHADER &&
                spvc_ok(context,
                        spvc_resources_get_resource_list_for_type(resources, SPVC_RESOURCE_TYPE_STAGE_OUTPUT, &list,
                                                                  &count),
                        "spvc_resources_get_resource_list_for_type(STAGE_OUTPUT)")) {
                for (size_t i = 0; i < count; ++i) {
                    spvc_compiler_unset_decoration(compiler_glsl, list[i].id, SpvDecorationLocation);
                }
            }
        }
    }
    if (!spvc_ok(context, spvc_compiler_compile(compiler_glsl, &result), "spvc_compiler_compile") || !result) {
        errc = -1;
        return "";
    }

    std::string essl = result;

    errc = 0;
    return essl;
}

static bool is_ident_char(unsigned char c) {
    return std::isalnum(c) || c == '_';
}

static std::string strip_glsl_comments(std::string_view src) {
    std::string out;
    out.reserve(src.size());
    const size_t n = src.size();
    for (size_t i = 0; i < n;) {
        if (i + 1 < n && src[i] == '/' && src[i + 1] == '/') {
            i += 2;
            while (i < n && src[i] != '\n') ++i;
            out.push_back(' ');
        } else if (i + 1 < n && src[i] == '/' && src[i + 1] == '*') {
            i += 2;
            while (i + 1 < n && !(src[i] == '*' && src[i + 1] == '/')) {
                if (src[i] == '\n') out.push_back('\n');
                ++i;
            }
            if (i + 1 < n) {
                i += 2;
            } else {
                i = n;
            }
            out.push_back(' ');
        } else {
            out.push_back(src[i++]);
        }
    }
    return out;
}

static bool has_identifier(const std::string& src, const char* ident) {
    const size_t n = strlen(ident);
    size_t pos = 0;
    while ((pos = src.find(ident, pos)) != std::string::npos) {
        const bool left_ok = (pos == 0) || !is_ident_char(static_cast<unsigned char>(src[pos - 1]));
        const bool right_ok = (pos + n == src.size()) || !is_ident_char(static_cast<unsigned char>(src[pos + n]));
        if (left_ok && right_ok) return true;
        pos += n;
    }
    return false;
}

static bool has_io_layout_location(const std::string& uncommented_src, bool want_input) {
    const size_t n = uncommented_src.size();
    bool at_line_start = true;
    int brace_depth = 0;
    int paren_depth = 0;
    bool stmt_has_location = false;
    bool stmt_has_in = false;
    bool stmt_has_out = false;
    bool stmt_is_non_io = false;

    auto finish_stmt = [&]() -> bool {
        const bool matched = stmt_has_location && !stmt_is_non_io && (want_input ? stmt_has_in : stmt_has_out);
        stmt_has_location = false;
        stmt_has_in = false;
        stmt_has_out = false;
        stmt_is_non_io = false;
        return matched;
    };

    for (size_t i = 0; i < n;) {
        const char c = uncommented_src[i];
        if (c == '\n') {
            at_line_start = true;
            ++i;
            continue;
        }
        if (at_line_start && c == '#') {
            while (i < n && uncommented_src[i] != '\n') ++i;
            continue;
        }
        if (!std::isspace(static_cast<unsigned char>(c))) {
            at_line_start = false;
        }

        if (c == '{') {
            if (brace_depth == 0 && finish_stmt()) return true;
            ++brace_depth;
            ++i;
            continue;
        }
        if (c == '}') {
            if (brace_depth > 0) --brace_depth;
            if (brace_depth == 0) {
                stmt_has_location = false;
                stmt_has_in = false;
                stmt_has_out = false;
                stmt_is_non_io = false;
            }
            ++i;
            continue;
        }
        if (brace_depth > 0) {
            ++i;
            continue;
        }

        if (c == ';') {
            if (finish_stmt()) return true;
            ++i;
            continue;
        }
        if (c == '(') {
            ++paren_depth;
            ++i;
            continue;
        }
        if (c == ')') {
            if (paren_depth > 0) --paren_depth;
            ++i;
            continue;
        }

        if (paren_depth == 0 && (std::isalpha(static_cast<unsigned char>(c)) || c == '_')) {
            const size_t start = i;
            ++i;
            while (i < n && is_ident_char(static_cast<unsigned char>(uncommented_src[i]))) ++i;
            const std::string_view tok(uncommented_src.data() + start, i - start);
            if (tok == "layout") {
                size_t j = i;
                while (j < n && std::isspace(static_cast<unsigned char>(uncommented_src[j]))) ++j;
                if (j < n && uncommented_src[j] == '(') {
                    int depth = 1;
                    const size_t inner_start = ++j;
                    while (j < n && depth > 0) {
                        if (uncommented_src[j] == '(')
                            ++depth;
                        else if (uncommented_src[j] == ')')
                            --depth;
                        ++j;
                    }
                    const size_t inner_end = (depth == 0) ? (j - 1) : j;
                    if (has_identifier(uncommented_src.substr(inner_start, inner_end - inner_start), "location")) {
                        stmt_has_location = true;
                    }
                    i = j;
                }
            } else if (tok == "in") {
                stmt_has_in = true;
            } else if (tok == "out") {
                stmt_has_out = true;
            } else if (tok == "uniform" || tok == "buffer" || tok == "shared") {
                stmt_is_non_io = true;
            }
            continue;
        }
        ++i;
    }
    return finish_stmt();
}

static std::string_view trim_sv(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return s;
}

static std::optional<bool> eval_simple_pp_expr(std::string_view expr, int effective_version) {
    expr = trim_sv(expr);
    while (expr.size() >= 2 && expr.front() == '(' && expr.back() == ')') {
        int depth = 0;
        bool wraps = true;
        for (size_t i = 0; i < expr.size(); ++i) {
            if (expr[i] == '(') ++depth;
            else if (expr[i] == ')') {
                --depth;
                if (depth == 0 && i + 1 < expr.size()) {
                    wraps = false;
                    break;
                }
            }
        }
        if (!wraps) break;
        expr = trim_sv(expr.substr(1, expr.size() - 2));
    }

    if (expr == "0") return false;
    if (expr == "1") return true;

    auto parse_atom = [&](std::string_view s) -> std::optional<int> {
        s = trim_sv(s);
        if (s == "__VERSION__") return effective_version;
        if (s.empty()) return std::nullopt;
        int val = 0;
        for (char ch : s) {
            if (!std::isdigit(static_cast<unsigned char>(ch))) return std::nullopt;
            if (val > 100000) return std::nullopt;
            val = val * 10 + (ch - '0');
        }
        return val;
    };

    const char* ops[] = {"<=", ">=", "==", "!=", "<", ">"};
    for (const char* op : ops) {
        const size_t op_len = strlen(op);
        const size_t pos = expr.find(op);
        if (pos == std::string_view::npos) continue;
        // Avoid matching `<` inside `<=` etc. (two-char ops are checked first, and
        // reject anything with extra operator characters on either side).
        const auto lhs = parse_atom(expr.substr(0, pos));
        const auto rhs = parse_atom(expr.substr(pos + op_len));
        if (!lhs.has_value() || !rhs.has_value()) return std::nullopt;
        if (strcmp(op, "<=") == 0) return *lhs <= *rhs;
        if (strcmp(op, ">=") == 0) return *lhs >= *rhs;
        if (strcmp(op, "==") == 0) return *lhs == *rhs;
        if (strcmp(op, "!=") == 0) return *lhs != *rhs;
        if (strcmp(op, "<") == 0) return *lhs < *rhs;
        if (strcmp(op, ">") == 0) return *lhs > *rhs;
    }
    return std::nullopt;
}

// Filters out lines inside provably inactive `#if 0` / `#if __VERSION__ < ...`
// blocks while keeping unknown `#ifdef` / `#if` branches active conservatively.
static std::string strip_inactive_version_branches(const std::string& uncommented_src, int effective_version) {
    struct Branch {
        bool parent_active;
        bool known;
        bool taken;
        bool matched_any;
    };
    std::vector<Branch> stack;
    auto is_active = [&]() -> bool {
        if (stack.empty()) return true;
        const Branch& top = stack.back();
        return top.parent_active && (!top.known || top.taken);
    };

    std::string out;
    out.reserve(uncommented_src.size());
    const size_t n = uncommented_src.size();
    size_t pos = 0;
    while (pos < n) {
        size_t eol = uncommented_src.find('\n', pos);
        const size_t line_end = (eol == std::string::npos) ? n : eol;
        const std::string_view raw_line(uncommented_src.data() + pos, line_end - pos);
        const std::string_view trimmed = trim_sv(raw_line);
        pos = (eol == std::string::npos) ? n : (eol + 1);

        if (!trimmed.empty() && trimmed.front() == '#') {
            std::string_view dir = trim_sv(trimmed.substr(1));
            size_t kw_end = 0;
            while (kw_end < dir.size() && std::isalpha(static_cast<unsigned char>(dir[kw_end]))) ++kw_end;
            const std::string_view kw = dir.substr(0, kw_end);
            const std::string_view rest = trim_sv(dir.substr(kw_end));

            if (kw == "if") {
                const bool parent = is_active();
                const auto val = eval_simple_pp_expr(rest, effective_version);
                if (val.has_value()) {
                    stack.push_back({parent, true, *val, *val});
                } else {
                    stack.push_back({parent, false, true, false});
                }
                continue;
            }
            if (kw == "ifdef" || kw == "ifndef") {
                stack.push_back({is_active(), false, true, false});
                continue;
            }
            if (kw == "elif") {
                if (!stack.empty()) {
                    Branch& top = stack.back();
                    if (top.known) {
                        if (top.matched_any) {
                            top.taken = false;
                        } else {
                            const auto val = eval_simple_pp_expr(rest, effective_version);
                            if (val.has_value()) {
                                top.taken = *val;
                                if (*val) top.matched_any = true;
                            } else {
                                top.known = false;
                                top.taken = true;
                            }
                        }
                    } else {
                        top.taken = true;
                    }
                }
                continue;
            }
            if (kw == "else") {
                if (!stack.empty()) {
                    Branch& top = stack.back();
                    if (top.known) {
                        top.taken = !top.matched_any;
                        top.matched_any = true;
                    } else {
                        top.taken = true;
                    }
                }
                continue;
            }
            if (kw == "endif") {
                if (!stack.empty()) stack.pop_back();
                continue;
            }
        }

        if (is_active()) {
            out.append(raw_line);
            out.push_back('\n');
        }
    }
    return out;
}

// Returns true when a fragment shader already declares a non-builtin top-level
// `out` variable (e.g. `out vec4 fragColor;`), so injecting a synthetic
// `mg_gl_FragColor` output would collide with it.
static bool has_explicit_frag_output(const std::string& active_uncommented_glsl) {
    const size_t n = active_uncommented_glsl.size();
    bool at_line_start = true;
    int brace_depth = 0;
    int paren_depth = 0;
    bool stmt_has_out = false;
    std::string_view last_ident;

    auto finish_stmt = [&]() -> bool {
        const bool is_user_out =
            stmt_has_out && !last_ident.empty() &&
            !(last_ident.size() >= 3 && last_ident.compare(0, 3, "gl_") == 0);
        stmt_has_out = false;
        last_ident = {};
        return is_user_out;
    };

    for (size_t i = 0; i < n;) {
        const char c = active_uncommented_glsl[i];
        if (c == '\n') {
            at_line_start = true;
            ++i;
            continue;
        }
        if (at_line_start && c == '#') {
            while (i < n && active_uncommented_glsl[i] != '\n') ++i;
            continue;
        }
        if (!std::isspace(static_cast<unsigned char>(c))) {
            at_line_start = false;
        }
        if (c == '{') {
            stmt_has_out = false;
            last_ident = {};
            ++brace_depth;
            ++i;
            continue;
        }
        if (c == '}') {
            if (brace_depth > 0) --brace_depth;
            if (brace_depth == 0) {
                stmt_has_out = false;
                last_ident = {};
            }
            ++i;
            continue;
        }
        if (brace_depth > 0) {
            ++i;
            continue;
        }
        if (c == ';') {
            if (finish_stmt()) return true;
            ++i;
            continue;
        }
        if (c == '(') {
            ++paren_depth;
            ++i;
            continue;
        }
        if (c == ')') {
            if (paren_depth > 0) --paren_depth;
            ++i;
            continue;
        }
        if (paren_depth == 0 && (std::isalpha(static_cast<unsigned char>(c)) || c == '_')) {
            const size_t start = i;
            ++i;
            while (i < n && is_ident_char(static_cast<unsigned char>(active_uncommented_glsl[i]))) ++i;
            const std::string_view tok(active_uncommented_glsl.data() + start, i - start);
            if (tok == "out") {
                stmt_has_out = true;
            } else {
                last_ident = tok;
            }
            continue;
        }
        ++i;
    }
    return false;
}

static bool glslang_inited = false;
std::string GLSLtoGLSLES_2(const char* glsl_code, GLenum glsl_type, uint essl_version, int& return_code) {
    const std::string uncommented_orig = strip_glsl_comments(glsl_code);
    const bool strip_auto_input_locations = !has_io_layout_location(uncommented_orig, /*want_input=*/true);
    const bool strip_auto_output_locations =
        (glsl_type != GL_FRAGMENT_SHADER) && !has_io_layout_location(uncommented_orig, /*want_input=*/false);
    std::string correct_glsl_str = preprocess_glsl(glsl_code, glsl_type);
    LOG_D("Firstly converted GLSL:\n%s", correct_glsl_str.c_str())
    const std::string uncommented_glsl = strip_glsl_comments(correct_glsl_str);
    bool needs_legacy_lowering = false;
    int glsl_version = get_or_add_glsl_version(correct_glsl_str, uncommented_glsl, needs_legacy_lowering);
    const std::string active_glsl = strip_inactive_version_branches(uncommented_glsl, glsl_version);
    const bool has_frag_out = (glsl_type == GL_FRAGMENT_SHADER) && has_explicit_frag_output(active_glsl);
    const bool uses_frag_color =
        (glsl_type == GL_FRAGMENT_SHADER) && !has_frag_out && has_identifier(active_glsl, "gl_FragColor");
    const bool uses_frag_data =
        (glsl_type == GL_FRAGMENT_SHADER) && !has_frag_out && has_identifier(active_glsl, "gl_FragData");
    if (needs_legacy_lowering) {
        std::string legacy_preamble;
        if (glsl_type == GL_VERTEX_SHADER) {
            legacy_preamble += "#define attribute in\n#define varying out\n";
        } else if (glsl_type == GL_FRAGMENT_SHADER) {
            legacy_preamble += "#define varying in\n";
            if (uses_frag_data && !uses_frag_color) {
                legacy_preamble +=
                    "layout(location = 0) out vec4 mg_gl_FragData[8];\n#define gl_FragData mg_gl_FragData\n";
            } else if (uses_frag_color && !uses_frag_data) {
                legacy_preamble +=
                    "layout(location = 0) out vec4 mg_gl_FragColor;\n#define gl_FragColor mg_gl_FragColor\n";
            } else if (uses_frag_color && uses_frag_data) {
                // Keep location = 0 single-owner when both names appear (e.g. across #ifdef branches).
                legacy_preamble +=
                    "layout(location = 0) out vec4 mg_gl_FragData[8];\n"
                    "#define gl_FragData mg_gl_FragData\n"
                    "#define gl_FragColor mg_gl_FragData[0]\n";
            }
        }
        legacy_preamble +=
            "#define texture2D texture\n"
            "#define texture2DProj textureProj\n"
            "#define texture2DLod textureLod\n"
            "#define texture2DProjLod textureProjLod\n"
            "#define texture1D texture\n"
            "#define texture3D texture\n"
            "#define textureCube texture\n";
        size_t insert_pos = find_insertion_point(correct_glsl_str);
        correct_glsl_str.insert(insert_pos, legacy_preamble);
    } else if (glsl_type == GL_FRAGMENT_SHADER && uses_frag_color) {
        if (glsl_version < 330) {
            correct_glsl_str = replace_line_starting_with(correct_glsl_str, "#version", "#version 330\n");
            glsl_version = 330;
        }
        size_t insert_pos = find_insertion_point(correct_glsl_str);
        correct_glsl_str.insert(
            insert_pos, "layout(location = 0) out vec4 mg_gl_FragColor;\n#define gl_FragColor mg_gl_FragColor\n");
    }

    if (!glslang_inited) {
        glslang::InitializeProcess();
        glslang_inited = true;
    }
    const char* s[] = {correct_glsl_str.c_str()};
    int errc = 0;
    std::vector<unsigned int> spirv_code = glsl_to_spirv(glsl_type, glsl_version, s, errc);
    if (errc != 0) {
        return_code = -1;
        return "";
    }
    errc = 0;
    std::string essl = spirv_to_essl(spirv_code, essl_version, glsl_type, strip_auto_input_locations,
                                     strip_auto_output_locations, errc);
    if (errc != 0) {
        return_code = -2;
        return "";
    }

    // Post-processing ESSL
    essl = restore_reserved_identifiers(essl, glsl_code);

    if (glsl_type != GL_COMPUTE_SHADER) {
        essl = removeLayoutBinding(essl);
    }
    essl = processOutColorLocations(essl);
    essl = forceSupporterOutput(essl);

    LOG_D("Originally GLSL to GLSL ES Complete: \n%s", essl.c_str())
    return_code = errc;
    return essl;
}

std::string GLSLtoGLSLES_1(const char* glsl_code, GLenum glsl_type, uint esversion, int& return_code) { // useless now
    /*
#if !defined(__APPLE__)
    LOG_W("Warning: use glsl optimizer to convert shader.")
    if (esversion < 300) esversion = 300;
    std::string result = MesaConvertShader(glsl_code, glsl_type == GL_VERTEX_SHADER ? GL_VERTEX_SHADER :
GL_FRAGMENT_SHADER, 460LL, esversion);

    return_code = 0;
    return result;
#else
    LOG_W_FORCE("Cannot convert glsl with version %d in MacOS/iOS", esversion);
    return std::string(glsl_code);
#endif
    */
}
