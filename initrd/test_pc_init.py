import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
CC = shutil.which("cc")


@unittest.skipUnless(CC, "needs cc")
class PcInitTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = Path(tempfile.mkdtemp())
        cls.exe = cls.tmp / "pc-init"
        subprocess.run([CC, "-O2", "-Wall", "-Wextra", "-Werror", "-o", str(cls.exe), str(HERE / "pc_init.c")],
                       check=True)

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.tmp)

    def run_exe(self, *args):
        return subprocess.run([str(self.exe), *args], capture_output=True, text=True, check=True).stdout

    def parse(self, cmdline):
        return dict(line.split("=", 1) for line in self.run_exe("--cmdline", cmdline).splitlines())

    def install(self, *paths):
        root = Path(tempfile.mkdtemp(dir=self.tmp))
        for p in paths:
            target = root / p
            if p.endswith("/"):
                target.mkdir(parents=True)
            else:
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(b"x")
        return root

    def plan(self, root, cmdline=""):
        out = subprocess.run([str(self.exe), "--plan", str(root), cmdline], capture_output=True, text=True)
        return dict(line.split("=", 1) for line in out.stdout.splitlines()) if out.returncode == 0 else None


class CmdlineTest(PcInitTest):
    def test_defaults(self):
        self.assertEqual(self.parse("quiet"), {"src": "lineage", "live": "0", "previous": "0", "id": "", "iso": "",
                                               "rw": "1"})

    def test_reads_the_install_folder_live_mode_and_previous_system(self):
        self.assertEqual(self.parse("BOOT_IMAGE=/x pc.src=android/lineage pc.live=1 pc.previous=1 quiet"),
                         {"src": "android/lineage", "live": "1", "previous": "1", "id": "", "iso": "", "rw": "1"})

    def test_reads_the_install_id(self):
        self.assertEqual(self.parse("pc.id=0011aabb pc.src=lineage")["id"], "0011aabb")

    # pc.rw=0 starts the system without the changes root made to it (the way back from a change that stops the start).
    def test_pc_rw_0_leaves_the_system_changes_out(self):
        self.assertEqual(self.parse("pc.rw=0 quiet")["rw"], "0")
        self.assertEqual(self.parse("pc.rw=1 quiet")["rw"], "1")


