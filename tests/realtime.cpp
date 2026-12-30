// RealtimeSanitizer runs only inside a nonblocking boundary and its callees.
import com.rsm.logging;

#include <cstdlib>
#include <string_view>

#include "ut/ut.hpp"

namespace {

auto read_level() [[clang::nonblocking]] -> com::rsm::logging::level {
  return com::rsm::logging::current_level();
}

void allocate() [[clang::nonblocking]] {
  // Keep the allocation observable even if this test is built with
  // optimization.
  void* volatile block = std::malloc(1);
  std::free(block);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc == 2 && std::string_view(argv[1]) == "--allocate") {
    allocate();
    return 1;
  }

  using namespace ut;
  "read the initialized logger's level without blocking"_test = [] {
    namespace logging = com::rsm::logging;
    logging::setup();
    logging::set_level(logging::level::warning);
    expect(read_level() == logging::level::warning);
  };
}
