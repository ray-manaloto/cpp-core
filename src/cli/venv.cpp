// C++ conversion of dotfiles-v2 unix/home/.config/mise/lib/venv.sh
// Usage: cpp-core-venv print-python <repo-root>
//        cpp-core-venv need <task> <repo-root>

#include <unistd.h>

#include <cstdio>
#include <filesystem>  // NOLINT(build/c++17)
#include <string>

#include "cpp-core/automation/cli.hpp"
#include "cpp-core/automation/git.hpp"

namespace fs = std::filesystem;

static auto venv_python(fs::path const& repo) -> fs::path {
  auto local = repo / ".venv/bin/python";
  if (access(local.c_str(), X_OK) == 0) {
    return local;
  }
  auto common = cpp_core::automation::git_stdout(
      repo.string(),
      {"rev-parse", "--path-format=absolute", "--git-common-dir"});
  if (common) {
    auto shared = fs::path{*common} / "../.venv/bin/python";
    if (access(shared.c_str(), X_OK) == 0) {
      return fs::weakly_canonical(shared);
    }
  }
  return local;
}

int main(int argc, char** argv) {
  auto args = cpp_core::automation::parse_cli(argc, argv);
  if (args.positionals.size() == 2 && args.positionals[0] == "print-python") {
    auto path = venv_python(args.positionals[1]);
    std::printf("%s\n", path.c_str());
    return access(path.c_str(), X_OK) == 0 ? 0 : 1;
  }
  if (args.positionals.size() == 3 && args.positionals[0] == "need") {
    auto path = venv_python(args.positionals[2]);
    if (access(path.c_str(), X_OK) == 0) {
      return 0;
    }
    std::fprintf(stderr, "%s: missing .venv/bin/python; run 'mise deps uv'\n",
                 args.positionals[1].c_str());
    return 1;
  }
  std::fputs(
      "usage: cpp-core-venv print-python <repo-root> | need <task> "
      "<repo-root>\n",
      stderr);
  return 2;
}
