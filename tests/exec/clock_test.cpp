// A change of the wall clock must not move the loop's timers. GCC 16.2 returns
// the wall clock from steady_clock on macOS. These cases change no system
// clock: only this process sees the jump. They poll, so a fault cannot hang.
import com.rsm.exec;

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <thread>
#include <ut/ut.hpp>

// Seconds added to every read of the wall clock.
#ifdef CPP_CORE_TEST_PLANT_WALL_CLOCK
#include <time.h>
std::atomic<long> wall_clock_jump{};

namespace {
template <class Clock>
auto wall() noexcept -> typename Clock::time_point {
  using namespace std::chrono;
  timespec t{};
  ::clock_gettime(CLOCK_REALTIME, &t);
  return typename Clock::time_point(duration_cast<typename Clock::duration>(
      seconds(t.tv_sec + wall_clock_jump) + nanoseconds(t.tv_nsec)));
}
}  // namespace

// The planted fault. These definitions replace the library's own in this
// program, also for the loop.
auto std::chrono::steady_clock::now() noexcept -> time_point {
  return wall<steady_clock>();
}
auto std::chrono::system_clock::now() noexcept -> time_point {
  return wall<system_clock>();
}
#else
// The library's own clocks. exec/wall_clock.cpp adds the jump below them.
extern std::atomic<long> wall_clock_jump;
#endif

namespace {
using namespace ut;
namespace io = com::rsm::exec;
using std::chrono::milliseconds;

constexpr long hour = 3600;
constexpr long long half_hour_ms = 1'800'000;

struct waited : io::completion {
  int calls{};
  io::error result{};
  waited()
      : io::completion{[](io::completion* op, io::error code) noexcept {
                         auto& self = *static_cast<waited*>(op);
                         ++self.calls;
                         self.result = code;
                       },
                       [](io::completion*) noexcept { return false; }} {}
  bool ended(io::error expected) const {
    return calls == 1 && result == expected;
  }
};

template <class Done>
void poll_until(io::loop& reactor, Done done) {
  for (int i = 0; i < 2000 && !done(); ++i) {
    std::this_thread::sleep_for(milliseconds(1));
    expect(reactor.poll() == io::error::none);
  }
}

suite clock_tests = [] {
  "the jump reaches the wall clock"_test = [] {
    auto now = [] { return std::chrono::system_clock::now(); };
    wall_clock_jump = 0;
    auto before = now();
    wall_clock_jump = hour;
    auto moved = now() - before;
    wall_clock_jump = 0;
    expect(moved > milliseconds(half_hour_ms));
  };

  "a wall clock set back delays no timer"_test = [] {
    wall_clock_jump = 0;
    io::loop reactor({.timers = 1});
    waited ordinary, safety;
    reactor.after(50).start(ordinary);
    reactor.safety_after(50).start(safety);
    wall_clock_jump = -hour;
    poll_until(reactor, [&] { return ordinary.calls && safety.calls; });
    expect(ordinary.ended(io::error::none));
    expect(safety.ended(io::error::none));
    reactor.close();
    wall_clock_jump = 0;
  };

  // The short timer makes both engines look at all of their timers.
  "a wall clock set forward ends no timer early"_test = [] {
    wall_clock_jump = 0;
    io::loop reactor({.timers = 2});
    waited brief, ordinary, safety;
    reactor.after(20).start(brief);
    reactor.after(half_hour_ms).start(ordinary);
    reactor.safety_after(half_hour_ms).start(safety);
    wall_clock_jump = hour;
    poll_until(reactor, [&] { return brief.calls != 0; });
    expect(brief.ended(io::error::none));
    expect(!ordinary.calls && !safety.calls);
    reactor.close();
    expect(ordinary.ended(io::error::cancelled));
    expect(safety.ended(io::error::cancelled));
    wall_clock_jump = 0;
  };
};
}  // namespace

int main() {}
