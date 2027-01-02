#pragma once

#include <string>
#include <string_view>

namespace cpp_core::audit {

[[nodiscard]] auto sha256_hex(std::string_view data) -> std::string;

}  // namespace cpp_core::audit
