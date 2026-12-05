"""Generate checked PE/COFF read-only payloads for FalconBoot.
No runtime filesystem access: all three native identity-linked kernels are
part of the EFI application. Each retains its own linker-resolved addresses.
"""
import sys, subprocess, zlib
from pathlib import Path
b=Path(sys.argv[1])
variants=[("falcon.elf","FALCON-KERNEL.BIN",0x02000000),
          ("falcon-128.elf","falcon-128.bin",0x08000000),
          ("falcon-256.elf","falcon-256.bin",0x10000000)]
asm=['.section .rdata,"dr"']
header=['/* Generated from the exact linked binaries. */',
        'struct embedded_kernel {const uint8_t *bytes; uint64_t base, entry, file_size, mem_size; uint32_t crc;};']
rows=[]
for i,(elf,raw,expected) in enumerate(variants):
    symbols={}
    for line in subprocess.check_output(["nm","-n",str(b/elf)],text=True).splitlines():
        p=line.split()
        if len(p)==3 and p[2] in ("__falcon_kernel_base","__falcon_kernel_end","long_start"):
            symbols[p[2]]=int(p[0],16)
    base=symbols["__falcon_kernel_base"]
    end=symbols["__falcon_kernel_end"]
    entry=symbols["long_start"]
    data=(b/raw).read_bytes()
    mem=(end-base+4095)&~4095
    if not (base==expected and base<=entry<base+len(data)<=end and 0<len(data)<=mem<=224*1024*1024):
        raise ValueError(f"Invalid kernel layout: {elf}: {symbols}, file={len(data)}, memory={mem}")
    name=f"falcon_payload_{i}"
    asm.extend([".balign 16",f".globl {name}",f"{name}:",f'.incbin "{(b/raw).resolve()}"'])
    header.append(f"extern const uint8_t {name}[];")
    rows.append(f" {{{name},0x{base:x}ULL,0x{entry:x}ULL,{len(data)}ULL,{mem}ULL,0x{zlib.crc32(data):08x}u}},")
    print(f"Embedded {elf}: base={base:#x} entry={entry:#x} file={len(data)} RAM={mem}")
header+=["static const struct embedded_kernel embedded_kernels[]={",*rows,"};"]
(b/"embedded-kernels.S").write_text("\n".join(asm)+"\n")
(b/"embedded-kernels.h").write_text("\n".join(header)+"\n")
