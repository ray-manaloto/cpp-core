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

import io
import json
import os
import secrets
import shlex
import shutil
import signal
import subprocess
import sys
import tempfile
from collections.abc import Callable, Generator
from contextlib import contextmanager, redirect_stderr, redirect_stdout
from pathlib import Path
from typing import Any
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parent))

import anchor_citations
import citations
import measure
from check_mise_lock import stop_group

REPO_ROOT = Path(__file__).resolve().parent.parent

# The verifier is fast - about a second - and a hang should fail the mutation that caused it
# rather than stall the whole suite.
VERIFIER_TIMEOUT = 60
# Signals are deferred during registration and removal, so Git must also be bounded.
GIT_TIMEOUT = 60

PARKED_REL = Path("PARKED.md")
DECISIONS_REL = Path("docs/cxx26-features-audit/decisions.md")
OPEN_ITEMS_REL = Path("docs/cxx26-features-audit/open-items.md")
AUDIT_README_REL = Path("docs/cxx26-features-audit/README.md")
VENDORED_REL = Path("docs/cxx26-features-audit/upstream/fmt/base.h")
ACCEPTANCE_REL = Path("docs/cxx26-features-audit/acceptance.json")
CITATIONS_REL = Path("docs/cxx26-features-audit/citations.json")
INTERNAL_HPP_REL = Path("include/cpp-core/logging/internal.hpp")
FORMAT_HPP_REL = Path("modules/logging/format.hpp")
MODULE_REL = Path("modules/logging/logging.cppm")
PROBE_REL = Path("scripts/_privacy_probe.tmp")
MODULE_PROBE_REL = Path("modules/exec/_audit_probe.cpp")

