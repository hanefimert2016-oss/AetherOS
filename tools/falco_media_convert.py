#!/usr/bin/env python3
"""Convert a local clip into FalconOS's bounded native RGB565 format.
Requires ffmpeg. Output is exclusively a new file, never a disk/device.
Optional WAV is 48 kHz PCM signed 16-bit stereo, for native AC97 playback."""
import argparse, pathlib, struct, subprocess, tempfile
p=argparse.ArgumentParser(description=__doc__)
p.add_argument("input",type=pathlib.Path);p.add_argument("output",type=pathlib.Path)
p.add_argument("--width",type=int,default=160);p.add_argument("--height",type=int,default=90);p.add_argument("--fps",type=int,default=12)
p.add_argument("--seconds",type=int,default=60);p.add_argument("--wav",type=pathlib.Path)
a=p.parse_args()
if not a.input.is_file() or a.output.suffix.lower()!=".fvid":p.error("Use an existing local video and new .fvid output")
if not(1<=a.width<=320 and 1<=a.height<=180 and 1<=a.fps<=24 and 1<=a.seconds<=600):p.error("Bounds: 320x180, 24 fps, 600 seconds")
if a.output.exists() or a.output.is_symlink() or (a.wav and (a.wav.exists() or a.wav.is_symlink())):p.error("Refuse to overwrite output")
frame=a.width*a.height*2
with tempfile.TemporaryDirectory() as tmp:
    raw=pathlib.Path(tmp)/"clip.rgb"
    subprocess.run(["ffmpeg","-nostdin","-v","error","-i",str(a.input.resolve()),"-t",str(a.seconds),"-an","-vf",f"fps={a.fps},scale={a.width}:{a.height}","-pix_fmt","rgb565le","-f","rawvideo","-y",str(raw)],check=True)
    size=raw.stat().st_size
    if not size or size%frame or size+24>0xfffffe00:raise SystemExit("Invalid or oversized frame stream")
    import shutil
    with a.output.open("xb") as dst,raw.open("rb") as src:
        dst.write(struct.pack("<8sHHHHII",b"FVID1",a.width,a.height,a.fps,0,size//frame,0));shutil.copyfileobj(src,dst,1024*1024)
    if a.wav:
        wave=pathlib.Path(tmp)/"audio.wav"
        subprocess.run(["ffmpeg","-nostdin","-v","error","-i",str(a.input.resolve()),"-t",str(a.seconds),"-vn","-ac","2","-ar","48000","-c:a","pcm_s16le","-y",str(wave)],check=True)
        with a.wav.open("xb") as dst,wave.open("rb") as src:shutil.copyfileobj(src,dst,1024*1024)
print(f"{a.output}: {size//frame} frames, {a.width}x{a.height}, {a.fps} fps")
