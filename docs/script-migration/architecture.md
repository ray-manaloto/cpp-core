# Script migration architecture

Phase 1 places shared automation in cpp-core and leaves each consuming repository with thin
binaries or mise tasks. This document also records where the original goal should be narrowed.

## Pushback

Converting every script, mise task, and helper into C++ is the wrong default.

- Bootstrap and image-build scripts must run before a compiler or a packaged binary exists.
- hk-config is Pkl. Herdr mods are JavaScript. OpenCode plugins are TypeScript. Those hosts
  load those languages.
- A 500-byte POSIX helper that only `exec`s another command does not earn a binary, a release,
  and a new bootstrap dependency.
- cpp-core today is a C++26 logging / exec / threads library with named modules. Script
  automation is a different product surface. It belongs in this repository only as a separate
  `automation` component that does not pull quill, glaze, or stdexec.

The useful goal is: shared, tested C++ for process, filesystem, git, and CLI work, then
replace the scripts that actually share that work.

## Why the automation component is not a named C++ module

cpp-core's logging, exec, and threads libraries export named modules (`com.rsm.*`). FTLC 0.6.2
rejects those modules:

```text
error: FTLC does not support C++ modules other than `import std;`
```

FTLC is also C++23. `-std=c++26` adds only experimental contracts and pack indexing, and the
docs list no reflection. cpp-core and shipkit stay on C++26 with clang-p2996 and GCC 16.

The automation sources therefore use headers and a static library, the same shape as shipkit.
They compile as C++26 on the required compilers and as C++23 on FTLC. Named-module wrappers
can be added later for C++26 consumers; they are not required for the CLIs.

## Layout

```text
include/cpp-core/automation/   public headers
  cli.hpp  fs.hpp  process.hpp  log.hpp  toml.hpp  git.hpp  gh.hpp
src/automation/                implementations
src/cli/                       phase-1 pilot binaries
tests/automation/              unit tests, parity driver, original script copies
cmake/automation.cmake         targets
cmake/toolchains/host-automation.cmake
```

| Target | Role |
|---|---|
| `cpp-core-automation` / `cpp-core::automation` | static library |
| `cpp-core-host-check` | pilot |
| `cpp-core-link-private-patterns` | pilot |
| `cpp-core-retry-download` | pilot |
| `cpp-core-link-mise-fallback` | pilot |

The library is stdlib-only. That keeps FTLC honest: FTLC cannot link prebuilt or shared
libraries, so every dependency would have to be compiled from source on each FTLC build.
CLI11 and glaze, which shipkit uses, stay out of this component until a later decision.

`com.rsm.exec` is an event-loop sender library. It is not a process launcher. The automation
process runner is a new, smaller API.

## How repositories consume it

1. cpp-core builds and installs `cpp-core::automation` plus optional pilot binaries.
2. A consuming repository adds a thin `main` that parses argv and calls the library, or it
   vendors the installed binaries.
3. mise tasks become one-line calls to those binaries. The task TOML stays.
4. Doctor checks keep their names and call the binary instead of the old script.
5. shipkit remains the PR/worktree CLI. After an API review it can replace its own process
   runner with `automation/process`.

Do not put repo-specific policy (gate lanes, draft receipts, doctor matrices) into cpp-core.

## Build and packaging

Required builds stay the existing matrix: GCC 16 and clang-p2996, C++26, with ASan+UBSan
presets. New presets:

- `gcc16-automation-debug` / `gcc16-automation-asan`
- `p2996-automation-debug` / `p2996-automation-asan`
- `host-automation-debug` / `host-automation-asan` for machines that lack those compilers
  and vcpkg (this phase-1 VM used the host presets)

CI still requires the `gcc16-debug` and `p2996-debug` jobs. Those jobs now also run the
automation debug and asan workflows.

The vcpkg feature `automation` has no ports. The host presets skip vcpkg entirely.

Install rules export the static library, the public headers, and the pilot binaries.

## FTLC

`dotfiles-v2` installs every developer tool the other `ray-manaloto` projects use.
cpp-core does not fetch FTLC, and it does not keep its own install pin. The pin,
the SHA-256, and the container install live in `dotfiles-v2`. See `ftlc.md`.

An optional compile looks up `ftlc` on `PATH` in that environment. If the binary
is absent, the optional compile is skipped.

FTLC's role is an optional fast compile for agent iteration on x86-64 Linux. It is not a
release compiler:

- no ASan or TSan (UBSan only)
- no named modules
- no prebuilt `.a` / `.so` link
- only x86-64 Linux is stable
- plugins need a custom compiler from `plugins/build.sh`; the plugin API is experimental

Phase 1 compiled the automation sources and unit tests with FTLC 0.6.2, including
`-fsanitize=undefined`. That binary was checked against the digest that `dotfiles-v2`
now owns. Plugins were not built in phase 1. `dotfiles-v2` adds `bootstrap:ftlc-plugins`
for the plugin compiler, built from the pinned source tarball. KRAMPUS and ftlc-format
have no release assets, so `dotfiles-v2` records their commits and does not install them
yet. libclang comes from the container's existing LLVM 23 tree. Code-generating plugins
would need committed headers so Clang and GCC still build.

A go/no-go for wider FTLC use needs identical test results against Clang, a measured cold
build win at equal core counts, and almost no FTLC-only source. Phase 1 did not measure
cold-build time.

## Tradeoff recorded

Keeping one source set for Clang, GCC, and FTLC means the automation component cannot use
C++26 reflection, named modules, or libraries that FTLC cannot compile from source. That is
acceptable for process and filesystem helpers. It is not a reason to move logging or exec
off named modules.
