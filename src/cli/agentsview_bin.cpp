// C++ conversion of dotfiles-v2 unix/home/.config/mise/lib/agentsview-bin.sh
// Usage: cpp-core-agentsview-bin resolve
//        cpp-core-agentsview-bin version-key <line>

#include <unistd.h>

#include <cctype>
#include <cstdio>
#include <regex>
#include <string>

#include "cpp-core/automation/cli.hpp"
#include "cpp-core/automation/process.hpp"

static auto executable(std::string const& path) -> bool {
  return !path.empty() && access(path.c_str(), X_OK) == 0;
}

static auto trim(std::string text) -> std::string {
  while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
    text.pop_back();
  }
  return text;
}

int main(int argc, char** argv) {
  auto args = cpp_core::automation::parse_cli(argc, argv);
  if (args.positionals.size() == 1 && args.positionals[0] == "resolve") {
    auto data = cpp_core::automation::env_or(
        "MISE_DATA_DIR",
        cpp_core::automation::env_or("HOME", "") + "/.local/share/mise");
    std::string candidate;
    if (cpp_core::automation::find_in_path("mise")) {
      cpp_core::automation::process_spec spec;
      spec.argv = {"mise", "which", "--tool", "github:kenn-io/agentsview",
                   "agentsview"};
      auto which = cpp_core::automation::run(spec);
      candidate = trim(which.stdout_str);
      if (candidate.find("/command-wrappers/") != std::string::npos ||
          candidate.find("/.local/bin/") != std::string::npos ||
          !executable(candidate)) {
        candidate.clear();
      }
      if (candidate.empty()) {
        cpp_core::automation::process_spec pin_spec;
        pin_spec.argv = {"mise", "current", "github:kenn-io/agentsview"};
        auto pin = trim(cpp_core::automation::run(pin_spec).stdout_str);
        auto cached =
            data + "/installs/github-kenn-io-agentsview/" + pin + "/agentsview";
        if (!pin.empty() && executable(cached)) {
          candidate = cached;
        }
      }
    }
    if (!executable(candidate)) {
      return 1;
    }
    std::printf("%s\n", candidate.c_str());
    return 0;
  }
  if (args.positionals.size() == 2 && args.positionals[0] == "version-key") {
    std::regex re{R"([0-9]+\.[0-9]+\.[0-9]+([-+][0-9A-Za-z.-]+)?)"};
    std::smatch match;
    if (!std::regex_search(args.positionals[1], match, re)) {
      return 0;
    }
    auto token = match.str();
    auto pos = args.positionals[1].find(token);
    auto rest = args.positionals[1].substr(pos + token.size());
    if (!rest.empty()) {
      unsigned char ch = static_cast<unsigned char>(rest[0]);
      if (std::isalnum(ch) || ch == '.' || ch == '_' || ch == '-') {
        return 0;
      }
    }
    std::printf("%s\n", token.c_str());
    return 0;
  }
  std::fputs("usage: cpp-core-agentsview-bin resolve | version-key <line>\n",
             stderr);
  return 2;
}
