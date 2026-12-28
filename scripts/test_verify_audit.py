#!/usr/bin/env python3
"""A mutation test for the checker.

`verify_audit.py` is only worth trusting if it **fails when it should**. This script breaks one
thing at a time in a detached scratch worktree - a count, a heading, a table, a fence, a link,
a private path, the registry, a vendored file, an assembled module header - and asserts that the
right check fires while the caller's working tree stays untouched.

A detached git worktree shares this repository's git history and config (which the privacy scan
derives its identity tokens from) without touching any file or timestamp in the real working
tree, so concurrent builds, edits, and other audit commands never see a mutated tree.

Stdlib only. No compiler, no CMake, no network.
"""

from __future__ import annotations

import os
import re
import secrets
import shutil
import signal
import subprocess
import sys
import tempfile
from collections.abc import Callable, Generator
from contextlib import contextmanager
from pathlib import Path
from typing import Any

sys.path.insert(0, str(Path(__file__).resolve().parent))

import measure

REPO_ROOT = Path(__file__).resolve().parent.parent

# The verifier is fast - about a second - and a hang should fail the mutation that caused it
# rather than stall the whole suite.
VERIFIER_TIMEOUT = 60

PARKED_REL = Path("PARKED.md")
DECISIONS_REL = Path("docs/cxx26-features-audit/decisions.md")
OPEN_ITEMS_REL = Path("docs/cxx26-features-audit/open-items.md")
AUDIT_README_REL = Path("docs/cxx26-features-audit/README.md")
VENDORED_REL = Path("docs/cxx26-features-audit/upstream/fmt/base.h")
MEASUREMENTS_REL = Path("docs/cxx26-features-audit/measurements.json")
ACCEPTANCE_REL = Path("docs/cxx26-features-audit/acceptance.json")
CITATIONS_REL = Path("docs/cxx26-features-audit/citations.json")
INTERNAL_HPP_REL = Path("include/cpp-core/logging/internal.hpp")
FORMAT_HPP_REL = Path("modules/logging/format.hpp")
PROBE_REL = Path("scripts/_privacy_probe.tmp")

MUTABLE_RELS = (
    PARKED_REL,
    DECISIONS_REL,
    OPEN_ITEMS_REL,
    AUDIT_README_REL,
    VENDORED_REL,
    MEASUREMENTS_REL,
    ACCEPTANCE_REL,
    CITATIONS_REL,
    INTERNAL_HPP_REL,
    FORMAT_HPP_REL,
)


def replace(path: Path, old: str, new: str) -> None:
    text = path.read_text(encoding="utf-8")
    if old not in text:
        raise SystemExit(f"the mutation target is not in {path.name}: {old!r}")
    path.write_text(text.replace(old, new, 1), encoding="utf-8")


def append(path: Path, text: str) -> None:
    with path.open("a", encoding="utf-8") as handle:
        handle.write(text)


def insert_after(path: Path, anchor: str, text: str) -> None:
    lines = path.read_text(encoding="utf-8").split("\n")
    for number, line in enumerate(lines):
        if anchor in line:
            lines.insert(number + 1, text)
            path.write_text("\n".join(lines), encoding="utf-8")
            return
    raise SystemExit(f"the mutation anchor is not in {path.name}: {anchor!r}")


def mutate_counts(root: Path) -> None:
    # The count is derived, not typed: a tree that claims a different number must fail against
    # the registry. The number it claims is the registry's own, so it can only be wrong by
    # being changed - and 85 is neither the current count nor a historical one.
    replace(root / PARKED_REL, "**83 open items**", "**85 open items**")


def mutate_dangling_id(root: Path) -> None:
    append(root / PARKED_REL, "\nSee FMT-99 for the thing that does not exist.\n")


def mutate_decisions(root: Path) -> None:
    decisions = root / DECISIONS_REL
    text = decisions.read_text(encoding="utf-8")
    for line in text.split("\n"):
        if line.startswith("### ENV-3"):
            decisions.write_text(text.replace(line + "\n", "", 1), encoding="utf-8")
            return
    raise SystemExit("no ENV-3 heading in decisions.md")


def mutate_split_table(root: Path) -> None:
    insert_after(
        root / OPEN_ITEMS_REL, "| FMT-8 ", "\na paragraph in the middle of a table\n"
    )


