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
  unsupported,
  permission_denied,
  system,
  restore_failed
};

struct status {
  error failure{};
  int native{};
};

struct state {
  int native{};
  char name[64]{};
  int core{
      -1};  // A CPU number only when the OS reports a singleton affinity mask.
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
