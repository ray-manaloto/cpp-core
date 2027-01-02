---
type: Project Document
title: AGENTS.md — cpp-core Agent Rules
description: Repository rules for agents working on cpp-core
resource: https://github.com/ray-manaloto/cpp-core
tags:
  - cpp-core
  - agent-rules
  - contributing
generated:
  by: human:ray-manaloto
  at: 2026-11-14T00:00:00Z
verified:
  - by: human:ray-manaloto
    at: 2026-11-14T00:00:00Z
status: stable
tags:
  - cpp-core
  - agent-rules
  - contributing
sources:
  - id: architecture-bundle
    resource: ./okf-bundles/architecture/index.md
    title: Architecture documentation bundle
  - id: audit-bundle
    resource: ./okf-bundles/audit/index.md
    title: C++26 features audit bundle
  - id: asan-leak-check
    resource: ./docs/asan-leak-check/README.md
    title: ASAN leak-check documentation
  - id: module-source-location
    resource: ./docs/module-source-location/README.md
    title: Module source location research
---

## AGENTS.md — cpp-core Agent Rules

### Repository: cpp-core

A small C++26 library: a logging module (`com.rsm.logging`), a string-catalog path, and C++26
static reflection. It builds with two compilers, GCC 16 (libstdc++) and clang-p2996 (libc++),
and it is deliberately conservative about what enters the module interface.

### Workflow Facts

- Run `mise run audit:test` before trusting the checker. Before every commit, `mise run audit:verify` must pass (hk `audit-verify` in check, fix, pre-commit and pre-push).

- The audit checkers are C++ binaries built by cpp-core (`cpp-core-audit`). The Python scripts stay until those binaries pass in CI, then CI, hk, and the mise tasks call the C++ binaries.

- Run `hk check --all` in the worktree. GitHub Actions runs `.github/workflows/ci.yml` free on this public repository. The main ruleset and `.shipkit.toml` (for READY) both require the aggregate `ci` check.

- Every change goes through a pull request. Use the **cpp-core-ship** skill before starting work in a new clone or worktree, committing, shipping or merging. Check the merging account's `users.noreply.github.com` address before the first commit or merge in a new clone. Agents use `shipkit worktree new <slug>` and `wt/*`, report the local gate in the PR and ship with the sanctioned `pr:ship` command. At READY, record the `post-task-learn` review and stop. Only the lead runs `pr:finish` (dotfiles-v2 D103, D167 and D205). Never push to `main`. The owner decides repository deletion, rewriting or force-pushing `main`, changing visibility and removing a protection.

