// Import the module alone, without the sender adapter or a standard header.
import com.rsm.exec;

namespace loop = com::rsm::exec;

struct wait : loop::completion {
  wait() noexcept : completion{.deliver = record, .stop_requested = never} {}

  static void record(loop::completion* state, loop::error result) noexcept {
    auto& self = *static_cast<wait*>(state);
    self.last = result;
    ++self.calls;
  }
  static bool never(loop::completion*) noexcept { return false; }

  [[nodiscard]] bool delivered_once() const noexcept {
    return calls == 1 && last == loop::error::none;
  }

  loop::error last = loop::error::closed;
  int calls = 0;
};

auto main() -> int {
  wait manual;
  loop::wait_slot slot;
  slot.wait().start(manual);
  if (!slot.finish(slot.ticket()) || !manual.delivered_once()) return 1;

  wait timer;
  loop::loop reactor({.timers = 1});
  reactor.after(0).start(timer);
  auto result = reactor.poll();
  reactor.close();
  return result == loop::error::none && timer.delivered_once() ? 0 : 2;
}
