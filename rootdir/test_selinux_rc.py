"""Rules the rc files and boot scripts keep for SELinux enforcing (sepolicy/vendor/pc_boot_script.te)."""
import re
import unittest
from pathlib import Path

DEVICE = Path(__file__).resolve().parent.parent
VENDOR_RC = [DEVICE / "rootdir/init.pc.rc", DEVICE / "rootdir/init.pc.tuning.rc", DEVICE / "usblock/pc-usb-lock.rc"]
PLATFORM_RC = DEVICE / "rootdir/pc-platform.rc"
SCRIPT_DIRS = [DEVICE / "rootdir", DEVICE / "usblock", DEVICE / "wifi"]


def labeled_vendor_scripts():
    contexts = (DEVICE / "sepolicy/vendor/file_contexts").read_text()
    return set(re.findall(r"^/\(vendor\|system/vendor\)/bin/([\w.\\-]+?\\\.sh) ", contexts, re.M))


def script_names():
    return {name.replace("\\", "") for name in labeled_vendor_scripts()}


def find_script(name):
    found = [path for path in DEVICE.rglob(name) if ".git" not in path.parts]
    if not found:
        raise AssertionError(f"{name} not found")
    return found[0]


class LabeledScriptsTest(unittest.TestCase):
    def test_labeled_scripts_are_run_directly(self):
        # init refuses a service run through /system/bin/sh in its own domain; the script's label gives the domain.
        for rc in VENDOR_RC + [PLATFORM_RC]:
            for name in script_names():
                self.assertNotIn(f"/system/bin/sh /vendor/bin/{name}", rc.read_text(), f"{rc.name}: {name}")

    def test_labeled_scripts_have_a_shebang(self):
        for name in script_names():
            self.assertTrue(find_script(name).read_text().startswith("#!"), name)


class VendorInitLimitsTest(unittest.TestCase):
    """vendor_init may neither set nor trigger on these platform properties."""

    def test_no_platform_properties_in_vendor_rc(self):
        for rc in VENDOR_RC:
            text = rc.read_text()
            for prop in ("setprop ro.crypto.", "setprop persist.sys.usb.config", "setprop sys.use_memfd",
                         "property:persist.adb.tls_server.enable", "property:ro.fw.mu.headless_system_user"):
                self.assertNotIn(prop, text, f"{rc.name}: {prop}")

    def test_no_proc_writes_in_vendor_rc(self):
        for rc in VENDOR_RC:
            for knob in ("nmi_watchdog", "sched_schedstats", "sched_autogroup_enabled", "max_map_count"):
                self.assertNotIn(knob, rc.read_text(), f"{rc.name}: {knob}")


class PlatformRcTest(unittest.TestCase):
    def test_crypto_decides_then_copies(self):
        block = PLATFORM_RC.read_text().split("\non fs\n", 1)[1].split("\n\n", 1)[0]
        self.assertLess(block.index("exec - root root -- /vendor/bin/pc-crypto.sh"),
                        block.index("setprop ro.crypto.state ${vendor.pc.crypto.state:-unsupported}"))
        self.assertIn("setprop ro.crypto.type ${vendor.pc.crypto.type:-none}", block)

    def test_every_bind_request_has_a_mount(self):
        rc = PLATFORM_RC.read_text()
        for folder in SCRIPT_DIRS:
            for script in folder.glob("*.sh"):
                for key in re.findall(r"setprop vendor\.pc\.bind\.(\w+) 1", script.read_text()):
                    block = rc.split(f"on property:vendor.pc.bind.{key}=1\n", 1)
                    self.assertEqual(len(block), 2, f"{script.name}: {key}")
                    self.assertIn(" bind", block[1].split("\n\n", 1)[0], key)

    def test_logcat_services_have_their_domain(self):
        rc = PLATFORM_RC.read_text()
        for service in ("pc_bootlog", "pc_medialog"):
            block = rc.split(f"service {service} /system/bin/logcat ", 1)[1].split("\n\n", 1)[0]
            self.assertIn("seclabel u:r:pc_logcat:s0", block)


if __name__ == "__main__":
    unittest.main()
