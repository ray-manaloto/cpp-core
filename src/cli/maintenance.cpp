// C++ conversion of dotfiles-v2
// unix/home/.config/mise/lib/maintenance-containers.sh Usage:
//   cpp-core-maintenance host-role <caller>
//   cpp-core-maintenance run-local-docker <role> <limit> <docker args...>
//   cpp-core-maintenance wait-for-thaw <role> <name>
//   cpp-core-maintenance run-container-checks <task> <description> <timeout>
//   <role> -- <check command...>
//   cpp-core-maintenance past-a-freeze <role> <name> -- <command...>

#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>  // NOLINT(build/c++17)
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "cpp-core/automation/cli.hpp"
#include "cpp-core/automation/process.hpp"

static auto trim(std::string text) -> std::string {
  while (!text.empty() &&
         (text.back() == '\n' || text.back() == '\r' || text.back() == ' ')) {
    text.pop_back();
  }
  return text;
}

static auto docker_argv(std::string const& role, std::string const& limit,
                        std::vector<std::string> const& args)
    -> std::vector<std::string> {
  std::string ctx = role == "mac" ? "desktop-linux" : "default";
  std::vector<std::string> argv{
      "timeout", "--kill-after=30",   limit,    "env",
      "-u",      "DOCKER_HOST",       "-u",     "DOCKER_CONTEXT",
      "-u",      "DOCKER_TLS_VERIFY", "-u",     "DOCKER_CERT_PATH",
      "-u",      "DOCKER_CONFIG",     "docker", "--context",
      ctx};
  argv.insert(argv.end(), args.begin(), args.end());
  return argv;
}

static auto run_docker(std::string const& role, std::string const& limit,
                       std::vector<std::string> const& args, bool inherit)
    -> cpp_core::automation::process_result {
  cpp_core::automation::process_spec spec;
  spec.argv = docker_argv(role, limit, args);
  spec.inherit_stdio = inherit;
  return cpp_core::automation::run(spec);
}

static auto wait_for_thaw(std::string const& role, std::string const& name)
    -> int {
  int tries = 0;
  while (true) {
    auto paused = run_docker(
        role, "60", {"inspect", "--format", "{{.State.Paused}}", name}, false);
    auto value = paused.exit_code == 0 ? trim(paused.stdout_str) : "";
    if (value == "false") {
      return 0;
    }
    if (value != "true") {
      std::fprintf(stderr,
                   "cannot tell whether %s is paused: docker inspect answered "
                   "neither true nor false\n",
                   name.c_str());
      return 1;
    }
    if (tries++ >= 24) {
      std::fprintf(stderr, "%s is still paused after two minutes\n",
                   name.c_str());
      return 1;
    }
    sleep(5);
  }
}

