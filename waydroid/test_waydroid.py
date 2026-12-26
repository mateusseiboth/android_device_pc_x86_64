"""Tests for the Waydroid container target configuration in this repo.

The full Android build cannot run here, so these validate the makefiles,
manifest XML, VINTF manifests, init.waydroid.rc, SELinux policy, and apply.sh.
"""

import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
WAYDROID = Path(__file__).resolve().parent


def read(path):
    return path.read_text()


class AndroidProductsTest(unittest.TestCase):
    def test_registers_waydroid_lunch_target(self):
        text = read(ROOT / "AndroidProducts.mk")
        self.assertIn("$(LOCAL_DIR)/lineage_waydroid_x86_64.mk", text)
        self.assertIn("lineage_waydroid_x86_64-userdebug", text)


class BoardConfigWaydroidTest(unittest.TestCase):
    def setUp(self):
        self.text = read(WAYDROID / "BoardConfigWaydroid.mk")

    def test_separate_raw_ext4_system_and_vendor(self):
        self.assertIn("TARGET_COPY_OUT_VENDOR := vendor", self.text)
        self.assertIn("BOARD_SYSTEMIMAGE_FILE_SYSTEM_TYPE := ext4", self.text)
        self.assertIn("BOARD_VENDORIMAGE_FILE_SYSTEM_TYPE := ext4", self.text)
        self.assertIn("TARGET_USERIMAGES_SPARSE_EXT_DISABLED := true", self.text)

    def test_no_kernel_modules_or_ignore_neverallows(self):
        self.assertIn("BOARD_VENDOR_KERNEL_MODULES :=", self.text)
        self.assertNotIn("SELINUX_IGNORE_NEVERALLOWS := true", self.text)

    def test_mesa_and_vaapi_enabled(self):
        self.assertIn("BOARD_BUILD_AOSPEXT_MESA3D := true", self.text)
        self.assertIn("BOARD_MESA3D_GALLIUM_VA := enabled", self.text)


class DeviceWaydroidTest(unittest.TestCase):
    def setUp(self):
        self.text = read(WAYDROID / "device_waydroid.mk")

    def test_keeps_both_linux_subsystems(self):
        for pkg in ("PcTerminal", "pc-containerd", "PcWayland", "pc-hypervisor.sh"):
            self.assertIn(pkg, self.text)
        self.assertIn("packages/modules/Virtualization/build/apex/product_packages.mk", self.text)

    def test_uses_waydroid_hwc_and_minigbm_gbm_mesa(self):
        self.assertIn("hwcomposer.waydroid", self.text)
        self.assertIn("android.hardware.graphics.allocator-service.minigbm_gbm_mesa", self.text)
        self.assertIn("mapper.minigbm_gbm_mesa", self.text)
        self.assertIn("ro.hardware.hwcomposer=waydroid", self.text)

    def test_preserves_arm_translation_hooks(self):
        self.assertIn("vendor/pc-ndk-local/ndk_translation.mk", self.text)
        self.assertIn("pc-arm-cpuinfo.sh", self.text)

    def test_strips_firmware_copy(self):
        self.assertNotIn("PC_FIRMWARE_DIR", self.text)


class ProductWaydroidTest(unittest.TestCase):
    def setUp(self):
        self.text = read(ROOT / "lineage_waydroid_x86_64.mk")

    def test_defaults_to_vanilla_and_optional_pc_login(self):
        self.assertIn("WITH_MICROG ?= false", self.text)
        self.assertIn("WITH_PC_LOGIN ?= false", self.text)
        self.assertIn("PRODUCT_NAME := lineage_waydroid_x86_64", self.text)


class ManifestWaydroidTest(unittest.TestCase):
    def test_local_manifest_waydroid_is_valid_xml(self):
        root = ET.parse(ROOT / "local_manifest_waydroid.xml").getroot()
        paths = {p.get("path") for p in root.findall("project")}
        for path in ("hardware/waydroid", "vendor/extra", "vendor/extra/init"):
            self.assertIn(path, paths)

    def test_vintf_manifests_are_valid_xml(self):
        for name in ("manifest_waydroid.xml", "framework_compatibility_matrix_waydroid.xml"):
            root = ET.parse(WAYDROID / name).getroot()
            hals = {h.findtext("name") for h in root.findall("hal")}
            for hal in (
                "vendor.waydroid.display",
                "vendor.waydroid.task",
                "vendor.waydroid.window",
                "vendor.waydroid.clipboard",
            ):
                self.assertIn(hal, hals)


class InitAndSepolicyTest(unittest.TestCase):
    def test_init_waydroid_rc_has_standard_sections(self):
        text = read(WAYDROID / "init.waydroid.rc")
        for needle in (
            "on early-init",
            "on fs",
            "on post-fs",
            "exec_start pc-hypervisor",
            "persist.waydroid.multi_windows=true",
        ):
            self.assertIn(needle, text)

    def test_sepolicy_labels_binder_nodes_and_hal(self):
        fc = read(WAYDROID / "sepolicy/vendor/file_contexts")
        for node in ("/dev/binder", "/dev/vndbinder", "/dev/hwbinder", "hwcomposer\\.waydroid\\.so"):
            self.assertIn(node, fc)


class ApplyScriptTest(unittest.TestCase):
    def test_apply_sh_supports_waydroid_flag(self):
        text = read(ROOT / "patches/apply.sh")
        self.assertIn("--waydroid", text)
        self.assertIn("waydroid|waydroid/*", text)


if __name__ == "__main__":
    unittest.main()
