# FTLC

cpp-core does not install FTLC, and it does not keep an install pin.

`dotfiles-v2` is the one place that installs developer tools for the
`ray-manaloto` projects. The FTLC pin lives there:

- tool: `http:ftlc` version `0.6.2` in `unix/home/.config/mise/config.container.toml`
- lock: `unix/home/.config/mise/mise.container.lock`, SHA-256
  `67616cd9ab90d3e6ac9d6ac946d29fc38cf2ae6886465ee05f58a2b10b506d68`
- source and community-tool notes: `unix/home/.config/mise/assets/ftlc/pins.toml`

The pin is x86-64 Linux container only. linux/arm64 and macOS stay off because
those FTLC builds are experimental.

An optional compile uses `ftlc` from `PATH` after that environment is active.
If `ftlc` is missing, skip the optional compile. Do not download the compiler
from this repository.
