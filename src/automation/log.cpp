#include "cpp-core/automation/log.hpp"

#include <cstdio>

namespace cpp_core::automation {

void log(log_level level, std::string_view message) {
  char const* tag = "info";
  if (level == log_level::warn) {
    tag = "warn";
  } else if (level == log_level::error) {
    tag = "error";
  }
  std::fprintf(stderr, "%s: %.*s\n", tag, static_cast<int>(message.size()),
               message.data());
}

}  // namespace cpp_core::automation
