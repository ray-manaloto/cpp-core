// C++ conversion of dotfiles-v2 libexec/pr-ship/git
// Resolve shipkit's direct Git push and release its validated gate lane.

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <regex>
#include <string>
#include <vector>

namespace {

auto env_or_empty(char const* name) -> std::string {
  char const* value = std::getenv(name);
  return value == nullptr ? std::string{} : std::string{value};
}

auto digits(std::string const& text) -> bool {
  if (text.empty()) {
    return false;
  }
  for (char ch : text) {
    if (ch < '0' || ch > '9') {
      return false;
    }
  }
  return true;
}

auto filtered_path(std::string const& adapter_dir) -> std::string {
  std::string path = env_or_empty("PATH");
  std::string filtered;
  std::string current;
  auto flush = [&]() {
    if (current != adapter_dir) {
      if (!filtered.empty()) {
        filtered.push_back(':');
      }
      filtered += current;
    }
    current.clear();
  };
  for (char ch : path) {
    if (ch == ':') {
      flush();
    } else {
      current.push_back(ch);
    }
  }
  flush();
  return filtered;
}

void apply_child_env(std::string const& adapter_dir) {
  auto path = filtered_path(adapter_dir);
  setenv("PATH", path.c_str(), 1);
  for (char const* name :
       {"DOTFILES_GATE_SHIP_HELD", "DOTFILES_PR_SHIPKIT_PID",
        "DOTFILES_PR_SHIP_REPO", "DOTFILES_PR_SHIP_BRANCH",
        "DOTFILES_PR_SHIP_REAL_GIT", "DOTFILES_PR_SHIP_ADAPTER_DIR",
        "DOTFILES_PR_SHIP_ORIGINAL_PATH"}) {
    unsetenv(name);
  }
}

auto release_inherited_lane() -> bool {
  static std::regex const pattern{R"(^(s(?:[1-9]|1[0-2])):([0-9]+)$)"};
  std::smatch match;
  auto held = env_or_empty("DOTFILES_GATE_HELD");
  if (!std::regex_match(held, match, pattern)) {
    return false;
  }
  auto lane = match[1].str();
  int fd = std::stoi(match[2].str());
  if (fd < 3) {
    return false;
  }
  std::string base = env_or_empty("DOTFILES_GATE_SLOTS_DIR");
  if (base.empty()) {
    base = "~/dev/tmp/gate-slots";
  }
  if (base.starts_with("~/")) {
    char const* home = std::getenv("HOME");
    if (home == nullptr) {
      return false;
    }
    base = std::string{home} + base.substr(1);
  }
  struct stat held_stat{};
  struct stat expected_stat{};
  auto lock = base + "/" + lane + ".lock";
  if (fstat(fd, &held_stat) != 0 || stat(lock.c_str(), &expected_stat) != 0) {
    return false;
  }
  if (held_stat.st_dev != expected_stat.st_dev ||
      held_stat.st_ino != expected_stat.st_ino) {
    return false;
  }
  if (flock(fd, LOCK_UN) != 0) {
    return false;
  }
  std::fprintf(stderr, "pr:ship: released gate lane %s after successful push\n",
               lane.c_str());
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  auto real_git = env_or_empty("DOTFILES_PR_SHIP_REAL_GIT");
  auto adapter_dir = env_or_empty("DOTFILES_PR_SHIP_ADAPTER_DIR");
  auto expected_pid = env_or_empty("DOTFILES_PR_SHIPKIT_PID");
  auto repo = env_or_empty("DOTFILES_PR_SHIP_REPO");
  auto branch = env_or_empty("DOTFILES_PR_SHIP_BRANCH");
  if (real_git.empty() || real_git[0] != '/' ||
      access(real_git.c_str(), X_OK) != 0 || adapter_dir.empty() ||
      adapter_dir[0] != '/') {
    std::fputs(
        "pr:ship git adapter: missing real Git path or adapter directory\n",
        stderr);
    return 127;
  }

  std::vector<std::string> args;
  for (int i = 1; i < argc; ++i) {
    args.emplace_back(argv[i]);
  }
  bool direct = digits(expected_pid) && getppid() == std::stoi(expected_pid) &&
                repo.starts_with("/") && branch.starts_with("wt/") &&
                args.size() == 5 && args[0] == "-C" && args[1] == repo &&
                args[2] == "push" && args[3] == "origin" &&
                args[4] == "HEAD:refs/heads/" + branch;

  apply_child_env(adapter_dir);

  std::vector<char*> cargv;
  cargv.push_back(real_git.data());
  for (auto& arg : args) {
    cargv.push_back(arg.data());
  }
  cargv.push_back(nullptr);

  if (!direct) {
    execv(real_git.c_str(), cargv.data());
    return 127;
  }

  pid_t pid = fork();
  if (pid < 0) {
    return 127;
  }
  if (pid == 0) {
    execv(real_git.c_str(), cargv.data());
    _exit(127);
  }
  int status = 0;
  while (waitpid(pid, &status, 0) < 0) {
  }
  int rc = 1;
  if (WIFEXITED(status)) {
    rc = WEXITSTATUS(status);
  } else if (WIFSIGNALED(status)) {
    rc = 128 + WTERMSIG(status);
  }
  if (rc == 0 && !release_inherited_lane()) {
    std::fputs(
        "pr:ship: push succeeded but gate lane release could not be "
        "confirmed\n",
        stderr);
  }
  return rc;
}
