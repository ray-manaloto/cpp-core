// The same sender works with a manually completed wait and with a reactor.
import com.rsm.exec;

#include <array>
#include <cpp-core/exec.hpp>
#include <optional>
#include <thread>
#include <type_traits>
#include <ut/ut.hpp>
#include <utility>

namespace {

using namespace ut;
namespace loop = com::rsm::exec;
namespace ex = loop::execution;

struct outcome {
  unsigned values{};
  unsigned stops{};
  loop::error failure{};
};

struct receiver {
  using receiver_concept = ex::receiver_tag;
  outcome& result;
  ex::inplace_stop_token token{};

  auto get_env() const noexcept { return ex::prop{ex::get_stop_token, token}; }
  void set_value() && noexcept { ++result.values; }
  void set_stopped() && noexcept { ++result.stops; }
  void set_error(loop::error e) && noexcept { result.failure = e; }
};

suite exec_tests = [] {
  "a lazy sender composes and releases its place before the next start"_test =
      [] {
        loop::wait_slot first, second;
        outcome out;
        auto wait = loop::sender{first.wait()};
        static_assert(ex::sender<decltype(wait)>);
        static_assert(std::is_aggregate_v<decltype(wait)>);
        static_assert(sizeof(wait) == sizeof(void*));
        auto chain = wait | ex::let_value([&]() noexcept { return wait; });
        int calls = 0;
        auto both =
            ex::when_all(std::move(chain), loop::sender{second.wait()}) |
            ex::then([&, payload = std::array<char, 4096>{}]() noexcept {
              calls += 1 + payload.back();
            });
        auto op = ex::connect(std::move(both), receiver{out});
        expect(!first.pending() && !second.pending());
        ex::start(op);
        auto const old = first.ticket();
        expect(first.finish(old));
        expect(first.pending() && first.ticket() != old);
        expect(!first.finish(old));
        expect(second.finish(second.ticket()));
        expect(calls == 0);
        expect(first.finish(first.ticket()));
        expect(calls == 1 && out.values == 1 && out.stops == 0);
      };

  "a duplicate cannot steal a wait and a cancellation completes once"_test =
      [] {
        loop::wait_slot place;
        outcome a, b, c;
        auto wait = loop::sender{place.wait()};
        auto first = ex::connect(wait, receiver{a});
        auto second = ex::connect(wait, receiver{b});
        auto third = ex::connect(wait, receiver{c});
        ex::start(first);
        expect(!place.stopping());
        ex::start(second);
        expect(b.failure == loop::error::already_waiting);
        expect(place.cancel());
        ex::start(third);
        expect(c.failure == loop::error::still_ending);
        auto const ticket = place.ticket();
        expect(place.finish(ticket));
        expect(!place.finish(ticket) && !place.cancel());
        expect(a.stops == 1 && a.values == 0);
      };

  "a stop from another thread only requests owner-thread completion"_test = [] {
    loop::wait_slot place;
    outcome out;
    ex::inplace_stop_source stop;
    auto wait = loop::sender{place.wait()};
    auto op = ex::connect(wait, receiver{out, stop.get_token()});
    ex::start(op);
    std::thread other([&] { stop.request_stop(); });
    other.join();
    expect(place.stopping() && out.stops == 0);
    expect(place.finish(place.ticket()));
    expect(out.stops == 1 && out.values == 0);
    auto stopped = ex::connect(wait, receiver{out, stop.get_token()});
    ex::start(stopped);
    expect(!place.pending() && out.stops == 2);
  };

  "only the owner and the matching place may complete a wait"_test = [] {
    loop::wait_slot place, other;
    outcome a, b;
    auto wait = loop::sender{place.wait()};
    auto op = ex::connect(wait, receiver{a});
    auto duplicate = ex::connect(wait, receiver{b});
    ex::start(op);
    auto const ticket = place.ticket();
    bool accepted = true;
    std::thread foreign([&] {
      ex::start(duplicate);
      accepted = place.finish(ticket) || place.cancel();
    });
    foreign.join();
    expect(!accepted && b.failure == loop::error::wrong_thread);
    expect(!place.finish({&other, ticket.generation}));
    expect(place.finish(ticket, loop::error::closed));
    expect(a.failure == loop::error::closed && a.values == 0);
  };

  "closing with a wait detaches the stop callback before a late stop"_test =
      [] {
        std::optional<loop::wait_slot> place{std::in_place};
        outcome out;
        ex::inplace_stop_source stop;
        auto op = ex::connect(loop::sender{place->wait()},
                              receiver{out, stop.get_token()});
        ex::start(op);
        place.reset();
        stop.request_stop();
        expect(out.stops == 1 && out.values == 0);
      };

  "a receiver cannot arm a place during destruction"_test = [] {
    std::optional<loop::wait_slot> place{std::in_place};
    outcome first, second;
    auto wait = loop::sender{place->wait()};
    auto rearm = ex::connect(wait, receiver{second});
    auto op = ex::connect(
        wait | ex::upon_stopped([&]() noexcept { ex::start(rearm); }),
        receiver{first});
    ex::start(op);
    place.reset();
    expect(first.values == 1 && second.failure == loop::error::closed);
  };

  "reused storage resumes its tickets and refuses to wrap"_test = [] {
    std::optional<loop::wait_slot> place{std::in_place, ~0ULL - 2};
    outcome out;
    auto first = ex::connect(loop::sender{place->wait()}, receiver{out});
    ex::start(first);
    auto const old = place->ticket();
    expect(place->finish(old));
    place.emplace(old.generation);
    auto next = ex::connect(loop::sender{place->wait()}, receiver{out});
    ex::start(next);
    expect(!place->finish(old) && place->finish(place->ticket()));
    auto last = ex::connect(loop::sender{place->wait()}, receiver{out});
    ex::start(last);
    expect(!place->pending() && !place->stopping());
    expect(out.values == 2 && out.failure == loop::error::exhausted);
  };
};

}  // namespace

int main() {}
