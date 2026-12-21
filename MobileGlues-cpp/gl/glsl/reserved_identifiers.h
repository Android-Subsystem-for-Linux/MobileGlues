// MobileGlues - gl/glsl/reserved_identifiers.h
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v2.1:
//   https://www.gnu.org/licenses/old-licenses/lgpl-2.1.txt
// SPDX-License-Identifier: LGPL-2.1-only
// End of Source File Header
#ifndef MOBILEGLUES_RESERVED_IDENTIFIERS_H
#define MOBILEGLUES_RESERVED_IDENTIFIERS_H

#include <string>

// Restores user-declared identifiers that SPIRV-Cross renamed with its
// `_RESERVED_IDENTIFIER_FIXUP` prefix (`_[0-9]+`, `_[0-9]+_.*`, and struct
// members `_m[0-9]+`).
//
// Toolchains that cross-compile shaders to desktop GLSL via SPIRV-Cross (such
// as Qt 6's `qsb`) routinely emit valid GLSL interface names like `uniform buf
// _23;` and query them at runtime with `glGetUniformLocation(prog,
// "_23.opacity")`. Re-translating that GLSL through glslang + SPIRV-Cross
// triggers SPIRV-Cross's reserved-identifier fixup and turns `_23` into
// `_RESERVED_IDENTIFIER_FIXUP_23`, causing every runtime reflection lookup to
// fail.
//
// Whenever SPIRV-Cross also emitted an internal temporary or unnamed member
// with the same `orig` name in `essl`, that internal identifier is first moved
// to a fresh non-colliding `_mg_spv*` name in the same single pass so the
// restored interface identifier cannot be shadowed or collide.
std::string restore_reserved_identifiers(const std::string& essl, const std::string& original_glsl);

#endif // MOBILEGLUES_RESERVED_IDENTIFIERS_H
