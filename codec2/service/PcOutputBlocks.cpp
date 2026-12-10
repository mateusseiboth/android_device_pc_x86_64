/*
 * Copyright (C) 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "PcOutputBlocks"
#include <log/log.h>

#include "PcOutputBlocks.h"

#include <atomic>
#include <cinttypes>
#include <vector>

#include <C2AllocatorGralloc.h>
#include <ui/GraphicBufferMapper.h>

namespace android::pc {

namespace {

constexpr uint64_t kModLinear = 0;                      // DRM_FORMAT_MOD_LINEAR
constexpr uint64_t kModInvalid = 0x00ffffffffffffffull;  // DRM_FORMAT_MOD_INVALID

// The decoder's blocks are always linear: minigbm allocates VIDEO_DECODER buffers with
// GBM_BO_USE_LINEAR. A driver that allocates without modifiers (Mesa's iris) says "invalid", the
// implicit layout, and Intel's iHD then wrote the frame tiled into a linear buffer (#62). It is told
// linear, which is what the buffer is.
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
// picture.
void logLayout(const pc_vadec_buffer &out, uint64_t reported) {
    static std::atomic<uint64_t> last{0};
    const uint64_t key = (uint64_t{out.width} << 40) ^ (uint64_t{out.height} << 20) ^ reported ^
                         (uint64_t{out.fourcc} << 32);
    if (last.exchange(key) == key) return;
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

HeldBlocks::~HeldBlocks() {
    clear();
}

void HeldBlocks::insert(uint64_t id, std::shared_ptr<C2GraphicBlock> block,
                        buffer_handle_t imported) {
    mBlocks[id] = {std::move(block), imported};
}

const HeldBlock *HeldBlocks::find(uint64_t id) const {
    auto it = mBlocks.find(id);
    return it == mBlocks.end() ? nullptr : &it->second;
}

void HeldBlocks::erase(uint64_t id) {
    auto it = mBlocks.find(id);
    if (it == mBlocks.end()) return;
    freeImport(it->second.imported);
    mBlocks.erase(it);
}

void HeldBlocks::clear() {
    for (auto &entry : mBlocks) freeImport(entry.second.imported);
    mBlocks.clear();
}

}  // namespace android::pc
