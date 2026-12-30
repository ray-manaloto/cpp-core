#pragma once

#ifdef __linux__
// The owner unblocks its signal. Forward it to a private nonblocking
// counter, keeping both the handler and a forked child off the loop state.
struct signal_target {
  pid_t process{};
  int fd{-1};
};
static_assert(std::atomic<signal_target>::is_always_lock_free);
constinit std::atomic<signal_target> signal_targets[NSIG]{};

void notify_signal(int number) noexcept {
  auto saved = errno;
  auto target = signal_targets[number].load();
  if (target.process == ::getpid()) {
    eventfd_t one = 1;
    while (::write(target.fd, &one, sizeof(one)) < 0 && errno == EINTR) {
    }
  }
  errno = saved;
}
#elif defined(__APPLE__)
// kqueue delivers the notification. Ignoring SIGCHLD would also discard
// the exit status before the caller can wait for its child.
void notify_signal([[maybe_unused]] int number) noexcept {}
#endif

// Dispatch one kernel event at a time. User code can detach a handle, close
// it, and immediately register another one while its callback is running.
struct kernel {
  enum mask : unsigned { read = 1, write = 2 };
  struct event {
    unsigned index{};
    unsigned ready{};
  };
  owned_fd fd;
  owned_fd signal_source;
  dedicated_signal owned_signal;

  auto init() noexcept -> bool {
#ifdef __linux__
    fd.fd = ::epoll_create1(EPOLL_CLOEXEC);
#elif defined(__APPLE__)
    fd.fd = ::kqueue();
    if (fd.fd >= 0 && ::fcntl(fd.fd, F_SETFD, FD_CLOEXEC) < 0) return false;
#endif
    return fd.fd >= 0;
  }

  auto set(int object, unsigned index, unsigned before, unsigned after) noexcept
      -> bool {
    if (before == after) return true;
#ifdef __linux__
    epoll_event event{};
    event.data.u32 = index;
    if (after & read) event.events |= EPOLLIN;
    if (after & write) event.events |= EPOLLOUT;
    auto action =
        after == 0 ? EPOLL_CTL_DEL : (before ? EPOLL_CTL_MOD : EPOLL_CTL_ADD);
    int r;
    do {
      r = ::epoll_ctl(fd.fd, action, object, &event);
    } while (r < 0 && errno == EINTR);
    return r == 0;
#elif defined(__APPLE__)
    for (auto bit : {read, write}) {
      if (!((before ^ after) & bit)) continue;
      struct kevent change{};
      EV_SET(&change, object, bit == read ? EVFILT_READ : EVFILT_WRITE,
             after & bit ? EV_ADD : EV_DELETE, 0, 0,
             reinterpret_cast<void*>(static_cast<uintptr_t>(index)));
      int r;
      do {
        r = ::kevent(fd.fd, &change, 1, nullptr, 0, nullptr);
      } while (r < 0 && errno == EINTR);
      if (r < 0) return false;
    }
    return true;
#endif
  }

  auto next(event& e, int ms) noexcept -> int {
#ifdef __linux__
    epoll_event item{};
    int r = ::epoll_wait(fd.fd, &item, 1, ms);
    if (r > 0) {
      e.index = item.data.u32;
      if (item.events & (EPOLLIN | EPOLLHUP | EPOLLERR)) e.ready |= read;
      if (item.events & (EPOLLOUT | EPOLLHUP | EPOLLERR)) e.ready |= write;
    }
#elif defined(__APPLE__)
    struct kevent item{};
    timespec timeout{ms / 1000, (ms % 1000) * 1000000L};
    int r = ::kevent(fd.fd, nullptr, 0, &item, 1, ms < 0 ? nullptr : &timeout);
    if (r > 0) {
      e.index = static_cast<unsigned>(reinterpret_cast<uintptr_t>(item.udata));
      e.ready = item.filter == EVFILT_WRITE ? write : read;
    }
#endif
    return r;
  }

