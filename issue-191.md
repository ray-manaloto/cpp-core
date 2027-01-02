## Context

Epic: #189

## Decided

- "FTLC builds all converted code and mise tasks, on Linux x64, Linux arm64 and macOS arm64. GCC 16 and clang-p2996 only check the same sources."
- The home is shipkit. The surviving scripts become a separate program inside shipkit, built with FTLC.
- cpp-core stays a pure library. No automation library, no script release, and no tag there.

The FTLC jobs on linux/x64, linux/arm64, and macOS arm64 passed at `239ce49f5d550de4b2d3a9ac9f8348f85be2960e`.

## Not decided

Where the program sits inside shipkit. shipkit 0.3.0 finishes its trial first. The shipkit lead then says where the part goes. No shipkit pull request is opened before that.

## Acceptance criteria

- [ ] The shipkit lead names the place for the program.
- [ ] The original script stays in use until that program replaces it.
