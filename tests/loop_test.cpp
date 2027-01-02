import com.rsm.exec;

#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <climits>
#include <cpp-core/exec.hpp>
#include <csignal>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <optional>
#include <thread>
#include <ut/ut.hpp>
#include <utility>
#ifdef __APPLE__
#include <mach/mach.h>
#include <sys/event.h>
#elif defined(__linux__)
#include <sys/epoll.h>
#include <sys/inotify.h>
#endif

#include "exec/limits.hpp"

namespace {
thread_local bool count_allocations = false;
thread_local unsigned heap_requests{};
thread_local bool fail_next_allocation{};
void* allocate(std::size_t bytes,
               std::size_t align = alignof(std::max_align_t)) {
  if (count_allocations) ++heap_requests;
  if (fail_next_allocation) {
    fail_next_allocation = false;
    throw std::bad_alloc();
  }
  void* p{};
  if (::posix_memalign(&p, align, bytes ? bytes : 1)) throw std::bad_alloc();
  return p;
}
}  // namespace
#ifdef CPP_CORE_WRAP_CALLS
namespace {
// Apply each fault only to the calling test thread and the selected operation.
thread_local int refuse_descriptor = -1;
thread_local int refusal = EBADF;
thread_local int refuse_watch{};
thread_local int watch_error = ENOSPC;
thread_local char const* replace_after_watch{};
thread_local bool overflow{};
thread_local com::rsm::exec::execution::inplace_stop_source* stop_after_read{};
thread_local unsigned fail_reserve{};
thread_local int reserve_error{};
thread_local int poll_failure{};
thread_local com::rsm::exec::loop::source const* replenish{};
thread_local unsigned refills{};
thread_local int folder_failure{};
thread_local int change_after_read = -1;
thread_local bool interrupt_write{}, refuse_socketpair{}, drain_notification{};
thread_local bool refuse_worker{};
thread_local int fail_pair_number{};
thread_local int realpath_failure{};
thread_local bool realpath_long_name{};
thread_local bool watch_signal_reset{}, saw_signal_reset{},
    signal_blocked_during_reset{}, raise_during_reset{};
thread_local void (*previous_action)(int) = nullptr;
char* fake_realpath(char* resolved) {
  if (realpath_failure != 0) {
    errno = realpath_failure;
    realpath_failure = 0;
    return nullptr;
  }
  realpath_long_name = false;
  std::memcpy(resolved, "/tmp/", 5);
  std::memset(resolved + 5, 'a', NAME_MAX + 1);
  resolved[5 + NAME_MAX + 1] = '\0';
  return resolved;
}
}  // namespace
extern "C" {
int __real_epoll_ctl(int, int, int, epoll_event*);
int __real_inotify_add_watch(int, char const*, std::uint32_t);
int __real_open(char const*, int, ...);
int __real_poll(pollfd*, nfds_t, int);
using thread_entry = void* (*)(void* arg);
int __real_pthread_create(pthread_t*, pthread_attr_t const*, thread_entry,
                          void*);
ssize_t __real_read(int, void*, std::size_t);
char* __real_realpath(char const*, char*);
char* __real___realpath_chk(char const*, char*, std::size_t);
int __real_sigaction(int, struct sigaction const*, struct sigaction*);
int __real_socketpair(int, int, int, int*);
ssize_t __real_write(int, void const*, std::size_t);

int __wrap_epoll_ctl(int queue, int op, int fd, epoll_event* event) {
  if (op == EPOLL_CTL_ADD && fd == refuse_descriptor) {
    errno = refusal;
    return -1;
  }
  return __real_epoll_ctl(queue, op, fd, event);
}
int __wrap_inotify_add_watch(int fd, char const* path, std::uint32_t mask) {
  if (refuse_watch > 0 && --refuse_watch == 0) {
    errno = watch_error;
    return -1;
  }
  auto const wd = __real_inotify_add_watch(fd, path, mask);
  if (wd >= 0 && replace_after_watch) {
    if (::rename(replace_after_watch, path)) std::abort();
    replace_after_watch = nullptr;
  }
  return wd;
}
int __wrap_open(char const* path, int flags, ...) {
  if (fail_reserve && flags == (O_RDONLY | O_CLOEXEC) &&
      std::strcmp(path, "/dev/null") == 0 && !--fail_reserve) {
    errno = reserve_error;
    return -1;
  }
  if ((flags & O_CREAT) || (flags & O_TMPFILE) == O_TMPFILE) {
    va_list args;
    va_start(args, flags);
    auto const mode = va_arg(args, mode_t);
    va_end(args);
    return __real_open(path, flags, mode);
  }
  return __real_open(path, flags);
}
int __wrap_poll(pollfd* fds, nfds_t count, int timeout) {
  if (poll_failure && count == 1 && timeout == 0) {
    errno = poll_failure;
    poll_failure = 0;
    return -1;
  }
  return __real_poll(fds, count, timeout);
}
ssize_t __wrap_read(int fd, void* data, std::size_t size) {
  if (folder_failure && size == 4096) {
    errno = folder_failure;
    folder_failure = 0;
    return -1;
  }
  if (drain_notification && size == 4096) {
    drain_notification = false;
    (void)__real_read(fd, data, size);
  }
  auto const got = __real_read(fd, data, size);
  // Keep another wake queued after each read. Bound the producer so a
  // regression fails the assertion instead of hanging the test process.
  if (replenish && got == 1 && *static_cast<char*>(data) == 'w' &&
      refills < 64) {
    ++refills;
    replenish->wake();
  }
  if (got > 0 && size == 4096 && overflow) {
    overflow = false;
    inotify_event event{};
    event.wd = -1;
    event.mask = IN_Q_OVERFLOW;
    std::memcpy(data, &event, sizeof(event));
    return sizeof(event);
  }
  if (got > 0 && size == 4096 && stop_after_read) {
    auto* stop = stop_after_read;
    stop_after_read = nullptr;
    std::thread([stop] { stop->request_stop(); }).join();
  }
  if (got > 0 && size == 4096 && change_after_read >= 0) {
    if (::mkdirat(change_after_read, "during", 0700)) std::abort();
    change_after_read = -1;
  }
  return got;
}
char* __wrap_realpath(char const* path, char* resolved) {
  if (resolved && (realpath_failure != 0 || realpath_long_name))
    return fake_realpath(resolved);
  return __real_realpath(path, resolved);
}
char* __wrap___realpath_chk(char const* path, char* resolved, std::size_t len) {
  if (resolved && realpath_long_name && len < 5 + NAME_MAX + 2) {
    realpath_long_name = false;
    errno = ERANGE;
    return nullptr;
  }
  if (resolved && (realpath_failure != 0 || realpath_long_name))
    return fake_realpath(resolved);
  return __real___realpath_chk(path, resolved, len);
}
int __wrap_sigaction(int signum, struct sigaction const* act,
                     struct sigaction* oldact) {
  int const rc = __real_sigaction(signum, act, oldact);
  // Asio resets to default before restoring the previous handler.
  // The native loop restores it directly. Probe the first transition.
  if (rc == 0 && watch_signal_reset && !saw_signal_reset && signum == SIGUSR1 &&
      act &&
      (act->sa_handler == SIG_DFL || act->sa_handler == previous_action)) {
    sigset_t current{};
    bool const blocked =
        ::pthread_sigmask(SIG_SETMASK, nullptr, &current) == 0 &&
        sigismember(&current, SIGUSR1) == 1;
    saw_signal_reset = true;
    signal_blocked_during_reset = blocked;
    if (blocked && raise_during_reset)
      ::pthread_kill(::pthread_self(), SIGUSR1);
  }
  return rc;
}
int __wrap_pthread_create(pthread_t* thread, pthread_attr_t const* attributes,
                          thread_entry start, void* arg) {
  return refuse_worker ? EAGAIN
                       : __real_pthread_create(thread, attributes, start, arg);
}
int __wrap_socketpair(int domain, int type, int protocol, int* fds) {
  if (refuse_socketpair || (fail_pair_number && !--fail_pair_number)) {
    errno = EMFILE;
    return -1;
  }
  return __real_socketpair(domain, type, protocol, fds);
}
ssize_t __wrap_write(int fd, void const* data, std::size_t size) {
  if (interrupt_write && size == 1) {
    interrupt_write = false;
    errno = EINTR;
    return -1;
  }
  return __real_write(fd, data, size);
}

void* __real_malloc(std::size_t);
void* __real_calloc(std::size_t, std::size_t);
void* __real_realloc(void*, std::size_t);
void* __real_aligned_alloc(std::size_t, std::size_t);
int __real_posix_memalign(void**, std::size_t, std::size_t);

void* __wrap_malloc(std::size_t n) {
  if (count_allocations) ++heap_requests;
  return __real_malloc(n);
}
void* __wrap_calloc(std::size_t n, std::size_t bytes) {
  if (count_allocations) ++heap_requests;
  return __real_calloc(n, bytes);
}
void* __wrap_realloc(void* p, std::size_t bytes) {
  if (count_allocations) ++heap_requests;
  return __real_realloc(p, bytes);
}
void* __wrap_aligned_alloc(std::size_t alignment, std::size_t bytes) {
  if (count_allocations) ++heap_requests;
  return __real_aligned_alloc(alignment, bytes);
}
int __wrap_posix_memalign(void** p, std::size_t alignment, std::size_t bytes) {
  if (count_allocations) ++heap_requests;
  return __real_posix_memalign(p, alignment, bytes);
}
}
#endif

