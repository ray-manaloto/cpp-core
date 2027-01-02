"""Decisions made from compiler and test evidence, using synthetic inputs."""

import json
import re
import shlex
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import debug


class Analysis(unittest.TestCase):
    def test_keep_generated_module_and_report_every_failure(self):
        build = debug.ROOT / "build"
        generated = build / "generated.cppm"
        source = debug.ROOT / "src/app.cpp"
        library = debug.ROOT.parent / "libcxx/std.cppm"
        driver = Path("bin/clang++")
        profile = "Checks: modernize-*"
        with (
            patch.object(debug, "executable", side_effect=lambda path: path),
            patch.object(
                debug.subprocess,
                "run",
                side_effect=lambda command, **_: subprocess.CompletedProcess(
                    command, {generated: -6, source: 1}[command[-1]], stdout=""
                ),
            ) as run,
            self.assertRaisesRegex(
                ValueError, r"generated\.cppm .*signal 6.*app\.cpp .*exit 1"
            ),
        ):
            debug.analyze_sources(driver, build, {source, generated, library}, profile)
        self.assertCountEqual(
            [call.args[0] for call in run.call_args_list],
            [
                [
                    Path("bin/clang-tidy"),
                    "--quiet",
                    "-p",
                    build,
                    "--config=" + profile,
                    path,
                ]
                for path in (generated, source)
            ],
        )

    def test_refuse_empty_selection_or_profile(self):
        for sources, config in (
            ({debug.ROOT.parent / "std.cppm"}, "Checks: '*'"),
            ({debug.ROOT / "src/app.cpp"}, " "),
        ):
            with self.assertRaisesRegex(
                ValueError, "project sources and the shared profile"
            ):
                debug.analyze_sources(Path("clang++"), debug.ROOT, sources, config)


