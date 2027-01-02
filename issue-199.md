> Review the corrected plan for the script migration. The home of the converted code is open. The open pull requests are evidence of direction only. Do not merge, tag, release, or push unless the owner asks.
>
> Related epic: #189.

## 1. Review target

### 1.1 Architecture

The home is open. Three options:

| Home | What it would mean | Cost |
|---|---|---|
| cpp-core | The converted code stays in this repository, beside the C++26 logging library. | cpp-core already uses shipkit in its checks. Moving shipkit onto cpp-core would make each repository depend on the other. |
| shipkit | The converted code moves to the repository that already ships a C++ CLI. | shipkit's current code is C++26. The pilots are C++23. |
| A new project | The converted code gets its own repository. | A new repository, release path, and install pin. |

Until the owner chooses, no release workflow and no binary pin.

FTLC 0.6.2 builds the converted programs on Linux x64, Linux arm64, and macOS arm64. GCC 16 and clang-p2996 check the same sources. The pilots are headers and `.cpp` files. They do not use named modules other than `import std;`, reflection, or other C++26-only features.

Every script is sorted into drop, mise, hk, or convert. Only convert becomes C++. The four pilots come first. Later, read-only tools come before tools that delete, upload, or merge.

dotfiles-v2 remains the installer of developer tools, including FTLC. That install rule is separate from the open choice of where the converted code lives.

### 1.2 Contracts

| Contract | Producer | Consumer | Terms |
|---|---|---|---|
| Pilot binary | The chosen home, once chosen | The original caller | Same arguments, exit code, stdout, stderr, and file effects as the original script. One accepted difference: a missing `link-private-patterns` argument exits 2 on both sides, and the binary prints the usage sentence without the shell's path prefix. |
| FTLC install | dotfiles-v2, and cpp-core CI | The FTLC build | Version 0.6.2 and the SHA-256 values from the dotfiles-v2 pin. CI installs through mise. |
| Check build | GCC 16 and clang-p2996 | Review | The same sources, including ASan. These checks do not replace the FTLC build. |
| Original script | The repository that owns the script | Its callers | The script stays until the FTLC binary has passed on that platform. |

### 1.3 Invariants

1. The home stays open until the owner chooses.
2. FTLC builds the converted programs. GCC 16 and clang-p2996 only check the same sources.
3. A missing `ftlc` fails the FTLC job.
4. linux/arm64 and macOS arm64 are not done until those runners finish.
5. Only a script sorted as convert becomes C++.
6. The original script stays where the FTLC run has not passed.
7. cpp-core already uses shipkit in its checks. Moving shipkit onto cpp-core would make each depend on the other.
8. Destructive commands stay behind the existing guard.

## 2. Diagrams

### 2.1 Components

```mermaid
flowchart LR
  ftlc["FTLC 0.6.2 builds"]
  check["GCC 16 and clang-p2996 check"]
  pilots["Four pilot programs"]
  home["Home open: cpp-core, shipkit, or a new project"]
  scripts["Original scripts stay until the platform passes"]
  ftlc --> pilots
  check --> pilots
  pilots --> home
  scripts --> pilots
```

### 2.2 FTLC build

```mermaid
sequenceDiagram
  participant CI as CI runner
  participant M as mise
  participant F as FTLC 0.6.2
  participant T as Unit and parity tests
  CI->>M: Install the locked FTLC pin
  M->>F: ftlc 0.6.2
  F->>F: Build each pilot as a complete program
  F->>T: Run the tests, then repeat with undefined-behavior sanitizer
```

### 2.3 Release

No release sequence is defined. A release depends on the home, which is open.

## 3. Decisions

Owner decisions, in the owner's words:

| Decision |
|---|
| "FTLC builds all converted code and mise tasks, on Linux x64, Linux arm64 and macOS arm64. GCC 16 and clang-p2996 only check the same sources." |
| "The home of the converted code is open: cpp-core, shipkit or a new project. I decide after I have seen a map of all projects." |
| "Every script is first sorted into drop, mise, hk or convert. Only \"convert\" becomes C++." |
| "Order: the four pilots first. Later, read-only tools first, and anything that deletes, uploads or merges last." |

Everything else in this text is a proposal.

Earlier statements that FTLC does not compile automation, that cpp-core is already the home, and that every script becomes C++ are withdrawn.

## 4. Review questions

1. Are the three homes described fairly, including the shipkit cycle?
2. Is C++23 the right constraint for an FTLC build?
3. Is the pilot order right: four pilots, then read-only tools, then tools that delete, upload, or merge?
4. What should stay a mise task or an hk step rather than become C++?
5. What is missing before the owner chooses the home?

## 5. Current state

- #184 holds the four pilots and the FTLC job.
- #185, #193, and #198 are left as they are.
- #186 and dotfiles-v2 #2028 are on hold.
- #190 is on hold.
- The original scripts stay in use.

## 6. Gaps

- The FTLC matrix on GitHub's arm64 Linux and macOS arm64 runners has to finish before those platforms count as done.
- The two link pilots are not replaced by a mise symlink. The safety-check comparison is in `docs/script-migration/link-pilots.md` on the pilot branch.
- Private project names in older commits are left in history.
