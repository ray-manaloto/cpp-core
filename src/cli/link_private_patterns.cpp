// C++ conversion of dotfiles-v2 tasks/lib/link-private-patterns.sh
// Link ~/.config/agents/private-patterns.txt to <agent-secrets
// dir>/private-patterns.

#include <sys/stat.h>

#include <cstdio>
#include <filesystem>  // NOLINT(build/c++17)
#include <string>

#include "cpp-core/automation/cli.hpp"
#include "cpp-core/automation/fs.hpp"

int main(int argc, char** argv) {
  auto args = cpp_core::automation::parse_cli(argc, argv);
  if (args.positionals.size() != 1) {
    std::fputs("usage: link-private-patterns.sh <agent-secrets dir>\n", stderr);
    return 2;
  }
  namespace fs = std::filesystem;
  fs::path src = fs::path{args.positionals[0]} / "private-patterns";
  if (!cpp_core::automation::is_regular_nonempty(src)) {
    return 0;
  }
  auto home = cpp_core::automation::home_dir();
  if (!home) {
    return 0;
  }
  fs::path dst = *home / ".config/agents/private-patterns.txt";
  if (cpp_core::automation::is_symlink(dst)) {
    auto current = cpp_core::automation::read_symlink(dst);
    if (current && *current == src.string()) {
      return 0;
    }
  } else if (cpp_core::automation::exists(dst)) {
    std::fprintf(stderr,
                 "agent-secrets: keeping the regular file "
                 "~/.config/agents/private-patterns.txt "
                 "(not a link to %s)\n",
                 src.string().c_str());
    return 0;
  }
  ::umask(077);
  if (!cpp_core::automation::ensure_dir((*home / ".config/agents"))) {
    return 1;
  }
  if (!cpp_core::automation::replace_symlink(src, dst)) {
    return 1;
  }
  return 0;
}
