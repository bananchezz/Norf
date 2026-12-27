# Norf 0.3.0 benchmark suite

Run on Linux with procfs, Python 3.9+, Go 1.22+, loopback access, curl for the 0.2.0 executable and libcurl for 0.3.0. Use the same C compiler and flags for both Norf versions. Record the compiler versions and flags next to the results. The commands below assume a checkout with the v0.2.0 tag.

```sh
mkdir -p build/baseline-020
git archive v0.2.0 | tar -xf - -C build/baseline-020
cc --version
make -C build/baseline-020 -B CC=cc CFLAGS=-O3
make -B CC=cc CFLAGS=-O3
python3 benchmarks/suite.py build/baseline-020/norf ./norf --runs 9 --go go
```

The driver checks every answer, rotates the order of the four implementations and starts a fresh process for every sample. Each cell reports separate medians for elapsed milliseconds and peak RSS in MiB, after discarding one warm-up per task and runtime. Use at least nine measured runs. No external service or Go dependency is required.

- The same monotonic clock in the controller times every worker from a start signal to the first result line. Startup instead measures process launch through a flushed line containing 42. Process shutdown and compilation of Go binaries are excluded. Results include pipe and scheduling overhead. The Go compiler can inline functions and simplify loops.
- Linux `VmHWM` is sampled while the worker waits at the end. Memory includes process startup and runtime libraries. It excludes the test server, the controller and child processes, including curl launched by Norf 0.2.0. The latter makes the 0.2.0 HTTP memory figure a lower bound. CPU, HTTP and startup use separate Go executables built with `CGO_ENABLED=0` and `-trimpath`.
- Counter and range sum consecutive integers. Histogram counts 1,000 keys and sums frequencies. Lists append integers then sum. Text materializes repeated Unicode text as characters and counts one letter. Cycles create self-referencing dictionaries. Functions sum calls to the same arithmetic function. JSON decodes and re-encodes a compact ASCII object with nested values and checks exact output. Go uses standard generic JSON decoding, without a predeclared schema.
- HTTP sends 16 sequential GETs to a local HTTP/1.1 server with keep-alive. The concurrent workload sends 12 requests with a 10 ms server delay each. Norf 0.2.0 runs these **sequentially** because it lacks parallel I/O. Norf 0.3.0 uses `http.start` and `http.await`, CPython uses a thread pool and Go uses goroutines. The result measures end-to-end batch latency on loopback. It does not predict internet performance.
- The previous `compare.py` benchmark remains available for CPU-time comparisons. Its measurements use a different clock.
