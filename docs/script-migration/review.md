# Convert-list review

This is a review of the recommended sort. It converts nothing. Line numbers are from the checkouts read for this review: dotfiles-v2 and cpp-core. The skills and toolchains trees were not in those checkouts, so those eleven convert entries are not re-judged here.

## mise or hk can keep the job

These convert entries are already a doctor check or an hk step. The registration can stay. Converting the body is a separate choice.

| Entry | Evidence |
|---|---|
| `tasks/py/host_check.sh` | Doctor checks call it. `mise/conf.d/doctor-host.toml:23` |
| `tasks/py/altitude_lint.py` | hk step `test-altitude`. `hk.pkl:589` |
| `tasks/py/isolated_import_lint.py` | hk check. `hk.pkl:664` |
| `tasks/py/usage_flag_parity.py` | hk lists the script. `hk.pkl:687` |
| `unix/home/.config/mise/lib/git-hooks-effective.sh` | Doctor check. `unix/home/.config/mise/conf.d/doctor-git.toml:11` |
| `unix/home/.config/mise/lib/guest-state-check.sh` | Doctor checks. `unix/home/.config/mise/conf.d/doctor-guest-state.toml:12` |
| `cpp-core/scripts/verify_audit.py` | CI audit job. `.github/workflows/ci.yml:75` |
| `cpp-core/scripts/check_mise_lock.py` | CI audit job. `.github/workflows/ci.yml:76` |

`host_check.sh` only skips or execs. `tasks/py/host_check.sh:9-13`. mise can keep that wrapper. It does not need its own program.

## Belong together

| Group | Why |
|---|---|
| `lib/deps_apt_pin/*.py` | One apt-pin command. The package is the unit. |
| `lib/codex_trust/*.py` | One trust command. |
| `lib/fleet/watch*.py` | One watch command. `watch_queues.py` imports the queue reader. |
| `lib/disk_watch/*.py` | One disk check. |
| `lib/env_smoke/*.py` and `lib/env_stats/*.py` | Each directory is one command. |
| `scripts/anchor_citations.py`, `audit_index.py`, `verify_audit.py` | One audit command. `mise/audit/tasks.toml:4-6` already runs `verify_audit.py`. |
| `tasks/lib/link-private-patterns.sh` and `link-mise-fallback.sh` | Both only create a checked symlink. Keep them together if they stay convert. |

## No longer called

A scan of dotfiles-v2 and cpp-core, including extensionless mise tasks, found a caller for every convert entry in those two trees. Two files looked uncalled until the extensionless tasks were included:

- `unix/home/.config/mise/lib/secret-helpers.sh` is sourced by `unix/home/.config/mise/tasks/secret/set:80`.
- `unix/home/.config/mise/lib/agentsview-bin.sh` is sourced by `unix/home/.config/mise/tasks/agentsview/status:7`.

## Unclear

| Entry | What the code settles |
|---|---|
| `libexec/gate/remote-legs-guest.sh` | The guest does not need an installed binary. The caller streams this file to `ssh`. `libexec/gate/remote-legs-guest.sh:3` and `tasks/py/remote_gate_legs.py:4`. |
| `tasks/offload/oracle/keys` | It needs `oci` and `mise run secret:set` already installed. `tasks/offload/oracle/keys:15` and `:26`. It also writes a private key, so it is not an early read-only convert. |
| `lib/fleet/watch_queue_files.py` | Callers send the source text. `lib/fleet/watch_queues.py:15`. A guest with an older checkout is the reason given at `watch_queue_files.py:1`. |
| `docker/apt-mirror/capture.sh` and `retry.sh` | The capture stage copies the shell scripts and runs them. `docker/apt-mirror/Dockerfile:26-28`. No compiled helper is in that stage. |
| `assets/container/apt-sources.sh` | The same capture stage copies it before the first package snapshot. `docker/apt-mirror/Dockerfile:19` and `:27`. |
| `assets/container/apt-snapshot-guard.sh` | It wraps a package install during the image phase. `apt-snapshot-guard.sh:2`. A binary has to be in the image before that phase, which this tree does not provide. |
| `assets/container/apt-snapshot-preflight.sh` | A copied program can run before package sources are prepared: `mise` is copied in and run first. `docker/ubuntu/Dockerfile:127` and `:155`. The preflight itself runs after `apt-sources.sh` and before the package install. `docker/ubuntu/Dockerfile:156` and `:160-162`. The build copies the shell script and runs it with bash. `docker/ubuntu/Dockerfile:138` and `:160`. The script uses the base image's `apt-get` and `apt-helper`. `apt-snapshot-preflight.sh:30-31`. No compiled preflight is in the tree yet. |
| `assets/agentsview/agentsview-wrapper.sh` | It locates the mise install itself. `agentsview-wrapper.sh:6-10`. It cannot depend on a later program install. |
| `assets/agentsview/pull-gate.sh` | It is an ssh forced command. `pull-gate.sh:2`. The remote contract names this script. |
| `assets/board/vb-proxy-wrapper.sh` | It locates the mise install itself. `vb-proxy-wrapper.sh:7-8`. |
| `pitchfork/opencode-password.sh` | The daemon sources it. `opencode-password.sh:5-8`. A separate executable is not what the supervisor runs today. |
| `hooks/agy-pwf-sync.py` | Still open. The bootstrap order is not settled. The file is a SessionStart hook. `agy-pwf-sync.py:2`. |
| `lib/responses_agent/runner.py` | Still open. The code does not name an SDK that preserves the tool contract. |

## First ten

Small, read-only, and already tested. The four pilots stay first where they are already built. These ten are the next review order, not a conversion start. `tasks/py/host_check.sh` is out: mise can keep that wrapper, and it needs no program. `tasks/py/host_check.sh:9-13`.

1. `tasks/py/decisions_log_check.py` — `tests/test_decisions_log_check.py:10`
2. `tasks/lib/apt-cache.sh` — `tests/test_apt_cache.py:9`
3. `unix/home/.config/mise/lib/git-hooks-effective.sh` — `tests/test_git_hooks_effective.py:15`
4. `unix/home/.config/mise/lib/guest-state-check.sh` — `tests/test_project_containers.py:49`
5. `tasks/py/altitude_lint.py` — `tests/test_altitude_tools.py:65`
6. `tasks/py/isolated_import_lint.py` — `hk.pkl:664`
7. `tasks/py/usage_flag_parity.py` — `hk.pkl:687`
8. `cpp-core/scripts/check_mise_lock.py` — `.github/workflows/ci.yml:76`
9. `cpp-core/scripts/verify_audit.py` — `scripts/test_verify_audit.py:1`
10. `cpp-core/scripts/anchor_citations.py --check` — `scripts/anchor_citations.py:13`

## Last

Anything that deletes, uploads, merges, or writes a secret stays last: `libexec/pr-ship/git`, `tasks/py/pr_finish.py`, `tasks/py/pc_trash.py`, `tasks/py/ref_publish.py`, `tasks/secret/set`, and `tasks/offload/oracle/keys`.
