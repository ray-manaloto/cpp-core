// Measures the event loop from outside. The same source is built against each
// engine, so a difference between two binaries is a difference between engines.
import com.rsm.exec;

#include <benchmark/benchmark.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cpp-core/exec.hpp>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "bench/counters.hpp"

namespace {
namespace io = com::rsm::exec;
namespace ex = io::execution;
using io::error;
using io::loop;

void require(bool ok, char const* what) {
  if (ok) return;
  std::fprintf(stderr, "exec_bench: %s\n", what);
  std::abort();
}

auto now_ns() noexcept -> long long {
  // CLOCK_MONOTONIC on Linux. On macOS the Mach clock with clang-p2996, but
  // the wall clock in steps of 1 us with GCC 16.2 (#125). Every process sees
  // the same origin, so a time from the waker is comparable here.
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

auto thread_cpu_ns() noexcept -> long long {
  timespec t{};
  ::clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return t.tv_sec * 1'000'000'000LL + t.tv_nsec;
}

// How often this thread blocked. macOS counts that for the whole process only.
auto thread_blocks() noexcept -> std::optional<long> {
#ifdef __linux__
  rusage usage{};
  ::getrusage(RUSAGE_THREAD, &usage);
  return usage.ru_nvcsw;
#else
  return {};
#endif
}

struct arrival {
  unsigned calls{};
  long long at{};
  error value{};
};

struct receiver {
  using receiver_concept = ex::receiver_tag;
  arrival* out;
  ex::inplace_stop_token token{};
  auto get_env() const noexcept { return ex::prop{ex::get_stop_token, token}; }
  void done(error e) const noexcept {
    out->at = now_ns();
    out->value = e;
    ++out->calls;
  }
  void set_value() && noexcept { done(error::none); }
  void set_error(error e) && noexcept { done(e); }
  void set_stopped() && noexcept { done(error::cancelled); }
};

// Keeps an operation state in place, so that a container can hold it.
template <class Source>
struct waiting {
  ex::connect_result_t<io::sender<Source>, receiver> op;
  waiting(Source source, arrival& out, ex::inplace_stop_token token = {})
      : op(ex::connect(io::sender{source}, receiver{&out, token})) {
    ex::start(op);
  }
};

struct pair {
  int fd[2]{-1, -1};
  pair() { require(!::socketpair(AF_UNIX, SOCK_STREAM, 0, fd), "socketpair"); }
  pair(pair const&) = delete;
  auto operator=(pair const&) -> pair& = delete;
  ~pair() {
    ::close(fd[0]);
    ::close(fd[1]);
  }
  void send() const { require(::write(fd[1], "x", 1) == 1, "write"); }
};

// Lets the owner finish the previous operation and fall asleep.
constexpr unsigned pause_us = 150;

// Shared between the owner and its waker, which can be another process.
struct control {
  std::atomic<unsigned long long> armed{}, served{}, published{};
  std::atomic<long long> sent{};
  std::atomic<ex::inplace_stop_source*> stop{};
  std::atomic<bool> quit{};
  unsigned word{};
};

struct shared_control {
  control* at;
  shared_control() {
    void* p = ::mmap(nullptr, sizeof(control), PROT_READ | PROT_WRITE,
                     MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    require(p != MAP_FAILED, "mmap");
    at = new (p) control;
  }
  shared_control(shared_control const&) = delete;
  auto operator=(shared_control const&) -> shared_control& = delete;
  ~shared_control() { ::munmap(at, sizeof(control)); }
};

enum class from { thread, process };

// Calls `act` once for each number that the owner puts into `armed`.
class waker {
 public:
  template <class Act>
  waker(from where, control& c, Act act) : shared_(c) {
    if (where == from::thread) {
      thread_ = std::thread([&c, act] { serve(c, act, 0); });
      return;
    }
    auto const parent = ::getpid();
    child_ = ::fork();
    require(child_ >= 0, "fork");
    if (!child_) {
      serve(c, act, parent);
      ::_exit(0);
    }
  }
  waker(waker const&) = delete;
  auto operator=(waker const&) -> waker& = delete;
  ~waker() {
    shared_.quit = true;
    if (thread_.joinable()) thread_.join();
    if (child_ > 0) {
      int status{};
      require(::waitpid(child_, &status, 0) == child_ && !status, "waker");
    }
    require(shared_.served == shared_.armed, "one wake for each operation");
  }

 private:
  template <class Act>
  static void serve(control& c, Act const& act, pid_t parent) {
    unsigned long long served{};
    while (!c.quit && (!parent || ::getppid() == parent)) {
      ::usleep(pause_us);
      auto const next = c.armed.load(std::memory_order_acquire);
      if (next == served) continue;
      served = next;
      c.served.fetch_add(1, std::memory_order_relaxed);
      c.sent.store(now_ns(), std::memory_order_release);
      act();
    }
  }
  control& shared_;
  std::thread thread_;
  pid_t child_{-1};
};

struct sample {
  long long ns{};
  bool slept{};
  unsigned long long polls{};
};

auto quantile(std::vector<long long> const& sorted, double q) -> double {
  auto const last = static_cast<double>(sorted.size() - 1);
  return static_cast<double>(sorted[static_cast<std::size_t>(q * last + 0.5)]);
}

enum class owner { alone, asleep, busy };

std::array<bool, counters::count> usable{};

// Ends the program if a case takes far longer than any case needs. A wake that
// is lost, or a waker process that died, would leave the owner asleep forever.
struct deadline {
  deadline() {
    ::signal(SIGALRM, [](int) {
      constexpr std::string_view text = "a case did not end within 30 s\n";
      (void)!::write(STDERR_FILENO, text.data(), text.size());
      ::_exit(1);
    });
    ::alarm(30);
  }
  deadline(deadline const&) = delete;
  auto operator=(deadline const&) -> deadline& = delete;
  ~deadline() { ::alarm(0); }
};

// Several passes over the same operation. The first takes a time for each
// operation. The others take no times and read the counters at their ends.
template <class Operation>
void measure(benchmark::State& state, owner mode, Operation operation,
             double per = 1) {
  deadline const limit;
  std::vector<long long> times;
  times.reserve(static_cast<std::size_t>(state.max_iterations));
  unsigned long long slept{}, polls{};
  for ([[maybe_unused]] auto _ : state) {
    sample const s = operation(true);
    state.SetIterationTime(static_cast<double>(s.ns) * 1e-9);
    // Only a wake that provably found its owner asleep counts as one.
    if (mode != owner::asleep || s.slept) times.push_back(s.ns);
    slept += s.slept;
    polls += s.polls;
  }
  auto const rounds = static_cast<std::size_t>(state.max_iterations);
  auto const count = static_cast<double>(rounds);
  if (mode == owner::asleep && static_cast<double>(slept) < 0.9 * count) {
    state.SkipWithError("the owner was awake when its wake came");
    return;
  }
  std::ranges::sort(times);
  state.counters["p50_ns"] = quantile(times, 0.50) / per;
  state.counters["p99_ns"] = quantile(times, 0.99) / per;
  if (mode != owner::alone)
    state.counters["slept"] = static_cast<double>(slept) / count;
  if (mode == owner::busy) {
    // What a spinning owner executes depends on how long it spins.
    state.counters["polls"] = static_cast<double>(polls) / count;
    return;
  }
  heap::requests = 0;
  for (unsigned pass = 0; pass < counters::passes; ++pass) {
    counters::reader const reader(pass);
    heap::counting = true;
    auto const before = reader.read();
    for (std::size_t i = 0; i < rounds; ++i) (void)operation(false);
    auto const after = reader.read();
    heap::counting = false;
    for (std::size_t i = 0; i < counters::count; ++i) {
      if (!usable[i] || counters::pass_of(i) != pass) continue;
      state.counters[counters::names[i]] =
          static_cast<double>(after[i] - before[i]) / count / per;
    }
  }
  state.counters["heap"] = static_cast<double>(heap::requests.load()) /
                           counters::passes / count / per;
}

// The owner sleeps in run_one(), or a busy one keeps calling poll().
auto run(loop& reactor, arrival const& out, unsigned wanted, owner mode)
    -> unsigned long long {
  unsigned long long polls{};
  while (out.calls < wanted) {
    auto const e = mode == owner::busy ? reactor.poll() : reactor.run_one();
    require(e == error::none, "the loop failed");
    ++polls;
  }
  return polls;
}

// One operation that another thread or process ends. Its time runs from just
// before the waker acts until the last receiver runs.
template <class Wait>
auto remote(control& c, bool timed, Wait wait) -> sample {
  auto const blocks = timed ? thread_blocks() : std::nullopt;
  auto const cpu = timed ? thread_cpu_ns() : 0;
  auto const entered = timed ? now_ns() : 0;
  c.armed.fetch_add(1, std::memory_order_release);
  sample s;
  long long const arrived = wait(s);
  if (!timed) return s;
  auto const used = thread_cpu_ns() - cpu;
  auto const sent = c.sent.load(std::memory_order_acquire);
  s.ns = arrived - sent;
  // The owner did not run when the wake was sent, if far more time had passed
  // by then than it used on a processor in the whole operation.
  s.slept = sent - entered > 50'000 && used < (sent - entered) / 2;
  // The wake finds a preempted owner before it blocks, so it never does.
  if (blocks && thread_blocks() == blocks) s.slept = false;
  return s;
}

void stop_from_thread(benchmark::State& state, owner mode) {
  pair quiet;
  shared_control shared;
  auto& c = *shared.at;
  loop reactor({.handles = 1, .timers = 1});
  auto const key = reactor.add(quiet.fd[0]).key;
  // request_stop() can still be running when the receiver runs. Two sources in
  // turn keep the one that it uses alive, and `other` joins before they go.
  std::optional<ex::inplace_stop_source> stops[2];
  waker other(from::thread, c, [&c] { c.stop.load()->request_stop(); });
  unsigned turn{};
  measure(state, mode, [&](bool timed) {
    arrival out;
    auto& stop = stops[turn ^= 1].emplace();
    waiting op(reactor.read(key), out, stop.get_token());
    c.stop = &stop;
    auto const s = remote(c, timed, [&](sample& result) {
      result.polls = run(reactor, out, 1, mode);
      return out.at;
    });
    require(out.calls == 1 && out.value == error::cancelled, "stop");
    return s;
  });
}

void bell(benchmark::State& state, owner mode) {
  auto const followers = static_cast<unsigned>(state.range(0));
  shared_control shared;
  auto& c = *shared.at;
  // The loop can still write to the flags when it closes.
  std::deque<std::uint64_t> flags(followers, 1ULL << 40);
  loop reactor({.followers = followers, .timers = 1});
  std::vector<loop::follower> keys;
  for (auto& flag : flags) {
    auto const added = reactor.follow(&flag, flag);
    require(added.result == error::none, "follow");
    keys.push_back(added.key);
  }
  int const writer = reactor.writer();
  waker other(from::process, c, [writer] {
    require(io::bell::ring(writer) == io::bell::delivery::sent, "ring");
  });
  std::vector<std::optional<waiting<loop::bell_source>>> ops(followers);
  unsigned long long stamp = 1ULL << 40;
  auto const silent = []([[maybe_unused]] void* page) noexcept {
    return false;
  };
  measure(state, mode, [&](bool timed) {
    arrival out;
    ++stamp;
    for (unsigned i = 0; i < followers; ++i)
      ops[i].emplace(reactor.wait(keys[i], stamp, silent), out);
    auto const s = remote(c, timed, [&](sample& result) {
      result.polls = run(reactor, out, followers, mode);
      return out.at;
    });
    require(out.calls == followers && out.value == error::none, "bell");
    return s;
  });
}

// The other sockets have a pending read as well, but nothing arrives there.
void read_later(benchmark::State& state) {
  auto const sockets = static_cast<unsigned>(state.range(0));
  std::deque<pair> wires(sockets);
  auto const& wire = wires.front();
  shared_control shared;
  auto& c = *shared.at;
  std::deque<waiting<loop::source>> quiet;
  arrival none;
  loop reactor({.handles = sockets, .timers = 1});
  for (unsigned i = 1; i < sockets; ++i)
    quiet.emplace_back(reactor.read(reactor.add(wires[i].fd[0]).key), none);
  auto const key = reactor.add(wire.fd[0]).key;
  waker other(from::process, c, [&wire] { wire.send(); });
  measure(state, owner::asleep, [&](bool timed) {
    arrival out;
    waiting op(reactor.read(key), out);
    auto const s = remote(c, timed, [&](sample& result) {
      result.polls = run(reactor, out, 1, owner::asleep);
      return out.at;
    });
    char bytes[2];
    require(out.calls == 1 && out.value == error::none &&
                ::read(wire.fd[0], bytes, 2) == 1,
            "expected one byte");
    return s;
  });
  require(!none.calls, "a quiet wait ended");
  reactor.close();
}

// No loop takes part here, so both engines must give the same numbers.
void address_wait(benchmark::State& state) {
  require(io::address::available(), "address waits are off");
  shared_control shared;
  auto& c = *shared.at;
  waker other(from::process, c, [&c] {
    c.published.fetch_add(1, std::memory_order_release);
    require(io::address::wake(c.word) != io::address::wake_result::failed,
            "address wake");
  });
  struct view {
    control& c;
    unsigned long long seen{};
  } reader{c};
  auto const news = [](void* raw) noexcept {
    auto const& v = *static_cast<view*>(raw);
    return v.c.published.load(std::memory_order_acquire) != v.seen;
  };
  measure(state, owner::asleep, [&](bool timed) {
    return remote(c, timed, [&](sample&) {
      while (!news(&reader)) {
        auto const r = io::address::wait(c.word, &reader, news, 1'000'000'000);
        require(r == io::address::wait_result::ready, "address wait");
      }
      auto const at = now_ns();
      ++reader.seen;
      return at;
    });
  });
}

// An operation that the owner ends by itself.
template <class Work>
auto local(bool timed, Work work) -> sample {
  if (!timed) {
    work();
    return {};
  }
  auto const start = now_ns();
  work();
  return {.ns = now_ns() - start};
}

// The bytes stay unread, so every wait finds its socket ready.
void read_ready(benchmark::State& state) {
  auto const sockets = static_cast<unsigned>(state.range(0));
  std::deque<pair> wires(sockets);
  loop reactor({.handles = sockets, .timers = 1});
  std::vector<loop::handle> keys;
  for (auto const& wire : wires) {
    wire.send();
    keys.push_back(reactor.add(wire.fd[0]).key);
  }
  std::vector<std::optional<waiting<loop::source>>> ops(sockets);
  auto const once = [&](bool timed) {
    arrival out;
    auto const s = local(timed, [&] {
      for (unsigned i = 0; i < sockets; ++i)
        ops[i].emplace(reactor.read(keys[i]), out);
      run(reactor, out, sockets, owner::alone);
    });
    require(out.calls == sockets && out.value == error::none, "read");
    return s;
  };
  measure(state, owner::alone, once, sockets);
}

void timer_due(benchmark::State& state) {
  loop reactor({.timers = 1});
  measure(state, owner::alone, [&](bool timed) {
    arrival out;
    auto const s = local(timed, [&] {
      waiting op(reactor.after(0), out);
      run(reactor, out, 1, owner::alone);
    });
    require(out.calls == 1 && out.value == error::none, "timer");
    return s;
  });
}

void timer_cancel(benchmark::State& state) {
  loop reactor({.timers = 1});
  measure(state, owner::alone, [&](bool timed) {
    arrival out;
    auto const s = local(timed, [&] {
      ex::inplace_stop_source stop;
      waiting op(reactor.after(3'600'000), out, stop.get_token());
      stop.request_stop();
      run(reactor, out, 1, owner::alone);
    });
    require(out.calls == 1 && out.value == error::cancelled, "cancel");
    return s;
  });
}

void helper(benchmark::State& state) {
  loop reactor({.timers = 1});
  auto const task = [](void* ran) noexcept {
    ++*static_cast<unsigned*>(ran);
    return error::none;
  };
  measure(state, owner::alone, [&](bool timed) {
    arrival out;
    unsigned ran{};
    auto const s = local(timed, [&] {
      waiting op(reactor.submit(task, &ran), out);
      run(reactor, out, 1, owner::alone);
    });
    require(out.calls == 1 && out.value == error::none && ran == 1, "helper");
    return s;
  });
}

// One pass over a loop that has waits but no news.
void poll_quiet(benchmark::State& state) {
  auto const handles = static_cast<unsigned>(state.range(0));
  std::deque<pair> wires(handles);
  std::deque<waiting<loop::source>> reads;
  arrival out;
  loop reactor({.handles = handles, .timers = 1});
  for (auto const& wire : wires)
    reads.emplace_back(reactor.read(reactor.add(wire.fd[0]).key), out);
  require(reactor.poll() == error::none, "poll");
  measure(state, owner::alone, [&](bool timed) {
    auto const s =
        local(timed, [&] { require(reactor.poll() == error::none, "poll"); });
    require(!out.calls, "a quiet wait ended");
    return s;
  });
  reactor.close();
}

// A counter that stands still would look like a perfect result. Leave out one
// that misses known work, and name it in the report.
auto check_counters() -> std::string {
  constexpr long long calls = 1000;
  std::string rejected;
  for (unsigned pass = 0; pass < counters::passes; ++pass) {
    counters::reader const reader(pass);
    heap::requests = 0;
    heap::counting = true;
    auto const before = reader.read();
    for (long long i = 0; i < calls; ++i) {
      benchmark::DoNotOptimize(::getppid());
      ::operator delete(::operator new(17));
    }
    auto const after = reader.read();
    heap::counting = false;
    require(heap::requests == calls, "the heap counter missed a request");
    for (std::size_t i = 0; i < counters::count; ++i) {
      if (counters::pass_of(i) != pass) continue;
      std::string_view const name = counters::names[i];
      auto const n = after[i] - before[i];
      // Reading the counters takes a few system calls as well.
      usable[i] = name == "syscalls"           ? n >= calls && n < calls + 20
                  : name.starts_with("instr")  ? n > calls
                  : name.starts_with("cycles") ? n > calls
                                               : true;
      if (!usable[i]) rejected += std::string(name) + " ";
    }
  }
  return rejected.empty() ? "none" : rejected;
}

// Fixed counts, so that both engines do the same work.
constexpr int remote_rounds = 1000;
constexpr int local_rounds = 20000;

BENCHMARK_CAPTURE(stop_from_thread, asleep, owner::asleep)
    ->Name("wake/thread/asleep")
    ->Iterations(remote_rounds)
    ->UseManualTime();
BENCHMARK_CAPTURE(stop_from_thread, busy, owner::busy)
    ->Name("wake/thread/busy")
    ->Iterations(remote_rounds)
    ->UseManualTime();
BENCHMARK_CAPTURE(bell, asleep, owner::asleep)
    ->Name("bell/process/asleep")
    ->Arg(1)
    ->Arg(64)
    ->Iterations(remote_rounds)
    ->UseManualTime();
BENCHMARK_CAPTURE(bell, busy, owner::busy)
    ->Name("bell/process/busy")
    ->Arg(1)
    ->Iterations(remote_rounds)
    ->UseManualTime();
BENCHMARK(address_wait)
    ->Name("address/process/asleep")
    ->Iterations(remote_rounds)
    ->UseManualTime();
BENCHMARK(read_later)
    ->Name("read/later")
    ->Arg(1)
    ->Arg(64)
    ->Iterations(remote_rounds)
    ->UseManualTime();
BENCHMARK(read_ready)
    ->Name("read/ready")
    ->Arg(1)
    ->Arg(64)
    ->Iterations(local_rounds / 10)
    ->UseManualTime();
BENCHMARK(timer_due)
    ->Name("timer/due")
    ->Iterations(local_rounds)
    ->UseManualTime();
BENCHMARK(timer_cancel)
    ->Name("timer/cancel")
    ->Iterations(local_rounds)
    ->UseManualTime();
BENCHMARK(helper)->Name("helper")->Iterations(local_rounds)->UseManualTime();
BENCHMARK(poll_quiet)
    ->Name("poll/quiet")
    ->Arg(1)
    ->Arg(64)
    ->Iterations(local_rounds)
    ->UseManualTime();
}  // namespace

int main(int argc, char** argv) {
  benchmark::Initialize(&argc, argv);
  if (benchmark::ReportUnrecognizedArguments(argc, argv)) return 1;
  benchmark::AddCustomContext("rejected_counters", check_counters());
  benchmark::AddCustomContext("engine", CPP_CORE_BENCH_ENGINE);
  benchmark::AddCustomContext("compiler", CPP_CORE_BENCH_COMPILER);
  benchmark::AddCustomContext("counted", counters::scope);
  benchmark::RunSpecifiedBenchmarks();
  benchmark::Shutdown();
}
