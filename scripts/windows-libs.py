"""Populate the Windows runtime directory from verified upstream binary releases."""
import hashlib
from pathlib import Path
import sys
import urllib.request
from zipfile import ZipFile

cache = Path("build/tools/030")
cache.mkdir(exist_ok=True, parents=True)
dest = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("build/cross")
dest.mkdir(exist_ok=True, parents=True)
licenses = dest / "third_party" / "win-libs"
licenses.mkdir(exist_ok=True, parents=True)


def verified(file, url, algorithm, expected):
    target = cache / file
    if not target.exists():
        with urllib.request.urlopen(url, timeout=90) as response:
            data = response.read(32 * 1024 * 1024)
        if hashlib.new(algorithm, data).hexdigest() != expected:
            raise SystemExit(f"Unexpected digest for {url}")
        target.write_bytes(data)
    if hashlib.new(algorithm, target.read_bytes()).hexdigest() != expected:
        raise SystemExit(f"Checksum mismatch: {target}")
    return ZipFile(target)


curl = "curl-8.24.0_4-win64-mingw"
with verified("curl.zip", f"https://curl.se/windows/dl-8.24.0_4/{curl}.zip", "sha256",
              "0dde57adcdb805c3eb0a1200d944527c19c16bddc84c5465ce3efdad7b4e4064") as z:
    (dest / "libcurl-x64.dll").write_bytes(z.read(curl + "/bin/libcurl-x64.dll"))
    (licenses / "curl.txt").write_bytes(z.read(curl + "/COPYING.txt"))
    for name in z.namelist():
        if name.startswith(curl + "/dep/") and Path(name).stem in ("COPYING", "LICENSE"):
            component = Path(name).parent.name
            if component.isalnum():
                (licenses / (component + ".txt")).write_bytes(z.read(name))

with verified("sqlite.zip", "https://www.sqlite.org/2026/sqlite-dll-win-x64-3550000.zip",
              "sha3_256", "5f7a30b2c16df8173222e9f2d32713ee894c0b8bc71e378d5880043ed3820a14") as z:
    (dest / "sqlite3.dll").write_bytes(z.read("sqlite3.dll"))
(licenses / "sqlite.txt").write_text("SQLite 3.55.0 — https://www.sqlite.org/copyright.html\n", encoding="utf-8")
print("Verified SQLite 3.55.0 and libcurl 8.24.0_4 for Windows")
