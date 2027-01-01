"""Run one CI workflow, or the complete serial developer task."""

import argparse
import json
import os
import platform
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
import tomllib
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from typing import NamedTuple

ROOT = Path(__file__).resolve().parents[2]
FORK = "packslip:github.com/ray-manaloto/toolchains/clang-p2996"
MATRIX = "mise/ci/debug-presets.pkl"
# tests/exec/address.hpp. A second process has to wake a reader parked in the kernel.
SHARED_WAITS = (
    "a paused publisher cannot silence the next process",
    "a dead publisher cannot silence the next process",
)


def output(*args: str | Path) -> str:
    return subprocess.check_output(args, text=True).strip()


def installed(tool: str) -> Path:
    prefix = output("mise", "where", tool)
    if not prefix or not Path(prefix).is_dir():
        raise ValueError(f"missing mise installation for {tool}")
    return Path(prefix)


class Compiler(NamedTuple):
    c: Path
    cxx: Path
    vendor: str
    version: str


def executable(name: str | Path) -> Path:
    found = shutil.which(str(name))
    if not found:
        raise ValueError(f"missing executable {name}")
    return Path(found).absolute()


def gcc() -> Compiler:
    c, cxx = executable("gcc-16"), executable("g++-16")
    version = output(cxx, "-dumpfullversion")
    if not version.startswith("16.") or output(c, "-dumpfullversion") != version:
        raise ValueError("expected matching GCC 16 drivers")
    return Compiler(c, cxx, "GNU", version)


def fork() -> Compiler:
    prefix = installed(FORK)
    rows = json.loads(output("mise", "ls", "--current", "--json", FORK))
    if len(rows) != 1:
        raise ValueError("expected one effective clang-p2996 pin")
    row = rows[0]
    pin = row["requested_version"]
    if not (
        row["active"]
        and row["installed"]
        and row["version"] == pin
        and prefix.samefile(row["install_path"])
    ):
        raise ValueError(f"expected the exact installed clang-p2996 pin {pin}")
    # The archive name contains the fork revision. The package build has its own commit.
    artifact = (prefix / ".mise-packslip-artifact").read_text().strip()
    source = re.match(r"clang-p2996-([0-9a-f]{8,40})-", artifact)
    c = executable(prefix / ".mise-bins/clang")
    cxx = executable(prefix / ".mise-bins/clang++")
    banner = output(cxx, "--version").splitlines()[0]
    actual = re.fullmatch(
        r"clang version (\d+\.\d+\.\d+)\w* \(https://github.com/bloomberg/clang-p2996 ([0-9a-f]{40})\)",
        banner,
    )
    if (
        not actual
        or not source
        or not actual[2].startswith(source[1])
        or actual[1].split(".")[0] != pin.split(".")[0]
        or output(c, "--version").splitlines()[0] != banner
    ):
        raise ValueError(f"clang-p2996 drivers do not match {artifact}: {banner}")
    print(f"clang-p2996 {pin} from {actual[2]}", flush=True)
    return Compiler(c, cxx, "Clang", actual[1])


def triplet(family: str) -> str:
    if platform.system() == "Darwin":
        return f"arm64-osx-{family}"
    arch = {"x86_64": "x64", "amd64": "x64", "arm64": "arm64", "aarch64": "arm64"}
    return f"{arch[platform.machine().lower()]}-linux-{family}"


def check_driver(driver: Path, expected: Path) -> None:
    # clang and clang++ can point at the same binary but select different modes.
    if driver.name != expected.name or not driver.samefile(expected):
        raise ValueError(f"expected C++ driver {expected}, got {driver}")