MUTABLE_RELS = (
    PARKED_REL,
    DECISIONS_REL,
    OPEN_ITEMS_REL,
    AUDIT_README_REL,
    VENDORED_REL,
    ACCEPTANCE_REL,
    CITATIONS_REL,
    INTERNAL_HPP_REL,
    FORMAT_HPP_REL,
    MODULE_REL,
    MODULE_PROBE_REL,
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


def mutate_unmeasured_limit(root: Path) -> None:
    # A limit nothing measures must fail. It would otherwise look like one that holds.
    replace(
        root / ACCEPTANCE_REL,
        '"metric": "macros.defined_by_the_project"',
        '"metric": "macros.defined"',
    )


def mutate_untested_function(root: Path) -> None:
    replace(
        root / MODULE_REL,
        "auto setup() -> void {",
        "auto untested_probe() -> void {}\nauto setup() -> void {",
    )


def mutate_project_macro(root: Path) -> None:
    (root / MODULE_PROBE_REL).write_text("#define AUDIT_PROBE 1\n", encoding="utf-8")


def mutate_citation_anchor(root: Path) -> None:
    # The citation anchor is a derived artifact: a hash of what every cited line says. A
    # hash that no longer matches the source it describes is exactly what the check exists
    # to catch - and this is the same comparison a line of source moving under a citation
    # makes, with the source left alone.
    citations = root / CITATIONS_REL
    text = citations.read_text(encoding="utf-8")
    # Keep a well-formed digest so this still tests drift, not baseline validation.
    start = text.index("sha256:") + len("sha256:")
    changed = "1" if text[start] == "0" else "0"
    citations.write_text(text[:start] + changed + text[start + 1 :], "utf-8")


def mutate_internal_header_include(root: Path) -> None:
    # Replacing line 1 moves no other line, so only the interface limit breaks.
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


def _interrupt(signum: int, _frame: Any) -> None:
    raise Interrupted(f"interrupted by signal {signum}")


@contextmanager
def _signal_handlers(handler: Callable[[int, Any], None]) -> Generator[None]:
    """Restore both handlers, including when installing the second one fails."""
    previous: dict[int, Any] = {}
    try:
        for signum in (signal.SIGTERM, signal.SIGINT):
            previous[signum] = signal.signal(signum, handler)
        yield
    finally:
        for signum, old_handler in previous.items():
            signal.signal(signum, old_handler)


@contextmanager
def defer_signals() -> Generator[list[int]]:
    """Remember the first interruption while Git owns a lifecycle operation."""
    deferred: list[int] = []

    def defer(signum: int, _frame: Any) -> None:
        if not deferred:
            deferred.append(signum)

    with _signal_handlers(defer):
        yield deferred


LOCAL_GIT_ENV_VARS = (
    "GIT_DIR",
    "GIT_WORK_TREE",
    "GIT_INDEX_FILE",
    "GIT_COMMON_DIR",
    "GIT_OBJECT_DIRECTORY",
    "GIT_ALTERNATE_OBJECT_DIRECTORIES",
    "GIT_IMPLICIT_WORK_TREE",
    "GIT_PREFIX",
    "GIT_SUPER_PREFIX",
    "GIT_GRAFT_FILE",
    "GIT_SHALLOW_FILE",
    "GIT_NO_REPLACE_OBJECTS",
    "GIT_REPLACE_REF_BASE",
    "GIT_QUARANTINE_PATH",
)


def _clean_git_env() -> dict[str, str]:
    """Strip repo-location overrides while preserving config-injection vars like GIT_CONFIG_COUNT."""
    env = os.environ.copy()
    for key in LOCAL_GIT_ENV_VARS:
        env.pop(key, None)
    return env


def _run_git(
    repo_root: Path,
    *args: str,
    env: dict[str, str],
    check: bool = True,
    stdin: bytes | None = None,
) -> subprocess.CompletedProcess[bytes]:
    """Run Git and keep its output in bytes, because a path can hold any byte but NUL."""
    with subprocess.Popen(
        ["git", "--literal-pathspecs", "-c", "core.hooksPath=/dev/null", *args],
        cwd=repo_root,
        env=env,
        # A terminal Ctrl-C reaches the suite, which defers it during add/remove.
        # Let Git finish its own registration changes before handling that signal.
        start_new_session=True,
        stdin=subprocess.DEVNULL if stdin is None else subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
    ) as process:
        try:
            stdout, stderr = process.communicate(stdin, timeout=GIT_TIMEOUT)
        except BaseException:
            # A checkout filter can outlive Git and continue writing into scratch.
            stop_group(process)
            raise
    result = subprocess.CompletedProcess(
        process.args, process.returncode, stdout, stderr
    )
    if check:
        try:
            result.check_returncode()
        except subprocess.CalledProcessError as error:
            error.add_note(_message(stderr))
            raise
    return result


def _message(stderr: bytes) -> str:
    return stderr.decode(errors="backslashreplace").strip()


def _paths(output: bytes) -> list[str]:
    """Split Git's NUL-separated paths. Python turns each one back into the same bytes."""
    return [os.fsdecode(path) for path in output.split(b"\0") if path]


def _git_worktree_paths(repo_root: Path, env: dict[str, str]) -> set[str]:
    result = _run_git(repo_root, "worktree", "list", "--porcelain", "-z", env=env)
    return {
        field.removeprefix("worktree ")
        for field in _paths(result.stdout)
        if field.startswith("worktree ")
    }


def _ensure_within_root(path: Path, root: Path) -> None:
    """Refuse to write or unlink when a destination's resolved parent escapes `root`."""
    resolved_root = root.resolve()
    resolved_parent = path.parent.resolve(strict=False)
    if not resolved_parent.is_relative_to(resolved_root):
        raise ValueError(
            f"refusing to touch path whose parent escapes scratch root: {path}"
        )


def _copy_entry(src: Path, dst: Path, *, source_root: Path, dest_root: Path) -> bool:
    """Mirror one file or safe in-repo symlink into `dest_root`. Returns False when skipped."""
    _ensure_within_root(dst, dest_root)
    dst.parent.mkdir(parents=True, exist_ok=True)
    _ensure_within_root(dst, dest_root)
    if dst.is_symlink() or dst.exists():
        if dst.is_dir() and not dst.is_symlink():
            shutil.rmtree(dst)
        else:
            dst.unlink()
    if src.is_symlink():
        raw_target = os.readlink(src)
        resolved_source_root = source_root.resolve()
        resolved_target = src.resolve(strict=False)
        stays_inside = not os.path.isabs(raw_target) and resolved_target.is_relative_to(
            resolved_source_root
        )
        if stays_inside:
            dst.symlink_to(raw_target)
            return True
        # Never recreate an absolute or escaping symlink inside the scratch worktree.
        if src.is_file():
            shutil.copy2(src.resolve(), dst)
            return True
        return False
    if src.is_file():
        shutil.copy2(src, dst)
        return True
    return False


def _remove_entry(path: Path, *, dest_root: Path) -> None:
    _ensure_within_root(path, dest_root)
    if path.is_symlink() or path.exists():
        if path.is_dir() and not path.is_symlink():
            shutil.rmtree(path)
        else:
            path.unlink()


def sync_working_tree(source: Path, dest: Path, env: dict[str, str]) -> None:
    """Mirror uncommitted edits from source into dest without writing anything in source."""
    # Copy the staged entries themselves: the working copy can differ or be gone. Both
    # checkouts share one object database, so the scratch index can name the same blobs.
    cached = _run_git(
        source,
        "diff",
        "--cached",
        "--raw",
        "--no-abbrev",
        "--no-renames",
        "-z",
        "HEAD",
        env=env,
    )
    fields = cached.stdout.split(b"\0")
    entries = b""
    for header, path in zip(fields[::2], fields[1::2], strict=False):
        # A deleted or unmerged path has mode 0 here, which removes its entry.
        _, mode, _, blob, _ = header.split(b" ")
        entries += b"%s %s\t%s\0" % (mode, blob, path)
    entries += _run_git(source, "ls-files", "--unmerged", "-z", env=env).stdout
    if entries:
        _run_git(dest, "update-index", "-z", "--index-info", env=env, stdin=entries)

    # Mirror all working-tree differences from HEAD (staged or unstaged).
    diff = _run_git(
        source, "diff", "--name-only", "--no-renames", "-z", "HEAD", env=env
    )
    for rel in _paths(diff.stdout):
        src = source / rel
        dst = dest / rel
        if src.is_symlink() or src.exists():
            _copy_entry(src, dst, source_root=source, dest_root=dest)
        else:
            _remove_entry(dst, dest_root=dest)

    # Mirror intent-to-add (`git add -N`) entries that `git diff --cached` omits so
    # `git ls-files` in dest matches source.
    source_tracked = set(_paths(_run_git(source, "ls-files", "-z", env=env).stdout))
    dest_tracked = set(_paths(_run_git(dest, "ls-files", "-z", env=env).stdout))
    for rel in sorted(source_tracked - dest_tracked):
        src = source / rel
        dst = dest / rel
        add = ("add", "-N", "-f", "--", rel)
        # For Git, a file behind a symlinked directory is not the entry's file.
        behind_link = any(
            (source / parent).is_symlink() for parent in Path(rel).parents[:-1]
        )
        if (
            not behind_link
            and (src.is_symlink() or src.exists())
            and _copy_entry(src, dst, source_root=source, dest_root=dest)
        ):
            _run_git(dest, *add, env=env)
            continue
        # `git add -N` needs a file. When it is gone, its parent can be a file or symlink
        # by now, so give Git the name in an empty directory instead of in dest.
        with tempfile.TemporaryDirectory(prefix="cpp-core-audit-add-") as empty:
            stand_in = Path(empty) / rel
            stand_in.parent.mkdir(parents=True, exist_ok=True)
            stand_in.touch()
            where = (f"--git-dir={dest / '.git'}", f"--work-tree={empty}")
            _run_git(Path(empty), *where, *add, env=env)

    # Mirror untracked non-ignored files (the privacy scan inspects these too). Skip `.audit`
    # (which may be a symlink to a shared directory) and any unreadable or vanishing file.
    untracked = _run_git(
        source, "ls-files", "-z", "--others", "--exclude-standard", env=env
    )
    for rel in _paths(untracked.stdout):
        if rel == ".audit" or rel.startswith(".audit/"):
            continue
        src = source / rel
        if src.is_symlink() or src.exists():
            try:
                _copy_entry(src, dest / rel, source_root=source, dest_root=dest)
            except OSError as exc:
                print(
                    f"  note  skipping unreadable untracked file {rel}: {exc}",
                    file=sys.stderr,
                )

    # Mirror optional local privacy patterns file (dereferenced into a real dest/.audit dir).
    patterns = source / ".audit" / "privacy-patterns.txt"
    if patterns.is_file():
        dest_audit = dest / ".audit"
        if dest_audit.is_symlink():
            dest_audit.unlink()
        dest_audit.mkdir(parents=True, exist_ok=True)
        dest_patterns = dest_audit / "privacy-patterns.txt"
        # A tracked symlink can already occupy the leaf after checkout.
        _copy_entry(
            patterns.resolve(), dest_patterns, source_root=source, dest_root=dest
        )


def _remove_scratch_worktree(
    repo_root: Path,
    worktree: Path | None,
    tmp_dir: Path | None,
    env: dict[str, str],
) -> None:
    # Git can remove a missing, locked registration with two --force flags.
    # Only address our exact path, never prune or edit shared Git metadata.
    args = ("worktree", "remove", "--force", "--force", str(worktree))
    problem = ""
    for _ in range(2):
        if worktree is not None:
            try:
                problem = _message(
                    _run_git(repo_root, *args, env=env, check=False).stderr
                )
            except subprocess.TimeoutExpired:
                # As for a nonzero exit, remove files and recheck the registration below.
                problem = f"git worktree remove timed out after {GIT_TIMEOUT} s"
                print(f"  note  {problem}, checking cleanup", file=sys.stderr)
        if tmp_dir is not None and tmp_dir.exists():
            shutil.rmtree(tmp_dir)
        if worktree is None:
            return
        try:
            if str(worktree) not in _git_worktree_paths(repo_root, env):
                return
            state = "is still registered"
        except subprocess.SubprocessError:
            state = "may still be registered"
    raise RuntimeError(
        f"the scratch worktree {worktree} {state} ({problem}). Remove it with:\n"
        + shlex.join(("git", "-C", str(repo_root), *args))
    )


@contextmanager
def scratch_worktree(repo_root: Path = REPO_ROOT) -> Generator[Path]:
    """Create a detached mirror with interruptible tests and protected setup and cleanup."""
    env = _clean_git_env()
    tmp_dir: Path | None = None
    worktree: Path | None = None
    exc_in_flight = False
    # Start deferring before acquiring resources. The inner handler is restored
    # before entering the outer finally, even when the test body raises.
    with defer_signals() as deferred:
        try:
            tmp_dir = Path(tempfile.mkdtemp(prefix="cpp-core-audit-test-")).resolve()
            worktree = tmp_dir / f"wt-{os.getpid()}-{secrets.token_hex(4)}"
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
            with _signal_handlers(_interrupt):
                if deferred:
                    raise Interrupted(f"interrupted by signal {deferred.pop()}")
                if result.returncode != 0:
                    raise RuntimeError(
                        f"git worktree add failed ({result.returncode}): {_message(result.stderr)}"
                    )
                sync_working_tree(repo_root, worktree, env)
                yield worktree
        except BaseException:
            exc_in_flight = True
            raise
        finally:
            _remove_scratch_worktree(repo_root, worktree, tmp_dir, env)
            if deferred and exc_in_flight:
                print(
                    f"  note  interrupted by signal {deferred[0]} during cleanup",
                    file=sys.stderr,
                )
    if deferred:
        raise Interrupted(f"interrupted by signal {deferred[0]}")


def _ensure_scratch_targets_contained(root: Path) -> None:
    """Ensure every mutation target, probe, and parent directory resolves strictly inside `root`."""
    resolved_root = root.resolve()
    for rel in (*MUTABLE_RELS, PROBE_REL):
        target = root / rel
        _ensure_within_root(target, resolved_root)
        if target.is_symlink():
            resolved = target.resolve(strict=False)
            if not resolved.is_relative_to(resolved_root):
                if target.is_file():
                    content = target.read_bytes()
                    target.unlink()
                    target.write_bytes(content)
                else:
                    raise ValueError(
                        f"refusing to mutate symlink escaping scratch root: {target}"
                    )
        elif target.exists() and not target.resolve().is_relative_to(resolved_root):
            raise ValueError(
                f"refusing to mutate target escaping scratch root: {target}"
            )


def snapshot_scratch(root: Path) -> dict[Path, bytes | None]:
    _ensure_scratch_targets_contained(root)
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


def _disposable_repo(root: Path) -> tuple[Path, dict[str, str]]:
    """Create an empty repository under `root` that no user or system Git config reaches."""
    repo = root / "repo"
    repo.mkdir()
    env = _clean_git_env()
    for cfg_var in ("GIT_CONFIG", "GIT_CONFIG_PARAMETERS", "GIT_CONFIG_COUNT"):
        env.pop(cfg_var, None)
    env["GIT_CONFIG_GLOBAL"] = os.devnull
    env["GIT_CONFIG_SYSTEM"] = os.devnull
    env["LC_ALL"] = "C"  # One check reads Git's message.
    _run_git(repo, "init", env=env)
    _run_git(repo, "config", "user.name", "Test User", env=env)
    _run_git(repo, "config", "user.email", "test@example.com", env=env)
    return repo, env


def _files(root: Path) -> dict[bytes, bytes]:
    """Every file below `root` by its name in bytes, without Git's own files."""
    top = os.fsencode(root)
    return {
        os.path.relpath(path, top): Path(os.fsdecode(path)).read_bytes()
        for directory, _, names in os.walk(top)
        for path in (os.path.join(directory, name) for name in names)
        if os.path.relpath(path, top).split(os.sep.encode())[0] != b".git"
    }


def check_scratch_matches_source() -> list[str]:
    """The scratch checkout has the caller's index and files, whatever their names are."""
    problems: list[str] = []
    names = [b"plain.txt", b"cr\r\nlf.txt", b"byte-\xff.txt"]
    with tempfile.TemporaryDirectory(prefix="cpp-core-names-") as tmp:
        repo, env = _disposable_repo(Path(tmp).resolve())

        def git(root: Path, *args: str | bytes) -> bytes:
            return subprocess.run(
                ["git", *args], cwd=root, env=env, check=True, capture_output=True
            ).stdout

        def write(prefix: bytes, name: bytes, content: str) -> bytes:
            path = repo / os.fsdecode(prefix + name)
            path.write_text(content, encoding="utf-8")
            return prefix + name

        try:
            write(b"probe-", names[-1], "")
        except OSError as exc:
            if sys.platform != "darwin":
                raise
            print(f"  note  this file system refuses the byte 0xff in a name: {exc}")
            names.pop()
        for name in names:
            write(b"edited-", name, "old\n")
            write(b"deleted-", name, "old\n")
            write(b"unstaged-", name, "old\n")
            write(b"untracked-by-index-", name, "old\n")
            write(b"conflict-", name, "old\n")
            write(b"parent-", name, "old\n")
            (repo / os.fsdecode(b"link-" + name)).symlink_to("real")
        (repo / "real").mkdir()
        write(b"real/", b"child", "behind the links\n")
        git(repo, "add", ".")
        git(repo, "commit", "--no-gpg-sign", "-m", "init")
        for change, branch in (("theirs\n", ("-b", "theirs")), ("ours\n", ("-",))):
            git(repo, "checkout", "-q", *branch)
            for name in names:
                write(b"conflict-", name, change)
            git(repo, "commit", "--no-gpg-sign", "-a", "-m", "change")
        _run_git(repo, "merge", "theirs", env=env, check=False)
        if b"UU conflict-" not in git(repo, "status", "-z"):
            problems.append("the fixture has no merge conflict")
        for name in names:
            write(b"edited-", name, "edited\n")
            git(repo, "rm", "-q", "--", b"deleted-" + name)
            (repo / os.fsdecode(b"unstaged-" + name)).unlink()
            git(repo, "rm", "-q", "--cached", "--", b"untracked-by-index-" + name)
            write(b"untracked-", name, "untracked\n")
            # The index and the working copy differ, or the working copy is gone.
            git(repo, "add", "--", write(b"staged-", name, "staged\n"))
            write(b"staged-", name, "then edited\n")
            for option, prefix in (("-f", b"staged-gone-"), ("-N", b"intent-gone-")):
                git(repo, "add", option, "--", write(prefix, name, "gone\n"))
                (repo / os.fsdecode(prefix + name)).unlink()
            # The entry's directory is a file or a symlink again.
            for prefix in (b"parent-", b"link-"):
                parent = repo / os.fsdecode(prefix + name)
                git(repo, "rm", "-q", "--", parent.name)
                parent.mkdir()
                (parent / "child").touch()
                git(repo, "add", "-N", "--", f"{parent.name}/child")
                shutil.rmtree(parent)
            write(b"parent-", name, "a file again\n")
            parent.symlink_to("real")
        listings = (("ls-files", "-z", "--stage"), ("status", "-z", "--no-renames"))
        before = [git(repo, *args) for args in listings], _files(repo)
        try:
            # The caller's Git config must not reach the scratch checkout either.
            with (
                patch.dict(os.environ, env, clear=True),
                scratch_worktree(repo) as scratch,
            ):
                for args, wanted in zip(listings, before[0], strict=True):
                    found = git(scratch, *args)
                    if found != wanted:
                        differ = set(found.split(b"\0")) ^ set(wanted.split(b"\0"))
                        problems.append(
                            f"scratch differs in git {args[0]}: {sorted(differ)}"
                        )
                found_files = _files(scratch)
                if found_files != before[1]:
                    differ = set(found_files.items()) ^ set(before[1].items())
                    problems.append(f"scratch differs in its files: {sorted(differ)}")
        except (OSError, ValueError, subprocess.SubprocessError) as exc:
            problems.append(f"scratch_worktree() failed on these names: {exc!r}")
        if ([git(repo, *args) for args in listings], _files(repo)) != before:
            problems.append("scratch_worktree() changed the source")

        # Git's own message has to survive a failure, also with such a name in it.
        missing = os.fsdecode(b"missing-" + names[-1])
        try:
            _run_git(repo, "add", "--", missing, env=env)
        except (ValueError, subprocess.CalledProcessError) as exc:
            if "did not match any files" not in "".join(getattr(exc, "__notes__", ())):
                problems.append(f"a failed git command hides its message: {exc!r}")
    return problems


def check_repeated_cleanup_timeouts() -> list[str]:
    """Two removals that time out leave one registration, and the error says how to remove it."""
    problems: list[str] = []
    # The space checks that the printed command is quoted.
    with tempfile.TemporaryDirectory(prefix="cpp-core cleanup-") as tmp:
        tmp_root = Path(tmp).resolve()
        repo, env = _disposable_repo(tmp_root)
        _run_git(repo, "commit", "--allow-empty", "--no-gpg-sign", "-m", "x", env=env)
        for name in ("unrelated", "unrelated-missing"):
            path = str(tmp_root / name)
            _run_git(repo, "worktree", "add", "--detach", path, "HEAD", env=env)
        shutil.rmtree(tmp_root / "unrelated-missing")
        unrelated = _git_worktree_paths(repo, env)
        real_git = _run_git

        for stalled in ("remove", "list"):
            scratch_dir = tmp_root / f"scratch-{stalled}"
            scratch = scratch_dir / "wt"
            # Git keeps the lock of an add that was killed.
            real_git(
                repo, "worktree", "add", "--lock", "--detach", str(scratch), env=env
            )
            calls: list[tuple[str, ...]] = []

            def stall(
                repo_root: Path,
                *args: str,
                calls: list[tuple[str, ...]] = calls,
                stalled: str = stalled,
                **kwargs: Any,
            ) -> Any:
                calls.append(args)
                if args[1] in ("remove", stalled):
                    raise subprocess.TimeoutExpired(args, GIT_TIMEOUT)
                return real_git(repo_root, *args, **kwargs)

            message = ""
            with (
                redirect_stderr(io.StringIO()),
                patch.object(sys.modules[__name__], "_run_git", side_effect=stall),
            ):
                try:
                    _remove_scratch_worktree(repo, scratch, scratch_dir, env)
                except (RuntimeError, subprocess.SubprocessError) as exc:
                    message = str(exc)
            if [args[1] for args in calls].count("remove") != 2:
                problems.append(f"expected two removals, got {calls}")
            if any(args[:2] == ("worktree", "prune") for args in calls):
                problems.append("cleanup pruned every missing worktree")
            if scratch_dir.exists():
                problems.append("cleanup left the scratch directory")
            if _git_worktree_paths(repo, env) != unrelated | {str(scratch)}:
                problems.append("a failed cleanup changed an unrelated registration")
            command = message.rpartition("\n")[2].strip()
            if str(scratch) not in message or not command.startswith("git -C "):
                problems.append(f"no path and command after two timeouts: {message!r}")
                real_git(repo, "worktree", "remove", "-f", "-f", str(scratch), env=env)
                continue
            subprocess.run(
                shlex.split(command), cwd=tmp_root, env=env, check=True, timeout=60
            )
            if _git_worktree_paths(repo, env) != unrelated:
                problems.append("the printed command did not remove exactly that path")
    return problems


def check_citation_writes() -> list[str]:
    """Only a complete, reviewed set of citations may replace the baseline."""
    problems: list[str] = []
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        source = root / "sample.cpp"
        baseline = root / "citations.json"
        claims = [citations.Citation("sample.md", 7, source.name, 1, 2)]
        with (
            patch.object(anchor_citations, "REPO_ROOT", root),
            patch.object(anchor_citations, "BASELINE", baseline),
            patch.object(citations, "all_citations", return_value=claims),
            redirect_stdout(io.StringIO()) as output,
            redirect_stderr(output),
        ):
            source.write_text("int first;\nint second;\n", encoding="utf-8")
            if anchor_citations.main(["--write"]) or anchor_citations.main(["--write"]):
                return ["could not create or refresh an unchanged baseline"]
            before = baseline.read_bytes()
            incomplete = json.loads(before)
            del incomplete["files"][source.name]["2"]
            incomplete["line_count"] = 1
            for args in (["--write"], ["--write", "--accept-drift"]):
                for label, damaged in (
                    ("invalid JSON", b"{"),
                    ("invalid encoding", b"\xff"),
                    ("missing fields", b'{"schema": 3}'),
                    ("missing hash", json.dumps(incomplete).encode()),
                    ("invalid hash", before.replace(b"sha256:", b"sha256:0", 1)),
                ):
                    baseline.write_bytes(damaged)
                    output.seek(0)
                    output.truncate()
                    if (
                        not anchor_citations.main(args)
                        or baseline.read_bytes() != damaged
                        or "citations.json" not in output.getvalue()
                    ):
                        problems.append(f"{args} did not protect {label}")
                baseline.write_bytes(before)
                source.write_text("int first;\n", encoding="utf-8")
                output.seek(0)
                output.truncate()
                if (
                    not anchor_citations.main(args)
                    or baseline.read_bytes() != before
                    or "sample.md:7" not in output.getvalue()
                    or "sample.cpp:2" not in output.getvalue()
                ):
                    problems.append(f"{args} lost the missing line or its location")
                source.write_text("int first;\nint second;\n", encoding="utf-8")
            baseline.write_bytes(before)
            output.seek(0)
            output.truncate()
            source.write_text("int added;\nint first;\nint second;\n", encoding="utf-8")
            if (
                not anchor_citations.main(["--write"])
                or baseline.read_bytes() != before
            ):
                return ["--write accepted drift or changed the baseline"]
            for detail in ("sample.cpp:1", "sample.cpp:2", "--accept-drift"):
                if detail not in output.getvalue():
                    return [f"missing {detail} in the drift report"]
            if anchor_citations.main(["--write", "--accept-drift"]):
                return ["could not explicitly accept drift"]
            if anchor_citations.main(["--check"]):
                return ["accepted baseline does not match the new source"]
            claims[:] = [citations.Citation("sample.md", 7, source.name, 2, 3)]
            if anchor_citations.main(["--write"]) or anchor_citations.main(["--check"]):
                problems.append("could not correct a range")
            claims.clear()
            if anchor_citations.main(["--write"]) or anchor_citations.main(["--check"]):
                problems.append("could not remove a citation")
    return problems


def check_measure_invariants() -> list[str]:
    """Pure logic checks for scripts/measure.py and scratch-worktree isolation."""
    problems: list[str] = []

    # The cache controls measurement, including legacy trees and mixed builds.
    with (
        tempfile.TemporaryDirectory() as tmp,
        patch.object(measure, "REPO_ROOT", Path(tmp)),
    ):
        for name, components, count in (
            ("old", "", 2),
            ("second", "logging", 2),
            ("alpha", "exec", 3),
            ("group/beta", "exec", 4),
            ("group/combined", "logging;exec", 5),
            ("second/also-exec", "exec", 6),
            ("group/combined/consumer", "logging", 7),
        ):
            tree = Path(tmp) / "build" / name
            tree.mkdir(parents=True)
            if components:
                (tree / "CMakeCache.txt").write_text(
                    f"CPP_CORE_COMPONENTS:STRING={components}\n"
                    + (
                        "CMAKE_PROJECT_NAME:STATIC=client\n"
                        if tree.name == "consumer"
                        else ""
                    )
                )
            (tree / "unit.ddi.d").write_text(
                " ".join(
                    # lib/0.h and lib/0.hpp are two headers.
                    f"vcpkg_installed/t/include/lib/{i // 2}{'.hpp' if i % 2 else '.h'}"
                    for i in range(count)
                )
            )
        for component, counts in (("logging", [2, 2]), ("exec", [3, 4, 6])):
            trees = measure.reached_headers(component)
            if [t["headers"] for t in trees] != counts:
                problems.append(f"incorrect {component} header counts: {trees}")

    # A compiler job prints both counts and accepts any size. It fails if a component
    # was not measured.
    huge = [
        {"tree": "gcc16-address-debug", "headers": 3},
        {"tree": "gcc16-exec-debug", "headers": 100_000},
    ]
    small = [{"tree": "gcc16-debug", "headers": 1}]
    for logging, execution, expected, line in (
        (small, huge, 0, "exec: 100000 in gcc16-exec-debug"),
        (huge, small, 0, "logging: 100000 in gcc16-exec-debug"),
        ([], huge, 1, "logging: not measured"),
        (small, [], 1, "exec: not measured"),
    ):
        shown = io.StringIO()
        current = {"headers": {"logging": logging, "exec": execution}}
        with (
            patch.object(measure, "measure", return_value=current),
            redirect_stdout(shown),
        ):
            code = measure.main(["--header-counts"])
        if code != expected or line not in shown.getvalue():
            problems.append(f"wrong header count report: {code}, {shown.getvalue()!r}")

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

    # Each exported function is found. A line that could hide one is an error.
    start, end = "export namespace a {\n", "}  // namespace a\n"
    known = (
        "// auto comment() -> void {}\nenum class level : int {\n  low = 0,\n};\n"
        "template <typename T>\nclass type {\n public:\n  template <int N>\n  consteval type(int (&)[N])\n      : i(N) {\n    call(N);\n  }\n\n  int i;\n};\n"
        "auto plain(int i = (1),\n           int j = 2) -> void {\n  call(i);\n}\n"
        "[[nodiscard]] auto marked() -> int;\n"
    )
    found = measure.exported_functions(
        start + known + end + "auto after() -> void {}\n"
    )
    if found != ["marked", "plain"]:
        problems.append(f"exported functions: {found}")
    for text in (
        "",
        start + end,
        start + known,
        start + known + end + "export void second();\n",
        *(
            start + known + line + "\n" + end
            for line in (
                "constexpr auto probe() -> int { return 1; }",
                "void probe();",
                '[[deprecated("text")]] auto probe() -> void {}',
                "decltype(call(1)) probe();",
                "template <typename T> void probe(T) {}",
                "inline constexpr auto probe = [](int i) { return i; };",
                "struct type probe();",
                "namespace inner {",
                "/* text */ void probe();",
                "PROBE(name)",
                "using detail::probe;",
                "class other {\n public:\n  auto probe() const -> int { return 1; }\n};",
                "struct other {\n  friend void probe(other);\n};",
                "struct other {\n  static auto probe() -> int;\n};",
                "struct other {\n  struct inner {\n    auto probe() -> int;\n  };\n};",
                "struct other {\n  struct inner {  // text\n    auto probe() -> int;\n  };\n};",
                "struct other {\n  using detail::base::probe;\n};",
                "struct other {\n  consteval auto probe() -> int { return 1; }\n};",
                "struct other : detail::base {\n};",
            )
        ),
    ):
        try:
            found = measure.exported_functions(text)
        except SystemExit:
            continue
        problems.append(f"no error for a module interface with {text[-60:]!r}: {found}")

    # Standalone consumer tests must stay out of library.per_file.
    library = measure.measure()["library"]
    consumer = "tests/consumer/installed_logging.cpp"
    if consumer in library["per_file"]:
        problems.append("consumer test leaked into library.per_file")
    if consumer not in library["consumer_test_per_file"]:
        problems.append("consumer test missing from library.consumer_test_per_file")

    # Verify scratch_worktree() mirrors uncommitted edits (including partial renames,
    # force-added ignored files, intent-to-add files, absolute external symlinks, and a symlinked
    # .audit directory), preserves GIT_CONFIG_COUNT, never mutates source files or mtimes, and
    # removes only its own detached worktree without swallowing real Interrupted signals.
    class _SimulatedAbort(Exception):
        pass

    with tempfile.TemporaryDirectory(prefix="cpp-core-wt-check-") as tmp:
        tmp_root = Path(tmp).resolve()
        source_repo, env = _disposable_repo(tmp_root)
        (source_repo / ".gitignore").write_text(
            "ignored.tmp\n.audit/\nbuild/*\n!build/unignored.txt\n", encoding="utf-8"
        )
        tracked = source_repo / "tracked.hpp"
        tracked.write_text("// original\n", encoding="utf-8")
        renamed_old = source_repo / "old_name.md"
        renamed_old.write_text("rename target content\n", encoding="utf-8")
        _run_git(
            source_repo, "add", ".gitignore", "tracked.hpp", "old_name.md", env=env
        )
        _run_git(source_repo, "commit", "--no-gpg-sign", "-m", "init", env=env)
        # Register an unrelated worktree whose directory goes missing; teardown must NOT prune it.
        foreign_wt = tmp_root / "foreign-missing-wt"
        _run_git(
            source_repo, "worktree", "add", "--detach", str(foreign_wt), "HEAD", env=env
        )
        shutil.rmtree(foreign_wt)
        # Uncommitted edit, partial rename, force-added ignore, intent-to-add (`git add -N`),
        # absolute external file symlink, and a symlinked `.audit` directory.
        tracked.write_text("// dirty uncommitted edit\n", encoding="utf-8")
        renamed_new = source_repo / "new_name.md"
        renamed_old.rename(renamed_new)
        _run_git(source_repo, "add", "new_name.md", env=env)
        ignored_forced = source_repo / "ignored.tmp"
        ignored_forced.write_text("forced\n", encoding="utf-8")
        _run_git(source_repo, "add", "-f", "ignored.tmp", env=env)
        intent_file = source_repo / "intent.hpp"
        intent_file.write_text("// intent-to-add\n", encoding="utf-8")
        _run_git(source_repo, "add", "-N", "intent.hpp", env=env)
        external_file = tmp_root / "outside-secret.txt"
        external_file.write_text("do-not-mutate\n", encoding="utf-8")
        (source_repo / "abs_link.txt").symlink_to(external_file)
        shared_audit_dir = tmp_root / "shared-audit"
        shared_audit_dir.mkdir()
        (shared_audit_dir / "privacy-patterns.txt").write_text(
            "synthetic-token\n", encoding="utf-8"
        )
        (source_repo / ".audit").symlink_to(shared_audit_dir)
        build_dir = source_repo / "build"
        build_dir.mkdir()
        (build_dir / "ignored.o").write_text("ignored\n", encoding="utf-8")
        (build_dir / "unignored.txt").write_text(
            "unignored-build-file\n", encoding="utf-8"
        )
        before_mtime = tracked.stat().st_mtime_ns
        before_worktrees = _git_worktree_paths(source_repo, env)

        seen_scratch: Path | None = None
        cleanup_stderr = io.StringIO()
        real_remove = _remove_scratch_worktree

        def _remove_with_signal(
            repo_root: Path,
            wt: Path | None,
            tmp_dir: Path | None,
            git_env: dict[str, str],
        ) -> None:
            signal.raise_signal(signal.SIGINT)
            real_remove(repo_root, wt, tmp_dir, git_env)

        try:
            with (
                redirect_stderr(cleanup_stderr),
                patch.object(
                    sys.modules[__name__],
                    "_remove_scratch_worktree",
                    side_effect=_remove_with_signal,
                ),
                scratch_worktree(source_repo) as scratch,
            ):
                seen_scratch = scratch
                if (scratch / "tracked.hpp").read_text(
                    encoding="utf-8"
                ) != "// dirty uncommitted edit\n":
                    problems.append(
                        "scratch_worktree() did not mirror uncommitted edit"
                    )
                if (scratch / "old_name.md").exists():
                    problems.append(
                        "scratch_worktree() retained old path after partial rename"
                    )
                if not (scratch / "new_name.md").exists():
                    problems.append(
                        "scratch_worktree() missed new path after partial rename"
                    )
                ls_files = _paths(_run_git(scratch, "ls-files", "-z", env=env).stdout)
                if "ignored.tmp" not in ls_files:
                    problems.append(
                        "scratch_worktree() did not mirror force-added ignored file"
                    )
                if "intent.hpp" not in ls_files:
                    problems.append(
                        "scratch_worktree() did not mirror intent-to-add (git add -N) file"
                    )
                if (scratch / "build" / "ignored.o").exists():
                    problems.append("scratch_worktree() copied gitignored build/ file")
                unignored_build = scratch / "build" / "unignored.txt"
                if (
                    not unignored_build.is_file()
                    or unignored_build.read_text(encoding="utf-8")
                    != "unignored-build-file\n"
                ):
                    problems.append(
                        "scratch_worktree() skipped untracked non-ignored build/ file"
                    )
                abs_copy = scratch / "abs_link.txt"
                if abs_copy.is_symlink() or not abs_copy.is_file():
                    problems.append(
                        "scratch_worktree() recreated an absolute symlink instead of dereferencing it"
                    )
                abs_copy.write_text("mutated-in-scratch\n", encoding="utf-8")
                parked_link = scratch / PARKED_REL
                parked_link.symlink_to(external_file)
                _ensure_scratch_targets_contained(scratch)
                if parked_link.is_symlink() or not parked_link.is_file():
                    problems.append(
                        "_ensure_scratch_targets_contained() failed to dereference escaping PARKED.md symlink"
                    )
                parked_link.write_text("mutated-parked\n", encoding="utf-8")
                mirrored_audit = scratch / ".audit"
                mirrored_patterns = mirrored_audit / "privacy-patterns.txt"
                if (
                    mirrored_audit.is_symlink()
                    or not mirrored_patterns.is_file()
                    or mirrored_patterns.read_text(encoding="utf-8")
                    != "synthetic-token\n"
                ):
                    problems.append(
                        "scratch_worktree() did not isolate symlinked .audit/privacy-patterns.txt"
                    )
                # Checkout can also supply a symlink at the leaf. Resync must
                # replace it without copying through it to the original file.
                mirrored_patterns.unlink()
                mirrored_patterns.symlink_to(external_file)
                sync_working_tree(source_repo, scratch, env)
                if (
                    mirrored_patterns.is_symlink()
                    or mirrored_patterns.read_text(encoding="utf-8")
                    != "synthetic-token\n"
                ):
                    problems.append("scratch mirror followed the privacy-pattern link")
                (scratch / "tracked.hpp").write_text(
                    "#include <vector>\n", encoding="utf-8"
                )
                raise _SimulatedAbort("simulated abort")
        except _SimulatedAbort:
            pass

        if f"interrupted by signal {signal.SIGINT}" not in cleanup_stderr.getvalue():
            problems.append(
                "scratch_worktree() silently dropped deferred signal during cleanup while exception was in flight"
            )

        if external_file.read_text(encoding="utf-8") != "do-not-mutate\n":
            problems.append("scratch_worktree() mutated external symlink target")
        if tracked.read_text(encoding="utf-8") != "// dirty uncommitted edit\n":
            problems.append("scratch_worktree() modified source repo file")
        if tracked.stat().st_mtime_ns != before_mtime:
            problems.append("scratch_worktree() altered source repo mtime")
        if seen_scratch is None or seen_scratch.exists():
            problems.append("scratch_worktree() leaked directory after abort")
        after_worktrees = _git_worktree_paths(source_repo, env)
        if after_worktrees != before_worktrees:
            problems.append(
                f"scratch_worktree() altered worktree registrations: {after_worktrees!r} != {before_worktrees!r}"
            )
        # A missing locked registration must be removed without pruning its neighbor.
        locked_wt = tmp_root / "locked-scratch-wt"
        _run_git(
            source_repo, "worktree", "add", "--detach", str(locked_wt), "HEAD", env=env
        )
        _run_git(source_repo, "worktree", "lock", str(locked_wt), env=env)
        shutil.rmtree(locked_wt)
        real_git = _run_git
        timed_out = False

        def _stall_first_remove(
            repo: Path, *args: str, **kwargs: Any
        ) -> subprocess.CompletedProcess[bytes]:
            nonlocal timed_out
            if args[:2] == ("worktree", "remove") and not timed_out:
                timed_out = True
                raise subprocess.TimeoutExpired(args, GIT_TIMEOUT)
            return real_git(repo, *args, **kwargs)

        with (
            redirect_stderr(cleanup_stderr),
            patch.object(
                sys.modules[__name__], "_run_git", side_effect=_stall_first_remove
            ),
        ):
            _remove_scratch_worktree(source_repo, locked_wt, None, env)
        if not timed_out:
            problems.append("did not exercise the worktree removal timeout")
        if _git_worktree_paths(source_repo, env) != before_worktrees:
            problems.append(
                "_remove_scratch_worktree() failed targeted cleanup of locked missing worktree or pruned foreign worktree"
            )

    # Verify _clean_git_env() strips repository-location overrides while preserving GIT_CONFIG_COUNT.
    old_git_dir = os.environ.get("GIT_DIR")
    old_cfg_count = os.environ.get("GIT_CONFIG_COUNT")
    try:
        os.environ["GIT_DIR"] = "/tmp/fake-git-dir"
        os.environ["GIT_CONFIG_COUNT"] = "1"
        cleaned_env = _clean_git_env()
        if "GIT_DIR" in cleaned_env:
            problems.append("_clean_git_env() did not strip GIT_DIR")
        if cleaned_env.get("GIT_CONFIG_COUNT") != "1":
            problems.append("_clean_git_env() stripped GIT_CONFIG_COUNT")
    finally:
        if old_git_dir is None:
            os.environ.pop("GIT_DIR", None)
        else:
            os.environ["GIT_DIR"] = old_git_dir
        if old_cfg_count is None:
            os.environ.pop("GIT_CONFIG_COUNT", None)
        else:
            os.environ["GIT_CONFIG_COUNT"] = old_cfg_count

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
    (
        "the acceptance bar holds",
        mutate_unmeasured_limit,
        "macros.defined: nothing measures this",
    ),
    (
        "the acceptance bar holds",
        mutate_untested_function,
        "api.exported_functions_untested: 1 is above the maximum of 0",
    ),
    (
        "the acceptance bar holds",
        mutate_project_macro,
        "macros.defined_by_the_project: 1 is above the maximum of 0",
    ),
    (
        "the acceptance bar holds",
        mutate_internal_header_include,
        "interface.standard_library_includes: 1 is above the maximum of 0",
    ),
    (
        "the acceptance bar holds",
        mutate_format_header_include,
        "interface.standard_library_includes: 1 is above the maximum of 0",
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


INVARIANTS = (
    ("citation writes preserve the baseline on errors or drift", check_citation_writes),
    ("measurements and scratch worktree isolation", check_measure_invariants),
    (
        "the scratch checkout matches the source index and files",
        check_scratch_matches_source,
    ),
    (
        "repeated cleanup timeouts preserve unrelated worktrees",
        check_repeated_cleanup_timeouts,
    ),
)


def main() -> int:
    for signum in (signal.SIGTERM, signal.SIGINT):
        signal.signal(signum, _interrupt)
    print(f"{len(INVARIANTS)} invariants\n")

    passed = 0
    failures: list[str] = []
    interrupted: Interrupted | None = None

    try:
        for name, check in INVARIANTS:
            problems = check()
            if problems:
                print(f"  FAIL  {name}")
                failures.extend(f"{name}: {problem}" for problem in problems)
            else:
                print(f"  ok    {name}")

        print(
            f"\n{len(MUTATIONS)} mutations, each of which must make the verifier fail\n"
        )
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
