/*
 * Copyright (C) 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Decodes an AV1 file with the system's Codec2 decoder into an AImageReader the way Chrome's
 * MediaCodec video decoder does, and checks that the pictures stay as they were while held (#472).
 *
 *   pc_av1_bq_try FILE [vk]
 *   pc_av1_bq_try --vkinfo
 *
 * FILE is an IVF file (the check kit's) or a webm / mp4 / mkv with an AV1 track.
 *
 * With "vk" every image is read the way Chrome's GPU process reads it on Vulkan (ANGLE, Skia):
 * imported with VK_ANDROID_external_memory_android_hardware_buffer, sampled through a
 * VkSamplerYcbcrConversion and read back, see vk_probe. That reading gives the stored samples, so
 * there the MD5s ARE of the I420 picture and compare with the reference; no image is dropped. The
 * first lines on stderr say what the Vulkan driver and gralloc report for the first buffer.
 * --vkinfo prints the Vulkan device and driver and ends.
 *
 * The decoder is the one called "c2.pc.av1.decoder", its output surface the one of an AImageReader
 * of format AIMAGE_FORMAT_PRIVATE, usage GPU_SAMPLED_IMAGE | COMPOSER_OVERLAY and 5 images, so
 * the buffers go through BufferQueue, the surface cache and the gralloc of the real path. The
 * consumer holds up to 4 images at once, as Chrome does, and drops (deletes without reading) one
 * image in every 7.
 *
 * Every image kept is imported as an EGLImage from its AHardwareBuffer, sampled as a
 * GL_TEXTURE_EXTERNAL_OES and read back. The GPU converts YUV to RGB there, so the MD5 is of the
 * RGBA picture: it is NOT the MD5 of the I420 picture of the other tools and cannot be compared
 * with the reference. What it can say is whether a buffer changed while the consumer held it: it
 * is taken when the image is acquired, and again just before it is released.
 *
 * Prints one line per image on stdout:
 *
 *   INDEX PTS_US MD5_AT_ACQUIRE MD5_BEFORE_RELEASE DROPPED [CHANGED]
 *
 * INDEX counts the images in the order the reader gave them, PTS_US is the timestamp of the
 * image (the presentation time of the frame), DROPPED is 1 for an image deleted unread (its MD5s
 * are "-"), and CHANGED ends a line whose two MD5s differ. Notes go to stderr. Exit status 0 when
 * the whole file was decoded and no image changed.
 */

#include <android/binder_process.h>
#include <android/hardware_buffer.h>
#include <fcntl.h>
#include <inttypes.h>
#include <media/NdkImage.h>
#include <media/NdkImageReader.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaError.h>
#include <media/NdkMediaExtractor.h>
#include <media/NdkMediaFormat.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <deque>
#include <memory>
#include <string>
#include <vector>

#include <functional>

#include "gl_probe.h"
#include "vk_probe.h"

