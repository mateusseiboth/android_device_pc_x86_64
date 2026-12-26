/*
 * Copyright (C) 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#include "vk_probe.h"

#include <inttypes.h>
#include <string.h>
#include <unistd.h>

#include <algorithm>

#include <openssl/md5.h>
#include <vndk/hardware_buffer.h>

namespace vkprobe {

namespace {

/*
 * The compute shader, as glslangValidator -V --target-env vulkan1.1 builds it:
 *
 *   #version 450
 *   layout(local_size_x = 8, local_size_y = 8) in;
 *   layout(set = 0, binding = 0) uniform sampler2D uTex;
 *   layout(set = 0, binding = 1, std430) writeonly buffer Out { uint px[]; };
 *   layout(push_constant) uniform Size { uint w; uint h; } uSize;
 *   void main() {
 *       uvec2 p = gl_GlobalInvocationID.xy;
 *       if (p.x >= uSize.w || p.y >= uSize.h) return;
 *       vec4 c = textureLod(uTex, (vec2(p) + 0.5) / vec2(uSize.w, uSize.h), 0.0);
 *       px[p.y * uSize.w + p.x] = packUnorm4x8(c);
 *   }
 *
 * One texel per pixel at its centre, so with nearest filtering every pixel gets its own Y and the
 * pixels at even coordinates the Cb and Cr of their chroma sample.
 */
