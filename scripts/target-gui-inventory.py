"""Generate and verify the GUI load-tree inventory of a Windows MSI."""
import argparse
import hashlib
import json
import re
import stat
import subprocess
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path, PureWindowsPath

STREAM = "BimeronTargetGuiInventoryV1"
GUI = "bimeron-desktop.exe"


def inventory(payload, arch):
    required = {GUI, "MINIZ-LICENSE.txt", "MONOCYPHER-LICENSE.txt", "QT-GPL-3.0.txt",
                "QT-LGPL-3.0.txt", "QT-NOTICE.txt"}
    if not required.issubset(payload):
        raise ValueError("missing Desktop executable or required notice")
    if {"bimeron-installer-preflight.exp", "bimeron-installer-preflight.lib"}.intersection(payload):
        raise ValueError("installer linker output in GUI payload")
    files = []
    aliases = set()
    total = 0
    for name, path in sorted(payload.items()):
        for part in name.split("/"):
            if not re.fullmatch(r"[A-Za-z0-9_-][A-Za-z0-9._-]*", part) or part.endswith(".") or PureWindowsPath(part).is_reserved():
                raise ValueError(f"invalid GUI member {name}")
        if name.lower() in aliases:
            raise ValueError(f"duplicate GUI member {name}")
        aliases.add(name.lower())
        size = path.stat().st_size
        total += size
        if not 0 < size <= 64 << 20 or total > 160 << 20:
            raise ValueError(f"invalid GUI member size {name}")
        with path.open("rb") as stream:
            digest = hashlib.file_digest(stream, "sha256").hexdigest()
        files.append(dict(path=name, size=size, sha256=digest))
    if len(files) > 128:
        raise ValueError("invalid GUI payload")
    raw = json.dumps(dict(schema=1, architecture=arch, files=files), separators=(",", ":")).encode("ascii") + b"\n"
    if len(raw) > 65536:
        raise ValueError("oversize inventory")
    return raw


def generate(stage, output, arch):
    payload = {}
    for path in stage.rglob("*"):
        if path.lstat().st_file_attributes & stat.FILE_ATTRIBUTE_REPARSE_POINT:
            raise ValueError(f"linked stage member {path}")
        if path.is_file():
            payload[path.relative_to(stage).as_posix()] = path
    output.write_bytes(inventory(payload, arch))


def verify(msi, dark, arch):
    if msi.stat().st_size > 64 << 20:
        raise ValueError("managed MSI exceeds 64 MiB")
    with tempfile.TemporaryDirectory() as temp:
        root = Path(temp)
        xml = root / "linked.wxs"
        subprocess.run([dark, "-nologo", "-x", root, msi, "-o", xml], check=True)
        tree = ET.parse(xml)
        ns = {"w": "http://schemas.microsoft.com/wix/2006/wi"}
        media = tree.findall(".//w:Media", ns)
        if not media or any(not m.get("Cabinet", "").startswith("#") and m.get("EmbedCab") != "yes" for m in media):
            raise ValueError("expected embedded cabinet")
        dirs = tree.findall(".//w:Directory[@Id='INSTALL_ROOT']", ns)
        if len(dirs) != 1:
            raise ValueError("missing installation root")
        payload = {}
        def visit(node, prefix):
            for f in node.findall("w:Component/w:File", ns):
                name = prefix + f.attrib["Name"]
                if name in payload:
                    raise ValueError(f"duplicate MSI file {name}")
                payload[name] = root / "File" / f.attrib["Id"]
            for sub in node.findall("w:Directory", ns):
                visit(sub, prefix + sub.attrib["Name"] + "/")
        visit(dirs[0], "")
        if len(payload) != len(tree.findall(".//w:File", ns)):
            raise ValueError("unresolved MSI file destination")
        raw = (root / "Binary" / STREAM).read_bytes()
        if raw != inventory(payload, arch):
            raise ValueError("GUI inventory differs from linked CAB payload")
        print(f"{STREAM} SHA256 {hashlib.sha256(raw).hexdigest()} ({len(json.loads(raw)['files'])} members)")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=["generate", "verify"])
    parser.add_argument("arch", choices=["amd64", "arm64"])
    parser.add_argument("source", type=Path)
    parser.add_argument("other", type=Path)
    args = parser.parse_args()
    (generate if args.action == "generate" else verify)(args.source, args.other, args.arch)
