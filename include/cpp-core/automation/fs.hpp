#pragma once

#include <filesystem>  // NOLINT(build/c++17)
#include <optional>
#include <string>
#include <string_view>

namespace cpp_core::automation {

[[nodiscard]] auto home_dir() -> std::optional<std::filesystem::path>;
[[nodiscard]] auto is_symlink(std::filesystem::path const& path) -> bool;
[[nodiscard]] auto exists(std::filesystem::path const& path) -> bool;
[[nodiscard]] auto is_regular_nonempty(std::filesystem::path const& path)
    -> bool;
[[nodiscard]] auto read_symlink(std::filesystem::path const& path)
    -> std::optional<std::string>;
[[nodiscard]] auto weakly_canonical_or(std::filesystem::path const& path)
    -> std::filesystem::path;

// Creates parent directories with the current umask. Returns false on failure.
[[nodiscard]] auto ensure_dir(std::filesystem::path const& path) -> bool;

// ln -sfn: replace a symlink, never follow a destination that is a directory
// symlink target.
[[nodiscard]] auto replace_symlink(std::filesystem::path const& target,
                                   std::filesystem::path const& link) -> bool;

}  // namespace cpp_core::automation
