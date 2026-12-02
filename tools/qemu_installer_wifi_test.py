"""Drive the actual first-boot wizard through the optional Wi-Fi page.
Uses only a disposable no-disk QEMU instance. Does not emulate real Wi-Fi.
"""
import json
import socket
import time
from PIL import Image

def send_key(monitor,key):
    with socket.socket(socket.AF_UNIX) as sock:
        sock.settimeout(10)
        sock.connect(str(monitor))
        with sock.makefile("rb") as stream:
            greeting=json.loads(stream.readline())
            assert "QMP" in greeting
            def execute(name,ident,args=None):
                cmd={"execute":name,"id":ident}
                if args is not None:
                    cmd["arguments"]=args
                sock.sendall(json.dumps(cmd).encode()+b"\n")
                while True:
                    line=stream.readline()
                    if not line:
                        raise RuntimeError("QMP disconnected")
                    r=json.loads(line)
                    if r.get("id")!=ident:
                        continue
                    if "error" in r:
                        raise RuntimeError(str(r["error"]))
                    if "return" not in r:
                        raise RuntimeError("Missing QMP response")
                    break
            execute("qmp_capabilities","cap")
            execute("send-key","key",{"keys":[{"type":"qcode","data":key}],"hold-time":80})

def send_enter(monitor):
    send_key(monitor,"ret")

def verify_wifi_skip(monitor,debug,proc,capture,shot,devices=False):
    def wait_step(name,timeout=90):
        marker=("SETUP:"+name+"\n").encode()
        until=time.monotonic()+timeout
        while time.monotonic()<until:
            if proc.poll() is not None:
                raise RuntimeError("QEMU exited before "+name)
            if debug.is_file() and marker in debug.read_bytes():
                time.sleep(.4)
                return
            time.sleep(.15)
        raise RuntimeError("Installer step not reached: "+name)
    wait_step("LANG")
    for name in ("THEME","ACCENT","KBD","WIFI"):
        send_enter(monitor)
        wait_step(name)
    capture(monitor,shot)
    with Image.open(shot) as image:
        image.save("dist/FalconOS-Installer-WiFi.png")
    failures=[]
    if devices:
        for key,marker in (("f7",b"WIRED:DHCP-PING-PASS"),("f8",b"AUDIO:PCM-DMA-PASS")):
            send_key(monitor,key)
            until=time.monotonic()+30
            while time.monotonic()<until:
                if proc.poll() is not None:raise RuntimeError("QEMU exited in "+key)
                if marker in debug.read_bytes():break
                if (b"WIRED:FAIL" if key=="f7" else b"AUDIO:FAIL") in debug.read_bytes():
                    failures.append(key+" device test reported failure");break
                time.sleep(.2)
            else:failures.append("missing "+str(marker))
            if marker in debug.read_bytes():print("PASS",marker.decode())
            else:print("FAIL",key,debug.read_bytes()[-2000:].decode(errors="replace"))
            time.sleep(.5)
        capture(monitor,shot)
        with Image.open(shot) as image:image.save("dist/FalconOS-Device-Test.png")
    send_enter(monitor)
    wait_step("DISK")
    capture(monitor,shot)
    with Image.open(shot) as image:
        image.save("dist/FalconOS-Installer-After-WiFi-Skip.png")
    print("PASS: actual installer reaches Wi-Fi and skips to disk selection (no RF test)")
    if failures:raise RuntimeError("; ".join(failures))
