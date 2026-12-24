#!/system/bin/sh
# The OpenGL ES version of the GPU apps draw on, for ro.opengles.version (init.pc.rc, post-fs, after pc-gpu-power.sh
# has chosen that GPU and before SurfaceFlinger and the framework start). The framework hands it to apps as
# reqGlEsVersion and Play uses it to pick what a PC can install. A fixed 3.2 for every PC made games on an Intel HD 4000
# (OpenGL ES 3.0) ask for 3.2, the driver refused the context, and My Talking Tom 2 stayed on its splash screen (#454).
#
# pc-gles-probe asks Mesa for an OpenGL ES context on the same GPU Mesa's EGL gives apps and prints its version,
# encoded (196608 for 3.0) and then as Mesa words it. The version goes to vendor.pc.opengles.version, which init.pc.rc
# copies to ro.opengles.version. Without an answer (no device, or the timeout: a GPU whose OpenGL runs on Vulkan
# through Zink can wait there for the allocator service), init.pc.rc keeps 3.2, the value every PC had before.

result=$(/system/bin/timeout 10 /vendor/bin/pc-gles-probe "$(getprop vendor.pc.gpu.render_node)" \
    "$(getprop drm.gpu.vendor_name)")
status=$?
echo "pc-opengles: pc-gles-probe exit $status: $result" > /dev/kmsg
[ $status = 0 ] || exit 0
version=${result%% *}
case $version in
'' | *[!0-9]*) ;;
*) setprop vendor.pc.opengles.version "$version" ;;
esac
exit 0