constexpr uint32_t kReadShader[] = {
        0x07230203,0x00010300,0x0008000b,0x00000056,0x00000000,0x00020011,0x00000001,0x0006000b,
        0x00000001,0x4c534c47,0x6474732e,0x3035342e,0x00000000,0x0003000e,0x00000000,0x00000001,
        0x0006000f,0x00000005,0x00000004,0x6e69616d,0x00000000,0x0000000c,0x00060010,0x00000004,
        0x00000011,0x00000008,0x00000008,0x00000001,0x00030003,0x00000002,0x000001c2,0x00040005,
        0x00000004,0x6e69616d,0x00000000,0x00030005,0x00000009,0x00000070,0x00080005,0x0000000c,
        0x475f6c67,0x61626f6c,0x766e496c,0x7461636f,0x496e6f69,0x00000044,0x00040005,0x00000014,
        0x657a6953,0x00000000,0x00040006,0x00000014,0x00000000,0x00000077,0x00040006,0x00000014,
        0x00000001,0x00000068,0x00040005,0x00000016,0x7a695375,0x00000065,0x00030005,0x0000002e,
        0x00000063,0x00040005,0x00000032,0x78655475,0x00000000,0x00030005,0x00000045,0x0074754f,
        0x00040006,0x00000045,0x00000000,0x00007870,0x00030005,0x00000047,0x00000000,0x00040047,
        0x0000000c,0x0000000b,0x0000001c,0x00030047,0x00000014,0x00000002,0x00050048,0x00000014,
        0x00000000,0x00000023,0x00000000,0x00050048,0x00000014,0x00000001,0x00000023,0x00000004,
        0x00040047,0x00000032,0x00000021,0x00000000,0x00040047,0x00000032,0x00000022,0x00000000,
        0x00040047,0x00000044,0x00000006,0x00000004,0x00030047,0x00000045,0x00000002,0x00040048,
        0x00000045,0x00000000,0x00000019,0x00050048,0x00000045,0x00000000,0x00000023,0x00000000,
        0x00030047,0x00000047,0x00000019,0x00040047,0x00000047,0x00000021,0x00000001,0x00040047,
        0x00000047,0x00000022,0x00000000,0x00040047,0x00000055,0x0000000b,0x00000019,0x00020013,
        0x00000002,0x00030021,0x00000003,0x00000002,0x00040015,0x00000006,0x00000020,0x00000000,
        0x00040017,0x00000007,0x00000006,0x00000002,0x00040020,0x00000008,0x00000007,0x00000007,
        0x00040017,0x0000000a,0x00000006,0x00000003,0x00040020,0x0000000b,0x00000001,0x0000000a,
        0x0004003b,0x0000000b,0x0000000c,0x00000001,0x00020014,0x0000000f,0x0004002b,0x00000006,
        0x00000010,0x00000000,0x00040020,0x00000011,0x00000007,0x00000006,0x0004001e,0x00000014,
        0x00000006,0x00000006,0x00040020,0x00000015,0x00000009,0x00000014,0x0004003b,0x00000015,
        0x00000016,0x00000009,0x00040015,0x00000017,0x00000020,0x00000001,0x0004002b,0x00000017,
        0x00000018,0x00000000,0x00040020,0x00000019,0x00000009,0x00000006,0x0004002b,0x00000006,
        0x00000020,0x00000001,0x0004002b,0x00000017,0x00000023,0x00000001,0x00030016,0x0000002b,
        0x00000020,0x00040017,0x0000002c,0x0000002b,0x00000004,0x00040020,0x0000002d,0x00000007,
        0x0000002c,0x00090019,0x0000002f,0x0000002b,0x00000001,0x00000000,0x00000000,0x00000000,
        0x00000001,0x00000000,0x0003001b,0x00000030,0x0000002f,0x00040020,0x00000031,0x00000000,
        0x00000030,0x0004003b,0x00000031,0x00000032,0x00000000,0x00040017,0x00000035,0x0000002b,
        0x00000002,0x0004002b,0x0000002b,0x00000037,0x3f000000,0x0004002b,0x0000002b,0x00000042,
        0x00000000,0x0003001d,0x00000044,0x00000006,0x0003001e,0x00000045,0x00000044,0x00040020,
        0x00000046,0x0000000c,0x00000045,0x0004003b,0x00000046,0x00000047,0x0000000c,0x00040020,
        0x00000052,0x0000000c,0x00000006,0x0004002b,0x00000006,0x00000054,0x00000008,0x0006002c,
        0x0000000a,0x00000055,0x00000054,0x00000054,0x00000020,0x00050036,0x00000002,0x00000004,
        0x00000000,0x00000003,0x000200f8,0x00000005,0x0004003b,0x00000008,0x00000009,0x00000007,
        0x0004003b,0x0000002d,0x0000002e,0x00000007,0x0004003d,0x0000000a,0x0000000d,0x0000000c,
        0x0007004f,0x00000007,0x0000000e,0x0000000d,0x0000000d,0x00000000,0x00000001,0x0003003e,
        0x00000009,0x0000000e,0x00050041,0x00000011,0x00000012,0x00000009,0x00000010,0x0004003d,
        0x00000006,0x00000013,0x00000012,0x00050041,0x00000019,0x0000001a,0x00000016,0x00000018,
        0x0004003d,0x00000006,0x0000001b,0x0000001a,0x000500ae,0x0000000f,0x0000001c,0x00000013,
        0x0000001b,0x000400a8,0x0000000f,0x0000001d,0x0000001c,0x000300f7,0x0000001f,0x00000000,
        0x000400fa,0x0000001d,0x0000001e,0x0000001f,0x000200f8,0x0000001e,0x00050041,0x00000011,
        0x00000021,0x00000009,0x00000020,0x0004003d,0x00000006,0x00000022,0x00000021,0x00050041,
        0x00000019,0x00000024,0x00000016,0x00000023,0x0004003d,0x00000006,0x00000025,0x00000024,
        0x000500ae,0x0000000f,0x00000026,0x00000022,0x00000025,0x000200f9,0x0000001f,0x000200f8,
        0x0000001f,0x000700f5,0x0000000f,0x00000027,0x0000001c,0x00000005,0x00000026,0x0000001e,
        0x000300f7,0x00000029,0x00000000,0x000400fa,0x00000027,0x00000028,0x00000029,0x000200f8,
        0x00000028,0x000100fd,0x000200f8,0x00000029,0x0004003d,0x00000030,0x00000033,0x00000032,
        0x0004003d,0x00000007,0x00000034,0x00000009,0x00040070,0x00000035,0x00000036,0x00000034,
        0x00050050,0x00000035,0x00000038,0x00000037,0x00000037,0x00050081,0x00000035,0x00000039,
        0x00000036,0x00000038,0x00050041,0x00000019,0x0000003a,0x00000016,0x00000018,0x0004003d,
        0x00000006,0x0000003b,0x0000003a,0x00040070,0x0000002b,0x0000003c,0x0000003b,0x00050041,
        0x00000019,0x0000003d,0x00000016,0x00000023,0x0004003d,0x00000006,0x0000003e,0x0000003d,
        0x00040070,0x0000002b,0x0000003f,0x0000003e,0x00050050,0x00000035,0x00000040,0x0000003c,
        0x0000003f,0x00050088,0x00000035,0x00000041,0x00000039,0x00000040,0x00070058,0x0000002c,
        0x00000043,0x00000033,0x00000041,0x00000002,0x00000042,0x0003003e,0x0000002e,0x00000043,
        0x00050041,0x00000011,0x00000048,0x00000009,0x00000020,0x0004003d,0x00000006,0x00000049,
        0x00000048,0x00050041,0x00000019,0x0000004a,0x00000016,0x00000018,0x0004003d,0x00000006,
        0x0000004b,0x0000004a,0x00050084,0x00000006,0x0000004c,0x00000049,0x0000004b,0x00050041,
        0x00000011,0x0000004d,0x00000009,0x00000010,0x0004003d,0x00000006,0x0000004e,0x0000004d,
        0x00050080,0x00000006,0x0000004f,0x0000004c,0x0000004e,0x0004003d,0x0000002c,0x00000050,
        0x0000002e,0x0006000c,0x00000006,0x00000051,0x00000001,0x00000037,0x00000050,0x00060041,
        0x00000052,0x00000053,0x00000047,0x00000018,0x0000004f,0x0003003e,0x00000053,0x00000051,
        0x000100fd,0x00010038
};

constexpr uint32_t kGroupSize = 8;

