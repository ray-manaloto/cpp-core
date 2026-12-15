---
name: cpp-core-ship
description: Use before creating a cpp-core worktree, making a first commit, shipping a wt/* pull request, or merging as lead.
---

# Ship a cpp-core pull request

1. The remote is `github.com/ray-manaloto/cpp-core`, a public repository. Every change is a pull request; an agent's change comes from a `wt/*` branch in its own worktree (`shipkit worktree new <slug>`, under `$SHIPKIT_WORKTREE_ROOT`).
2. Before the first commit or merge from a new clone, check that `git config user.email` is
   the merging account's `users.noreply.github.com` address. Run `mise run audit:verify` before every commit.
3. Run `hk check --all` in the worktree and report the result in the pull request.
   Follow the root review rules and dotfiles-v2 `docs/pr-shipping-protocol.md` for Stage 1.
4. Run `~/.local/bin/dotfiles-sanctioned pr:ship --title <title> --body-file <body file>`.
   This requires the global dotfiles-v2 setup. It runs `hk check --all`, pushes, opens or finds a draft,
   requires a Stage 1 receipt for the exact head before marking it ready and waits for `ci`.
   **Agents stop at READY** (dotfiles-v2 D103, issue #49).

## Lead only

Once `ci` is green on the reviewed head, merge with
`gh pr merge N --merge --match-head-commit <head sha> --author-email "$(git config user.email)"`.
Without `--author-email`, GitHub credits the merge to the account's personal email.
The owner left the original attribution on public merge commits #1 to #4 unchanged.
