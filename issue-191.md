## Context

Epic: #189

The owner decided: "FTLC builds all converted code and mise tasks, on Linux x64, Linux arm64 and macOS arm64. GCC 16 and clang-p2996 only check the same sources."

That replaces the earlier plan in which `automation` could use C++26-only features and FTLC would not compile it. The four pilots are C++23 headers and `.cpp` files so FTLC 0.6.2 can build them. FTLC is installed by dotfiles-v2 (dotfiles-v2 #2022).

## What is decided

- FTLC builds the converted programs.
- GCC 16 and clang-p2996 check the same sources.
- linux/arm64 and macOS arm64 stay unproven until the FTLC matrix on those GitHub runners finishes.

## What is not decided

The home of the converted code is open: cpp-core, shipkit, or a new project. The owner decides after seeing a map of the projects.

Plugin tools such as ftlc-format and KRAMPUS are not the build. They stay uninstalled until they publish release assets (dotfiles-v2 #2042).

## Acceptance criteria

- [ ] The four pilots build with FTLC on linux/x64, linux/arm64, and macOS arm64, including `-fsanitize=undefined`.
- [ ] A platform whose FTLC run has not passed keeps the original script.
- [ ] The owner chooses the home of the converted code.
