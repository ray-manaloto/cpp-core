module;
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include <atomic>
#if defined(CPP_CORE_EXEC_NATIVE)
#ifdef __linux__
#include <sys/epoll.h>
#include <sys/eventfd.h>
#endif
#else
#include <boost/asio/basic_waitable_timer.hpp>
#include <boost/asio/bind_allocator.hpp>
#include <boost/asio/config.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/posix/stream_descriptor.hpp>
#include <boost/asio/signal_set.hpp>
#include <optional>
#include <string>
#include <utility>
#endif
#include <cerrno>
#include <chrono>
#include <climits>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <thread>
#ifdef __linux__
#include <sys/inotify.h>
#include <sys/syscall.h>

#include <cstdlib>
#elif defined(__APPLE__)
#include <sys/event.h>
#include <sys/uio.h>
#include <sys/wait.h>

#include <algorithm>
#endif

module com.rsm.exec;

#include "detail/notifications.hpp"

namespace com::rsm::exec {
#ifndef CPP_CORE_EXEC_NATIVE
namespace net = boost::asio;
using code = boost::system::error_code;
using descriptor = net::posix::stream_descriptor;
#endif
using namespace std::chrono;

// GCC 16.2 returns the wall clock from steady_clock on macOS. Read the clock
// that also limits the kernel's waits: it is monotonic and counts only the time
// awake, on both systems.
struct awake_clock {
  using duration = nanoseconds;
  using rep = duration::rep;
  using period = duration::period;
  using time_point = std::chrono::time_point<awake_clock>;
  static constexpr bool is_steady = true;
  static auto now() noexcept -> time_point {
#ifdef __APPLE__
    constexpr auto id = CLOCK_UPTIME_RAW;
#else
    constexpr auto id = CLOCK_MONOTONIC;
#endif
    timespec t{};
    ::clock_gettime(id, &t);
    return time_point(seconds(t.tv_sec) + nanoseconds(t.tv_nsec));
  }
};

struct owned_fd {
  int fd{-1};
  owned_fd() = default;
  owned_fd(owned_fd const&) = delete;
  auto operator=(owned_fd const&) -> owned_fd& = delete;
  void reset(int value = -1) noexcept {
    if (fd >= 0) ::close(fd);
    fd = value;
  }
  ~owned_fd() { reset(); }
};

auto descriptor_error(int reason) noexcept -> error {
  return reason == EMFILE || reason == ENFILE || reason == ENOMEM
             ? error::no_room
             : error::bad_handle;
}

auto space() noexcept -> error {
  owned_fd reserve[9];
  for (auto& item : reserve) {
    item.fd = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
    if (item.fd < 0) return descriptor_error(errno);
  }
  return error::none;
}

int probe(int fd, bool writing = false) noexcept {
  if (fd < 0) return -1;
  pollfd p{fd, static_cast<short>(POLLIN | (writing ? POLLOUT : 0)), 0};
  int rc;
  do {
    rc = ::poll(&p, 1, 0);
  } while (rc < 0 && errno == EINTR);
  if (rc < 0 || (p.revents & POLLNVAL)) return -1;
  // A socket can still have readable data alongside a pending error.
  return p.revents & ((writing ? POLLOUT : POLLIN) | POLLHUP | POLLERR);
}

#ifdef __APPLE__
constexpr unsigned folder_loss = NOTE_RENAME | NOTE_DELETE | NOTE_REVOKE;
#endif

struct folder_watch {
#ifdef __linux__
  static constexpr auto changes = IN_ONLYDIR | IN_CREATE | IN_DELETE |
                                  IN_MOVED_FROM | IN_MOVED_TO | IN_MOVE_SELF |
                                  IN_DELETE_SELF;
  static constexpr auto removal = IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO;

  int watch{-1};
  int parent{-1};
  char path[PATH_MAX]{};
  std::size_t name_offset{};

  int watch_parent(int fd) noexcept {
    auto& slash = path[name_offset - 1];
    slash = '\0';
    int const wd = ::inotify_add_watch(fd, name_offset == 1 ? "/" : path,
                                       IN_ONLYDIR | removal);
    slash = '/';
    return wd;
  }

