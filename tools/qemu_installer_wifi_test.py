"""Drive the actual first-boot wizard through the optional Wi-Fi page.
Uses only a disposable no-disk QEMU instance. Does not emulate real Wi-Fi.
"""
import json
import socket
import time
from PIL import Image

def send_enter(monitor):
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
            execute("send-key","enter",{"keys":[{"type":"qcode","data":"ret"}],"hold-time":80})

def verify_wifi_skip(monitor,debug,proc,capture,shot):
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
    send_enter(monitor)
    wait_step("DISK")
    capture(monitor,shot)
    with Image.open(shot) as image:
        image.save("dist/FalconOS-Installer-After-WiFi-Skip.png")
    print("PASS: actual installer reaches Wi-Fi and skips to disk selection (no RF test)")
