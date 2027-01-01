import re
import unittest
from pathlib import Path

HERE = Path(__file__).parent
RC = (HERE / "fwupd-pc.rc").read_text()
DATA = "/data/vendor/fwupd"


def read_env():
    return dict(re.findall(r"^\s*setenv (\S+) (\S+)", RC, re.M))


class WritablePathsTest(unittest.TestCase):
    """fwupd is built with --prefix=/vendor (build_in_container.sh): every place it writes defaults under /vendor/var,
    on the read-only vendor partition. The service moves each one under /data/vendor/fwupd (#797: the LVFS metadata
    could not be saved, so every "Check for updates" failed)."""

    def test_state_dir_is_on_data(self):
        # FWUPD_LOCALSTATEDIR moves the metadata, remotes, history database and local config (fu-path-store.c).
        self.assertEqual(read_env().get("FWUPD_LOCALSTATEDIR"), DATA)

    def test_every_writable_dir_is_on_data(self):
        env = read_env()
        for name in ("FWUPD_LOCALSTATEDIR", "CACHE_DIRECTORY", "FWUPD_LOCKDIR"):
            self.assertTrue(env.get(name, "").startswith(DATA), name)

    def test_data_dir_is_created_before_the_service(self):
        self.assertIn(f"mkdir {DATA} 0700 root root", RC)


if __name__ == "__main__":
    unittest.main()
