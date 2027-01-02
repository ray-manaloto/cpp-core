# FTLC

cpp-core does not install FTLC, and automation is not compiled with FTLC.

`dotfiles-v2` installs FTLC 0.6.2 for the x86-64 Linux container, pinned by
SHA-256, and builds the plugin compiler there. See dotfiles-v2 pull request
2022. linux/arm64 and macOS stay off because those FTLC builds are experimental.

## What still applies

| Tool | Use |
|---|---|
| `ftlc` | Not a compiler for cpp-core automation. GCC 16 and clang-p2996 are the required builds. |
| `ftlc-plugins` | Built in `dotfiles-v2` by `bootstrap:ftlc-plugins`. cpp-core does not require it. |
| `ftlc-refactor` | Still useful. It needs libclang, which the container LLVM 23 tree provides. It is a review tool, not a build compiler. |
| `ftlc-format` | Not installed yet. The upstream tree has no release asset. |
| KRAMPUS | Not installed yet. The upstream tree has no release asset. |

Phase 1 compiled the automation sources with FTLC to prove the header layout.
That compile is no longer part of cpp-core CI.
