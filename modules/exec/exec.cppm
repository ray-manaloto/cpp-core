// Only the owner thread mutates a wait slot or invokes its receiver.
export module com.rsm.exec;

// Match std::uint64_t on each target without a standard header here.
namespace com::rsm::exec::detail {
using flag_word = __UINT64_TYPE__;
}

export namespace com::rsm::exec {

enum class error {
  none,
  cancelled,
  already_waiting,
  still_ending,
  exhausted,
  closed,
  wrong_thread,
  no_room,
  bad_handle,
  place_too_small,
  permission_denied
};

// A reactor retains this reference, never the receiver or its captures.
struct completion {
  void (*deliver)(completion* operation, error result) noexcept;
  bool (*stop_requested)(completion* operation) noexcept;

  void operator()(error result) noexcept { deliver(this, result); }
};

class wait_slot {
 public:
  wait_slot() = default;
  // If reusing the same storage, resume after its last issued ticket.
  explicit wait_slot(unsigned long long last) noexcept : generation_(last) {}
  wait_slot(wait_slot const&) = delete;
  auto operator=(wait_slot const&) -> wait_slot& = delete;

  ~wait_slot() {
    closing_ = true;
    if (pending()) {
      finish(ticket(), error::cancelled);
    }
  }

  struct id {
    wait_slot const* slot;
    unsigned long long generation;
    bool operator==(id const&) const = default;
  };

  [[nodiscard]] auto ticket() const noexcept -> id {
    return {this, generation_};
  }
  [[nodiscard]] bool pending() const noexcept { return current_ != nullptr; }
  [[nodiscard]] bool stopping() const noexcept {
    return pending() && (cancelled_ || current_->stop_requested(current_));
  }

  // The caller keeps the operation alive until delivery. A cancelled engine
  // wait still owns its place until the engine acknowledges it.
  [[nodiscard]] auto arm(completion& next) noexcept -> error {
    if (owner_ != thread()) {
      return error::wrong_thread;
    }
    if (closing_) {
      return error::closed;
    }
    if (pending()) {
      return stopping() ? error::still_ending : error::already_waiting;
    }
    if (generation_ == ~0ULL) {
      return error::exhausted;
    }
    ++generation_;
    current_ = &next;
    return error::none;
  }

  bool cancel() noexcept {
    if (owner_ != thread() || !pending()) {
      return false;
    }
    cancelled_ = true;
    return true;
  }

  bool finish(id which, error result = error::none) noexcept {
    return deliver(which, result, nullptr);
  }

  struct source {
    wait_slot* slot;
    void start(completion& next) const noexcept {
      if (auto e = slot->arm(next); e != error::none) {
        next(e);
      }
    }
    void wake() const noexcept {}  // A manual source has no sleeping reactor.
  };

  [[nodiscard]] auto wait() noexcept -> source { return {this}; }

 private:
  friend class loop;

  // A drained notification belongs to the next receiver if cancellation
  // wins. Consume it at the last stop check, before any reentrant start.
  bool deliver(id which, error result, bool* notification) noexcept {
    if (owner_ != thread() || !pending() || which != ticket()) {
      return false;
    }
    auto const previous = current_;
    if (stopping()) {
      result = error::cancelled;
    } else if (notification) {
      *notification = false;
    }
    current_ = nullptr;
    cancelled_ = false;
    (*previous)(result);  // May immediately arm this place again or destroy it.
    return true;
  }

  static auto thread() noexcept -> void const* {
    static thread_local char key;
    return &key;
  }

  void const* const owner_ = thread();
  completion* current_{};
  unsigned long long generation_{};
  bool cancelled_{};
  bool closing_{};
};

// Counts cover caller resources. The loop also reserves places for its own
// bell, folder, signal, helper, safety timer and two gateway generations.
enum class wait_kind { read, write, timer, signal, helper };
struct capacity {
  unsigned handles{};
  unsigned followers{};
  unsigned timers{};
  // Zero disables signal waits. Another owner of the same dedicated signal
  // yields already_waiting. Keep it blocked on sibling threads until close.
  int signal{};
  long long (*clock_ms)() noexcept {};  // Monotonic milliseconds, sampled on
                                        // the owner.
  // Per-operation byte limits in wait_kind order, checked during construction.
  unsigned bytes[5]{256, 256, 256, 256, 256};
};

// Construct, use and destroy a loop on its owning thread. A stop request may
// come from another thread. Keep the loop alive through the last delivery.
class loop {
 public:
  explicit loop(capacity limits) noexcept;
  ~loop();
  loop(loop const&) = delete;
  auto operator=(loop const&) -> loop& = delete;

