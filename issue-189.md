## Goal

The surviving scripts become a separate program inside shipkit, built with FTLC. Each script is first sorted into drop, mise, hk, or convert. Only convert becomes part of that program.

## Decided

- "FTLC builds all converted code and mise tasks, on Linux x64, Linux arm64 and macOS arm64. GCC 16 and clang-p2996 only check the same sources."
- "Every script is first sorted into drop, mise, hk or convert. Only \"convert\" becomes C++."
- "Order: the four pilots first. Later, read-only tools first, and anything that deletes, uploads or merges last."
- The home is shipkit. cpp-core stays a pure library. No automation library, no script release, and no tag in cpp-core. #190 stays closed as a cpp-core release.
- The four pilots passed with FTLC on linux/x64, linux/arm64, and macOS arm64.

## Proposed, not decided

- Keep the pilot sources as C++23 headers and `.cpp` files.
- Leave each original script in use until the shipkit program replaces it.

## Stop

- Move nothing into shipkit yet. shipkit 0.3.0 is in its trial. The shipkit lead then says where the part goes. No shipkit pull request until then.
- No merge, tag, or release.
- The later batches wait until the scripts are sorted. That list will be posted on #184.
- No new issues and no guard changes without the lead.

## Order

1. Finish the four pilots in cpp-core #184, including the process timeout.
2. Sort the remaining scripts into drop, mise, hk, or convert.
3. After the shipkit lead names the place, move the convert set into shipkit.
4. Read-only tools before tools that delete, upload, or merge.

## Done when

- [ ] The sort list exists.
- [ ] The shipkit lead has named the place.
- [ ] The convert set builds with FTLC inside shipkit.
- [ ] Each original script is removed only after its caller uses the replacement.
