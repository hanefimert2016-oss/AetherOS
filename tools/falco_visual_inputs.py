"""Capture anonymous, public live page inputs for offline rendering regressions.
No authentication, no cookies, no publication of fetched source in the repository.
"""
from html.parser import HTMLParser
from pathlib import Path
from urllib.parse import urljoin,urlsplit
from urllib.request import Request,urlopen
import json
import hashlib
import subprocess
import time
import sys
layout_only = '--layout-only' in sys.argv

out=Path("build/visual-inputs");out.mkdir(parents=True,exist_ok=True)
class Links(HTMLParser):
    def __init__(self):
        super().__init__();self.links=[]
    def handle_starttag(self,tag,attrs):
        a=dict(attrs)
        if tag=="link" and a.get("rel")=="stylesheet" and a.get("href"):self.links.append(a["href"])
def get(url,hosts,limit):
    if urlsplit(url).scheme!="https" or urlsplit(url).hostname not in hosts:raise ValueError("origin")
    req=Request(url,headers={"User-Agent":"Mozilla/5.0","Accept-Encoding":"identity"})
    with urlopen(req,timeout=15) as r:
        if urlsplit(r.url).hostname not in hosts:raise ValueError("redirect origin")
        data=r.read(limit+1)
        if len(data)>limit:raise ValueError("response size")
        return data
targets=[("github","https://github.com/",{"github.com","github.githubassets.com"}),("falconos","https://falconos.tech/",{"falconos.tech"})]
for name,url,hosts in targets[:1] if layout_only else targets:
    dest=out/name;dest.mkdir(exist_ok=True)
    body=get(url,hosts,8*1024*1024)
    (dest/"page.html").write_bytes(body)
    parser=Links();parser.feed(body.decode("utf-8","replace"))
    manifest=[]
    for i,href in enumerate(dict.fromkeys(parser.links)):
        absolute=urljoin(url,href)
        try:
            data=get(absolute,hosts,4*1024*1024)
            filename=f"css-{i:03}.css";(dest/filename).write_bytes(data)
            manifest.append({"href":href,"url":absolute,"file":filename,"bytes":len(data),"sha256":hashlib.sha256(data).hexdigest()})
        except Exception as e:manifest.append({"href":href,"error":str(e)})
    (dest/"manifest.json").write_text(json.dumps(manifest,indent=2))
    print(name,"HTML",len(body),"CSS",len(manifest),"bytes",sum(m.get("bytes",0) for m in manifest),flush=True)
    if any("error" in m for m in manifest):raise RuntimeError("Missing CSS input")
    # Reference browser screenshot, not a FalconOS screenshot.
    if layout_only:continue
    subprocess.run(["google-chrome","--headless","--no-sandbox","--disable-dev-shm-usage","--disable-gpu","--incognito","--hide-scrollbars","--window-size=1150,700","--virtual-time-budget=8000",f"--screenshot={dest/'Chromium-reference.png'}",url],timeout=40,check=False)
