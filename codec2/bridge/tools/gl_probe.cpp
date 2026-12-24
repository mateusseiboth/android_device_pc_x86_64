/*
 * Copyright (C) 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#include "gl_probe.h"

#include <stdio.h>
#include <string.h>

#include <openssl/md5.h>

namespace glprobe {

namespace {

constexpr char kVertex[] =
        "#version 300 es\n"
        "void main() {\n"
        "    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));\n"
        "    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);\n"
        "}\n";

/* texelFetch: no filter, no conversion, the bytes of the plane as 0..1 floats and back. */
constexpr char kFragment2d[] =
        "#version 300 es\n"
        "precision highp float;\n"
        "precision highp int;\n"
        "uniform highp sampler2D uTex;\n"
        "out vec4 oColor;\n"
        "void main() { oColor = texelFetch(uTex, ivec2(gl_FragCoord.xy), 0); }\n";

constexpr char kFragmentExternal[] =
        "#version 300 es\n"
        "#extension GL_OES_EGL_image_external_essl3 : require\n"
        "precision highp float;\n"
        "uniform samplerExternalOES uTex;\n"
        "uniform vec2 uSize;\n"
        "out vec4 oColor;\n"
        "void main() { oColor = texture(uTex, gl_FragCoord.xy / uSize); }\n";

bool failed(const char *what) {
    fprintf(stderr, "gl: %s failed (egl 0x%x, gl 0x%x)\n", what, eglGetError(), glGetError());
    return false;
}

}  // namespace

Context::~Context() {
    if (display_ == EGL_NO_DISPLAY) return;
    eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (surface_ != EGL_NO_SURFACE) eglDestroySurface(display_, surface_);
    if (context_ != EGL_NO_CONTEXT) eglDestroyContext(display_, context_);
    eglTerminate(display_);
}

bool Context::open() {
    auto getPlatformDisplay = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(
            eglGetProcAddress("eglGetPlatformDisplayEXT"));
    /* The surfaceless platform where the EGL has it (Mesa); the default display everywhere else. */
    if (getPlatformDisplay) {
        display_ = getPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
    }
    if (display_ == EGL_NO_DISPLAY) display_ = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint major = 0, minor = 0;
    if (display_ == EGL_NO_DISPLAY || !eglInitialize(display_, &major, &minor)) {
        display_ = EGL_NO_DISPLAY;
        return failed("eglInitialize");
    }
    extensions_ = std::string(" ") + eglQueryString(display_, EGL_EXTENSIONS) + " ";
    eglBindAPI(EGL_OPENGL_ES_API);

    const EGLint pbufferAttribs[] = {EGL_SURFACE_TYPE,    EGL_PBUFFER_BIT,
                                     EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
                                     EGL_RED_SIZE,        8,
                                     EGL_GREEN_SIZE,      8,
                                     EGL_BLUE_SIZE,       8,
                                     EGL_ALPHA_SIZE,      8,
                                     EGL_NONE};
    const EGLint anyAttribs[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE};
    EGLConfig config = nullptr;
    EGLint count = 0;
    bool isPbuffer = eglChooseConfig(display_, pbufferAttribs, &config, 1, &count) && count > 0;
    if (!isPbuffer && !(eglChooseConfig(display_, anyAttribs, &config, 1, &count) && count > 0)) {
        return failed("eglChooseConfig");
    }
    const EGLint contextAttribs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    context_ = eglCreateContext(display_, config, EGL_NO_CONTEXT, contextAttribs);
    if (context_ == EGL_NO_CONTEXT) return failed("eglCreateContext");
    if (isPbuffer) {
        const EGLint surfaceAttribs[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
        surface_ = eglCreatePbufferSurface(display_, config, surfaceAttribs);
    }
    if (!eglMakeCurrent(display_, surface_, surface_, context_)) return failed("eglMakeCurrent");

    createImage_ = reinterpret_cast<PFNEGLCREATEIMAGEKHRPROC>(eglGetProcAddress("eglCreateImageKHR"));
    destroyImage_ =
            reinterpret_cast<PFNEGLDESTROYIMAGEKHRPROC>(eglGetProcAddress("eglDestroyImageKHR"));
    getClientBuffer_ = reinterpret_cast<PFNEGLGETNATIVECLIENTBUFFERANDROIDPROC>(
            eglGetProcAddress("eglGetNativeClientBufferANDROID"));
    targetTexture_ = reinterpret_cast<PFNGLEGLIMAGETARGETTEXTURE2DOESPROC>(
            eglGetProcAddress("glEGLImageTargetTexture2DOES"));
    if (!createImage_ || !destroyImage_ || !targetTexture_) {
        fprintf(stderr, "gl: no eglCreateImageKHR / glEGLImageTargetTexture2DOES\n");
        return false;
    }
    fprintf(stderr, "gl: EGL %d.%d, %s, %s\n", major, minor,
            reinterpret_cast<const char *>(glGetString(GL_RENDERER)),
            reinterpret_cast<const char *>(glGetString(GL_VERSION)));
    glGenVertexArrays(1, &vao_);
    glBindVertexArray(vao_);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    return true;
}

bool Context::hasExtension(const char *name) const {
    return extensions_.find(std::string(" ") + name + " ") != std::string::npos;
}

GLuint Context::build(const char *fragment) {
    auto compile = [](GLenum type, const char *source) {
        GLuint shader = glCreateShader(type);
        glShaderSource(shader, 1, &source, nullptr);
        glCompileShader(shader);
        GLint ok = 0;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
        if (ok) return shader;
        char log[512] = {};
        glGetShaderInfoLog(shader, sizeof log - 1, nullptr, log);
        fprintf(stderr, "gl: shader: %s\n", log);
        glDeleteShader(shader);
        return GLuint{0};
    };
    GLuint vertex = compile(GL_VERTEX_SHADER, kVertex);
    GLuint frag = compile(GL_FRAGMENT_SHADER, fragment);
    if (!vertex || !frag) return 0;
    GLuint program = glCreateProgram();
    glAttachShader(program, vertex);
    glAttachShader(program, frag);
    glLinkProgram(program);
    glDeleteShader(vertex);
    glDeleteShader(frag);
    GLint ok = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (ok) return program;
    glDeleteProgram(program);
    return 0;
}

GLuint Context::program(GLenum target) {
    GLuint &slot = target == GL_TEXTURE_EXTERNAL_OES ? programExternal_ : program2d_;
    if (!slot) {
        slot = build(target == GL_TEXTURE_EXTERNAL_OES ? kFragmentExternal : kFragment2d);
    }
    return slot;
}

bool Context::readImage(EGLImageKHR image, GLenum target, uint32_t width, uint32_t height,
                        std::vector<uint8_t> *rgba) {
    GLuint prog = program(target);
    if (!prog) return false;
    GLuint textures[2] = {};
    GLuint fbo = 0;
    glGenTextures(2, textures);
    glGenFramebuffers(1, &fbo);

    glBindTexture(target, textures[0]);
    glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    targetTexture_(target, static_cast<GLeglImageOES>(image));

    glBindTexture(GL_TEXTURE_2D, textures[1]);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, width, height);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[1], 0);
    bool is_ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;

    if (is_ok) {
        glViewport(0, 0, width, height);
        glUseProgram(prog);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(target, textures[0]);
        glUniform1i(glGetUniformLocation(prog, "uTex"), 0);
        GLint size = glGetUniformLocation(prog, "uSize");
        if (size >= 0) glUniform2f(size, static_cast<float>(width), static_cast<float>(height));
        glDrawArrays(GL_TRIANGLES, 0, 3);
        rgba->resize(size_t{width} * height * 4);
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba->data());
        is_ok = glGetError() == GL_NO_ERROR;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(2, textures);
    return is_ok || failed("draw and read");
}

