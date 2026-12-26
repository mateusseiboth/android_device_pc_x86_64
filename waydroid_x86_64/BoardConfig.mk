# Waydroid container target (lineage_waydroid_x86_64):
# separate raw ext4 system.img and vendor.img, no kernel modules or linux-firmware,
# and Waydroid's Wayland HWC alongside this repo's Mesa3D (aospext) and minigbm_gbm_mesa.

TARGET_CPU_ABI := x86_64
TARGET_ARCH := x86_64
TARGET_ARCH_VARIANT := x86_64
TARGET_2ND_CPU_ABI := x86
TARGET_2ND_ARCH := x86
TARGET_2ND_ARCH_VARIANT := x86_64

TARGET_BOARD_PLATFORM := waydroid
TARGET_NO_BOOTLOADER := true
TARGET_NO_KERNEL := true
TARGET_NO_RECOVERY := true

# Standard Waydroid image layout (/var/lib/waydroid/images/): separate raw ext4 system.img and vendor.img.
TARGET_COPY_OUT_VENDOR := vendor
TARGET_COPY_OUT_PRODUCT := system/product
TARGET_COPY_OUT_SYSTEM_EXT := system/system_ext
TARGET_USERIMAGES_USE_EXT4 := true
TARGET_USERIMAGES_SPARSE_EXT_DISABLED := true
BOARD_SYSTEMIMAGE_FILE_SYSTEM_TYPE := ext4
BOARD_VENDORIMAGE_FILE_SYSTEM_TYPE := ext4
BOARD_SYSTEMIMAGE_PARTITION_RESERVED_SIZE := 67108864
BOARD_USES_METADATA_PARTITION := true
BOARD_FLASH_BLOCK_SIZE := 512

# Waydroid mounts its own root extras for runtime overlays (waydroid_extras, bind mounts).
BOARD_ROOT_EXTRA_FOLDERS := odm_extra vendor_extra mnt_extra run var tmp

# Waydroid container runs on the host kernel: do not bundle kernel modules or linux-firmware.
BOARD_VENDOR_KERNEL_MODULES :=
PC_KERNEL_OUT :=

# VINTF manifests: base PC manifest plus Waydroid display/window/task/clipboard HALs.
DEVICE_MANIFEST_FILE := \
    device/pc/pc_x86_64/manifest.xml \
    device/pc/pc_x86_64/waydroid_x86_64/manifest_waydroid.xml
DEVICE_FRAMEWORK_COMPATIBILITY_MATRIX_FILE := \
    device/pc/pc_x86_64/framework_compatibility_matrix.xml \
    device/pc/pc_x86_64/waydroid_x86_64/framework_compatibility_matrix_waydroid.xml

# Graphics: Mesa built from external/mesa3d by GloDroid's aospext (shared with lineage_pc_x86_64).
BOARD_BUILD_AOSPEXT_MESA3D := true
BOARD_MESA3D_SRC_DIR := external/mesa3d
BOARD_MESA3D_GALLIUM_DRIVERS := radeonsi r600 iris crocus nouveau virgl svga llvmpipe softpipe zink
BOARD_MESA3D_LLVM_STATIC_LIBRARY := libLLVM16_swiftshader
BOARD_MESA3D_LLVM_VERSION := 16.0.0
BOARD_MESA3D_VULKAN_DRIVERS := amd intel intel_hasvk nouveau virtio
BOARD_MESA3D_BUILD_LIBGBM := true
BOARD_MESA3D_AMD_USE_LLVM := false
BOARD_MESA3D_GALLIUM_VA := enabled
BOARD_MESA3D_VIDEO_CODECS := all
BOARD_LIBVA_DIR := external/libva
BOARD_MESA3D_MESON_ARGS := \
    -Dandroid-strict=false \
    -Damd-use-llvm=false \
    -Dmesa-clc=system \
    -Dprecomp-compiler=system \
    -Dintel-rt=disabled \
    -Dallow-kcmp=enabled

# SELinux: enforcing-clean policies (no SELINUX_IGNORE_NEVERALLOWS).
BOARD_VENDOR_SEPOLICY_DIRS += \
    device/pc/pc_x86_64/sepolicy/vendor \
    device/pc/pc_x86_64/codec2/service/sepolicy \
    device/pc/pc_x86_64/waydroid_x86_64/sepolicy/vendor
SYSTEM_EXT_PUBLIC_SEPOLICY_DIRS += device/pc/pc_x86_64/sepolicy/public
SYSTEM_EXT_PRIVATE_SEPOLICY_DIRS += \
    device/pc/pc_x86_64/sepolicy/private \
    device/pc/pc_x86_64/waydroid_x86_64/sepolicy/private \
    packages/apps/PcTerminal/containerd/sepolicy/private \
    packages/apps/PcDisks/daemon/sepolicy/private \
    packages/apps/PcFiles/daemon/sepolicy/private \
    packages/apps/PcAdBlock/daemon/sepolicy/private \
    packages/apps/PcRoot/daemon/sepolicy/private \
    packages/apps/PcNetwork/sepolicy/private

TARGET_FS_CONFIG_GEN += device/pc/pc_x86_64/config.fs

# Wi-Fi interface config for Waydroid's virtual bridge/wireless stack.
WPA_SUPPLICANT_VERSION := VER_0_8_X
BOARD_WPA_SUPPLICANT_DRIVER := NL80211
BOARD_HOSTAPD_DRIVER := NL80211
