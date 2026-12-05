"""Drive the actual first-boot wizard through the optional Wi-Fi page.
Uses only a disposable no-disk QEMU instance. Does not emulate real Wi-Fi.
"""
import json
import socket
import time
from PIL import Image

def command(monitor,name,args):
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
            execute(name,"action",args)

def send_key(monitor,key):
    command(monitor,"send-key",{"keys":[{"type":"qcode","data":key}],"hold-time":80})

def click_right(monitor):
    for down in (True,False):
        command(monitor,"input-send-event",{"events":[{"type":"btn","data":{"button":"right","down":down}}]})
        time.sleep(.2)

def send_enter(monitor):
    send_key(monitor,"ret")

def verify_wifi_skip(monitor,debug,proc,capture,shot,devices=False,media_test=False,codedium_ui_test=False):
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

    # Finish the same no-disk, disposable VM. Explicitly create a
    # passwordless test account: initial login must be genuine.
    send_enter(monitor)
    wait_step("NAME")
    for ch in "falcon":
        send_key(monitor,ch)
        time.sleep(.18)
    send_enter(monitor)
    wait_step("PASS")
    send_enter(monitor)
    wait_step("PASS2")
    send_enter(monitor)
    wait_step("MORE")
    send_enter(monitor)
    def wait_marker(marker,offset=0,timeout=30,reject=None):
        until=time.monotonic()+timeout
        while time.monotonic()<until:
            if proc.poll() is not None:
                raise RuntimeError("QEMU exited before "+str(marker))
            recent=debug.read_bytes()[offset:]
            if reject is not None and reject in recent:
                capture(monitor,shot)
                with Image.open(shot) as image:image.save("dist/FalconOS-Market-Failure.png")
                raise RuntimeError("Native operation explicitly failed: "+str(reject)+" log "+recent[-1200:].decode(errors="replace"))
            if marker in recent:
                time.sleep(.35)
                return
            time.sleep(.15)
        raise RuntimeError("Desktop marker missing: "+str(marker)+" log "+debug.read_bytes()[-300:].decode(errors="replace"))
    wait_marker(b"SHELL:DESKTOP\n",timeout=90)
    capture(monitor,shot)
    with Image.open(shot) as image:
        image.save("dist/FalconOS-Desktop.png")
    if media_test:
        # Seed real local PNG/FVID bytes in this disposable VM; use normal
        # guest terminal file-open commands and inspect actual framebuffers.
        def type_media(s):
            for ch in s:
                send_key(monitor,{" ":"spc",".":"slash"}.get(ch,ch))
                time.sleep(.12)
        def check_colors(filename,targets,timeout=15):
            # A guest "open" marker precedes its actual framebuffer commit.
            # QEMU TCG may still expose the old terminal frame for several
            # seconds. Poll the actual pixels, never lower the threshold.
            deadline=time.monotonic()+timeout
            counts=[]
            while time.monotonic()<deadline:
                if proc.poll() is not None:raise RuntimeError("QEMU exited before "+filename)
                capture(monitor,shot)
                with Image.open(shot) as frame:
                    frame.save("dist/"+filename)
                    hist=frame.convert("RGB").resize((480,270),Image.Resampling.NEAREST).getcolors(480*270)
                    assert hist is not None
                    counts=[sum(n for n,c in hist if max(abs(c[i]-target[i]) for i in range(3))<=12) for target in targets]
                if all(n>1000 for n in counts):
                    print("PASS framebuffer colors",filename,counts,flush=True)
                    return
                time.sleep(.12)
            raise AssertionError((filename,targets,counts))
        send_key(monitor,"f2");time.sleep(.55)
        type_media("terminal");offset=len(debug.read_bytes());send_enter(monitor)
        wait_marker(b"zFn1",offset,timeout=30)
        type_media("mediatest");offset=len(debug.read_bytes());send_enter(monitor)
        wait_marker(b"MEDIA:FIXTURES-READY\n",offset)
        type_media("view mediatest.png");offset=len(debug.read_bytes());send_enter(monitor)
        wait_marker(b"MEDIA:PHOTO-OPEN\n",offset)
        check_colors("FalconOS-Photos-PNG.png",[(227,49,79),(28,160,205)])
        send_key(monitor,"esc");time.sleep(.6)
        type_media("video mediatest.fvid");offset=len(debug.read_bytes());send_enter(monitor)
        wait_marker(b"MEDIA:FRAME 0\n",offset,timeout=30)
        check_colors("FalconOS-Video-Frame-0.png",[(248,0,0)],timeout=4)
        wait_marker(b"MEDIA:FRAME 4\n",offset,timeout=25)
        check_colors("FalconOS-Video-Frame-4.png",[(0,0,248)],timeout=4)
        send_key(monitor,"esc");time.sleep(.5)
        type_media("video hdtest.mp4");offset=len(debug.read_bytes());send_enter(monitor)
        wait_marker(b"MEDIA:HD-OPEN\n",offset,timeout=60)
        check_colors("FalconOS-Video-1080p.png",[(248,0,0)],timeout=30)
        send_key(monitor,"s");time.sleep(.2)
        send_key(monitor,"esc");time.sleep(.35);send_key(monitor,"esc");time.sleep(.35)
        print("PASS: real PNG, advancing FVID frames, and isolated 1920x1080 AVC frame rendered in QEMU")
    if codedium_ui_test:
        # Exercise ordinary keyboard-driven CodeDium template, in-memory
        # package builder and native GUI. The real progress fill must change.
        send_key(monitor,"f2");time.sleep(.65)
        mark=len(debug.read_bytes())
        for ch in "codedium":
            send_key(monitor,ch);time.sleep(.12)
        send_enter(monitor)
        wait_marker(b"CODEDIUM:EDITOR-READY",mark,timeout=30)
        send_key(monitor,"f11");time.sleep(.4)
        mark=len(debug.read_bytes());send_key(monitor,"f11")
        wait_marker(b"CODEDIUM:TEMPLATE-LOADED",mark)
        capture(monitor,shot)
        with Image.open(shot) as image:image.save("dist/FalconOS-CodeDium-GUI-Designer.png")
        mark=len(debug.read_bytes());send_key(monitor,"f9")
        wait_marker(b"PKG:FAPP-LAUNCHED\n",mark)
        def ui_pixels(name):
            capture(monitor,shot)
            with Image.open(shot) as image:
                image.save("dist/"+name)
                rgb=image.convert("RGB")
                hist=rgb.getcolors(rgb.width*rgb.height)
                assert hist is not None
                counts={c:n for n,c in hist}
                assert counts.get((16,24,32),0)>20000,"Native dashboard background absent"
                assert counts.get((25,37,49),0)>20000,"Native cards absent"
                return counts.get((45,212,191),0)
        before=ui_pixels("FalconOS-CodeDium-Dashboard-Before.png")
        mark=len(debug.read_bytes());send_enter(monitor)
        wait_marker(b"CODEDIUM:UI-ACTION-OK\n",mark)
        after=ui_pixels("FalconOS-CodeDium-Dashboard-After.png")
        assert after-before>200,(before,after,"Progress bar did not grow")
        send_key(monitor,"tab");time.sleep(.5)
        ui_pixels("FalconOS-CodeDium-Actions.png")
        send_key(monitor,"esc");time.sleep(.5)
        # Restore editor text without saving/publishing the template.
        command(monitor,"send-key",{"keys":[{"type":"qcode","data":"ctrl"},{"type":"qcode","data":"z"}],"hold-time":80})
        time.sleep(.35)
        # Exercise the designer's keyboard palette and the real guest editor.
        command(monitor,"send-key",{"keys":[{"type":"qcode","data":"ctrl"},{"type":"qcode","data":"d"}],"hold-time":80})
        time.sleep(.5)
        for component in ("3","4"):
            mark=len(debug.read_bytes());send_key(monitor,component)
            wait_marker(b"CODEDIUM:DESIGN-UPDATED",mark)
        capture(monitor,shot)
        with Image.open(shot) as image:image.save("dist/FalconOS-CodeDium-Visual-Designer.png")
        mark=len(debug.read_bytes());send_key(monitor,"f9")
        wait_marker(b"PKG:FAPP-LAUNCHED\n",mark)
        send_key(monitor,"f4")
        for ch in "abc":
            mark=len(debug.read_bytes());send_key(monitor,ch)
            wait_marker(b"CODEDIUM:TEXT-EDITED\n",mark)
        capture(monitor,shot)
        with Image.open(shot) as image:image.save("dist/FalconOS-CodeDium-Text-Canvas.png")
        send_enter(monitor);time.sleep(.2)
        send_key(monitor,"esc");time.sleep(.4)
        send_key(monitor,"esc");time.sleep(.3)
        send_key(monitor,"esc");time.sleep(.6)
        print("PASS: CodeDium SDK 1.4 designer palette and native text input")
        print("PASS: CodeDium SDK 1.3 GUI preview, native dashboard and user action changed rendered live progress")
    # QMP button events must traverse the guest PS/2 device. A real right
    # click on unused desktop (the pointer starts in the middle) opens menu.
    offset=len(debug.read_bytes())
    click_right(monitor)
    wait_marker(b"SHELL:MENU\n",offset)
    capture(monitor,shot)
    with Image.open(shot) as image:
        image.save("dist/FalconOS-Desktop-Menu.png")
    # Choose Settings in the actual context menu, then use the launcher
    # to open Files as a second window. Assert actual WM slot counts.
    send_key(monitor,"down")
    time.sleep(.25)
    offset=len(debug.read_bytes())
    send_enter(monitor)
    wait_marker(b"zDn1",offset)
    send_key(monitor,"f2")
    time.sleep(.55)
    offset=len(debug.read_bytes())
    send_enter(monitor)
    wait_marker(b"zBn2",offset)
    capture(monitor,shot)
    with Image.open(shot) as image:
        image.save("dist/FalconOS-Desktop-Two-Windows.png")
    offset=len(debug.read_bytes())
    send_key(monitor,"f3")
    wait_marker(b"SHELL:OVERVIEW\n",offset)
    capture(monitor,shot)
    with Image.open(shot) as image:
        image.save("dist/FalconOS-Desktop-Overview.png")
    print("PASS: actual first-boot desktop, PS/2 right-click menu, two native windows and overview")
    if devices:
        send_key(monitor,"f3")
        time.sleep(.4)
        send_key(monitor,"f2")
        time.sleep(.4)
        for ch in "store":
            send_key(monitor,ch);time.sleep(.14)
        offset=len(debug.read_bytes())
        send_enter(monitor)
        # Store can reuse a verified catalog already loaded by desktop or
        # Settings. Wait for its actual window, then deliberately refresh
        # via the normal F5 action. Never accept a stale PASS marker.
        wait_marker(b"zCn",offset,timeout=100)
        offset=len(debug.read_bytes())
        send_key(monitor,"f5")
        wait_marker(b"MARKET:CATALOG-PASS\n",offset,timeout=100,reject=b"MARKET:CATALOG-FAIL\n")
        capture(monitor,shot)
        with Image.open(shot) as image:image.save("dist/FalconOS-Discover-Live.png")
        offset=len(debug.read_bytes())
        send_enter(monitor)
        wait_marker(b"MARKET:INSTALL-PASS\n",offset,timeout=100,reject=b"MARKET:INSTALL-FAIL\n")
        offset=len(debug.read_bytes())
        send_enter(monitor)
        wait_marker(b"PKG:FAPP-LAUNCHED\n",offset,timeout=30)
        capture(monitor,shot)
        with Image.open(shot) as image:image.save("dist/FalconOS-Downloaded-App.png")
        print("PASS: real native TLS GitHub catalog, SHA-256 checked FAPP install, app launch")
        # Use a different known package from the live reviewed catalog.
        send_key(monitor,"f2");time.sleep(.5)
        for ch in "browser":send_key(monitor,ch);time.sleep(.12)
        send_enter(monitor);time.sleep(.6)
        send_key(monitor,"f4");time.sleep(.3)
        url="raw.githubusercontent.com/hanefimert2016-oss/FalconOS-Marketplace/main/site/native/hello-world-v1.0.0.app.pkg"
        # The default Turkish installer selects TR-Q. QMP qcodes name
        # physical US key positions, not the characters produced by TR-Q.
        # TR-Q period=slash position, hyphen=equal position, slash=Shift+7.
        special={".":("slash",False),"/":("7",True),"-":("equal",False)}
        for ch in url:
            qcode,shift=special.get(ch,(ch.lower(),ch.isupper()))
            keys=[{"type":"qcode","data":"shift"}] if shift else []
            keys.append({"type":"qcode","data":qcode})
            command(monitor,"send-key",{"keys":keys,"hold-time":80})
            time.sleep(.15)
        capture(monitor,shot)
        with Image.open(shot) as image:image.save("dist/FalconOS-Browser-URL.png")
        offset=len(debug.read_bytes());send_enter(monitor)
        try:
            wait_marker(b"PKG:HTTPS-DOWNLOADED\n",offset,timeout=100)
        except RuntimeError:
            capture(monitor,shot)
            with Image.open(shot) as image:image.save("dist/FalconOS-Browser-Download-Failure.png")
            raise
        capture(monitor,shot)
        with Image.open(shot) as image:image.save("dist/FalconOS-Browser-Download.png")
        offset=len(debug.read_bytes());send_enter(monitor)
        wait_marker(b"PKG:SETUP-OPEN\n",offset)
        capture(monitor,shot)
        with Image.open(shot) as image:image.save("dist/FalconOS-Package-Setup.png")
        offset=len(debug.read_bytes());send_key(monitor,"f8")
        wait_marker(b"PKG:CATALOG-LOCAL-INSTALL\n",offset,timeout=60)
        wait_marker(b"PKG:FAPP-LAUNCHED\n",offset)
        capture(monitor,shot)
        with Image.open(shot) as image:image.save("dist/FalconOS-Browser-Installed-App.png")
        print("PASS: real browser HTTPS .app.pkg -> Downloads -> Setup -> catalog SHA-256 install -> FAPP window")
        # Real live external website, same normal browser navigation as a user.
        # This is a separate result from the boot and package tests.
        import re
        from pathlib import Path
        result={"status":"FAIL","url":"https://falconos.tech/"}
        try:
            # Return to the existing browser window via its known app launcher.
            # Escape the package window/overlay before opening the launchpad.
            send_key(monitor,"esc");time.sleep(.35)
            send_key(monitor,"f2");time.sleep(.8)
            for ch in "browser":send_key(monitor,ch);time.sleep(.18)
            send_enter(monitor);time.sleep(1)
            send_key(monitor,"f9");time.sleep(.35)
            send_key(monitor,"f4");time.sleep(.35)
            for ch in "falconos.tech":
                qcode,shift=special.get(ch,(ch,False))
                keys=[{"type":"qcode","data":"shift"}] if shift else []
                keys.append({"type":"qcode","data":qcode})
                command(monitor,"send-key",{"keys":keys,"hold-time":80})
                time.sleep(.15)
            offset=len(debug.read_bytes());send_enter(monitor)
            # A definite native HTTPS failure is a failing result immediately,
            # not a 100-second wait for a CSS marker that can never arrive.
            deadline=time.monotonic()+100
            while time.monotonic()<deadline:
                raw=debug.read_bytes()[offset:]
                if b"FALCO:CSS rules=" in raw:break
                if any(tag in raw for tag in (b"FALCON_NATIVE_HTTPS_FAIL",b"FALCO:TIMEOUT",b"FALCO:CANCELLED")):
                    raise AssertionError("Actual native browser navigation failed: "+raw[-2000:].decode("ascii",errors="replace"))
                if proc.poll() is not None:raise RuntimeError("QEMU exited during native browser navigation")
                time.sleep(.25)
            else:raise TimeoutError("No native browser result: "+debug.read_bytes()[offset:][-2000:].decode("ascii",errors="replace"))
            time.sleep(2)
            raw=debug.read_bytes()[offset:].decode("ascii",errors="replace")
            match=re.search(r"FALCO:CSS rules=(\d+) resources=(\d+) background=([0-9a-fA-F]+) h1_px=(\d+) heading_bg=([0-9a-fA-F]+) h1_opacity=(\d+) h1_box=(\d+) h1_y=(\d+)",raw)
            if not match:raise AssertionError("No actual computed style report")
            rules,resources,bg,title=int(match[1]),int(match[2]),int(match[3],16),int(match[4])
            heading_bg,opacity,valid,y=int(match[5],16),int(match[6]),int(match[7]),int(match[8])
            script_match=re.search(r"FALCO:PAGE-SCRIPTS css=(\d+) js=(\d+) modules=(\d+)",raw)
            result["script_errors"]=dict(zip(("css","js","modules"),map(int,script_match.groups()))) if script_match else None
            result["native_fetch"]="PASS" if "FALCO:LIVE-FETCH-PASS" in raw else "FAIL"
            result["native_fetch_started"]="FALCO:LIVE-FETCH-START" in raw
            result["native_fetch_details"]=re.findall(r"FALCO:MODULE-DETAIL ([^\r\n]+)",raw)[-48:]
            result["script_failures"]=re.findall(r"FALCO:(?:SCRIPT-FAILED|MODULE-FAIL) ([^\r\n]+)",raw)[-32:]
            print("FALCO NATIVE FETCH",json.dumps({k:v for k,v in result.items() if k.startswith("native_fetch")}))
            result.update(rules=rules,resources=resources,document_background=f"#{bg:06x}",heading_background=f"#{heading_bg:06x}",h1_px=title,h1_opacity=opacity,h1_box=valid,h1_y=y)
            # The live page has a LIGHT document canvas and a DARK hero.
            # Validate the real first laid-out heading and its own painted
            # ancestor background, not the unrelated body color.
            if rules<1 or resources<1 or max((heading_bg>>16)&255,(heading_bg>>8)&255,heading_bg&255)>90 or title<48 or opacity<200 or not valid:
                raise AssertionError("Live hero failed: dark heading background, responsive font, non-hidden layout required")
            # Verify actual guest framebuffer text, including the hero
            # headline, description and first CTA link. Preserve the initial
            # frame; scroll with real input only when content is below it.
            def verify_pixels(raw,im,kind,target=None,prefix='FalconOS-Falco',require_dark=True):
                if target is None:target=result
                match=re.search(r"FALCO:"+kind+r"-PAINT (\d+) (\d+) (\d+) (\d+) (\d+) (\d+) (\d+) (\d+) (\d+)",raw)
                if not match:return False
                x1,y1,x2,y2,fg,vx,vy,vw,vh=map(int,match.groups())
                if not (vx<=x1<x2<=vx+vw and vy<=y1<y2<=vy+vh and x2<=im.width and y2<=im.height):
                    return False
                crop=im.crop((x1,y1,x2,y2)).convert("RGB")
                color=((fg>>16)&255,(fg>>8)&255,fg&255)
                pixels=crop.load();matches=[];contrast=0;dark=0
                for yy in range(crop.height):
                    for xx in range(crop.width):
                        c=pixels[xx,yy];delta=max(abs(c[k]-color[k]) for k in range(3))
                        if max(c)<105:dark+=1
                        if delta>=85:contrast+=1
                        if delta<=38:matches.append((xx,yy))
                area=crop.width*crop.height;coverage=len(matches)/area
                span=(max(p[0] for p in matches)-min(p[0] for p in matches)) if matches else 0
                rows=len({p[1] for p in matches})
                minimum=100 if kind=="HEADING" else 15
                valid=(len(matches)>=minimum and .008<=coverage<=.85 and contrast>=area*.20 and span>=crop.width*.35 and rows>=4 and (kind!="HEADING" or not require_dark or dark>=area*.20))
                if valid:
                    target[kind.lower()+"_pixels"]=len(matches)
                    target[kind.lower()+"_paint_box"]=[x1,y1,x2,y2]
                    target[kind.lower()+"_pixel_coverage"]=round(coverage,4)
                    crop.save("dist/"+prefix+"-"+kind.title()+"-Crop.png")
                return valid
            capture(monitor,shot)
            with Image.open(shot) as image:
                first=image.convert("RGB")
                first.save("dist/FalconOS-Falco-First-Viewport.png")
            if not verify_pixels(raw,first,"HEADING"):
                raise AssertionError("First viewport has no validated high-contrast heading glyphs")
            paragraph=verify_pixels(raw,first,"PARAGRAPH")
            link=verify_pixels(raw,first,"LINK")
            for step in range(16):
                if paragraph and link:break
                mark=len(debug.read_bytes());send_key(monitor,"down");time.sleep(.4)
                capture(monitor,shot)
                with Image.open(shot) as image:current=image.convert("RGB")
                current_log=debug.read_bytes()[mark:].decode("ascii",errors="replace")
                if not paragraph:paragraph=verify_pixels(current_log,current,"PARAGRAPH")
                if not link:link=verify_pixels(current_log,current,"LINK")
                if paragraph and link:
                    current.save("dist/FalconOS-Falco-Scrolled-Content.png")
                    break
            if not paragraph or not link:
                raise AssertionError("Missing visible real paragraph/CTA glyphs after scrolling")
            result["first_viewport_heading"]=True
            result["visible_description"]=paragraph
            result["visible_link"]=link
            result["status"]="PASS"
        except Exception as error:
            result["error"]=str(error)
        finally:
            capture(monitor,shot)
            with Image.open(shot) as image:image.save("dist/FalconOS-Falco-Final-Viewport.png")
            first=Path("dist/FalconOS-Falco-First-Viewport.png")
            if first.is_file():
                with Image.open(first) as image:image.save("dist/FalconOS-Falco-Live-Website.png")
            else:
                with Image.open(shot) as image:image.save("dist/FalconOS-Falco-Live-Website.png")
            Path("dist/Falco-Live-Visual-Result.json").write_text(json.dumps(result,indent=2))
        print("FALCO LIVE VISUAL",json.dumps(result))

        heavy={"url":"https://github.com/","status":"FAIL","visual_status":"FAIL"}
        try:
            send_key(monitor,"f4");time.sleep(.25)
            for ch in "github.com":
                qcode,shift=special.get(ch,(ch,False))
                keys=[{"type":"qcode","data":"shift"}] if shift else []
                keys.append({"type":"qcode","data":qcode})
                command(monitor,"send-key",{"keys":keys,"hold-time":80});time.sleep(.10)
            offset=len(debug.read_bytes());send_enter(monitor)
            deadline=time.monotonic()+480
            while time.monotonic()<deadline:
                raw=debug.read_bytes()[offset:].decode("ascii",errors="replace")
                match=re.search(r"FALCO:HEAVY nodes=(\d+) limits=(\d+) main=(\d+) node=(\d+) depth=(\d+) css=(\d+) script=(\d+) resource=(\d+) css_failed=(\d+) js_failed=(\d+) modules=(\d+) module_loaded=(\d+) module_dependencies=(\d+)",raw)
                if match:
                    heavy.update(nodes=int(match[1]),limits=int(match[2]),main=bool(int(match[3])))
                    heavy.update(dict(zip(("node_limit","depth_limit","css_limit","script_limit","resource_limit","css_failed","js_failed","unsupported_modules","modules_loaded","module_dependencies"),map(int,match.groups()[3:]))))
                    heavy["document_status"]="PASS" if heavy["main"] and not heavy["limits"] else "PARTIAL"
                    heavy["script_status"]="PASS" if heavy["document_status"]=="PASS" and not any(heavy[k] for k in ("css_failed","js_failed","unsupported_modules")) else "PARTIAL"
                    heavy["long_load_continued"]="FALCO:STILL-LOADING-AFTER-60S" in raw
                    heavy["js_heap_budgets_mib"]=sorted(set(map(int,re.findall(r"FALCO:HEAP js_mib=(\d+)",raw))))
                    heavy["module_failures"]=re.findall(r"FALCO:MODULE-FAIL ([^\r\n]+)",raw)[:32]
                    heavy["module_details"]=re.findall(r"FALCO:MODULE-DETAIL ([^\r\n]+)",raw)[-96:]
                    break
                if any(tag in raw for tag in ("FALCON_NATIVE_HTTPS_FAIL","FALCO:TIMEOUT","FALCO:CANCELLED")):
                    raise RuntimeError("Live GitHub navigation failed: "+raw[-1200:])
                time.sleep(.3)
            else:
                heavy["last_debug"]=raw[-4000:]
                mark=len(debug.read_bytes());send_key(monitor,"esc")
                wait_marker(b"FALCO:CANCELLED",mark,timeout=45)
                raise TimeoutError("CI budget expired; guest Escape cancellation verified")
            # Do not capture a loading overlay or the previous website.
            deadline=time.monotonic()+30
            while time.monotonic()<deadline:
                raw=debug.read_bytes()[offset:].decode("ascii",errors="replace")
                frame=re.search(r"FALCO:GITHUB-FRAME rules=(\d+) scroll=(\d+)",raw)
                if frame:break
                if proc.poll() is not None:raise RuntimeError("QEMU exited before GitHub paint")
                time.sleep(.2)
            else:raise TimeoutError("No completed GitHub draw pass")
            heavy["painted_css_rules"]=int(frame[1]);heavy["first_viewport_scroll"]=int(frame[2])
            time.sleep(.7)
            capture(monitor,shot)
            with Image.open(shot) as image:first_github=image.convert("RGB")
            first_github.save("dist/FalconOS-GitHub-Rendered-Viewport.png")
            heavy["visual_status"]="PASS" if int(frame[1])>0 and int(frame[2])==0 and verify_pixels(raw,first_github,"HEADING",target=heavy,prefix="FalconOS-GitHub",require_dark=False) else "FAIL"
            heavy["status"]="PASS" if heavy["script_status"]=="PASS" and heavy["visual_status"]=="PASS" else "PARTIAL"
            if heavy["visual_status"]=="PASS":first_github.save("dist/FalconOS-GitHub-Heavy-Page.png")
            else:heavy["visual_error"]="GitHub first viewport lacks verified visible hero heading pixels"
        except Exception as error:
            heavy["error"]=str(error)
        finally:
            if heavy["visual_status"]!="PASS":
                capture(monitor,shot)
                with Image.open(shot) as image:image.save("dist/FalconOS-GitHub-Failed-Viewport.png")
            Path("dist/Falco-GitHub-Result.json").write_text(json.dumps(heavy,indent=2))
        print("FALCO GITHUB LIVE",json.dumps(heavy))

        cache_test={"status":"FAIL"}
        try:
            def ctrl(key):
                # Separate down/up events with a real held modifier. The
                # guest also snapshots modifier state for every queued key.
                def ev(k,down):
                    command(monitor,"input-send-event",{"events":[{"type":"key","data":{"key":{"type":"qcode","data":k},"down":down}}]})
                ev("ctrl",True);time.sleep(.12)
                ev(key,True);time.sleep(.18);ev(key,False);time.sleep(.12)
                ev("ctrl",False);time.sleep(.4)
            # First clear any download overlay left over from earlier tests
            # by opening a new tab via the global browser shortcut.
            baseline="live-github"
            if heavy["status"]!="PASS":
                baseline="native-fixture-after-live-failure"
                mark=len(debug.read_bytes());send_key(monitor,"f8")
                wait_marker(b"FALCO:MODERN-JS-PASS",mark,timeout=35)
                wait_marker(b"FALCO:NATIVE-HEAP-96MIB-PASS",mark,timeout=35)
                wait_marker(b"FALCO:HEAVY nodes=",mark,timeout=35)
            mark=len(debug.read_bytes());ctrl("t")
            wait_marker(b"FALCO:TAB cached=0 slot=1",mark,timeout=20)
            mark=len(debug.read_bytes());send_key(monitor,"f8")
            wait_marker(b"FALCO:MODERN-JS-PASS",mark,timeout=35)
            wait_marker(b"FALCO:NATIVE-HEAP-96MIB-PASS",mark,timeout=35)
            wait_marker(b"FALCO:HEAVY nodes=",mark,timeout=35)
            offset=len(debug.read_bytes())
            for number,slot in (("1",0),("2",1),("1",0)):
                mark=len(debug.read_bytes());ctrl(number)
                wait_marker(("FALCO:TAB cached=1 slot="+str(slot)).encode(),mark,timeout=15)
            raw=debug.read_bytes()[offset:].decode("ascii",errors="replace")
            switches=re.findall(r"FALCO:TAB cached=(\d+) slot=(\d+) scroll=(\d+)",raw)
            assert len(switches)==3 and all(s[0]=="1" for s in switches),raw
            assert switches[0][1]==switches[2][1]!=switches[1][1] and switches[0][2]==switches[2][2],raw
            assert "FALCO:NAVIGATION" not in raw,raw
            cache_test={"status":"PASS","baseline":baseline,"switches":switches,"network_navigation_count":0,"modern_module":"PASS","native_heap_96mib":"PASS"}
        except Exception as error:
            cache_test["error"]=str(error)
        finally:
            capture(monitor,shot)
            with Image.open(shot) as image:image.save("dist/FalconOS-Cached-Tabs.png")
            Path("dist/Falco-Tab-Cache-Result.json").write_text(json.dumps(cache_test,indent=2))
        print("FALCO TAB CACHE",json.dumps(cache_test))

        # One explicit maintainer-authorized public REVIEW (not a release).
        # A private admin-created test fixture is injected through the SAME
        # F10 GUI used by customers. It is never logged or included in dist/.
        import os
        review_result={"status":"SKIPPED","reason":"No authorized live fixture"}
        fixture_path=os.environ.get("FALCON_REVIEW_FIXTURE")
        if fixture_path and Path(fixture_path).is_file():
            fixture=json.loads(Path(fixture_path).read_text())
            if fixture.get("status")=="EXISTING":
                review_result={"status":"EXISTING","issue":fixture["issue"],"sha256":fixture["digest"]}
            elif fixture.get("status")=="READY":
                review_result={"status":"FAIL","sha256":fixture["digest"]}
                code=fixture["code"]
                # Do not capture any frame while the review code is being entered.
                try:
                    def type_ascii(s):
                        for ch in s:
                            if ch=="\n":send_enter(monitor)
                            else:
                                table={"-":("equal",False),"_":("equal",True),".":("slash",False)," ":("spc",False)}
                                q,shift=table.get(ch,(ch.lower(),ch.isupper()))
                                keys=[{"type":"qcode","data":"shift"}] if shift else []
                                keys.append({"type":"qcode","data":q})
                                command(monitor,"send-key",{"keys":keys,"hold-time":65})
                            time.sleep(.10)
                    review_result["stage"]="open_editor"
                    mark=len(debug.read_bytes());send_key(monitor,"f2");time.sleep(.65)
                    type_ascii("codedium");send_enter(monitor)
                    wait_marker(b"CODEDIUM:EDITOR-READY",mark,timeout=25)
                    review_result["stage"]="baseline_export"
                    mark=len(debug.read_bytes());send_key(monitor,"f7")
                    wait_marker(("CODEDIUM:EXPORTED sha256="+fixture["baseline"]).encode(),mark,timeout=20)
                    review_result["stage"]="append_test_source"
                    # The default editor opens with its cursor at EOF.
                    # Append an explicit test statement; no punctuation or
                    # destructive metadata editing is required.
                    type_ascii("echo automated build80 integration test do not publish\n")
                    review_result["stage"]="export_test_package"
                    mark=len(debug.read_bytes());send_key(monitor,"f7")
                    wait_marker(("CODEDIUM:EXPORTED sha256="+fixture["digest"]).encode(),mark,timeout=20)
                    capture(monitor,shot)
                    with Image.open(shot) as image:image.save("dist/FalconOS-Codedium-Before-Review.png")
                    review_result["stage"]="open_review"
                    mark=len(debug.read_bytes());send_key(monitor,"f10")
                    wait_marker(b"CODEDIUM:REVIEW-FORM",mark,timeout=20)
                    review_result["stage"]="submit_review"
                    type_ascii(code[3:])
                    mark=len(debug.read_bytes());send_enter(monitor)
                    until=time.monotonic()+90
                    while time.monotonic()<until:
                        trace=debug.read_bytes()[mark:]
                        if b"CODEDIUM:REVIEW-CREATED\n" in trace:
                            review_result["status"]="PASS";review_result["stage"]="review_created";break
                        if b"CODEDIUM:REVIEW-FAILED\n" in trace or b"CODEDIUM:CODE-INVALID\n" in trace or b"CODEDIUM:EXPORT-INVALID\n" in trace:
                            raise RuntimeError("Codedium rejected live review")
                        if proc.poll() is not None:raise RuntimeError("Guest exited")
                        time.sleep(.3)
                    else:raise RuntimeError("No successful native review marker")
                except Exception as error:
                    # Do not expose raw QMP key payloads or guest memory.
                    review_result["error_type"]=type(error).__name__
                finally:
                    code=None;fixture.pop("code",None)
                    # Escape the secret-entry modal before screenshots.
                    send_key(monitor,"esc");time.sleep(.4)
                    if review_result["status"]=="PASS":
                        capture(monitor,shot)
                        with Image.open(shot) as image:image.save("dist/FalconOS-Codedium-Review.png")
        Path("dist/Codedium-Live-Review-Result.json").write_text(json.dumps(review_result,indent=2))
        print("CODEDIUM LIVE REVIEW",json.dumps(review_result))
