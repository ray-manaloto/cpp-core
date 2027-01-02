> Review the corrected plan. The home is shipkit. Do not merge, tag, release, or push unless the owner asks.
>
> Related epic: #189.

## 1. Review target

### 1.1 Architecture

## Decided

The home is shipkit. The surviving scripts become a separate program inside shipkit, built with FTLC. The reason recorded with that decision: shipkit already starts programs with an enforced time limit, already talks to Git and GitHub, is released for three platforms, and dotfiles-v2 already installs it.

cpp-core stays a pure library. It gets no automation library, no script release, and no tag.

Nothing moves yet. shipkit 0.3.0 finishes its trial first. The shipkit lead then says where the part goes.

FTLC builds the converted programs. GCC 16 and clang-p2996 only check the same sources. The four pilots passed on linux/x64, linux/arm64, and macOS arm64.

Every script is sorted into drop, mise, hk, or convert. Only convert becomes part of the shipkit program. The four pilots come first. Later, read-only tools come before tools that delete, upload, or merge.

### 1.2 Contracts

| Contract | Producer | Consumer | Terms |
|---|---|---|---|
| FTLC build | shipkit, after the move | The original caller | Same arguments, exit code, stdout, stderr, and file effects as the original script, except the one recorded missing-argument difference. |
| Process timeout | The process runner | Any caller that sets a limit | A child that outlives the limit is stopped with its process group, and the result says it timed out. |
| Original script | The repository that owns it | Its callers | The script stays until the shipkit program replaces it. |

### 1.3 Invariants

1. The home is shipkit.
2. cpp-core stays a pure library.
3. Nothing moves into shipkit until the shipkit lead says where it goes.
4. FTLC builds the converted programs.
5. Only a script sorted as convert moves.
6. A process deadline stops the whole process group.

## 2. Diagram

```mermaid
flowchart LR
  sort["Sort: drop, mise, hk, convert"]
  pilots["Four pilots"]
  shipkit["shipkit program, built with FTLC"]
  library["cpp-core stays a pure library"]
  sort --> pilots
  pilots --> shipkit
  library --- shipkit
```

## 3. Decisions

Decided, in the words already recorded:

- "FTLC builds all converted code and mise tasks, on Linux x64, Linux arm64 and macOS arm64. GCC 16 and clang-p2996 only check the same sources."
- "Every script is first sorted into drop, mise, hk or convert. Only \"convert\" becomes C++."
- "Order: the four pilots first. Later, read-only tools first, and anything that deletes, uploads or merges last."
- The home is shipkit. The earlier sentence that left the home open is superseded.

Proposed: the move waits for the shipkit lead, and the original scripts stay until the replacement is in use.

## 4. Review questions

1. Is a separate program inside shipkit the right place, given that shipkit already runs processes, Git, and GitHub?
2. What must the sort list settle before any batch starts?
3. What should stay a mise task or an hk step?

## 5. Current state

- #184 holds the four pilots. The FTLC matrix passed on three runners.
- Nothing has moved into shipkit.
- #185, #193, and #198 stay as they are.
- No tag and no release.
