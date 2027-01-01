// cpp-core: the logging tests.
//
// The tests use ut (https://github.com/stephenberry/ut), the same way glaze
// does: a suite of tests, with the expectations checked by expect().
//
// The import comes first: an import declaration has to precede every other
// declaration of the translation unit.

import com.rsm.logging;

#include <quill/Frontend.h>
#include <quill/core/LogLevel.h>
#include <quill/core/QuillError.h>
#include <quill/sinks/NullSink.h>
#include <unistd.h>

#include <cpp-core/logging/quill_logger.hpp>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <initializer_list>
#include <string>

#include "ut/ut.hpp"

using namespace ut;

namespace {

// Captures what the logger writes to stdout, so that a test can look at it.
//
// The sink writes to the stdout stream, so the capture redirects the file
// descriptor of stdout to a temporary file and puts it back afterwards. The
// framework prints its summary at the very end, after every test has run, so
// nothing is lost.
class stdout_capture {
 public:
  stdout_capture()
      : _file(std::tmpfile()), _saved_stdout(::dup(::fileno(stdout))) {
    if (_file != nullptr && _saved_stdout != -1) {
      // Whatever is still buffered belongs to the tests that ran before this
      // one, so it is written out before stdout is redirected.
      std::fflush(stdout);
      ::dup2(::fileno(_file), ::fileno(stdout));
    }
  }

  stdout_capture(stdout_capture const&) =
      delete ("the capture owns a file descriptor");
  stdout_capture(stdout_capture&&) = delete;
  auto operator=(stdout_capture const&) -> stdout_capture& = delete;
  auto operator=(stdout_capture&&) -> stdout_capture& = delete;

  ~stdout_capture() {
    if (_saved_stdout != -1) {
      std::fflush(stdout);
      ::dup2(_saved_stdout, ::fileno(stdout));
      ::close(_saved_stdout);
    }
    if (_file != nullptr) {
      std::fclose(_file);
    }
  }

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
    auto const read = std::fread(buffer, 1, sizeof(buffer) - 1, _file);
    return std::string{buffer, read};
  }

 private:
  std::FILE* _file;
  int _saved_stdout;
};

}  // namespace

// The module already contains internal.hpp. Including it again redefines
// the level constants on GCC 16. Only this backend declaration is needed.
namespace com::rsm::logging::detail {
auto format_double(double, char, int, char*, unsigned long) -> unsigned long;
}  // namespace com::rsm::logging::detail

#ifdef CPP_CORE_WRAP_SNPRINTF
// Only a conversion into this buffer fails. Other calls, including any on
// the backend thread, still go to the C library.
namespace {
char failed_conversion[] = "XX";
}

extern "C" int __wrap_snprintf(char* out, std::size_t size, char const* format,
                               ...) {
  if (out == failed_conversion) return -1;
  std::va_list args;
  va_start(args, format);
  auto const written = std::vsnprintf(out, size, format, args);
  va_end(args);
  return written;
}
#endif

