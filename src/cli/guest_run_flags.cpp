// C++ conversion of dotfiles-v2 tasks/lib/guest-run-flags.sh
// Usage: cpp-core-guest-run-flags <pc|mac|local> [hostname]
// Prints one docker flag per line.

#include <cstdio>
#include <string>
#include <vector>

#include "cpp-core/automation/cli.hpp"

int main(int argc, char** argv) {
  auto args = cpp_core::automation::parse_cli(argc, argv);
  if (args.positionals.empty() || args.positionals.size() > 2) {
    std::fputs("usage: cpp-core-guest-run-flags <pc|mac|local> [hostname]\n",
               stderr);
    return 2;
  }
  auto const& target = args.positionals[0];
  std::vector<std::string> flags{
      "--init",
      "-e",
      "container=docker",
      "--privileged",
      "--security-opt",
      "seccomp=unconfined",
      "--security-opt",
      "apparmor=unconfined",
      "--pid",
      "host",
      "--ipc",
      "host",
      "--network",
      "host",
      "--cgroupns",
      "host",
      "--ulimit",
      "memlock=-1",
      "--ulimit",
      "nofile=1048576",
      "--ulimit",
      "core=-1",
      "--ulimit",
      "rtprio=99",
  };
  if (target == "pc") {
    flags.insert(
        flags.end(),
        {"--mount", "type=bind,src=/sys/kernel/tracing,dst=/sys/kernel/tracing",
         "--mount", "type=bind,src=/sys/kernel/debug,dst=/sys/kernel/debug",
         "--mount", "type=bind,src=/sys/fs/bpf,dst=/sys/fs/bpf", "--mount",
         "type=bind,src=/sys/kernel/btf,dst=/sys/kernel/btf,readonly"});
  } else if (target != "mac" && target != "local") {
    std::fprintf(
        stderr,
        "guest_run_flags: unknown target '%s' (expected pc, mac or local)\n",
        target.c_str());
    return 1;
  }
  if (args.positionals.size() == 2) {
    flags.emplace_back("--hostname");
    flags.push_back(args.positionals[1]);
    flags.emplace_back("--add-host");
    flags.push_back(args.positionals[1] + ":127.0.1.1");
  }
  for (auto const& flag : flags) {
    std::printf("%s\n", flag.c_str());
  }
  return 0;
}
