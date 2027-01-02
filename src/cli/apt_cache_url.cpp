// C++ conversion of the pc_apt_cache_url helper in dotfiles-v2
// tasks/lib/apt-cache.sh The caller passes the cache host. This binary does not
// store a default address. Usage: cpp-core-apt-cache-url <host>

#include <cstdio>
#include <string>

#include "cpp-core/automation/cli.hpp"
#include "cpp-core/automation/process.hpp"

int main(int argc, char** argv) {
  auto args = cpp_core::automation::parse_cli(argc, argv);
  if (args.positionals.size() != 1) {
    std::fputs("usage: cpp-core-apt-cache-url <host>\n", stderr);
    return 2;
  }
  auto host = args.positionals[0];
  if (host.find(':') != std::string::npos && !host.starts_with("[")) {
    host = "[" + host + "]";
  }
  auto url = "http://" + host + ":3142";
  cpp_core::automation::process_spec spec;
  spec.argv = {"curl",       "-fsS", "--noproxy",     "*",
               "--max-time", "2",    url + "/healthz"};
  auto result = cpp_core::automation::run(spec);
  if (result.exit_code == 0) {
    std::fprintf(stderr, "apt cache: using %s (healthz ok)\n", url.c_str());
    std::printf("%s\n", url.c_str());
    return 0;
  }
  std::fprintf(stderr,
               "apt cache: %s is unreachable; building without the cache\n",
               url.c_str());
  return 0;
}
