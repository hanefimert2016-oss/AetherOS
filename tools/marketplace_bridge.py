#!/usr/bin/env python3
"""QEMU serial Marketplace bridge. Downloads need no authentication.

Publishing is DISABLED unless --enable-publish is set on the host.
The guest never sees GitHub credentials. Explicit guest confirmation is
also required, and only a valid FAPP/1 package can become a GitHub release.
No downloaded scripts ever execute on the host.
"""
import argparse
import hashlib
import json
import re
import socket
import time
import urllib.request
import urllib.error
import subprocess
import tempfile
from pathlib import Path

API = "https://api.github.com/repos/hanefimert2016-oss/FalconOS-Marketplace/releases?per_page=100"
ALLOWED = {"echo", "date", "uname", "uptime", "whoami", "pwd", "ls", "help", "cal", "hwinfo", "free", "df", "clear", "doctor", "isostudio", "storagecenter", "themecreator", "codedium", "update", "ver", "version", "lscpu", "ssdinfo", "vmdinfo", "batteryinfo", "hdainfo", "audioinfo", "netcards", "lspci"}
MAX_BYTES = 8191
STATIC_ROOT = "https://raw.githubusercontent.com/hanefimert2016-oss/FalconOS-Marketplace/main/site/native/"
APP_ID = re.compile(r"[a-z][a-z0-9-]{1,31}\Z")
NAME = re.compile(r"[A-Za-z0-9 .,:!?+/_()\-]{2,75}\Z")
VERSION = re.compile(r"[0-9]+\.[0-9]+\.[0-9]+(?:-[a-z0-9.-]+)?\Z")

def request_json(url):
    req = urllib.request.Request(url, headers={"User-Agent": "FalconOS-Bridge/1.0", "Accept": "application/vnd.github+json"})
    with urllib.request.urlopen(req, timeout=15) as response:
        return json.load(response)

def request_bytes(url):
    if not (url.startswith("https://github.com/hanefimert2016-oss/FalconOS-Marketplace/releases/download/")
            or url.startswith("https://api.github.com/repos/hanefimert2016-oss/FalconOS-Marketplace/releases/assets/")
            or (url.startswith(STATIC_ROOT) and re.fullmatch(r"[a-z][a-z0-9-]{1,31}-v[0-9a-z.\-]+\.app\.pkg(?:\.sha256)?", url[len(STATIC_ROOT):]))):
        raise ValueError("untrusted asset URL")
    req = urllib.request.Request(url, headers={"User-Agent": "FalconOS-Bridge/1.0"})
    with urllib.request.urlopen(req, timeout=25) as response:
        raw = response.read(MAX_BYTES + 1)
    if len(raw) > MAX_BYTES:
        raise ValueError("package larger than 8191 bytes")
    return raw

SDK_BINARY = {"let", "add", "sub", "mul", "div", "mod", "min", "max"}
SDK_UNARY = {"abs", "neg", "inc", "dec"}
SDK_MUTATION = SDK_BINARY | SDK_UNARY | {"clamp", "swap"}
SDK_COMPARE = {"eq", "ne", "lt", "le", "gt", "ge"}
SDK_NAME = re.compile(r"[a-z][a-z0-9_]{0,15}\Z")

def sdk_integer(value):
    return bool(re.fullmatch(r"-?[0-9]+", value)) and -2147483648 <= int(value) <= 2147483647

def sdk_operand(value):
    return sdk_integer(value) or (value.startswith("@") and bool(SDK_NAME.fullmatch(value[1:])))

