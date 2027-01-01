/*
 * Copyright (C) 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "PcOutputBlocks"
#include <log/log.h>

#include "PcOutputBlocks.h"

#include <algorithm>
#include <array>
#include <cinttypes>
#include <mutex>
#include <vector>

#include <C2AllocatorGralloc.h>
#include <C2PlatformSupport.h>
#include <hardware/gralloc.h>
#include <ui/GraphicBufferMapper.h>

namespace android::pc {

namespace {

constexpr uint64_t kModLinear = 0;                      // DRM_FORMAT_MOD_LINEAR
constexpr uint64_t kModInvalid = 0x00ffffffffffffffull;  // DRM_FORMAT_MOD_INVALID

// minigbm allocates VIDEO_DECODER buffers linear, except the ones for the screen on Intel (tiled, with
// their modifier). A buffer allocated without a modifier says "invalid", the implicit layout, and
// Intel's iHD then wrote the frame tiled into a linear buffer (#62). It is told linear, which is what
// the buffer is.
uint64_t findModifier(uint64_t modifier) {
    return modifier == kModInvalid ? kModLinear : modifier;
}

// What the decoder writes: NV12 (8-bit) and P010 (10-bit), both two planes in one dmabuf.
bool isDecodedFourcc(uint32_t fourcc) {
    return fourcc == PC_VADEC_FOURCC_NV12 || fourcc == PC_VADEC_FOURCC_P010;
}

const char *findFormatLabel(uint32_t fourcc) {
    return fourcc == PC_VADEC_FOURCC_P010 ? "P010" : "NV12";
}

// One line per new layout (size, format and modifier), for the logs of a driver that shows a broken
// picture. The last few layouts are remembered, not only the last one: two decoders at once (a feed
// that plays one video and prepares the next) alternate theirs, and every frame was logged, 76,602
// lines in one set of logs (#606).
bool isNewLayout(uint64_t key) {
    static std::mutex mutex;
    static std::array<uint64_t, 16> seen{};
    static size_t next = 0;
    std::lock_guard<std::mutex> lock(mutex);
    if (std::find(seen.begin(), seen.end(), key) != seen.end()) return false;
    seen[next] = key;
    next = (next + 1) % seen.size();
    return true;
}

void logLayout(const pc_vadec_buffer &out, uint64_t reported) {
    const uint64_t key = (uint64_t{out.width} << 40) ^ (uint64_t{out.height} << 20) ^ reported ^
                         (uint64_t{out.fourcc} << 32);
    if (!isNewLayout(key)) return;
    ALOGI("%s %ux%u modifier 0x%" PRIx64 " (gralloc 0x%" PRIx64 "), strides %u/%u, offsets %u/%u",
          findFormatLabel(out.fourcc), out.width, out.height, out.modifier, reported,
          out.stride[0], out.stride[1], out.offset[0], out.offset[1]);
}

bool readLayout(buffer_handle_t imported, const GrallocMeta &meta, pc_vadec_buffer *out) {
    GraphicBufferMapper &mapper = GraphicBufferMapper::get();
    uint32_t fourcc = 0;
    uint64_t id = 0;
    uint64_t modifier = 0;
    std::vector<ui::PlaneLayout> planes;
    if (mapper.getPixelFormatFourCC(imported, &fourcc) != OK || !isDecodedFourcc(fourcc) ||
        mapper.getBufferId(imported, &id) != OK ||
        mapper.getPixelFormatModifier(imported, &modifier) != OK ||
        mapper.getPlaneLayouts(imported, &planes) != OK || planes.size() != 2 ||
        imported->numFds < 1) {
        ALOGE("gralloc does not describe an NV12 or P010 buffer in one dmabuf (fourcc 0x%08x, %zu "
              "planes)",
              fourcc, planes.size());
        return false;
    }
    out->fd = imported->data[0];
    out->fourcc = fourcc;
    out->modifier = findModifier(modifier);
    out->width = meta.width;
    out->height = meta.height;
    out->id = id;
    for (size_t i = 0; i < 2; i++) {
        out->offset[i] = planes[i].offsetInBytes;
        out->stride[i] = planes[i].strideInBytes;
    }
    logLayout(*out, modifier);
    return true;
}

}  // namespace

std::optional<GrallocMeta> readGrallocMeta(const C2Block2D &block) {
    GrallocMeta meta;
    if (!ExtractMetadataFromCodec2GrallocHandle(block.handle(), &meta.width, &meta.height,
                                                &meta.format, &meta.usage, &meta.stride)) {
        return std::nullopt;
    }
    return meta;
}

buffer_handle_t importGrallocBuffer(const C2Block2D &block, const GrallocMeta &meta) {
    // Non-owning: the fds stay the block's, importBuffer clones them.
    native_handle_t *raw = UnwrapNativeCodec2GrallocHandle(block.handle());
    if (raw == nullptr) return nullptr;
    buffer_handle_t imported = nullptr;
    status_t err = GraphicBufferMapper::get().importBuffer(raw, meta.width, meta.height, 1,
                                                           static_cast<PixelFormat>(meta.format),
                                                           meta.usage, meta.stride, &imported);
    native_handle_delete(raw);
    return err == OK ? imported : nullptr;
}

std::optional<ImportedBlock> importBlock(const C2GraphicBlock &block) {
    std::optional<GrallocMeta> meta = readGrallocMeta(block);
    if (!meta) return std::nullopt;
    ImportedBlock result;
    result.imported = importGrallocBuffer(block, *meta);
    if (result.imported == nullptr) return std::nullopt;
    if (readLayout(result.imported, *meta, &result.info)) return result;
    freeImport(result.imported);
    return std::nullopt;
}

void freeImport(buffer_handle_t imported) {
    if (imported != nullptr) GraphicBufferMapper::get().freeBuffer(imported);
}

bool isLinear(const pc_vadec_buffer &info) {
    return info.modifier == kModLinear;
}

DecodeBuffer::DecodeBuffer(std::shared_ptr<C2GraphicBlock> block, const ImportedBlock &imported)
    : block(std::move(block)), imported(imported) {}

DecodeBuffer::~DecodeBuffer() {
    freeImport(imported.imported);
}

void setDecodeBuffer(const DecodeBuffer &decode, pc_vadec_buffer *out) {
    const pc_vadec_buffer &info = decode.imported.info;
    out->has_decode_buffer = true;
    out->decode_fd = info.fd;
    out->decode_modifier = info.modifier;
    for (size_t i = 0; i < 2; i++) {
        out->decode_offset[i] = info.offset[i];
        out->decode_stride[i] = info.stride[i];
    }
}

std::unique_ptr<DecodeBuffer> DecodeBuffers::take(uint32_t width, uint32_t height,
                                                  uint32_t halFormat, uint32_t fourcc) {
    // The ones of an earlier size or format are not used again.
    std::erase_if(mFree, [&](const std::unique_ptr<DecodeBuffer> &buffer) {
        const pc_vadec_buffer &info = buffer->imported.info;
        return info.width != width || info.height != height || info.fourcc != fourcc;
    });
    if (mFree.empty()) return allocate(width, height, halFormat, fourcc);
    std::unique_ptr<DecodeBuffer> buffer = std::move(mFree.back());
    mFree.pop_back();
    return buffer;
}

void DecodeBuffers::giveBack(std::unique_ptr<DecodeBuffer> buffer) {
    if (buffer != nullptr) mFree.push_back(std::move(buffer));
}

// The usage of a SurfaceView's buffers, which minigbm gives the driver's own tiled layout on Intel:
// the one the driver decodes into.
std::unique_ptr<DecodeBuffer> DecodeBuffers::allocate(uint32_t width, uint32_t height,
                                                      uint32_t halFormat, uint32_t fourcc) {
    constexpr uint64_t kUsage =
            kVideoDecoderUsage | GRALLOC_USAGE_HW_TEXTURE | GRALLOC_USAGE_HW_COMPOSER;
    if (mPool == nullptr && GetCodec2BlockPool(C2BlockPool::BASIC_GRAPHIC, nullptr, &mPool) != C2_OK) {
        ALOGE("no gralloc pool for the buffers to decode into");
        return nullptr;
    }
    std::shared_ptr<C2GraphicBlock> block;
    const c2_status_t err =
            mPool->fetchGraphicBlock(width, height, halFormat, C2MemoryUsage(kUsage), &block);
    if (err != C2_OK) {
        ALOGE("gralloc gives no %ux%u buffer to decode into (%d)", width, height, err);
        return nullptr;
    }
    std::optional<ImportedBlock> imported = importBlock(*block);
    if (!imported) return nullptr;
    // A linear one (the tiled allocation failed) would get the same broken frame as the app's buffer.
    if (imported->info.fourcc != fourcc || isLinear(imported->info)) {
        ALOGE("gralloc gave a buffer to decode into of format 0x%08x, modifier 0x%" PRIx64,
              imported->info.fourcc, imported->info.modifier);
        freeImport(imported->imported);
        return nullptr;
    }
    return std::make_unique<DecodeBuffer>(std::move(block), *imported);
}

HeldBlocks::~HeldBlocks() {
    clear();
}

void HeldBlocks::insert(uint64_t id, std::shared_ptr<C2GraphicBlock> block,
                        buffer_handle_t imported, std::unique_ptr<DecodeBuffer> decode) {
    mBlocks[id] = {std::move(block), imported, std::move(decode)};
}

const HeldBlock *HeldBlocks::find(uint64_t id) const {
    auto it = mBlocks.find(id);
    return it == mBlocks.end() ? nullptr : &it->second;
}

std::unique_ptr<DecodeBuffer> HeldBlocks::erase(uint64_t id) {
    auto it = mBlocks.find(id);
    if (it == mBlocks.end()) return nullptr;
    freeImport(it->second.imported);
    std::unique_ptr<DecodeBuffer> decode = std::move(it->second.decode);
    mBlocks.erase(it);
    return decode;
}

void HeldBlocks::clear() {
    for (auto &entry : mBlocks) freeImport(entry.second.imported);
    mBlocks.clear();
}

}  // namespace android::pc
