"""Run Norf cases on Windows, or via a cross-platform runner such as QEMU."""
import pathlib
import shutil
import subprocess
import sys
import tempfile

root = pathlib.Path(__file__).resolve().parents[1]
command = sys.argv[1:]
if not command:
    raise SystemExit("usage: python tests/check-target.py [emulator] path/to/norf")
command[-1] = str(pathlib.Path(command[-1]).resolve())
if len(command) > 1:
    command[0] = str(pathlib.Path(shutil.which(command[0]) or command[0]).resolve())


def run(*args, cwd=root):
    p = subprocess.run(
        [*command, *args], cwd=cwd, stdin=subprocess.DEVNULL,
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=60,
    )
    return p.returncode, p.stdout.replace(b"\r\n", b"\n"), p.stderr


def verify(args, expected, cwd=root):
    status, stdout, stderr = run(*args, cwd=cwd)
    if status or stdout != expected:
        raise SystemExit(f"{args} failed: {status}, stdout={stdout!r}, stderr={stderr!r}")


count = 0
for folder in ("tests/cases", "examples"):
    for path in sorted((root / folder).glob("*.norf")):
        result = root / ("tests/cases" if folder == "tests/cases" else "tests/examples") / path.stem
        script = str(path.relative_to(root))
        error = result.with_suffix(".err")
        if error.exists():
            status, out, err = run(script)
            if status != 1 or error.read_bytes().strip() not in err:
                raise SystemExit(f"{script} failed: {status}, stdout={out!r}, stderr={err!r}")
        else:
            verify([script], result.with_suffix(".out").read_bytes().replace(b"\r\n", b"\n"))
        count += 1
print(f"Target programs and examples passed: {count}", flush=True)

verify(["--version"], b"Norf 0.1.0\n")
verify(["main.norf"], (root / "tests/examples/hello.out").read_bytes().replace(b"\r\n", b"\n"))
with tempfile.TemporaryDirectory() as work:
    folder = pathlib.Path(work) / "Проверка с пробелами"
    folder.mkdir()
    (folder / "модуль.norf").write_text('text := "Привет, "\n', encoding="utf-8")
    (folder / "запуск.norf").write_text(
        'import m "модуль.norf"\nimport "io"\nimport "os"\n'
        'io.write("файл.txt", m.text)\nio.append("файл.txt", os.args[1])\n'
        'assert(io.exists("файл.txt"))\nprint(io.read("файл.txt"))\n', encoding="utf-8",
    )
    verify(["запуск.norf", "мир!"], "Привет, мир!\n".encode(), cwd=folder)
print("Target version, main.norf, Unicode paths, arguments, imports and file I/O passed")
