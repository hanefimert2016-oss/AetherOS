#!/usr/bin/env python3
"""Build verified freestanding codecs without Make/shell variable expansion."""
from pathlib import Path
import subprocess, sys
b=Path(sys.argv[1])
src=b/"media-codecs"
obj=b/"codec-obj"
obj.mkdir(exist_ok=True)
for p in obj.glob("*.o"):
    p.unlink()
flags=["-std=gnu11","-O2","-DNDEBUG","-U_FORTIFY_SOURCE","-D_FORTIFY_SOURCE=0","-DESP8266","-DUSE_DEFAULT_STDLIB","-ffreestanding","-fno-builtin","-fno-pie","-fno-stack-protector","-fno-asynchronous-unwind-tables","-mno-red-zone","-mno-avx","-ffunction-sections","-fdata-sections","-Iworkers","-Iworkers/codec_compat",f"-I{src/'h264'}",f"-I{src/'aac'}"]
for folder in ("h264","aac"):
    files=sorted((src/folder).glob("*.c"))
    if not files:raise SystemExit("Missing pinned codec sources: "+folder)
    for p in files:
        subprocess.run(["gcc",*flags,"-c",str(p),"-o",str(obj/(folder+"_"+p.stem+".o"))],check=True)
subprocess.run(["gcc",*flags,"-c","workers/falco_avc_aac_decode.c","-o",str(obj/"falco_avc_aac_decode.o")],check=True)
