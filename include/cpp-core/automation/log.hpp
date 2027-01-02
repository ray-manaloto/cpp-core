#pragma once

#include <string_view>

namespace cpp_core::automation {

enum class log_level { info, warn, error };

// Writes one line to stderr: "<level>: <message>\n". Never writes secrets from
// the environment.
void log(log_level level, std::string_view message);

inline void info(std::string_view message) { log(log_level::info, message); }
inline void warn(std::string_view message) { log(log_level::warn, message); }
inline void error(std::string_view message) { log(log_level::error, message); }

}  // namespace cpp_core::automation