  struct handle {
    loop const* owner{};
    unsigned index{};
    unsigned long long generation{};
  };
  struct registration {
    error result;
    handle key{};
  };
  struct source {
    loop* owner{};
    wait_kind kind{};
    handle key{};
    long long delay_ms{};
    bool safety{};
    void start(completion& next) const noexcept;
    void wake() const noexcept;
  };

  [[nodiscard]] auto status() const noexcept -> error { return status_; }
  [[nodiscard]] auto short_place() const noexcept -> wait_kind {
    return short_;
  }

  // Keep borrowed descriptors open until remove() returns. Removal frees
  // the descriptor immediately. Outstanding waits retain their slots until
  // their cancellation callbacks run on the owner.
  [[nodiscard]] auto add(int descriptor) noexcept -> registration;
  [[nodiscard]] auto gateway(int descriptor) noexcept -> registration;
  // Use read() for process exit and directory changes. The loop owns these
  // watches. The caller still collects a child and inspects the directory.
  [[nodiscard]] auto process(int child) noexcept -> registration;
  // On Linux the parent watch also needs read permission. If denied,
  // registration returns permission_denied without retaining a watch.
  [[nodiscard]] auto folder(char const* path) noexcept -> registration;
  [[nodiscard]] auto remove(handle key) noexcept -> error;

  [[nodiscard]] auto read(handle key) noexcept -> source {
    return {this, wait_kind::read, key};
  }
  [[nodiscard]] auto write(handle key) noexcept -> source {
    return {this, wait_kind::write, key};
  }
  [[nodiscard]] auto after(long long ms) noexcept -> source {
    return {this, wait_kind::timer, {}, ms};
  }
  // Reserve one independent deadline for recovery even at full capacity.
  [[nodiscard]] auto safety_after(long long ms) noexcept -> source {
    return {this, wait_kind::timer, {}, ms, true};
  }
  [[nodiscard]] auto signal() noexcept -> source {
    return {this, wait_kind::signal};
  }

  // poll() never waits. run_one() may return on a wake hint, including a stop.
  // close() cancels pending operations and delivers their completions.
  // Close drops dequeued signals. Unread hints can reach a later owner.
  [[nodiscard]] auto poll() noexcept -> error;
  [[nodiscard]] auto run_one() noexcept -> error;
  void close() noexcept;

  struct follower {
    loop const* owner{};
    unsigned index{};
    unsigned long long generation{};
  };
  struct subscription {
    error result;
    follower key{};
  };
  using check = bool (*)(void* page) noexcept;
  struct bell_source {
    loop* owner;
    follower who;
    unsigned long long stamp;
    check changed;
    void start(completion& next) const noexcept;
    void wake() const noexcept;
  };

  // Keep a distinct page and flag alive until end() or close(). The high
  // 24 bits of the flag identify its lifetime. Supply an increasing nonzero
  // 40-bit wait number in each stamp. The owner checks for changes after
  // publishing the stamp. A ring is a hint to check again.
  [[nodiscard]] auto follow(void* page, detail::flag_word& flag) noexcept
      -> subscription;
  [[nodiscard]] auto wait(follower key, unsigned long long stamp,
                          check changed) noexcept -> bell_source {
    return {this, key, stamp, changed};
  }
  [[nodiscard]] auto cancel(follower key) noexcept -> error;
  [[nodiscard]] auto end(follower key) noexcept -> error;
  // Borrow the local send end until replacement or close. Only the loop
  // drains the receive end, and it closes handles that arrive with a ring.
  // Supply a connected local stream socket, or a local datagram socket that
  // is bound to a path and has no peer. Senders reach the second kind with
  // bell::ring_path, and the end of one sender does not end the bell.
  // Successful replacement takes ownership of the socket and wakes existing
  // waits once. The new sender belongs to the caller. So does the path: the
  // loop never creates, replaces or removes it. Anyone who may write to it can
  // ring, so give its folder the right permissions.
  // writer() returns -1 after a replacement.
  [[nodiscard]] auto writer() const noexcept -> int;
  [[nodiscard]] auto replace_bell(int receive_end) noexcept -> error;

