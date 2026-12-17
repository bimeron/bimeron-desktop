"""Exercise the release verifier against a private copy of the four packages."""
import argparse
import hashlib
import io
import pathlib
import shutil
import subprocess
import tarfile
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("package_directory", type=pathlib.Path)
source = parser.parse_args().package_directory.resolve()
script = pathlib.Path(__file__).resolve().parents[1] / "scripts/verify-release-packages.ps1"
core = "usr/bin/bimeron-core"
repair = "usr/libexec/bimeron/repair/bimeron-repair"
with tempfile.TemporaryDirectory() as temp:
    folder = pathlib.Path(temp)
    for file in source.iterdir():
        if file.suffix in {".msi", ".deb"}:
            shutil.copyfile(file, folder / file.name)
    manifest = folder / "SHA256SUMS"
    original = (source / manifest.name).read_text().splitlines()
    manifest.write_text("\n".join(original) + "\n")
    subprocess.run(["pwsh", "-NoProfile", "-File", script, folder], check=True)
    print("PASS positive control", flush=True)
    package, = folder.glob("*-linux-amd64.deb")
    index = next(i for i, line in enumerate(original) if line.endswith(" " + package.name)
                 or line.endswith("*" + package.name))
    original.insert(0, original.pop(index))

    def reject(label, lines, message):
        manifest.write_text("\n".join(lines) + "\n")
        result = subprocess.run(["pwsh", "-NoProfile", "-File", script, folder],
                                capture_output=True, text=True, errors="replace")
        if not result.returncode or message not in result.stderr:
            raise RuntimeError((label, result.stdout, result.stderr))
        print(f"PASS {label}: rejected ({message})")

    reject("missing checksum", original[1:], "Expected four packages")
    reject("duplicate checksum", [original[1], *original[1:]], "Missing or ambiguous")
    reject("container mismatch", ["0"*64 + original[0][64:], *original[1:]], "Package hash mismatch")
    archive_bytes = subprocess.check_output(
        ["tar.exe", "-xOf", package, "data.tar*"]
    )
    with tarfile.open(fileobj=io.BytesIO(archive_bytes)) as archive:
        payload = archive.extractfile("./" + core).read()
    del archive_bytes
    for label, entries, expected in [
        ("missing repair", [(core, payload)], "Missing DEB member"),
        ("duplicate repair", [(core, payload), (repair, payload), (repair, payload)], "Duplicate or non-regular"),
        ("altered Core", [(core, b"fixture"), (repair, payload)], "Core hash mismatch"),
        ("altered repair", [(core, payload), (repair, b"fixture")], "repair hash mismatch"),
    ]:
        data = io.BytesIO()
        with tarfile.open(fileobj=data, mode="w") as archive:
            for name, content in entries:
                info = tarfile.TarInfo("./" + name)
                info.size = len(content)
                archive.addfile(info, io.BytesIO(content))
        with package.open("wb") as deb:
            deb.write(b"!<arch>\n")
            for name, content in [("debian-binary", b"2.0\n"), ("control.tar", bytes(10240)),
                                  ("data.tar", data.getvalue())]:
                deb.write(f"{name+'/':16}{0:<12}{0:<6}{0:<6}{100644:<8}{len(content):<10}`\n".encode())
                deb.write(content)
                if len(content) % 2:
                    deb.write(b"\n")
        digest = hashlib.sha256(package.read_bytes()).hexdigest()
        reject(label, [digest + original[0][64:], *original[1:]], expected)
