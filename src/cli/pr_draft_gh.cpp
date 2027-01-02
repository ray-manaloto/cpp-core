// C++ conversion of dotfiles-v2 libexec/pr-draft/gh
// Apply the repository draft policy to Shipkit's direct PR calls.

#include <unistd.h>

#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "cpp-core/automation/process.hpp"

namespace {

struct json_value {
  enum class kind {
    null_value,
    boolean,
    number,
    string,
    array,
    object
  } type = kind::null_value;
  bool boolean = false;
  std::string text;
  std::vector<std::shared_ptr<json_value>> array;
  std::vector<std::pair<std::string, std::shared_ptr<json_value>>> object;
};

struct json_parser {
  std::string const& input;
  std::size_t pos = 0;

  void skip() {
    while (pos < input.size() &&
           std::isspace(static_cast<unsigned char>(input[pos]))) {
      ++pos;
    }
  }

  auto parse() -> json_value {
    skip();
    if (pos >= input.size()) {
      throw std::runtime_error("empty json");
    }
    char ch = input[pos];
    if (ch == '{') {
      return parse_object();
    }
    if (ch == '[') {
      return parse_array();
    }
    if (ch == '"') {
      json_value value;
      value.type = json_value::kind::string;
      value.text = parse_string();
      return value;
    }
    if (input.compare(pos, 4, "true") == 0) {
      pos += 4;
      json_value value;
      value.type = json_value::kind::boolean;
      value.boolean = true;
      return value;
    }
    if (input.compare(pos, 5, "false") == 0) {
      pos += 5;
      json_value value;
      value.type = json_value::kind::boolean;
      return value;
    }
    if (input.compare(pos, 4, "null") == 0) {
      pos += 4;
      return {};
    }
    json_value value;
    value.type = json_value::kind::number;
    auto start = pos;
    if (input[pos] == '-') {
      ++pos;
    }
    while (pos < input.size() &&
           (std::isdigit(static_cast<unsigned char>(input[pos])) ||
            input[pos] == '.' || input[pos] == 'e' || input[pos] == 'E' ||
            input[pos] == '+' || input[pos] == '-')) {
      ++pos;
    }
    value.text = input.substr(start, pos - start);
    return value;
  }

  auto parse_string() -> std::string {
    ++pos;
    std::string out;
    while (pos < input.size() && input[pos] != '"') {
      if (input[pos] == '\\' && pos + 1 < input.size()) {
        char esc = input[pos + 1];
        pos += 2;
        if (esc == 'n') {
          out.push_back('\n');
        } else if (esc == 't') {
          out.push_back('\t');
        } else if (esc == 'u' && pos + 4 <= input.size()) {
          out += "\\u" + input.substr(pos, 4);
          pos += 4;
        } else {
          out.push_back(esc);
        }
      } else {
        out.push_back(input[pos++]);
      }
    }
    if (pos < input.size()) {
      ++pos;
    }
    return out;
  }

  auto parse_array() -> json_value {
    ++pos;
    json_value value;
    value.type = json_value::kind::array;
    skip();
    if (pos < input.size() && input[pos] == ']') {
      ++pos;
      return value;
    }
    while (pos < input.size()) {
      value.array.push_back(std::make_shared<json_value>(parse()));
      skip();
      if (pos < input.size() && input[pos] == ',') {
        ++pos;
        continue;
      }
      if (pos < input.size() && input[pos] == ']') {
        ++pos;
        break;
      }
    }
    return value;
  }

