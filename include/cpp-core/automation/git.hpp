#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "cpp-core/automation/process.hpp"

namespace cpp_core::automation {

[[nodiscard]] auto git(std::string_view repo, std::vector<std::string> args)
    -> process_result;
[[nodiscard]] auto git_stdout(std::string_view repo,
                              std::vector<std::string> args)
    -> std::optional<std::string>;

}  // namespace cpp_core::automation
