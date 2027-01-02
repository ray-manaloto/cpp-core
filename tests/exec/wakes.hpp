#pragma once

#include <chrono>

#ifdef __linux__
#include <sys/syscall.h>
#if __has_feature(address_sanitizer)
#include <sanitizer/lsan_interface.h>
#endif
#elif defined(__APPLE__)
#include <mach/mach.h>
#endif

// These cases send a notice only after the kernel shows that its reader is
// asleep. A notice that comes first would pass without any wake.
namespace {
enum class nap { events, lock };

// Names the thread that creates it. Any thread of the process may ask.
struct sleeper {
#ifdef __linux__
  pid_t id = ::gettid();

  // Zero while the thread is blocked in the expected call, otherwise -1.
  long long sample(nap where) const {
    char path[64], text[32]{};
    std::snprintf(path, sizeof(path), "/proc/self/task/%d/syscall", id);
    int fd = ::open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0 || ::read(fd, text, sizeof(text) - 1) <= 0) std::abort();
    ::close(fd);
    if (text[0] < '0' || text[0] > '9') return -1;  // "running" or "-1 ..."
    auto call = std::strtol(text, nullptr, 10);
    if (where == nap::lock) return call == SYS_futex ? 0 : -1;
#ifdef SYS_epoll_wait
    if (call == SYS_epoll_wait) return 0;
#endif
    return call == SYS_epoll_pwait || call == SYS_epoll_pwait2 ? 0 : -1;
  }
#elif defined(__APPLE__)
  thread_act_t id = ::pthread_mach_thread_np(::pthread_self());

  // The processor time used so far while the thread waits, otherwise -1.
  // The state alone proves nothing: a thread that polls kevent without ever
  // waiting read as waiting in about 80% of the samples on macOS 27.3. Only
  // processor time that stays the same shows a sleeping thread.
  // Darwin does not name the call. Each case therefore starts the observer
  // last, so that the call under test is the only one left that can block.
  long long sample([[maybe_unused]] nap where) const {
    thread_basic_info info{};
    mach_msg_type_number_t size = THREAD_BASIC_INFO_COUNT;
    if (::thread_info(id, THREAD_BASIC_INFO,
                      reinterpret_cast<thread_info_t>(&info),
                      &size) != KERN_SUCCESS)
      std::abort();
    if (info.run_state != TH_STATE_WAITING) return -1;
    return (info.user_time.seconds + info.system_time.seconds) * 1'000'000LL +
           info.user_time.microseconds + info.system_time.microseconds;
  }
#endif

  // A short wait for a lock does not last through several samples.
  void await(nap where) const {
    long long last = -1;
    for (int same = 0; same < 3;) {
      ::usleep(500);
      auto now = sample(where);
      same = now >= 0 && now == last ? same + 1 : 0;
      last = now;
    }
  }
};

// Each case runs in its own process and sends one notice at a time.
std::chrono::steady_clock::time_point noticed{};

bool lock_woke_in_time() {
#ifdef __linux__
  // Linux libc++ checks again after two seconds even without a wake.
  return std::chrono::steady_clock::now() - noticed < std::chrono::seconds(1);
#else
  // On macOS a lost wake leaves the lock asleep until the alarm.
  return true;
#endif
}

// Run `act` on another thread once the caller sleeps.
template <class Act>
auto once_asleep(nap where, Act act) -> std::thread {
  return std::thread([owner = sleeper{}, where, act] {
    owner.await(where);
    noticed = std::chrono::steady_clock::now();
    act();
  });
}

void finish(loop& reactor, result const& out) {
  while (!out.calls && reactor.run_one() == error::none) {
  }
}

// After a lost wake some of these cases could not even close their loop. The
// alarm ends the process, and the parent reports a failed check. A timer in the
// loop is no substitute, because its deadline would wake the owner as well.
bool isolated(bool (*body)()) {
  auto child = spawn();
  if (!child) {
    arm_alarm();
    bool ok = body();
#if defined(__linux__) && __has_feature(address_sanitizer)
    // _exit skips the leak check at the end of a process.
    ok &= !__lsan_do_recoverable_leak_check();
#endif
    _exit(ok ? 0 : 1);
  }
  int status{};
  return ::waitpid(child, &status, 0) == child && WIFEXITED(status) &&
         !WEXITSTATUS(status);
}