def sdk_simple(words):
    if not words:
        return False
    cmd = words[0]
    if cmd in SDK_BINARY:
        return len(words) == 3 and bool(SDK_NAME.fullmatch(words[1])) and sdk_operand(words[2])
    if cmd in SDK_UNARY or cmd == "unsetvar":
        return len(words) == 2 and bool(SDK_NAME.fullmatch(words[1]))
    if cmd == "clamp":
        return len(words) == 4 and bool(SDK_NAME.fullmatch(words[1])) and sdk_operand(words[2]) and sdk_operand(words[3])
    if cmd == "swap":
        return len(words) == 3 and bool(SDK_NAME.fullmatch(words[1])) and bool(SDK_NAME.fullmatch(words[2]))
    if cmd in {"showtext", "cleartext"}:
        return len(words) == 2 and bool(SDK_NAME.fullmatch(words[1]))
    if cmd == "textlen":
        return len(words) == 3 and bool(SDK_NAME.fullmatch(words[1])) and bool(SDK_NAME.fullmatch(words[2]))
    if cmd == "show":
        return len(words) == 2 and sdk_operand(words[1])
    return cmd in {"vars", "resetvars", "sdkhelp"} and len(words) == 1

def command_allowed(line):
    if not line or len(line) > 180 or any(ord(c) < 32 or ord(c) > 126 or c in ';|<>$\\\x60&' for c in line):
        return False
    words = re.split(r" +", line.rstrip(" "))
    cmd = words[0]
    if cmd == "repeat":
        return len(words) >= 4 and sdk_integer(words[1]) and 1 <= int(words[1]) <= 64 and words[2] in SDK_MUTATION and sdk_simple(words[2:])
    if cmd == "when":
        return len(words) >= 6 and sdk_operand(words[1]) and words[2] in SDK_COMPARE and sdk_operand(words[3]) and (words[4] in SDK_MUTATION or words[4] in {"show", "unsetvar"}) and sdk_simple(words[4:])
    if cmd in ALLOWED:
        return cmd == "echo" or len(words) == 1 or (cmd == "update" and words[1:] == ["status"])
    return sdk_simple(words)

def ui_field(value, limit):
    return 0 < len(value) < limit and all(32 <= ord(c) <= 126 and c not in "|<>&$" for c in value)

def modern_ui(line, seen):
    key, sep, value = line[4:].partition("=")
    if not sep:
        return None
    choices = {"theme": {"system", "midnight", "light"},
               "accent": {"blue", "teal", "violet", "amber", "rose"},
               "layout": {"grid", "stack"}}
    if key in choices or key == "badge":
        if key in seen:
            return False
        seen.add(key)
        return ui_field(value, 30) if key == "badge" else value in choices[key]
    if key in {"rect", "line", "circle"}:
        count = sum(k.startswith("shape-") for k in seen)
        if "canvas" not in seen or count >= 24:
            return False
        fields = value.split("|")
        if len(fields) != (4 if key == "circle" else 5) or not re.fullmatch(r"#[0-9a-fA-F]{6}", fields[-1]):
            return False
        if not all(sdk_integer(v) and 0 <= int(v) <= 1000 for v in fields[:-1]):
            return False
        x, y, a, *rest = map(int, fields[:-1])
        if key == "rect" and (not a or not rest[0] or x+a>1000 or y+rest[0]>1000):
            return False
        if key == "circle" and (not a or x<a or y<a or x+a>1000 or y+a>1000):
            return False
        seen.add("shape-"+str(count))
        return True
    if key in {"card", "progress", "note", "input", "canvas"}:
        count = sum(1 for k in seen if k.startswith("widget-"))
        if count >= 8:
            return False
        seen.add("widget-" + str(count))
        if key == "canvas":
            if "canvas" in seen:
                return False
            seen.add("canvas")
            return ui_field(value, 65)
        if key == "note":
            return ui_field(value, 65)
        fields = value.split("|")
        if key == "input":
            if len(fields)!=2 or not ui_field(fields[0],65) or not SDK_NAME.fullmatch(fields[1]):
                return False
            keyname="input-"+fields[1]
            if keyname in seen or sum(k.startswith("input-") for k in seen)>=4:
                return False
            seen.add(keyname)
            return True
        if len(fields) != (3 if key == "progress" else 2):
            return False
        return ui_field(fields[0], 65) and len(fields[1]) < 19 and sdk_operand(fields[1]) and (key == "card" or (sdk_integer(fields[2]) and int(fields[2]) > 0))
    return None

