#!/usr/bin/env python3
"""What the project is, in numbers, and the limits it has to keep.

This measures what can be measured **without a compiler**:

- the library's shape - code lines per file, and how much of it is hand-rolled;
- the interface discipline - what the module interface is allowed to include;
- the public API surface, and how much of it the tests exercise at source level;
- the macros the project defines;
- the third-party headers each build reached, read from the depfiles it left behind.

Every number is read from the tree when the script runs. `--acceptance` checks them against the
limits in `docs/cxx26-features-audit/acceptance.json`. A number without a limit is information.

Stdlib only. No compiler, no CMake, no network.
"""

from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from citations import library_files

REPO_ROOT = Path(__file__).resolve().parent.parent
AUDIT_DIR = REPO_ROOT / "docs" / "cxx26-features-audit"
ACCEPTANCE = AUDIT_DIR / "acceptance.json"


def strip_comments(text: str) -> str:
    """Remove the comments, keeping the code and the line structure.

    A block comment on a line of its own is a comment line. A block comment followed by code on
    the same line is *not* - the code counts. String and character literals are respected, so a
    `//` inside a literal is not a comment. The project uses no raw string literals.
    """
    out: list[str] = []
    in_block = False
    in_string = False
    in_char = False
    index = 0
    length = len(text)
    while index < length:
        char = text[index]
        following = text[index + 1] if index + 1 < length else ""
        if in_block:
            if char == "*" and following == "/":
                in_block = False
                index += 2
                # A space, so `/*x*/code` does not become `code` glued to what came before.
                out.append(" ")
                continue
            if char == "\n":
                out.append("\n")
            index += 1
            continue
        if not in_string and not in_char:
            if char == "/" and following == "*":
                in_block = True
                index += 2
                continue
            if char == "/" and following == "/":
                while index < length and text[index] != "\n":
                    index += 1
                continue
        if char == '"' and not in_char:
            in_string = not in_string
        elif char == "'" and not in_string:
            in_char = not in_char
        elif char == "\n":
            in_string = False
            in_char = False
        out.append(char)
        index += 1
    return "".join(out)


def code_lines(path: Path) -> int:
    """Lines of code: not blank, not a comment."""
    text = path.read_text(encoding="utf-8", errors="replace")
    return sum(1 for line in strip_comments(text).split("\n") if line.strip())


def module_interface() -> Path:
    return REPO_ROOT / "modules" / "logging" / "logging.cppm"


def module_interface_inputs() -> list[Path]:
    """The assembled logging interface and the standalone module interfaces."""
    return [
        REPO_ROOT / "include" / "cpp-core" / "logging" / "internal.hpp",
        REPO_ROOT / "modules" / "logging" / "format.hpp",
        module_interface(),
        REPO_ROOT / "modules" / "exec" / "exec.cppm",
        REPO_ROOT / "modules" / "threads" / "threads.cppm",
    ]


def is_test_path(relative: str) -> bool:
    return Path(relative).parts[:1] == ("tests",)


def is_consumer_test_path(relative: str) -> bool:
    return Path(relative).parts[:2] == ("tests", "consumer")


def unit_test_files() -> list[Path]:
    """The in-tree ut test sources under tests/ (excluding standalone outside consumer projects)."""
    return [
        path
        for path in library_files()
        if is_test_path(str(path.relative_to(REPO_ROOT)))
        and not is_consumer_test_path(str(path.relative_to(REPO_ROOT)))
    ]


EXPORTED_FUNCTION = re.compile(r"(?:\[\[nodiscard\]\] )?auto (\w+)\(")
NOT_A_FUNCTION = re.compile(
    r"(?:enum class \w+ : [\w ]+|class \w+|struct \w+) \{$|template <[^()]*$|\};?$"
)
# In a type: data, enum values and a consteval constructor, which has no name to look for.
NOT_A_MEMBER_FUNCTION = re.compile(
    r"  (?:[\w:*<> ]+ \w+(?: = \w+)?;|\w+ = \w+,|\})$|  (?:consteval \w+\(|template <[^()]*$)"
)


