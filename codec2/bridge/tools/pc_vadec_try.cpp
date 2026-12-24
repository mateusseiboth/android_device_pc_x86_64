/*
 * Copyright (C) 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Decodes a file through the bridge into buffers of this PC's gralloc, as the Codec2 service does.
 *
 *   pc_vadec_try h264|hevc|vp8|vp9|av1 linear|native FILE [gl]
 *
 * H.264 and HEVC are Annex B files; VP8, VP9 and AV1 are IVF files (an AV1 file of OBUs works too).
 * Starts with what the driver says about the codec (pc_vadec_query_caps).
 *
 * Prints one line per picture shown:
 *
 *   GRALLOC DRIVER buffer ID surface SURFACE
 *
 * GRALLOC and DRIVER are MD5s of the picture as I420 (as I010, 16 bits a sample little endian, for
 * a 10-bit stream), or "-" when it could not be read that way. GRALLOC reads the buffer with the
 * CPU through gralloc; DRIVER is the picture as the VA driver reads its surface back (vaGetImage).
 * ID is the buffer the picture is in, SURFACE the VA surface it was decoded into.
 *
 * linear: buffers the CPU can read, so both MD5s. On a driver that writes tiled frames whatever the
 *         buffer says (Intel), each buffer comes with a native one to decode into, and the bridge
 *         copies the frames with the video processor, as the service does for an app's buffers.
 *         SURFACE and DRIVER are then those of the native buffer the frame was decoded into, and
 *         GRALLOC is the copy: the two MD5s are equal when the copy is right.
 * native: buffers laid out as the screen and the GPU like them, which the CPU cannot read: only the
 *         driver's MD5.
 * gl: also reads each picture the way the GPU does, as a GL texture (headless EGL, GLES 3): the
 *     dmabuf of the buffer is imported through EGL_EXT_image_dma_buf_import(_modifiers), plane 0 as
 *     DRM_FORMAT_R8 and plane 1 as DRM_FORMAT_GR88, with the offsets, strides and modifier gralloc
 *     reports; each is drawn texel for texel into an RGBA8 target and read back. The line gets a
 *     seventh word, GL: the MD5 of the picture as I420 that way ("-" when it could not be read), to
 *     compare with the reference and with the other two. It works on native buffers too, which is
 *     the point: the layout the GPU really sees.
 * Ends with the engines of the GPU that worked, as the kernel counts them.
 */

#include <dirent.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <map>
#include <string>
#include <vector>

#include <hardware/gralloc.h>
#include <openssl/md5.h>
#include <ui/GraphicBuffer.h>
#include <ui/GraphicBufferMapper.h>

#include "gl_probe.h"
#include "pc_vadec.h"

using android::GraphicBuffer;
using android::GraphicBufferMapper;
using android::sp;

