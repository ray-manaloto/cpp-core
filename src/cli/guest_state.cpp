// C++ conversion of dotfiles-v2 tasks/lib/guest-state.sh
// Usage: cpp-core-guest-state applied-binds
//        cpp-core-guest-state render <root> <name> <home> [ports-json]

#include <cstdio>
#include <iostream>
#include <iterator>
#include <string>

#include "cpp-core/automation/cli.hpp"
#include "cpp-core/automation/process.hpp"

static auto read_stdin() -> std::string {
  return std::string((std::istreambuf_iterator<char>(std::cin)),
                     std::istreambuf_iterator<char>());
}

static auto trim(std::string text) -> std::string {
  while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
    text.pop_back();
  }
  return text;
}

int main(int argc, char** argv) {
  auto args = cpp_core::automation::parse_cli(argc, argv);
  if (args.positionals.size() == 1 && args.positionals[0] == "applied-binds") {
    cpp_core::automation::process_spec spec;
    spec.argv = {
        "jq", "-ce",
        "((. // {})[\"io.dotfiles-v2.guest-binds\"] // \"[]\") | fromjson | if "
        "type == \"array\" and all(.[]; type == \"array\" and length == 3 and "
        "(.[0] | type == \"string\" and startswith(\"/\")) and (.[1] | type == "
        "\"string\" and startswith(\"/\")) and (.[2] | type == \"boolean\")) "
        "then . else error(\"malformed io.dotfiles-v2.guest-binds label\") "
        "end"};
    spec.stdin_str = read_stdin();
    auto result = cpp_core::automation::run(spec);
    std::fputs(result.stdout_str.c_str(), stdout);
    std::fputs(result.stderr_str.c_str(), stderr);
    return result.exit_code;
  }
  if ((args.positionals.size() == 4 || args.positionals.size() == 5) &&
      args.positionals[0] == "render") {
    auto const& root = args.positionals[1];
    auto const& name = args.positionals[2];
    auto const& home = args.positionals[3];
    auto jq = root + "/docker/ubuntu/guest-state.jq";
    auto json = root + "/docker/ubuntu/guest-state.json";
    cpp_core::automation::process_spec validate;
    validate.argv = {"jq",   "-e", "--arg", "guest", "",  "--arg",
                     "home", "",   "-f",    jq,      json};
    if (cpp_core::automation::run(validate).exit_code != 0) {
      return 1;
    }
    cpp_core::automation::process_spec listed;
    listed.argv = {
        "jq", "-r", "--arg", "guest", name, "any(.[]; .guest == $guest)", json};
    auto listed_result = cpp_core::automation::run(listed);
    if (listed_result.exit_code != 0) {
      return 1;
    }
    if (trim(listed_result.stdout_str) == "false") {
      std::puts(
          "{\"binds\":[],\"env\":{},\"mkdirs\":[],\"tools\":[],\"daemons\":[]"
          "}");
      return 0;
    }
    std::string ports;
    if (args.positionals.size() == 5) {
      ports = args.positionals[4];
    } else {
      cpp_core::automation::process_spec ports_spec;
      ports_spec.argv = {"jq",
                         "-ce",
                         "--arg",
                         "guest",
                         name,
                         "-f",
                         root + "/docker/ubuntu/guest-ports.jq",
                         root + "/docker/ubuntu/guest-ports.json"};
      auto ports_result = cpp_core::automation::run(ports_spec);
      if (ports_result.exit_code != 0) {
        return 1;
      }
      ports = trim(ports_result.stdout_str);
    }
    cpp_core::automation::process_spec render;
    render.argv = {"jq", "-ce",       "--arg", "guest", name, "--arg", "home",
                   home, "--argjson", "ports", ports,   "-f", jq,      json};
    auto rendered = cpp_core::automation::run(render);
    std::fputs(rendered.stdout_str.c_str(), stdout);
    std::fputs(rendered.stderr_str.c_str(), stderr);
    return rendered.exit_code;
  }
  std::fputs(
      "usage: cpp-core-guest-state applied-binds | render <root> <name> <home> "
      "[ports-json]\n",
      stderr);
  return 2;
}
