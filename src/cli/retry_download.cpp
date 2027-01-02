// C++ conversion of dotfiles-v2
// unix/home/.config/mise/lib/retry-on-download-mismatch.sh

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <regex>
#include <string>
#include <thread>
#include <vector>

#include "cpp-core/automation/cli.hpp"
#include "cpp-core/automation/process.hpp"

namespace {

auto parse_positive(std::string const& text, bool allow_zero)
    -> std::optional<int> {
  if (text.empty()) {
    return std::nullopt;
  }
  std::size_t i = 0;
  if (text[0] == '+') {
    return std::nullopt;
  }
  for (char c : text) {
    if (c < '0' || c > '9') {
      return std::nullopt;
    }
    ++i;
  }
  (void)i;
  long value = 0;
  try {
    value = std::stol(text, nullptr, 10);  // decimal, so 08 is 8
  } catch (...) {
    return std::nullopt;
  }
  if (value < 0 || (!allow_zero && value < 1) || value > 1000000) {
    return std::nullopt;
  }
  return static_cast<int>(value);
}

auto packslip_sha_mismatch(std::string const& log) -> bool {
  static std::regex const signature{
      R"(sha256 is [0-9a-f]{64}, (the packslip|document) says [0-9a-f]{64})"};
  return std::regex_search(log, signature);
}

auto packslip_bundle_invalid(std::string const& log) -> bool {
  std::string prev;
  std::size_t start = 0;
  while (start <= log.size()) {
    auto nl = log.find('\n', start);
    auto line = log.substr(
        start, nl == std::string::npos ? std::string::npos : nl - start);
    bool verifying =
        line.find("verifying the packslip of ") != std::string::npos;
    if (verifying &&
        line.find("bundle is not valid JSON") != std::string::npos) {
      return true;
    }
    if (!prev.empty() &&
        prev.find("verifying the packslip of ") != std::string::npos) {
      auto trimmed = line.find_first_not_of(" \t");
      if (trimmed != std::string::npos &&
          line.compare(trimmed, 24, "bundle is not valid JSON") == 0) {
        return true;
      }
    }
    prev = line;
    if (nl == std::string::npos) {
      break;
    }
    start = nl + 1;
  }
  return false;
}

auto tailscale_rc_retired(std::string const& log) -> bool {
  static std::regex const pattern{
      R"((^|[^[:digit:]])(404|410)[^[:digit:]].*https://pkgs\.tailscale\.com/release-candidate/tailscale_[0-9]+\.[0-9]+\.[0-9]+_(amd64|arm64)\.tgz(\.sha256)?|https://pkgs\.tailscale\.com/release-candidate/tailscale_[0-9]+\.[0-9]+\.[0-9]+_(amd64|arm64)\.tgz(\.sha256)?.*[^[:digit:]](404|410)([^[:digit:]]|$))"};
  return std::regex_search(log, pattern);
}

}  // namespace

int main(int argc, char** argv) {
  auto args = cpp_core::automation::parse_cli(argc, argv);
  // Keep the original helper name in messages so a drop-in replacement stays
  // parity-identical.
  std::string const prog = "retry-on-download-mismatch.sh";
  (void)args.program;

  auto attempts_text =
      cpp_core::automation::env_or("DOWNLOAD_RETRY_ATTEMPTS", "4");
  auto delay_text = cpp_core::automation::env_or("DOWNLOAD_RETRY_DELAY", "10");
  auto attempts = parse_positive(attempts_text, false);
  auto delay = parse_positive(delay_text, true);
  if (!attempts || !delay) {
    std::fprintf(
        stderr,
        "%s: DOWNLOAD_RETRY_ATTEMPTS must be >= 1 and DOWNLOAD_RETRY_DELAY a "
        "non-negative integer\n",
        prog.c_str());
    return 2;
  }
  if (args.positionals.empty()) {
    std::fprintf(stderr, "usage: %s <command> [args...]\n", prog.c_str());
    return 2;
  }

  if (!cpp_core::automation::env_get("MISE_HTTP_RETRIES")) {
    ::setenv("MISE_HTTP_RETRIES", "12", 1);
  }

  int attempt = 1;
  bool tailscale_fallback = false;
  while (true) {
    cpp_core::automation::process_spec spec;
    spec.argv = args.positionals;
    spec.merge_stderr_to_stdout = true;
    spec.tee_stdio = true;
    auto result = cpp_core::automation::run(spec);
    int rc = result.exit_code;
    if (rc == 0) {
      return 0;
    }
    std::string const& log = result.stdout_str;
    auto replacements = cpp_core::automation::env_get("MISE_URL_REPLACEMENTS");
    bool replacements_empty = !replacements || replacements->empty();
    if (!tailscale_fallback && replacements_empty &&
        tailscale_rc_retired(log)) {
      ::setenv("MISE_URL_REPLACEMENTS",
               "{\"https://pkgs.tailscale.com/release-candidate/\":\"https://"
               "pkgs.tailscale.com/"
               "stable/\"}",
               1);
      tailscale_fallback = true;
      std::fprintf(stderr,
                   "%s: Tailscale RC archive retired; retrying the locked "
                   "version from stable\n",
                   prog.c_str());
      continue;
    }
    if (!packslip_sha_mismatch(log) && !packslip_bundle_invalid(log)) {
      return rc;
    }
    if (attempt >= *attempts) {
      std::fprintf(
          stderr,
          "%s: download-integrity failure persisted after %d attempts\n",
          prog.c_str(), *attempts);
      return rc;
    }
    int wait_s = (*delay) * attempt;
    std::fprintf(
        stderr,
        "%s: download-integrity failure on attempt %d/%d; retrying in %ds\n",
        prog.c_str(), attempt, *attempts, wait_s);
    if (wait_s > 0) {
      std::this_thread::sleep_for(std::chrono::seconds{wait_s});
    }
    ++attempt;
  }
}
