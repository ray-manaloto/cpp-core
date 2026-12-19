# Advisory CI pins

Keep `lockfile_mode = "merge"` in `.github/ci/mise.toml`. CI loads its mirror of the global pins
via `MISE_GLOBAL_CONFIG_FILE`. Use the **cpp-core-tools** skill for manual updates.
