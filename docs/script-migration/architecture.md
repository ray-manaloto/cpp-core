# Script migration architecture

Phase 1 places shared automation in cpp-core and leaves each consuming repository with thin
binaries or mise tasks. This document also records where the original goal should be narrowed.

## Decisions

Raymond's phase 1 decisions, applied here:

- cpp-core builds every converted CLI. `dotfiles-v2` installs those binaries. Other
  repositories consume the installed tools.
- shipkit moves onto `cpp-core::automation` only after that library stabilizes. Shipkit is
  not migrated in this phase.
- FTLC stays a pinned mise download in `dotfiles-v2`, installed on linux/x64, linux/arm64 and macos/arm64, with the plugin compiler built by that install.
- The automation component may use C++26 features, including reflection and named modules.
  FTLC is not a compiler for automation.
- Every script becomes C++, including tiny glue such as `host_check.sh`. The exceptions are
  listed in `inventory.md`.

## Why the automation component started as headers

Phase 1 kept headers so the same sources could compile with FTLC. That constraint is gone.
The library may move to named modules and reflection when a conversion needs them. The
required compilers stay GCC 16 and clang-p2996, both in C++26, with ASan and UBSan.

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

The library is stdlib-only today. CLI11 and glaze, which shipkit uses, stay out of this
component until a later decision.

`com.rsm.exec` is an event-loop sender library. It is not a process launcher. The automation
process runner is a new, smaller API.

## How repositories consume it

1. cpp-core builds the CLI binaries and publishes them as release tarballs.
2. `dotfiles-v2` pins that release by version and SHA-256 and installs it with mise, the
   same way it installs shipkit. See `release.md`.
3. A consuming repository calls the installed binary. It does not download cpp-core itself.
4. mise tasks become one-line calls to those binaries. The task TOML stays.
5. Doctor checks keep their names and call the binary instead of the old script.
6. shipkit remains the PR/worktree CLI until the stabilization criteria in `rollout.md` hold.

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

`dotfiles-v2` installs FTLC. cpp-core does not fetch it. Automation is not compiled with
FTLC. See `ftlc.md` for which FTLC tools still apply.
