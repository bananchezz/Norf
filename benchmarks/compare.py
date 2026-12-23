"""Linux: python3 benchmarks/compare.py ./norf-0.1.0 ./norf [--runs 7]

Use equally optimized native builds. Each sample is a fresh process. Only
the workload's CPU time is measured; peak RSS includes interpreter startup.
Python and Norf programs must produce the same independently checked result.
"""
import sys
import time


def counter(n):
    total = 0
    i = 0
    while i < n:
        total += i
        i += 1
    return total


def iterate(n):
    total = 0
    for i in range(n):
        total += i
    return total


def histogram(n):
    counts = {}
    for i in range(n):
        key = i % 1000
        counts[key] = counts.get(key, 0) + 1
    return sum(counts.values())


def lists(n):
    items = []
    for i in range(n):
        items.append(i)
    return sum(items)


def text(n):
    chars = list("abёж🐾" * n)
    return chars.count("ё")


def cycles(n):
    total = 0
    for i in range(n):
        a = {"items": [i]}
        a["cycle"] = a
        total += a["items"][0]
    return total


TASKS = {
    # function, problem size, expected numeric answer
    "counter": (counter, 1_000_000, 499_999_500_000),
    "range": (iterate, 1_000_000, 499_999_500_000),
    "histogram": (histogram, 200_000, 200_000),
    "lists": (lists, 200_000, 19_999_900_000),
    "text": (text, 120_000, 120_000),
    "cycles": (cycles, 80_000, 3_199_960_000),
}


def sample(command, name):
    from pathlib import Path
    import subprocess

    _, size, expected = TASKS[name]
    with subprocess.Popen([*command, name, str(size)], stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE, text=True) as process:
        line = process.stdout.readline()
        if not line:
            raise RuntimeError(f"No result: {name} via {command}")
        # wait4's ru_maxrss may include the parent VM's high water mark.
        # VmHWM is reset by exec and reflects only this interpreter.
        status = Path(f"/proc/{process.pid}/status").read_text()
        peak = int(next(s for s in status.splitlines() if s.startswith("VmHWM:")).split()[1])
        extra, _ = process.communicate("\n", timeout=10)
        value, elapsed = line.split()
        if process.returncode or extra or int(value) != expected:
            raise RuntimeError(f"Bad result: {name} via {command}: {line!r} {extra!r}")
        return float(elapsed) * 1000, peak / 1024


def main():
    # Keep the measurement harness out of the Python worker's memory.
    import argparse
    import os
    from pathlib import Path
    import statistics
    import subprocess

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", type=Path)
    parser.add_argument("candidate", type=Path)
    parser.add_argument("--runs", type=int, default=7)
    args = parser.parse_args()
    if args.runs < 1 or not Path("/proc/self/status").exists():
        parser.error("Linux procfs and a positive sample count are required")
    script = Path(__file__).resolve()
    commands = [(str(path.resolve()), str(script.with_suffix(".norf")))
                for path in (args.baseline, args.candidate)]
    commands.append((sys.executable, str(script), "--worker"))
    versions = [subprocess.check_output([cmd[0], "--version"], text=True).strip()
                for cmd in commands]
    print(f"Median of {args.runs} runs after one discarded run per task, {os.uname().machine}")
    print("| Task | Size | " + " | ".join(f"{v} ms / MiB" for v in versions) + " | Speedup |")
    print("|---|---:|---:|---:|---:|---:|")
    for name, (_, size, _) in TASKS.items():
        results = [[] for _ in commands]
        for trial in range(args.runs + 1):
            # Rotate order to spread thermal and other time-dependent effects.
            for index in range(len(commands)):
                i = (trial + index) % len(commands)
                pair = sample(commands[i], name)
                if trial:
                    results[i].append(pair)
        medians = [[statistics.median(col) for col in zip(*rows)] for rows in results]
        values = " | ".join(f"{ms:.2f} / {rss:.2f}" for ms, rss in medians)
        print(f"| {name} | {size} | {values} | {medians[0][0]/medians[1][0]:.2f}× |", flush=True)


if __name__ == "__main__":
    if sys.argv[1:2] == ["--worker"]:
        op, n = TASKS[sys.argv[2]][0], int(sys.argv[3])
        start = time.process_time()
        result = op(n)
        elapsed = time.process_time() - start
        print(result, elapsed, flush=True)
        input()
    else:
        main()