class Commands(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory(prefix="two words ")
        self.addCleanup(folder.cleanup)
        self.directory = Path(folder.name).resolve()
        self.driver = self.directory / "clang++"
        self.driver.touch()
        self.source = self.directory / "a module.cppm"
        self.row = {"directory": str(self.directory), "file": self.source.name}

    def check(self, *rows):
        return debug.check_commands(list(rows), {self.source}, self.driver)

    def test_shell_quoting_and_nested_response_files(self):
        (self.directory / "outer").write_text('@"flags file"')
        (self.directory / "flags file").write_text("-std=c++26")
        cmd = shlex.join([str(self.driver), "@outer", self.source.name])
        self.assertEqual(self.check(dict(self.row, command=cmd)), 1)

    def test_every_invocation_and_only_project_cxx_sources(self):
        good = dict(self.row, arguments=["clang++", "-std=c++26"])
        other = dict(self.row, file="port.cpp", command="cc -std=gnu++17")
        self.assertEqual(self.check(good, other, good), 2)
        with self.assertRaises(ValueError):
            self.check(other)
        for flag in ("-ansi", "-std=c++23", "--std=gnu++26", "-std=gnu++26"):
            with self.subTest(flag=flag), self.assertRaises(ValueError):
                self.check(
                    good, dict(self.row, arguments=["clang++", flag, "-std=c++26"])
                )

    def test_wrong_driver_even_if_symlinked_to_the_same_binary(self):
        (self.directory / "clang").symlink_to(self.driver)
        with self.assertRaisesRegex(ValueError, "driver"):
            self.check(dict(self.row, arguments=["clang", "-std=c++26"]))

    def test_absent_or_malformed_evidence(self):
        for args in (
            [],
            "clang++ -std=c++26",
            ["clang++"],
            ["clang++", "-DSTD=-std=c++26"],
        ):
            with self.subTest(args=args), self.assertRaises(ValueError):
                self.check(dict(self.row, arguments=args))
        with self.assertRaises(ValueError):
            self.check(dict(self.row, command="clang++ '-std=c++26"))

    def test_cannot_ignore_missing_recursive_or_conflicting_flags(self):
        row = dict(self.row, arguments=["clang++", "-std=c++26", "@extra"])
        with self.assertRaises(FileNotFoundError):
            self.check(row)
        for flags in ("@extra", "-std=gnu++26"):
            (self.directory / "extra").write_text(flags)
            with self.subTest(flags=flags), self.assertRaises(ValueError):
                self.check(row)


class SanitizerChecks(unittest.TestCase):
    def test_fatal_reports_after_success(self):
        reports = (
            "",
            "FATAL: ThreadSanitizer: unexpected memory mapping",
            "CHECK failed",
            "WARNING: ThreadSanitizer: data race",
            "ERROR: AddressSanitizer: buffer overflow",
            "SUMMARY: AddressSanitizer: leak",
            "runtime error: signed integer overflow",
        )
        tests = debug.ROOT / "tests"
        wake_pass = "tests: 1 (1 passed, 0 failed, 0 compile-time)"
        consumer_pass = "installed components work together: calls=1"
        for directory, name, success in (
            (tests, "cpp-core-wake-tests", wake_pass),
            (tests / "consumer", "installed-both", consumer_pass),
        ):
            # Let CTest apply the real properties to a program that exits successfully.
            properties = re.search(
                rf"(?ms)set_tests_properties\(\s*{name}\s+PROPERTIES\b.*?^\s*\)",
                (directory / "CMakeLists.txt").read_text(),
            )
            if properties is None:
                self.fail(f"missing properties for {name}")
            self.assertIn("PASS_REGULAR_EXPRESSION", properties[0])
            with tempfile.TemporaryDirectory() as folder:
                for report in reports:
                    with self.subTest(name=name, report=report):
                        (Path(folder) / "CTestTestfile.cmake").write_text(
                            "set(_count 1)\n"
                            f"add_test({name} cmake -E echo [=[{success}\n{report}]=])\n"
                            f"{properties[0]}\n"
                        )
                        run = subprocess.run(
                            ["ctest", "--no-tests=error", "--output-on-failure"],
                            cwd=folder,
                            check=False,
                            capture_output=True,
                            text=True,
                        )
                        if report:
                            self.assertNotEqual(run.returncode, 0, run.stdout)
                            self.assertIn("Error regular expression found", run.stdout)
                        else:
                            self.assertEqual(run.returncode, 0, run.stdout)

    def test_mixed_presets_keep_their_sanitizer_options(self):
        # Exercise the single-parent form in the real presets as well as the fixture.
        for mixed, parent, required in (
            ("gcc16-mixed-asan", "gcc16-asan", "ASAN_OPTIONS"),
            ("p2996-mixed-asan", "p2996-asan", "ASAN_OPTIONS"),
            ("p2996-mixed-tsan", "p2996-tsan", "TSAN_OPTIONS"),
        ):
            with self.subTest(preset=mixed):
                options = debug.sanitizer_options(mixed)
                self.assertIn(required, options)
                self.assertEqual(options, debug.sanitizer_options(parent))

    @staticmethod
    def _build_type_cases():
        """Use the same producer flags in a configure and in a saved cache."""
        asan = "-fsanitize=address,undefined"
        reset = "-fno-sanitize=all"
        for key in ("CMAKE_CXX_FLAGS", "CMAKE_EXE_LINKER_FLAGS"):
            debug = key + "_DEBUG"
            rel = key + "_RELWITHDEBINFO"
            for build_type, base, extra, error in (
                ("Debug", asan, {debug: reset}, debug),
                ("Debug", asan, {debug: "-fno-sanitize=address"}, debug),
                ("Debug", asan, {key + "_RELEASE": reset}, None),
                ("Debug", asan, {debug: f"{reset} {asan}"}, None),
                ("Debug", reset, {debug: asan}, None),
                ("RelWithDebInfo", asan, {rel: reset}, rel),
                ("RelWithDebInfo", asan, {debug: reset}, None),
                ("Debug+", asan, {debug + "+": reset}, debug + "+"),
            ):
                flags = {
                    "CMAKE_BUILD_TYPE": build_type,
                    "CMAKE_CXX_FLAGS": asan,
                    "CMAKE_EXE_LINKER_FLAGS": asan,
                }
                flags[key] = base
                yield flags | extra, error

    def test_package_rejects_a_reused_sanitizer_cache(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            script = "tests/consumer/check.cmake"
            for path in (
                "CMakeLists.txt",
                "cmake/presets/cpp-core.json",
                "cmake/sanitizer-flags.cmake",
                script,
            ):
                (root / path).parent.mkdir(parents=True, exist_ok=True)
                (root / path).write_bytes((debug.ROOT / path).read_bytes())

            tsan = "-fsanitize=thread"
            disabled = tsan + " -fno-sanitize=thread"
            reset = tsan + " -fno-sanitize=all"
            restored = "-fsanitize=alignment -fno-sanitize=all " + tsan
            address = "-fsanitize=address"
            asan = address + ",undefined"
            split = address + " -fsanitize=undefined"
            # Matching caches reach the absent dependency without staging an install.
            cases = []
            for preset, sanitizer, cxx, linker, error in (
                ("p2996-mixed-tsan", "none", "", "", "CPP_CORE_SANITIZER=tsan"),
                ("p2996-mixed-tsan", "tsan", "", tsan, "CMAKE_CXX_FLAGS"),
                ("p2996-mixed-tsan", "tsan", disabled, tsan, "CMAKE_CXX_FLAGS"),
                ("p2996-mixed-tsan", "tsan", reset, tsan, "CMAKE_CXX_FLAGS"),
                ("p2996-mixed-tsan", "tsan", tsan, reset, "CMAKE_EXE_LINKER_FLAGS"),
                ("p2996-mixed-tsan", "tsan", tsan, "", "CMAKE_EXE_LINKER_FLAGS"),
                ("gcc16-mixed-asan", "asan", address, asan, "CMAKE_CXX_FLAGS"),
                ("gcc16-mixed-debug", "none", tsan, "", "CMAKE_CXX_FLAGS"),
                ("gcc16-mixed-debug", "asan", asan, asan, "CPP_CORE_SANITIZER=none"),
                ("p2996-mixed-tsan", "tsan", tsan, tsan, "Missing stdexec"),
                ("p2996-mixed-tsan", "tsan", restored, tsan, "Missing stdexec"),
                ("gcc16-mixed-asan", "asan", asan, asan, "Missing stdexec"),
                ("gcc16-mixed-asan", "asan", split, asan, "Missing stdexec"),
            ):
                flags = {
                    "CMAKE_BUILD_TYPE": "Debug",
                    "CMAKE_CXX_FLAGS": cxx,
                    "CMAKE_EXE_LINKER_FLAGS": linker,
                }
                cases.append((preset, sanitizer, flags, error))
            cases.extend(
                ("gcc16-mixed-asan", "asan", flags, error or "Missing stdexec")
                for flags, error in self._build_type_cases()
            )
            for preset, sanitizer, flags, error in cases:
                with self.subTest(preset=preset, flags=flags):
                    build = root / "build" / preset
                    build.mkdir(parents=True, exist_ok=True)
                    (build / "CMakeCache.txt").write_text(
                        "CMAKE_CXX_COMPILER:FILEPATH=fixture\n"
                        "VCPKG_TARGET_TRIPLET:STRING=no-dependencies\n"
                        f"VCPKG_INSTALLED_DIR:PATH={root}\n"
                        "CPP_CORE_COMPONENTS:STRING=logging;exec;threads\n"
                        f"CPP_CORE_SANITIZER:STRING={sanitizer}\n"
                        + "".join(f"{k}:STRING={v}\n" for k, v in flags.items())
                    )
                    run = subprocess.run(
                        ["cmake", f"-DCPP_CORE_PRESET={preset}", "-P", script],
                        cwd=root,
                        check=False,
                        capture_output=True,
                        text=True,
                    )
                    self.assertNotEqual(run.returncode, 0)
                    self.assertNotIn("staging install", run.stdout)
                    self.assertIn(error, " ".join(run.stderr.split()))

    def test_configure_advice_for_manual_flags(self):
        asan = "-fsanitize=address,undefined"
        tsan = "-fsanitize=thread"
        rtsan = "-fsanitize=realtime"
        cases = []
        for sanitizer, cxx, linker, wrong in (
            ("none", "", "-fsanitize=address", "CMAKE_EXE_LINKER_FLAGS"),
            ("none", tsan + " -fno-sanitize=all", "", None),
            ("tsan", tsan + " -fno-sanitize=thread", tsan, "CMAKE_CXX_FLAGS"),
            ("rtsan", rtsan, rtsan, None),
            ("asan", "-O1", asan, "CMAKE_CXX_FLAGS"),
            ("asan", asan + " -fno-sanitize=null,nonnull-attribute", asan, None),
            ("asan", asan, asan, None),
        ):
            flags = {"CMAKE_CXX_FLAGS": cxx, "CMAKE_EXE_LINKER_FLAGS": linker}
            cases.append((sanitizer, flags, wrong))
        cases.extend(
            ("asan", flags, error) for flags, error in self._build_type_cases()
        )
        for sanitizer, flags, wrong in cases:
            with self.subTest(sanitizer=sanitizer, flags=flags):
                run = subprocess.run(
                    [
                        "cmake",
                        "-DCPP_CORE_COMPILER=gcc16",
                        "-DCMAKE_CXX_COMPILER_LOADED=ON",
                        "-DCMAKE_CXX_COMPILER_ID=GNU",
                        "-DCMAKE_CXX_COMPILER_VERSION=16.2",
                        f"-DCPP_CORE_SANITIZER={sanitizer}",
                        *(f"-D{k}={v}" for k, v in flags.items()),
                        "-P",
                        debug.ROOT / "cmake/cpp-core-check.cmake",
                    ],
                    check=False,
                    capture_output=True,
                    text=True,
                )
                if wrong is None:
                    self.assertEqual(run.returncode, 0, run.stderr)
                    self.assertIn(f"sanitizer {sanitizer}", run.stdout)
                    continue
                self.assertNotEqual(run.returncode, 0)
                message = " ".join(run.stderr.split())
                config = flags.get("CMAKE_BUILD_TYPE", "").upper()
                base = wrong.removesuffix(f"_{config}")
                self.assertIn(f"CPP_CORE_SANITIZER={sanitizer}, but {base} is", message)
                self.assertIn(wrong, message)
                self.assertIn(
                    "Do not set CMAKE_CXX_FLAGS or CMAKE_EXE_LINKER_FLAGS by hand.",
                    message,
                )


class Evidence(unittest.TestCase):
    def test_cache_accepts_the_same_directory_via_a_symlink_only(self):
        compiler = debug.Compiler(Path("cc"), Path("c++"), "GNU", "16.2.0")
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            alias = root / "linked checkout"
            alias.symlink_to(root, target_is_directory=True)
            (root / "CMakeCache.txt").write_text(
                f"BUILD_TESTING:BOOL=ON\nCMAKE_HOME_DIRECTORY:INTERNAL={alias}\n"
            )
            debug.check_cache(root, {"CMAKE_HOME_DIRECTORY": root}, compiler)
            with self.assertRaisesRegex(ValueError, "CMAKE_HOME_DIRECTORY"):
                debug.check_cache(root, {"CMAKE_HOME_DIRECTORY": root.parent}, compiler)

    def test_cmake_boolean_spellings_and_incompatible_cache(self):
        compiler = debug.Compiler(Path("cc"), Path("c++"), "GNU", "16.2.0")
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            cache = root / "CMakeCache.txt"
            for enabled in ("ON", "TRUE", "1"):
                cache.write_text(f"BUILD_TESTING:BOOL={enabled}\n")
                debug.check_cache(root, {}, compiler)
            for disabled in ("OFF", "FALSE", ""):
                cache.write_text(f"BUILD_TESTING:BOOL={disabled}\n")
                with self.assertRaisesRegex(ValueError, "fresh build tree"):
                    debug.check_cache(root, {}, compiler)

    def test_refuse_presets_without_a_supported_package(self):
        for preset in (
            "gcc16-tsan",
            "gcc16-mixed-tsan",
            "p2996-rtsan",
            "clang23-debug",
            "p2996",
        ):
            with (
                self.subTest(preset),
                self.assertRaisesRegex(ValueError, f"unsupported preset {preset}"),
            ):
                debug.run_preset(preset)

    def test_require_all_registered_tests_even_if_ctest_exits_zero(self):
        tests = [{"name": "one"}, {"name": "two"}]
        debug.check_tests(tests, ["two", "one"])
        for passed in ([], ["one"], ["one", "one"], ["one", "other"]):
            with self.subTest(passed=passed), self.assertRaises(ValueError):
                debug.check_tests(tests, passed)
        with self.assertRaises(ValueError):
            debug.check_tests([], [])

    def test_named_case_must_run_once_and_pass(self):
        def line(passed, failed):
            return f"tests: {passed + failed} ({passed} passed, {failed} failed, 0 compile-time)\n"

        def check(*results):
            runs = [subprocess.CompletedProcess([], code, out) for code, out in results]
            with patch.object(debug.subprocess, "run", side_effect=runs) as run:
                debug.check_named(Path("loop"), ("one", "two"), {"UT_RUN": "other"})
            return [call.kwargs["env"]["UT_RUN"] for call in run.call_args_list]

        good = (0, line(1, 0))
        self.assertEqual(check(good, good), ["one", "two"])
        for bad in ((0, line(0, 0)), (0, line(2, 0)), (0, ""), (1, line(0, 1))):
            with (
                self.subTest(bad=bad),
                self.assertRaisesRegex(ValueError, "'two' must run once"),
            ):
                check(good, bad)

    def test_address_preset_needs_the_option_and_drops_an_inherited_filter(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            toolchain = root / "scripts/buildsystems/vcpkg.cmake"
            toolchain.parent.mkdir(parents=True)
            toolchain.touch()
            shared = {"UT_RUN": "", "LSAN_OPTIONS": "suppressions=${sourceDir}/known"}
            asan = {"ASAN_OPTIONS": "detect_leaks=0"}
            (root / "cmake/presets").mkdir(parents=True)
            for file, tests in {
                "cmake/presets/cpp-core.json": [
                    {
                        "name": "checks",
                        "environment": shared | {"ASAN_OPTIONS": "base"},
                    },
                    {"name": "gcc16-debug"},
                    {"name": "gcc16-asan", "inherits": "checks", "environment": asan},
                    {"name": "asan-only", "environment": asan},
                ],
                "CMakePresets.json": [
                    {"name": "gcc16-address-debug", "inherits": "gcc16-debug"},
                    {"name": "gcc16-mixed-asan", "inherits": "gcc16-asan"},
                    {"name": "two-parents", "inherits": ["asan-only", "checks"]},
                ],
            }.items():
                (root / file).write_text(json.dumps({"testPresets": tests}))
            suppressions = {"LSAN_OPTIONS": f"suppressions={root}/known"}
            # The first parent wins on ASAN_OPTIONS. Only the second supplies LSAN_OPTIONS.
            with patch.object(debug, "ROOT", root):
                self.assertEqual(
                    debug.sanitizer_options("two-parents"), asan | suppressions
                )
            # These must not reach the cases that run outside CTest.
            shell = dict.fromkeys(("ASAN_OPTIONS", "TSAN_OPTIONS"), "from the shell")
            compiler = debug.Compiler(Path("cc"), Path("c++"), "GNU", "16.2.0")
            for preset, option, sanitizer in (
                ("gcc16-address-debug", "ON", {}),
                ("gcc16-mixed-asan", "ON", asan | suppressions),
                ("gcc16-mixed-debug", None, None),
                ("gcc16-exec-debug", None, None),
            ):
                with (
                    self.subTest(preset=preset),
                    patch.object(debug, "ROOT", root),
                    patch.object(debug, "installed", return_value=root),
                    patch.object(debug, "gcc", return_value=compiler),
                    patch.object(debug, "executable", side_effect=Path),
                    patch.dict(debug.os.environ, shell | {"UT_RUN": "no such test"}),
                    patch.object(debug, "workflow") as workflow,
                    patch.object(debug, "check_cache") as cache,
                    patch.object(debug, "check_named") as named,
                    patch.object(debug, "project_sources", side_effect=KeyError),
                    self.assertRaises(KeyError),
                ):
                    debug.os.environ.pop("VCPKG_ROOT", None)
                    debug.run_preset(preset)
                _, build, env = workflow.call_args.args
                self.assertEqual(build, root / "build" / preset)
                self.assertNotIn("UT_RUN", env)
                expected = cache.call_args.args[1]
                self.assertEqual(expected.get("CPP_CORE_EXEC_ADDRESS_WAIT"), option)
                self.assertEqual(named.called, option == "ON")
                if named.called:
                    seen = named.call_args.args[2]
                    options = {
                        k: v for k, v in seen.items() if k.endswith("SAN_OPTIONS")
                    }
                    self.assertEqual(options, sanitizer)

    def test_wrong_pin_is_rejected_before_running_either_driver(self):
        row = '[{"requested_version":"21.1","version":"21.10","active":true,"installed":true}]'
        with (
            patch.object(debug, "installed"),
            patch.object(debug, "output", return_value=row) as out,
            self.assertRaisesRegex(ValueError, "exact installed"),
        ):
            debug.fork()
        out.assert_called_once_with("mise", "ls", "--current", "--json", debug.FORK)

    def test_changed_head_prevents_guard_call(self):
        with (
            patch.object(debug, "clean_head", return_value="b" * 40),
            patch.object(debug, "output") as guard,
        ):
            with self.assertRaisesRegex(ValueError, "HEAD"):
                debug.write_template("a" * 40, Path("report.md"))
            guard.assert_not_called()