def check_cache(
    build: Path, expected: dict[str, str | Path], compiler: Compiler
) -> None:
    try:
        cache = (build / "CMakeCache.txt").read_text()
        entries = dict(re.findall(r"^(\w+):\w+=(.*)$", cache, re.MULTILINE))
        if entries.get("BUILD_TESTING", "").upper() not in {"1", "ON", "YES", "TRUE"}:
            raise ValueError("BUILD_TESTING must be enabled")
        for key, value in expected.items():
            actual = entries.get(key)
            if isinstance(value, Path):
                if (
                    actual
                    and Path(actual).is_absolute()
                    and Path(actual).resolve() == value.resolve()
                ):
                    continue
            elif actual == value:
                continue
            raise ValueError(f"expected {key}={value}, got {actual}")
        if "CMAKE_CXX_COMPILER" in entries:
            check_driver(Path(entries["CMAKE_CXX_COMPILER"]), compiler.cxx)
        # Toolchains can set the compiler as an ordinary (non-cache) variable.
        for path in (build / "CMakeFiles").glob("*/CMakeCXXCompiler.cmake"):
            fields = dict(
                re.findall(
                    r'^set\(CMAKE_CXX_COMPILER(\w*) "([^"]*)"\)',
                    path.read_text(),
                    re.MULTILINE,
                )
            )
            check_driver(Path(fields[""]), compiler.cxx)
            if (fields["_ID"], fields["_VERSION"]) != (
                compiler.vendor,
                compiler.version,
            ):
                raise ValueError(f"unexpected compiler in {path}")
    except (OSError, ValueError, KeyError) as error:
        raise ValueError(
            f"{error}. Move {build} aside for a fresh build tree."
        ) from error


def project_sources(api: Path, compiler: Compiler) -> set[Path]:
    reply = api / "reply"
    index = max(reply.glob("index-*.json"), default=None)
    if index is None:
        raise ValueError(f"missing CMake File API index in {reply}")
    files = json.loads(index.read_text())["reply"]

    def read(entry: dict) -> dict:
        return json.loads((reply / entry["jsonFile"]).read_text())

    tools = read(files["toolchains-v1"])["toolchains"]
    (actual,) = [tool["compiler"] for tool in tools if tool["language"] == "CXX"]
    check_driver(Path(actual["path"]), compiler.cxx)
    if (actual["id"], actual["version"]) != (compiler.vendor, compiler.version):
        raise ValueError(f"unexpected configured C++ compiler in {index}")
    (config,) = read(files["codemodel-v2"])["configurations"]
    (project,) = [p for p in config["projects"] if p["name"] == "cpp-core"]
    sources = set()
    for i in project["targetIndexes"]:
        target = read(config["targets"][i])
        for group in target.get("compileGroups", []):
            if group["language"] == "CXX":
                for j in group["sourceIndexes"]:
                    sources.add((ROOT / target["sources"][j]["path"]).resolve())
    if not sources:
        raise ValueError("no project C++ sources in the CMake File API")
    return sources


def expand(args: list[str], directory: Path, stack: tuple[Path, ...] = ()):
    for arg in args:
        if arg.startswith("@"):
            path = (directory / arg[1:]).resolve()
            if path in stack or len(stack) >= 32:
                raise ValueError(f"recursive response file {path}")
            yield from expand(shlex.split(path.read_text()), directory, (*stack, path))
        else:
            yield arg


def check_commands(rows: list[dict], sources: set[Path], driver: Path) -> int:
    seen = set()
    count = 0
    for row in rows:
        directory = Path(row["directory"])
        file = (directory / row["file"]).resolve()
        if file not in sources:
            continue
        argv = row["arguments"] if "arguments" in row else shlex.split(row["command"])
        if (
            not isinstance(argv, list)
            or not argv
            or not all(isinstance(s, str) for s in argv)
        ):
            raise ValueError(f"invalid arguments for {file}")
        check_driver(directory / argv[0], driver)
        flags = [
            arg
            for arg in expand(argv[1:], directory)
            if arg.startswith(("-std=", "--std=")) or arg in {"-std", "--std", "-ansi"}
        ]
        if set(flags) != {"-std=c++26"}:
            raise ValueError(f"{file}: expected only -std=c++26, got {flags}")
        seen.add(file)
        count += 1
    if not count or seen != sources:
        raise ValueError(f"missing C++ compile commands for {sorted(sources - seen)}")
    return count


def check_tests(tests: list[dict], passed: list[str]) -> None:
    registered = sorted(test["name"] for test in tests)
    if not registered or sorted(passed) != registered:
        raise ValueError(
            f"CTest must run and pass every test. Registered {registered}, passed {passed}"
        )