  // On this inotify instance the same inode returns its existing watch
  // descriptor. Never follow a symlink substituted for the resolved entry.
  bool same_directory(int fd) const noexcept {
    return ::inotify_add_watch(fd, path, changes | IN_DONT_FOLLOW) == watch;
  }
#endif
};

// Like probe(), return a negative value on failure, zero for a stale hint
// and a positive value for a change. Only the owner reads this descriptor.
int folder_event(int fd, folder_watch& watch) noexcept {
#ifdef __linux__
  // Drain at least the queued batch, including any trailing watch loss.
  // A continuous stream of new events must not monopolize the owner.
  int remaining{};
  int result;
  do {
    result = ::ioctl(fd, FIONREAD, &remaining);
  } while (result < 0 && errno == EINTR);
  while (result >= 0 && remaining > 0) {
    alignas(inotify_event) char events[4096];
    auto const got = ::read(fd, events, sizeof(events));
    if (got < 0 && errno == EINTR) continue;
    if (got <= 0) return got < 0 && errno != EAGAIN ? -1 : result;
    for (long pos = 0; pos + long(sizeof(inotify_event)) <= got;) {
      inotify_event event{};
      std::memcpy(&event, events + pos, sizeof(event));
      if (event.mask & IN_Q_OVERFLOW) {
        // A sibling burst can fill the queue. Ask for a rescan only if
        // neither watch was lost, then keep checking the rest of the batch.
        if ((watch.parent >= 0 && watch.watch_parent(fd) != watch.parent) ||
            !watch.same_directory(fd))
          return -1;
        result = 1;
      } else if (event.wd == watch.watch) {
        if (event.mask &
            (IN_DELETE_SELF | IN_MOVE_SELF | IN_IGNORED | IN_UNMOUNT))
          return -1;
        result = 1;
      } else if (event.wd == watch.parent &&
                 (event.mask & folder_watch::removal) && event.len > 0) {
        auto const* entry = events + pos + sizeof(event);
        auto const avail =
            static_cast<std::size_t>(got - pos - long(sizeof(event)));
        auto const bound = event.len < avail ? std::size_t(event.len) : avail;
        auto const* name = watch.path + watch.name_offset;
        auto const len = std::strlen(name);
        if (::strnlen(entry, bound) == len &&
            std::memcmp(entry, name, len) == 0)
          return -1;
      }
      pos += static_cast<long>(sizeof(event) + event.len);
    }
    remaining -= static_cast<int>(got);
  }
  return result;
#elif defined(__APPLE__)
  (void)watch;
  struct kevent event{};
  timespec timeout{};
  int got;
  do {
    got = ::kevent(fd, nullptr, 0, &event, 1, &timeout);
  } while (got < 0 && errno == EINTR);
  if (got < 0 && errno == EAGAIN) return 0;
  if (got > 0 && ((event.flags & EV_ERROR) || (event.fflags & folder_loss)))
    return -1;
  return got;
#endif
}

#ifndef CPP_CORE_EXEC_NATIVE
struct action {
  wait_slot slot;
  alignas(std::max_align_t) std::byte data[256];
  unsigned limit{};
  wait_kind kind{};
  unsigned index{};
  bool notified{};

  void init(capacity const& limits, wait_kind k, unsigned i = 0) noexcept {
    kind = k;
    index = i;
    limit = limits.bytes[static_cast<unsigned>(k)];
  }
};

struct short_wait {
  wait_kind kind;
};

// Each kind runs once during construction. A failed allocation then names
// that kind and unwinds the trial. No allocator has a heap fallback.
template <class T>
struct reserved {
  using value_type = T;
  action* where;
  explicit reserved(action& a) noexcept : where(&a) {}
  // Rebinding an allocator must preserve the implicit conversion.
  template <class U>
  explicit(false) reserved(reserved<U> other) noexcept : where(other.where) {}
  auto allocate(std::size_t n) -> T* {
    auto const bytes = where->limit < sizeof(action::data)
                           ? where->limit
                           : sizeof(action::data);
    if (alignof(T) > alignof(std::max_align_t) || n > bytes / sizeof(T))
      throw short_wait{where->kind};
    return reinterpret_cast<T*>(where->data);
  }
  void deallocate(T*, std::size_t) noexcept {}
  bool operator==(reserved const&) const = default;
};
#endif

auto io_error(int reason = errno) noexcept -> error {
  return reason == ENOSPC ? error::no_room : descriptor_error(reason);
}

auto make_pair(owned_fd& input, owned_fd& output) noexcept -> error {
  int sockets[2];
#ifdef __linux__
  constexpr int type = SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC;
#else
  constexpr int type = SOCK_STREAM;
#endif
  if (::socketpair(AF_UNIX, type, 0, sockets)) return io_error();
  input.fd = sockets[0];
  output.fd = sockets[1];
#ifdef __APPLE__
  for (auto fd : sockets) {
    if (::fcntl(fd, F_SETFD, FD_CLOEXEC) < 0 ||
        ::fcntl(fd, F_SETFL, O_NONBLOCK) < 0)
      return error::no_room;
  }
  int on = 1;
  if (::setsockopt(output.fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on)))
    return io_error();
#endif
  return error::none;
}

