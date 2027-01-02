// C++ conversion of dotfiles-v2 libexec/gate/remote-legs-guest.sh
// Guest half of the remote gate legs.

#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>  // NOLINT(build/c++17)
#include <fstream>
#include <regex>
#include <string>
#include <vector>

#include "cpp-core/automation/cli.hpp"
#include "cpp-core/automation/process.hpp"

namespace fs = std::filesystem;
using cpp_core::automation::process_spec;
using cpp_core::automation::run;

namespace {

auto scratch_ok(std::string const& scratch) -> bool {
  static std::regex const pattern{R"(^\.cache/gate-remote\.[a-zA-Z0-9]{8}$)"};
  return std::regex_match(scratch, pattern);
}

auto git(std::vector<std::string> args, std::string const& dir = {})
    -> cpp_core::automation::process_result {
  process_spec spec;
  spec.argv = {"git"};
  if (!dir.empty()) {
    spec.argv.push_back("-C");
    spec.argv.push_back(dir);
  }
  spec.argv.insert(spec.argv.end(), args.begin(), args.end());
  return run(spec);
}

auto trim(std::string text) -> std::string {
  while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
    text.pop_back();
  }
  return text;
}

auto now_secs() -> long long {
  return std::chrono::duration_cast<std::chrono::seconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

void note(fs::path const& result, std::string const& key,
          std::string const& value) {
  std::ofstream out{result, std::ios::app};
  out << key << '=' << value << '\n';
}

auto read_file(fs::path const& path) -> std::string {
  std::ifstream in{path};
  if (!in) {
    return {};
  }
  return std::string{std::istreambuf_iterator<char>{in}, {}};
}

}  // namespace

