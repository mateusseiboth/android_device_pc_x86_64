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


class EspeakSeedTest(unittest.TestCase):
    """eSpeak NG's voice data copy runs in its own domain (sepolicy/private/pc_espeak_seed.te)."""

    A11Y = DEVICE / "a11y"

    def test_rc_runs_the_labeled_script_directly(self):
        rc = (self.A11Y / "pc-espeak-voices.rc").read_text()
        self.assertIn("exec_background - root root -- /system_ext/bin/pc-espeak-voices.sh\n", rc)
        self.assertNotIn("/system/bin/sh", rc)
        self.assertIn("mkdir /dev/pc-espeak-voices 0700 root root", rc)
        contexts = (DEVICE / "sepolicy/private/file_contexts").read_text()
        self.assertIn("/(system_ext|system/system_ext)/bin/pc-espeak-voices\\.sh u:object_r:pc_espeak_seed_exec:s0", contexts)
        self.assertIn("/dev/pc-espeak-voices(/.*)? u:object_r:pc_espeak_seed_lock_file:s0", contexts)

    def test_installed_in_system_ext(self):
        mk = (self.A11Y / "a11y.mk").read_text()
        self.assertIn("a11y/pc-espeak-voices.sh:$(TARGET_COPY_OUT_SYSTEM_EXT)/bin/pc-espeak-voices.sh", mk)

    def test_owner_given_last(self):
        # The domain has chown and dac_override but no fowner: mode and label while the files are still root's.
        script = (self.A11Y / "pc-espeak-voices.sh").read_text()
        self.assertTrue(script.startswith("#!/system/bin/sh\n"))
        body = script.split("giveToApp() {", 1)[1].split("\n}\n", 1)[0]
        self.assertLess(body.index("chmod 700"), body.index("chcon -R"))
        self.assertLess(body.index("chcon -R"), body.index("chown -R"))
        self.assertNotIn('rm -rf "$LOCKS"\n', script)


if __name__ == "__main__":
    unittest.main()


def firmware_paths():
    """Every path under /vendor/firmware a firmware script's vendor half asks init to bind."""
    root = DEVICE / "rootdir"

    def table(script):
        text = (root / script).read_text()
        return [line.split() for line in text.split("TABLE='", 1)[1].split("'", 1)[0].splitlines() if line.strip()]

    paths = {row[1] for row in table("pc-bt-firmware.sh")}
    paths |= {"silead/" + name for name in re.findall(r"^\s*NAME=(\S+)$", (root / "pc-touch-firmware.sh").read_text(), re.M)}
    paths |= {"intel/" + row[1] for row in table("pc-ish-firmware.sh")}
    paths |= {"xone_dongle_%s.bin" % row[0] for row in table("pc-xone-firmware.sh")}
    return paths | {"b43", "facetimehd"}


class FirmwareTest(unittest.TestCase):
    """The firmware scripts' two halves (sepolicy/vendor/pc_firmware.te, private/pc_firmware_download.te)."""

    def test_every_firmware_bind_has_a_mount(self):
        rc = PLATFORM_RC.read_text()
        for path in firmware_paths():
            key = re.sub("[^a-z0-9]", "_", path.lower())
            block = rc.split(f"on property:vendor.pc.bind.fw_{key}=1\n", 1)
            self.assertEqual(len(block), 2, path)
            self.assertIn(f" /vendor/firmware/{path} bind", block[1].split("\n\n", 1)[0])

    def test_downloads_run_from_system_ext(self):
        rc = PLATFORM_RC.read_text()
        contexts = (DEVICE / "sepolicy/private/file_contexts").read_text()
        for kind in ("bt", "touch", "ish", "b43", "xone", "facetimehd"):
            self.assertIn(f" /system_ext/bin/pc-{kind}-firmware.sh", rc)
            self.assertRegex(contexts, r"pc-\(bt\|touch\|ish\|b43\|xone\|facetimehd\)-firmware")

    def test_no_download_tool_in_a_vendor_path(self):
        # The download half may not run vendor programs, and no half may use /data/local/tmp.
        for script in ("pc-bt-firmware.sh", "pc-touch-firmware.sh", "pc-ish-firmware.sh", "pc-b43-firmware.sh",
                       "pc-xone-firmware.sh", "pc-facetimehd-firmware.sh"):
            text = (DEVICE / "rootdir" / script).read_text()
            self.assertNotIn("/vendor/bin/pc-", text, script)
            self.assertNotIn("/data/local/tmp/", text.split("\n", 1)[1].replace("# sh's here-documents go to $TMPDIR, by default /data/local/tmp", ""), script)
            self.assertNotIn("mount -o bind", text, script)
