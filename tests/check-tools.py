"""Check syntax, source preservation, diagnostics and reformatting."""
from pathlib import Path
import subprocess
import sys
import tempfile

exe = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory() as d:
    p = Path(d) / 'скрипт с пробелами.norf'
    original = 'func greet(s="Норф") {\nprint(f"Hi {s}")  \n}\ngreet()\n'
    p.write_bytes(original.encode())
    subprocess.run([exe, "check", p], check=True)
    formatted = subprocess.check_output([exe, "fmt", p]).replace(b"\r\n", b"\n")
    assert b'\n    print(' in formatted and p.read_bytes() == original.encode()
    p.write_bytes(formatted)
    assert subprocess.check_output([exe,"fmt",p]).replace(b"\r\n", b"\n") == formatted
    assert subprocess.check_output([exe,p]).decode().strip() == 'Hi Норф'
    p.write_bytes(('func test() {\nprint(' + chr(96) + 'a\n  b  \nc' + chr(96) + ')\n}\ntest()\n').encode())
    before = subprocess.check_output([exe,p])
    p.write_bytes(subprocess.check_output([exe,'fmt',p]))
    assert subprocess.check_output([exe,p]) == before
    raw = b'print(`one\r\ntwo\nthree`)\n'
    assert subprocess.check_output([exe, 'fmt', '-'], input=raw) == raw
    for command in ["check","fmt","--check"]:
        x = subprocess.run([exe,command,"-"],input=b'print(1 + )',capture_output=True)
        assert x.returncode == 1 and b"<stdin>:1:" in x.stderr and not x.stdout
print("CLI aliases, non-destructive formatting and diagnostics passed")
