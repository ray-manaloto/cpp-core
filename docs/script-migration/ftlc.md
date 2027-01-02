# FTLC

FTLC 0.6.2 builds the converted automation programs. GCC 16 and clang-p2996
check the same sources. cpp-core does not install FTLC.

`dotfiles-v2` installs FTLC with the mise `github:rysana-os/ftlc` backend on
linux/x64, linux/arm64 and macOS arm64. linux/x64 is the stable build.
linux/arm64 and macOS are experimental. The checksums live in the dotfiles-v2
mise lock. The pc Linux host does not get FTLC. See dotfiles-v2 pull request
2022.

CI installs FTLC with mise from `.github/ci/mise.toml` and `.github/ci/mise.lock`,
using that same version and those same SHA-256 values. The FTLC job fails when
`ftlc` is missing.

| Platform | Asset | SHA-256 |
|---|---|---|
| linux/x64 | `ftlc-x64-linux` | `67616cd9ab90d3e6ac9d6ac946d29fc38cf2ae6886465ee05f58a2b10b506d68` |
| linux/arm64 | `ftlc-a64-linux` | `6d856ee44332223061b4c559b2f54d5510e0407d660e20d5649019a7e4adeed6` |
| macOS arm64 | `ftlc-a64-macos` | `3f081ea65947327bc62a0c39e0326e93cad166b48c94a3a820c9c88a1a7d5bd2` |

## Build rules

The automation sources are C++23 headers and `.cpp` files. They do not use
named modules other than `import std;`, reflection, or other C++26-only
features. FTLC cannot link a prebuilt library, so each pilot is compiled as one
program from its sources. CLI11 and glaze stay out.

FTLC can run `-fsanitize=undefined`. It has no AddressSanitizer. The ASan run
stays on GCC 16 or clang-p2996.

## Other FTLC tools

| Tool | Use |
|---|---|
| `ftlc` | Builds the converted programs. |
| `ftlc-plugins` | Built by the mise install in `dotfiles-v2`. The pilots do not require it. |
| `ftlc-refactor` | Review tool. It needs libclang. |
| `ftlc-format` | Not installed yet. The upstream tree has no release asset. |
| KRAMPUS | Not installed yet. The upstream tree has no release asset. |
