/*
 * Copyright (C) 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <stdint.h>

#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

#include <C2Buffer.h>
#include <cutils/native_handle.h>

#include "pc_vadec.h"

namespace android::pc {

/*
 * gralloc.h has no decoder usage; this is android.hardware.graphics.common BufferUsage::VIDEO_DECODER,
 * which minigbm turns into BO_USE_HW_VIDEO_DECODER.
 */
inline constexpr uint64_t kVideoDecoderUsage = 1ull << 22;

/* What the Codec2 handle of a framework's graphic block says about its gralloc buffer. */
struct GrallocMeta {
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t format = 0;
    uint32_t stride = 0;
    uint64_t usage = 0;
};

std::optional<GrallocMeta> readGrallocMeta(const C2Block2D &block);

/*
 * Imports the block's gralloc buffer, which the caller frees with freeImport. Null when gralloc
 * refuses it. The fds stay the block's: importBuffer clones them.
 */
buffer_handle_t importGrallocBuffer(const C2Block2D &block, const GrallocMeta &meta);

/* A pool block seen through gralloc: where its planes are, for the bridge. */
struct ImportedBlock {
    pc_vadec_buffer info = {};
    /* The gralloc import info.fd belongs to; freed with freeBuffer. */
    buffer_handle_t imported = nullptr;
};

/*
 * Imports the block's gralloc buffer and reads fd, format (NV12 or P010), modifier, offsets and
 * strides from it. info.id is
 * gralloc's id of the buffer: the same for every block the pool makes from one buffer, which is how a
 * recycled buffer is told from a new one.
 */
std::optional<ImportedBlock> importBlock(const C2GraphicBlock &block);

void freeImport(buffer_handle_t imported);

/* The buffer's layout is linear (DRM_FORMAT_MOD_LINEAR). */
bool isLinear(const pc_vadec_buffer &info);

/*
 * A buffer in the driver's tiled layout that the decoder writes into in place of a linear output
 * buffer, on a driver that writes tiled frames whatever the buffer says (pc_vadec_writes_tiled, Intel).
 * The bridge copies each frame into the output buffer with the GPU's video processor.
 */
struct DecodeBuffer {
    DecodeBuffer(std::shared_ptr<C2GraphicBlock> block, const ImportedBlock &imported);
    DecodeBuffer(const DecodeBuffer &) = delete;
    DecodeBuffer &operator=(const DecodeBuffer &) = delete;
    ~DecodeBuffer();

    const std::shared_ptr<C2GraphicBlock> block;
    const ImportedBlock imported;
};

/* Tells the bridge to decode into `decode` and copy into the buffer `out` describes. */
void setDecodeBuffer(const DecodeBuffer &decode, pc_vadec_buffer *out);

/*
 * The decode buffers of a decoder. One is lent with each linear output buffer and comes back when the
 * decoder releases that buffer (it is no longer a reference). They are kept for the next frames of the
 * same size and format, so a stream allocates about as many as the decoder keeps references.
 */
class DecodeBuffers {
public:
    DecodeBuffers() = default;
    DecodeBuffers(const DecodeBuffers &) = delete;
    DecodeBuffers &operator=(const DecodeBuffers &) = delete;

    /*
     * A free buffer of this size and format (fourcc, with halFormat for gralloc), or a new one. Null
     * when gralloc gives none in the driver's tiled layout.
     */
    std::unique_ptr<DecodeBuffer> take(uint32_t width, uint32_t height, uint32_t halFormat,
                                       uint32_t fourcc);
    void giveBack(std::unique_ptr<DecodeBuffer> buffer);
    void clear() { mFree.clear(); }

private:
    std::unique_ptr<DecodeBuffer> allocate(uint32_t width, uint32_t height, uint32_t halFormat,
                                           uint32_t fourcc);

    std::shared_ptr<C2BlockPool> mPool;
    std::vector<std::unique_ptr<DecodeBuffer>> mFree;
};

struct HeldBlock {
    /* Keeps the buffer out of the pool while the decoder can still read it. */
    std::shared_ptr<C2GraphicBlock> block;
    buffer_handle_t imported = nullptr;
    /* The buffer the decoder writes into when this one is linear on Intel; null otherwise. */
    std::unique_ptr<DecodeBuffer> decode;
};

/*
 * The blocks the decoder holds, by id. One block is in here from the alloc callback until the release
 * callback; the C2Buffer the framework gets shares the block's pool data, so the buffer goes back to
 * the pool only when both are done with it.
 */
class HeldBlocks {
public:
    HeldBlocks() = default;
    HeldBlocks(const HeldBlocks &) = delete;
    HeldBlocks &operator=(const HeldBlocks &) = delete;
    ~HeldBlocks();

    bool contains(uint64_t id) const { return mBlocks.count(id) != 0; }
    void insert(uint64_t id, std::shared_ptr<C2GraphicBlock> block, buffer_handle_t imported,
                std::unique_ptr<DecodeBuffer> decode);
    const HeldBlock *find(uint64_t id) const;
    /* Gives the buffer back to the pool, and returns the decode buffer it had, for the next one. */
    std::unique_ptr<DecodeBuffer> erase(uint64_t id);
    void clear();
    size_t size() const { return mBlocks.size(); }

private:
    std::unordered_map<uint64_t, HeldBlock> mBlocks;
};

}  // namespace android::pc
