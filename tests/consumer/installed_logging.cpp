// cpp-core: standalone consumer test for the installed com.rsm.logging module.
//
// Imports only the public module interface, exercises setup, level get/set,
// formatted logging, and flush, and verifies the formatted text written to
// stdout without binding to a timestamp.

import com.rsm.logging;

#include <unistd.h>

#include <cstdio>
#include <string>

namespace {

class stdout_capture {
 public:
  stdout_capture()
      : _file(std::tmpfile()), _saved_stdout(::dup(::fileno(stdout))) {
    if (_file != nullptr && _saved_stdout != -1) {
      std::fflush(stdout);
      ::dup2(::fileno(_file), ::fileno(stdout));
    }
  }

  stdout_capture(stdout_capture const&) = delete;
  stdout_capture(stdout_capture&&) = delete;
  auto operator=(stdout_capture const&) -> stdout_capture& = delete;
  auto operator=(stdout_capture&&) -> stdout_capture& = delete;

  ~stdout_capture() { restore(); }

  [[nodiscard]] auto ok() const -> bool {
    return _file != nullptr && _saved_stdout != -1;
  }

  [[nodiscard]] auto contents() -> std::string {
    if (_file == nullptr) {
      return {};
    }
    std::fflush(stdout);
    std::rewind(_file);
    char buffer[4096];
    auto const read = std::fread(buffer, 1, sizeof(buffer) - 1U, _file);
    return std::string{buffer, read};
  }

  auto restore() -> void {
    if (_saved_stdout != -1) {
      std::fflush(stdout);
      ::dup2(_saved_stdout, ::fileno(stdout));
      ::close(_saved_stdout);
      _saved_stdout = -1;
    }
    if (_file != nullptr) {
      std::fclose(_file);
      _file = nullptr;
    }
  }

 private:
  std::FILE* _file;
  int _saved_stdout;
};

}  // namespace

int main() {
  com::rsm::logging::setup();

  com::rsm::logging::set_level(com::rsm::logging::level::warning);
  if (com::rsm::logging::current_level() != com::rsm::logging::level::warning) {
    std::fputs("consumer: failed to read back level::warning\n", stderr);
    return 1;
  }

  com::rsm::logging::set_level(com::rsm::logging::level::info);
  if (com::rsm::logging::current_level() != com::rsm::logging::level::info) {
    std::fputs("consumer: failed to read back level::info\n", stderr);
    return 2;
  }

  std::string output;
  {
    stdout_capture capture;
    if (!capture.ok()) {
      std::fputs("consumer: failed to redirect stdout\n", stderr);
      return 3;
    }
    com::rsm::logging::info("installed consumer check: answer={}", 42);
    com::rsm::logging::flush();
    output = capture.contents();
  }

  if (output.find("installed consumer check: answer=42") == std::string::npos) {
    std::fprintf(stderr, "consumer: missing expected log output: %s\n",
                 output.c_str());
    return 4;
  }

  return 0;
}