def workflow(preset: str, build: Path, env: dict[str, str]) -> None:
    command = ["cmake", "--workflow", "--preset", preset]
    passed = []
    testing = False
    with subprocess.Popen(
        command,
        env=env,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        errors="replace",
    ) as process:
        assert process.stdout is not None
        for line in process.stdout:
            print(line, end="", flush=True)
            if line.startswith("Test project "):
                directory = Path(line.removeprefix("Test project ").rstrip("\r\n"))
                testing = (
                    directory.is_absolute() and directory.resolve() == build.resolve()
                )
            match = re.match(r"\s*\d+/\d+\s+Test\s+#\d+: (.+?) \.+\s+Passed\s", line)
            if testing and match:
                passed.append(match[1])
        if process.wait():
            raise subprocess.CalledProcessError(process.returncode, command)
    # CTest can return success if tests are disabled, skipped or filtered out.
    # Even --show-only replaces LastTest.log. Keep its log outside the real run.
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        (root / "project").symlink_to(build, target_is_directory=True)
        (root / "CTestTestfile.cmake").write_text('subdirs("project")\n')
        listing = output("ctest", "--test-dir", root, "--show-only=json-v1")
    check_tests(json.loads(listing)["tests"], passed)


def sanitizer_options(preset: str) -> dict[str, str]:
    """The sanitizer options that CTest would take from this test preset."""
    presets = {
        entry["name"]: entry
        for file in ("cmake/presets/cpp-core.json", "CMakePresets.json")
        for entry in json.loads((ROOT / file).read_text())["testPresets"]
    }

    def environment(name: str) -> dict[str, str]:
        parents = presets[name].get("inherits", [])
        merged: dict[str, str] = {}
        # The preset itself wins, then its first parent.
        for parent in reversed([parents] if isinstance(parents, str) else parents):
            merged |= environment(parent)
        return merged | presets[name].get("environment", {})

    return {
        key: value.replace("${sourceDir}", str(ROOT))
        for key, value in environment(preset).items()
        if key.endswith("SAN_OPTIONS")
    }


def check_named(binary: Path, names: tuple[str, ...], env: dict[str, str]) -> None:
    """Run each named case alone. The framework exits 0 if a name matches nothing."""
    for name in names:
        try:
            run = subprocess.run(
                [binary],
                env=env | {"UT_RUN": name},
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
                errors="replace",
                timeout=60,
                check=False,
            )
        except subprocess.TimeoutExpired as error:
            raise ValueError(f"{binary.name}: {name!r} did not finish") from error
        print(run.stdout, end="", flush=True)
        summary = re.findall(
            r"^tests: \d+ \((\d+) passed, (\d+) failed", run.stdout, re.MULTILINE
        )
        if run.returncode or summary != [("1", "0")]:
            raise ValueError(
                f"{binary.name}: {name!r} must run once and pass. "
                f"Exit {run.returncode}, (passed, failed) {summary}"
            )


def analyze_sources(driver: Path, build: Path, sources: set[Path], config: str) -> None:
    # CMake also lists libc++'s std and std.compat modules from the toolchain.
    units = sorted(path for path in sources if path.is_relative_to(ROOT))
    if not units or not config.strip():
        raise ValueError("clang-tidy needs project sources and the shared profile")
    # The fork's module files and reflection flags need its own front end.
    tidy = executable(driver.with_name("clang-tidy"))

    def run(unit: Path) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            [tidy, "--quiet", "-p", build, "--config=" + config, unit],
            check=False,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )

    failures = []
    with ThreadPoolExecutor(min(4, os.cpu_count() or 1)) as pool:
        for unit, done in zip(units, pool.map(run, units), strict=True):
            # A failed matcher in one translation unit must not hide later findings.
            name = unit.relative_to(ROOT)
            print(f"Analyzed {name}\n{done.stdout}", end="", flush=True)
            if code := done.returncode:
                reason = f"signal {-code}" if code < 0 else f"exit {code}"
                failures.append(f"{name} ({reason})")
    if failures:
        raise ValueError("clang-tidy failed for " + ", ".join(failures))


