import com.rsm.threads;

#include <pthread.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <thread>
#include <ut/ut.hpp>
#ifdef __linux__
#include <sched.h>
#elif defined(__APPLE__)
#include <dlfcn.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <pthread/qos.h>
#endif

namespace {
// The system calls that a test can break on its own disposable worker.
enum class call {
  read_name,
  write_name,
  read_mask,
  write_mask,
  read_policy,
  read_priority,
  write_schedule,
  read_budget,
  read_mode,
  write_budget,
  read_quality,
  confirm_quality,
  write_quality,
  count
};
struct fault {
  int calls_left{};  // The call that fails: 1 is the next one, 0 is none.
  int code{};        // Its error, or 0 to report success without the effect.
  int next{};        // The error of the call after that one, or 0.
};
thread_local fault faults[static_cast<int>(call::count)]{};
// The first schedule that a worker asked for since the last reset.
[[maybe_unused]] thread_local int asked_policy{-1}, asked_priority{};

// Returns the error if this is the call to break.
auto broken(call c) -> std::optional<int> {
  auto& f = faults[static_cast<int>(c)];
  if (!f.calls_left || --f.calls_left) return {};
  auto const code = f.code;
  if (f.next) f = {1, f.next};
  return code;
}
void fail(call c, int code, int nth = 1, int next = 0) {
  faults[static_cast<int>(c)] = {nth, code, next};
}
[[maybe_unused]] void heal() {
  for (auto& f : faults) f = {};
}

// Rename after the real fopen succeeds, before Glaze can size the file.
struct replacement {
  char const* path;
  char const* next;
  bool done{};
};
thread_local replacement* replace_after_open{};

auto opened(std::FILE* file, char const* path) -> std::FILE* {
  auto* change = replace_after_open;
  if (file && change && std::strcmp(path, change->path) == 0) {
    replace_after_open = nullptr;
    change->done = std::rename(change->next, path) == 0;
  }
  return file;
}
}  // namespace