bool Context::readDmabufPlane(const DmabufPlane &p, std::vector<uint8_t> *rgba) {
    constexpr uint64_t kModInvalid = 0x00ffffffffffffffull;
    std::vector<EGLint> attribs = {
            EGL_WIDTH,                     static_cast<EGLint>(p.width),
            EGL_HEIGHT,                    static_cast<EGLint>(p.height),
            EGL_LINUX_DRM_FOURCC_EXT,      static_cast<EGLint>(p.fourcc),
            EGL_DMA_BUF_PLANE0_FD_EXT,     p.fd,
            EGL_DMA_BUF_PLANE0_OFFSET_EXT, static_cast<EGLint>(p.offset),
            EGL_DMA_BUF_PLANE0_PITCH_EXT,  static_cast<EGLint>(p.pitch),
    };
    if (p.modifier != kModInvalid && hasExtension("EGL_EXT_image_dma_buf_import_modifiers")) {
        attribs.insert(attribs.end(),
                       {EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT, static_cast<EGLint>(p.modifier & 0xffffffffu),
                        EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT, static_cast<EGLint>(p.modifier >> 32)});
    }
    attribs.push_back(EGL_NONE);
    EGLImageKHR image = createImage_(display_, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, nullptr,
                                     attribs.data());
    if (image == EGL_NO_IMAGE_KHR) {
        fprintf(stderr, "gl: dmabuf import of fourcc 0x%08x, %ux%u, offset %u, pitch %u, modifier 0x%016llx:",
                p.fourcc, p.width, p.height, p.offset, p.pitch,
                static_cast<unsigned long long>(p.modifier));
        return failed("eglCreateImageKHR");
    }
    bool is_ok = readImage(image, GL_TEXTURE_2D, p.width, p.height, rgba);
    destroyImage_(display_, image);
    return is_ok;
}

bool Context::readHardwareBuffer(const AHardwareBuffer *buffer, uint32_t width, uint32_t height,
                                 std::vector<uint8_t> *rgba) {
    if (!getClientBuffer_) return failed("eglGetNativeClientBufferANDROID (missing)");
    const EGLint attribs[] = {EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE};
    EGLImageKHR image = createImage_(display_, EGL_NO_CONTEXT, EGL_NATIVE_BUFFER_ANDROID,
                                     getClientBuffer_(buffer), attribs);
    if (image == EGL_NO_IMAGE_KHR) return failed("eglCreateImageKHR (native buffer)");
    bool is_ok = readImage(image, GL_TEXTURE_EXTERNAL_OES, width, height, rgba);
    destroyImage_(display_, image);
    return is_ok;
}

std::string md5Hex(const uint8_t *data, size_t size) {
    uint8_t sum[MD5_DIGEST_LENGTH];
    MD5(data, size, sum);
    std::string hex;
    for (uint8_t b : sum) {
        char digits[3];
        snprintf(digits, sizeof digits, "%02x", b);
        hex += digits;
    }
    return hex;
}

}  // namespace glprobe
