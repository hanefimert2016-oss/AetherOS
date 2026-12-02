#!/usr/bin/env python3
"""Import a public native Codedium review issue without trusting its contents."""
import argparse
import base64
import hashlib
import pathlib
import re
import subprocess
import sys
from marketplace_bridge import validate_package, REPO

def extract(body):
    if not isinstance(body, str) or len(body) > 8192:
        raise ValueError("Invalid issue body")
    lines = body.splitlines()
    if len(lines) != 3 or lines[0] != "FALCON-FAPP-REVIEW/1":
        raise ValueError("Not a native FAPP review")
    if not re.fullmatch(r"sha256=[0-9a-f]{64}", lines[1]) or not lines[2].startswith("package_base64="):
        raise ValueError("Invalid review metadata")
    encoded = lines[2].split("=", 1)[1]
    raw = base64.b64decode(encoded, validate=True)
    if len(raw) > 4095 or hashlib.sha256(raw).hexdigest() != lines[1][7:]:
        raise ValueError("Package hash or size mismatch")
    if not raw.startswith(b"FAPP/1\nid="):
        raise ValueError("Not FAPP/1")
    app_id = raw.split(b"\n", 2)[1][3:].decode("ascii")
    meta = validate_package(raw, app_id)
    return raw, meta

def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--issue", type=int, required=True)
    ap.add_argument("--output", type=pathlib.Path, default=pathlib.Path("."))
    ap.add_argument("--submit", action="store_true", help="After review, explicitly create a review PR")
    args = ap.parse_args()
    if args.issue <= 0:
        ap.error("Positive issue number required")
    body = subprocess.check_output(["gh","api",f"repos/{REPO}/issues/{args.issue}","--jq",".body"], text=True)
    raw, meta = extract(body)
    args.output.mkdir(parents=True, exist_ok=True)
    out = args.output / f"{meta['id']}-v{meta['version']}.app.pkg"
    if out.exists() and out.read_bytes() != raw:
        raise ValueError("Refusing to overwrite a different package")
    out.write_bytes(raw)
    print(f"Validated {out}; SHA256 {hashlib.sha256(raw).hexdigest()}")
    if args.submit:
        subprocess.run([sys.executable, str(pathlib.Path(__file__).with_name("submit_app_review.py")),str(out),"--submit"],check=True)
    else:
        print("No publication or PR created. Inspect source, then use --submit only if approved.")

if __name__ == "__main__":
    main()
