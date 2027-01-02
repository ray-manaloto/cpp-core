# Script migration architecture

The owner decided the home is shipkit. The surviving scripts become a separate
program inside shipkit, built with FTLC. cpp-core stays a pure library. Nothing
moves until shipkit 0.3.0 finishes its trial and the shipkit lead says where
the part goes. This document describes the four pilots that are still here.

## Decisions

Owner decisions, in the owner's words:

- "FTLC builds all converted code and mise tasks, on Linux x64, Linux arm64 and macOS arm64. GCC 16 and clang-p2996 only check the same sources."
- The home is shipkit. The lead recorded that decision and the reason: shipkit already starts programs with an enforced time limit, already talks to Git and GitHub, is released for three platforms, and dotfiles-v2 already installs it.
- The earlier sentence "The home of the converted code is open: cpp-core, shipkit or a new project. I decide after I have seen a map of all projects." is superseded.
- "Every script is first sorted into drop, mise, hk or convert. Only \"convert\" becomes C++."
- "Order: the four pilots first. Later, read-only tools first, and anything that deletes, uploads or merges last."

Proposal, not an owner decision: keep the pilots as C++23 headers and `.cpp`
files so FTLC 0.6.2 can build them, and keep CLI11 and glaze out.

## Why the automation component stays on headers

FTLC 0.6.2 rejects named modules other than `import std;`. It is a C++23
compiler. The automation sources therefore use headers and `.cpp` files. They
compile as C++23 on FTLC and as the same sources on GCC 16 and clang-p2996.

## Layout

```text
include/cpp-core/automation/   public headers
  cli.hpp  fs.hpp  process.hpp  log.hpp  toml.hpp  git.hpp  gh.hpp
src/automation/                implementations
src/cli/                       the four pilot binaries
tests/automation/              unit tests, parity driver, original script copies
cmake/automation.cmake         targets
cmake/toolchains/host-automation.cmake
```

| Target | Role |
|---|---|
| `cpp-core-automation` / `cpp-core::automation` | static library for the GCC and clang checks |
| `cpp-core-host-check` | pilot |
| `cpp-core-link-private-patterns` | pilot |
| `cpp-core-retry-download` | pilot |
| `cpp-core-link-mise-fallback` | pilot |

The library is stdlib-only. FTLC cannot link a prebuilt library, so a pilot
build compiles the library sources together with the pilot `main`.

`com.rsm.exec` is an event-loop sender library. It is not a process launcher.

## How a consumer would call a pilot

This is a proposal. It applies only after the home is chosen.

1. The chosen home builds the pilot binary with FTLC.
2. A caller runs that binary with the same arguments as the original script.
3. The original script stays in use until the FTLC binary has passed on
   linux/x64, linux/arm64 and macOS arm64.

Do not put repo-specific policy into the shared modules.

## Build and packaging

FTLC builds each pilot as a complete program. The unit tests and the parity
tests run on that binary, and again with `-fsanitize=undefined`.

GCC 16 and clang-p2996 check the same sources, including ASan. Those checks do
not replace the FTLC build.

The existing presets `gcc16-automation-debug`, `gcc16-automation-asan`,
`p2996-automation-debug` and `p2996-automation-asan` remain the check builds.
The host presets are for a machine that lacks those compilers.

## Three homes

| Home | What it would mean | Cost |
|---|---|---|
| cpp-core | The pilots stay in this repository, beside the C++26 logging library. | cpp-core already calls shipkit in its checks. If shipkit later moved onto cpp-core, each repository would depend on the other. |
| shipkit | The pilots move to the repository that already ships a C++ CLI. | shipkit's current code is C++26. The pilots would be a second language level in that repository. |
| A new project | The pilots get a repository that is neither the C++26 library nor the ship CLI. | A new repository, a new release path, and a new install pin. |

No release workflow and no binary pin are part of this pilot. Those depend on
the home, which is still open.

## FTLC

`dotfiles-v2` installs FTLC. cpp-core does not fetch it for developer machines.
CI installs the pinned 0.6.2 asset and checks the SHA-256 in `ftlc.md`. See
`ftlc.md`.
