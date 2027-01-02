#include "cpp-core/automation/process.hpp"

#include <fcntl.h>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

extern char** environ;

namespace cpp_core::automation {
namespace {

auto close_fd(int& fd) -> void {
  if (fd >= 0) {
    ::close(fd);
    fd = -1;
  }
}

auto set_cloexec(int fd) -> void {
  int flags = ::fcntl(fd, F_GETFD);
  if (flags >= 0) {
    ::fcntl(fd, F_SETFD, flags | FD_CLOEXEC);
  }
}

auto append_read(int fd, std::string& into, bool tee, int tee_fd) -> bool {
  char buf[4096];
  ssize_t n = ::read(fd, buf, sizeof(buf));
  if (n > 0) {
    into.append(buf, static_cast<std::size_t>(n));
    if (tee) {
      ssize_t off = 0;
      while (off < n) {
        ssize_t w =
            ::write(tee_fd, buf + off, static_cast<std::size_t>(n - off));
        if (w < 0) {
          if (errno == EINTR) {
            continue;
          }
          break;
        }
        off += w;
      }
    }
    return true;
  }
  return n < 0 && errno == EINTR;
}

auto wait_status(int status) -> int {
  if (WIFEXITED(status)) {
    return WEXITSTATUS(status);
  }
  if (WIFSIGNALED(status)) {
    return 128 + WTERMSIG(status);
  }
  return 1;
}

}  // namespace

auto find_in_path(std::string_view exe) -> std::optional<std::string> {
  if (exe.find('/') != std::string_view::npos) {
    if (::access(std::string{exe}.c_str(), X_OK) == 0) {
      return std::string{exe};
    }
    return std::nullopt;
  }
  char const* path = std::getenv("PATH");
  if (path == nullptr) {
    path = "/usr/bin:/bin";
  }
  std::string_view rest{path};
  while (!rest.empty()) {
    auto colon = rest.find(':');
    auto dir = rest.substr(0, colon);
    std::string candidate =
        (dir.empty() ? std::string{"."} : std::string{dir}) + "/" +
        std::string{exe};
    if (::access(candidate.c_str(), X_OK) == 0) {
      return candidate;
    }
    if (colon == std::string_view::npos) {
      break;
    }
    rest.remove_prefix(colon + 1);
  }
  return std::nullopt;
}

void exec_or_exit(std::vector<std::string> const& argv) {
  if (argv.empty()) {
    std::_Exit(127);
  }
  std::vector<char*> cargv;
  cargv.reserve(argv.size() + 1);
  for (auto const& arg : argv) {
    cargv.push_back(const_cast<char*>(arg.c_str()));
  }
  cargv.push_back(nullptr);
  ::execvp(cargv[0], cargv.data());
  std::_Exit(127);
}

auto run(process_spec const& spec) -> process_result {
  process_result result;
  if (spec.argv.empty()) {
    result.exit_code = 127;
    return result;
  }

  int out_pipe[2] = {-1, -1};
  int err_pipe[2] = {-1, -1};
  int in_pipe[2] = {-1, -1};
  bool capture = !spec.inherit_stdio;
  if (spec.stdin_str && ::pipe(in_pipe) != 0) {
    result.exit_code = 127;
    return result;
  }
  if (spec.stdin_str) {
    set_cloexec(in_pipe[0]);
    set_cloexec(in_pipe[1]);
  }
  if (capture) {
    if (::pipe(out_pipe) != 0) {
      result.exit_code = 127;
      return result;
    }
    set_cloexec(out_pipe[0]);
    set_cloexec(out_pipe[1]);
    if (!spec.merge_stderr_to_stdout) {
      if (::pipe(err_pipe) != 0) {
        close_fd(out_pipe[0]);
        close_fd(out_pipe[1]);
        result.exit_code = 127;
        return result;
      }
      set_cloexec(err_pipe[0]);
      set_cloexec(err_pipe[1]);
    }
  }

  pid_t pid = ::fork();
  if (pid < 0) {
    close_fd(out_pipe[0]);
    close_fd(out_pipe[1]);
    close_fd(err_pipe[0]);
    close_fd(err_pipe[1]);
    close_fd(in_pipe[0]);
    close_fd(in_pipe[1]);
    result.exit_code = 127;
    return result;
  }

  if (pid == 0) {
    ::setpgid(0, 0);
    if (spec.stdin_str) {
      ::dup2(in_pipe[0], STDIN_FILENO);
      close_fd(in_pipe[0]);
      close_fd(in_pipe[1]);
    }
    if (spec.cwd) {
      if (::chdir(spec.cwd->c_str()) != 0) {
        std::_Exit(127);
      }
    }
    for (auto const& name : spec.unset_env) {
      ::unsetenv(name.c_str());
    }
    for (auto const& [key, value] : spec.set_env) {
      ::setenv(key.c_str(), value.c_str(), 1);
    }
    if (capture) {
      ::dup2(out_pipe[1], STDOUT_FILENO);
      if (spec.merge_stderr_to_stdout) {
        ::dup2(out_pipe[1], STDERR_FILENO);
      } else {
        ::dup2(err_pipe[1], STDERR_FILENO);
      }
      close_fd(out_pipe[0]);
      close_fd(out_pipe[1]);
      close_fd(err_pipe[0]);
      close_fd(err_pipe[1]);
    }
    std::vector<char*> cargv;
    cargv.reserve(spec.argv.size() + 1);
    for (auto const& arg : spec.argv) {
      cargv.push_back(const_cast<char*>(arg.c_str()));
    }
    cargv.push_back(nullptr);
    ::execvp(cargv[0], cargv.data());
    std::_Exit(127);
  }

  ::setpgid(pid, pid);
  close_fd(out_pipe[1]);
  close_fd(err_pipe[1]);
  close_fd(in_pipe[0]);
  std::size_t stdin_off = 0;
  bool in_open = in_pipe[1] >= 0;
  if (in_open) {
    int flags = ::fcntl(in_pipe[1], F_GETFL);
    if (flags >= 0) {
      ::fcntl(in_pipe[1], F_SETFL, flags | O_NONBLOCK);
    }
  }
  auto const* stdin_data = spec.stdin_str ? spec.stdin_str->data() : "";
  auto stdin_size = spec.stdin_str ? spec.stdin_str->size() : 0;

  struct sigaction ignore_pipe{};
  struct sigaction previous_pipe{};
  ignore_pipe.sa_handler = SIG_IGN;
  ::sigemptyset(&ignore_pipe.sa_mask);
  ::sigaction(SIGPIPE, &ignore_pipe, &previous_pipe);

  auto const started = std::chrono::steady_clock::now();
  auto remaining_ms = [&]() -> int {
    if (!spec.timeout) {
      return 200;
    }
    auto elapsed = std::chrono::steady_clock::now() - started;
    auto left = *spec.timeout -
                std::chrono::duration_cast<std::chrono::milliseconds>(elapsed);
    if (left.count() <= 0) {
      return 0;
    }
    return left.count() < 200 ? static_cast<int>(left.count()) : 200;
  };
  auto expired = [&]() -> bool { return spec.timeout && remaining_ms() == 0; };
  auto stop_child = [&]() {
    ::kill(-pid, SIGTERM);
    for (int i = 0; i < 10; ++i) {
      int status = 0;
      pid_t waited = ::waitpid(pid, &status, WNOHANG);
      if (waited == pid) {
        return status;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds{20});
    }
    ::kill(-pid, SIGKILL);
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0) {
      if (errno != EINTR) {
        break;
      }
    }
    return status;
  };

