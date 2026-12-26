# Waydroid container product rules, sharing this repo's desktop apps, Mesa3D, VA-API,
# and both Linux subsystems (PcTerminal/pc-containerd/PcWayland and AVF) while dropping
# bare-metal kernel modules, linux-firmware, and hardware-specific daemons.

PRODUCT_CHARACTERISTICS := desktop
PRODUCT_USE_DYNAMIC_PARTITION_SIZE := true

PRODUCT_SOURCE_ROOT_DIRS += \
    -device/google_car \
    -device/qcom \
    -hardware/broadcom \
    -hardware/knowles \
    -hardware/nxp \
    -hardware/qcom \
    -hardware/qcom-caf \
    -hardware/samsung \
    -hardware/synaptics \
    -hardware/telink \
    -hardware/ti \
    -kernel/pc \
    -vendor/codeaurora \
    -vendor/qcom

# Graphics: Mesa GLES/Vulkan, minigbm_gbm_mesa gralloc, and Waydroid's Wayland HWC.
PRODUCT_PACKAGES += \
    libEGL_mesa \
    libGLESv1_CM_mesa \
    libGLESv2_mesa \
    libgallium_dri \
    libgbm_mesa \
    dri_gbm \
    libgbm_mesa_wrapper \
    vulkan.radeon \
    vulkan.intel \
    vulkan.intel_hasvk \
    vulkan.nouveau \
    vulkan.virtio \
    iHD_drv_video \
    i965_drv_video \
    vainfo \
    pc_radeonsi_drv_video \
    pc_r600_drv_video \
    pc_nouveau_drv_video \
    pc_virtio_gpu_drv_video \
    amdgpu.ids \
    android.hardware.graphics.allocator-service.minigbm_gbm_mesa \
    mapper.minigbm_gbm_mesa \
    hwcomposer.waydroid \
    vendor.waydroid.task@1.0-service \
    waydroid-init \
    waydroid-preinit

PRODUCT_VENDOR_PROPERTIES += \
    ro.hardware.egl=mesa \
    ro.hardware.hwcomposer=waydroid \
    ro.hardware.gralloc=minigbm_gbm_mesa \
    ro.opengles.version=196610 \
    sys.use_memfd=true \
    persist.waydroid.multi_windows=true

# Software rendering fallback (llvmpipe) needs execmem.
PRODUCT_REQUIRES_INSECURE_EXECMEM_FOR_SWIFTSHADER := true

# Media codecs: AIDL Codec2 + VA-API service from this repo.
PRODUCT_VENDOR_PROPERTIES += \
    media.c2.hal.selection=aidl \
    debug.stagefright.c2inputsurface=-1
PRODUCT_PACKAGES += android.hardware.media.c2-service.pc
PRODUCT_COPY_FILES += \
    device/pc/pc_x86_64/seccomp_policy/mediaswcodec.policy:$(TARGET_COPY_OUT_VENDOR)/etc/seccomp_policy/mediaswcodec.policy

# Dalvik heap sizing for desktop/container workloads.
PRODUCT_VENDOR_PROPERTIES += \
    dalvik.vm.heapstartsize=16m \
    dalvik.vm.heapgrowthlimit=384m \
    dalvik.vm.heapsize=512m \
    dalvik.vm.heaptargetutilization=0.75 \
    dalvik.vm.heapminfree=2m \
    dalvik.vm.heapmaxfree=16m

# Waydroid init, fstab, and binderfs defaults (Waydroid 1.4+: /dev/binder, /dev/vndbinder, /dev/hwbinder).
PRODUCT_COPY_FILES += \
    device/pc/pc_x86_64/waydroid_x86_64/init.waydroid.rc:$(TARGET_COPY_OUT_VENDOR)/etc/init/hw/init.waydroid.rc \
    device/pc/pc_x86_64/waydroid_x86_64/fstab.waydroid:$(TARGET_COPY_OUT_VENDOR)/etc/fstab.waydroid \
    device/pc/pc_x86_64/rootdir/excluded-input-devices.xml:$(TARGET_COPY_OUT_VENDOR)/etc/excluded-input-devices.xml

# Guard bare-metal PC init scripts when running inside a Waydroid container.
PRODUCT_VENDOR_PROPERTIES += \
    ro.waydroid.container=1

# Core desktop & freeform window features.
PRODUCT_COPY_FILES += \
    frameworks/native/data/etc/pc_core_hardware.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/pc_core_hardware.xml \
    frameworks/native/data/etc/android.hardware.touchscreen.multitouch.jazzhand.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.touchscreen.multitouch.jazzhand.xml \
    frameworks/native/data/etc/android.hardware.ethernet.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.ethernet.xml \
    frameworks/native/data/etc/android.hardware.usb.host.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.usb.host.xml \
    frameworks/native/data/etc/android.software.freeform_window_management.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.freeform_window_management.xml

