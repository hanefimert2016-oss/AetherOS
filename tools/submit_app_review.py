#!/usr/bin/env python3
"""Submit a reviewed-source PR, not a release that bypasses native catalog.
Run on a host with authenticated gh, git, and the exported FAPP package.
The guest never receives or stores the host token."""
import argparse
import json
import pathlib
import re
import subprocess
import tempfile
from marketplace_bridge import validate_package, REPO

def run(*args, cwd=None):
    return subprocess.check_output(args, cwd=cwd, text=True).strip()

def source(raw):
    if len(raw)>4095 or not raw.startswith(b"FAPP/1\nid="):
        raise ValueError("Not a bounded FAPP/1 package")
    head, script=raw.decode("ascii").split("\n\n",1)
    pairs=head.splitlines()[1:]
    if len(pairs)!=4:
        raise ValueError("Invalid manifest")
    meta=dict(row.split("=",1) for row in pairs)
    if set(meta)!={"id","name","version","summary"}:
        raise ValueError("Invalid manifest keys")
    if not re.fullmatch(r"[a-z][a-z0-9-]{1,31}",meta["id"]):
        raise ValueError("Invalid app id")
    validate_package(raw,meta["id"])
    return meta,script

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("package",type=pathlib.Path)
    ap.add_argument("--submit",action="store_true",help="Explicitly create a public review PR")
    args=ap.parse_args()
    raw=args.package.read_bytes()
    meta,script=source(raw)
    if not args.submit:
        print(json.dumps(meta,indent=2))
        print("Validated only; use --submit to submit a public review PR.")
        return
    login=run("gh","api","user","--jq",".login")
    if not re.fullmatch(r"[A-Za-z0-9-]+",login):
        raise ValueError("Invalid GitHub login")
    branch="falcon-review-"+meta["id"]+"-"+meta["version"]
    owner=REPO.split("/")[0]
    if login.lower()!=owner.lower():
        run("gh","repo","fork",REPO,"--clone=false","--remote=false")
    destination=REPO if login.lower()==owner.lower() else login+"/"+REPO.split("/")[1]
    with tempfile.TemporaryDirectory(prefix="falcon-review-") as d:
        run("gh","repo","clone",destination,d)
        run("git","fetch","https://github.com/"+REPO+".git","main",cwd=d)
        run("git","checkout","-b",branch,"FETCH_HEAD",cwd=d)
        root=pathlib.Path(d); app=root/"apps"/meta["id"]
        app.mkdir(parents=True,exist_ok=True)
        (app/"manifest.json").write_text(json.dumps(meta,indent=2)+"\n",encoding="ascii")
        (app/"main.fsh").write_text(script,encoding="ascii")
        run("python3","tools/build_packages.py","--app",meta["id"],"--output","dist",cwd=d)
        filename=meta["id"]+"-v"+meta["version"]+".app.pkg"
        if (root/"dist"/filename).read_bytes()!=raw:
            raise ValueError("Reviewed package rebuild differs from input")
        run("python3","tools/sync_native.py",cwd=d)
        run("git","add","apps/"+meta["id"],cwd=d)
        run("git","commit","-m","Submit "+meta["id"]+" "+meta["version"]+" for review",cwd=d)
        run("git","push","origin","HEAD:refs/heads/"+branch,cwd=d)
        print(run("gh","pr","create","--repo",REPO,"--base","main","--head",login+":"+branch,
                  "--title","Review "+meta["id"]+" "+meta["version"],"--body",
                  "FAPP/1 source rebuilt byte-for-byte. Merge only after review; Marketplace CI publishes catalog and immutable release.",cwd=d))
if __name__=="__main__":
    main()
