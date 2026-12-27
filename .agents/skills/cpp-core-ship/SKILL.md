---
name: cpp-core-ship
description: Use before creating a cpp-core worktree, making a first commit, shipping a wt/* pull request, or merging as lead.
---

# Ship a cpp-core pull request

1. The remote is `github.com/ray-manaloto/cpp-core`, a public repository. Every change goes through a pull request. Use a `wt/*` branch in its own worktree (`shipkit worktree new <slug>`, under `$SHIPKIT_WORKTREE_ROOT`).
2. Before the first commit or merge from a new clone, check that `git config user.email` is
   the merging account's `users.noreply.github.com` address. Run `mise run audit:verify` before every commit.
3. Run `hk check --all` in the worktree and report the result in the pull request.
   For [every PR, including dependency updates](https://github.com/ray-manaloto/cpp-core/issues/49#issuecomment-7720164353),
   get a local Codex review before pushing. Follow dotfiles-v2 `docs/pr-shipping-protocol.md`
   for Stage 1 and verification on the exact commit.
4. Run `~/.local/bin/dotfiles-sanctioned --slot pr:ship --title "<title>" --body-file "<file>"`.
   The global dotfiles-v2 setup checks the Stage 1 receipt before promoting the draft.
   Shipkit requires green `ci` for READY (`.shipkit.toml`). D259 removed the GitHub OpenAI review.
5. **At READY, record the `post-task-learn` review and stop.** Give the lead the PR number,
   reviewed SHA, check results and disposition of bot comments.

## Lead only

Read the reviewed diff, check bot comments and confirm green `ci` on that same SHA.
Use the sanctioned `pr:finish` procedure in dotfiles-v2 `docs/shipping/pr-finish.md`
with the READY SHA and learn record. The guest's GitHub App lease authenticates the merge.
Keep the verified noreply attribution (D103, D167 and D205). If a gate refuses the
finish, report the refusal and leave the PR open.
