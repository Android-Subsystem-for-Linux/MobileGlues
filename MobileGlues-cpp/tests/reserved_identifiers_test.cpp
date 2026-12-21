// Host unit test for restore_reserved_identifiers.
// Links gl/glsl/reserved_identifiers.cpp directly.
#include <cstdio>
#include <string>

#include "gl/glsl/reserved_identifiers.h"

static int fails = 0;

static void eq(const char* what, const std::string& got, const std::string& want) {
    if (got != want) {
        printf("  FAIL %s\n    got :\n%s\n    want:\n%s\n", what, got.c_str(), want.c_str());
        ++fails;
    }
}

int main() {
    printf("1. Qt 6 SPIRV-Cross uniform struct (_23 / _25) restoration\n");
    {
        const std::string orig = R"(#version 150
struct buf { mat4 qt_Matrix; float opacity; };
uniform buf _23;
uniform sampler2D qt_Texture;
out vec4 fragColor;
in vec2 qt_TexCoord;
void main() { fragColor = texture(qt_Texture, qt_TexCoord) * _23.opacity; }
)";
        const std::string essl = R"(#version 310 es
precision highp float;
struct buf { mat4 qt_Matrix; float opacity; };
uniform buf _RESERVED_IDENTIFIER_FIXUP_23;
uniform highp sampler2D qt_Texture;
layout(location = 0) out vec4 fragColor;
in vec2 qt_TexCoord;
void main() { fragColor = texture(qt_Texture, qt_TexCoord) * _RESERVED_IDENTIFIER_FIXUP_23.opacity; }
)";
        const std::string want = R"(#version 310 es
precision highp float;
struct buf { mat4 qt_Matrix; float opacity; };
uniform buf _23;
uniform highp sampler2D qt_Texture;
layout(location = 0) out vec4 fragColor;
in vec2 qt_TexCoord;
void main() { fragColor = texture(qt_Texture, qt_TexCoord) * _23.opacity; }
)";
        eq("restore _23", restore_reserved_identifiers(essl, orig), want);
    }

    printf("2. collision with SPIRV-Cross internal SSA temporary of the same name\n");
    {
        const std::string orig = R"(#version 150
struct buf { float opacity; };
uniform buf _23;
uniform sampler2D tex;
in vec2 uv;
out vec4 fragColor;
void main() { fragColor = texture(tex, uv) * _23.opacity; }
)";
        const std::string essl = R"(#version 310 es
struct buf { float opacity; };
uniform buf _RESERVED_IDENTIFIER_FIXUP_23;
uniform highp sampler2D tex;
in vec2 uv;
out vec4 fragColor;
void main() {
    vec4 _23 = texture(tex, uv);
    fragColor = _23 * _RESERVED_IDENTIFIER_FIXUP_23.opacity;
}
)";
        const std::string want = R"(#version 310 es
struct buf { float opacity; };
uniform buf _23;
uniform highp sampler2D tex;
in vec2 uv;
out vec4 fragColor;
void main() {
    vec4 _mg_spv_23 = texture(tex, uv);
    fragColor = _mg_spv_23 * _23.opacity;
}
)";
        eq("rename colliding SSA tmp before restoring _23", restore_reserved_identifiers(essl, orig), want);
    }

    printf("3. struct member _m0 and derived _14_tmp restoration\n");
    {
        const std::string orig = R"(#version 150
struct S { float _m0; };
uniform S _14_buf;
void main() { float v = _14_buf._m0; }
)";
        const std::string essl = R"(#version 310 es
struct S { float _RESERVED_IDENTIFIER_FIXUP_m0; };
uniform S _RESERVED_IDENTIFIER_FIXUP_14_buf;
void main() { float v = _RESERVED_IDENTIFIER_FIXUP_14_buf._RESERVED_IDENTIFIER_FIXUP_m0; }
)";
        const std::string want = R"(#version 310 es
struct S { float _m0; };
uniform S _14_buf;
void main() { float v = _14_buf._m0; }
)";
        eq("restore _m0 and _14_buf", restore_reserved_identifiers(essl, orig), want);
    }

    printf("4. reserved gl_ prefix, comments, preprocessor lines, and literal fixup names untouched\n");
    {
        const std::string orig = R"(#version 150
uniform float _23;
uniform float _RESERVED_IDENTIFIER_FIXUP_99;
void main() {}
)";
        const std::string essl = R"(#version 310 es
#define KEEP _RESERVED_IDENTIFIER_FIXUP_23
// _RESERVED_IDENTIFIER_FIXUP_23
/* _RESERVED_IDENTIFIER_FIXUP_23 */
uniform float _RESERVED_IDENTIFIER_FIXUP_gl_Bad;
uniform float _RESERVED_IDENTIFIER_FIXUP_99;
uniform float _RESERVED_IDENTIFIER_FIXUP_23;
void main() {}
)";
        const std::string want = R"(#version 310 es
#define KEEP _RESERVED_IDENTIFIER_FIXUP_23
// _RESERVED_IDENTIFIER_FIXUP_23
/* _RESERVED_IDENTIFIER_FIXUP_23 */
uniform float _RESERVED_IDENTIFIER_FIXUP_gl_Bad;
uniform float _RESERVED_IDENTIFIER_FIXUP_99;
uniform float _23;
void main() {}
)";
        eq("leave gl_, literal fixup, comments, preprocessor untouched", restore_reserved_identifiers(essl, orig), want);
    }

    printf("5. fast path when no fixup prefix is present\n");
    {
        const std::string essl = "#version 310 es\nuniform float opacity;\nvoid main() {}\n";
        eq("no fixup untouched", restore_reserved_identifiers(essl, essl), essl);
    }

    printf("6. trailing underscore identifier collision avoids generating reserved __\n");
    {
        const std::string orig = R"(#version 150
uniform float _23_;
uniform float _mg_spv_23_;
void main() { float v = _23_ + _mg_spv_23_; }
)";
        const std::string essl = R"(#version 310 es
uniform float _RESERVED_IDENTIFIER_FIXUP_23_;
uniform float _mg_spv_23_;
void main() {
    float _23_ = _mg_spv_23_;
    float v = _RESERVED_IDENTIFIER_FIXUP_23_ + _23_;
}
)";
        const std::string want = R"(#version 310 es
uniform float _23_;
uniform float _mg_spv_23_;
void main() {
    float _mg_spv_23_1 = _mg_spv_23_;
    float v = _23_ + _mg_spv_23_1;
}
)";
        const std::string got = restore_reserved_identifiers(essl, orig);
        eq("avoid __ when orig_name ends with _", got, want);
        if (got.find("__") != std::string::npos) {
            printf("  FAIL generated identifier contains reserved __:\n%s\n", got.c_str());
            ++fails;
        }
    }

    printf("\n%s (%d failures)\n", fails ? "FAILED" : "all checks passed", fails);
    return fails != 0;
}