namespace {

constexpr char kDecoder[] = "c2.pc.av1.decoder";
constexpr char kMime[] = "video/av01";
constexpr int32_t kMaxImages = 5;
constexpr size_t kHeldImages = 4;
constexpr int kDropOneIn = 7;
constexpr double kPatienceSeconds = 10;
constexpr double kDrainSeconds = 1;

double now() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

/* Where the samples of the file come from. */
class Source {
public:
    virtual ~Source() = default;
    virtual AMediaFormat *format() = 0;
    /* The next sample into BUFFER (at most CAPACITY bytes); false at the end. */
    virtual bool next(uint8_t *buffer, size_t capacity, size_t *size, int64_t *pts_us) = 0;
};

uint32_t le32(const uint8_t *p) {
    return p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24;
}

class IvfSource : public Source {
public:
    bool open(const char *path) {
        FILE *f = fopen(path, "rb");
        char magic[4] = {};
        if (!f || fread(magic, 1, 4, f) != 4 || memcmp(magic, "DKIF", 4)) {
            if (f) fclose(f);
            return false;
        }
        rewind(f);
        uint8_t part[65536];
        for (size_t n; (n = fread(part, 1, sizeof part, f)) > 0;) {
            file_.insert(file_.end(), part, part + n);
        }
        fclose(f);
        if (file_.size() < 32 || memcmp(file_.data(), "DKIF", 4) || memcmp(&file_[8], "AV01", 4)) {
            return false;
        }
        format_ = AMediaFormat_new();
        AMediaFormat_setString(format_, AMEDIAFORMAT_KEY_MIME, kMime);
        AMediaFormat_setInt32(format_, AMEDIAFORMAT_KEY_WIDTH, file_[12] | file_[13] << 8);
        AMediaFormat_setInt32(format_, AMEDIAFORMAT_KEY_HEIGHT, file_[14] | file_[15] << 8);
        at_ = 32;
        rate_ = le32(&file_[16]);
        scale_ = le32(&file_[20]);
        return true;
    }
    ~IvfSource() override {
        if (format_) AMediaFormat_delete(format_);
    }
    AMediaFormat *format() override { return format_; }
    bool next(uint8_t *buffer, size_t capacity, size_t *size, int64_t *pts_us) override {
        if (at_ + 12 > file_.size()) return false;
        size_t frame = le32(&file_[at_]);
        const int64_t ticks = le32(&file_[at_ + 4]) | static_cast<int64_t>(le32(&file_[at_ + 8])) << 32;
        /* The header's time base: RATE ticks in SCALE seconds. */
        *pts_us = rate_ ? ticks * 1000000 * scale_ / rate_ : ticks;
        at_ += 12;
        if (frame > file_.size() - at_ || frame > capacity) return false;
        memcpy(buffer, &file_[at_], frame);
        at_ += frame;
        *size = frame;
        return true;
    }

private:
    std::vector<uint8_t> file_;
    size_t at_ = 0;
    int64_t rate_ = 0;
    int64_t scale_ = 0;
    AMediaFormat *format_ = nullptr;
};

class ExtractorSource : public Source {
public:
    bool open(const char *path) {
        fd_ = ::open(path, O_RDONLY);
        struct stat st;
        if (fd_ < 0 || fstat(fd_, &st) != 0) return false;
        extractor_ = AMediaExtractor_new();
        if (AMediaExtractor_setDataSourceFd(extractor_, fd_, 0, st.st_size) != AMEDIA_OK) {
            return false;
        }
        for (size_t i = 0; i < AMediaExtractor_getTrackCount(extractor_); i++) {
            AMediaFormat *format = AMediaExtractor_getTrackFormat(extractor_, i);
            const char *mime = nullptr;
            if (AMediaFormat_getString(format, AMEDIAFORMAT_KEY_MIME, &mime) && mime &&
                !strcmp(mime, kMime)) {
                format_ = format;
                return AMediaExtractor_selectTrack(extractor_, i) == AMEDIA_OK;
            }
            AMediaFormat_delete(format);
        }
        return false;
    }
    ~ExtractorSource() override {
        if (format_) AMediaFormat_delete(format_);
        if (extractor_) AMediaExtractor_delete(extractor_);
        if (fd_ >= 0) close(fd_);
    }
    AMediaFormat *format() override { return format_; }
    bool next(uint8_t *buffer, size_t capacity, size_t *size, int64_t *pts_us) override {
        ssize_t n = AMediaExtractor_readSampleData(extractor_, buffer, capacity);
        if (n < 0) return false;
        *size = n;
        *pts_us = AMediaExtractor_getSampleTime(extractor_);
        AMediaExtractor_advance(extractor_);
        return true;
    }

private:
    int fd_ = -1;
    AMediaExtractor *extractor_ = nullptr;
    AMediaFormat *format_ = nullptr;
};

std::unique_ptr<Source> open_source(const char *path) {
    auto ivf = std::make_unique<IvfSource>();
    if (ivf->open(path)) return ivf;
    auto extractor = std::make_unique<ExtractorSource>();
    if (extractor->open(path)) return extractor;
    return nullptr;
}

/* An image the consumer holds, and what it looked like when it got it. */
struct Held {
    AImage *image;
    int index;
    int64_t pts_us;
    std::string at_acquire;
};

/* How an image is read: its MD5, or "-". */
using Reader = std::function<std::string(AImage *, AHardwareBuffer *)>;

/* The consumer: what Chrome does with the images of its reader. */
class Consumer {
public:
    Consumer(Reader read, bool isDropping) : read_(std::move(read)), isDropping_(isDropping) {}

