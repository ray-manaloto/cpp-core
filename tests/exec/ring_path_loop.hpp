#pragma once

// The native engine refuses these sockets.
#ifndef CPP_CORE_TEST_NATIVE
#include <netinet/in.h>

// A loop that listens on a datagram socket with a path. These cases use the
// readers and senders of ring_path.hpp.
namespace {

// The loop owns a socket that it accepted.
bool install(loop& reactor, datagram& socket) {
  if (reactor.replace_bell(socket.fd) != error::none) return false;
  socket.fd = -1;
  return true;
}

// Connect a sender to a reader, as a program with one target can do.
bool connect_to(datagram const& sender, char const* path) {
  sockaddr_un to{};
  to.sun_family = AF_UNIX;
  std::memcpy(to.sun_path, path, sizeof(to.sun_path));
  return !::connect(sender.fd, reinterpret_cast<sockaddr const*>(&to),
                    sizeof(to));
}

bool rings(char const* path) {
  datagram sender;
  return bell::ring_path(sender.fd, path) == bell::delivery::sent;
}

// Look without taking the ring.
bool has_ring(int fd) {
  char byte;
  return ::recv(fd, &byte, 1, MSG_PEEK | MSG_DONTWAIT) >= 0;
}

// Put more rings into a named socket than a loop takes in one turn.
auto fill(named_reader const& socket) -> unsigned {
  int const room = 1 << 17;
#ifdef __linux__
  // A new network namespace, such as a container's, lets only eleven messages
  // wait in a socket. That limit does not apply to messages from itself.
  expect(!::setsockopt(socket.fd, SOL_SOCKET, SO_SNDBUF, &room, sizeof(room)));
  unsigned count = 0;
  while (bell::ring_path(socket.fd, socket.path) == bell::delivery::sent)
    ++count;
  return count;
#else
  // macOS counts bytes and holds fewer than 64 rings without this.
  expect(!::setsockopt(socket.fd, SOL_SOCKET, SO_RCVBUF, &room, sizeof(room)));
  return fill_reader(socket.path);
#endif
}

suite named_bells = [] {
  "another program wakes the loop by path"_test = [] {
    folder where;
    named_reader socket(where, "bell");
    pair start;
    auto child = spawn();
    if (!child) {
      char byte;
      if (::read(start.fd[0], &byte, 1) != 1) _exit(1);
      _exit(rings(socket.path) ? 0 : 2);
    }
    page p;
    loop reactor({.followers = 1, .timers = 1});
    auto const f = reactor.follow(&p, p.flag).key;
    expect(install(reactor, socket) && reactor.writer() == -1);
    result out;
    auto op = ex::connect(waiting(reactor, f), receiver{out});
    ex::start(op);
    expect(reactor.poll() == error::none && !out.calls);
    start.send();
    pending guard(reactor.after(5000));
    expect(reactor.run_one() == error::none && out.calls == 1 &&
           out.value == error::none);
    int status{};
    expect(::waitpid(child, &status, 0) == child && WIFEXITED(status) &&
           !WEXITSTATUS(status));
    reactor.close();
  };

  "a second named socket replaces the first during a wait"_test = [] {
    folder where;
    named_reader first(where, "first"), second(where, "second");
    datagram early;
    expect(connect_to(early, first.path));
    page p;
    loop reactor({.followers = 1});
    auto const f = reactor.follow(&p, p.flag).key;
    expect(install(reactor, first));
    result out;
    auto one = ex::connect(waiting(reactor, f), receiver{out});
    ex::start(one);
    expect(bell::ring(early.fd) == bell::delivery::sent);
    expect(install(reactor, second) && out.calls == 1 &&
           out.value == error::none);
    expect(bell::ring(early.fd) == bell::delivery::failed);
    auto two = ex::connect(waiting(reactor, f, 2), receiver{out});
    ex::start(two);
    expect(reactor.poll() == error::none && out.calls == 1);
    expect(rings(second.path) && reactor.poll() == error::none &&
           out.calls == 2 && out.value == error::none);
    // A stream after it is lost with its peer again.
    pair stream;
    expect(reactor.replace_bell(stream.fd[0]) == error::none);
    ::close(stream.fd[1]);
    stream.fd[0] = stream.fd[1] = -1;
    auto three = ex::connect(waiting(reactor, f, 3), receiver{out});
    ex::start(three);
    expect(reactor.poll() == error::none && out.calls == 3 &&
           out.value == error::bad_handle);
    reactor.close();
  };

  "only a local datagram socket with a path and no peer can be a bell"_test =
      [] {
        folder where;
        named_reader peer(where, "peer"), paired(where, "paired");
        expect(connect_to(paired, peer.path));
        datagram unbound;
        int pairs[2];
        expect(!::socketpair(AF_UNIX, SOCK_DGRAM, 0, pairs));
        int const inet = ::socket(AF_INET, SOCK_DGRAM, 0);
        sockaddr_in any{};
        any.sin_family = AF_INET;
        any.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        expect(!::bind(inet, reinterpret_cast<sockaddr const*>(&any),
                       sizeof(any)));
        page p;
        loop reactor({.followers = 1});
        auto const f = reactor.follow(&p, p.flag).key;
        auto const writer = reactor.writer();
        result out;
        auto op = ex::connect(waiting(reactor, f), receiver{out});
        ex::start(op);
        auto const refused = [&](int fd) {
          return reactor.replace_bell(fd) == error::bad_handle &&
                 ::fcntl(fd, F_GETFD) >= 0 && reactor.writer() == writer &&
                 !out.calls;
        };
        expect(refused(unbound.fd));
        expect(refused(paired.fd));
        expect(refused(pairs[0]));
        expect(refused(inet));
#ifdef __linux__
        // A name without a file starts with a zero byte.
        datagram nameless;
        sockaddr_un hidden{};
        hidden.sun_family = AF_UNIX;
        expect(!::bind(nameless.fd, reinterpret_cast<sockaddr const*>(&hidden),
                       sizeof(sa_family_t)));
        expect(refused(nameless.fd));
#endif
        expect(bell::ring(writer) == bell::delivery::sent &&
               reactor.poll() == error::none && out.calls == 1 &&
               out.value == error::none);
        reactor.close();
        for (int const fd : {pairs[0], pairs[1], inet}) ::close(fd);
      };

  "a loop takes the rings of a full named bell in turns of 64"_test = [] {
    folder where;
    named_reader socket(where, "bell");
    auto const count = fill(socket);
    expect(count > 64u) << count;
    int const same = ::dup(socket.fd);
    page p;
    loop reactor({.followers = 1, .timers = 1});
    auto const f = reactor.follow(&p, p.flag).key;
    // Without another ring only this timer could end a wait.
    pending guard(reactor.after(5000));
    heap_requests = 0;
    count_allocations = true;
    bool ok = install(reactor, socket);
    unsigned turns = 0;
    while (ok && has_ring(same)) {
      result out;
      auto op = ex::connect(waiting(reactor, f, ++turns), receiver{out});
      ex::start(op);
      ok = reactor.run_one() == error::none && out.calls == 1 &&
           out.value == error::none;
      if (!ok) (void)reactor.cancel(f);
    }
    count_allocations = false;
    expect(ok) << turns;
    expect(turns == (count + 63) / 64) << turns << count;
    expect(heap_requests == 0u);
    reactor.close();
    ::close(same);
  };

  "an empty message is a ring and the end of a sender is not"_test = [] {
    folder where;
    named_reader socket(where, "bell");
    page p;
    loop reactor({.followers = 1});
    auto const f = reactor.follow(&p, p.flag).key;
    expect(install(reactor, socket));
    result out;
    {
      datagram sender;
      expect(connect_to(sender, socket.path));
      auto op = ex::connect(waiting(reactor, f), receiver{out});
      ex::start(op);
      expect(::send(sender.fd, "", 0, 0) == 0);
      expect(reactor.poll() == error::none && out.calls == 1 &&
             out.value == error::none);
    }
    auto op = ex::connect(waiting(reactor, f, 2), receiver{out});
    ex::start(op);
    expect(reactor.poll() == error::none && out.calls == 1);
    expect(rings(socket.path) && reactor.poll() == error::none &&
           out.calls == 2 && out.value == error::none);
    reactor.close();
  };

  "handles that arrive at a named bell do not stay open"_test = [] {
    folder where;
    named_reader socket(where, "bell");
    datagram sender;
    expect(connect_to(sender, socket.path));
    page p;
    loop reactor({.followers = 1});
    auto const f = reactor.follow(&p, p.flag).key;
    expect(install(reactor, socket));
    auto const before = open_handles();
    result out;
    auto op = ex::connect(waiting(reactor, f), receiver{out});
    ex::start(op);
    expect(ring_with(sender.fd, sender.fd, 3) == 1 &&
           ring_with(sender.fd, sender.fd, 2, 0) == 0);
    expect(reactor.poll() == error::none && out.calls == 1 &&
           out.value == error::none);
    expect(open_handles() == before);
    reactor.close();
  };

#ifdef __linux__
  // On macOS shutdown() has no effect on a datagram socket without a peer.
  "a named bell that was shut down is lost and does not spin"_test = [] {
    folder where;
    named_reader socket(where, "bell"), next(where, "next");
    int const same = ::dup(socket.fd);
    page p;
    loop reactor({.followers = 1, .timers = 2});
    auto const f = reactor.follow(&p, p.flag).key;
    expect(install(reactor, socket) && rings(socket.path));
    expect(!::shutdown(same, SHUT_RD));
    // One limit for each of the two waits, in case the loop does spin.
    pending guard(reactor.after(5000)), other(reactor.after(5000));
    result out;
    auto one = ex::connect(waiting(reactor, f), receiver{out});
    ex::start(one);
    expect(reactor.run_one() == error::none && out.calls == 1 &&
           out.value == error::none);
    auto two = ex::connect(waiting(reactor, f, 2), receiver{out});
    ex::start(two);
    expect(reactor.run_one() == error::none && out.calls == 2 &&
           out.value == error::bad_handle);
    expect(install(reactor, next));
    auto three = ex::connect(waiting(reactor, f, 3), receiver{out});
    ex::start(three);
    expect(rings(next.path) && reactor.poll() == error::none &&
           out.calls == 3 && out.value == error::none);
    reactor.close();
    ::close(same);
  };
#endif

  "a blocking named bell never stops the loop"_test = [] {
    // The parent owns the name, so a child that hangs leaves nothing behind.
    folder where;
    named_reader socket(where, "bell");
    auto child = spawn();
    if (!child) {
      if (std::signal(SIGALRM, SIG_DFL) == SIG_ERR) _exit(1);
      ::alarm(5);
      int const flags = ::fcntl(socket.fd, F_GETFL);
      if (::fcntl(socket.fd, F_SETFL, flags & ~O_NONBLOCK)) _exit(2);
      page p;
      loop reactor({.followers = 1});
      auto const f = reactor.follow(&p, p.flag).key;
      if (!install(reactor, socket)) _exit(3);
      result out;
      auto op = ex::connect(waiting(reactor, f), receiver{out});
      ex::start(op);
      if (reactor.poll() != error::none || out.calls) _exit(4);
      if (!rings(socket.path) || reactor.poll() != error::none) _exit(5);
      if (out.calls != 1 || out.value != error::none) _exit(6);
      if (reactor.poll() != error::none) _exit(7);
      _exit(0);
    }
    int status{};
    expect(::waitpid(child, &status, 0) == child && WIFEXITED(status) &&
           !WEXITSTATUS(status))
        << status;
  };
};
}  // namespace
#endif