int main(int argc, char** argv) {
  auto args = cpp_core::automation::parse_cli(argc, argv);
  if (args.positionals.empty()) {
    std::fputs("remote-legs-guest: subcommand required\n", stderr);
    return 1;
  }
  auto const& sub = args.positionals[0];

  if (sub == "prepare") {
    if (args.positionals.size() < 4) {
      return 1;
    }
    auto const& scratch = args.positionals[1];
    auto const& head = args.positionals[2];
    auto const& basis = args.positionals[3];
    if (!scratch_ok(scratch)) {
      return 1;
    }
    fs::current_path(scratch);
    auto seed =
        git({"rev-parse", "--show-toplevel"},
            std::string{std::getenv("HOME") ? std::getenv("HOME") : ""} +
                "/.config/mise");
    if (seed.exit_code == 0) {
      git({"clone", "-q", "--shared", "--no-checkout", trim(seed.stdout_str),
           "repo"});
    } else {
      git({"init", "-q", "repo"});
    }
    fs::current_path("repo");
    git({"remote", "remove", "origin"});
    git({"remote", "add", "origin",
         "https://github.com/ray-manaloto/dotfiles-v2.git"});
    process_spec fetch;
    fetch.argv = {"git",    "fetch",
                  "-q",     "--no-tags",
                  "origin", "refs/heads/main:refs/remotes/origin/main"};
    fetch.set_env = {{"GIT_TERMINAL_PROMPT", "0"}};
    fetch.timeout = std::chrono::milliseconds{120000};
    if (run(fetch).exit_code != 0) {
      std::fputs("remote-legs: main fetch failed; checking available objects\n",
                 stderr);
    }
    std::string transfer = "full";
    if (git({"cat-file", "-e", head + "^{commit}"}).exit_code == 0) {
      transfer = "cached";
    } else if (basis != "none" &&
               git({"cat-file", "-e", basis + "^{commit}"}).exit_code == 0) {
      git({"update-ref", "refs/gate/basis", basis});
      transfer = "range";
    }
    std::printf("%s\n", transfer.c_str());
    return 0;
  }

  if (sub == "run") {
    if (args.positionals.size() < 6) {
      return 1;
    }
    auto const& scratch = args.positionals[1];
    auto const& head = args.positionals[2];
    auto const& skip_steps = args.positionals[3];
    auto const& basis = args.positionals[4];
    auto const& focus = args.positionals[5];
    if (!scratch_ok(scratch)) {
      return 1;
    }
    fs::current_path(scratch);
    fs::create_directories("results");
    auto result = fs::absolute("results/result.txt");
    {
      std::ofstream clear{result};
    }
    if (fs::exists("head.bundle")) {
      git({"fetch", "-q", "../head.bundle", "HEAD"}, "repo");
    }
    git({"checkout", "-q", "--detach", head}, "repo");
    fs::current_path("repo");
    auto head_now = trim(git({"rev-parse", "HEAD"}).stdout_str);
    if (head_now != head) {
      return 1;
    }
    note(result, "head", head);
    if (git({"rev-parse", "-q", "--verify", "refs/remotes/origin/main"})
                .exit_code != 0 &&
        basis != "none" &&
        git({"cat-file", "-e", basis + "^{commit}"}).exit_code == 0) {
      git({"update-ref", "refs/remotes/origin/main", basis});
    }

    auto cwd = fs::current_path();
    setenv("MISE_CONFIG_DIR", (cwd / "unix/home/.config/mise").c_str(), 1);
    setenv("MISE_TRUSTED_CONFIG_PATHS", cwd.c_str(), 1);
    setenv("MISE_YES", "1", 1);
    setenv("MISE_CEILING_PATHS", cwd.parent_path().c_str(), 1);
    setenv("MISE_AUTO_INSTALL", "0", 1);
    setenv("MISE_NOT_FOUND_AUTO_INSTALL", "0", 1);
    for (char const* name :
         {"MISE_GLOBAL_CONFIG_FILE", "MISE_CONFIG_FILE", "PYTEST_ADDOPTS",
          "PYTEST_PLUGINS", "HK_SKIP_STEP", "HK_SKIP_STEPS", "HK_SKIP_HOOK",
          "HK_SKIP_HOOKS", "HK_EXCLUDE", "HK_FILE", "DOTFILES_DOCTOR_SCOPE",
          "CI", "DOTFILES_PYTEST_BASIS"}) {
      unsetenv(name);
    }
    if (focus != "none") {
      setenv("DOTFILES_PYTEST_BASIS", focus.c_str(), 1);
    }
    if (std::getenv("MISE_DATA_DIR") == nullptr) {
      auto data =
          std::getenv("XDG_DATA_HOME")
              ? fs::path{std::getenv("XDG_DATA_HOME")} / "mise"
              : fs::path{std::getenv("HOME") ? std::getenv("HOME") : ""} /
                    ".local/share/mise";
      setenv("MISE_DATA_DIR", data.c_str(), 1);
    }
    if (std::getenv("MISE_CACHE_DIR") == nullptr) {
      auto cache =
          std::getenv("XDG_CACHE_HOME")
              ? fs::path{std::getenv("XDG_CACHE_HOME")} / "mise"
              : fs::path{std::getenv("HOME") ? std::getenv("HOME") : ""} /
                    ".cache/mise";
      setenv("MISE_CACHE_DIR", cache.c_str(), 1);
    }
    fs::create_directories("../install-home");

    auto t0 = now_secs();
    process_spec prep;
    prep.argv = {"bash", "-c",
                 "env -u XDG_CONFIG_HOME -u XDG_DATA_HOME -u XDG_STATE_HOME -u "
                 "XDG_CACHE_HOME "
                 "CARGO_HOME=\"${CARGO_HOME:-$HOME/.cargo}\" "
                 "RUSTUP_HOME=\"${RUSTUP_HOME:-$HOME/.rustup}\" "
                 "HOME=\"$PWD/../install-home\" mise install --locked && "
                 "mise exec -- mise deps uv && mise exec -- mise deps bun"};
    prep.stdin_str = "";
    auto prep_result = run(prep);
    int prep_rc = prep_result.exit_code;
    {
      std::ofstream log{"../results/prep.log"};
      log << prep_result.stdout_str << prep_result.stderr_str;
    }
    note(result, "prep_rc", std::to_string(prep_rc));
    note(result, "prep_secs", std::to_string(now_secs() - t0));
    if (prep_rc != 0) {
      return 0;
    }

    process_spec plan;
    plan.argv = {"mise",  "exec",  "--",     "hk",
                 "check", "--all", "--plan", "--json"};
    plan.set_env = {{"HK_SKIP_STEPS", skip_steps}};
    plan.stdin_str = "";
    auto plan_result = run(plan);
    {
      std::ofstream out{"../results/plan.json"};
      out << plan_result.stdout_str;
      std::ofstream err{"../results/plan.err"};
      err << plan_result.stderr_str;
    }
    if (plan_result.exit_code != 0) {
      note(result, "plan_rc", std::to_string(plan_result.exit_code));
    }
    for (auto const& key : {"exclude", "skip_hooks"}) {
      process_spec cfg;
      cfg.argv = {"mise", "exec", "--", "hk", "config", "get", key, "--json"};
      cfg.stdin_str = "";
      auto cfg_result = run(cfg);
      std::ofstream out{std::string{"../results/"} + key + ".json"};
      out << cfg_result.stdout_str;
    }

    t0 = now_secs();
    process_spec hk;
    hk.argv = {"mise",  "run",   "gate:slot",   "--",
               "mise",  "exec",  "--",          "hk",
               "check", "--all", "--junit-xml", "../results/hk.xml"};
    hk.set_env = {{"HK_SKIP_STEPS", skip_steps}};
    hk.stdin_str = "";
    auto hk_result = run(hk);
    {
      std::ofstream log{"../results/hk.log"};
      log << hk_result.stdout_str << hk_result.stderr_str;
    }
    note(result, "hk_rc", std::to_string(hk_result.exit_code));
    note(result, "hk_secs", std::to_string(now_secs() - t0));

    bool baseline =
        git({"rev-parse", "-q", "--verify", "refs/remotes/origin/main"})
                .exit_code == 0 &&
        git({"merge-base", "HEAD", "origin/main"}).exit_code == 0;
    note(result, "baseline", baseline ? "1" : "0");

    t0 = now_secs();
    process_spec doctor;
    doctor.argv = {"mise", "exec", "--", "mise", "doctor", "project"};
    doctor.set_env = {{"DOTFILES_DOCTOR_SCOPE", "repo"}};
    doctor.stdin_str = "";
    auto doctor_result = run(doctor);
    {
      std::ofstream log{"../results/doctor.log"};
      log << doctor_result.stdout_str << doctor_result.stderr_str;
    }
    note(result, "doctor_rc", std::to_string(doctor_result.exit_code));
    note(result, "doctor_secs", std::to_string(now_secs() - t0));

    process_spec status;
    status.argv = {"git", "status", "--porcelain=v1", "--untracked-files=all"};
    auto status_result = run(status);
    {
      std::ofstream err{"../results/status.err"};
      err << status_result.stderr_str;
    }
    auto head_after = trim(git({"rev-parse", "HEAD"}).stdout_str);
    if (status_result.exit_code == 0 && status_result.stdout_str.empty() &&
        head_after == head) {
      note(result, "clean", "1");
    } else {
      note(result, "clean", "0");
      std::ofstream dirty{"../results/dirty.txt"};
      dirty << "status_rc=" << status_result.exit_code << '\n'
            << status_result.stdout_str;
    }
    auto receipt_path = trim(git({"rev-parse", "--path-format=absolute",
                                  "--git-path", "dotfiles-local-pytest-v2"})
                                 .stdout_str);
    note(result, "pytest_receipt", trim(read_file(receipt_path)));
    auto focused_path =
        trim(git({"rev-parse", "--path-format=absolute", "--git-path",
                  "dotfiles-local-pytest-focused-v1"})
                 .stdout_str);
    note(result, "pytest_focused", trim(read_file(focused_path)));
    return 0;
  }

  if (sub == "clean") {
    if (args.positionals.size() < 2) {
      return 1;
    }
    auto const& scratch = args.positionals[1];
    if (!scratch_ok(scratch)) {
      return 1;
    }
    char const* home = std::getenv("HOME");
    if (home == nullptr || home[0] == '\0') {
      return 1;
    }
    fs::remove_all(fs::path{home} / scratch);
    return 0;
  }

  std::fprintf(stderr, "remote-legs-guest: unknown subcommand %s\n",
               sub.c_str());
  return 2;
}
