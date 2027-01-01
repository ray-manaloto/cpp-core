#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cpp_core::automation {

struct cli_args {
  std::string program;
  std::vector<std::string> positionals;
};

// Collects argv[0] and the remaining arguments. Unknown flags stay in
// positionals so a thin wrapper can pass them through, matching the shell
// helpers this library replaces.
[[nodiscard]] auto parse_cli(int argc, char** argv) -> cli_args;

[[nodiscard]] auto env_or(std::string_view name, std::string_view fallback)
    -> std::string;
[[nodiscard]] auto env_get(std::string_view name) -> std::optional<std::string>;

}  // namespace cpp_core::automation