# Vulkan features.
PRODUCT_COPY_FILES += \
    frameworks/native/data/etc/android.hardware.vulkan.level-1.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.vulkan.level.xml \
    frameworks/native/data/etc/android.hardware.vulkan.version-1_3.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.vulkan.version.xml \
    frameworks/native/data/etc/android.software.opengles.deqp.level-latest.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.opengles.deqp.level.xml

# Base HALs.
PRODUCT_PACKAGES += \
    hwservicemanager \
    vndservicemanager \
    android.hidl.allocator@1.0-service \
    sh_vendor \
    toybox_vendor \
    com.android.hardware.gatekeeper.nonsecure \
    android.hardware.security.keymint-service \
    com.android.hardware.authsecret \
    android.hardware.health-service.pc \
    android.hardware.health.storage-service.default \
    com.android.hardware.thermal \
    android.hardware.drm-service-lazy.clearkey \
    android.hardware.power-service.pc \
    com.android.hardware.audio \
    android.hardware.audio.parameter_parser.example_service \
    pc-mixer

# X11 bundle for Linux containers (PcTerminal / pc-containerd mounts it at /run/pc-x11).
PC_X11_BUNDLE ?= out/pc-x11
PC_X11_FILES := $(shell cd $(PC_X11_BUNDLE) 2>/dev/null && find . -type f -printf '%P\n' | grep -v '[: ]')
PRODUCT_COPY_FILES += \
    $(foreach f,$(PC_X11_FILES),$(PC_X11_BUNDLE)/$(f):$(TARGET_COPY_OUT_SYSTEM_EXT)/pc-x11/$(f))

# Linux subsystem 1: AVF (com.android.virt with crosvm, virtmgr and VmTerminalApp) on KVM.
$(call inherit-product, packages/modules/Virtualization/build/apex/product_packages.mk)
PRODUCT_AVF_REMOTE_ATTESTATION_DISABLED := true
PRODUCT_PACKAGES += \
    pc-hypervisor.sh \
    pc-terminal-default-permissions.xml

# Linux subsystem 2: distrobox-like containers (PcTerminal + pc-containerd + PcWayland).
PRODUCT_PACKAGES += \
    PcTerminal \
    pc-containerd \
    PcWayland

# Desktop apps kept in Waydroid builds.
PRODUCT_PACKAGES += \
    PcClipboard \
    PcTaskManager \
    PcDiagnostics \
    PcKeyMapper \
    PcTextEditor \
    PcViewer \
    PcFiles \
    PcAdBlock \
    PcRoot \
    PcNetwork

# Audio policy configs.
$(call soong_config_set_bool,frameworks_av,use_aosp_audio_effects_config,true)
$(call soong_config_set_bool,frameworks_av,use_aosp_audio_policy_volumes,true)
$(call soong_config_set_bool,frameworks_av,use_aosp_default_volume_tables,true)
$(call soong_config_set_bool,frameworks_av,use_aosp_r_submix_audio_policy_configuration,true)
$(call soong_config_set_bool,frameworks_av,use_aosp_surround_sound_configuration_5_0,true)
PRODUCT_PACKAGES += \
    aosp_audio_effects.xml \
    aosp_audio_policy_volumes.xml \
    aosp_default_volume_tables.xml \
    aosp_r_submix_audio_policy_configuration.xml \
    aosp_surround_sound_configuration_5_0.xml
$(call inherit-product, hardware/interfaces/audio/aidl/default/audio_effects.mk)
PRODUCT_COPY_FILES += \
    device/pc/pc_x86_64/audio/audio_policy_configuration.xml:$(TARGET_COPY_OUT_VENDOR)/etc/audio_policy_configuration.xml \
    device/pc/pc_x86_64/audio/primary_audio_policy_configuration.xml:$(TARGET_COPY_OUT_VENDOR)/etc/primary_audio_policy_configuration.xml \
    device/pc/pc_x86_64/audio/usb_audio_policy_configuration.xml:$(TARGET_COPY_OUT_VENDOR)/etc/usb_audio_policy_configuration.xml

# ARM translation hooks: kept compatible with both vendor/pc-ndk-local and runtime waydroid_extras.
$(call inherit-product-if-exists, vendor/pc-ndk-local/ndk_translation.mk)
ifneq ($(wildcard vendor/pc-ndk-local/ndk_translation.mk),)
PRODUCT_COPY_FILES += \
    device/pc/pc_x86_64/rootdir/pc-arm-cpuinfo.sh:$(TARGET_COPY_OUT_SYSTEM_EXT)/bin/pc-arm-cpuinfo.sh \
    device/pc/pc_x86_64/rootdir/pc-arm-cpuinfo.rc:$(TARGET_COPY_OUT_SYSTEM_EXT)/etc/init/pc-arm-cpuinfo.rc
endif
