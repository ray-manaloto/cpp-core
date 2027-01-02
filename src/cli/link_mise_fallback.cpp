// C++ conversion of dotfiles-v2 tasks/lib/link-mise-fallback.sh
// Paths default to /opt/mise and /etc/mise/miserc.toml; tests override them
// with CPP_CORE_MISE_DATA_DIR and CPP_CORE_MISE_ETC.

#include <unistd.h>

#include <cstdio>
#include <filesystem>  // NOLINT(build/c++17)
#include <string>

#include "cpp-core/automation/cli.hpp"
#include "cpp-core/automation/fs.hpp"

int main(int argc, char** argv) {
  (void)argc;
  (void)argv;
  namespace fs = std::filesystem;
  auto expected =
      cpp_core::automation::env_or("CPP_CORE_MISE_DATA_DIR", "/opt/mise");
  auto mise_data = cpp_core::automation::env_or("MISE_DATA_DIR", "");
  if (mise_data != expected) {
    return 0;
  }
  auto home = cpp_core::automation::home_dir();
  if (!home) {
    return 1;
  }
  fs::path dir = *home / ".local/share/mise";
  if (cpp_core::automation::is_symlink(dir)) {
    auto target = cpp_core::automation::weakly_canonical_or(dir);
    if (target == fs::path{expected}) {
      return 0;
    }
    std::fprintf(stderr,
                 "link-mise-fallback: %s links to %s, not to %s, left "
                 "alone; see mise run "
                 "doctor:explain mise-fallback-dir\n",
                 dir.string().c_str(), target.string().c_str(),
                 expected.c_str());
    return 1;
  }
  fs::path miserc =
      fs::path{cpp_core::automation::env_or("CPP_CORE_MISE_ETC", "/etc/mise")} /
      "miserc.toml";
  std::error_code miserc_ec;
  if (!fs::is_regular_file(miserc, miserc_ec)) {
    std::fprintf(stderr, "link-mise-fallback: %s is missing, %s left alone\n",
                 miserc.string().c_str(), dir.string().c_str());
    return 1;
  }
  std::error_code ec;
  if (fs::exists(dir, ec)) {
    if (::rmdir(dir.c_str()) != 0) {
      std::fprintf(stderr,
                   "link-mise-fallback: %s is not an empty folder, left alone; "
                   "see mise run "
                   "doctor:explain mise-fallback-dir\n",
                   dir.string().c_str());
      return 1;
    }
  }
  if (!cpp_core::automation::ensure_dir(*home / ".local/share")) {
    return 1;
  }
  if (!cpp_core::automation::replace_symlink(expected, dir)) {
    return 1;
  }
  std::fprintf(stderr, "link-mise-fallback: linked %s to %s\n",
               dir.string().c_str(), expected.c_str());
  return 0;
}
