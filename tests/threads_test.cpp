import com.rsm.threads;

#include <pthread.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <ut/ut.hpp>
#ifdef __linux__
#include <sched.h>

// Fail only the selected operation on this disposable worker.
enum class fault {
  none,
  read_name,
  write_name,
  read_mask,
  write_mask,
  restore
};
thread_local fault refuse{};
extern "C" {
int __real_pthread_getname_np(pthread_t, char*, size_t);
int __real_pthread_setname_np(pthread_t, char const*);
int __real_sched_getaffinity(pid_t, size_t, cpu_set_t*);
int __real_sched_setaffinity(pid_t, size_t, cpu_set_t const*);
int __wrap_pthread_getname_np(pthread_t id, char* s, size_t n) {
  return refuse == fault::read_name ? EIO : __real_pthread_getname_np(id, s, n);
}
int __wrap_pthread_setname_np(pthread_t id, char const* s) {
  return refuse == fault::write_name ? EIO : __real_pthread_setname_np(id, s);
}
int __wrap_sched_getaffinity(pid_t id, size_t n, cpu_set_t* mask) {
  if (refuse == fault::read_mask) {
    errno = EIO;
    return -1;
  }
  return __real_sched_getaffinity(id, n, mask);
}
int __wrap_sched_setaffinity(pid_t id, size_t n, cpu_set_t const* mask) {
  if (refuse == fault::write_mask || refuse == fault::restore) {
    if (refuse == fault::restore) refuse = fault::write_name;
    errno = EPERM;
    return -1;
  }
  return __real_sched_setaffinity(id, n, mask);
}
}
#endif

namespace {
using namespace ut;
namespace threads = com::rsm::threads;
using threads::error;

// The file disappears before any worker starts.
auto load(threads::configuration& config, std::string const& json) {
  char path[] = "threads-XXXXXX";
  int fd = ::mkstemp(path);
  expect(fd >= 0);
  expect(::write(fd, json.data(), json.size()) ==
         static_cast<ssize_t>(json.size()));
  expect(::close(fd) == 0);
  auto result = config.load(path);
  expect(::unlink(path) == 0);
  return result.failure;
}

suite thread_tests = [] {
  "the entire startup file must be valid before any thread starts"_test = [] {
    threads::configuration config;
    expect(config.load(nullptr).failure == error::file);
    expect(config.load("missing-directory/file").failure == error::file);
    expect(load(config, R"([{"name":"a"},{"name":"a"}])") ==
           error::duplicate_name);
    for (auto json :
         {R"([{"name":"a","name":"b"}])", R"([{"name":"a","core":null}])", "",
          "[]", "[{}]", R"([{"name":"a"},{}])", R"([{"name":"a\u0000b"}])",
          R"([{"name":"a","typo":1}])", R"([{"name":"a"}]junk)",
          R"([{"name":"a","core":-1}])", R"([{"name":"a","core":0.5}])",
          R"([{"name":"a","core":4294967296}])", R"([{"name":""}])",
          "[{\"name\":\"\xff\"}]"}) {
      expect(load(config, json) != error::none);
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

  "a native error cannot silently leave a new name or affinity"_test = [] {
    threads::configuration config;
    auto json =
        R"([{"name":"pin","core":)" + std::to_string(::sched_getcpu()) + "}]";
    expect(load(config, json) == error::none);
    std::thread([&] {
      auto before = threads::current();
      for (auto f : {fault::read_name, fault::write_name, fault::read_mask}) {
        refuse = f;
        auto result = config.apply("pin");
        expect(result.failure == error::system && result.native == EIO);
        if (f != fault::write_name) expect(threads::current().native == EIO);
      }
      refuse = fault::write_mask;
      auto denied = config.apply("pin");
      expect(denied.failure == error::permission_denied &&
             denied.native == EPERM);
      expect(std::strcmp(threads::current().name, before.name) == 0);
      refuse = fault::restore;
      expect(config.apply("pin").failure == error::restore_failed);
    }).join();
  };

#elif defined(__APPLE__)
  "Darwin explicitly rejects a fixed core"_test = [] {
    threads::configuration config;
    expect(load(config, R"([{"name":"a","core":0}])") == error::unsupported);
  };
#endif
};
}  // namespace

int main() {}
