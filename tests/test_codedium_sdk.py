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

    def test_text_canvas_and_size(self):
        body="echo ready\n#ui:input=Name|name\n#ui:canvas=Logo\n#ui:rect=0|0|500|500|#abcdef\n#ui:line=0|0|1000|1000|#ffffff\n#ui:circle=500|500|200|#000000\n#ui:button=Show|showtext name\ntextlen name count\n"
        self.assertEqual(validate_package((HEAD+body).encode(),"sdk-demo")["id"],"sdk-demo")
        for tail in ["#ui:input=Same|name\n","#ui:canvas=Second\n","#ui:rect=900|0|200|20|#ffffff\n","#ui:circle=10|10|20|#ffffff\n","#ui:line=0|0|1000|1000|bad\n","repeat 2 showtext name\n"]:
            with self.assertRaises(ValueError):
                validate_package((HEAD+body+tail).encode(),"sdk-demo")
        long=HEAD+body
        while len(long)<7900:long+="# "+("a"*60)+"\n"
        self.assertGreater(len(long),4095)
        self.assertEqual(validate_package(long.encode(),"sdk-demo")["id"],"sdk-demo")
        while len(long)<=8191:long+="# x\n"
        with self.assertRaises(ValueError):validate_package(long.encode(),"sdk-demo")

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
