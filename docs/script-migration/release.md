# Release and install path

cpp-core builds the converted CLI binaries. `dotfiles-v2` installs them.
Other repositories call the installed binaries and do not download cpp-core.

## Artifacts

A cpp-core tag `vX.Y.Z` publishes one tarball per platform:

- `cpp-core-automation-X.Y.Z-linux-x64.tar.gz`
- `cpp-core-automation-X.Y.Z-linux-arm64.tar.gz`
- `cpp-core-automation-X.Y.Z-macos-arm64.tar.gz`
- `SHA256SUMS`

Each tarball contains the `cpp-core-*` CLI binaries for that release. The
required release compilers are GCC 16 on Linux and the macOS C++26 toolchain
already used by this repository. The binaries are built from the same sources
as the `gcc16-automation` and `p2996-automation` presets.

cpp-core has no release yet. `.github/workflows/release.yml` publishes the
tarballs and `SHA256SUMS` when a `v*` tag is pushed. This repository does not
create that tag. Until the tag exists, a `dotfiles-v2` draft may name a
placeholder version, and mise tasks keep calling the original scripts.

## Install

After the first release, `dotfiles-v2` adds a mise pin for
`github:ray-manaloto/cpp-core` at that version, on every platform the release
ships. `mise lock` records the asset URL and SHA-256. The install lands in the
mise data directory, `/opt/mise` in a container and `~/.local/share/mise` on a
host, and the binaries are on `PATH` through mise shims.

A version bump updates the pin, the lock checksums, and nothing in the
consuming repositories except the task that already calls the binary.

## What consuming repositories do

1. Call the binary name that mise installed.
2. Keep the original script only until the consuming repository's CI is green
   on the binary.
3. Do not vendor the binary and do not fetch the release themselves.