def exported_functions(text: str) -> list[str]:
    """The functions in the exported namespace of the module interface.

    clang-format puts each declaration at the start of a line and indents the rest of it.
    Only the forms in the patterns above are accepted. Every other line start, also in an
    exported type, is an error. Extend a pattern when another form is needed.
    """
    lines = [
        line for line in text.splitlines() if re.match(r"\s*(?:[^\s/]|/[^/])", line)
    ]
    exports = [n for n, line in enumerate(lines) if re.search(r"\bexport\b", line)]
    if len(exports) != 1 or not lines[exports[0]].startswith("export namespace "):
        raise SystemExit("the logging module needs exactly one exported namespace")
    names, in_type = set(), False
    for line in lines[exports[0] + 1 :]:
        if line[0].isspace():
            member = in_type and re.match(r"  \S", line)
            if member and not NOT_A_MEMBER_FUNCTION.match(line):
                raise SystemExit(
                    f"cannot tell whether a test calls this member: {line}"
                )
            continue
        in_type = line.startswith(("enum ", "class ", "struct "))
        if line.startswith("}  // namespace"):
            break
        if function := EXPORTED_FUNCTION.match(line):
            names.add(function[1])
        elif not NOT_A_FUNCTION.match(line):
            raise SystemExit(f"cannot tell whether this exports a function: {line}")
    else:
        raise SystemExit("the exported namespace of the logging module has no end")
    if not names:
        raise SystemExit("found no exported function in the logging module")
    return sorted(names)


def public_api() -> list[str]:
    """The functions the module interface exports."""
    return exported_functions(module_interface().read_text(encoding="utf-8"))


PROJECT_HEADER_SUFFIXES = frozenset({".h", ".hh", ".hpp", ".hxx", ".inl"})


def tracked_project_headers() -> frozenset[str]:
    """Include spellings for git-tracked headers under include/ or modules/logging/."""
    result = subprocess.run(
        ["git", "ls-files", "-z", "--", "include", "modules/logging"],
        cwd=REPO_ROOT,
        capture_output=True,
        text=True,
        check=True,
    )
    headers: set[str] = set()
    for rel in result.stdout.split("\0"):
        if not rel:
            continue
        path = Path(rel)
        if path.suffix not in PROJECT_HEADER_SUFFIXES:
            continue
        if not (REPO_ROOT / path).is_file():
            continue
        if path.parts[:1] == ("include",):
            headers.add(path.relative_to("include").as_posix())
        elif path.parts[:2] == ("modules", "logging"):
            headers.add(path.relative_to("modules/logging").as_posix())
    return frozenset(headers)


def is_project_header(
    name: str, *, tracked_headers: frozenset[str] | None = None
) -> bool:
    """True only when an include names an actual git-tracked project header."""
    if not name or Path(name).is_absolute() or ".." in Path(name).parts:
        return False
    allowed = tracked_project_headers() if tracked_headers is None else tracked_headers
    return name in allowed


def classify_interface_includes(includes: list[str]) -> tuple[list[str], list[str]]:
    """Split module-input includes into disallowed foreign headers and tracked project headers."""
    tracked = tracked_project_headers()
    foreign = [
        name
        for name in includes
        if not is_project_header(name, tracked_headers=tracked)
    ]
    project = [
        name for name in includes if is_project_header(name, tracked_headers=tracked)
    ]
    return foreign, project


