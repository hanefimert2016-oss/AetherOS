#!/usr/bin/env python3
"""Pin both upstream revision and exact Git blob contents; no floating tag."""
import hashlib
import pathlib
import urllib.request
root=pathlib.Path("build/wuffs")
root.mkdir(parents=True,exist_ok=True)
revision="ba25980637db55730c62b466f188fae33b9289f6"
for remote,name,size,blob in [
    ("release/c/wuffs-v0.4.c","wuffs-v0.4.c",3625906,"37a5501918d19661f8e4c7f0cd82fe27aef7af8f"),
    ("LICENSE-MIT","LICENSE-MIT",1057,"87cf6995cad6dd1f5314961a35862d6cd80ff756"),
]:
    dest=root/name
    def valid(data):
        return len(data)==size and hashlib.sha1(("blob "+str(size)+"\0").encode()+data).hexdigest()==blob
    if dest.is_file() and valid(dest.read_bytes()):continue
    url=f"https://raw.githubusercontent.com/google/wuffs/{revision}/{remote}"
    with urllib.request.urlopen(url,timeout=60) as response:data=response.read(size+1)
    if not valid(data):raise SystemExit("Wuffs source identity check failed: "+name)
    dest.write_bytes(data)
