// C++ conversion of dotfiles-v2 tasks/lib/project-workspace.sh
// Subcommands print the same results the sourced helpers compute.
// Usage: cpp-core-project-workspace <subcommand> ...

#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>  // NOLINT(build/c++17)
#include <optional>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include "cpp-core/automation/cli.hpp"
#include "cpp-core/automation/process.hpp"

static auto trim(std::string text) -> std::string {
  while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
    text.pop_back();
  }
  return text;
}

static auto docker_run(std::vector<std::string> docker,
                       std::vector<std::string> args)
    -> cpp_core::automation::process_result {
  cpp_core::automation::process_spec spec;
  spec.argv = std::move(docker);
  spec.argv.insert(spec.argv.end(), args.begin(), args.end());
  return cpp_core::automation::run(spec);
}

static auto workspace_git_argv(std::vector<std::string> const& docker,
                               std::vector<std::string> const& git_args)
    -> std::vector<std::string> {
  auto helper = cpp_core::automation::env_or("project_workspace_helper", "");
  std::vector<std::string> argv{"timeout", "--foreground", "-k", "5", "600"};
  argv.insert(argv.end(), docker.begin(), docker.end());
  if (!helper.empty()) {
    argv.insert(argv.end(), {"exec", "-w", "/workspace", helper, "git", "-c",
                             "core.hooksPath=/dev/null", "-c", "gc.auto=0",
                             "-c", "maintenance.auto=false"});
  } else {
    auto name = cpp_core::automation::env_or("name", "");
    auto image = cpp_core::automation::env_or("rollback_image", "");
    argv.insert(
        argv.end(),
        {"run", "--rm", "--init", "-e", "container=docker", "--ipc", "private",
         "--mount",
         "type=volume,src=" + name +
             "-workspace,dst=/workspace,volume-driver=local,"
             "volume-opt=dotfiles-v2.require-existing=true",
         "-w", "/workspace", image, "git", "-c", "core.hooksPath=/dev/null",
         "-c", "gc.auto=0", "-c", "maintenance.auto=false"});
  }
  argv.insert(argv.end(), git_args.begin(), git_args.end());
  return argv;
}

static auto workspace_git(std::vector<std::string> const& docker,
                          std::vector<std::string> const& git_args)
    -> cpp_core::automation::process_result {
  cpp_core::automation::process_spec spec;
  spec.argv = workspace_git_argv(docker, git_args);
  return cpp_core::automation::run(spec);
}

static auto target_tip(std::string const& listing, std::string const& ref)
    -> std::optional<std::string> {
  std::string tip;
  std::istringstream lines{listing};
  std::string line;
  auto target = "refs/heads/" + ref;
  while (std::getline(lines, line)) {
    std::istringstream fields{line};
    std::string refname;
    std::string object;
    std::string extra;
    fields >> refname >> object;
    if (refname == target) {
      if (fields >> extra) {
        return std::nullopt;
      }
      tip = object;
    }
  }
  return tip;
}

static auto guest_state_bin(std::string const& program) -> std::string {
  if (auto found = cpp_core::automation::find_in_path("cpp-core-guest-state")) {
    return *found;
  }
  auto sibling =
      std::filesystem::path{program}.parent_path() / "cpp-core-guest-state";
  if (std::filesystem::exists(sibling)) {
    return sibling.string();
  }
  return "cpp-core-guest-state";
}