namespace {

constexpr char kNode[] = "/dev/dri/renderD128";
constexpr int kExtraBuffers = 4;
/* android.hardware.graphics.common BufferUsage::VIDEO_DECODER; gralloc.h has no name for it. */
constexpr uint64_t kVideoDecoderUsage = 1ull << 22;
constexpr uint64_t kNativeUsage =
        kVideoDecoderUsage | GRALLOC_USAGE_HW_TEXTURE | GRALLOC_USAGE_HW_COMPOSER;
constexpr double kPatienceSeconds = 5;
/* VA_INVALID_SURFACE. */
constexpr uint32_t kNoSurface = 0xffffffff;

double now() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

struct Slot {
    sp<GraphicBuffer> buffer;
    /* The native buffer the frames are decoded into, for a linear one on Intel; null otherwise. */
    sp<GraphicBuffer> decode;
    pc_vadec_buffer info;
    bool is_free;
};

struct Try {
    uint64_t usage = 0;
    bool is_linear = false;
    pc_vadec *dec = nullptr;
    std::map<uint64_t, Slot> slots;
    uint64_t next_id = 1;
    size_t frames = 0;
    bool is_failed = false;
    /* Set with the "gl" argument: how the GPU reads each picture. */
    glprobe::Context *gl = nullptr;
};

bool describe(const sp<GraphicBuffer> &buffer, pc_vadec_buffer *out) {
    auto &mapper = GraphicBufferMapper::get();
    std::vector<android::ui::PlaneLayout> planes;
    uint64_t modifier = 0;
    uint32_t fourcc = 0;
    if (mapper.getPixelFormatFourCC(buffer->handle, &fourcc) != android::OK ||
        mapper.getPixelFormatModifier(buffer->handle, &modifier) != android::OK ||
        mapper.getPlaneLayouts(buffer->handle, &planes) != android::OK || planes.size() != 2) {
        fprintf(stderr, "gralloc does not describe the buffer (%zu planes)\n", planes.size());
        return false;
    }
    out->fd = buffer->handle->data[0];
    out->fourcc = fourcc;
    out->modifier = modifier;
    out->width = buffer->getWidth();
    out->height = buffer->getHeight();
    for (int i = 0; i < 2; i++) {
        out->offset[i] = planes[i].offsetInBytes;
        out->stride[i] = planes[i].strideInBytes;
    }
    return true;
}

bool add_decode_buffer(const pc_vadec_event &e, android::PixelFormat format, Slot *slot) {
    pc_vadec_buffer decode = {};
    slot->decode = sp<GraphicBuffer>::make(e.coded_width, e.coded_height, format, 1u, kNativeUsage,
                                           std::string("pc_vadec_try decode"));
    if (slot->decode->initCheck() != android::OK || !describe(slot->decode, &decode)) {
        fprintf(stderr, "gralloc refused a %ux%u buffer to decode into\n", e.coded_width,
                e.coded_height);
        return false;
    }
    slot->info.has_decode_buffer = true;
    slot->info.decode_fd = decode.fd;
    slot->info.decode_modifier = decode.modifier;
    for (int i = 0; i < 2; i++) {
        slot->info.decode_offset[i] = decode.offset[i];
        slot->info.decode_stride[i] = decode.stride[i];
    }
    return true;
}

bool allocate(Try *t, const pc_vadec_event &e) {
    size_t count = e.min_frames + kExtraBuffers;
    for (size_t i = 0; i < count; i++) {
        Slot slot = {};
        /* P010 for a 10-bit stream (HEVC Main 10), NV12 for the rest. */
        const android::PixelFormat format = e.bit_depth > 8 ? HAL_PIXEL_FORMAT_YCBCR_P010
                                                   : HAL_PIXEL_FORMAT_YCbCr_420_888;
        slot.buffer = sp<GraphicBuffer>::make(e.coded_width, e.coded_height, format, 1u, t->usage,
                                              std::string("pc_vadec_try"));
        if (slot.buffer->initCheck() != android::OK || !describe(slot.buffer, &slot.info)) {
            fprintf(stderr, "gralloc refused %ux%u\n", e.coded_width, e.coded_height);
            return false;
        }
        if (t->is_linear && pc_vadec_writes_tiled(t->dec) && !add_decode_buffer(e, format, &slot)) {
            return false;
        }
        slot.info.id = t->next_id++;
        slot.is_free = true;
        if (i == 0) {
            fprintf(stderr,
                    "format: coded %ux%u, shown %ux%u, %zu buffers, modifier 0x%016" PRIx64
                    ", offsets %u %u, strides %u %u\n",
                    e.coded_width, e.coded_height, e.display_width, e.display_height, count,
                    slot.info.modifier, slot.info.offset[0], slot.info.offset[1],
                    slot.info.stride[0], slot.info.stride[1]);
            if (slot.info.has_decode_buffer) {
                fprintf(stderr,
                        "decoded into buffers of modifier 0x%016" PRIx64
                        ", copied by the video processor\n",
                        slot.info.decode_modifier);
            }
        }
        t->slots[slot.info.id] = slot;
    }
    return true;
}

bool on_alloc(void *ctx, pc_vadec_buffer *out) {
    Try *t = static_cast<Try *>(ctx);
    /* The newest size first: buffers from before a change of size are not for new frames. */
    for (auto it = t->slots.rbegin(); it != t->slots.rend(); ++it) {
        if (!it->second.is_free) continue;
        it->second.is_free = false;
        *out = it->second.info;
        return true;
    }
    return false;
}

void on_release(void *ctx, uint64_t id) {
    Try *t = static_cast<Try *>(ctx);
    auto it = t->slots.find(id);
    if (it != t->slots.end()) it->second.is_free = true;
}

/* Where the planes of a 4:2:0 picture are, in bytes. */
struct Planes {
    const uint8_t *y;
    const uint8_t *cb;
    const uint8_t *cr;
    size_t ystride;
    size_t cstride;
    size_t chroma_step;
};

/* The MD5 of the picture as I420 (I010 with 2-byte samples), in hex. */
std::string md5_i420(const Planes &p, uint32_t width, uint32_t height, size_t bytes) {
    MD5_CTX md5;
    MD5_Init(&md5);
    for (uint32_t row = 0; row < height; row++) {
        MD5_Update(&md5, p.y + row * p.ystride, width * bytes);
    }
    std::vector<uint8_t> line(((width + 1) / 2) * bytes);
    for (const uint8_t *c : {p.cb, p.cr}) {
        for (uint32_t row = 0; row < (height + 1) / 2; row++) {
            for (size_t x = 0; x < line.size() / bytes; x++) {
                memcpy(&line[x * bytes], c + row * p.cstride + x * p.chroma_step, bytes);
            }
            MD5_Update(&md5, line.data(), line.size());
        }
    }
    uint8_t sum[MD5_DIGEST_LENGTH];
    MD5_Final(sum, &md5);
    std::string hex;
    for (uint8_t b : sum) {
        char digits[3];
        snprintf(digits, sizeof digits, "%02x", b);
        hex += digits;
    }
    return hex;
}

/* The picture as the CPU reads the buffer through gralloc. */
std::string read_gralloc_md5(Slot &slot, uint32_t width, uint32_t height, size_t bytes) {
    android_ycbcr p = {};
    if (slot.buffer->lockYCbCr(GRALLOC_USAGE_SW_READ_OFTEN, &p) != android::OK) return "-";
    const Planes planes = {static_cast<const uint8_t *>(p.y), static_cast<const uint8_t *>(p.cb),
                           static_cast<const uint8_t *>(p.cr), p.ystride, p.cstride,
                           p.chroma_step};
    std::string md5 = md5_i420(planes, width, height, bytes);
    slot.buffer->unlock();
    return md5;
}

/* The picture as the driver reads its surface back, and that surface. */
std::string read_driver_md5(Try *t, uint64_t id, uint32_t width, uint32_t height, size_t bytes,
                            uint32_t *surface) {
    pc_vadec_debug_frame frame = {};
    bool is_read = pc_vadec_read_debug_frame(t->dec, id, &frame);
    *surface = frame.surface;
    const size_t luma = size_t{width} * height * bytes;
    const size_t chroma_row = ((width + 1) / 2) * 2 * bytes;
    if (!is_read || !frame.data || frame.size != luma + chroma_row * ((height + 1) / 2)) return "-";
    const Planes planes = {frame.data, frame.data + luma, frame.data + luma + bytes,
                           width * bytes, chroma_row, 2 * bytes};
    return md5_i420(planes, width, height, bytes);
}

/* A plane of the buffer, as the GPU reads it, in RGBA texels. */
bool read_gl_plane(Try *t, const Slot &slot, int plane, uint32_t fourcc, uint32_t width,
                   uint32_t height, std::vector<uint8_t> *rgba) {
    const glprobe::DmabufPlane p = {slot.info.fd,       fourcc,          slot.info.offset[plane],
                                    slot.info.stride[plane], slot.info.modifier, width, height};
    return t->gl->readDmabufPlane(p, rgba);
}

/* The picture as I420 from the two planes drawn by the GPU: Y as R8, CbCr as GR88 (R is Cb). */
std::string read_gl_md5(Try *t, const Slot &slot, const pc_vadec_event &e) {
    if (slot.info.fourcc == PC_VADEC_FOURCC_P010) return "-";
    const uint32_t width = slot.info.width, height = slot.info.height;
    const uint32_t cwidth = (width + 1) / 2, cheight = (height + 1) / 2;
    std::vector<uint8_t> luma, chroma;
    if (!read_gl_plane(t, slot, 0, glprobe::kDrmFormatR8, width, height, &luma) ||
        !read_gl_plane(t, slot, 1, glprobe::kDrmFormatGr88, cwidth, cheight, &chroma)) {
        return "-";
    }
    const uint32_t dw = e.display_width, dh = e.display_height;
    const uint32_t dcw = (dw + 1) / 2, dch = (dh + 1) / 2;
    std::vector<uint8_t> y(size_t{dw} * dh), uv(size_t{dcw} * dch * 2);
    for (uint32_t row = 0; row < dh; row++) {
        for (uint32_t x = 0; x < dw; x++) y[row * dw + x] = luma[(size_t{row} * width + x) * 4];
    }
    for (uint32_t row = 0; row < dch; row++) {
        for (uint32_t x = 0; x < dcw; x++) {
            const uint8_t *texel = &chroma[(size_t{row} * cwidth + x) * 4];
            uv[(row * dcw + x) * 2] = texel[0];
            uv[(row * dcw + x) * 2 + 1] = texel[1];
        }
    }
    const Planes planes = {y.data(), uv.data(), uv.data() + 1, dw, dcw * 2, 2};
    return md5_i420(planes, dw, dh, 1);
}

/* The CPU reads first, so the driver's read cannot change what it sees. */
void print_picture(Try *t, Slot &slot, const pc_vadec_event &e) {
    const size_t bytes = slot.info.fourcc == PC_VADEC_FOURCC_P010 ? 2 : 1;
    std::string gralloc = t->is_linear
                                  ? read_gralloc_md5(slot, e.display_width, e.display_height, bytes)
                                  : "-";
    uint32_t surface = kNoSurface;
    std::string driver =
            read_driver_md5(t, e.id, e.display_width, e.display_height, bytes, &surface);
    std::string surface_name = surface == kNoSurface ? "-" : std::to_string(surface);
    const std::string gl = t->gl ? " " + read_gl_md5(t, slot, e) : "";
    printf("%s %s buffer %" PRIu64 " surface %s%s\n", gralloc.c_str(), driver.c_str(), e.id,
           surface_name.c_str(), gl.c_str());
}

/* Takes every event there is. True when there was at least one. */
bool take_events(Try *t) {
    bool is_any = false;
    for (;;) {
        pc_vadec_event e = {};
        if (pc_vadec_next_event(t->dec, &e) != PC_VADEC_OK) {
            t->is_failed = true;
            return is_any;
        }
        if (e.type == PC_VADEC_NO_EVENT) return is_any;
        is_any = true;
        if (e.type == PC_VADEC_FORMAT) {
            std::erase_if(t->slots, [](const auto &s) { return s.second.is_free; });
            t->is_failed |= !allocate(t, e);
        } else {
            t->frames++;
            auto it = t->slots.find(e.id);
            if (it != t->slots.end()) print_picture(t, it->second, e);
            pc_vadec_put_frame(t->dec, e.id);
        }
        if (t->is_failed) return is_any;
    }
}

bool decode_all(Try *t, uint64_t timestamp, const uint8_t *data, size_t size) {
    double last = now();
    while (size > 0) {
        size_t used = 0;
        pc_vadec_status status = pc_vadec_decode(t->dec, timestamp, data, size, &used);
        if (status == PC_VADEC_ERROR) return false;
        data += used;
        size -= used;
        bool is_any = take_events(t);
        if (t->is_failed) return false;
        if (used > 0 || is_any) {
            last = now();
            continue;
        }
        if (now() - last > kPatienceSeconds) {
            fprintf(stderr, "no progress with %zu bytes left\n", size);
            return false;
        }
        usleep(200);
    }
    return true;
}

uint32_t le32(const uint8_t *p) {
    return p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24;
}

bool decode_file(Try *t, const std::vector<uint8_t> &file) {
    bool is_ivf = file.size() > 32 && !memcmp(file.data(), "DKIF", 4);
    if (!is_ivf) return decode_all(t, 0, file.data(), file.size());
    uint64_t n = 0;
    for (size_t at = 32; at + 12 <= file.size();) {
        size_t size = le32(&file[at]);
        at += 12;
        if (size > file.size() - at || !decode_all(t, n++, &file[at], size)) return false;
        at += size;
    }
    return true;
}

void print_engines() {
    DIR *dir = opendir("/proc/self/fdinfo");
    std::map<std::string, std::string> engines;
    for (dirent *e; dir && (e = readdir(dir));) {
        FILE *f = fopen((std::string("/proc/self/fdinfo/") + e->d_name).c_str(), "r");
        char line[256];
        while (f && fgets(line, sizeof line, f)) {
            char *value = strchr(line, ':');
            if (strncmp(line, "drm-engine-", 11) || !value || !strtoull(value + 1, nullptr, 10))
                continue;
            *value = 0;
            engines[line] = value + 1;
        }
        if (f) fclose(f);
    }
    if (dir) closedir(dir);
    for (auto &[name, value] : engines) fprintf(stderr, "%s:%s", name.c_str(), value.c_str());
    if (engines.empty()) fprintf(stderr, "the kernel counted no engine\n");
}

bool read_file(const char *path, std::vector<uint8_t> *out) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    uint8_t part[65536];
    for (size_t n; (n = fread(part, 1, sizeof part, f)) > 0;) out->insert(out->end(), part, part + n);
    fclose(f);
    return !out->empty();
}

