# Audit records

The audit is a numbered set of parts, indexed in [Audit Bundle → README](../../okf-bundles/audit/README.md) and `PARKED.md`.

- Every item carries an ID (`DEF-n`, `FMT-n`, `QUIL-n`, `TOOL-n`, `MOD-n`, `REFL-n`, `MAC-n`,
  `COV-n`, `BUILD-n`, `VCPKG-n`, `ENV-n`) and **an ID is never renumbered**. A retired item keeps
  its ID and moves to [open-items.md section 13](./open-items.md#13-the-items-that-are-answered-or-contingent).

- Every item says what settles it. The wording in the Markdown is prose; the machine-readable
  classification is in `docs/cxx26-features-audit/audit-index.json`.

Never edit `audit-index.json` or `citations.json` by hand. Use the
**cpp-core-audit** skill to refresh them. The authored `acceptance.json` records the limits and
what needs a build to measure. Only the owner changes a limit. The harness only reads it.
`mise run audit:acceptance` checks compliance.
