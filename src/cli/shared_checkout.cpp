// C++ conversion of dotfiles-v2 tasks/lib/shared-checkout.sh
// Usage: cpp-core-shared-checkout <dir> <branch> <revision> [tip]

#include <cstdio>
#include <string>
#include <vector>

#include "cpp-core/automation/cli.hpp"
#include "cpp-core/automation/process.hpp"

namespace {

auto git(std::string const& dir, std::vector<std::string> args)
    -> cpp_core::automation::process_result {
  cpp_core::automation::process_spec spec;
  spec.argv = {"git", "-C", dir};
  spec.argv.insert(spec.argv.end(), args.begin(), args.end());
  auto result = cpp_core::automation::run(spec);
  if (result.exit_code != 0 && !result.stderr_str.empty()) {
    std::fputs(result.stderr_str.c_str(), stderr);
  }
  return result;
}

auto trim(std::string text) -> std::string {
  while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
    text.pop_back();
  }
  return text;
}

}  // namespace

int main(int argc, char** argv) {
  auto args = cpp_core::automation::parse_cli(argc, argv);
  if (args.positionals.size() < 3 || args.positionals.size() > 4) {
    std::fputs(
        "usage: cpp-core-shared-checkout <dir> <branch> <revision> [tip]\n",
        stderr);
    return 2;
  }
  auto const& dir = args.positionals[0];
  auto const& branch = args.positionals[1];
  auto const& revision = args.positionals[2];
  auto tip = revision;
  if (args.positionals.size() == 4 && !args.positionals[3].empty()) {
    tip = args.positionals[3];
  }

  std::vector<std::string> flags{"--detach"};
  for (auto const& ref : {std::string{"HEAD"}, "refs/heads/" + branch}) {
    int rc = 0;
    if (ref != "HEAD") {
      if (branch.empty()) {
        break;
      }
      flags = {"-B", branch};
      auto exists = git(dir, {"show-ref", "--exists", ref});
      rc = exists.exit_code;
      if (rc == 2) {
        continue;
      }
    }
    auto extra = git(dir, {"rev-list", "-1", ref, "--not", tip, revision});
    auto text = trim(extra.stdout_str);
    if (rc != 0 || extra.exit_code != 0 || !text.empty()) {
      std::fputs(
          "container: cannot safely move /workspace. Check git log --oneline ",
          stderr);
      std::fputs(tip.c_str(), stderr);
      std::fputs("..", stderr);
      std::fputs(ref.c_str(), stderr);
      std::fputs(" there and preserve local commits before retrying.\n",
                 stderr);
      return 3;
    }
  }

  cpp_core::automation::process_spec checkout;
  checkout.argv = {"git",      "-C", dir, "-c", "core.hooksPath=/dev/null",
                   "checkout", "-q"};
  checkout.argv.insert(checkout.argv.end(), flags.begin(), flags.end());
  checkout.argv.emplace_back("--no-overwrite-ignore");
  checkout.argv.push_back(revision);
  auto result = cpp_core::automation::run(checkout);
  if (result.exit_code != 0) {
    std::fputs(result.stderr_str.c_str(), stderr);
    std::fputs(result.stdout_str.c_str(), stderr);
  }
  return result.exit_code;
}
