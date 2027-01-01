#include "cpp-core/automation/cli.hpp"

#include <cstdlib>

namespace cpp_core::automation {

auto parse_cli(int argc, char** argv) -> cli_args {
  cli_args out;
  if (argc > 0 && argv[0] != nullptr) {
    out.program = argv[0];
  }
  for (int i = 1; i < argc; ++i) {
    if (argv[i] != nullptr) {
      out.positionals.emplace_back(argv[i]);
    }
  }
  return out;
}

auto env_get(std::string_view name) -> std::optional<std::string> {
  std::string key{name};
  char const* value = std::getenv(key.c_str());
  if (value == nullptr) {
    return std::nullopt;
  }
  return std::string{value};
}

auto env_or(std::string_view name, std::string_view fallback) -> std::string {
  if (auto value = env_get(name)) {
    return *value;
  }
  return std::string{fallback};
}

}  // namespace cpp_core::automation
