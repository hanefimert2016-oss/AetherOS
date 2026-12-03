"""Compile and run actual Falco CSS/layout against downloaded public inputs."""
import json
from pathlib import Path
import subprocess

root=Path("build/visual-inputs/github")
items=json.loads((root/"manifest.json").read_text())
if not items or any("error" in m for m in items):
    raise SystemExit("Incomplete public CSS fixture")
def array(name,values):
    return "static const char*"+name+"[]={"+",".join(json.dumps(v) for v in values)+"};\n"
Path("build/falco_live_css_assets.h").write_text(array("urls",[m["href"] for m in items])+array("files",[str(root/m["file"]) for m in items]))
subprocess.run(["cc","-O2","-std=gnu11","-Ikernel","-Ibuild","tests/falco_live_css_test.c","kernel/falco_miniweb.c","kernel/falco_layout.c","kernel/falco_js.c","-o","build/falco-live-css-test"],check=True)
subprocess.run(["build/falco-live-css-test",str(root/"page.html")],check=True)