def mutate_fence(root: Path) -> None:
    append(root / AUDIT_README_REL, "\n```\n")


def mutate_link(root: Path) -> None:
    replace(
        root / AUDIT_README_REL,
        "[open-items.md](open-items.md)",
        "[open-items.md](open-items-missing.md)",
    )


def mutate_privacy(root: Path) -> None:
    # The probe is assembled from parts so that this file does not itself contain a home path -
    # the privacy scan reads the working tree, this file included.
    home = "/" + "Users" + "/someone/file.txt"
    (root / PROBE_REL).write_text(f"a home path: {home}\n", encoding="utf-8")


def mutate_registry(root: Path) -> None:
    replace(
        root / OPEN_ITEMS_REL,
        "Does `FMT_STATIC_FORMAT` compile on both toolchains?",
        "Does `FMT_STATIC_FORMAT` really compile on both toolchains?",
    )


def mutate_parts(root: Path) -> None:
    readme = root / AUDIT_README_REL
    text = readme.read_text(encoding="utf-8")
    for line in text.split("\n"):
        if line.startswith("| 17 |"):
            readme.write_text(text.replace(line + "\n", "", 1), encoding="utf-8")
            return
    raise SystemExit("no part 17 row in the audit README")


def mutate_upstream(root: Path) -> None:
    with (root / VENDORED_REL).open("a", encoding="utf-8") as handle:
        handle.write("\n// a byte that is not upstream's\n")


def mutate_contradiction(root: Path) -> None:
    insert_after(
        root / OPEN_ITEMS_REL,
        "| FMT-8 ",
        "| FMT-9 | Does the vcpkg `quill` port have an external-fmt feature? | a compile |",
    )


def mutate_measurements(root: Path) -> None:
    # The baseline is a derived artifact. A number in it that no longer matches the tree is
    # exactly what the staleness check exists to catch.
    measurements = root / MEASUREMENTS_REL
    text = measurements.read_text(encoding="utf-8")
    match = re.search(r'"code_lines": (\d+),', text)
    if not match:
        raise SystemExit(f"no code_lines entry in {measurements.name}")
    current = int(match.group(1))
    replace(
        measurements,
        f'"code_lines": {current},',
        f'"code_lines": {current + 1},',
    )


def mutate_acceptance(root: Path) -> None:
    # The bar is a standard, and a standard can be tightened. Pretending it demands zero
    # untested exported functions must fail against a tree that has four.
    replace(
        root / ACCEPTANCE_REL,
        '"metric": "api.exported_functions_untested",\n'
        '      "kind": "ceiling",\n'
        '      "threshold": 4,',
        '"metric": "api.exported_functions_untested",\n'
        '      "kind": "ceiling",\n'
        '      "threshold": 0,',
    )


def mutate_citation_anchor(root: Path) -> None:
    # The citation anchor is a derived artifact: a hash of what every cited line says. A
    # hash that no longer matches the source it describes is exactly what the check exists
    # to catch - and this is the same comparison a line of source moving under a citation
    # makes, with the source left alone.
    citations = root / CITATIONS_REL
    text = citations.read_text(encoding="utf-8")
    for line in text.split("\n"):
        if '"sha256:' in line:
            citations.write_text(
                text.replace(line, line.replace("sha256:", "sha256:0"), 1), "utf-8"
            )
            return
    raise SystemExit("no hash in citations.json")


def mutate_internal_header_include(root: Path) -> None:
    # Replacing line 1 preserves the physical line count so read_coverage_share stays 1.0 and
    # the acceptance failure comes specifically from interface.standard_library_includes > 0.
    replace(
        root / INTERNAL_HPP_REL,
        "// cpp-core: the interface between the logging module and its implementation.",
        "#include <vector>",
    )


def mutate_format_header_include(root: Path) -> None:
    # Same single-line replacement on the assembled module-private formatter.
    replace(
        root / FORMAT_HPP_REL,
        "// cpp-core: the module-private formatting helpers of the logging module.",
        "#include <vector>",
    )


class Interrupted(BaseException):
    """Raised from the signal handler so the scratch worktree is always removed."""


def install_signal_handlers() -> None:
    """Make SIGTERM and SIGINT unwind through `finally`, so the scratch worktree is removed."""

    def handler(signum: int, _frame: Any) -> None:
        raise Interrupted(f"interrupted by signal {signum}")

    for signal_number in (signal.SIGTERM, signal.SIGINT):
        try:
            signal.signal(signal_number, handler)
        except (ValueError, OSError):
            pass


