// C++ conversion of dotfiles-v2 tasks/lib/pc-host.sh
// Usage: cpp-core-pc-host on-host
//        cpp-core-pc-host run <ssh-host> <command...>

#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

#include "cpp-core/automation/cli.hpp"
#include "cpp-core/automation/process.hpp"

static auto on_host() -> bool {
  auto env = cpp_core::automation::env_or("MISE_ENV", "");
  auto padded = "," + env + ",";
  return padded.find(",pc,") != std::string::npos;
}

int main(int argc, char** argv) {
  auto args = cpp_core::automation::parse_cli(argc, argv);
  if (args.positionals.size() == 1 && args.positionals[0] == "on-host") {
    return on_host() ? 0 : 1;
  }
  if (args.positionals.size() >= 3 && args.positionals[0] == "run") {
    auto const& host = args.positionals[1];
    std::vector<std::string> cmd(args.positionals.begin() + 2,
                                 args.positionals.end());
    if (host == "pc" && on_host()) {
      cpp_core::automation::process_spec spec;
      spec.argv = {"env"};
      if (char** env = environ; env != nullptr) {
        for (char** p = env; *p != nullptr; ++p) {
          std::string entry{*p};
          auto eq = entry.find('=');
          auto name = eq == std::string::npos ? entry : entry.substr(0, eq);
          if (name.starts_with("MISE_") || name.starts_with("FNOX_") ||
              name.starts_with("DOPPLER_")) {
            spec.argv.push_back("-u");
            spec.argv.push_back(name);
          }
        }
      }
      spec.argv.emplace_back("MISE_ENV=linux,pc");
      spec.argv.insert(spec.argv.end(), cmd.begin(), cmd.end());
      spec.cwd = cpp_core::automation::env_or("HOME", "/");
      spec.inherit_stdio = true;
      return cpp_core::automation::run(spec).exit_code;
    }
    cpp_core::automation::process_spec spec;
    spec.argv = {"ssh", "-o", "BatchMode=yes", "--", host};
    spec.argv.insert(spec.argv.end(), cmd.begin(), cmd.end());
    spec.inherit_stdio = true;
    return cpp_core::automation::run(spec).exit_code;
  }
  std::fputs("usage: cpp-core-pc-host on-host | run <ssh-host> <command...>\n",
             stderr);
  return 2;
}
