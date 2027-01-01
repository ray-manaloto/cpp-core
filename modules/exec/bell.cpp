module;
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/un.h>

#include <atomic>
#include <cerrno>
#include <cstring>

module com.rsm.exec;

namespace com::rsm::exec::bell {
namespace {

#ifdef __APPLE__
// A full reader of datagrams gives ENOBUFS here instead of EAGAIN.
auto takes_datagrams(int socket) noexcept -> bool {
  int kind{};
  ::socklen_t size = sizeof(kind);
  return !::getsockopt(socket, SOL_SOCKET, SO_TYPE, &kind, &size) &&
         kind == SOCK_DGRAM;
}
#else
// Linux refuses a datagram once the sender's unread bytes reach its send
// buffer. sock_alloc_send_pskb() compares the same two numbers.
auto has_room(int socket) noexcept -> bool {
  int unread{}, limit{};
  ::socklen_t size = sizeof(limit);
  return !::ioctl(socket, TIOCOUTQ, &unread) &&
         !::getsockopt(socket, SOL_SOCKET, SO_SNDBUF, &limit, &size) &&
         unread < limit;
}
#endif

// Without an address the socket is connected.
auto send_ring(int socket, ::sockaddr_un const* to, unsigned retries) noexcept
    -> delivery {
  [[maybe_unused]] bool had_room = false;
  for (;;) {
#ifdef __APPLE__
    // MSG_DONTWAIT alone can still wait for space in a full local stream.
    // A duplicate shares the status flags, so never change them here.
    int mode = ::fcntl(socket, F_GETFL);
    if (mode < 0 || !(mode & O_NONBLOCK)) return delivery::failed;
#endif
    // MSG_NOSIGNAL was tested on macOS 27.3.1. Earlier releases are untested.
    constexpr int flags = MSG_DONTWAIT | MSG_NOSIGNAL;
    auto n = to ? ::sendto(socket, "w", 1, flags,
                           reinterpret_cast<::sockaddr const*>(to), sizeof(*to))
                : ::send(socket, "w", 1, flags);
    if (n == 1) return delivery::sent;
    if (n >= 0) return delivery::failed;
    if (errno == EINTR && retries) {
      --retries;
      continue;
    }
#ifdef __APPLE__
    if (errno == ENOBUFS)
      return takes_datagrams(socket) ? delivery::full : delivery::failed;
#endif
    if (errno != EAGAIN && errno != EWOULDBLOCK) return delivery::failed;
    if (!to) return delivery::full;
#ifdef __APPLE__
    return delivery::not_known;
#else
    // With room in our own buffer, a second refusal comes from the reader.
    if (had_room) return delivery::full;
    if (!has_room(socket)) return delivery::not_known;
    had_room = true;
#endif
  }
}

}  // namespace

auto ring(int writer, unsigned retries) noexcept -> delivery {
  return send_ring(writer, nullptr, retries);
}

auto ring_path(int sender, char const* path, unsigned retries) noexcept
    -> delivery {
  ::sockaddr_un to{};
  auto const length = path ? ::strnlen(path, sizeof(to.sun_path)) : 0;
  if (!length || length == sizeof(to.sun_path)) return delivery::failed;
  to.sun_family = AF_UNIX;
  std::memcpy(to.sun_path, path, length);
  return send_ring(sender, &to, retries);
}

auto notify_all(void* list, unsigned capacity, lookup read,
                unsigned retries) noexcept -> bool {
  if (!read) return false;
  // Paired with the fence between arming the wait and checking for news.
  std::atomic_thread_fence(std::memory_order_seq_cst);
  bool complete = true;
  for (unsigned i = 0; i < capacity; ++i) {
    auto const t = read(list, i);
    if (!t.flag && !t.life && t.writer == -1 && !t.path) continue;
    if (!t.flag || !t.life || t.life > 0xffffff || t.writer < 0) {
      complete = false;
      continue;
    }
    auto const idle = static_cast<unsigned long long>(t.life) << 40;
    auto flag = std::atomic_ref(*t.flag);
    auto armed = flag.load(std::memory_order_acquire);
    if (armed == idle) continue;
    if ((armed >> 40) != t.life) {
      complete = false;
      continue;
    }
    auto const got =
        t.path ? ring_path(t.writer, t.path, retries) : ring(t.writer, retries);
    if (got != delivery::sent && got != delivery::full) {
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
