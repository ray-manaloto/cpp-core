# Script migration rollout

The four pilots come first. Nothing beyond those four is converted in this
change. The home of the converted code is open.

## Decisions

Owner decisions, in the owner's words:

- "FTLC builds all converted code and mise tasks, on Linux x64, Linux arm64 and macOS arm64. GCC 16 and clang-p2996 only check the same sources."
- "The home of the converted code is open: cpp-core, shipkit or a new project. I decide after I have seen a map of all projects."
- "Every script is first sorted into drop, mise, hk or convert. Only \"convert\" becomes C++."
- "Order: the four pilots first. Later, read-only tools first, and anything that deletes, uploads or merges last."

## Current stop

- No merge, tag, or release. The first release stays on hold.
- No release workflow and no binary pin. Those depend on the home.
- No move of shipkit onto cpp-core. cpp-core already uses shipkit in its
  checks, so that move would make each repository depend on the other.
- The earlier batch pull requests stay as they are.

## Later order

Proposal, after the pilots and after the home is chosen:

1. Sort each remaining script into drop, mise, hk, or convert.
2. Convert read-only tools first.
3. Convert tools that delete, upload, or merge last.

## Pilot exit

- Each pilot is a complete FTLC program, not an object file.
- Unit tests and parity tests run on that binary, then again with
  `-fsanitize=undefined`.
- GCC 16 or clang-p2996 runs the ASan check on the same sources.
- Parity compares exit code, stdout, stderr, and changed files, including
  error cases.
- linux/arm64 and macOS arm64 are not done until they run on those machines.
  Where a test has not run, the original script stays in use.
- The original script stays until the consuming repository calls the binary
  and that repository's checks pass.

## What stays unconverted

A script sorted as drop, mise, or hk is not rewritten as C++. See
`inventory.md`.