class PlanTest(PcInitTest):
    # The install folder holds the system as one image or extracted, and the user data as an image or a
    # folder; the live ISO keeps user data in RAM.
    def test_system_image_and_data_folder(self):
        root = self.install("lineage/system.img", "lineage/userdata/")
        self.assertEqual(self.plan(root), {"system": "lineage/system.img", "system_kind": "img",
                                           "data": "lineage/userdata", "data_kind": "dir",
                                           "metadata": "lineage/metadata", "metadata_kind": "dir",
                                           "logs": "", "addons": "",
                                           "rw": "lineage/system-rw", "rw_kind": "dir"})

    def test_extracted_system_and_data_image(self):
        root = self.install("lineage/system/init", "lineage/data.img")
        self.assertEqual(self.plan(root), {"system": "lineage/system", "system_kind": "dir",
                                           "data": "lineage/data.img", "data_kind": "img",
                                           "metadata": "lineage/metadata", "metadata_kind": "dir",
                                           "logs": "", "addons": "",
                                           "rw": "lineage/system-rw", "rw_kind": "dir"})

    def test_a_new_install_gets_a_data_folder(self):
        root = self.install("lineage/system.img")
        self.assertEqual(self.plan(root)["data_kind"], "dir")

    def test_live_keeps_data_in_ram(self):
        root = self.install("lineage/system.img", "lineage/data.img")
        plan = self.plan(root, "pc.live=1")
        self.assertEqual((plan["data"], plan["data_kind"]), ("", "tmpfs"))
        self.assertEqual((plan["metadata"], plan["metadata_kind"]), ("", "tmpfs"))

    # The live ISO keeps /metadata in RAM, so the boot logs (/metadata/pc-logs) would die with a PC that
    # freezes; they go to a folder on the stick instead. An installed system keeps them in metadata/.
    def test_live_logs_go_to_the_stick(self):
        root = self.install("lineage/system.img")
        self.assertEqual(self.plan(root, "pc.live=1")["logs"], "lineage-pc-logs")

    def test_installed_logs_stay_in_metadata(self):
        root = self.install("lineage/system.img")
        self.assertEqual(self.plan(root)["logs"], "")

    # Add-ons (the installer's choice of Google services) are images in addons/, laid over the system
    # in name order; an update replaces the system and keeps them.
    def test_addons_are_listed_in_name_order(self):
        root = self.install("lineage/system.img", "lineage/addons/b-google.img", "lineage/addons/a-fix.img",
                            "lineage/addons/notes.txt")
        self.assertEqual(self.plan(root)["addons"], "lineage/addons/a-fix.img,lineage/addons/b-google.img")

    def test_live_has_no_addons(self):
        root = self.install("lineage/system.img", "lineage/addons/google.img")
        self.assertEqual(self.plan(root, "pc.live=1")["addons"], "")

    def test_previous_system_after_a_bad_update(self):
        root = self.install("lineage/system.img", "lineage/system.old.img")
        self.assertEqual(self.plan(root, "pc.previous=1")["system"], "lineage/system.old.img")
        root = self.install("lineage/system/init", "lineage/system.old/init")
        self.assertEqual(self.plan(root, "pc.previous=1")["system"], "lineage/system.old")

    # What root writes to the system goes to an overlay's upper folder in the install folder (system-rw/), or to an ext4
    # image there (system-rw.img) where the partition keeps no owners or SELinux labels; the live ISO keeps it in RAM.
    def test_system_changes_go_to_the_install_folder(self):
        root = self.install("lineage/system.img")
        self.assertEqual((self.plan(root)["rw"], self.plan(root)["rw_kind"]), ("lineage/system-rw", "dir"))

    def test_system_changes_in_an_image(self):
        root = self.install("lineage/system.img", "lineage/system-rw.img")
        self.assertEqual((self.plan(root)["rw"], self.plan(root)["rw_kind"]), ("lineage/system-rw.img", "img"))

    def test_live_keeps_system_changes_in_ram(self):
        root = self.install("lineage/system.img")
        plan = self.plan(root, "pc.live=1")
        self.assertEqual((plan["rw"], plan["rw_kind"]), ("", "tmpfs"))

    def test_pc_rw_0_mounts_no_upper_layer(self):
        root = self.install("lineage/system.img", "lineage/system-rw/")
        plan = self.plan(root, "pc.rw=0")
        self.assertEqual((plan["rw"], plan["rw_kind"]), ("", "none"))

    # The previous system uses the same folder: the changes are kept per build inside it (RwLayerTest).
    def test_previous_system_uses_the_same_changes_folder(self):
        root = self.install("lineage/system.img", "lineage/system.old.img")
        self.assertEqual(self.plan(root, "pc.previous=1")["rw"], "lineage/system-rw")

    def test_custom_folder(self):
        root = self.install("os/android/system.img")
        self.assertEqual(self.plan(root, "pc.src=os/android")["system"], "os/android/system.img")

    # With pc.id= the folder must hold install-<id>.id: an installed system and the live ISO both use
    # the folder name "lineage", and each must find its own copy when the other's disk is attached.
    def test_the_install_id_picks_the_right_folder(self):
        root = self.install("lineage/system.img", "lineage/install-0011aabb.id")
        self.assertEqual(self.plan(root, "pc.id=0011aabb")["system"], "lineage/system.img")
        self.assertIsNone(self.plan(root, "pc.id=ffff0000"))
        self.assertIsNone(self.plan(root, "pc.id=live pc.live=1"))

    def test_without_an_id_any_folder_will_do(self):
        root = self.install("lineage/system.img", "lineage/install-0011aabb.id")
        self.assertEqual(self.plan(root)["system"], "lineage/system.img")

    def test_a_partition_without_the_folder_is_not_the_install(self):
        self.assertIsNone(self.plan(self.install("other/system.img")))