  using task = error (*)(void* context) noexcept;
  struct helper_source {
    loop* owner;
    task function;
    void* context;
    void start(completion& next) const noexcept;
    void wake() const noexcept;
  };
  // One job at a time. Keep context alive through completion. Cancellation
  // and close wait for running work to return before releasing its context.
  [[nodiscard]] auto submit(task function, void* context) noexcept
      -> helper_source {
    return {this, function, context};
  }

 private:
  struct impl;
  impl* state_{};
  error status_{error::no_room};
  wait_kind short_{};
  auto ready() const noexcept -> error;
};

namespace bell {

enum class delivery { sent, full, failed, not_known };

// The caller owns a connected local stream or datagram writer and keeps its
// flags stable through each call. On macOS a writer without O_NONBLOCK returns
// failed. A full socket already holds a wake. Only interruptions are retried.
// Never connect a datagram writer to another reader: rings that the old one
// has not read still count against the new one. On macOS a lack of memory can
// also look like a full datagram reader. The safety check covers that.
[[nodiscard]] auto ring(int writer, unsigned retries = 3) noexcept -> delivery;

// Ring the datagram socket bound to path. One unconnected local datagram
// sender serves any number of readers, from one thread at a time. A socket of
// another kind can ring its own peer instead and still return sent.
// full comes from this reader, which then holds a wake. not_known says nothing
// about this reader: the sender's own buffer is full of rings nobody has read,
// or its size could not be read. One reader that hangs can cause that for all
// of them, for as long as it hangs. Ring again through a new socket.
// A removed path fails even while its reader lives.
[[nodiscard]] auto ring_path(int sender, char const* path,
                             unsigned retries = 3) noexcept -> delivery;

struct target {
  detail::flag_word* flag{};
  unsigned life{};  // The high 24 bits of the flag, shifted down.
  int writer{-1};
  char const* path{};  // If set, writer is the sender for ring_path.
};
using lookup = target (*)(void* list, unsigned index) noexcept;

// Call after publishing, and again after receiving new descriptors.
// Read the fixed-capacity list only in lookup, after the publication fence.
// Return {} for an unused place. Keep each pair alive through the call.
// Advance the caller's confirmed counter only on success. On failure,
// arrange another wake for all readers through the fallback path.
// false does not say which target failed or why. It can also mean an invalid
// entry or a flag from another lifetime. If the entry is valid and its
// lifetime matches the flag, ring_path gives the reason for a target with a
// path, and ring for any other.
// Another call with the same list is safe: a target that was rung has a
// cleared flag and is skipped, unless its reader has started a new wait.
// Targets with a path need a new sending socket for that call. The full buffer
// of the old one would give the same answer.
[[nodiscard]] auto notify_all(void* list, unsigned capacity, lookup read,
                              unsigned retries = 3) noexcept -> bool;

enum class observation { quiet, late, pending, lost };

// One instance per observed source and lifetime. Call heard() on a wake.
// At each safety deadline supply the previous read, latest published
// number and highest confirmed number. Process new data even when late.
class safety_check {
 public:
  void heard() noexcept { pending_ = false; }
  [[nodiscard]] auto look(unsigned long long previous,
                          unsigned long long newest,
                          unsigned long long confirmed) noexcept
      -> observation {
    if (pending_) {
      pending_ = false;
      return observation::lost;
    }
    if (newest <= previous) return observation::quiet;
    if (confirmed < newest) return observation::late;
    pending_ = true;
    return observation::pending;
  }

 private:
  bool pending_{};
};

}  // namespace bell

namespace address {

enum class wait_result { ready, timed_out, busy, failed, unavailable };
enum class wake_result { sent, idle, failed, unavailable };

// Optional blocking wait for one reader of a queue. Give each direction
// its own zero-initialized, four-byte shared word, separate from its lifetime.
// Keep the mapping live through every call. Only the waiter resets the word.
[[nodiscard]] auto available() noexcept -> bool;

// After a first unsuccessful check, arm the word and check again. Supply
// a positive relative timeout. Recheck the queue on ready (including
// interruptions and transient macOS page faults) or timeout. Limit retries by
// an overall deadline and stop if access is lost. Back off on failure,
// including macOS kernel allocation failure. Do not block the loop owner.
[[nodiscard]] auto wait(unsigned& word, void* context, loop::check changed,
                        long long timeout_ns) noexcept -> wait_result;

// Call after publishing. An idle return includes a reader that has not
// parked yet. Retry a failed wake or arrange independent recovery.
[[nodiscard]] auto wake(unsigned& word) noexcept -> wake_result;

}  // namespace address
}  // namespace com::rsm::exec
