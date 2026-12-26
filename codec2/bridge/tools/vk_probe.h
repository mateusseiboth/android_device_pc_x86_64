/*
 * Copyright (C) 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Reads an AHardwareBuffer the way Chrome's GPU process does on Vulkan (ANGLE and Skia), for the AV1
 * check kit's "vk" mode (#472, #550): the buffer is imported with
 * VK_ANDROID_external_memory_android_hardware_buffer into a dedicated allocation of an image of the
 * format (or external format) the driver reports, sampled through a VkSamplerYcbcrConversion and
 * read back.
 *
 * The conversion uses the RGB_IDENTITY model, full range and nearest filtering, so the sampler gives
 * back the stored samples (R = Cr, G = Y, B = Cb) instead of RGB: the picture can be put back together
 * as I420 and compared with the reference MD5s, while the import, the layout the driver takes for the
 * planes and the conversion object are the ones Chrome gets.
 */

#pragma once

#ifndef VK_USE_PLATFORM_ANDROID_KHR
#define VK_USE_PLATFORM_ANDROID_KHR
#endif

#include <android/hardware_buffer.h>
#include <vulkan/vulkan.h>

#include <stdint.h>
#include <stdio.h>

#include <map>
#include <string>
#include <vector>

namespace vkprobe {

/* The crop of the picture in the buffer: what the I420 MD5 covers. */
struct Crop {
    uint32_t left;
    uint32_t top;
    uint32_t width;
    uint32_t height;
};

class Context {
public:
    ~Context();

    /* Instance, device and the compute pipeline; says on stderr what failed. */
    bool open();

    /* One line per fact about the device and the driver, for the summary of the kit. */
    void printSummary(FILE *out) const;

    /* The MD5 of the buffer's picture as I420 over CROP, or "-" when it could not be read (the step
     * and its VkResult on stderr, once per kind of failure). */
    std::string readI420Md5(AHardwareBuffer *buffer, const Crop &crop);

    /* What the driver said for the first buffer, for the summary. */
    const std::string &firstImport() const { return firstImport_; }

private:
    /* What depends on the format the driver gives the buffers: one for the whole stream. */
    struct Pipeline {
        VkFormat format = VK_FORMAT_UNDEFINED;
        uint64_t externalFormat = 0;
        VkSamplerYcbcrConversion conversion = VK_NULL_HANDLE;
        VkSampler sampler = VK_NULL_HANDLE;
        VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
        VkPipelineLayout layout = VK_NULL_HANDLE;
        VkPipeline pipeline = VK_NULL_HANDLE;
        VkDescriptorPool descriptors = VK_NULL_HANDLE;
    };

    /* One buffer imported, kept while the stream lasts as Chrome keeps its images: the same image is
     * read again each time the decoder fills the buffer again. */
    struct Imported {
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkDescriptorSet set = VK_NULL_HANDLE;
        uint32_t width = 0;
        uint32_t height = 0;
    };

    bool hasExtension(const char *name) const;
    bool pickDevice();
    bool createDevice();
    bool ensureOutput(VkDeviceSize size);
    bool ensurePipeline(const VkAndroidHardwareBufferFormatPropertiesANDROID &format);
    bool import(AHardwareBuffer *buffer, Imported *out);
    bool sample(const Imported &imp);
    void destroyImported(Imported *imp);
    void destroyPipeline();
    bool fail(const char *step, VkResult result);
    void describe(AHardwareBuffer *buffer, const VkAndroidHardwareBufferPropertiesANDROID &props,
                  const VkAndroidHardwareBufferFormatPropertiesANDROID &format);

    Pipeline pipeline_;
    std::map<uint64_t, Imported> imported_;

    VkInstance instance_ = VK_NULL_HANDLE;
    VkPhysicalDevice physical_ = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties properties_ = {};
    VkPhysicalDeviceDriverProperties driver_ = {};
    std::vector<std::string> available_;
    bool hasForeignQueue_ = false;
    bool hasAhb_ = false;
    uint32_t queueFamily_ = 0;
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    VkCommandPool pool_ = VK_NULL_HANDLE;
    VkShaderModule shader_ = VK_NULL_HANDLE;
    VkBuffer out_ = VK_NULL_HANDLE;
    VkDeviceMemory outMemory_ = VK_NULL_HANDLE;
    VkDeviceSize outSize_ = 0;
    void *outMap_ = nullptr;
    PFN_vkGetAndroidHardwareBufferPropertiesANDROID getAhbProperties_ = nullptr;
    std::vector<std::string> failures_;
    std::string firstImport_;
};

}  // namespace vkprobe
