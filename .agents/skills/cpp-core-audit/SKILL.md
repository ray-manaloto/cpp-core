---
name: cpp-core-audit
description: Use when adding a cpp-core audit part, querying or changing an audit item, regenerating derived JSON, or updating source citations and coverage.
---

# Maintain the C++26 audit

Read `docs/cxx26-features-audit/AGENTS.md` first. Run commands from the repository root.

## Research and registry

- `scripts/audit_summary.py` answers a question about the audit without reading the Markdown:
  `mise run audit:summary -- --prefix MOD`, `--owner`, `--category compile`, `--state answered`,
  `--id MOD-11`, `--counts`.

- New research is a new part: a number, a file, a row in both parts tables, and a section in
  `PARKED.md` saying what it changed.

- **The audit index is derived, never authored.** `scripts/audit_index.py` parses `open-items.md` into
  it. Edit the Markdown and run `mise run audit:index`; never edit the JSON by hand.

## Baselines

- Run `mise run audit:measure` to regenerate `measurements.json` from the tree with
  `scripts/measure.py --write`. It measures the tree. The authored acceptance file sets the bar.
- Review changed source ranges and update the citations before running `mise run audit:anchor`.
  `citations.json` records each range and the hash of every cited source line.
- `mise run audit:verify` catches stale measurements, changed or missing cited lines,
  moved citations, acceptance failures and gaps in reading coverage (Part 20).
