# Audit scripts

**Run `mise run audit:test` before you trust the checker.** A check that never fails is not a
check. The test breaks the tree in many ways and asserts that each one is caught. If you add a
check, add a mutation for it.

All are stdlib-only Python, none invokes a compiler.

| Script | Purpose |
|--------|---------|
| `scripts/audit_index.py` | Parses `open-items.md` into registry (`--write`, `--check`) |
| `scripts/citations.py` | Finds citations the audit makes, and what file each names |
| `scripts/anchor_citations.py` | Checks cited source lines with `--check`. After correcting misplaced citations, use `--write`. Add `--accept-drift` only for reviewed changes to the cited text. |
| `scripts/verify_audit.py` | Every check that does not need a compiler |
| `scripts/test_verify_audit.py` | Breaks the tree in many ways and checks measure invariants, asserts checker catches each one |
| `scripts/audit_summary.py` | Registry sliced — answer without the reading |
| `scripts/audit_metrics.py` | What the automation is worth, measured rather than asserted |
| `scripts/measure.py` | Prints the project's numbers: shape, discipline, API, headers reached (`--header-counts`), and checks the limits (`--acceptance`) |
| `scripts/verify_upstream.py` | Vendored upstream copies against `upstream/manifest.json` |
| `scripts/check_overlay_drift.py` | Overlay ports' pins against their upstreams' tips (`--network`) |
| `scripts/check_mise_lock.py` | `.github/ci/mise.lock` holds every pin in `.github/ci/mise.toml` (`--self-test`, `--install`) |
| `scripts/check_doc_commands.py` | Every `mise run <task>` in the docs and scripts names a real task (`--self-test`) |
| `scripts/renovate_problems.py` | Dependency Dashboard's Repository Problems, revision by revision (`--since`, `--issue`) |