- **Tools:** Per cpp-core's **D102** (2026-11-24, derived from the owner's standing rule to keep developer
  tools user-global; see [the decision](./okf-bundles/audit/decisions.md#d102-2026-11-24-developer-tools-leave-the-projects-mise-config);
  it overturns the 2026-11-15 project-lockfile ruling; the owner restated the rule on 2026-12-09, "all mise tools should be managed by the dotfiles-v2 project at user/global scope / so if you need something added request it from that session / else, scrub project scope mise tools/dependencides", [dotfiles-v2 #871](https://github.com/ray-manaloto/dotfiles-v2/issues/871)), cpp-core declares zero `[tools]` in `.mise.toml` and commits no root `mise.lock`.
  Python-packaged C++/CMake lint and format tools (`clang-format`, `cpplint`, `gersemi`) are pinned
  in `pyproject.toml` + `uv.lock` (`[tool.uv] package = false`, synced via `mise deps uv` /
  `uv sync --locked` on Python 3.14 for prebuilt `gersemi` wheels and run via `uv run --locked`),
  and advisory CI mirrors those mise pins in `.github/ci/mise.toml` + `.github/ci/mise.lock`
  (loaded in CI via `MISE_GLOBAL_CONFIG_FILE`).
  Never run `mise upgrade`. Find binaries with `mise which <tool>` or `.venv/bin/<tool>` for uv.
  Load **cpp-core-tools** for manual pin updates, Renovate PRs and dashboard warnings. Only the lead merges updates.

- **New scripts:** Pushes are checked for new one-off scripts and copied code (hk step `script-reuse`). Use an existing tool or shared code instead; with a good reason, add `Reuse-Justification: <reason>` to the last paragraph of a commit message. Nobody has to approve it. To check before a push: `hk run pre-push --step script-reuse </dev/null`.

- **Changing hk.pkl:** `hk validate` and `hk check` never run a step's `fix` command. Run
  `mise run hk:fix-smoke`, which runs `hk fix --all` on a scratch worktree of HEAD.

- **Research:** The notes live in [Audit Bundle](./okf-bundles/audit/index.md). The open items are in
  [open-items.md](./okf-bundles/audit/open-items.md); the owner's decisions are in
  [decisions.md](./okf-bundles/audit/decisions.md); `PARKED.md` is the map of the whole effort.

- **Review** applies to [every pull request, including dependency updates](https://github.com/ray-manaloto/cpp-core/issues/49#issuecomment-7720164353).
  [D103](https://github.com/ray-manaloto/dotfiles-v2/blob/29de6dc824773d493f338ee9e9e08966a7327eb1/docs/decisions/decisions-log.md?plain=1#L112) applies the same rules in every environment.
  Get a local Codex review before pushing and record Stage 1 evidence for the reviewed commit.
  Before merging, the lead reads the diff, checks how bot comments were addressed and confirms
  green `ci` on that same commit. Dotfiles-v2 D259 removed the GitHub OpenAI review and the wait for it.

- The `audit:verify` privacy scan checks tracked files and the working tree using git identity, repository history and the machine name. Add local patterns in untracked `.audit/privacy-patterns.txt`.

### The Lane

**The build lane is open.** On 2026-12-04 the owner reopened cpp-core builds, reversing the
research-only park of 2026-11-12 ([the ruling](./okf-bundles/audit/decisions.md#owner-ruling-2026-12-04-the-build-lane-reopens)):

- Builds, CMake and preset runs, tests, sanitizers and coverage are in scope again, and so are the
  source files
- Run all development compiles, builds and tests in the project container on `pc` (dotfiles-v2 [D39 and D46](https://github.com/ray-manaloto/dotfiles-v2/blob/29de6dc824773d493f338ee9e9e08966a7327eb1/docs/decisions/decisions-log.md?plain=1#L57-L59)).
  This placement gives people and agents a reproducible environment with the developer's privileges.
  Run one heavy build at a time. The `build` jobs in `.github/workflows/ci.yml` run on GitHub-hosted runners (#54).
- An open item that a compile or a run settles is settled by running it, and the result is
  recorded against the item's ID
- The presets pick their vcpkg triplet from the host (`cmake/toolchains/vcpkg-host.cmake`):
  `x64-linux-*` in the `pc` container guest, `arm64-linux-*` in a Linux container on Apple
  silicon, `arm64-osx-*` on the Mac. In the guest, clang-p2996 is the mise tool
  `packslip:github.com/ray-manaloto/toolchains/clang-p2996`, not on PATH: point `CPP_CORE_CXX` and
  `CPP_CORE_CC` at the `clang++` and `clang` in the `.mise-bins` directory under its
  `mise where` path for a p2996 preset

`PARKED.md` keeps the research record and the ordered plan for the reopened lane.

### The Rules

- **Both compilers keep working.** `gcc16` (GCC 16.2, libstdc++) and `p2996` (clang-p2996,
  libc++), both in C++26 mode. The preset matrix is in `cmake/presets/cpp-core.json`. A change
  that works on one and not the other is not done.

- Before working from the root, read the relevant nested instructions. [Modules](modules/AGENTS.md) covers the standard-library-free interface and private formatter, [tests](tests/AGENTS.md) covers the test framework, and [CI tools](.github/ci/AGENTS.md) covers the lockfile.

- **The vcpkg manifest and the overlay ports are the dependency contract.** The manifest is
  `vcpkg.json`; the overlays are in `ports/`; the triplet is in `triplets/`.

- **The catalog IDs are wire identifiers.** They are the `ID` attributes a MIPI Sys-T consumer
  decodes against, so an ID that moves between releases is a wire format that changed. `DEF-6` is
  the defect; `BUILD-7` is the decision that fixes it.

- **Custom formatters are written for `fmt` only** — quill bundles its own copy of fmt
  (`fmtquill`), and the two copies are structural, not an accident.

### Privacy

- **No private values in tracked files.** A machine name, host name, LAN address, tailnet name,
  account name, organisation name, real name or private project name is never written into a
  tracked file, a commit message, a pull request, an issue or a comment. A file that needs one
  becomes a template that reads the value at apply time, and the public text names only the role.

- **Forward-only.** Old branches, worktrees, commits, closed pull requests and old job logs are
  **not** scrubbed or backfilled. Nothing in the history is rewritten.

- **One rewrite, before the repository went public (2026-11-15).** The owner overrode the
  forward-only rule once: `git filter-repo` gave the early commits the noreply author identity and
  removed machine paths from old `.opencode/agents` files. Every commit hash changed, and the
  hashes the documents cite were remapped. The old history is kept only as a private bundle
  outside the repository. Forward-only holds again from here.

- **No key value is ever printed.** Report key-file paths only.

- **Values are injected with `mise run secret:set NAME`** — the value is piped in, never passed as
  an argument — and **never** with `fnox set`. `secret:set` is a task in the user's global mise
  config, not in this repository, which keeps secret handling out of the tracked files; a clone
  without that global config does not have it.

- **On this machine, `fnox get`, `exec`, `export`, `edit`, `tui`, `mcp`, `push` and `list --values`
  may not be run.** Use `fnox --non-interactive proxy run -- <command>`.

### Audit Conventions

Read [audit instructions](docs/cxx26-features-audit/AGENTS.md) before changing audit parts, IDs,
baselines or citations. Load **cpp-core-audit** to add research, query or regenerate the registry,
or refresh measurements and anchors. Read [script instructions](scripts/AGENTS.md) for checker
changes and the script index. Only the owner moves acceptance thresholds.

### Agent Skills

Project skills live under `.agents/skills/`. Open the matching file directly if needed.

- [cpp-core-ship](.agents/skills/cpp-core-ship/SKILL.md) covers worktrees, shipping and lead merges.
- [cpp-core-tools](.agents/skills/cpp-core-tools/SKILL.md) covers dependency updates and Renovate.
- [cpp-core-audit](.agents/skills/cpp-core-audit/SKILL.md) covers audit maintenance and queries.
- `implement` — build one ticket from an existing plan, staged, not committed.
- `implement-spec` — build every open ticket of a spec, one worker per ticket.
- `work` — set the repository up, then name the next ready ticket.
- `visual-plan` — publish a plan as a commentable page.
- `ticket-retro` — the retrospective when a ticket or spec is finished.

### Full Documentation

All documentation has been migrated to OKF bundles. See the bundles for complete documentation:

| Bundle | Path | Description |
|--------|------|-------------|
| Architecture | `./okf-bundles/architecture/` | 7 visual documents (components, wire protocol, sequences, dependencies, open issues, decisions) |
| Audit | `./okf-bundles/audit/` | 21-part C++26 features audit (70 open items, 19 decisions, verification system) |
| ASAN Leak Check | `./docs/asan-leak-check/README.md` | ASAN leak-check analysis |
| Module Source Location | `./docs/module-source-location/README.md` | Module source location research |

### Quick Reference

| Task | Command |
|------|---------|
| Run all checks | `mise run hk:check` |
| Format all files | `mise run hk:fix` |
| Run audit verification | `mise run audit:verify` |
| Run all CI checks | `mise run ci` |
| Install hooks | `mise run hooks:install` |
| Validate hk config | `mise run hk:validate` |
| Run pre-commit | `mise run pre-commit` |
| Validate commit msg | `mise run commit-msg` |
| List stale tool pins | `mise run tools:outdated` |
| Check the lockfile | `mise run tools:lock-check` |
| Smoke-test hk fix commands | `mise run hk:fix-smoke` |

### Key Files

| File | Purpose |
|------|---------|
| `hk.pkl` | hk configuration: shared steps for check, fix, pre-commit and pre-push, plus commit-msg |
| `.mise.toml` | tool-free task runner config, `[deps.uv]`, doctor checks, and task includes |
| `pyproject.toml` | pinned Python-packaged C++/CMake lint/format tools (`clang-format`, `cpplint`, `gersemi`) |
| `uv.lock` | locked wheels for `pyproject.toml` `[dependency-groups].dev` |
| `.github/ci/mise.toml` | advisory CI tool pins loaded via `MISE_GLOBAL_CONFIG_FILE` |
| `.github/ci/mise.lock` | locked CI tool versions, URLs and checksums for `linux-arm64`, `linux-x64` and `macos-arm64` |
| `.clang-format` | clang-format configuration |
| `.rumdl.toml` | rumdl configuration (MD013, MD041, MD052, MD033 disabled) |
| `.cpplint` | cpplint configuration (line length 120, disable specific checks) |
| `vcpkg.json` | vcpkg manifest (dependencies, overlays) |
| `PARKED.md` | Work status map (pointer to bundles) |
| `AGENTS.md` | This file |
| `README.md` | Project overview (pointer to bundles) |
