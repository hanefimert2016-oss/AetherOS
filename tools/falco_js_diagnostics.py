"""Locate real failing QuickJS source positions from the QEMU compatibility report.
Only public GitHub asset URLs are fetched; no credentials or code execution."""
import json
import re
import urllib.request
from pathlib import Path
from urllib.parse import urlsplit

report = Path("dist/Falco-GitHub-Result.json")
if not report.is_file():
    print("No live GitHub report; no asset diagnostics")
    raise SystemExit(0)

class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        return None

opener = urllib.request.build_opener(NoRedirect())
allowed = re.compile(r"https://github\.githubassets\.com/assets/[A-Za-z0-9_.-]+\.js")
cache = {}
for detail in json.loads(report.read_text()).get("module_details", []):
    if not detail.startswith("exception "):
        continue
    for url, line, col in re.findall(r"(https://github\.githubassets\.com/assets/[A-Za-z0-9_.-]+\.js):(\d+):(\d+)", detail)[:3]:
        if not allowed.fullmatch(url):
            continue
        try:
            if url not in cache:
                with opener.open(urllib.request.Request(url, headers={"User-Agent": "FalconOS-CI-diagnostics"}), timeout=8) as response:
                    data = response.read(4*1024*1024+1)
                    if len(data) > 4*1024*1024:
                        raise ValueError("asset exceeds diagnostic bound")
                cache[url] = data.decode("utf-8", "replace").splitlines()
            lines = cache[url]
            if 0 < int(line) <= len(lines):
                s = lines[int(line)-1]
                c = max(0, min(len(s), int(col)-1))
                print("FALCO SOURCE", urlsplit(url).path, line, col, repr(s[max(0,c-200):c+300]))
        except Exception as error:
            print("FALCO SOURCE unavailable", urlsplit(url).path, type(error).__name__)
