// macOS only. A library with these entries, linked to a program, replaces the
// two functions in every library of that program when it starts. So the jump
// also reaches the clocks inside libstdc++ and libc++. The system clock and
// other processes stay as they are.
#include <sys/time.h>
#include <time.h>

#include <atomic>

extern std::atomic<long> wall_clock_jump;
std::atomic<long> wall_clock_jump{};

namespace {
int day_time(timeval* out, void* zone) {
  int result = ::gettimeofday(out, zone);
  if (!result && out) out->tv_sec += wall_clock_jump;
  return result;
}

int clock_time(clockid_t id, timespec* out) {
  int result = ::clock_gettime(id, out);
  if (!result && id == CLOCK_REALTIME) out->tv_sec += wall_clock_jump;
  return result;
}

template <class Function>
struct entry {
  Function* replacement;
  Function* original;
};
[[gnu::used, gnu::section("__DATA,__interpose")]]
constinit entry<int(timeval*, void*)> const day_entry{day_time, ::gettimeofday};
[[gnu::used, gnu::section("__DATA,__interpose")]]
constinit entry<int(clockid_t, timespec*)> const clock_entry{clock_time,
                                                             ::clock_gettime};
}  // namespace