// Read one message of a bell. macOS opens every handle in it for this process,
// even if the reader leaves no room and never learns their numbers. Take all
// of them and close them. `handles` tells that the message had a list of them.
auto read_ring(int fd, char* bytes, std::size_t size,
               [[maybe_unused]] bool& handles) noexcept -> ssize_t {
  ssize_t n;
#ifdef __APPLE__
  // One message holds at most 254 handles (sockargs in the xnu source).
  alignas(cmsghdr) unsigned char room[sizeof(cmsghdr) + 254 * sizeof(int)];
  iovec data{bytes, size};
  msghdr message{};
  do {
    message = {};
    message.msg_iov = &data;
    message.msg_iovlen = 1;
    message.msg_control = room;
    message.msg_controllen = sizeof(room);
    n = ::recvmsg(fd, &message, MSG_DONTWAIT);
  } while (n < 0 && errno == EINTR);
  if (n < 0) {
    // Without enough free places here the kernel closes all handles of the
    // message, reports an error and keeps the bytes for the next read.
    handles = errno == EMFILE || errno == EMSGSIZE || errno == ENOMEM;
    return handles ? 0 : n;
  }
  for (auto* c = CMSG_FIRSTHDR(&message); c; c = CMSG_NXTHDR(&message, c)) {
    if (c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_RIGHTS) continue;
    handles = true;
    // After a cut the length still counts the handles that did not fit.
    auto const* next = CMSG_DATA(c);
    auto const* const end =
        std::min(reinterpret_cast<unsigned char*>(c) + c->cmsg_len,
                 room + message.msg_controllen);
    constexpr std::ptrdiff_t step = sizeof(int);
    for (int handle; end - next >= step; next += step) {
      std::memcpy(&handle, next, sizeof(handle));
      ::close(handle);
    }
  }
#else
  do {
    n = ::recv(fd, bytes, size, MSG_DONTWAIT);
  } while (n < 0 && errno == EINTR);
#endif
  return n;
}

// Drain the batch that was already queued. New rings must not keep the
// owner here indefinitely. Zero bytes on a stream indicate a lost peer.
int drain_bell(int fd) noexcept {
  int remaining{};
  int rc;
  do {
    rc = ::ioctl(fd, FIONREAD, &remaining);
  } while (rc < 0 && errno == EINTR);
  if (rc < 0) return -1;
  bool rang = false;
  do {
    char buf[1024];
    bool handles = false;
    auto const n = read_ring(fd, buf, sizeof(buf), handles);
    // A message can bring handles and no byte. That is not a lost peer.
    if (n < 0 || (n == 0 && !handles))
      return n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)
                 ? static_cast<int>(rang)
                 : -1;
    // It wakes too. Such messages can fill the socket, and a publisher whose
    // own ring did not fit relies on them.
    rang = true;
    remaining -= n > 0 ? static_cast<int>(n) : 1;
  } while (remaining > 0);
  return 1;
}

#ifndef CPP_CORE_EXEC_NATIVE
// Empty a bell with a path. Linux reports only the size of the next message,
// so the size of the batch is unknown. Take a limited number in one turn: the
// next wait starts at once if some are left. Every message is a ring, even an
// empty one, and no sender can end this bell.
int drain_named(int fd) noexcept {
  for (unsigned taken = 0; taken < 64; ++taken) {
    char byte;
    bool handles = false;
    if (read_ring(fd, &byte, 1, handles) >= 0) continue;
    if (errno != EAGAIN && errno != EWOULDBLOCK) return -1;
    if (taken) return 1;
#ifdef __linux__
    // After a shutdown the socket stays ready and has nothing to read.
    pollfd p{fd, POLLRDHUP, 0};
    int rc;
    do {
      rc = ::poll(&p, 1, 0);
    } while (rc < 0 && errno == EINTR);
    if (rc) return -1;
#endif
    return 0;
  }
  return 1;
}

// Anyone who knows the path can ring this socket. With a peer, the kernel
// would refuse every other sender. A name without a file starts with a zero.
bool has_path(int fd) noexcept {
  sockaddr_un own{};
  socklen_t size = sizeof(own);
  if (::getsockname(fd, reinterpret_cast<sockaddr*>(&own), &size) ||
      own.sun_family != AF_UNIX || !own.sun_path[0])
    return false;
  sockaddr_storage peer{};
  size = sizeof(peer);
  return ::getpeername(fd, reinterpret_cast<sockaddr*>(&peer), &size) < 0 &&
         errno == ENOTCONN;
}
#endif

// Signal dispositions are process-wide. Claim the signal before saving the
// previous action. Release it only after the owner has restored that action.
struct dedicated_signal {
  struct sigaction previous{};
  std::atomic_flag* claim{};
  int number{};

  auto acquire(int value) noexcept -> error {
    static std::atomic_flag claimed[NSIG]{};
    if (value <= 0 || value >= NSIG || value == SIGKILL || value == SIGSTOP)
      return error::bad_handle;
    auto& flag = claimed[value];
    if (flag.test_and_set()) return error::already_waiting;
    if (::sigaction(value, nullptr, &previous) != 0) {
      flag.clear();
      return error::bad_handle;
    }
    number = value;
    claim = &flag;
    return error::none;
  }

