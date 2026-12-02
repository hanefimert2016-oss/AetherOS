"""Actual decoder integration, not signature-only detection."""
from PIL import Image
import pathlib
import subprocess
import tempfile
import struct
with tempfile.TemporaryDirectory() as temp:
    root=pathlib.Path(temp)
    img=Image.new("RGB",(31,19),(227,49,79))
    for name,fmt,opts in [("test.png","PNG",{}),("test.jpg","JPEG",{"quality":95}),("test.webp","WEBP",{"lossless":True}),("lossy.webp","WEBP",{"quality":95})]:
        source=root/name
        img.save(source,fmt,**opts)
        out=root/"out.bin"
        subprocess.run(["build/falco-image-host",str(source),str(out)],check=True,timeout=15)
        data=out.read_bytes()
        assert struct.unpack_from("<II",data)==(31,19)
        assert len(data)==8+31*19*4
        for b,g,r,a in struct.iter_unpack("BBBB",data[8:]):
            assert a==255 and abs(r-227)<9 and abs(g-49)<9 and abs(b-79)<9,(name,r,g,b,a)
        print("PASS real "+name+" pixel decode")
    large=root/"large.png"
    Image.new("RGB",(513,32)).save(large)
    bad=root/"bad.png";bad.write_bytes(b"\x89PNG\r\n\x1a\n"+b"\0"*12)
    for path in [large,bad]:
        assert subprocess.run(["build/falco-image-host",str(path),str(root/"out.bin")],timeout=15).returncode==1
    print("PASS invalid and oversized image rejection")
