# Link pilots and mise

This note is input for sorting `link-private-patterns` and `link-mise-fallback`.
It does not decide drop, mise, hk, or convert.

mise version read and tested: `2026.12.22`.

Documentation:

- <https://mise.jdx.dev/dotfiles.html>
- <https://mise.jdx.dev/dotfiles/managed.html>
- <https://mise.jdx.dev/cli/dotfiles/apply.html>

## link-private-patterns

| Safety check | mise | Evidence |
|---|---|---|
| Missing argument prints usage and fails | No `[dotfiles]` equivalent. Apply does not take this argument. | Read the pilot and the original script. Not a mise test. |
| Missing or empty source exits 0 and creates no link | A missing source fails apply. An empty source file was linked. | Tested on mise 2026.12.22. Docs: "An apply with a missing source fails." |
| Unset `HOME` exits 0 | Not a mise check. | Read only. |
| A correct symlink is left alone | Apply leaves a matching symlink. | Read the managed-files page. Not retested here. |
| A stale or dangling symlink is replaced | An existing symlink that points elsewhere is repointed without `--force`. | Tested: a dangling link was repointed. Docs: managed files, Conflicts. |
| A regular file is kept, with a warning, exit 0 | Apply refuses to replace a real file and exits non-zero. `--force` moves the file aside and creates the link. | Tested both paths. Docs: Conflicts. |
| `umask 077` before creating the directory | Not a documented symlink rule. | Read only. |
| The link target is the delivered file | A `[dotfiles]` source is a configured path. The pilot source is a runtime directory argument. | Read the pilot. Not a mise test. |

## link-mise-fallback

| Safety check | mise | Evidence |
|---|---|---|
| Do nothing unless `MISE_DATA_DIR` is `/opt/mise` | No such condition on a `[dotfiles]` entry. | Read only. |
| A symlink already pointing at `/opt/mise` is left alone | A matching symlink is left alone. | Read the managed-files page. Not retested here. |
| A symlink to another target is left alone and the command fails | mise repoints a symlink that points elsewhere, without `--force`. | Read Conflicts. The opposite of the pilot. Not retested for this path. |
| Missing `miserc.toml` leaves the directory and fails | No such condition. | Read only. |
| A non-empty directory is left alone and the command fails | Apply refuses to replace a real directory and exits non-zero. `--force` replaces it. | Tested the refusal for an empty directory, which mise also refuses. Docs: Conflicts. |
| An empty directory is removed and replaced by the link | Apply refuses a real directory without `--force`. | Tested. |
| The success path prints that the link was created | Apply prints its own message. | Read only. |

mise can create a symlink. It does not reproduce these safety checks.
