export module com.rsm.threads;

export namespace com::rsm::threads {
enum class error {
  none,
  file,
  bad_json,
  bad_name,
  duplicate_name,
  missing,
  core_not_allowed,
  bad_priority,
  unsupported,
  permission_denied,
  not_confirmed,  // The system accepted a setting but reports another value.
  system
};

// A failed step undoes the ones before it. `restore` holds the first native
// error in doing or checking that. The thread may then keep some changes.
struct status {
  error failure{};
  int native{};
  int restore{};
};

struct state {
  int native{};
  char name[64]{};
  int core{
      -1};  // A CPU number only when the OS reports a singleton affinity mask.
  int policy{}, priority{};  // Linux: policy with its flags, static priority.
  unsigned quality{};        // macOS: QoS class, zero without one.
  // macOS: the time budget in force. No budget has a computation of zero.
  struct {
    unsigned long long period_ns{}, computation_ns{}, constraint_ns{};
  } budget;
};

[[nodiscard]] auto current() noexcept -> state;

class configuration {
 public:
  configuration() = default;
  ~configuration();
  configuration(configuration const&) = delete;
  auto operator=(configuration const&) -> configuration& = delete;

  // Load before launching workers. A rejected file leaves no active profiles.
  [[nodiscard]] auto load(char const* path) noexcept -> status;
  // These read-only operations can be shared by workers until the next load.
  [[nodiscard]] auto check(char const* name) const noexcept -> error;
  [[nodiscard]] auto apply(char const* name) const noexcept -> status;

 private:
  struct table;
  table* profiles_{};
};
}  // namespace com::rsm::threads
