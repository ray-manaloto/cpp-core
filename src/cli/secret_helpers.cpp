// C++ conversion of dotfiles-v2 unix/home/.config/mise/lib/secret-helpers.sh
// Clears the fnox daemon cache. Secret values are never printed.
// Usage: cpp-core-secret-helpers clear-fnox-daemon-cache

#include <unistd.h>

#include <cstdio>
#include <string>

#include "cpp-core/automation/cli.hpp"
#include "cpp-core/automation/fs.hpp"
#include "cpp-core/automation/process.hpp"

int main(int argc, char** argv) {
  auto args = cpp_core::automation::parse_cli(argc, argv);
  if (args.positionals.size() != 1 ||
      args.positionals[0] != "clear-fnox-daemon-cache") {
    std::fputs("usage: cpp-core-secret-helpers clear-fnox-daemon-cache\n",
               stderr);
    return 2;
  }
  auto home = cpp_core::automation::env_or("HOME", "");
  auto cfg = cpp_core::automation::env_or("FNOX_CONFIG_FILE",
                                          home + "/.config/fnox/config.toml");
  if (!cpp_core::automation::find_in_path("fnox") ||
      !cpp_core::automation::exists(cfg)) {
    return 0;
  }
  cpp_core::automation::process_spec spec;
  spec.argv = {"fnox", "--non-interactive", "--config", cfg, "daemon", "clear"};
  auto result = cpp_core::automation::run(spec);
  if (result.exit_code == 0) {
    return 0;
  }
  auto text = result.stderr_str + result.stdout_str;
  auto missing =
      text.find("Failed to connect to fnox daemon at ") != std::string::npos &&
      (text.find("No such file or directory") != std::string::npos ||
       text.find("Connection refused") != std::string::npos);
  if (missing) {
    return 0;
  }
  std::fputs(text.c_str(), stderr);
  return 1;
}
