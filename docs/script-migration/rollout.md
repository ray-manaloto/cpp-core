# Script migration rollout

Phase 1 delivered the inventory, this architecture, and four pilot conversions. Later phases
replace scripts only after parity tests exist. Each repository keeps its own PR.

## Order

1. **cpp-core** — land the `automation` component and required-compiler CI. Do not change
   logging, exec, or threads. Do not install FTLC here.
2. **dotfiles-v2 tools** — install FTLC 0.6.2 for the x86-64 Linux container, pinned by
   SHA-256. Other repositories consume that `ftlc` from `PATH`.
3. **dotfiles-v2 helpers** — switch doctor and container tasks to the pilot binaries behind
   a flag, keep the shell scripts until two green weeks, then delete the scripts.
4. **dotfiles-v2 process/git helpers** — `shared-checkout.sh`, `project-checkout-ff.sh`,
   `libexec/pr-ship/git`, gate-slot helpers. These share `automation/process` and `git`.
5. **shipkit** — optional dependency on `cpp-core::automation` for process execution, only
   if the API covers timeouts, process groups, and the landing environment allowlist.
6. **hk-config** — no conversion. Keep Pkl. At most, add a warning-only FTLC/KRAMPUS step
   for repositories that already build C++.
7. **skills, renovate-config, cpp-utilities** — small script sets; convert only helpers that
   already look like CLIs.
8. **toolchains** — leave compiler bootstrap scripts in shell. A C++ driver is optional
   after the toolchain can build itself.
9. **herdr-mods** — convert Python collectors and long shell helpers; leave Herdr JS mods.
10. **pc-hub** — one CLI for lifecycle/backup/config.
11. **opencode-utils, knowledge-base-v2, opencode-free-models** — product code, not glue.
    Convert only if the owner wants those products in C++.
12. **shared-memory-utils** — already C++26. Convert leftover task scripts last.

## Per-phase exit

- Parity tests against the original script for every converted entry point.
- GCC 16 and clang-p2996 builds, including ASan+UBSan.
- FTLC compile of the same sources when `dotfiles-v2` has put `ftlc` on `PATH` and the
  builder is x86-64 Linux.
- mise tasks call the binary; the old script remains until the consuming repo's CI is green.
- No curl-to-shell installs. `dotfiles-v2` pins FTLC by version and SHA-256. Other
  repositories do not download it.
- Destructive commands stay behind dcg; converted tools must not add new ones.

## What stays unconverted

Bootstrap, sourced shell glue, Pkl, host plugins, Dockerfiles, jq, vendored trees, and
research audit scripts. See `inventory.md`.

## Open decisions

- Whether cpp-core should publish the pilot binaries, or each repo should build its own
  thin `main` against the library.
- Whether shipkit should depend on cpp-core.
- Whether FTLC stays a `dotfiles-v2` container tool or later becomes a toolchains artifact.
  Either way, cpp-core consumes the installed binary and does not fetch it.
- Whether any C++26-only API is allowed in automation, which would drop FTLC from that
  component.
- Whether `host_check.sh` should stay shell after all, because it is tiny glue. The pilot
  converted it to prove exec and environment handling.
