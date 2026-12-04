"""Host publisher parity with the bounded CodeDium SDK (no network)."""
import sys
from pathlib import Path
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from marketplace_bridge import command_allowed, validate_package

HEAD = "FAPP/1\nid=sdk-demo\nname=SDK Demo\nversion=1.1.0\nsummary=CodeDium SDK example\n\n"

class SDKTests(unittest.TestCase):
    def test_commands(self):
        for line in ["let total 0", "add total -3", "sub total @total", "mul total 2", "div total 2", "mod total 3", "repeat 32 add total 1", "when @total gt 2 show @total", "show -2147483648", "vars", "resetvars", "sdkhelp", "lspci", "batteryinfo", "update status", "echo Hello"]:
            self.assertTrue(command_allowed(line), line)
        for line in ["repeat 33 add total 1", "repeat 2 reboot", "repeat 2 show 1", "let total 2147483648", "let total -2147483649", "when 1 eq 1 update install", "when 1 eq 1 repeat 2 add x 1", "let _x 1", "show @", "lspci -v", "update install", "echo hi; reboot", "let x 1\t", "vars extra", "show 1&"]:
            self.assertFalse(command_allowed(line), line)

    def test_packages(self):
        body = "let count 0\n" + "".join(f"#ui:button=Action {i}|add count 1\n" for i in range(12))
        self.assertEqual(validate_package((HEAD+body).encode(), "sdk-demo")["id"], "sdk-demo")
        for tail in ["#ui:button=Extra|show @count\n", "#ui:unknown=foo\n", "when 1 eq 1 reboot\n", "repeat 33 add count 1\n"]:
            with self.assertRaises(ValueError):
                validate_package((HEAD+body+tail).encode(), "sdk-demo")
        with self.assertRaises(ValueError):
            validate_package((HEAD+"# just a comment\n").encode(), "sdk-demo")

if __name__ == "__main__":
    unittest.main()
