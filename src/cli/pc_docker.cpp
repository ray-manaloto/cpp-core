// C++ conversion of dotfiles-v2 tasks/lib/pc-docker.sh
// The guest home is an argument so this repository does not store that path.
// Usage: cpp-core-pc-docker login-id <host> <project> <tool> <guest-home>

#include <cstdio>
#include <string>

#include "cpp-core/automation/cli.hpp"
#include "cpp-core/automation/process.hpp"

int main(int argc, char** argv) {
  auto args = cpp_core::automation::parse_cli(argc, argv);
  if (args.positionals.size() != 5 || args.positionals[0] != "login-id") {
    std::fputs(
        "usage: cpp-core-pc-docker login-id <host> <project> <tool> "
        "<guest-home>\n",
        stderr);
    return 2;
  }
  auto const& host = args.positionals[1];
  auto const& project = args.positionals[2];
  auto const& tool = args.positionals[3];
  auto const& guest_home = args.positionals[4];
  auto slash = project.find('/');
  auto name =
      "proj-" +
      (slash == std::string::npos ? project : project.substr(slash + 1));
  auto dst = tool == "opencode" ? guest_home + "/.local/share/opencode"
                                : guest_home + "/." + tool;

  cpp_core::automation::process_spec inspect;
  inspect.argv = {
      "env",
      "-u",
      "DOCKER_CONTEXT",
      "DOCKER_HOST=ssh://" + host,
      "docker",
      "container",
      "inspect",
      "--format",
      "{\"Id\":{{json .Id}},\"Name\":{{json .Name}},\"Running\":{{json "
      ".State.Running}},\"Project\":{{json (index .Config.Labels "
      "\"io.dotfiles-v2.project\")}},\"Mounts\":{{json .Mounts}}}",
      name};
  auto got = cpp_core::automation::run(inspect);
  if (got.exit_code != 0) {
    return 1;
  }

  cpp_core::automation::process_spec jq;
  jq.argv = {
      "jq",
      "-ers",
      "--arg",
      "name",
      name,
      "--arg",
      "project",
      project,
      "--arg",
      "volume",
      name + "-" + tool,
      "--arg",
      "dst",
      dst,
      "select(length == 1) | .[0] | select(.Name == (\"/\" + $name) and "
      ".Running == true and .Project == $project) | select(.Mounts | type "
      "== \"array\") | select([.Mounts[] | select(.Destination == $dst)] | "
      "length == 1 and .[0].Type == \"volume\" and .[0].RW == true and "
      ".[0].Name == $volume) | .Id | strings | select(test(\"^[0-9a-f]{64}"
      "\\\\z\"))"};
  jq.stdin_str = got.stdout_str;
  auto id = cpp_core::automation::run(jq);
  if (id.exit_code != 0 || id.stdout_str.empty()) {
    return 1;
  }
  std::fputs(id.stdout_str.c_str(), stdout);
  return 0;
}