  void release(auto detach) noexcept {
    if (!claim) return;
    // Asio briefly reinstates SIG_DFL on its last registration. Sibling
    // threads keep this dedicated signal blocked throughout ownership.
    sigset_t mask{}, prior{};
    bool const blocked = sigemptyset(&mask) == 0 &&
                         sigaddset(&mask, number) == 0 &&
                         ::pthread_sigmask(SIG_BLOCK, &mask, &prior) == 0;
    detach();
    ::sigaction(number, &previous, nullptr);
    if (blocked) ::pthread_sigmask(SIG_SETMASK, &prior, nullptr);
    claim->clear();
    claim = nullptr;
  }
};

#ifdef CPP_CORE_EXEC_NATIVE
#include "detail/native.hpp"
#else
struct loop::impl {
  struct channel {
    std::optional<descriptor> stream{};
    owned_fd owned, directory;
    bool lost{};
    unsigned long long generation{};
    action read, write;
    auto free() const noexcept -> bool {
      return !stream->is_open() && !read.slot.pending() &&
             !write.slot.pending() && generation != ~0ULL;
    }
  };
  struct alarm {
    std::optional<net::basic_waitable_timer<awake_clock> > timer;
    action wait;
    long long deadline{};
  };
  struct handler {
    impl* context;
    action* wait;
    wait_slot::id id;
    void operator()(code ec = {}, int = 0) const noexcept {
      context->complete(*wait, id, ec);
    }
  };

  loop& outer;
  capacity limits;
  std::thread::id owner = std::this_thread::get_id();
  unsigned count = limits.handles + 4;  // two gateways, folder, bell
  std::unique_ptr<channel[]> channels{new channel[count]};
  std::unique_ptr<alarm[]> alarms{new alarm[limits.timers + 1]};
  detail::follower_list followers{outer, limits.followers};
  detail::worker jobs{outer};
  action signal, helper;
  // A nested run_one or close must see work posted by the outer receiver.
  // Disable the scheduler's thread-private continuation queue.
  net::io_context io{net::config_from_string{
      "scheduler.concurrency_hint=1\n"
      "scheduler.assume_continuation=0\n"
      "reactor.preallocated_io_objects=" +
      std::to_string(count + 3) +
      "\ntimer.heap_reserve=" + std::to_string(limits.timers + 1)}};
  net::signal_set signals{io};
  descriptor interrupt{io};
  owned_fd output, send_end;
  bool listening{}, replaced{}, named{};
  folder_watch folder_watch_{};
  dedicated_signal owned_signal;
  bool active{}, closing{};
  unsigned long long callbacks{};

  impl(loop& self, capacity cap) : outer(self), limits(cap) {}

  void release_signal() noexcept {
    code ec;
    signals.cancel(ec);
    owned_signal.release([&] { signals.clear(ec); });
  }

  ~impl() {
    // Descriptors and timers need live services to detach. The blocks they
    // used must in turn survive io's disposal of any queued handlers, even
    // if warming failed midway through construction.
    for (unsigned i = 0; i < count; ++i) channels[i].stream.reset();
    for (unsigned i = 0; i <= limits.timers; ++i) alarms[i].timer.reset();
    release_signal();
  }

  auto bound(action& a) {
    return net::bind_allocator(reserved<std::byte>{a},
                               handler{this, &a, a.slot.ticket()});
  }

  void post(action& a) {
    io.get_executor().post(handler{this, &a, a.slot.ticket()},
                           reserved<std::byte>{a});
  }

  void watch(action& a) {
    auto& ch = channels[a.index];
    ch.stream->async_wait(a.kind == wait_kind::write ? descriptor::wait_write
                                                     : descriptor::wait_read,
                          bound(a));
  }

  auto bell() noexcept -> channel& { return channels[count - 1]; }
  bool bell_open() noexcept { return bell().stream->is_open(); }

  void listen() {
    if (!listening) {
      listening = true;
      watch(bell().read);
    }
  }

  void drain(code ec) noexcept {
    listening = false;
    if (closing) return;
    // A queued callback on a retired bell uses the same reserved place.
    // Inspect the current socket even if the old operation was cancelled.
    auto& stream = *bell().stream;
    int const fd = stream.native_handle();
    int const n = ec && !replaced ? -1
                  : named         ? drain_named(fd)
                                  : drain_bell(fd);
    replaced = false;
    if (n < 0) {
      stream.close(ec);
      send_end.reset();
      followers.ring(error::bad_handle);
    } else {
      listen();
      if (n) followers.ring(error::none);
    }
  }

