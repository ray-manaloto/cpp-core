// C++ conversion of dotfiles-v2 tasks/lib/container-mise-rollback.sh
// Usage: cpp-core-container-mise-rollback <command...>

#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>  // NOLINT(build/c++17)
#include <string>
#include <vector>

#include "cpp-core/automation/cli.hpp"
#include "cpp-core/automation/fs.hpp"
#include "cpp-core/automation/process.hpp"

namespace fs = std::filesystem;

int main(int argc, char** argv) {
  auto args = cpp_core::automation::parse_cli(argc, argv);
  if (args.positionals.empty()) {
    std::fputs("usage: cpp-core-container-mise-rollback <command...>\n",
               stderr);
    return 2;
  }
  auto home = cpp_core::automation::env_or("HOME", "");
  auto config = fs::path{home} / ".config/mise";
  if (cpp_core::automation::is_symlink(config) ||
      !cpp_core::automation::exists(config)) {
    cpp_core::automation::exec_or_exit(args.positionals);
  }

  auto templ = (fs::path{home} / ".config/.mise-rollback.XXXXXXXX").string();
  std::vector<char> buf(templ.begin(), templ.end());
  buf.push_back('\0');
  if (mkdtemp(buf.data()) == nullptr) {
    return 1;
  }
  fs::path backup{buf.data()};
  fs::rename(config, backup / "original");

  cpp_core::automation::process_spec spec;
  spec.argv = args.positionals;
  spec.inherit_stdio = true;
  auto result = cpp_core::automation::run(spec);
  int rc = result.exit_code;
  if (rc == 0) {
    fs::remove_all(backup / "original");
  } else {
    if (cpp_core::automation::is_symlink(config)) {
      fs::remove(config);
    } else if (cpp_core::automation::exists(config)) {
      fs::rename(config, backup / "partial");
      std::fprintf(stderr, "Partial bootstrap configuration retained at %s\n",
                   (backup / "partial").c_str());
    }
    fs::rename(backup / "original", config);
  }
  if (!cpp_core::automation::exists(backup / "partial")) {
    fs::remove(backup);
  }
  return rc;
}
