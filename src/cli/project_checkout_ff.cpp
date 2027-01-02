// C++ conversion of dotfiles-v2 tasks/lib/project-checkout-ff.sh
// Fast-forward a project checkout to origin/main, or leave it untouched.

#include <chrono>
#include <cstdio>
#include <filesystem>  // NOLINT(build/c++17)
#include <optional>
#include <string>
#include <vector>

#include "cpp-core/automation/cli.hpp"
#include "cpp-core/automation/process.hpp"

namespace {

auto git(std::string const& dir, std::vector<std::string> args,
         std::optional<std::chrono::milliseconds> timeout = std::nullopt)
    -> cpp_core::automation::process_result {
  cpp_core::automation::process_spec spec;
  spec.argv = {"git", "-C", dir, "-c", "core.hooksPath=/dev/null"};
  spec.argv.insert(spec.argv.end(), args.begin(), args.end());
  spec.timeout = timeout;
  if (timeout) {
    spec.set_env.emplace_back("GIT_TERMINAL_PROMPT", "0");
  }
  auto result = cpp_core::automation::run(spec);
  if (result.exit_code != 0 && !result.stderr_str.empty()) {
    std::fputs(result.stderr_str.c_str(), stderr);
  }
  return result;
}

auto trim(std::string text) -> std::string {
  while (!text.empty() &&
         (text.back() == '\n' || text.back() == '\r' || text.back() == ' ')) {
    text.pop_back();
  }
  return text;
}

auto short_id(std::string const& id) -> std::string { return id.substr(0, 12); }

void say(std::string const& text) {
  std::printf("project checkout: %s\n", text.c_str());
}

}  // namespace

int main(int argc, char** argv) {
  auto args = cpp_core::automation::parse_cli(argc, argv);
  std::string dir = "/project";
  if (!args.positionals.empty() && !args.positionals[0].empty()) {
    dir = args.positionals[0];
  }

  auto before = git(dir, {"rev-parse", "--verify", "-q", "HEAD"});
  if (before.exit_code != 0) {
    say("skipped: " + dir + " has no commits");
    return 0;
  }
  auto before_id = trim(before.stdout_str);

  auto fetched =
      git(dir,
          {"fetch", "-q", "--no-tags", "--no-prune", "--no-prune-tags",
           "origin", "+refs/heads/main:refs/remotes/origin/main"},
          std::chrono::milliseconds{120000});
  if (fetched.exit_code != 0 || fetched.timed_out) {
    say("skipped: fetch origin failed (still at " + short_id(before_id) + ")");
    return 0;
  }

  auto branch = git(dir, {"symbolic-ref", "-q", "--short", "HEAD"});
  auto branch_name = trim(branch.stdout_str);
  if (branch.exit_code != 0 || branch_name != "main") {
    if (branch_name.empty()) {
      say("skipped: on detached HEAD");
    } else {
      say("skipped: on branch " + branch_name);
    }
    return 0;
  }

  auto gitdir = trim(git(dir, {"rev-parse", "--absolute-git-dir"}).stdout_str);
  for (auto const* state : {"MERGE_HEAD", "CHERRY_PICK_HEAD", "REVERT_HEAD",
                            "rebase-merge", "rebase-apply", "BISECT_LOG"}) {
    if (std::filesystem::exists(std::filesystem::path{gitdir} / state)) {
      say(std::string{"skipped: "} + state + " in progress");
      return 0;
    }
  }

  auto status = git(dir, {"status", "--porcelain", "--untracked-files=all",
                          "--ignore-submodules=none"});
  if (status.exit_code != 0) {
    return status.exit_code;
  }
  int changed = 0;
  for (char ch : status.stdout_str) {
    if (ch == '\n') {
      ++changed;
    }
  }
  if (changed != 0) {
    say("skipped: dirty (" + std::to_string(changed) + " files)");
    return 0;
  }

  auto flags = git(dir, {"ls-files", "-v"});
  if (flags.exit_code != 0) {
    return flags.exit_code;
  }
  int hidden = 0;
  std::string line;
  for (char ch : flags.stdout_str + "\n") {
    if (ch == '\n') {
      if (line.size() >= 2 && line[1] == ' ' &&
          ((line[0] >= 'a' && line[0] <= 'z') || line[0] == 'S')) {
        ++hidden;
      }
      line.clear();
    } else {
      line.push_back(ch);
    }
  }
  if (hidden != 0) {
    say("skipped: " + std::to_string(hidden) +
        " files hidden from status (assume-unchanged or skip-worktree)");
    return 0;
  }

  auto upstream = git(dir, {"rev-parse", "--verify", "-q",
                            "refs/remotes/origin/main^{commit}"});
  if (upstream.exit_code != 0) {
    say("skipped: origin/main does not exist");
    return 0;
  }
  auto upstream_id = trim(upstream.stdout_str);
  auto listed = git(
      dir, {"rev-list", "--left-right", "--count", "HEAD..." + upstream_id});
  if (listed.exit_code != 0) {
    say("skipped: cannot compare HEAD with origin/main");
    return 0;
  }
  auto counts = trim(listed.stdout_str);
  int ahead = 0;
  int behind = 0;
  if (std::sscanf(counts.c_str(), "%d %d", &ahead, &behind) != 2) {
    say("skipped: cannot compare HEAD with origin/main");
    return 0;
  }
  if (ahead != 0) {
    std::string text = "skipped: " + std::to_string(ahead) + " ahead";
    if (behind != 0) {
      text += ", " + std::to_string(behind) + " behind";
    }
    say(text);
    return 0;
  }
  if (behind == 0) {
    say("already current at " + short_id(before_id));
    return 0;
  }

  auto merged = git(
      dir, {"merge", "--ff-only", "--no-overwrite-ignore", "-q", upstream_id});
  if (merged.exit_code != 0) {
    auto refusal = merged.stdout_str + merged.stderr_str;
    for (char& ch : refusal) {
      if (ch == '\n') {
        ch = ' ';
      }
    }
    std::size_t kept = 0;
    std::size_t chars = 0;
    while (kept < refusal.size() && chars < 200) {
      unsigned char lead = static_cast<unsigned char>(refusal[kept]);
      std::size_t width = 1;
      if ((lead & 0xE0) == 0xC0) {
        width = 2;
      } else if ((lead & 0xF0) == 0xE0) {
        width = 3;
      } else if ((lead & 0xF8) == 0xF0) {
        width = 4;
      }
      if (kept + width > refusal.size()) {
        break;
      }
      kept += width;
      ++chars;
    }
    refusal.resize(kept);
    say("skipped: git refused the fast-forward: " + refusal);
    return 0;
  }
  auto after = trim(git(dir, {"rev-parse", "HEAD"}).stdout_str);
  say("fast-forwarded main " + short_id(before_id) + " -> " + short_id(after) +
      " (" + std::to_string(behind) + " commits)");
  return 0;
}
