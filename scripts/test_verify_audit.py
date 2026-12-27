#!/usr/bin/env python3
"""A mutation test for the checker.

`verify_audit.py` is only worth trusting if it **fails when it should**. This script breaks one
thing at a time in the working tree - a count, a heading, a table, a fence, a link, a private
path, the registry, a vendored file - and asserts that the right check fires and that the tree is
restored afterwards.

It mutates the tree in place, because the privacy scan derives its identity tokens from this
repository's own git history and from the machine name, and a copy of the tree in a temporary
directory would have neither.

Stdlib only. No compiler, no CMake, no network.
"""

from __future__ import annotations

import fcntl
import os
import re
import signal
import subprocess
import sys
import tempfile
from collections.abc import Callable
from contextlib import contextmanager
from pathlib import Path
from typing import Any

sys.path.insert(0, str(Path(__file__).resolve().parent))

import measure

REPO_ROOT = Path(__file__).resolve().parent.parent
VERIFIER = REPO_ROOT / "scripts" / "verify_audit.py"

# The verifier is fast - about a second - but it reads the build artifacts, and a hang should
# fail the mutation that caused it rather than stall the whole suite.
VERIFIER_TIMEOUT = 60

PARKED = REPO_ROOT / "PARKED.md"
DECISIONS = REPO_ROOT / "docs" / "cxx26-features-audit" / "decisions.md"
OPEN_ITEMS = REPO_ROOT / "docs" / "cxx26-features-audit" / "open-items.md"
AUDIT_README = REPO_ROOT / "docs" / "cxx26-features-audit" / "README.md"
VENDORED = REPO_ROOT / "docs" / "cxx26-features-audit" / "upstream" / "fmt" / "base.h"
MEASUREMENTS = REPO_ROOT / "docs" / "cxx26-features-audit" / "measurements.json"
ACCEPTANCE = REPO_ROOT / "docs" / "cxx26-features-audit" / "acceptance.json"
CITATIONS = REPO_ROOT / "docs" / "cxx26-features-audit" / "citations.json"
INTERNAL_HPP = REPO_ROOT / "include" / "cpp-core" / "logging" / "internal.hpp"
FORMAT_HPP = REPO_ROOT / "modules" / "logging" / "format.hpp"
PROBE = REPO_ROOT / "scripts" / "_privacy_probe.tmp"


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


def mutate_counts() -> None:
    # The count is derived, not typed: a tree that claims a different number must fail against
    # the registry. The number it claims is the registry's own, so it can only be wrong by
    # being changed - and 85 is neither the current count nor a historical one.
    replace(PARKED, "**83 open items**", "**85 open items**")


def mutate_dangling_id() -> None:
    append(PARKED, "\nSee FMT-99 for the thing that does not exist.\n")


def mutate_decisions() -> None:
    text = DECISIONS.read_text(encoding="utf-8")
    for line in text.split("\n"):
        if line.startswith("### ENV-3"):
            DECISIONS.write_text(text.replace(line + "\n", "", 1), encoding="utf-8")
            return
    raise SystemExit("no ENV-3 heading in decisions.md")


def mutate_split_table() -> None:
    insert_after(OPEN_ITEMS, "| FMT-8 ", "\na paragraph in the middle of a table\n")


def mutate_fence() -> None:
    append(AUDIT_README, "\n```\n")


def mutate_link() -> None:
    replace(
        AUDIT_README,
        "[open-items.md](open-items.md)",
        "[open-items.md](open-items-missing.md)",
    )


def mutate_privacy() -> None:
    # The probe is assembled from parts so that this file does not itself contain a home path -
    # the privacy scan reads the working tree, this file included.
    home = "/" + "Users" + "/someone/file.txt"
    PROBE.write_text(f"a home path: {home}\n", encoding="utf-8")


