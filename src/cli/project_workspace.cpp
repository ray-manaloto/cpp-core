// C++ conversion of dotfiles-v2 tasks/lib/project-workspace.sh
// Subcommands print the same results the sourced helpers compute.
// Usage: cpp-core-project-workspace <subcommand> ...

#include <unistd.h>

#include <cstdio>
#include <regex>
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
  std::fputs(
      "usage: cpp-core-project-workspace identity|ssh-dropped|"
      "helper-missing|helper-image|require-volume\n",
      stderr);
  return 2;
}
