// C++ conversion of dotfiles-v2 tasks/py/host_check.sh
// Run a live-host doctor check, or report SKIP when DOTFILES_DOCTOR_SCOPE=repo.

#include "cpp-core/automation/cli.hpp"
#include "cpp-core/automation/process.hpp"

#include <cstdio>
#include <string>
#include <vector>

int main(int argc, char** argv) {
  auto args = cpp_core::automation::parse_cli(argc, argv);
  if (args.positionals.empty()) {
    std::fputs("usage: sh tasks/py/host_check.sh <cmd...>\n", stderr);
    return 2;
  }
  auto scope = cpp_core::automation::env_or("DOTFILES_DOCTOR_SCOPE", "full");
  if (scope == "repo") {
    std::fputs("SKIP: host check (DOTFILES_DOCTOR_SCOPE=repo)\n", stdout);
    return 0;
  }
  cpp_core::automation::exec_or_exit(args.positionals);
}