  auto listen_signal(int value, unsigned index) noexcept -> error {
    if (!value) return error::none;
    if (auto e = owned_signal.acquire(value); e != error::none) {
      return e;
    }
    struct sigaction action{};
    sigemptyset(&action.sa_mask);
#ifdef __linux__
    signal_source.fd = ::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (signal_source.fd < 0 || !set(signal_source.fd, index, 0, read))
      return io_error();
    signal_targets[value].store({::getpid(), signal_source.fd});
#endif
    action.sa_handler = notify_signal;
    action.sa_flags = SA_RESTART;
    if (::sigaction(value, &action, nullptr)) return error::bad_handle;
#ifdef __APPLE__
    struct kevent change{};
    EV_SET(&change, value, EVFILT_SIGNAL, EV_ADD | EV_CLEAR, 0, 0,
           reinterpret_cast<void*>(static_cast<uintptr_t>(index)));
    if (::kevent(fd.fd, &change, 1, nullptr, 0, nullptr) < 0) return io_error();
#endif
    return error::none;
  }
  auto read_signal() noexcept -> bool {
#ifdef __linux__
    eventfd_t count{};
    ssize_t n;
    do {
      n = ::read(signal_source.fd, &count, sizeof(count));
    } while (n < 0 && errno == EINTR);
    return n == sizeof(count);
#else
    return true;
#endif
  }
  ~kernel() { release_signal(); }
  void release_signal() noexcept {
    owned_signal.release([&] {
#ifdef __linux__
      signal_targets[owned_signal.number].store({});
#endif
    });
  }
};

struct loop::impl {
  struct channel {
    int fd{-1};
    owned_fd owned, directory;
    bool lost{}, notified{};
    unsigned watched{}, immediate{};
    bool unsupported{}, prefer_write{};
    unsigned long long generation{};
    wait_slot read, write;

    bool free() const noexcept {
      return fd < 0 && !read.pending() && !write.pending() &&
             generation != ~0ULL;
    }
  };
  struct alarm {
    wait_slot wait;
    long long deadline{};
  };
  loop& outer;
  capacity limits;
  std::thread::id owner = std::this_thread::get_id();
  unsigned count = limits.handles + 3;  // two gateways, one folder
  std::unique_ptr<channel[]> channels{new channel[count]};
  std::unique_ptr<alarm[]> alarms{new alarm[limits.timers + 1]};
  detail::follower_list followers{outer, limits.followers};
  detail::worker jobs{outer};
  kernel system;
  wait_slot signal;
  bool closing{}, signalled{}, prefer_kernel{};
  unsigned long long cursor{};
  folder_watch folder_watch_{};
  owned_fd input, output, receive_end, send_end;

  impl(loop& self, capacity cap) : outer(self), limits(cap) {}

  long long now(bool round_up = false) const noexcept {
    if (limits.clock_ms) return limits.clock_ms();
    auto current = steady_clock::now().time_since_epoch();
    return (round_up ? ceil<milliseconds>(current)
                     : duration_cast<milliseconds>(current))
        .count();
  }

  auto init() noexcept -> error {
    if (!system.init()) return io_error();
    if (auto e = system.listen_signal(limits.signal, count + 2);
        e != error::none) {
      return e;
    }
    if (auto e = make_pair(input, output); e != error::none) {
      return e;
    }
    if (auto e = make_pair(receive_end, send_end); e != error::none) {
      return e;
    }
    if (!system.set(input.fd, count, 0, kernel::read) ||
        !system.set(receive_end.fd, count + 1, 0, kernel::read) ||
        !system.set(output.fd, 0, 0, kernel::read | kernel::write) ||
        !system.set(output.fd, 0, kernel::read | kernel::write, 0))
      return io_error();

    completion op{
        [](completion*, error) noexcept {},
        []([[maybe_unused]] completion* op) noexcept { return false; }};
    wait_slot* kinds[]{&channels[0].read, &channels[0].write, &alarms[0].wait,
                       &signal, &jobs.slot};
    for (unsigned i = 0; i < 5; ++i) {
      if (limits.bytes[i] < sizeof(wait_slot::id)) {
        outer.short_ = static_cast<wait_kind>(i);
        return error::place_too_small;
      }
      auto& slot = *kinds[i];
      if (auto e = slot.arm(op); e != error::none) {
        return e;
      }
      slot.finish(slot.ticket(), error::cancelled);
    }
    return jobs.launch() ? error::none : error::no_room;
  }

  bool known(int fd) const noexcept {
    if (fd == input.fd || fd == output.fd || fd == receive_end.fd ||
        fd == send_end.fd || fd == system.fd.fd ||
        fd == system.signal_source.fd)
      return true;
    for (unsigned i = 0; i < count; ++i)
      if (channels[i].fd == fd || channels[i].directory.fd == fd) return true;
    return false;
  }

  auto attach(int fd, unsigned first, unsigned last) noexcept -> registration {
    if (probe(fd) < 0) return {error::bad_handle};
    if (known(fd)) return {error::already_waiting};
    for (unsigned i = first; i < last; ++i) {
      auto& ch = channels[i];
      if (!ch.free()) continue;
      ch.unsupported = ch.prefer_write = false;
      if (!system.set(fd, i, 0, kernel::read)) {
#ifdef __linux__
        // epoll declines regular files. Like the default engine, defer that
        // error until dispatch so cancellation can still win.
        if (errno == EPERM)
          ch.unsupported = true;
        else
#endif
          return {io_error()};
      } else if (!system.set(fd, i, kernel::read, 0)) {
        return {io_error()};
      }
      ch.fd = fd;
      ch.notified = ch.lost = false;
      return {error::none, {&outer, i, ++ch.generation}};
    }
    return {error::no_room};
  }

