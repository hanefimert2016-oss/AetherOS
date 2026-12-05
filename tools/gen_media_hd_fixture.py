#!/usr/bin/env python3
"""Real single-frame AVC Baseline fixture for the ordinary guest file-open path."""
import pathlib, subprocess, sys, tempfile
out=pathlib.Path(sys.argv[1])
with tempfile.TemporaryDirectory() as d:
    mp4=pathlib.Path(d)/"hd.mp4"
    subprocess.run(["ffmpeg","-v","error","-f","lavfi","-i","color=c=red:s=1920x1080:r=60","-frames:v","1","-c:v","libx264","-profile:v","baseline","-pix_fmt","yuv420p","-threads","1","-g","1","-bf","0","-an","-movflags","+faststart","-y",str(mp4)],check=True)
    data=mp4.read_bytes()
if not 0<len(data)<=8192: raise SystemExit(f"HD fixture exceeds guest file limit: {len(data)}")
out.write_text("static const u8 media_fixture_hd[]={\n"+",\n".join(",".join(str(b) for b in data[i:i+24]) for i in range(0,len(data),24))+"\n};\n")
print("Generated real 1920x1080/60 AVC test file",len(data),"bytes")
