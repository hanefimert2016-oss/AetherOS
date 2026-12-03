#!/usr/bin/env python3
"""Offline manual upgrade staging for an explicitly mounted FalconOS ESP.

This tool runs on a maintenance host, not inside the FalconOS kernel.
It never overwrites BOOTX64.EFI, changes partitions or modifies UEFI NVRAM.
Firmware Boot From File can start the versioned candidate. The old boot
entry remains the recovery path. This is not an unattended A/B updater.
"""
import argparse
import hashlib
import os
import re
import stat
import struct
import subprocess
import tempfile
from pathlib import Path

MAX_ISO = 128 * 1024 * 1024
MAX_EFI = 32 * 1024 * 1024
VERSION = re.compile(r"2\.0\.(0|[1-9][0-9]{0,5})(?:-beta|-alpha)?")
HEX = re.compile(r"[0-9a-f]{64}")

def parse_manifest(raw):
    if len(raw) > 1200 or not raw.endswith("\n"):
        raise ValueError("Invalid manifest")
    lines = raw.splitlines()
    if len(lines) != 6 or lines[0] != "FOSUP/1":
        raise ValueError("Invalid manifest shape")
    fields = {}
    for line, key in zip(lines[1:], ("version", "tag", "asset", "sha256", "bytes")):
        if not line.startswith(key + "="):
            raise ValueError("Unexpected manifest field")
        fields[key] = line[len(key)+1:]
    v = fields["version"]
    if (not VERSION.fullmatch(v) or fields["tag"] != "os-v" + v or
            fields["asset"] != "FalconOS-" + v + ".iso" or not HEX.fullmatch(fields["sha256"]) or
            not re.fullmatch(r"[1-9][0-9]{0,8}", fields["bytes"])):
        raise ValueError("Invalid version, asset or digest")
    size = int(fields["bytes"])
    if not 1024*1024 <= size <= MAX_ISO:
        raise ValueError("Unsupported ISO size")
    fields["bytes"] = size
    return fields

def digest_file(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024*1024), b""):
            h.update(chunk)
    return h.hexdigest()

def verify_iso(path, info):
    if path.is_symlink() or not path.is_file() or path.stat().st_size != info["bytes"]:
        raise ValueError("ISO size or file type does not match")
    if digest_file(path) != info["sha256"]:
        raise ValueError("ISO SHA-256 mismatch")
    with path.open("rb") as f:
        f.seek(32769)
        if f.read(5) != b"CD001":
            raise ValueError("Not an ISO9660 image")

def validate_efi(data, version=None):
    if not 256 <= len(data) <= MAX_EFI or data[:2] != b"MZ":
        raise ValueError("Invalid EFI image")
    pe = struct.unpack_from("<I", data, 0x3c)[0]
    if pe < 64 or pe + 24 + 70 > len(data) or data[pe:pe+4] != b"PE\0\0":
        raise ValueError("Invalid PE header")
    machine, sections = struct.unpack_from("<HH", data, pe+4)
    optsize = struct.unpack_from("<H", data, pe+20)[0]
    if machine != 0x8664 or not 1 <= sections <= 96 or optsize < 70 or pe+24+optsize > len(data):
        raise ValueError("Not x86-64 EFI")
    if struct.unpack_from("<H", data, pe+24)[0] != 0x20b or struct.unpack_from("<H", data, pe+24+68)[0] != 10:
        raise ValueError("Not an EFI application")
    if b"FALCONBOOT/1" not in data:
        raise ValueError("Not an identified FalconBoot image")
    if version and version.encode("ascii")+b"\0" not in data:
        raise ValueError("Embedded version differs from manifest")