  auto adopt(int fd, unsigned first, unsigned last) noexcept -> registration {
    auto result = attach(fd, first, last);
    if (result.result == error::none)
      channels[result.key.index].owned.reset(fd);
    else
      ::close(fd);
    return result;
  }

  auto lookup(handle key) noexcept -> channel* {
    if (key.owner != &outer || key.index >= count) return nullptr;
    auto& ch = channels[key.index];
    return ch.fd >= 0 && key.generation == ch.generation ? &ch : nullptr;
  }

  bool watch(channel& ch, unsigned mask) noexcept {
    if (!system.set(ch.fd, static_cast<unsigned>(&ch - channels.get()),
                    ch.watched, mask))
      return false;
    ch.watched = mask;
    return true;
  }

  void detach(channel& ch) noexcept {
    watch(ch, 0);
    ch.watched = ch.immediate = 0;
    ch.fd = -1;
    ch.read.cancel();
    ch.write.cancel();
    ch.owned.reset();
    ch.directory.reset();
  }

  auto start(source const& s, completion& op) noexcept -> error {
    if (s.kind == wait_kind::timer) {
      auto first = s.safety ? limits.timers : 0u;
      auto last = s.safety ? limits.timers + 1 : limits.timers;
      for (unsigned i = first; i < last; ++i) {
        auto& item = alarms[i];
        if (item.wait.pending()) continue;
        if (auto e = item.wait.arm(op); e != error::none) {
          return e;
        }
        auto ms = s.delay_ms < 0 ? 0 : s.delay_ms;
        auto t = now(ms > 0);
        item.deadline = t > LLONG_MAX - ms ? LLONG_MAX : t + ms;
        return error::none;
      }
      return error::no_room;
    }
    if (s.kind == wait_kind::signal)
      return limits.signal ? signal.arm(op) : error::bad_handle;
    auto* ch = lookup(s.key);
    bool writing = s.kind == wait_kind::write;
    if (!ch || ch->lost || (writing && ch->owned.fd >= 0) ||
        (!writing && s.kind != wait_kind::read))
      return error::bad_handle;
    int ready = probe(ch->fd, writing);
    if (ready < 0) return error::bad_handle;
    auto& slot = writing ? ch->write : ch->read;
    if (auto e = slot.arm(op); e != error::none) {
      return e;
    }
    auto bit = writing ? kernel::write : kernel::read;
    // Poll can report EOF where kqueue has no more bytes to report.
    if (ch->unsupported || ch->notified || ready)
      ch->immediate |= bit;
    else if (!watch(*ch, ch->watched | bit))
      slot.finish(slot.ticket(), io_error());
    return error::none;
  }

  bool bell_open() const noexcept { return receive_end.fd >= 0; }

  auto install_bell(int fd) noexcept -> error {
    if (!system.set(fd, count + 1, 0, kernel::read)) return io_error();
    if (bell_open()) system.set(receive_end.fd, count + 1, kernel::read, 0);
    receive_end.reset(fd);
    send_end.reset();
    followers.ring(error::none);
    return error::none;
  }
  void ring() noexcept {
    int n = drain_bell(receive_end.fd);
    if (n < 0) {
      system.set(receive_end.fd, count + 1, kernel::read, 0);
      receive_end.reset();
      send_end.reset();
      followers.ring(error::bad_handle);
    } else if (n) {
      followers.ring(error::none);
    }
  }
  void dispatch(channel& ch, unsigned bit) noexcept {
    auto& slot = bit == kernel::read ? ch.read : ch.write;
    if (!slot.pending()) return;
    ch.immediate &= ~bit;
    auto result = error::none;
    if (ch.fd < 0 || slot.stopping()) {
      result = error::cancelled;
    } else if (ch.unsupported) {
      result = error::bad_handle;
    } else if (!ch.notified) {
      int ready = probe(ch.fd, bit == kernel::write);
      if (ready > 0 && &ch == &channels[limits.handles + 2]) {
        ready = folder_event(ch.fd, folder_watch_);
        ch.notified = ready > 0;
        ch.lost = ready < 0;
      }
      if (!ready) {
        // The ready hint may have gone stale before its callback ran.
        if (watch(ch, ch.watched | bit)) return;
        result = io_error();
      }
      if (ready < 0) result = error::bad_handle;
    }
    // A receiver may remove the channel or arm another wait from inside
    // delivery. Remove this interest before invoking it.
    if (ch.watched & bit && !watch(ch, ch.watched & ~bit)) result = io_error();
    slot.deliver(slot.ticket(), result, &ch.notified);
  }

