#pragma once

#include <sys/ioctl.h>
#include <sys/resource.h>
#include <sys/un.h>

#ifdef CPP_CORE_WRAP_CALLS
namespace {
thread_local bool refuse_unread{}, refuse_buffer_size{};
}  // namespace

extern "C" {
int __real_getsockopt(int, int, int, void*, socklen_t*);
int __real_ioctl(int, unsigned long, ...);  // NOLINT(runtime/int)
ssize_t __real_sendto(int, void const*, std::size_t, int, sockaddr const*,
                      socklen_t);

int __wrap_getsockopt(int fd, int level, int name, void* value,
                      socklen_t* size) {
  if (refuse_buffer_size && name == SO_SNDBUF) {
    errno = ENOMEM;
    return -1;
  }
  return __real_getsockopt(fd, level, name, value, size);
}
int __wrap_ioctl(int fd, unsigned long request, ...) {  // NOLINT(runtime/int)
  va_list args;
  va_start(args, request);
  // Every call in this program passes a pointer to int.
  int* const value = va_arg(args, int*);
  va_end(args);
  if (refuse_unread && request == TIOCOUTQ) {
    errno = ENOMEM;
    return -1;
  }
  return __real_ioctl(fd, request, value);
}
ssize_t __wrap_sendto(int fd, void const* data, std::size_t size, int flags,
                      sockaddr const* to, socklen_t length) {
  ++send_calls;
  if (interrupt_sends) {
    --interrupt_sends;
    errno = EINTR;
    return -1;
  }
  return __real_sendto(fd, data, size, flags, to, length);
}
}
#endif

