## Goal

Sort every script, mise task, and helper into drop, mise, hk, or convert. Only convert becomes C++. The four pilots come first. The home of the converted code is open.

Scope and counts come from the pilot branch:
- [docs/script-migration/inventory.md](https://github.com/ray-manaloto/cpp-core/blob/cursor/script-migration-pilot-1e9e/docs/script-migration/inventory.md)
- [docs/script-migration/rollout.md](https://github.com/ray-manaloto/cpp-core/blob/cursor/script-migration-pilot-1e9e/docs/script-migration/rollout.md)

## Owner decisions

These are the owner's words:

- "FTLC builds all converted code and mise tasks, on Linux x64, Linux arm64 and macOS arm64. GCC 16 and clang-p2996 only check the same sources."
- "The home of the converted code is open: cpp-core, shipkit or a new project. I decide after I have seen a map of all projects."
- "Every script is first sorted into drop, mise, hk or convert. Only \"convert\" becomes C++."
- "Order: the four pilots first. Later, read-only tools first, and anything that deletes, uploads or merges last."

## Proposals, not owner decisions

- Keep the pilots as C++23 headers and `.cpp` files.
- Keep CLI11 and glaze out unless FTLC builds them from source.
- Leave the original script in use on any platform whose FTLC run has not passed.
- Do not move shipkit onto cpp-core. cpp-core already uses shipkit in its checks, so that move would make each repository depend on the other.

## Stop

- No merge, tag, or release. #190 stays on hold.
- No further work on the release workflow (#186) or the binary pin (dotfiles-v2 #2028).
- No conversion beyond the four pilots. #185, #193, and #198 stay as they are.
- No new issues and no dcg changes without the lead.

## Pull requests

- [cpp-core #184](https://github.com/ray-manaloto/cpp-core/pull/184): inventory, `automation`, and the four pilots
- [cpp-core #185](https://github.com/ray-manaloto/cpp-core/pull/185): earlier batch, left as it is
- [cpp-core #186](https://github.com/ray-manaloto/cpp-core/pull/186): release workflow, on hold
- [cpp-core #193](https://github.com/ray-manaloto/cpp-core/pull/193): earlier batch, left as it is
- [cpp-core #198](https://github.com/ray-manaloto/cpp-core/pull/198): audit scripts, left as it is
- [dotfiles-v2 #2022](https://github.com/ray-manaloto/dotfiles-v2/pull/2022): FTLC install through mise
- [dotfiles-v2 #2028](https://github.com/ray-manaloto/dotfiles-v2/pull/2028): binary pin, on hold

## Child issues

Public child issues stay listed here. Private projects are tracked in their own repositories.

- [ ] #190: first release, on hold
- [ ] #191: FTLC builds the converted code
- [ ] #192: review outstanding for the automation pull requests
- [ ] dotfiles-v2 #2033 through #2039: later batches, not started under this order
- [ ] dotfiles-v2 #2040: task wiring, on hold with the home
- [ ] dotfiles-v2 #2041: FTLC on macOS arm64 and arm64 Linux
- [ ] skills #81, toolchains #23, hk-config #109, renovate-config #106, cpp-utilities #17, shipkit #163

## Done when

- [ ] The four pilots have passed on all three platforms, or the failing platform is recorded and its original script stays in use.
- [ ] The owner has chosen the home.
- [ ] Later scripts are sorted before any further conversion.
