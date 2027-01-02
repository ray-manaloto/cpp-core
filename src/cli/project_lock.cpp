// C++ conversion of dotfiles-v2 tasks/lib/project-lock.sh
// take writes session state under --state DIR so release and retain can find
// it. Usage:
//   cpp-core-project-lock take --state DIR --host HOST --name NAME [--holder
//   PID] -- docker... cpp-core-project-lock release --state DIR
//   cpp-core-project-lock retain --state DIR
//   cpp-core-project-lock quiesce --state DIR

#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>  // NOLINT(build/c++17)
#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "cpp-core/automation/cli.hpp"
#include "cpp-core/automation/process.hpp"

namespace fs = std::filesystem;

static constexpr char kRemote[] = R"lock(umask 077
mkdir -p "$1" || exit 2
exec 9<>"$2" || exit 2
if ! flock -n 9; then printf 'BUSY %s\n' "$(cat "$2")"; exit 3; fi
if [ -L "$3" ]; then printf 'RETAINED %s\n' "$(readlink "$3")"; exit 4; fi
: >"$2"
printf '%s since %s %s\n' "$4" "$(date '+%Y-%m-%d %H:%M:%S %z')" "$5" >&9
echo LOCKED
while read -r cmd; do
	if [ "$cmd" = retain ]; then
		if ln -sT -- "$4" "$3"; then echo RETAINED_OK; else echo RETAIN_FAIL; fi
	fi
done
)lock";

static auto trim(std::string text) -> std::string {
  while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
    text.pop_back();
  }
  return text;
}

static auto read_file(fs::path const& path) -> std::string {
  std::ifstream in{path};
  return std::string((std::istreambuf_iterator<char>(in)),
                     std::istreambuf_iterator<char>());
}

static auto write_file(fs::path const& path, std::string const& text) -> void {
  std::ofstream out{path};
  out << text;
}

static auto alive(pid_t pid) -> bool {
  if (pid <= 0 || kill(pid, 0) != 0) {
    return false;
  }
  std::ifstream in{"/proc/" + std::to_string(pid) + "/stat"};
  std::string stat;
  std::getline(in, stat);
  auto rparen = stat.rfind(')');
  if (rparen == std::string::npos || rparen + 2 >= stat.size()) {
    return true;
  }
  return stat[rparen + 2] != 'Z';
}

static auto b64(std::string const& text) -> std::string {
  cpp_core::automation::process_spec spec;
  spec.argv = {"base64", "-w", "0"};
  spec.stdin_str = text;
  return trim(cpp_core::automation::run(spec).stdout_str);
}

