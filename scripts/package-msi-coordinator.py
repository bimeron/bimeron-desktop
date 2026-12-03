"""Package the reviewed Windows coordinator payload. No signing or installation."""
import argparse
import hashlib
import io
import json
from pathlib import Path, PureWindowsPath
import re
import stat
import struct
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

HELPER = "bimeron-msi-coordinator.exe"
INVENTORY = "runtime-inventory.json"
MIB = 1024 * 1024


def build(root, architecture, names):
    if HELPER not in names or not 1 <= len(names) <= 128:
        raise ValueError("expected the coordinator and at most 128 payload files")
    files = []
    aliases = {INVENTORY}
    total = 0
    output = io.BytesIO()
    with ZipFile(output, "w", allowZip64=False) as archive:
        def write(name, data):
            entry = ZipInfo(name, (1980, 1, 1, 0, 0, 0))
            entry.create_system = 3
            entry.external_attr = 0o100644 << 16
            archive.writestr(entry, data, compress_type=ZIP_DEFLATED, compresslevel=9)

        for name in sorted(names):
            if name.lower() in aliases:
                raise ValueError(f"duplicate or reserved path: {name}")
            aliases.add(name.lower())
            path = root
            for component in name.split("/"):
                if (not re.fullmatch(r"[A-Za-z0-9_-][A-Za-z0-9._-]*", component)
                        or component.endswith(".") or PureWindowsPath(component).is_reserved()):
                    raise ValueError(f"invalid member: {name}")
                path = path / component
                info = path.lstat()
                if stat.S_ISLNK(info.st_mode) or getattr(info, "st_file_attributes", 0) & 0x400:
                    raise ValueError(f"linked member: {name}")
            if not stat.S_ISREG(info.st_mode) or not 0 < info.st_size <= 64 * MIB:
                raise ValueError(f"invalid file: {name}")
            total += info.st_size
            if total > 128 * MIB:
                raise ValueError("expanded payload exceeds limit")
            data = path.read_bytes()
            if len(data) != info.st_size:
                raise ValueError(f"file size changed: {name}")
            if name.lower().endswith((".dll", ".exe")):
                if data[:2] != b"MZ" or len(data) < 64:
                    raise ValueError(f"missing PE header: {name}")
                offset = struct.unpack_from("<I", data, 60)[0]
                if (data[offset:offset + 4] != b"PE\0\0" or
                        data[offset + 4:offset + 6] != {"amd64": b"\x64\x86", "arm64": b"\x64\xaa"}[architecture]):
                    raise ValueError(f"wrong architecture: {name}")
            files.append(dict(path=name, size=len(data), sha256=hashlib.sha256(data).hexdigest()))
            write(name, data)
        inventory = dict(schema=1, architecture=architecture, coordinator=HELPER, files=files)
        raw = json.dumps(inventory, separators=(",", ":")).encode("ascii") + b"\n"
        if len(raw) > 65536 or total + len(raw) > 128 * MIB:
            raise ValueError("inventory exceeds limit")
        write(INVENTORY, raw)
    if output.tell() > 128 * MIB:
        raise ValueError("archive exceeds limit")
    return output.getvalue()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("architecture", choices=["amd64", "arm64"])
    parser.add_argument("stage", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("members", nargs="+", help="exact reviewed payload paths relative to stage")
    args = parser.parse_args()
    data = build(args.stage, args.architecture, args.members)
    with args.output.open("xb") as target:
        target.write(data)
    print(hashlib.sha256(data).hexdigest(), args.output)