  auto parse_object() -> json_value {
    ++pos;
    json_value value;
    value.type = json_value::kind::object;
    skip();
    if (pos < input.size() && input[pos] == '}') {
      ++pos;
      return value;
    }
    while (pos < input.size()) {
      skip();
      auto key = parse_string();
      skip();
      if (pos < input.size() && input[pos] == ':') {
        ++pos;
      }
      value.object.emplace_back(key, std::make_shared<json_value>(parse()));
      skip();
      if (pos < input.size() && input[pos] == ',') {
        ++pos;
        continue;
      }
      if (pos < input.size() && input[pos] == '}') {
        ++pos;
        break;
      }
    }
    return value;
  }
};

void dump_string(std::string const& text, std::string& out) {
  out.push_back('"');
  for (char raw : text) {
    auto ch = static_cast<unsigned char>(raw);
    if (ch == '"' || ch == '\\') {
      out.push_back('\\');
      out.push_back(static_cast<char>(ch));
    } else if (ch == '\n') {
      out += "\\n";
    } else if (ch < 0x20 || ch >= 0x80) {
      char buf[8];
      std::snprintf(buf, sizeof(buf), "\\u%04x", ch);
      out += buf;
    } else {
      out.push_back(static_cast<char>(ch));
    }
  }
  out.push_back('"');
}

void dump(json_value const& value, std::string& out) {
  switch (value.type) {
    case json_value::kind::null_value:
      out += "null";
      break;
    case json_value::kind::boolean:
      out += value.boolean ? "true" : "false";
      break;
    case json_value::kind::number:
      out += value.text;
      break;
    case json_value::kind::string:
      dump_string(value.text, out);
      break;
    case json_value::kind::array:
      out.push_back('[');
      for (std::size_t i = 0; i < value.array.size(); ++i) {
        if (i != 0) {
          out += ", ";
        }
        dump(*value.array[i], out);
      }
      out.push_back(']');
      break;
    case json_value::kind::object:
      out.push_back('{');
      for (std::size_t i = 0; i < value.object.size(); ++i) {
        if (i != 0) {
          out += ", ";
        }
        dump_string(value.object[i].first, out);
        out += ": ";
        dump(*value.object[i].second, out);
      }
      out.push_back('}');
      break;
  }
}

auto field(json_value& object, std::string const& key) -> json_value* {
  for (auto& item : object.object) {
    if (item.first == key) {
      return item.second.get();
    }
  }
  return nullptr;
}

void drop_field(json_value& object, std::string const& key) {
  for (auto it = object.object.begin(); it != object.object.end(); ++it) {
    if (it->first == key) {
      object.object.erase(it);
      return;
    }
  }
}

auto env_or_empty(char const* name) -> std::string {
  char const* value = std::getenv(name);
  return value == nullptr ? std::string{} : std::string{value};
}

auto env_required(char const* name) -> std::string {
  char const* value = std::getenv(name);
  if (value == nullptr) {
    throw std::runtime_error(std::string{"'"} + name + "'");
  }
  return value;
}

auto gh_output(std::string const& gh, std::vector<std::string> args)
    -> std::string {
  cpp_core::automation::process_spec spec;
  spec.argv = {gh};
  spec.argv.insert(spec.argv.end(), args.begin(), args.end());
  auto result = cpp_core::automation::run(spec);
  if (result.exit_code != 0) {
    std::exit(result.exit_code);
  }
  while (!result.stdout_str.empty() && (result.stdout_str.back() == '\n' ||
                                        result.stdout_str.back() == '\r')) {
    result.stdout_str.pop_back();
  }
  return result.stdout_str;
}

auto git_output(std::vector<std::string> args) -> std::string {
  cpp_core::automation::process_spec spec;
  spec.argv = {env_or_empty("DOTFILES_DRAFT_GIT")};
  spec.argv.insert(spec.argv.end(), args.begin(), args.end());
  auto result = cpp_core::automation::run(spec);
  if (result.exit_code != 0) {
    throw std::runtime_error("git failed");
  }
  while (!result.stdout_str.empty() && (result.stdout_str.back() == '\n' ||
                                        result.stdout_str.back() == '\r')) {
    result.stdout_str.pop_back();
  }
  return result.stdout_str;
}

auto verifier_path() -> std::string {
  auto configured = env_or_empty("DOTFILES_PR_SHIP_RECEIPTS");
  if (!configured.empty()) {
    return configured;
  }
  auto root = env_or_empty("DOTFILES_V2_ROOT");
  if (!root.empty()) {
    return root + "/tasks/py/pr_ship_receipts.py";
  }
  return "tasks/py/pr_ship_receipts.py";
}

void promote(std::string const& gh, std::string const& number,
             std::string const& repo, json_value& view) {
  auto head = git_output({"rev-parse", "HEAD"});
  if (head != env_or_empty("DOTFILES_DRAFT_HEAD")) {
    throw std::runtime_error(
        "pr:ship: local HEAD moved before draft promotion");
  }
  auto* head_oid = field(view, "headRefOid");
  if (head_oid == nullptr || head_oid->text != head) {
    return;
  }
  auto* cross = field(view, "isCrossRepository");
  auto* state = field(view, "state");
  auto* base = field(view, "baseRefName");
  auto* head_ref = field(view, "headRefName");
  auto* automerge = field(view, "autoMergeRequest");
  if (cross == nullptr || cross->boolean || state == nullptr ||
      state->text != "OPEN" || base == nullptr ||
      base->text != env_or_empty("DOTFILES_PR_BASE") || head_ref == nullptr ||
      head_ref->text != git_output({"branch", "--show-current"}) ||
      automerge == nullptr || automerge->type != json_value::kind::null_value) {
    throw std::runtime_error(
        "pr:ship: draft PR identity or auto-merge state changed");
  }
  cpp_core::automation::process_spec verify;
  verify.argv = {"python3",         "-I",     "-B",      verifier_path(),
                 "--draft-receipt", "--base", base->text};
  verify.inherit_stdio = true;
  if (cpp_core::automation::run(verify).exit_code != 0) {
    throw std::runtime_error("draft receipt verification failed");
  }
  if (git_output({"rev-parse", "HEAD"}) != head) {
    throw std::runtime_error(
        "local HEAD moved during draft receipt verification");
  }
  cpp_core::automation::process_spec ready;
  ready.argv = {gh, "pr", "ready", number, "-R", repo};
  ready.inherit_stdio = true;
  if (cpp_core::automation::run(ready).exit_code != 0) {
    throw std::runtime_error("gh pr ready failed");
  }
}

void ask_graphify(std::string const& gh, std::string const& number,
                  std::string const& repo) {
  auto asked = env_or_empty("DOTFILES_GRAPHIFY_ASKED");
  auto head = env_or_empty("DOTFILES_DRAFT_HEAD");
  std::string done = "-";
  std::string said;
  try {
    std::ifstream existing{asked};
    std::string previous;
    std::getline(existing, previous);
    if (previous.starts_with(head)) {
      return;
    }
    cpp_core::automation::process_spec view;
    view.argv = {
        gh,       "pr",
        "view",   number,
        "-R",     repo,
        "--json", "state,isDraft,headRefOid,reviews,statusCheckRollup"};
    view.timeout = std::chrono::milliseconds{10000};
    auto read = cpp_core::automation::run(view);
    if (read.exit_code != 0) {
      throw std::runtime_error("pr view failed");
    }
    json_parser parser{read.stdout_str};
    auto pr = parser.parse();
    bool waiting = false;
    if (auto* rollup = field(pr, "statusCheckRollup")) {
      for (auto& check : rollup->array) {
        auto* name = field(*check, "name");
        auto* status = field(*check, "status");
        if (name != nullptr && status != nullptr && name->text == "Graphify" &&
            status->text == "QUEUED") {
          waiting = true;
        }
      }
    }
    bool reviewed_any = false;
    bool reviewed_head = false;
    if (auto* reviews = field(pr, "reviews")) {
      for (auto& review : reviews->array) {
        auto* author = field(*review, "author");
        auto* login = author == nullptr ? nullptr : field(*author, "login");
        auto* commit = field(*review, "commit");
        auto* oid = commit == nullptr ? nullptr : field(*commit, "oid");
        if (login != nullptr && login->text == "graphify-labs") {
          reviewed_any = true;
          if (oid != nullptr && oid->text == head) {
            reviewed_head = true;
          }
        }
      }
    }
    auto* state = field(pr, "state");
    auto* draft = field(pr, "isDraft");
    auto* oid = field(pr, "headRefOid");
    if (state == nullptr || state->text != "OPEN" || draft == nullptr ||
        draft->boolean || oid == nullptr || oid->text != head || !waiting ||
        !reviewed_any || reviewed_head) {
      return;
    }
    done = head;
    {
      std::ofstream out{asked};
      out << done << " WARNING: the request to Graphify did not finish";
    }
    cpp_core::automation::process_spec person;
    person.argv = {gh, "api", "user", "--jq", ".type"};
    person.timeout = std::chrono::milliseconds{10000};
    auto who = cpp_core::automation::run(person);
    if (who.stderr_str.find("not accessible by integration") !=
        std::string::npos) {
      said =
          "gh is not signed in as a person, so Graphify starts by itself "
          "after its wait";
    } else {
      if (who.exit_code != 0) {
        throw std::runtime_error("gh api user failed");
      }
      cpp_core::automation::process_spec comment;
      comment.argv = {gh,   "pr", "comment", number,
                      "-R", repo, "--body",  "@graphify review"};
      comment.timeout = std::chrono::milliseconds{10000};
      if (cpp_core::automation::run(comment).exit_code != 0) {
        throw std::runtime_error("graphify comment failed");
      }
      said = "asked Graphify to review this follow-up push now";
    }
  } catch (std::exception const& exc) {
    said = std::string{"WARNING: could not ask Graphify for a review ("} +
           exc.what() + ")";
  }
  std::ofstream out{asked};
  out << done << ' ' << said;
}

void strip_adapter_path() {
  auto adapter = env_or_empty("DOTFILES_DRAFT_ADAPTER");
  std::string path = env_or_empty("PATH");
  std::string filtered;
  std::string current;
  auto flush = [&]() {
    if (current != adapter) {
      if (!filtered.empty()) {
        filtered.push_back(':');
      }
      filtered += current;
    }
    current.clear();
  };
  for (char ch : path) {
    if (ch == ':') {
      flush();
    } else {
      current.push_back(ch);
    }
  }
  flush();
  setenv("PATH", filtered.c_str(), 1);
}

[[noreturn]] void exec_gh(std::string const& gh,
                          std::vector<std::string> args) {
  std::vector<char*> cargv;
  cargv.push_back(const_cast<char*>(gh.c_str()));
  for (auto& arg : args) {
    cargv.push_back(arg.data());
  }
  cargv.push_back(nullptr);
  execvp(gh.c_str(), cargv.data());
  std::_Exit(127);
}

}  // namespace