@contextmanager
def defer_signals() -> Generator[list[int]]:
    """Defer SIGINT and SIGTERM during scratch-worktree teardown."""
    deferred: list[int] = []
    previous: list[tuple[int, Any]] = []

    def defer(signum: int, _frame: Any) -> None:
        if not deferred:
            deferred.append(signum)

    try:
        for signal_number in (signal.SIGTERM, signal.SIGINT):
            try:
                previous.append((signal_number, signal.signal(signal_number, defer)))
            except (ValueError, OSError):
                pass
        yield deferred
    finally:
        for signal_number, handler in previous:
            try:
                signal.signal(signal_number, handler)
            except (ValueError, OSError):
                pass


def _clean_git_env() -> dict[str, str]:
    env = os.environ.copy()
    for key in ("GIT_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE", "GIT_COMMON_DIR"):
        env.pop(key, None)
    return env


def _run_git(
    repo_root: Path, *args: str, env: dict[str, str], check: bool = True
) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        ["git", "-c", "core.hooksPath=/dev/null", *args],
        cwd=repo_root,
        env=env,
        capture_output=True,
        text=True,
        check=check,
    )


def _git_worktree_paths(repo_root: Path, env: dict[str, str]) -> set[str]:
    result = _run_git(
        repo_root, "worktree", "list", "--porcelain", env=env, check=False
    )
    if result.returncode != 0:
        return set()
    return {
        line.removeprefix("worktree ")
        for line in result.stdout.splitlines()
        if line.startswith("worktree ")
    }


def _copy_entry(src: Path, dst: Path) -> None:
    dst.parent.mkdir(parents=True, exist_ok=True)
    if dst.is_symlink() or dst.exists():
        if dst.is_dir() and not dst.is_symlink():
            shutil.rmtree(dst)
        else:
            dst.unlink()
    if src.is_symlink():
        dst.symlink_to(os.readlink(src))
    elif src.is_file():
        shutil.copy2(src, dst)


def _remove_entry(path: Path) -> None:
    if path.is_symlink() or path.exists():
        if path.is_dir() and not path.is_symlink():
            shutil.rmtree(path)
        else:
            path.unlink()


def sync_working_tree(source: Path, dest: Path, env: dict[str, str]) -> None:
    """Mirror uncommitted edits from source into dest without writing anything in source."""
    # Mirror staged additions/deletions into dest's index so `git ls-files` matches source.
    cached = _run_git(
        source,
        "diff",
        "--cached",
        "--name-status",
        "--no-renames",
        "-z",
        "HEAD",
        env=env,
    )
    tokens = cached.stdout.split("\0")
    index = 0
    while index + 1 < len(tokens):
        status = tokens[index]
        rel = tokens[index + 1]
        index += 2
        if not status or not rel:
            continue
        src = source / rel
        dst = dest / rel
        if status.startswith("D"):
            _run_git(
                dest, "rm", "-f", "--quiet", "--ignore-unmatch", "--", rel, env=env
            )
        elif status.startswith("A") and (src.is_symlink() or src.exists()):
            _copy_entry(src, dst)
            _run_git(dest, "add", "--", rel, env=env)

    # Mirror all working-tree differences from HEAD (staged or unstaged).
    diff = _run_git(source, "diff", "--name-only", "-z", "HEAD", env=env)
    for rel in diff.stdout.split("\0"):
        if not rel:
            continue
        src = source / rel
        dst = dest / rel
        if src.is_symlink() or src.exists():
            _copy_entry(src, dst)
        else:
            _remove_entry(dst)

    # Mirror untracked non-ignored files (the privacy scan inspects these too).
    untracked = _run_git(
        source, "ls-files", "-z", "--others", "--exclude-standard", env=env
    )
    for rel in untracked.stdout.split("\0"):
        if not rel or rel.startswith("build/"):
            continue
        src = source / rel
        if src.is_symlink() or src.exists():
            _copy_entry(src, dest / rel)

    # Mirror optional local privacy patterns file when present.
    patterns = source / ".audit" / "privacy-patterns.txt"
    if patterns.is_file():
        _copy_entry(patterns, dest / ".audit" / "privacy-patterns.txt")


