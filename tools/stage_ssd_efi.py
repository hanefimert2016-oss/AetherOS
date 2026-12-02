#!/usr/bin/env python3
"""Stage the FalconOS EFI boot application in a pre-mounted SSD ESP.
Linux host only. Never format, partition, change NVRAM, replace another loader,
or open a raw block device for writing. This is boot staging, not an installed
NVMe/AHCI filesystem driver."""
import argparse, hashlib, json, os, pathlib, shutil, struct, subprocess
p=argparse.ArgumentParser(description=__doc__)
p.add_argument("efi",type=pathlib.Path);p.add_argument("esp",type=pathlib.Path)
p.add_argument("--sha256",required=True);p.add_argument("--apply",action="store_true")
a=p.parse_args()
if not a.efi.is_file() or a.efi.stat().st_size>64*1024*1024: p.error("Expected verified FalconOS EFI file")
data=a.efi.read_bytes()
if hashlib.sha256(data).hexdigest()!=a.sha256.lower():p.error("EFI checksum mismatch")
if len(data)<512 or data[:2]!=b"MZ":p.error("Not PE/COFF")
off=struct.unpack_from("<I",data,0x3c)[0]
if off>len(data)-94 or data[off:off+4]!=b"PE\0\0" or struct.unpack_from("<H",data,off+4)[0]!=0x8664 or struct.unpack_from("<H",data,off+24)[0]!=0x20b or struct.unpack_from("<H",data,off+24+68)[0]!=10:p.error("Not x86-64 EFI application")
esp=a.esp.resolve(strict=True)
if not esp.is_dir() or not os.path.ismount(esp):p.error("ESP must be an actual mounted filesystem")
info=json.loads(subprocess.check_output(["findmnt","-J","-n","-o","TARGET,SOURCE,FSTYPE","--target",str(esp)],text=True))["filesystems"][0]
if pathlib.Path(info["target"]).resolve()!=esp or info["fstype"]!="vfat":p.error("Expected mounted FAT EFI System Partition")
source=info["source"]
kind=subprocess.check_output(["lsblk","-dn","-o","PARTTYPE",source],text=True).strip().lower()
if kind not in ("c12a7328-f81f-11d2-ba4b-00a0c93ec93b","0xef","ef"):p.error("Partition is not marked as an ESP")
base=esp/"EFI";dest=base/"FalconOS"
if base.is_symlink() or not base.is_dir() or dest.is_symlink() or (dest.exists() and not dest.is_dir()):p.error("Unsafe EFI directory")
target=dest/"BOOTX64.EFI"
if target.exists() or target.is_symlink():p.error("FalconOS boot file already exists; no overwrite")
print("Source:",a.efi,"destination:",target,"SHA256:",a.sha256.lower())
if not a.apply:print("Dry run only; use --apply for explicit copy.");raise SystemExit(0)
dest.mkdir(exist_ok=True)
with target.open("xb") as f:
    f.write(data);f.flush();os.fsync(f.fileno())
if hashlib.sha256(target.read_bytes()).hexdigest()!=a.sha256.lower():raise SystemExit("Verification failed; do not boot")
print("EFI staged and verified. Select EFI/FalconOS/BOOTX64.EFI in firmware boot-from-file. Existing bootloaders unchanged.")
