# Waydroid container target for LineageOS 24.0 (Android 17) on x86_64.
# Keeps the PC desktop UI and both Linux subsystems (PcTerminal/pc-containerd/PcWayland and AVF)
# while producing separate raw ext4 system.img and vendor.img for waydroid init.

# PcLogin (HSUM) is optional in Waydroid so multi-window and full-UI modes can boot straight in.
WITH_PC_LOGIN ?= false
ifeq ($(WITH_PC_LOGIN),true)
$(call inherit-product, vendor/pc/ui/pc_login.mk)
endif

$(call inherit-product, $(SRC_TARGET_DIR)/product/core_64_bit.mk)
$(call inherit-product, $(SRC_TARGET_DIR)/product/full_base.mk)
$(call inherit-product, device/pc/pc_x86_64/waydroid_x86_64/device_waydroid.mk)
$(call inherit-product, vendor/pc/ui/pc_ui.mk)
$(call inherit-product, vendor/lineage/config/common_full_tablet_wifionly.mk)

PRODUCT_NAME := lineage_waydroid_x86_64
PRODUCT_DEVICE := waydroid_x86_64
PRODUCT_BRAND := LineageOS
PRODUCT_MODEL := Waydroid PC
PRODUCT_MANUFACTURER := Generic

# Default to VANILLA for Waydroid; opt in with WITH_MICROG=true or WITH_GMS=true.
WITH_MICROG ?= false
ifeq ($(WITH_MICROG),true)
ifneq ($(WITH_GMS),true)
$(call inherit-product-if-exists, vendor/partner_gms/products/gms.mk)
endif
endif

# Local-only additions for personal test builds; skipped when absent.
$(call inherit-product-if-exists, vendor/gbos-local/gbos_local.mk)
