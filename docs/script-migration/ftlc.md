# FTLC

cpp-core does not install FTLC, and automation is not compiled with FTLC.

`dotfiles-v2` installs FTLC 0.6.2 with the mise `github:rysana-os/ftlc` backend
on linux/x64, linux/arm64 and macos/arm64. linux/x64 is the stable build.
linux/arm64 and macOS are experimental and still installed. The checksums live
in the dotfiles-v2 mise lock. The pc Linux host does not get FTLC: that host is
a runtime host and carries no compiler pin. See dotfiles-v2 pull request 2022.

## What still applies

| Tool | Use |
|---|---|
| `ftlc` | Not a compiler for cpp-core automation. GCC 16 and clang-p2996 are the required builds. |
| `ftlc-plugins` | Built by the mise install of `ftlc-plugins` in `dotfiles-v2`. cpp-core does not require it. |
| `ftlc-refactor` | Still useful. It needs libclang: the container LLVM 23 tree on Linux, and Homebrew LLVM on macOS. It is a review tool, not a build compiler. |
| `ftlc-format` | Not installed yet. The upstream tree has no release asset. |
| KRAMPUS | Not installed yet. The upstream tree has no release asset. |

Phase 1 compiled the automation sources with FTLC to prove the header layout.
That compile is no longer part of cpp-core CI.