void* operator new(std::size_t n) { return allocate(n); }
void* operator new[](std::size_t n) { return allocate(n); }
void* operator new(std::size_t n, std::align_val_t a) {
  return allocate(n, std::size_t(a));
}
void* operator new[](std::size_t n, std::align_val_t a) {
  return allocate(n, std::size_t(a));
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
void operator delete(void* p, std::align_val_t) noexcept { std::free(p); }
void operator delete[](void* p, std::align_val_t) noexcept { std::free(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept {
  std::free(p);
}
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept {
  std::free(p);
}

namespace {
using namespace ut;
namespace io = com::rsm::exec;
namespace ex = io::execution;
using io::error;
using io::loop;

auto spawn() -> pid_t {
  auto pid = ::fork();
  if (pid < 0) {
    std::perror("fork");
    std::abort();
  }
  return pid;
}

struct pair {
  int fd[2]{-1, -1};
  pair() {
    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, fd)) std::abort();
  }
  ~pair() {
    for (int f : fd)
      if (f >= 0) ::close(f);
  }
  void send() const {
    if (::write(fd[1], "x", 1) != 1) std::abort();
  }
};

struct result {
  int calls{};
  error value{};
  std::thread::id thread{};
  void finish(error code) noexcept {
    ++calls;
    value = code;
    thread = std::this_thread::get_id();
  }
};

struct receiver {
  using receiver_concept = ex::receiver_tag;
  result& out;
  ex::inplace_stop_token token{};
  auto get_env() const noexcept { return ex::prop{ex::get_stop_token, token}; }
  void set_value() && noexcept { out.finish(error::none); }
  void set_error(error code) && noexcept { out.finish(code); }
  void set_stopped() && noexcept { out.finish(error::cancelled); }
};

struct pending {
  result out;
  ex::inplace_stop_source stop;
  ex::connect_result_t<io::sender<loop::source>, receiver> op;
  explicit pending(loop::source wait)
      : op(ex::connect(io::sender{wait}, receiver{out, stop.get_token()})) {
    ex::start(op);
  }
  bool ended(error code = error::none) const {
    return out.calls == 1 && out.value == code &&
           out.thread == std::this_thread::get_id();
  }
};

long long tick{};
auto now() noexcept -> long long { return tick; }

// Linux counts here how often this thread gave up its processor. macOS counts
// every switch of the process.
auto switches() -> long long {
#ifdef __APPLE__
  task_events_info events{};
  mach_msg_type_number_t size = TASK_EVENTS_INFO_COUNT;
  expect(::task_info(mach_task_self(), TASK_EVENTS_INFO,
                     reinterpret_cast<task_info_t>(&events),
                     &size) == KERN_SUCCESS);
  return events.csw;
#else
  rusage usage{};
  expect(::getrusage(RUSAGE_THREAD, &usage) == 0);
  return usage.ru_nvcsw;
#endif
}

suite loop_tests = [] {
  "the allocation monitor observes a real heap request"_test = [] {
    heap_requests = 0;
    count_allocations = true;
    auto* p = ::operator new(17);
    count_allocations = false;
    ::operator delete(p);
    expect(heap_requests > 0u);
  };

  "construction failures leave a queryable loop without a reactor"_test = [] {
    loop too_many({.handles = ~0u});
    expect(too_many.status() == error::no_room);
    loop timers({.timers = ~0u});
    expect(timers.status() == error::no_room);
    loop followers({.followers = ~0u});
    expect(followers.status() == error::no_room);
    fail_next_allocation = true;
    loop failed({});
    expect(failed.status() == error::no_room &&
           failed.poll() == error::no_room);
    pending unavailable(failed.after(0));
    expect(unavailable.ended(error::no_room));
    failed.signal().wake();
    loop invalid({.signal = -1}), oversized({.signal = INT_MAX});
    expect(invalid.status() == error::bad_handle &&
           oversized.status() == error::bad_handle);
  };

  "a missing source or a handle from a different loop is an error"_test = [] {
    loop::source empty{};
    empty.wake();
    pending orphan(empty);
    expect(orphan.ended(error::bad_handle));
    pair p;
    loop first({.handles = 1}), second({.handles = 1});
    auto h = first.add(p.fd[0]);
    expect(h.result == error::none &&
           first.gateway(p.fd[0]).result == error::already_waiting);
    pending wrong(second.read(h.key)), disabled(first.signal());
    expect(wrong.ended(error::bad_handle) && disabled.ended(error::bad_handle));
    expect(second.remove(h.key) == error::bad_handle);
    expect(first.remove(h.key) == error::none &&
           first.remove(h.key) == error::bad_handle);
    pending stale(first.read(h.key));
    expect(stale.ended(error::bad_handle));
  };

  "closing from a completion drains other waits before returning"_test = [] {
    pair p;
    loop reactor({.handles = 1, .timers = 1, .signal = SIGUSR1});
    auto h = reactor.add(p.fd[0]);
    pending read(reactor.read(h.key)), signal(reactor.signal()),
        safety(reactor.safety_after(60000));
    bool drained{};
    result trigger;
    auto closing = io::sender{reactor.after(0)} | ex::then([&]() noexcept {
                     reactor.close();
                     drained = read.ended(error::cancelled) &&
                               signal.ended(error::cancelled) &&
                               safety.ended(error::cancelled);
                   });
    auto op = ex::connect(std::move(closing), receiver{trigger});
    heap_requests = 0;
    count_allocations = true;
    ex::start(op);
    auto e = reactor.run_one();
    count_allocations = false;
    expect(e == error::none && drained && trigger.calls == 1 && !heap_requests);
    expect(reactor.run_one() == error::closed &&
           reactor.remove(h.key) == error::closed);
    expect(reactor.folder(".").result == error::closed &&
           reactor.process(1).result == error::closed &&
           reactor.gateway(p.fd[0]).result == error::closed);
  };

  "destruction stops all pending operations before their callers release them"_test =
      [] {
        std::optional<loop> reactor(std::in_place, io::capacity{.timers = 1});
        pending wait(reactor->after(60000));
        reactor.reset();
        wait.stop.request_stop();
        expect(wait.ended(error::cancelled));
      };

  "the safety look has its own timer at capacity and survives cancellation"_test =
      [] {
        tick = LLONG_MAX - 2;
        loop reactor({.timers = 1, .clock_ms = now});
        heap_requests = 0;
        count_allocations = true;
        pending ordinary(reactor.after(LLONG_MAX)), excess(reactor.after(1));
        pending safety(reactor.safety_after(1)), extra(reactor.safety_after(0));
        safety.stop.request_stop();
        auto e = reactor.poll();
        count_allocations = false;
        expect(e == error::none && !heap_requests && !ordinary.out.calls);
        expect(safety.ended(error::cancelled) && extra.ended(error::no_room) &&
               excess.ended(error::no_room));
        pending next(reactor.safety_after(1));
        ++tick;
        expect(reactor.poll() == error::none && next.ended() &&
               !ordinary.out.calls);
        ++tick;
        expect(reactor.poll() == error::none && ordinary.ended());
        loop zero({});
        pending disabled(zero.after(0)), due(zero.safety_after(-1));
        expect(zero.poll() == error::none && disabled.ended(error::no_room) &&
               due.ended());
      };

  "stopping a signal releases its slot and close removes the handler"_test =
      [] {
        struct sigaction before{}, after{};
        expect(::sigaction(SIGUSR1, nullptr, &before) == 0);
        loop reactor({.signal = SIGUSR1});
        pending first(reactor.signal()), duplicate(reactor.signal());
        expect(duplicate.ended(error::already_waiting));
        first.stop.request_stop();
        pending early(reactor.signal());
        expect(early.ended(error::still_ending));
        expect(reactor.poll() == error::none && first.ended(error::cancelled));
        pending again(reactor.signal());
        expect(!again.out.calls && ::raise(SIGUSR1) == 0);
        expect(reactor.run_one() == error::none && again.ended());
        reactor.close();
        expect(::sigaction(SIGUSR1, nullptr, &after) == 0 &&
               before.sa_handler == after.sa_handler);
      };

  "a dedicated signal has one loop owner until close"_test = [] {
    sigset_t mask{}, prior{};
    if (sigemptyset(&mask) || sigaddset(&mask, SIGUSR1) ||
        sigaddset(&mask, SIGUSR2) ||
        ::pthread_sigmask(SIG_BLOCK, &mask, &prior))
      std::abort();
    loop first({.signal = SIGUSR1});
    if (first.status() != error::none) std::abort();
    error duplicate{}, independent{};
    std::thread([&] {
      loop conflict({.signal = SIGUSR1}), other({.signal = SIGUSR2});
      duplicate = conflict.status();
      independent = other.status();
    }).join();
    if (::pthread_sigmask(SIG_SETMASK, &prior, nullptr)) std::abort();
    expect(duplicate == error::already_waiting && independent == error::none);
    pending wait(first.signal());
    expect(::raise(SIGUSR1) == 0 && first.poll() == error::none &&
           wait.ended());
    // Dequeue the signal before closing. The first loop stays alive and
    // keeps the process-wide signal pipe open during the handoff.
    expect(::raise(SIGUSR1) == 0 && first.poll() == error::none);
    pending queued(first.signal());
    first.close();
    expect(queued.ended(error::cancelled));
    if (::pthread_sigmask(SIG_BLOCK, &mask, nullptr)) std::abort();
    loop next({.signal = SIGUSR1});
    first.close();
    loop conflict({.signal = SIGUSR1});
    expect(next.status() == error::none &&
           conflict.status() == error::already_waiting);
    pending later(next.signal());
    expect(next.poll() == error::none && !later.out.calls);
    next.close();
    expect(later.ended(error::cancelled));
    if (::pthread_sigmask(SIG_SETMASK, &prior, nullptr)) std::abort();
  };

  "a thread-directed signal wakes its owner exactly once"_test = [] {
    sigset_t mask{}, prior{};
    if (sigemptyset(&mask) || sigaddset(&mask, SIGUSR1) ||
        ::pthread_sigmask(SIG_BLOCK, &mask, &prior))
      std::abort();
    loop reactor({.signal = SIGUSR1});
    if (reactor.status() != error::none ||
        ::pthread_sigmask(SIG_UNBLOCK, &mask, nullptr))
      std::abort();
    pending hint(reactor.signal()), guard(reactor.safety_after(hang_limit));
    heap_requests = 0;
    count_allocations = true;
    int sent = ::pthread_kill(::pthread_self(), SIGUSR1);
    auto result = reactor.run_one();
    count_allocations = false;
    expect(!sent && result == error::none && hint.ended() && !guard.out.calls &&
           !heap_requests);
    pending next(reactor.signal());
    expect(reactor.poll() == error::none && !next.out.calls);
    reactor.close();
    expect(next.ended(error::cancelled));
    if (::pthread_sigmask(SIG_SETMASK, &prior, nullptr)) std::abort();
  };

  "a signal queued before cancellation reaches the next wait once"_test = [] {
    loop reactor({.signal = SIGUSR1});
    // Let the service dequeue the signal before it gets a receiver.
    expect(::raise(SIGUSR1) == 0 && reactor.poll() == error::none);
    pending first(reactor.signal());
    first.stop.request_stop();
    expect(reactor.poll() == error::none && first.ended(error::cancelled));
    heap_requests = 0;
    count_allocations = true;
    pending second(reactor.signal());
    auto e = reactor.poll();
    count_allocations = false;
    expect(e == error::none && second.ended() && !heap_requests);
    pending third(reactor.signal());
    expect(reactor.poll() == error::none && !third.out.calls);
    reactor.close();
  };

  "a signal raised in a forked child does not wake the parent"_test = [] {
    loop reactor({.signal = SIGUSR1});
    pending parent(reactor.signal());
    auto child = spawn();
    if (!child) _exit(::raise(SIGUSR1) == 0 ? 0 : 1);
    int status{};
    expect(::waitpid(child, &status, 0) == child && WIFEXITED(status) &&
           !WEXITSTATUS(status));
    expect(reactor.poll() == error::none && !parent.out.calls);
    expect(::raise(SIGUSR1) == 0 && reactor.poll() == error::none &&
           parent.ended());
    reactor.close();
  };

  "watching SIGCHLD preserves the child status for waitpid"_test = [] {
    sigset_t mask{}, prior{};
    if (sigemptyset(&mask) || sigaddset(&mask, SIGCHLD) ||
        ::pthread_sigmask(SIG_BLOCK, &mask, &prior))
      std::abort();
    loop reactor({.signal = SIGCHLD});
    if (reactor.status() != error::none ||
        ::pthread_sigmask(SIG_UNBLOCK, &mask, nullptr))
      std::abort();
    pending hint(reactor.signal());
    auto child = spawn();
    if (!child) _exit(23);
    int status{};
    pid_t result;
    do {
      result = ::waitpid(child, &status, 0);
    } while (result < 0 && errno == EINTR);
    expect(result == child && WIFEXITED(status) && WEXITSTATUS(status) == 23);
    // On macOS waitpid can return before the kernel posts SIGCHLD.
    pending guard(reactor.safety_after(hang_limit));
    auto e = error::none;
    while (!hint.out.calls && !guard.out.calls && e == error::none)
      e = reactor.run_one();
    expect(e == error::none && hint.ended() && !guard.out.calls);
    reactor.close();
    if (::pthread_sigmask(SIG_SETMASK, &prior, nullptr)) std::abort();
  };

  "a child that exited before registration stays available to waitpid"_test =
      [] {
        auto child = spawn();
        if (!child) _exit(7);
        siginfo_t info{};
        expect(::waitid(P_PID, child, &info, WEXITED | WNOWAIT) == 0 &&
               info.si_pid == child);
        loop reactor({.handles = 1});
        heap_requests = 0;
        count_allocations = true;
        auto h = reactor.process(child);
        pending done(reactor.read(h.key));
        auto e = reactor.poll();
        count_allocations = false;
        expect(h.result == error::none && e == error::none && done.ended() &&
               !heap_requests);
        expect(reactor.remove(h.key) == error::none);
        reactor.close();
        int status{};
        expect(::waitpid(child, &status, 0) == child && WIFEXITED(status) &&
               WEXITSTATUS(status) == 7);
      };

  struct repeat : io::completion {
    loop::source source;
    unsigned calls{};
    static void again(io::completion* op, error result) noexcept {
      auto& self = *static_cast<repeat*>(op);
      // Stop an unbounded implementation without hanging the suite.
      if (result == error::none && ++self.calls < 64) self.source.start(self);
    }
  };
  "poll yields even when the receiver continuously rearms a ready wait"_test =
      [] {
        loop reactor({.timers = 1});
        repeat timer{
            {repeat::again, [](io::completion*) noexcept { return false; }},
            reactor.after(0)};
        timer.source.start(timer);
        expect(reactor.poll() == error::none && timer.calls &&
               timer.calls < 64);
        auto before = timer.calls;
        expect(reactor.poll() == error::none && timer.calls > before);
        reactor.close();
      };

  "a rearmed timer yields to the safety deadline and kernel readiness"_test =
      [] {
        pair p;
        loop reactor({.handles = 1, .timers = 1});
        auto h = reactor.add(p.fd[0]);
        pending data(reactor.read(h.key));
        repeat timer{
            {repeat::again, [](io::completion*) noexcept { return false; }},
            reactor.after(0)};
        timer.source.start(timer);
        pending safety(reactor.safety_after(0));
        p.send();
        for (int i = 0; i < 8 && (!data.out.calls || !safety.out.calls); ++i)
          expect(reactor.run_one() == error::none);
        expect(data.ended() && safety.ended());
        reactor.close();
      };

#ifdef __APPLE__
  "a regular file at EOF still completes its readable wait"_test = [] {
    char path[] = "/tmp/exec-eof-XXXXXX";
    int fd = ::mkstemp(path);
    if (fd < 0 || ::unlink(path)) std::abort();
    pollfd p{fd, POLLIN, 0};
    expect(::poll(&p, 1, 0) == 1 && (p.revents & POLLIN));
    loop reactor({.handles = 1});
    auto h = reactor.add(fd);
    heap_requests = 0;
    count_allocations = true;
    pending read(reactor.read(h.key));
    bool queued = !read.out.calls;
    auto e = reactor.poll();
    count_allocations = false;
    expect(h.result == error::none && queued && e == error::none &&
           read.ended() && !heap_requests);
    reactor.close();
    ::close(fd);
  };
#endif

  "an aborted write must rearm the still unreadable direction"_test = [] {
    pair p;
    loop reactor({.handles = 1});
    auto h = reactor.add(p.fd[0]);
    pending read(reactor.read(h.key)), write(reactor.write(h.key));
    unsigned requests{};
    std::thread worker([&] {
      heap_requests = 0;
      count_allocations = true;
      write.stop.request_stop();
      count_allocations = false;
      requests = heap_requests;
    });
    worker.join();
    expect(!requests && reactor.poll() == error::none && !read.out.calls &&
           write.ended(error::cancelled));
    p.send();
    expect(reactor.run_one() == error::none && read.ended());
    expect(reactor.remove(h.key) == error::none);
  };

  "invalid and excess watches leave the folder and process slots usable"_test =
      [] {
        loop reactor({});
        expect(reactor.folder(nullptr).result == error::bad_handle);
        expect(reactor.folder("/dev/null").result == error::bad_handle);
        expect(reactor.process(INT_MAX).result == error::bad_handle);
        expect(reactor.process(::getpid()).result == error::no_room);
        auto h = reactor.folder(".");
        expect(h.result == error::none &&
               reactor.folder(".").result == error::no_room);
        pending invalid(reactor.write(h.key));
        expect(invalid.ended(error::bad_handle));
        expect(reactor.remove(h.key) == error::none);
      };

#ifdef CPP_CORE_WRAP_CALLS
  "a directory replaced while pinned loses its watch"_test = [] {
    for (bool discard : {false, true}) {
      char path[] = "/tmp/exec-pinned-XXXXXX";
      char incoming[] = "/tmp/exec-incoming-XXXXXX";
      if (!::mkdtemp(path) || !::mkdtemp(incoming)) std::abort();
      int held = ::open(path, O_DIRECTORY | O_RDONLY | O_CLOEXEC);
      if (held < 0) std::abort();
      loop reactor({});
      auto folder = reactor.folder(path);
      pending first(reactor.read(folder.key));
      overflow = discard;
      if (::rename(incoming, path)) std::abort();
      expect(reactor.poll() == error::none && !overflow);
      overflow = false;
      expect(first.ended(error::bad_handle));
      pending again(reactor.read(folder.key));
      expect(again.ended(error::bad_handle));
      reactor.close();
      ::close(held);
      ::rmdir(path);
    }
  };

  "registration rejects a replacement before the parent watch"_test = [] {
    char path[] = "/tmp/exec-register-XXXXXX";
    char incoming[] = "/tmp/exec-before-parent-XXXXXX";
    if (!::mkdtemp(path) || !::mkdtemp(incoming)) std::abort();
    loop reactor({});
    replace_after_watch = incoming;
    auto const changed = reactor.folder(path);
    expect(!replace_after_watch && changed.result == error::bad_handle);
    replace_after_watch = nullptr;
    expect(reactor.folder(path).result == error::none);
    reactor.close();
    ::rmdir(path);
  };

  "an unreadable parent has a distinct error and frees the slot"_test = [] {
    loop reactor({});
    watch_error = EACCES;
    refuse_watch = 2;
    auto const denied = reactor.folder(".");
    watch_error = ENOSPC;
    expect(!refuse_watch && denied.result == error::permission_denied);
    expect(reactor.folder(".").result == error::none);
  };

  "sibling overflow requests a rescan and keeps the watch"_test = [] {
    char parent[] = "/tmp/exec-rescan-XXXXXX";
    if (!::mkdtemp(parent)) std::abort();
    int dir = ::open(parent, O_DIRECTORY | O_RDONLY | O_CLOEXEC);
    if (dir < 0 || ::mkdirat(dir, "watched", 0700) ||
        ::mkdirat(dir, "other", 0700))
      std::abort();
    char path[PATH_MAX];
    std::snprintf(path, sizeof(path), "%s/watched", parent);
    loop reactor({});
    auto folder = reactor.folder(path);
    pending first(reactor.read(folder.key));
    overflow = true;
    if (::unlinkat(dir, "other", AT_REMOVEDIR)) std::abort();
    heap_requests = 0;
    count_allocations = true;
    auto const status = reactor.poll();
    count_allocations = false;
    expect(status == error::none && !overflow && !heap_requests &&
           first.ended());
    overflow = false;
    pending next(reactor.read(folder.key));
    expect(!next.out.calls);
    expect(::mkdirat(dir, "watched/entry", 0700) == 0 &&
           reactor.poll() == error::none && next.ended());
    reactor.close();
    ::unlinkat(dir, "watched/entry", AT_REMOVEDIR);
    ::unlinkat(dir, "watched", AT_REMOVEDIR);
    ::close(dir);
    ::rmdir(parent);
  };

  "the fortified realpath substitute respects its output size"_test = [] {
    char output[PATH_MAX]{};
    realpath_long_name = true;
    auto* result = __wrap___realpath_chk(".", output, 5 + NAME_MAX + 1);
    expect(!result && !output[0] && errno == ERANGE);
  };

  "queue overflow cannot hide a lost directory"_test = [] {
    char path[] = "/tmp/exec-overflow-XXXXXX";
    if (!::mkdtemp(path)) std::abort();
    loop reactor({});
    auto folder = reactor.folder(path);
    pending first(reactor.read(folder.key));
    // Replace the watch-loss batch by the only event a full queue retains.
    overflow = true;
    expect(::rmdir(path) == 0 && reactor.poll() == error::none && !overflow);
    expect(first.ended(error::bad_handle));
    pending later(reactor.read(folder.key));
    expect(later.ended(error::bad_handle));
    reactor.close();
  };

  "a stop during a folder read leaves the change for the next wait"_test = [] {
    char path[] = "/tmp/exec-stop-XXXXXX";
    if (!::mkdtemp(path)) std::abort();
    int dir = ::open(path, O_RDONLY | O_DIRECTORY);
    loop reactor({});
    auto folder = reactor.folder(path);
    pending first(reactor.read(folder.key));
    stop_after_read = &first.stop;
    expect(::mkdirat(dir, "entry", 0700) == 0 &&
           reactor.poll() == error::none && !stop_after_read);
    stop_after_read = nullptr;
    expect(first.ended(error::cancelled));
    pending second(reactor.read(folder.key));
    expect(reactor.poll() == error::none && second.ended());
    pending later(reactor.read(folder.key));
    expect(reactor.poll() == error::none && !later.out.calls);
    reactor.close();
    ::unlinkat(dir, "entry", AT_REMOVEDIR);
    ::close(dir);
    ::rmdir(path);
  };

  "kernel watch limits report no room and leave both slots available"_test =
      [] {
        pair p;
        loop reactor({.handles = 1});
        refuse_watch = 1;
        expect(reactor.folder(".").result == error::no_room);
        refuse_watch = 2;
        expect(reactor.folder(".").result == error::no_room);
        refuse_watch = 0;
        expect(reactor.folder(".").result == error::none);
        refuse_descriptor = p.fd[0];
        for (int code : {ENOSPC, ENOMEM}) {
          refusal = code;
          expect(reactor.add(p.fd[0]).result == error::no_room);
        }
        refusal = EBADF;
        refuse_descriptor = -1;
        expect(reactor.add(p.fd[0]).result == error::none);
      };

  "a rearmed kernel read yields to an already writable socket"_test = [] {
    pair p;
    char bytes[4096]{};
    while (::send(p.fd[0], bytes, sizeof(bytes), MSG_DONTWAIT) > 0) {
    }
    expect(errno == EAGAIN || errno == EWOULDBLOCK);
    loop reactor({.handles = 1});
    auto h = reactor.add(p.fd[0]);
    pending write(reactor.write(h.key));
    expect(reactor.poll() == error::none && !write.out.calls);
    struct refill : io::completion {
      loop::source source;
      pair& sockets;
      unsigned calls{};
      static void again(io::completion* op, error result) noexcept {
        auto& self = *static_cast<refill*>(op);
        if (result != error::none || ++self.calls >= 64) return;
        char data;
        if (::recv(self.sockets.fd[0], &data, 1, MSG_DONTWAIT) != 1)
          std::abort();
        self.source.start(self);
        self.sockets.send();
      }
    };
    refill read{{refill::again, [](io::completion*) noexcept { return false; }},
                reactor.read(h.key),
                p};
    read.source.start(read);
    while (::recv(p.fd[1], bytes, sizeof(bytes), MSG_DONTWAIT) > 0) {
    }
    expect(errno == EAGAIN || errno == EWOULDBLOCK);
    p.send();
    for (int i = 0; i < 8 && (!write.out.calls || !read.calls); ++i)
      expect(reactor.run_one() == error::none);
    expect(write.ended() && read.calls) << read.calls;
    reactor.close();
  };

  "a rearmed read on socket hangup yields to a blocked write"_test = [] {
    pair p;
    char bytes[4096]{};
    while (::send(p.fd[0], bytes, sizeof(bytes), MSG_DONTWAIT) > 0) {
    }
    expect(errno == EAGAIN || errno == EWOULDBLOCK);
    loop reactor({.handles = 1});
    auto h = reactor.add(p.fd[0]);
    pending write(reactor.write(h.key));
    expect(reactor.poll() == error::none && !write.out.calls);
    ::close(p.fd[1]);
    p.fd[1] = -1;
    repeat read{{repeat::again, [](io::completion*) noexcept { return false; }},
                reactor.read(h.key)};
    read.source.start(read);
    for (int i = 0; i < 8 && (!write.out.calls || !read.calls); ++i)
      expect(reactor.run_one() == error::none);
    expect(write.ended() && read.calls);
    reactor.close();
  };

  "a valid socket with a pending error still delivers the last bytes"_test =
      [] {
        for (bool early : {true, false}) {
          pair p;
          loop reactor({.handles = 1});
          auto reset = [&] {
            // Unread data at the closing peer leaves ECONNRESET on this
            // endpoint.
            p.send();
            expect(::write(p.fd[0], "y", 1) == 1);
            ::close(p.fd[1]);
            p.fd[1] = -1;
            pollfd item{p.fd[0], POLLIN, 0};
            expect(::poll(&item, 1, 0) == 1 && (item.revents & POLLERR));
          };
          if (early) reset();
          auto h = reactor.add(p.fd[0]);
          pending read(reactor.read(h.key)), write(reactor.write(h.key));
          if (!early) reset();
          expect(h.result == error::none && reactor.poll() == error::none &&
                 read.ended() && write.ended());
          char last{};
          expect(::read(p.fd[0], &last, 1) == 1 && last == 'x');
          reactor.close();
        }
      };

  "a nested run_one sees an immediate descriptor completion"_test = [] {
    int fd = ::open("/dev/null", O_RDONLY);
    std::optional<pending> read, fallback;
    loop reactor({.handles = 1, .timers = 1});
    auto h = reactor.add(fd);
    bool visible{};
    result trigger;
    auto nested = io::sender{reactor.after(0)} | ex::then([&]() noexcept {
                    read.emplace(reactor.read(h.key));
                    // If the immediate error is hidden, this timer bounds the
                    // regression.
                    fallback.emplace(reactor.safety_after(hang_limit));
                    visible = reactor.run_one() == error::none &&
                              read->ended(error::bad_handle) &&
                              !fallback->out.calls;
                  });
    auto op = ex::connect(std::move(nested), receiver{trigger});
    ex::start(op);
    expect(h.result == error::none && reactor.run_one() == error::none &&
           visible);
    reactor.close();
    ::close(fd);
  };

  "close in a handler drains even immediately rejected reads"_test = [] {
    std::array<int, 8> files{};
    std::array<std::optional<pending>, 8> reads{};
    loop reactor({.handles = 8, .timers = 1});
    for (auto& fd : files) fd = ::open("/dev/null", O_RDONLY);
    unsigned drained{};
    result trigger;
    auto closing =
        io::sender{reactor.after(0)} | ex::then([&]() noexcept {
          for (unsigned i = 0; i < files.size(); ++i)
            reads[i].emplace(reactor.read(reactor.add(files[i]).key));
          reactor.close();
          for (auto& read : reads) drained += read->ended(error::cancelled);
        });
    auto op = ex::connect(std::move(closing), receiver{trigger});
    ex::start(op);
    expect(reactor.run_one() == error::none && drained == reads.size())
        << drained;
    for (int fd : files) ::close(fd);
  };

  "a hint with no remaining notification waits for the next change"_test = [] {
    char path[] = "/tmp/exec-empty-XXXXXX";
    if (!::mkdtemp(path)) std::abort();
    int dir = ::open(path, O_RDONLY | O_DIRECTORY);
    loop reactor({});
    auto folder = reactor.folder(path);
    pending changed(reactor.read(folder.key));
    int file = ::openat(dir, "entry", O_CREAT | O_WRONLY, 0600);
    if (file < 0 || folder.result != error::none) std::abort();
    ::close(file);
    drain_notification = true;
    expect(reactor.run_one() == error::none && !drain_notification &&
           !changed.out.calls);
    expect(::unlinkat(dir, "entry", 0) == 0);
    change_after_read = dir;
    folder_failure = EINTR;
    expect(reactor.run_one() == error::none && !folder_failure &&
           change_after_read == -1 && changed.ended());
    pending follow(reactor.read(folder.key));
    expect(reactor.poll() == error::none && follow.ended());
    pending next(reactor.read(folder.key));
    expect(::unlinkat(dir, "during", AT_REMOVEDIR) == 0);
    folder_failure = EIO;
    expect(reactor.run_one() == error::none && !folder_failure &&
           next.ended(error::bad_handle));
    expect(reactor.remove(folder.key) == error::none);
    ::close(dir);
    ::rmdir(path);
  };

  "a failed kernel registration gives its reserved place back"_test = [] {
    loop reactor({.handles = 1});
    pair p;
    refuse_descriptor = p.fd[0];
    heap_requests = 0;
    count_allocations = true;
    bool refused = true;
    for (int i = 0; i < 32; ++i)
      refused = refused && reactor.add(p.fd[0]).result == error::bad_handle;
    refuse_descriptor = -1;
    auto good = reactor.add(p.fd[0]);
    count_allocations = false;
    expect(refused && good.result == error::none);
    expect(!heap_requests) << heap_requests;
    expect(reactor.remove(good.key) == error::none);
  };

  "one poll bounds rearmed timers across successive wake hints"_test = [] {
    loop reactor({.timers = 8});
    repeat timers[8]{};
    for (auto& timer : timers) {
      timer = {{repeat::again, [](io::completion*) noexcept { return false; }},
               reactor.after(0)};
      timer.source.start(timer);
    }
    auto const hint = reactor.after(0);
    refills = 0;
    replenish = &hint;
    hint.wake();
    auto const status = reactor.poll();
    replenish = nullptr;
    unsigned calls{};
    for (auto& timer : timers) calls += timer.calls;
    expect(status == error::none && refills && calls >= 8 && calls <= 32)
        << calls;
    reactor.close();
  };

  "a wake hint returns alone and repeated wakes yield to ready I/O"_test = [] {
    loop reactor({.handles = 1});
    pair p;
    auto const source = reactor.read(reactor.add(p.fd[0]).key);
    pending wait(source), guard(reactor.safety_after(hang_limit));
    refills = 0;
    replenish = &source;
    source.wake();
    auto const status = reactor.run_one();
    auto const first = refills;
    bool const alone = !wait.out.calls && !guard.out.calls;
    p.send();
    auto const polled = reactor.poll();
    replenish = nullptr;
    expect(status == error::none && alone);
    expect(first > 0 && first < 64) << first;
    expect(polled == error::none && wait.ended() && !guard.out.calls);
    reactor.close();
  };

  "the wake socket can run out of descriptors after preflight"_test = [] {
    refuse_socketpair = true;
    loop failed({});
    refuse_socketpair = false;
    expect(failed.status() == error::no_room);
  };

  "interrupted probes and wakes retry and a refused ready probe reports an error"_test =
      [] {
        loop reactor({.handles = 1});
        pair p;
        poll_failure = EINTR;
        auto h = reactor.add(p.fd[0]);
        expect(h.result == error::none && !poll_failure);
        pending read(reactor.read(h.key));
        p.send();
        poll_failure = EBADF;
        expect(reactor.poll() == error::none && read.ended(error::bad_handle) &&
               !poll_failure);
        interrupt_write = true;
        reactor.signal().wake();
        expect(!interrupt_write && reactor.run_one() == error::none);
        expect(reactor.remove(h.key) == error::none);
      };

  "the allocation monitor intercepts the library's C calls"_test = [] {
    auto* volatile allocate_bytes = &::malloc;
    heap_requests = 0;
    count_allocations = true;
    auto* memory = allocate_bytes(17);
    count_allocations = false;
    std::free(memory);
    expect(heap_requests == 1u);
  };
#endif

#ifndef CPP_CORE_TEST_IDLE_POLL_SLEEPS
  "an idle poll does not put its thread to sleep"_test = [] {
    pair sockets;
    loop reactor({.handles = 1, .timers = 1});
    auto const h = reactor.add(sockets.fd[0]);
    pending quiet(reactor.read(h.key));
    expect(reactor.poll() == error::none);
    auto const before = switches();
    for (int i = 0; i < 1000; ++i) expect(reactor.poll() == error::none);
    auto const slept = switches() - before;
    // One switch per call if the kernel sleeps. A busy machine adds a few.
    expect(slept < 100) << slept;
    expect(!quiet.out.calls);
    reactor.close();
  };
#endif

  "an event between the first look and arming is not lost"_test = [] {
    pair sockets;
    loop reactor({.handles = 1});
    auto h = reactor.add(sockets.fd[0]);
    sockets.send();
    result out;
    int observed{};
    auto sender = io::sender{reactor.read(h.key)} |
                  ex::then([&, bytes = std::array<char, 4096>{}]() noexcept {
                    observed += 1 + bytes.back();
                  });
    heap_requests = 0;
    count_allocations = true;
    auto op = ex::connect(std::move(sender), receiver{out});
    ex::start(op);
    auto e = reactor.poll();
    count_allocations = false;
    expect(e == error::none && observed == 1 && out.calls == 1 &&
           !heap_requests);
    expect(reactor.remove(h.key) == error::none);
  };

  "a folder burst belongs to one wait including a final removal"_test = [] {
    for (bool remove : {false, true}) {
      char path[] = "/tmp/exec-burst-XXXXXX";
      if (!::mkdtemp(path)) std::abort();
      int dir = ::open(path, O_RDONLY | O_DIRECTORY);
      loop reactor({});
      auto watch = reactor.folder(path);
      expect(watch.result == error::none);
      pending first(reactor.read(watch.key));
      // Alternating create/delete cannot coalesce. On Linux this queues
      // more than one 4 KiB read, before the optional loss of the watch.
      for (int i = 0; i < 80; ++i) {
        int fd = ::openat(dir, "entry", O_CREAT | O_EXCL | O_WRONLY, 0600);
        if (fd < 0 || ::close(fd) || ::unlinkat(dir, "entry", 0)) std::abort();
      }
      ::close(dir);
      if (remove) expect(::rmdir(path) == 0);
      heap_requests = 0;
      count_allocations = true;
      auto e = reactor.poll();
      pending next(reactor.read(watch.key));
      auto again = reactor.poll();
      count_allocations = false;
      expect(e == error::none && again == error::none && !heap_requests);
      expect(first.ended(remove ? error::bad_handle : error::none));
      if (remove) {
        expect(next.ended(error::bad_handle));
      } else {
        expect(!next.out.calls);
        expect(::rmdir(path) == 0);
        expect(reactor.poll() == error::none && next.ended(error::bad_handle));
      }
      expect(reactor.remove(watch.key) == error::none);
      reactor.close();
    }
  };

  "losing the watched folder ends the wait with an error"_test = [] {
    char path[] = "/tmp/exec-deleted-XXXXXX";
    if (!::mkdtemp(path)) std::abort();
    loop reactor({});
    auto dir = reactor.folder(path);
    expect(dir.result == error::none);
    pending wait(reactor.read(dir.key));
    expect(::rmdir(path) == 0);
    expect(reactor.run_one() == error::none && wait.ended(error::bad_handle));
    pending later(reactor.read(dir.key));
    expect(later.ended(error::bad_handle));
    expect(reactor.remove(dir.key) == error::none);
  };

  "pollable but unwatchable descriptors fail without hanging"_test = [] {
    loop reactor({.handles = 1});
#ifdef __linux__
    int fd = ::open("/dev/null", O_RDONLY);
    auto h = reactor.add(fd);
    if (h.result == error::none) {
      pending read(reactor.read(h.key));
      expect(reactor.poll() == error::none && read.ended(error::bad_handle));
      expect(reactor.remove(h.key) == error::none);
    } else {
      expect(h.result == error::bad_handle);
    }
#elif defined(__APPLE__)
    int fd = ::kqueue();
    auto h = reactor.add(fd);
    expect(h.result == error::none);
    pending write(reactor.write(h.key));
    expect(write.ended(error::bad_handle));
    expect(reactor.remove(h.key) == error::none);
#endif
    ::close(fd);
  };

  "eight waits and the first signal and timer allocate nothing from inside a callback"_test =
      [] {
        loop reactor({.handles = 8, .timers = 8, .signal = SIGUSR1});
        std::array<pair, 8> sockets;
        std::array<loop::registration, 8> objects;
        std::array<std::optional<pending>, 8> reads, timers;
        result started;
        auto start = io::sender{reactor.after(0)} | ex::then([&]() noexcept {
                       for (unsigned i = 0; i < sockets.size(); ++i) {
                         objects[i] = reactor.add(sockets[i].fd[0]);
                         reads[i].emplace(reactor.read(objects[i].key));
                         timers[i].emplace(reactor.after(0));
                         sockets[i].send();
                       }
                     });
        auto op = ex::connect(std::move(start), receiver{started});
        heap_requests = 0;
        count_allocations = true;
        pending signal(reactor.signal());
        if (!signal.out.calls) ::raise(SIGUSR1);
        ex::start(op);
        auto outcome = reactor.poll();
        count_allocations = false;
        expect(outcome == error::none && started.calls == 1 && signal.ended());
        expect(heap_requests == 0u) << heap_requests;
        for (unsigned i = 0; i < sockets.size(); ++i) {
          expect(reads[i] && reads[i]->ended() && timers[i] &&
                 timers[i]->ended());
          expect(reactor.remove(objects[i].key) == error::none);
        }
        reactor.close();
      };
  "a thousand handles advance the generation without allocating"_test = [] {
    loop reactor({.handles = 1});
    bool valid = true;
    heap_requests = 0;
    count_allocations = true;
    for (unsigned i = 0; i < 1000 && valid; ++i) {
      pair p;
      auto h = reactor.add(p.fd[0]);
      pending wait(reactor.read(h.key));
      if (i % 2)
        p.send();
      else
        valid = reactor.remove(h.key) == error::none;
      valid = valid && reactor.poll() == error::none &&
              wait.ended(i % 2 ? error::none : error::cancelled);
      if (i % 2) valid = valid && reactor.remove(h.key) == error::none;
      if (!valid) reactor.close();
    }
    count_allocations = false;
    expect(valid);
    expect(heap_requests == 0u) << heap_requests;
  };

  "creation reports the particular short place"_test = [] {
    for (unsigned i = 0; i < 5; ++i) {
      io::capacity limits{};
      limits.bytes[i] = 1;
      loop reactor(limits);
      expect(reactor.status() == error::place_too_small &&
             unsigned(reactor.short_place()) == i);
    }
  };

#ifdef CPP_CORE_WRAP_CALLS
  "descriptor preflight distinguishes access errors from exhaustion"_test = [] {
    pair p;
    int const before = ::dup(p.fd[0]);
    if (before < 0) std::abort();
    ::close(before);
    for (int reason : {ENOENT, EACCES, EMFILE, ENFILE, ENOMEM}) {
      reserve_error = reason;
      fail_reserve = 4;
      loop refused({});
      auto const expected = reason == EACCES || reason == ENOENT
                                ? error::bad_handle
                                : error::no_room;
      expect(!fail_reserve && refused.status() == expected) << reason;
      fail_reserve = 0;
      int const next = ::dup(p.fd[0]);
      expect(next == before);
      ::close(next);
    }
  };
#endif

  "the ninth available descriptor is sufficient for initialization"_test = [] {
    auto child = spawn();
    if (!child) {
      rlimit limit{};
      if (::getrlimit(RLIMIT_NOFILE, &limit)) _exit(2);
      // open returns the lowest free descriptor. The ninth one sets the
      // boundary even when the harness passed many descriptors or left gaps.
      std::array<int, 9> spare{};
      for (auto& fd : spare) {
        fd = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
        if (fd < 0) _exit(4);
      }
      limit.rlim_cur = static_cast<rlim_t>(spare.back()) + 1;
      if (::setrlimit(RLIMIT_NOFILE, &limit)) _exit(3);
      for (unsigned i = 1; i < spare.size(); ++i) ::close(spare[i]);
      loop insufficient({});
      if (insufficient.status() != error::no_room) _exit(5);
      ::close(spare.front());
      loop enough({.handles = 2, .timers = 2, .signal = SIGUSR1});
      if (enough.status() != error::none) _exit(6);
      enough.close();
      _exit(0);
    }
    int status{};
    expect(::waitpid(child, &status, 0) == child && WIFEXITED(status) &&
           !WEXITSTATUS(status))
        << status;
  };

  "a stop after removal touches no retired descriptor"_test = [] {
    pair before, after;
    loop reactor({.handles = 1});
    auto h = reactor.add(before.fd[0]);
    pending wait(reactor.read(h.key));
    expect(reactor.remove(h.key) == error::none);
    expect(::dup2(after.fd[0], before.fd[0]) == before.fd[0]);
    error result{};
    std::thread other([&] {
      result = reactor.poll();
      wait.stop.request_stop();
    });
    other.join();
    expect(result == error::wrong_thread && !wait.out.calls);
    expect(reactor.poll() == error::none && wait.ended(error::cancelled));
    auto next = reactor.add(before.fd[0]);
    expect(next.result == error::none);
    pending second(reactor.read(next.key));
    expect(reactor.poll() == error::none && !second.out.calls);
    after.send();
    expect(reactor.poll() == error::none && second.ended());
    expect(reactor.remove(next.key) == error::none);
  };

  "closing cancels active timers signals and borrowed descriptors once"_test =
      [] {
        pair p;
        loop reactor({.handles = 1, .timers = 1, .signal = SIGUSR1});
        auto h = reactor.add(p.fd[0]);
        pending timer(reactor.after(60000)), signal(reactor.signal()),
            read(reactor.read(h.key));
        heap_requests = 0;
        count_allocations = true;
        reactor.close();
        reactor.close();
        count_allocations = false;
        expect(timer.ended(error::cancelled) &&
               signal.ended(error::cancelled) && read.ended(error::cancelled) &&
               !heap_requests);
        expect(reactor.poll() == error::closed &&
               reactor.add(p.fd[1]).result == error::closed);
        expect(::fcntl(p.fd[0], F_GETFD) >= 0);
      };

  "descriptor exhaustion during creation or a later watch reports no room"_test =
      [] {
        loop ready({.handles = 1});
        rlimit limit{};
        if (::getrlimit(RLIMIT_NOFILE, &limit)) std::abort();
        auto empty = limit;
        empty.rlim_cur = 0;
        if (::setrlimit(RLIMIT_NOFILE, &empty)) std::abort();
        loop refused({});
        auto dir = ready.folder(".");
        auto program = ready.process(::getpid());
        if (::setrlimit(RLIMIT_NOFILE, &limit)) std::abort();
        expect(refused.status() == error::no_room &&
               dir.result == error::no_room &&
               program.result == error::no_room);
        auto next = ready.folder(".");
        expect(next.result == error::none &&
               ready.remove(next.key) == error::none);
      };

  "a long real timer cannot overflow into the past"_test = [] {
    loop reactor({.timers = 1});
    pending distant(reactor.after(LLONG_MAX));
    expect(reactor.poll() == error::none && !distant.out.calls);
    distant.stop.request_stop();
    pending busy(reactor.after(0));
    expect(busy.ended(error::no_room));
    expect(reactor.poll() == error::none && distant.ended(error::cancelled));
  };

  "invalid descriptors fail at registration and before each direction"_test =
      [] {
        loop reactor({.handles = 1});
        pair p;
        int fd = ::dup(p.fd[0]);
        ::close(fd);
        expect(reactor.add(-1).result == error::bad_handle);
        expect(reactor.add(fd).result == error::bad_handle);
        auto h = reactor.add(p.fd[0]);
        expect(h.result == error::none);
        ::close(p.fd[0]);
        p.fd[0] = -1;
        pending read(reactor.read(h.key)), write(reactor.write(h.key));
        expect(read.ended(error::bad_handle) && write.ended(error::bad_handle));
        expect(reactor.remove(h.key) == error::none);
      };

  "thread cancellation cannot steal a write or deliver twice"_test = [] {
    loop reactor({.handles = 1});
    pair p;
    auto h = reactor.add(p.fd[0]);
    expect(h.result == error::none &&
           reactor.add(p.fd[1]).result == error::no_room);
    pending read(reactor.read(h.key)), write(reactor.write(h.key)),
        duplicate(reactor.read(h.key));
    expect(duplicate.ended(error::already_waiting));
    std::thread worker([&] { read.stop.request_stop(); });
    worker.join();
    pending early(reactor.read(h.key));
    expect(early.ended(error::still_ending) && !read.out.calls);
    expect(reactor.poll() == error::none);
    expect(read.ended(error::cancelled) && write.ended());
    p.send();
    pending again(reactor.read(h.key));
    expect(reactor.poll() == error::none && again.ended());
    expect(reactor.remove(h.key) == error::none);
    again.stop.request_stop();
    expect(reactor.poll() == error::none && read.ended(error::cancelled) &&
           again.ended());
  };

  "old events cannot go to a recycled number"_test = [] {
    loop reactor({.handles = 1});
    pair previous, next;
    int fd = previous.fd[0];
    auto old = reactor.add(fd);
    pending before(reactor.read(old.key));
    previous.send();
    expect(reactor.remove(old.key) == error::none);
    expect(::dup2(next.fd[0], fd) == fd);
    expect(reactor.add(fd).result == error::no_room);
    expect(reactor.poll() == error::none && before.ended(error::cancelled));
    auto fresh = reactor.add(fd);
    pending stale(reactor.read(old.key)), current(reactor.read(fresh.key));
    expect(stale.ended(error::bad_handle));
    expect(reactor.poll() == error::none && !current.out.calls);
    next.send();
    expect(reactor.poll() == error::none && current.ended());
    expect(reactor.remove(fresh.key) == error::none);
  };

  "a retiring gateway does not consume its replacement's place"_test = [] {
    loop reactor({});
    pair first, second;
    auto old = reactor.gateway(first.fd[0]);
    pending wait(reactor.read(old.key));
    expect(reactor.remove(old.key) == error::none);
    auto next = reactor.gateway(second.fd[0]);
    expect(next.result == error::none &&
           reactor.add(first.fd[1]).result == error::no_room);
    pending replacement(reactor.read(next.key));
    reactor.close();
    expect(wait.ended(error::cancelled) && replacement.ended(error::cancelled));
    pending late(reactor.read(next.key));
    expect(late.ended(error::closed));
  };

  "controlled clock and first signal"_test = [] {
    tick = 200;
    loop reactor({.timers = 1, .signal = SIGUSR1, .clock_ms = now});
    pending delay(reactor.after(2)), excess(reactor.after(1)),
        signal(reactor.signal());
    expect(excess.ended(error::no_room));
    ++tick;
    expect(reactor.poll() == error::none && !delay.out.calls);
    expect(!signal.out.calls && ::raise(SIGUSR1) == 0);
    expect(reactor.run_one() == error::none && signal.ended());
    ++tick;
    expect(reactor.poll() == error::none && delay.ended());
    pending due(reactor.after(0));
    expect(reactor.poll() == error::none && due.ended());
  };

  "program exit and folder creation"_test = [] {
    char path[] = "/tmp/exec-loop-XXXXXX";
    if (!::mkdtemp(path)) std::abort();
    int dir = ::open(path, O_RDONLY | O_DIRECTORY);
    loop reactor({.handles = 1});
    heap_requests = 0;
    count_allocations = true;
    auto folder = reactor.folder(path);
    pending changed(reactor.read(folder.key));
    int file = ::openat(dir, "sample", O_CREAT | O_WRONLY, 0600);
    bool created = folder.result == error::none && file >= 0 &&
                   reactor.run_one() == error::none;
    count_allocations = false;
    expect(created && changed.ended() && !heap_requests);
    expect(reactor.process(-1).result == error::bad_handle);
    pending removed(reactor.read(folder.key));
    expect(reactor.poll() == error::none && !removed.out.calls);
    ::close(file);
    ::unlinkat(dir, "sample", 0);
    expect(reactor.run_one() == error::none && removed.ended());
    expect(reactor.remove(folder.key) == error::none);
    ::close(dir);
    ::rmdir(path);
    pair start;
    auto child = spawn();
    if (!child) {
      ::close(start.fd[1]);
      char c{};
      _exit(::read(start.fd[0], &c, 1) == 1 ? 0 : 1);
    }
    heap_requests = 0;
    count_allocations = true;
    auto program = reactor.process(child);
    pending invalid(reactor.write(program.key));
    pending done(reactor.read(program.key));
    start.send();
    bool exited =
        program.result == error::none && reactor.run_one() == error::none;
    count_allocations = false;
    expect(exited && invalid.ended(error::bad_handle) && done.ended() &&
           !heap_requests);
    int status{};
    expect(::waitpid(child, &status, 0) == child && WIFEXITED(status) &&
           !WEXITSTATUS(status));
    expect(reactor.remove(program.key) == error::none);
  };

  "a removed directory with a held fd wakes the waiter"_test = [] {
    char parent[] = "/tmp/exec-held-parent-XXXXXX";
    if (!::mkdtemp(parent)) std::abort();
    int parent_fd = ::open(parent, O_DIRECTORY | O_RDONLY | O_CLOEXEC);
    if (parent_fd < 0 || ::mkdirat(parent_fd, "watched", 0700) != 0)
      std::abort();
    int sibling =
        ::openat(parent_fd, "other", O_CREAT | O_WRONLY | O_CLOEXEC, 0600);
    if (sibling < 0) std::abort();
    ::close(sibling);
    char path[PATH_MAX];
    std::snprintf(path, sizeof(path), "%s/watched", parent);
    int held = ::open(path, O_DIRECTORY | O_RDONLY | O_CLOEXEC);
    if (held < 0) std::abort();
    loop reactor({});
    auto dir = reactor.folder(path);
    expect(dir.result == error::none);
    pending wait(reactor.read(dir.key));
    expect(::chmod(path, 0700) == 0 && reactor.poll() == error::none &&
           !wait.out.calls);
    expect(::unlinkat(parent_fd, "other", 0) == 0 &&
           reactor.poll() == error::none && !wait.out.calls);
    expect(::rmdir(path) == 0);
    struct stat st{};
    expect(::fstat(held, &st) == 0);
#ifdef __linux__
    expect(st.st_nlink == 0);
#endif
    expect(::stat(path, &st) < 0 && errno == ENOENT);
    pending guard(reactor.safety_after(hang_limit));
    expect(reactor.run_one() == error::none);
    expect(wait.ended(error::bad_handle) && !guard.out.calls);
    ::close(held);
    expect(reactor.poll() == error::none && wait.ended(error::bad_handle));
    pending later(reactor.read(dir.key));
    expect(later.ended(error::bad_handle));
    expect(reactor.remove(dir.key) == error::none);
    reactor.close();
    ::close(parent_fd);
    ::rmdir(parent);
  };

  "a dedicated signal with a previous action is restored on close and startup failure"_test =
      [] {
        struct restore_guard {
          struct sigaction previous{};
          restore_guard() {
            if (::sigaction(SIGUSR1, nullptr, &previous) != 0) std::abort();
          }
          ~restore_guard() { ::sigaction(SIGUSR1, &previous, nullptr); }
        };
        auto check_case = [](int mode) {
          restore_guard guard;
          static volatile sig_atomic_t custom_hits = 0;
          struct sigaction custom{}, now{};
          custom.sa_handler = +[](int) { custom_hits = custom_hits + 1; };
          expect(sigemptyset(&custom.sa_mask) == 0);
          custom.sa_flags = SA_RESTART;
          if (::sigaction(SIGUSR1, &custom, nullptr) != 0) std::abort();
          custom_hits = 0;
#ifdef CPP_CORE_WRAP_CALLS
          previous_action = custom.sa_handler;
          watch_signal_reset = true;
          saw_signal_reset = false;
          signal_blocked_during_reset = false;
          raise_during_reset = (mode == 0);
#endif
          if (mode == 0) {
            loop reactor({.signal = SIGUSR1});
            expect(reactor.status() == error::none);
            reactor.close();
          } else if (mode == 1) {
            loop failed({.signal = SIGUSR1, .bytes = {1, 256, 256, 256, 256}});
            expect(failed.status() == error::place_too_small);
          } else if (mode == 3) {
            loop reactor({.signal = SIGUSR1});
            pending wait(reactor.signal());
            expect(::raise(SIGUSR1) == 0);
            reactor.close();
            expect(wait.ended(error::cancelled) && custom_hits == 0);
          }
#ifdef CPP_CORE_WRAP_CALLS
          if (mode == 2 || mode == 4) {
            refuse_socketpair = mode == 2;
            refuse_worker = mode == 4;
            loop failed({.signal = SIGUSR1});
            refuse_worker = false;
            refuse_socketpair = false;
            expect(failed.status() == error::no_room);
          }
          watch_signal_reset = false;
          raise_during_reset = false;
          expect(saw_signal_reset && signal_blocked_during_reset);
          if (mode == 0) expect(custom_hits == 1);
          sigset_t after_mask{};
          expect(::pthread_sigmask(SIG_SETMASK, nullptr, &after_mask) == 0 &&
                 sigismember(&after_mask, SIGUSR1) == 0);
#endif
          expect(::sigaction(SIGUSR1, nullptr, &now) == 0 &&
                 now.sa_handler == custom.sa_handler &&
                 (now.sa_flags & SA_RESTART));
          loop retry({.signal = SIGUSR1});
          pending later(retry.signal());
          expect(retry.status() == error::none && retry.poll() == error::none &&
                 !later.out.calls);
          retry.close();
          expect(later.ended(error::cancelled));
        };
        check_case(0);
        check_case(1);
        check_case(3);
#ifdef CPP_CORE_WRAP_CALLS
        check_case(2);
        check_case(4);
#endif
      };

  "root folder stays valid and unresolved or oversized paths fail closed"_test =
      [] {
        loop reactor({.handles = 1});
        auto root = reactor.folder("/");
        expect(root.result == error::none &&
               reactor.remove(root.key) == error::none);
#ifdef CPP_CORE_WRAP_CALLS
        int before_fd = ::dup(0);
        if (before_fd < 0) std::abort();
        ::close(before_fd);
        realpath_failure = ENOENT;
        expect(reactor.folder(".").result == error::bad_handle);
        realpath_failure = ENOMEM;
        expect(reactor.folder(".").result == error::no_room);
        realpath_long_name = true;
        expect(reactor.folder(".").result == error::bad_handle);
        int after_fd = ::dup(0);
        if (after_fd < 0) std::abort();
        ::close(after_fd);
        expect(after_fd == before_fd);
        auto ok = reactor.folder(".");
        expect(ok.result == error::none &&
               reactor.remove(ok.key) == error::none);
#endif
      };
};

}  // namespace

#include "exec/notifications.hpp"
#include "exec/protocol.hpp"
#include "exec/ring_path.hpp"
#include "exec/ring_path_loop.hpp"
#include "exec/wakes.hpp"

// The address tests use the sleep observer from wakes.hpp.
#include "exec/address.hpp"

int main() {}
