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
  return slot.finish(slot.ticket()) && calls == 1 ? 0 : 1;
}
