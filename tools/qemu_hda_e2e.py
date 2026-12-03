#!/usr/bin/env python3
"""Real HDA controller/codec and PCM WAV output in disposable QEMU.
TCG-only self-test. No physical HDA proof."""
from pathlib import Path
import shutil, subprocess, tempfile, time, wave, struct
def fw(name):
    for root in (Path("/usr/share/OVMF"),Path("/usr/share/edk2/x64")):
        for n in (name+"_4M.fd",name+".fd",name+".4m.fd"):
            p=root/n
            if p.is_file():return p
    raise FileNotFoundError(name)
log=Path("dist/hda-debug.log").resolve()
wav=Path("dist/hda-test.wav").resolve()
for p in (log,wav):
    if p.exists():p.unlink()
with tempfile.TemporaryDirectory() as d:
    var=Path(d)/"vars.fd";shutil.copy(fw("OVMF_VARS"),var)
    cmd=["qemu-system-x86_64","-machine","q35,accel=tcg","-cpu","max","-m","1024","-display","none","-vga","std","-serial","none","-monitor","none","-no-reboot",
         "-drive",f"if=pflash,format=raw,unit=0,readonly=on,file={fw('OVMF_CODE')}",
         "-drive",f"if=pflash,format=raw,unit=1,file={var}",
         "-cdrom","dist/FalconOS-UEFI-x86_64.iso","-boot","order=d",
         "-audiodev",f"wav,id=aud,path={wav}","-device","intel-hda","-device","hda-duplex,audiodev=aud",
         "-debugcon",f"file:{log}","-global","isa-debugcon.iobase=0xe9"]
    with (Path(d)/"stderr.txt").open("wb") as err:
        proc=subprocess.Popen(cmd,stdout=subprocess.DEVNULL,stderr=err)
        try:
            end=time.monotonic()+90
            while time.monotonic()<end:
                raw=log.read_bytes() if log.exists() else b""
                if b"HDA:PCM-FAIL" in raw:raise AssertionError("HDA controller/codec test failed")
                if b"HDA:PCM-PASS" in raw:break
                if proc.poll() is not None:raise RuntimeError("QEMU exited")
                time.sleep(.25)
            else:raise TimeoutError("No HDA selftest result")
            time.sleep(1)
        finally:
            proc.terminate()
            try:proc.wait(5)
            except subprocess.TimeoutExpired:proc.kill();proc.wait()
with wave.open(str(wav),"rb") as f:
    assert f.getsampwidth()==2 and f.getframerate()>0
    pcm=f.readframes(f.getnframes())
    nonzero=sum(x!=0 for (x,) in struct.iter_unpack("<h",pcm))
    assert nonzero>1000,nonzero
print("PASS: Intel HDA controller, codec route, DMA completion and",nonzero,"nonzero recorded PCM samples")
