#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>  // NOLINT(build/c++17)
#include <fstream>
#include <string>

#include "cpp-core/automation/cli.hpp"
#include "cpp-core/automation/fs.hpp"
#include "cpp-core/automation/git.hpp"
#include "cpp-core/automation/process.hpp"
#include "cpp-core/automation/toml.hpp"

namespace fs = std::filesystem;
using namespace cpp_core::automation;

static int g_fails = 0;

static void check(bool cond, char const* expr, int line) {
  if (!cond) {
    std::fprintf(stderr, "check failed unit_tests.cpp:%d: %s\n", line, expr);
    ++g_fails;
  }
}

static auto tmp_dir() -> fs::path {
  auto dir = fs::temp_directory_path() /
             ("cpp-core-automation-" + std::to_string(::getpid()));
  fs::create_directories(dir);
  return dir;
}

int main() {
  {
    char arg0[] = "prog";
    char arg1[] = "one";
    char arg2[] = "--flag";
    char* argv[] = {arg0, arg1, arg2};
    auto parsed = parse_cli(3, argv);
    check(static_cast<bool>(parsed.program == "prog"),
          "parsed.program == 'prog'", __LINE__);
    check(static_cast<bool>(parsed.positionals.size() == 2),
          "parsed.positionals.size() == 2", __LINE__);
    check(static_cast<bool>(parsed.positionals[1] == "--flag"),
          "parsed.positionals[1] == '--flag'", __LINE__);
  }

  {
    auto doc =
        parse_toml("min_version = \"2026.12.22\"\n[tools]\nhk = \"2.19.0\"\n");
    check(static_cast<bool>(doc.has_value()), "doc.has_value()", __LINE__);
    check(static_cast<bool>(toml_get(*doc, "min_version") ==
                            std::optional<std::string>{"2026.12.22"}),
          "toml_get(*doc, 'min_version') == "
          "std::optional<std::string>{'2026.12.22'}",
          __LINE__);
    check(static_cast<bool>(toml_get(*doc, "tools.hk") ==
                            std::optional<std::string>{"2.19.0"}),
          "toml_get(*doc, 'tools.hk') == std::optional<std::string>{'2.19.0'}",
          __LINE__);
    check(static_cast<bool>(!parse_toml("[[array]]\n").has_value()),
          "!parse_toml('[[array]]\n').has_value()", __LINE__);
  }

  {
    process_spec spec;
    spec.argv = {"/bin/sh", "-c", "printf out; printf err >&2; exit 7"};
    auto result = run(spec);
    check(static_cast<bool>(result.exit_code == 7), "result.exit_code == 7",
          __LINE__);
    check(static_cast<bool>(result.stdout_str == "out"),
          "result.stdout_str == 'out'", __LINE__);
    check(static_cast<bool>(result.stderr_str == "err"),
          "result.stderr_str == 'err'", __LINE__);
  }

  {
    process_spec spec;
    spec.argv = {"/bin/cat"};
    spec.stdin_str = "hello-stdin";
    auto result = run(spec);
    check(static_cast<bool>(result.exit_code == 0), "stdin exit_code == 0",
          __LINE__);
    check(static_cast<bool>(result.stdout_str == "hello-stdin"),
          "stdin stdout matches", __LINE__);
  }

  {
    process_spec spec;
    spec.argv = {"/bin/sh", "-c", "exit 0"};
    spec.stdin_str = std::string(1 << 20, 'x');
    auto result = run(spec);
    check(static_cast<bool>(result.exit_code == 0),
          "closed stdin does not kill the parent", __LINE__);
  }

  {
    process_spec spec;
    spec.argv = {"/bin/sleep", "5"};
    spec.timeout = std::chrono::milliseconds{200};
    auto started = std::chrono::steady_clock::now();
    auto result = run(spec);
    auto elapsed = std::chrono::steady_clock::now() - started;
    check(static_cast<bool>(result.timed_out), "sleep times out", __LINE__);
    check(static_cast<bool>(result.exit_code == 124), "timeout exit is 124",
          __LINE__);
    check(static_cast<bool>(elapsed < std::chrono::seconds{3}),
          "timeout returns promptly", __LINE__);
  }

  {
    auto dir = tmp_dir();
    auto target = dir / "target";
    auto link = dir / "link";
    {
      std::ofstream out{target};
      out << "x";
    }
    check(static_cast<bool>(replace_symlink(target, link)),
          "replace_symlink(target, link)", __LINE__);
    check(static_cast<bool>(cpp_core::automation::is_symlink(link)),
          "cpp_core::automation::is_symlink(link)", __LINE__);
    check(static_cast<bool>(cpp_core::automation::read_symlink(link) ==
                            std::optional<std::string>{target.string()}),
          "cpp_core::automation::read_symlink(link) == "
          "std::optional<std::string>{target.string()}",
          __LINE__);
    fs::remove_all(dir);
  }

  {
    auto head = git_stdout(".", {"rev-parse", "--is-inside-work-tree"});
    check(static_cast<bool>(head == std::optional<std::string>{"true"}),
          "head == std::optional<std::string>{'true'}", __LINE__);
  }

  if (g_fails != 0) {
    std::fprintf(stderr, "%d checks failed\n", g_fails);
    return 1;
  }
  std::puts("automation unit tests passed");
  return 0;
}
