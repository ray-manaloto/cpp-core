module;
#include <pthread.h>

#include <cerrno>
#include <cstring>
#include <functional>
#include <glaze/core/custom.hpp>
#include <glaze/json/read.hpp>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#ifdef __linux__
#include <sched.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <pthread/qos.h>

#include <climits>
#endif

module com.rsm.threads;
namespace com::rsm::threads {
namespace {
// Glaze normally lets the last occurrence win. Reject repeated fields and
// distinguish an omitted field from an explicit JSON null.
template <class T>
struct field {
  std::optional<T> value;

  struct glaze {
    static constexpr auto read = [](field& out, T input, glz::context& ctx) {
      if (out.value)
        ctx.error = glz::error_code::syntax_error;
      else
        out.value.emplace(std::move(input));
    };
    static constexpr auto value = glz::custom<read, &field::value>;
  };
};

struct interval {
  field<unsigned> period_ns, computation_ns, constraint_ns;
};

struct profile {
  field<std::string> name;
  field<unsigned> core, fifo;
  field<std::string> qos;
  field<interval> realtime;
};

struct strict : glz::opts {
  bool validate_trailing_whitespace = true;
  bool validate_utf8 = true;
};

auto failure(int code) -> status {
  return {code == EPERM || code == EACCES ? error::permission_denied
                                          : error::system,
          code};
}

// Each platform supplies the same five parts. prepare() checks a profile at
// load. remember() reads what apply() may have to put back, before the first
// change. change() sets and confirms one setting after the other. undo() puts
// back what was changed and returns its first native error.
#ifdef __linux__
constexpr unsigned max_name = 15;
struct settings {
  std::optional<unsigned> core, fifo;
};
struct previous {
  cpu_set_t mask{};
  int policy{};
  sched_param param{};
  bool moved{}, scheduled{};
};

auto allowed(unsigned cpu, cpu_set_t& mask) -> status {
  if (::sched_getaffinity(0, sizeof mask, &mask) != 0) return failure(errno);
  if (cpu >= CPU_SETSIZE || !CPU_ISSET(cpu, &mask))
    return {error::core_not_allowed};
  return {};
}

// glibc's pthread_getschedparam() can return its own record instead.
auto read_schedule(int& policy, sched_param& param) -> int {
  policy = ::sched_getscheduler(0);
  return policy == -1 || ::sched_getparam(0, &param) != 0 ? errno : 0;
}

auto rename_self(char const* name) -> int {
  return ::pthread_setname_np(::pthread_self(), name);
}

auto prepare(profile const& row, settings& out) -> status {
  if (row.qos.value || row.realtime.value) return {error::unsupported};
  out = {row.core.value, row.fifo.value};
  if (out.fifo && (*out.fifo < 1 || *out.fifo > 99))
    return {error::bad_priority};
  cpu_set_t mask{};
  return out.core ? allowed(*out.core, mask) : status{};
}

auto remember(settings const& s, previous& was) -> status {
  if (s.core) {
    // The worker may have inherited a narrower mask since startup.
    auto result = allowed(*s.core, was.mask);
    if (result.failure != error::none) return result;
  }
  if (s.fifo) {
    if (auto rc = read_schedule(was.policy, was.param)) return failure(rc);
  }
  return {};
}

auto change(settings const& s, previous& was) -> status {
  if (s.core) {
    cpu_set_t one{}, now{};
    CPU_SET(*s.core, &one);
    if (::sched_setaffinity(0, sizeof one, &one) != 0) return failure(errno);
    was.moved = true;
    if (::sched_getaffinity(0, sizeof now, &now) != 0) return failure(errno);
    if (!CPU_EQUAL(&one, &now)) return {error::not_confirmed};
  }
  if (s.fifo) {
    int const wanted = static_cast<int>(*s.fifo);
    // Clearing this flag takes a privilege of its own.
    int const fifo = SCHED_FIFO | (was.policy & SCHED_RESET_ON_FORK);
    int policy{};
    sched_param param{.sched_priority = wanted};
    if (auto rc = ::pthread_setschedparam(::pthread_self(), fifo, &param))
      return failure(rc);
    was.scheduled = true;
    if (auto rc = read_schedule(policy, param)) return failure(rc);
    if (policy != fifo || param.sched_priority != wanted)
      return {error::not_confirmed};
  }
  return {};
}

auto undo(settings const&, previous const& was) -> int {
  int first{};
  if (was.scheduled)
    first = ::pthread_setschedparam(::pthread_self(), was.policy, &was.param);
  if (was.moved) {
    cpu_set_t now{};
    int rc{};
    if (::sched_setaffinity(0, sizeof was.mask, &was.mask) != 0 ||
        ::sched_getaffinity(0, sizeof now, &now) != 0)
      rc = errno;
    else if (!CPU_EQUAL(&was.mask, &now))
      rc = EINVAL;  // The kernel leaves out cores that are no longer allowed.
    if (!first) first = rc;
  }
  return first;
}
#elif defined(__APPLE__)
constexpr unsigned max_name = 63;
using budget = thread_time_constraint_policy_data_t;
struct settings {
  qos_class_t quality{QOS_CLASS_UNSPECIFIED};
  budget time{};  // In ticks of the Mach clock, no computation if unused.
};
struct previous {
  qos_class_t quality{QOS_CLASS_UNSPECIFIED};
  int relative{};
  budget time{};
  thread_extended_policy_data_t mode{};  // Without a budget only.
  bool changed{};
};

// Mach has error numbers of its own, which overlap with those of errno.
auto mach_failure(kern_return_t code) -> status {
  return {code == KERN_INVALID_ARGUMENT ? error::bad_priority : error::system,
          code};
}

// Leaves the computation at zero if the thread has no budget.
auto read_budget(budget& out) -> kern_return_t {
  mach_msg_type_number_t count = THREAD_TIME_CONSTRAINT_POLICY_COUNT;
  boolean_t defaults = false;
  auto const rc = ::thread_policy_get(
      ::pthread_mach_thread_np(::pthread_self()), THREAD_TIME_CONSTRAINT_POLICY,
      reinterpret_cast<thread_policy_t>(&out), &count, &defaults);
  if (rc != KERN_SUCCESS || defaults) out = {};
  return rc;
}

auto write_budget(budget wanted) -> kern_return_t {
  return ::thread_policy_set(::pthread_mach_thread_np(::pthread_self()),
                             THREAD_TIME_CONSTRAINT_POLICY,
                             reinterpret_cast<thread_policy_t>(&wanted),
                             THREAD_TIME_CONSTRAINT_POLICY_COUNT);
}

auto rename_self(char const* name) -> int { return ::pthread_setname_np(name); }

auto quality(std::string const& name) -> qos_class_t {
  if (name == "background") return QOS_CLASS_BACKGROUND;
  if (name == "utility") return QOS_CLASS_UTILITY;
  if (name == "default") return QOS_CLASS_DEFAULT;
  if (name == "user_initiated") return QOS_CLASS_USER_INITIATED;
  if (name == "user_interactive") return QOS_CLASS_USER_INTERACTIVE;
  return QOS_CLASS_UNSPECIFIED;
}

auto prepare(profile const& row, settings& out) -> status {
  if (row.core.value || row.fifo.value) return {error::unsupported};
  if (auto const& name = row.qos.value) {
    out.quality = quality(*name);
    // A time budget takes a thread out of the QoS system.
    if (row.realtime.value || out.quality == QOS_CLASS_UNSPECIFIED)
      return {error::bad_priority};
  }
  if (auto const& t = row.realtime.value) {
    auto const period = t->period_ns.value.value_or(0);  // Not periodic.
    auto const computation = t->computation_ns.value.value_or(0);
    auto const constraint = t->constraint_ns.value.value_or(0);
    mach_timebase_info_data_t base{};
    if (auto rc = ::mach_timebase_info(&base)) return mach_failure(rc);
    auto const ticks = [&](unsigned ns) {
      return static_cast<unsigned long long>(ns) * base.denom / base.numer;
    };
    if (!ticks(computation) || computation > constraint ||
        (period && period < constraint) || ticks(constraint) > UINT_MAX ||
        ticks(period) > UINT_MAX)
      return {error::bad_priority};
    out.time = {static_cast<unsigned>(ticks(period)),
                static_cast<unsigned>(ticks(computation)),
                static_cast<unsigned>(ticks(constraint)), true};
  }
  return {};
}

auto remember(settings const& s, previous& was) -> status {
  if (s.quality == QOS_CLASS_UNSPECIFIED && !s.time.computation) return {};
  if (auto rc = ::pthread_get_qos_class_np(::pthread_self(), &was.quality,
                                           &was.relative))
    return failure(rc);
  if (auto rc = read_budget(was.time)) return mach_failure(rc);
  if (s.time.computation && !was.time.computation) {
    mach_msg_type_number_t count = THREAD_EXTENDED_POLICY_COUNT;
    boolean_t defaults = false;
    if (auto rc = ::thread_policy_get(
            ::pthread_mach_thread_np(::pthread_self()), THREAD_EXTENDED_POLICY,
            reinterpret_cast<thread_policy_t>(&was.mode), &count, &defaults))
      return mach_failure(rc);
  }
  return {};
}

auto change(settings const& s, previous& was) -> status {
  if (s.quality != QOS_CLASS_UNSPECIFIED) {
    if (auto rc = ::pthread_set_qos_class_self_np(s.quality, 0))
      return failure(rc);
    was.changed = true;
    if (::qos_class_self() != s.quality) return {error::not_confirmed};
  }
  if (s.time.computation) {
    if (auto rc = write_budget(s.time)) return mach_failure(rc);
    was.changed = true;
    budget now{};
    if (auto rc = read_budget(now)) return mach_failure(rc);
    // The kernel raises a computation below half of the constraint.
    if (now.period != s.time.period || now.constraint != s.time.constraint ||
        now.computation < s.time.computation)
      return {error::not_confirmed};
  }
  return {};
}

auto undo(settings const& s, previous const& was) -> int {
  if (!was.changed) return 0;
  int first{};
  if (was.time.computation) {
    first = write_budget(was.time);
  } else if (s.time.computation) {
    auto mode = was.mode;
    first = ::thread_policy_set(
        ::pthread_mach_thread_np(::pthread_self()), THREAD_EXTENDED_POLICY,
        reinterpret_cast<thread_policy_t>(&mode), THREAD_EXTENDED_POLICY_COUNT);
  }
  // A budget takes the QoS class away for good, and this then says so.
  // Nor can a thread go back to having no class (EINVAL).
  if (!was.time.computation && (was.quality != QOS_CLASS_UNSPECIFIED ||
                                s.quality != QOS_CLASS_UNSPECIFIED)) {
    auto const rc = ::pthread_set_qos_class_self_np(was.quality, was.relative);
    if (!first) first = rc;
  }
  return first;
}
#endif
}  // namespace

struct configuration::table {
  std::map<std::string, settings, std::less<>> entries;
};

configuration::~configuration() { delete profiles_; }

auto configuration::load(char const* path) noexcept -> status {
  delete profiles_;
  profiles_ = nullptr;
  std::string json;
  if (!path || glz::file_to_buffer(json, path) != glz::error_code::none)
    return {error::file};
  std::vector<profile> rows;
  if (glz::read<strict{}>(rows, json) || rows.empty()) return {error::bad_json};
  auto data = std::make_unique<table>();
  for (auto& row : rows) {
    auto& name = row.name.value;
    if (!name || name->empty() || name->size() > max_name ||
        name->contains('\0'))
      return {error::bad_name};
    settings wanted{};
    auto result = prepare(row, wanted);
    if (result.failure != error::none) return result;
    if (!data->entries.emplace(std::move(*name), wanted).second)
      return {error::duplicate_name};
  }
  profiles_ = data.release();
  return {};
}

auto configuration::check(char const* name) const noexcept -> error {
  return profiles_ && name && profiles_->entries.contains(name)
             ? error::none
             : error::missing;
}

auto configuration::apply(char const* name) const noexcept -> status {
  if (!profiles_ || !name) return {error::missing};
  auto it = profiles_->entries.find(name);
  if (it == profiles_->entries.end()) return {error::missing};
  auto const self = ::pthread_self();
  char old[64]{}, now[64]{};
  if (auto rc = ::pthread_getname_np(self, old, sizeof old)) return failure(rc);
  previous was{};
  auto result = remember(it->second, was);
  if (result.failure != error::none) return result;
  if (auto rc = rename_self(name)) return failure(rc);
  if (auto rc = ::pthread_getname_np(self, now, sizeof now))
    result = failure(rc);
  else if (std::strcmp(now, name) != 0)
    result = {error::not_confirmed};
  else
    result = change(it->second, was);
  if (result.failure != error::none) {
    result.restore = undo(it->second, was);
    auto const rc = rename_self(old);
    if (!result.restore) result.restore = rc;
  }
  return result;
}

auto current() noexcept -> state {
  state s{};
  s.native = ::pthread_getname_np(::pthread_self(), s.name, sizeof s.name);
#ifdef __linux__
  cpu_set_t mask{};
  if (!s.native && ::sched_getaffinity(0, sizeof mask, &mask) != 0)
    s.native = errno;
  if (!s.native && CPU_COUNT(&mask) == 1) {
    for (int i = 0; i < CPU_SETSIZE; ++i)
      if (CPU_ISSET(i, &mask)) s.core = i;
  }
  sched_param param{};
  if (!s.native) s.native = read_schedule(s.policy, param);
  if (!s.native) s.priority = param.sched_priority;
#elif defined(__APPLE__)
  budget time{};
  mach_timebase_info_data_t base{};
  if (!s.native) s.native = read_budget(time);
  if (!s.native) s.native = ::mach_timebase_info(&base);
  if (!s.native && time.computation) {
    auto const ns = [&](unsigned ticks) {
      return static_cast<unsigned long long>(ticks) * base.numer / base.denom;
    };
    s.budget = {ns(time.period), ns(time.computation), ns(time.constraint)};
  } else if (!s.native) {
    s.quality = ::qos_class_self();
  }
#endif
  return s;
}
}  // namespace com::rsm::threads
