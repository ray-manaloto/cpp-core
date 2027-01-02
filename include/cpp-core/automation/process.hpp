#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cpp_core::automation {

struct process_spec {
  std::vector<std::string> argv;
  std::optional<std::string> cwd;
  std::vector<std::pair<std::string, std::string>> set_env;
  std::vector<std::string> unset_env;
  bool inherit_stdio = false;
  bool merge_stderr_to_stdout = false;
  bool tee_stdio =
      false;  // copy child stdout/stderr to the parent while capturing
  std::optional<std::chrono::milliseconds> timeout;
  std::optional<std::string> stdin_str;
};

struct process_result {
  int exit_code = -1;
  std::string stdout_str;
  std::string stderr_str;
  bool timed_out = false;
};

[[nodiscard]] auto run(process_spec const& spec) -> process_result;

// Replace this process with argv, like POSIX exec. Does not return on success.
[[noreturn]] void exec_or_exit(std::vector<std::string> const& argv);

[[nodiscard]] auto find_in_path(std::string_view exe)
    -> std::optional<std::string>;

}  // namespace cpp_core::automation