def run_preset(preset: str, *, analyze: bool = False) -> None:
    print(f"Checking {preset}", flush=True)
    family, _, variant = preset.partition("-")
    variants = {
        "debug": ("logging", "Debug"),
        "exec-debug": ("exec", "Debug"),
        "address-debug": ("exec", "Debug"),
        "mixed-debug": ("logging;exec;threads", "Debug"),
        "release": ("logging", "Release"),
        "asan": ("logging", "Debug"),
        "mixed-asan": ("logging;exec;threads", "Debug"),
        "automation-debug": ("automation", "Debug"),
        "automation-asan": ("automation", "Debug"),
    }
    if family == "p2996":
        variants["tsan"] = ("logging", "Debug")
        variants["mixed-tsan"] = ("logging;exec;threads", "Debug")
    if family not in {"gcc16", "p2996"} or variant not in variants:
        raise ValueError(f"unsupported preset {preset}")
    components, build_type = variants[variant]
    target = triplet(family)
    sanitizer = variant.removeprefix("mixed-").removeprefix("automation-")
    if sanitizer in {"asan", "tsan"}:
        target += f"-{sanitizer}"
    shared_waits = variant in {"address-debug", "mixed-asan", "mixed-tsan"}
    vcpkg = installed("github:microsoft/vcpkg-tool")
    override = os.environ.get("VCPKG_ROOT")
    if override and Path(override).resolve() != vcpkg.resolve():
        raise ValueError(f"VCPKG_ROOT differs from mise. Unset it or use {vcpkg}")
    toolchain = vcpkg / "scripts/buildsystems/vcpkg.cmake"
    if not toolchain.is_file():
        raise ValueError(f"missing vcpkg toolchain {toolchain}")
    env = os.environ.copy()
    env.pop("CPP_CORE_CC", None)
    env.pop("CPP_CORE_CXX", None)
    env.pop("CLICOLOR_FORCE", None)
    # An inherited filter would let CTest pass without running the suites.
    env.pop("UT_RUN", None)
    if family == "gcc16":
        compiler = gcc()
    else:
        compiler = fork()
        env.update(CPP_CORE_CC=str(compiler.c), CPP_CORE_CXX=str(compiler.cxx))
    # vcpkg also detects the host. Only the GCC job installs versioned GCC in CI.
    cc, cxx = (
        ("gcc-16", "g++-16")
        if all(map(shutil.which, ("gcc-16", "g++-16")))
        else ("cc", "c++")
    )
    env.update(
        PWD=str(ROOT),
        CC=str(executable(cc)),
        CXX=str(executable(cxx)),
        VCPKG_ROOT=str(vcpkg),
        CTEST_NO_TESTS_ACTION="error",
        CLICOLOR="0",
    )
    expected: dict[str, str | Path] = {
        "CMAKE_HOME_DIRECTORY": ROOT,
        "CMAKE_BUILD_TYPE": build_type,
        "CMAKE_TOOLCHAIN_FILE": ROOT / "cmake/toolchains/vcpkg-host.cmake",
        "VCPKG_CHAINLOAD_TOOLCHAIN_FILE": ROOT / "cmake/toolchains/cpp-core.cmake",
        "CPP_CORE_COMPILER": family,
        "CPP_CORE_COMPONENTS": components,
        "CPP_CORE_VCPKG_TOOLCHAIN": toolchain,
        "VCPKG_TARGET_TRIPLET": target,
    }
    if shared_waits:
        expected["CPP_CORE_EXEC_ADDRESS_WAIT"] = "ON"
    build = ROOT / "build" / preset
    if (build / "CMakeCache.txt").exists():
        check_cache(build, expected, compiler)
    print(
        f"Host {env['CC']} {env['CXX']}. Target {compiler.cxx} {compiler.version}",
        flush=True,
    )
    api = build / ".cmake/api/v1"
    (api / "query").mkdir(parents=True, exist_ok=True)
    for query in ("toolchains-v1", "codemodel-v2"):
        (api / "query" / query).touch()
    workflow(preset, build, env)
    check_cache(build, expected, compiler)
    if shared_waits:
        # CTest cannot run one case: the preset clears UT_RUN.
        inherited = {k: v for k, v in env.items() if not k.endswith("SAN_OPTIONS")}
        options = inherited | sanitizer_options(preset)
        check_named(build / "tests/cpp-core-loop-tests", SHARED_WAITS, options)
    sources = project_sources(api, compiler)
    count = check_commands(
        json.loads((build / "compile_commands.json").read_text()), sources, compiler.cxx
    )
    print(
        f"{preset}: {compiler.vendor} {compiler.version}, {toolchain}, {target}, "
        f"{count} project C++ commands use -std=c++26",
        flush=True,
    )
    if analyze:
        analyze_sources(
            compiler.cxx, build, sources, os.environ["CPP_CORE_TIDY_CONFIG"]
        )


