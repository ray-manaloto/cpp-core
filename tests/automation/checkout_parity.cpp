// Parity for the phase-2 checkout helpers.

#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>  // NOLINT(build/c++17)
#include <fstream>
#include <string>
#include <vector>

#include "cpp-core/automation/process.hpp"

namespace fs = std::filesystem;
using cpp_core::automation::process_spec;
using cpp_core::automation::run;

static int g_fails = 0;

static auto invoke(std::vector<std::string> argv)
    -> cpp_core::automation::process_result {
  process_spec spec;
  spec.argv = std::move(argv);
  spec.set_env = {{"PATH", "/usr/bin:/bin"},
                  {"GIT_AUTHOR_NAME", "parity"},
                  {"GIT_AUTHOR_EMAIL", "parity@example.com"},
                  {"GIT_COMMITTER_NAME", "parity"},
                  {"GIT_COMMITTER_EMAIL", "parity@example.com"}};
  return run(spec);
}

static auto same(char const* name,
                 cpp_core::automation::process_result const& a,
                 cpp_core::automation::process_result const& b) -> void {
  if (a.exit_code != b.exit_code || a.stdout_str != b.stdout_str ||
      a.stderr_str != b.stderr_str) {
    std::fprintf(stderr,
                 "PARITY FAIL %s\n  orig rc=%d cpp rc=%d\n  orig out=[%s]\n  "
                 "cpp out=[%s]\n  orig err=[%s]\n  cpp err=[%s]\n",
                 name, a.exit_code, b.exit_code, a.stdout_str.c_str(),
                 b.stdout_str.c_str(), a.stderr_str.c_str(),
                 b.stderr_str.c_str());
    ++g_fails;
  } else {
    std::printf("parity ok: %s\n", name);
  }
}

static auto git(fs::path const& dir, std::vector<std::string> args) -> void {
  process_spec spec;
  spec.argv = {"git", "-C", dir.string(), "-c", "core.hooksPath=/dev/null"};
  spec.argv.insert(spec.argv.end(), args.begin(), args.end());
  spec.set_env = {{"PATH", "/usr/bin:/bin"},
                  {"GIT_AUTHOR_NAME", "parity"},
                  {"GIT_AUTHOR_EMAIL", "parity@example.com"},
                  {"GIT_COMMITTER_NAME", "parity"},
                  {"GIT_COMMITTER_EMAIL", "parity@example.com"}};
  auto result = run(spec);
  if (result.exit_code != 0) {
    std::fprintf(stderr, "git failed: %s\n", result.stderr_str.c_str());
    std::exit(2);
  }
}

int main(int argc, char** argv) {
  if (argc != 4) {
    std::fputs("usage: checkout-parity <orig-dir> <shared> <project-ff>\n",
               stderr);
    return 2;
  }
  fs::path orig = argv[1];
  fs::path shared = argv[2];
  fs::path project_ff = argv[3];
  auto tmp = fs::temp_directory_path() /
             ("cpp-core-checkout-" + std::to_string(getpid()));
  fs::create_directories(tmp);

  auto repo = tmp / "repo";
  fs::create_directories(repo);
  git(repo, {"init", "-q", "-b", "main"});
  {
    std::ofstream out{repo / "file.txt"};
    out << "one\n";
  }
  git(repo, {"add", "file.txt"});
  git(repo, {"commit", "-q", "-m", "one"});
  auto first =
      invoke({"git", "-C", repo.string(), "rev-parse", "HEAD"}).stdout_str;
  while (!first.empty() && first.back() == '\n') {
    first.pop_back();
  }

  auto source = orig / "shared-checkout.sh";
  {
    std::ofstream out{repo / "file.txt"};
    out << "two\n";
  }
  git(repo, {"add", "file.txt"});
  git(repo, {"commit", "-q", "-m", "two"});
  auto second =
      invoke({"git", "-C", repo.string(), "rev-parse", "HEAD"}).stdout_str;
  while (!second.empty() && second.back() == '\n') {
    second.pop_back();
  }
  auto orig_shared =
      invoke({"bash", "-c",
              "source \"$1\"; shared_checkout \"$2\" \"$3\" \"$4\" \"$5\"",
              "shared", source.string(), repo.string(), "main", first, second});
  auto after_orig =
      invoke({"git", "-C", repo.string(), "rev-parse", "HEAD"}).stdout_str;
  git(repo, {"checkout", "-q", "main"});
  auto cpp_shared =
      invoke({shared.string(), repo.string(), "main", first, second});
  auto after_cpp =
      invoke({"git", "-C", repo.string(), "rev-parse", "HEAD"}).stdout_str;
  same("shared-checkout detach", orig_shared, cpp_shared);
  if (after_orig != first + "\n" || after_cpp != first + "\n") {
    std::fprintf(stderr,
                 "PARITY FAIL shared-checkout did not move HEAD\n  orig=%s  "
                 "cpp=%s  want=%s\n",
                 after_orig.c_str(), after_cpp.c_str(), first.c_str());
    ++g_fails;
  }

  auto orig_missing = invoke(
      {"bash", "-c", "source \"$1\"; shared_checkout \"$2\" \"$3\" \"$4\"",
       "shared", source.string(), repo.string(), "main",
       "deadbeefdeadbeefdeadbeefdeadbeefdeadbeef"});
  auto cpp_missing = invoke({shared.string(), repo.string(), "main",
                             "deadbeefdeadbeefdeadbeefdeadbeefdeadbeef"});
  same("shared-checkout missing revision", orig_missing, cpp_missing);

  auto remote = tmp / "remote.git";
  auto work = tmp / "work";
  git(tmp, {"init", "-q", "--bare", remote.string()});
  git(remote, {"symbolic-ref", "HEAD", "refs/heads/main"});
  fs::create_directories(work);
  git(work, {"init", "-q", "-b", "main"});
  {
    std::ofstream out{work / "file.txt"};
    out << "one\n";
  }
  git(work, {"add", "file.txt"});
  git(work, {"commit", "-q", "-m", "one"});
  git(work, {"remote", "add", "origin", remote.string()});
  git(work, {"push", "-q", "origin", "main"});

  auto clone = tmp / "clone";
  git(tmp, {"clone", "-q", remote.string(), clone.string()});
  {
    std::ofstream out{work / "file.txt"};
    out << "two\n";
  }
  git(work, {"add", "file.txt"});
  git(work, {"commit", "-q", "-m", "two"});
  git(work, {"push", "-q", "origin", "main"});

  auto script = orig / "project-checkout-ff.sh";
  auto orig_ff = invoke({"bash", script.string(), clone.string()});
  // Reset the clone and run the C++ binary on the same starting state.
  git(clone, {"reset", "-q", "--hard", "HEAD~1"});
  auto cpp_ff = invoke({project_ff.string(), clone.string()});
  same("project-checkout-ff fast-forward", orig_ff, cpp_ff);

  auto orig_current = invoke({"bash", script.string(), clone.string()});
  auto cpp_current = invoke({project_ff.string(), clone.string()});
  same("project-checkout-ff already current", orig_current, cpp_current);

  auto orig_empty = invoke({"bash", script.string(), ""});
  auto cpp_empty = invoke({project_ff.string(), ""});
  same("project-checkout-ff empty directory", orig_empty, cpp_empty);

  fs::remove_all(tmp);
  if (g_fails != 0) {
    std::fprintf(stderr, "%d parity checks failed\n", g_fails);
    return 1;
  }
  std::puts("all checkout parity checks passed");
  return 0;
}
