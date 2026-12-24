/*
 * Copyright (C) 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * What the AV1 check tools (#472) share to read a picture the way the GPU does: headless EGL, an
 * image from a dmabuf plane or from an AHardwareBuffer, drawn without any filter into an RGBA8
 * target and read back.
 */

#pragma once

#include <android/hardware_buffer.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>

#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>

namespace glprobe {

/* DRM_FORMAT_R8 and DRM_FORMAT_GR88, as drm_fourcc.h spells them. */
constexpr uint32_t kDrmFormatR8 = 0x20203852u;
constexpr uint32_t kDrmFormatGr88 = 0x38385247u;

/* One plane of a dmabuf, imported as an image of its own. */
struct DmabufPlane {
    int fd;
    uint32_t fourcc;
    uint32_t offset;
    uint32_t pitch;
    uint64_t modifier;
    uint32_t width;
    uint32_t height;
};

class Context {
public:
    ~Context();

    /* Headless EGL with GLES 3 current on this thread; says on stderr what failed. */
    bool open();
    bool hasExtension(const char *name) const;

    /* The plane as a GL_TEXTURE_2D, one texel read per pixel: RGBA, width * height * 4 bytes. */
    bool readDmabufPlane(const DmabufPlane &plane, std::vector<uint8_t> *rgba);

    /* The buffer as a GL_TEXTURE_EXTERNAL_OES sampled by the GPU (so converted to RGB by it). */
    bool readHardwareBuffer(const AHardwareBuffer *buffer, uint32_t width, uint32_t height,
                            std::vector<uint8_t> *rgba);

private:
    bool readImage(EGLImageKHR image, GLenum target, uint32_t width, uint32_t height,
                   std::vector<uint8_t> *rgba);
    GLuint program(GLenum target);
    GLuint build(const char *fragment);

    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLContext context_ = EGL_NO_CONTEXT;
    EGLSurface surface_ = EGL_NO_SURFACE;
    GLuint program2d_ = 0;
    GLuint programExternal_ = 0;
    GLuint vao_ = 0;
    std::string extensions_;
    PFNEGLCREATEIMAGEKHRPROC createImage_ = nullptr;
    PFNEGLDESTROYIMAGEKHRPROC destroyImage_ = nullptr;
    PFNEGLGETNATIVECLIENTBUFFERANDROIDPROC getClientBuffer_ = nullptr;
    PFNGLEGLIMAGETARGETTEXTURE2DOESPROC targetTexture_ = nullptr;
};

/* The MD5 of the bytes, in hex. */
std::string md5Hex(const uint8_t *data, size_t size);

}  // namespace glprobe