    /* Takes every image the reader has; false on an error that ends the test. */
    bool poll(AImageReader *reader) {
        for (;;) {
            AImage *image = nullptr;
            media_status_t status = AImageReader_acquireNextImage(reader, &image);
            if (status == AMEDIA_IMGREADER_NO_BUFFER_AVAILABLE) return true;
            if (status != AMEDIA_OK) {
                fprintf(stderr, "acquireNextImage: %d\n", status);
                return status == AMEDIA_IMGREADER_MAX_IMAGES_ACQUIRED;
            }
            is_any_ = true;
            take(image);
        }
    }

    void finish() {
        while (!held_.empty()) releaseOldest();
    }

    bool is_any() const { return is_any_; }
    int changed() const { return changed_; }
    int count() const { return index_; }

private:
    void take(AImage *image) {
        int64_t ns = 0;
        AImage_getTimestamp(image, &ns);
        const int index = index_++;
        if (isDropping_ && index % kDropOneIn == kDropOneIn - 1) {
            printf("%d %" PRId64 " - - 1\n", index, ns / 1000);
            AImage_delete(image);
            return;
        }
        held_.push_back({image, index, ns / 1000, checksum(image)});
        while (held_.size() > kHeldImages) releaseOldest();
    }

    void releaseOldest() {
        Held h = held_.front();
        held_.pop_front();
        const std::string before = checksum(h.image);
        const bool is_changed = before != h.at_acquire;
        changed_ += is_changed;
        printf("%d %" PRId64 " %s %s 0%s\n", h.index, h.pts_us, h.at_acquire.c_str(),
               before.c_str(), is_changed ? " CHANGED" : "");
        AImage_delete(h.image);
    }

    /* The MD5 of the image as the reader reads it, or "-". */
    std::string checksum(AImage *image) {
        AHardwareBuffer *buffer = nullptr;
        if (AImage_getHardwareBuffer(image, &buffer) != AMEDIA_OK || !buffer) return "-";
        AHardwareBuffer_Desc desc = {};
        AHardwareBuffer_describe(buffer, &desc);
        if (!is_described_) {
            is_described_ = true;
            fprintf(stderr, "buffer: %ux%u, stride %u, format 0x%x, usage 0x%" PRIx64 "\n",
                    desc.width, desc.height, desc.stride, desc.format, desc.usage);
        }
        return read_(image, buffer);
    }

    Reader read_;
    bool isDropping_;
    std::deque<Held> held_;
    int index_ = 0;
    int changed_ = 0;
    bool is_any_ = false;
    bool is_described_ = false;
};

/* The decoder, fed from the source and drained to its surface. */
class Decoder {
public:
    ~Decoder() {
        if (codec_) {
            AMediaCodec_stop(codec_);
            AMediaCodec_delete(codec_);
        }
    }

    bool start(AMediaFormat *format, ANativeWindow *window) {
        codec_ = AMediaCodec_createCodecByName(kDecoder);
        if (!codec_) {
            fprintf(stderr, "no decoder called %s\n", kDecoder);
            return false;
        }
        media_status_t status = AMediaCodec_configure(codec_, format, window, nullptr, 0);
        if (status != AMEDIA_OK) {
            fprintf(stderr, "configure: %d\n", status);
            return false;
        }
        status = AMediaCodec_start(codec_);
        if (status != AMEDIA_OK) fprintf(stderr, "start: %d\n", status);
        return status == AMEDIA_OK;
    }

