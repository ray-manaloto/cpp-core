// C++ conversion of dotfiles-v2 unix/home/.config/mise/lib/guest-state-check.sh
// Usage: cpp-core-guest-state-check binds|state|ignored|port

#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>  // NOLINT(build/c++17)
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "cpp-core/automation/cli.hpp"
#include "cpp-core/automation/process.hpp"

namespace fs = std::filesystem;

static auto trim(std::string text) -> std::string {
  while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
    text.pop_back();
  }
  return text;
}

static auto run_capture(std::vector<std::string> argv,
                        std::optional<std::string> stdin_str = std::nullopt)
    -> cpp_core::automation::process_result {
  cpp_core::automation::process_spec spec;
  spec.argv = std::move(argv);
  spec.stdin_str = std::move(stdin_str);
  return cpp_core::automation::run(spec);
}

static auto is_mountpoint(std::string const& path) -> bool {
  auto result =
      run_capture({"findmnt", "-n", "-o", "TARGET", "--target", path});
  return trim(result.stdout_str) == path;
}

static auto resolve_missing(std::string const& path) -> std::string {
  auto result = run_capture({"readlink", "-m", "--", path});
  auto text = trim(result.stdout_str);
  return text.empty() ? path : text;
}

static auto split_colon(std::string const& text) -> std::vector<std::string> {
  std::vector<std::string> out;
  std::string item;
  std::istringstream in{text};
  while (std::getline(in, item, ':')) {
    if (!item.empty()) {
      out.push_back(item);
    }
  }
  return out;
}

static auto split_space(std::string const& text) -> std::vector<std::string> {
  std::vector<std::string> out;
  std::istringstream in{text};
  std::string item;
  while (in >> item) {
    out.push_back(item);
  }
  return out;
}

static auto join_space(std::vector<std::string> const& items) -> std::string {
  std::string joined;
  for (auto const& item : items) {
    if (!joined.empty()) {
      joined.push_back(' ');
    }
    joined += item;
  }
  return joined;
}