def clean_head() -> str:
    head = output("git", "rev-parse", "--verify", "HEAD")
    if output("git", "status", "--porcelain", "-uall"):
        raise ValueError(
            "Stage 1 requires a clean committed tree, including untracked files"
        )
    return head


def report_path(head: str) -> Path:
    pin = ROOT / "mise.local.toml"
    env = tomllib.loads(pin.read_text()).get("env", {}) if pin.exists() else {}
    plan_id = env.get("PLAN_ID", os.environ.get("PLAN_ID", ""))
    if not re.fullmatch(r"[A-Za-z0-9_][A-Za-z0-9_.-]*", plan_id):
        raise ValueError("Stage 1 requires the active worktree PLAN_ID")
    plan = Path(".planning") / plan_id
    if not (plan / "task_plan.md").is_file():
        raise ValueError(f"missing active worktree plan {plan}")
    return plan / "reviews" / f"stage1-{head}.md"


def write_template(head: str, report: Path) -> None:
    guard = Path.home() / ".gemini/config/hooks/agy-code-review-guard.py"
    if clean_head() != head or report_path(head) != report:
        raise ValueError("HEAD or plan changed during the debug run")
    result = json.loads(
        output(
            "python3",
            "-I",
            "-B",
            guard,
            "--print-template",
            "--head",
            head,
            "--review-report",
            report,
        )
    )
    if (
        result["ok"] is not True
        or result["head"] != head
        or result["review_report"] != str(report)
        or not report.is_file()
    ):
        raise ValueError("guard did not confirm the requested Stage 1 report and HEAD")
    print(f"Stage 1 skeleton for {head}: {report}")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--preset", help="CI only: run a single workflow")
    mode.add_argument("--analyze", action="store_true", help="run the hk analysis hook")
    args = parser.parse_args()
    os.chdir(ROOT)
    os.environ.update(
        MISE_AUTO_INSTALL="0", MISE_NOT_FOUND_AUTO_INSTALL="0", MISE_OFFLINE="1"
    )
    if args.analyze:
        run_preset("p2996-mixed-debug", analyze=True)
        return
    if args.preset is not None:
        run_preset(args.preset)
        return
    template = os.environ.get("CPP_CORE_STAGE1_TEMPLATE") == "1"
    if template:
        head = clean_head()
        report = report_path(head)
    presets = output("pkl", "eval", MATRIX).splitlines()
    if not presets:
        raise ValueError("empty CI debug matrix")
    for preset in presets:
        run_preset(preset)
        run_preset(preset.removesuffix("-debug") + "-exec-debug")
        run_preset(preset.removesuffix("-debug") + "-address-debug")
        run_preset(preset.removesuffix("-debug") + "-mixed-debug")
        if template and clean_head() != head:
            raise ValueError(f"HEAD changed during {preset}")
    subprocess.run(
        ["python3", "-I", "-B", "scripts/anchor_citations.py", "--check"], check=True
    )
    if template:
        write_template(head, report)


if __name__ == "__main__":
    try:
        main()
    except subprocess.CalledProcessError as exc:
        print(f"cpp:debug: {exc}", file=sys.stderr)
        sys.exit(exc.returncode)
    except (OSError, ValueError, KeyError, TypeError, IndexError) as exc:
        sys.exit(f"cpp:debug: {exc}")
