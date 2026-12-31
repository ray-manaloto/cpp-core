module;
#include <pthread.h>

#include <cerrno>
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

struct profile {
  field<std::string> name;
  field<unsigned> core;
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

#ifdef __linux__
constexpr unsigned max_name = 15;
auto allowed(unsigned cpu) -> status {
  cpu_set_t mask{};
  if (::sched_getaffinity(0, sizeof mask, &mask) != 0) return failure(errno);
  if (cpu >= CPU_SETSIZE || !CPU_ISSET(cpu, &mask))
    return {error::core_not_allowed};
  return {};
}
#elif defined(__APPLE__)
constexpr unsigned max_name = 63;
auto allowed(unsigned) -> status { return {error::unsupported}; }
#endif
}  // namespace

struct configuration::table {
  std::map<std::string, std::optional<unsigned>, std::less<>> entries;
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
    if (auto cpu = row.core.value) {
      auto result = allowed(*cpu);
      if (result.failure != error::none) return result;
    }
    if (!data->entries.emplace(std::move(*name), row.core.value).second)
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
#ifdef __linux__
  // The worker may have inherited a narrower mask since startup.
  auto cpu = it->second;
  if (cpu) {
    auto result = allowed(*cpu);
    if (result.failure != error::none) return result;
  }
  char old[16]{};
  if (auto rc = ::pthread_getname_np(::pthread_self(), old, sizeof old))
    return failure(rc);
  if (auto rc = ::pthread_setname_np(::pthread_self(), name))
    return failure(rc);
  if (cpu) {
    cpu_set_t one{};
    CPU_SET(*cpu, &one);
    if (::sched_setaffinity(0, sizeof one, &one) != 0) {
      auto reason = failure(errno);
      if (auto rc = ::pthread_setname_np(::pthread_self(), old))
        return {error::restore_failed, rc};
      return reason;
    }
  }
#elif defined(__APPLE__)
  if (auto rc = ::pthread_setname_np(name)) return failure(rc);
#endif
  return {};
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
#endif
  return s;
}
}  // namespace com::rsm::threads
