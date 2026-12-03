#!/usr/bin/env python3
"""Boot the actual FalconBoot EFI from disposable GPT NVMe/AHCI disk images.
No CD-ROM, no raw devices, no writes to a host disk or NVRAM. Tests firmware
boot and preboot disk observation, not post-ExitBootServices SSD I/O."""
import pathlib, shutil, struct, subprocess, tempfile, time, uuid, zlib
P=pathlib.Path
def firmware(name):
    for root in (P("/usr/share/OVMF"),P("/usr/share/edk2/x64")):
        for fn in (name+"_4M.fd",name+".fd",name+".4m.fd"):
            p=root/fn
            if p.is_file():return p
    raise FileNotFoundError(name)
def make_disk(path,esp):
    size=esp.stat().st_size
    if not size or size%512 or size>256*1024*1024:raise ValueError("Invalid ESP size")
    start=2048;last=start+size//512-1;blocks=last+2049
    mbr=bytearray(512);struct.pack_into("<B3sB3sII",mbr,446,0,b"\x00\x02\x00",0xee,b"\xff\xff\xff",1,blocks-1);mbr[510:]=b"\x55\xaa"
    table=bytearray(128*128)
    struct.pack_into("<16s16sQQQ72s",table,0,uuid.UUID("c12a7328-f81f-11d2-ba4b-00a0c93ec93b").bytes_le,uuid.uuid4().bytes_le,start,last,0,"FalconOS EFI".encode("utf-16le"))
    disk_guid=uuid.uuid4().bytes_le
    def header(here,other,entries):
        h=bytearray(512)
        struct.pack_into("<8sIIIIQQQQ16sQIII",h,0,b"EFI PART",0x10000,92,0,0,here,other,34,blocks-34,disk_guid,entries,128,128,zlib.crc32(table))
        struct.pack_into("<I",h,16,zlib.crc32(h[:92]));return h
    with path.open("xb") as f:
        f.truncate(blocks*512);f.seek(0);f.write(mbr);f.write(header(1,blocks-1,2));f.write(table)
        f.seek(start*512)
        with esp.open("rb") as src:shutil.copyfileobj(src,f)
        f.seek((blocks-33)*512);f.write(table);f.write(header(blocks-1,1,blocks-33))
def run(kind,base):
    img=base/(kind+".img");make_disk(img,P("build/iso/falcon-esp.img"))
    vars=base/(kind+"-vars.fd");shutil.copy(firmware("OVMF_VARS"),vars)
    log=P("dist")/("ssd-"+kind+".log")
    if log.exists():log.unlink()
    dev="nvme,serial=FALCONOS-TEST,drive=ssd,bootindex=1" if kind=="nvme" else "ide-hd,drive=ssd,bus=ide.0,bootindex=1"
    cmd=["qemu-system-x86_64","-machine","q35,accel=tcg","-m","1024","-cpu","max","-display","none","-vga","std","-serial","none","-monitor","none","-no-reboot",
         "-drive",f"if=pflash,format=raw,unit=0,readonly=on,file={firmware('OVMF_CODE')}",
         "-drive",f"if=pflash,format=raw,unit=1,file={vars}",
         "-drive",f"if=none,format=raw,id=ssd,file={img}","-device",dev,"-boot","order=c",
         "-debugcon",f"file:{log.resolve()}","-global","isa-debugcon.iobase=0xe9"]
    with open(base/(kind+".err"),"wb") as err:
        proc=subprocess.Popen(cmd,stdout=subprocess.DEVNULL,stderr=err)
        try:
            deadline=time.monotonic()+90
            while time.monotonic()<deadline:
                if proc.poll() is not None:raise RuntimeError(kind+" QEMU exited")
                raw=log.read_bytes() if log.exists() else b""
                if all(x in raw for x in (b"FALCONBOOT/1 KERNEL CRC32 OK",b"FALCONBOOT NATIVE ABI ACCEPTED",b"FIRMWARE:DISKS ",("FIRMWARE:DISK "+kind.upper()).encode())):
                    print("PASS:",kind,"real GPT/ESP firmware boot, kernel handoff and matching disk inventory",flush=True);return
                time.sleep(.5)
            raise TimeoutError(kind+" disk boot/inventory not confirmed: "+repr(raw[-600:]))
        finally:
            proc.terminate()
            try:proc.wait(5)
            except subprocess.TimeoutExpired:proc.kill();proc.wait()
with tempfile.TemporaryDirectory() as t:
    for kind in ("nvme","sata"):run(kind,P(t))
