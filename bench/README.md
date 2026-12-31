# Event loop benchmark

Compares the two engines of `com.rsm.exec`: Boost.Asio, the default, and the native loop on epoll or
kqueue (`CPP_CORE_EXEC_NATIVE`). Both binaries come from the same source, `exec_bench.cpp`, and use
only the public interface. [RESULTS.md](RESULTS.md) has the numbers from Linux and macOS and the
recommendation.

Nothing here is built unless a preset asks for it. The four presets are `gcc16-bench`,
`gcc16-bench-native`, `p2996-bench` and `p2996-bench-native`. They build in `out/`, because the
header ceilings are measured over `build/`.

## Run it

```sh
cmake --preset gcc16-bench && cmake --build --preset gcc16-bench
cmake --preset gcc16-bench-native && cmake --build --preset gcc16-bench-native
# Linux only: the kernel's number for the tracepoint that counts system calls.
export CPP_CORE_BENCH_SYS_ENTER=$(sudo cat /sys/kernel/tracing/events/raw_syscalls/sys_enter/id)
python3 bench/run.py --rounds 10 out/gcc16-bench{,-native}/bench/cpp-core-exec-bench
```

`run.py` runs one binary at a time and changes their order in each round. It checks with `nm` that
each binary contains the engine that it names. The table gives the median over all rounds and the
middle half of the rounds in brackets. Where the middle halves of both engines overlap, it says
"within the spread" instead of a percentage. Linux needs `kernel.perf_event_paranoid` at 1 or lower for
the hardware counters, and at -1 for the system calls.

## Cases

| Case | One operation |
|---|---|
| `wake/thread/asleep`, `wake/thread/busy` | Another thread requests a stop. Ends when the receiver runs. |
| `bell/process/asleep/N`, `bell/process/busy/1` | Another process rings once for N followers. Ends when the last receiver runs. |
| `address/process/asleep` | Another process wakes a reader in `address::wait`. No loop takes part. |
| `read/later/N` | Another process writes one byte to one of N sockets that have a pending read. |
| `read/ready/N` | N sockets have a byte. Starts N reads and runs all receivers. Values are per read. |
| `timer/due` | Starts a timer with no delay and runs its receiver. |
| `timer/cancel` | Starts a timer of one hour, requests a stop and runs its receiver. |
| `helper` | Submits an empty job and waits for its completion. |
| `poll/quiet/N` | One `poll()` with N pending reads and no news. |

## What the numbers mean

- **Separate passes.** The first takes the time of each operation, for `p50_ns` and `p99_ns`. The second
  takes no times and reads the counters before the first operation and after the last. The counters
  are averages per operation. They include starting the wait, which the time of a remote wake does not.
- **System calls have a pass of their own on Linux.** Their tracepoint runs a few hundred kernel
  instructions for each call, which would otherwise be charged to the engine that makes more calls.
- **Asleep.** The waker waits 150 µs before each wake. A wake counts only if the owner had used far less
  processor time than had passed by then. On Linux the kernel must also have counted that the owner
  blocked. `slept` is the share of such wakes, and a case with less than 90% fails. `switches` counts how often the owner gave up its processor. On macOS it
  counts for the whole process.
- **Busy.** The owner calls `poll()` without a pause. It has no counters, because they would only show how
  long it spun. `polls` is the number of calls for each wake.
- **Counted code.** On Linux the counters cover the owner's thread, with the kernel apart. On macOS they
  cover the owner's process and include the kernel. There, `wake/thread/asleep` and `helper` contain the
  second thread too.
- **Heap requests.** `heap` counts the whole process. macOS sees `operator new` only.
- **Self-checks.** The program stops if a case takes more than 30 seconds, for example because a wake is
  missing, or if a receiver runs a wrong number of times. It leaves out a counter for instructions,
  cycles or `syscalls` that misses known work, and names it in the report as `rejected_counters`.
  `switches` and `syscalls_mach` have no such check.
