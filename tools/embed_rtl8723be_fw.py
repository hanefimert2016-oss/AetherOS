"""Embed exact vendor firmware; never alter/disassemble its bytes."""
import hashlib
import pathlib
import sys
p,out=map(pathlib.Path,sys.argv[1:])
data=p.read_bytes()
blob=hashlib.sha1(b"blob "+str(len(data)).encode()+b"\0"+data).hexdigest()
if blob!="1bb9b9c8cea95689a0d27f9d7c264ad63728dde1" or len(data)!=31762:
    raise SystemExit("Unexpected RTL8723BE firmware; refusing build")
out.parent.mkdir(parents=True,exist_ok=True)
with out.open("w",encoding="ascii") as fd:
    fd.write("/* Unmodified Realtek binary firmware, see firmware license. */\n")
    fd.write("static const unsigned char rtl8723be_vendor_image[] = {\n")
    for offset in range(0,len(data),16):
        fd.write("    "+",".join(f"0x{x:02x}" for x in data[offset:offset+16])+",\n")
    fd.write("};\n")
print("RTL8723BE firmware v36 SHA256:",hashlib.sha256(data).hexdigest())