const char *resultName(VkResult r) {
    switch (r) {
        case VK_SUCCESS: return "VK_SUCCESS";
        case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
        case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
        case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
        case VK_ERROR_DEVICE_LOST: return "VK_ERROR_DEVICE_LOST";
        case VK_ERROR_EXTENSION_NOT_PRESENT: return "VK_ERROR_EXTENSION_NOT_PRESENT";
        case VK_ERROR_FEATURE_NOT_PRESENT: return "VK_ERROR_FEATURE_NOT_PRESENT";
        case VK_ERROR_INCOMPATIBLE_DRIVER: return "VK_ERROR_INCOMPATIBLE_DRIVER";
        case VK_ERROR_FORMAT_NOT_SUPPORTED: return "VK_ERROR_FORMAT_NOT_SUPPORTED";
        case VK_ERROR_INVALID_EXTERNAL_HANDLE: return "VK_ERROR_INVALID_EXTERNAL_HANDLE";
        case VK_ERROR_INVALID_DRM_FORMAT_MODIFIER_PLANE_LAYOUT_EXT:
            return "VK_ERROR_INVALID_DRM_FORMAT_MODIFIER_PLANE_LAYOUT_EXT";
        default: return "VkResult";
    }
}

const char *modelName(VkSamplerYcbcrModelConversion m) {
    switch (m) {
        case VK_SAMPLER_YCBCR_MODEL_CONVERSION_RGB_IDENTITY: return "rgb-identity";
        case VK_SAMPLER_YCBCR_MODEL_CONVERSION_YCBCR_IDENTITY: return "ycbcr-identity";
        case VK_SAMPLER_YCBCR_MODEL_CONVERSION_YCBCR_709: return "709";
        case VK_SAMPLER_YCBCR_MODEL_CONVERSION_YCBCR_601: return "601";
        case VK_SAMPLER_YCBCR_MODEL_CONVERSION_YCBCR_2020: return "2020";
        default: return "?";
    }
}

/* The lowest memory type the mask allows. */
uint32_t firstMemoryType(uint32_t bits) {
    for (uint32_t i = 0; i < 32; i++) {
        if (bits & (1u << i)) return i;
    }
    return UINT32_MAX;
}

std::string hex(uint64_t value) {
    char text[24];
    snprintf(text, sizeof text, "0x%" PRIx64, value);
    return text;
}

}  // namespace

Context::~Context() {
    if (device_ != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(device_);
        for (auto &entry : imported_) destroyImported(&entry.second);
        destroyPipeline();
        if (outMap_) vkUnmapMemory(device_, outMemory_);
        if (out_) vkDestroyBuffer(device_, out_, nullptr);
        if (outMemory_) vkFreeMemory(device_, outMemory_, nullptr);
        if (shader_) vkDestroyShaderModule(device_, shader_, nullptr);
        if (pool_) vkDestroyCommandPool(device_, pool_, nullptr);
        vkDestroyDevice(device_, nullptr);
    }
    if (instance_ != VK_NULL_HANDLE) vkDestroyInstance(instance_, nullptr);
}

bool Context::fail(const char *step, VkResult result) {
    std::string line = std::string(step) + ": " + resultName(result) + " (" + std::to_string(result) + ")";
    if (std::find(failures_.begin(), failures_.end(), line) == failures_.end()) {
        failures_.push_back(line);
        fprintf(stderr, "vk: %s\n", line.c_str());
    }
    return false;
}

bool Context::hasExtension(const char *name) const {
    return std::find(available_.begin(), available_.end(), name) != available_.end();
}

bool Context::open() {
    const VkApplicationInfo app = {
            .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
            .pApplicationName = "pc_av1_bq_try",
            .apiVersion = VK_API_VERSION_1_1,
    };
    const VkInstanceCreateInfo info = {
            .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
            .pApplicationInfo = &app,
    };
    VkResult r = vkCreateInstance(&info, nullptr, &instance_);
    if (r != VK_SUCCESS) {
        instance_ = VK_NULL_HANDLE;
        return fail("vkCreateInstance", r);
    }
    return pickDevice() && createDevice();
}

bool Context::pickDevice() {
    uint32_t count = 0;
    vkEnumeratePhysicalDevices(instance_, &count, nullptr);
    std::vector<VkPhysicalDevice> devices(count);
    vkEnumeratePhysicalDevices(instance_, &count, devices.data());
    if (count == 0) return fail("no Vulkan device", VK_ERROR_INITIALIZATION_FAILED);
    /* The first one: the loader on this system offers the GPU the system renders with. */
    physical_ = devices[0];
    driver_ = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
    VkPhysicalDeviceProperties2 props = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,
                                         .pNext = &driver_};
    vkGetPhysicalDeviceProperties2(physical_, &props);
    properties_ = props.properties;

    uint32_t extensions = 0;
    vkEnumerateDeviceExtensionProperties(physical_, nullptr, &extensions, nullptr);
    std::vector<VkExtensionProperties> list(extensions);
    vkEnumerateDeviceExtensionProperties(physical_, nullptr, &extensions, list.data());
    for (const VkExtensionProperties &e : list) available_.push_back(e.extensionName);
    hasAhb_ = hasExtension(VK_ANDROID_EXTERNAL_MEMORY_ANDROID_HARDWARE_BUFFER_EXTENSION_NAME);
    hasForeignQueue_ = hasExtension(VK_EXT_QUEUE_FAMILY_FOREIGN_EXTENSION_NAME);

    uint32_t families = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(physical_, &families, nullptr);
    std::vector<VkQueueFamilyProperties> family(families);
    vkGetPhysicalDeviceQueueFamilyProperties(physical_, &families, family.data());
    for (uint32_t i = 0; i < families; i++) {
        if (family[i].queueFlags & VK_QUEUE_COMPUTE_BIT) {
            queueFamily_ = i;
            return true;
        }
    }
    return fail("no compute queue", VK_ERROR_INITIALIZATION_FAILED);
}