const std::map<std::string, pc_vadec_codec> kCodecs = {{"h264", PC_VADEC_H264},
                                                       {"hevc", PC_VADEC_HEVC},
                                                       {"vp8", PC_VADEC_VP8},
                                                       {"vp9", PC_VADEC_VP9},
                                                       {"av1", PC_VADEC_AV1}};

/* What the driver says, before anything is opened. A size of 0 is one it does not give. */
void print_caps(const char *name, const pc_vadec_caps &caps) {
    fprintf(stderr, "caps %s: %s, 10-bit %s, min %ux%u, max %ux%u\n", name,
            caps.is_supported ? "decoded" : "not decoded", caps.is_main10 ? "decoded" : "no",
            caps.min_width, caps.min_height, caps.max_width, caps.max_height);
}

}  // namespace

int main(int argc, char **argv) {
    const bool is_gl = argc == 5 && !strcmp(argv[4], "gl");
    auto codec = argc == 4 || is_gl ? kCodecs.find(argv[1]) : kCodecs.end();
    std::vector<uint8_t> file;
    if (codec == kCodecs.end() || !read_file(argv[3], &file)) {
        fprintf(stderr, "usage: pc_vadec_try h264|hevc|vp8|vp9|av1 linear|native FILE [gl]\n");
        return 2;
    }
    Try t;
    glprobe::Context gl;
    if (is_gl) {
        if (!gl.open()) return 1;
        t.gl = &gl;
    }
    t.is_linear = !strcmp(argv[2], "linear");
    t.usage = t.is_linear ? kVideoDecoderUsage | GRALLOC_USAGE_SW_READ_OFTEN : kNativeUsage;
    pc_vadec_caps caps = {};
    pc_vadec_query_caps(kNode, codec->second, &caps);
    print_caps(argv[1], caps);
    pc_vadec_callbacks callbacks = {.ctx = &t, .alloc = on_alloc, .release = on_release};
    t.dec = pc_vadec_open(kNode, codec->second, &callbacks);
    if (!t.dec) {
        fprintf(stderr, "the driver does not decode %s\n", argv[1]);
        return 1;
    }
    pc_vadec_set_debug(t.dec, true);
    double start = now();
    bool is_ok = decode_file(&t, file) && pc_vadec_flush(t.dec) == PC_VADEC_OK;
    for (double last = now(); is_ok && !t.is_failed && now() - last < 0.5; usleep(200)) {
        if (take_events(&t)) last = now();
    }
    is_ok &= !t.is_failed;
    double seconds = now() - start;
    print_engines();
    pc_vadec_close(t.dec);
    size_t held = std::erase_if(t.slots, [](const auto &s) { return !s.second.is_free; });
    fprintf(stderr, "%s: %zu frames in %.2f s, %zu buffers not given back\n",
            is_ok ? "done" : "FAILED", t.frames, seconds, held);
    return is_ok && held == 0 ? 0 : 1;
}
