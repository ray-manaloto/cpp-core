#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace cpp_core::automation {

// Minimal TOML reader for automation: tables, string/int/bool scalars, and
// comments. Nested arrays and inline tables are rejected. Enough for mise
// min_version and simple keys.
struct toml_document {
  std::unordered_map<std::string, std::string> values;  // dotted keys
};

[[nodiscard]] auto parse_toml(std::string_view text)
    -> std::optional<toml_document>;
[[nodiscard]] auto toml_get(toml_document const& doc, std::string_view key)
    -> std::optional<std::string>;

}  // namespace cpp_core::automation