bool Context::createDevice() {
    if (!hasAhb_) return fail("VK_ANDROID_external_memory_android_hardware_buffer", VK_ERROR_EXTENSION_NOT_PRESENT);
    /* The AHB extension and what it depends on (core in 1.1, named when the driver lists them). */
    const char *const wanted[] = {
            VK_ANDROID_EXTERNAL_MEMORY_ANDROID_HARDWARE_BUFFER_EXTENSION_NAME,
            VK_EXT_QUEUE_FAMILY_FOREIGN_EXTENSION_NAME,
            VK_KHR_SAMPLER_YCBCR_CONVERSION_EXTENSION_NAME,
            VK_KHR_EXTERNAL_MEMORY_EXTENSION_NAME,
            VK_KHR_DEDICATED_ALLOCATION_EXTENSION_NAME,
            VK_KHR_GET_MEMORY_REQUIREMENTS_2_EXTENSION_NAME,
            VK_KHR_BIND_MEMORY_2_EXTENSION_NAME,
            VK_KHR_MAINTENANCE_1_EXTENSION_NAME,
    };
    std::vector<const char *> extensions;
    for (const char *name : wanted) {
        if (hasExtension(name)) extensions.push_back(name);
    }
    VkPhysicalDeviceSamplerYcbcrConversionFeatures ycbcr = {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SAMPLER_YCBCR_CONVERSION_FEATURES,
            .samplerYcbcrConversion = VK_TRUE,
    };
    const float priority = 1.0f;
    const VkDeviceQueueCreateInfo queue = {
            .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
            .queueFamilyIndex = queueFamily_,
            .queueCount = 1,
            .pQueuePriorities = &priority,
    };
    const VkDeviceCreateInfo info = {
            .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
            .pNext = &ycbcr,
            .queueCreateInfoCount = 1,
            .pQueueCreateInfos = &queue,
            .enabledExtensionCount = static_cast<uint32_t>(extensions.size()),
            .ppEnabledExtensionNames = extensions.data(),
    };
    VkResult r = vkCreateDevice(physical_, &info, nullptr, &device_);
    if (r != VK_SUCCESS) {
        device_ = VK_NULL_HANDLE;
        return fail("vkCreateDevice", r);
    }
    vkGetDeviceQueue(device_, queueFamily_, 0, &queue_);
    getAhbProperties_ = reinterpret_cast<PFN_vkGetAndroidHardwareBufferPropertiesANDROID>(
            vkGetDeviceProcAddr(device_, "vkGetAndroidHardwareBufferPropertiesANDROID"));
    if (!getAhbProperties_) return fail("vkGetAndroidHardwareBufferPropertiesANDROID", VK_ERROR_EXTENSION_NOT_PRESENT);

    const VkCommandPoolCreateInfo pool = {
            .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
            .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
            .queueFamilyIndex = queueFamily_,
    };
    r = vkCreateCommandPool(device_, &pool, nullptr, &pool_);
    if (r != VK_SUCCESS) return fail("vkCreateCommandPool", r);
    const VkShaderModuleCreateInfo shader = {
            .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
            .codeSize = sizeof kReadShader,
            .pCode = kReadShader,
    };
    r = vkCreateShaderModule(device_, &shader, nullptr, &shader_);
    return r == VK_SUCCESS || fail("vkCreateShaderModule", r);
}

void Context::printSummary(FILE *out) const {
    if (physical_ == VK_NULL_HANDLE) {
        fprintf(out, "vk device: none\n");
        return;
    }
    fprintf(out, "vk device: %s, %04x:%04x, Vulkan %u.%u.%u\n", properties_.deviceName,
            properties_.vendorID, properties_.deviceID, VK_API_VERSION_MAJOR(properties_.apiVersion),
            VK_API_VERSION_MINOR(properties_.apiVersion), VK_API_VERSION_PATCH(properties_.apiVersion));
    fprintf(out, "vk driver: %s, %s\n", driver_.driverName, driver_.driverInfo);
    fprintf(out, "vk extensions: android_hardware_buffer %s, queue_family_foreign %s\n",
            hasAhb_ ? "yes" : "no", hasForeignQueue_ ? "yes" : "no");
    VkFormatProperties nv12 = {};
    vkGetPhysicalDeviceFormatProperties(physical_, VK_FORMAT_G8_B8R8_2PLANE_420_UNORM, &nv12);
    fprintf(out, "vk NV12 (G8_B8R8_2PLANE_420) optimal features 0x%x, linear 0x%x\n",
            nv12.optimalTilingFeatures, nv12.linearTilingFeatures);
}