static auto wait_reply(fs::path const& out, pid_t ssh,
                       std::vector<std::string> const& words) -> std::string {
  bool dead = false;
  for (int tries = 0; tries < 300; ++tries) {
    std::ifstream in{out};
    std::string line;
    while (std::getline(in, line)) {
      for (auto const& word : words) {
        if (line.starts_with(word)) {
          return line;
        }
      }
    }
    if (dead) {
      return {};
    }
    if (!alive(ssh)) {
      dead = true;
      continue;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
  }
  return {};
}

static auto mark_over_ssh(std::string const& host, std::string const& path,
                          std::string const& owner, int tries) -> bool {
  auto dir = fs::path{path}.parent_path().string();
  auto remote = "mkdir -p '" + dir + "' && { ln -sT -- '" + owner + "' '" +
                path + "' || test -L '" + path + "'; }";
  for (int n = 1; n <= tries; ++n) {
    cpp_core::automation::process_spec spec;
    spec.argv = {"ssh",
                 "-o",
                 "ControlPath=none",
                 "-o",
                 "BatchMode=yes",
                 "-o",
                 "ConnectTimeout=5",
                 "-o",
                 "ServerAliveInterval=3",
                 "-o",
                 "ServerAliveCountMax=2",
                 host,
                 remote};
    spec.stdin_str = "";
    if (cpp_core::automation::run(spec).exit_code == 0) {
      return true;
    }
    if (n != tries) {
      sleep(2);
    }
  }
  return false;
}

static auto close_session(fs::path const& state) -> void {
  auto dir = read_file(state / "dir");
  dir = trim(dir);
  if (!dir.empty()) {
    write_file(fs::path{dir} / "stop", "");
  }
  auto monitor = std::atoi(trim(read_file(state / "monitor.pid")).c_str());
  if (monitor > 0) {
    kill(monitor, SIGKILL);
  }
  auto ssh = std::atoi(trim(read_file(state / "ssh.pid")).c_str());
  for (int tries = 0; ssh > 0 && alive(ssh) && tries < 100; ++tries) {
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
  }
  if (ssh > 0) {
    kill(ssh, SIGKILL);
  }
  if (!dir.empty()) {
    fs::remove_all(dir);
  }
  fs::remove(state / "ssh.pid");
  fs::remove(state / "monitor.pid");
}

int main(int argc, char** argv) {
  auto args = cpp_core::automation::parse_cli(argc, argv);
  if (args.positionals.empty()) {
    std::fputs("usage: cpp-core-project-lock take|release|retain|quiesce\n",
               stderr);
    return 2;
  }
  auto flag = [&](std::string const& name) -> std::string {
    for (std::size_t i = 0; i + 1 < args.positionals.size(); ++i) {
      if (args.positionals[i] == name) {
        return args.positionals[i + 1];
      }
    }
    return {};
  };
  auto state = fs::path{flag("--state")};
  if (state.empty()) {
    std::fputs("cpp-core-project-lock: --state DIR is required\n", stderr);
    return 2;
  }
  fs::create_directories(state);

  if (args.positionals[0] == "quiesce") {
    auto dir = trim(read_file(state / "dir"));
    if (!dir.empty() && fs::is_directory(dir)) {
      write_file(fs::path{dir} / "exiting", "");
    }
    return 0;
  }
  if (args.positionals[0] == "release" || args.positionals[0] == "retain") {
    auto ssh = std::atoi(trim(read_file(state / "ssh.pid")).c_str());
    if (ssh <= 0) {
      return args.positionals[0] == "retain" ? 1 : 0;
    }
    auto host = trim(read_file(state / "host"));
    auto path = trim(read_file(state / "path"));
    auto owner = trim(read_file(state / "owner"));
    auto dir = trim(read_file(state / "dir"));
    int rc = 0;
    if (args.positionals[0] == "release") {
      if (!alive(ssh)) {
        std::fprintf(stderr,
                     "project lock session for %s on %s ended before release "
                     "(owner %s); the lock was not held for the whole run\n",
                     path.c_str(), host.c_str(), owner.c_str());
        rc = 1;
        if (!mark_over_ssh(host, path, owner, 3)) {
          std::fprintf(stderr,
                       "could not write the retained marker %s on %s; verify "
                       "the guest before the next run\n",
                       path.c_str(), host.c_str());
        }
      }
    } else {
      bool ok = false;
      if (alive(ssh) && !dir.empty()) {
        write_file(fs::path{dir} / "retain", "");
        auto reply = wait_reply(fs::path{dir} / "out", ssh,
                                {"RETAINED_OK", "RETAIN_FAIL"});
        ok = reply.starts_with("RETAINED_OK");
      }
      if (!ok) {
        ok = mark_over_ssh(host, path, owner, 3);
      }
      if (!ok) {
        std::fprintf(stderr,
                     "could not record the retained marker %s on %s; the lock "
                     "is now free: verify helper, workspace and guest state "
                     "before the next run\n",
                     path.c_str(), host.c_str());
        rc = 1;
      }
    }
    close_session(state);
    return rc;
  }
  if (args.positionals[0] != "take") {
    return 2;
  }

  auto host = flag("--host");
  auto name = flag("--name");
  auto holder_flag = flag("--holder");
  pid_t holder = holder_flag.empty()
                     ? getppid()
                     : static_cast<pid_t>(std::atoi(holder_flag.c_str()));
  std::vector<std::string> docker;
  bool rest = false;
  for (auto const& arg : args.positionals) {
    if (rest) {
      docker.push_back(arg);
    } else if (arg == "--") {
      rest = true;
    }
  }
  if (host.empty() || name.empty() || docker.empty()) {
    std::fputs(
        "usage: cpp-core-project-lock take --state DIR --host HOST "
        "--name NAME -- docker...\n",
        stderr);
    return 2;
  }
  cpp_core::automation::process_spec info;
  info.argv = docker;
  info.argv.emplace_back("info");
  info.argv.emplace_back("--format");
  info.argv.emplace_back("{{.ID}}");
  auto daemon = trim(cpp_core::automation::run(info).stdout_str);
  if (daemon.empty() ||
      !std::regex_match(daemon, std::regex{R"(^[a-zA-Z0-9:-]+$)"})) {
    std::fputs("could not inspect daemon; nothing changed\n", stderr);
    return 1;
  }
  auto root = cpp_core::automation::env_or(
      "DOTFILES_PROJECT_LOCK_ROOT", ".local/state/dotfiles-v2/project-locks");
  auto path = root + "/" + daemon + "/" + name;
  auto lock_file = path + ".flock";
  auto owner = trim(read_file("/proc/sys/kernel/random/uuid"));
  if (owner.empty()) {
    return 1;
  }
  auto encoded = b64(kRemote);
  std::string reply;
  fs::path session;
  pid_t ssh_pid = -1;
  for (int attempt = 1; attempt <= 2; ++attempt) {
    char templ[] = "/tmp/cpp-core-lock.XXXXXX";
    if (mkdtemp(templ) == nullptr) {
      return 1;
    }
    session = templ;
    write_file(session / "out", "");
    char hostbuf[256] = {};
    gethostname(hostbuf, sizeof(hostbuf) - 1);
    std::string short_host = hostbuf;
    if (auto dot = short_host.find('.'); dot != std::string::npos) {
      short_host.resize(dot);
    }
    auto holder = "pid " + std::to_string(getpid()) + " on " + short_host;
    auto remote = "sh -c \"$(printf %s '" + encoded + "' | base64 -d)\" sh '" +
                  fs::path{path}.parent_path().string() + "' '" + lock_file +
                  "' '" + path + "' '" + owner + "' '" + holder + "'";
    int in_pipe[2] = {-1, -1};
    if (pipe(in_pipe) != 0) {
      return 1;
    }
    ssh_pid = fork();
    if (ssh_pid == 0) {
      signal(SIGHUP, SIG_IGN);
      signal(SIGINT, SIG_IGN);
      signal(SIGTERM, SIG_IGN);
      dup2(in_pipe[0], STDIN_FILENO);
      close(in_pipe[0]);
      close(in_pipe[1]);
      int out = open((session / "out").c_str(), O_WRONLY | O_APPEND);
      int err =
          open((session / "err").c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644);
      if (out >= 0) {
        dup2(out, STDOUT_FILENO);
      }
      if (err >= 0) {
        dup2(err, STDERR_FILENO);
      }
      execlp("ssh", "ssh", "-o", "ControlPath=none", "-o", "BatchMode=yes",
             "-o", "ServerAliveInterval=15", "-o", "ServerAliveCountMax=4",
             host.c_str(), remote.c_str(), nullptr);
      _exit(127);
    }
    close(in_pipe[0]);
    pid_t watcher = fork();
    if (watcher == 0) {
      signal(SIGHUP, SIG_IGN);
      signal(SIGINT, SIG_IGN);
      signal(SIGTERM, SIG_IGN);
      while (alive(ssh_pid) && fs::is_directory(session) &&
             !fs::exists(session / "stop")) {
        if (fs::exists(session / "retain")) {
          if (write(in_pipe[1], "retain\n", 7) < 0) {
            break;
          }
          fs::remove(session / "retain");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
      }
      close(in_pipe[1]);
      _exit(0);
    }
    close(in_pipe[1]);
    write_file(state / "monitor.pid", std::to_string(watcher));
    reply =
        wait_reply(session / "out", ssh_pid, {"LOCKED", "BUSY", "RETAINED"});
    if (!reply.empty() || attempt == 2 || alive(ssh_pid)) {
      break;
    }
    int status = 0;
    waitpid(ssh_pid, &status, 0);
    int ssh_rc = WIFEXITED(status) ? WEXITSTATUS(status) : 1;
    if (ssh_rc != 255) {
      break;
    }
    std::fputs(read_file(session / "err").c_str(), stderr);
    fs::remove_all(session);
    std::fprintf(
        stderr,
        "SSH connection to %s dropped before lock reply; retrying once\n",
        host.c_str());
  }
  write_file(state / "host", host);
  write_file(state / "path", path);
  write_file(state / "owner", owner);
  write_file(state / "dir", session.string());
  write_file(state / "ssh.pid", std::to_string(ssh_pid));
  if (reply == "LOCKED") {
    pid_t monitor = fork();
    if (monitor == 0) {
      signal(SIGHUP, SIG_IGN);
      signal(SIGINT, SIG_IGN);
      signal(SIGTERM, SIG_IGN);
      while (alive(holder) && alive(ssh_pid) && fs::is_directory(session) &&
             !fs::exists(session / "stop")) {
        sleep(1);
      }
      if (alive(holder) && fs::is_directory(session) &&
          !fs::exists(session / "stop")) {
        std::fprintf(stderr,
                     "project lock session for %s on %s was lost; leaving a "
                     "retained marker so no other run starts\n",
                     path.c_str(), host.c_str());
        if (!mark_over_ssh(host, path, owner, 1)) {
          std::fprintf(stderr,
                       "could not write the retained marker %s on %s; no other "
                       "run is excluded while this one recovers\n",
                       path.c_str(), host.c_str());
        }
        if (alive(holder) && fs::is_directory(session) &&
            !fs::exists(session / "stop") && !fs::exists(session / "exiting")) {
          std::fputs(
              "stopping this run: its lock is gone and it is not yet "
              "recovering\n",
              stderr);
          cpp_core::automation::process_spec kids;
          kids.argv = {"pgrep", "-P", std::to_string(holder)};
          auto listed = cpp_core::automation::run(kids);
          kill(holder, SIGTERM);
          std::istringstream lines{listed.stdout_str};
          std::string child;
          while (std::getline(lines, child)) {
            pid_t pid = static_cast<pid_t>(std::atoi(child.c_str()));
            if (pid > 0 && pid != getpid()) {
              kill(pid, SIGTERM);
            }
          }
        }
      }
      _exit(0);
    }
    write_file(state / "monitor.pid", std::to_string(monitor));
    return 0;
  }
  if (reply.starts_with("BUSY")) {
    std::fprintf(stderr,
                 "could not acquire %s on %s: a live run holds it (%s); see it "
                 "with ps on the holder's machine, or wait for it to finish\n",
                 path.c_str(), host.c_str(), reply.substr(5).c_str());
  } else if (reply.starts_with("RETAINED")) {
    std::fprintf(
        stderr,
        "could not acquire %s on %s: a run retained it on purpose, or "
        "an older run leaked it, or a copy of the tasks from before "
        "the flock lock still holds it (owner %s); confirm no such run "
        "is alive, verify the helper, workspace and guest state, then "
        "clear it with: ssh %s unlink %s\n",
        path.c_str(), host.c_str(), reply.substr(9).c_str(), host.c_str(),
        path.c_str());
  } else {
    std::fprintf(stderr, "could not acquire %s on %s:\n", path.c_str(),
                 host.c_str());
    std::fputs(read_file(session / "err").c_str(), stderr);
  }
  close_session(state);
  return 1;
}
