// MobileGlues - glx/lookup.h
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v2.1:
//   https://www.gnu.org/licenses/old-licenses/lgpl-2.1.txt
// SPDX-License-Identifier: LGPL-2.1-only
// End of Source File Header

#ifndef MOBILEGLUES_LOOKUP_H
#define MOBILEGLUES_LOOKUP_H

#ifdef __cplusplus
extern "C"
{
#endif

#include <GL/gl.h>

    GLAPI GLAPIENTRY void* glXGetProcAddress(const char* name);
    GLAPI GLAPIENTRY void* glXGetProcAddressARB(const char* name);
    GLAPI GLAPIENTRY void* glXGetCurrentContext(void);
    GLAPI GLAPIENTRY void* glXGetCurrentDisplay(void);
    GLAPI GLAPIENTRY unsigned long glXGetCurrentDrawable(void);
    GLAPI GLAPIENTRY unsigned long glXGetCurrentReadDrawable(void);
    GLAPI GLAPIENTRY int glXQueryExtension(void* dpy, int* errorBase, int* eventBase);
    GLAPI GLAPIENTRY int glXQueryVersion(void* dpy, int* major, int* minor);
    GLAPI GLAPIENTRY void* glXChooseVisual(void* dpy, int screen, int* attribList);
    GLAPI GLAPIENTRY void* glXCreateContext(void* dpy, void* vis, void* shareList, int direct);
    GLAPI GLAPIENTRY void glXDestroyContext(void* dpy, void* ctx);
    GLAPI GLAPIENTRY int glXMakeCurrent(void* dpy, unsigned long drawable, void* ctx);
    GLAPI GLAPIENTRY void glXCopyContext(void* dpy, void* src, void* dst, unsigned long mask);
    GLAPI GLAPIENTRY void glXSwapBuffers(void* dpy, unsigned long drawable);
    GLAPI GLAPIENTRY unsigned long glXCreateGLXPixmap(void* dpy, void* visual, unsigned long pixmap);
    GLAPI GLAPIENTRY void glXDestroyGLXPixmap(void* dpy, unsigned long pixmap);
    GLAPI GLAPIENTRY int glXIsDirect(void* dpy, void* ctx);
    GLAPI GLAPIENTRY int glXGetConfig(void* dpy, void* visual, int attrib, int* value);
    GLAPI GLAPIENTRY void glXWaitGL(void);
    GLAPI GLAPIENTRY void glXWaitX(void);
    GLAPI GLAPIENTRY void glXUseXFont(unsigned long font, int first, int count, int list);
    GLAPI GLAPIENTRY const char* glXQueryExtensionsString(void* dpy, int screen);
    GLAPI GLAPIENTRY const char* glXQueryServerString(void* dpy, int screen, int name);
    GLAPI GLAPIENTRY const char* glXGetClientString(void* dpy, int name);
    GLAPI GLAPIENTRY void* glXGetFBConfigs(void* dpy, int screen, int* nelements);
    GLAPI GLAPIENTRY void* glXChooseFBConfig(void* dpy, int screen, const int* attribList, int* nitems);
    GLAPI GLAPIENTRY int glXGetFBConfigAttrib(void* dpy, void* config, int attribute, int* value);
    GLAPI GLAPIENTRY void* glXGetVisualFromFBConfig(void* dpy, void* config);
    GLAPI GLAPIENTRY unsigned long glXCreateWindow(void* dpy, void* config, unsigned long win, const int* attribList);
    GLAPI GLAPIENTRY void glXDestroyWindow(void* dpy, unsigned long window);
    GLAPI GLAPIENTRY unsigned long glXCreatePixmap(void* dpy, void* config, unsigned long pixmap, const int* attribList);
    GLAPI GLAPIENTRY void glXDestroyPixmap(void* dpy, unsigned long pixmap);
    GLAPI GLAPIENTRY unsigned long glXCreatePbuffer(void* dpy, void* config, const int* attribList);
    GLAPI GLAPIENTRY void glXDestroyPbuffer(void* dpy, unsigned long pbuf);
    GLAPI GLAPIENTRY void glXQueryDrawable(void* dpy, unsigned long draw, int attribute, unsigned int* value);
    GLAPI GLAPIENTRY void* glXCreateNewContext(void* dpy, void* config, int renderType, void* shareList, int direct);
    GLAPI GLAPIENTRY int glXMakeContextCurrent(void* dpy, unsigned long draw, unsigned long read, void* ctx);
    GLAPI GLAPIENTRY int glXQueryContext(void* dpy, void* ctx, int attribute, int* value);
    GLAPI GLAPIENTRY void glXSelectEvent(void* dpy, unsigned long drawable, unsigned long mask);
    GLAPI GLAPIENTRY void glXGetSelectedEvent(void* dpy, unsigned long drawable, unsigned long* mask);

#ifdef __cplusplus
}
#endif

#endif // MOBILEGLUES_LOOKUP_H
