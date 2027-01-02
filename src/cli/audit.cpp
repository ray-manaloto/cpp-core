// C++ conversion of the cpp-core audit checkers in scripts/*.py.
// Subcommands match the Python entry points. Output is the Python output.

#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>  // NOLINT(build/c++17)
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "../audit/sha256.hpp"
#include "cpp-core/automation/process.hpp"

namespace fs = std::filesystem;
using cpp_core::audit::sha256_hex;
using cpp_core::automation::process_spec;
using cpp_core::automation::run;

namespace {

fs::path g_root;

auto read_text(fs::path const& path) -> std::string {
  std::ifstream in{path, std::ios::binary};
  return std::string{std::istreambuf_iterator<char>{in}, {}};
}

auto rel(fs::path const& path) -> std::string {
  std::error_code error;
  auto relative = fs::relative(path, g_root, error);
  return error ? path.string() : relative.generic_string();
}

auto git(std::vector<std::string> args) -> std::string {
  process_spec spec;
  spec.argv = {"git"};
  spec.argv.insert(spec.argv.end(), args.begin(), args.end());
  spec.cwd = g_root.string();
  auto result = run(spec);
  auto text = result.stdout_str;
  while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
    text.pop_back();
  }
  return text;
}

auto split_lines(std::string const& text) -> std::vector<std::string> {
  std::vector<std::string> lines;
  std::string current;
  for (char ch : text) {
    if (ch == '\n') {
      lines.push_back(current);
      current.clear();
    } else if (ch != '\r') {
      current.push_back(ch);
    }
  }
  lines.push_back(current);
  return lines;
}

auto trim(std::string text) -> std::string {
  auto not_space = [](unsigned char ch) { return !std::isspace(ch); };
  text.erase(text.begin(), std::find_if(text.begin(), text.end(), not_space));
  text.erase(std::find_if(text.rbegin(), text.rend(), not_space).base(),
             text.end());
  return text;
}

auto collapse(std::string const& text) -> std::string {
  std::string out;
  bool space = false;
  for (unsigned char ch : text) {
    if (std::isspace(ch)) {
      space = !out.empty();
    } else {
      if (space) {
        out.push_back(' ');
      }
      space = false;
      out.push_back(static_cast<char>(ch));
    }
  }
  return out;
}

auto json_escape(std::string const& text) -> std::string {
  std::string out = "\"";
  for (unsigned char ch : text) {
    if (ch == '"' || ch == '\\') {
      out.push_back('\\');
      out.push_back(static_cast<char>(ch));
    } else if (ch == '\n') {
      out += "\\n";
    } else if (ch < 0x20) {
      char buf[8];
      std::snprintf(buf, sizeof(buf), "\\u%04x", ch);
      out += buf;
    } else {
      out.push_back(static_cast<char>(ch));
    }
  }
  out.push_back('"');
  return out;
}

struct Json {
  enum class Kind {
    Null,
    Bool,
    Number,
    String,
    Array,
    Object
  } kind = Kind::Null;
  bool boolean = false;
  std::string text;
  std::vector<std::shared_ptr<Json>> array;
  std::vector<std::pair<std::string, std::shared_ptr<Json>>> object;
};