  if (capture || in_open) {
    bool out_open = capture && out_pipe[0] >= 0;
    bool err_open = capture && err_pipe[0] >= 0;
    while (out_open || err_open || in_open) {
      if (expired()) {
        result.timed_out = true;
        break;
      }
      pollfd fds[3];
      int nfds = 0;
      int out_idx = -1;
      int err_idx = -1;
      int in_idx = -1;
      if (out_open) {
        out_idx = nfds;
        fds[nfds++] = pollfd{out_pipe[0], POLLIN, 0};
      }
      if (err_open) {
        err_idx = nfds;
        fds[nfds++] = pollfd{err_pipe[0], POLLIN, 0};
      }
      if (in_open) {
        in_idx = nfds;
        fds[nfds++] = pollfd{in_pipe[1], POLLOUT, 0};
      }
      int pr = ::poll(fds, static_cast<nfds_t>(nfds), remaining_ms());
      if (pr < 0 && errno != EINTR) {
        break;
      }
      if (pr == 0 && expired()) {
        result.timed_out = true;
        break;
      }
      if (out_open && (fds[out_idx].revents & (POLLIN | POLLHUP | POLLERR))) {
        if (!append_read(out_pipe[0], result.stdout_str, spec.tee_stdio,
                         STDOUT_FILENO) &&
            (fds[out_idx].revents & (POLLHUP | POLLERR))) {
          close_fd(out_pipe[0]);
          out_open = false;
        } else if (fds[out_idx].revents & POLLHUP) {
          // drain remaining
          while (append_read(out_pipe[0], result.stdout_str, spec.tee_stdio,
                             STDOUT_FILENO)) {
          }
          close_fd(out_pipe[0]);
          out_open = false;
        }
      }
      if (err_open && (fds[err_idx].revents & (POLLIN | POLLHUP | POLLERR))) {
        if (!append_read(err_pipe[0], result.stderr_str, spec.tee_stdio,
                         STDERR_FILENO) &&
            (fds[err_idx].revents & (POLLHUP | POLLERR))) {
          close_fd(err_pipe[0]);
          err_open = false;
        } else if (fds[err_idx].revents & POLLHUP) {
          while (append_read(err_pipe[0], result.stderr_str, spec.tee_stdio,
                             STDERR_FILENO)) {
          }
          close_fd(err_pipe[0]);
          err_open = false;
        }
      }
      if (in_open && (fds[in_idx].revents & (POLLOUT | POLLERR | POLLHUP))) {
        if (stdin_off < stdin_size) {
          ssize_t n = ::write(in_pipe[1], stdin_data + stdin_off,
                              stdin_size - stdin_off);
          if (n > 0) {
            stdin_off += static_cast<std::size_t>(n);
          } else if (n < 0 && errno != EAGAIN && errno != EINTR) {
            close_fd(in_pipe[1]);
            in_open = false;
          }
        }
        if (in_open && stdin_off >= stdin_size) {
          close_fd(in_pipe[1]);
          in_open = false;
        }
      }
    }
    close_fd(out_pipe[0]);
    close_fd(err_pipe[0]);
    close_fd(in_pipe[1]);
  }

  int status = 0;
  if (result.timed_out) {
    status = stop_child();
    ::sigaction(SIGPIPE, &previous_pipe, nullptr);
    result.exit_code = 124;
    return result;
  }
  while (true) {
    pid_t waited = ::waitpid(pid, &status, spec.timeout ? WNOHANG : 0);
    if (waited == pid) {
      break;
    }
    if (waited < 0 && errno != EINTR) {
      ::sigaction(SIGPIPE, &previous_pipe, nullptr);
      result.exit_code = 127;
      return result;
    }
    if (expired()) {
      result.timed_out = true;
      status = stop_child();
      ::sigaction(SIGPIPE, &previous_pipe, nullptr);
      result.exit_code = 124;
      return result;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds{20});
  }
  ::sigaction(SIGPIPE, &previous_pipe, nullptr);
  result.exit_code = wait_status(status);
  return result;
}

}  // namespace cpp_core::automation
