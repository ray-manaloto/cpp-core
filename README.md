---
type: Project Document
title: cpp-core — C++26 Logging Library
description: A small C++26 library: a logging module (`com.rsm.logging`), a string-catalog path, and C++26 static reflection
resource: https://github.com/ray-manaloto/cpp-core
tags:
  - cpp-core
  - cpp26
  - logging
  - module
  - cib
  - quill
generated:
  by: human:ray-manaloto
  at: 2026-11-14T00:00:00Z
verified:
  - by: human:ray-manaloto
    at: 2026-11-14T00:00:00Z
status: stable
tags:
  - cpp-core
  - cpp26
  - logging
  - module
  - cib
  - quill
sources:
  - id: architecture-bundle
    resource: ./okf-bundles/architecture/index.md
    title: Architecture documentation bundle
  - id: audit-bundle
    resource: ./okf-bundles/audit/index.md
    title: C++26 features audit bundle
  - id: asan-leak-check
    resource: ./docs/asan-leak-check/README.md
    title: ASAN leak-check documentation
  - id: module-source-location
    resource: ./docs/module-source-location/README.md
    title: Module source location research
---

## cpp-core

A small C++26 library: a logging module (`com.rsm.logging`), a string-catalog path, and C++26
static reflection. It builds with two compilers, GCC 16 (libstdc++) and clang-p2996 (libc++),
and it is deliberately conservative about what enters the module interface.

> **This is a pointer document.** The full documentation has been migrated to OKF bundles.
> See the linked bundles below for complete documentation.

### Quick Links