int main(int argc, char** argv) {
  auto args = cpp_core::automation::parse_cli(argc, argv);
  if (args.positionals.empty()) {
    std::fputs("usage: cpp-core-project-workspace <subcommand>\n", stderr);
    return 2;
  }
  auto const& cmd = args.positionals[0];
  if (cmd == "identity") {
    auto project = cpp_core::automation::env_or("usage_project", "");
    if (project.empty()) {
      return 0;
    }
    if (!std::regex_match(
            project,
            std::regex{R"(^ray-manaloto/[A-Za-z0-9][A-Za-z0-9-]*$)"})) {
      std::fprintf(stderr,
                   "project guest: --project must be ray-manaloto/<repo> with "
                   "only letters, digits and '-' in <repo>, got '%s'\n",
                   project.c_str());
      return 1;
    }
    if (cpp_core::automation::env_or("target", "") != "pc") {
      std::fputs(
          "project guest: --project runs project guests on pc only "
          "(--target pc)\n",
          stderr);
      return 1;
    }
    for (char& ch : project) {
      if (ch >= 'A' && ch <= 'Z') {
        ch = static_cast<char>(ch - 'A' + 'a');
      }
    }
    auto slug = cpp_core::automation::env_or("slug_repo", "");
    if (project == slug) {
      std::fprintf(stderr,
                   "project guest: %s is the dotfiles-v2 container; omit "
                   "--project\n",
                   slug.c_str());
      return 1;
    }
    auto name = "proj-" + project.substr(project.find('/') + 1);
    if (name.size() > 55) {
      std::fprintf(stderr,
                   "project guest: repository name too long for a Tailscale "
                   "name: '%s'\n",
                   project.c_str());
      return 1;
    }
    std::printf("%s\n%s\n", project.c_str(), name.c_str());
    return 0;
  }
  if (cmd == "ssh-dropped" && args.positionals.size() == 3) {
    auto rc = args.positionals[1];
    if (rc == "255") {
      return 0;
    }
    if (rc == "1" || rc == "125") {
      cpp_core::automation::process_spec spec;
      spec.argv = {"grep", "-Eq",
                   "ssh .*exit(ed with)? (exit )?status 255([^0-9]|$)",
                   args.positionals[2]};
      return cpp_core::automation::run(spec).exit_code == 0 ? 0 : 1;
    }
    return 1;
  }
  if (cmd == "helper-missing" && args.positionals.size() == 5) {
    auto const& id = args.positionals[1];
    auto const& rc = args.positionals[2];
    auto const& state = args.positionals[3];
    auto const& err = args.positionals[4];
    bool blank = state.find_first_not_of(" \t\n\r") == std::string::npos;
    bool id_ok = std::regex_match(id, std::regex{"^[0-9a-f]{64}$"});
    bool missing =
        err == "Error: No such container: " + id ||
        err == "Error response from daemon: No such container: " + id;
    return id_ok && rc == "1" && blank && missing ? 0 : 1;
  }
  if (cmd == "helper-image" && args.positionals.size() >= 3) {
    auto preferred = args.positionals[1];
    auto name = cpp_core::automation::env_or("name", "");
    std::vector<std::string> docker(args.positionals.begin() + 2,
                                    args.positionals.end());
    std::string proj = "dotfiles-v2:proj-";
    if (name.starts_with("proj-")) {
      proj += name.substr(5);
    }
    for (auto const& candidate :
         {preferred, proj, std::string{"dotfiles-v2:dev"}}) {
      if (candidate.empty()) {
        continue;
      }
      auto inspected = docker_run(
          docker, {"image", "inspect", "--format", "{{.Id}}", candidate});
      if (inspected.exit_code == 0) {
        if (candidate != preferred) {
          std::fprintf(
              stderr,
              "container:sync: guest image %s is gone from the daemon; "
              "using %s for the git helper\n",
              preferred.empty() ? "unknown" : preferred.c_str(),
              candidate.c_str());
        }
        std::fputs(candidate.c_str(), stdout);
        return 0;
      }
      if (inspected.exit_code == 124 || inspected.exit_code == 137 ||
          inspected.exit_code == 255) {
        return 1;
      }
    }
    std::fprintf(
        stderr,
        "container:sync: no helper image: guest image %s, %s and "
        "dotfiles-v2:dev are all missing on the daemon; run mise run "
        "container:up --project %s to rebuild (volumes are kept)\n",
        preferred.empty() ? "unknown" : preferred.c_str(), proj.c_str(),
        cpp_core::automation::env_or("project_repo", "<owner>/<repo>").c_str());
    return 1;
  }
  if (cmd == "require-volume" && args.positionals.size() >= 3) {
    auto const& volume = args.positionals[1];
    std::vector<std::string> docker(args.positionals.begin() + 2,
                                    args.positionals.end());
    auto identity = docker_run(
        docker,
        {"volume", "inspect", "--format",
         "{{.Driver}}|{{if .Options}}configured{{else}}default{{end}}|{{index "
         ".Labels \"io.dotfiles-v2.project\"}}",
         volume});
    if (identity.exit_code != 0) {
      return 1;
    }
    auto text = trim(identity.stdout_str);
    auto project = cpp_core::automation::env_or("project_repo", "");
    if (!text.starts_with("local|default|")) {
      std::fprintf(stderr,
                   "project guest: volume %s must use the local driver with "
                   "default options\n",
                   volume.c_str());
      return 1;
    }
    if (text != "local|default|" + project) {
      std::fprintf(stderr,
                   "project guest: volume %s must be labelled "
                   "io.dotfiles-v2.project=%s\n",
                   volume.c_str(), project.c_str());
      return 1;
    }
    return 0;
  }
  if (cmd == "start-helper" && args.positionals.size() >= 3) {
    auto image = args.positionals[1];
    auto helper_name =
        args.positionals.size() >= 4 && args.positionals[2] != "--"
            ? args.positionals[2]
            : std::string{};
    std::size_t docker_at = helper_name.empty() ? 2 : 3;
    if (args.positionals[docker_at] == "--") {
      ++docker_at;
    }
    std::vector<std::string> docker(
        args.positionals.begin() + static_cast<std::ptrdiff_t>(docker_at),
        args.positionals.end());
    auto name = cpp_core::automation::env_or("name", "");
    auto ttl =
        cpp_core::automation::env_or("DOTFILES_WORKSPACE_HELPER_TTL", "1800");
    std::vector<std::string> run = docker;
    run.insert(run.end(), {"run", "-d", "--init", "-e", "container=docker",
                           "--ipc", "private"});
    if (!helper_name.empty()) {
      run.emplace_back("--name");
      run.push_back(helper_name);
    }
    run.emplace_back("--mount");
    run.push_back("type=volume,src=" + name +
                  "-workspace,dst=/workspace,volume-driver=local,volume-opt="
                  "dotfiles-v2.require-existing=true");
    run.insert(run.end(), {"-w", "/workspace", image, "/bin/sleep", ttl});
    cpp_core::automation::process_spec spec;
    spec.argv = {"timeout", "--foreground", "-k", "5", "180"};
    spec.argv.insert(spec.argv.end(), run.begin(), run.end());
    auto started = cpp_core::automation::run(spec);
    auto id = trim(started.stdout_str);
    if (started.exit_code != 0 ||
        !std::regex_match(id, std::regex{"^[0-9a-f]{64}$"})) {
      if (started.exit_code == 124 || started.exit_code == 137) {
        std::fprintf(stderr,
                     "container:sync: helper-start timed out after 180s (%s)\n",
                     helper_name.c_str());
        return 124;
      }
      if (started.exit_code != 0) {
        return started.exit_code;
      }
      std::fputs("project guest: invalid workspace helper ID\n", stderr);
      return 1;
    }
    std::printf("%s\n", id.c_str());
    return 0;
  }
  if (cmd == "stop-helper" && args.positionals.size() >= 2) {
    auto id = cpp_core::automation::env_or("project_workspace_helper", "");
    auto pending =
        cpp_core::automation::env_or("project_workspace_helper_name", "");
    int killed = 0;
    std::size_t docker_at = 1;
    for (std::size_t i = 1; i < args.positionals.size(); ++i) {
      if (args.positionals[i] == "--id" && i + 1 < args.positionals.size()) {
        id = args.positionals[++i];
      } else if (args.positionals[i] == "--pending" &&
                 i + 1 < args.positionals.size()) {
        pending = args.positionals[++i];
      } else if (args.positionals[i] == "--killed" &&
                 i + 1 < args.positionals.size()) {
        killed = std::atoi(args.positionals[++i].c_str());
      } else if (args.positionals[i] == "--") {
        docker_at = i + 1;
        break;
      }
    }
    std::vector<std::string> docker(
        args.positionals.begin() + static_cast<std::ptrdiff_t>(docker_at),
        args.positionals.end());
    std::vector<std::string> control{"timeout", "--foreground", "-k", "5",
                                     "30"};
    control.insert(control.end(), docker.begin(), docker.end());
    if (id.empty() && !pending.empty()) {
      auto inspected = docker_run(
          control, {"container", "inspect", "--format", "{{.Id}}", pending});
      id = trim(inspected.stdout_str);
      if (inspected.exit_code != 0 ||
          !std::regex_match(id, std::regex{"^[0-9a-f]{64}$"})) {
        std::fprintf(
            stderr,
            "project guest: could not inspect pending workspace helper "
            "%s\n",
            pending.c_str());
        return 1;
      }
    }
    if (id.empty()) {
      return 0;
    }
    int drain = 15;
    try {
      drain = std::stoi(cpp_core::automation::env_or(
          "DOTFILES_WORKSPACE_HELPER_DRAIN_TRIES", "15"));
    } catch (...) {
      drain = 15;
    }
    if (drain < 1) {
      drain = 15;
    }
    std::string running;
    std::string execs;
    for (int attempt = 0; attempt < drain; ++attempt) {
      auto state =
          docker_run(control, {"container", "inspect", "--format",
                               "{{.State.Running}}|{{len .ExecIDs}}", id});
      if (state.exit_code != 0) {
        auto err = trim(state.stderr_str);
        bool missing =
            err == "Error: No such container: " + id ||
            err == "Error response from daemon: No such container: " + id;
        if (state.exit_code == 1 && trim(state.stdout_str).empty() && missing) {
          std::puts("dead");
          return 0;
        }
        std::fprintf(
            stderr,
            "project guest: could not inspect workspace helper %s: %s\n",
            id.c_str(), err.empty() ? "inspect failed" : err.c_str());
        return state.exit_code;
      }
      auto text = trim(state.stdout_str);
      auto bar = text.find('|');
      if (bar == std::string::npos) {
        std::fprintf(stderr,
                     "project guest: unreadable workspace helper state for %s: "
                     "%s\n",
                     id.c_str(), text.c_str());
        return 1;
      }
      running = text.substr(0, bar);
      execs = text.substr(bar + 1);
      if (killed == 137 && running == "true") {
        std::fprintf(stderr,
                     "project guest: workspace helper request killed while %s "
                     "is still running\n",
                     id.c_str());
        return 1;
      }
      if (running == "false" || execs == "0") {
        break;
      }
      if (attempt + 1 < drain) {
        sleep(1);
      }
    }
    if (running == "true" && execs != "0") {
      std::fprintf(
          stderr,
          "project guest: workspace helper %s still has %s active exec "
          "session(s); refusing to kill in-flight git work\n",
          id.c_str(), execs.c_str());
      return 1;
    }
    if (running == "false") {
      std::puts("dead");
    } else {
      docker_run(control, {"stop", "-t", "5", id});
    }
    auto removed = docker_run(control, {"rm", id});
    if (removed.exit_code != 0) {
      auto err = trim(removed.stderr_str);
      bool missing =
          err == "Error: No such container: " + id ||
          err == "Error response from daemon: No such container: " + id;
      if (!(removed.exit_code == 1 && trim(removed.stdout_str).empty() &&
            missing)) {
        std::fprintf(
            stderr, "project guest: could not remove workspace helper %s: %s\n",
            id.c_str(), err.c_str());
        return 1;
      }
    }
    return 0;
  }
  if (cmd == "require-owner" && args.positionals.size() >= 3) {
    auto project = cpp_core::automation::env_or("project_repo", "");
    if (project.empty()) {
      return 0;
    }
    auto expected = args.positionals[1];
    auto bar = expected.find('|');
    auto id = bar == std::string::npos ? expected : expected.substr(0, bar);
    if (id == "none") {
      return 0;
    }
    std::vector<std::string> docker(args.positionals.begin() + 2,
                                    args.positionals.end());
    auto label = docker_run(
        docker, {"container", "inspect", "--format",
                 "{{index .Config.Labels \"io.dotfiles-v2.project\"}}", id});
    if (label.exit_code != 0) {
      std::fputs(
          "project guest: could not inspect the guest; nothing changed\n",
          stderr);
      return 1;
    }
    auto text = trim(label.stdout_str);
    if (text != project) {
      auto name = cpp_core::automation::env_or("name", id);
      std::fprintf(
          stderr,
          "project guest: %s exists but is not labelled "
          "io.dotfiles-v2.project=%s (has '%s'); leaving it untouched\n",
          name.c_str(), project.c_str(), text.c_str());
      return 1;
    }
    return 0;
  }
  if (cmd == "git" && args.positionals.size() >= 3) {
    std::size_t split = 1;
    while (split < args.positionals.size() && args.positionals[split] != "--") {
      ++split;
    }
    if (split == args.positionals.size()) {
      return 2;
    }
    std::vector<std::string> docker(
        args.positionals.begin() + 1,
        args.positionals.begin() + static_cast<std::ptrdiff_t>(split));
    std::vector<std::string> git_args(
        args.positionals.begin() + static_cast<std::ptrdiff_t>(split + 1),
        args.positionals.end());
    cpp_core::automation::process_spec spec;
    spec.argv = workspace_git_argv(docker, git_args);
    spec.inherit_stdio = true;
    return cpp_core::automation::run(spec).exit_code;
  }
  if (cmd == "retry" && args.positionals.size() >= 3) {
    auto kind = args.positionals[1];
    std::size_t start = 2;
    if (args.positionals[start] == "--") {
      ++start;
    }
    std::vector<std::string> command(
        args.positionals.begin() + static_cast<std::ptrdiff_t>(start),
        args.positionals.end());
    auto dir = cpp_core::automation::env_or("policy_copy_dir", "");
    if (dir.empty() || command.empty()) {
      return 2;
    }
    for (int attempt = 1; attempt <= 2; ++attempt) {
      cpp_core::automation::process_spec spec;
      spec.argv = command;
      auto result = cpp_core::automation::run(spec);
      if (!result.stderr_str.empty()) {
        std::fputs(result.stderr_str.c_str(), stderr);
      }
      if (result.exit_code == 0) {
        std::fputs(result.stdout_str.c_str(), stdout);
        return 0;
      }
      auto err_path = dir + "/read.err";
      {
        std::FILE* err = std::fopen(err_path.c_str(), "w");
        if (err != nullptr) {
          std::fputs(result.stderr_str.c_str(), err);
          std::fclose(err);
        }
      }
      cpp_core::automation::process_spec dropped;
      dropped.argv = {args.program, "ssh-dropped",
                      std::to_string(result.exit_code), err_path};
      bool lost = cpp_core::automation::run(dropped).exit_code == 0;
      if (!lost) {
        if (result.exit_code == 124 || result.exit_code == 137) {
          std::fprintf(stderr, "container:sync: %s timed out on %s\n",
                       kind.c_str(),
                       cpp_core::automation::env_or("target", "").c_str());
        }
        if (result.exit_code == 5) {
          return 1;
        }
        return result.exit_code;
      }
      if (kind != "read") {
        cpp_core::automation::process_spec grep;
        grep.argv = {"grep", "-Eq",
                     "(kex|ssh)_exchange_identification:", err_path};
        if (cpp_core::automation::run(grep).exit_code != 0) {
          std::fprintf(stderr,
                       "container:sync: SSH connection to %s lost during %s; "
                       "not retrying\n",
                       cpp_core::automation::env_or("host", "").c_str(),
                       kind.c_str());
          return 255;
        }
      }
      if (attempt == 2) {
        std::fprintf(
            stderr,
            "container:sync: SSH connection to %s failed twice during %s\n",
            cpp_core::automation::env_or("host", "").c_str(), kind.c_str());
        return 255;
      }
      std::fprintf(stderr,
                   "container:sync: SSH connection to %s failed; retrying %s "
                   "once\n",
                   cpp_core::automation::env_or("host", "").c_str(),
                   kind.c_str());
      sleep(1);
    }
    return 255;
  }
  if (cmd == "read" && args.positionals.size() >= 4) {
    std::size_t split = 1;
    while (split < args.positionals.size() && args.positionals[split] != "--") {
      ++split;
    }
    if (split == args.positionals.size() ||
        split + 1 >= args.positionals.size()) {
      return 2;
    }
    auto verb = args.positionals[split + 1];
    if (verb != "rev-parse" && verb != "merge-base" && verb != "show") {
      return 64;
    }
    std::vector<std::string> retry{args.program, "retry",      "read",
                                   "--",         args.program, "git"};
    retry.insert(retry.end(), args.positionals.begin() + 1,
                 args.positionals.end());
    cpp_core::automation::process_spec spec;
    spec.argv = std::move(retry);
    spec.inherit_stdio = true;
    return cpp_core::automation::run(spec).exit_code;
  }
  if (cmd == "sync" && args.positionals.size() >= 4) {
    auto mode = args.positionals[1];
    auto image = args.positionals[2];
    std::size_t docker_at = 3;
    if (args.positionals[docker_at] == "--") {
      ++docker_at;
    }
    std::vector<std::string> docker(
        args.positionals.begin() + static_cast<std::ptrdiff_t>(docker_at),
        args.positionals.end());
    auto helper = cpp_core::automation::env_or("project_workspace_helper", "");
    auto name = cpp_core::automation::env_or("name", "");
    if (mode != "check") {
      cpp_core::automation::process_spec chown;
      chown.argv = docker;
      if (!helper.empty()) {
        chown.argv.insert(
            chown.argv.end(),
            {"exec", "-u", "0", "-e", "PATH=/usr/sbin:/usr/bin:/sbin:/bin",
             helper, "/bin/sh", "-euc",
             "[ \"$(/usr/bin/stat -c %U /workspace)\" = dev ] || "
             "/usr/bin/chown dev:dev /workspace"});
      } else {
        chown.argv.insert(
            chown.argv.end(),
            {"run", "--rm", "--init", "-e", "container=docker", "--ipc",
             "private", "--mount",
             "type=volume,src=" + name +
                 "-workspace,dst=/workspace,volume-driver=local,volume-opt="
                 "dotfiles-v2.require-existing=true",
             "-u", "0", "-e", "PATH=/usr/sbin:/usr/bin:/sbin:/bin", image,
             "/bin/sh", "-euc",
             "[ \"$(/usr/bin/stat -c %U /workspace)\" = dev ] || "
             "/usr/bin/chown dev:dev /workspace"});
      }
      chown.inherit_stdio = true;
      auto owned = cpp_core::automation::run(chown);
      if (owned.exit_code != 0) {
        return owned.exit_code;
      }
    }
    constexpr char script[] = R"sync(
g() { git -c core.hooksPath=/dev/null -c gc.auto=0 -c maintenance.auto=false "$@"; }
if [ -d /workspace/.git ]; then
  if [ "$4" != true ]; then
    hidden="$(g -C /workspace ls-files -v | awk "/^[[:lower:]S] / {found=1} END {print found+0}")"
    if [ "${hidden}" != 0 ]; then
      echo "project guest: clear assume-unchanged and skip-worktree flags before syncing /workspace" >&2
      exit 1
    fi
    dirty="$(g -C /workspace status --porcelain --untracked-files=all)"
    local_mise="$(g -C /workspace ls-files --others --ignored --exclude-standard -- "*mise.local.toml" "*mise.*.local.toml" "*.mise.local.toml")"
    if [ -n "${dirty}${local_mise}" ]; then
      echo "project guest: the guest /workspace has local changes; resolve them inside the guest before retrying:" >&2
      printf "%s\n" "${dirty}" "${local_mise}" | sed "/^$/d" >&2
      exit 1
    fi
  fi
  if [ "$6" != true ]; then g -C /workspace fetch -q --no-auto-maintenance "$1" "$2"; fi
  target="${3:-$(g -C /workspace rev-parse FETCH_HEAD)}"
  if [ "$4" != true ]; then
    for r in HEAD "refs/heads/$2"; do
      if [ "$r" != HEAD ]; then
        lookup_rc=0
        g -C /workspace show-ref --exists "$r" || lookup_rc=$?
        case "$lookup_rc" in
          0) ;;
          2) continue ;;
          *) echo "could not inspect workspace ref $r" >&2; exit 1 ;;
        esac
      fi
      ahead="$(g -C /workspace rev-list -n 1 "$target..$r")"
      if [ -n "$ahead" ]; then
        echo "project guest: the guest /workspace $r has commits that $target lacks; preserve them before moving the branch and retrying" >&2
        exit 1
      fi
    done
  fi
  [ "$5" = check ] && exit 0
  g -C /workspace checkout --no-overwrite-ignore -q -B "$2" "$target"
