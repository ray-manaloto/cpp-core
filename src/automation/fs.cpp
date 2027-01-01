#include "cpp-core/automation/fs.hpp"

#include <cstdlib>
#include <system_error>

namespace cpp_core::automation {
namespace fs = std::filesystem;

auto home_dir() -> std::optional<fs::path> {
  if (char const* home = std::getenv("HOME");
      home != nullptr && home[0] != '\0') {
    return fs::path{home};
  }
  return std::nullopt;
}

auto is_symlink(fs::path const& path) -> bool {
  std::error_code ec;
  return fs::is_symlink(fs::symlink_status(path, ec));
}

auto exists(fs::path const& path) -> bool {
  std::error_code ec;
  return fs::exists(fs::symlink_status(path, ec));
}

auto is_regular_nonempty(fs::path const& path) -> bool {
  std::error_code ec;
  if (!fs::is_regular_file(path, ec)) {
    return false;
  }
  auto size = fs::file_size(path, ec);
  return !ec && size > 0;
}

auto read_symlink(fs::path const& path) -> std::optional<std::string> {
  std::error_code ec;
  auto target = fs::read_symlink(path, ec);
  if (ec) {
    return std::nullopt;
  }
  return target.string();
}

auto weakly_canonical_or(fs::path const& path) -> fs::path {
  std::error_code ec;
  auto resolved = fs::weakly_canonical(path, ec);
  if (ec) {
    return path;
  }
  return resolved;
}

auto ensure_dir(fs::path const& path) -> bool {
  std::error_code ec;
  fs::create_directories(path, ec);
  return !ec;
}

auto replace_symlink(fs::path const& target, fs::path const& link) -> bool {
  std::error_code ec;
  if (fs::exists(fs::symlink_status(link, ec))) {
    fs::remove(link, ec);
    if (ec) {
      return false;
    }
  }
  fs::create_symlink(target, link, ec);
  return !ec;
}

}  // namespace cpp_core::automation
