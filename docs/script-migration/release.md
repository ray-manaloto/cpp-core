# Release and install path

The home of the converted code is open: cpp-core, shipkit, or a new project.
The owner decides after seeing a map of the projects. No release and no
install pin are defined until that choice.

## What is on hold

- No tag and no release.
- No release workflow in this change.
- No binary pin in `dotfiles-v2`.

## Proposal, after the home is chosen

This section is a proposal, not an owner decision.

1. The chosen home builds the converted binaries with FTLC on linux/x64,
   linux/arm64 and macOS arm64.
2. GCC 16 and clang-p2996 check the same sources. They are not the release
   compiler unless the owner later says so.
3. An install pin, if one is needed, records the version and the SHA-256.
4. The original script stays until the installed binary has passed on that
   platform.

## Three homes

| Home | Release consequence |
|---|---|
| cpp-core | This repository would publish the binaries. It already uses shipkit in its checks, so moving shipkit here would make the two repositories depend on each other. |
| shipkit | The ship CLI repository would publish the binaries. Its current sources are C++26, and the pilots are C++23. |
| A new project | A new repository would publish the binaries and would need its own install path. |

## What a consuming repository does today

The original scripts stay in use. A pilot binary is evidence for the FTLC
build. It is not an installed replacement.