int main(int argc, char** argv) {
  std::vector<std::string> args;
  for (int i = 1; i < argc; ++i) {
    args.emplace_back(argv[i]);
  }
  auto gh = env_or_empty("DOTFILES_DRAFT_GH");
  strip_adapter_path();
  auto parent = env_or_empty("DOTFILES_DRAFT_PARENT");
  bool direct = !parent.empty() && std::to_string(getppid()) == parent;
  try {
    if (direct && args.size() >= 2 && args[0] == "pr" && args[1] == "create") {
      args.emplace_back("--draft");
    } else if (direct && args.size() == 7 && args[0] == "pr" &&
               args[1] == "view" && args[3] == "-R" && args[5] == "--json") {
      auto marker = env_or_empty("DOTFILES_DRAFT_LEARN");
      std::vector<std::string> fields;
      std::string current;
      for (char ch : args[6] + ",") {
        if (ch == ',') {
          if (!current.empty()) {
            fields.push_back(current);
          }
          current.clear();
        } else {
          current.push_back(ch);
        }
      }
      auto add_field = [&](std::string const& name) {
        for (auto const& field_name : fields) {
          if (field_name == name) {
            return;
          }
        }
        fields.push_back(name);
      };
      add_field("isDraft");
      add_field("isCrossRepository");
      if (!marker.empty()) {
        add_field("body");
        add_field("commits");
      }
      std::string requested;
      for (auto const& name : fields) {
        if (!requested.empty()) {
          requested.push_back(',');
        }
        requested += name;
      }
      auto raw = gh_output(gh, {args[0], args[1], args[2], args[3], args[4],
                                args[5], requested});
      json_parser parser{raw};
      auto view = parser.parse();
      auto* draft = field(view, "isDraft");
      auto* cross = field(view, "isCrossRepository");
      if (draft == nullptr || cross == nullptr ||
          draft->type != json_value::kind::boolean ||
          cross->type != json_value::kind::boolean) {
        throw std::runtime_error("gh returned no draft or repository identity");
      }
      bool is_draft = draft->boolean;
      auto* oid = field(view, "headRefOid");
      if (!marker.empty() && oid != nullptr &&
          oid->text == env_required("DOTFILES_DRAFT_HEAD")) {
        cpp_core::automation::process_spec verify;
        verify.argv = {"python3",
                       "-I",
                       "-B",
                       "-c",
                       "import runpy,sys; from pathlib import Path; "
                       "runpy.run_path(sys.argv[1])['require_learn_checklist']("
                       "Path.cwd(), __import__('json').loads(sys.argv[2]))",
                       verifier_path(),
                       raw};
        auto checked = cpp_core::automation::run(verify);
        if (checked.exit_code != 0) {
          std::ofstream out{marker};
          out << "pr:ship: post-task-learn: " << checked.stderr_str;
          return 4;
        }
        std::vector<std::string> original;
        current.clear();
        for (char ch : args[6] + ",") {
          if (ch == ',') {
            if (!current.empty()) {
              original.push_back(current);
            }
            current.clear();
          } else {
            current.push_back(ch);
          }
        }
        auto wanted = [&](std::string const& name) {
          for (auto const& item : original) {
            if (item == name) {
              return true;
            }
          }
          return false;
        };
        if (!wanted("body")) {
          drop_field(view, "body");
        }
        if (!wanted("commits")) {
          drop_field(view, "commits");
        }
      }
      if (is_draft) {
        promote(gh, args[2], args[4], view);
      } else if (oid != nullptr &&
                 oid->text == env_required("DOTFILES_DRAFT_HEAD")) {
        ask_graphify(gh, args[2], args[4]);
      }
      drop_field(view, "isDraft");
      drop_field(view, "isCrossRepository");
      std::string dumped;
      dump(view, dumped);
      std::printf("%s\n", dumped.c_str());
      return 0;
    }
  } catch (std::exception const& exc) {
    std::fprintf(stderr, "pr:ship: invalid draft promotion state: %s\n",
                 exc.what());
    return 4;
  }
  exec_gh(gh, args);
}
