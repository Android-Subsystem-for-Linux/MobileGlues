// MobileGlues - gl/ExtWrappers/MultiBindWrapper.cpp
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v2.1:
//   https://www.gnu.org/licenses/old-licenses/lgpl-2.1.txt
// SPDX-License-Identifier: LGPL-2.1-only
// End of Source File Header

#include "MultiBindWrapper.h"
#include <cassert>
#include "../../gles/loader.h"
#include "../texture.h"

#define DEBUG 0

namespace {

GLenum bindingQueryForTextureTarget(GLenum target) {
    switch (target) {
    case GL_TEXTURE_2D:
        return GL_TEXTURE_BINDING_2D;
    case GL_TEXTURE_3D:
        return GL_TEXTURE_BINDING_3D;
    case GL_TEXTURE_2D_ARRAY:
        return GL_TEXTURE_BINDING_2D_ARRAY;
    case GL_TEXTURE_CUBE_MAP:
        return GL_TEXTURE_BINDING_CUBE_MAP;
    case GL_TEXTURE_CUBE_MAP_ARRAY:
        return GL_TEXTURE_BINDING_CUBE_MAP_ARRAY;
    case GL_TEXTURE_2D_MULTISAMPLE:
        return GL_TEXTURE_BINDING_2D_MULTISAMPLE;
    case GL_TEXTURE_2D_MULTISAMPLE_ARRAY:
        return GL_TEXTURE_BINDING_2D_MULTISAMPLE_ARRAY;
    case GL_TEXTURE_BUFFER:
        return GL_TEXTURE_BINDING_BUFFER;
    default:
        return 0;
    }
}

GLenum resolveImageInternalFormat(TextureObject* texObject, GLuint texture) {
    if (texObject->internal_format != 0 || GLES.glGetTexLevelParameteriv == nullptr) {
        return texObject->internal_format;
    }

    const GLenum target = ConvertTextureTargetToGLEnum(texObject->target);
    GLuint prevTex = 0;
    bool canRestore = mg_driver_texture_binding(target, &prevTex);
    if (!canRestore) {
        const GLenum query = bindingQueryForTextureTarget(target);
        if (query != 0 && GLES.glGetIntegerv != nullptr) {
            GLint queried = 0;
            GLES.glGetIntegerv(query, &queried);
            prevTex = static_cast<GLuint>(queried);
            canRestore = true;
        }
    }
    if (!canRestore || (prevTex != texture && GLES.glBindTexture == nullptr)) {
        return texObject->internal_format;
    }

    if (prevTex != texture) {
        GLES.glBindTexture(target, texture);
    }
    GLint queriedFormat = 0;
    const GLenum queryTarget = (target == GL_TEXTURE_CUBE_MAP) ? GL_TEXTURE_CUBE_MAP_POSITIVE_X : target;
    GLES.glGetTexLevelParameteriv(queryTarget, 0, GL_TEXTURE_INTERNAL_FORMAT, &queriedFormat);
    if (prevTex != texture) {
        GLES.glBindTexture(target, prevTex);
    }
    if (queriedFormat != 0) {
        texObject->internal_format = static_cast<GLenum>(queriedFormat);
    }
    return texObject->internal_format;
}

} // namespace

void glBindTextures(GLuint first, GLsizei count, const GLuint* textures) {
    // The unit the driver is on, tracked as this layer issues glActiveTexture.
    // GL_ACTIVE_TEXTURE has no case in this layer's glGetIntegerv, so asking for it
    // walks the whole switch and then round trips to the driver for a number that
    // is already known. Every bind below goes through this layer's glActiveTexture,
    // which keeps that number written, so it is still right when it is handed back.
    const GLenum prevUnit = GL_TEXTURE0 + static_cast<GLuint>(mg_driver_active_texture_unit());
    for (GLsizei i = 0; i < count; ++i) {
        // ARB_multi_bind allows 'textures' itself to be NULL, and allows any entry to
        // be zero; both mean "unbind these units". The spec unbinds every target on the
        // unit; only GL_TEXTURE_2D is dropped here, because a zero name carries no
        // target and this wrapper has no record of which others the unit held. A unit
        // left holding a non-2D binding is a known deviation -- but it is the one the
        // previous code had too, on top of faulting on the name lookup.
        GLuint tex = textures ? textures[i] : 0u;
        if (tex == 0) {
            glActiveTexture(GL_TEXTURE0 + first + i);
            glBindTexture(GL_TEXTURE_2D, 0);
            continue;
        }
        // The object table only learns a name once glBindTexture has seen it, so a name
        // straight out of glGenTextures, or one already deleted, looks up as null here.
        // Reading its target used to fault; leave the unit as it is instead.
        TextureObject* texObject = mgGetTexObjectByID(tex);
        if (texObject == nullptr) {
            continue;
        }
        glActiveTexture(GL_TEXTURE0 + first + i);
        glBindTexture(ConvertTextureTargetToGLEnum(texObject->target), tex);
    }
    glActiveTexture(prevUnit);
}

void glBindSamplers(GLuint first, GLsizei count, const GLuint* samplers) {
    for (GLsizei i = 0; i < count; ++i) {
        glBindSampler(first + i, samplers[i]);
    }
}

void glBindImageTextures(GLuint first, GLsizei count, const GLuint* textures) {
    for (int i = 0; i < count; i++) {
        // A name the layer has never bound has no entry in the object table, so the lookup
        // comes back null and reading its internal format straight out of the argument list
        // faulted. Such a unit gets the same zero binding an absent name gets.
        TextureObject* texObject =
            (textures != nullptr && textures[i] != 0) ? mgGetTexObjectByID(textures[i]) : nullptr;
        if (texObject == nullptr) {
            glBindImageTexture(first + i, 0, 0, GL_FALSE, 0, GL_READ_ONLY, GL_R8);
        } else {
            const GLenum format = resolveImageInternalFormat(texObject, textures[i]);
            glBindImageTexture(first + i, textures[i], 0, GL_TRUE, 0, GL_READ_WRITE, format);
        }
    }
}

void glBindVertexBuffers(GLuint first, GLsizei count, const GLuint* buffers, const GLintptr* offsets,
                         const GLsizei* strides) {
    for (GLsizei i = 0; i < count; ++i) {
        glBindVertexBuffer(first + i, buffers[i], offsets[i], strides[i]);
    }
}
