/*
 * vulkan.pc.so: the Vulkan HAL the loader finds through ro.hardware=pc. It asks the render nodes which
 * DRM kernel driver runs the GPU (every app may open /dev/dri/renderD*) and forwards to the matching
 * Mesa driver; with none, open() fails and apps fall back to OpenGL ES. On Intel (i915) the PCI device
 * id, which apps can read, gives the generation: anv from Gen9, hasvk for Gen7/8, nothing before.
 */
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#include <hardware/hardware.h>
#include <hardware/hwvulkan.h>
#include <log/log.h>
#include <xf86drm.h>

#include "driver_map.h"

#define DRM_I915_GETPARAM 0x06
#define I915_PARAM_CHIPSET_ID 4

#ifdef __LP64__
#define HW_DIR "/vendor/lib64/hw/"
#else
#define HW_DIR "/vendor/lib/hw/"
#endif

static const hwvulkan_module_t *real_module;

static int open_driver(const hw_module_t *module, const char *id, hw_device_t **device)
{
	(void)module;
	if (!real_module)
		return -ENODEV;
	return real_module->common.methods->open(&real_module->common, id, device);
}

static hw_module_methods_t dispatch_methods = { .open = open_driver };

__attribute__((visibility("default"))) hwvulkan_module_t HAL_MODULE_INFO_SYM = {
	.common = {
		.tag = HARDWARE_MODULE_TAG,
		.module_api_version = HWVULKAN_MODULE_API_VERSION_0_1,
		.hal_api_version = HARDWARE_HAL_API_VERSION,
		.id = HWVULKAN_HARDWARE_MODULE_ID,
		.name = "PC Vulkan dispatcher",
		.author = "LineageOS for PCs",
		.methods = &dispatch_methods,
	},
};

/* PCI device id from sysfs through libdrm, else from the i915 GETPARAM ioctl; 0 when unknown. */
static uint16_t read_pci_device_id(int fd)
{
	drmDevicePtr device;
	if (drmGetDevice2(fd, 0, &device) == 0) {
		uint16_t id = device->bustype == DRM_BUS_PCI ? device->deviceinfo.pci->device_id : 0;
		drmFreeDevice(&device);
		if (id)
			return id;
	}
	int chipset_id = 0;
	struct { int param; int *value; } getparam = { I915_PARAM_CHIPSET_ID, &chipset_id };
	if (drmCommandWriteRead(fd, DRM_I915_GETPARAM, &getparam, sizeof getparam))
		return 0;
	return (uint16_t)chipset_id;
}

/* The firmware showed its screen on this GPU (PCI boot_vga): on a laptop, the integrated one. */
static int is_boot_vga(int fd)
{
	struct stat st;
	if (fstat(fd, &st))
		return 0;
	char path[96];
	snprintf(path, sizeof path, "/sys/dev/char/%u:%u/device/boot_vga", major(st.st_rdev),
		 minor(st.st_rdev));
	FILE *file = fopen(path, "re");
	if (!file)
		return 0;
	int value = fgetc(file);
	fclose(file);
	return value == '1';
}

/*
 * With a boot VGA GPU, Vulkan runs on it or nowhere: Mesa's OpenGL ES and gralloc render on that GPU,
 * and Vulkan on another one could not use their buffers (a laptop with Intel and NVIDIA or AMD).
 * Without one, the first render node with a driver.
 */
static const char *find_driver(void)
{
	const char *first = NULL;
	for (int minor = 128; minor < 136; minor++) {
		char node[32];
		snprintf(node, sizeof node, "/dev/dri/renderD%d", minor);
		int fd = open(node, O_RDWR | O_CLOEXEC);
		if (fd < 0)
			continue;
		drmVersionPtr version = drmGetVersion(fd);
		const char *lib = version ? vulkan_driver_for(version->name, read_pci_device_id(fd)) : NULL;
		drmFreeVersion(version);
		int boot_vga = is_boot_vga(fd);
		close(fd);
		if (boot_vga)
			return lib;
		if (lib && !first)
			first = lib;
	}
	return first;
}

__attribute__((constructor)) static void load_driver(void)
{
	const char *lib = find_driver();
	if (!lib) {
		ALOGW("no GPU with a Vulkan driver");
		return;
	}
	char path[64];
	snprintf(path, sizeof path, HW_DIR "%s", lib);
	void *handle = dlopen(path, RTLD_NOW | RTLD_LOCAL);
	real_module = handle ? dlsym(handle, HAL_MODULE_INFO_SYM_AS_STR) : NULL;
	if (!real_module)
		ALOGE("cannot load %s: %s", path, dlerror());
}