def interface_discipline() -> dict:
    """What the assembled module interface is allowed to include, and what it actually includes."""
    inputs = module_interface_inputs()
    includes: list[str] = []
    for path in inputs:
        text = strip_comments(path.read_text(encoding="utf-8"))
        includes.extend(
            re.findall(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', text, re.MULTILINE)
        )
    standard, project = classify_interface_includes(includes)
    return {
        "checked_files": [str(path.relative_to(REPO_ROOT)) for path in inputs],
        "includes": includes,
        "standard_library_includes": standard,
        "project_includes": project,
    }


def _called_api(api: list[str], paths: list[Path]) -> list[str]:
    combined = "\n".join(path.read_text(encoding="utf-8") for path in paths)
    return sorted(
        name for name in api if re.search(rf"\b{re.escape(name)}\s*\(", combined)
    )


def tested_api(api: list[str]) -> dict:
    """Which of the public API the in-tree ut suite calls."""
    called = _called_api(api, unit_test_files())
    return {
        "called": called,
        "not_called": sorted(set(api) - set(called)),
    }


# The compiler's own record of what it included. A Ninja tree writes one depfile per
# translation unit; it is the ground truth for the include closure, and it is an artifact of a
# build that already happened - reading it does not build anything.
DEPFILE_GLOB = "*.ddi.d"
HEADER_TOKEN = re.compile(r"[^\s:\\]+\.(?:h|hpp|hxx|hh|ipp|tpp|inl)")


def build_trees(component: str) -> dict[Path, list[Path]]:
    """Assign each depfile to the nearest CMake build, even in a group of builds."""
    build = REPO_ROOT / "build"
    # Cache-less depfiles from the original logging builds belong to build/<name>.
    roots = {path for path in build.glob("*") if path.is_dir()}
    roots.update(cache.parent for cache in build.rglob("CMakeCache.txt"))
    trees: dict[Path, list[Path]] = {}
    for path in sorted(roots):
        cache = path / "CMakeCache.txt"
        text = cache.read_text(encoding="utf-8") if cache.is_file() else ""
        project = re.search(r"^CMAKE_PROJECT_NAME:[^=]+=(.*)$", text, re.MULTILINE)
        if project and project[1] != "cpp-core":
            continue
        selected = re.search(r"^CPP_CORE_COMPONENTS:[^=]+=(.*)$", text, re.MULTILINE)
        if (selected[1] if selected else "logging") == component:
            trees[path] = []
    for depfile in sorted(build.rglob(DEPFILE_GLOB)):
        owner = next((p for p in depfile.parents if p in roots), None)
        if owner is not None and owner in trees:
            trees[owner].append(depfile)
    return trees


def reached_headers(component: str) -> list[dict]:
    """The third-party headers the compiler opened, for each build of a component.

    Combined installations cannot provide independent counts, so the debug gate builds each
    component separately.
    """
    closures = []
    for tree, depfiles in build_trees(component).items():
        if not depfiles:
            continue
        headers: set[str] = set()
        for depfile in depfiles:
            text = depfile.read_text(encoding="utf-8", errors="replace")
            headers.update(
                token
                for token in HEADER_TOKEN.findall(text)
                if "vcpkg_installed" in token
            )
        closures.append(
            {
                "tree": tree.relative_to(REPO_ROOT / "build").as_posix(),
                "headers": len(headers),
            }
        )
    return closures


def macros() -> dict:
    """The macros the project defines, and the macro invocations it makes.

    The `CIB_*` macros the project uses are **not its own** - they come from Intel's `cib`
    package. The project defines no macros at all, which is the point of parts 6 and 15.
    """
    defined = []
    call_sites = 0
    for path in library_files():
        text = path.read_text(encoding="utf-8")
        defined.extend(re.findall(r"^\s*#\s*define\s+(\w+)", text, re.MULTILINE))
        call_sites += sum(
            len(re.findall(r"\bCIB_\w+", line))
            for line in text.split("\n")
            if not line.strip().startswith("//")
        )
    return {
        "defined_by_the_project": sorted(set(defined)),
        "cib_call_sites": call_sites,
    }


def measure() -> dict:
    # The in-tree suite counts as part of the library. The outside consumers do not.
    per_file = {}
    consumers = {}
    for path in library_files():
        relative = str(path.relative_to(REPO_ROOT))
        group = consumers if is_consumer_test_path(relative) else per_file
        group[relative] = code_lines(path)

    api = public_api()
    return {
        "library": {
            "per_file": per_file,
            "code_lines": sum(per_file.values()),
            "formatter_lines": per_file.get("modules/logging/format.hpp", 0),
            "interface_lines": per_file.get("modules/logging/logging.cppm", 0),
            "test_lines": sum(
                count for name, count in per_file.items() if is_test_path(name)
            ),
            "consumer_test_per_file": consumers,
        },
        "interface": interface_discipline(),
        "api": {"names": api, **tested_api(api)},
        "macros": macros(),
        "headers": {
            component: reached_headers(component) for component in ("logging", "exec")
        },
    }


def limited_metrics(current: dict) -> dict[str, int]:
    """The numbers acceptance.json can put a limit on."""
    return {
        "interface.standard_library_includes": len(
            current["interface"]["standard_library_includes"]
        ),
        "macros.defined_by_the_project": len(
            current["macros"]["defined_by_the_project"]
        ),
        "api.exported_functions_untested": len(current["api"]["not_called"]),
    }


def check_acceptance(current: dict) -> tuple[list[str], list[str], list[str]]:
    """Compare the tree with the limits: what is broken, what holds, what needs a build."""
    bar = json.loads(ACCEPTANCE.read_text(encoding="utf-8"))
    metrics = limited_metrics(current)
    violations, met = [], []
    for limit in bar["limits"]:
        name, maximum = limit["metric"], limit["maximum"]
        observed = metrics.get(name)
        if observed is None:
            violations.append(f"{name}: nothing measures this")
        elif observed > maximum:
            violations.append(f"{name}: {observed} is above the maximum of {maximum}")
        else:
            met.append(f"{name:<40} {observed}, at most {maximum}")
    return (
        violations,
        met,
        [f"{e['metric']:<40} {e['must']}" for e in bar["needs_a_build"]],
    )


def print_acceptance(current: dict) -> int:
    violations, met, needs_a_build = check_acceptance(current)
    print("THE ACCEPTANCE BAR - what the project must not lose")
    for violation in violations:
        print(f"  violation: {violation}")
    for entry in met:
        print(f"  holds: {entry}")
    for entry in needs_a_build:
        print(f"  needs a build: {entry}")
    return 1 if violations else 0


def print_header_counts(current: dict) -> int:
    """Print the third-party headers that each build reaches, for each component.

    A count is information and never fails. A component without depfiles was not measured,
    and that does fail: a CI build job has built both.
    """
    print("THE THIRD-PARTY HEADERS EACH BUILD REACHES - information, not a limit")
    missing = False
    for component, trees in current["headers"].items():
        if not trees:
            print(f"  {component}: not measured, no build depfiles")
            missing = True
        for tree in trees:
            print(f"  {component}: {tree['headers']} in {tree['tree']}")
    return 1 if missing else 0


def print_summary(current: dict) -> None:
    library, interface, api = current["library"], current["interface"], current["api"]
    lines = library["code_lines"]
    print("THE LIBRARY")
    print(
        f"  {len(library['per_file'])} in-tree files, {lines} lines of code"
        f" ({lines - library['test_lines']} non-test, {library['test_lines']} ut test;"
        f" + {len(library['consumer_test_per_file'])} consumer test file(s),"
        f" {sum(library['consumer_test_per_file'].values())} lines)"
    )
    print(
        f"  the module interface is {library['interface_lines']} lines;"
        f" the hand-rolled formatter is {library['formatter_lines']}"
        f" ({library['formatter_lines'] / lines:.0%} of the library)"
    )

    print("\nTHE INTERFACE DISCIPLINE")
    print(f"  checked inputs: {', '.join(interface['checked_files'])}")
    print(
        f"  standard-library includes: "
        f"{', '.join(interface['standard_library_includes']) or 'none'}"
    )
    print(f"  project includes: {', '.join(interface['project_includes']) or 'none'}")

    print("\nTHE PUBLIC API")
    print(f"  {len(api['names'])} exported functions")
    print(f"  not called by the test files: {', '.join(api['not_called']) or 'none'}")
    macros = current["macros"]
    print(
        f"  macros defined by the project: "
        f"{', '.join(macros['defined_by_the_project']) or 'none'}"
    )
    print(
        f"  macro invocations from Intel's `cib` package: {macros['cib_call_sites']}\n"
    )
    print_header_counts(current)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument(
        "--acceptance",
        action="store_true",
        help="exit non-zero if a limit in acceptance.json is broken",
    )
    mode.add_argument(
        "--header-counts",
        action="store_true",
        help="print the headers each build reaches; fail only if a component was not measured",
    )
    args = parser.parse_args(argv)

    current = measure()
    if args.acceptance:
        return print_acceptance(current)
    if args.header_counts:
        return print_header_counts(current)
    print_summary(current)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
