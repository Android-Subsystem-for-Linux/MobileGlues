// MobileGlues - glx/lookup.cpp
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v2.1:
//   https://www.gnu.org/licenses/old-licenses/lgpl-2.1.txt
// SPDX-License-Identifier: LGPL-2.1-only
// End of Source File Header

#include "lookup.h"

#include "../config/settings.h"
#include "../gl/envvars.h"
#include "../gl/log.h"
#include "../gl/mg.h"
#include "../includes.h"
#include <EGL/egl.h>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>

#define DEBUG 0

// The application can ask for a multi-draw entry point by name and call the
// result directly, bypassing the dispatcher in gl/multidraw.cpp. Hand back the
// symbol implementing whatever backend that entry point resolved to, so both
// routes agree. The suffix table lives in config/settings.cpp for exactly that
// reason.
std::string handle_multidraw_func_name(std::string name) {
    md_entry_t entry;
    if (name == "glMultiDrawElements") {
        entry = md_entry_t::Elements;
    } else if (name == "glMultiDrawElementsBaseVertex") {
        entry = md_entry_t::ElementsBaseVertex;
    } else {
        // Everything else -- glMultiDrawArrays, the two *Indirect entry points and
        // every EXT/ARB alias -- is a single exported definition that selects its
        // own backend internally, so the plain name is already correct.
        return name;
    }

    const char* suffix = md_backend_suffix(multidraw_backend_of(entry));
    if (!suffix) {
        // Auto should never survive init_settings_post. Fall back to the
        // dispatcher rather than to dlsym of a name that does not exist.
        LOG_W_FORCE("handle_multidraw_func_name: %s has no resolved backend, using the dispatcher", name.c_str())
        return name;
    }
    return "mg_" + name + suffix;
}

void* glXGetProcAddress(const char* name) {
    LOG()
    if (!name || name[0] == '\0') {
        return nullptr;
    }
#ifdef MG_NO_PUBLIC_EGL
    mg_ensure_init();
#endif
    std::string real_func_name = handle_multidraw_func_name(std::string(name));
#ifdef __APPLE__
    return dlsym((void*)(~(uintptr_t)0), real_func_name.c_str());
#else
    static void* self_handle = []() -> void* {
        Dl_info info{};
        if (dladdr(reinterpret_cast<void*>(&glXGetProcAddress), &info) != 0 && info.dli_fname) {
            return dlopen(info.dli_fname, RTLD_NOLOAD | RTLD_LAZY);
        }
        return nullptr;
    }();
    void* proc = self_handle ? dlsym(self_handle, real_func_name.c_str()) : nullptr;
    if (!proc) {
        proc = dlsym(RTLD_DEFAULT, real_func_name.c_str());
    }

    if (!proc) {
        LOG_W("Failed to get OpenGL function: %s", real_func_name.c_str())
        return nullptr;
    }

    return proc;
#endif
}

void* glXGetProcAddressARB(const char* name) {
    return glXGetProcAddress(name);
}

void* glXGetCurrentContext(void) {
    return nullptr;
}

void* glXGetCurrentDisplay(void) {
    return nullptr;
}

unsigned long glXGetCurrentDrawable(void) {
    return 0;
}

unsigned long glXGetCurrentReadDrawable(void) {
    return 0;
}

int glXQueryExtension(void* /*dpy*/, int* /*errorBase*/, int* /*eventBase*/) {
    return 0;
}

int glXQueryVersion(void* /*dpy*/, int* /*major*/, int* /*minor*/) {
    return 0;
}

// Standard GLX 1.0-1.4 stubs consistent with glXQueryExtension() == 0 so ELF
// binaries linked against libGL.so.1 / libGLX.so.0 (e.g. Qt6, GStreamer) load
// cleanly on Wayland/DRM systems without X11 GLX support.
namespace {
constexpr int kGlxNoExtension = 3; // GLX_NO_EXTENSION
}

void* glXChooseVisual(void* /*dpy*/, int /*screen*/, int* /*attribList*/) {
    return nullptr;
}