def validate_package(raw, app_id):
    if not 70 <= len(raw) <= MAX_BYTES or any(c != 10 and not 32 <= c <= 126 for c in raw):
        raise ValueError("invalid or oversized package")
    text = raw.decode("ascii")
    if not text.startswith("FAPP/1\n") or "\r" in text:
        raise ValueError("invalid FAPP/1 header")
    meta, sep, script = text.partition("\n\n")
    if not sep:
        raise ValueError("missing code")
    lines = meta.splitlines()
    if len(lines) != 5:
        raise ValueError("invalid metadata")
    vals = {}
    for line in lines[1:]:
        key, eq, value = line.partition("=")
        if not eq or key in vals or key not in ("id", "name", "version", "summary"):
            raise ValueError("invalid manifest")
        vals[key] = value
    if set(vals) != {"id", "name", "version", "summary"} or vals["id"] != app_id:
        raise ValueError("wrong app")
    if not APP_ID.fullmatch(vals["id"]) or not VERSION.fullmatch(vals["version"]):
        raise ValueError("invalid id/version")
    semver_key(vals["version"])
    if len(vals["name"]) > 40 or not NAME.fullmatch(vals["name"]) or not NAME.fullmatch(vals["summary"]):
        raise ValueError("invalid name/summary")
    if not script.endswith("\n"):
        raise ValueError("script must end with newline")
    title = desc = buttons = commands = 0
    modern_seen = set()
    for number, line in enumerate(script.split("\n")[:-1], 1):
        if len(line) > 182:
            raise ValueError(f"line too long: {number}")
        if line.startswith("#ui:"):
            if line.startswith("#ui:title="):
                title += 1
                valid = title == 1 and ui_field(line[10:], 70)
            elif line.startswith("#ui:text="):
                desc += 1
                valid = desc == 1 and ui_field(line[9:], 164)
            elif line.startswith("#ui:button="):
                buttons += 1
                caption, sep, action = line[11:].partition("|")
                valid = buttons <= 12 and bool(sep) and ui_field(caption, 30) and command_allowed(action)
            else:
                valid = modern_ui(line, modern_seen)
            if not valid:
                raise ValueError(f"invalid GUI directive on line {number}")
        elif line and not line.startswith("#"):
            if not command_allowed(line):
                raise ValueError(f"invalid command on line {number}")
            commands += 1
    if not commands:
        raise ValueError("package contains no commands")
    return vals

def semver_key(version):
    """Return SemVer-compatible ordering, rejecting unsupported huge versions."""
    m = re.fullmatch(r"([0-9]+)\.([0-9]+)\.([0-9]+)(?:-([a-z0-9.-]+))?", version)
    if not m or len(version) > 24:
        raise ValueError("invalid or oversized release version")
    core = []
    for part in m.groups()[:3]:
        if (len(part) > 1 and part.startswith("0")) or int(part) > 0xFFFFFFFF:
            raise ValueError("invalid numeric component")
        core.append(int(part))
    suffix = m.group(4)
    if suffix is None:
        return (*core, 1, ())
    fields = suffix.split(".")
    if any(not f for f in fields):
        raise ValueError("empty prerelease identifier")
    identifiers = []
    for f in fields:
        if f.isdigit():
            if len(f) > 1 and f[0] == "0":
                raise ValueError("prerelease numeric leading zero")
            identifiers.append((0, int(f)))
        else:
            identifiers.append((1, f))
    return (*core, 0, tuple(identifiers))


