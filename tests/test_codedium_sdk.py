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
        for line in ["repeat 65 add total 1", "repeat 2 reboot", "repeat 2 show 1", "let total 2147483648", "let total -2147483649", "when 1 eq 1 update install", "when 1 eq 1 repeat 2 add x 1", "let _x 1", "show @", "lspci -v", "update install", "echo hi; reboot", "let x 1\t", "vars extra", "show 1&"]:
            self.assertFalse(command_allowed(line), line)

    def test_sdk_1_2(self):
        for line in ["min x 1", "max x @y", "clamp x -5 5", "abs x", "neg x", "inc x", "dec x", "swap x y", "unsetvar x", "repeat 64 inc x", "when @x ge 1 clamp x 0 9", "when 1 eq 1 unsetvar x"]:
            self.assertTrue(command_allowed(line), line)
        for line in ["abs x 1", "swap x @y", "clamp x 0", "repeat 65 inc x", "repeat 2 unsetvar x", "when 1 eq 1 unsetvar x;reboot"]:
            self.assertFalse(command_allowed(line), line)

    def test_modern_ui(self):
        body="let count 25\n#ui:theme=midnight\n#ui:accent=teal\n#ui:layout=grid\n#ui:badge=LOCAL\n#ui:card=Count|@count\n#ui:progress=Goal|@count|100\n#ui:note=Local data only\n#ui:button=Add|inc count\n"
        self.assertEqual(validate_package((HEAD+body).encode(),"sdk-demo")["id"],"sdk-demo")
        for bad in ["#ui:theme=light","#ui:progress=Bad|1|0","#ui:card=Bad|@Invalid","#ui:note=<bad>","#ui:card=x|1|2","#ui:accent=custom"]:
            with self.assertRaises(ValueError):
                validate_package((HEAD+body+bad+"\n").encode(),"sdk-demo")
        with self.assertRaises(ValueError):
            validate_package((HEAD+body+"#ui:card=Extra|1\n"*6).encode(),"sdk-demo")

    def test_sdk_1_4(self):
        body="echo start\n#ui:input=Name|name\n#ui:canvas=Diagram\n#ui:draw=rect|10|10|80|40|teal\n#ui:draw=line|0|0|100|100|blue\n#ui:button=Show|textshow name\ntextlen n name\n"
        large=HEAD+body+"# padding\n"*500
        self.assertGreater(len(large),4095)
        self.assertEqual(validate_package(large.encode(),"sdk-demo")["id"],"sdk-demo")
        for bad in ["#ui:input=Duplicate|name","#ui:canvas=Other","#ui:draw=rect|90|90|20|20|teal","#ui:draw=line|-1|0|100|100|blue","textshow @name","textclear name; reboot"]:
            with self.assertRaises(ValueError):
                validate_package((HEAD+body+bad+"\n").encode(),"sdk-demo")
        with self.assertRaises(ValueError):
            validate_package((HEAD+"echo x\n#ui:draw=line|0|0|1|1|blue\n").encode(),"sdk-demo")
        with self.assertRaises(ValueError):
            validate_package((large+"# padding\n"*400).encode(),"sdk-demo")

    def test_packages(self):
        body = "let count 0\n" + "".join(f"#ui:button=Action {i}|add count 1\n" for i in range(12))
        self.assertEqual(validate_package((HEAD+body).encode(), "sdk-demo")["id"], "sdk-demo")
        for tail in ["#ui:button=Extra|show @count\n", "#ui:unknown=foo\n", "when 1 eq 1 reboot\n", "repeat 65 add count 1\n"]:
            with self.assertRaises(ValueError):
                validate_package((HEAD+body+tail).encode(), "sdk-demo")
        with self.assertRaises(ValueError):
            validate_package((HEAD+"# just a comment\n").encode(), "sdk-demo")

if __name__ == "__main__":
    unittest.main()
