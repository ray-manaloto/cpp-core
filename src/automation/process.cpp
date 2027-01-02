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
  bool capture = !spec.inherit_stdio;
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
    result.exit_code = 127;
    return result;
  }

  if (pid == 0) {
    ::setpgid(0, 0);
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

  auto const started = std::chrono::steady_clock::now();
  auto expired = [&]() -> bool {
    return spec.timeout &&
           std::chrono::steady_clock::now() - started >= *spec.timeout;
  };
  auto poll_ms = [&]() -> int {
    if (!spec.timeout) {
      return 200;
    }
    auto left =
        *spec.timeout - std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - started);
    if (left.count() <= 0) {
      return 0;
    }
    return left.count() < 200 ? static_cast<int>(left.count()) : 200;
  };
  auto stop_group = [&]() -> int {
    ::kill(-pid, SIGTERM);
    auto const term_deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds{200};
    int status = 0;
    while (std::chrono::steady_clock::now() < term_deadline) {
      pid_t waited = ::waitpid(pid, &status, WNOHANG);
      if (waited == pid) {
        ::kill(-pid, SIGKILL);
        return status;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds{10});
    }
    ::kill(-pid, SIGKILL);
    while (::waitpid(pid, &status, 0) < 0) {
      if (errno != EINTR) {
        break;
      }
    }
    return status;
  };

  if (capture) {
    bool out_open = out_pipe[0] >= 0;
    bool err_open = err_pipe[0] >= 0;
    while (out_open || err_open) {
      if (expired()) {
        result.timed_out = true;
        break;
      }
      pollfd fds[2];
      int nfds = 0;
      int out_idx = -1;
      int err_idx = -1;
      if (out_open) {
        out_idx = nfds;
        fds[nfds++] = pollfd{out_pipe[0], POLLIN, 0};
      }
      if (err_open) {
        err_idx = nfds;
        fds[nfds++] = pollfd{err_pipe[0], POLLIN, 0};
      }
      int pr = ::poll(fds, static_cast<nfds_t>(nfds), poll_ms());
      if (pr < 0 && errno != EINTR) {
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
    }
    close_fd(out_pipe[0]);
    close_fd(err_pipe[0]);
  }

  int status = 0;
  if (result.timed_out || expired()) {
    result.timed_out = true;
    stop_group();
    result.exit_code = 124;
    return result;
  }
  if (spec.timeout) {
    while (true) {
      pid_t waited = ::waitpid(pid, &status, WNOHANG);
      if (waited == pid) {
        result.exit_code = wait_status(status);
        return result;
      }
      if (waited < 0 && errno != EINTR) {
        result.exit_code = 127;
        return result;
      }
      if (expired()) {
        result.timed_out = true;
        stop_group();
        result.exit_code = 124;
        return result;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds{10});
    }
  }
  while (::waitpid(pid, &status, 0) < 0) {
    if (errno != EINTR) {
      result.exit_code = 127;
      return result;
    }
  }
  result.exit_code = wait_status(status);
  return result;
}

}  // namespace cpp_core::automation