#ifdef __linux__
extern "C" {
std::FILE* __real_fopen(char const*, char const*);
std::FILE* __real_fopen64(char const*, char const*);
int __real_pthread_getname_np(pthread_t, char*, size_t);
int __real_pthread_setname_np(pthread_t, char const*);
int __real_sched_getaffinity(pid_t, size_t, cpu_set_t*);
int __real_sched_setaffinity(pid_t, size_t, cpu_set_t const*);
int __real_sched_getscheduler(pid_t);
int __real_sched_getparam(pid_t, sched_param*);
int __real_pthread_setschedparam(pthread_t, int, sched_param const*);

std::FILE* __wrap_fopen(char const* path, char const* mode) {
  return opened(__real_fopen(path, mode), path);
}
std::FILE* __wrap_fopen64(char const* path, char const* mode) {
  return opened(__real_fopen64(path, mode), path);
}
int __wrap_pthread_getname_np(pthread_t id, char* s, size_t n) {
  if (auto f = broken(call::read_name)) return *f;
  return __real_pthread_getname_np(id, s, n);
}
int __wrap_pthread_setname_np(pthread_t id, char const* s) {
  if (auto f = broken(call::write_name)) return *f;
  return __real_pthread_setname_np(id, s);
}
int __wrap_sched_getaffinity(pid_t id, size_t n, cpu_set_t* mask) {
  auto f = broken(call::read_mask);
  if (f && *f) {
    errno = *f;
    return -1;
  }
  int const result = __real_sched_getaffinity(id, n, mask);
  if (f) CPU_ZERO_S(n, mask);
  return result;
}
int __wrap_sched_setaffinity(pid_t id, size_t n, cpu_set_t const* mask) {
  if (auto f = broken(call::write_mask)) {
    errno = *f;
    return -1;
  }
  return __real_sched_setaffinity(id, n, mask);
}
int __wrap_sched_getscheduler(pid_t id) {
  if (auto f = broken(call::read_policy)) {
    errno = *f;
    return -1;
  }
  return __real_sched_getscheduler(id);
}
int __wrap_sched_getparam(pid_t id, sched_param* out) {
  if (auto f = broken(call::read_priority)) {
    errno = *f;
    return -1;
  }
  return __real_sched_getparam(id, out);
}
int __wrap_pthread_setschedparam(pthread_t id, int policy,
                                 sched_param const* param) {
  // Code 0 pretends that the change worked.
  if (asked_policy < 0) {
    asked_policy = policy;
    asked_priority = param->sched_priority;
  }
  if (auto f = broken(call::write_schedule)) return *f;
  return __real_pthread_setschedparam(id, policy, param);
}
}
#elif defined(__APPLE__)
// The program's own definitions win over those of the system libraries.
template <class F>
auto system_call(F*, char const* name) -> F* {
  return reinterpret_cast<F*>(::dlsym(RTLD_NEXT, name));
}
extern "C" {
std::FILE* fopen(char const* path, char const* mode) {
  static auto const real = system_call(&fopen, "fopen");
  return opened(real(path, mode), path);
}
kern_return_t thread_policy_get(thread_inspect_t id,
                                thread_policy_flavor_t kind,
                                thread_policy_t out,
                                mach_msg_type_number_t* count,
                                boolean_t* defaults) {
  static auto const real = system_call(&thread_policy_get, "thread_policy_get");
  auto f = broken(kind == THREAD_EXTENDED_POLICY ? call::read_mode
                                                 : call::read_budget);
  if (f && *f) return *f;
  auto const result = real(id, kind, out, count, defaults);
  if (f) *defaults = true;
  return result;
}
kern_return_t thread_policy_set(thread_act_t id, thread_policy_flavor_t kind,
                                thread_policy_t in,
                                mach_msg_type_number_t count) {
  static auto const real = system_call(&thread_policy_set, "thread_policy_set");
  if (auto f = broken(call::write_budget)) return *f;
  return real(id, kind, in, count);
}
// Code 0 reports no class in the next two.
int pthread_get_qos_class_np(pthread_t id, qos_class_t* kind, int* relative) {
  static auto const real =
      system_call(&pthread_get_qos_class_np, "pthread_get_qos_class_np");
  auto f = broken(call::read_quality);
  if (f && *f) return *f;
  auto const result = real(id, kind, relative);
  if (f) *kind = QOS_CLASS_UNSPECIFIED;
  return result;
}
qos_class_t qos_class_self() {
  static auto const real = system_call(&qos_class_self, "qos_class_self");
  return broken(call::confirm_quality) ? QOS_CLASS_UNSPECIFIED : real();
}
int pthread_set_qos_class_self_np(qos_class_t kind, int relative) {
  static auto const real = system_call(&pthread_set_qos_class_self_np,
                                       "pthread_set_qos_class_self_np");
  if (auto f = broken(call::write_quality)) return *f;
  return real(kind, relative);
}
}
#endif

