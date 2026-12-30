module;

#include <atomic>
#include <cerrno>

#ifdef CPP_CORE_EXEC_ADDRESS_WAIT
#if defined(__linux__)
#include <linux/futex.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#elif defined(__APPLE__)
#include <os/os_sync_wait_on_address.h>
#else
#error "Shared address waits require Linux or macOS"
#endif
#endif

module com.rsm.exec;

#if defined(CPP_CORE_EXEC_ADDRESS_WAIT) && defined(__APPLE__) && \
    !defined(__clang__)
extern "C" decltype(os_sync_wait_on_address_with_timeout)
    os_sync_wait_on_address_with_timeout __attribute__((weak_import));
extern "C" decltype(os_sync_wake_by_address_any) os_sync_wake_by_address_any
    __attribute__((weak_import));
#endif

namespace com::rsm::exec::address {

namespace {
constexpr unsigned idle = 0, armed = 1, changed = 2;
static_assert(sizeof(unsigned) == 4 &&
              std::atomic_ref<unsigned>::is_always_lock_free);
static_assert(std::atomic_ref<unsigned>::required_alignment <=
              alignof(unsigned));

auto park(unsigned& word, long long ns) noexcept -> wait_result {
#if defined(CPP_CORE_EXEC_ADDRESS_WAIT) && defined(__linux__)
  timespec timeout{ns / 1'000'000'000, ns % 1'000'000'000};
  if (::syscall(SYS_futex, &word, FUTEX_WAIT, armed, &timeout, nullptr, 0) ==
          0 ||
      errno == EAGAIN)
    return wait_result::ready;
#elif defined(CPP_CORE_EXEC_ADDRESS_WAIT) && defined(__APPLE__)
#ifdef __clang__
  if (__builtin_available(macOS 14.4, *)) {
#else
  if (available()) {
#endif
    if (::os_sync_wait_on_address_with_timeout(
            &word, armed, sizeof(word), OS_SYNC_WAIT_ON_ADDRESS_SHARED,
            OS_CLOCK_MACH_ABSOLUTE_TIME, ns) >= 0)
      return wait_result::ready;
    // Darwin can fail to copy a valid word if its page is no longer resident.
    // Touch it once and let the caller recheck within its original deadline.
    if (errno == EFAULT) {
      (void)std::atomic_ref(word).load(std::memory_order_relaxed);
      return wait_result::ready;
    }
  } else {
    return wait_result::unavailable;
  }
#else
  return wait_result::unavailable;
#endif
  if (errno == EINTR) return wait_result::ready;
  if (errno == ETIMEDOUT) return wait_result::timed_out;
  return wait_result::failed;
}
}  // namespace

auto available() noexcept -> bool {
#ifndef CPP_CORE_EXEC_ADDRESS_WAIT
  return false;
#elif defined(__APPLE__) && !defined(__clang__)
  return os_sync_wait_on_address_with_timeout && os_sync_wake_by_address_any;
#elif defined(__APPLE__)
  if (__builtin_available(macOS 14.4, *)) return true;
  return false;
#else
  return true;
#endif
}

auto wait(unsigned& word, void* context, loop::check check,
          long long timeout_ns) noexcept -> wait_result {
  if (!available()) return wait_result::unavailable;
  if (!check || timeout_ns <= 0) return wait_result::failed;
  auto flag = std::atomic_ref(word);
  unsigned expected = idle;
  if (!flag.compare_exchange_strong(expected, armed, std::memory_order_release))
    return wait_result::busy;
  std::atomic_thread_fence(std::memory_order_seq_cst);
  auto result = check(context) ? wait_result::ready : park(word, timeout_ns);
  flag.store(idle, std::memory_order_release);
  return result;
}

auto wake(unsigned& word) noexcept -> wake_result {
  if (!available()) return wake_result::unavailable;
  std::atomic_thread_fence(std::memory_order_seq_cst);
  unsigned expected = armed;
  // Change the value before waking so an about-to-park reader cannot sleep.
  // A prior publisher may have stopped here. Every publisher seeing changed
  // must still wake the reader, until that reader resets the word.
  if (!std::atomic_ref(word).compare_exchange_strong(expected, changed)) {
    if (expected == idle) return wake_result::idle;
    if (expected != changed) return wake_result::failed;
  }
#if defined(CPP_CORE_EXEC_ADDRESS_WAIT) && defined(__linux__)
  auto n = ::syscall(SYS_futex, &word, FUTEX_WAKE, 1, nullptr, nullptr, 0);
  if (n >= 0) return n ? wake_result::sent : wake_result::idle;
#elif defined(CPP_CORE_EXEC_ADDRESS_WAIT) && defined(__APPLE__)
#ifdef __clang__
  if (__builtin_available(macOS 14.4, *)) {
#else
  if (available()) {
#endif
    if (::os_sync_wake_by_address_any(&word, sizeof(word),
                                      OS_SYNC_WAKE_BY_ADDRESS_SHARED) == 0)
      return wake_result::sent;
    if (errno == ENOENT) return wake_result::idle;
  }
#endif
  return wake_result::failed;
}

}  // namespace com::rsm::exec::address
