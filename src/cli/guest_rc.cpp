// C++ conversion of the pure helpers in dotfiles-v2 tasks/lib/guest-rc.sh
// Usage: cpp-core-guest-rc check-name <task> <name>
//        cpp-core-guest-rc shell-quote <string>
//        cpp-core-guest-rc launch <name> [prompt]

#include <cstdio>
#include <regex>
#include <string>

#include "cpp-core/automation/cli.hpp"

static auto shell_quote(std::string const& text) -> std::string {
  std::string out{"'"};
  for (char ch : text) {
    if (ch == '\'') {
      out += "'\\''";
    } else {
      out.push_back(ch);
    }
  }
  out.push_back('\'');
  return out;
}

int main(int argc, char** argv) {
  auto args = cpp_core::automation::parse_cli(argc, argv);
  if (args.positionals.size() == 3 && args.positionals[0] == "check-name") {
    std::regex ok{R"(^[A-Za-z0-9][A-Za-z0-9._-]{0,62}$)"};
    if (!std::regex_match(args.positionals[2], ok)) {
      std::fprintf(
          stderr,
          "%s: --name must be letters, digits, '.', '_' or '-', got '%s'\n",
          args.positionals[1].c_str(), args.positionals[2].c_str());
      return 1;
    }
    return 0;
  }
  if (args.positionals.size() == 2 && args.positionals[0] == "shell-quote") {
    std::fputs(shell_quote(args.positionals[1]).c_str(), stdout);
    return 0;
  }
  if (args.positionals.size() == 1 && args.positionals[0] == "login-probe") {
    auto filter =
        "if length == 1 and (.[0] | type == \"object\" and (.loggedIn | type) "
        "== "
        "\"boolean\") then .[0] as $s | if $rc == 0 and $s.loggedIn == true "
        "and "
        "$s.authMethod == \"claude.ai\" and $s.apiProvider == \"firstParty\" "
        "then "
        "true elif $s.loggedIn == false then (null | halt_error(42)) elif $rc "
        "== 0 "
        "and $s.loggedIn == true and (($s.authMethod == \"none\" or "
        "$s.authMethod "
        "== \"oauth_token\" or $s.authMethod == \"api_key\" or $s.authMethod "
        "== "
        "\"api_key_helper\" or $s.authMethod == \"third_party\") or "
        "($s.authMethod == \"claude.ai\" and ($s.apiProvider == \"bedrock\" or "
        "$s.apiProvider == \"vertex\" or $s.apiProvider == \"foundry\" or "
        "$s.apiProvider == \"anthropicAws\" or $s.apiProvider == "
        "\"anthropicGoogleCloud\" or $s.apiProvider == \"mantle\" or "
        "$s.apiProvider == \"gateway\"))) then (null | halt_error(42)) else "
        "(null "
        "| halt_error(3)) end else (null | halt_error(3)) end";
    std::printf(
        "{ rc=0; out=\"$(env -u CLAUDE_CODE_OAUTH_TOKEN -u ANTHROPIC_API_KEY "
        "-u "
        "ANTHROPIC_AUTH_TOKEN \"${HOME}/.local/bin/claude\" auth status "
        "2>/dev/null)\" || rc=$?; [ \"$rc\" -eq 0 ] || [ \"$rc\" -eq 1 ] || { "
        "[ "
        "\"$rc\" -eq 42 ] && exit 3 || exit \"$rc\"; }; printf \"%%s\" "
        "\"$out\" | "
        "(cd / && jq -se --argjson rc \"$rc\" '%s') >/dev/null; }",
        filter);
    return 0;
  }
  if ((args.positionals.size() == 2 || args.positionals.size() == 3) &&
      args.positionals[0] == "launch") {
    auto line =
        "exec env -u CLAUDE_CODE_OAUTH_TOKEN -u ANTHROPIC_API_KEY -u "
        "ANTHROPIC_AUTH_TOKEN \"${HOME}/.local/bin/claude\" --name " +
        args.positionals[1] + " --remote-control " + args.positionals[1];
    if (args.positionals.size() == 3 && !args.positionals[2].empty()) {
      line += " -- " + shell_quote(args.positionals[2]);
    }
    std::fputs(line.c_str(), stdout);
    return 0;
  }
  std::fputs(
      "usage: cpp-core-guest-rc check-name|shell-quote|launch|login-probe "
      "...\n",
      stderr);
  return 2;
}
