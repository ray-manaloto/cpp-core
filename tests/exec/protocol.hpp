#pragma once

#ifdef CPP_CORE_WRAP_CALLS
namespace {
thread_local unsigned interrupt_sends{}, send_calls{};
thread_local unsigned long long* rearm_during_send{};
thread_local unsigned long long replacement_stamp{};
thread_local bool drop_send{};
}  // namespace

extern "C" {
ssize_t __real_send(int, void const*, std::size_t, int);
ssize_t __wrap_send(int fd, void const* data, std::size_t size, int flags) {
  ++send_calls;
  if (interrupt_sends) {
    --interrupt_sends;
    errno = EINTR;
    return -1;
  }
  if (drop_send) {
    drop_send = false;
    return 1;
  }
  auto n = __real_send(fd, data, size, flags);
  if (n == 1 && rearm_during_send) {
    std::atomic_ref(*rearm_during_send).store(replacement_stamp);
    rearm_during_send = nullptr;
  }
  return n;
}
}
#endif

namespace {
namespace bell = io::bell;

struct table {
  unsigned long long newest{}, confirmed{};
  bell::target entries[2]{};

  static auto read(void* context, unsigned index) noexcept -> bell::target {
    return static_cast<table*>(context)->entries[index];
  }
  bool publish() noexcept {
    ++newest;
    if (!bell::notify_all(this, 2, read)) return false;
    confirmed = newest;
    return true;
  }
};

// A store buffer can hide the first store on either side until a fence.
// Model that permitted visibility while exercising the real check and list
// walk. Either side can go first in the order of the two full fences.
bool wakes(bool reader_first, bool reader_fence, bool writer_fence,
           bool second_look) {
  constexpr auto life = 1ULL << 40;
  loop reactor({.followers = 1});
  page p{life};
  auto subscription = reactor.follow(&p, p.flag);
  result got;
  auto op =
      ex::connect(waiting(reactor, subscription.key, life | 1), receiver{got});
  unsigned long long hidden = life;
  table writer;
  writer.entries[0] = {reader_fence ? &p.flag : &hidden, 1, reactor.writer()};
  if (reader_first) ex::start(op);
  bool sent = writer.publish();
  p.has_news = writer_fence && second_look && writer.newest != 0;
  if (!reader_first) ex::start(op);
  bool delivered = sent && reactor.poll() == error::none && got.calls == 1 &&
                   got.value == error::none;
  reactor.close();
  return delivered;
}

suite notification_protocol = [] {
#ifdef CPP_CORE_WRAP_CALLS
  "only interrupted sends retry and the retry budget is finite"_test = [] {
    pair wire;
    send_calls = 0;
    interrupt_sends = 2;
    expect(bell::ring(wire.fd[1], 1) == bell::delivery::failed &&
           send_calls == 2);
    send_calls = 0;
    interrupt_sends = 2;
    expect(bell::ring(wire.fd[1], 2) == bell::delivery::sent &&
           send_calls == 3);
    send_calls = 0;
    expect(bell::ring(-1) == bell::delivery::failed && send_calls == 1);
  };

  "a successful send acknowledges only the wait and lifetime it observed"_test =
      [] {
        pair wire;
        constexpr auto life = 1ULL << 40;
        unsigned long long flag = life | 1;
        table writer;
        writer.entries[0] = {&flag, 1, wire.fd[1]};
        rearm_during_send = &flag;
        replacement_stamp = life | 2;
        expect(writer.publish() && flag == replacement_stamp &&
               writer.confirmed == 1);
        rearm_during_send = &flag;
        replacement_stamp = (2 * life) | 2;
        expect(!writer.publish() && flag == replacement_stamp &&
               writer.confirmed == 1);
        rearm_during_send = nullptr;
      };

  "a dropped send reported as successful becomes an error only at the next deadline"_test =
      [] {
        tick = 0;
        constexpr auto life = 1ULL << 40;
        page p{life};
        loop reactor({.followers = 1, .clock_ms = now});
        table writer;
        writer.entries[0] = {&p.flag, 1, reactor.writer()};
        auto f = reactor.follow(&p, p.flag);
        result out;
        auto op = ex::connect(waiting(reactor, f.key, life | 1), receiver{out});
        ex::start(op);
        drop_send = true;
        expect(writer.publish() && !drop_send);
        bell::safety_check check;
        auto deadline = [&] {
          pending alarm(reactor.safety_after(5));
          tick += 5;
          return reactor.poll() == error::none && alarm.ended() && !out.calls;
        };
        expect(deadline() && check.look(0, writer.newest, writer.confirmed) ==
                                 bell::observation::pending);
        expect(deadline() && check.look(1, writer.newest, writer.confirmed) ==
                                 bell::observation::lost);
        reactor.close();
        expect(out.calls == 1 && out.value == error::cancelled);
      };
#endif

  "a fallback wake can cover a failed publication without changing another flag"_test =
      [] {
        constexpr auto life = 1ULL << 40;
        page p{life};
        loop reactor({.followers = 1});
        table writer;
        writer.entries[0] = {&p.flag, 1, -1};
        auto f = reactor.follow(&p, p.flag);
        result out;
        auto op = ex::connect(waiting(reactor, f.key, life | 1), receiver{out});
        ex::start(op);
        expect(!writer.publish() && !writer.confirmed && p.flag == (life | 1));
        bell::safety_check check;
        auto gateway = writer.newest;
        expect(bell::ring(reactor.writer()) == bell::delivery::sent &&
               p.flag == (life | 1));
        expect(check.look(0, writer.newest, gateway) ==
               bell::observation::pending);
        expect(reactor.poll() == error::none && out.calls == 1 &&
               out.value == error::none);
        check.heard();
        expect(check.look(1, writer.newest, gateway) ==
                   bell::observation::quiet &&
               p.flag == life);
        reactor.close();
      };

  "either order of the fences gives a wake or an immediate observation"_test =
      [] {
        expect(wakes(true, true, true, true) && wakes(false, true, true, true));
        expect(!wakes(false, true, true, false));
        expect(!wakes(true, false, true, true));
        expect(!wakes(false, true, false, true));
      };

  "a full socket is a queued wake even when the writer descriptor is blocking"_test =
      [] {
        pair wire;
        char data[512]{};
        for (unsigned i = 0; i < 4096; ++i)
          if (::send(wire.fd[1], data, sizeof(data), MSG_DONTWAIT) < 0) break;
        auto state = bell::delivery::sent;
        for (unsigned i = 0; i < 4096 && state == bell::delivery::sent; ++i)
          state = bell::ring(wire.fd[1]);
        expect(state == bell::delivery::full);
        constexpr auto life = 1ULL << 40;
        unsigned long long flag = life | 5;
        table writer;
        writer.entries[0] = {&flag, 1, wire.fd[1]};
        heap_requests = 0;
        count_allocations = true;
        bool ok = writer.publish();
        count_allocations = false;
        expect(ok && flag == life && writer.confirmed == 1 && !heap_requests);
        expect((::fcntl(wire.fd[1], F_GETFL) & O_NONBLOCK) == 0);
      };

  "a missing page, stale lifetime or failed ring leaves progress unconfirmed"_test =
      [] {
        pair wire;
        constexpr auto life = 2ULL << 40;
        unsigned long long flag = life | 5;
        table writer;
        writer.entries[0] = {nullptr, 2, wire.fd[1]};
        expect(!writer.publish());
        writer.entries[0] = {&flag, 1, wire.fd[1]};
        expect(!writer.publish() && flag == (life | 5));
        writer.entries[0] = {&flag, 2, -1};
        expect(!writer.publish() && flag == (life | 5) && !writer.confirmed);
        char byte;
        expect(::recv(wire.fd[0], &byte, 1, MSG_DONTWAIT) < 0 &&
               (errno == EAGAIN || errno == EWOULDBLOCK));
        writer.entries[0] = {&flag, 2, wire.fd[1]};
        expect(writer.publish() && writer.confirmed == 4 && flag == life);
        expect(::recv(wire.fd[0], &byte, 1, MSG_DONTWAIT) == 1);
        expect(writer.publish() && writer.confirmed == 5);
        expect(::recv(wire.fd[0], &byte, 1, MSG_DONTWAIT) < 0 &&
               (errno == EAGAIN || errno == EWOULDBLOCK));
      };

  "a safety check separates a late publisher from a missing wake on a second source"_test =
      [] {
        using bell::observation;
        bell::safety_check primary, secondary;
        table writer;
        auto newest = 20ULL;
        auto confirmed = 20ULL;
        expect(primary.look(0, writer.newest, writer.confirmed) ==
               observation::quiet);
        ++writer.newest;
        expect(primary.look(0, writer.newest, writer.confirmed) ==
               observation::late);
        expect(primary.look(0, writer.newest, writer.confirmed) ==
               observation::late);
        auto seen = newest++;
        confirmed = newest;
        expect(secondary.look(seen, newest, confirmed) == observation::pending);
        auto gateway = writer.newest;
        expect(primary.look(0, writer.newest, gateway) == observation::pending);
        primary.heard();
        expect(primary.look(1, writer.newest, gateway) == observation::quiet);
        expect(secondary.look(newest, newest, confirmed) == observation::lost);
        expect(secondary.look(newest, newest, confirmed) == observation::quiet);
      };

  "an ended reader leaves its flag set and the publisher can still wake its peers"_test =
      [] {
        auto child = spawn();
        if (!child) {
          if (std::signal(SIGPIPE, SIG_DFL) == SIG_ERR) _exit(1);
          pair dead, live;
          if (::close(dead.fd[0])) _exit(2);
          dead.fd[0] = -1;
          constexpr auto life = 3ULL << 40;
          unsigned long long a = life | 1, b = life | 2;
          table writer;
          writer.entries[0] = {&a, 3, dead.fd[1]};
          writer.entries[1] = {&b, 3, live.fd[1]};
          char byte;
          bool ok = !writer.publish() && !writer.confirmed && a == (life | 1) &&
                    b == life &&
                    ::recv(live.fd[0], &byte, 1, MSG_DONTWAIT) == 1;
          _exit(ok ? 0 : 3);
        }
        int status{};
        expect(::waitpid(child, &status, 0) == child && WIFEXITED(status) &&
               !WEXITSTATUS(status));
      };
};
}  // namespace
