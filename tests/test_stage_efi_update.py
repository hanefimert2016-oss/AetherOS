#!/usr/bin/env python3
import hashlib
import importlib.util
import pathlib
import struct
import tempfile
import unittest
spec=importlib.util.spec_from_file_location("stage_efi_update",pathlib.Path(__file__).resolve().parents[1]/"tools/stage_efi_update.py")
m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
def image(version):
    # Synthetic format fixture for target/path tests only, never bootable.
    x=bytearray(512);x[:2]=b"MZ";struct.pack_into("<I",x,0x3c,64);x[64:68]=b"PE\0\0"
    struct.pack_into("<HH",x,68,0x8664,1);struct.pack_into("<H",x,84,112)
    struct.pack_into("<H",x,88,0x20b);struct.pack_into("<H",x,156,10)
    s=b"FALCONBOOT/1\0"+version.encode()+b"\0";x[256:256+len(s)]=s
    return bytes(x)
class Test(unittest.TestCase):
    def test_manifest_and_preserve_loader(self):
        with tempfile.TemporaryDirectory() as tmp:
            esp=pathlib.Path(tmp)
            (esp/"EFI/BOOT").mkdir(parents=True);(esp/"FALCONOS").mkdir()
            old=esp/"EFI/BOOT/BOOTX64.EFI";old.write_bytes(image("2.0.73-beta"))
            (esp/"FALCONOS/KERNEL.BIN").write_bytes(b"fixture")
            manifest="FOSUP/1\nversion=2.0.74-beta\ntag=os-v2.0.74-beta\nasset=FalconOS-2.0.74-beta.iso\nsha256="+"a"*64+"\nbytes=1048576\n"
            info=m.parse_manifest(manifest)
            candidate=image("2.0.74-beta")
            target=m.stage(esp,info,candidate);self.assertFalse(target.exists())
            target=m.stage(esp,info,candidate,True);self.assertEqual(target.read_bytes(),candidate)
            self.assertEqual(old.read_bytes(),image("2.0.73-beta"))
            self.assertEqual(m.stage(esp,info,candidate,True),target)
            with self.assertRaises(ValueError):m.stage(esp,info,candidate[:-1]+b"x",True)
            with self.assertRaises(ValueError):m.stage(esp,info,image("2.0.73-beta"),True)
            with self.assertRaises(ValueError):m.parse_manifest(manifest.replace("asset=FalconOS","asset=../FalconOS"))
            with self.assertRaises(ValueError):m.verify_iso(target,info)
    def test_reject_unrecognized_target(self):
        with tempfile.TemporaryDirectory() as tmp:
            with self.assertRaises(ValueError):m.checked_target(pathlib.Path(tmp),"2.0.74-beta")
if __name__=="__main__":unittest.main()