namespace {
using namespace ut;
namespace threads = com::rsm::threads;
using threads::error;

auto write_profile(char* path, std::string const& json) -> bool {
  int fd = ::mkstemp(path);
  expect(fd >= 0);
  if (fd < 0) return false;
  auto const written = ::write(fd, json.data(), json.size());
  auto const closed = ::close(fd);
  bool const ready = written == static_cast<ssize_t>(json.size()) && !closed;
  expect(ready);
  if (!ready) expect(::unlink(path) == 0);
  return ready;
}

// The file disappears before any worker starts.
auto load(threads::configuration& config, std::string const& json) {
  char path[] = "threads-XXXXXX";
  if (!write_profile(path, json)) return error::file;
  auto result = config.load(path);
  expect(::unlink(path) == 0);
  return result.failure;
}

suite thread_tests = [] {
  "a load finishes reading the profile it opened after a rename"_test = [] {
    char path[] = "threads-XXXXXX";
    char next[] = "threads-XXXXXX";
    if (!write_profile(path, R"([{"name":"one"},{"name":"two"}])")) return;
    if (!write_profile(next, R"([{"name":"new"}])")) {
      expect(::unlink(path) == 0);
      return;
    }

    threads::configuration config;
    replacement change{path, next};
    replace_after_open = &change;
    auto const first = config.load(path);
    replace_after_open = nullptr;
    expect(change.done);
    expect(first.failure == error::none)
        << (first.failure == error::bad_json ? "bad_json" : "load failed");
    expect(config.check("one") == error::none);
    expect(config.check("two") == error::none);
    expect(config.check("new") == error::missing);

    expect(config.load(path).failure == error::none);
    expect(config.check("one") == error::missing);
    expect(config.check("two") == error::missing);
    expect(config.check("new") == error::none);
    if (!change.done) expect(::unlink(next) == 0);
    expect(::unlink(path) == 0);
  };

  "the entire startup file must be valid before any thread starts"_test = [] {
    threads::configuration config;
    expect(config.load(nullptr).failure == error::file);
    expect(config.load("missing-directory/file").failure == error::file);
    expect(load(config, R"([{"name":"a"},{"name":"a"}])") ==
           error::duplicate_name);
    struct row {
      char const* json;
      error failure;
    };
    for (auto [json, failure] : {
             row{R"([{"name":"a","name":"b"}])", error::bad_json},
             {R"([{"name":"a","core":null}])", error::bad_json},
             {"", error::bad_json},
             {"[]", error::bad_json},
             {"[{}]", error::bad_name},
             {R"([{"name":"a"},{}])", error::bad_name},
             {R"([{"name":"a\u0000b"}])", error::bad_name},
             {R"([{"name":""}])", error::bad_name},
             {R"([{"name":"a","typo":1}])", error::bad_json},
             {R"([{"name":"a"}]junk)", error::bad_json},
             {R"([{"name":"a","core":-1}])", error::bad_json},
             {R"([{"name":"a","core":0.5}])", error::bad_json},
             {R"([{"name":"a","core":4294967296}])", error::bad_json},
             {"[{\"name\":\"\xff\"}]", error::bad_json},
             {R"([{"name":"a","fifo":null}])", error::bad_json},
             {R"([{"name":"a","fifo":-1}])", error::bad_json},
             {R"([{"name":"a","fifo":1,"fifo":2}])", error::bad_json},
             {R"([{"name":"a","qos":7}])", error::bad_json},
             {R"([{"name":"a","realtime":null}])", error::bad_json},
             {R"([{"name":"a","realtime":{"typo":1}}])", error::bad_json},
             {R"([{"name":"a"},{"name":"b","fifo":100,"qos":"typo"}])",
              error::unsupported},
         }) {
      auto const got = load(config, json);
      expect(got == failure) << json << static_cast<int>(got);
      expect(config.apply("a").failure == error::missing);
    }
  };

  "names are checked at startup and applied only to the calling thread"_test =
      [] {
        threads::configuration config;
        expect(load(config, R"([{"name":"one"},{"name":"two"}])") ==
               error::none);
        expect(config.check("one") == error::none &&
               config.check("absent") == error::missing);
        expect(config.apply("absent").failure == error::missing);
        expect(config.apply(nullptr).failure == error::missing &&
               config.check(nullptr) == error::missing);
        auto before = threads::current();
        auto worker = [&](char const* name) {
          if (config.apply(name).failure != error::none) return false;
          auto actual = threads::current();
          char native[64]{};
          return !actual.native &&
                 ::pthread_getname_np(::pthread_self(), native,
                                      sizeof native) == 0 &&
                 std::strcmp(native, name) == 0 &&
                 std::strcmp(actual.name, name) == 0;
        };
        bool first{}, second{};
        std::thread a([&] { first = worker("one"); });
        std::thread b([&] { second = worker("two"); });
        a.join();
        b.join();
        expect(first && second && !before.native &&
               std::strcmp(before.name, threads::current().name) == 0);
        expect(load(config, std::string{R"([{"name":"one"}])"} + '\0' +
                                "tail") == error::bad_json);
        expect(load(config, "[") == error::bad_json);
        expect(config.check("one") == error::missing);
      };

#ifdef __linux__
  "a core must be inside the current affinity mask"_test = [] {
    threads::configuration config;
    expect(load(config, R"([{"name":"1234567890123456"}])") == error::bad_name);
    expect(load(config, R"([{"name":"a","core":999999}])") ==
           error::core_not_allowed);
    expect(load(config, R"([{"name":"a","core":0,"core":1}])") ==
           error::bad_json);
    int cpu = ::sched_getcpu();
    auto entry = [](int n) {
      return R"([{"name":"pin","core":)" + std::to_string(n) + "}]";
    };
    expect(load(config, entry(cpu)) == error::none);
    std::thread([&] {
      expect(config.apply("pin").failure == error::none);
      cpu_set_t mask{};
      expect(::sched_getaffinity(0, sizeof mask, &mask) == 0 &&
             CPU_COUNT(&mask) == 1 && CPU_ISSET(cpu, &mask));
      expect(threads::current().core == cpu);
      threads::configuration other;
      expect(load(other, entry(cpu == 0 ? 1 : 0)) == error::core_not_allowed);
    }).join();
  };

  "a mask that shrinks after loading is caught before any change"_test = [] {
    threads::configuration config;
    std::thread([&] {
      cpu_set_t all{};
      expect(::sched_getaffinity(0, sizeof all, &all) == 0);
      int first = -1, second = -1;
      for (int i = 0; i < CPU_SETSIZE; ++i)
        if (CPU_ISSET(i, &all)) (first < 0 ? first : second) = i;
      if (second < 0) {
        std::puts("NOT RUN: this test needs two allowed CPUs");
        return;
      }
      expect(load(config, R"([{"name":"pin","core":)" + std::to_string(first) +
                              "}]") == error::none);
      cpu_set_t other{};
      CPU_SET(second, &other);
      expect(::sched_setaffinity(0, sizeof other, &other) == 0);
      auto before = threads::current();
      expect(config.apply("pin").failure == error::core_not_allowed);
      auto after = threads::current();
      expect(after.core == second && !std::strcmp(after.name, before.name));
    }).join();
  };

  "a FIFO priority is checked at load, other systems' settings are refused"_test =
      [] {
        threads::configuration config;
        for (auto bad :
             {R"([{"name":"a","fifo":0}])", R"([{"name":"a","fifo":100}])"})
          expect(load(config, bad) == error::bad_priority);
        for (auto good :
             {R"([{"name":"a","fifo":1}])", R"([{"name":"a","fifo":99}])"})
          expect(load(config, good) == error::none);
        for (
            auto foreign :
            {R"([{"name":"a"},{"name":"b","qos":"utility"}])",
             R"([{"name":"a","realtime":{"computation_ns":1,"constraint_ns":1}}])"})
          expect(load(config, foreign) == error::unsupported);
      };

  "a live FIFO request is granted and confirmed, or denied and undone"_test =
      [] {
        threads::configuration config;
        expect(load(config, R"([{"name":"rt","fifo":1}])") == error::none);
        // Only a privileged thread may clear the flag. If apply() did not keep
        // it, the second worker would be denied what the first one gets.
        std::optional<error> first;
        for (int flag : {0, SCHED_RESET_ON_FORK})
          std::thread([&] {
            sched_param param{};
            expect(::sched_setscheduler(0, SCHED_OTHER | flag, &param) == 0);
            auto before = threads::current();
            asked_policy = -1;
            auto result = config.apply("rt");
            expect(asked_policy == (SCHED_FIFO | flag) && asked_priority == 1);
            auto after = threads::current();
            int const policy = ::sched_getscheduler(0);
            expect(::sched_getparam(0, &param) == 0);
            expect(!after.native && after.policy == policy &&
                   after.priority == param.sched_priority);
            if (!first) first = result.failure;
            expect(result.failure == *first);
            if (result.failure == error::permission_denied) {
              std::puts("live FIFO: denied, checked the undo");
              expect(result.native == EPERM && !result.restore);
              expect(policy == before.policy &&
                     !std::strcmp(after.name, before.name));
            } else {
              std::puts("live FIFO: granted");
              expect(result.failure == error::none);
              expect(policy == (SCHED_FIFO | flag) &&
                     param.sched_priority == 1);
              // glibc keeps its own record, which must agree.
              int known{};
              expect(::pthread_getschedparam(::pthread_self(), &known,
                                             &param) == 0 &&
                     known == policy && param.sched_priority == 1);
            }
          }).join();
      };

  "every failing step undoes the ones before it"_test = [] {
    threads::configuration config;
    // The scheduling calls are faked where a test needs no permission.
    expect(load(config, R"([{"name":"rt","fifo":1,"core":)" +
                            std::to_string(::sched_getcpu()) + "}]") ==
           error::none);
    std::thread([&] {
      // Not the default, so that an undo to a fixed policy is noticed.
      sched_param none{};
      expect(::sched_setscheduler(0, SCHED_BATCH, &none) == 0);
      auto const before = threads::current();
      expect(before.policy == SCHED_BATCH);
      cpu_set_t mask{};
      expect(::sched_getaffinity(0, sizeof mask, &mask) == 0);
      struct attempt {
        call where;
        int nth, code;
        error expected;
      };
      for (auto a : {
               attempt{call::read_mask, 1, EIO, error::system},
               attempt{call::read_policy, 1, EIO, error::system},
               attempt{call::read_priority, 1, EIO, error::system},
               attempt{call::read_name, 1, EIO, error::system},
               attempt{call::write_name, 1, EIO, error::system},
               attempt{call::read_name, 2, EIO, error::system},
               attempt{call::write_mask, 1, EPERM, error::permission_denied},
               attempt{call::read_mask, 2, EIO, error::system},
               attempt{call::read_mask, 2, 0, error::not_confirmed},
               attempt{call::write_schedule, 1, EPERM,
                       error::permission_denied},
               attempt{call::write_schedule, 1, 0, error::not_confirmed},
           }) {
        heal();
        fail(a.where, a.code, a.nth);
        auto result = config.apply("rt");
        heal();
        expect(result.failure == a.expected && result.native == a.code &&
               !result.restore)
            << "call" << static_cast<int>(a.where) << "number" << a.nth;
        auto after = threads::current();
        cpu_set_t now{};
        expect(::sched_getaffinity(0, sizeof now, &now) == 0);
        expect(!after.native && !std::strcmp(after.name, before.name) &&
               CPU_EQUAL(&mask, &now) && after.policy == before.policy &&
               after.priority == before.priority)
            << "left behind after call" << static_cast<int>(a.where);
      }
      // The readback of the scheduling itself, behind a change that pretends
      // to have worked, so that this needs no permission.
      for (auto where : {call::read_policy, call::read_priority}) {
        fail(call::write_schedule, 0);
        fail(where, EIO, 2);
        auto result = config.apply("rt");
        heal();
        expect(result.failure == error::system && result.native == EIO &&
               !result.restore);
        auto after = threads::current();
        cpu_set_t now{};
        expect(::sched_getaffinity(0, sizeof now, &now) == 0);
        expect(!std::strcmp(after.name, before.name) &&
               CPU_EQUAL(&mask, &now) && after.policy == before.policy &&
               after.priority == before.priority);
      }
      for (auto where : {call::read_policy, call::read_priority}) {
        fail(where, EIO);
        expect(threads::current().native == EIO);
      }
    }).join();
  };

  "a failed undo is reported next to its cause"_test = [] {
    threads::configuration config;
    expect(load(config, R"([{"name":"rt","fifo":1,"core":)" +
                            std::to_string(::sched_getcpu()) + "}]") ==
           error::none);
    struct undo {
      call where;
      int nth;
    };
    for (auto u : {undo{call::write_name, 2}, undo{call::write_mask, 2}})
      std::thread([&] {
        fail(call::write_schedule, EPERM);
        fail(u.where, EIO, u.nth);
        auto result = config.apply("rt");
        expect(result.failure == error::permission_denied &&
               result.native == EPERM && result.restore == EIO);
      }).join();
    // apply() reads the mask before the change, after it and after the undo.
    for (int code : {EIO, 0})
      std::thread([&] {
        fail(call::write_schedule, EPERM);
        fail(call::read_mask, code, 3);
        auto result = config.apply("rt");
        expect(result.failure == error::permission_denied &&
               result.native == EPERM &&
               result.restore == (code ? code : EINVAL))
            << code << result.restore;
      }).join();
    std::thread([&] {
      auto const before = threads::current();
      fail(call::write_schedule, 0, 1, EIO);
      auto result = config.apply("rt");
      expect(result.failure == error::not_confirmed && result.restore == EIO);
      // The other steps are undone all the same.
      expect(!std::strcmp(threads::current().name, before.name) &&
             threads::current().core == before.core);
    }).join();
  };

  "settings that a profile leaves out are not even read"_test = [] {
    threads::configuration config;
    expect(load(config, R"([{"name":"plain"}])") == error::none);
    std::thread([&] {
      for (auto c : {call::read_mask, call::write_mask, call::read_policy,
                     call::read_priority, call::write_schedule})
        fail(c, EIO);
      expect(config.apply("plain").failure == error::none);
    }).join();
  };

#elif defined(__APPLE__)
  "Darwin refuses a fixed core and a FIFO priority"_test = [] {
    threads::configuration config;
    expect(load(config, R"([{"name":"a","core":0}])") == error::unsupported);
    expect(load(config, R"([{"name":"a"},{"name":"b","fifo":1}])") ==
           error::unsupported);
  };

  "a QoS class or a time budget is checked at load"_test = [] {
    threads::configuration config;
    for (
        auto bad :
        {R"([{"name":"a","qos":"urgent"}])",
         R"([{"name":"a","qos":"utility","realtime":{"computation_ns":1000000,"constraint_ns":2000000}}])",
         R"([{"name":"a","realtime":{}}])",
         R"([{"name":"a","realtime":{"computation_ns":1000000}}])",
         R"([{"name":"a","realtime":{"constraint_ns":2000000}}])",
         R"([{"name":"a","realtime":{"computation_ns":3000000,"constraint_ns":2000000}}])",
         R"([{"name":"a","realtime":{"period_ns":1000000,"computation_ns":1000000,"constraint_ns":2000000}}])"})
      expect(load(config, bad) == error::bad_priority) << bad;
    expect(
        load(
            config,
            R"([{"name":"a","realtime":{"computation_ns":1,"computation_ns":1}}])") ==
        error::bad_json);
    for (auto good : {"background", "utility", "default", "user_initiated",
                      "user_interactive"})
      expect(load(config, R"([{"name":"a","qos":")" + std::string(good) +
                              R"("}])") == error::none)
          << good;
  };

  "a QoS class is set, confirmed and undone"_test = [] {
    threads::configuration config;
    expect(load(config, R"([{"name":"q","qos":"utility"}])") == error::none);
    std::thread([&] {
      auto const before = threads::current();
      fail(call::write_quality, EIO);
      auto result = config.apply("q");
      expect(result.failure == error::system && result.native == EIO &&
             !result.restore);
      // Code 0 pretends that the change worked.
      fail(call::write_quality, 0);
      result = config.apply("q");
      expect(result.failure == error::not_confirmed && !result.restore);
      auto after = threads::current();
      expect(after.quality == before.quality &&
             !std::strcmp(after.name, before.name));
      expect(config.apply("q").failure == error::none);
      after = threads::current();
      expect(!after.native && after.quality == QOS_CLASS_UTILITY &&
             ::qos_class_self() == QOS_CLASS_UTILITY &&
             !after.budget.computation_ns);
    }).join();
    std::thread([&] {
      // The class is really set here, so only the undo can bring the old one
      // and its relative priority back.
      expect(::pthread_set_qos_class_self_np(QOS_CLASS_USER_INITIATED, -3) ==
             0);
      fail(call::read_quality, EIO);
      auto result = config.apply("q");
      expect(result.failure == error::system && result.native == EIO &&
             !result.restore);
      fail(call::confirm_quality, 0);
      result = config.apply("q");
      expect(result.failure == error::not_confirmed && !result.restore);
      qos_class_t kind{};
      int relative{};
      expect(::pthread_get_qos_class_np(::pthread_self(), &kind, &relative) ==
                 0 &&
             kind == QOS_CLASS_USER_INITIATED && relative == -3)
          << static_cast<int>(kind) << relative;
      // A thread cannot go back to having no class, and the result says so.
      fail(call::read_quality, 0);
      fail(call::confirm_quality, 0);
      result = config.apply("q");
      expect(result.failure == error::not_confirmed && result.restore == EINVAL)
          << result.restore;
    }).join();
    std::thread([&] {
      // This call takes a thread out of the QoS system for good.
      sched_param param{};
      int policy{};
      expect(::pthread_getschedparam(::pthread_self(), &policy, &param) == 0 &&
             ::pthread_setschedparam(::pthread_self(), policy, &param) == 0);
      auto const before = threads::current();
      auto result = config.apply("q");
      expect(result.failure == error::permission_denied &&
             result.native == EPERM && !result.restore);
      expect(!std::strcmp(threads::current().name, before.name));
    }).join();
  };

  "a time budget is set, confirmed and undone"_test = [] {
    threads::configuration config;
    expect(
        load(
            config,
            R"([{"name":"rt","realtime":{"period_ns":10000000,"computation_ns":1000000,"constraint_ns":4000000}},
                {"name":"free","realtime":{"computation_ns":1000000,"constraint_ns":2000000}},
                {"name":"tiny","realtime":{"computation_ns":1000,"constraint_ns":2000}}])") ==
        error::none);
    std::thread([&] {
      expect(config.apply("rt").failure == error::none);
      auto actual = threads::current();
      thread_time_constraint_policy_data_t policy{};
      mach_msg_type_number_t count = THREAD_TIME_CONSTRAINT_POLICY_COUNT;
      boolean_t defaults = false;
      expect(::thread_policy_get(::pthread_mach_thread_np(::pthread_self()),
                                 THREAD_TIME_CONSTRAINT_POLICY,
                                 reinterpret_cast<thread_policy_t>(&policy),
                                 &count, &defaults) == KERN_SUCCESS &&
             !defaults);
      mach_timebase_info_data_t base{};
      expect(::mach_timebase_info(&base) == KERN_SUCCESS);
      auto ns = [&](unsigned long long ticks) {
        return ticks * base.numer / base.denom;
      };
      std::printf("time budget: period %llu computation %llu constraint %llu\n",
                  ns(policy.period), ns(policy.computation),
                  ns(policy.constraint));
      // The kernel raises the computation to half of the constraint.
      expect(ns(policy.period) == 10000000 &&
             ns(policy.computation) == 2000000 &&
             ns(policy.constraint) == 4000000);
      expect(!actual.native && !actual.quality &&
             actual.budget.period_ns == 10000000 &&
             actual.budget.computation_ns == 2000000 &&
             actual.budget.constraint_ns == 4000000);
    }).join();
    std::thread([&] {
      expect(config.apply("free").failure == error::none);
      expect(threads::current().budget.period_ns == 0 &&
             threads::current().budget.computation_ns == 1000000);
      // Other code can set a period that is too long for 32 bits of ns.
      mach_timebase_info_data_t base{};
      expect(::mach_timebase_info(&base) == KERN_SUCCESS);
      thread_time_constraint_policy_data_t slow{
          0xffffffff, 1000000 * base.denom / base.numer,
          2000000 * base.denom / base.numer, true};
      expect(::thread_policy_set(::pthread_mach_thread_np(::pthread_self()),
                                 THREAD_TIME_CONSTRAINT_POLICY,
                                 reinterpret_cast<thread_policy_t>(&slow),
                                 THREAD_TIME_CONSTRAINT_POLICY_COUNT) ==
             KERN_SUCCESS);
      expect(threads::current().budget.period_ns ==
             0xffffffffull * base.numer / base.denom);
    }).join();
    std::thread([&] {
      auto const before = threads::current();
      // Below the limit of the kernel, which has no public value.
      auto result = config.apply("tiny");
      expect(result.failure == error::bad_priority &&
             result.native == KERN_INVALID_ARGUMENT && !result.restore);
      fail(call::write_budget, KERN_FAILURE);
      result = config.apply("rt");
      expect(result.failure == error::system && result.native == KERN_FAILURE &&
             !result.restore);
      fail(call::read_budget, KERN_FAILURE);
      result = config.apply("rt");
      expect(result.failure == error::system && result.native == KERN_FAILURE);
      auto after = threads::current();
      expect(after.quality == before.quality &&
             !std::strcmp(after.name, before.name) &&
             !after.budget.computation_ns);
      fail(call::read_budget, KERN_FAILURE);
      expect(threads::current().native == KERN_FAILURE);
    }).join();
    std::thread([&] {
      // The budget itself can be undone, the lost QoS class cannot.
      fail(call::read_budget, 0, 2);
      auto result = config.apply("rt");
      expect(result.failure == error::not_confirmed && result.restore == EPERM);
      expect(!threads::current().budget.computation_ns);
    }).join();
    for (boolean_t timeshare : {false, true})
      std::thread([&] {
        // The undo returns to the mode that the thread had, fixed or not.
        auto const self = ::pthread_mach_thread_np(::pthread_self());
        thread_extended_policy_data_t mode{timeshare};
        expect(::thread_policy_set(self, THREAD_EXTENDED_POLICY,
                                   reinterpret_cast<thread_policy_t>(&mode),
                                   THREAD_EXTENDED_POLICY_COUNT) ==
               KERN_SUCCESS);
        fail(call::read_mode, KERN_FAILURE);
        auto result = config.apply("rt");
        expect(result.failure == error::system &&
               result.native == KERN_FAILURE && !result.restore);
        fail(call::read_budget, 0, 2);
        expect(config.apply("rt").failure == error::not_confirmed);
        mode.timeshare = !timeshare;
        mach_msg_type_number_t count = THREAD_EXTENDED_POLICY_COUNT;
        boolean_t defaults = false;
        expect(::thread_policy_get(self, THREAD_EXTENDED_POLICY,
                                   reinterpret_cast<thread_policy_t>(&mode),
                                   &count, &defaults) == KERN_SUCCESS &&
               !defaults && mode.timeshare == timeshare);
      }).join();
  };
#endif
};
}  // namespace

int main() {}