void* glXCreateContext(void* /*dpy*/, void* /*vis*/, void* /*shareList*/, int /*direct*/) {
    return nullptr;
}

void glXDestroyContext(void* /*dpy*/, void* /*ctx*/) {}

int glXMakeCurrent(void* /*dpy*/, unsigned long /*drawable*/, void* /*ctx*/) {
    return 0;
}

void glXCopyContext(void* /*dpy*/, void* /*src*/, void* /*dst*/, unsigned long /*mask*/) {}

void glXSwapBuffers(void* /*dpy*/, unsigned long /*drawable*/) {}

unsigned long glXCreateGLXPixmap(void* /*dpy*/, void* /*visual*/, unsigned long /*pixmap*/) {
    return 0;
}

void glXDestroyGLXPixmap(void* /*dpy*/, unsigned long /*pixmap*/) {}

int glXIsDirect(void* /*dpy*/, void* /*ctx*/) {
    return 0;
}

int glXGetConfig(void* /*dpy*/, void* /*visual*/, int /*attrib*/, int* /*value*/) {
    return kGlxNoExtension;
}

void glXWaitGL(void) {}

void glXWaitX(void) {}

void glXUseXFont(unsigned long /*font*/, int /*first*/, int /*count*/, int /*list*/) {}

const char* glXQueryExtensionsString(void* /*dpy*/, int /*screen*/) {
    return "";
}

const char* glXQueryServerString(void* /*dpy*/, int /*screen*/, int /*name*/) {
    return "";
}

const char* glXGetClientString(void* /*dpy*/, int /*name*/) {
    return "";
}

void* glXGetFBConfigs(void* /*dpy*/, int /*screen*/, int* nelements) {
    if (nelements) {
        *nelements = 0;
    }
    return nullptr;
}

void* glXChooseFBConfig(void* /*dpy*/, int /*screen*/, const int* /*attribList*/, int* nitems) {
    if (nitems) {
        *nitems = 0;
    }
    return nullptr;
}

int glXGetFBConfigAttrib(void* /*dpy*/, void* /*config*/, int /*attribute*/, int* /*value*/) {
    return kGlxNoExtension;
}

void* glXGetVisualFromFBConfig(void* /*dpy*/, void* /*config*/) {
    return nullptr;
}

unsigned long glXCreateWindow(void* /*dpy*/, void* /*config*/, unsigned long /*win*/, const int* /*attribList*/) {
    return 0;
}

void glXDestroyWindow(void* /*dpy*/, unsigned long /*window*/) {}

unsigned long glXCreatePixmap(void* /*dpy*/, void* /*config*/, unsigned long /*pixmap*/, const int* /*attribList*/) {
    return 0;
}

void glXDestroyPixmap(void* /*dpy*/, unsigned long /*pixmap*/) {}

unsigned long glXCreatePbuffer(void* /*dpy*/, void* /*config*/, const int* /*attribList*/) {
    return 0;
}

void glXDestroyPbuffer(void* /*dpy*/, unsigned long /*pbuf*/) {}

void glXQueryDrawable(void* /*dpy*/, unsigned long /*draw*/, int /*attribute*/, unsigned int* value) {
    if (value) {
        *value = 0;
    }
}

void* glXCreateNewContext(void* /*dpy*/, void* /*config*/, int /*renderType*/, void* /*shareList*/, int /*direct*/) {
    return nullptr;
}

int glXMakeContextCurrent(void* /*dpy*/, unsigned long /*draw*/, unsigned long /*read*/, void* /*ctx*/) {
    return 0;
}

int glXQueryContext(void* /*dpy*/, void* /*ctx*/, int /*attribute*/, int* /*value*/) {
    return kGlxNoExtension;
}

void glXSelectEvent(void* /*dpy*/, unsigned long /*drawable*/, unsigned long /*mask*/) {}

void glXGetSelectedEvent(void* /*dpy*/, unsigned long /*drawable*/, unsigned long* mask) {
    if (mask) {
        *mask = 0;
    }
}
