// C++ conversion of host_role in dotfiles-v2
// unix/home/.config/mise/lib/maintenance-containers.sh Usage:
// cpp-core-host-role <caller-name>

#include <sys/utsname.h>

#include <cstdio>
#include <string>

#include "cpp-core/automation/cli.hpp"
#include "cpp-core/automation/fs.hpp"
#include "cpp-core/automation/process.hpp"

int main(int argc, char** argv) {
  auto args = cpp_core::automation::parse_cli(argc, argv);
  if (args.positionals.size() != 1) {
    std::fputs("usage: cpp-core-host-role <caller-name>\n", stderr);
    return 2;
  }
  utsname uts{};
  uname(&uts);
  std::string sys = uts.sysname;
  auto home = cpp_core::automation::env_or("HOME", "");
  if (sys == "Darwin") {
    cpp_core::automation::process_spec spec;
    spec.argv = {"sysctl", "-n", "kern.hv_vmm_present"};
    auto vmm = cpp_core::automation::run(spec);
    if (vmm.exit_code != 0) {
      std::fprintf(stderr,
                   "%s: kern.hv_vmm_present probe failed; refusing to guess "
                   "host identity\n",
                   args.positionals[0].c_str());
      return 1;
    }
    auto value = vmm.stdout_str;
    while (!value.empty() && (value.back() == '\n' || value.back() == '\r')) {
      value.pop_back();
    }
    if (value == "0") {
      std::puts("mac");
      return 0;
    }
    if (value == "1") {
      std::puts(
          cpp_core::automation::exists(home + "/.config/dotfiles-v2/vm-env.sh")
              ? "vm"
              : "macos-other");
      return 0;
    }
    std::fprintf(stderr, "%s: unexpected kern.hv_vmm_present='%s'\n",
                 args.positionals[0].c_str(), value.c_str());
    return 1;
  }
  if (sys == "Linux") {
    auto container = cpp_core::automation::env_or("container", "");
    if (cpp_core::automation::exists("/.dockerenv") ||
        cpp_core::automation::exists("/run/.containerenv") ||
        container == "docker") {
      std::puts("container");
      return 0;
    }
    std::puts(
        cpp_core::automation::exists(home + "/.config/dotfiles-v2/pc-env.sh")
            ? "pc"
            : "linux-other");
    return 0;
  }
  std::puts("other");
  return 0;
}