  bool known(int fd) noexcept {
    if (fd == output.fd || fd == send_end.fd || fd == interrupt.native_handle())
      return true;
    for (unsigned i = 0; i < count; ++i) {
      auto& ch = channels[i];
      if (ch.directory.fd == fd ||
          (ch.stream->is_open() && ch.stream->native_handle() == fd))
        return true;
    }
    return false;
  }

  auto install_bell(int fd, bool has_name = false) noexcept -> error {
    code ec;
    descriptor next{io};
    next.assign(fd, ec);
    if (ec) return io_error(ec.value());
    replaced = listening;
    named = has_name;
    *bell().stream = std::move(next);
    send_end.reset();
    listen();
    followers.ring(error::none);
    return error::none;
  }

  auto init() -> error {
    for (unsigned i = 0; i < count; ++i) {
      auto& ch = channels[i];
      ch.stream.emplace(io);
      ch.read.init(limits, wait_kind::read, i);
      ch.write.init(limits, wait_kind::write, i);
    }
    for (unsigned i = 0; i <= limits.timers; ++i) {
      alarms[i].timer.emplace(io);
      alarms[i].wait.init(limits, wait_kind::timer, i);
    }
    signal.init(limits, wait_kind::signal);
    helper.init(limits, wait_kind::helper);
    if (limits.signal) {
      if (auto e = owned_signal.acquire(limits.signal); e != error::none) {
        return e;
      }
      signals.add(limits.signal);
    }
    owned_fd input;
    if (auto e = make_pair(input, output); e != error::none) {
      return e;
    }
    interrupt.assign(input.fd);
    input.fd = -1;
    // Use the very same handlers at creation and in normal operation.
    auto& ch = channels[0];
    ch.stream->assign(output.fd);
    output.fd = -1;  // The stream owns this end during the trial.
    watch(ch.read);
    watch(ch.write);
    alarms[0].timer->expires_after(hours(1));
    alarms[0].timer->async_wait(bound(alarms[0].wait));
    signals.async_wait(bound(signal));
    interrupt.async_wait(descriptor::wait_read, bound(helper));
    output.fd = ch.stream->release();
    alarms[0].timer->cancel();
    signals.cancel();
    interrupt.cancel();
    io.run();
    io.restart();
    // Also validate every place used to post an already observed event.
    post(signal);
    post(ch.read);
#ifdef __APPLE__
    post(ch.write);
#endif
    io.run();
    io.restart();
    interrupt.async_wait(descriptor::wait_read, bound(helper));
    if (auto e = make_pair(input, send_end); e != error::none) {
      return e;
    }
    bell().stream->assign(input.fd);
    input.fd = -1;
    listen();
    // No fallible setup follows a successful thread launch.
    if (!jobs.launch()) return error::no_room;
    active = true;
    return error::none;
  }

  auto lookup(handle key) noexcept -> channel* {
    if (key.owner != &outer || key.index >= count - 1) return nullptr;
    auto& ch = channels[key.index];
    return ch.stream->is_open() && ch.generation == key.generation ? &ch
                                                                   : nullptr;
  }

  auto attach(int fd, unsigned first, unsigned last) noexcept -> registration {
    if (probe(fd) < 0) return {error::bad_handle};
    if (known(fd)) return {error::already_waiting};
    for (unsigned i = first; i < last; ++i) {
      auto& ch = channels[i];
      if (!ch.free()) continue;
      code ec;
      ch.stream->assign(fd, ec);
      if (ec) return {io_error(ec.value())};
      ch.lost = false;
      ch.read.notified = false;
      return {error::none, {&outer, i, ++ch.generation}};
    }
    return {error::no_room};
  }

  void detach(channel& ch) noexcept {
    ch.read.slot.cancel();
    ch.write.slot.cancel();
    ch.stream->release();
    ch.owned.reset();
    ch.directory.reset();
  }

  auto adopt(int fd, unsigned first, unsigned last) noexcept -> registration {
    auto result = attach(fd, first, last);
    if (result.result == error::none)
      channels[result.key.index].owned.reset(fd);
    else
      ::close(fd);
    return result;
  }

  void schedule(alarm& item, long long ms) {
    if (limits.clock_ms) {
      auto const t = limits.clock_ms();
      item.deadline = t > LLONG_MAX - ms ? LLONG_MAX : t + ms;
      // Only a sweep can advance a caller-controlled clock. Keep the same
      // asynchronous cancellation and completion path as a real timer.
      item.timer->expires_at(awake_clock::time_point::max());
    } else {
      constexpr auto max_ms =
          duration_cast<milliseconds>(awake_clock::duration::max()).count();
      // Bound conversion to the native tick size. The timer saturates the
      // resulting time point when it adds this duration to the current time.
      item.timer->expires_after(milliseconds(ms > max_ms ? max_ms : ms));
    }
    item.timer->async_wait(bound(item.wait));
  }

