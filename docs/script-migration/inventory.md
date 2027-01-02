# Script migration inventory

Phase 1 snapshot of automation across the owner's GitHub repositories.
Dates are 2027-01-01. Commit SHAs are the default-branch tips read for this inventory.

## Snapshot

| Repository | SHA | Visibility |
|---|---|---|
| `cpp-core` | `cc74aa9` (main at branch start) | public |
| `dotfiles-v2` | `9bb046fc2e0b1b04222b1c678e2a543766ede2fa` | public |
| `hk-config` | `a7beca045542824266e420b989d76d6d08c19343` | public |
| `skills` | `92c203faef0dff20371d93a76d6ca69e050724a6` | public |
| `toolchains` | `620a2e34640cd6ccf21606b30cd5e237bce2bb1a` | public |
| `shipkit` | `712c72d2b7c7e81dc350892ce7daed871f323463` | public |
| `herdr-mods` | `82c4f8b68eedc18716a57e6ca0f6dc47d2de91d7` | private |
| `opencode-utils` | `82c27e71dd9f40ee4bf4c77ecd5c1e02a8f4c9c2` | private |
| `renovate-config` | `f9475b1318060400c4cd7910746370aac97f4256` | public |
| `shared-memory-utils` | `b4ed17ebe1609340946807b3765f1578b606c124` | private |
| `cpp-utilities` | `4f575170a284371a2084c45dda7732da48fb4fd6` | public |
| `pc-hub` | `22a47dc8500a64c63f7b3ab1146c515b409e7c8a` | private |
| `opencode-free-models` | `1e4397d0430ae5b5686bfbb45e43e7cbbdf57893` | private |
| `knowledge-base-v2` | `b49b69034aa4446c03c844fa10e19da0cddb2ca3` | private |

Archived or inactive repositories (`dotfiles-legacy`, `cpp-standard`, `macos-development-environment`,
`claude-code-marketplace` sunset) are out of scope. Older `dotfiles` is superseded by `dotfiles-v2`.

## Size

Counts below are production automation, not fixtures. Tests stay with the original language until the
converted tool has its own C++ tests.

| Repository | Production scripts / tasks / helpers | Notes |
|---|---:|---|
| dotfiles-v2 | ~430 | 90 `tasks/py`, 81 global mise tasks, ~120 project mise tasks, 164 doctor checks, 12 libexec/lib shell helpers, docker helpers, agent hooks |
| hk-config | 4 mise tasks + Pkl helpers | Almost no shell; the catalog is Pkl |
| skills | 9 scripts | Catalog, publish, skill checks |
| toolchains | 8 scripts | clang-p2996 build/pack/smoke |
| shipkit | 1 leftover Python test helper + JS Actions | Already a C++26 CLI/library |
| herdr-mods | ~90 JS/Python helpers + 9 mise tasks | Herdr UI mods stay JavaScript |
| opencode-utils | large TS/Python packages | Plugins must stay in the host language |
| renovate-config | 2 test helpers | Policy lives in JSON |
| shared-memory-utils | 13 mise/CMake/shell tasks | Already C++26 modules |
| cpp-utilities | 8 tools | Fixture/registry shell and CMake |
| pc-hub | ~15 Python modules + docker entrypoints | Hub lifecycle |
| cpp-core | 13 audit Python scripts + mise tasks | Research checkers |
| knowledge-base-v2 | prototype Python package | Product code, not glue |
| opencode-free-models | 8 scripts | Catalog/probe tooling |