def verified_extract(iso, info):
    verify_iso(iso, info)
    with tempfile.TemporaryDirectory() as d:
        root = Path(d)
        private_iso = root/"verified.iso"
        with iso.open("rb") as src, private_iso.open("xb") as dst:
            remaining = info["bytes"]
            while remaining:
                data = src.read(min(1024*1024, remaining))
                if not data: raise ValueError("ISO changed during copy")
                dst.write(data); remaining -= len(data)
            if src.read(1): raise ValueError("ISO changed during copy")
        verify_iso(private_iso, info)
        esp, efi = root/"esp.img", root/"BOOTX64.EFI"
        subprocess.run(["xorriso", "-osirrox", "on", "-indev", str(private_iso), "-extract", "/falcon-esp.img", str(esp)], check=True, timeout=120, stdout=subprocess.DEVNULL)
        if not esp.is_file() or not 512 <= esp.stat().st_size <= MAX_ISO:
            raise ValueError("Invalid embedded ESP")
        subprocess.run(["mcopy", "-i", str(esp), "::/EFI/BOOT/BOOTX64.EFI", str(efi)], check=True, timeout=60)
        if not efi.is_file() or efi.stat().st_size > MAX_EFI:
            raise ValueError("EFI image missing or too large")
        data = efi.read_bytes()
        validate_efi(data, info["version"])
        return data

def checked_target(esp, version):
    if not VERSION.fullmatch(version):
        raise ValueError("Invalid version")
    if esp.is_symlink() or not esp.is_dir():
        raise ValueError("Choose an explicit mounted ESP directory")
    esp = esp.resolve(strict=True)
    for rel in ("EFI", "EFI/BOOT", "EFI/BOOT/BOOTX64.EFI", "FALCONOS", "FALCONOS/KERNEL.BIN"):
        p = esp/rel
        if p.is_symlink() or not p.exists():
            raise ValueError("Not an existing FalconOS EFI filesystem: " + rel)
    current = esp/"EFI/BOOT/BOOTX64.EFI"
    if not current.is_file() or current.stat().st_size > MAX_EFI:
        raise ValueError("Existing loader is not a regular file")
    validate_efi(current.read_bytes())
    folder = esp/"EFI/FALCONOS"
    if folder.is_symlink() or (folder.exists() and not folder.is_dir()):
        raise ValueError("Unsafe staging directory")
    return folder/("FALCONOS-"+version+".EFI")

def stage(esp, info, data, apply=False):
    validate_efi(data, info["version"])
    target = checked_target(esp, info["version"])
    if target.is_symlink() or target.exists():
        if target.is_symlink() or not target.is_file() or target.stat().st_size != len(data) or digest_file(target) != hashlib.sha256(data).hexdigest():
            raise ValueError("Versioned target already exists with different bytes")
        return target
    if not apply:
        return target
    target.parent.mkdir(exist_ok=True)
    # Exclusive create works on FAT and prevents overwrite even if another
    # candidate appears concurrently. The original loader is never touched.
    # Interrupted writes may leave a partial candidate; do not boot it.
    fd = os.open(target, os.O_WRONLY | os.O_CREAT | os.O_EXCL | getattr(os, "O_NOFOLLOW", 0), 0o600)
    try:
        with os.fdopen(fd, "wb") as f:
            f.write(data); f.flush(); os.fsync(f.fileno())
        if digest_file(target) != hashlib.sha256(data).hexdigest():
            raise ValueError("Read-back verification failed")
        try:
            dfd = os.open(target.parent, os.O_RDONLY | getattr(os, "O_DIRECTORY", 0))
            try: os.fsync(dfd)
            finally: os.close(dfd)
        except OSError:
            if hasattr(os, "sync"): os.sync()
    except BaseException:
        try: target.unlink()
        except OSError: pass
        raise
    return target

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--iso", type=Path, required=True)
    p.add_argument("--manifest", type=Path, required=True, help="FOSUP/1 from trusted official HTTPS channel")
    p.add_argument("--esp", type=Path, required=True, help="Explicit existing FalconOS ESP mount; not a raw disk")
    p.add_argument("--stage", action="store_true", help="Write only versioned candidate; default is dry-run")
    a = p.parse_args()
    info = parse_manifest(a.manifest.read_text(encoding="ascii"))
    data = verified_extract(a.iso, info)
    target = stage(a.esp, info, data, a.stage)
    print(("STAGED" if a.stage else "DRY RUN"), target)
    print("Original BOOTX64.EFI unchanged. Select this candidate via firmware Boot From File; choose original for recovery.")
if __name__ == "__main__":
    main()
