"""Generate or verify a bounded manifest, never include older releases or local files."""
import argparse
import hashlib
from pathlib import Path
import re

parser = argparse.ArgumentParser()
parser.add_argument("directory", type=Path)
parser.add_argument("--installers", action="store_true", help="include Linux, Windows and editor packages")
parser.add_argument("--macos", action="store_true", help="include both native pkgbuild outputs")
parser.add_argument("--check", action="store_true", help="validate an existing manifest")
args = parser.parse_args()
version = re.search(r'#define NORF_VERSION "([0-9.]+)"', Path("src/norf.h").read_text())[1]
base = f"norf-{version}"
portable = {f"{base}-{os}-{arch}.tar.gz" for os in ("linux", "macos") for arch in ("aarch64", "x86_64")}
portable.update([f"{base}-src.tar.gz", f"{base}-src.zip", f"{base}-windows-x86_64.zip"])
extra = {"PKGBUILD", f"{base}-linux-x86_64.deb", f"{base}-linux-aarch64.deb",
         f"{base}-linux-x86_64.pkg.tar.zst", f"{base}-windows-x86_64-setup.exe", f"{base}.vsix"}
mac = {f"{base}-macos-{arch}.pkg" for arch in ("aarch64", "x86_64")}
manifest = args.directory / "SHA256SUMS"
names = portable.copy()
if args.installers or args.macos:
    names.update(extra)
if args.macos:
    names.update(mac)
if args.check:
    lines = manifest.read_text(encoding="ascii")
    found = {line[66:] for line in lines.splitlines()}
    if not names <= found or found not in [portable, portable | extra, portable | extra | mac]:
        raise SystemExit("Incorrect set of release assets")
    names = found
contents = ""
for name in sorted(names):
    file = args.directory / name
    if not file.is_file() or file.is_symlink() or not file.stat().st_size:
        raise SystemExit(f"Missing, linked or empty asset: {name}")
    contents += hashlib.sha256(file.read_bytes()).hexdigest() + "  " + name + "\n"
if "PKGBUILD" in names:
    tar = args.directory / (base + "-linux-x86_64.tar.gz")
    if hashlib.sha256(tar.read_bytes()).hexdigest() not in (args.directory / "PKGBUILD").read_text():
        raise SystemExit("PKGBUILD pins a different Linux archive")
if args.check:
    if contents != lines:
        raise SystemExit("Release checksum mismatch")
else:
    manifest.write_text(contents, encoding="ascii")
print(f"{len(names)} release assets {'verified' if args.check else 'hashed'}")