def mutate_registry() -> None:
    replace(
        OPEN_ITEMS,
        "Does `FMT_STATIC_FORMAT` compile on both toolchains?",
        "Does `FMT_STATIC_FORMAT` really compile on both toolchains?",
    )


def mutate_parts() -> None:
    text = AUDIT_README.read_text(encoding="utf-8")
    for line in text.split("\n"):
        if line.startswith("| 17 |"):
            AUDIT_README.write_text(text.replace(line + "\n", "", 1), encoding="utf-8")
            return
    raise SystemExit("no part 17 row in the audit README")


def mutate_upstream() -> None:
    with VENDORED.open("a", encoding="utf-8") as handle:
        handle.write("\n// a byte that is not upstream's\n")


def mutate_contradiction() -> None:
    insert_after(
        OPEN_ITEMS,
        "| FMT-8 ",
        "| FMT-9 | Does the vcpkg `quill` port have an external-fmt feature? | a compile |",
    )


def mutate_measurements() -> None:
    # The baseline is a derived artifact. A number in it that no longer matches the tree is
    # exactly what the staleness check exists to catch.
    text = MEASUREMENTS.read_text(encoding="utf-8")
    match = re.search(r'"code_lines": (\d+),', text)
    if not match:
        raise SystemExit(f"no code_lines entry in {MEASUREMENTS.name}")
    current = int(match.group(1))
    replace(
        MEASUREMENTS,
        f'"code_lines": {current},',
        f'"code_lines": {current + 1},',
    )


def mutate_acceptance() -> None:
    # The bar is a standard, and a standard can be tightened. Pretending it demands zero
    # untested exported functions must fail against a tree that has four.
    replace(
        ACCEPTANCE,
        '"metric": "api.exported_functions_untested",\n'
        '      "kind": "ceiling",\n'
        '      "threshold": 4,',
        '"metric": "api.exported_functions_untested",\n'
        '      "kind": "ceiling",\n'
        '      "threshold": 0,',
    )


def mutate_citation_anchor() -> None:
    # The citation anchor is a derived artifact: a hash of what every cited line says. A
    # hash that no longer matches the source it describes is exactly what the check exists
    # to catch - and this is the same comparison a line of source moving under a citation
    # makes, with the source left alone.
    text = CITATIONS.read_text(encoding="utf-8")
    for line in text.split("\n"):
        if '"sha256:' in line:
            CITATIONS.write_text(
                text.replace(line, line.replace("sha256:", "sha256:0"), 1), "utf-8"
            )
            return
    raise SystemExit("no hash in citations.json")


def mutate_internal_header_include() -> None:
    # Replacing line 1 preserves the physical line count so read_coverage_share stays 1.0 and
    # the acceptance failure comes specifically from interface.standard_library_includes > 0.
    replace(
        INTERNAL_HPP,
        "// cpp-core: the interface between the logging module and its implementation.",
        "#include <vector>",
    )


def mutate_format_header_include() -> None:
    # Same in-place single-line replacement on the assembled module-private formatter.
    replace(
        FORMAT_HPP,
        "// cpp-core: the module-private formatting helpers of the logging module.",
        "#include <vector>",
    )


