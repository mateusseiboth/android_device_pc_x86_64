/*
 * pc-gles-probe: prints the highest OpenGL ES version the GPU's Mesa driver runs, encoded as ro.opengles.version
 * wants it (major << 16 | minor), then the GPU and the driver's own strings:
 * "196608 /dev/dri/renderD128 OpenGL ES 3.0 Mesa 26.1.0-devel; Mesa Intel(R) HD Graphics 4000 (IVB GT2)".
 * pc-opengles.sh runs it at boot (init.pc.rc, post-fs) and init sets ro.opengles.version from it, before
 * SurfaceFlinger and the framework read it.
 *
 * Usage: pc-gles-probe RENDER_NODE VENDOR_NAME, the values of vendor.pc.gpu.render_node and drm.gpu.vendor_name
 * (pc-gpu-power.sh), either one empty.
 *
 * Mesa gives every OpenGL ES 2+ context the highest version the driver can do (compute_version_es2 in
 * src/mesa/main/version.c) and only refuses a context that asks for more (st_api_create_context): the GL_VERSION of a
 * 2.0 context is the maximum. A fixed 3.2 told games on an Intel HD 4000 (crocus, OpenGL ES 3.0) to ask for 3.2,
 * eglCreateContext refused it and My Talking Tom 2 waited on its splash screen for ever (#454).
 *
 * The GPU is the one Mesa's EGL gives apps (droid_open_device in src/egl/drivers/dri2/platform_android.c): the
 * render node of vendor.pc.gpu.render_node, else the first GPU of the DRM driver in drm.gpu.vendor_name, else the
 * first GPU whose driver loads, and llvmpipe when none does. Mesa's EGL is used straight on EGL_PLATFORM_DEVICE_EXT,
 * which needs no window and no gralloc: Android's platform asks gralloc for its buffers, and at post-fs the allocator
 * service is not running yet (a Vulkan probe hung on it, #378).
 *
 * Exit status: 0 with the version printed, 1 when no device gave a context.
 */
#include <dlfcn.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>

#define MESA_EGL "libEGL_mesa.so"
#define MAX_DEVICES 16

struct egl {
	PFNEGLQUERYDEVICESEXTPROC query_devices;
	PFNEGLQUERYDEVICESTRINGEXTPROC query_device_string;
	PFNEGLGETPLATFORMDISPLAYEXTPROC get_platform_display;
	PFNEGLINITIALIZEPROC initialize;
	PFNEGLTERMINATEPROC terminate;
	PFNEGLBINDAPIPROC bind_api;
	PFNEGLCREATECONTEXTPROC create_context;
	PFNEGLDESTROYCONTEXTPROC destroy_context;
	PFNEGLMAKECURRENTPROC make_current;
	PFNGLGETSTRINGPROC get_string;
};

struct devices {
	EGLDeviceEXT list[MAX_DEVICES];
	EGLint count;
};

/* Mesa's EGL from the vendor partition (/vendor/lib64/egl is on a vendor binary's search path), with every entry
 * point the probe calls. */
static int load_egl(struct egl *egl)
{
	void *lib = dlopen(MESA_EGL, RTLD_NOW | RTLD_LOCAL);
	if (!lib) {
		printf("cannot load %s: %s\n", MESA_EGL, dlerror());
		return 0;
	}
	PFNEGLGETPROCADDRESSPROC get_proc = (PFNEGLGETPROCADDRESSPROC)dlsym(lib, "eglGetProcAddress");
	if (!get_proc) {
		printf("%s has no eglGetProcAddress\n", MESA_EGL);
		return 0;
	}
	egl->query_devices = (PFNEGLQUERYDEVICESEXTPROC)get_proc("eglQueryDevicesEXT");
	egl->query_device_string = (PFNEGLQUERYDEVICESTRINGEXTPROC)get_proc("eglQueryDeviceStringEXT");
	egl->get_platform_display = (PFNEGLGETPLATFORMDISPLAYEXTPROC)get_proc("eglGetPlatformDisplayEXT");
	egl->initialize = (PFNEGLINITIALIZEPROC)get_proc("eglInitialize");
	egl->terminate = (PFNEGLTERMINATEPROC)get_proc("eglTerminate");
	egl->bind_api = (PFNEGLBINDAPIPROC)get_proc("eglBindAPI");
	egl->create_context = (PFNEGLCREATECONTEXTPROC)get_proc("eglCreateContext");
	egl->destroy_context = (PFNEGLDESTROYCONTEXTPROC)get_proc("eglDestroyContext");
	egl->make_current = (PFNEGLMAKECURRENTPROC)get_proc("eglMakeCurrent");
	/* Mesa returns core GL functions too (EGL_KHR_get_all_proc_addresses). */
	egl->get_string = (PFNGLGETSTRINGPROC)get_proc("glGetString");
	if (egl->query_devices && egl->query_device_string && egl->get_platform_display && egl->initialize &&
	    egl->terminate && egl->bind_api && egl->create_context && egl->destroy_context && egl->make_current &&
	    egl->get_string)
		return 1;
	printf("%s lacks an entry point the probe calls\n", MESA_EGL);
	return 0;
}