def _remove_scratch_worktree(
    repo_root: Path, worktree: Path, tmp_dir: Path, env: dict[str, str]
) -> None:
    if worktree.exists():
        _run_git(
            repo_root,
            "worktree",
            "remove",
            "--force",
            str(worktree),
            env=env,
            check=False,
        )
    shutil.rmtree(tmp_dir, ignore_errors=True)
    if worktree.exists() or str(worktree) in _git_worktree_paths(repo_root, env):
        _run_git(repo_root, "worktree", "prune", env=env, check=False)


@contextmanager
def scratch_worktree(repo_root: Path = REPO_ROOT) -> Generator[Path]:
    """Create a detached scratch worktree mirroring repo_root and always remove it cleanly."""
    tmp_dir = Path(tempfile.mkdtemp(prefix="cpp-core-audit-test-")).resolve()
    worktree = tmp_dir / f"wt-{os.getpid()}-{secrets.token_hex(4)}"
    env = _clean_git_env()
    try:
        result = _run_git(
            repo_root,
            "worktree",
            "add",
            "--detach",
            str(worktree),
            "HEAD",
            env=env,
            check=False,
        )
        if result.returncode != 0:
            raise RuntimeError(
                f"git worktree add failed ({result.returncode}): {result.stderr.strip()}"
            )
        sync_working_tree(repo_root, worktree, env)
        yield worktree
    finally:
        with defer_signals():
            _remove_scratch_worktree(repo_root, worktree, tmp_dir, env)


def snapshot_scratch(root: Path) -> dict[Path, bytes | None]:
    return {
        root / rel: (root / rel).read_bytes() if (root / rel).exists() else None
        for rel in MUTABLE_RELS
    }


def reset_scratch(root: Path, saved: dict[Path, bytes | None]) -> None:
    for path, content in saved.items():
        if content is None:
            path.unlink(missing_ok=True)
        elif not path.exists() or path.read_bytes() != content:
            path.write_bytes(content)
    (root / PROBE_REL).unlink(missing_ok=True)


def run_verifier(root: Path) -> tuple[int, str]:
    # A bounded run inside the scratch worktree.
    try:
        result = subprocess.run(
            [sys.executable, str(root / "scripts" / "verify_audit.py")],
            cwd=root,
            env=_clean_git_env(),
            capture_output=True,
            text=True,
            check=False,
            timeout=VERIFIER_TIMEOUT,
        )
    except subprocess.TimeoutExpired as expired:
        stdout = expired.stdout or b""
        stderr = expired.stderr or b""
        output = (stdout + stderr).decode("utf-8", errors="replace")
        return 1, f"the verifier did not finish within {VERIFIER_TIMEOUT}s\n{output}"
    return result.returncode, result.stdout + result.stderr