int main(int argc, char** argv) {
  auto args = cpp_core::automation::parse_cli(argc, argv);
  if (args.positionals.size() == 2 && args.positionals[0] == "host-role") {
    auto self = std::filesystem::path{args.program}.parent_path() /
                "cpp-core-host-role";
    cpp_core::automation::exec_or_exit({self.string(), args.positionals[1]});
  }
  if (args.positionals.size() >= 3 &&
      args.positionals[0] == "run-local-docker") {
    std::vector<std::string> rest(args.positionals.begin() + 3,
                                  args.positionals.end());
    auto result =
        run_docker(args.positionals[1], args.positionals[2], rest, true);
    return result.exit_code;
  }
  if (args.positionals.size() == 3 && args.positionals[0] == "wait-for-thaw") {
    return wait_for_thaw(args.positionals[1], args.positionals[2]);
  }
  if (args.positionals.size() >= 5 && args.positionals[0] == "past-a-freeze") {
    auto role = args.positionals[1];
    auto name = args.positionals[2];
    std::size_t cmd_at = 3;
    if (args.positionals[cmd_at] == "--") {
      ++cmd_at;
    }
    if (wait_for_thaw(role, name) != 0) {
      return 1;
    }
    std::vector<std::string> command(
        args.positionals.begin() + static_cast<std::ptrdiff_t>(cmd_at),
        args.positionals.end());
    cpp_core::automation::process_spec spec;
    spec.argv = command;
    auto ran = cpp_core::automation::run(spec);
    std::fputs(ran.stdout_str.c_str(), stdout);
    std::fputs(ran.stderr_str.c_str(), stderr);
    if (ran.exit_code == 1 &&
        ran.stderr_str.find("Error response from daemon: ") !=
            std::string::npos &&
        ran.stderr_str.find(" is paused, unpause the container before exec") !=
            std::string::npos) {
      if (wait_for_thaw(role, name) != 0) {
        return 1;
      }
      spec.inherit_stdio = true;
      return cpp_core::automation::run(spec).exit_code;
    }
    return ran.exit_code;
  }
  if (args.positionals.size() >= 6 &&
      args.positionals[0] == "run-container-checks") {
    auto const& task = args.positionals[1];
    auto const& description = args.positionals[2];
    auto const& timeout_s = args.positionals[3];
    auto const& role = args.positionals[4];
    std::size_t cmd_at = 5;
    if (args.positionals.size() > 5 && args.positionals[5] == "--") {
      cmd_at = 6;
    }
    if (role != "pc" && role != "mac") {
      return 0;
    }
    if (!cpp_core::automation::find_in_path("docker")) {
      if (role == "pc") {
        std::fprintf(stderr, "FAIL: %s: docker not found on pc\n",
                     task.c_str());
        return 1;
      }
      std::printf("SKIP: %s: docker not installed on %s\n", task.c_str(),
                  role.c_str());
      return 0;
    }
    auto listed = run_docker(
        role, "60",
        {"ps", "--filter", "status=running", "--filter", "status=paused",
         "--format", "{{.Names}}|{{.Label \"io.dotfiles-v2.project\"}}"},
        false);
    if (listed.exit_code != 0) {
      auto text = trim(listed.stdout_str + listed.stderr_str);
      if (role == "mac") {
        std::printf("SKIP: %s: Docker Desktop not reachable on mac (%s)\n",
                    task.c_str(), text.c_str());
        return 0;
      }
      std::fprintf(stderr,
                   "FAIL: %s: cannot list running containers on pc (%s)\n",
                   task.c_str(), text.c_str());
      return 1;
    }
    std::vector<std::string> containers;
    std::istringstream rows{listed.stdout_str};
    std::string row;
    while (std::getline(rows, row)) {
      auto bar = row.find('|');
      auto name = bar == std::string::npos ? row : row.substr(0, bar);
      auto label = bar == std::string::npos ? "" : row.substr(bar + 1);
      if (name.empty()) {
        continue;
      }
      if (name == "dotfiles-v2") {
        containers.push_back(name);
      } else if (name.starts_with("proj-") &&
                 name.find("-candidate-") == std::string::npos &&
                 name.find("-failed-") == std::string::npos && !label.empty()) {
        containers.push_back(name);
      }
    }
    std::sort(containers.begin(), containers.end());
    if (containers.empty()) {
      std::printf("%s: no running dotfiles-v2 or proj-* containers on %s\n",
                  task.c_str(), role.c_str());
      return 0;
    }
    int failed = 0;
    std::vector<std::string> check(
        args.positionals.begin() + static_cast<std::ptrdiff_t>(cmd_at),
        args.positionals.end());
    for (auto const& name : containers) {
      if (cpp_core::automation::env_or("usage_dry_run", "false") == "true") {
        std::printf("DRY-RUN: would run %s in container %s (timeout %ss)\n",
                    description.c_str(), name.c_str(), timeout_s.c_str());
        continue;
      }
      std::printf("=== %s [container:%s] (timeout %ss) ===\n", task.c_str(),
                  name.c_str(), timeout_s.c_str());
      if (wait_for_thaw(role, name) != 0) {
        failed = 1;
        continue;
      }
      std::vector<std::string> cmd = check;
      for (auto& part : cmd) {
        if (part == "{}") {
          part = name;
        }
      }
      cpp_core::automation::process_spec spec;
      spec.argv = cmd;
      spec.inherit_stdio = true;
      auto ran = cpp_core::automation::run(spec);
      if (ran.exit_code != 0) {
        auto inspect = run_docker(
            role, "60", {"inspect", "--format", "{{.State.Running}}", name},
            false);
        auto text = trim(inspect.stdout_str + inspect.stderr_str);
        if (inspect.exit_code == 0 && trim(inspect.stdout_str) == "false") {
          std::printf("SKIP: %s [container:%s] stopped before check finished\n",
                      task.c_str(), name.c_str());
        } else if (inspect.exit_code != 0 &&
                   (text.find("No such container") != std::string::npos ||
                    text.find("No such object") != std::string::npos)) {
          std::printf("SKIP: %s [container:%s] removed before check finished\n",
                      task.c_str(), name.c_str());
        } else if (inspect.exit_code != 0) {
          std::fprintf(stderr,
                       "FAIL: %s [container:%s] (rc=%d; docker inspect failed "
                       "rc=%d: %s)\n",
                       task.c_str(), name.c_str(), ran.exit_code,
                       inspect.exit_code, text.c_str());
          failed = 1;
        } else {
          std::fprintf(stderr, "FAIL: %s [container:%s] (rc=%d)\n",
                       task.c_str(), name.c_str(), ran.exit_code);
          failed = 1;
        }
      }
    }
    return failed;
  }
  std::fputs(
      "usage: cpp-core-maintenance host-role|run-local-docker|wait-for-thaw|"
      "run-container-checks|past-a-freeze ...\n",
      stderr);
  return 2;
}
