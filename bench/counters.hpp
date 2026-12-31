#pragma once

// Hardware and kernel counters, and the number of heap requests. The counters
// of the benchmark library leave out the kernel, where most of a wake happens.

#include <sys/resource.h>
#include <unistd.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstdlib>

#ifdef __linux__
#include <linux/perf_event.h>
#include <sys/syscall.h>
#elif defined(__APPLE__)
#include <libproc.h>
#include <mach/mach.h>
#endif

namespace counters {
#ifdef __linux__
inline constexpr std::size_t count = 6;
inline constexpr std::array<char const*, count> names{
    "instr_user",    "instr_kernel", "cycles_user",
    "cycles_kernel", "syscalls",     "switches"};
// The tracepoint runs hundreds of kernel instructions for each system call.
// Counting calls together with instructions would charge that to the engine.
inline constexpr unsigned passes = 2;
constexpr auto pass_of(std::size_t i) -> unsigned { return i == 4 ? 1 : 0; }
inline constexpr char const* scope = "owner thread";

// Counts the thread that creates it.
class reader {
 public:
  explicit reader(unsigned pass) {
    if (pass == pass_of(4)) {
      open_calls();
      return;
    }
    open(0, PERF_TYPE_HARDWARE, PERF_COUNT_HW_INSTRUCTIONS, false);
    open(1, PERF_TYPE_HARDWARE, PERF_COUNT_HW_INSTRUCTIONS, true);
    open(2, PERF_TYPE_HARDWARE, PERF_COUNT_HW_CPU_CYCLES, false);
    open(3, PERF_TYPE_HARDWARE, PERF_COUNT_HW_CPU_CYCLES, true);
  }
  reader(reader const&) = delete;
  auto operator=(reader const&) -> reader& = delete;
  ~reader() {
    for (int fd : fds_)
      if (fd >= 0) ::close(fd);
  }
  auto read() const -> std::array<long long, count> {
    std::array<long long, count> out{};
    for (std::size_t i = 0; i < fds_.size(); ++i) {
      if (fds_[i] < 0) continue;
      struct {
        long long value, enabled, running;
      } got{};
      if (::read(fds_[i], &got, sizeof(got)) != sizeof(got))
        fail("cannot read a counter");
      // The kernel estimates a counter that had to share its register.
      if (got.enabled != got.running) fail("a counter was not always running");
      out[i] = got.value;
    }
    rusage usage{};
    ::getrusage(RUSAGE_THREAD, &usage);
    out[5] = usage.ru_nvcsw;
    return out;
  }

 private:
  [[noreturn]] static void fail(char const* what) {
    std::perror(what);
    std::abort();
  }
  void open_calls() {
    // The number of this tracepoint differs between kernels, and only root
    // may look it up in tracefs.
    auto const* id = std::getenv("CPP_CORE_BENCH_SYS_ENTER");
    if (!id) fail("set CPP_CORE_BENCH_SYS_ENTER (see bench/README.md)");
    open(4, PERF_TYPE_TRACEPOINT, std::strtoull(id, nullptr, 10), true);
  }
  void open(std::size_t i, unsigned type, unsigned long long config,
            bool kernel) {
    perf_event_attr attr{};
    attr.size = sizeof(attr);
    attr.type = type;
    attr.config = config;
    attr.exclude_hv = 1;
    if (type == PERF_TYPE_HARDWARE) {
      attr.exclude_kernel = !kernel;
      attr.exclude_user = kernel;
    }
    attr.read_format =
        PERF_FORMAT_TOTAL_TIME_ENABLED | PERF_FORMAT_TOTAL_TIME_RUNNING;
    fds_[i] = static_cast<int>(
        ::syscall(SYS_perf_event_open, &attr, 0, -1, -1, PERF_FLAG_FD_CLOEXEC));
    if (fds_[i] < 0) fail("perf_event_open");
  }
  std::array<int, 5> fds_{-1, -1, -1, -1, -1};
};
#elif defined(__APPLE__)
inline constexpr std::size_t count = 5;
inline constexpr std::array<char const*, count> names{
    "instr", "cycles", "syscalls", "syscalls_mach", "switches"};
// Without root there is no split by thread, or between user and kernel.
inline constexpr char const* scope = "owner process";
inline constexpr unsigned passes = 1;
constexpr auto pass_of([[maybe_unused]] std::size_t i) -> unsigned { return 0; }

class reader {
 public:
  explicit reader([[maybe_unused]] unsigned pass) {}
  auto read() const -> std::array<long long, count> {
    rusage_info_v4 usage{};
    task_events_info events{};
    mach_msg_type_number_t size = TASK_EVENTS_INFO_COUNT;
    if (::proc_pid_rusage(::getpid(), RUSAGE_INFO_V4,
                          reinterpret_cast<rusage_info_t*>(&usage)) ||
        ::task_info(mach_task_self(), TASK_EVENTS_INFO,
                    reinterpret_cast<task_info_t>(&events),
                    &size) != KERN_SUCCESS)
      std::abort();
    return {static_cast<long long>(usage.ri_instructions),
            static_cast<long long>(usage.ri_cycles), events.syscalls_unix,
            events.syscalls_mach, events.csw};
  }
};
#endif
}  // namespace counters

namespace heap {
inline std::atomic<bool> counting{};
inline std::atomic<unsigned long long> requests{};

inline void note() noexcept {
  if (counting.load(std::memory_order_relaxed))
    requests.fetch_add(1, std::memory_order_relaxed);
}
}  // namespace heap