def check_measure_invariants() -> list[str]:
    """Pure logic checks for scripts/measure.py and scratch-worktree isolation."""
    problems: list[str] = []

    dep_106 = {
        "available": True,
        "per_tree": [{"tree": "gcc16-debug"}],
        "reached_headers": 106,
    }
    dep_107 = {
        "available": True,
        "per_tree": [{"tree": "gcc16-debug"}],
        "reached_headers": 107,
    }
    fallback_77 = {"available": True, "per_tree": [], "reached_headers": 77}
    unavailable = {"available": False}

    stale_fallback, _ = measure.dependency_staleness(dep_106, fallback_77)
    if stale_fallback:
        problems.append(
            f"depfile vs configure-only fallback falsely flagged stale: {stale_fallback}"
        )

    stale_clean, _ = measure.dependency_staleness(dep_106, unavailable)
    if stale_clean:
        problems.append(f"depfile vs clean tree falsely flagged stale: {stale_clean}")

    stale_match, _ = measure.dependency_staleness(dep_106, dep_106)
    if stale_match:
        problems.append(f"matching depfile counts falsely flagged stale: {stale_match}")

    stale_drift, _ = measure.dependency_staleness(dep_106, dep_107)
    if stale_drift != ["dependencies.reached_headers: 106 -> 107"]:
        problems.append(f"depfile drift was not caught: {stale_drift!r}")

    # Configure-only fallback must not crash acceptance_metrics() with missing depfile keys.
    snapshot_now = measure.measure()
    snapshot_now["dependencies"] = fallback_77
    metrics = measure.acceptance_metrics(snapshot_now)
    if "dependencies.reached_headers" in metrics:
        problems.append(
            "configure-only fallback unexpectedly populated depfile acceptance metrics"
        )

    # Foreign headers (including third-party .hpp headers, slash-containing .h headers,
    # non-header tracked files, and untracked files) must not be silently dropped or
    # misclassified as project-owned by interface_discipline().
    foreign, project = measure.classify_interface_includes(
        [
            "vector",
            "sys/types.h",
            "quill/Logger.h",
            "log/log.hpp",
            "boost/mp11.hpp",
            "CMakeLists.txt",
            "logging.cppm",
            "cpp-core/logging/internal.hpp",
            "format.hpp",
        ]
    )
    expected_foreign = [
        "vector",
        "sys/types.h",
        "quill/Logger.h",
        "log/log.hpp",
        "boost/mp11.hpp",
        "CMakeLists.txt",
        "logging.cppm",
    ]
    if foreign != expected_foreign:
        problems.append(f"foreign interface includes misclassified: {foreign!r}")
    if project != ["cpp-core/logging/internal.hpp", "format.hpp"]:
        problems.append(f"project interface includes misclassified: {project!r}")
    if measure.is_project_header("format.hpp", tracked_headers=frozenset()):
        problems.append("untracked header on disk was misclassified as project-owned")

    # Standalone consumer tests must stay out of library.per_file while remaining in
    # audit_coverage and consumer_test_per_file.
    if "tests/consumer/installed_logging.cpp" in snapshot_now["library"]["per_file"]:
        problems.append("consumer test leaked into library.per_file")
    if (
        "tests/consumer/installed_logging.cpp"
        not in snapshot_now["library"]["consumer_test_per_file"]
    ):
        problems.append("consumer test missing from library.consumer_test_per_file")
    if (
        "tests/consumer/installed_logging.cpp"
        not in snapshot_now["audit_coverage"]["per_file"]
    ):
        problems.append("consumer test missing from audit_coverage.per_file")

    # Verify scratch_worktree() mirrors uncommitted edits, never mutates source files or mtimes,
    # and removes the detached worktree even when interrupted by SIGINT.
    with tempfile.TemporaryDirectory(prefix="cpp-core-wt-check-") as tmp:
        source_repo = Path(tmp).resolve() / "repo"
        source_repo.mkdir()
        env = _clean_git_env()
        _run_git(source_repo, "init", env=env)
        _run_git(source_repo, "config", "user.name", "Test User", env=env)
        _run_git(source_repo, "config", "user.email", "test@example.com", env=env)
        tracked = source_repo / "tracked.hpp"
        tracked.write_text("// original\n", encoding="utf-8")
        _run_git(source_repo, "add", "tracked.hpp", env=env)
        _run_git(source_repo, "commit", "-m", "init", env=env)
        tracked.write_text("// dirty uncommitted edit\n", encoding="utf-8")
        staged_new = source_repo / "staged.hpp"
        staged_new.write_text("// staged\n", encoding="utf-8")
        _run_git(source_repo, "add", "staged.hpp", env=env)
        before_mtime = tracked.stat().st_mtime_ns
        before_worktrees = _git_worktree_paths(source_repo, env)

        seen_scratch: Path | None = None
        try:
            with scratch_worktree(source_repo) as scratch:
                seen_scratch = scratch
                if (scratch / "tracked.hpp").read_text(
                    encoding="utf-8"
                ) != "// dirty uncommitted edit\n":
                    problems.append(
                        "scratch_worktree() did not mirror uncommitted edit"
                    )
                if (
                    "staged.hpp"
                    not in _run_git(scratch, "ls-files", env=env).stdout.splitlines()
                ):
                    problems.append("scratch_worktree() did not mirror staged addition")
                (scratch / "tracked.hpp").write_text(
                    "#include <vector>\n", encoding="utf-8"
                )
                raise Interrupted("simulated interruption")
        except Interrupted:
            pass

        if tracked.read_text(encoding="utf-8") != "// dirty uncommitted edit\n":
            problems.append("scratch_worktree() modified source repo file")
        if tracked.stat().st_mtime_ns != before_mtime:
            problems.append("scratch_worktree() altered source repo mtime")
        if seen_scratch is None or seen_scratch.exists():
            problems.append("scratch_worktree() leaked directory after interruption")
        if _git_worktree_paths(source_repo, env) != before_worktrees:
            problems.append(
                "scratch_worktree() left stale worktree entry after interruption"
            )

    # Verify defer_signals() suppresses SIGINT until teardown completes and restores handlers.
    before_handler = signal.getsignal(signal.SIGINT)
    completed = False
    try:
        with defer_signals() as deferred:
            signal.raise_signal(signal.SIGINT)
            completed = True
    except (Interrupted, KeyboardInterrupt):
        problems.append("defer_signals() did not defer SIGINT")
    else:
        if not completed or deferred != [signal.SIGINT]:
            problems.append(
                f"defer_signals() recorded unexpected signals: {deferred!r}"
            )
        if signal.getsignal(signal.SIGINT) != before_handler:
            problems.append("defer_signals() did not restore previous SIGINT handler")

    return problems


