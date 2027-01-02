# Script migration rollout

Phase 1 delivered the inventory, this architecture, the release path, and four
pilot conversions. Phase 2 converts dotfiles-v2 in reviewable batches. Each
batch has parity tests against the original scripts. mise tasks switch to the
cpp-core binaries only after `dotfiles-v2` has installed a pinned release.

## Decisions

- cpp-core builds the binaries. `dotfiles-v2` installs them. See `release.md`.
- shipkit stays on its own process runner until automation stabilizes.
- FTLC stays a `dotfiles-v2` mise pin. Automation is not compiled with FTLC.
- Automation may use C++26. GCC 16 and clang-p2996 remain the required builds,
  with ASan and UBSan.
- Every script becomes C++, except the cases listed in `inventory.md`.

## Shipkit criteria

shipkit moves onto `cpp-core::automation` only when all of these hold:

- The process runner covers timeouts, process groups, and the landing
  environment allowlist that shipkit uses today.
- The git and gh wrappers cover the shipkit call sites without changing ship
  or land behavior.
- shipkit's own tests pass against the cpp-core implementation.
- A shipkit release has used the cpp-core runner in CI for one green cycle.

Until then, shipkit is not migrated.

## Phase 2 batches

Counts are the current dotfiles-v2 tree. A batch is one pull request in
cpp-core for the binaries and parity tests, and one pull request in
`dotfiles-v2` for the task wiring after the release pin exists.

| Batch | Area | Count | Shared modules |
|---|---|---:|---|
| 1 | Remaining shell helpers in `tasks/lib` and `mise/lib` | 17 | process, fs, git, cli, log |
| 2 | `libexec` | 3 | process, git, gh |
| 3 | `tasks/py` programs, split by directory if a slice is large | 90 | process, fs, git, gh, toml |
| 4 | Doctor checks, one topic file at a time | 210 checks in 24 files | the modules those checks call |
| 5 | Global mise tasks other than bootstrap | 62 | process, fs, git |
| 6 | Project mise tasks and other `tasks/` programs outside `tasks/py` and `tasks/lib` | 127 | process, fs, git |
| 7 | `mise/lib` Python helpers | 179 | process, fs, git, gh, toml |
| 8 | Agent hook helpers that can become CLIs | listed in `inventory.md` | process, fs |

Batch 1 is first because those helpers are the shared checkout, lock, guest,
and host paths that later tasks call. Bootstrap tasks stay shell: they run
before a toolchain or a released binary exists.

## Per-batch exit

- Parity tests against the original script for every converted entry point.
- GCC 16 and clang-p2996 builds, including ASan and UBSan.
- The old script remains until the consuming repository calls the installed binary and CI is green.
- No curl-to-shell installs. `dotfiles-v2` pins cpp-core and FTLC by version and SHA-256.
- Destructive commands stay behind dcg. Converted tools do not add new ones.

## What stays unconverted

Pre-compiler bootstrap, and host-language plugins loaded by their apps. See
`inventory.md`.
