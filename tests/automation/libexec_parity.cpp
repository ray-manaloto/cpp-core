// Parity for the phase-2 libexec helpers.

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "cpp-core/automation/process.hpp"

namespace fs = std::filesystem;
using cpp_core::automation::process_spec;
using cpp_core::automation::run;

static int g_fails = 0;

static auto invoke(std::vector<std::string> argv,
                   std::vector<std::pair<std::string, std::string>> env = {})
    -> cpp_core::automation::process_result {
  process_spec spec;
  spec.argv = std::move(argv);
  spec.set_env = std::move(env);
  return run(spec);
}

static auto same(char const* name,
                 cpp_core::automation::process_result const& a,
                 cpp_core::automation::process_result const& b) -> void {
  if (a.exit_code != b.exit_code || a.stdout_str != b.stdout_str ||
      a.stderr_str != b.stderr_str) {
    std::fprintf(stderr,
                 "PARITY FAIL %s\n  orig rc=%d cpp rc=%d\n  orig out=[%s]\n  "
                 "cpp out=[%s]\n  orig err=[%s]\n  cpp err=[%s]\n",
                 name, a.exit_code, b.exit_code, a.stdout_str.c_str(),
                 b.stdout_str.c_str(), a.stderr_str.c_str(),
                 b.stderr_str.c_str());
    ++g_fails;
  } else {
    std::printf("parity ok: %s\n", name);
  }
}

static void write_exe(fs::path const& path, std::string const& body) {
  std::ofstream out{path};
  out << body;
  out.close();
  fs::permissions(path, fs::perms::owner_all);
}

int main(int argc, char** argv) {
  if (argc != 5) {
    std::fputs(
        "usage: libexec-parity <orig-dir> <guest> <draft-gh> <ship-git>\n",
        stderr);
    return 2;
  }
  fs::path orig = argv[1];
  fs::path guest = argv[2];
  fs::path draft = argv[3];
  fs::path ship_git = argv[4];
  auto tmp = fs::temp_directory_path() /
             ("cpp-core-libexec-" + std::to_string(getpid()));
  fs::create_directories(tmp);

  auto orig_unknown =
      invoke({"bash", (orig / "remote-legs-guest.sh").string(), "nope"});
  auto cpp_unknown = invoke({guest.string(), "nope"});
  same("remote-legs unknown subcommand", orig_unknown, cpp_unknown);

  auto home = tmp / "home";
  fs::create_directories(home / ".cache" / "gate-remote.abcd1234");
  auto orig_clean = invoke({"bash", (orig / "remote-legs-guest.sh").string(),
                            "clean", ".cache/gate-remote.abcd1234"},
                           {{"HOME", home.string()}});
  bool orig_gone = !fs::exists(home / ".cache" / "gate-remote.abcd1234");
  fs::create_directories(home / ".cache" / "gate-remote.abcd1234");
  auto cpp_clean =
      invoke({guest.string(), "clean", ".cache/gate-remote.abcd1234"},
             {{"HOME", home.string()}});
  bool cpp_gone = !fs::exists(home / ".cache" / "gate-remote.abcd1234");
  same("remote-legs clean", orig_clean, cpp_clean);
  if (!orig_gone || !cpp_gone) {
    std::fputs("PARITY FAIL remote-legs clean left the scratch directory\n",
               stderr);
    ++g_fails;
  }

  auto fake_git = tmp / "git";
  write_exe(
      fake_git,
      "#!/bin/sh\nprintf 'git:%s\\n' \"$*\"\nprintf 'path:%s\\n' \"$PATH\"\n");
  auto adapter = tmp / "adapter";
  fs::create_directories(adapter);
  std::vector<std::pair<std::string, std::string>> git_env{
      {"DOTFILES_PR_SHIP_REAL_GIT", fake_git.string()},
      {"DOTFILES_PR_SHIP_ADAPTER_DIR", adapter.string()},
      {"PATH", adapter.string() + ":/usr/bin:/bin"},
      {"HOME", home.string()}};
  auto orig_git =
      invoke({"python3", (orig / "pr-ship-git").string(), "status"}, git_env);
  auto cpp_git = invoke({ship_git.string(), "status"}, git_env);
  same("pr-ship git passthrough", orig_git, cpp_git);

  auto fake_gh = tmp / "gh";
  write_exe(fake_gh, "#!/bin/sh\nprintf 'gh:%s\\n' \"$*\"\n");
  std::vector<std::pair<std::string, std::string>> gh_env{
      {"DOTFILES_DRAFT_GH", fake_gh.string()},
      {"DOTFILES_DRAFT_ADAPTER", adapter.string()},
      {"DOTFILES_DRAFT_PARENT", "1"},
      {"PATH", adapter.string() + ":/usr/bin:/bin"}};
  auto orig_gh = invoke(
      {"python3", (orig / "pr-draft-gh").string(), "pr", "list"}, gh_env);
  auto cpp_gh = invoke({draft.string(), "pr", "list"}, gh_env);
  same("pr-draft gh passthrough", orig_gh, cpp_gh);

  auto parent = std::to_string(getpid());
  write_exe(fake_gh,
            "#!/bin/sh\n"
            "if [ \"$1\" = pr ] && [ \"$2\" = view ]; then\n"
            "  printf '%s\\n' "
            "'{\"number\":7,\"isDraft\":false,\"isCrossRepository\":false,"
            "\"headRefOid\":\"abc\"}'\n"
            "  exit 0\n"
            "fi\n"
            "printf 'gh:%s\\n' \"$*\"\n");
  gh_env[2].second = parent;
  gh_env.push_back({"DOTFILES_DRAFT_HEAD", "abc"});
  gh_env.push_back({"DOTFILES_GRAPHIFY_ASKED", (tmp / "asked").string()});
  auto orig_view = invoke({"python3", (orig / "pr-draft-gh").string(), "pr",
                           "view", "7", "-R", "owner/repo", "--json", "number"},
                          gh_env);
  auto cpp_view = invoke({draft.string(), "pr", "view", "7", "-R", "owner/repo",
                          "--json", "number"},
                         gh_env);
  same("pr-draft gh view", orig_view, cpp_view);

  auto slots = tmp / "slots";
  fs::create_directories(slots);
  auto lock_path = slots / "s1.lock";
  int lock_fd = open(lock_path.c_str(), O_CREAT | O_RDWR, 0600);
  flock(lock_fd, LOCK_EX);
  git_env.push_back({"DOTFILES_PR_SHIPKIT_PID", parent});
  git_env.push_back({"DOTFILES_PR_SHIP_REPO", "/repo"});
  git_env.push_back({"DOTFILES_PR_SHIP_BRANCH", "wt/topic"});
  git_env.push_back({"DOTFILES_GATE_HELD", "s1:" + std::to_string(lock_fd)});
  git_env.push_back({"DOTFILES_GATE_SLOTS_DIR", slots.string()});
  auto orig_push =
      invoke({"python3", (orig / "pr-ship-git").string(), "-C", "/repo", "push",
              "origin", "HEAD:refs/heads/wt/topic"},
             git_env);
  flock(lock_fd, LOCK_EX);
  auto cpp_push = invoke({ship_git.string(), "-C", "/repo", "push", "origin",
                          "HEAD:refs/heads/wt/topic"},
                         git_env);
  same("pr-ship git direct push", orig_push, cpp_push);
  close(lock_fd);

  fs::remove_all(tmp);
  if (g_fails != 0) {
    std::fprintf(stderr, "%d parity checks failed\n", g_fails);
    return 1;
  }
  std::puts("all libexec parity checks passed");
  return 0;
}