MUTATIONS: list[tuple[str, Callable[[Path], None], str | None]] = [
    (
        "the counts the prose claims are the counts the registry holds",
        mutate_counts,
        None,
    ),
    ("every referenced item ID resolves", mutate_dangling_id, None),
    ("the decisions sheet matches the owner-decision items", mutate_decisions, None),
    ("Markdown tables have a uniform shape", mutate_split_table, None),
    ("code fences are balanced", mutate_fence, None),
    ("relative links resolve", mutate_link, None),
    ("no private name, path or host is in a tracked file", mutate_privacy, None),
    ("the committed registry is up to date", mutate_registry, None),
    ("the committed measurement baseline is up to date", mutate_measurements, None),
    ("the acceptance bar holds", mutate_acceptance, None),
    (
        "the acceptance bar holds",
        mutate_internal_header_include,
        "interface.standard_library_includes: 1 is above the ceiling of 0",
    ),
    (
        "the acceptance bar holds",
        mutate_format_header_include,
        "interface.standard_library_includes: 1 is above the ceiling of 0",
    ),
    (
        "the audit's citations still point at the code they name",
        mutate_citation_anchor,
        None,
    ),
    ("the parts tables agree", mutate_parts, None),
    ("the vendored upstream copies match the manifest", mutate_upstream, None),
    ("an item is not open and answered at the same time", mutate_contradiction, None),
]


def main() -> int:
    install_signal_handlers()
    print(f"{len(MUTATIONS)} mutations, each of which must make the verifier fail\n")

    passed = 0
    failures: list[str] = []
    interrupted: Interrupted | None = None

    try:
        invariant_problems = check_measure_invariants()
        if invariant_problems:
            for problem in invariant_problems:
                print(f"  FAIL  measure invariants: {problem}")
                failures.append(f"measure invariants: {problem}")
        else:
            print("  ok    measure and scratch-worktree invariants")

        with scratch_worktree(REPO_ROOT) as worktree:
            saved = snapshot_scratch(worktree)
            for expected, mutate, detail in MUTATIONS:
                mutate_name = getattr(mutate, "__name__", repr(mutate))
                label = f"{expected} ({mutate_name})" if detail else expected
                try:
                    mutate(worktree)
                    code, output = run_verifier(worktree)
                    # The verifier prints "  FAIL  <name>" for a failing check and "  ok    <name>"
                    # for a passing one, so the name alone is not enough to tell which happened.
                    fired = f"FAIL  {expected}" in output and (
                        detail is None or detail in output
                    )
                    if code != 0 and fired:
                        print(f"  ok    {label}")
                        passed += 1
                    else:
                        print(f"  FAIL  {label}")
                        if code == 0:
                            failures.append(f"{label}: the verifier exited 0")
                        else:
                            failures.append(
                                f"{label}: the verifier failed, but not on this check"
                            )
                finally:
                    reset_scratch(worktree, saved)
    except Interrupted as error:
        interrupted = error

    print()
    if interrupted is not None:
        print(f"  {interrupted}")
        print("  scratch worktree removed; working tree was never modified")
        return 130
    if failures:
        for failure in failures:
            print(f"  {failure}")
        print(f"\n{passed}/{len(MUTATIONS)} mutations detected")
        return 1
    print(
        f"{passed}/{len(MUTATIONS)} mutations detected in a scratch worktree; working tree untouched"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
