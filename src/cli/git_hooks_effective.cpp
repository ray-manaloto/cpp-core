// C++ conversion of dotfiles-v2
// unix/home/.config/mise/lib/git-hooks-effective.sh Usage:
// cpp-core-git-hooks-effective [--config-dir DIR] [--all-worktrees] [checkout
// ...]

#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>  // NOLINT(build/c++17)
#include <optional>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include "cpp-core/automation/cli.hpp"
#include "cpp-core/automation/process.hpp"

namespace fs = std::filesystem;

static int g_failed = 0;
static int g_warnings = 0;

static auto current_dir() -> std::string& {
  static std::string dir;
  return dir;
}

static auto trim(std::string text) -> std::string {
  while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
    text.pop_back();
  }
  return text;
}

static auto run(std::vector<std::string> argv,
                std::optional<std::string> cwd = std::nullopt,
                std::optional<std::string> stdin_str = std::nullopt,
                std::vector<std::pair<std::string, std::string>> env = {})
    -> cpp_core::automation::process_result {
  cpp_core::automation::process_spec spec;
  spec.argv = std::move(argv);
  spec.cwd = std::move(cwd);
  spec.stdin_str = std::move(stdin_str);
  spec.set_env = std::move(env);
  return cpp_core::automation::run(spec);
}

static auto shorten_home(std::string text) -> std::string {
  auto home = cpp_core::automation::env_or("HOME", "");
  if (!home.empty() && home != "/") {
    std::string out;
    for (std::size_t i = 0; i < text.size();) {
      if (text.compare(i, home.size(), home) == 0) {
        out.push_back('~');
        i += home.size();
      } else {
        out.push_back(text[i++]);
      }
    }
    text = std::move(out);
  }
  return text;
}

static auto fail(std::string const& message) -> void {
  auto line = shorten_home("FAIL git-hooks-effective: " + current_dir() + ": " +
                           message);
  std::fprintf(stderr, "%s\n", line.c_str());
  g_failed = 1;
}

static auto missing(std::string const& message) -> void {
  std::time_t now = std::time(nullptr);
  std::tm local{};
  localtime_r(&now, &local);
  int today =
      (local.tm_year + 1900) * 10000 + (local.tm_mon + 1) * 100 + local.tm_mday;
  if (today < 20270115) {
    auto line = shorten_home("WARN: git-hooks-effective: " + current_dir() +
                             ": " + message + " (fails from 2027-01-15)");
    std::printf("%s\n", line.c_str());
    ++g_warnings;
  } else {
    fail(message);
  }
}

static auto last_line(std::string const& text) -> std::string {
  auto trimmed = text;
  while (!trimmed.empty() && trimmed.back() == '\n') {
    trimmed.pop_back();
  }
  auto pos = trimmed.rfind('\n');
  return pos == std::string::npos ? trimmed : trimmed.substr(pos + 1);
}