def releases():
    result = {}
    for page in range(1, 6):
        try:
            batch = request_json(API + f"&page={page}")
        except (OSError, ValueError, json.JSONDecodeError) as exc:
            print("GitHub Releases API unavailable, trying reviewed static catalog:", exc, flush=True)
            break
        if not batch:
            break
        for release in batch:
            if release.get("draft") or release.get("prerelease"):
                continue
            for a in release.get("assets", []):
                filename = a.get("name", "")
                m = re.fullmatch(r"([a-z][a-z0-9-]{1,31})-v([0-9]+\.[0-9]+\.[0-9]+(?:-[a-z0-9.-]+)?)\.app\.pkg", filename)
                if not m or a.get("size", MAX_BYTES + 1) > MAX_BYTES:
                    continue
                try:
                    key = semver_key(m.group(2))
                except ValueError:
                    continue
                existing = result.get(m.group(1))
                if existing and key <= semver_key(existing["version"]):
                    continue
                if release.get("tag_name") != f"app-{m.group(1)}-v{m.group(2)}":
                    continue
                sha_asset = next((x for x in release.get("assets", [])
                                  if x.get("name") == filename + ".sha256"), None)
                if not sha_asset:
                    continue
                result[m.group(1)] = {"asset": a, "checksum_asset": sha_asset,
                                       "version": m.group(2), "release": release}
    if not result:
        result = static_catalog()
    return dict(sorted(result.items())[:48])


def static_catalog():
    """Read the reviewed HTTPS fallback catalog when GitHub API is limited.

    Never use unsigned arbitrary host paths. Filenames, IDs, versions and
    checksums are validated, and GET verifies package SHA-256 again.
    """
    req=urllib.request.Request(STATIC_ROOT+"catalog.fcat",
                               headers={"User-Agent":"FalconOS-Bridge/1.0"})
    with urllib.request.urlopen(req,timeout=15) as response:
        raw=response.read(8193)
    if len(raw)>8192 or not raw.startswith(b"FCAT/1\n"):
        raise ValueError("invalid static Marketplace catalog")
    entries={}
    for line in raw.decode("ascii").splitlines()[1:]:
        fields=line.split("|")
        if len(fields)!=6 or fields[0]!="CAT":
            raise ValueError("invalid catalog row")
        _,app_id,ver,name,digest,filename=fields
        if (not APP_ID.fullmatch(app_id) or not VERSION.fullmatch(ver)
            or not NAME.fullmatch(name) or not re.fullmatch(r"[0-9a-f]{64}",digest)
            or filename != f"{app_id}-v{ver}.app.pkg"):
            raise ValueError("unsafe catalog metadata")
        if app_id in entries and semver_key(ver) <= semver_key(entries[app_id]["version"]):
            continue
        entries[app_id]={
          "asset":{"name":filename,"browser_download_url":STATIC_ROOT+filename},
          "checksum_asset":{"name":filename+".sha256",
                            "browser_download_url":STATIC_ROOT+filename+".sha256"},
          "version":ver,"release":{"name":name,"tag_name":f"app-{app_id}-v{ver}"},
          "static_digest":digest,
        }
    return entries


REPO = "hanefimert2016-oss/FalconOS-Marketplace"

