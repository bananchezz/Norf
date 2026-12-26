"""Install a transitive package tree offline; exercise locks and rollback."""
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
norf = Path(sys.argv[1]).resolve()


def command(*args, fail=False):
    p = subprocess.run([norf, "pkg", *args], cwd=app,
                       capture_output=True, timeout=15)
    assert p.returncode == int(fail), (args, p.stdout, p.stderr)


with tempfile.TemporaryDirectory() as work:
    app = Path(work) / "Проект 1"
    app.mkdir()
    dep = app / "dep"
    dep.mkdir()
    (app / "value.norf").write_text("v := 41\n")
    (dep / "main.norf").write_text('import "base"\nimport "util.norf"\nanswer := util.inc(base.v)')
    (dep / "util.norf").write_text("func inc(x) { return x+1 }")
    manifest = dep / "norf.json"
    manifest.write_text(json.dumps({"dependencies": {"base": "../value.norf"}}))
    command("init", "demo", "2.3.4")
    assert json.loads((app / "norf.json").read_text())["version"] == "2.3.4"
    command("init", "demo", fail=True)
    for invalid in ("../escape", "math", "CON", "a" * 65):
        command("add", invalid, "dep", fail=True)
    command("add", "calc", "dep")
    lock = app / "norf.lock"
    records = json.loads(lock.read_text(encoding="utf-8"))
    assert records["dependencies"]["calc/base"]["sha256"]["main.norf"] == hashlib.sha256((app / "value.norf").read_bytes()).hexdigest()
    lock.write_text(json.dumps(records, indent=2, sort_keys=True))
    command("list")
    command("install")
    (app / "src").mkdir()
    script = app / "src" / "app.norf"
    script.write_text('import "calc"\nprint(calc.answer)')

    def check(answer):
        assert subprocess.check_output([norf, script], cwd=work).strip() == str(answer).encode()

    check(42)
    (app / "value.norf").write_text("v := 6\n")
    command("install", fail=True)
    check(42)
    command("update", "calc")
    check(7)
    manifest.write_text(json.dumps({"dependencies": {"cycle": "."}}))
    command("update", fail=True)
    check(7)
    command("remove", "calc")
    assert not (app / "norf_modules" / "calc").exists()
    command("add", "bad", "http://example.invalid/x.norf", fail=True)
    (app / "norf_modules" / ".norf-managed").unlink()
    command("install", fail=True)
print("Package resolution, locks, boundaries and rollback passed")