/* What gralloc and the driver say about the first buffer: what Vulkan imports. */
void Context::describe(AHardwareBuffer *buffer, const VkAndroidHardwareBufferPropertiesANDROID &props,
                       const VkAndroidHardwareBufferFormatPropertiesANDROID &format) {
    AHardwareBuffer_Desc desc = {};
    AHardwareBuffer_describe(buffer, &desc);
    const native_handle_t *handle = AHardwareBuffer_getNativeHandle(buffer);
    std::string line = "buffer " + std::to_string(desc.width) + "x" + std::to_string(desc.height) +
                       " stride " + std::to_string(desc.stride) + " format " + hex(desc.format) +
                       " usage " + hex(desc.usage);
    if (handle && handle->numFds > 0) {
        line += " dmabuf " + std::to_string(lseek(handle->data[0], 0, SEEK_END)) + " bytes";
    }
    /* gralloc's CPU view of the planes (the modifier and the layout from gralloc's metadata are in
     * the decoder's "PcOutputBlocks" log line, which the kit collects). */
    AHardwareBuffer_Planes planes = {};
    if (AHardwareBuffer_lockPlanes(buffer, AHARDWAREBUFFER_USAGE_CPU_READ_RARELY, -1, nullptr, &planes) == 0) {
        const uint8_t *base = static_cast<const uint8_t *>(planes.planes[0].data);
        line += "; cpu lock";
        for (uint32_t i = 0; i < planes.planeCount; i++) {
            const uint8_t *data = static_cast<const uint8_t *>(planes.planes[i].data);
            line += ", plane " + std::to_string(i) + " at " + std::to_string(data - base) + " row " +
                    std::to_string(planes.planes[i].rowStride) + " step " +
                    std::to_string(planes.planes[i].pixelStride);
        }
        AHardwareBuffer_unlock(buffer, nullptr);
    } else {
        line += "; gralloc gives no CPU lock";
    }
    line += "; driver format " + std::to_string(format.format) + " external " + hex(format.externalFormat) +
            " features " + hex(format.formatFeatures) + " model " + modelName(format.suggestedYcbcrModel) +
            (format.suggestedYcbcrRange == VK_SAMPLER_YCBCR_RANGE_ITU_NARROW ? " narrow" : " full") +
            " allocation " + std::to_string(props.allocationSize) + " memory types " +
            hex(props.memoryTypeBits);
    firstImport_ = line;
    fprintf(stderr, "vk: %s\n", line.c_str());
}

bool Context::ensurePipeline(const VkAndroidHardwareBufferFormatPropertiesANDROID &format) {
    if (pipeline_.pipeline != VK_NULL_HANDLE && pipeline_.format == format.format &&
        pipeline_.externalFormat == format.externalFormat) {
        return true;
    }
    vkDeviceWaitIdle(device_);
    for (auto &entry : imported_) destroyImported(&entry.second);
    imported_.clear();
    destroyPipeline();
    pipeline_.format = format.format;
    pipeline_.externalFormat = format.externalFormat;

    /* Chrome's choice: the format when the driver names one, else the external format. */
    const VkExternalFormatANDROID external = {
            .sType = VK_STRUCTURE_TYPE_EXTERNAL_FORMAT_ANDROID,
            .externalFormat = format.format == VK_FORMAT_UNDEFINED ? format.externalFormat : 0,
    };
    const bool isCosited = format.formatFeatures & VK_FORMAT_FEATURE_COSITED_CHROMA_SAMPLES_BIT;
    const VkChromaLocation chroma = isCosited ? VK_CHROMA_LOCATION_COSITED_EVEN : VK_CHROMA_LOCATION_MIDPOINT;
    const VkSamplerYcbcrConversionCreateInfo conversion = {
            .sType = VK_STRUCTURE_TYPE_SAMPLER_YCBCR_CONVERSION_CREATE_INFO,
            .pNext = &external,
            .format = format.format,
            .ycbcrModel = VK_SAMPLER_YCBCR_MODEL_CONVERSION_RGB_IDENTITY,
            .ycbcrRange = VK_SAMPLER_YCBCR_RANGE_ITU_FULL,
            .components = {VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY,
                           VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY},
            .xChromaOffset = chroma,
            .yChromaOffset = chroma,
            .chromaFilter = VK_FILTER_NEAREST,
            .forceExplicitReconstruction = VK_FALSE,
    };
    VkResult r = vkCreateSamplerYcbcrConversion(device_, &conversion, nullptr, &pipeline_.conversion);
    if (r != VK_SUCCESS) return fail("vkCreateSamplerYcbcrConversion", r);

    const VkSamplerYcbcrConversionInfo conversionInfo = {
            .sType = VK_STRUCTURE_TYPE_SAMPLER_YCBCR_CONVERSION_INFO,
            .conversion = pipeline_.conversion,
    };
    const VkSamplerCreateInfo sampler = {
            .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
            .pNext = &conversionInfo,
            .magFilter = VK_FILTER_NEAREST,
            .minFilter = VK_FILTER_NEAREST,
            .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
            .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
            .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
            .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
            .maxLod = 0.0f,
            .borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK,
    };
    r = vkCreateSampler(device_, &sampler, nullptr, &pipeline_.sampler);
    if (r != VK_SUCCESS) return fail("vkCreateSampler", r);

    /* A sampler with a conversion is immutable in its set layout. */
    const VkDescriptorSetLayoutBinding bindings[] = {
            {.binding = 0,
             .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
             .descriptorCount = 1,
             .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT,
             .pImmutableSamplers = &pipeline_.sampler},
            {.binding = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
             .descriptorCount = 1,
             .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT},
    };
    const VkDescriptorSetLayoutCreateInfo setLayout = {
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
            .bindingCount = 2,
            .pBindings = bindings,
    };
    r = vkCreateDescriptorSetLayout(device_, &setLayout, nullptr, &pipeline_.setLayout);
    if (r != VK_SUCCESS) return fail("vkCreateDescriptorSetLayout", r);

    const VkPushConstantRange push = {.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT, .offset = 0, .size = 8};
    const VkPipelineLayoutCreateInfo layout = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
            .setLayoutCount = 1,
            .pSetLayouts = &pipeline_.setLayout,
            .pushConstantRangeCount = 1,
            .pPushConstantRanges = &push,
    };
    r = vkCreatePipelineLayout(device_, &layout, nullptr, &pipeline_.layout);
    if (r != VK_SUCCESS) return fail("vkCreatePipelineLayout", r);

    const VkComputePipelineCreateInfo pipeline = {
            .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
            .stage = {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                      .stage = VK_SHADER_STAGE_COMPUTE_BIT,
                      .module = shader_,
                      .pName = "main"},
            .layout = pipeline_.layout,
    };
    r = vkCreateComputePipelines(device_, VK_NULL_HANDLE, 1, &pipeline, nullptr, &pipeline_.pipeline);
    if (r != VK_SUCCESS) return fail("vkCreateComputePipelines", r);

    /* A combined image sampler with a conversion may take more than one descriptor: room for 3
     * planes in each of the sets the buffers of a stream take. */
    constexpr uint32_t kSets = 128;
    const VkDescriptorPoolSize sizes[] = {
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kSets * 3},
            {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, kSets},
    };
    const VkDescriptorPoolCreateInfo descriptors = {
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
            .flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT,
            .maxSets = kSets,
            .poolSizeCount = 2,
            .pPoolSizes = sizes,
    };
    r = vkCreateDescriptorPool(device_, &descriptors, nullptr, &pipeline_.descriptors);
    return r == VK_SUCCESS || fail("vkCreateDescriptorPool", r);
}