Every script becomes C++. The exceptions are listed in [Do not convert](#do-not-convert).

## Proposed target modules

Shared modules live in cpp-core as the `automation` component. The library may use C++26
named modules and reflection. Repo-specific CLIs stay thin and are installed by `dotfiles-v2`.

| Module | Role |
|---|---|
| `cpp-core/automation/process` | fork/exec, capture, tee, PATH lookup |
| `cpp-core/automation/fs` | HOME, symlinks, directories |
| `cpp-core/automation/cli` | argv and environment |
| `cpp-core/automation/log` | stderr diagnostics |
| `cpp-core/automation/toml` | minimal TOML scalars |
| `cpp-core/automation/git` | `git -C` wrapper |
| `cpp-core/automation/gh` | `gh` wrapper |
| `dotfiles-host-check` | pilot CLI for `host_check.sh` |
| `dotfiles-link-private-patterns` | pilot CLI |
| `dotfiles-retry-download` | pilot CLI |
| `dotfiles-link-mise-fallback` | pilot CLI |
| `shipkit` (existing) | PR/worktree workflows; consume automation later |

## Do not convert

These are the only exceptions. Everything else in this inventory is converted to C++.

| Item | Reason |
|---|---|
| Bootstrap installers (`tasks/bootstrap/*`, `host/mise-install`, container first-run, `host_check` is not in this set) | They must run before a compiler or a released cpp-core binary exists |
| hk-config `helpers.pkl` / `presets.pkl` / `reuse.pkl` | hk loads Pkl. The files become thin shims that call the C++ CLIs where a hook step can exec a binary |
| Herdr mods (`mods/**/*.js`) | The Herdr host loads JavaScript. A mod becomes a thin shim that calls the C++ CLI where the host allows an external command |
| OpenCode plugins and other host-loaded JS/TS/Python plugins | The app loads that language from a fixed path. The plugin becomes a thin shim that calls the C++ CLI where the host allows an external command |
| mise task TOML | mise is the task runner. The task file stays and calls the installed C++ binary |
| Dockerfiles and compose files | They are image definitions, not programs a compiler can replace |
| Vendored and offline trees | Third-party or generated files, not first-party automation |
| Test files | They stay until the replacement CLI has C++ tests and parity |

`host_check.sh` is converted. Tiny glue is not an exception.

## dotfiles-v2

### libexec

| Path | Language | What it does | Depends on | Target |
|---|---|---|---|---|
| `libexec/pr-ship/git` | Python | Git adapter that releases a gate lane after shipkit's direct push | git, flock, env contract | `automation/process` + shipkit; convert after process module is proven |
| `libexec/pr-draft/gh` | Python | Draft-PR promotion and Graphify ask around `gh` | gh, git, receipts | `automation/gh`; later, after shipkit owns more of ship |
| `libexec/gate/remote-legs-guest.sh` | shell | Guest half of remote gate legs | ssh/guest env | keep until guest bootstrap has the C++ runtime |

### tasks/lib

| Path | Language | What it does | Depends on | Target |
|---|---|---|---|---|
| `tasks/lib/apt-cache.sh` | shell | Probe the optional apt cache health endpoint | curl | convert; the caller passes the cache host |
| `tasks/lib/container-mise-rollback.sh` | shell | Atomic rollback of ~/.config/mise around bootstrap | mv, trap | keep: bootstrap |
| `tasks/lib/guest-rc.sh` | shell | Guest shell rc helpers | shell | keep or later CLI |
| `tasks/lib/guest-run-flags.sh` | shell | Flags for guest runs | shell | later |
| `tasks/lib/guest-state.sh` | shell | Guest state helpers | shell | later |
| `tasks/lib/link-mise-fallback.sh` | shell | Link ~/.local/share/mise to the container data dir | ln, HOME | **pilot: converted** |
| `tasks/lib/link-private-patterns.sh` | shell | Link private-patterns into ~/.config/agents | ln, HOME | **pilot: converted** |
| `tasks/lib/pc-docker.sh` | shell | Host docker helpers | docker | later |
| `tasks/lib/pc-host.sh` | shell | Host identity helpers | shell | later |
| `tasks/lib/project-checkout-ff.sh` | shell | Fast-forward a project checkout | git | `automation/git` |
| `tasks/lib/project-lock.sh` | shell | Project lock protocol | flock | `automation/process` |
| `tasks/lib/project-workspace.sh` | shell | Workspace sync | git, rsync-like copies | later |
| `tasks/lib/shared-checkout.sh` | shell | Safe detached checkout that refuses lost commits | git | `automation/git` |

### tasks/py

Each file is a Python 3 program invoked by mise tasks or doctor checks. Default target:
`dotfiles-<name>` CLI on the automation modules, unless noted.

| Path | Language | What it does | Depends on | Target |
|---|---|---|---|---|
| `tasks/py/allowance_watch.py` | Python | allowance watch | Python stdlib / git / gh / mise as used by the file | `dotfiles-allowance-watch` |
| `tasks/py/altitude_lint.py` | Python | altitude lint | Python stdlib / git / gh / mise as used by the file | `dotfiles-altitude-lint` |
| `tasks/py/betterleaks_cli.py` | Python | betterleaks cli | Python stdlib / git / gh / mise as used by the file | `dotfiles-betterleaks-cli` |
| `tasks/py/build_cache_cleanup.py` | Python | build cache cleanup | Python stdlib / git / gh / mise as used by the file | `dotfiles-build-cache-cleanup` |
| `tasks/py/ci_cache_leak_scan.py` | Python | ci cache leak scan | Python stdlib / git / gh / mise as used by the file | `dotfiles-ci-cache-leak-scan` |
| `tasks/py/ci_changes.py` | Python | ci changes | Python stdlib / git / gh / mise as used by the file | `dotfiles-ci-changes` |
| `tasks/py/ci_image_build_check.py` | Python | ci image build check | Python stdlib / git / gh / mise as used by the file | `dotfiles-ci-image-build-check` |
| `tasks/py/ci_image_resource_trace.py` | Python | ci image resource trace | Python stdlib / git / gh / mise as used by the file | `dotfiles-ci-image-resource-trace` |
| `tasks/py/ci_metrics.py` | Python | ci metrics | Python stdlib / git / gh / mise as used by the file | `dotfiles-ci-metrics` |
| `tasks/py/ci_snapshot_canary.py` | Python | ci snapshot canary | Python stdlib / git / gh / mise as used by the file | `dotfiles-ci-snapshot-canary` |
| `tasks/py/ci_test_proof.py` | Python | ci test proof | Python stdlib / git / gh / mise as used by the file | `dotfiles-ci-test-proof` |
| `tasks/py/ci_warnings.py` | Python | ci warnings | Python stdlib / git / gh / mise as used by the file | `dotfiles-ci-warnings` |
| `tasks/py/claude_permission_corpus.py` | Python | claude permission corpus | Python stdlib / git / gh / mise as used by the file | `dotfiles-claude-permission-corpus` |
| `tasks/py/codegen.py` | Python | Schema codegen | Python stdlib / git / gh / mise as used by the file | keep Python or a generator |
| `tasks/py/dcg_pack_cases.py` | Python | dcg pack cases | Python stdlib / git / gh / mise as used by the file | `dotfiles-dcg-pack-cases` |
| `tasks/py/dcg_repro.py` | Python | dcg repro | Python stdlib / git / gh / mise as used by the file | `dotfiles-dcg-repro` |
| `tasks/py/decisions_log_check.py` | Python | decisions log check | Python stdlib / git / gh / mise as used by the file | `dotfiles-decisions-log-check` |
| `tasks/py/deps_bulk_floor.py` | Python | deps bulk floor | Python stdlib / git / gh / mise as used by the file | `dotfiles-deps-bulk-floor` |
| `tasks/py/deps_upgrade_providers.py` | Python | deps upgrade providers | Python stdlib / git / gh / mise as used by the file | `dotfiles-deps-upgrade-providers` |
| `tasks/py/deps_watch.py` | Python | deps watch | Python stdlib / git / gh / mise as used by the file | `dotfiles-deps-watch` |
| `tasks/py/dispatch_integrity.py` | Python | dispatch integrity | Python stdlib / git / gh / mise as used by the file | `dotfiles-dispatch-integrity` |
| `tasks/py/doctor_bootstrap_skills.py` | Python | doctor bootstrap skills | Python stdlib / git / gh / mise as used by the file | `dotfiles-doctor-bootstrap-skills` |
| `tasks/py/doctor_canaries.py` | Python | doctor canaries | Python stdlib / git / gh / mise as used by the file | `dotfiles-doctor-canaries` |
| `tasks/py/doctor_checks.py` | Python | Doctor check implementations (very large) | Python stdlib / git / gh / mise as used by the file | convert by check, not as one binary |
| `tasks/py/doppler_token_lint.py` | Python | doppler token lint | Python stdlib / git / gh / mise as used by the file | `dotfiles-doppler-token-lint` |
| `tasks/py/env_policy_language_lint.py` | Python | env policy language lint | Python stdlib / git / gh / mise as used by the file | `dotfiles-env-policy-language-lint` |
| `tasks/py/event_source.py` | Python | event source | Python stdlib / git / gh / mise as used by the file | `dotfiles-event-source` |
| `tasks/py/gate_slot.py` | Python | Gate lane locks | Python stdlib / git / gh / mise as used by the file | `automation/process` + flock |
| `tasks/py/gh_dispatch.py` | Python | gh dispatch | Python stdlib / git / gh / mise as used by the file | `dotfiles-gh-dispatch` |
| `tasks/py/gh_reply.py` | Python | gh reply | Python stdlib / git / gh / mise as used by the file | `dotfiles-gh-reply` |
| `tasks/py/ghcr_visibility.py` | Python | ghcr visibility | Python stdlib / git / gh / mise as used by the file | `dotfiles-ghcr-visibility` |
| `tasks/py/guest_harness_tasks_check.py` | Python | guest harness tasks check | Python stdlib / git / gh / mise as used by the file | `dotfiles-guest-harness-tasks-check` |
| `tasks/py/guest_lease_permissions.py` | Python | guest lease permissions | Python stdlib / git / gh / mise as used by the file | `dotfiles-guest-lease-permissions` |
| `tasks/py/guest_work.py` | Python | guest work | Python stdlib / git / gh / mise as used by the file | `dotfiles-guest-work` |
| `tasks/py/host_check.sh` | shell | Skip live-host checks when `DOTFILES_DOCTOR_SCOPE=repo` | Python stdlib / git / gh / mise as used by the file | **pilot: converted** |
| `tasks/py/hourly_dispatch.py` | Python | hourly dispatch | Python stdlib / git / gh / mise as used by the file | `dotfiles-hourly-dispatch` |
| `tasks/py/image_inputs.py` | Python | image inputs | Python stdlib / git / gh / mise as used by the file | `dotfiles-image-inputs` |
| `tasks/py/isolated_import_lint.py` | Python | isolated import lint | Python stdlib / git / gh / mise as used by the file | `dotfiles-isolated-import-lint` |
| `tasks/py/lease.py` | Python | lease | Python stdlib / git / gh / mise as used by the file | `dotfiles-lease` |
| `tasks/py/lease_ownership_check.py` | Python | lease ownership check | Python stdlib / git / gh / mise as used by the file | `dotfiles-lease-ownership-check` |
| `tasks/py/local_gate_receipt.py` | Python | local gate receipt | Python stdlib / git / gh / mise as used by the file | `dotfiles-local-gate-receipt` |
| `tasks/py/local_python_lint.py` | Python | local python lint | Python stdlib / git / gh / mise as used by the file | `dotfiles-local-python-lint` |
| `tasks/py/lockstep_sync.py` | Python | Cross-repo lockstep sync | Python stdlib / git / gh / mise as used by the file | later; high risk |
| `tasks/py/mac_build_guard.py` | Python | mac build guard | Python stdlib / git / gh / mise as used by the file | `dotfiles-mac-build-guard` |
| `tasks/py/main_checkout_ff.py` | Python | main checkout ff | Python stdlib / git / gh / mise as used by the file | `dotfiles-main-checkout-ff` |
| `tasks/py/merge_form_check.py` | Python | merge form check | Python stdlib / git / gh / mise as used by the file | `dotfiles-merge-form-check` |
| `tasks/py/metadata_gate_lint.py` | Python | metadata gate lint | Python stdlib / git / gh / mise as used by the file | `dotfiles-metadata-gate-lint` |
| `tasks/py/mise_host_floor.py` | Python | mise host floor | Python stdlib / git / gh / mise as used by the file | `dotfiles-mise-host-floor` |
| `tasks/py/mise_upgrade_policy.py` | Python | mise upgrade policy | Python stdlib / git / gh / mise as used by the file | `dotfiles-mise-upgrade-policy` |
| `tasks/py/native_health.jq` | jq | native health | Python stdlib / git / gh / mise as used by the file | `dotfiles-native-health` |
| `tasks/py/native_health.py` | Python | native health | Python stdlib / git / gh / mise as used by the file | `dotfiles-native-health` |
| `tasks/py/pc_runner_config.py` | Python | pc runner config | Python stdlib / git / gh / mise as used by the file | `dotfiles-pc-runner-config` |
| `tasks/py/pc_stack_doctor.py` | Python | pc stack doctor | Python stdlib / git / gh / mise as used by the file | `dotfiles-pc-stack-doctor` |
| `tasks/py/pc_system_apply.py` | Python | pc system apply | Python stdlib / git / gh / mise as used by the file | `dotfiles-pc-system-apply` |
| `tasks/py/pc_system_files.py` | Python | pc system files | Python stdlib / git / gh / mise as used by the file | `dotfiles-pc-system-files` |
| `tasks/py/pc_trash.py` | Python | pc trash | Python stdlib / git / gh / mise as used by the file | `dotfiles-pc-trash` |
| `tasks/py/pc_update.py` | Python | pc update | Python stdlib / git / gh / mise as used by the file | `dotfiles-pc-update` |
| `tasks/py/plan_audit.py` | Python | plan audit | Python stdlib / git / gh / mise as used by the file | `dotfiles-plan-audit` |
| `tasks/py/plan_close.py` | Python | plan close | Python stdlib / git / gh / mise as used by the file | `dotfiles-plan-close` |
| `tasks/py/pr_finish.py` | Python | Lead merge path | Python stdlib / git / gh / mise as used by the file | later; shipkit overlap |
| `tasks/py/pr_finish_guest.py` | Python | pr finish guest | Python stdlib / git / gh / mise as used by the file | `dotfiles-pr-finish-guest` |
| `tasks/py/pr_land_handoff.py` | Python | pr land handoff | Python stdlib / git / gh / mise as used by the file | `dotfiles-pr-land-handoff` |
| `tasks/py/pr_reship.py` | Python | pr reship | Python stdlib / git / gh / mise as used by the file | `dotfiles-pr-reship` |
| `tasks/py/pr_ship_receipts.py` | Python | pr ship receipts | Python stdlib / git / gh / mise as used by the file | `dotfiles-pr-ship-receipts` |
| `tasks/py/prepush_review.py` | Python | prepush review | Python stdlib / git / gh / mise as used by the file | `dotfiles-prepush-review` |
| `tasks/py/privacy_scan.py` | Python | Privacy scan | Python stdlib / git / gh / mise as used by the file | later |
| `tasks/py/publication_gate.py` | Python | publication gate | Python stdlib / git / gh / mise as used by the file | `dotfiles-publication-gate` |
| `tasks/py/push_leak_scan.py` | Python | push leak scan | Python stdlib / git / gh / mise as used by the file | `dotfiles-push-leak-scan` |
| `tasks/py/pwf_plan_close_check.py` | Python | pwf plan close check | Python stdlib / git / gh / mise as used by the file | `dotfiles-pwf-plan-close-check` |
| `tasks/py/py39_compat.py` | Python | py39 compat | Python stdlib / git / gh / mise as used by the file | `dotfiles-py39-compat` |
| `tasks/py/pytest_scope.py` | Python | pytest scope | Python stdlib / git / gh / mise as used by the file | `dotfiles-pytest-scope` |
| `tasks/py/ready_table.py` | Python | ready table | Python stdlib / git / gh / mise as used by the file | `dotfiles-ready-table` |
| `tasks/py/ref_publish.py` | Python | ref publish | Python stdlib / git / gh / mise as used by the file | `dotfiles-ref-publish` |
| `tasks/py/remote_gate_legs.py` | Python | remote gate legs | Python stdlib / git / gh / mise as used by the file | `dotfiles-remote-gate-legs` |
| `tasks/py/remote_ssh_lint.py` | Python | remote ssh lint | Python stdlib / git / gh / mise as used by the file | `dotfiles-remote-ssh-lint` |
| `tasks/py/rollout_verify.py` | Python | rollout verify | Python stdlib / git / gh / mise as used by the file | `dotfiles-rollout-verify` |
| `tasks/py/sanctioned_forms_lint.py` | Python | sanctioned forms lint | Python stdlib / git / gh / mise as used by the file | `dotfiles-sanctioned-forms-lint` |
| `tasks/py/sanctioned_path.py` | Python | sanctioned path | Python stdlib / git / gh / mise as used by the file | `dotfiles-sanctioned-path` |
| `tasks/py/sanctioned_pinned_mise_lint.py` | Python | sanctioned pinned mise lint | Python stdlib / git / gh / mise as used by the file | `dotfiles-sanctioned-pinned-mise-lint` |
| `tasks/py/schema_contract_check.py` | Python | schema contract check | Python stdlib / git / gh / mise as used by the file | `dotfiles-schema-contract-check` |
| `tasks/py/schema_first_ast.py` | Python | schema first ast | Python stdlib / git / gh / mise as used by the file | `dotfiles-schema-first-ast` |
| `tasks/py/skills_audit.py` | Python | skills audit | Python stdlib / git / gh / mise as used by the file | `dotfiles-skills-audit` |
| `tasks/py/swallowed_lookup_lint.py` | Python | swallowed lookup lint | Python stdlib / git / gh / mise as used by the file | `dotfiles-swallowed-lookup-lint` |
| `tasks/py/sync_land.py` | Python | sync land | Python stdlib / git / gh / mise as used by the file | `dotfiles-sync-land` |
| `tasks/py/sync_red.py` | Python | sync red | Python stdlib / git / gh / mise as used by the file | `dotfiles-sync-red` |
| `tasks/py/sync_watch.py` | Python | sync watch | Python stdlib / git / gh / mise as used by the file | `dotfiles-sync-watch` |
| `tasks/py/tailnet_policy.py` | Python | tailnet policy | Python stdlib / git / gh / mise as used by the file | `dotfiles-tailnet-policy` |
| `tasks/py/tell_owner.py` | Python | tell owner | Python stdlib / git / gh / mise as used by the file | `dotfiles-tell-owner` |
| `tasks/py/usage_flag_parity.py` | Python | usage flag parity | Python stdlib / git / gh / mise as used by the file | `dotfiles-usage-flag-parity` |
| `tasks/py/vm_provision.py` | Python | vm provision | Python stdlib / git / gh / mise as used by the file | `dotfiles-vm-provision` |

### Project mise tasks (`tasks/` excluding py/lib)

| Path | Language | What it does | Depends on | Target |
|---|---|---|---|---|
| `tasks/agent/send` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/agy/permissions` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/allowance/wait` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/allowance/watch` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/api/agent` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/api/balance` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/api/code` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/api/openai-balance` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/api/review` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/api/run` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/api/spend` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/api/stop` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/bg/heavy` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/ci/warnings` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/container/auth` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/container/down` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/container/firstrun-probe` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/container/guest-smoke` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/container/hostkey` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/container/project-lead-tab` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/container/project-up` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/container/rc` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/container/sccache-cache` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/container/shell` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/container/sync` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/container/up` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/cpp/cert` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/cpp/guest-accept` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/cpp/ready` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/cpp/reflection` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/cpp/smoke` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/deps/apt-mirror` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/deps/apt-pin` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/deps/audit` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/deps/release-delta` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/deps/watch` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/doctor/.deps/bun.lock` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/doctor/.deps/package.json` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/doctor/codex-prepush-profile` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/doctor/explain` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/doctor/guest-agent-rc` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/doctor/guest-gh-lease-readers` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/doctor/guest-harness-trust` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/doctor/guest-identity-env` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/doctor/guest-mcp-auth` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/doctor/guest-ship-route` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/doctor/matrix` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/doctor/online` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/doctor/research-routes.block.js` | JavaScript | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/doctor/review-md-eval` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/doctor/smoke-workflows.mjs` | JavaScript | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/doctor/validate-workflows.mjs` | JavaScript | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/doctor/workflow-names.mjs` | JavaScript | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/env/board` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/env/doctor` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/env/inventory` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/env/quota` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/env/smoke` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/env/stats` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/env/top` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/env/zcode-login` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/fleet/status` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/fleet/stuck` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/fleet/watch` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/gate/slot` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/gh/actions-audit` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/gh/dispatch` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/gh/reply` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/gh/watch-run` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/herdr/tidy` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/host/sync-gemini` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/hub/embed` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/hub/mac-pull-key` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/hub/sync-clients` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/lease` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/offload/amd/smoke` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/offload/codex/smoke` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/offload/colab/smoke` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/offload/gcp/auth` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/offload/gcp/create` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/offload/gcp/identity` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/offload/gcp/network` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/offload/gcp/smoke` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/offload/kaggle/smoke` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/offload/modal/smoke` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/offload/oracle/create` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/offload/oracle/keys` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/offload/oracle/smoke` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/pc/apply-system` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/pc/doctor` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/pc/host-verify` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/pc/qualify-once` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/pc/sync` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/pc/trash` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/pc/up` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/pc/update` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/ports/check` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/pr/finish` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/pr/land` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/pr/land-after` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/pr/land-dotfiles` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/pr/land-post` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/pr/reship` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/pr/review-prepush` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/pr/ship` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/pr/ship-gates` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/pr/verification-budget` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/proof/publish` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/pub/gate` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/ready/table` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/release/tag` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/review/stage1` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/skills/audit` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/sync/all` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/sync/hold` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/sync/now` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/sync/red` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/sync/watch` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/tailnet/policy` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/vm/rc` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/vm/shell` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/vm/stop` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/vm/sync` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/vm/up` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/worktree/new` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/worktree/new-post` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |
| `tasks/worktree/rm` | mise task script | Project mise task | mise + repo tools | thin task calling a C++ CLI |

### Global mise tasks (`unix/home/.config/mise/tasks`)

| Path | Language | What it does | Depends on | Target |
|---|---|---|---|---|
| `unix/home/.config/mise/tasks/agents/launch` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/agents/register` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/agents/secrets-write` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/agentsview/maintenance` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/agentsview/status` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/agentsview/upgrade` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/board/status` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/bootstrap/agy` | mise task script | bootstrap | mise, host tools | do not convert: bootstrap |
| `unix/home/.config/mise/tasks/bootstrap/agy-pwf` | mise task script | bootstrap | mise, host tools | do not convert: bootstrap |
| `unix/home/.config/mise/tasks/bootstrap/apm` | mise task script | bootstrap | mise, host tools | do not convert: bootstrap |
| `unix/home/.config/mise/tasks/bootstrap/claude` | mise task script | bootstrap | mise, host tools | do not convert: bootstrap |
| `unix/home/.config/mise/tasks/bootstrap/codex` | mise task script | bootstrap | mise, host tools | do not convert: bootstrap |
| `unix/home/.config/mise/tasks/bootstrap/codex-device-login` | mise task script | bootstrap | mise, host tools | do not convert: bootstrap |
| `unix/home/.config/mise/tasks/bootstrap/gwscli` | mise task script | bootstrap | mise, host tools | do not convert: bootstrap |
| `unix/home/.config/mise/tasks/bootstrap/herdr-app` | mise task script | bootstrap | mise, host tools | do not convert: bootstrap |
| `unix/home/.config/mise/tasks/bootstrap/herdr-core` | mise task script | bootstrap | mise, host tools | do not convert: bootstrap |
| `unix/home/.config/mise/tasks/bootstrap/herdr-mods` | mise task script | bootstrap | mise, host tools | do not convert: bootstrap |
| `unix/home/.config/mise/tasks/bootstrap/opencode` | mise task script | bootstrap | mise, host tools | do not convert: bootstrap |
| `unix/home/.config/mise/tasks/bootstrap/repowise-guard` | mise task script | bootstrap | mise, host tools | do not convert: bootstrap |
| `unix/home/.config/mise/tasks/bootstrap/reviewer-plugins` | mise task script | bootstrap | mise, host tools | do not convert: bootstrap |
| `unix/home/.config/mise/tasks/bootstrap/session-takeover` | mise task script | bootstrap | mise, host tools | do not convert: bootstrap |
| `unix/home/.config/mise/tasks/bootstrap/skills` | mise task script | bootstrap | mise, host tools | do not convert: bootstrap |
| `unix/home/.config/mise/tasks/bootstrap/upgrade` | mise task script | bootstrap | mise, host tools | do not convert: bootstrap |
| `unix/home/.config/mise/tasks/bootstrap/worktree-root` | mise task script | bootstrap | mise, host tools | do not convert: bootstrap |
| `unix/home/.config/mise/tasks/bootstrap/zcode` | mise task script | bootstrap | mise, host tools | do not convert: bootstrap |
| `unix/home/.config/mise/tasks/bootstrap/zsh-completions` | mise task script | bootstrap | mise, host tools | do not convert: bootstrap |
| `unix/home/.config/mise/tasks/codex/catalog-warm` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/codex/egm-deep` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/codex/hook-probe` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/codex/hook-trust` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/codex/plugin-update` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/codex/remote-plugins-check` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/codex/restart-stale` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/container/phase1b` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/disk/check` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/disk/log` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/disk/snapshot` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/env/enter` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/gh/login-check` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/harness/config-drift` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/herdr/realtime-stats` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/hermes/install` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/hermes/skills-sync` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/hooks/remove-foreign` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/host/agy-rc-guard` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/host/compose` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/host/harden-bins` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/host/lock-reap` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/host/mise-install` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/host/mise-update` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/host/packages` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/host/pitchfork-refresh` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/host/prune` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/host/prune-codex-otel` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/host/reclaim` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/host/services` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/host/trust` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/learn/apply` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/learn/heal` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/learn/list` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/learn/mark` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/learn/migrate` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/learn/propose` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/learn/record-review` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/learn/render-proposal` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/maintenance/daily` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/monit/alert` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/monit/probe-slow` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/offload/quota` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/offload/run` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/offload/verify` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/opencode/paid` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/plugins/update` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/probe/hermetic` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/pwf/status` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/repowise/guard` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/repowise/init` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/secret/delete` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/secret/doctor` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/secret/list` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |
| `unix/home/.config/mise/tasks/secret/set` | mise task script | global task | mise, host tools | thin task calling a C++ CLI |

### Global lib helpers

| Path | Language | What it does | Depends on | Target |
|---|---|---|---|---|
| `unix/home/.config/mise/lib/actions_audit.py` | Python | actions audit | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/agent_allowance.py` | Python | agent allowance | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/agents_launch.py` | Python | agents launch | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/agentsview-bin.sh` | shell | agentsview-bin | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/agy_learn/__init__.py` | Python |   init   | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/agy_learn/cli.py` | Python | cli | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/agy_learn/heal.py` | Python | heal | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/agy_learn/ledger.py` | Python | ledger | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/agy_learn/task-env.sh` | shell | task-env | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/api_ledger/__init__.py` | Python |   init   | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/api_ledger/cli.py` | Python | cli | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/api_ledger/ledger.py` | Python | ledger | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/api_ledger/task-env.sh` | shell | task-env | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/api_runner/__init__.py` | Python |   init   | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/api_runner/agent.py` | Python | agent | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/api_runner/cli.py` | Python | cli | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/api_runner/runner.py` | Python | runner | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/claude_mirrors.py` | Python | claude mirrors | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/codex_catalog_warm.py` | Python | codex catalog warm | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/codex_trust/__init__.py` | Python |   init   | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/codex_trust/cli.py` | Python | cli | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/codex_trust/probe.py` | Python | probe | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/codex_trust/restart.py` | Python | restart | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/codex_trust/rpc.py` | Python | rpc | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/codex_trust/sessions.py` | Python | sessions | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/codex_trust/trust.py` | Python | trust | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/deps_apt_pin/__init__.py` | Python |   init   | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/deps_apt_pin/cli.py` | Python | cli | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/deps_apt_pin/direct.py` | Python | direct | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/deps_apt_pin/direct_run.py` | Python | direct run | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/deps_apt_pin/mirror.py` | Python | mirror | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/deps_apt_pin/resolver.py` | Python | resolver | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/deps_apt_pin/rewriter.py` | Python | rewriter | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/deps_audit/__init__.py` | Python |   init   | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/deps_audit/auditor.py` | Python | auditor | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/deps_audit/cli.py` | Python | cli | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/deps_audit/harness_versions.py` | Python | harness versions | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/deps_audit/harness_watch.py` | Python | harness watch | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/deps_release_delta/__init__.py` | Python |   init   | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/deps_release_delta/cli.py` | Python | cli | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/deps_release_delta/collector.py` | Python | collector | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/disk_watch/__init__.py` | Python |   init   | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/disk_watch/check.py` | Python | check | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/disk_watch/cli.py` | Python | cli | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/disk_watch/launch.sh` | shell | launch | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/disk_watch/watch.py` | Python | watch | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dot_status.py` | Python | dot status | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/__init__.py` | Python |   init   | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/__init__.py` | Python |   init   | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/actions_audit_schema.py` | Python | actions audit schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/agy_learn_schema.py` | Python | agy learn schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/api_ledger_schema.py` | Python | api ledger schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/api_runner_schema.py` | Python | api runner schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/ci_health/__init__.py` | Python |   init   | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/ci_health/baseline_schema.py` | Python | baseline schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/ci_health/canary_probe_schema.py` | Python | canary probe schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/ci_health/image_build_check_schema.py` | Python | image build check schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/codex_hook_probe_schema.py` | Python | codex hook probe schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/codex_trust_schema.py` | Python | codex trust schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/common/__init__.py` | Python |   init   | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/common/envelope_schema.py` | Python | envelope schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/deps_apt_pin_schema.py` | Python | deps apt pin schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/deps_audit_schema.py` | Python | deps audit schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/deps_release_delta_schema.py` | Python | deps release delta schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/disk_watch_schema.py` | Python | disk watch schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/env_board_schema.py` | Python | env board schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/env_inventory_schema.py` | Python | env inventory schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/env_quota_schema.py` | Python | env quota schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/env_smoke_schema.py` | Python | env smoke schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/env_stats_schema.py` | Python | env stats schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/existing_solutions_schema.py` | Python | existing solutions schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/fleet_registry_schema.py` | Python | fleet registry schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/fleet_status_schema.py` | Python | fleet status schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/fleet_stuck_schema.py` | Python | fleet stuck schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/fleet_watch_event_schema.py` | Python | fleet watch event schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/fleet_watch_parking_schema.py` | Python | fleet watch parking schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/fleet_watch_run_schema.py` | Python | fleet watch run schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/fleet_watch_snapshot_schema.py` | Python | fleet watch snapshot schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/foreign_agent_hooks_schema.py` | Python | foreign agent hooks schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/gh_dispatch_allowlist_schema.py` | Python | gh dispatch allowlist schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/gh_scopes_schema.py` | Python | gh scopes schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/harness_config_schema.py` | Python | harness config schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/herdr_roll_schema.py` | Python | herdr roll schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/host_reclaim_schema.py` | Python | host reclaim schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/hourly_dispatch_schema.py` | Python | hourly dispatch schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/lockstep_receipt_schema.py` | Python | lockstep receipt schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/mcp_policy_schema.py` | Python | mcp policy schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/models_schema.py` | Python | models schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/native_health_schema.py` | Python | native health schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/offload_policy_schema.py` | Python | offload policy schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/offload_report_schema.py` | Python | offload report schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/pc_update_schema.py` | Python | pc update schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/plugin_load_allowlist_schema.py` | Python | plugin load allowlist schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/plugins_tracked_schema.py` | Python | plugins tracked schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/plugins_update_schema.py` | Python | plugins update schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/port_ledger_schema.py` | Python | port ledger schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/ready_table_policy_schema.py` | Python | ready table policy schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/ready_table_schema.py` | Python | ready table schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/release_review_tools_schema.py` | Python | release review tools schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/release_tag_allowlist_schema.py` | Python | release tag allowlist schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/responses_agent_schema.py` | Python | responses agent schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/shared_defs.py` | Python | shared defs | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/skills_upstream_schema.py` | Python | skills upstream schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/stage1_findings_schema.py` | Python | stage1 findings schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/generated/watched_issues_schema.py` | Python | watched issues schema | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/logging.py` | Python | logging | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/paths.py` | Python | paths | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/dotfiles_py/time_ns.py` | Python | time ns | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/env_board/__init__.py` | Python |   init   | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/env_board/balance.py` | Python | balance | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/env_board/board.py` | Python | board | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/env_board/cli.py` | Python | cli | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/env_inventory/__init__.py` | Python |   init   | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/env_inventory/cli.py` | Python | cli | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/env_inventory/collector.py` | Python | collector | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/env_quota/__init__.py` | Python |   init   | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/env_quota/cli.py` | Python | cli | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/env_quota/credits.py` | Python | credits | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/env_smoke/__init__.py` | Python |   init   | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/env_smoke/cli.py` | Python | cli | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/env_smoke/quota.py` | Python | quota | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/env_smoke/runner.py` | Python | runner | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/env_stats/__init__.py` | Python |   init   | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/env_stats/cli.py` | Python | cli | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/env_stats/collector.py` | Python | collector | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/existing_solutions.py` | Python | existing solutions | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/fanout/report.sh` | shell | report | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/fleet/__init__.py` | Python |   init   | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/fleet/cli.py` | Python | cli | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/fleet/core.py` | Python | core | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/fleet/reclaim.py` | Python | reclaim | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/fleet/stuck.py` | Python | stuck | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/fleet/stuck_read.py` | Python | stuck read | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/fleet/tab_health.py` | Python | tab health | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/fleet/watch.py` | Python | watch | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/fleet/watch_alarm.py` | Python | watch alarm | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/fleet/watch_queue_files.py` | Python | watch queue files | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/fleet/watch_queues.py` | Python | watch queues | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/fleet/watch_rules.py` | Python | watch rules | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/fleet/watch_run.py` | Python | watch run | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/fleet/watch_still.py` | Python | watch still | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/fleet/watch_stream.py` | Python | watch stream | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/flock_exec.py` | Python | flock exec | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/foreign_hooks/__init__.py` | Python |   init   | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/foreign_hooks/cli.py` | Python | cli | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/foreign_hooks/core.py` | Python | core | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/gemini_legacy_skills.py` | Python | gemini legacy skills | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/git-hooks-effective.sh` | shell | git-hooks-effective | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/github_workflow_runs.py` | Python | github workflow runs | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/guest-state-check.sh` | shell | guest-state-check | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/harness_config_drift.py` | Python | harness config drift | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/herdr_roll/__init__.py` | Python |   init   | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/herdr_roll/adapters.py` | Python | adapters | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/herdr_roll/graph.py` | Python | graph | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/herdr_roll/herdr.py` | Python | herdr | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/herdr_roll/models.py` | Python | models | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/installed_tool.py` | Python | installed tool | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/lock_reaper.py` | Python | lock reaper | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/maintenance-containers.sh` | shell | maintenance-containers | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/maintenance_daily.py` | Python | maintenance daily | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/mise_binaries.py` | Python | mise binaries | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/mise_cache_owner.py` | Python | mise cache owner | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/mise_config_files.py` | Python | mise config files | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/mise_staging_prune.py` | Python | mise staging prune | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/offload/__init__.py` | Python |   init   | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/offload/cli.py` | Python | cli | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/offload/core.py` | Python | core | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/offload/launch.sh` | shell | launch | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/openai_balance.py` | Python | openai balance | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/plugin_manifest.py` | Python | plugin manifest | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/plugins_update/__init__.py` | Python |   init   | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/plugins_update/cli.py` | Python | cli | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/plugins_update/core.py` | Python | core | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/plugins_update/drift.py` | Python | drift | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/plugins_update/surface.py` | Python | surface | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/ports_ledger/__init__.py` | Python |   init   | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/ports_ledger/cli.py` | Python | cli | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/project_harness_overrides.py` | Python | project harness overrides | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/project_wrappers.py` | Python | project wrappers | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/research_save.py` | Python | research save | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/responses_agent/__init__.py` | Python |   init   | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/responses_agent/cli.py` | Python | cli | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/responses_agent/runner.py` | Python | runner | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/responses_agent/worktree.py` | Python | worktree | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/retry-on-download-mismatch.sh` | shell | retry-on-download-mismatch | stdlib / host tools | **pilot: converted** |
| `unix/home/.config/mise/lib/reviewer_plugins.py` | Python | reviewer plugins | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/secret-helpers.sh` | shell | secret-helpers | stdlib / host tools | convert the helper; secret values still go through the existing `fnox` path and are never printed |
| `unix/home/.config/mise/lib/stage1_review/run.py` | Python | run | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/stream_state.py` | Python | stream state | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/trash_retention.py` | Python | trash retention | stdlib / host tools | `automation` + repo CLI |
| `unix/home/.config/mise/lib/venv.sh` | shell | venv | stdlib / host tools | convert to a CLI; callers stop sourcing it |

### Doctor checks (`mise/conf.d`)

164 named checks. Each is a mise doctor entry, usually a short shell or Python invocation.
Convert the Python/shell bodies they call; leave the TOML as the doctor registry.

- `doctor-agents.toml` (11): `agent-send`, `dispatch-integrity`, `lease-ownership`, `herdr-app-bundle`, `agent-tab-health`, `fleet-watch-last-run`, `agents-config-links`, `agent-tabs-launched-right`, `roster-state-drift`, `no-agent-count-cap`, `native-health`
- `doctor-agy.toml` (15): `agy-skill-cutoff`, `agy-pwf-guard`, `agy-interactive-questions`, `agy-history-fallback`, `agy-code-review-guard`, `agy-hc-send-guard`, `heredoc-script-hint`, `agy-learn-heal`, `agy-rc-health`, `agy-statusline-cpu-budget`, `agy-hooks-system-python`, `agy-permissions-parity`, `agy-gh-flag-guard`, `agy-autonomy-guard`, `research-question-gate`
- `doctor-apt.toml` (3): `apt-mirror-pin`, `container-apt-pins`, `apt-snapshot-age`
- `doctor-claude.toml` (6): `claude-ship-env`, `claude-where-line`, `claude-model-routing`, `claude-permission-drift`, `claude-dcg-fails-closed`, `hooks-skip-shims`
- `doctor-codex.toml` (9): `codex-managed-config`, `codex-prepush-profile`, `codex-unmanaged-keys`, `codex-hook-trust`, `codex-marketplaces`, `codex-daemon-guest`, `codex-catalog-warmer`, `codex-catalog-cache`, `codex-model-source`
- `doctor-compaction.toml` (3): `compaction-d149`, `compact-rulings-mod`, `subagent-compaction-report`
- `doctor-config.toml` (6): `doctor-check-timeouts`, `hk-config-triggers`, `launchd-agent-wrappers`, `disk-watch-config`, `managed-mise-config`, `py39-targets`
- `doctor-container.toml` (10): `container-sync-allow`, `container-home-folder-owner`, `dockerignore-secret-guard`, `image-build-cache`, `ci-queue-gates`, `ci-image-warnings`, `cpp26-core`, `pc-cdi-userns-proc`, `guest-image-present`, `guest-mise-not-below-pin`
- `doctor-guest.toml` (5): `guest-lease-permissions`, `guest-harness-tasks`, `guest-tailscale-ports`, `guest-state-ledger`, `guest-ship-gh-preflight`
- `doctor-host.toml` (15): `host-option-a`, `host-hygiene`, `zsh-completion-stubs`, `disk-pressure`, `fleet-drift`, `drive-quota`, `mac-compose-current`, `mac-build-disk-guard`, `api-spend`, `host-gemini-sync`, `host-dns`, `host-load`, `herdr-mods-drift`, `console-balance-job`, `allowance-watch-job`
- `doctor-mise.toml` (23): `no-project-tools`, `py-deps-fresh`, `mise-lock-integrity`, `mise-lock-cacheable`, `mise-lock-fresh`, `mise-doctor-clean`, `mise-prune-health`, `uv-env-integrity`, `usage-lint`, `pitchfork-config`, `pitchfork-mise-guard`, `mise-version-parity`, `mise-host-floor`, `mise-sanctioned-path`, `config-hygiene`, `mise-task-validate`, `mise-binary-integrity`, `dcg-policy-verdicts`, `mise-outdated-coverage`, `python-ca-bundle`, `doctor-check-names-unique`, `image-mise-locks`, `mise-install-locked`
- `doctor-pc.toml` (7): `hub-managed-paths`, `vercel-board-config`, `board-pc-only`, `agentsview-pc-only`, `pc-updates-current`, `pc-snapshot-limit`, `buildkit-gc-policy`
- `doctor-plugin.toml` (9): `native-harnesses`, `zcode-config`, `plugin-drift`, `foreign-agent-hooks`, `harness-trust`, `plugin-load-health`, `native-status-coverage`, `skills-6harness-parity`, `agents-skills-upstream`
- `doctor-pwf.toml` (11): `git-index-locks`, `main-checkout-on-main`, `roadmap-drift`, `worktree-stale`, `pwf-root-mode`, `pwf-worktree-plan`, `pwf-plan-close`, `post-task-learn`, `main-checkout-plan-pin`, `landed-plan-open-phases`, `pwf-store`
- `doctor-repo.toml` (22): `merge-form-docs`, `env-policy-language`, `lockstep-sync`, `sync-red`, `sync-notice-route`, `cpp-ready-table`, `no-repo-skills`, `research-workflows`, `hk-validate`, `ship-protocol`, `prepush-review-wired`, `review-md-eval`, `ready-pr-receipts`, `port-ledger`, `stale-workaround`, `actions-audit`, `dev-root-literals`, `ship-env-no-leak`, `upgrade-prs-groups`, `renovate-disabled`, `mise-upgrade-no-pr-trigger`, `bootstrap-download-retry`
- `doctor-reviewer.toml` (4): `experiential-model-available`, `reviewer-plugins`, `repowise-guard-task`, `reviewer-plugins-auth`
- `doctor-schema.toml` (5): `decisions-log`, `schema-first-ast`, `schema-contract-check`, `mcp-policy`, `existing-solutions-settings`

### Docker, hooks, statuslines, skill scripts

| Path | Language | What it does | Depends on | Target |
|---|---|---|---|---|
| `docker/apt-mirror/capture.sh` | sh | container/image helper | docker/apt | keep for image build, or a static binary copied into the image |
| `docker/apt-mirror/retry.sh` | sh | container/image helper | docker/apt | keep for image build, or a static binary copied into the image |
| `docker/ubuntu/apt-mirror-image.sh` | sh | container/image helper | docker/apt | keep for image build, or a static binary copied into the image |
| `docker/ubuntu/cpp-cert/probes/dap_probe.py` | py | container/image helper | docker/apt | keep for image build, or a static binary copied into the image |
| `docker/ubuntu/cpp-cert/ubuntu-probes.sh` | sh | container/image helper | docker/apt | keep for image build, or a static binary copied into the image |
| `docker/ubuntu/guest-daemons` | script | container/image helper | docker/apt | keep for image build, or a static binary copied into the image |
| `docker/ubuntu/guest-ports.jq` | jq | container/image helper | docker/apt | keep for image build, or a static binary copied into the image |
| `docker/ubuntu/guest-state.jq` | jq | container/image helper | docker/apt | keep for image build, or a static binary copied into the image |
| `docker/ubuntu/harness-auth-receipt` | script | container/image helper | docker/apt | keep for image build, or a static binary copied into the image |
| `docker/ubuntu/host-equivalent.jq` | jq | container/image helper | docker/apt | keep for image build, or a static binary copied into the image |
| `docker/ubuntu/persistent-mounts.jq` | jq | container/image helper | docker/apt | keep for image build, or a static binary copied into the image |
| `docker/ubuntu/start-tailscaled` | script | container/image helper | docker/apt | keep for image build, or a static binary copied into the image |
| `unix/home/.agents/skills/agy-history-fallback/scripts/agy-history.py` | py | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.agents/skills/gh-watch-run/scripts/bounded-tail.py` | py | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.agents/skills/gh-watch-run/scripts/find-pr.py` | py | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.agents/skills/gh-watch-run/scripts/log_text.py` | py | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.agents/skills/gh-watch-run/scripts/run-progress.py` | py | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.agents/skills/gh-watch-run/scripts/watch-run.sh` | sh | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.agents/skills/opencode-add-model/scripts/validate_config.py` | py | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.agents/skills/research-sweep/scripts/publish-report.py` | py | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.agents/skills/research-sweep/scripts/trial.py` | py | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.claude/statusline.sh` | sh | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.claude/subagent-statusline.sh` | sh | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.config/agent-secrets/env.sh` | sh | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.config/mise/assets/agentsview/agentsview-wrapper.sh` | sh | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.config/mise/assets/agentsview/embed-build.sh` | sh | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.config/mise/assets/agentsview/pull-gate.sh` | sh | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.config/mise/assets/board/vb-proxy-wrapper.sh` | sh | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.config/mise/assets/container/agent-secrets-profile.sh` | sh | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.config/mise/assets/container/apt-snapshot-guard.sh` | sh | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.config/mise/assets/container/apt-snapshot-preflight.sh` | sh | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.config/mise/assets/container/apt-sources.sh` | sh | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.config/mise/assets/container/dotfiles-v2-env.sh` | sh | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.config/mise/assets/container/firstrun-probe-guest.sh` | sh | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.config/mise/assets/hooks/portable-learn-hook.py` | py | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.config/mise/assets/hooks/repeat-mcp-error-guard.py` | py | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.config/mise/assets/hooks/review-receipt.py` | py | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.config/mise/assets/hooks/user-only-skill-hint.py` | py | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.config/mise/assets/pc/toolchains-admit.sh` | sh | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.config/mise/assets/vm/sudoers.sh` | sh | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.config/mise/assets/vm/vm-env.sh` | sh | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.config/pitchfork/mise-missing.sh` | sh | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.config/pitchfork/opencode-password.sh` | sh | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.gemini/config/hooks/agy-autonomy-guard.py` | py | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.gemini/config/hooks/agy-code-review-guard.py` | py | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.gemini/config/hooks/agy-dcg-guard.py` | py | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.gemini/config/hooks/agy-hc-send-guard.py` | py | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.gemini/config/hooks/agy-interactive-questions.py` | py | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.gemini/config/hooks/agy-pwf-guard.py` | py | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.gemini/config/hooks/agy-pwf-sync.py` | py | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.gemini/config/hooks/agy-skill-cutoff.py` | py | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.gemini/config/hooks/gh-flag-guard.py` | py | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.gemini/config/hooks/herdr-resume.py` | py | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.gemini/config/hooks/heredoc-script-hint.py` | py | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.gemini/config/hooks/post-task-learn.py` | py | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.gemini/config/hooks/research-question-gate.py` | py | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |
| `unix/home/.local/share/claude-mods/compact-rulings/hooks/precompact_rulings.py` | py | host/agent helper | host tools | hooks stay in the host language; standalone helpers can become CLIs |

## hk-config

| Path | Language | What it does | Depends on | Target |
|---|---|---|---|---|
| `tasks.toml` `[test]` | mise | Offline hk StepTests | hk | keep; not a program |
| `tasks.toml` `[test:online]` | mise | Network StepTests | hk, osv | keep |
| `tasks.toml` `[check]` | mise | hk check or fix | hk | keep |
| `tasks.toml` `[validate]` | mise | lint + lockfile doctor | hk, jq, mise | keep TOML; jq one-liner can stay |
| `helpers.pkl` | Pkl | Shared hk steps | hk | stays Pkl; hook steps call the C++ CLI where they can exec |
| `presets.pkl` | Pkl | Preset list | hk | stays Pkl; hk loads this schema |
| `reuse.pkl` | Pkl | script-reuse catalog | hk | stays Pkl; hk loads this schema |

hk-config has no standalone shell helpers. It is a poor first conversion target; the pilot used dotfiles-v2 instead.

## skills

| Path | Language | What it does | Depends on | Target |
|---|---|---|---|---|
| `scripts/apm_audit_gate.py` | py | apm audit gate | Python/gh | `skills-apm-audit-gate` |
| `scripts/catalog_bump.py` | py | catalog bump | Python/gh | `skills-catalog-bump` |
| `scripts/check_catalog_bump_workflow.py` | py | check catalog bump workflow | Python/gh | `skills-check-catalog-bump-workflow` |
| `scripts/check_releaserc.py` | py | check releaserc | Python/gh | `skills-check-releaserc` |
| `scripts/publish_catalog_bump.sh` | sh | publish catalog bump | Python/gh | `skills-publish-catalog-bump` |
| `scripts/read_texts.py` | py | read texts | Python/gh | `skills-read-texts` |
| `scripts/read_with_codex.py` | py | read with codex | Python/gh | `skills-read-with-codex` |
| `scripts/skills.py` | py | skills | Python/gh | `skills-skills` |
| `scripts/text_verdicts.py` | py | text verdicts | Python/gh | `skills-text-verdicts` |

## toolchains

| Path | Language | What it does | Depends on | Target |
|---|---|---|---|---|
| `ci/p2996.py` | Python | CI driver for clang-p2996 artifacts | Python | later CLI |
| `clang-p2996/build-linux.sh` | shell | Linux toolchain build | cmake, llvm | keep until a compiler exists; then optional C++ driver |
| `clang-p2996/build-darwin.sh` | shell | Darwin toolchain build | cmake, llvm | same |
| `clang-p2996/container-build.sh` | shell | Containerized build | docker | keep: bootstrap |
| `clang-p2996/lib.sh` | shell | Shared build helpers | shell | keep with the build scripts |
| `clang-p2996/manifest.py` | Python | Write artifact manifest | Python | later |
| `clang-p2996/pack.sh` | shell | Pack the toolchain | tar | later |
| `clang-p2996/smoke.sh` | shell | Smoke-test the compiler | the built clang | keep: tests the compiler |

## shipkit

Already a C++26 static library and CLI (`process`, `git`, `github`, `config`, worktree, PR ship/land).
That is the consumption shape to copy. Remaining scripts:

| Path | Language | What it does | Depends on | Target |
|---|---|---|---|---|
| `tests/self_land.py` | Python | Self-land integration test | shipkit | keep as a test |
| `.github/actions/*.mjs` | JavaScript | CI retry and vcpkg merge policy | GitHub Actions | stays JavaScript; the Actions host loads it. The action calls a C++ CLI where the step can exec a binary |

Later, shipkit can depend on cpp-core `automation/process` instead of its own runner, after an API review.

## herdr-mods

JavaScript mods are loaded by Herdr and stay JavaScript. Python collectors and shell/awk helpers
under `mods/usage-limits/helpers` and `mods/session-tree` are conversion candidates after the
foundation exists. `src/herdr_roll/*.py` is a Python package (~150 kB) and should become one CLI,
not a pile of scripts. mise tasks: `test`, `lint`, `fmt`, `py:codegen`, plus `tasks/mods/*` and `tasks/roll/*`.

## opencode-utils

OpenCode plugins (`.opencode/plugins/*.ts`) stay TypeScript. `packages/opencode-picker` and
`packages/typescript` are host plugins. `packages/python/src/offline_archive` is a real application
(capture, crawl, git adapters) and is a later C++ candidate only if the owner wants that product in C++.
`offline/` is a vendored tree and is out of scope. jq tools under `tools/` stay jq.

## renovate-config

| Path | Language | What it does | Depends on | Target |
|---|---|---|---|---|
| `test/lookup.sh` | shell | Renovate local lookup dry-run | renovate, node | keep: invokes Renovate |
| `test/assert-lookup.mjs` | JavaScript | Assert lookup report policy | node | later, low value |

## shared-memory-utils

Already C++26 named modules. Remaining automation is mise/CMake task scripts:
`.mise/run-folder.sh`, `.mise/mac-kit/run.sh`, `.mise/tasks/cpp/{analyze,crash,deps,lint,mac-kit,package,pairs,test,verify}`,
`.mise/tasks/docs/{links,status}`, `.mise/tasks/check`, `tests/mac-kit.sh`, `tests/run-folder.sh`,
`tests/system/isolated.sh`, `tests/system/without.py`. Keep test harnesses; convert long task scripts after shipkit-style process helpers exist.

## cpp-utilities

| Path | Language | What it does | Depends on | Target |
|---|---|---|---|---|
| `tools/fixture-*.sh` | shell | Build and refusal fixtures for the Pkl/CMake catalogue | cmake, pkl | later |
| `tools/overrides-test.cmake` | CMake | Override tests | cmake | keep |
| `tools/registry-*.sh` | shell | Registry check/consume/test | cmake | later |

## pc-hub

Python package `unix/home/.config/mise/lib/pc_hub/{cli,config,lifecycle,backup,remote}.py` plus
`mise_config_files.py` and docker entrypoints `lgtm/entrypoint.sh`, `lgtm/guard.sh`.
Target: one `pc-hub` CLI on automation modules. Docker entrypoints stay shell.

## cpp-core

Audit scripts in `scripts/*.py` and `mise/ci/debug.py` are converted to `cpp-core-audit`.
The Python versions stay until the C++ binaries pass in CI, then CI, hk, and the mise
tasks switch to the C++ binaries. Repro shell scripts under `docs/` stay as recorded runs.

## knowledge-base-v2 and opencode-free-models

`knowledge-base-v2/prototype/kb` is a product prototype, not repo glue. Convert only if that product
is adopted. `opencode-free-models/scripts/*.py` and `run.sh` / `run-keyed.sh` are catalog probes;
later CLIs if the catalog stays in use.

## Other repositories checked

No additional active first-party script trees were found beyond the list above.
Forks and archived repositories were skipped.

## Pilot mapping

| Original | C++ binary | Parity |
|---|---|---|
| `dotfiles-v2/tasks/py/host_check.sh` | `cpp-core-host-check` | usage, repo skip, full exec |
| `dotfiles-v2/tasks/lib/link-private-patterns.sh` | `cpp-core-link-private-patterns` | create, idempotent, keep regular file |
| `dotfiles-v2/unix/home/.config/mise/lib/retry-on-download-mismatch.sh` | `cpp-core-retry-download` | retry signatures, fail-closed, invalid env |
| `dotfiles-v2/tasks/lib/link-mise-fallback.sh` | `cpp-core-link-mise-fallback` | empty dir becomes the link |
