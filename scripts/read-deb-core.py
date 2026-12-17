"""Print SHA-256 of the two regular payload members in a release DEB."""
import hashlib
import subprocess
import sys
import tarfile

members = ("./usr/bin/bimeron-core", "./usr/libexec/bimeron/repair/bimeron-repair")
hashes = {}
entries = subprocess.check_output(["tar.exe", "-tf", sys.argv[1]], text=True).splitlines()
data = [name for name in entries if name == "data.tar" or name.startswith("data.tar.")]
if len(data) != 1 or data[0] not in {"data.tar", "data.tar.gz", "data.tar.xz", "data.tar.bz2"}:
    sys.exit("Expected one supported DEB data archive")
with subprocess.Popen(["tar.exe", "-xOf", sys.argv[1], data[0]], stdout=subprocess.PIPE) as proc:
    with proc.stdout, tarfile.open(fileobj=proc.stdout, mode="r|*") as archive:
        for entry in archive:
            if entry.name in members:
                if entry.name in hashes or entry.type not in (tarfile.REGTYPE, tarfile.AREGTYPE):
                    sys.exit(f"Duplicate or non-regular DEB member {entry.name}")
                digest = hashlib.sha256()
                with archive.extractfile(entry) as payload:
                    for chunk in iter(lambda: payload.read(1048576), b""):
                        digest.update(chunk)
                hashes[entry.name] = digest.hexdigest()
        proc.stdout.read()
    if proc.wait():
        sys.exit("DEB data extraction failed")
for name in members:
    if name not in hashes:
        sys.exit(f"Missing DEB member {name}")
    print(hashes[name])