suite wake_tests = [] {
  "a job that ends while the owner sleeps in close releases it"_test = [] {
    expect(isolated([] {
      // Release the job without an atomic. libc++ sorts the atomics into 256
      // wait entries, and a notification for one wakes the whole entry. It
      // could wake the owner in place of the notification under test.
      pair release;
      auto blocked = [](void* raw) noexcept {
        char byte;
        if (::read(static_cast<pair*>(raw)->fd[0], &byte, 1) != 1) std::abort();
        return error::none;
      };
      loop reactor({});
      result out;
      auto op = ex::connect(io::sender{reactor.submit(blocked, &release)},
                            receiver{out});
      ex::start(op);
      auto other = once_asleep(nap::lock, [&] { release.send(); });
      reactor.close();
      other.join();
      return lock_woke_in_time() && out.calls == 1 &&
             out.value == error::cancelled;
    }));
  };

  "a job that ends while the owner sleeps in the loop wakes it"_test = [] {
    expect(isolated([] {
      workload job;
      loop reactor({});
      result out;
      auto op = ex::connect(io::sender{reactor.submit(workload::run, &job)},
                            receiver{out});
      ex::start(op);
      auto other = once_asleep(nap::events, [&] { job.unblock(); });
      finish(reactor, out);
      other.join();
      reactor.close();
      return out.calls == 1 && out.value == error::none;
    }));
  };

  "a job wakes the sleeping helper"_test = [] {
    expect(isolated([] {
      loop reactor({});
      std::optional<sleeper> helper;
      auto introduce = [](void* raw) noexcept {
        static_cast<std::optional<sleeper>*>(raw)->emplace();
        return error::none;
      };
      result first, second;
      auto one = ex::connect(io::sender{reactor.submit(introduce, &helper)},
                             receiver{first});
      ex::start(one);
      finish(reactor, first);
      helper->await(nap::lock);
      noticed = std::chrono::steady_clock::now();
      auto two = ex::connect(io::sender{reactor.submit(introduce, &helper)},
                             receiver{second});
      ex::start(two);
      finish(reactor, second);
      bool const woke = lock_woke_in_time();
      // Closing the loop has to wake the helper once more.
      helper->await(nap::lock);
      noticed = std::chrono::steady_clock::now();
      reactor.close();
      return woke && lock_woke_in_time() && second.calls == 1 &&
             second.value == error::none;
    }));
  };

  "a stop from another thread wakes the sleeping owner"_test = [] {
    expect(isolated([] {
      pair p;
      loop reactor({.handles = 1});
      pending wait(reactor.read(reactor.add(p.fd[0]).key));
      auto other = once_asleep(nap::events, [&] { wait.stop.request_stop(); });
      finish(reactor, wait.out);
      other.join();
      reactor.close();
      return wait.ended(error::cancelled);
    }));
  };

  "a publisher's bell wakes the sleeping owner"_test = [] {
    expect(isolated([] {
      constexpr auto life = 1ULL << 40;
      page p{life};
      loop reactor({.followers = 1});
      auto follower = reactor.follow(&p, p.flag).key;
      result out;
      auto op =
          ex::connect(waiting(reactor, follower, life | 1), receiver{out});
      ex::start(op);
      table writer;
      writer.entries[0] = {&p.flag, 1, reactor.writer()};
      bool published{};
      auto other =
          once_asleep(nap::events, [&] { published = writer.publish(); });
      finish(reactor, out);
      other.join();
      reactor.close();
      return published && out.calls == 1 && out.value == error::none;
    }));
  };

  "a signal wakes the sleeping owner"_test = [] {
    expect(isolated([] {
      loop reactor({.signal = SIGUSR1});
      pending wait(reactor.signal());
      auto other = once_asleep(nap::events, [] {
        // Only the loop's own threads may take this signal.
        sigset_t mask{};
        if (sigemptyset(&mask) || sigaddset(&mask, SIGUSR1) ||
            ::pthread_sigmask(SIG_BLOCK, &mask, nullptr) ||
            ::kill(::getpid(), SIGUSR1))
          std::abort();
      });
      finish(reactor, wait.out);
      other.join();
      reactor.close();
      return wait.ended();
    }));
  };

  "a child that exits wakes the sleeping owner"_test = [] {
    expect(isolated([] {
      pair start;
      auto child = spawn();
      if (!child) {
        // With its own copy of the write end the child could never see EOF.
        ::close(start.fd[1]);
        char byte;
        _exit(::read(start.fd[0], &byte, 1) == 1 ? 0 : 1);
      }
      loop reactor({.handles = 1});
      pending wait(reactor.read(reactor.process(child).key));
      auto other = once_asleep(nap::events, [&] { start.send(); });
      finish(reactor, wait.out);
      other.join();
      reactor.close();
      int status{};
      return wait.ended() && ::waitpid(child, &status, 0) == child &&
             WIFEXITED(status) && !WEXITSTATUS(status);
    }));
  };
};
}  // namespace