int main(int argc, char** argv) {
  auto args = cpp_core::automation::parse_cli(argc, argv);
  auto mode = args.positionals.empty() ? std::string{} : args.positionals[0];
  constexpr char env_file[] = "/etc/dotfiles-v2-guest/env.sh";
  if (access(env_file, R_OK) != 0) {
    if (auto state = cpp_core::automation::env_get("DOTFILES_GUEST_STATE_DIR");
        state && !state->empty()) {
      std::fprintf(stderr,
                   "%s: %s is missing or unreadable in a guest launched with "
                   "guest-state; run container:up for it\n",
                   mode.empty() ? "guest-state" : mode.c_str(), env_file);
      return 1;
    }
    std::printf("SKIP: no per-guest state here (%s absent)\n", env_file);
    return 0;
  }

  auto dump = run_capture(
      {"env", "-i", "bash", "-c", ". \"$1\" && env", "bash", env_file});
  if (dump.exit_code != 0) {
    std::fprintf(stderr, "%s: sourcing %s failed\n",
                 mode.empty() ? "guest-state" : mode.c_str(), env_file);
    return 1;
  }
  std::map<std::string, std::string> want;
  std::istringstream lines{dump.stdout_str};
  std::string line;
  while (std::getline(lines, line)) {
    auto eq = line.find('=');
    if (eq == std::string::npos) {
      continue;
    }
    auto key = line.substr(0, eq);
    if (key == "PWD" || key == "SHLVL" || key == "_" || key.empty()) {
      continue;
    }
    want[key] = line.substr(eq + 1);
  }

  int rc = 0;
  auto bad = [&](std::string const& message) {
    std::fprintf(stderr, "%s\n", message.c_str());
    rc = 1;
  };
  auto stale = [&](std::string const& what) {
    std::fprintf(
        stderr,
        "guest-state: missing or stale %s; run "
        "~/.local/bin/dotfiles-sanctioned container:project-up <repo>\n",
        what.c_str());
    std::exit(1);
  };

  auto binds = split_colon(want["DOTFILES_GUEST_BINDS"]);
  auto root = cpp_core::automation::env_or("DOTFILES_V2_ROOT", "/workspace") +
              "/docker/ubuntu";
  auto guest = want["DOTFILES_GUEST_NAME"];
  if (guest.empty()) {
    stale("DOTFILES_GUEST_NAME");
  }
  auto ports =
      run_capture({"jq", "-ce", "--arg", "guest", guest, "-f",
                   root + "/guest-ports.jq", root + "/guest-ports.json"});
  if (ports.exit_code != 0) {
    stale("guest-ports.json");
  }
  std::string home = "/host";
  if (!binds.empty()) {
    auto first =
        run_capture({"jq", "-r", "--arg", "g", guest,
                     ".[] | select(.guest == $g) | .home_binds[0] // empty",
                     root + "/guest-state.json"});
    if (first.exit_code != 0) {
      stale("guest-state.json");
    }
    auto suffix = "/" + trim(first.stdout_str);
    if (!trim(first.stdout_str).empty() && binds[0].ends_with(suffix)) {
      home = binds[0].substr(0, binds[0].size() - suffix.size());
    }
  }
  auto expected =
      run_capture({"jq", "-ce", "--arg", "guest", guest, "--arg", "home", home,
                   "--argjson", "ports", trim(ports.stdout_str), "-f",
                   root + "/guest-state.jq", root + "/guest-state.json"});
  if (expected.exit_code != 0) {
    stale("guest-state.json");
  }
  for (char const* key :
       {"DOTFILES_GUEST_NAME", "DOTFILES_GUEST_STATE_DIR",
        "DOTFILES_GUEST_TCP_VARS", "DOTFILES_GUEST_STATE_VARS",
        "DOTFILES_GUEST_BINDS"}) {
    auto value =
        run_capture({"jq", "-er", "--arg", "k", key, ".env[$k] | strings"},
                    expected.stdout_str);
    if (value.exit_code != 0) {
      stale(key);
    }
    auto rendered = trim(value.stdout_str);
    auto live = cpp_core::automation::env_or(key, rendered);
    if (want[key] != rendered || live != rendered) {
      stale(key);
    }
  }

  if (mode == "binds") {
    for (auto const& bind : binds) {
      if (fs::is_symlink(bind)) {
        bad("binds: " + bind +
            " is a symlink; it must be the real host directory");
        continue;
      }
      if (!fs::is_directory(bind)) {
        bad("binds: " + bind + " is not a directory");
        continue;
      }
      if (!is_mountpoint(bind)) {
        bad("binds: " + bind +
            " is not mounted at its own path (the guest was not recreated with "
            "its guest-state binds)");
      }
      if (access(bind.c_str(), W_OK) != 0) {
        auto user = trim(run_capture({"id", "-un"}).stdout_str);
        bad("binds: " + bind + " is not writable by " + user);
      }
    }
    if (rc == 0) {
      auto joined = join_space(binds);
      std::printf("binds: %s mounted at the host path\n",
                  joined.empty() ? "none" : joined.c_str());
    }
  } else if (mode == "state") {
    auto dir = want["DOTFILES_GUEST_STATE_DIR"];
    auto fstype =
        run_capture({"findmnt", "-n", "-o", "FSTYPE", "--target", dir});
    if (dir.empty() || !is_mountpoint(dir) ||
        trim(fstype.stdout_str) == "overlay") {
      bad("state: " +
          (dir.empty() ? std::string{"DOTFILES_GUEST_STATE_DIR"} : dir) +
          " is not a host bind; state written there would not survive a "
          "recreate");
    }
    for (auto const& var : split_space(want["DOTFILES_GUEST_STATE_VARS"])) {
      auto val = cpp_core::automation::env_or(var, "");
      if (val != want[var]) {
        bad("state: " + var + " is '" + val + "' in this process but '" +
            want[var] + "' in " + env_file);
      }
      if (!val.starts_with(dir + "/")) {
        bad("state: " + var + "=" + val + " is outside " + dir);
      }
      auto resolved = resolve_missing(val);
      auto resolved_dir = resolve_missing(dir);
      if (!resolved.starts_with(resolved_dir + "/")) {
        bad("state: " + var + "=" + val + " resolves outside " + dir + " (" +
            resolved + ")");
      }
      auto parent = fs::path{val}.parent_path();
      if (!fs::is_directory(parent) || access(parent.c_str(), W_OK) != 0) {
        bad("state: " + parent.string() + " (for " + var +
            ") is missing or not writable");
      }
      if (fs::exists(val) && access(val.c_str(), W_OK) != 0) {
        bad("state: " + val + " (" + var + ") is not writable");
      }
    }
    if (rc == 0) {
      auto vars = want["DOTFILES_GUEST_STATE_VARS"];
      std::printf("state: %s under the host bind %s\n",
                  vars.empty() ? "none" : vars.c_str(), dir.c_str());
    }
  } else if (mode == "ignored") {
    auto effective =
        run_capture({"mise", "settings", "get", "ignored_config_paths"});
    if (effective.exit_code != 0) {
      bad("ignored: mise settings get ignored_config_paths failed");
    }
    std::string entries = effective.stdout_str;
    for (char& ch : entries) {
      if (ch == '[' || ch == ']' || ch == ',' || ch == '"' || ch == '\'' ||
          ch == ' ' || ch == '\t') {
        ch = '\n';
      }
    }
    auto ignored =
        cpp_core::automation::env_or("MISE_IGNORED_CONFIG_PATHS", "");
    for (auto const& bind : binds) {
      if ((":" + ignored + ":").find(":" + bind + ":") == std::string::npos) {
        bad("ignored: MISE_IGNORED_CONFIG_PATHS does not list " + bind);
      }
      bool found = false;
      std::istringstream entry_lines{entries};
      std::string entry;
      while (std::getline(entry_lines, entry)) {
        if (entry == bind) {
          found = true;
        }
      }
      if (!found) {
        bad("ignored: mise's effective ignored_config_paths does not list " +
            bind);
      }
    }
    if (rc == 0) {
      auto joined = join_space(binds);
      std::printf("ignored: mise ignores config under %s\n",
                  joined.empty() ? "none" : joined.c_str());
    }
  } else if (mode == "port") {
    for (auto const& var : split_space(want["DOTFILES_GUEST_TCP_VARS"])) {
      auto reserved_result =
          run_capture({"jq", "-er", "--arg", "v", var, ".env[$v] | strings"},
                      expected.stdout_str);
      if (reserved_result.exit_code != 0) {
        stale(var);
      }
      auto reserved = trim(reserved_result.stdout_str);
      auto live = cpp_core::automation::env_or(var, "");
      if (live != reserved) {
        bad("port: " + var + " is '" + live +
            "' here but the ledger reserves " + reserved);
      }
      if (want[var] != reserved) {
        bad("port: " + std::string{env_file} + " has " + var + "=" + want[var] +
            " but the ledger reserves " + reserved);
      }
      if (access("/proc/net/tcp", R_OK) != 0 ||
          access("/proc/net/tcp6", R_OK) != 0) {
        bad("port: cannot read /proc/net/tcp or /proc/net/tcp6 to check "
            "listeners on " +
            var + "=" + reserved);
        continue;
      }
      unsigned port = 0;
      try {
        port = static_cast<unsigned>(std::stoul(reserved));
      } catch (...) {
        bad("port: reading the socket tables failed for " + var + "=" +
            reserved);
        continue;
      }
      char hex[8];
      std::snprintf(hex, sizeof(hex), "%04X", port);
      std::vector<std::string> listeners;
      for (char const* table : {"/proc/net/tcp", "/proc/net/tcp6"}) {
        std::ifstream in{table};
        std::string row;
        std::getline(in, row);
        while (std::getline(in, row)) {
          std::istringstream cols{row};
          std::string slot;
          std::string local;
          std::string remote;
          std::string state;
          if (!(cols >> slot >> local >> remote >> state) || state != "0A") {
            continue;
          }
          auto colon = local.find(':');
          if (colon == std::string::npos || local.substr(colon + 1) != hex) {
            continue;
          }
          auto addr = local.substr(0, colon);
          if (std::find(listeners.begin(), listeners.end(), addr) ==
              listeners.end()) {
            listeners.push_back(addr);
          }
        }
      }
      if (listeners.empty()) {
        std::printf(
            "port: %s=%s matches the ledger; nothing listens on it yet\n",
            var.c_str(), reserved.c_str());
        continue;
      }
      for (auto const& addr : listeners) {
        bool loopback = (addr.size() == 8 && addr.ends_with("7F")) ||
                        addr == "00000000000000000000000001000000" ||
                        (addr.size() == 32 &&
                         addr.starts_with("0000000000000000FFFF0000") &&
                         addr.ends_with("7F"));
        if (!loopback) {
          bad("port: a socket listens on " + var + "=" + reserved +
              " beyond loopback (kernel address " + addr +
              "); bind 127.0.0.1 only");
        }
      }
      if (rc == 0) {
        std::printf(
            "port: %s=%s matches the ledger and listens on loopback only\n",
            var.c_str(), reserved.c_str());
      }
    }
  } else {
    std::fputs("usage: cpp-core-guest-state-check binds|state|ignored|port\n",
               stderr);
    return 2;
  }
  return rc;
}