void Context::destroyPipeline() {
    if (pipeline_.descriptors) vkDestroyDescriptorPool(device_, pipeline_.descriptors, nullptr);
    if (pipeline_.pipeline) vkDestroyPipeline(device_, pipeline_.pipeline, nullptr);
    if (pipeline_.layout) vkDestroyPipelineLayout(device_, pipeline_.layout, nullptr);
    if (pipeline_.setLayout) vkDestroyDescriptorSetLayout(device_, pipeline_.setLayout, nullptr);
    if (pipeline_.sampler) vkDestroySampler(device_, pipeline_.sampler, nullptr);
    if (pipeline_.conversion) vkDestroySamplerYcbcrConversion(device_, pipeline_.conversion, nullptr);
    pipeline_ = Pipeline();
}

void Context::destroyImported(Imported *imp) {
    if (imp->set) vkFreeDescriptorSets(device_, pipeline_.descriptors, 1, &imp->set);
    if (imp->view) vkDestroyImageView(device_, imp->view, nullptr);
    if (imp->image) vkDestroyImage(device_, imp->image, nullptr);
    if (imp->memory) vkFreeMemory(device_, imp->memory, nullptr);
    *imp = Imported();
}

bool Context::ensureOutput(VkDeviceSize size) {
    if (size <= outSize_) return true;
    if (outMap_) vkUnmapMemory(device_, outMemory_);
    if (out_) vkDestroyBuffer(device_, out_, nullptr);
    if (outMemory_) vkFreeMemory(device_, outMemory_, nullptr);
    outMap_ = nullptr;
    out_ = VK_NULL_HANDLE;
    outMemory_ = VK_NULL_HANDLE;
    outSize_ = 0;

    const VkBufferCreateInfo buffer = {
            .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
            .size = size,
            .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
    };
    VkResult r = vkCreateBuffer(device_, &buffer, nullptr, &out_);
    if (r != VK_SUCCESS) return fail("vkCreateBuffer", r);
    VkMemoryRequirements needs;
    vkGetBufferMemoryRequirements(device_, out_, &needs);
    VkPhysicalDeviceMemoryProperties memory;
    vkGetPhysicalDeviceMemoryProperties(physical_, &memory);
    const VkMemoryPropertyFlags wanted = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    uint32_t type = UINT32_MAX;
    for (uint32_t i = 0; i < memory.memoryTypeCount && type == UINT32_MAX; i++) {
        if ((needs.memoryTypeBits & (1u << i)) && (memory.memoryTypes[i].propertyFlags & wanted) == wanted) type = i;
    }
    if (type == UINT32_MAX) return fail("no host-visible memory", VK_ERROR_OUT_OF_DEVICE_MEMORY);
    const VkMemoryAllocateInfo allocate = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
            .allocationSize = needs.size,
            .memoryTypeIndex = type,
    };
    r = vkAllocateMemory(device_, &allocate, nullptr, &outMemory_);
    if (r != VK_SUCCESS) return fail("vkAllocateMemory (readback)", r);
    r = vkBindBufferMemory(device_, out_, outMemory_, 0);
    if (r != VK_SUCCESS) return fail("vkBindBufferMemory", r);
    r = vkMapMemory(device_, outMemory_, 0, VK_WHOLE_SIZE, 0, &outMap_);
    if (r != VK_SUCCESS) return fail("vkMapMemory", r);
    outSize_ = size;
    return true;
}

