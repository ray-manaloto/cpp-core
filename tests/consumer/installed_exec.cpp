#include <cpp-core/exec.hpp>

namespace loop = com::rsm::exec;
namespace ex = loop::execution;

struct receiver {
  using receiver_concept = ex::receiver_tag;
  int &calls;
  void set_value() && noexcept { ++calls; }
  void set_error(loop::error) && noexcept { calls = -1; }
  void set_stopped() && noexcept { calls = -1; }
};

auto main() -> int {
  int calls = 0;
  loop::wait_slot slot;
  auto op = ex::connect(loop::sender{slot.wait()}, receiver{calls});
  ex::start(op);
  if (!slot.finish(slot.ticket()) || calls != 1)
    return 1;

  loop::loop reactor({.timers = 1});
  auto timer = ex::connect(loop::sender{reactor.after(0)}, receiver{calls});
  ex::start(timer);
  auto result = reactor.poll();
  reactor.close();
  return result == loop::error::none && calls == 2 ? 0 : 2;
}