  auto start(source const& s, completion& op) noexcept -> error {
    if (s.kind == wait_kind::timer) {
      auto const first = s.safety ? limits.timers : 0u;
      auto const last = s.safety ? limits.timers + 1 : limits.timers;
      for (unsigned i = first; i < last; ++i) {
        auto& item = alarms[i];
        auto const e = item.wait.slot.arm(op);
        if (e == error::already_waiting || e == error::still_ending) continue;
        if (e == error::none) schedule(item, s.delay_ms > 0 ? s.delay_ms : 0);
        return e;
      }
      return error::no_room;
    }
    if (s.kind == wait_kind::signal) {
      if (!limits.signal) return error::bad_handle;
      if (auto e = signal.slot.arm(op); e != error::none) {
        return e;
      }
      if (signal.notified)
        post(signal);
      else
        signals.async_wait(bound(signal));
      return error::none;
    }
    auto* ch = lookup(s.key);
    bool writing = s.kind == wait_kind::write;
    if (!ch || ch->lost || (writing && ch->owned.fd >= 0) ||
        (s.kind != wait_kind::read && !writing))
      return error::bad_handle;
    int const ready = probe(ch->stream->native_handle(), writing);
    if (ready < 0) return error::bad_handle;
    auto& item = writing ? ch->write : ch->read;
    if (auto e = item.slot.arm(op); e != error::none) {
      return e;
    }
    bool immediate = item.notified;
#ifdef __APPLE__
    // At EOF poll reports a readable file, but kqueue has no bytes to report.
    immediate = immediate || ready;
#endif
    if (immediate)
      post(item);
    else
      watch(item);
    return error::none;
  }

  void sweep() noexcept {
    if (followers.sweep(false)) ++callbacks;
    code ec;
    for (unsigned i = 0; i < count; ++i) {
      auto& ch = channels[i];
      if (ch.stream->is_open() &&
          (ch.read.slot.stopping() || ch.write.slot.stopping()))
        ch.stream->cancel(ec);
    }
    if (signal.slot.stopping()) signals.cancel(ec);
    for (unsigned i = 0; i <= limits.timers; ++i) {
      auto& item = alarms[i];
      if (item.wait.slot.pending() &&
          (item.wait.slot.stopping() ||
           (limits.clock_ms && item.deadline <= limits.clock_ms())))
        item.timer->cancel();
    }
  }

  void complete(action& a, wait_slot::id id, code ec) noexcept {
    if (&a == &bell().read) {
      ++callbacks;
      drain(ec);
      return;
    }
    if (a.kind == wait_kind::helper) {
      if (!active || closing) return;
      ++callbacks;
      char bytes[128];
      while (::read(interrupt.native_handle(), bytes, sizeof(bytes)) < 0 &&
             errno == EINTR) {
      }
      // A receiver may submit another job and immediately run the loop.
      interrupt.async_wait(descriptor::wait_read, bound(helper));
      // A cancellation receiver can reenter after we consumed the job's wake.
      jobs.deliver();
      sweep();
      return;
    }
    // Warming has no receiver. A late answer must still own this slot.
    if (!a.slot.pending() || id != a.slot.ticket()) return;
    ++callbacks;
    if (a.kind == wait_kind::signal && !ec) a.notified = true;
    if (closing || a.slot.stopping()) {
      a.slot.finish(id, error::cancelled);
      return;
    }
    if (ec && ec != net::error::operation_aborted) {
      a.slot.finish(id, error::bad_handle);
      return;
    }
    if (!a.notified &&
        (a.kind == wait_kind::read || a.kind == wait_kind::write)) {
      auto& ch = channels[a.index];
      // A cancelled opposite direction or a stale ready event after descriptor
      // reuse cannot satisfy this wait. Recheck readiness on the new owner.
      int const ready =
          probe(ch.stream->native_handle(), a.kind == wait_kind::write);
      if (ready < 0) {
        a.slot.finish(id, error::bad_handle);
        return;
      }
      if (!ready) {
        watch(a);
        return;
      }
      if (a.index == limits.handles + 2) {
        auto const change =
            folder_event(ch.stream->native_handle(), folder_watch_);
        if (!change) {
          watch(a);
          return;
        }
        if (change < 0) {
          ch.lost = true;
          a.slot.finish(id, error::bad_handle);
          return;
        }
        a.notified = true;
      }
    }
    a.slot.deliver(id, error::none, &a.notified);
  }

  void shutdown() noexcept {
    closing = true;
    jobs.stop();
    followers.sweep(true);
    code ec;
    interrupt.cancel(ec);
    bell().stream->close(ec);
    send_end.reset();
    for (unsigned i = 0; i < count - 1; ++i) {
      auto& ch = channels[i];
      if (ch.stream->is_open()) detach(ch);
    }
    for (unsigned i = 0; i <= limits.timers; ++i) alarms[i].timer->cancel();
    release_signal();
    io.poll();
  }
};
#endif

