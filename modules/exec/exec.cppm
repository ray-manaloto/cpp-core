// Only the owner thread mutates a wait slot or invokes its receiver.
export module com.rsm.exec;

export namespace com::rsm::exec {

enum class error {
  none,
  cancelled,
  already_waiting,
  still_ending,
  exhausted,
  closed,
  wrong_thread
};

// A reactor retains this reference, never the receiver or its captures.
struct completion {
  void (*deliver)(completion *operation, error result) noexcept;
  bool (*stop_requested)(completion *operation) noexcept;

  void operator()(error result) noexcept { deliver(this, result); }
};

class wait_slot {
public:
  wait_slot() = default;
  // If reusing the same storage, resume after its last issued ticket.
  explicit wait_slot(unsigned long long last) noexcept : generation_(last) {}
  wait_slot(wait_slot const &) = delete;
  auto operator=(wait_slot const &) -> wait_slot & = delete;

  ~wait_slot() {
    closing_ = true;
    if (pending()) {
      finish(ticket(), error::cancelled);
    }
  }

  struct id {
    wait_slot const *slot;
    unsigned long long generation;
    bool operator==(id const &) const = default;
  };

  [[nodiscard]] auto ticket() const noexcept -> id { return {this, generation_}; }
  [[nodiscard]] bool pending() const noexcept { return current_ != nullptr; }
  [[nodiscard]] bool stopping() const noexcept {
    return pending() && (cancelled_ || current_->stop_requested(current_));
  }

  // The caller keeps the operation alive until delivery. A cancelled engine wait
  // still owns its place until the engine acknowledges it.
  [[nodiscard]] auto arm(completion &next) noexcept -> error {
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
    if (owner_ != thread() || !pending() || which != ticket()) {
      return false;
    }
    auto const previous = current_;
    if (stopping()) {
      result = error::cancelled;
    }
    current_ = nullptr;
    cancelled_ = false;
    (*previous)(result); // May immediately arm this place again or destroy it.
    return true;
  }

  struct source {
    wait_slot *slot;
    void start(completion &next) const noexcept {
      if (auto e = slot->arm(next); e != error::none) {
        next(e);
      }
    }
    void wake() const noexcept {} // A manual source has no sleeping reactor.
  };

  [[nodiscard]] auto wait() noexcept -> source { return {this}; }

private:
  static auto thread() noexcept -> void const * {
    static thread_local char key;
    return &key;
  }

  void const *const owner_ = thread();
  completion *current_{};
  unsigned long long generation_{};
  bool cancelled_{};
  bool closing_{};
};

} // namespace com::rsm::exec