| Topic | Documentation |
|-------|---------------|
| **Architecture** | [Architecture Bundle](./okf-bundles/architecture/index.md) — 7 visual documents with Mermaid diagrams |
| **C++26 Features Audit** | [Audit Bundle](./okf-bundles/audit/index.md) — 21-part audit with 70 open items |
| **ASAN Leak Check** | [ASAN Leak Check](./docs/asan-leak-check/README.md) |
| **Module Source Location** | [Module Source Location](./docs/module-source-location/README.md) |
| **Build & Test** | See [Build](#build) section below |
| **Logging** | See [Architecture Bundle → Component Diagram](./okf-bundles/architecture/01-component-diagram.md#component-responsibilities) |

### Layout

| Path | What it is |
|------|------------|
| `modules/logging/` | The `com.rsm.logging` module: the logging library's public interface. |
| `modules/exec/` | The `com.rsm.exec` module and its stdexec sender adapter. |
| `modules/threads/` | The `com.rsm.threads` module for configuring the calling thread. |
| `include/cpp-core/logging/` | The headers that the module's implementation and the cib path share. |
| `src/` | The application: the CIB demo (`app.cpp`), the reflection demo (`reflection_demo.cpp`) and the quill logger (`logging/quill_logger.cpp`). |
| `tests/` | The tests, written with [ut](https://github.com/stephenberry/ut). |
| `cmake/` | The toolchain, the presets, the catalog and the include-what-you-use integration. |
| `ports/` | The vcpkg overlay ports. |
| `docs/` | The research: the [C++26 and third-party features audit](okf-bundles/audit/index.md), the ASan leak-check analysis and the module source-location study. |
| `scripts/` | The checks that do not need a compiler: `mise run audit:verify` runs them all, `mise run audit:measure` measures the project. |

### Build

```sh
cmake --workflow --preset gcc16-release    # configure + build + test
cmake --workflow --preset p2996-debug
cmake --list-presets                       # all presets
```

The presets pick their vcpkg triplet from the host: `x64-linux` or `arm64-linux` in a Linux
container, `arm64-osx` on the Mac. The lane section of [AGENTS.md](AGENTS.md) says how the
project's container guest finds clang-p2996.
A build tree configured before the presets picked their triplet from the host keeps its old
toolchain and triplet in its cache; configure it again once with `cmake --fresh --preset <name>`.

| Compiler | debug | release | asan | tsan | rtsan | iwyu |
|---|---|---|---|---|---|---|
| GCC 16.2 (`-freflection`) | `gcc16-debug` | `gcc16-release` | `gcc16-asan` | none on macOS | none | none |
| clang-p2996 (libc++, reflection) | `p2996-debug` | `p2996-release` | `p2996-asan` | `p2996-tsan` | `p2996-rtsan` | `p2996-iwyu` |

The presets in the table build `logging`. `gcc16-mixed-asan`, `p2996-mixed-asan` and
`p2996-mixed-tsan` build and test `logging`, `exec` with shared address waits, and `threads` with the
same sanitizers.
Every `asan` preset includes UndefinedBehaviorSanitizer. Only those of clang-p2996 check for leaks.
In test cases that run in a forked child, leaks are only found in the wake tests, and only on Linux.
Configuring stops if the build directory was first configured with another sanitizer. Use `--fresh` then.

Run `cmake --workflow --preset p2996-rtsan` with the fork's RealtimeSanitizer runtime.
It instruments project code and reuses the regular p2996 dependency triplet. The test
initializes the logger before checking a log-level read inside a nonblocking function.
Startup, message emission and flushing remain outside that boundary. A separate test
requires the sanitizer to diagnose an intentional allocation.

See [Architecture Bundle → Dependency Graph](./okf-bundles/architecture/04-dependency-graph.md) for full dependency graph and version matrix.

### Build metrics

With CMake 4.5 or newer, run `cmake --workflow --preset gcc16-metrics` or
`cmake --workflow --preset p2996-metrics`. Use the same compiler environment as
for the corresponding debug build. Both workflows collect a local Google Trace
with command durations and process metrics. Clang also emits detailed time traces.
Use the workflow command so CMake indexes the steps together.

These two build presets set `SCCACHE_RECACHE=1`. A cache hit can restore an
object without running the compiler or writing Clang's time trace. With this
setting, sccache recompiles the files Ninja schedules and refreshes their cache
entries. An unchanged build still skips compilation.

This query lists the ten longest GCC compile steps with duration in milliseconds,
source and peak resident memory in KiB when available. CMake can record separate
dependency scans and compilations for one source. Check the event's command before
attributing time to a particular phase.

```sh
jq -r 'map(select(.cat == "compile")) | sort_by(-.dur) | .[:10][] |
  [.dur / 1000, .args.source, .args.processMetrics.maxRSS] | @tsv' build/gcc16-metrics/.cmake/instrumentation/v1/data/trace/*.json
```

A no-op build has no compiles to rank. Save a trace before rerunning. Process
metrics can describe a launcher alone. For detail inside Clang, open the
`*.cpp.json` traces beside the object files. Compare like builds with the same
toolchain, input, parallelism and cache state. Keep raw traces local because
command lines can contain private paths.

### Static analysis

Run `mise run cpp:analyze` to build and test all components with `p2996-mixed-debug`.
The driver verifies the compilation database against the CMake File API, then runs
the shared hk-config profile with the fork's `clang-tidy`. It checks each project
translation unit, including the assembled logging module and generated catalog.
If a unit reports an error or the analyzer crashes, the driver checks the remaining
units before failing the command. The compiler-free `hk check` stays separate.
CI runs the same driver with `.github/ci/include-check.yaml`, which only checks the
includes of these units: nothing unneeded, nothing missing. The file names what it
does not cover, such as our own headers. To repeat that locally:
`CPP_CORE_TIDY_CONFIG="$(cat .github/ci/include-check.yaml)" python3 -I -B mise/ci/debug.py --analyze`.
The current fork can abort on project code. [Issue #73](https://github.com/ray-manaloto/cpp-core/issues/73)
tracks the affected units and reproduction steps.

### Installed package

After building a debug, release, asan or tsan preset, run `mise run audit:package <preset>`.
It installs the build, moves the installation and builds an outside project against it.
CI does this for all of these presets with both compilers (tsan with clang-p2996 only).
The command also takes the mixed asan and tsan presets, which CI does not run yet.

Use the compiler family and the C++ library that built the package: GCC with libstdc++, or
Clang with libc++. If Clang uses libstdc++ by default, put `-stdlib=libc++` in `CMAKE_CXX_FLAGS`.
On a mismatch, `find_package(cpp-core)` stops and names both sides. A project that uses an asan or tsan package needs the same
sanitizer flags.

### Thread startup

Select `-DCPP_CORE_COMPONENTS=threads` or use a mixed preset. After installation, request
`find_package(cpp-core CONFIG REQUIRED COMPONENTS threads)`, link `cpp-core::threads`
and `import com.rsm.threads;`. Glaze is private to the implementation.

Call `com::rsm::threads::configuration::load` once with a path to a JSON array such as
`[{"name":"reader"},{"name":"writer","core":2}]`. It checks every profile. A failed
load leaves the configuration empty. Before launching workers, call `check(name)`
for each required name. Each worker calls `apply(name)` before logging. Check
`.failure` against `error::none` on both load and apply. Keep the configuration alive
and unchanged until the workers finish.

Names must be unique, nonempty and free of NUL bytes. Linux allows 15 bytes, macOS 63.
On Linux, `core` is a logical CPU in the calling thread's allowed mask, checked at
load and again at apply. Omitting it preserves affinity. macOS returns
`error::unsupported` for any fixed core. Call `com::rsm::threads::current()` on the
worker to read its OS name, single allowed CPU (`-1` when unpinned or unsupported) and
scheduling. A nonzero `native` indicates a read error.

`apply` changes one setting after the other and reads each one back. If a step fails, it
undoes the steps before it. `.failure` and `.native` name the cause. A nonzero `.restore`
is the first native error in undoing the steps or in checking the undo. The thread may then
keep some of the changes. If the only problem is that the system did not take the old CPU mask
in full, it is `EINVAL`.
`error::not_confirmed` means that the system accepted a setting but reports another value.
On macOS, `.native` and `.restore` hold either an `errno` value or a Mach error. The two number
ranges overlap, so `strerror` can name the wrong cause. With `error::bad_priority` from `apply`,
`.native` is a Mach error.

#### Priority

A profile can also ask for a priority. A setting that it leaves out stays unchanged. A
setting of the other system is `error::unsupported` when the file is loaded.

```json
[{ "name": "writer", "core": 2, "fifo": 1 }]
```

On Linux, `fifo` asks for the `SCHED_FIFO` policy with a priority from 1 (lowest) to 99.
Without the right to do so, `apply` returns `error::permission_denied`. The process needs
`CAP_SYS_NICE`, or an `RLIMIT_RTPRIO` limit of at least the priority (`ulimit -r`,
`LimitRTPRIO=` in a systemd unit). The library never tries to get this right by itself.
Threads and processes that the worker starts inherit its policy and its core. A worker that
has the `SCHED_RESET_ON_FORK` flag keeps it, and then they do not inherit the policy.

```json
[
  { "name": "reader", "qos": "utility" },
  { "name": "audio", "realtime": { "period_ns": 10000000, "computation_ns": 1000000, "constraint_ns": 2000000 } }
]
```

On macOS, a profile has either `qos` or `realtime`. Neither needs a permission.

- `qos` is `background`, `utility`, `default`, `user_initiated` or `user_interactive`.
  `error::permission_denied` means here that the thread has left the QoS system, for example
  after a time budget or a call to `pthread_setschedparam`. It cannot return. macOS has no
  public call that asks the kernel for the class, so the confirmation is the record that
  `qos_class_self` returns.
- `realtime` is a Mach time budget: at most `computation_ns` of work within `constraint_ns`,
  every `period_ns`. Leave out the period if the work is not periodic. The kernel raises the
  computation to half of the constraint, and `current().budget` shows the values in force. It
  also has limits for the computation that it does not publish. `apply` returns
  `error::bad_priority` for a value outside them. A time budget ends the thread's QoS class for
  good, so undoing it reports a `.restore` error.

### Execution

The default build selects `logging`. Use `cmake --workflow --preset gcc16-exec-debug` or
`cmake --workflow --preset p2996-exec-debug` for `exec` alone. The `gcc16-address-debug` and
`p2996-address-debug` workflows build it with `CPP_CORE_EXEC_ADDRESS_WAIT=ON`. The `gcc16-mixed-debug` and
`p2996-mixed-debug` workflows build all three components. Run `mise run audit:package gcc16-mixed-debug` or
`mise run audit:package p2996-mixed-debug` to check how a relocated installation handles
missing dependencies of unrequested and optional components. The audit measures each
component in its own build directory. CI prints how many third-party headers
each build reaches with each compiler. The count is information and has no limit.

After installation, use `find_package(cpp-core CONFIG REQUIRED COMPONENTS exec)` and link
`cpp-core::exec`. Include `<cpp-core/exec.hpp>` for the module and its sender adapter.
`com::rsm::exec::execution` names the execution library. The
[installed example](tests/consumer/installed_exec.cpp) connects a receiver and completes a wait.

Create, start, finish and destroy each `wait_slot` on its owning thread. The slot and the
connected operation must stay at stable addresses until delivery. Keep the ticket from
the start of a wait for its completion. When reconstructing a slot in the same storage
while old answers can still arrive, pass its last ticket's generation to the constructor.
A stop request can come from another thread. A custom source must provide a `wake()`
callable on a const source from that thread, before `start()` and during delivery.
The owner still finishes the cancelled wait, then the receiver can reuse its place.

#### Waiting on the operating system

The default implementation uses Boost.Asio. Installed consumers link the archive
and use stdexec through the sender adapter. See [the installed example](tests/consumer/installed_exec.cpp)
for a timer and [the loop tests](tests/loop_test.cpp) for descriptor and signal waits.
Wrap a wait such as `loop.read(key)` in `com::rsm::exec::sender` and connect and start it.
Keep the operation and its receiver's state alive through completion. A wake can be a
hint, so check the receiver's state again after each `run_one()`. Use `poll()` for a
nonblocking pass. Each pass limits the number of handlers according to the loop's
capacity so a receiver that keeps rearming can yield to the caller.
Only the owning thread drives, closes or destroys the loop. A stop
from another thread wakes the owner, which delivers the cancellation. `close()` drains
pending waits before returning.

For a comparison, build a second copy with `CPP_CORE_EXEC_NATIVE=ON`. It uses
`epoll` on Linux or `kqueue` on macOS with the same public module and tests.
The signal handler wakes the loop for both process- and thread-directed
signals. It writes to a private nonblocking `eventfd` on Linux and a
nonblocking socket pair on macOS. Keep the build directories separate
so the default remains available.

```sh
cmake --preset gcc16-exec-debug -B out/native -DCPP_CORE_EXEC_NATIVE=ON
cmake --build out/native --parallel 4
ctest --test-dir out/native --no-tests=error --output-on-failure
```

- `add(fd)` borrows an open descriptor. Keep it open until `remove(key)` returns.
  One read and one write can wait together. A cancelled operation retains its place
  until delivery. A pending socket error counts as readiness. The caller can still
  read buffered data and inspect the error. `gateway(fd)` reserves a spare place.
- Use a `std::uint64_t` flag for both `loop::follow` and `bell::target`.
  On Linux, callers using `unsigned long long` may need to change the declaration
  and rebuild. The flag still holds a 24-bit lifetime and a 40-bit wait number.
- On macOS, set `O_NONBLOCK` on every socket that you send with, for `bell::ring`,
  `bell::ring_path` and `bell::notify_all`. A blocking writer can wait for space
  despite `MSG_DONTWAIT`, so the publisher rejects it. Keep the flags stable
  across duplicates. The loop sets this flag on its own pair.
- `bell::ring_path` rings a reader by the path of its datagram socket, so one socket
  serves many readers. Set `target::path` to use it in `bell::notify_all`. The answer
  `not_known` means that the sender's own buffer is full, or that its size could not be
  read: open a new socket and ring again.
- `loop::replace_bell` takes a datagram socket that is bound to a path, so programs can
  ring the loop without a handle from it. The caller creates, replaces and removes the
  path. Anyone who may write to it can ring, so set the permissions of its folder. The
  native engine refuses such a socket.
- If `bell::notify_all` returns false, a ring can have failed, but an entry can also be
  invalid or its flag belong to another lifetime. If the entry is valid and its lifetime
  matches the flag, `bell::ring_path` gives the reason for a target with a path, and
  `bell::ring` for any other. Calling `notify_all` again is safe, because it skips targets
  that were rung and have not started a new wait. Use a new sending socket for targets with
  a path.
- `process(pid)` uses a handle slot and `folder(path)` uses a dedicated slot. Use
  `read(key)` on either. The loop owns these watches. The caller reaps its child or
  checks the directory contents. An exited child can still be registered until it
  is reaped. Losing the directory reports `bad_handle`. Remove the watch, register
  it again and rescan. A kernel watch limit reports `no_room`.
  On Linux, the parent watch detects replacement even while a descriptor keeps
  the old directory open. If the parent denies read access, registration returns
  `permission_denied`. If the queue overflows, the loop checks both watches.
  A successful read then calls for a rescan. If identity cannot be confirmed,
  the read reports `bad_handle`.
- `after(ms)` takes one of `capacity::timers`. `safety_after(ms)` has one separate
  timer. Both count only the time that the computer is awake, on Linux and macOS.
  Setting the system clock does not move them. Set `capacity::clock_ms` to a
  monotonic millisecond clock for tests and call `poll()` after advancing it.
  If cancellation wins after the loop dequeues a
  signal or directory change, the next wait receives that notification.
- Set `capacity::signal` to a dedicated signal number for `signal()`. Zero
  disables signal waits. A second loop requesting the same signal reports
  `already_waiting`. Keep each dedicated signal blocked on sibling threads
  through `close()`. Block these signals before starting threads or constructing
  loops so their helpers inherit the mask. Then unblock each signal only on
  its owner thread. If the owner starts another thread or loop, block the
  signal again during creation.
  Closing cancels the wait and restores the previous signal action. The loop
  discards notifications it has already dequeued without raising the signal
  again. Asio's process-wide pipe stores only signal numbers. If that pipe
  stays open, a later owner can receive an unread signal even after `close()`
  returns. Treat the signal as a hint and check the underlying state.
  A signal still pending in the operating system follows the disposition in
  effect when it is unblocked.
- After `fork()`, the child must call an exec function or `_exit()` without using the
  inherited loop. Its inherited handler ignores the dedicated signal until exec.
  To change that behavior, block the signal around the fork and restore the
  desired disposition in the child before unblocking it.
- Construction checks for nine free descriptors and runs the five wait types once.
  Resource exhaustion returns `no_room`. If the loop cannot open `/dev/null`
  for another reason, construction reports `bad_handle`.
  If a per-wait byte limit is too small, `status()`
  returns `place_too_small` and `short_place()` identifies the wait type.

### Logging

Two logging paths share one quill logger: the **module path** and the **catalog path**.

See [Architecture Bundle → Component Diagram](./okf-bundles/architecture/01-component-diagram.md) for full details.

#### Module Path

```cpp
import com.rsm.logging;
com::rsm::logging::info("The answer is {}", 42);
```

#### Catalog Path

```cpp
#include <cpp-core/logging/cib_quill.hpp>

namespace my_module {
CIB_LOG_MODULE("my_module");
auto f() {
  CIB_INFO("The answer is: {}", 42);          // compile-time arg folded into format string
  CIB_INFO("point has {} data members", count); // runtime arg interpolated by quill
}
}
```

See [Architecture Bundle → Wire Protocol](./okf-bundles/architecture/02-wire-protocol.md) for wire format comparison.

### Runtime profiling

On Linux, run `mise run cpp:profile` with the installed clang-p2996 toolchain
and `llvm-xray`. It builds and tests `p2996-profile` with debug information,
then traces the example application. Each run creates a fresh directory under
`build/p2996-profile` for the trace and `account.csv`. The task checks that the
report includes `demo::run()` and prints its row.

The example exercises the logging and reflection paths. Tracing even the
shortest functions adds overhead. Use this profile to inspect calls and their
relative costs. Measure release performance on representative inputs separately.

### Tests

The tests use [ut](https://github.com/stephenberry/ut):

```cpp
import com.rsm.logging;
#include "ut/ut.hpp"
using namespace ut;

suite tests = [] {
  "the level can be set and read back"_test = [] {
    com::rsm::logging::set_level(com::rsm::logging::level::warning);
    expect(com::rsm::logging::current_level() == com::rsm::logging::level::warning);
  };
};
```

### Key Rules

- **Both compilers keep working.** `gcc16` (GCC 16.2, libstdc++) and `p2996` (clang-p2996, libc++), both in C++26 mode.
- **The module interface stays free of the C++ standard library.** (See [Architecture Bundle → Component Diagram](./okf-bundles/architecture/01-component-diagram.md#boundary-rules-enforced))
- **`modules/logging/format.hpp` is private.** It is the module's own formatter; it is not in the public interface.
- **The vcpkg manifest and the overlay ports are the dependency contract.** The manifest is `vcpkg.json`; the overlays are in `ports/`; the triplet is in `triplets/`.
- **The catalog IDs are wire identifiers.** They are the `ID` attributes a MIPI Sys-T consumer decodes against.
- **Custom formatters are written for `fmt` only** — quill bundles its own copy of fmt (`fmtquill`), and the two copies are structural.
- **The test framework's module variant is not used.** `import ut;` makes the `std` module reachable in the test translation unit and GCC 16 then collides with the standard headers the test file needs.

### Privacy

- No machine name, host name, LAN address, tailnet name, account name, organisation name, real name or private project name is ever written into a tracked file.
- This is forward-only — old branches, worktrees, commits, closed pull requests and old job logs are **not** scrubbed.
- No key value is ever printed. Report key-file paths only.
- Values are injected with `mise run secret:set NAME` - the value is piped in, never passed as an argument. `secret:set` is a task in the user's global mise config, not in this repository; a clone without that global config does not have it.

### Full Documentation

See the OKF bundles for complete documentation:

| Bundle | Description |
|--------|-------------|
| [Architecture](./okf-bundles/architecture/index.md) | 7 visual documents with Mermaid diagrams (components, wire protocol, sequences, dependencies, open issues, decisions) |
| [Audit](./okf-bundles/audit/index.md) | 21-part C++26 features audit (70 open items, 19 decisions, verification system) |
| [ASAN Leak Check](./docs/asan-leak-check/README.md) | ASAN leak-check analysis |
| [Module Source Location](./docs/module-source-location/README.md) | Module source location research |

### Agent Skills

- `implement` - build one ticket from an existing plan, staged, not committed.
- `implement-spec` - build every open ticket of a spec, one worker per ticket.
- `work` - set the repository up, then name the next ready ticket.
- `visual-plan` - publish a plan as a commentable page.
- `ticket-retro` - the retrospective when a ticket or spec is finished.