loop::loop(capacity limits) noexcept {
  if (limits.handles > INT_MAX - 8 || limits.timers > INT_MAX - 1 ||
      limits.followers > INT_MAX)
    return;
  status_ = space();
  if (status_ != error::none) return;
  try {
    auto next = std::make_unique<impl>(*this, limits);
    status_ = next->init();
    if (status_ == error::none) state_ = next.release();
#ifndef CPP_CORE_EXEC_NATIVE
  } catch (short_wait failure) {
    short_ = failure.kind;
    status_ = error::place_too_small;
#endif
  } catch (std::bad_alloc const&) {
    status_ = error::no_room;
#ifndef CPP_CORE_EXEC_NATIVE
  } catch (boost::system::system_error const& e) {
    status_ = e.code().value() == EINVAL ? error::bad_handle : error::no_room;
#endif
  }
}
loop::~loop() {
  close();
  delete state_;
}
auto loop::ready() const noexcept -> error {
  if (!state_) return status_;
  if (state_->owner != std::this_thread::get_id()) return error::wrong_thread;
  return status_;
}
void loop::close() noexcept {
  if (ready() != error::none) return;
  status_ = error::closed;
  state_->shutdown();
}
auto loop::poll() noexcept -> error {
  if (auto e = ready(); e != error::none) {
    return e;
  }
#ifdef CPP_CORE_EXEC_NATIVE
  return state_->run(false);
#else
  state_->sweep();
  // Allow a full set of ready waits, including the safety timer, signal,
  // signal pipe and wake socket. A self-rearming receiver cannot own the pass.
  auto budget = 2ULL * state_->count + state_->limits.timers + 4;
  while (budget && state_->io.poll_one()) --budget;
  return error::none;
#endif
}
auto loop::run_one() noexcept -> error {
  if (auto e = ready(); e != error::none) {
    return e;
  }
#ifdef CPP_CORE_EXEC_NATIVE
  return state_->run(true);
#else
  auto const before = state_->callbacks;
  state_->sweep();
  // Ignore the engine's internal signal-pipe reads. Our wake callback
  // counts even when no receiver ran, so the caller can recheck its state.
  while (before == state_->callbacks && state_->io.run_one()) {
  }
  return before != state_->callbacks ? error::none : error::closed;
#endif
}
void loop::source::start(completion& op) const noexcept {
  if (!owner) {
    op(error::bad_handle);
    return;
  }
  if (auto e = owner->ready(); e != error::none) {
    op(e);
    return;
  }
  if (auto e = owner->state_->start(*this, op); e != error::none) {
    op(e);
  }
}
void loop::source::wake() const noexcept {
  if (!owner || !owner->state_) return;
  while (::write(owner->state_->output.fd, "w", 1) < 0 && errno == EINTR) {
  }
}
auto loop::add(int fd) noexcept -> registration {
  if (auto e = ready(); e != error::none) {
    return {e};
  }
  return state_->attach(fd, 0, state_->limits.handles);
}
auto loop::gateway(int fd) noexcept -> registration {
  if (auto e = ready(); e != error::none) {
    return {e};
  }
  auto i = state_->limits.handles;
  return state_->attach(fd, i, i + 2);
}
auto loop::remove(handle key) noexcept -> error {
  if (auto e = ready(); e != error::none) {
    return e;
  }
  auto* ch = state_->lookup(key);
  if (!ch) return error::bad_handle;
  state_->detach(*ch);
  return error::none;
}

auto loop::follow(void* page, std::uint64_t& flag) noexcept -> subscription {
  if (auto e = ready(); e != error::none) {
    return {e};
  }
  return state_->followers.follow(page, flag);
}
auto loop::cancel(follower key) noexcept -> error {
  if (auto e = ready(); e != error::none) {
    return e;
  }
  return state_->followers.cancel(key, false);
}
auto loop::end(follower key) noexcept -> error {
  if (auto e = ready(); e != error::none) {
    return e;
  }
  return state_->followers.cancel(key, true);
}
auto loop::writer() const noexcept -> int {
  return ready() == error::none ? state_->send_end.fd : -1;
}
auto loop::replace_bell(int fd) noexcept -> error {
  if (auto e = ready(); e != error::none) {
    return e;
  }
  int type{};
  socklen_t size = sizeof(type);
  if (probe(fd) < 0 || ::getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &size))
    return error::bad_handle;
  if (state_->known(fd)) return error::already_waiting;
#ifndef CPP_CORE_EXEC_NATIVE
  if (type == SOCK_DGRAM)
    return has_path(fd) ? state_->install_bell(fd, true) : error::bad_handle;
