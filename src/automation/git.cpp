#include "cpp-core/automation/git.hpp"

namespace cpp_core::automation {

auto git(std::string_view repo, std::vector<std::string> args)
    -> process_result {
  process_spec spec;
  spec.argv.emplace_back("git");
  spec.argv.emplace_back("-C");
  spec.argv.emplace_back(repo);
  spec.argv.insert(spec.argv.end(), args.begin(), args.end());
  return run(spec);
}

auto git_stdout(std::string_view repo, std::vector<std::string> args)
    -> std::optional<std::string> {
  auto result = git(repo, std::move(args));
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