class OverlayTest(PcInitTest):
    # With add-ons the Android root is an overlay: the add-ons over the system, the first one on top.
    def test_lowerdir_puts_the_addons_over_the_system(self):
        self.assertEqual(self.run_exe("--lowerdir", "2").strip(),
                         "lowerdir=/mnt/addon/0:/mnt/addon/1:/mnt/system")

    def test_no_addons_no_overlay(self):
        self.assertEqual(self.run_exe("--lowerdir", "0").strip(), "")

    # With a writable layer the root is always an overlay, with or without add-ons. The lower layers change between
    # starts (patches and add-ons come and go): no index, metacopy or redirects, which tie the upper folder to them.
    def test_writable_overlay_without_addons(self):
        self.assertEqual(self.run_exe("--overlay", "0", "/u/upper", "/u/work").strip(),
                         "lowerdir=/mnt/system,upperdir=/u/upper,workdir=/u/work,index=off,metacopy=off,redirect_dir=off")

    def test_writable_overlay_over_the_addons(self):
        self.assertEqual(self.run_exe("--overlay", "2", "/u/upper", "/u/work").strip(),
                         "lowerdir=/mnt/addon/0:/mnt/addon/1:/mnt/system,upperdir=/u/upper,workdir=/u/work,"
                         "index=off,metacopy=off,redirect_dir=off")

    def test_without_upper_it_is_the_read_only_overlay(self):
        self.assertEqual(self.run_exe("--overlay", "2", "", "").strip(), "lowerdir=/mnt/addon/0:/mnt/addon/1:/mnt/system")
        self.assertEqual(self.run_exe("--overlay", "0", "", "").strip(), "")


class RwLayerTest(PcInitTest):
    # The changes are kept per build (ro.system.build.date.utc of the system under them): a new build starts without
    # them, so a change made on the old one never lands over the new system, and the old build's changes stay in their
    # folder for the previous system and for whoever wants them back.
    def layer(self, base, build, lower=None):
        out = subprocess.run([str(self.exe), "--rw-layer", str(base), build, str(lower or base)],
                             capture_output=True, text=True)
        return dict(line.split("=", 1) for line in out.stdout.splitlines()) if out.returncode == 0 else None

    def test_a_build_gets_its_own_upper_and_work_folders(self):
        base = Path(tempfile.mkdtemp(dir=self.tmp)) / "system-rw"
        layer = self.layer(base, "1767225600")
        self.assertEqual((layer["upper"], layer["work"], layer["others"]),
                         (f"{base}/1767225600/upper", f"{base}/1767225600/work", "0"))
        self.assertTrue(Path(layer["upper"]).is_dir() and Path(layer["work"]).is_dir())

    def test_a_new_build_starts_clean_and_the_old_changes_stay(self):
        base = Path(tempfile.mkdtemp(dir=self.tmp)) / "system-rw"
        old = self.layer(base, "1767225600")
        (Path(old["upper"]) / "system" / "etc").mkdir(parents=True)
        (Path(old["upper"]) / "system" / "etc" / "hosts").write_text("0.0.0.0 ads\n")
        new = self.layer(base, "1767312000")
        self.assertEqual(list(Path(new["upper"]).iterdir()), [])
        self.assertEqual(new["others"], "1")
        again = self.layer(base, "1767225600")
        self.assertEqual((Path(again["upper"]) / "system" / "etc" / "hosts").read_text(), "0.0.0.0 ads\n")

    def test_an_unreadable_build_and_odd_characters(self):
        base = Path(tempfile.mkdtemp(dir=self.tmp)) / "system-rw"
        self.assertEqual(self.layer(base, "")["upper"], f"{base}/unknown/upper")
        self.assertEqual(self.layer(base, "../x")["upper"], f"{base}/___x/upper")

    # The overlay's root folder is the upper folder: it takes the system root's mode (and owner and SELinux label).
    def test_the_upper_folder_looks_like_the_system_root(self):
        tmp = Path(tempfile.mkdtemp(dir=self.tmp))
        lower = tmp / "lower"
        lower.mkdir()
        lower.chmod(0o751)
        layer = self.layer(tmp / "system-rw", "1767225600", lower)
        self.assertEqual(Path(layer["upper"]).stat().st_mode & 0o7777, 0o751)

    def test_a_file_in_the_way_is_no_layer(self):
        tmp = Path(tempfile.mkdtemp(dir=self.tmp))
        (tmp / "system-rw").write_text("x")
        self.assertIsNone(self.layer(tmp / "system-rw", "1767225600"))


class LiveLogsTest(PcInitTest):
    # The partition holding the live ISO (Ventoy's exFAT, a stick made in Rufus' ISO mode) is written
    # to, and the kernel writes the logs out within a second, so a hard reset keeps nearly all of them.
    def test_the_stick_folder_becomes_the_log_folder(self):
        self.assertEqual(self.run_exe("--live-logs").splitlines(), [
            "remount /mnt/src rw",
            "mkdir /mnt/src/lineage-pc-logs",
            "mkdir /android/metadata/pc-logs",
            "bind /mnt/src/lineage-pc-logs /android/metadata/pc-logs",
            "write /proc/sys/vm/dirty_writeback_centisecs 100",
            "write /proc/sys/vm/dirty_expire_centisecs 100",
        ])