  bool visit(unsigned long long position) noexcept {
    if (position < 2ULL * count) {
      auto& ch = channels[position / 2];
      auto bit = position % 2 ? kernel::write : kernel::read;
      auto& slot = bit == kernel::read ? ch.read : ch.write;
      if (!(ch.immediate & bit) && !slot.stopping()) return false;
      dispatch(ch, bit);
    } else if (position == 2ULL * count) {
      if (!signal.pending() || (!signalled && !closing && !signal.stopping()))
        return false;
      signal.deliver(signal.ticket(), closing ? error::cancelled : error::none,
                     &signalled);
    } else {
      auto& t = alarms[position - 2ULL * count - 1];
      if (!t.wait.pending() ||
          (!closing && !t.wait.stopping() && t.deadline > now()))
        return false;
      t.wait.finish(t.wait.ticket(), closing ? error::cancelled : error::none);
    }
    return true;
  }

  bool sweep(bool one) noexcept {
    bool delivered = followers.sweep(closing);
    if (one && delivered) return true;
    // Advance before invoking a receiver. A nested run_one must also give
    // other slots a turn if that receiver immediately rearms itself.
    auto slots = 2ULL * count + limits.timers + 2;
    for (auto i = 0ULL; i < slots; ++i) {
      auto position = one ? cursor : i;
      if (one && ++cursor == slots) cursor = 0;
      if (visit(position)) {
        if (one) return true;
        delivered = true;
      }
    }
    return delivered;
  }

  int timeout() const noexcept {
    int ms = -1;
    auto current = now();
    for (unsigned i = 0; i <= limits.timers; ++i) {
      auto& t = alarms[i];
      if (!t.wait.pending()) continue;
      if (t.deadline <= current) return 0;
      auto delay = static_cast<unsigned long long>(t.deadline) -
                   static_cast<unsigned long long>(current);
      if (delay > INT_MAX) delay = INT_MAX;
      if (ms < 0 || ms > static_cast<int>(delay)) ms = static_cast<int>(delay);
    }
    return ms;
  }

  auto run(bool block) noexcept -> error {
    auto budget = 2ULL * count + limits.timers + 6;
    // Poll sweeps the local slots before and after the kernel batch. Repeating
    // the sweep per event would let every timer run once per busy descriptor.
    bool rang{};
    if (!block) {
      sweep(false);
      if (closing) return error::none;
    }
    do {
      // Alternate immediately ready slots with a nonblocking kernel poll.
      // Neither a repeating timer nor a busy socket can starve the other.
      bool probe_first = block && prefer_kernel;
      if (block && !probe_first) {
        prefer_kernel = true;
        if (sweep(true) || closing) return error::none;
      }
      prefer_kernel = false;
      kernel::event event{};
      int n = system.next(event, block && !probe_first ? timeout() : 0);
      if (n < 0) {
        if (errno == EINTR) continue;
        return io_error();
      }
      if (!n) {
        if (block) continue;
        break;
      }
      if (event.index == count) {
        char data[128];
        while (::read(input.fd, data, sizeof(data)) < 0 && errno == EINTR) {
        }
        jobs.deliver();
        if (block) sweep(false);
      } else if (event.index == count + 1) {
        // A bell dispatch can visit every follower. Leave the next batch
        // readable for the next pass, even when callbacks ring again.
        if (rang) break;
        rang = true;
        ring();
      } else if (event.index == count + 2) {
        if (system.read_signal()) signalled = true;
        if (block) sweep(false);
      } else if (event.index < count) {
        auto& ch = channels[event.index];
        // Hangup and error can report both directions. A locally ready
        // read must not consume the kernel turn of a blocked write.
        auto ready = event.ready & ch.watched;
        if (ready) {
          // A callback may drain, rearm and refill before the next poll.
          // Alternate ties, recording the choice before a nested dispatch.
          bool write = (ready & kernel::write) &&
                       (!(ready & kernel::read) || ch.prefer_write);
          ch.prefer_write = !write;
          dispatch(ch, write ? kernel::write : kernel::read);
        }
      }
      if (block || closing) return error::none;
    } while (block || --budget);
    sweep(false);
    return error::none;
  }

  void shutdown() noexcept {
    closing = true;
    jobs.stop();
    system.release_signal();
    for (unsigned i = 0; i < count; ++i)
      if (channels[i].fd >= 0) detach(channels[i]);
    receive_end.reset();
    send_end.reset();
    sweep(false);
  }
};
