#pragma once

#include <algorithm>
#include <atomic>
#include <vector>

// These cases use the loop suite's receivers, fault injection and allocation
// monitor.
namespace {
struct page {
  std::uint64_t flag{};
  bool has_news{};
};

bool ready_page(void* raw) noexcept {
  return static_cast<page*>(raw)->has_news;
}

auto waiting(loop& reactor, loop::follower f, unsigned long long stamp = 1) {
  return io::sender{reactor.wait(f, stamp, ready_page)};
}

struct workload {
  std::thread::id ran;
  std::atomic<bool> release{};
  static error run(void* raw) noexcept {
    auto& self = *static_cast<workload*>(raw);
    self.ran = std::this_thread::get_id();
    self.release.wait(false);
    return error::none;
  }
  void unblock() noexcept {
    release.store(true);
    release.notify_one();
  }
};

// Ring with several copies of one handle in the message.
auto ring_with(int writer, int handle, unsigned handles, std::size_t bytes = 1)
    -> ssize_t {
  std::vector<int> const list(handles + 1, handle);
  std::vector<cmsghdr> room(
      CMSG_SPACE(handles * sizeof(int)) / sizeof(cmsghdr) + 1);
  char byte = 'w';
  iovec data{&byte, bytes};
  msghdr message{};
  message.msg_iov = &data;
  message.msg_iovlen = 1;
  message.msg_control = room.data();
  message.msg_controllen = CMSG_SPACE(handles * sizeof(int));
  auto* head = CMSG_FIRSTHDR(&message);
  head->cmsg_level = SOL_SOCKET;
  head->cmsg_type = SCM_RIGHTS;
  head->cmsg_len = CMSG_LEN(handles * sizeof(int));
  std::memcpy(CMSG_DATA(head), list.data(), handles * sizeof(int));
  return ::sendmsg(writer, &message, 0);
}

// New handles get the lowest free numbers, so none is above this range.
auto open_handles() -> int {
  int count = 0;
  for (int fd = 0; fd < 2048; ++fd) count += ::fcntl(fd, F_GETFD) >= 0;
  return count;
}

// Send handles to a loop in a process that has two places left for them.
// Lowering the limit and filling the list give different errors on macOS.
// Runs in a child and ends it, so that no armed operation dies before its loop.
[[noreturn]] void crowded_bell(bool lower_limit) {
  page p;
  loop reactor({.followers = 1});
  auto const f = reactor.follow(&p, p.flag).key;
  rlimit limit{};
  if (::getrlimit(RLIMIT_NOFILE, &limit)) ::_exit(2);
  // At least 64 of the numbers below this limit are free, or all that the
  // system allows.
  limit.rlim_cur =
      std::min(static_cast<rlim_t>(open_handles()) + 64, limit.rlim_max);
  if (::setrlimit(RLIMIT_NOFILE, &limit)) ::_exit(3);
  std::vector<int> spare;
  for (int fd; (fd = ::open("/dev/null", O_RDONLY | O_CLOEXEC)) >= 0;)
    spare.push_back(fd);
  if (errno != EMFILE || spare.size() <= 42) ::_exit(4);
  for (int i = lower_limit ? 42 : 2; i; --i) {
    ::close(spare.back());
    limit.rlim_cur = static_cast<rlim_t>(spare.back()) + 2;
    spare.pop_back();
  }
  if (lower_limit && ::setrlimit(RLIMIT_NOFILE, &limit)) ::_exit(5);
  auto const before = open_handles();
  result out;
  auto first = ex::connect(waiting(reactor, f), receiver{out});
  ex::start(first);
  if (ring_with(reactor.writer(), spare.front(), 5) != 1) ::_exit(6);
  if (reactor.poll() != error::none || out.calls != 1) ::_exit(7);
  if (out.value != error::none) ::_exit(8);
  if (open_handles() != before) ::_exit(9);
  auto second = ex::connect(waiting(reactor, f, 2), receiver{out});
  ex::start(second);
  for (int i = 0; i < 3; ++i)
    if (ring_with(reactor.writer(), spare.front(), 5, 0) != 0) ::_exit(10);
  if (::write(reactor.writer(), "x", 1) != 1) ::_exit(11);
  for (int i = 0; i < 4 && out.calls == 1; ++i)
    if (reactor.poll() != error::none) ::_exit(12);
  if (out.calls != 2 || out.value != error::none) ::_exit(13);
  if (open_handles() != before) ::_exit(14);
  reactor.close();
  ::_exit(0);
}

suite shared_tests = [] {
  "handles that arrive with a ring do not stay open"_test = [] {
    rlimit limit{};
    if (::getrlimit(RLIMIT_NOFILE, &limit)) std::abort();
    auto wide = limit;
    wide.rlim_cur =
        std::min(std::max<rlim_t>(limit.rlim_cur, 1024), limit.rlim_max);
    if (::setrlimit(RLIMIT_NOFILE, &wide)) std::abort();
    page p;
    loop reactor({.followers = 1});
    auto const f = reactor.follow(&p, p.flag).key;
    int const null = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
    auto const before = open_handles();
    result out;
    auto small = ex::connect(waiting(reactor, f), receiver{out});
    ex::start(small);
    bool sent = true;
    for (int i = 0; i < 10; ++i)
      sent &= ring_with(reactor.writer(), null, 1) == 1;
    expect(sent && reactor.poll() == error::none && out.calls == 1 &&
           out.value == error::none);
    expect(open_handles() == before) << open_handles() - before;

    auto large = ex::connect(waiting(reactor, f, 2), receiver{out});
    ex::start(large);
    unsigned most = 300;
    while (most && ring_with(reactor.writer(), null, most) != 1) --most;
    // Linux takes 253 handles in one message, macOS 254.
    expect(most >= 253u) << most;
    // Without places for the whole list, macOS would refuse it.
    expect(wide.rlim_cur >= static_cast<rlim_t>(before) + most)
        << wide.rlim_cur << before;
    expect(reactor.poll() == error::none && out.calls == 2 &&
           out.value == error::none);
    expect(open_handles() == before) << open_handles() - before;
    reactor.close();
    ::close(null);
    if (::setrlimit(RLIMIT_NOFILE, &limit)) std::abort();
  };

  "handles without a byte do not look like a lost peer"_test = [] {
    page p;
    loop reactor({.followers = 1});
    auto const f = reactor.follow(&p, p.flag).key;
    int const null = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
    auto const before = open_handles();
    result out;
    auto op = ex::connect(waiting(reactor, f), receiver{out});
    ex::start(op);
    // An empty list of handles counts too.
    for (unsigned count : {1u, 0u, 2u})
      expect(ring_with(reactor.writer(), null, count, 0) == 0) << count;
    expect(::write(reactor.writer(), "x", 1) == 1);
    for (int i = 0; i < 4 && !out.calls; ++i)
      expect(reactor.poll() == error::none);
    expect(out.calls == 1 && out.value == error::none);
    expect(open_handles() == before);
    reactor.close();
    ::close(null);
  };

  "a bell full of handles still wakes its follower"_test = [] {
    page p;
    loop reactor({.followers = 1});
    auto const f = reactor.follow(&p, p.flag).key;
    int const null = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
    auto const before = open_handles();
    result out;
    auto op = ex::connect(waiting(reactor, f), receiver{out});
    ex::start(op);
    for (int i = 0; i < 4096; ++i)
      if (ring_with(reactor.writer(), null, 1, 0) < 0) break;
    auto const sent = io::bell::ring(reactor.writer());
#ifdef __APPLE__
    expect(sent == io::bell::delivery::full);
#else
    // Linux sends no message without a byte.
    expect(sent == io::bell::delivery::sent);
#endif
    expect(reactor.poll() == error::none);
    expect(out.calls == 1 && out.value == error::none) << out.calls;
    for (int i = 0; i < 4096 && open_handles() != before; ++i)
      expect(reactor.poll() == error::none);
    expect(open_handles() == before);
    reactor.close();
    ::close(null);
  };

  "a ring arrives in a process without places for its handles"_test = [] {
    for (bool lower_limit : {true, false}) {
      auto child = spawn();
      if (!child) crowded_bell(lower_limit);
      int status{};
      expect(::waitpid(child, &status, 0) == child && WIFEXITED(status) &&
             !WEXITSTATUS(status))
          << lower_limit << WEXITSTATUS(status);
    }
  };

  "a cancellation in the initial sweep satisfies run_one"_test = [] {
    struct raw : io::completion {
      result out;
      bool stopped{};
      raw()
          : completion{[](completion* op, error e) noexcept {
                         static_cast<raw*>(op)->out.finish(e);
                       },
                       [](completion* op) noexcept {
                         return static_cast<raw*>(op)->stopped;
                       }} {}
    } request;
    page p;
    loop reactor({.followers = 1, .timers = 1});
    auto f = reactor.follow(&p, p.flag);
    reactor.wait(f.key, 1, ready_page).start(request);
    pending other(reactor.after(0));
    request.stopped = true;
    expect(reactor.run_one() == error::none && request.out.calls == 1 &&
           request.out.value == error::cancelled && !p.flag &&
           !other.out.calls);
    reactor.close();
    expect(other.ended(error::cancelled));
  };

  "the loop drains a queued batch before a receiver waits again"_test = [] {
    page p;
    loop reactor({.followers = 1});
    result first, second;
    heap_requests = 0;
    count_allocations = true;
    auto who = reactor.follow(&p, p.flag);
    auto next = ex::connect(waiting(reactor, who.key, 2), receiver{second});
    auto chain = waiting(reactor, who.key) |
                 ex::then([&]() noexcept { ex::start(next); });
    auto op = ex::connect(std::move(chain), receiver{first});
    ex::start(op);
    char bytes[4096]{};
    bool sent =
        ::write(reactor.writer(), bytes, sizeof(bytes)) == sizeof(bytes);
    bool drained = reactor.poll() == error::none && first.calls == 1 &&
                   !second.calls && p.flag == 2;
    bool again =
        ::write(reactor.writer(), "x", 1) == 1 && reactor.poll() == error::none;
    reactor.close();
    count_allocations = false;
    expect(sent && drained && again && second.calls == 1 &&
           second.value == error::none);
    expect(!heap_requests);
  };

  "an unconnected socket cannot retire the working bell"_test = [] {
    page p;
    loop reactor({.followers = 1});
    auto writer = reactor.writer();
    result out;
    auto op = ex::connect(waiting(reactor, reactor.follow(&p, p.flag).key),
                          receiver{out});
    ex::start(op);
    int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    auto e = reactor.replace_bell(fd);
    expect(fd >= 0 && e == error::bad_handle && ::fcntl(fd, F_GETFD) >= 0 &&
           reactor.writer() == writer && !out.calls);
    if (e != error::none) ::close(fd);
    expect(::write(reactor.writer(), "x", 1) == 1 &&
           reactor.poll() == error::none && out.calls == 1 &&
           out.value == error::none);
    reactor.close();
  };

  "stale waits cannot overwrite a flag in use or clear a later lifetime"_test =
      [] {
        constexpr auto life = 1ULL << 40;
        page p{life};
        loop reactor({.followers = 1});
        auto f = reactor.follow(&p, p.flag).key;
        result out;
        auto reject = [&](unsigned long long stamp) {
          auto before = p.flag;
          result rejected;
          auto op = ex::connect(waiting(reactor, f, stamp), receiver{rejected});
          ex::start(op);
          bool failed = rejected.calls == 1 &&
                        rejected.value == error::bad_handle && p.flag == before;
          if (!rejected.calls) (void)reactor.cancel(f);
          return failed;
        };
        expect(reject(life) && reject(1));
        auto op = ex::connect(waiting(reactor, f, life | 2), receiver{out});
        ex::start(op);
        expect(reactor.cancel(f) == error::none && out.calls == 1 &&
               p.flag == life);
        expect(reject(life | 2) && reject(life | 1));
        p.flag = life | 8;
        expect(reject(life | 3));
        p.flag = life;
        auto later = ex::connect(waiting(reactor, f, life | 3), receiver{out});
        ex::start(later);
        std::atomic_ref(p.flag).store(2 * life + 1);
        expect(reactor.end(f) == error::none && p.flag == 2 * life + 1 &&
               out.calls == 2);
        auto next = reactor.follow(&p, p.flag);
        expect(next.result == error::none &&
               reactor.cancel(f) == error::bad_handle);
        reactor.close();
        expect(p.flag == 2 * life + 1);
      };

  "a close inside a bell handler drains later followers and the helper"_test =
      [] {
        page a, b;
        workload job;
        loop reactor({.followers = 2});
        auto one = reactor.follow(&a, a.flag);
        auto two = reactor.follow(&b, b.flag);
        result first, second, helper;
        bool drained{};
        auto chain = waiting(reactor, one.key) | ex::then([&]() noexcept {
                       job.unblock();
                       reactor.close();
                       drained = second.calls == 1 &&
                                 second.value == error::cancelled && !b.flag &&
                                 helper.calls == 1 &&
                                 helper.value == error::cancelled;
                     });
        auto ac = ex::connect(std::move(chain), receiver{first});
        auto bc = ex::connect(waiting(reactor, two.key), receiver{second});
        auto hc = ex::connect(io::sender{reactor.submit(workload::run, &job)},
                              receiver{helper});
        ex::start(ac);
        ex::start(bc);
        ex::start(hc);
        expect(::write(reactor.writer(), "x", 1) == 1 &&
               reactor.poll() == error::none);
        job.unblock();
        reactor.close();
        expect(first.calls == 1 && drained && !a.flag && second.calls == 1 &&
               helper.calls == 1 && job.ran != std::thread::id{} &&
               reactor.writer() < 0);
      };

  "a helper stop cannot release its running context or reuse the slot early"_test =
      [] {
        workload job;
        loop reactor({});
        result first, duplicate;
        ex::inplace_stop_source stop;
        auto work = io::sender{reactor.submit(workload::run, &job)};
        auto op = ex::connect(work, receiver{first, stop.get_token()});
        auto other = ex::connect(work, receiver{duplicate});
        ex::start(op);
        std::thread([&] { stop.request_stop(); }).join();
        expect(reactor.poll() == error::none && !first.calls);
        ex::start(other);
        expect(duplicate.calls == 1 && duplicate.value == error::still_ending);
        job.unblock();
        expect(reactor.run_one() == error::none && first.calls == 1 &&
               first.value == error::cancelled &&
               first.thread == std::this_thread::get_id());
        reactor.close();
        expect(first.calls == 1 && duplicate.calls == 1);
      };

#ifdef CPP_CORE_WRAP_CALLS
  "a failed bell or helper launch releases the reserved descriptors"_test = [] {
    auto available = [] {
      int fd = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
      if (fd >= 0) ::close(fd);
      return fd;
    };
    int before = available();
    fail_pair_number = 2;
    loop no_bell({.followers = 1});
    fail_pair_number = 0;
    expect(no_bell.status() == error::no_room && no_bell.writer() < 0);
    refuse_worker = true;
    loop no_worker({});
    refuse_worker = false;
    expect(no_worker.status() == error::no_room);
    expect(before >= 0 && available() == before);
  };
#endif

  "a nested replacement marks only the waits armed at replacement"_test = [] {
    page a, b;
    pair next;
    loop reactor({.followers = 2});
    auto first = reactor.follow(&a, a.flag);
    auto second = reactor.follow(&b, b.flag);
    result earlier, later;
    auto late = ex::connect(waiting(reactor, second.key), receiver{later});
    auto chain = waiting(reactor, first.key) | ex::then([&]() noexcept {
                   if (reactor.replace_bell(next.fd[0]) == error::none)
                     next.fd[0] = -1;
                   ex::start(late);
                 });
    auto early = ex::connect(std::move(chain), receiver{earlier});
    ex::start(early);
    expect(::write(reactor.writer(), "r", 1) == 1 &&
           reactor.poll() == error::none);
    expect(earlier.calls == 1 && !later.calls && next.fd[0] < 0);
    next.send();
    expect(reactor.poll() == error::none && later.calls == 1);
    reactor.close();
  };

  "a replaced wait ignores a late stop and a foreign loop"_test = [] {
    page p;
    pair next;
    loop reactor({.followers = 1}), other({.followers = 1});
    auto f = reactor.follow(&p, p.flag).key;
    ex::inplace_stop_source retired, current;
    result old, active, wrong;
    auto stray = ex::connect(waiting(other, f), receiver{wrong});
    ex::start(stray);
    expect(wrong.calls == 1 && wrong.value == error::bad_handle && !p.flag);
    auto left =
        ex::connect(waiting(reactor, f), receiver{old, retired.get_token()});
    auto right = ex::connect(waiting(reactor, f, 2),
                             receiver{active, current.get_token()});
    ex::start(left);
    expect(reactor.replace_bell(next.fd[0]) == error::none);
    next.fd[0] = -1;
    ex::start(right);
    retired.request_stop();
    expect(reactor.poll() == error::none && old.calls == 1 && !active.calls &&
           p.flag == 2u);
    std::thread([&] { current.request_stop(); }).join();
    expect(reactor.run_one() == error::none && active.calls == 1 &&
           active.value == error::cancelled &&
           active.thread == std::this_thread::get_id());
    reactor.close();
    expect(!p.flag && old.calls == 1 && active.calls == 1);
  };

  "a closed peer reports an error until a fresh bell is installed"_test = [] {
    page p;
    loop reactor({.followers = 1});
    auto f = reactor.follow(&p, p.flag).key;
    {
      pair retired;
      expect(reactor.replace_bell(retired.fd[0]) == error::none);
      retired.fd[0] = -1;
    }
    result out;
    auto one = ex::connect(waiting(reactor, f), receiver{out});
    ex::start(one);
    expect(reactor.poll() == error::none && out.calls == 1 &&
           out.value == error::bad_handle);
    auto two = ex::connect(waiting(reactor, f, 2), receiver{out});
    ex::start(two);
    expect(out.calls == 2 && out.value == error::bad_handle && !p.flag);
    pair next;
    expect(reactor.replace_bell(next.fd[0]) == error::none);
    next.fd[0] = -1;
    auto three = ex::connect(waiting(reactor, f, 3), receiver{out});
    ex::start(three);
    next.send();
    expect(reactor.poll() == error::none && out.calls == 3 &&
           out.value == error::none);
    reactor.close();
  };

  "a helper completion can submit and dispatch the next job without allocating"_test =
      [] {
        loop reactor({});
        result first, second;
        unsigned helper_requests{};
        auto run = [](void* raw) noexcept {
          if (raw) {
            count_allocations = false;
            *static_cast<unsigned*>(raw) = heap_requests;
            return error::no_room;
          }
          heap_requests = 0;
          count_allocations = true;
          return error::none;
        };
        auto next =
            ex::connect(io::sender{reactor.submit(run, &helper_requests)},
                        receiver{second});
        bool nested{};
        auto chain =
            io::sender{reactor.submit(run, nullptr)} | ex::then([&]() noexcept {
              ex::start(next);
              nested = reactor.run_one() == error::none && second.calls == 1;
            });
        auto op = ex::connect(std::move(chain), receiver{first});
        heap_requests = 0;
        count_allocations = true;
        ex::start(op);
        auto e = reactor.run_one();
        reactor.close();
        count_allocations = false;
        expect(e == error::none && first.calls == 1 && nested &&
               second.value == error::no_room);
        expect(heap_requests == 0u && helper_requests == 0u);
      };

  "a bell cannot take ownership of a borrowed handle or its own writer"_test =
      [] {
        pair p;
        loop reactor({.handles = 1, .followers = 1});
        auto writer = reactor.writer();
        auto registered = reactor.add(p.fd[0]);
        expect(registered.result == error::none);
        expect(reactor.replace_bell(p.fd[0]) == error::already_waiting);
        expect(reactor.remove(registered.key) == error::none);
        expect(reactor.add(writer).result == error::already_waiting);
        expect(reactor.replace_bell(writer) == error::already_waiting);
        expect(reactor.writer() == writer && ::fcntl(writer, F_GETFD) >= 0);
        expect(reactor.remove({&reactor, 4, 0}) == error::bad_handle);
        reactor.close();
        expect(::fcntl(p.fd[0], F_GETFD) >= 0);
      };

  "replacing a bell twice while the old callback is pending keeps the last one"_test =
      [] {
        pair before, after;
        loop reactor({.followers = 1});
        page p;
        auto who = reactor.follow(&p, p.flag);
        result out;
        auto op1 = ex::connect(waiting(reactor, who.key), receiver{out});
        auto op2 = ex::connect(waiting(reactor, who.key, 2), receiver{out});
        auto op3 = ex::connect(waiting(reactor, who.key, 3), receiver{out});
        ex::start(op1);
        expect(::write(reactor.writer(), "x", 1) == 1);
        auto install = [&](pair& next) noexcept {
          if (reactor.replace_bell(next.fd[0]) != error::none) return false;
          next.fd[0] = -1;
          return true;
        };
        heap_requests = 0;
        count_allocations = true;
        bool first = install(before) && out.calls == 1 && !p.flag;
        ex::start(op2);
        bool second = install(after) && out.calls == 2 && !p.flag;
        ex::start(op3);
        bool idle =
            reactor.poll() == error::none && out.calls == 2 && p.flag == 3;
        after.send();
        bool delivered =
            reactor.poll() == error::none && out.calls == 3 && !p.flag;
        count_allocations = false;
        expect(first && second && idle && delivered);
        expect(heap_requests == 0u);
        reactor.close();
      };

  "one bell marks current waits only, and a handler can end a later follower"_test =
      [] {
        loop reactor({.followers = 2});
        page a, b, c;
        auto one = reactor.follow(&a, a.flag);
        auto two = reactor.follow(&b, b.flag);
        expect(one.result == error::none && two.result == error::none);
        expect(reactor.follow(&a, c.flag).result == error::already_waiting);
        expect(reactor.follow(&c, b.flag).result == error::already_waiting);
        expect(reactor.follow(&c, c.flag).result == error::no_room);
        result first, second, later, duplicate;
        auto again = ex::connect(waiting(reactor, one.key, 2), receiver{later});
        bool cancelled = false;
        auto chain = waiting(reactor, one.key) | ex::then([&]() noexcept {
                       cancelled = reactor.end(two.key) == error::none &&
                                   second.calls == 1 &&
                                   second.value == error::cancelled;
                       ex::start(again);
                     });
        auto op1 = ex::connect(std::move(chain), receiver{first});
        auto op2 = ex::connect(waiting(reactor, two.key), receiver{second});
        auto dup = ex::connect(waiting(reactor, two.key), receiver{duplicate});
        ex::start(op1);
        ex::start(op2);
        ex::start(dup);
        expect(duplicate.value == error::already_waiting &&
               duplicate.calls == 1);
        expect(a.flag == 1u && b.flag == 1u);
        heap_requests = 0;
        count_allocations = true;
        bool ok = ::write(reactor.writer(), "r", 1) == 1 &&
                  reactor.poll() == error::none;
        count_allocations = false;
        expect(ok && heap_requests == 0u);
        expect(cancelled && first.calls == 1 && second.calls == 1 &&
               !later.calls && a.flag == 2u && !b.flag);
        expect(reactor.poll() == error::none && !later.calls);
        expect(::write(reactor.writer(), "r", 1) == 1 &&
               reactor.poll() == error::none);
        expect(later.calls == 1 && second.calls == 1 && !a.flag);
        expect(reactor.cancel(two.key) == error::bad_handle);
        expect(reactor.end(one.key) == error::none);
      };

  "arming never consumes another wait's ring, and replacement wakes both once"_test =
      [] {
        page a, b;
        loop reactor({.followers = 2});
        auto one = reactor.follow(&a, a.flag);
        auto two = reactor.follow(&b, b.flag);
        result out1, out2;
        auto op1 = ex::connect(waiting(reactor, one.key), receiver{out1});
        auto op2 = ex::connect(waiting(reactor, two.key), receiver{out2});
        ex::start(op1);
        expect(::write(reactor.writer(), "x", 1) == 1);
        ex::start(op2);
        expect(reactor.poll() == error::none && out1.calls == 1 &&
               out2.calls == 1);
        auto next1 = ex::connect(waiting(reactor, one.key, 2), receiver{out1});
        auto next2 = ex::connect(waiting(reactor, two.key, 2), receiver{out2});
        ex::start(next1);
        ex::start(next2);
        pair replacement;
        expect(reactor.replace_bell(-1) == error::bad_handle &&
               reactor.writer() >= 0);
        expect(reactor.replace_bell(replacement.fd[0]) == error::none);
        replacement.fd[0] = -1;
        expect(out1.calls == 2 && out2.calls == 2);
        expect(reactor.poll() == error::none && out1.calls == 2 &&
               out2.calls == 2);
        auto third = ex::connect(waiting(reactor, two.key, 3), receiver{out2});
        ex::start(third);
        replacement.send();
        expect(reactor.poll() == error::none && out1.calls == 2 &&
               out2.calls == 3);
        reactor.close();
      };

  "a change between checking and registration is visible without another ring"_test =
      [] {
        page p;
        loop reactor({.followers = 1});
        auto one = reactor.follow(&p, p.flag);
        result out;
        bool seen = p.has_news;
        p.has_news = true;
        auto first = ex::connect(waiting(reactor, one.key), receiver{out});
        ex::start(first);
        expect(!seen && !p.flag && out.calls == 1);
        p.has_news = false;
        auto next = ex::connect(waiting(reactor, one.key, 2), receiver{out});
        ex::start(next);
        expect(reactor.cancel(one.key) == error::none && !p.flag &&
               out.calls == 2 && out.value == error::cancelled);
        expect(reactor.end(one.key) == error::none);
      };

  "cancelling a later follower and immediately replacing its wait skips this ring"_test =
      [] {
        page a, b;
        loop reactor({.followers = 2});
        auto first = reactor.follow(&a, a.flag);
        auto second = reactor.follow(&b, b.flag);
        result delivered, cancelled, rearmed;
        auto replacement =
            ex::connect(waiting(reactor, second.key, 2), receiver{rearmed});
        bool ended = false;
        auto start = waiting(reactor, first.key) | ex::then([&]() noexcept {
                       ended = reactor.cancel(second.key) == error::none &&
                               cancelled.calls == 1 &&
                               cancelled.value == error::cancelled;
                       ex::start(replacement);
                     });
        auto left = ex::connect(std::move(start), receiver{delivered});
        auto right =
            ex::connect(waiting(reactor, second.key), receiver{cancelled});
        ex::start(left);
        ex::start(right);
        expect(::write(reactor.writer(), "x", 1) == 1 &&
               reactor.poll() == error::none);
        expect(ended && delivered.calls == 1 && !rearmed.calls && b.flag == 2u);
        expect(::write(reactor.writer(), "x", 1) == 1 &&
               reactor.poll() == error::none);
        expect(rearmed.calls == 1 && cancelled.calls == 1 && !b.flag);
        reactor.close();
      };

  "one helper runs work and the loop alone calls the receiver"_test = [] {
    loop reactor({});
    workload job;
    result out, extra;
    auto work = io::sender{reactor.submit(workload::run, &job)};
    auto first = ex::connect(work, receiver{out});
    auto second = ex::connect(work, receiver{extra});
    ex::start(first);
    ex::start(second);
    expect(extra.value == error::already_waiting && !out.calls);
    job.unblock();
    expect(reactor.run_one() == error::none);
    expect(out.thread == std::this_thread::get_id() && out.thread != job.ran &&
           out.calls == 1 && out.value == error::none);
    workload cancelled;
    ex::inplace_stop_source stop;
    auto last =
        ex::connect(io::sender{reactor.submit(workload::run, &cancelled)},
                    receiver{out, stop.get_token()});
    ex::start(last);
    stop.request_stop();
    cancelled.unblock();
    reactor.close();
    expect(out.calls == 2 && out.value == error::cancelled &&
           out.thread == std::this_thread::get_id());
  };

  "one ring wakes both followers and preserves each page lifetime"_test = [] {
    constexpr auto life = 7ULL << 40;
    page a{life}, b;
    loop reactor({.followers = 2});
    auto one = reactor.follow(&a, a.flag);
    auto two = reactor.follow(&b, b.flag);
    expect(one.result == error::none && two.result == error::none);
    result first, second;
    auto left =
        ex::connect(waiting(reactor, one.key, life | 1), receiver{first});
    auto right = ex::connect(waiting(reactor, two.key), receiver{second});
    ex::start(left);
    expect(::write(reactor.writer(), "r", 1) == 1);
    ex::start(right);
    expect(a.flag == (life | 1) && b.flag == 1u);
    expect(reactor.poll() == error::none);
    expect(first.calls == 1 && first.value == error::none && a.flag == life);
    expect(second.calls == 1 && second.value == error::none && !b.flag);
    expect(reactor.poll() == error::none && first.calls == 1 &&
           second.calls == 1);
    reactor.close();
  };

  "a cancellation receiver can find a completed job after the interrupt is drained"_test =
      [] {
        struct nested : io::completion {
          loop& reactor;
          result helper;
          std::optional<pending> guard;
          bool checked{}, seen{};
          explicit nested(loop& owner)
              : completion{[](completion* op, error e) noexcept {
                             auto& self = *static_cast<nested*>(op);
                             // Bound the failure if the only wake was already
                             // consumed.
                             if (!self.helper.calls) {
                               self.guard.emplace(
                                   self.reactor.safety_after(hang_limit));
                               if (self.reactor.run_one() != error::none ||
                                   self.guard->out.calls)
                                 return;
                             }
                             self.seen = e == error::cancelled &&
                                         self.helper.calls == 1;
                           },
                           [](completion* op) noexcept {
                             // Stop between entering run_one and handling the
                             // helper wake.
                             auto& self = *static_cast<nested*>(op);
                             bool stopped = self.checked;
                             self.checked = true;
                             return stopped;
                           }},
                reactor(owner) {}
        };
        loop reactor({.followers = 1, .timers = 1});
        page p;
        nested request(reactor);
        reactor.wait(reactor.follow(&p, p.flag).key, 1, ready_page)
            .start(request);
        workload work;
        auto job = ex::connect(io::sender{reactor.submit(workload::run, &work)},
                               receiver{request.helper});
        ex::start(job);
        work.unblock();
        expect(reactor.run_one() == error::none && request.seen &&
               request.helper.calls == 1);
        reactor.close();
      };

  "nested run_one can dispatch a second follower from the same drained bell"_test =
      [] {
        loop reactor({.followers = 2, .timers = 1});
        page a, b;
        result first, second;
        auto left = reactor.follow(&a, a.flag);
        auto right = reactor.follow(&b, b.flag);
        std::optional<pending> guard;
        bool seen{};
        auto chain =
            waiting(reactor, left.key) | ex::then([&]() noexcept {
              guard.emplace(reactor.after(0));
              seen = reactor.run_one() == error::none && second.calls == 1;
            });
        auto one = ex::connect(std::move(chain), receiver{first});
        auto two = ex::connect(waiting(reactor, right.key), receiver{second});
        ex::start(one);
        ex::start(two);
        expect(::write(reactor.writer(), "x", 1) == 1 &&
               reactor.run_one() == error::none);
        reactor.close();
        expect(seen && first.calls == 1 && second.calls == 1 &&
               second.value == error::none);
      };
};
}  // namespace