def check_measure_invariants() -> list[str]:
    """Pure logic checks for scripts/measure.py helpers without mutating the tree."""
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

    # A second SIGINT arriving mid-restore must be deferred until every saved file and probe
    # has been restored, then reported cleanly to the caller.
    with tempfile.TemporaryDirectory() as tmp:
        tmp_dir = Path(tmp)
        first = tmp_dir / "first.hpp"
        second = tmp_dir / "second.hpp"
        tmp_probe = tmp_dir / "probe.tmp"
        first.write_bytes(b"mutated-first\n")
        second.write_bytes(b"mutated-second\n")
        tmp_probe.write_bytes(b"probe\n")
        fired_signal = False

        def interrupting_writer(path: Path, content: bytes) -> None:
            nonlocal fired_signal
            write_atomically(path, content)
            if path == first and not fired_signal:
                fired_signal = True
                signal.raise_signal(signal.SIGINT)

        before_handler = signal.getsignal(signal.SIGINT)
        try:
            deferred = restore(
                {first: b"original-first\n", second: b"original-second\n"},
                probe=tmp_probe,
                writer=interrupting_writer,
            )
        except (Interrupted, KeyboardInterrupt):
            problems.append("restore() was aborted mid-loop by a second SIGINT")
        else:
            if deferred != signal.SIGINT:
                problems.append(
                    f"restore() did not record deferred SIGINT: {deferred!r}"
                )
            if (
                first.read_bytes() != b"original-first\n"
                or second.read_bytes() != b"original-second\n"
            ):
                problems.append("restore() left files unrestored after mid-loop SIGINT")
            if tmp_probe.exists():
                problems.append(
                    "restore() did not unlink probe file after mid-loop SIGINT"
                )
            if signal.getsignal(signal.SIGINT) != before_handler:
                problems.append("restore() did not restore previous SIGINT handler")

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

    return problems