    /* One step of feeding; true when something moved. */
    bool feed(Source *source) {
        if (is_input_done_) return false;
        ssize_t slot = AMediaCodec_dequeueInputBuffer(codec_, 0);
        if (slot < 0) return false;
        size_t capacity = 0;
        uint8_t *buffer = AMediaCodec_getInputBuffer(codec_, slot, &capacity);
        size_t size = 0;
        int64_t pts_us = 0;
        const bool is_sample = buffer && source->next(buffer, capacity, &size, &pts_us);
        is_input_done_ = !is_sample;
        AMediaCodec_queueInputBuffer(codec_, slot, 0, is_sample ? size : 0, is_sample ? pts_us : 0,
                                     is_sample ? 0 : AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM);
        return true;
    }

    /* One step of draining: the frame goes to the surface with its own time as timestamp. */
    bool drain() {
        AMediaCodecBufferInfo info;
        ssize_t slot = AMediaCodec_dequeueOutputBuffer(codec_, &info, 0);
        if (slot < 0) return false;
        const bool is_frame = info.size > 0;
        frames_ += is_frame;
        is_ended_ |= (info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) != 0;
        AMediaCodec_releaseOutputBufferAtTime(codec_, slot, info.presentationTimeUs * 1000);
        return true;
    }

    bool is_ended() const { return is_ended_; }
    int frames() const { return frames_; }

private:
    AMediaCodec *codec_ = nullptr;
    bool is_input_done_ = false;
    bool is_ended_ = false;
    int frames_ = 0;
};

constexpr uint64_t kReaderUsage =
        static_cast<uint64_t>(AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE) |
        static_cast<uint64_t>(AHARDWAREBUFFER_USAGE_COMPOSER_OVERLAY);

/* Feeds the decoder, drains it into the reader's window and polls the reader, until the end. */
bool run(Source *source, ANativeWindow *window, AImageReader *reader, Consumer *consumer,
         int *frames, double *ended) {
    Decoder decoder;
    if (!decoder.start(source->format(), window)) return false;
    double last = now();
    bool is_ok = true;
    while (is_ok) {
        const bool is_fed = decoder.feed(source);
        const bool is_drained = decoder.drain();
        const bool is_moved = is_fed || is_drained;
        const int before = consumer->count();
        is_ok = consumer->poll(reader);
        if (is_moved || consumer->count() != before) last = now();
        if (decoder.is_ended() && !*ended) *ended = now();
        if (*ended && now() - *ended > kDrainSeconds && consumer->count() == before) break;
        if (now() - last > kPatienceSeconds) {
            fprintf(stderr, "no progress for %.0f s\n", kPatienceSeconds);
            is_ok = false;
        }
        if (!is_moved) usleep(1000);
    }
    *frames = decoder.frames();
    return is_ok;
}

}  // namespace

/* The RGBA the GPU makes of the image as a GL_TEXTURE_EXTERNAL_OES (the bq mode). */
std::string readGl(glprobe::Context *gl, AHardwareBuffer *buffer) {
    AHardwareBuffer_Desc desc = {};
    AHardwareBuffer_describe(buffer, &desc);
    std::vector<uint8_t> rgba;
    if (!gl->readHardwareBuffer(buffer, desc.width, desc.height, &rgba)) return "-";
    return glprobe::md5Hex(rgba.data(), rgba.size());
}

