from PIL import Image
from io import BytesIO
from pathlib import Path
import sys
image=Image.new("RGB",(31,19),(227,49,79))
with Path(sys.argv[1]).open("w") as f:
    for name,fmt,opts in [("png","PNG",{}),("jpeg","JPEG",{"quality":95}),("webp","WEBP",{"lossless":True}),("webp_lossy","WEBP",{"quality":95})]:
        data=BytesIO();image.save(data,fmt,**opts)
        f.write("static const u8 fixture_"+name+"[]={"+",".join(str(n) for n in data.getvalue())+"};\n")
