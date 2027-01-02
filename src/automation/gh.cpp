#include "cpp-core/automation/gh.hpp"

namespace cpp_core::automation {

auto gh(std::vector<std::string> args) -> process_result {
  process_spec spec;
  spec.argv.emplace_back("gh");
  spec.argv.insert(spec.argv.end(), args.begin(), args.end());
  return run(spec);
}

auto gh_stdout(std::vector<std::string> args) -> std::optional<std::string> {
  auto result = gh(std::move(args));
  if (result.exit_code != 0) {
    return std::nullopt;
  }
  while (!result.stdout_str.empty() && (result.stdout_str.back() == '\n' ||
                                        result.stdout_str.back() == '\r')) {
    result.stdout_str.pop_back();
  }
  return result.stdout_str;
}

}  // namespace cpp_core::automation