/* The import as Chrome does it: properties, image of that format, dedicated allocation, bind, view. */
bool Context::import(AHardwareBuffer *buffer, Imported *out) {
    VkAndroidHardwareBufferFormatPropertiesANDROID format = {
            .sType = VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_FORMAT_PROPERTIES_ANDROID,
    };
    VkAndroidHardwareBufferPropertiesANDROID props = {
            .sType = VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_PROPERTIES_ANDROID,
            .pNext = &format,
    };
    VkResult r = getAhbProperties_(device_, buffer, &props);
    if (r != VK_SUCCESS) return fail("vkGetAndroidHardwareBufferPropertiesANDROID", r);
    if (firstImport_.empty()) describe(buffer, props, format);
    if (!(format.formatFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)) {
        return fail("the buffer's format cannot be sampled", VK_ERROR_FORMAT_NOT_SUPPORTED);
    }
    if (!ensurePipeline(format)) return false;

    AHardwareBuffer_Desc desc = {};
    AHardwareBuffer_describe(buffer, &desc);
    const VkExternalFormatANDROID external = {
            .sType = VK_STRUCTURE_TYPE_EXTERNAL_FORMAT_ANDROID,
            .externalFormat = format.format == VK_FORMAT_UNDEFINED ? format.externalFormat : 0,
    };
    const VkExternalMemoryImageCreateInfo memoryImage = {
            .sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO,
            .pNext = &external,
            .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID,
    };
    const VkImageCreateInfo image = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
            .pNext = &memoryImage,
            .imageType = VK_IMAGE_TYPE_2D,
            .format = format.format,
            .extent = {desc.width, desc.height, 1},
            .mipLevels = 1,
            .arrayLayers = 1,
            .samples = VK_SAMPLE_COUNT_1_BIT,
            .tiling = VK_IMAGE_TILING_OPTIMAL,
            .usage = VK_IMAGE_USAGE_SAMPLED_BIT,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
            .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    r = vkCreateImage(device_, &image, nullptr, &out->image);
    if (r != VK_SUCCESS) return fail("vkCreateImage", r);

    const VkImportAndroidHardwareBufferInfoANDROID importInfo = {
            .sType = VK_STRUCTURE_TYPE_IMPORT_ANDROID_HARDWARE_BUFFER_INFO_ANDROID,
            .buffer = buffer,
    };
    const VkMemoryDedicatedAllocateInfo dedicated = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO,
            .pNext = &importInfo,
            .image = out->image,
    };
    const VkMemoryAllocateInfo allocate = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
            .pNext = &dedicated,
            .allocationSize = props.allocationSize,
            .memoryTypeIndex = firstMemoryType(props.memoryTypeBits),
    };
    r = vkAllocateMemory(device_, &allocate, nullptr, &out->memory);
    if (r != VK_SUCCESS) return fail("vkAllocateMemory (AHardwareBuffer import)", r);
    r = vkBindImageMemory(device_, out->image, out->memory, 0);
    if (r != VK_SUCCESS) return fail("vkBindImageMemory", r);

    const VkSamplerYcbcrConversionInfo conversionInfo = {
            .sType = VK_STRUCTURE_TYPE_SAMPLER_YCBCR_CONVERSION_INFO,
            .conversion = pipeline_.conversion,
    };
    const VkImageViewCreateInfo view = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .pNext = &conversionInfo,
            .image = out->image,
            .viewType = VK_IMAGE_VIEW_TYPE_2D,
            .format = format.format,
            .components = {VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY,
                           VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY},
            .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
    r = vkCreateImageView(device_, &view, nullptr, &out->view);
    if (r != VK_SUCCESS) return fail("vkCreateImageView", r);

    const VkDescriptorSetAllocateInfo set = {
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
            .descriptorPool = pipeline_.descriptors,
            .descriptorSetCount = 1,
            .pSetLayouts = &pipeline_.setLayout,
    };
    r = vkAllocateDescriptorSets(device_, &set, &out->set);
    if (r != VK_SUCCESS) return fail("vkAllocateDescriptorSets", r);
    out->width = desc.width;
    out->height = desc.height;
    return true;
}

