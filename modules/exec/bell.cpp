module;
#include <fcntl.h>
#include <sys/socket.h>

#include <atomic>
#include <cerrno>

module com.rsm.exec;

namespace com::rsm::exec::bell {

auto ring(int writer, unsigned retries) noexcept -> delivery {
  for (;;) {
#ifdef __APPLE__
    // MSG_DONTWAIT alone can still wait for space in a full local stream.
    // A duplicate shares the status flags, so never change them here.
    int mode = ::fcntl(writer, F_GETFL);
    if (mode < 0 || !(mode & O_NONBLOCK)) return delivery::failed;
#endif
    // MSG_NOSIGNAL was tested on macOS 27.3.1. Earlier releases are untested.
    auto n = ::send(writer, "w", 1, MSG_DONTWAIT | MSG_NOSIGNAL);
    if (n == 1) return delivery::sent;
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
      return delivery::full;
    if (n >= 0 || errno != EINTR || !retries) return delivery::failed;
    --retries;
  }
}

auto notify_all(void* list, unsigned capacity, lookup read,
                unsigned retries) noexcept -> bool {
  if (!read) return false;
  // Paired with the fence between arming the wait and checking for news.
  std::atomic_thread_fence(std::memory_order_seq_cst);
  bool complete = true;
  for (unsigned i = 0; i < capacity; ++i) {
    auto const t = read(list, i);
    if (!t.flag && !t.life && t.writer == -1) continue;
    if (!t.flag || !t.life || t.life > 0xffffff || t.writer < 0) {
      complete = false;
      continue;
    }
    auto const idle = static_cast<unsigned long long>(t.life) << 40;
    auto flag = std::atomic_ref(*t.flag);
    auto armed = flag.load(std::memory_order_acquire);
    if (armed == idle) continue;
    if ((armed >> 40) != t.life ||
        ring(t.writer, retries) == delivery::failed) {
      complete = false;
      continue;
    }
    // A receiver may already have consumed the wake and armed another
    // wait. Only acknowledge the exact lifetime and number we rang.
    if (!flag.compare_exchange_strong(armed, idle) && (armed >> 40) != t.life)
      complete = false;
  }
  return complete;
}

}  // namespace com::rsm::exec::bell