def write_iso(path, label):
    """A file with an ISO 9660 primary volume descriptor (sector 16) carrying LABEL."""
    pvd = bytearray(2048)
    pvd[0] = 1
    pvd[1:6] = b"CD001"
    pvd[6] = 1
    pvd[40:72] = label.encode().ljust(32, b" ")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(bytes(16 * 2048) + bytes(pvd) + bytes(2048))


class IsoFileTest(PcInitTest):
    # Ventoy and other multiboot sticks keep the ISO as a file on their data partition; pc-init finds it
    # there (by iso-scan/filename= or by its volume label) and boots the folder inside it.
    def isos(self, root, cmdline=""):
        return self.run_exe("--isos", str(root), cmdline).splitlines()

    def test_reads_iso_scan_filename(self):
        self.assertEqual(self.parse("iso-scan/filename=/ISO/lineage-pc.iso quiet")["iso"], "/ISO/lineage-pc.iso")

    def test_our_iso_is_found_by_its_label_at_the_root_and_one_folder_down(self):
        root = Path(tempfile.mkdtemp(dir=self.tmp))
        write_iso(root / "lineage-pc.iso", "LINEAGE_PC")
        write_iso(root / "ISO" / "LINEAGE.ISO", "LINEAGE_PC")
        write_iso(root / "ubuntu.iso", "Ubuntu 26.04 LTS amd64")
        (root / "notes.iso").write_bytes(b"not an iso")
        self.assertEqual(sorted(self.isos(root)), ["ISO/LINEAGE.ISO", "lineage-pc.iso"])

    def test_iso_scan_names_the_file(self):
        root = Path(tempfile.mkdtemp(dir=self.tmp))
        write_iso(root / "deep" / "er" / "x.iso", "LINEAGE_PC")
        self.assertEqual(self.isos(root, "iso-scan/filename=/deep/er/x.iso"), ["deep/er/x.iso"])

    def test_no_iso_no_candidates(self):
        self.assertEqual(self.isos(Path(tempfile.mkdtemp(dir=self.tmp))), [])



class FirstStageTest(PcInitTest):
    # Android 17's /system/bin/init only runs the second stage; pc-init does what the ramdisk's first
    # stage does (in its order) and then runs `init selinux_setup`.
    def steps(self):
        return self.run_exe("--first-stage").splitlines()

    def test_dev_is_a_fresh_tmpfs_before_anything_goes_in_it(self):
        steps = self.steps()
        self.assertEqual(steps[1], "mount tmpfs /dev tmpfs mode=0755")
        self.assertLess(steps.index("mount tmpfs /dev tmpfs mode=0755"), steps.index("mknod /dev/kmsg 600 1:11"))

    # The screen's console goes to graphics mode before Android draws: otherwise every write to it
    # makes the kernel's text console repaint over SurfaceFlinger and the screen flickers.
    def test_the_text_console_stops_drawing_before_android(self):
        steps = self.steps()
        self.assertEqual(steps[0], "graphics /dev/tty0")
        self.assertLess(steps.index("graphics /dev/tty0"), steps.index("mount tmpfs /dev tmpfs mode=0755"))

    def test_what_selinux_setup_and_second_stage_expect(self):
        steps = self.steps()
        for step in ("mount proc /proc proc hidepid=2,gid=3009", "mount sysfs /sys sysfs",
                     "mount selinuxfs /sys/fs/selinux selinuxfs", "mknod /dev/null 666 1:3",
                     "mount tmpfs /mnt tmpfs mode=0755,uid=0,gid=1000", "mkdir /mnt/vendor",
                     "mount tmpfs /second_stage_resources tmpfs mode=0755,uid=0,gid=0"):
            self.assertIn(step, steps)
        self.assertEqual(steps[-1], "exec /system/bin/init selinux_setup")

    # The EFI variables for pc-installd and fwupd: only init and the kernel may mount a file system AOSP has no
    # exception for, so pc-init mounts efivarfs (on an EFI boot) before Android's init takes over.
    def test_efivarfs_is_mounted_after_sysfs(self):
        steps = self.steps()
        step = "mount efivarfs /sys/firmware/efi/efivars efivarfs (if the firmware is EFI)"
        self.assertIn(step, steps)
        self.assertLess(steps.index("mount sysfs /sys sysfs"), steps.index(step))


if __name__ == "__main__":
    unittest.main()
