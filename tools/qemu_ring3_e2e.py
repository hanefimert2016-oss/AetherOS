#!/usr/bin/env python3
"""Actual CPL3 fault recovery and PIT deadline on the native UEFI kernel."""
from pathlib import Path
import shutil
import subprocess
import time
import tempfile
import sys
need_js='--quickjs' in sys.argv

debug=Path("build/ring3-debug.log")
debug.parent.mkdir(exist_ok=True)
debug.unlink(missing_ok=True)
pairs=[("/usr/share/OVMF/OVMF_CODE_4M.fd","/usr/share/OVMF/OVMF_VARS_4M.fd"),
       ("/usr/share/OVMF/OVMF_CODE.fd","/usr/share/OVMF/OVMF_VARS.fd"),
       ("/usr/share/edk2/x64/OVMF_CODE.4m.fd","/usr/share/edk2/x64/OVMF_VARS.4m.fd")]
code,vars=next((a,b) for a,b in pairs if Path(a).is_file() and Path(b).is_file())
with tempfile.TemporaryDirectory() as tmp:
    writable=Path(tmp)/"vars.fd"
    shutil.copyfile(vars,writable)
    args=["qemu-system-x86_64","-machine","q35","-accel","tcg","-cpu","max","-m","1024","-smp","1",
          "-drive",f"if=pflash,format=raw,unit=0,readonly=on,file={code}",
          "-drive",f"if=pflash,format=raw,unit=1,file={writable}",
          "-cdrom","build/FalconOS.iso","-boot","order=d","-display","none","-vga","std",
          "-serial","none","-monitor","none","-debugcon",f"file:{debug}","-global","isa-debugcon.iobase=0xe9","-no-reboot"]
    proc=subprocess.Popen(args,stderr=subprocess.PIPE,stdout=subprocess.DEVNULL)
    try:
        until=time.monotonic()+120
        while time.monotonic()<until:
            if proc.poll() is not None:raise RuntimeError("UEFI sandbox boot crashed: "+proc.stderr.read().decode(errors="replace")[-600:])
            content=debug.read_bytes() if debug.exists() else b""
            if b"SANDBOX:FAIL" in content or b"IMAGE:FAIL" in content or b"QUICKJS:FAIL" in content:raise AssertionError(repr(content[-1000:]))
            if b"EUR" in content and b"SANDBOX:PASS" in content and b"IMAGE:PASS" in content and (not need_js or b"QUICKJS:PASS" in content):
                print("PASS UEFI CPU tests: CPL3, INT80, illegal opcode, I/O denial, guard and supervisor page faults, NX stack, RO code, timer timeout and kernel recovery")
                print("PASS actual CPL3 PNG, JPEG, lossy and lossless WebP pixel decoding and malformed image rejection")
                if need_js:print("PASS actual CPL3 QuickJS engine, DOM snapshot and timeout")
                break
            time.sleep(.2)
        else:raise TimeoutError("Sandbox markers missing: "+repr(debug.read_bytes()[-1000:] if debug.exists() else b""))
    finally:
        proc.terminate()
        try:proc.communicate(timeout=4)
        except subprocess.TimeoutExpired:proc.kill();proc.communicate()
