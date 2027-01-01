#include "cpp-core/automation/toml.hpp"

#include <cctype>

namespace cpp_core::automation {
namespace {

auto trim(std::string_view text) -> std::string_view {
  while (!text.empty() &&
         std::isspace(static_cast<unsigned char>(text.front()))) {
    text.remove_prefix(1);
  }
  while (!text.empty() &&
         std::isspace(static_cast<unsigned char>(text.back()))) {
    text.remove_suffix(1);
  }
  return text;
}

auto unquote(std::string_view text) -> std::optional<std::string> {
  text = trim(text);
  if (text.size() >= 2 && ((text.front() == '"' && text.back() == '"') ||
                           (text.front() == '\'' && text.back() == '\''))) {
    return std::string{text.substr(1, text.size() - 2)};
  }
  if (text == "true" || text == "false") {
    return std::string{text};
  }
  if (!text.empty() &&
      (std::isdigit(static_cast<unsigned char>(text.front())) ||
       text.front() == '-' || text.front() == '+')) {
    return std::string{text};
  }
  return std::nullopt;
}

}  // namespace

auto parse_toml(std::string_view text) -> std::optional<toml_document> {
  toml_document doc;
  std::string table;
  while (!text.empty()) {
    auto nl = text.find('\n');
    auto line = trim(nl == std::string_view::npos ? text : text.substr(0, nl));
    text =
        nl == std::string_view::npos ? std::string_view{} : text.substr(nl + 1);
    if (line.empty() || line.front() == '#') {
      continue;
    }
    if (line.front() == '[') {
      if (line.size() < 3 || line.back() != ']' || line[1] == '[') {
        return std::nullopt;
      }
      table = std::string{trim(line.substr(1, line.size() - 2))};
      continue;
    }
    auto eq = line.find('=');
    if (eq == std::string_view::npos) {
      return std::nullopt;
    }
    auto key = trim(line.substr(0, eq));
    auto value = unquote(line.substr(eq + 1));
    if (key.empty() || !value) {
      return std::nullopt;
    }
    std::string dotted =
        table.empty() ? std::string{key} : table + "." + std::string{key};
    doc.values[dotted] = *value;
  }
  return doc;
}

auto toml_get(toml_document const& doc, std::string_view key)
    -> std::optional<std::string> {
  auto it = doc.values.find(std::string{key});
  if (it == doc.values.end()) {
    return std::nullopt;
  }
  return it->second;
}

}  // namespace cpp_core::automation