/* Samples every pixel of the image into the readback buffer. */
bool Context::sample(const Imported &imp) {
    const VkDeviceSize bytes = VkDeviceSize{imp.width} * imp.height * 4;
    if (!ensureOutput(bytes)) return false;

    const VkDescriptorImageInfo imageInfo = {
            .imageView = imp.view,
            .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
    };
    const VkDescriptorBufferInfo bufferInfo = {.buffer = out_, .offset = 0, .range = bytes};
    const VkWriteDescriptorSet writes[] = {
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
             .dstSet = imp.set,
             .dstBinding = 0,
             .descriptorCount = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
             .pImageInfo = &imageInfo},
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
             .dstSet = imp.set,
             .dstBinding = 1,
             .descriptorCount = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
             .pBufferInfo = &bufferInfo},
    };
    vkUpdateDescriptorSets(device_, 2, writes, 0, nullptr);

    const VkCommandBufferAllocateInfo allocate = {
            .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
            .commandPool = pool_,
            .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
            .commandBufferCount = 1,
    };
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkResult r = vkAllocateCommandBuffers(device_, &allocate, &cmd);
    if (r != VK_SUCCESS) return fail("vkAllocateCommandBuffers", r);
    const VkCommandBufferBeginInfo begin = {
            .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
            .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
    };
    vkBeginCommandBuffer(cmd, &begin);
    /* The buffer comes from outside (the decoder): acquired from the foreign queue family, from an
     * undefined layout, as Skia does with an AHardwareBuffer's image before each use. */
    const VkImageMemoryBarrier acquire = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .srcAccessMask = 0,
            .dstAccessMask = VK_ACCESS_SHADER_READ_BIT,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            .srcQueueFamilyIndex = hasForeignQueue_ ? VK_QUEUE_FAMILY_FOREIGN_EXT : VK_QUEUE_FAMILY_EXTERNAL,
            .dstQueueFamilyIndex = queueFamily_,
            .image = imp.image,
            .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0,
                         nullptr, 0, nullptr, 1, &acquire);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline_.pipeline);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline_.layout, 0, 1, &imp.set, 0, nullptr);
    const uint32_t size[2] = {imp.width, imp.height};
    vkCmdPushConstants(cmd, pipeline_.layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof size, size);
    vkCmdDispatch(cmd, (imp.width + kGroupSize - 1) / kGroupSize, (imp.height + kGroupSize - 1) / kGroupSize, 1);
    /* Given back to the foreign family, so the next acquire is a real one. */
    VkImageMemoryBarrier release = acquire;
    release.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
    release.dstAccessMask = 0;
    release.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    release.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    release.srcQueueFamilyIndex = queueFamily_;
    release.dstQueueFamilyIndex = acquire.srcQueueFamilyIndex;
    const VkBufferMemoryBarrier toHost = {
            .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_HOST_READ_BIT,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .buffer = out_,
            .offset = 0,
            .size = bytes,
    };
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                         VK_PIPELINE_STAGE_HOST_BIT | VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 1,
                         &toHost, 1, &release);
    vkEndCommandBuffer(cmd);

    const VkSubmitInfo submit = {
            .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
            .commandBufferCount = 1,
            .pCommandBuffers = &cmd,
    };
    r = vkQueueSubmit(queue_, 1, &submit, VK_NULL_HANDLE);
    if (r == VK_SUCCESS) r = vkQueueWaitIdle(queue_);
    vkFreeCommandBuffers(device_, pool_, 1, &cmd);
    return r == VK_SUCCESS || fail("vkQueueSubmit", r);
}

std::string Context::readI420Md5(AHardwareBuffer *buffer, const Crop &crop) {
    if (device_ == VK_NULL_HANDLE) return "-";
    const uint64_t id = [buffer] {
        uint64_t value = 0;
        AHardwareBuffer_getId(buffer, &value);
        return value;
    }();
    auto found = imported_.find(id);
    if (found == imported_.end()) {
        Imported imp;
        if (!import(buffer, &imp)) {
            destroyImported(&imp);
            return "-";
        }
        found = imported_.emplace(id, imp).first;
    }
    const Imported &imp = found->second;
    if (crop.left + crop.width > imp.width || crop.top + crop.height > imp.height || !sample(imp)) return "-";

    /* R = Cr, G = Y, B = Cb, A = 1: Y from every pixel, Cb and Cr from the even ones. */
    const uint8_t *rgba = static_cast<const uint8_t *>(outMap_);
    auto texel = [&](uint32_t x, uint32_t y) { return &rgba[(size_t{crop.top + y} * imp.width + crop.left + x) * 4]; };
    const uint32_t cw = (crop.width + 1) / 2, ch = (crop.height + 1) / 2;
    std::vector<uint8_t> i420(size_t{crop.width} * crop.height + 2 * size_t{cw} * ch);
    uint8_t *y = i420.data();
    uint8_t *u = y + size_t{crop.width} * crop.height;
    uint8_t *v = u + size_t{cw} * ch;
    for (uint32_t row = 0; row < crop.height; row++) {
        for (uint32_t x = 0; x < crop.width; x++) y[size_t{row} * crop.width + x] = texel(x, row)[1];
    }
    for (uint32_t row = 0; row < ch; row++) {
        for (uint32_t x = 0; x < cw; x++) {
            const uint8_t *t = texel(2 * x, 2 * row);
            u[size_t{row} * cw + x] = t[2];
            v[size_t{row} * cw + x] = t[0];
        }
    }
    uint8_t sum[MD5_DIGEST_LENGTH];
    MD5(i420.data(), i420.size(), sum);
    std::string text;
    for (uint8_t b : sum) {
        char digits[3];
        snprintf(digits, sizeof digits, "%02x", b);
        text += digits;
    }
    return text;
}

}  // namespace vkprobe