/* The render node of a device, "" for Mesa's software device (llvmpipe). */
static const char *render_node_of(const struct egl *egl, EGLDeviceEXT device)
{
	const char *node = egl->query_device_string(device, EGL_DRM_RENDER_NODE_FILE_EXT);
	return node ? node : "";
}

/* Whether the kernel driver of a render node is the one pc-gpu-power.sh names in drm.gpu.vendor_name (i915, amdgpu,
 * nouveau): the last part of its device's driver link. */
static int is_kernel_driver(const char *node, const char *driver)
{
	char link[PATH_MAX], target[PATH_MAX];
	const char *name = strrchr(node, '/');
	snprintf(link, sizeof link, "/sys/class/drm/%s/device/driver", name ? name + 1 : node);
	ssize_t n = readlink(link, target, sizeof target - 1);
	if (n <= 0)
		return 0;
	target[n] = 0;
	const char *base = strrchr(target, '/');
	return !strcmp(base ? base + 1 : target, driver);
}

/* "OpenGL ES 3.0 Mesa ..." as major << 16 | minor, 0 when it is not an OpenGL ES 2.0 or newer version. */
static long parse_version(const char *version)
{
	int major, minor;
	if (!version || sscanf(version, "OpenGL ES %d.%d", &major, &minor) != 2 || major < 2 || minor < 0)
		return 0;
	return (long)major << 16 | minor;
}

/* Prints the version of an OpenGL ES 2 context on the device and returns 1, or returns 0 when it gives none. */
static int print_device_version(const struct egl *egl, EGLDeviceEXT device)
{
	static const EGLint attribs[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
	EGLDisplay display = egl->get_platform_display(EGL_PLATFORM_DEVICE_EXT, device, NULL);
	if (display == EGL_NO_DISPLAY || !egl->initialize(display, NULL, NULL))
		return 0;
	int printed = 0;
	EGLContext context = EGL_NO_CONTEXT;
	if (egl->bind_api(EGL_OPENGL_ES_API))
		context = egl->create_context(display, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, attribs);
	if (context != EGL_NO_CONTEXT && egl->make_current(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context)) {
		const char *version = (const char *)egl->get_string(GL_VERSION);
		const char *renderer = (const char *)egl->get_string(GL_RENDERER);
		long encoded = parse_version(version);
		if (encoded) {
			const char *node = render_node_of(egl, device);
			printf("%ld %s %s; %s\n", encoded, node[0] ? node : "software", version, renderer ? renderer : "");
			printed = 1;
		}
		egl->make_current(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
	}
	if (context != EGL_NO_CONTEXT)
		egl->destroy_context(display, context);
	egl->terminate(display);
	return printed;
}

/* The GPU of vendor.pc.gpu.render_node. */
static int print_node_version(const struct egl *egl, const struct devices *d, const char *node)
{
	if (!node[0])
		return 0;
	for (EGLint i = 0; i < d->count; i++)
		if (!strcmp(render_node_of(egl, d->list[i]), node))
			return print_device_version(egl, d->list[i]);
	return 0;
}

/* The first GPU of the driver in drm.gpu.vendor_name, and no other: Mesa does not fall back to another GPU then. */
static int print_vendor_version(const struct egl *egl, const struct devices *d, const char *vendor)
{
	for (EGLint i = 0; i < d->count; i++) {
		const char *node = render_node_of(egl, d->list[i]);
		if (node[0] && is_kernel_driver(node, vendor))
			return print_device_version(egl, d->list[i]);
	}
	return 0;
}

/* The first GPU whose driver loads. */
static int print_any_gpu_version(const struct egl *egl, const struct devices *d)
{
	for (EGLint i = 0; i < d->count; i++)
		if (render_node_of(egl, d->list[i])[0] && print_device_version(egl, d->list[i]))
			return 1;
	return 0;
}

/* llvmpipe, which Mesa falls back to when no GPU gives a context. */
static int print_software_version(const struct egl *egl, const struct devices *d)
{
	for (EGLint i = 0; i < d->count; i++)
		if (!render_node_of(egl, d->list[i])[0])
			return print_device_version(egl, d->list[i]);
	return 0;
}

static int print_gpu_version(const struct egl *egl, const struct devices *d, const char *node, const char *vendor)
{
	if (print_node_version(egl, d, node))
		return 1;
	if (vendor[0])
		return print_vendor_version(egl, d, vendor);
	return print_any_gpu_version(egl, d);
}

int main(int argc, char **argv)
{
	const char *node = argc > 1 ? argv[1] : "";
	const char *vendor = argc > 2 ? argv[2] : "";
	/* Nothing to keep from compiling the driver's internal shaders, and no cache folder at this point. */
	setenv("MESA_SHADER_CACHE_DISABLE", "true", 1);

	struct egl egl;
	struct devices d = { .count = 0 };
	if (!load_egl(&egl))
		return 1;
	if (!egl.query_devices(MAX_DEVICES, d.list, &d.count)) {
		puts("Mesa's EGL lists no devices");
		return 1;
	}
	if (print_gpu_version(&egl, &d, node, vendor) || print_software_version(&egl, &d))
		return 0;
	puts("no device gave an OpenGL ES context");
	return 1;
}
