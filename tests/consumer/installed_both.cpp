// Use both installed components in one program.
import com.rsm.logging;
#include <cpp-core/exec.hpp>

namespace loop = com::rsm::exec;
namespace ex = loop::execution;
namespace logging = com::rsm::logging;

struct receiver {
  using receiver_concept = ex::receiver_tag;
  int& calls;
  void set_value() && noexcept { ++calls; }
  void set_error(loop::error) && noexcept { calls = -1; }
  void set_stopped() && noexcept { calls = -1; }
};

auto main() -> int {
  logging::setup();
  logging::set_level(logging::level::info);

  int calls = 0;
  loop::loop reactor({.timers = 1});
  auto timer = ex::connect(loop::sender{reactor.after(0)}, receiver{calls});
  ex::start(timer);
  auto result = reactor.poll();
  reactor.close();
  if (result != loop::error::none || calls != 1) return 1;

  // The test requires this line, so print it only after every check.
  logging::info("installed components work together: calls={}", calls);
  logging::flush();
  return 0;
}