namespace {

struct datagram {
  int fd = ::socket(AF_UNIX, SOCK_DGRAM, 0);
  datagram() {
    int const flags = ::fcntl(fd, F_GETFL);
    if (flags < 0 || ::fcntl(fd, F_SETFL, flags | O_NONBLOCK)) std::abort();
  }
  datagram(datagram const&) = delete;
  auto operator=(datagram const&) -> datagram& = delete;
  ~datagram() { shut(); }
  void shut() noexcept {
    if (fd >= 0) ::close(fd);
    fd = -1;
  }
  auto unread() const noexcept -> unsigned {
    unsigned count{};
    for (char byte; ::recv(fd, &byte, 1, 0) >= 0;) ++count;
    return count;
  }
};

struct folder {
  char name[32] = "/tmp/bell-XXXXXX";
  folder() {
    if (!::mkdtemp(name)) std::abort();
  }
  folder(folder const&) = delete;
  auto operator=(folder const&) -> folder& = delete;
  ~folder() { ::rmdir(name); }
};

struct named_reader : datagram {
  // One more than the longest name, for its end.
  char path[sizeof(sockaddr_un::sun_path) + 1]{};
  named_reader(folder const& where, char const* name) {
    std::snprintf(path, sizeof(path), "%s/%s", where.name, name);
    sockaddr_un at{};
    at.sun_family = AF_UNIX;
    std::memcpy(at.sun_path, path, sizeof(at.sun_path));
    if (::bind(fd, reinterpret_cast<sockaddr const*>(&at), sizeof(at)))
      std::abort();
  }
  ~named_reader() { ::unlink(path); }
};

// Takes a new socket each time its own buffer is full, as a caller has to.
// Returns how many rings fit, or zero after an error.
auto fill_reader(char const* path) -> unsigned {
  unsigned rings = 0;
  for (unsigned sockets = 0; sockets < 1024; ++sockets) {
    datagram sender;
    auto got = bell::delivery::sent;
    while ((got = bell::ring_path(sender.fd, path)) == bell::delivery::sent)
      ++rings;
    if (got == bell::delivery::full) return rings;
    if (got != bell::delivery::not_known) return 0;
  }
  return 0;
}

suite rings_by_path = [] {
  "one socket rings every named reader"_test = [] {
    folder where;
    named_reader a(where, "a"), b(where, "b");
    datagram sender;
    constexpr auto life = 1ULL << 40;
    std::uint64_t first = life | 1, second = life | 2;
    table writer;
    writer.entries[0] = {&first, 1, sender.fd, a.path};
    writer.entries[1] = {&second, 1, sender.fd, b.path};
    heap_requests = 0;
    count_allocations = true;
    bool const ok = writer.publish();
    count_allocations = false;
    expect(ok && !heap_requests && writer.confirmed == 1);
    expect(first == life && second == life);
    expect(a.unread() == 1 && b.unread() == 1);
  };

  "a ring by path needs no free handle"_test = [] {
    folder where;
    named_reader reader(where, "reader");
    datagram sender;
    rlimit old{};
    expect(!::getrlimit(RLIMIT_NOFILE, &old));
    rlimit none = old;
    none.rlim_cur = 0;
    expect(!::setrlimit(RLIMIT_NOFILE, &none));
    int const extra = ::dup(sender.fd);
    auto const got = bell::ring_path(sender.fd, reader.path);
    expect(!::setrlimit(RLIMIT_NOFILE, &old));
    expect(extra == -1 && got == bell::delivery::sent);
    expect(reader.unread() == 1);
  };

  "a full named reader already holds a wake"_test = [] {
    folder where;
    named_reader hung(where, "hung"), live(where, "live");
    expect(fill_reader(hung.path) > 0u);
    datagram sender;
    constexpr auto life = 1ULL << 40;
    std::uint64_t first = life | 1, second = life | 2;
    table writer;
    writer.entries[0] = {&first, 1, sender.fd, hung.path};
    writer.entries[1] = {&second, 1, sender.fd, live.path};
    expect(bell::ring_path(sender.fd, hung.path) == bell::delivery::full);
    expect(writer.publish() && first == life && second == life);
    expect(live.unread() == 1);
    expect(hung.unread() > 0);
    expect(bell::ring_path(sender.fd, hung.path) == bell::delivery::sent);
  };

  "a full connected datagram reader already holds a wake"_test = [] {
    int fd[2], other[2];
    expect(!::socketpair(AF_UNIX, SOCK_DGRAM, 0, fd));
    expect(!::socketpair(AF_UNIX, SOCK_DGRAM, 0, other));
    expect(!::fcntl(fd[1], F_SETFL, O_NONBLOCK));
    expect(!::fcntl(other[1], F_SETFL, O_NONBLOCK));
    auto got = bell::delivery::sent;
    for (unsigned i = 0; i < 65536 && got == bell::delivery::sent; ++i)
      got = bell::ring(fd[1]);
    expect(got == bell::delivery::full);
    expect(bell::ring(other[1]) == bell::delivery::sent);
    for (int const end : {fd[0], fd[1], other[0], other[1]}) ::close(end);
  };

#ifdef __linux__
  "unread rings at one reader hide the state of every other reader"_test = [] {
    folder where;
    named_reader hung(where, "hung"), live(where, "live");
    datagram sender;
    // The kernel rounds this up to its minimum, which holds a few rings.
    int const small = 1;
    expect(
        !::setsockopt(sender.fd, SOL_SOCKET, SO_SNDBUF, &small, sizeof(small)));
    auto got = bell::delivery::sent;
    while (got == bell::delivery::sent)
      got = bell::ring_path(sender.fd, hung.path);
    expect(got == bell::delivery::not_known);
    constexpr auto life = 1ULL << 40;
    std::uint64_t flag = life | 1;
    table writer;
    writer.entries[0] = {&flag, 1, sender.fd, live.path};
    expect(!writer.publish() && flag == (life | 1) && !writer.confirmed);
    expect(live.unread() == 0);

    datagram replacement;
    writer.entries[0].writer = replacement.fd;
    expect(writer.publish() && flag == life && live.unread() == 1);
    // A second call with the same list rings only what the first one missed.
    named_reader done(where, "done");
    datagram good, fresh;
    std::uint64_t rung = life | 2;
    flag = life | 3;
    writer.entries[0] = {&rung, 1, good.fd, done.path};
    writer.entries[1] = {&flag, 1, sender.fd, live.path};
    expect(!writer.publish() && rung == life && flag == (life | 3));
    writer.entries[1].writer = fresh.fd;
    expect(writer.publish() && rung == life && flag == life);
    expect(done.unread() == 1 && live.unread() == 1);
    // The old socket works again as soon as the reader catches up.
    expect(hung.unread() > 0);
    expect(bell::ring_path(sender.fd, live.path) == bell::delivery::sent);
  };
#endif

#ifdef CPP_CORE_WRAP_CALLS
  "without both sizes a ring by path never claims that the reader is full"_test =
      [] {
        folder where;
        named_reader hung(where, "hung");
        expect(fill_reader(hung.path) > 0u);
        datagram sender;
        refuse_unread = true;
        expect(bell::ring_path(sender.fd, hung.path) ==
               bell::delivery::not_known);
        refuse_unread = false;
        refuse_buffer_size = true;
        expect(bell::ring_path(sender.fd, hung.path) ==
               bell::delivery::not_known);
        refuse_buffer_size = false;
        expect(bell::ring_path(sender.fd, hung.path) == bell::delivery::full);
      };

  "only interrupted rings by path retry"_test = [] {
    folder where;
    named_reader reader(where, "reader");
    datagram sender;
    send_calls = 0;
    interrupt_sends = 2;
    expect(bell::ring_path(sender.fd, reader.path, 1) ==
               bell::delivery::failed &&
           send_calls == 2);
    send_calls = 0;
    interrupt_sends = 2;
    expect(bell::ring_path(sender.fd, reader.path, 2) == bell::delivery::sent &&
           send_calls == 3);
  };
#endif

  "a path without a reader fails and the socket stays usable"_test = [] {
    folder where;
    named_reader live(where, "live"), closed(where, "closed");
    closed.shut();
    datagram sender;
    // This name fills the address. One character more must not reach it.
    char filler[sizeof(sockaddr_un::sun_path)];
    std::memset(filler, 'x', sizeof(filler) - 1);
    filler[sizeof(filler) - 1] = '\0';
    named_reader longest(where, filler);
    char beyond[sizeof(longest.path) + 1];
    std::snprintf(beyond, sizeof(beyond), "%sx", longest.path);
    char missing[48];
    std::snprintf(missing, sizeof(missing), "%s/none", where.name);
    for (char const* path :
         {static_cast<char const*>(nullptr), "",
          static_cast<char const*>(beyond), static_cast<char const*>(missing),
          static_cast<char const*>(closed.path)})
      expect(bell::ring_path(sender.fd, path) == bell::delivery::failed);
    expect(bell::ring_path(-1, live.path) == bell::delivery::failed);
    expect(bell::ring_path(sender.fd, live.path) == bell::delivery::sent);
    expect(live.unread() == 1 && longest.unread() == 0);
  };

  "a blocking sender never waits for a reader"_test = [] {
    // The parent owns the name, so a child that hangs leaves nothing behind.
    folder where;
    named_reader hung(where, "hung");
    auto child = spawn();
    if (!child) {
      if (std::signal(SIGALRM, SIG_DFL) == SIG_ERR) _exit(1);
      ::alarm(3);
      if (!fill_reader(hung.path)) _exit(2);
      datagram sender;
      int const flags = ::fcntl(sender.fd, F_GETFL);
      if (::fcntl(sender.fd, F_SETFL, flags & ~O_NONBLOCK)) _exit(3);
      auto const got = bell::ring_path(sender.fd, hung.path);
#ifdef __APPLE__
      bool const ok = got == bell::delivery::failed;
#else
      bool const ok = got == bell::delivery::full;
#endif
      _exit(ok ? 0 : 4);
    }
    int status{};
    expect(::waitpid(child, &status, 0) == child && WIFEXITED(status) &&
           !WEXITSTATUS(status));
  };
};
}  // namespace