suite tests = [] {
  // Run first. Once the function-local logger has been initialized, setup
  // no longer asks Quill for a sink.
  "setup can retry after a sink name conflict"_test = [] {
    namespace logging = com::rsm::logging;
    auto conflict = quill::Frontend::create_or_get_sink<quill::NullSink>(
        "cpp-core-console");
    bool rejected = false;
    try {
      logging::setup();
    } catch (quill::QuillError const&) {
      rejected = true;
    }
    expect(rejected) << "setup accepted an incompatible console sink";
    conflict.reset();

    stdout_capture capture;
    expect(capture.ok()) << "could not capture stdout";
    logging::setup();
    logging::info("logging after a failed setup");
    logging::flush();
    auto const output = capture.contents();
    expect(output.contains("logging after a failed setup")) << output;
  };

  "the level can be set and read back"_test = [] {
    namespace logging = com::rsm::logging;
    using logging::level;
    auto const saved = logging::current_level();
    for (auto const severity :
         {level::trace, level::debug, level::info, level::warning, level::error,
          level::critical}) {
      logging::set_level(severity);
      expect(logging::current_level() == severity)
          << "failed to read back level " << static_cast<int>(severity);
    }
    logging::set_level(saved);
  };

  "the levels are ordered from the least to the most severe"_test = [] {
    using com::rsm::logging::level;
    expect(static_cast<int>(level::trace) < static_cast<int>(level::debug));
    expect(static_cast<int>(level::debug) < static_cast<int>(level::info));
    expect(static_cast<int>(level::info) < static_cast<int>(level::warning));
    expect(static_cast<int>(level::warning) < static_cast<int>(level::error));
    expect(static_cast<int>(level::error) < static_cast<int>(level::critical));
  };

  "logging a message does not throw"_test = [] {
    com::rsm::logging::setup();
    com::rsm::logging::info("The answer is {}", 42);
    com::rsm::logging::warning("The answer is not {}", 42);
    com::rsm::logging::flush();
    expect(true) << "the logger should not have thrown";
  };

  "a message can be logged with every kind of value"_test = [] {
    com::rsm::logging::info("an integer: {}", 42);
    com::rsm::logging::info("a negative integer: {}", -42);
    com::rsm::logging::info("a boolean: {}", true);
    com::rsm::logging::info("a character: {}", 'x');
    com::rsm::logging::info("a double: {}", 3.5);
    com::rsm::logging::info("a string: {}", "hello");
    com::rsm::logging::info("several values: {} and {} and {}", 1, 2, 3);
    com::rsm::logging::info("an indexed value: {1} and {0}", "first", "second");
    com::rsm::logging::info("an escaped brace: {{}}");
    com::rsm::logging::flush();
    expect(true) << "the logger should not have thrown";
  };

  "a message that is already formatted can be logged"_test = [] {
    com::rsm::logging::log_raw(com::rsm::logging::level::info, "raw message",
                               11);
    com::rsm::logging::flush();
    expect(true) << "the logger should not have thrown";
  };

  "the format string is checked at compile time"_test = [] {
    // A format string that does not match its arguments does not compile, so
    // the test can only check that the well-formed ones work.
    com::rsm::logging::error("{} of {}", 1, 2);
    expect(true);
  };

  "a formatted log call carries the source location of the call"_test = [] {
    com::rsm::logging::set_level(com::rsm::logging::level::info);

    stdout_capture capture;
    expect(capture.ok()) << "could not capture stdout";

    auto const expected_line = __LINE__ + 1;
    com::rsm::logging::info("a message with a source location");
    com::rsm::logging::flush();

    // The location is the file and the line of the call above, not the ones of
    // the module.
    auto const expected =
        "logging_test.cpp:" + std::to_string(expected_line) + " ";
    auto const output = capture.contents();
    expect(output.find(expected) != std::string::npos)
        << "the source location is not in the log output: " << output;
  };

  "a raw log call carries the source location of the call"_test = [] {
    com::rsm::logging::set_level(com::rsm::logging::level::info);

    stdout_capture capture;
    expect(capture.ok()) << "could not capture stdout";

    auto const expected_line = __LINE__ + 1;
    com::rsm::logging::log_raw(com::rsm::logging::level::info, "a raw message",
                               12);
    com::rsm::logging::flush();

    // The location is the file and the line of the call above, not the ones of
    // the module.
    auto const expected =
        "logging_test.cpp:" + std::to_string(expected_line) + " ";
    auto const output = capture.contents();
    expect(output.find(expected) != std::string::npos)
        << "the source location is not in the log output: " << output;
  };

  "each log level labels its own message"_test = [] {
    namespace logging = com::rsm::logging;
    auto const saved = logging::current_level();
    logging::set_level(logging::level::trace);

    stdout_capture capture;
    expect(capture.ok()) << "could not capture stdout";

    logging::trace("trace number {}", 1);
    logging::debug("debug number {}", 2);
    logging::info("info number {}", 3);
    logging::log(logging::level::warning, "log number {}", 4);
    logging::error("error number {}", 5);
    logging::critical("critical number {}", 6);
    logging::flush();
    logging::set_level(saved);

    auto const output = capture.contents();
    // The level and the message are on the same line.
    auto const logged = [&output](std::string const& level,
                                  std::string const& message) {
      auto const end = output.find(message);
      if (end == std::string::npos) {
        return false;
      }
      auto const start = output.rfind('\n', end) + 1;
      return output.substr(start, end - start).find(level) != std::string::npos;
    };
    expect(logged("LOG_TRACE_L2 ", "trace number 1")) << output;
    expect(logged("LOG_DEBUG ", "debug number 2")) << output;
    expect(logged("LOG_INFO ", "info number 3")) << output;
    expect(logged("LOG_WARNING ", "log number 4")) << output;
    expect(logged("LOG_ERROR ", "error number 5")) << output;
    expect(logged("LOG_CRITICAL ", "critical number 6")) << output;
  };

  "unmapped levels fall back to info"_test = [] {
    namespace logging = com::rsm::logging;
    using logging::level;
    auto const saved = logging::current_level();
    // The public enum has a fixed unsigned char underlying type.
    constexpr auto unknown = static_cast<level>(255);
    logging::set_level(unknown);
    expect(logging::current_level() == level::info);
    logging::flush();

    stdout_capture capture;
    expect(capture.ok()) << "could not capture stdout";
    logging::log(unknown, "unmapped severity");
    logging::flush();
    auto const output = capture.contents();
    expect(output.find("LOG_INFO ") != std::string::npos) << output;
    expect(output.find("unmapped severity") != std::string::npos) << output;

    // Only the backend can select a threshold outside the module's six.
    auto* logger = logging::detail::quill_logger();
    logger->set_log_level(quill::LogLevel::TraceL3);
    expect(logging::current_level() == level::trace);
    logger->set_log_level(quill::LogLevel::TraceL1);
    expect(logging::current_level() == level::trace);
    logger->set_log_level(quill::LogLevel::Notice);
    expect(logging::current_level() == level::info);
    logger->set_log_level(quill::LogLevel::None);
    expect(logging::current_level() == level::info);
    logging::set_level(saved);
  };

  "floating-point formats preserve case and precision"_test = [] {
    namespace logging = com::rsm::logging;
    stdout_capture capture;
    expect(capture.ok()) << "could not capture stdout";

    logging::info("scientific [{:e} {:.2e} {:E} {:.2E}]", 12.5, 12.5, 12.5,
                  12.5);
    // Force an exponent even at the default six significant digits.
    constexpr double large = 12345678.0;
    logging::info("general [{:g} {:.3g} {:G} {:.3G}]", large, large, large,
                  large);
    logging::info("fixed [{:.2f}]", 12.5);
    logging::flush();

    auto const output = capture.contents();
    expect(output.contains(
        "scientific [1.250000e+01 1.25e+01 1.250000E+01 1.25E+01]"))
        << output;
    expect(
        output.contains("general [1.23457e+07 1.23e+07 1.23457E+07 1.23E+07]"))
        << output;
    expect(output.contains("fixed [12.50]")) << output;
  };

  "double formatting respects the supplied capacity"_test = [] {
    // The module always supplies a full field, so exercise smaller buffers
    // directly. The X after each buffer must survive the conversion.
    using com::rsm::logging::detail::format_double;
    char out[] = "XXXXX";
    expect(format_double(12.5, 'f', 1, out, 0) == 0U);
    expect(std::string{out, 5} == "XXXXX");
    expect(format_double(12.5, 'f', 1, out, 1) == 0U);
    expect(out[0] == '\0' && out[1] == 'X');
    expect(format_double(12.5, 'f', 1, out, 4) == 3U);
    expect(std::string{out, 3} == "12.");
    expect(out[3] == '\0' && out[4] == 'X');
    expect(format_double(12.5, 'f', 1, out, 5) == 4U);
    expect(std::string{out, 4} == "12.5");
    expect(out[4] == '\0');
  };

#ifdef CPP_CORE_WRAP_SNPRINTF
  "a failed double conversion clears the output"_test = [] {
    using com::rsm::logging::detail::format_double;
    failed_conversion[0] = 'X';
    expect(format_double(1.0, 'f', 1, failed_conversion,
                         sizeof(failed_conversion)) == 0U);
    expect(failed_conversion[0] == '\0' && failed_conversion[1] == 'X');
  };
#endif

  "a truncated double leaves the rest of the message intact"_test = [] {
    namespace logging = com::rsm::logging;
    stdout_capture capture;
    expect(capture.ok()) << "could not capture stdout";

    // The 1024-byte field needs one byte for the terminator.
    logging::info("value [{:.1022f}] end", 1.0);
    logging::flush();
    auto const output = capture.contents();
    expect(output.contains("value [1." + std::string(1021, '0') + "] end"))
        << output;
  };
};

int main() {}