/* The I420 picture inside the image's crop, as Vulkan reads it (the vk mode). */
std::string readVk(vkprobe::Context *vk, AImage *image, AHardwareBuffer *buffer) {
    AImageCropRect rect = {};
    int32_t width = 0, height = 0;
    if (AImage_getCropRect(image, &rect) != AMEDIA_OK || rect.right <= rect.left ||
        rect.bottom <= rect.top) {
        AImage_getWidth(image, &width);
        AImage_getHeight(image, &height);
        rect = {0, 0, width, height};
    }
    const vkprobe::Crop crop = {static_cast<uint32_t>(rect.left), static_cast<uint32_t>(rect.top),
                                static_cast<uint32_t>(rect.right - rect.left),
                                static_cast<uint32_t>(rect.bottom - rect.top)};
    return vk->readI420Md5(buffer, crop);
}

void usage() {
    fprintf(stderr,
            "usage: pc_av1_bq_try FILE [vk]   (IVF, or webm/mp4/mkv with an AV1 track)\n"
            "       pc_av1_bq_try --vkinfo    (the Vulkan device and driver)\n");
}

int main(int argc, char **argv) {
    if (argc == 2 && !strcmp(argv[1], "--vkinfo")) {
        vkprobe::Context vk;
        const bool is_open = vk.open();
        vk.printSummary(stdout);
        return is_open ? 0 : 1;
    }
    const bool is_vk = argc == 3 && !strcmp(argv[2], "vk");
    std::unique_ptr<Source> source = argc == 2 || is_vk ? open_source(argv[1]) : nullptr;
    if (!source) {
        usage();
        return 2;
    }
    int32_t width = 0, height = 0;
    AMediaFormat_getInt32(source->format(), AMEDIAFORMAT_KEY_WIDTH, &width);
    AMediaFormat_getInt32(source->format(), AMEDIAFORMAT_KEY_HEIGHT, &height);

    // The Codec2 HAL hands each decoded frame back with a binder call into this process (the
    // component listener's onWorkDone), and the output surface's buffer queue is served from here
    // too: without threads to take those calls the decoder took the input, gave no frame and the
    // test ended after kPatienceSeconds with 0 frames on every GPU (kit 4). An app has these threads
    // from its runtime; a native tool starts them, as screenrecord and the codec2 tool do.
    ABinderProcess_startThreadPool();

    glprobe::Context gl;
    vkprobe::Context vk;
    Reader read;
    if (is_vk) {
        const bool is_open = vk.open();
        vk.printSummary(stderr);
        if (!is_open) return 1;
        read = [&vk](AImage *image, AHardwareBuffer *buffer) { return readVk(&vk, image, buffer); };
        fprintf(stderr, "note: Vulkan reads the stored samples; the MD5s are of the I420 picture\n");
    } else {
        if (!gl.open()) return 1;
        read = [&gl](AImage *, AHardwareBuffer *buffer) { return readGl(&gl, buffer); };
        fprintf(stderr, "note: the GPU converts to RGB; the MD5s say whether a picture changed while "
                        "held, not whether it is the reference\n");
    }

    AImageReader *reader = nullptr;
    if (AImageReader_newWithUsage(width, height, AIMAGE_FORMAT_PRIVATE, kReaderUsage, kMaxImages,
                                  &reader) != AMEDIA_OK) {
        fprintf(stderr, "AImageReader_newWithUsage failed (%dx%d)\n", width, height);
        return 1;
    }
    ANativeWindow *window = nullptr;
    AImageReader_getWindow(reader, &window);

    Consumer consumer(read, !is_vk);
    const double start = now();
    int frames = 0;
    double ended = 0;
    bool is_ok = run(source.get(), window, reader, &consumer, &frames, &ended);
    consumer.finish();
    const bool is_complete = is_ok && ended != 0 && consumer.count() > 0;
    fprintf(stderr, "%s: %d frames decoded, %d images, %d changed while held, %.2f s\n",
            is_complete ? "done" : "FAILED", frames, consumer.count(), consumer.changed(),
            now() - start);
    AImageReader_delete(reader);
    return is_complete && consumer.changed() == 0 ? 0 : 1;
}