int main(int argc, char** argv) {
  auto args = cpp_core::automation::parse_cli(argc, argv);
  auto local = run({"git", "rev-parse", "--local-env-vars"});
  std::istringstream vars{local.stdout_str};
  std::string var;
  std::vector<std::string> unset;
  while (vars >> var) {
    if (var != "GIT_CONFIG_COUNT" && var != "GIT_CONFIG_PARAMETERS") {
      unsetenv(var.c_str());
    }
  }
  if (cpp_core::automation::env_or("HK", "1") == "0") {
    std::fputs("FAIL git-hooks-effective: HK=0 disables the managed hk hooks\n",
               stderr);
    return 1;
  }

  std::string config_dir =
      cpp_core::automation::env_or("CPP_CORE_MISE_CONFIG_DIR", "");
  bool all_worktrees = false;
  std::vector<std::string> seeds;
  for (std::size_t i = 0; i < args.positionals.size(); ++i) {
    if (args.positionals[i] == "--config-dir" &&
        i + 1 < args.positionals.size()) {
      config_dir = args.positionals[++i];
    } else if (args.positionals[i] == "--all-worktrees") {
      all_worktrees = true;
    } else {
      seeds.push_back(args.positionals[i]);
    }
  }
  if (config_dir.empty()) {
    config_dir = cpp_core::automation::env_or("HOME", "") + "/.config/mise";
  }

  auto managed = run({"mise", "-C", "/", "config", "get", "--file",
                      config_dir + "/conf.d/dotfiles.toml",
                      "dotfiles.\"~/.gitconfig/hk\".block"});
  if (access((config_dir + "/assets/hooks/review-receipt.py").c_str(), R_OK) !=
      0) {
    std::fputs(
        "FAIL git-hooks-effective: cannot read the managed review-pre-push "
        "hook\n",
        stderr);
    return 1;
  }
  auto managed_text = managed.stdout_str;

  auto current_checkout = [&]() -> std::string {
    auto top = run({"git", "rev-parse", "--show-toplevel"});
    if (top.exit_code == 0) {
      return trim(top.stdout_str);
    }
    cpp_core::automation::process_spec spec;
    spec.argv = {"git", "rev-parse", "--show-toplevel"};
    spec.set_env = {{"LC_ALL", "C"}};
    auto reason = trim(cpp_core::automation::run(spec).stderr_str);
    if (reason.starts_with("fatal: not a git repository (")) {
      auto parent = fs::current_path().string();
      while (!parent.empty()) {
        auto git_path = parent + "/.git";
        if (fs::exists(git_path) || fs::is_symlink(git_path)) {
          auto msg = shorten_home("FAIL git-hooks-effective: cannot resolve " +
                                  git_path);
          std::fprintf(stderr, "%s\n", msg.c_str());
          std::exit(1);
        }
        auto slash = parent.rfind('/');
        parent = slash == std::string::npos ? "" : parent.substr(0, slash);
      }
      return {};
    }
    if (reason.starts_with(
            "fatal: this operation must be run in a work tree")) {
      auto inside = run({"git", "rev-parse", "--is-inside-git-dir"});
      if (trim(inside.stdout_str) == "true") {
        return {};
      }
    }
    std::fputs(
        "FAIL git-hooks-effective: cannot resolve the current checkout\n",
        stderr);
    std::exit(1);
  };

  if (seeds.empty()) {
    auto top = current_checkout();
    if (!top.empty()) {
      seeds.push_back(top);
    }
    if (cpp_core::automation::env_or("DOTFILES_DOCTOR_SCOPE", "full") !=
        "repo") {
      for (char const* root : {"/project", "/workspace"}) {
        if (top != root && fs::exists(std::string{root} + "/.git")) {
          seeds.emplace_back(root);
        }
      }
    }
  }

  auto start = fs::current_path();
  std::vector<std::string> seen{""};
  int count = 0;
  for (auto const& seed : seeds) {
    std::vector<std::string> dirs;
    if (all_worktrees) {
      auto listed = run({"git", "worktree", "list", "--porcelain", "-z"}, seed);
      if (listed.exit_code != 0) {
        return 1;
      }
      std::string field;
      std::string dir;
      for (char ch : listed.stdout_str) {
        if (ch != '\0') {
          field.push_back(ch);
          continue;
        }
        if (field.starts_with("worktree ")) {
          dir = field.substr(9);
        } else if (field == "bare") {
          auto inside = run({"git", "rev-parse", "--is-inside-git-dir"}, dir);
          if (trim(inside.stdout_str) == "true") {
            dir.clear();
          }
        }
        if (field.empty() && !dir.empty()) {
          dirs.push_back(dir);
        }
        field.clear();
      }
    } else {
      dirs.push_back(seed);
    }
    for (auto const& dir : dirs) {
      if (all_worktrees && !fs::is_directory(dir)) {
        continue;
      }
      bool duplicate = false;
      for (auto const& prior : seen) {
        if (prior == dir) {
          duplicate = true;
        }
      }
      if (duplicate) {
        continue;
      }
      seen.push_back(dir);
      ++count;
      current_dir() = dir;
      if (chdir(dir.c_str()) != 0) {
        fail("not a Git worktree");
        continue;
      }

      auto version = trim(run({"git", "--version"}).stdout_str);
      std::regex version_re{R"(^git version ([0-9]+)\.([0-9]+))"};
      std::smatch match;
      if (!std::regex_search(version, match, version_re) ||
          std::stoi(match[1]) < 2 ||
          (std::stoi(match[1]) == 2 && std::stoi(match[2]) < 54)) {
        fail("config-based hooks require Git 2.54+ (found " + version + ")");
        if (chdir(start.c_str()) != 0) {
          return 1;
        }
        continue;
      } else if (trim(run({"git", "rev-parse", "--is-inside-work-tree"})
                          .stdout_str) != "true") {
        fail("not a Git worktree");
      } else {
        for (auto const& hook :
             {std::string{"hk-pre-commit"}, std::string{"hk-pre-push"},
              std::string{"review-pre-push"}}) {
          auto event = hook.substr(hook.find('-') + 1);
          auto listed = run({"git", "hook", "list", "--show-scope", event});
          std::regex hook_re{"(global|system)\t" + hook};
          if (listed.exit_code != 0 ||
              !std::regex_search(listed.stdout_str, hook_re)) {
            fail("no enabled global " + hook);
            continue;
          }
          auto expected = run({"git", "config", "--file", "-", "--get",
                               "hook." + hook + ".command"},
                              std::nullopt, managed_text);
          auto actual =
              run({"git", "config", "--get", "hook." + hook + ".command"});
          if (expected.exit_code != 0 || actual.exit_code != 0 ||
              trim(actual.stdout_str) != trim(expected.stdout_str)) {
            fail(hook + " command differs from the managed global hook");
          }
        }
        auto keys = run({"bash", "-c",
                         "git config --show-scope --name-only --list | awk "
                         "'$1 ~ /^(local|worktree)$/ && $2 ~ "
                         "/^(hook\\.|core\\.hookspath$)/ {print $2}'"});
        if (keys.exit_code != 0) {
          fail("cannot read Git configuration");
        } else if (!trim(keys.stdout_str).empty()) {
          auto text = trim(keys.stdout_str);
          for (char& ch : text) {
            if (ch == '\n') {
              ch = ' ';
            }
          }
          fail("repo-local keys override the managed hooks: " + text);
        }

        if (!fs::is_regular_file("hk.pkl") &&
            !fs::is_regular_file(".config/hk.pkl")) {
          missing("no hk.pkl or .config/hk.pkl");
        } else {
          cpp_core::automation::process_spec skip;
          skip.argv = {
              "bash", "-c",
              "NO_COLOR=1 hk config dump --json | jq -ers 'select(length "
              "== 1) | .[0].skip_hooks | select(type == \"array\") | \" "
              "\" + join(\" \") + \" \"'"};
          skip.set_env = {{"NO_COLOR", "1"}};
          auto skipped = cpp_core::automation::run(skip);
          if (skipped.exit_code != 0) {
            auto detail = shorten_home(skipped.stdout_str + skipped.stderr_str);
            fail("cannot load hk settings (run hk validate in this checkout)");
            (void)detail;
          } else {
            auto skipped_line = last_line(skipped.stdout_str);
            for (char const* event : {"pre-commit", "pre-push"}) {
              if (skipped_line.find(std::string{" "} + event + " ") !=
                  std::string::npos) {
                fail(std::string{"hk skips "} + event);
                continue;
              }
              cpp_core::automation::process_spec plan;
              plan.argv = {"bash", "-c",
                           std::string{"NO_COLOR=1 hk run "} + event +
                               " --plan --json --from-ref HEAD --to-ref "
                               "0000000000000000000000000000000000000000 "
                               "</dev/null | jq -ers --arg event " +
                               event +
                               " 'select(length == 1) | .[0] | select(.hook == "
                               "$event) | .steps | select(type == \"array\") | "
                               "if length == 0 then \"empty\" elif any(.[]; "
                               ".status == \"included\" or any(.reasons[]; "
                               ".kind == \"filter_no_match\")) then \"active\" "
                               "else \"disabled\" end'"};
              auto planned = cpp_core::automation::run(plan);
              auto verdict = last_line(planned.stdout_str + planned.stderr_str);
              if (planned.exit_code == 0) {
                if (verdict == "empty") {
                  missing(std::string{"hk "} + event + " has no steps");
                } else if (verdict != "active") {
                  fail(std::string{"hk "} + event + " has no enabled steps");
                }
              } else if ((planned.stdout_str + planned.stderr_str)
                             .find(std::string{"Hook '"} + event +
                                   "' not found") != std::string::npos) {
                missing(std::string{"hk defines no "} + event + " hook");
              } else {
                fail(std::string{"hk "} + event +
                     " is disabled or cannot be planned (run hk validate in "
                     "this checkout)");
              }
            }
          }
        }
      }
      if (chdir(start.c_str()) != 0) {
        return 1;
      }
    }
  }
  if (count == 0) {
    std::puts("SKIP: not inside a Git worktree");
  } else {
    std::printf("git-hooks-effective: checked %d checkout(s), %d warning(s)\n",
                count, g_warnings);
  }
  return g_failed;
}