MUTATIONS: list[tuple[str, Callable[[], None], str | None]] = [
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


def run_verifier() -> tuple[int, str]:
    # A bounded run. If the verifier hangs, the mutation fails loudly instead of the suite
    # hanging with it - and the tree is still restored, because the timeout unwinds here.
    try:
        result = subprocess.run(
            [sys.executable, str(VERIFIER)],
            cwd=REPO_ROOT,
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


def git_status() -> str:
    result = subprocess.run(
        ["git", "status", "--porcelain"],
        cwd=REPO_ROOT,
        capture_output=True,
        text=True,
        check=False,
    )
    return result.stdout.strip()


# The only files a mutation may touch. The restore writes these back byte for byte - it does NOT
# use `git checkout`, which would revert every uncommitted change in the tree, including the
# work being tested.
MUTABLE = [
    PARKED,
    DECISIONS,
    OPEN_ITEMS,
    AUDIT_README,
    VENDORED,
    MEASUREMENTS,
    ACCEPTANCE,
    CITATIONS,
    INTERNAL_HPP,
    FORMAT_HPP,
]


def snapshot() -> dict[Path, bytes | None]:
    return {path: path.read_bytes() if path.exists() else None for path in MUTABLE}


def write_atomically(path: Path, content: bytes) -> None:
    """Write a file so that an interruption can never leave it truncated.

    `path.write_bytes` opens with "wb", which truncates first and writes second. A signal
    arriving between the two leaves a zero-byte file - and that is exactly what happened here:
    the test was interrupted mid-restore and left `PARKED.md` empty. The file is written to a
    sibling temporary path and then moved into place with `os.replace`, which is atomic on
    POSIX: the target is either the old file or the new one, never a half-written one.
    """
    temporary = path.with_name(path.name + ".restore-tmp")
    try:
        with temporary.open("wb") as handle:
            handle.write(content)
            handle.flush()
            os.fsync(handle.fileno())
        os.replace(temporary, path)
    finally:
        temporary.unlink(missing_ok=True)


def restore(
    saved: dict[Path, bytes | None],
    *,
    probe: Path = PROBE,
    writer: Callable[[Path, bytes], None] = write_atomically,
) -> int | None:
    """Restore every mutable file while deferring SIGINT and SIGTERM until the loop finishes.

    Returns the first deferred signal number (if any) so the caller can stop cleanly once all
    files are back on disk.
    """
    deferred: int | None = None
    previous: list[tuple[int, Any]] = []

    def defer(signum: int, _frame: Any) -> None:
        nonlocal deferred
        if deferred is None:
            deferred = signum

    try:
        for signal_number in (signal.SIGTERM, signal.SIGINT):
            try:
                previous.append((signal_number, signal.signal(signal_number, defer)))
            except (ValueError, OSError):
                pass
        for path, content in saved.items():
            if content is None:
                path.unlink(missing_ok=True)
            else:
                writer(path, content)
        probe.unlink(missing_ok=True)
    finally:
        for signal_number, handler in previous:
            try:
                signal.signal(signal_number, handler)
            except (ValueError, OSError):
                pass
    return deferred


class Interrupted(BaseException):
    """Raised from the signal handler, so that the restore still runs."""


def install_signal_handlers() -> None:
    """Make SIGTERM and SIGINT unwind through the `finally`, so the tree is restored.

    By default a SIGTERM terminates the process immediately: no `finally`, no restore, and the
    mutation stays in the tree. That is how a tracked file was left empty once already.
    """

    def handler(signum, frame):
        raise Interrupted(f"interrupted by signal {signum}")

    for signal_number in (signal.SIGTERM, signal.SIGINT):
        try:
            signal.signal(signal_number, handler)
        except (ValueError, OSError):
            # Not the main thread, or the platform does not allow it. The atomic write still
            # protects the tree; only the promptness of the restore is lost.
            pass


def git_dir() -> Path:
    result = subprocess.run(
        ["git", "rev-parse", "--git-dir"],
        cwd=REPO_ROOT,
        capture_output=True,
        text=True,
        check=True,
    )
    raw = Path(result.stdout.strip())
    return raw if raw.is_absolute() else (REPO_ROOT / raw).resolve()


@contextmanager
def mutation_lock():
    """Serialize in-place tree mutations per worktree so concurrent audit runs cannot race."""
    lock_path = git_dir() / "audit-mutation.lock"
    lock_path.parent.mkdir(parents=True, exist_ok=True)
    with lock_path.open("a+", encoding="utf-8") as handle:
        fcntl.flock(handle.fileno(), fcntl.LOCK_EX)
        try:
            yield
        finally:
            fcntl.flock(handle.fileno(), fcntl.LOCK_UN)


def main() -> int:
    install_signal_handlers()
    try:
        with mutation_lock():
            return _run_suite()
    except Interrupted as error:
        print(f"\n  {error}")
        return 130


def _run_suite() -> int:
    print(f"{len(MUTATIONS)} mutations, each of which must make the verifier fail\n")

    passed = 0
    failures = []
    interrupted = None
    invariant_problems = check_measure_invariants()
    if invariant_problems:
        for problem in invariant_problems:
            print(f"  FAIL  measure invariants: {problem}")
            failures.append(f"measure invariants: {problem}")
    else:
        print("  ok    measure depfile-guard and fallback invariants")

    for expected, mutate, detail in MUTATIONS:
        mutate_name = getattr(mutate, "__name__", repr(mutate))
        label = f"{expected} ({mutate_name})" if detail else expected
        before = git_status()
        saved = snapshot()
        try:
            mutate()
            code, output = run_verifier()
            # The verifier prints "  FAIL  <name>" for a failing check and "  ok    <name>" for a
            # passing one, so the name alone is not enough to tell which happened.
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
        except Interrupted as error:
            # The tree is restored by the `finally` below; then the run stops, because the
            # interruption is not a failure of the checker.
            interrupted = error
            print(f"  interrupted during: {label}")
        finally:
            deferred_signal = restore(saved)
            if deferred_signal is not None and interrupted is None:
                interrupted = Interrupted(f"interrupted by signal {deferred_signal}")
        if git_status() != before:
            failures.append(f"{label}: the tree was not restored")
        if interrupted is not None:
            break

    print()
    if interrupted is not None:
        print(f"  {interrupted}")
        print("  the tree was restored before the run stopped")
        return 130
    if failures:
        for failure in failures:
            print(f"  {failure}")
        print(f"\n{passed}/{len(MUTATIONS)} mutations detected")
        return 1
    print(
        f"{passed}/{len(MUTATIONS)} mutations detected, and the tree was restored every time"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
