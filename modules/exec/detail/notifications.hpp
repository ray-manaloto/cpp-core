#pragma once

// Included in the implementation unit after the module declaration.
namespace com::rsm::exec::detail {

// Only the owner touches the slot. The helper owns the task and context
// between the release of submitted and the release of done.
struct worker {
  enum phase { idle, submitted, done, stopping };
  std::atomic<phase> state{idle};
  pthread_t thread{};
  loop::source wake;
  wait_slot slot;
  loop::task function{};
  void* context{};
  error result{};

  explicit worker(loop& owner) : wake{&owner, wait_kind::helper} {}

  static void* run(void* arg) noexcept {
    auto& self = *static_cast<worker*>(arg);
    for (;;) {
      auto current = self.state.load(std::memory_order_acquire);
      if (current == stopping) return nullptr;
      if (current != submitted) {
        self.state.wait(current, std::memory_order_acquire);
        continue;
      }
      self.result = self.function(self.context);
      self.state.store(done, std::memory_order_release);
      self.state.notify_one();
      self.wake.wake();
    }
  }
  bool launch() noexcept {
    return ::pthread_create(&thread, nullptr, run, this) == 0;
  }

  auto start(loop::helper_source s, completion& next) noexcept -> error {
    if (!s.function) return error::bad_handle;
    if (auto e = slot.arm(next); e != error::none) {
      return e;
    }
    function = s.function;
    context = s.context;
    state.store(submitted, std::memory_order_release);
    state.notify_one();
    return error::none;
  }
  void deliver() noexcept {
    if (state.load(std::memory_order_acquire) == done) {
      state.store(idle, std::memory_order_release);
      slot.finish(slot.ticket(), result);
    }
  }
  void stop() noexcept {
    state.wait(submitted, std::memory_order_acquire);
    state.store(stopping, std::memory_order_release);
    state.notify_one();
    ::pthread_join(thread, nullptr);
    if (slot.pending()) slot.finish(slot.ticket(), error::cancelled);
  }
};

struct follower_list {
  static constexpr auto number = (1ULL << 40) - 1;
  struct entry {
    wait_slot slot;
    wait_slot::id marked{};
    error outcome{};
    unsigned long long generation{};
    unsigned long long* flag{};
    unsigned long long stamp{};
    void* page{};

    void finish(error e, bool end = false) noexcept {
      if (slot.pending()) {
        auto expected = stamp;
        std::atomic_ref(*flag).compare_exchange_strong(expected,
                                                       stamp & ~number);
        marked = {};
      }
      if (end) {
        page = nullptr;
        flag = nullptr;
        stamp = 0;
      }
      // The callback can reuse this very entry. Do not touch it afterwards.
      if (slot.pending()) slot.finish(slot.ticket(), e);
    }
  };

  loop& outer;
  unsigned size;
  std::unique_ptr<entry[]> entries{new entry[size]};

  auto get(loop::follower key) const noexcept -> entry* {
    if (key.owner != &outer || key.index >= size) return nullptr;
    auto& item = entries[key.index];
    return item.page && item.generation == key.generation ? &item : nullptr;
  }
  auto follow(void* page, unsigned long long& flag) noexcept
      -> loop::subscription {
    if (!page) return {error::bad_handle};
    unsigned available = size;
    for (unsigned i = 0; i < size; ++i) {
      auto& item = entries[i];
      if (item.page == page || item.flag == &flag)
        return {error::already_waiting};
      if (!item.page && item.generation != ~0ULL && available == size)
        available = i;
    }
    if (available == size) return {error::no_room};
    auto& item = entries[available];
    item.flag = &flag;
    item.page = page;
    return {error::none, {&outer, available, ++item.generation}};
  }
  auto start(loop::bell_source s, completion& op) noexcept -> error {
    auto* item = get(s.who);
    if (!item || !(s.stamp & number) || !s.changed) return error::bad_handle;
    if (auto e = item->slot.arm(op); e != error::none) {
      return e;
    }
    auto ticket = item->slot.ticket();
    auto expected = s.stamp & ~number;
    if (s.stamp <= item->stamp ||
        !std::atomic_ref(*item->flag)
             .compare_exchange_strong(expected, s.stamp,
                                      std::memory_order_release)) {
      item->slot.finish(ticket, error::bad_handle);
      return error::none;
    }
    item->stamp = s.stamp;
    std::atomic_thread_fence(std::memory_order_seq_cst);
    if (s.changed(item->page) && item->slot.pending() &&
        item->slot.ticket() == ticket)
      item->finish(error::none);
    return error::none;
  }
  auto cancel(loop::follower key, bool end) noexcept -> error {
    auto* item = get(key);
    if (!item) return error::bad_handle;
    item->finish(error::cancelled, end);
    return error::none;
  }
  bool sweep(bool closing) noexcept {
    bool delivered{};
    for (unsigned i = 0; i < size; ++i) {
      auto& item = entries[i];
      if (closing || item.slot.stopping()) {
        delivered = delivered || item.slot.pending();
        item.finish(error::cancelled, closing);
      } else if (item.slot.pending() && item.marked == item.slot.ticket()) {
        delivered = true;
        item.finish(item.outcome);
      }
    }
    return delivered;
  }
  void ring(error result) noexcept {
    // A callback may run the loop again before the rest of this batch is
    // delivered. Leave the captured tickets visible to that nested sweep.
    for (unsigned i = 0; i < size; ++i) {
      auto& item = entries[i];
      if (item.slot.pending()) {
        item.marked = item.slot.ticket();
        item.outcome = result;
      }
    }
    sweep(false);
  }
};

}  // namespace com::rsm::exec::detail
