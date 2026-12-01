"""Verify the native driver build layout; this is not a provenance proof."""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]

class NativeDriverLayoutTest(unittest.TestCase):
    def test_layout(self):
        self.assertFalse((ROOT / "linux").exists())
        for name in ("falcon_hw.h", "falcon_drivers.c", "hid_keymap.c",
                     "ata_pio.c", "pci_extended.c", "rtl8139.c",
                     "usb_core.c", "virtio_net.c",
                     "nvme_identify_test.c", "xhci_command_test.c"):
            self.assertTrue((ROOT / "drivers" / name).is_file(), name)

    def test_makefile_and_sources(self):
        make = (ROOT / "Makefile").read_text()
        self.assertIn("$(wildcard drivers/*.c)", make)
        self.assertIn("-Idrivers", make)
        self.assertNotRegex(make, r"(?:-Ilinux\b|\blinux/|\)/linux\b)")
        banned = re.compile(
            r'^\s*#\s*include\s*[<"](?:linux/|uapi\.h[>"])'
            r'|\blinux_compat\w*\b|\bLINUX_BLK_STS_\w+\b'
            r'|\bKEY_[A-Z0-9_]+_LX\b|\blinux-uapi\b',
            re.MULTILINE,
        )
        for directory in ("drivers", "kernel", "boot"):
            for path in (ROOT / directory).rglob("*"):
                if path.suffix.lower() in (".c", ".h", ".s", ".asm"):
                    data = path.read_text(encoding="utf-8", errors="strict")
                    self.assertIsNone(banned.search(data), str(path))

    def test_native_startup(self):
        main = (ROOT / "kernel/main.c").read_text()
        init = (ROOT / "drivers/falcon_drivers.c").read_text()
        self.assertIn("falcon_drivers_init();", main)
        for call in ("ata_init()", "hid_keymap_init()", "net_init()", "usb_init()"):
            self.assertIn(call, init)

if __name__ == "__main__":
    unittest.main()