elif [ "$6" = true ]; then
  echo "project guest: expected an existing /workspace checkout" >&2
  exit 1
elif [ -n "$(ls -A /workspace)" ]; then
  echo "project guest: /workspace volume is not empty and not a checkout" >&2
  exit 1
elif [ "$5" = check ]; then
  exit 0
else
  g clone -q -b "$2" "$1" /workspace
fi
[ -z "$3" ] || g -C /workspace checkout --no-overwrite-ignore -q -B "$2" "$3"
)sync";
    cpp_core::automation::process_spec spec;
    spec.argv = docker;
    if (!helper.empty()) {
      spec.argv.insert(spec.argv.end(), {"exec", "-w", "/workspace", helper});
    } else {
      spec.argv.insert(
          spec.argv.end(),
          {"run", "--rm", "--init", "-e", "container=docker", "--ipc",
           "private", "--mount",
           "type=volume,src=" + name +
               "-workspace,dst=/workspace,volume-driver=local,volume-opt="
               "dotfiles-v2.require-existing=true",
           image});
    }
    spec.argv.insert(
        spec.argv.end(),
        {"/bin/bash", "-euo", "pipefail", "-c", script, "bash",
         cpp_core::automation::env_or("repo_url", ""),
         cpp_core::automation::env_or("ref", ""),
         cpp_core::automation::env_or("workspace_sha", ""),
         cpp_core::automation::env_or("usage_allow_drift", "false"), mode,
         cpp_core::automation::env_or("workspace_offline", "false")});
    spec.inherit_stdio = true;
    return cpp_core::automation::run(spec).exit_code;
  }
  if (cmd == "remember" && args.positionals.size() >= 2) {
    std::vector<std::string> docker(args.positionals.begin() + 1,
                                    args.positionals.end());
    auto branch =
        workspace_git(docker, {"rev-parse", "--symbolic-full-name", "HEAD"});
    if (branch.exit_code != 0) {
      return 1;
    }
    auto ref = cpp_core::automation::env_or("ref", "");
    auto listing = workspace_git(
        docker, {"for-each-ref", "--format=%(refname) %(objectname) %(symref)",
                 "refs/heads/" + ref});
    if (listing.exit_code != 0) {
      return 1;
    }
    auto tip = target_tip(listing.stdout_str, ref);
    if (!tip) {
      return 1;
    }
    auto sha = cpp_core::automation::env_or("workspace_sha", "");
    if (sha.empty()) {
      auto fetched = workspace_git(
          docker,
          {"fetch", "-q", cpp_core::automation::env_or("repo_url", ""), ref});
      if (fetched.exit_code != 0) {
        return 1;
      }
      auto head = workspace_git(
          docker, {"rev-parse", "--verify", "FETCH_HEAD^{commit}"});
      if (head.exit_code != 0) {
        return 1;
      }
      sha = trim(head.stdout_str);
    }
    auto status =
        workspace_git(docker, {"--no-optional-locks", "status", "--porcelain",
                               "--untracked-files=all"});
    auto before =
        workspace_git(docker, {"rev-parse", "--verify", "HEAD^{commit}"});
    if (status.exit_code != 0 || before.exit_code != 0 ||
        !std::regex_match(trim(before.stdout_str),
                          std::regex{"^[0-9a-f]{40}$"})) {
      return 1;
    }
    std::fputs(branch.stdout_str.c_str(), stdout);
    std::printf("%s\n", tip->c_str());
    std::fputs(before.stdout_str.c_str(), stdout);
    std::printf("%s\n", sha.c_str());
    std::fputs(status.stdout_str.c_str(), stdout);
    return 0;
  }
  if (cmd == "restore" && args.positionals.size() >= 2) {
    std::vector<std::string> docker(args.positionals.begin() + 1,
                                    args.positionals.end());
    auto ref = cpp_core::automation::env_or("ref", "");
    auto target_ref = "refs/heads/" + ref;
    auto before = cpp_core::automation::env_or("workspace_before", "");
    auto branch_before = cpp_core::automation::env_or("workspace_branch", "");
    auto tip_before =
        cpp_core::automation::env_or("workspace_target_before", "");
    auto status_before =
        cpp_core::automation::env_or("workspace_status_before", "");
    auto sha = cpp_core::automation::env_or("workspace_sha", "");
    auto listing = workspace_git(
        docker, {"for-each-ref", "--format=%(refname) %(objectname) %(symref)",
                 target_ref});
    auto head = workspace_git(docker, {"rev-parse", "--verify", "HEAD"});
    auto branch =
        workspace_git(docker, {"rev-parse", "--symbolic-full-name", "HEAD"});
    if (listing.exit_code != 0 || head.exit_code != 0 ||
        branch.exit_code != 0) {
      return 1;
    }
    auto current = target_tip(listing.stdout_str, ref);
    if (!current) {
      return 1;
    }
    if (trim(head.stdout_str) == before &&
        trim(branch.stdout_str) == branch_before && *current == tip_before) {
      auto dirty =
          workspace_git(docker, {"--no-optional-locks", "status", "--porcelain",
                                 "--untracked-files=all"});
      if (dirty.exit_code != 0) {
        return 1;
      }
      if (trim(dirty.stdout_str) == trim(status_before)) {
        return 0;
      }
    }
    if (*current != tip_before && *current != sha) {
      std::fprintf(
          stderr, "project guest: %s changed unexpectedly; refusing rollback\n",
          target_ref.c_str());
      return 1;
    }
    if (branch_before != "HEAD" && branch_before != target_ref) {
      auto original =
          workspace_git(docker, {"rev-parse", "--verify", branch_before});
      if (original.exit_code != 0 || trim(original.stdout_str) != before) {
        return 1;
      }
    }
    if (workspace_git(docker,
                      {"checkout", "--no-overwrite-ignore", "--detach", before})
            .exit_code != 0) {
      return 1;
    }
    if (*current != tip_before) {
      int updated = 0;
      if (!tip_before.empty()) {
        updated = workspace_git(docker, {"update-ref", "--no-deref", target_ref,
                                         tip_before, sha})
                      .exit_code;
      } else {
        updated = workspace_git(docker, {"update-ref", "--no-deref", "-d",
                                         target_ref, sha})
                      .exit_code;
      }
      if (updated != 0) {
        return 1;
      }
    }
    if (branch_before != "HEAD") {
      auto short_branch = branch_before;
      if (short_branch.starts_with("refs/heads/")) {
        short_branch = short_branch.substr(11);
      }
      if (workspace_git(docker, {"checkout", "--no-overwrite-ignore",
                                 "--no-guess", short_branch})
              .exit_code != 0) {
        return 1;
      }
    }
    auto dirty =
        workspace_git(docker, {"--no-optional-locks", "status", "--porcelain",
                               "--untracked-files=all"});
    if (dirty.exit_code != 0 || trim(dirty.stdout_str) != trim(status_before)) {
      std::fputs(
          "project guest: restored workspace status differs; inspect local "
          "changes\n",
          stderr);
      return 1;
    }
    return 0;
  }
  if (cmd == "require-mounts" && args.positionals.size() >= 6) {
    auto guest = cpp_core::automation::env_or("guest_id", "");
    if (guest == "none") {
      return 0;
    }
    auto policy = args.positionals[1];
    auto keys = args.positionals[2];
    auto workspace = args.positionals[3];
    auto desktop = args.positionals[4];
    std::size_t docker_at = 5;
    if (args.positionals[docker_at] == "--") {
      ++docker_at;
    }
    std::vector<std::string> docker(
        args.positionals.begin() + static_cast<std::ptrdiff_t>(docker_at),
        args.positionals.end());
    auto inspect = docker_run(docker, {"container", "inspect", "--format",
                                       "{{json .Mounts}}", guest});
    if (inspect.exit_code != 0) {
      return 1;
    }
    auto project = cpp_core::automation::env_or("project_repo", "");
    auto match = [&](std::string const& extras) -> std::optional<std::string> {
      cpp_core::automation::process_spec spec;
      spec.argv = {
          "jq",
          "-r",
          "--arg",
          "name",
          cpp_core::automation::env_or("name", ""),
          "--arg",
          "keys",
          keys,
          "--arg",
          "workspace",
          workspace,
          "--argjson",
          "desktop",
          desktop,
          "--argjson",
          "project",
          project.empty() ? "false" : "true",
          "--argjson",
          "extras",
          extras,
          "--argjson",
          "codex_backed_up",
          cpp_core::automation::env_or("usage_codex_state_backed_up", "false"),
          "-f",
          policy + "/persistent-mounts.jq"};
      spec.stdin_str = inspect.stdout_str;
      auto result = cpp_core::automation::run(spec);
      if (result.exit_code != 0) {
        return std::nullopt;
      }
      return trim(result.stdout_str);
    };
    auto extras = cpp_core::automation::env_or("guest_extra_mounts", "[]");
    auto mounts = match(extras);
    if (!mounts) {
      return 1;
    }
    if (*mounts != "true") {
      auto labels = docker_run(docker, {"container", "inspect", "--format",
                                        "{{json .Config.Labels}}", guest});
      cpp_core::automation::process_spec binds;
      binds.argv = {guest_state_bin(args.program), "applied-binds"};
      binds.stdin_str = labels.stdout_str;
      auto applied_run = cpp_core::automation::run(binds);
      auto applied = trim(applied_run.stdout_str);
      if (labels.exit_code == 0 && applied_run.exit_code == 0 &&
          !applied.empty() && applied != "[]") {
        cpp_core::automation::process_spec merge;
        merge.argv = {"jq",        "-cn", "--argjson", "a",      extras,
                      "--argjson", "b",   applied,     "$a + $b"};
        auto merged = cpp_core::automation::run(merge);
        if (merged.exit_code != 0) {
          return 1;
        }
        mounts = match(trim(merged.stdout_str));
        if (!mounts) {
          return 1;
        }
      }
    }
    if (!mounts || *mounts != "true") {
      std::fprintf(
          stderr,
          "project guest: unexpected persistent mounts on %s; preserve "
          "its data and migrate it before replacement\n",
          guest.c_str());
      return 1;
    }
    return 0;
  }
  if (cmd == "check-checkout" && args.positionals.size() >= 3) {
    auto guest = cpp_core::automation::env_or("guest_id", "");
    auto project = cpp_core::automation::env_or("project_repo", "");
    std::vector<std::string> docker(args.positionals.begin() + 1,
                                    args.positionals.end());
    auto script =
        "top=\"$(git -C /project rev-parse --show-toplevel)\" || { echo "
        "\"cannot resolve /project top level\" >&2; exit 1; }\n"
        "url=\"$(git -C /project remote get-url origin)\" || { echo \"cannot "
        "resolve /project origin\" >&2; exit 1; }\n"
        "url=\"$(printf \"%s\" \"${url%.git}\" | tr \"[:upper:]\" "
        "\"[:lower:]\")\"\n"
        "if [ \"${top}\" != /project ] || [ \"${url}\" != "
        "\"https://github.com/$1\" ]; then\n"
        "echo \"project guest: /project is not a checkout of "
        "https://github.com/$1 (top-level ${top:-none}); fix or move it inside "
        "the guest\" >&2\n"
        "exit 1\n"
        "fi\n";
    docker.insert(docker.end(),
                  {"exec", "-w", "/project", guest, "/bin/bash", "-euo",
                   "pipefail", "-c", script, "bash", project});
    cpp_core::automation::process_spec spec;
    spec.argv = std::move(docker);
    spec.inherit_stdio = true;
    return cpp_core::automation::run(spec).exit_code;
  }
  std::fputs(
      "usage: cpp-core-project-workspace identity|ssh-dropped|"
      "helper-missing|helper-image|require-volume|start-helper|stop-helper|"
      "git|read|retry|sync|remember|restore|require-mounts|require-owner|"
      "check-checkout\n",
      stderr);
  return 2;
}