struct JsonParser {
  std::string const& input;
  std::size_t pos = 0;
  void skip() {
    while (pos < input.size() &&
           std::isspace(static_cast<unsigned char>(input[pos]))) {
      ++pos;
    }
  }
  auto parse() -> Json {
    skip();
    if (pos >= input.size()) {
      return {};
    }
    char ch = input[pos];
    if (ch == '{') {
      return parse_object();
    }
    if (ch == '[') {
      return parse_array();
    }
    if (ch == '"') {
      Json value;
      value.kind = Json::Kind::String;
      value.text = parse_string();
      return value;
    }
    if (input.compare(pos, 4, "true") == 0) {
      pos += 4;
      Json value;
      value.kind = Json::Kind::Bool;
      value.boolean = true;
      return value;
    }
    if (input.compare(pos, 5, "false") == 0) {
      pos += 5;
      Json value;
      value.kind = Json::Kind::Bool;
      return value;
    }
    if (input.compare(pos, 4, "null") == 0) {
      pos += 4;
      return {};
    }
    Json value;
    value.kind = Json::Kind::Number;
    auto start = pos;
    if (input[pos] == '-') {
      ++pos;
    }
    while (pos < input.size() &&
           (std::isdigit(static_cast<unsigned char>(input[pos])) ||
            input[pos] == '.')) {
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
        char esc = input[++pos];
        ++pos;
        if (esc == 'n') {
          out.push_back('\n');
        } else if (esc == 't') {
          out.push_back('\t');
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
  auto parse_array() -> Json {
    ++pos;
    Json value;
    value.kind = Json::Kind::Array;
    skip();
    if (pos < input.size() && input[pos] == ']') {
      ++pos;
      return value;
    }
    while (pos < input.size()) {
      value.array.push_back(std::make_shared<Json>(parse()));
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
  auto parse_object() -> Json {
    ++pos;
    Json value;
    value.kind = Json::Kind::Object;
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
      value.object.emplace_back(key, std::make_shared<Json>(parse()));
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

auto json_get(Json const& object, std::string const& key) -> Json const* {
  for (auto const& item : object.object) {
    if (item.first == key) {
      return item.second.get();
    }
  }
  return nullptr;
}

auto load_json(fs::path const& path) -> Json {
  auto text = read_text(path);
  JsonParser parser{text};
  return parser.parse();
}

auto find_root() -> fs::path {
  auto here = fs::current_path();
  for (auto path = here; !path.empty(); path = path.parent_path()) {
    if (fs::exists(path / "docs/cxx26-features-audit/open-items.md")) {
      return path;
    }
    if (path == path.parent_path()) {
      break;
    }
  }
  return here;
}

// ---- citations ----

struct Citation {
  std::string document;
  int line = 0;
  std::string file;
  int start = 0;
  int end = 0;
};

auto source_lines(fs::path const& path) -> std::vector<std::string> {
  auto text = read_text(path);
  auto lines = split_lines(text);
  if (!lines.empty() && lines.back().empty() && !text.empty() &&
      text.back() == '\n') {
    lines.pop_back();
  }
  return lines;
}

auto citable_files() -> std::vector<fs::path> {
  std::vector<fs::path> files;
  auto add_glob = [&](fs::path const& dir, auto pred) {
    if (!fs::exists(dir)) {
      return;
    }
    for (auto const& entry : fs::recursive_directory_iterator(dir)) {
      if (entry.is_regular_file() && pred(entry.path())) {
        files.push_back(entry.path());
      }
    }
  };
  auto ext = [](fs::path const& path,
                std::initializer_list<char const*> suffixes) {
    auto name = path.filename().string();
    for (auto* suffix : suffixes) {
      auto length = std::char_traits<char>::length(suffix);
      if (name.size() >= length &&
          name.compare(name.size() - length, length, suffix) == 0) {
        return true;
      }
    }
    return false;
  };
  add_glob(g_root / "modules", [&](fs::path const& path) {
    return ext(path, {".cppm", ".cpp", ".hpp"});
  });
  add_glob(g_root / "include",
           [&](fs::path const& path) { return ext(path, {".hpp"}); });
  add_glob(g_root / "src",
           [&](fs::path const& path) { return ext(path, {".cpp"}); });
  add_glob(g_root / "tests",
           [&](fs::path const& path) { return ext(path, {".cpp", ".hpp"}); });
  if (fs::exists(g_root / "CMakeLists.txt")) {
    files.push_back(g_root / "CMakeLists.txt");
  }
  add_glob(g_root / "cmake", [&](fs::path const& path) {
    return ext(path, {".cmake", ".json"});
  });
  if (fs::exists(g_root / "CMakePresets.json")) {
    files.push_back(g_root / "CMakePresets.json");
  }
  add_glob(g_root / "ports", [&](fs::path const& path) {
    return ext(path, {".cmake", ".json"});
  });
  if (fs::exists(g_root / "vcpkg.json")) {
    files.push_back(g_root / "vcpkg.json");
  }
  std::sort(files.begin(), files.end());
  files.erase(std::unique(files.begin(), files.end()), files.end());
  return files;
}

auto citable_prefix(std::string const& relative) -> bool {
  static char const* prefixes[] = {"modules",
                                   "include",
                                   "src",
                                   "tests",
                                   "cmake",
                                   "ports",
                                   "CMakeLists.txt",
                                   "CMakePresets.json",
                                   "vcpkg.json"};
  for (auto* prefix : prefixes) {
    if (relative == prefix || relative.starts_with(std::string{prefix} + "/")) {
      return true;
    }
  }
  return false;
}

auto resolve_citation(std::string const& raw) -> std::optional<fs::path> {
  auto candidate = g_root / raw;
  if (fs::is_regular_file(candidate)) {
    auto relative = rel(candidate);
    return citable_prefix(relative) ? std::optional<fs::path>{candidate}
                                    : std::nullopt;
  }
  auto files = citable_files();
  if (raw.find('/') == std::string::npos) {
    std::vector<fs::path> matches;
    for (auto const& path : files) {
      if (path.filename() == raw) {
        matches.push_back(path);
      }
    }
    if (matches.size() == 1) {
      return matches[0];
    }
    return std::nullopt;
  }
  auto suffix = "/" + raw;
  std::vector<fs::path> tails;
  for (auto const& path : files) {
    if (rel(path).ends_with(suffix)) {
      tails.push_back(path);
    }
  }
  if (tails.size() == 1) {
    return tails[0];
  }
  return std::nullopt;
}

auto code_spans(std::string const& line) -> std::vector<std::pair<int, int>> {
  std::vector<std::pair<int, int>> spans;
  std::size_t index = 0;
  while (true) {
    auto opening = line.find('`', index);
    if (opening == std::string::npos) {
      break;
    }
    auto closing = line.find('`', opening + 1);
    if (closing == std::string::npos) {
      break;
    }
    spans.emplace_back(static_cast<int>(opening), static_cast<int>(closing));
    index = closing + 1;
  }
  return spans;
}

auto span_of(std::vector<std::pair<int, int>> const& spans, int position)
    -> std::optional<int> {
  for (std::size_t i = 0; i < spans.size(); ++i) {
    if (spans[i].first < position && position < spans[i].second) {
      return static_cast<int>(i);
    }
  }
  return std::nullopt;
}

auto is_heading(std::string const& line) -> bool {
  std::size_t i = 0;
  while (i < line.size() && line[i] == '#') {
    ++i;
  }
  return i >= 1 && i <= 6 && i < line.size() &&
         std::isspace(static_cast<unsigned char>(line[i])) &&
         i + 1 < line.size() &&
         !std::isspace(static_cast<unsigned char>(line[i + 1]));
}

auto scan_document(std::string const& text, std::string const& document)
    -> std::vector<Citation> {
  static std::regex const token{
      R"((<[A-Za-z0-9_./+-]+>):(\d+)(?:-(\d+))?|([A-Za-z0-9_./-]+\.(?:cppm|hpp|cpp|cmake|json|txt|h|md))(?::(\d+)(?:-(\d+))?)?|(`):(\d+)(?:-(\d+))?|(,)\s*(\d+)(?:-(\d+))?)"};
  std::vector<Citation> found;
  std::optional<std::string> context;
  bool in_fence = false;
  auto lines = split_lines(text);
  if (!lines.empty() && lines.back().empty()) {
    lines.pop_back();
  }
  int number = 0;
  for (auto const& line : lines) {
    ++number;
    auto stripped = line;
    auto first = stripped.find_first_not_of(" \t");
    if (first != std::string::npos && stripped.compare(first, 3, "```") == 0) {
      in_fence = !in_fence;
    }
    if (trim(line).empty() || (!in_fence && is_heading(line))) {
      context.reset();
    }
    auto spans = code_spans(line);
    std::optional<int> previous_end;
    std::optional<int> previous_span;
    for (auto it = std::sregex_iterator(line.begin(), line.end(), token);
         it != std::sregex_iterator(); ++it) {
      auto const& match = *it;
      if (match[1].matched) {
        context.reset();
        previous_end.reset();
        continue;
      }
      if (match[4].matched) {
        auto path = resolve_citation(match[4].str());
        context = path ? std::optional<std::string>{rel(*path)} : std::nullopt;
        if (!path || !match[5].matched) {
          previous_end.reset();
          continue;
        }
        int start = std::stoi(match[5].str());
        int end = match[6].matched ? std::stoi(match[6].str()) : start;
        found.push_back({document, number, *context, start, end});
        previous_end = static_cast<int>(match.position() + match.length());
        previous_span = span_of(spans, static_cast<int>(match.position()));
        continue;
      }
      if (match[7].matched) {
        if (context) {
          int start = std::stoi(match[8].str());
          int end = match[9].matched ? std::stoi(match[9].str()) : start;
          found.push_back({document, number, *context, start, end});
          previous_end = static_cast<int>(match.position() + match.length());
          previous_span =
              span_of(spans, static_cast<int>(match.position()) + 1);
        }
        continue;
      }
      if (context && previous_end &&
          trim(line.substr(static_cast<std::size_t>(*previous_end),
                           static_cast<std::size_t>(match.position()) -
                               static_cast<std::size_t>(*previous_end)))
              .empty()) {
        auto span = span_of(spans, static_cast<int>(match.position()));
        if (span && previous_span && *span == *previous_span) {
          int start = std::stoi(match[11].str());
          int end = match[12].matched ? std::stoi(match[12].str()) : start;
          found.push_back({document, number, *context, start, end});
          previous_end = static_cast<int>(match.position() + match.length());
          previous_span = span;
          continue;
        }
      }
      previous_end.reset();
    }
  }
  return found;
}

auto all_citations() -> std::vector<Citation> {
  std::vector<Citation> found;
  std::vector<fs::path> docs;
  for (auto const& entry :
       fs::directory_iterator(g_root / "docs/cxx26-features-audit")) {
    if (entry.path().extension() == ".md" &&
        entry.path().filename() != "read-gap.md") {
      docs.push_back(entry.path());
    }
  }
  std::sort(docs.begin(), docs.end());
  for (auto const& document : docs) {
    auto scanned =
        scan_document(read_text(document), document.filename().string());
    found.insert(found.end(), scanned.begin(), scanned.end());
  }
  return found;
}

auto line_hash(std::string const& line) -> std::string {
  std::string normalized;
  for (unsigned char ch : line) {
    if (!std::isspace(ch)) {
      normalized.push_back(static_cast<char>(ch));
    }
  }
  return "sha256:" + sha256_hex(normalized);
}

auto slugify(std::string text) -> std::string {
  text = trim(text);
  for (char& ch : text) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  std::string kept;
  for (unsigned char ch : text) {
    if (std::isalnum(ch) || ch == '_' || ch == '-' || std::isspace(ch) ||
        ch >= 0x80) {
      kept.push_back(static_cast<char>(ch));
    }
  }
  std::string slug;
  bool dash = false;
  for (unsigned char ch : kept) {
    if (std::isspace(ch)) {
      dash = !slug.empty();
    } else {
      if (dash) {
        slug.push_back('-');
      }
      dash = false;
      slug.push_back(static_cast<char>(ch));
    }
  }
  while (!slug.empty() && slug.front() == '-') {
    slug.erase(slug.begin());
  }
  while (!slug.empty() && slug.back() == '-') {
    slug.pop_back();
  }
  return slug;
}

auto split_row(std::string line) -> std::vector<std::string> {
  line = trim(line);
  if (!line.empty() && line.front() == '|') {
    line.erase(line.begin());
  }
  if (!line.empty() && line.back() == '|') {
    line.pop_back();
  }
  std::vector<std::string> cells;
  std::string current;
  for (char ch : line) {
    if (ch == '|') {
      cells.push_back(trim(current));
      current.clear();
    } else {
      current.push_back(ch);
    }
  }
  cells.push_back(trim(current));
  return cells;
}

auto short_title(std::string text, std::size_t limit = 140) -> std::string {
  text = collapse(text);
  if (text.size() <= limit) {
    return text;
  }
  auto cut = text.substr(0, limit);
  auto space = cut.rfind(' ');
  if (space != std::string::npos) {
    cut = cut.substr(0, space);
  }
  return cut + "...";
}

auto classify(std::string settled) -> std::string {
  for (char& ch : settled) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  if (settled.find("owner decision") != std::string::npos) {
    return "owner-decision";
  }
  if (settled.find("a decision now") != std::string::npos) {
    return "decided";
  }
  if (settled.find("build-system change") != std::string::npos) {
    return "build-system-change";
  }
  if (settled.find("compile") != std::string::npos ||
      settled.find("scratch translation unit") != std::string::npos) {
    return "compile";
  }
  if (settled.find("run") != std::string::npos) {
    return "run";
  }
  if (settled.find("preprocessor") != std::string::npos) {
    return "preprocessor";
  }
  if (settled.find("reading") != std::string::npos) {
    return "reading";
  }
  return "other";
}

auto kind_for(std::string const& id) -> std::string {
  auto prefix = id.substr(0, id.rfind('-'));
  if (prefix == "DEF") {
    return "defect";
  }
  if (prefix == "COV") {
    return "work-item";
  }
  return "question";
}

auto category_for(std::string const& id) -> std::string {
  static std::set<std::string> const owner{
      "FMT-14",  "QUIL-9",  "TOOL-13", "TOOL-14", "BUILD-1",
      "BUILD-2", "BUILD-3", "BUILD-4", "BUILD-5", "BUILD-7",
      "BUILD-8", "BUILD-9", "ENV-2",   "ENV-3"};
  if (owner.contains(id)) {
    return "owner-decision";
  }
  if (id == "BUILD-6") {
    return "reading";
  }
  auto prefix = id.substr(0, id.rfind('-'));
  if (prefix == "DEF") {
    return "fix-and-test";
  }
  if (prefix == "COV") {
    return "test";
  }
  if (prefix == "FMT" || prefix == "QUIL" || prefix == "MOD" ||
      prefix == "REFL" || prefix == "MAC" || prefix == "TOOL") {
    return "compile";
  }
  if (prefix == "BUILD" || prefix == "ENV") {
    return "owner-decision";
  }
  if (prefix == "VCPKG") {
    return "reading";
  }
  return "other";
}

auto render_index() -> std::string {
  auto lines = split_lines(
      read_text(g_root / "docs/cxx26-features-audit/open-items.md"));
  std::string source_date;
  for (std::size_t i = 0; i < lines.size() && i < 10; ++i) {
    if (lines[i].starts_with("**Date:**")) {
      source_date = trim(lines[i].substr(9));
      break;
    }
  }
  struct Item {
    std::map<std::string, std::string> fields;
    int section = 0;
  };
  std::vector<Item> items;
  std::map<std::string, Item> defects;
  std::vector<Item> answered;
  int section = 0;
  std::string section_title;
  std::string section_anchor;
  static std::regex const section_re{R"(^## (\d+)\.\s+(.*)$)"};
  static std::regex const defect_re{R"(^###\s+(DEF-\d+)\s+-\s+(.*)$)"};
  static std::regex const id_re{R"([A-Z]+-\d+)"};
  for (auto const& line : lines) {
    std::smatch match;
    if (std::regex_match(line, match, section_re)) {
      section = std::stoi(match[1].str());
      section_title = trim(match[2].str());
      section_anchor = std::to_string(section) + "-" + slugify(section_title);
      continue;
    }
    if (std::regex_match(line, match, defect_re)) {
      Item item;
      item.fields = {
          {"id", match[1].str()},
          {"title", short_title(match[2].str())},
          {"kind", "defect"},
          {"category", "fix-and-test"},
          {"state", "open"},
          {"section_title", "The issues - known defects, to fix"},
          {"doc", "docs/cxx26-features-audit/open-items.md#" + section_anchor},
          {"settled_by", "a fix and a test"}};
      item.section = 1;
      defects[match[1].str()] = item;
      continue;
    }
    if (!line.starts_with("|")) {
      continue;
    }
    auto cells = split_row(line);
    if (cells.size() < 2 || !std::regex_match(cells[0], id_re)) {
      continue;
    }
    if (section >= 2 && section <= 11) {
      if (cells.size() < 3) {
        continue;
      }
      Item item;
      auto settled = cells[2];
      auto category = classify(settled);
      if (cells[0].starts_with("COV-")) {
        category = "test";
        settled = "a test";
      }
      item.fields = {
          {"id", cells[0]},
          {"title", short_title(cells[1])},
          {"kind", kind_for(cells[0])},
          {"category", category},
          {"state", "open"},
          {"section_title", section_title},
          {"doc", "docs/cxx26-features-audit/open-items.md#" + section_anchor},
          {"settled_by", settled}};
      item.section = section;
      items.push_back(item);
    } else if (section == 13) {
      if (cells.size() < 5) {
        continue;
      }
      Item item;
      auto state = cells[2];
      for (char& ch : state) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
      }
      item.fields = {
          {"id", cells[0]},
          {"title", short_title(cells[1])},
          {"kind", kind_for(cells[0])},
          {"category", category_for(cells[0])},
          {"state",
           state.starts_with("contingent") ? "contingent" : "answered"},
          {"section_title", section_title},
          {"doc", "docs/cxx26-features-audit/open-items.md#" + section_anchor},
          {"settled_by", cells[3]},
          {"evidence", cells[4]}};
      item.section = section;
      answered.push_back(item);
    }
  }
  for (auto const& [_, item] : defects) {
    items.push_back(item);
  }
  auto by_id = [](Item const& a, Item const& b) {
    return a.fields.at("id") < b.fields.at("id");
  };
  std::sort(items.begin(), items.end(), by_id);
  std::sort(answered.begin(), answered.end(), by_id);

  auto tally = [](std::vector<Item> const& list, std::string const& key) {
    std::map<std::string, int> counts;
    for (auto const& item : list) {
      counts[item.fields.at(key)] += 1;
    }
    return counts;
  };
  int open_count = 0;
  for (auto const& item : items) {
    if (item.fields.at("state") == "open") {
      ++open_count;
    }
  }
  int answered_count = 0;
  int contingent_count = 0;
  for (auto const& item : answered) {
    if (item.fields.at("state") == "answered") {
      ++answered_count;
    } else {
      ++contingent_count;
    }
  }

  struct Part {
    int number = 0;
    std::string file;
    std::string subject;
  };
  std::vector<Part> parts;
  bool in_parts = false;
  for (auto const& line :
       split_lines(read_text(g_root / "docs/cxx26-features-audit/README.md"))) {
    if (line.starts_with("## ")) {
      auto title = trim(line);
      for (char& ch : title) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
      }
      in_parts = title == "## the parts";
      continue;
    }
    if (!in_parts || !line.starts_with("|")) {
      continue;
    }
    auto cells = split_row(line);
    if (cells.size() < 3 || cells[0].empty() ||
        !std::all_of(cells[0].begin(), cells[0].end(),
                     [](unsigned char ch) { return std::isdigit(ch); })) {
      continue;
    }
    Part part;
    part.number = std::stoi(cells[0]);
    auto open = cells[1].find('(');
    auto close = cells[1].find(')');
    part.file =
        open != std::string::npos && close != std::string::npos && close > open
            ? cells[1].substr(open + 1, close - open - 1)
            : cells[1];
    part.subject = short_title(cells[2], 120);
    parts.push_back(part);
  }

  auto dump_counts = [](std::map<std::string, int> const& counts, int indent) {
    std::string out = "{\n";
    std::size_t i = 0;
    for (auto const& [key, value] : counts) {
      out += std::string(static_cast<std::size_t>(indent + 2), ' ') +
             json_escape(key) + ": " + std::to_string(value);
      out += ++i == counts.size() ? "\n" : ",\n";
    }
    out += std::string(static_cast<std::size_t>(indent), ' ') + "}";
    return out;
  };
  auto dump_item = [](Item const& item) {
    std::string out = "    {\n";
    std::vector<std::string> keys;
    for (auto const& [key, _] : item.fields) {
      keys.push_back(key);
    }
    keys.push_back("section");
    std::sort(keys.begin(), keys.end());
    for (std::size_t i = 0; i < keys.size(); ++i) {
      out += "      " + json_escape(keys[i]) + ": ";
      if (keys[i] == "section") {
        out += std::to_string(item.section);
      } else {
        out += json_escape(item.fields.at(keys[i]));
      }
      out += i + 1 == keys.size() ? "\n" : ",\n";
    }
    out += "    }";
    return out;
  };

  std::string out = "{\n";
  out += "  \"answered_items\": [\n";
  for (std::size_t i = 0; i < answered.size(); ++i) {
    out += dump_item(answered[i]);
    out += i + 1 == answered.size() ? "\n" : ",\n";
  }
  out += "  ],\n";
  out += "  \"counts\": {\n";
  out += "    \"answered\": " + std::to_string(answered_count) + ",\n";
  out += "    \"by_category\": " + dump_counts(tally(items, "category"), 4) +
         ",\n";
  std::map<std::string, int> prefixes;
  for (auto const& item : items) {
    auto id = item.fields.at("id");
    prefixes[id.substr(0, id.rfind('-'))] += 1;
  }
  out += "    \"by_kind\": " + dump_counts(tally(items, "kind"), 4) + ",\n";
  out += "    \"by_prefix\": " + dump_counts(prefixes, 4) + ",\n";
  out += "    \"contingent\": " + std::to_string(contingent_count) + ",\n";
  out += "    \"open\": " + std::to_string(open_count) + "\n";
  out += "  },\n";
  out += "  \"generated_by\": \"scripts/audit_index.py\",\n";
  out += "  \"items\": [\n";
  for (std::size_t i = 0; i < items.size(); ++i) {
    out += dump_item(items[i]);
    out += i + 1 == items.size() ? "\n" : ",\n";
  }
  out += "  ],\n";
  out += "  \"parts\": [\n";
  for (std::size_t i = 0; i < parts.size(); ++i) {
    out += "    {\n";
    out += "      \"file\": " + json_escape(parts[i].file) + ",\n";
    out += "      \"part\": " + std::to_string(parts[i].number) + ",\n";
    out += "      \"subject\": " + json_escape(parts[i].subject) + "\n";
    out += "    }";
    out += i + 1 == parts.size() ? "\n" : ",\n";
  }
  out += "  ],\n";
  out += "  \"schema\": 1,\n";
  out += "  \"source\": \"docs/cxx26-features-audit/open-items.md\",\n";
  out += "  \"source_date\": " + json_escape(source_date) + "\n";
  out += "}\n";
  return out;
}

auto index_check() -> int {
  auto path = g_root / "docs/cxx26-features-audit/audit-index.json";
  if (!fs::exists(path)) {
    std::fprintf(stderr,
                 "missing: docs/cxx26-features-audit/audit-index.json\n");
    return 1;
  }
  if (read_text(path) != render_index()) {
    std::fprintf(stderr,
                 "stale: docs/cxx26-features-audit/audit-index.json - run "
                 "`mise run audit:index`\n");
    return 1;
  }
  std::puts("the registry is up to date");
  return 0;
}

auto library_files() -> std::vector<fs::path> {
  std::vector<fs::path> files;
  for (auto const& path : citable_files()) {
    auto relative = rel(path);
    if (relative.starts_with("modules/") || relative.starts_with("include/") ||
        relative.starts_with("src/") || relative.starts_with("tests/")) {
      files.push_back(path);
    }
  }
  return files;
}

auto strip_comments(std::string const& text) -> std::string {
  std::string out;
  bool in_block = false;
  bool in_string = false;
  bool in_char = false;
  for (std::size_t i = 0; i < text.size();) {
    char ch = text[i];
    char next = i + 1 < text.size() ? text[i + 1] : '\0';
    if (in_block) {
      if (ch == '*' && next == '/') {
        in_block = false;
        out.push_back(' ');
        i += 2;
        continue;
      }
      if (ch == '\n') {
        out.push_back('\n');
      }
      ++i;
      continue;
    }
    if (!in_string && !in_char) {
      if (ch == '/' && next == '*') {
        in_block = true;
        i += 2;
        continue;
      }
      if (ch == '/' && next == '/') {
        while (i < text.size() && text[i] != '\n') {
          ++i;
        }
        continue;
      }
    }
    if (ch == '"' && !in_char) {
      in_string = !in_string;
    } else if (ch == '\'' && !in_string) {
      in_char = !in_char;
    } else if (ch == '\n') {
      in_string = false;
      in_char = false;
    }
    out.push_back(ch);
    ++i;
  }
  return out;
}

auto acceptance_problems() -> std::vector<std::string> {
  std::vector<std::string> problems;
  std::vector<fs::path> inputs = {
      g_root / "include/cpp-core/logging/internal.hpp",
      g_root / "modules/logging/format.hpp",
      g_root / "modules/logging/logging.cppm",
      g_root / "modules/exec/exec.cppm",
      g_root / "modules/threads/threads.cppm"};
  std::set<std::string> tracked;
  auto listed = git({"ls-files", "-z", "--", "include", "modules/logging"});
  std::string current;
  auto consider = [&](std::string const& name) {
    if (name.empty()) {
      return;
    }
    fs::path path{name};
    auto suffix = path.extension().string();
    if (suffix != ".h" && suffix != ".hh" && suffix != ".hpp" &&
        suffix != ".hxx" && suffix != ".inl") {
      return;
    }
    if (!fs::is_regular_file(g_root / path)) {
      return;
    }
    if (path.begin()->string() == "include") {
      tracked.insert(fs::relative(path, "include").generic_string());
    } else if (path.string().starts_with("modules/logging/")) {
      tracked.insert(fs::relative(path, "modules/logging").generic_string());
    }
  };
  for (char ch : listed) {
    if (ch == '\0') {
      consider(current);
      current.clear();
    } else {
      current.push_back(ch);
    }
  }
  consider(current);
  int foreign = 0;
  static std::regex const include_re{R"(^\s*#\s*include\s*[<"]([^>"]+)[>"])"};
  for (auto const& path : inputs) {
    auto text = strip_comments(read_text(path));
    for (auto const& line : split_lines(text)) {
      std::smatch match;
      if (std::regex_search(line, match, include_re) &&
          !tracked.contains(match[1].str())) {
        ++foreign;
      }
    }
  }
  int macros = 0;
  std::set<std::string> defined;
  static std::regex const define_re{R"(^\s*#\s*define\s+(\w+))"};
  for (auto const& path : library_files()) {
    for (auto const& line : split_lines(read_text(path))) {
      std::smatch match;
      if (std::regex_search(line, match, define_re)) {
        defined.insert(match[1].str());
      }
    }
  }
  macros = static_cast<int>(defined.size());

  auto interface = read_text(g_root / "modules/logging/logging.cppm");
  std::set<std::string> api;
  static std::regex const exported{R"(^(?:\[\[nodiscard\]\] )?auto (\w+)\()"};
  bool in_export = false;
  for (auto const& line : split_lines(interface)) {
    if (line.starts_with("export namespace ")) {
      in_export = true;
      continue;
    }
    if (!in_export) {
      continue;
    }
    if (line.starts_with("}  // namespace")) {
      break;
    }
    std::smatch match;
    if (std::regex_search(line, match, exported)) {
      api.insert(match[1].str());
    }
  }
  std::string tests;
  for (auto const& path : library_files()) {
    auto relative = rel(path);
    if (relative.starts_with("tests/") &&
        !relative.starts_with("tests/consumer/")) {
      tests += read_text(path);
      tests.push_back('\n');
    }
  }
  int untested = 0;
  for (auto const& name : api) {
    std::regex call{"\\b" + name + R"(\s*\()"};
    if (!std::regex_search(tests, call)) {
      ++untested;
    }
  }
  auto bar = load_json(g_root / "docs/cxx26-features-audit/acceptance.json");
  auto* limits = json_get(bar, "limits");
  std::map<std::string, int> observed{
      {"interface.standard_library_includes", foreign},
      {"macros.defined_by_the_project", macros},
      {"api.exported_functions_untested", untested}};
  if (limits != nullptr) {
    for (auto const& limit : limits->array) {
      auto* metric = json_get(*limit, "metric");
      auto* maximum = json_get(*limit, "maximum");
      if (metric == nullptr || maximum == nullptr) {
        continue;
      }
      int value = observed[metric->text];
      int max = std::stoi(maximum->text);
      if (value > max) {
        problems.push_back(metric->text + ": " + std::to_string(value) +
                           " is above the maximum of " + std::to_string(max));
      }
    }
  }
  return problems;
}

auto anchor_check() -> int;

auto capture_anchor_problems() -> std::vector<std::string> {
  std::vector<std::string> problems;
  // anchor_check prints the public report. Re-run the comparison by invoking
  // the same function after redirecting stdout into a pipe is heavier than
  // repeating the call and reading the baseline status. A non-zero anchor check
  // is one failure; the problem lines are recovered from a second pass over the
  // same rules.
  int fds[2];
  if (pipe(fds) != 0) {
    return {"the citation check could not start"};
  }
  fflush(stdout);
  int saved = dup(STDOUT_FILENO);
  dup2(fds[1], STDOUT_FILENO);
  close(fds[1]);
  int rc = anchor_check();
  fflush(stdout);
  dup2(saved, STDOUT_FILENO);
  close(saved);
  std::string text;
  char buf[4096];
  ssize_t n = 0;
  while ((n = read(fds[0], buf, sizeof(buf))) > 0) {
    text.append(buf, static_cast<std::size_t>(n));
  }
  close(fds[0]);
  if (rc == 0) {
    return {};
  }
  for (auto const& line : split_lines(text)) {
    auto stripped = trim(line);
    if (stripped.starts_with("problem:")) {
      problems.push_back(trim(stripped.substr(8)));
    }
  }
  if (problems.empty()) {
    problems.push_back(
        "the citations have drifted - re-anchor them and run `mise run "
        "audit:anchor`");
  }
  return problems;
}

auto verify_audit(bool quiet) -> int {
  auto rendered = render_index();
  auto index = [&]() {
    JsonParser parser{rendered};
    return parser.parse();
  }();
  auto* counts = json_get(index, "counts");
  auto* parts = json_get(index, "parts");
  int open_count = counts ? std::stoi(json_get(*counts, "open")->text) : 0;
  int answered_count =
      counts ? std::stoi(json_get(*counts, "answered")->text) : 0;
  int contingent_count =
      counts ? std::stoi(json_get(*counts, "contingent")->text) : 0;
  int part_count = parts ? static_cast<int>(parts->array.size()) : 0;
  std::printf("the audit: %d open, %d answered, %d contingent, %d parts\n",
              open_count, answered_count, contingent_count, part_count);

  int failures = 0;
  auto report = [&](char const* name,
                    std::vector<std::string> const& problems) {
    if (!problems.empty()) {
      ++failures;
      std::printf("  FAIL  %s\n", name);
      for (auto const& problem : problems) {
        std::printf("        %s\n", problem.c_str());
      }
    } else if (!quiet) {
      std::printf("  ok    %s\n", name);
    }
  };

  std::vector<std::string> registry;
  auto index_path = g_root / "docs/cxx26-features-audit/audit-index.json";
  if (!fs::exists(index_path)) {
    registry.push_back(
        "missing docs/cxx26-features-audit/audit-index.json - run `mise run "
        "audit:index`");
  } else if (read_text(index_path) != rendered) {
    registry.push_back(
        "docs/cxx26-features-audit/audit-index.json is stale - run `mise run "
        "audit:index` "
        "and commit the result");
  }
  report("the committed registry is up to date", registry);

  report("the audit's citations still point at the code they name",
         capture_anchor_problems());

  report("the acceptance bar holds", acceptance_problems());

  auto parsed = [&]() {
    JsonParser parser{rendered};
    return parser.parse();
  }();
  auto* items = json_get(parsed, "items");
  auto* answered_items = json_get(parsed, "answered_items");
  std::map<std::string, int> seen;
  auto note_id = [&](Json const& item) {
    if (auto* id = json_get(item, "id")) {
      seen[id->text] += 1;
    }
  };
  if (items != nullptr) {
    for (auto const& item : items->array) {
      note_id(*item);
    }
  }
  if (answered_items != nullptr) {
    for (auto const& item : answered_items->array) {
      note_id(*item);
    }
  }
  std::vector<std::string> duplicates;
  for (auto const& [id, count] : seen) {
    if (count > 1) {
      duplicates.push_back(id + " appears " + std::to_string(count) +
                           " times in the registry");
    }
  }
  report("no duplicate item IDs", duplicates);

  std::vector<fs::path> docs;
  for (auto const& entry :
       fs::directory_iterator(g_root / "docs/cxx26-features-audit")) {
    if (entry.path().extension() == ".md") {
      docs.push_back(entry.path());
    }
  }
  docs.push_back(g_root / "PARKED.md");
  docs.push_back(g_root / "README.md");
  std::sort(docs.begin(), docs.end());
  static std::regex const id_mention{
      R"(\b((?:DEF|FMT|QUIL|TOOL|MOD|REFL|MAC|COV|BUILD|VCPKG|ENV)-\d+)\b)"};
  std::vector<std::string> dangling;
  for (auto const& path : docs) {
    int number = 0;
    for (auto const& line : split_lines(read_text(path))) {
      ++number;
      for (auto it = std::sregex_iterator(line.begin(), line.end(), id_mention);
           it != std::sregex_iterator(); ++it) {
        if (!seen.contains((*it)[1].str())) {
          dangling.push_back(rel(path) + ":" + std::to_string(number) +
                             " references " + (*it)[1].str() +
                             ", which is not in the registry");
        }
      }
    }
  }
  report("every referenced item ID resolves", dangling);

  std::set<std::string> open_ids;
  std::set<std::string> answered_ids;
  if (items != nullptr) {
    for (auto const& item : items->array) {
      if (json_get(*item, "state")->text == "open") {
        open_ids.insert(json_get(*item, "id")->text);
      }
    }
  }
  if (answered_items != nullptr) {
    for (auto const& item : answered_items->array) {
      answered_ids.insert(json_get(*item, "id")->text);
    }
  }
  std::vector<std::string> both;
  for (auto const& id : open_ids) {
    if (answered_ids.contains(id)) {
      both.push_back(id + " is listed as both open and answered");
    }
  }
  report("an item is not open and answered at the same time", both);

  std::set<std::string> owner;
  auto collect_owner = [&](Json const* list) {
    if (list == nullptr) {
      return;
    }
    for (auto const& item : list->array) {
      if (json_get(*item, "category")->text == "owner-decision") {
        owner.insert(json_get(*item, "id")->text);
      }
    }
  };
  collect_owner(items);
  collect_owner(answered_items);
  std::set<std::string> headings;
  static std::regex const heading_re{R"(^### ([A-Z]+-\d+)\b)"};
  for (auto const& line : split_lines(
           read_text(g_root / "docs/cxx26-features-audit/decisions.md"))) {
    std::smatch match;
    if (std::regex_search(line, match, heading_re)) {
      headings.insert(match[1].str());
    }
  }
  std::vector<std::string> decisions;
  std::set<std::string> union_ids = owner;
  union_ids.insert(headings.begin(), headings.end());
  for (auto const& id : union_ids) {
    if (owner.contains(id) != headings.contains(id)) {
      decisions.push_back(id + (owner.contains(id)
                                    ? " is in the open/answered list only"
                                    : " is in the decisions sheet only"));
    }
  }
  if (owner.size() != headings.size()) {
    decisions.push_back(std::to_string(owner.size()) + " owner decisions but " +
                        std::to_string(headings.size()) + " headings");
  }
  report("the decisions sheet matches the owner-decision items", decisions);

  auto prefix_count = [&](char const* prefix) {
    auto* by_prefix = json_get(*counts, "by_prefix");
    auto* value = by_prefix == nullptr ? nullptr : json_get(*by_prefix, prefix);
    return value == nullptr ? 0 : std::stoi(value->text);
  };
  int owner_count = 0;
  if (auto* by_category = json_get(*counts, "by_category")) {
    if (auto* value = json_get(*by_category, "owner-decision")) {
      owner_count = std::stoi(value->text);
    }
  }
  std::string breakdown =
      std::to_string(prefix_count("DEF")) + " defects, " +
      std::to_string(prefix_count("FMT")) + " fmt/`constexpr` questions, " +
      std::to_string(prefix_count("QUIL")) + " quill questions, " +
      std::to_string(prefix_count("TOOL")) + " tooling questions, " +
      std::to_string(prefix_count("MOD")) + " `import std;` questions, " +
      std::to_string(prefix_count("REFL")) + " reflection questions, " +
      std::to_string(prefix_count("MAC")) + " macro questions, " +
      std::to_string(prefix_count("COV")) + " coverage to-dos, " +
      std::to_string(prefix_count("BUILD")) + " build questions and " +
      std::to_string(prefix_count("ENV")) + " environment questions - **" +
      std::to_string(open_count) + " in all**";
  std::string summary = "**" + std::to_string(open_count) +
                        " open items**: " + std::to_string(owner_count) +
                        " owner decisions, 0 registry reads, " +
                        std::to_string(open_count - owner_count) +
                        " settled by a compile, a run or a preprocessor pass";
  auto parked_flat = collapse(read_text(g_root / "PARKED.md"));
  std::vector<std::string> count_problems;
  if (parked_flat.find(collapse(breakdown)) == std::string::npos) {
    count_problems.push_back(
        "PARKED.md's breakdown does not match the registry. It should say:\n   "
        " " +
        breakdown);
  }
  if (parked_flat.find(collapse(summary)) == std::string::npos) {
    count_problems.push_back(
        "PARKED.md's summary does not match the registry. It should say:\n   "
        " " +
        summary);
  }
  static std::regex const claimed{R"(\*\*(\d+) open items\*\*)"};
  for (auto it = std::sregex_iterator(parked_flat.begin(), parked_flat.end(),
                                      claimed);
       it != std::sregex_iterator(); ++it) {
    int value = std::stoi((*it)[1].str());
    if (value != open_count && value != 83 && value != 84) {
      count_problems.push_back("PARKED.md claims " + std::to_string(value) +
                               " open items; the registry says " +
                               std::to_string(open_count) +
                               ". History is written as 'had N open items', "
                               "not '**N open items**'.");
    }
  }
  report("the counts the prose claims are the counts the registry holds",
         count_problems);

  std::vector<int> readme_parts;
  bool in_parts = false;
  for (auto const& line :
       split_lines(read_text(g_root / "docs/cxx26-features-audit/README.md"))) {
    if (line.starts_with("## ")) {
      auto title = trim(line);
      for (char& ch : title) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
      }
      in_parts = title == "## the parts";
      continue;
    }
    if (!in_parts || !line.starts_with("|")) {
      continue;
    }
    auto cells = split_row(line);
    if (!cells.empty() && !cells[0].empty() &&
        std::all_of(cells[0].begin(), cells[0].end(),
                    [](unsigned char ch) { return std::isdigit(ch); })) {
      readme_parts.push_back(std::stoi(cells[0]));
    }
  }
  std::vector<int> parked_parts;
  bool in_research = false;
  for (auto const& line : split_lines(read_text(g_root / "PARKED.md"))) {
    if (line.starts_with("## ")) {
      auto title = line;
      for (char& ch : title) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
      }
      in_research = title.find("research lane") != std::string::npos;
      continue;
    }
    if (!in_research || !line.starts_with("|")) {
      continue;
    }
    auto cells = split_row(line);
    if (cells.size() >= 2 && !cells[0].empty() &&
        std::all_of(cells[0].begin(), cells[0].end(),
                    [](unsigned char ch) { return std::isdigit(ch); })) {
      parked_parts.push_back(std::stoi(cells[0]));
    }
  }
  std::vector<std::string> part_problems;
  if (readme_parts != parked_parts) {
    auto join = [](std::vector<int> const& values) {
      std::string out = "[";
      for (std::size_t i = 0; i < values.size(); ++i) {
        if (i != 0) {
          out += ", ";
        }
        out += std::to_string(values[i]);
      }
      return out + "]";
    };
    part_problems.push_back("the audit README lists parts " +
                            join(readme_parts) + " and PARKED.md lists " +
                            join(parked_parts));
  }
  report("the parts tables agree", part_problems);

  std::vector<std::string> table_problems;
  std::vector<std::string> fence_problems;
  std::vector<std::string> link_problems;
  static std::regex const link_re{R"(\[([^\]]*)\]\(([^)\s]+)\))"};
  static std::regex const separator{R"(^\|[\s:-]*\|[\s:|-]*$)"};
  for (auto const& path : docs) {
    auto lines = split_lines(read_text(path));
    bool fence = false;
    std::vector<std::pair<int, int>> table;
    auto flush = [&]() {
      if (table.size() < 2) {
        table.clear();
        return;
      }
      std::set<int> pipes;
      for (auto const& row : table) {
        pipes.insert(row.second);
      }
      if (pipes.size() > 1) {
        std::string listed = "[";
        std::size_t i = 0;
        for (int count : pipes) {
          if (i++ != 0) {
            listed += ", ";
          }
          listed += std::to_string(count);
        }
        listed += "]";
        table_problems.push_back(
            rel(path) + ":" + std::to_string(table[0].first) +
            " - a table has rows with " + listed + " pipes");
      }
      auto second =
          table[1].first <= static_cast<int>(lines.size())
              ? trim(lines[static_cast<std::size_t>(table[1].first - 1)])
              : std::string{};
      if (!std::regex_match(second, separator)) {
        auto shown = second.size() > 40 ? second.substr(0, 40) : second;
        table_problems.push_back(
            rel(path) + ":" + std::to_string(table[0].first) +
            " - a table does not start with a header separator (line " +
            std::to_string(table[1].first) + ": '" + shown +
            "'). A table split by a paragraph renders as a table and then as "
            "plain text.");
      }
      table.clear();
    };
    int number = 0;
    int fences = 0;
    for (auto const& line : lines) {
      ++number;
      if (trim(line).starts_with("```")) {
        fence = !fence;
      }
      // count markers below
      if (!fence && line.starts_with("|")) {
        table.emplace_back(number, static_cast<int>(std::count(
                                       line.begin(), line.end(), '|')));
        continue;
      }
      if (!fence) {
        flush();
      }
    }
    flush();
    auto text = read_text(path);
    for (std::size_t at = 0; (at = text.find("```", at)) != std::string::npos;
         at += 3) {
      ++fences;
    }
    if (fences % 2 != 0) {
      fence_problems.push_back(rel(path) + " has " + std::to_string(fences) +
                               " fence markers");
    }
    for (auto it = std::sregex_iterator(text.begin(), text.end(), link_re);
         it != std::sregex_iterator(); ++it) {
      auto target = (*it)[2].str();
      if (target.starts_with("http://") || target.starts_with("https://") ||
          target.starts_with("#") || target.starts_with("mailto:")) {
        continue;
      }
      auto path_part = target.substr(0, target.find('#'));
      if (path_part.empty()) {
        continue;
      }
      if (!fs::exists(path.parent_path() / path_part)) {
        link_problems.push_back(rel(path) + " links to " + target +
                                ", which does not exist");
      }
    }
  }
  report("Markdown tables have a uniform shape", table_problems);
  report("code fences are balanced", fence_problems);
  report("relative links resolve", link_problems);

  std::vector<std::string> privacy;
  std::set<std::string> raw;
  auto add_token = [&](std::string value) {
    value = trim(value);
    if (!value.empty()) {
      raw.insert(value);
      auto at = value.find('@');
      raw.insert(at == std::string::npos ? value : value.substr(0, at));
    }
  };
  add_token(git({"config", "--get", "user.name"}));
  add_token(git({"config", "--get", "user.email"}));
  for (auto const& line : split_lines(git({"log", "--format=%an%n%ae"}))) {
    add_token(line);
  }
  char host[256] = {};
  if (gethostname(host, sizeof(host) - 1) == 0) {
    std::string name = host;
    std::string lower = name;
    for (char& ch : lower) {
      ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    if (name.size() >= 5 && lower != "localhost") {
      raw.insert(name);
    }
  }
  auto patterns = g_root / ".audit/privacy-patterns.txt";
  if (fs::exists(patterns)) {
    for (auto const& line : split_lines(read_text(patterns))) {
      auto text = trim(line);
      if (!text.empty() && !text.starts_with("#")) {
        raw.insert(text);
      }
    }
  }
  static std::set<std::string> const common{
      "root",    "admin",   "user",      "guest",  "build",   "release",
      "unknown", "example", "localhost", "github", "actions", "runner"};
  std::vector<std::string> tokens;
  for (auto const& value : raw) {
    std::string lower = value;
    for (char& ch : lower) {
      ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    if (value.size() < 4 || common.contains(lower)) {
      continue;
    }
    tokens.push_back(value);
  }
  auto tracked_names = git({"ls-files", "-z"});
  auto extra_names = git({"ls-files", "-z", "--others", "--exclude-standard"});
  std::vector<std::string> names;
  auto split_z = [&](std::string const& text) {
    std::string current;
    for (char ch : text) {
      if (ch == '\0') {
        if (!current.empty()) {
          names.push_back(current);
        }
        current.clear();
      } else {
        current.push_back(ch);
      }
    }
    if (!current.empty()) {
      names.push_back(current);
    }
  };
  split_z(tracked_names);
  split_z(extra_names);
  int scanned = 0;
  int skipped = 0;
  auto boundary = [](char ch) {
    return std::isalnum(static_cast<unsigned char>(ch)) || ch == '.' ||
           ch == '_' || ch == '-';
  };
  for (auto const& name : names) {
    if (name.starts_with("build/")) {
      continue;
    }
    auto path = g_root / name;
    std::ifstream in{path, std::ios::binary};
    std::string text{std::istreambuf_iterator<char>{in}, {}};
    if (!in && text.empty()) {
      continue;
    }
    ++scanned;
    bool hit = false;
    for (auto const& token : tokens) {
      if (text.find(token) != std::string::npos) {
        privacy.push_back(name + " contains a private value");
        hit = true;
        break;
      }
    }
    (void)hit;
    if (name.starts_with("docs/cxx26-features-audit/upstream/")) {
      ++skipped;
      continue;
    }
    auto has_home = [&](std::string const& marker) {
      auto at = text.find(marker);
      while (at != std::string::npos) {
        bool lead = at == 0 || !boundary(text[at - 1]);
        auto rest = at + marker.size();
        if (lead && rest < text.size() &&
            (std::isalnum(static_cast<unsigned char>(text[rest])) ||
             text[rest] == '.' || text[rest] == '_' || text[rest] == '-')) {
          return true;
        }
        at = text.find(marker, at + 1);
      }
      return false;
    };
    if (has_home("/Users/") || has_home("/users/")) {
      privacy.push_back(name + " contains a macOS home path");
    }
    if (has_home("/home/")) {
      privacy.push_back(name + " contains a Linux home path");
    }
    static std::regex const tailnet{R"(\b[a-z0-9][a-z0-9.-]*\.ts\.net\b)"};
    if (std::regex_search(text, tailnet)) {
      privacy.push_back(name + " contains a tailnet host name");
    }
  }
  if (tokens.empty()) {
    privacy.push_back(
        "no identity tokens could be derived - the privacy scan ran but could "
        "not "
        "check for this machine's identity");
  }
  std::printf(
      "    privacy: %d files scanned (%d vendored upstream copies), %zu "
      "identity "
      "tokens, 3 structural patterns\n",
      scanned, skipped, tokens.size());
  report("no private name, path or host is in a tracked file", privacy);

  std::vector<std::string> upstream;
  auto manifest_path =
      g_root / "docs/cxx26-features-audit/upstream/manifest.json";
  if (!fs::exists(manifest_path)) {
    upstream.push_back(
        "missing docs/cxx26-features-audit/upstream/manifest.json");
  } else {
    auto manifest = load_json(manifest_path);
    if (auto* files = json_get(manifest, "files")) {
      for (auto const& entry : files->array) {
        auto path_text = json_get(*entry, "path")->text;
        auto path = g_root / path_text;
        if (!fs::exists(path)) {
          upstream.push_back(path_text + " is missing");
          continue;
        }
        std::ifstream in{path, std::ios::binary};
        std::string bytes{std::istreambuf_iterator<char>{in}, {}};
        auto digest = sha256_hex(bytes);
        auto expect = json_get(*entry, "sha256")->text;
        if (digest != expect) {
          upstream.push_back(path_text + " has sha256 " + digest.substr(0, 16) +
                             "..., the manifest says " + expect.substr(0, 16) +
                             "...");
        }
      }
    }
  }
  report("the vendored upstream copies match the manifest", upstream);

  if (failures) {
    std::printf("\n%d check(s) failed\n", failures);
    return 1;
  }
  std::puts("\nall checks passed");
  return 0;
}

auto anchor_check() -> int {
  auto baseline_path = g_root / "docs/cxx26-features-audit/citations.json";
  if (!fs::exists(baseline_path)) {
    std::printf(
        "problem: missing docs/cxx26-features-audit/citations.json - run `mise "
        "run audit:anchor`\n");
    return 1;
  }
  auto baseline = load_json(baseline_path);
  auto* schema = json_get(baseline, "schema");
  if (schema == nullptr || schema->text != "3") {
    std::puts(
        "problem: incomplete citation file - run `mise run audit:anchor`");
    return 1;
  }
  auto* files = json_get(baseline, "files");
  auto citations = all_citations();
  std::vector<std::string> problems;
  for (auto const& citation : citations) {
    auto path = g_root / citation.file;
    auto lines = source_lines(path);
    Json const* file_known =
        files == nullptr ? nullptr : json_get(*files, citation.file);
    for (int number = citation.start; number <= citation.end; ++number) {
      char where[256];
      std::snprintf(where, sizeof(where), "%s:%d", citation.document.c_str(),
                    citation.line);
      if (number < 1 || number > static_cast<int>(lines.size())) {
        problems.push_back(std::string{where} + " cites " + citation.file +
                           ":" + std::to_string(number) +
                           ", which the file no longer has");
        continue;
      }
      auto* expected = file_known == nullptr
                           ? nullptr
                           : json_get(*file_known, std::to_string(number));
      if (expected == nullptr) {
        problems.push_back(
            std::string{where} + " cites " + citation.file + ":" +
            std::to_string(number) +
            ", which the baseline does not know - run `mise run audit:anchor`");
        continue;
      }
      if (expected->text !=
          line_hash(lines[static_cast<std::size_t>(number - 1)])) {
        problems.push_back(std::string{where} + " cites " + citation.file +
                           ":" + std::to_string(number) +
                           ", which no longer says what it said");
      }
    }
  }
  std::map<std::string, std::set<int>> cited;
  for (auto const& citation : citations) {
    for (int number = citation.start; number <= citation.end; ++number) {
      cited[citation.file].insert(number);
    }
  }
  if (files != nullptr) {
    auto ordered = files->object;
    std::sort(ordered.begin(), ordered.end(),
              [](auto const& a, auto const& b) { return a.first < b.first; });
    for (auto const& [name, lines] : ordered) {
      std::vector<int> numbers;
      for (auto const& item : lines->object) {
        numbers.push_back(std::stoi(item.first));
      }
      std::sort(numbers.begin(), numbers.end());
      for (int number : numbers) {
        if (!cited[name].contains(number)) {
          problems.push_back(
              name + ":" + std::to_string(number) +
              " is in the baseline, but no document cites it any more - "
              "run `mise run audit:anchor`");
        }
      }
    }
  }
  auto* known_citations = json_get(baseline, "citations");
  std::map<std::string, std::vector<std::string>> now;
  for (auto const& citation : citations) {
    std::string span = citation.file + ":" + std::to_string(citation.start);
    if (citation.start != citation.end) {
      span += "-" + std::to_string(citation.end);
    }
    now[citation.document].push_back(span);
  }
  for (auto& [_, spans] : now) {
    std::sort(spans.begin(), spans.end());
  }
  std::set<std::string> documents;
  if (known_citations != nullptr) {
    for (auto const& item : known_citations->object) {
      documents.insert(item.first);
    }
  }
  for (auto const& [document, _] : now) {
    documents.insert(document);
  }
  for (auto const& document : documents) {
    std::map<std::string, int> before;
    std::map<std::string, int> after;
    if (known_citations != nullptr) {
      if (auto* list = json_get(*known_citations, document)) {
        for (auto const& item : list->array) {
          before[item->text] += 1;
        }
      }
    }
    for (auto const& span : now[document]) {
      after[span] += 1;
    }
    std::set<std::string> spans;
    for (auto const& [span, _] : before) {
      spans.insert(span);
    }
    for (auto const& [span, _] : after) {
      spans.insert(span);
    }
    for (auto const& span : spans) {
      int delta = after[span] - before[span];
      for (int i = 0; i < delta; ++i) {
        problems.push_back(
            document + " now cites " + span +
            ", which the baseline does not know - run `mise run audit:anchor`");
      }
      for (int i = 0; i < -delta; ++i) {
        problems.push_back(document + " no longer cites " + span +
                           " - run `mise run audit:anchor`");
      }
    }
  }
  for (auto const& problem : problems) {
    std::printf("problem: %s\n", problem.c_str());
  }
  if (!problems.empty()) {
    std::printf("\n%zu problem(s)\n", problems.size());
    return 1;
  }
  int cited_lines = 0;
  int file_count = 0;
  if (files != nullptr) {
    file_count = static_cast<int>(files->object.size());
    for (auto const& item : files->object) {
      cited_lines += static_cast<int>(item.second->object.size());
    }
  }
  std::printf("the citations hold: %zu citations, %d cited lines, %d files\n",
              citations.size(), cited_lines, file_count);
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  g_root = find_root();
  if (argc < 2) {
    std::fputs("usage: cpp-core-audit anchor --check\n", stderr);
    return 2;
  }
  std::string command = argv[1];
  if (command == "anchor" && argc >= 3 && std::string{argv[2]} == "--check") {
    return anchor_check();
  }
  if (command == "index" && argc >= 3 && std::string{argv[2]} == "--check") {
    return index_check();
  }
  if (command == "index") {
    std::fputs(render_index().c_str(), stdout);
    return 0;
  }
  if (command == "verify") {
    bool quiet = argc >= 3 && std::string{argv[2]} == "--quiet";
    return verify_audit(quiet);
  }
  std::fprintf(stderr, "cpp-core-audit: unsupported command %s\n",
               command.c_str());
  return 2;
}