#endif
  if (type != SOCK_STREAM) return error::bad_handle;
  sockaddr_storage peer{};
  size = sizeof(peer);
  if (::getpeername(fd, reinterpret_cast<sockaddr*>(&peer), &size) ||
      peer.ss_family != AF_UNIX)
    return error::bad_handle;
  return state_->install_bell(fd);
}
void loop::bell_source::start(completion& next) const noexcept {
  auto e = owner ? owner->ready() : error::bad_handle;
  if (e == error::none) {
    auto& state = *owner->state_;
    e = state.bell_open() ? state.followers.start(*this, next)
                          : error::bad_handle;
  }
  if (e != error::none) next(e);
}
void loop::bell_source::wake() const noexcept {
  source{owner, wait_kind::helper}.wake();
}
void loop::helper_source::start(completion& next) const noexcept {
  auto e = owner ? owner->ready() : error::bad_handle;
  if (e == error::none) e = owner->state_->jobs.start(*this, next);
  if (e != error::none) next(e);
}
void loop::helper_source::wake() const noexcept {
  source{owner, wait_kind::helper}.wake();
}

#ifdef __APPLE__
namespace {
auto observe(uintptr_t key, short filter, unsigned flags) noexcept -> int {
  int queue = ::kqueue();
  if (queue < 0) return -1;
  struct kevent change{};
  EV_SET(&change, key, filter, EV_ADD | EV_CLEAR, flags, 0, nullptr);
  if (::fcntl(queue, F_SETFD, FD_CLOEXEC) < 0 ||
      ::kevent(queue, &change, 1, nullptr, 0, nullptr) < 0) {
    int saved = errno;
    ::close(queue);
    errno = saved;
    return -1;
  }
  return queue;
}
}  // namespace
#endif

auto loop::process(int child) noexcept -> registration {
  if (auto e = ready(); e != error::none) {
    return {e};
  }
  if (child <= 0) return {error::bad_handle};
#ifdef __linux__
  int fd = static_cast<int>(::syscall(SYS_pidfd_open, child, 0));
#elif defined(__APPLE__)
  int fd = observe(static_cast<uintptr_t>(child), EVFILT_PROC, NOTE_EXIT);
  if (fd < 0 && errno == ESRCH) {
    // A child may already be a zombie. Confirm it without reaping it and
    // expose the same readable inner kqueue as for an observed exit.
    siginfo_t info{};
    int rc;
    do {
      rc = ::waitid(P_PID, child, &info, WEXITED | WNOHANG | WNOWAIT);
    } while (rc < 0 && errno == EINTR);
    if (rc || info.si_pid != child) return {error::bad_handle};
    fd = observe(static_cast<uintptr_t>(child), EVFILT_USER, NOTE_TRIGGER);
  }
#endif
  if (fd < 0) return {io_error()};
  return state_->adopt(fd, 0, state_->limits.handles);
}
auto loop::folder(char const* path) noexcept -> registration {
  if (auto e = ready(); e != error::none) {
    return {e};
  }
  if (!path) return {error::bad_handle};
  auto index = state_->limits.handles + 2;
  if (!state_->channels[index].free()) return {error::no_room};
  owned_fd directory;
#ifdef __linux__
  owned_fd events;
  events.fd = ::inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
  int const fd = events.fd;
  if (fd < 0) return {io_error()};
  folder_watch watch{};
  watch.watch = ::inotify_add_watch(fd, path, folder_watch::changes);
  if (watch.watch < 0 || !::realpath(path, watch.path)) return {io_error()};
  auto const* slash = std::strrchr(watch.path, '/');
  if (!slash) return {error::bad_handle};
  if (slash[1] != '\0') {
    if (std::strlen(slash + 1) > NAME_MAX) return {error::bad_handle};
    watch.name_offset = static_cast<std::size_t>(slash + 1 - watch.path);
    watch.parent = watch.watch_parent(fd);
    if (watch.parent < 0)
      return {errno == EACCES ? error::permission_denied : io_error()};
  }
  // A replacement before parent registration need not have queued an event.
  if (!watch.same_directory(fd)) return {error::bad_handle};
  events.fd = -1;  // adopt takes ownership even on failure.
#elif defined(__APPLE__)
  directory.fd = ::open(path, O_EVTONLY | O_DIRECTORY | O_CLOEXEC);
  if (directory.fd < 0) return {io_error()};
  int fd = observe(static_cast<uintptr_t>(directory.fd), EVFILT_VNODE,
                   NOTE_WRITE | folder_loss);
  if (fd < 0) return {io_error()};
#endif
  auto result = state_->adopt(fd, index, index + 1);
  if (result.result == error::none) {
#ifdef __linux__
    state_->folder_watch_ = watch;
#endif
    state_->channels[index].directory.reset(directory.fd);
    directory.fd = -1;
  }
  return result;
}
}  // namespace com::rsm::exec
