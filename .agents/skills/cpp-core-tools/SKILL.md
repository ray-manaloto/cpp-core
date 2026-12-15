---
name: cpp-core-tools
description: Use before updating advisory CI tool pins, reviewing a Renovate PR, or diagnosing Dependency Dashboard warnings in cpp-core.
---

# Tool updates

Under D102 developer tools live at user/global scope (`dotfiles-v2`, including `hk`, `betterleaks`,
`hadolint`, `jactionlint`, `kingfisher`, `lychee`, `node`, `osv-scanner`, `pkl`, `prettier`,
`npm:renovate`, `ruff`, `rumdl`, `shellcheck`, `shfmt`, `tombi`, `ty`, `typos`, `uv`, `zizmor`).

## Manual pin updates

1. Run `mise run tools:outdated` and edit `.github/ci/mise.toml`. Keep `lockfile_mode = "merge"`.
2. Regenerate `.github/ci/mise.lock` with
   `MISE_IGNORED_CONFIG_PATHS="$HOME/.config/mise" MISE_GLOBAL_CONFIG_FILE="$PWD/.github/ci/mise.toml" mise lock --global`.
3. Run `mise run tools:lock-check`, then `mise run tools:lock-verify` (slow, installs into an empty directory).

## Renovate PRs

Renovate, with the `ray-manaloto/renovate-config` preset (`v1.2.0`) in `renovate.json`, opens update PRs against `.github/ci/mise.toml`, `pyproject.toml`,
and `uv.lock`. No update merges itself: `renovate.json` turns automerge off because the
`main` ruleset requires no check, so an agent checks the PR out in a worktree and runs `hk check --all`, and only
the lead merges it. `pr:ship` takes only `wt/*` branches, so it does not run on a Renovate branch,
and the interim gate under **Review** in the root AGENTS.md does not cover these PRs (open on issue #49).

## Warning history

`mise run renovate:problems` lists the "Repository Problems" in each
revision Renovate saved to the Dependency Dashboard (#12), with its time. It shows when a warning
appeared and went away, not what raised it, and a run that left the dashboard unchanged saves no
revision: before you name a cause or say a run was clean, quote that run's log on
developer.mend.io, including the WARN line's `branch=`.