def publish_release(raw, metadata):
    """Create exactly one immutable GitHub Release via authenticated host gh.

    No guest-provided command/URL/repository reaches subprocess arguments.
    gh auth login (or scoped GH_TOKEN) is required outside the guest.
    """
    validate_package(raw, metadata["id"])
    tag = f'app-{metadata["id"]}-v{metadata["version"]}'
    asset = f'{metadata["id"]}-v{metadata["version"]}.app.pkg'
    status = subprocess.run(["gh", "auth", "status"], timeout=20,
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if status.returncode:
        raise ValueError("Host GitHub CLI not authenticated; run gh auth login")
    existing = subprocess.run(["gh", "release", "view", tag, "--repo", REPO],
                              capture_output=True, text=True, timeout=25)
    if existing.returncode == 0:
        raise ValueError("Version already exists in GitHub Releases; increment app-version")
    with tempfile.TemporaryDirectory(prefix="falcon-publish-") as directory:
        pkg = Path(directory) / asset
        pkg.write_bytes(raw)
        sidecar = Path(directory) / (asset + ".sha256")
        sidecar.write_text(hashlib.sha256(raw).hexdigest() + "  " + asset + "\n",
                           encoding="ascii")
        cmd = ["gh", "release", "create", tag, str(pkg), str(sidecar),
               "--repo", REPO, "--title", metadata["name"],
               "--notes", "FAPP/1 script published from FalconOS Codedium/Discover.",
               "--latest=false"]
        result = subprocess.run(cmd, capture_output=True, text=True, timeout=70)
        if result.returncode:
            raise ValueError("GitHub release failed: " + result.stderr[:250])
    return tag

def publish_transfer_complete(upload, publisher):
    if upload is None:
        raise ValueError("Upload END without BEGIN")
    raw = bytes(upload["data"])
    if len(raw) != upload["size"] or hashlib.sha256(raw).hexdigest() != upload["sha"]:
        raise ValueError("Upload length or SHA-256 mismatch")
    info = validate_package(raw, upload["id"])
    if info["version"] != upload["version"]:
        raise ValueError("Version mismatch")
    if publisher is None:
        raise ValueError("Host publishing disabled: restart bridge with --enable-publish")
    return publisher(raw, info)

def send(sock, message):
    wire = (message + "\n").encode("ascii")
    for byte in wire:
        sock.sendall(bytes((byte,)))
        time.sleep(0.004)  # 16550 RX FIFO = 16 bytes; guest polls ~50 FPS

def read_line(sock):
    """Resynchronize on known FAPP protocol commands after UEFI serial noise.

    OVMF may print firmware diagnostics on COM1 before FalconOS starts.
    These bytes must NEVER terminate the read-only Marketplace service,
    nor be interpreted as package commands. Drop malformed/oversized
    frames until a full valid line boundary is reached.
    """
    data = bytearray()
    invalid = False
    while True:
        chunk = sock.recv(1)
        if not chunk:
            raise ConnectionError("guest disconnected")
        if chunk == b"\n":
            if not invalid and data:
                try:
                    command = data.decode("ascii").strip("\r")
                except UnicodeDecodeError:
                    command = ""
                if command in ("LIST", "ACK", "UPEND") or command.startswith(
                        ("GET|", "UP|", "DAT|")):
                    return command
            data.clear()
            invalid = False
            continue
        value = chunk[0]
        if value == 13:
            continue
        if not (32 <= value <= 126) or len(data) >= 160:
            invalid = True
        if not invalid:
            data.extend(chunk)

def send_acknowledged(sock, line):
    send(sock, line)
    sock.settimeout(12)
    try:
        # F5 can enqueue a second LIST while the previous catalog is being
        # sent. That is a redundant refresh, not a failed CAT/CHUNK ACK.
        # Finish the in-flight verified transfer first. Read-only requests
        # are not executed or mixed into the acknowledged transfer.
        for _ in range(24):
            answer = read_line(sock)
            if answer == "ACK":
                return
            if answer == "LIST":
                continue
            raise ValueError("guest rejected packet: " + answer[:100])
        raise ValueError("no ACK after queued refresh requests")
    finally:
        sock.settimeout(None)  # idle guest may stay open indefinitely

def serve(sock, publisher=None):
    cache = {}
    upload = None
    while True:
        command = read_line(sock)
        try:
            if command.startswith("UP|"):
                fields = command.split("|")
                if len(fields) != 5 or not APP_ID.fullmatch(fields[1]) or \
                    not VERSION.fullmatch(fields[2]) or not fields[3].isdigit() or \
                    not (70 <= int(fields[3]) <= MAX_BYTES) or \
                    not re.fullmatch(r"[0-9a-f]{64}", fields[4]):
                    raise ValueError("Invalid upload announcement")
                upload = {"id": fields[1], "version": fields[2],
                          "size": int(fields[3]), "sha": fields[4],
                          "data": bytearray()}
            elif command.startswith("DAT|"):
                if upload is None:
                    raise ValueError("Data without an upload")
                encoded = command[4:]
                if not (2 <= len(encoded) <= 32 and len(encoded) % 2 == 0) or \
                    not re.fullmatch(r"[0-9a-f]+", encoded):
                    raise ValueError("Invalid upload data")
                data = bytes.fromhex(encoded)
                if len(upload["data"]) + len(data) > upload["size"]:
                    raise ValueError("Upload overrun")
                upload["data"].extend(data)
            elif command == "UPEND":
                finished = upload
                upload = None
                tag = publish_transfer_complete(finished, publisher)
                send(sock, "PUBOK|" + tag)
            elif command == "LIST":
                cache = releases()
                for app_id, entry in list(cache.items())[:48]:
                    asset = entry["asset"]
                    name = entry["release"].get("name") or app_id
                    if not isinstance(name,str):name=app_id
                    name = re.sub(r"[^A-Za-z0-9 .,_-]", "", name)[:38] or app_id
                    send_acknowledged(sock, "CAT|" + app_id + "|" + entry["version"] + "|" + name)
                send(sock, "DONE")
            elif command.startswith("GET|"):
                app_id = command[4:]
                if not APP_ID.fullmatch(app_id):
                    raise ValueError("invalid requested app")
                if app_id not in cache:
                    cache = releases()
                entry = cache.get(app_id)
                if not entry:
                    raise ValueError("release not found")
                raw = request_bytes(entry["asset"]["browser_download_url"])
                info = validate_package(raw, app_id)
                if info["version"] != entry["version"]:
                    raise ValueError("manifest version mismatch")
                digest = hashlib.sha256(raw).hexdigest()
                checksum = request_bytes(entry["checksum_asset"]["browser_download_url"])
                fields=checksum.decode("ascii").split()
                if not fields or len(fields)>2 or not re.fullmatch(r"[0-9a-f]{64}",fields[0]) or fields[0]!=digest:
                    raise ValueError("Published Release checksum does not match package")
                if len(fields)==2 and fields[1].lstrip("*")!=entry["asset"]["name"]:
                    raise ValueError("Published checksum points to a different package")
                if entry.get("static_digest") and digest != entry["static_digest"]:
                    raise ValueError("Static catalog SHA-256 mismatch")
                # SHA-256 is independently checked again by the guest.
                send_acknowledged(sock, "BEGIN|" + app_id + "|" + str(len(raw)) + "|" + digest)
                for start in range(0, len(raw), 16):
                    send_acknowledged(sock, "CHUNK|" + raw[start:start + 16].hex())
                send_acknowledged(sock, "END")
            elif command == "ACK":
                continue
            else:
                send(sock, "ERR|unknown command")
        except (OSError, TimeoutError, ValueError, KeyError, json.JSONDecodeError) as exc:
            print("Bridge error:", exc, flush=True)
            if command.startswith(("UP|", "DAT|")) or command == "UPEND":
                upload = None
                send(sock, "PUBERR|upload-rejected")
            else:
                send(sock, "ERR|download failed")

def main():
    p = argparse.ArgumentParser()
    p.add_argument("--socket", default="build/falcon-market.sock")
    p.add_argument("--enable-publish", action="store_true",
                   help="Explicitly authorize authenticated GitHub Release uploads from this VM")
    args = p.parse_args()
    path = Path(args.socket)
    print("Connecting to QEMU serial socket:", path, flush=True)
    while not path.exists():
        time.sleep(0.2)
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as sock:
        sock.connect(str(path))
        if args.enable_publish:
            print("WARNING: GitHub publishing enabled: guest-confirmed FAPP/1 releases only.",
                  flush=True)
        serve(sock, publisher=publish_release if args.enable_publish else None)

if __name__ == "__main__":
    main()
